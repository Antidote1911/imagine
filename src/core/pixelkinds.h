// Les deux formes de pixels des calculs de géométrie : RVBA 8 bits prémultiplié, ou valeurs exactes du document (encres, L, a,
// b, gris, 16 et 32 bits) en flottant prémultiplié, comme PhotoCraft les rééchantillonne. Le même calcul, écrit une fois,
// est instancié pour chacune ; withPixelKind choisit d'après la couleur du tampon.
#pragma once

#include "nativepixels.h"
#include "tilebuffer.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace img {

struct BytePixels {
    using T = uint8_t;
    using Sum = int;
    static constexpr int n = 4;

    void read(const TileBuffer& b, Rect r, T* out) const { b.readRect(r, out, static_cast<std::ptrdiff_t>(r.w) * 4); }
    void write(TileBuffer& b, Rect r, const T* in) const { b.writeRect(r, in, static_cast<std::ptrdiff_t>(r.w) * 4); }
    // Sans calcul sur les valeurs : déplacements, retournements, quarts de tour
    void copyFrom(const TileBuffer& b, Rect r, T* out) const { read(b, r, out); }
    void copyTo(TileBuffer& b, Rect r, const T* in) const { write(b, r, in); }

    static T toByte(float v) { return static_cast<T>(std::clamp(v + 0.5f, 0.0f, 255.0f)); }
    // Écrit un pixel prémultiplié : la couleur est celle d'avant l'écrêtage de l'alpha, que le bicubique peut dépasser
    void store(const float* acc, float coverage, T* o) const
    {
        const float a = acc[3] * coverage;
        if (a <= 0) {
            std::fill_n(o, 4, T{0});
            return;
        }
        const float al = std::min(a, 255.0f);
        o[3] = toByte(al);
        for (int k = 0; k < 3; ++k) o[k] = std::min(toByte(std::clamp(acc[k] / acc[3], 0.0f, 1.0f) * al), o[3]);
    }
    static T mean(Sum s, int count) { return static_cast<T>((s + count / 2) / count); }
};

template <int N> struct ExactPixels {
    using T = float;
    using Sum = float;
    static constexpr int n = N;
    const DocumentColor* c;

    void read(const TileBuffer& b, Rect r, T* out) const
    {
        readNative(b, *c, r, out);
        const size_t count = static_cast<size_t>(std::max(0, r.w)) * static_cast<size_t>(std::max(0, r.h));
        for (size_t i = 0; i < count; ++i, out += N)
            for (int k = 0; k < N - 1; ++k) out[k] *= out[N - 1];
    }
    void write(TileBuffer& b, Rect r, const T* in) const
    {
        const size_t count = static_cast<size_t>(std::max(0, r.w)) * static_cast<size_t>(std::max(0, r.h));
        std::vector<float> px(in, in + count * N);
        for (size_t i = 0; i < px.size(); i += N) {
            const float a = px[i + N - 1];
            for (size_t k = i; k < i + N - 1; ++k) px[k] = a > 1e-7f ? px[k] / a : 0.f;
        }
        writeNative(b, *c, r, px.data());
    }
    void copyFrom(const TileBuffer& b, Rect r, T* out) const { readNative(b, *c, r, out); }
    void copyTo(TileBuffer& b, Rect r, const T* in) const { writeNative(b, *c, r, in); }

    // Comme l'écriture d'une surface de PhotoCraft : la valeur droite arrondie aux niveaux du document, sans borne en 32 bits
    void store(const float* acc, float coverage, T* o) const
    {
        const float a = acc[N - 1] * coverage;
        if (!(a > 1e-7f)) {
            std::fill_n(o, N, 0.f);
            return;
        }
        const SampleType s = c->format.sample;
        const float q = s == SampleType::U8 ? 255.f : 65535.f, al = std::min(a, 1.f);
        o[N - 1] = s == SampleType::F32 ? al : std::round(al * q) / q;
        for (int k = 0; k < N - 1; ++k) {
            const float v = acc[k] / acc[N - 1];
            o[k] = (s == SampleType::F32 ? v : std::round(std::clamp(v, 0.f, 1.f) * q) / q) * o[N - 1];
        }
    }
    static T mean(Sum s, int count) { return s / static_cast<float>(count); }
};

template <class F> auto withPixelKind(const TileBuffer& b, F&& f)
{
    const DocumentColor* c = b.color().get();
    if (!c) return f(BytePixels{});
    switch (c->format.channels()) {
    case 2: return f(ExactPixels<2>{c});
    case 5: return f(ExactPixels<5>{c});
    default: return f(ExactPixels<4>{c});
    }
}

} // namespace img
