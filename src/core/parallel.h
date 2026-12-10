// Boucle répartie sur les cœurs du processeur.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <thread>
#include <vector>

namespace img {

// Appelle fn(i) pour i de 0 à n - 1, sur plusieurs fils d'exécution quand le travail le mérite.
// fn doit pouvoir tourner en parallèle pour des i différents.
template <class F> void parallelFor(size_t n, F fn)
{
    const size_t threads = std::min<size_t>(std::max(1u, std::thread::hardware_concurrency()), n / 2);
    if (threads < 2) {
        for (size_t i = 0; i < n; ++i) fn(i);
        return;
    }
    std::atomic<size_t> next{0};
    const auto work = [&] {
        for (size_t i = next++; i < n; i = next++) fn(i);
    };
    std::vector<std::thread> pool;
    pool.reserve(threads - 1);
    for (size_t t = 1; t < threads; ++t) pool.emplace_back(work);
    work(); // le fil appelant travaille aussi
    for (std::thread& t : pool) t.join();
}

} // namespace img
