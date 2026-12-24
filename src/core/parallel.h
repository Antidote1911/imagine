// Boucle répartie sur les cœurs du processeur.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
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

namespace detail {
inline thread_local bool serialOnly = false;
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

// Les fils d'une boucle répartie (un seul sous SerialScope)
inline size_t threadCount() { return detail::serialOnly ? 1 : std::max(1u, std::thread::hardware_concurrency()); }

// Appelle fn(0) à fn(n - 1), chacun dans son fil
template <class F> void onThreads(int n, F fn)
{
    std::vector<std::thread> pool;
    for (int i = 1; i < n; ++i) pool.emplace_back(fn, i);
    fn(0);
    for (std::thread& t : pool) t.join();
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
    std::vector<std::thread> pool;
    pool.reserve(threads - 1);
    for (size_t t = 1; t < threads; ++t) pool.emplace_back(work);
    {
        // Le fil appelant travaille aussi ; une boucle imbriquée n'y lance rien tant que les autres fils tournent
        const CancelScope none(nullptr);
        work();
    }
    for (std::thread& t : pool) t.join();
    cancellationPoint();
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
