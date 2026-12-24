// Un grand tableau dont chaque case est écrite avant d'être lue : sa mémoire n'est pas mise à zéro d'abord, sur un seul cœur.
#pragma once

#include <memory>
#include <new>
#include <utility>
#include <vector>

namespace img {

template <class T> struct Unwritten : std::allocator<T> {
    template <class U> struct rebind {
        using other = Unwritten<U>;
    };
    template <class U> void construct(U* p) { ::new (static_cast<void*>(p)) U; }
    template <class U, class... A> void construct(U* p, A&&... a) { ::new (static_cast<void*>(p)) U(std::forward<A>(a)...); }
};
template <class T> using Unzeroed = std::vector<T, Unwritten<T>>;

} // namespace img
