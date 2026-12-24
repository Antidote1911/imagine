#include "tilescratch.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <system_error>
#include <utility>

#include <zlib.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace img {

namespace {

constexpr uint64_t kAlign = 4096;
constexpr uint64_t kSpaceCheckEvery = 64u << 20; // relire la place libre du disque tous les 64 Mio
constexpr uint64_t kReserveMin = 1u << 30;
constexpr std::chrono::seconds kRetryMax{60};

uint32_t crcOf(std::span<const uint8_t> b) { return static_cast<uint32_t>(crc32_z(crc32_z(0, nullptr, 0), b.data(), b.size())); }

uint32_t word(const uint8_t* p)
{
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

#ifndef _WIN32
// imagine-<processus>-<numéro>.scratch : les noms que create() donne, et eux seuls
long scratchPid(const std::string& name)
{
    constexpr std::string_view head = "imagine-", tail = ".scratch";
    if (name.size() <= head.size() + tail.size() || !name.starts_with(head) || !name.ends_with(tail)) return 0;
    const std::string middle = name.substr(head.size(), name.size() - head.size() - tail.size());
    const size_t dash = middle.find('-');
    if (dash == std::string::npos || dash == 0 || dash > 9 || dash + 1 == middle.size()) return 0;
    if (middle.find_first_not_of("0123456789-") != std::string::npos || middle.find('-', dash + 1) != std::string::npos) return 0;
    return std::stol(middle.substr(0, dash));
}

void removeAbandoned(const std::filesystem::path& folder)
{
    std::error_code e;
    for (std::filesystem::directory_iterator it(folder, e), end; !e && it != end; it.increment(e)) {
        const long pid = scratchPid(it->path().filename().string());
        if (pid <= 0 || pid == getpid() || kill(static_cast<pid_t>(pid), 0) == 0 || errno != ESRCH) continue;
        struct stat s;
        // Dossier commun : ni les fichiers des autres, ni un lien
        if (lstat(it->path().c_str(), &s) == 0 && S_ISREG(s.st_mode) && s.st_uid == geteuid()) unlink(it->path().c_str());
    }
}
#endif

std::string systemError()
{
#ifdef _WIN32
    return std::system_category().message(static_cast<int>(GetLastError()));
#else
    return std::generic_category().message(errno);
#endif
}

// Les pages entières de p sortent tout de suite de la mémoire du programme : l'allocateur garde sinon pour lui des blocs de cette
// taille. À n'appeler que juste avant de libérer p
void dropPages(const std::vector<uint8_t>& v)
{
#ifdef __linux__
    static const auto page = static_cast<uintptr_t>(sysconf(_SC_PAGESIZE));
    const uintptr_t from = (reinterpret_cast<uintptr_t>(v.data()) + page - 1) / page * page, to = reinterpret_cast<uintptr_t>(v.data() + v.size()) / page * page;
    if (to > from) madvise(reinterpret_cast<void*>(from), to - from, MADV_DONTNEED);
#else
    (void)v;
#endif
}

} // namespace

// ---------------------------------------------------------------- blocs LZ4

void packBlock(std::span<const uint8_t> in, std::vector<uint8_t>& out)
{
    const size_t n = in.size();
    const uint8_t* const p = in.data();
    const auto length = [&out](size_t v) {
        for (; v >= 255; v -= 255) out.push_back(255);
        out.push_back(static_cast<uint8_t>(v));
    };
    const auto literals = [&](size_t from, size_t count, size_t match) { // match : longueur - 4, ou rien pour la fin
        out.push_back(static_cast<uint8_t>(std::min<size_t>(count, 15) << 4 | std::min<size_t>(match, 15)));
        if (count >= 15) length(count - 15);
        out.insert(out.end(), p + from, p + from + count);
    };
    size_t from = 0;
    if (n > 12) {
        std::vector<uint32_t> seen(1u << 13, 0); // position + 1
        const size_t last = n - 12, stop = n - 5; // fin du format : dernière copie 12 octets avant, 5 octets tels quels
        size_t at = 0, misses = 0;
        while (at <= last) {
            uint32_t& slot = seen[(word(p + at) * 2654435761u) >> 19];
            const size_t was = slot;
            slot = static_cast<uint32_t>(at + 1);
            if (!was || at + 1 - was > 65535 || word(p + was - 1) != word(p + at)) {
                at += 1 + (misses++ >> 6);
                continue;
            }
            const size_t back = at + 1 - was;
            size_t len = 4;
            while (at + len + 8 <= stop && std::memcmp(p + at + len, p + at + len - back, 8) == 0) len += 8;
            while (at + len < stop && p[at + len] == p[at + len - back]) ++len;
            literals(from, at - from, len - 4);
            out.push_back(static_cast<uint8_t>(back));
            out.push_back(static_cast<uint8_t>(back >> 8));
            if (len - 4 >= 15) length(len - 4 - 15);
            at += len;
            from = at;
            misses = 0;
        }
    }
    literals(from, n - from, 0);
}

bool unpackBlock(std::span<const uint8_t> in, std::span<uint8_t> out)
{
    size_t i = 0, o = 0;
    const auto length = [&](size_t& v) {
        uint8_t b;
        do {
            if (i >= in.size()) return false;
            b = in[i++];
            v += b;
        } while (b == 255);
        return true;
    };
    while (i < in.size()) {
        const uint8_t token = in[i++];
        size_t count = token >> 4;
        if (count == 15 && !length(count)) return false;
        if (count > in.size() - i || count > out.size() - o) return false;
        if (count) std::memcpy(out.data() + o, in.data() + i, count);
        i += count;
        o += count;
        if (i == in.size()) break; // la dernière suite n'a pas de copie
        if (in.size() - i < 2) return false;
        const size_t back = in[i] | static_cast<size_t>(in[i + 1]) << 8;
        i += 2;
        size_t len = token & 15;
        if (len == 15 && !length(len)) return false;
        len += 4;
        if (back == 0 || back > o || len > out.size() - o) return false;
        uint8_t* to = out.data() + o;
        if (back >= len) std::memcpy(to, to - back, len);
        else if (back == 1) std::memset(to, to[-1], len);
        else
            for (size_t k = 0; k < len; ++k) to[k] = to[static_cast<ptrdiff_t>(k) - static_cast<ptrdiff_t>(back)];
        o += len;
    }
    return o == out.size();
}

// ---------------------------------------------------------------- le fichier

std::shared_ptr<ScratchFile> ScratchFile::create(const std::filesystem::path& folder, std::string& error)
{
    std::error_code e;
    std::filesystem::create_directories(folder, e);
    if (e) {
        error = e.message();
        return nullptr;
    }
    static std::atomic<uint64_t> count = 0;
    const auto number = static_cast<uint64_t>(std::chrono::system_clock::now().time_since_epoch().count()) + count++;
#ifdef _WIN32
    const auto pid = static_cast<unsigned long>(GetCurrentProcessId());
#else
    const auto pid = static_cast<long>(getpid());
#endif
    const std::filesystem::path path = folder / ("imagine-" + std::to_string(pid) + "-" + std::to_string(number) + ".scratch");
    std::shared_ptr<ScratchFile> f(new ScratchFile);
#ifdef _WIN32
    const HANDLE h = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        error = systemError();
        return nullptr;
    }
    f->handle_ = reinterpret_cast<intptr_t>(h);
#else
    const int fd = open(path.c_str(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) {
        error = systemError();
        return nullptr;
    }
    f->handle_ = fd;
    if (unlink(path.c_str()) != 0) f->linked_ = path;
    removeAbandoned(folder);
#endif
    return f;
}

ScratchFile::~ScratchFile()
{
    if (handle_ == -1) return;
#ifdef _WIN32
    CloseHandle(reinterpret_cast<HANDLE>(handle_));
#else
    close(static_cast<int>(handle_));
    if (!linked_.empty()) unlink(linked_.c_str());
#endif
}

bool ScratchFile::transfer(uint64_t at, uint8_t* p, size_t n, bool out) const
{
    while (n > 0) {
#ifdef _WIN32
        OVERLAPPED where{};
        where.Offset = static_cast<DWORD>(at);
        where.OffsetHigh = static_cast<DWORD>(at >> 32);
        DWORD done = 0;
        const DWORD want = static_cast<DWORD>(std::min<size_t>(n, 1u << 30));
        const HANDLE h = reinterpret_cast<HANDLE>(handle_);
        if (!(out ? WriteFile(h, p, want, &done, &where) : ReadFile(h, p, want, &done, &where)) || done == 0) return false;
#else
        const int fd = static_cast<int>(handle_);
        const ssize_t done = out ? pwrite(fd, p, n, static_cast<off_t>(at)) : pread(fd, p, n, static_cast<off_t>(at));
        if (done < 0 && errno == EINTR) continue;
        if (done == 0) errno = out ? ENOSPC : EIO;
        if (done <= 0) return false;
#endif
        at += static_cast<uint64_t>(done);
        p += done;
        n -= static_cast<size_t>(done);
    }
    return true;
}

std::optional<ScratchFile::Extent> ScratchFile::write(std::span<const uint8_t> bytes, std::string& error)
{
    Extent e;
    e.size = static_cast<uint32_t>(bytes.size());
    e.taken = std::max<uint64_t>((bytes.size() + kAlign - 1) / kAlign, 1) * kAlign;
    {
        const std::lock_guard g(lock_);
        if (const auto it = freeSizes_.lower_bound({e.taken, 0}); it != freeSizes_.end()) { // la plus petite place qui suffit
            const auto [size, at] = *it;
            freeSizes_.erase(it);
            freeAt_.erase(at);
            e.at = at;
            if (size > e.taken) {
                freeAt_.emplace(at + e.taken, size - e.taken);
                freeSizes_.emplace(size - e.taken, at + e.taken);
            }
        } else {
            e.at = end_;
            end_ += e.taken;
        }
    }
    used_ += e.taken;
    if (!transfer(e.at, const_cast<uint8_t*>(bytes.data()), bytes.size(), true)) {
        error = systemError();
        free(e);
        return std::nullopt;
    }
    size_ = std::max<uint64_t>(size_, e.at + bytes.size());
    e.crc = crcOf(bytes);
    return e;
}

bool ScratchFile::read(const Extent& e, std::vector<uint8_t>& out) const
{
    out.resize(e.size);
    return transfer(e.at, out.data(), out.size(), false) && crcOf(out) == e.crc;
}

void ScratchFile::free(const Extent& e)
{
    used_ -= e.taken;
    const std::lock_guard g(lock_);
    uint64_t at = e.at, size = e.taken;
    const auto forget = [this](std::map<uint64_t, uint64_t>::iterator it) {
        freeSizes_.erase({it->second, it->first});
        freeAt_.erase(it);
    };
    if (auto it = freeAt_.lower_bound(at); it != freeAt_.begin() && std::prev(it)->first + std::prev(it)->second == at) {
        it = std::prev(it);
        at = it->first;
        size += it->second;
        forget(it);
    }
    if (const auto it = freeAt_.find(at + size); it != freeAt_.end()) {
        size += it->second;
        forget(it);
    }
    if (at + size == end_) end_ = at;
    else {
        freeAt_.emplace(at, size);
        freeSizes_.emplace(size, at);
    }
}

void ScratchFile::trim()
{
    uint64_t end;
    {
        const std::lock_guard g(lock_);
        end = end_; // il ne peut que baisser d'ici la coupure : seul write, dans ce fil, l'avance
    }
    if (end > 0 ? size_ < end + kSpaceCheckEvery : size_ == 0) return;
#ifdef _WIN32
    LARGE_INTEGER to;
    to.QuadPart = static_cast<LONGLONG>(end);
    const HANDLE h = reinterpret_cast<HANDLE>(handle_);
    if (SetFilePointerEx(h, to, nullptr, FILE_BEGIN) && SetEndOfFile(h)) size_ = end;
#else
    if (ftruncate(static_cast<int>(handle_), static_cast<off_t>(end)) == 0) size_ = end;
#endif
}

// ---------------------------------------------------------------- les tuiles

size_t tileBytes(const Tile& t)
{
    return t.px.size() + (t.native ? t.native->px.size() : 0) + (t.nativeProxy ? t.nativeProxy->size() : 0) + (t.gray ? t.gray->v.size() : 0);
}

bool ownsPixels(const Tile& t)
{
    const bool own = t.native.use_count() <= 1 && t.nativeProxy.use_count() <= 1 && t.gray.use_count() <= 1;
    std::atomic_thread_fence(std::memory_order_acquire); // un autre fil a pu les lire avant de les rendre
    return own;
}

void takePixels(Tile& t, std::shared_ptr<const SpilledTile> away, LoosePixels& out)
{
    if (!t.px.empty()) out.px.push_back(std::exchange(t.px, {}));
    if (t.native) out.native.push_back(std::exchange(t.native, nullptr));
    if (t.nativeProxy) out.proxy.push_back(std::exchange(t.nativeProxy, nullptr));
    if (t.gray) out.gray.push_back(std::exchange(t.gray, nullptr));
    t.away = std::move(away);
}

void LoosePixels::release()
{
    for (const auto& v : px) dropPages(v);
    for (const auto& n : native)
        if (n.use_count() == 1) dropPages(n->px);
    for (const auto& v : proxy)
        if (v.use_count() == 1) dropPages(*v);
    for (const auto& g : gray)
        if (g.use_count() == 1) dropPages(g->v);
    *this = {};
}

void takePixels(MaskTile& t, std::shared_ptr<const SpilledTile> away, LoosePixels& out)
{
    out.px.push_back(std::exchange(t.v, {}));
    t.away = std::move(away);
}

namespace {
// Les parties d'une tuile, dans l'ordre de leur écriture
struct Parts {
    const SpilledTile& from;
    std::vector<uint8_t> blob = {};
    size_t at = 0;
    bool read() { return from.file->read(from.extent, blob); }
    bool take(SpilledTile::Part k, std::vector<uint8_t>& out)
    {
        out.resize(from.raw[k]);
        const size_t stored = from.stored[k];
        if (stored > blob.size() - at) return false;
        const std::span<const uint8_t> in(blob.data() + at, stored);
        at += stored;
        if (stored != out.size()) return unpackBlock(in, out);
        std::copy(in.begin(), in.end(), out.begin());
        return true;
    }
};
} // namespace

bool fetchPixels(Tile& t)
{
    const std::shared_ptr<const SpilledTile> from = t.away;
    if (!from) return true;
    try {
        Parts parts{*from};
        if (!parts.read()) return false;
        std::vector<uint8_t> px;
        std::shared_ptr<NativePixels> native;
        std::shared_ptr<std::vector<uint8_t>> proxy;
        std::shared_ptr<GrayTile> gray;
        if (from->raw[SpilledTile::Px] && !parts.take(SpilledTile::Px, px)) return false;
        if (from->raw[SpilledTile::Native]) {
            native = std::make_shared<NativePixels>(from->format);
            if (!parts.take(SpilledTile::Native, native->px)) return false;
        }
        if (from->raw[SpilledTile::Proxy] && !parts.take(SpilledTile::Proxy, *(proxy = std::make_shared<std::vector<uint8_t>>()))) return false;
        if (from->raw[SpilledTile::Gray]) {
            gray = std::make_shared<GrayTile>();
            gray->bytes = from->grayBytes;
            if (!parts.take(SpilledTile::Gray, gray->v)) return false;
        }
        t.px = std::move(px);
        t.native = std::move(native);
        t.nativeProxy = std::move(proxy);
        t.gray = std::move(gray);
        t.away.reset();
        return true;
    } catch (const std::bad_alloc&) {
        return false; // plus assez de mémoire pour la relire : elle reste sur le disque
    }
}

bool fetchPixels(MaskTile& t)
{
    const std::shared_ptr<const SpilledTile> from = t.away;
    if (!from) return true;
    try {
        Parts parts{*from};
        std::vector<uint8_t> v;
        if (!parts.read() || !parts.take(SpilledTile::Px, v)) return false;
        t.v = std::move(v);
        t.away.reset();
        return true;
    } catch (const std::bad_alloc&) {
        return false;
    }
}

// ---------------------------------------------------------------- le dossier et ses limites

std::optional<ScratchStore::Space> ScratchStore::volumeSpace(const std::filesystem::path& folder)
{
    std::error_code e;
    const auto s = std::filesystem::space(folder, e);
    if (e || s.capacity == 0 || s.capacity == static_cast<uintmax_t>(-1)) return std::nullopt;
    return Space{s.available, s.capacity};
}

uint64_t ScratchStore::reserve(const Space& s) { return std::max(kReserveMin, s.total / 20); }

void ScratchStore::configure(const std::filesystem::path& folder, uint64_t limit)
{
    if (folder != folder_) file_.reset(); // les tuiles qui y sont la gardent ouverte
    folder_ = folder;
    limit_ = limit;
    paused_ = false;
    refusal_ = Refusal::None;
    error_.clear();
    wait_ = std::chrono::seconds(1);
    room_ = UINT64_MAX;
    nextCheck_ = 0;
}

std::chrono::milliseconds ScratchStore::retryIn() const
{
    if (!paused_) return std::chrono::milliseconds(0);
    return std::max(std::chrono::milliseconds(0), std::chrono::ceil<std::chrono::milliseconds>(retry_ - std::chrono::steady_clock::now()));
}

void ScratchStore::pause(Refusal why, std::string error)
{
    paused_ = true;
    refusal_ = why;
    error_ = std::move(error);
    retry_ = std::chrono::steady_clock::now() + wait_;
    wait_ = std::min(wait_ * 2, kRetryMax);
    nextCheck_ = 0; // la place libre se relit au prochain essai
}

bool ScratchStore::ready()
{
    if (folder_.empty() || (paused_ && std::chrono::steady_clock::now() < retry_)) return false;
    if (!file_) {
        std::string error;
        file_ = ScratchFile::create(folder_, error);
        if (!file_) {
            pause(Refusal::Folder, error);
            return false;
        }
        nextCheck_ = 0;
    }
    const uint64_t used = file_->used();
    if (used >= nextCheck_ || used >= room_) {
        const auto s = space(folder_);
        measured_ = s.has_value();
        // Ce que le fichier occupe déjà et ne sert plus resservira sans rien prendre au disque
        const uint64_t taken = std::max(used, file_->size());
        room_ = !s ? UINT64_MAX : taken + (s->available > reserve(*s) ? s->available - reserve(*s) : 0);
        nextCheck_ = used + kSpaceCheckEvery;
    }
    if (used >= room_ || (limit_ && used >= limit_)) {
        pause(used >= room_ ? Refusal::Full : Refusal::Limit, {});
        return false;
    }
    return true;
}

void ScratchStore::pack(SpilledTile& out, SpilledTile::Part k, const std::vector<uint8_t>& v)
{
    const size_t from = blob_.size();
    packed_.clear();
    packBlock(v, packed_);
    const bool smaller = packed_.size() < v.size();
    blob_.insert(blob_.end(), smaller ? packed_.begin() : v.begin(), smaller ? packed_.end() : v.end());
    out.raw[k] = static_cast<uint32_t>(v.size());
    out.stored[k] = static_cast<uint32_t>(blob_.size() - from);
}

std::shared_ptr<const SpilledTile> ScratchStore::store(std::shared_ptr<SpilledTile> out)
{
    std::string error;
    const auto extent = file_->write(blob_, error);
    if (!extent) {
        pause(Refusal::Write, error);
        return nullptr;
    }
    out->file = file_;
    out->extent = *extent;
    paused_ = false;
    refusal_ = Refusal::None;
    error_.clear();
    wait_ = std::chrono::seconds(1);
    return out;
}

std::shared_ptr<const SpilledTile> ScratchStore::put(const Tile& t)
{
    if (!ready()) return nullptr;
    auto out = std::make_shared<SpilledTile>();
    blob_.clear();
    if (!t.px.empty()) pack(*out, SpilledTile::Px, t.px);
    if (t.native) pack(*out, SpilledTile::Native, t.native->px), out->format = t.native->format;
    if (t.nativeProxy) pack(*out, SpilledTile::Proxy, *t.nativeProxy);
    if (t.gray) pack(*out, SpilledTile::Gray, t.gray->v), out->grayBytes = t.gray->bytes;
    return store(std::move(out));
}

std::shared_ptr<const SpilledTile> ScratchStore::put(const MaskTile& t)
{
    if (!ready()) return nullptr;
    auto out = std::make_shared<SpilledTile>();
    blob_.clear();
    pack(*out, SpilledTile::Px, t.v);
    return store(std::move(out));
}

void ScratchStore::trim()
{
    if (file_) file_->trim();
}

} // namespace img
