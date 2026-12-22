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

// Appelle fn(i) pour i de 0 à n - 1, sur plusieurs fils d'exécution quand le travail le mérite.
// fn doit pouvoir tourner en parallèle pour des i différents.
template <class F> void parallelFor(size_t n, F fn)
{
    const std::atomic<bool>* const cancel = detail::cancelFlag;
    const auto stopped = [cancel] { return cancel && cancel->load(std::memory_order_relaxed); };
    const size_t threads = std::min<size_t>(std::max(1u, std::thread::hardware_concurrency()), n / 2);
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

} // namespace img
