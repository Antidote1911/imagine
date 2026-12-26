#include "silentpath.h"

#include <condition_variable>
#include <filesystem>
#include <map>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>

namespace img::silentpath {

namespace {
constexpr std::chrono::seconds kRetry{30};

enum class Path { Asking, Answered, Silent };

struct Shared {
    std::mutex lock;
    std::condition_variable told;
    std::map<std::string, Path> paths;
    std::map<const void*, std::function<void()>> late;
    std::function<bool(const std::string&)> probe;
};

// Jamais détruit : un fil peut encore attendre le système quand le programme se termine
Shared& shared()
{
    static auto* s = new Shared;
    return *s;
}

bool exists(const std::string& path)
{
    std::error_code e;
    return std::filesystem::exists(std::filesystem::path(std::u8string(path.begin(), path.end())), e) && !e;
}

void ask(const std::string& path, const std::function<bool(const std::string&)>& probe)
{
    Shared& s = shared();
    for (;; std::this_thread::sleep_for(kRetry)) {
        const bool found = probe ? probe(path) : exists(path);
        const std::lock_guard guard(s.lock);
        Path& state = s.paths[path];
        if (state == Path::Asking) { // à temps, même pour dire qu'il n'y a rien : la question se reposera
            if (found) state = Path::Answered;
            else s.paths.erase(path);
            s.told.notify_all();
            return;
        }
        if (state == Path::Answered) return; // waitFor l'a vu avant
        if (!found) continue;
        state = Path::Answered;
        for (const auto& [owner, tell] : s.late) tell();
        return;
    }
}
} // namespace

bool answers(const std::string& path, std::chrono::milliseconds wait)
{
    Shared& s = shared();
    std::unique_lock guard(s.lock);
    if (!s.paths.contains(path)) {
        try {
            std::thread(ask, path, s.probe).detach();
        } catch (const std::system_error&) { // aucun fil : le système répondra quand il pourra
            return true;
        }
        s.paths[path] = Path::Asking;
    }
    const auto known = [&] {
        const auto it = s.paths.find(path);
        return it == s.paths.end() || it->second != Path::Asking;
    };
    if (!s.told.wait_for(guard, wait, known)) s.paths[path] = Path::Silent;
    const auto it = s.paths.find(path);
    return it == s.paths.end() || it->second == Path::Answered;
}

void waitFor(const std::string& path)
{
    Shared& s = shared();
    std::function<bool(const std::string&)> probe;
    {
        const std::lock_guard guard(s.lock);
        if (const auto it = s.paths.find(path); it != s.paths.end() && it->second == Path::Answered) return;
        probe = s.probe;
    }
    if (!(probe ? probe(path) : exists(path))) return;
    const std::lock_guard guard(s.lock);
    if (std::exchange(s.paths[path], Path::Answered) == Path::Answered) return;
    s.told.notify_all();
    for (const auto& [owner, tell] : s.late) tell();
}

void onLateAnswer(const void* owner, std::function<void()> tell)
{
    Shared& s = shared();
    const std::lock_guard guard(s.lock);
    if (tell) s.late[owner] = std::move(tell);
    else s.late.erase(owner);
}

void setProbe(std::function<bool(const std::string&)> probe)
{
    Shared& s = shared();
    const std::lock_guard guard(s.lock);
    s.probe = std::move(probe);
}

} // namespace img::silentpath
