#include "memory.h"

#include <algorithm>

#ifdef __linux__
#include <fstream>
#include <string>
#include <unistd.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#define PSAPI_VERSION 2 // la fonction est dans kernel32
#include <psapi.h>
#endif

namespace img {

#ifdef __linux__
namespace {

// Ce que les groupes de processus (cgroup v2) du programme permettent encore ; UINT64_MAX sans limite. Le cache des fichiers
// lus et écrits, que le système reprend, ne compte pas
uint64_t groupRoom()
{
    std::ifstream self("/proc/self/cgroup");
    std::string line, group;
    while (std::getline(self, line))
        if (line.starts_with("0::/")) group = line.substr(3);
    uint64_t room = UINT64_MAX;
    while (group.size() > 1) {
        const std::string at = "/sys/fs/cgroup" + group;
        uint64_t most = 0, now = 0;
        if (std::ifstream(at + "/memory.max") >> most && std::ifstream(at + "/memory.current") >> now) { // « max » ne se lit pas
            std::ifstream stat(at + "/memory.stat");
            std::string name;
            for (uint64_t v = 0; stat >> name >> v;)
                if (name == "inactive_file" || name == "active_file") now -= std::min(now, v);
            room = std::min(room, most - std::min(most, now));
        }
        group.resize(group.rfind('/'));
    }
    return room;
}

} // namespace
#endif

MemorySample measureMemory()
{
    MemorySample m;
#ifdef __linux__
    std::ifstream info("/proc/meminfo");
    std::string name, unit;
    for (uint64_t kib = 0; info >> name >> kib; std::getline(info, unit)) {
        if (name == "MemTotal:") m.total = kib * 1024;
        if (name == "MemAvailable:") {
            m.available = kib * 1024;
            break;
        }
    }
    uint64_t size = 0, pages = 0;
    if (std::ifstream("/proc/self/statm") >> size >> pages) m.resident = pages * static_cast<uint64_t>(sysconf(_SC_PAGESIZE));
    if (const uint64_t room = groupRoom(); room != UINT64_MAX) {
        m.total = std::min(m.total, m.resident + room);
        m.available = std::min(m.available, room);
    }
#elif defined(_WIN32)
    MEMORYSTATUSEX s{};
    s.dwLength = sizeof s;
    PROCESS_MEMORY_COUNTERS p{};
    p.cb = sizeof p;
    if (GlobalMemoryStatusEx(&s) && GetProcessMemoryInfo(GetCurrentProcess(), &p, sizeof p)) m = {s.ullTotalPhys, s.ullAvailPhys, p.WorkingSetSize};
#endif
    return m;
}

uint64_t memoryCeiling(const MemorySample& m, int percent)
{
    if (!m.total) return 0;
    constexpr uint64_t mib = 1u << 20;
    const uint64_t ceiling = m.total / 100 * static_cast<uint64_t>(std::clamp(percent, 1, 95));
    const uint64_t headroom = std::max(m.total / 20, 256 * mib), reachable = m.resident + m.available;
    return std::max(std::min(ceiling, reachable - std::min(reachable, headroom)), mib);
}

uint64_t rasterBudget(const MemorySample& m) { return std::max(m.total, uint64_t(8) << 30); }

} // namespace img
