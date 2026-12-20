#include "crashcapture.h"

#include <QByteArray>
#include <QFile>
#include <QJsonArray>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <iterator>

#if defined(Q_OS_LINUX)
#include <csignal>
#include <ctime>
#include <link.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>
#ifdef IMAGINE_UNWIND
#define UNW_LOCAL_ONLY
#include <libunwind.h>
#endif
#elif defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#include <psapi.h>
#include <tlhelp32.h>
#endif

namespace crashcapture {
namespace {
// Le fichier binaire privé est lu au lancement suivant. Format fixe, sans pointeurs, mémoire de
// l'utilisateur ni adresses absolues. Même si la pile est illisible, l'en-tête reste exploitable.
constexpr uint32_t magic = 0x494D4701;
struct Frame {
    char module[56];
    uint64_t offset;
};
struct Fault {
    uint32_t tag, code;
    int32_t cause;
    uint32_t tid;
    int64_t utc;
    uint32_t nearNull, access;
    Frame instruction;
};
static_assert(sizeof(Frame) == 64 && sizeof(Fault) == 96);
constexpr int maxFrames = 48;
struct Module {
    uintptr_t begin, end, slide;
    char name[56];
};
Module modules[768];
int moduleCount = 0;
std::atomic_flag writing = ATOMIC_FLAG_INIT;

void addModule(uintptr_t begin, uintptr_t end, uintptr_t slide, const QByteArray& name)
{
    if (moduleCount >= int(std::size(modules)) || begin >= end) return;
    auto& m = modules[moduleCount++];
    m = {begin, end, slide, {}};
    std::memcpy(m.name, name.constData(), std::min<size_t>(name.size(), sizeof(m.name) - 1));
}

Frame locate(uintptr_t pc)
{
    Frame frame{};
    for (int i = 0; i < moduleCount; ++i) {
        const auto& m = modules[i];
        if (pc < m.begin || pc >= m.end) continue;
        for (size_t j = 0; j < sizeof(frame.module); ++j) frame.module[j] = m.name[j];
        frame.offset = pc - m.slide;
        break;
    }
    return frame;
}

#if defined(Q_OS_LINUX)
int outputFd = -1;
constexpr int signalsToCatch[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};
struct SavedAction {
    struct sigaction action{};
    bool installed = false;
};
SavedAction previous[std::size(signalsToCatch)];
alignas(16) char emergencyStack[128 * 1024];
stack_t oldStack{};
bool ownStack = false;

int collectModule(dl_phdr_info* info, size_t, void* context)
{
    const bool executable = !info->dlpi_name || !*info->dlpi_name;
    const QByteArray path(info->dlpi_name);
    QByteArray name = executable ? QByteArray("imagine") : path.mid(path.lastIndexOf('/') + 1);
    // Une bibliothèque étrangère peut porter le nom d'un projet privé.
    if (!executable && !name.startsWith("lib") && !name.startsWith("ld-linux")) name = "other";
    for (int i = 0; i < info->dlpi_phnum; ++i) {
        const auto& p = info->dlpi_phdr[i];
        const uintptr_t start = info->dlpi_addr + p.p_vaddr;
        if (p.p_type == PT_LOAD && (p.p_flags & PF_X)) addModule(start, start + p.p_memsz, info->dlpi_addr, name);
        if (!executable || p.p_type != PT_NOTE) continue;
        const auto* data = reinterpret_cast<const unsigned char*>(start);
        for (size_t pos = 0; pos + sizeof(ElfW(Nhdr)) <= p.p_memsz;) {
            ElfW(Nhdr) note;
            std::memcpy(&note, data + pos, sizeof(note));
            pos += sizeof(note);
            const size_t names = (size_t(note.n_namesz) + 3) & ~size_t(3);
            const size_t bytes = (size_t(note.n_descsz) + 3) & ~size_t(3);
            if (names + bytes > p.p_memsz - pos) break;
            if (note.n_type == NT_GNU_BUILD_ID && note.n_namesz == 4 && std::memcmp(data + pos, "GNU", 4) == 0)
                *static_cast<QByteArray*>(context) = QByteArray(reinterpret_cast<const char*>(data + pos + names), note.n_descsz).toHex();
            pos += names + bytes;
        }
    }
    return 0;
}

void onSignal(int number, siginfo_t* info, void* context)
{
    // SA_RESETHAND rétablit l'action du système. Ne jamais passer par QFile, malloc, un verrou
    // de l'application ou la résolution de symboles dans ce chemin, y compris depuis un fil de calcul.
    if (!writing.test_and_set(std::memory_order_relaxed)) {
        const auto* uc = static_cast<ucontext_t*>(context);
        uintptr_t pc = 0;
#if defined(__x86_64__)
        pc = uc->uc_mcontext.gregs[REG_RIP];
#elif defined(__aarch64__)
        pc = uc->uc_mcontext.pc;
#elif defined(__i386__)
        pc = uc->uc_mcontext.gregs[REG_EIP];
#endif
        const int cause = info ? info->si_code : 0;
        const bool memory = cause > 0 && (number == SIGSEGV || number == SIGBUS);
        Fault fault{magic, uint32_t(number), cause, uint32_t(syscall(SYS_gettid)), time(nullptr),
                    memory ? uint32_t(reinterpret_cast<uintptr_t>(info->si_addr) < 4096 ? 1 : 2) : 0, 0, locate(pc)};
#if defined(__x86_64__)
        if (memory && number == SIGSEGV) {
            const auto err = uc->uc_mcontext.gregs[REG_ERR];
            fault.access = (err & 16) ? 3 : (err & 2) ? 2 : 1;
        }
#endif
        const auto written = ::write(outputFd, &fault, sizeof(fault));
        (void)written;
#ifdef IMAGINE_UNWIND
        // Seule l'API locale de libunwind est utilisée, depuis le contexte fourni par le noyau.
        unw_cursor_t cursor;
        if (unw_init_local2(&cursor, reinterpret_cast<unw_context_t*>(context), UNW_INIT_SIGNAL_FRAME) >= 0) {
            for (int i = 0; i < maxFrames && unw_step(&cursor) > 0; ++i) {
                unw_word_t address = 0;
                if (unw_get_reg(&cursor, UNW_REG_IP, &address) < 0 || !address) break;
                const Frame frame = locate(address - 1); // site d'appel, avant l'adresse de retour
                if (::write(outputFd, &frame, sizeof(frame)) != sizeof(frame)) break;
            }
        }
#endif
    }
    // Une faute matérielle se reproduira à la même instruction avec son contexte d'origine.
    // Les signaux envoyés explicitement sont renvoyés au même fil pour conserver le rapport système.
    if (!info || info->si_code <= 0 || number == SIGABRT) raise(number);
}
#elif defined(Q_OS_WIN)
HANDLE outputHandle = INVALID_HANDLE_VALUE;
LPTOP_LEVEL_EXCEPTION_FILTER previousFilter = nullptr;
LONG WINAPI onException(EXCEPTION_POINTERS* error)
{
    if (error && error->ExceptionRecord && !writing.test_and_set(std::memory_order_relaxed)) {
        const EXCEPTION_RECORD& e = *error->ExceptionRecord;
        FILETIME ft;
        GetSystemTimeAsFileTime(&ft);
        const uint64_t time = (uint64_t(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
        Fault fault{magic, uint32_t(e.ExceptionCode), 0, uint32_t(GetCurrentThreadId()), int64_t(time / 10000000) - 11644473600,
                    0, 0, locate(reinterpret_cast<uintptr_t>(e.ExceptionAddress))};
        if (e.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && e.NumberParameters >= 2) {
            fault.nearNull = e.ExceptionInformation[1] < 4096 ? 1 : 2;
            fault.access = e.ExceptionInformation[0] == 8 ? 3 : e.ExceptionInformation[0] == 1 ? 2 : 1;
        }
        DWORD written = 0;
        WriteFile(outputHandle, &fault, sizeof(fault), &written, nullptr);
#if defined(_M_X64) || defined(__x86_64__)
        // Remonter depuis l'instruction en cause, sans inclure les fonctions du gestionnaire.
        CONTEXT context = *error->ContextRecord;
        for (int i = 0; i < maxFrames && context.Rip; ++i) {
            DWORD64 base = 0;
            auto* entry = RtlLookupFunctionEntry(context.Rip, &base, nullptr);
            if (entry) {
                PVOID data = nullptr;
                DWORD64 establisher = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, context.Rip, entry, &context, &data, &establisher, nullptr);
            } else {
                DWORD64 address = 0;
                if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(context.Rsp), &address, sizeof(address), nullptr)) break;
                context.Rip = address;
                context.Rsp += sizeof(address);
            }
            if (!context.Rip) break;
            const Frame frame = locate(context.Rip - 1);
            if (!WriteFile(outputHandle, &frame, sizeof(frame), &written, nullptr)) break;
        }
#endif
    }
    return previousFilter ? previousFilter(error) : EXCEPTION_CONTINUE_SEARCH;
}
#endif
} // namespace

// Échantillonné avant l'opération, hors du gestionnaire de panne. Seules les quantités en Mio
// sont conservées. Aucune copie de la mémoire, de la ligne de commande ou de l'environnement.
QJsonObject memory()
{
    QJsonObject result;
#if defined(Q_OS_LINUX)
    for (const char* path : {"/proc/self/status", "/proc/meminfo"}) {
        QFile file(QString::fromLatin1(path));
        if (!file.open(QIODevice::ReadOnly)) continue;
        for (const auto& line : file.read(32768).split('\n')) {
            const char* field = line.startsWith("VmRSS:") ? "resident" : line.startsWith("VmHWM:") ? "peakResident"
                              : line.startsWith("MemTotal:") ? "total" : line.startsWith("MemAvailable:") ? "available" : nullptr;
            if (field) result[field] = line.simplified().split(' ').value(1).toLongLong() / 1024;
        }
    }
#elif defined(Q_OS_WIN)
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (GlobalMemoryStatusEx(&status)) {
        result["total"] = qint64(status.ullTotalPhys >> 20);
        result["available"] = qint64(status.ullAvailPhys >> 20);
    }
    PROCESS_MEMORY_COUNTERS counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) {
        result["resident"] = qint64(counters.WorkingSetSize >> 20);
        result["peakResident"] = qint64(counters.PeakWorkingSetSize >> 20);
    }
#endif
    return result;
}

QJsonObject install(QFile& output)
{
    moduleCount = 0;
    writing.clear();
    QJsonObject result;
#if defined(Q_OS_LINUX)
    QByteArray buildId;
    dl_iterate_phdr(collectModule, &buildId);
    result["buildId"] = QString::fromLatin1(buildId);
    result["mainThread"] = qint64(syscall(SYS_gettid));
    outputFd = output.handle();
    if (sigaltstack(nullptr, &oldStack) == 0 && (oldStack.ss_flags & SS_DISABLE)) {
        stack_t stack{};
        stack.ss_sp = emergencyStack;
        stack.ss_size = sizeof(emergencyStack);
        ownStack = sigaltstack(&stack, nullptr) == 0;
    }
    QJsonArray caught;
    for (size_t i = 0; i < std::size(signalsToCatch); ++i) {
        auto& old = previous[i];
        const int number = signalsToCatch[i];
        if (sigaction(number, nullptr, &old.action) || old.action.sa_handler != SIG_DFL) continue;
        struct sigaction action{};
        sigemptyset(&action.sa_mask);
        action.sa_sigaction = onSignal;
        action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND;
        old.installed = sigaction(number, &action, nullptr) == 0;
        if (old.installed) caught.append(number);
    }
    result["signals"] = caught;
#ifdef IMAGINE_UNWIND
    result["capture"] = "libunwind";
#else
    result["capture"] = "instruction";
#endif
#elif defined(Q_OS_WIN)
    outputHandle = reinterpret_cast<HANDLE>(_get_osfhandle(output.handle()));
    HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (list != INVALID_HANDLE_VALUE) {
        MODULEENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        if (Module32FirstW(list, &entry)) do {
            const uintptr_t base = reinterpret_cast<uintptr_t>(entry.modBaseAddr);
            QByteArray name = QString::fromWCharArray(entry.szModule).toUtf8();
            if (entry.hModule == GetModuleHandleW(nullptr)) name = "imagine.exe";
            addModule(base, base + entry.modBaseSize, base, name);
        } while (Module32NextW(list, &entry));
        CloseHandle(list);
    }
    result["mainThread"] = qint64(GetCurrentThreadId());
    result["capture"] = "windows-seh";
    previousFilter = SetUnhandledExceptionFilter(onException);
#else
    Q_UNUSED(output);
    result["capture"] = "journal";
#endif
    return result;
}

void uninstall()
{
#if defined(Q_OS_LINUX)
    for (size_t i = 0; i < std::size(signalsToCatch); ++i) {
        auto& old = previous[i];
        if (!old.installed) continue;
        struct sigaction current{};
        if (!sigaction(signalsToCatch[i], nullptr, &current) && current.sa_sigaction == onSignal)
            sigaction(signalsToCatch[i], &old.action, nullptr);
        old.installed = false;
    }
    if (ownStack) sigaltstack(&oldStack, nullptr);
    ownStack = false;
    outputFd = -1;
#elif defined(Q_OS_WIN)
    auto current = SetUnhandledExceptionFilter(previousFilter);
    if (current != onException) SetUnhandledExceptionFilter(current);
    outputHandle = INVALID_HANDLE_VALUE;
#endif
}

QJsonObject decode(const QByteArray& data)
{
    Fault fault{};
    if (data.size() < qsizetype(sizeof(fault))) return {};
    std::memcpy(&fault, data.constData(), sizeof(fault));
    if (fault.tag != magic) return {};
    const auto location = [](const Frame& f) {
        const QByteArray module(f.module, sizeof(f.module));
        if (!module.front()) return QStringLiteral("unknown");
        return QString::fromUtf8(module.split('\0').first()) + QStringLiteral("+0x") + QString::number(f.offset, 16);
    };
    QString reason = QStringLiteral("0x") + QString::number(fault.code, 16);
#if defined(Q_OS_LINUX)
    switch (fault.code) {
    case SIGSEGV: reason = QStringLiteral("SIGSEGV"); break;
    case SIGBUS: reason = QStringLiteral("SIGBUS"); break;
    case SIGFPE: reason = QStringLiteral("SIGFPE"); break;
    case SIGILL: reason = QStringLiteral("SIGILL"); break;
    case SIGABRT: reason = QStringLiteral("SIGABRT"); break;
    }
#elif defined(Q_OS_WIN)
    if (fault.code == EXCEPTION_ACCESS_VIOLATION) reason = QStringLiteral("EXCEPTION_ACCESS_VIOLATION");
    if (fault.code == EXCEPTION_STACK_OVERFLOW) reason = QStringLiteral("EXCEPTION_STACK_OVERFLOW");
#endif
    QJsonObject result{{"reason", reason}, {"code", qint64(fault.code)}, {"cause", fault.cause},
                       {"thread", qint64(fault.tid)}, {"unixTime", qint64(fault.utc)}, {"instruction", location(fault.instruction)}};
    if (fault.nearNull) result["nearNull"] = fault.nearNull == 1;
    if (fault.access) result["access"] = fault.access == 1 ? "read" : fault.access == 2 ? "write" : "execute";
    QJsonArray stack;
    for (qsizetype pos = sizeof(fault); pos + qsizetype(sizeof(Frame)) <= data.size() && stack.size() < maxFrames; pos += sizeof(Frame)) {
        Frame f;
        std::memcpy(&f, data.constData() + pos, sizeof(f));
        stack.append(location(f));
    }
    result["callers"] = stack;
    return result;
}
} // namespace crashcapture
