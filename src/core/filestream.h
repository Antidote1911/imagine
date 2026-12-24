// Fichiers lus et écrits par morceaux : ce que partagent les PSD, le format .imagine, les TIFF, les PNG et les JPEG pour ne
// pas garder un très grand document plusieurs fois en mémoire. Le disque lui-même est ouvert par src/ui/filebands.h.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <span>
#include <vector>

namespace img {

// Fichier lu par morceaux, sans le garder en mémoire : read remplit out depuis l'octet at, faux en cas d'échec. Plusieurs
// fils peuvent l'appeler à la fois.
struct FileSource {
    uint64_t size = 0;
    std::function<bool(uint64_t at, std::span<uint8_t> out)> read;
};

// Fichier écrit de même, d'un seul fil : write pose des octets à la fin (at est alors la taille du fichier) ou sur des octets
// déjà écrits, resize raccourcit le fichier (ou l'allonge de zéros, là où c'est dit). Faux en cas d'échec : l'écriture s'arrête là.
struct FileSink {
    std::function<bool(uint64_t at, std::span<const uint8_t> bytes)> write;
    std::function<bool(uint64_t size)> resize;
};

// Les octets doivent vivre autant que la source
inline FileSource memorySource(std::span<const uint8_t> bytes)
{
    return {bytes.size(), [bytes](uint64_t at, std::span<uint8_t> out) {
                if (at > bytes.size() || out.size() > bytes.size() - at) return false;
                if (!out.empty()) std::memcpy(out.data(), bytes.data() + at, out.size());
                return true;
            }};
}
// Un puits qui remplit un tampon
inline FileSink memorySink(std::vector<uint8_t>& to)
{
    return {[&to](uint64_t at, std::span<const uint8_t> v) {
                const auto n = static_cast<size_t>(at);
                if (to.size() < n + v.size()) {
                    if (n + v.size() > to.capacity()) to.reserve(std::max(n + v.size(), to.capacity() + to.capacity() / 2));
                    if (n < to.size()) to.resize(n);
                    to.insert(to.end(), v.begin(), v.end());
                } else std::copy(v.begin(), v.end(), to.begin() + static_cast<std::ptrdiff_t>(n));
                return true;
            },
            [&to](uint64_t size) {
                to.resize(static_cast<size_t>(size));
                return true;
            }};
}

// Écrit à la suite dans un puits. Après un échec, plus rien ne part ; pos() continue de compter
class SinkWriter {
public:
    explicit SinkWriter(const FileSink& sink) : sink_(sink) {}
    bool ok() const { return ok_; }
    uint64_t pos() const { return pos_; }
    void put(std::span<const uint8_t> v)
    {
        if (ok_ && !v.empty()) ok_ = sink_.write(pos_, v);
        pos_ += v.size();
    }
    void patch(uint64_t at, std::span<const uint8_t> v)
    {
        if (ok_) ok_ = sink_.write(at, v);
    }
    // Un puits dont l'octet 0 est la position actuelle ; après y avoir écrit n octets : advance(n)
    FileSink rest()
    {
        return {[this, from = pos_](uint64_t at, std::span<const uint8_t> v) { return ok_ = ok_ && sink_.write(from + at, v); },
                [this, from = pos_](uint64_t size) { return sink_.resize(from + size); }};
    }
    void advance(uint64_t n) { pos_ += n; }

private:
    const FileSink& sink_;
    uint64_t pos_ = 0;
    bool ok_ = true;
};

} // namespace img
