#include "tifflayers.h"
#include "psd/psd.h"
#include "psd/psdfile.h"
#include "translate.h"
#include <cstring>
#include <algorithm>

namespace img
{
namespace
{
using namespace psd;

// Les TIFF Intel de Photoshop inversent aussi les signatures et les longueurs des
// blocs. Les données comprimées et les plages de fusion restent dans leur ordre.
// Un bloc dont le contenu ne peut pas être converti ne doit pas devenir un faux calque.
struct Intel {
    std::span<uint8_t> data;
    bool big;
    size_t pos = 0;
    size_t left() const { return data.size() - pos; }
    void require(bool ok) const
    {
        if (!ok) throw PsdError("TIFF");
    }
    std::span<uint8_t> take(size_t n)
    {
        require(n <= left());
        auto bytes = data.subspan(pos, n);
        pos += n;
        return bytes;
    }
    uint64_t number(size_t n)
    {
        auto bytes = take(n);
        std::reverse(bytes.begin(), bytes.end());
        uint64_t v = 0;
        for (uint8_t byte : bytes)
            v = v * 256 + byte;
        return v;
    }
    std::string key()
    {
        auto bytes = take(4);
        std::reverse(bytes.begin(), bytes.end());
        return {bytes.begin(), bytes.end()};
    }
    int height()
    {
        auto y = int32_t(number(4));
        number(4);
        auto b = int32_t(number(4));
        number(4);
        require(b >= y && int64_t(b) - y <= kMaxSide);
        return b - y;
    }
    Intel part(bool wide = false)
    {
        const auto n = number(wide ? 8 : 4);
        require(n <= left());
        return {take(size_t(n)), big};
    }
    void blocks(bool layer = false)
    {
        while (left() >= 12) {
            auto sig = key(), id = key();
            require(sig == "8BIM" || sig == "8B64");
            auto body = part(big && longLength(id));
            if (!layer && (id == "Layr" || id == "Lr16" || id == "Lr32"))
                body.records();
            else if (id == "luni") {
                uint64_t n = body.number(4);
                body.require(n <= body.left() / 2);
                for (size_t i = 0; i < n; ++i)
                    body.number(2);
            } else if (id == "lsct" || id == "lsdk" || id == "lyid" || id == "lspf" || id == "lnsr" || id == "lyvr" || id == "clbl" || id == "infx" ||
                       id == "knko" || id == "iOpa" || id == "tsly" || id == "brst" || id == "fxrp") {
                if (id == "fxrp") {
                    body.number(8);
                    body.number(8);
                } else if (id != "clbl" && id != "infx" && id != "knko" && id != "iOpa" && id != "tsly")
                    while (body.left() >= 4)
                        body.number(4);
            } else if (id == "lclr") {
                while (body.left() >= 2)
                    body.number(2);
            } else if (!body.data.empty() && id != "Mtrn" && id != "Mt16" && id != "Mt32")
                throw PsdError("TIFF");
            const size_t align = layer ? 2 : 4;
            take((align - body.data.size() % align) % align);
        }
        require(left() < 4);
    }
    void records()
    {
        struct PlaneSize {
            int id;
            uint64_t n;
            int rows;
        };
        std::vector<PlaneSize> channels;
        int count = std::abs(int(int16_t(number(2))));
        require(size_t(count) <= left() / 34);
        for (int i = 0; i < count; ++i) {
            int rows = height(), n = int(number(2));
            require(n <= kMaxChannels);
            size_t base = channels.size();
            for (int j = 0; j < n; ++j)
                channels.push_back({int16_t(number(2)), number(big ? 8 : 4), rows});
            require(key() == "8BIM");
            key();
            take(4);
            auto ex = part();
            auto mask = ex.part();
            if (mask.left()) {
                const int maskRows = mask.height();
                mask.take(1);
                int flags = int(mask.number(1));
                if (flags & 16) {
                    int params = int(mask.number(1));
                    if (params & 1) mask.take(1);
                    if (params & 2) mask.number(8);
                    if (params & 4) mask.take(1);
                    if (params & 8) mask.number(8);
                }
                int real = maskRows;
                if (mask.left() >= 18) {
                    mask.take(2);
                    real = mask.height();
                }
                for (size_t j = base; j < channels.size(); ++j)
                    if (channels[j].id <= -2) channels[j].rows = channels[j].id == -2 ? maskRows : real;
            }
            ex.part();
            size_t name = size_t(ex.number(1));
            ex.take(name + (4 - (name + 1) % 4) % 4);
            ex.blocks(true);
        }
        for (const auto& ch : channels) {
            require(ch.n <= left());
            Intel plane{take(size_t(ch.n)), big};
            if (ch.n && plane.number(2) == 1)
                for (int i = 0; i < ch.rows; ++i)
                    plane.number(big ? 4 : 2);
        }
    }
};
} // namespace

bool restoreTiffLayers(const TiffLayers& layers, Document& flat, std::vector<std::string>& warnings, PsdReadOptions options)
{
    using namespace psd;
    if (layers.layers.empty()) return false;
    auto fallback = [&] {
        warnings.push_back(translate("core", "Les calques TIFF sont illisibles. Seule l’image fusionnée est ouverte."));
        return false;
    };
    try {
        View data(layers.layers);
        if (data.size() < 48 || data[35]) return fallback();
        const std::string_view header(reinterpret_cast<const char*>(data.data()), 35);
        const bool big = header == "Adobe Photoshop Document Data V0002";
        if (!big && header != "Adobe Photoshop Document Data Block") return fallback();
        data = data.subspan(36);
        const auto f = flat.color.format;
        const auto mode = f.mode == ColorMode::Cmyk ? Mode::Cmyk : f.mode == ColorMode::Lab ? Mode::Lab : f.colors() == 1 ? Mode::Gray : Mode::Rgb;
        // Réutiliser la lecture, les contrôles de taille et les ressources du PSD.
        // L’image fusionnée et les couches supplémentaires ont déjà été lues dans le TIFF.
        Writer w;
        w.tag("8BPS");
        w.u16(big ? 2 : 1);
        w.u32(0);
        w.u16(0);
        w.u16(uint16_t(f.colors()));
        w.u32(uint32_t(flat.height()));
        w.u32(uint32_t(flat.width()));
        w.u16(uint16_t(sampleBytes(f.sample) * 8));
        w.u16(uint16_t(mode));
        w.u32(0);
        w.length(layers.resources.size(), false);
        w.bytes(layers.resources);
        auto section = w.begin(big);
        w.length(0, big);
        w.u32(0);
        auto begin = w.out.size();
        w.bytes(data);
        if (!std::memcmp(data.data(), "MIB8", 4) || !std::memcmp(data.data(), "46B8", 4)) Intel{std::span(w.out).subspan(begin), big}.blocks();
        w.end(section, big);
        Document doc;
        std::string error;
        options.keepMerged = false;
        if (!readPsd(w.out, doc, error, &warnings, options)) return fallback();
        doc.resolution = flat.resolution;
        doc.channels = std::move(flat.channels);
        if (flat.color.profile) doc.color.setProfile(flat.color.profile);
        flat = std::move(doc);
        return true;
    } catch (const PsdError&) {
        return fallback();
    } catch (const std::bad_alloc&) {
        return fallback();
    }
}
} // namespace img
