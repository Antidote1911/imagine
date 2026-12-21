#include "lutexport.h"

#include "document.h"

#include <lcms2.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <memory>

namespace img {

std::vector<int> lutLayers(const Document& doc)
{
    std::vector<int> out;
    for (int i = 0; i < doc.layerCount(); ++i) {
        const Layer& l = doc.layer(i);
        if (l.visible && l.isAdjustment() && l.depth == 0) out.push_back(i);
    }
    return out;
}

LutTable bakeLut(const Document& doc, int n)
{
    n = std::clamp(n, 2, 256);
    // La grille : colonne b·n + r, rangée g
    const int w = n * n, h = n;
    Document lattice(w, h);
    const int base = lattice.addLayer("Grille");
    std::vector<uint8_t> px(static_cast<size_t>(w) * h * 4);
    const auto level = [n](int i) { return static_cast<uint8_t>(std::lround(i * 255.0 / (n - 1))); };
    for (int g = 0; g < n; ++g)
        for (int b = 0; b < n; ++b)
            for (int r = 0; r < n; ++r) {
                uint8_t* p = &px[(static_cast<size_t>(g) * w + static_cast<size_t>(b) * n + r) * 4];
                p[0] = level(r);
                p[1] = level(g);
                p[2] = level(b);
                p[3] = 255;
            }
    lattice.layer(base).pixels.writeRect({0, 0, w, h}, px.data(), static_cast<std::ptrdiff_t>(w) * 4);
    for (int i : lutLayers(doc)) {
        Layer copy = doc.layer(i);
        copy.mask.reset(); // une table n'a pas de position : ni masque ni écrêtage
        copy.vmask.reset();
        copy.clipped = false;
        const int k = lattice.addLayer(copy.name);
        lattice.layer(k) = std::move(copy);
    }
    lattice.composite(lattice.bounds(), px.data(), static_cast<std::ptrdiff_t>(w) * 4);
    LutTable table;
    table.reserve(static_cast<size_t>(n) * n * n);
    for (int b = 0; b < n; ++b)
        for (int g = 0; g < n; ++g)
            for (int r = 0; r < n; ++r) {
                const uint8_t* p = &px[(static_cast<size_t>(g) * w + static_cast<size_t>(b) * n + r) * 4];
                table.push_back({p[0] / 255.0f, p[1] / 255.0f, p[2] / 255.0f});
            }
    return table;
}

namespace {
std::string quoted(const std::string& s)
{
    std::string out;
    for (char c : s) out += (c == '"' || static_cast<unsigned char>(c) < 0x20) ? '\'' : c;
    return out;
}

std::string textHeader(LutExportFormat format, int n, const LutMetadata& info)
{
    const std::string title = quoted(info.title), copyright = quoted(info.copyright);
    const auto side = std::to_string(n);
    std::string s;
    if (format == LutExportFormat::Csp) {
        s = "CSPLUTV100\n3D\n\nBEGIN METADATA\n";
        if (!title.empty()) s += "Title " + title + "\n";
        if (!copyright.empty()) s += "Copyright " + copyright + "\n";
        s += "END METADATA\n\n";
        // CineSpace attend une courbe d'entrée par composante avant la grille 3D.
        for (int i = 0; i < 3; ++i) s += "2\n0.0 1.0\n0.0 1.0\n";
        return s + "\n" + side + " " + side + " " + side + "\n";
    }
    if (format == LutExportFormat::Cube) {
        s = "TITLE \"" + title + "\"\n# Créé avec Imagine\n";
        if (!copyright.empty()) s += "# Copyright " + copyright + "\n";
        return s + "LUT_3D_SIZE " + side + "\nDOMAIN_MIN 0.0 0.0 0.0\nDOMAIN_MAX 1.0 1.0 1.0\n";
    }
    // 3DL Flame : sans directive Mesh (elle imposerait une arête de 2^k + 1).
    // Photoshop lit alors les sorties sur 12 bits même si le blanc reste sombre.
    s = "# 3DL - 12 bits (0-4095)\n";
    if (!title.empty()) s += "# " + title + "\n";
    if (!copyright.empty()) s += "# Copyright " + copyright + "\n";
    // Une rampe de trois valeurs serait lue comme un nœud RVB.
    if (n > 3)
        for (int i = 0; i < n; ++i) {
            s += std::to_string(std::lround(1023.0 * i / (n - 1)));
            s += i + 1 == n ? '\n' : ' ';
        }
    return s;
}
} // namespace

bool writeLut(LutExportFormat format, const LutTable& table, int n, const LutMetadata& info,
              const std::function<bool(std::string_view)>& write)
{
    if (!write || n < 2 || n > 256 || table.size() != size_t(n) * n * n) return false;
    const auto sample = [&](int r, int g, int b) { return table[(b * n + g) * n + r]; };
    if (format == LutExportFormat::Icc) {
        const auto bytes = lutLinkProfile(n, sample, &info);
        return !bytes.empty() && write({reinterpret_cast<const char*>(bytes.data()), bytes.size()});
    }

    std::string buffer = textHeader(format, n, info);
    const bool threeDl = format == LutExportFormat::ThreeDl;
    // 3DL : bleu le plus rapide. CUBE et CSP : rouge le plus rapide.
    for (int i = 0; i < n; ++i)
        for (int g = 0; g < n; ++g) {
            for (int j = 0; j < n; ++j) {
                const auto color = threeDl ? sample(i, g, j) : sample(j, g, i);
                for (int k = 0; k < 3; ++k) {
                    const float v = color[k];
                    if (!std::isfinite(v)) return false;
                    char buf[64];
                    const auto end = threeDl ? std::to_chars(buf, buf + sizeof buf, std::lround(std::clamp(v, 0.f, 1.f) * 4095))
                                             : std::to_chars(buf, buf + sizeof buf, v, std::chars_format::fixed, 6);
                    buffer.append(buf, end.ptr);
                    buffer += k == 2 ? '\n' : ' ';
                }
            }
            if (buffer.size() >= 65536) {
                if (!write(buffer)) return false;
                buffer.clear();
            }
        }
    return buffer.empty() || write(buffer);
}

std::string cubeText(const LutTable& table, int n, const std::string& title, const std::string& copyright)
{
    std::string text;
    if (!writeLut(LutExportFormat::Cube, table, n, {title, copyright}, [&](std::string_view block) {
            text.append(block);
            return true;
        })) return {};
    return text;
}

std::vector<uint8_t> lutLinkProfile(int n, const std::function<LutColor(int, int, int)>& sample, const LutMetadata* info)
{
    if (n < 2 || n > 255 || !sample) return {};
    // Little CMS fournit les coordonnées sur 16 bits, dans l'ordre de parcours de la grille ICC.
    struct Grid {
        int side;
        const std::function<LutColor(int, int, int)>& sample;
    } grid{n, sample};
    const auto fill = [](const cmsUInt16Number in[], cmsUInt16Number out[], void* ctx) -> cmsInt32Number {
        const auto& grid = *static_cast<const Grid*>(ctx);
        const auto node = [&](int v) { return (v * (grid.side - 1) + 32767) / 65535; };
        const auto color = grid.sample(node(in[0]), node(in[1]), node(in[2]));
        for (int i = 0; i < 3; ++i) {
            if (!std::isfinite(color[i])) return 0;
            out[i] = static_cast<cmsUInt16Number>(std::lround(std::clamp(color[i], 0.f, 1.f) * 65535));
        }
        return 1;
    };
    std::unique_ptr<void, decltype(&cmsCloseProfile)> profile(cmsCreateProfilePlaceholder(nullptr), &cmsCloseProfile);
    std::unique_ptr<cmsPipeline, decltype(&cmsPipelineFree)> pipe(cmsPipelineAlloc(nullptr, 3, 3), &cmsPipelineFree);
    if (!profile || !pipe) return {};
    // Les balises de texte du profil autonome v4 conservent les accents, y compris dans le copyright.
    cmsSetProfileVersion(profile.get(), info ? 4.3 : 2.1);
    cmsSetDeviceClass(profile.get(), cmsSigLinkClass);
    cmsSetColorSpace(profile.get(), cmsSigRgbData);
    cmsSetPCS(profile.get(), cmsSigRgbData);
    cmsSetHeaderRenderingIntent(profile.get(), INTENT_PERCEPTUAL);
    // En v4 la table doit être entourée de deux jeux de courbes identité (A et B).
    const auto identity = [&] {
        auto* curves = cmsStageAllocToneCurves(nullptr, 3, nullptr);
        return curves && cmsPipelineInsertStage(pipe.get(), cmsAT_END, curves);
    };
    if (info && !identity()) return {};
    auto* stage = cmsStageAllocCLut16bit(nullptr, static_cast<cmsUInt32Number>(n), 3, 3, nullptr);
    if (!stage || !cmsPipelineInsertStage(pipe.get(), cmsAT_END, stage)) return {};
    if (info && !identity()) return {};
    if (!cmsStageSampleCLut16bit(stage, fill, &grid, 0) || !cmsWriteTag(profile.get(), cmsSigAToB0Tag, pipe.get())) return {};
    const auto label = [&](cmsTagSignature tag, const std::string& value) {
        std::unique_ptr<cmsMLU, decltype(&cmsMLUfree)> text(cmsMLUalloc(nullptr, 1), &cmsMLUfree);
        return text && cmsMLUsetUTF8(text.get(), "en", "US", value.c_str()) && cmsWriteTag(profile.get(), tag, text.get());
    };
    if (!label(cmsSigProfileDescriptionTag, info && !info->title.empty() ? info->title : "Imagine 3D LUT")) return {};
    if (info) {
        if (!label(cmsSigCopyrightTag, info->copyright)) return {};
        // Un seul élément dans la séquence du profil de liaison : la table calculée par Imagine.
        std::unique_ptr<cmsSEQ, decltype(&cmsFreeProfileSequenceDescription)> seq(cmsAllocProfileSequenceDescription(nullptr, 1),
                                                                                 &cmsFreeProfileSequenceDescription);
        if (!seq) return {};
        auto& entry = seq->seq[0];
        entry.Manufacturer = cmsMLUalloc(nullptr, 1);
        entry.Model = cmsMLUalloc(nullptr, 1);
        if (!entry.Manufacturer || !entry.Model || !cmsMLUsetASCII(entry.Manufacturer, "en", "US", "Imagine") ||
            !cmsMLUsetASCII(entry.Model, "en", "US", "3D LUT") || !cmsWriteTag(profile.get(), cmsSigProfileSequenceDescTag, seq.get())) return {};
    }
    cmsUInt32Number size = 0;
    if (!cmsSaveProfileToMem(profile.get(), nullptr, &size) || !size) return {};
    std::vector<uint8_t> bytes(size);
    if (!cmsSaveProfileToMem(profile.get(), bytes.data(), &size)) return {};
    bytes.resize(size);
    return bytes;
}

} // namespace img
