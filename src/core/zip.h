// Archives ZIP (OpenRaster, Krita) : lecture des entrées stockées ou compressées (deflate), écriture avec l'entrée
// « mimetype » stockée en premier, comme OpenRaster, Krita et OpenDocument marquent leurs archives (PhotoCraft craft-zip).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace img {

class ZipReader {
public:
    static constexpr size_t kMaxEntries = 100000;
    // Rien si ce n'est pas une archive ZIP lisible (répertoire central introuvable ou abîmé)
    static std::optional<ZipReader> open(const std::vector<uint8_t>& bytes, std::string* error = nullptr);
    struct Entry {
        std::string name;
        uint16_t method = 0; // 0 : stockée, 8 : deflate
        uint64_t compressed = 0, size = 0;
        uint64_t local = 0; // position de l'en-tête local
        uint32_t crc = 0;
    };
    const std::vector<Entry>& entries() const { return entries_; }
    bool has(const std::string& name) const;
    // Le contenu d'une entrée, au plus maxSize octets ; rien si elle manque ; error si elle est abîmée
    std::optional<std::vector<uint8_t>> read(const std::string& name, size_t maxSize, std::string* error = nullptr) const;

private:
    const std::vector<uint8_t>* bytes_ = nullptr;
    std::vector<Entry> entries_;
};

// Le contenu de la première entrée quand c'est un fichier « mimetype » stocké de 256 octets au plus
std::optional<std::string> zipMimetype(const std::vector<uint8_t>& bytes);

class ZipWriter {
public:
    explicit ZipWriter(uint64_t most = 0xffffffff) : most_(most) {} // sans ZIP64, les positions tiennent sur 32 bits
    // store : sans compression (le mimetype, ou des PNG déjà compressés)
    void add(const std::string& name, const std::vector<uint8_t>& data, bool store = false);
    std::vector<uint8_t> finish(); // vide si l'archive dépasse most

private:
    struct Central {
        std::string name;
        uint16_t method;
        uint32_t crc, compressed, size, local;
    };
    uint64_t most_;
    bool full_ = false;
    std::vector<uint8_t> out_;
    std::vector<Central> central_;
};

} // namespace img
