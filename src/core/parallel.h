// Boucle répartie sur les cœurs du processeur.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <functional>
#include <thread>
#include <utility>
#include <vector>

namespace img {

// Calcul abandonné en route : lancée par parallelFor ou cancellationPoint dans le fil qui a posé une CancelScope
struct Cancelled {};

namespace detail {
inline thread_local const std::atomic<bool>* cancelFlag = nullptr;
}

// Le temps de sa portée, les calculs lancés de ce fil s'arrêtent peu après le passage de flag à true : ils lancent
// Cancelled et leur résultat est à jeter. Sans elle, rien ne change
class CancelScope {
public:
    explicit CancelScope(const std::atomic<bool>* flag) : was_(std::exchange(detail::cancelFlag, flag)) {}
    ~CancelScope() { detail::cancelFlag = was_; }
    CancelScope(const CancelScope&) = delete;
    CancelScope& operator=(const CancelScope&) = delete;

private:
    const std::atomic<bool>* was_;
};

// À placer dans une longue boucle qui n'est pas répartie
inline void cancellationPoint()
{
    if (detail::cancelFlag && detail::cancelFlag->load(std::memory_order_relaxed)) throw Cancelled{};
}

// Où en est un long travail, en millièmes : celui qui l'a lancé pose une ProgressScope et lit to d'un autre fil ; le travail dit
// progress(part faite de 0 à 1) dans le même fil que la portée. Sans elle, rien ne change. L'avancement ne recule jamais
namespace detail {
struct Progress {
    std::atomic<int>* to = nullptr;
    double from = 0, size = 1;
};
inline thread_local Progress progressNow;
}
class ProgressScope {
public:
    explicit ProgressScope(std::atomic<int>* to) : was_(std::exchange(detail::progressNow, {to, 0, 1})) {}
    ~ProgressScope() { detail::progressNow = was_; }
    ProgressScope(const ProgressScope&) = delete;
    ProgressScope& operator=(const ProgressScope&) = delete;

protected:
    explicit ProgressScope(const detail::Progress& p) : was_(std::exchange(detail::progressNow, p)) {}

private:
    const detail::Progress was_;
};
// Le temps de sa portée, progress(0 à 1) couvre from à to de ce que le travail couvrait
class ProgressPart : public ProgressScope {
public:
    ProgressPart(double from, double to) : ProgressScope(part(detail::progressNow, from, to)) {}

private:
    static detail::Progress part(const detail::Progress& p, double from, double to) { return {p.to, p.from + p.size * from, p.size * (to - from)}; }
};
inline void progress(double done)
{
    const detail::Progress& p = detail::progressNow;
    if (!p.to) return;
    const int now = static_cast<int>(1000 * (p.from + p.size * std::clamp(done, 0.0, 1.0)));
    if (now > p.to->load(std::memory_order_relaxed)) p.to->store(now, std::memory_order_relaxed);
}

struct ColorSettings;
namespace detail {
inline thread_local bool serialOnly = false;
inline thread_local const ColorSettings* frozenColors = nullptr; // ColorSettingsScope (colormanage.h), que les fils d'une boucle reprennent
}

// Le temps de sa portée, les boucles lancées de ce fil tournent sur lui seul : les copies de secours, qui laissent les autres
// cœurs au dessin, et le calcul de référence des essais, qui le comparent au même calcul réparti
class SerialScope {
public:
    SerialScope() : was_(std::exchange(detail::serialOnly, true)) {}
    ~SerialScope() { detail::serialOnly = was_; }
    SerialScope(const SerialScope&) = delete;
    SerialScope& operator=(const SerialScope&) = delete;

private:
    const bool was_;
};

namespace detail {
inline thread_local size_t coresShare = 1;
}

// Le temps de sa portée, les boucles lancées de ce fil ne prennent qu'un cœur sur share : un calcul de fond pendant un geste
class ShareScope {
public:
    explicit ShareScope(size_t share) : was_(std::exchange(detail::coresShare, std::max<size_t>(share, 1))) {}
    ~ShareScope() { detail::coresShare = was_; }
    ShareScope(const ShareScope&) = delete;
    ShareScope& operator=(const ShareScope&) = delete;

private:
    const size_t was_;
};

// Les fils d'une boucle répartie (un seul sous SerialScope)
inline size_t threadCount()
{
    static const size_t cores = std::thread::hardware_concurrency(); // chaque demande lit un fichier du système
    return detail::serialOnly ? 1 : std::max<size_t>(1, cores / detail::coresShare);
}

// Appelle fn(0) à fn(n - 1), chacun dans son fil
template <class F> void onThreads(int n, F fn)
{
    std::vector<std::thread> pool;
    for (int i = 1; i < n; ++i)
        pool.emplace_back([fn, i, colors = detail::frozenColors]() mutable {
            detail::frozenColors = colors;
            fn(i);
        });
    fn(0);
    for (std::thread& t : pool) t.join();
}

namespace detail {
// Fait work dans le fil appelant et dans count autres au plus, puis attend la fin de tous. Ces fils sont gardés d'un appel à
// l'autre : les lancer prenait plus de temps que bien des boucles, un dessin en compte des centaines. Un appel n'attend jamais
// leur disponibilité : work doit donc pouvoir se finir dans le seul fil appelant
void shareWork(size_t count, const std::function<void()>& work) noexcept;
}

// Appelle fn(i) pour i de 0 à n - 1, sur plusieurs fils d'exécution quand le travail le mérite.
// fn doit pouvoir tourner en parallèle pour des i différents.
template <class F> void parallelFor(size_t n, F fn)
{
    const std::atomic<bool>* const cancel = detail::cancelFlag;
    const auto stopped = [cancel] { return cancel && cancel->load(std::memory_order_relaxed); };
    const size_t threads = std::min(threadCount(), n / 2);
    if (threads < 2) {
        for (size_t i = 0; i < n && !stopped(); ++i) fn(i);
        cancellationPoint();
        return;
    }
    std::atomic<size_t> next{0};
    const auto work = [&] {
        for (size_t i = next++; i < n && !stopped(); i = next++) fn(i);
    };
    {
        // Le fil appelant travaille aussi ; une boucle imbriquée n'y lance rien tant que les autres fils tournent
        const CancelScope none(nullptr);
        detail::shareWork(threads - 1, work);
    }
    cancellationPoint();
}

// Deux boucles qui se suivent, dans les mêmes fils : les lancer coûte plus que bien des calculs. first(i) pour i de 0 à n1 - 1,
// puis between() dans le fil appelant, une fois tout fini, puis second(i) pour i de 0 à n2 - 1, sauf si between rend faux.
// spread : sinon, tout tourne dans le fil appelant. Aucune des trois ne doit lancer d'exception
template <class A, class M, class B> void parallelPhases(bool spread, size_t n1, A first, M between, size_t n2, B second)
{
    const size_t threads = spread ? std::min(threadCount(), std::max(n1, n2)) : 1;
    if (threads < 2) {
        for (size_t i = 0; i < n1; ++i) first(i);
        if (!between()) return;
        for (size_t i = 0; i < n2; ++i) second(i);
        return;
    }
    const auto waitUntil = [](auto done) {
        for (int spin = 0; !done(); ++spin)
            if (spin > 200) std::this_thread::yield();
    };
    std::atomic<size_t> next1{0}, done1{0}, next2{0};
    std::atomic<int> go{0}; // 1 : la seconde commence ; -1 : elle n'a pas lieu
    onThreads(static_cast<int>(threads), [&](int t) {
        for (size_t i = next1++; i < n1; i = next1++) {
            first(i);
            done1.fetch_add(1, std::memory_order_release);
        }
        if (t == 0) {
            waitUntil([&] { return done1.load(std::memory_order_acquire) == n1; });
            go.store(between() ? 1 : -1, std::memory_order_release);
        } else {
            waitUntil([&] { return go.load(std::memory_order_acquire) != 0; });
        }
        if (go.load(std::memory_order_acquire) < 0) return;
        for (size_t i = next2++; i < n2; i = next2++) second(i);
    });
}

// Les lignes 0 à rows - 1 d'un calcul de cells cases, par bandes : réparties quand le calcul est grand, à la suite sinon
// (lancer des fils coûterait plus que calculer)
template <class F> void parallelRows(int rows, size_t cells, F fn)
{
    constexpr int kBand = 16;
    if (rows <= 0) return;
    if (cells < 40000) {
        for (int y = 0; y < rows; ++y) fn(y);
        return;
    }
    parallelFor(static_cast<size_t>((rows + kBand - 1) / kBand), [&](size_t i) {
        const int from = static_cast<int>(i) * kBand;
        for (int y = from; y < std::min(from + kBand, rows); ++y) fn(y);
    });
}

} // namespace img
