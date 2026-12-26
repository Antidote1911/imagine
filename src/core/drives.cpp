#include "drives.h"

#include "tilescratch.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <system_error>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace img {

namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
constexpr std::chrono::seconds kWait{1}; // la liste des disques, puis les disques

// Les questions en cours : nom et dossier
struct Waiting {
    std::mutex lock;
    std::map<std::pair<std::string, fs::path>, int> of;
};
const std::shared_ptr<Waiting>& waiting()
{
    static const auto w = std::make_shared<Waiting>();
    return w;
}

template <class T>
class Question {
public:
    // Sans réponse si la même question attend encore
    Question(const char* about, const fs::path& path, std::function<T()> ask)
    {
        const std::pair<std::string, fs::path> key(about, path);
        const std::shared_ptr<Waiting> all = waiting();
        {
            const std::lock_guard g(all->lock);
            if (!all->of.emplace(key, 0).second) return;
        }
        auto to = std::make_shared<State>();
        try {
            std::thread([to, all, key, ask = std::move(ask)] {
                std::optional<T> value;
                try {
                    value = ask();
                } catch (const std::exception&) { // sans réponse
                }
                {
                    const std::lock_guard g(all->lock);
                    all->of.erase(key);
                }
                {
                    const std::lock_guard g(to->lock);
                    to->value = std::move(value);
                    to->done = true;
                }
                to->wake.notify_all();
            }).detach();
            state_ = std::move(to);
        } catch (const std::system_error&) { // aucun fil
            const std::lock_guard g(all->lock);
            all->of.erase(key);
        }
    }
    std::optional<T> answer(Clock::time_point until) const
    {
        if (!state_) return std::nullopt;
        std::unique_lock g(state_->lock);
        state_->wake.wait_until(g, until, [&] { return state_->done; });
        return state_->value;
    }

private:
    struct State {
        std::mutex lock;
        std::condition_variable wake;
        bool done = false;
        std::optional<T> value;
    };
    std::shared_ptr<State> state_;
};

#ifdef _WIN32

wchar_t letterOf(const fs::path& p)
{
    const std::wstring name = p.root_name().wstring();
    if (name.size() != 2 || name[1] != L':') return 0;
    return name[0] >= L'a' && name[0] <= L'z' ? static_cast<wchar_t>(name[0] - L'a' + L'A') : name[0];
}

fs::path startupDrive()
{
    wchar_t text[MAX_PATH] = {};
    const DWORD n = GetEnvironmentVariableW(L"SystemDrive", text, MAX_PATH);
    const wchar_t letter = n > 0 && n < MAX_PATH ? letterOf(fs::path(text)) : 0;
    return fs::path(std::wstring(1, letter ? letter : L'C') + L":\\");
}

std::vector<fs::path> otherDrives()
{
    std::vector<fs::path> out;
    const DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        const std::wstring root = std::wstring(1, static_cast<wchar_t>(L'A' + i)) + L":\\";
        if ((drives >> i & 1) && GetDriveTypeW(root.c_str()) == DRIVE_FIXED) out.emplace_back(root);
    }
    return out;
}

bool sameVolume(const fs::path& root, const fs::path& folder) { return letterOf(root) == letterOf(folder); }

bool takesScratch(const fs::path&) { return true; } // sauf si un administrateur l'a retiré, chacun y crée des dossiers

// Ne demande qu'à la table des disques : un disque du réseau hors d'atteinte répond tout de suite
bool isMissing(const fs::path& root)
{
    const wchar_t letter = letterOf(root);
    if (!letter || root.has_relative_path()) return false;
    const UINT type = GetDriveTypeW((std::wstring(1, letter) + L":\\").c_str());
    return type == DRIVE_NO_ROOT_DIR || type == DRIVE_CDROM;
}

#else

fs::path startupDrive() { return "/"; }

#ifdef __linux__
// Clé USB ou carte mémoire, d'après le noyau
bool removable(const fs::path& device)
{
    std::error_code e;
    const fs::path real = fs::canonical(device, e);
    if (e) return false;
    const fs::path block = fs::canonical(fs::path("/sys/class/block") / real.filename(), e);
    if (e) return false;
    for (const fs::path& dir : {block, block.parent_path()}) { // le dossier d'une partition est dans celui de son disque
        std::ifstream in(dir / "removable");
        int on = 0;
        if (in >> on && on == 1) return true;
    }
    return false;
}
#endif

std::vector<fs::path> otherDrives()
{
    std::vector<fs::path> out;
#ifdef __linux__
    std::ifstream in("/proc/self/mountinfo");
    std::stringstream table;
    table << in.rdbuf();
    for (const auto& [mount, device] : blockMounts(table.str()))
        if (!removable(device)) out.push_back(mount);
#endif
    return out;
}

bool sameVolume(const fs::path& root, const fs::path& folder)
{
    struct stat a, b;
    return stat(root.c_str(), &a) != 0 || stat(folder.c_str(), &b) != 0 || a.st_dev == b.st_dev;
}

bool takesScratch(const fs::path& mount)
{
    std::error_code e;
    const fs::path folder = mount / kScratchFolder;
    return access((fs::is_directory(folder, e) ? folder : mount).c_str(), W_OK | X_OK) == 0;
}

// Un point de montage qui n'est plus là où le système monte ses disques ; un autre dossier absent peut n'en avoir jamais été un
bool isMissing(const fs::path& root)
{
    const std::string name = root.string();
    const auto below = [&](const char* folder) { return name.size() > std::string(folder).size() + 1 && name.starts_with(std::string(folder) + "/"); };
    if (!below("/mnt") && !below("/media") && !below("/run/media") && !below("/Volumes")) return false;
    struct stat s;
    if (stat(root.c_str(), &s) == 0) return !S_ISDIR(s.st_mode);
    return errno == ENOENT || errno == ENOTDIR;
}

#endif

// Le disque que path nomme en entier ou par kScratchFolder ; vide sinon
fs::path wholeDrive(const fs::path& path)
{
    if (path.filename() == kScratchFolder) return path.parent_path();
    return path.has_root_directory() && !path.has_relative_path() ? path : fs::path();
}

} // namespace

std::vector<std::pair<fs::path, fs::path>> blockMounts(std::string_view mountinfo)
{
    // Espace, tabulation, saut de ligne et barre inverse y sont en octal : \040
    const auto plain = [](const std::string& s) {
        std::string out;
        for (size_t i = 0; i < s.size(); ++i) {
            const auto digit = [&](size_t k) { return i + k < s.size() && s[i + k] >= '0' && s[i + k] <= '7'; };
            if (s[i] == '\\' && digit(1) && digit(2) && digit(3)) {
                out += static_cast<char>((s[i + 1] - '0') * 64 + (s[i + 2] - '0') * 8 + (s[i + 3] - '0'));
                i += 3;
            } else out += s[i];
        }
        return out;
    };
    std::vector<std::pair<fs::path, fs::path>> out;
    std::istringstream lines{std::string(mountinfo)};
    for (std::string line; std::getline(lines, line);) {
        const size_t cut = line.find(" - ");
        if (cut == std::string::npos) continue;
        std::istringstream left(line.substr(0, cut)), right(line.substr(cut + 3));
        std::string id, parent, numbers, root, point, kind, device;
        if (!(left >> id >> parent >> numbers >> root >> point) || !(right >> kind >> device)) continue;
        if (root != "/" || !device.starts_with("/dev/") || device.starts_with("/dev/loop")) continue;
        if (kind == "iso9660" || kind == "udf" || kind == "squashfs") continue;
        const fs::path of = plain(device);
        if (std::none_of(out.begin(), out.end(), [&](const auto& known) { return known.second == of; })) out.emplace_back(plain(point), of);
    }
    return out;
}

DriveSurvey surveyDrives(const fs::path& temp, const std::vector<fs::path>& stored)
{
    auto until = Clock::now() + kWait;
    const fs::path startup = startupDrive();
    const Question<bool> onStartup("temp", temp, [=] { return sameVolume(startup, temp); });
    const Question<std::vector<fs::path>> others("mounts", {}, otherDrives);
    std::vector<fs::path> roots;
    for (const fs::path& p : stored) roots.push_back(wholeDrive(p));
    std::map<fs::path, Question<bool>> gone; // pendant que le système donne ses disques
    for (const fs::path& root : roots)
        if (!root.empty() && !gone.count(root)) gone.emplace(root, Question<bool>("missing", root, [root] { return isMissing(root); }));

    // Sans réponse, le dossier temporaire est sur le disque de démarrage, où il est d'habitude
    const bool tempThere = onStartup.answer(until).value_or(true);
    std::vector<fs::path> candidates = others.answer(until).value_or(std::vector<fs::path>{});
    candidates.push_back(startup);
    std::sort(candidates.begin(), candidates.end());
    candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());

    until = Clock::now() + kWait;
    std::vector<Question<std::optional<Drive>>> probes;
    for (const fs::path& root : candidates)
        probes.emplace_back("drive", root, [=]() -> std::optional<Drive> {
            const bool first = root == startup, takes = takesScratch(root);
            const auto space = ScratchStore::volumeSpace(root);
            if (!space || space->available == 0 || (!first && !takes)) return std::nullopt;
            return Drive{root, space->available, first, first && (tempThere || !takes)};
        });
    DriveSurvey out;
    for (const auto& probe : probes)
        if (const auto drive = probe.answer(until); drive && *drive) out.drives.push_back(**drive);
    for (const fs::path& root : roots) {
        const auto asked = gone.find(root);
        out.missing.push_back(asked != gone.end() && asked->second.answer(until).value_or(false));
    }
    return out;
}

} // namespace img
