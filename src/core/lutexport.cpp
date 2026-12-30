#include "lutexport.h"

#include "clarity.h"
#include "document.h"
#include "lutfile.h"
#include "translate.h"

#include <lcms2.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <memory>

namespace img {

// Calque visible qui ajoute du grain : ce bruit suit la position des pixels, pas leur couleur
static bool addsGrain(const Layer& l) { return l.visible && l.adjustment && l.adjustment->needsGrainSeed(); }

std::vector<std::string> lutGrainLayers(const Document& doc, LutScope scope)
{
    std::vector<std::string> out;
    for (int i = 0; i < doc.layerCount(); ++i)
        if (addsGrain(doc.layer(i)) && doc.shown(i) && (scope == LutScope::All || doc.isSelected(i))) out.push_back(doc.layer(i).name);
    return out;
}

std::vector<int> lutLayers(const Document& doc, LutScope scope)
{
    std::vector<int> out;
    for (int i = 0; i < doc.layerCount(); ++i) {
        if (scope == LutScope::Selected && !doc.isSelected(i)) continue;
        const Layer& l = doc.layer(i);
        if (addsGrain(l) && l.adjustment->kind == Adjustment::Kind::Grain) continue; // un développement RAW y garde ses couleurs
        if (l.visible && l.isAdjustment() && l.depth == 0) out.push_back(i);
        else if (scope == LutScope::Selected) return {};
    }
    return out;
}

bool lutReadsNeighbours(const Document& doc, LutScope scope)
{
    const auto reads = [&](int i) {
        const Layer& l = doc.layer(i);
        if (l.adjustment && l.adjustment->kind == Adjustment::Kind::CameraRaw) return l.adjustment->needsFullFrame();
        return l.adjustment && l.adjustment->kind == Adjustment::Kind::ClarityDehaze && (clarityReach(l.adjustment->clarity) > 0 || dehazeReadsImage(l.adjustment->dehaze));
    };
    if (scope == LutScope::All && doc.color.format.mode == ColorMode::Rgb) {
        for (int i = 0; i < doc.layerCount(); ++i)
            if (reads(i) && doc.shown(i)) return true;
        return false;
    }
    const std::vector<int> layers = lutLayers(doc, scope);
    return std::ranges::any_of(layers, reads);
}

std::string lutExportError(const Document& doc)
{
    const auto mode = doc.color.format.mode;
    if (mode != ColorMode::Rgb && mode != ColorMode::Lab && mode != ColorMode::Cmyk)
        return translate("core", "Seuls les modes RVB, Lab et CMJN permettent d’exporter des tables de correspondance des couleurs.");
    if (!doc.hasBackground()) return translate("core", "Ce document ne comporte pas d’arrière-plan.");
    if (std::ranges::none_of(doc.layers(), [](const Layer& l) { return l.isAdjustment(); }))
        return translate("core", "Ce document ne comporte pas de calque de réglage.");
    return {};
}

bool lutGridFits(const Document& doc, int n, LutScope scope)
{
    if (n < 2 || n > 256 || doc.width() <= 0 || doc.height() <= 0) return false;
    if (scope == LutScope::Selected || doc.color.format.mode != ColorMode::Rgb) return true;
    // Au plus 65 536 lignes à fusionner (#15045). Chaque ligne de vert prend autant de
    // passes que la colonne du document la plus chargée, même si plusieurs verts tombent au même y.
    return n * (1 + (n * n - 1) / doc.width()) <= 65536;
}

LutTable bakeLut(const Document& doc, int n, LutScope scope)
{
    if (!lutGridFits(doc, n, scope) || lutReadsNeighbours(doc, scope)) return {};
    const int columns = n * n;
    Document adjustments(columns, n);
    const bool full = scope == LutScope::All && doc.color.format.mode == ColorMode::Rgb;
    if (!full) {
        const auto layers = lutLayers(doc, scope);
        if (scope == LutScope::Selected && layers.empty()) return {};
        for (int i : layers) {
            Layer copy = doc.layer(i);
            copy.mask.reset();
            copy.vmask.reset();
            copy.clipped = false;
            const int index = adjustments.addLayer(copy.name);
            adjustments.layer(index) = std::move(copy);
        }
    }
    const auto& stack = full ? doc : adjustments;
    // PhotoCraft #13742 : chaque nœud lit le premier pixel de son bloc. Deux colonnes
    // au même x sont traitées successivement. La répartition est la même pour tous les verts.
    struct Column { int c, x; };
    std::vector<std::vector<Column>> passes;
    int previous = -1, pass = 0;
    for (int c = 0; c < columns; ++c) {
        const int x = static_cast<int>(int64_t(c) * stack.width() / columns);
        if (x != previous) pass = 0;
        previous = x;
        if (pass == static_cast<int>(passes.size())) passes.emplace_back();
        passes[pass++].push_back({c, x});
    }

    const float step = 1.f / (n - 1);
    const bool integer = doc.color.format.sample != SampleType::F32;
    LutTable table(size_t(columns) * n);
    std::vector<std::array<float, 4>> row(stack.width());
    for (int g = 0; g < n; ++g) {
        const int y = static_cast<int>(int64_t(g) * stack.height() / n);
        for (const auto& cells : passes) {
            std::fill(row.begin(), row.end(), std::array<float, 4>{});
            for (const auto [c, x] : cells) row[x] = {(c % n) * step, g * step, (c / n) * step, 1.f};
            compositeLutRow(stack, y, row);
            for (const auto [c, x] : cells) {
                auto& color = table[((c / n) * n + g) * n + c % n];
                for (int k = 0; k < 3; ++k) {
                    const float v = std::clamp(row[x][k], 0.f, 1.f);
                    color[k] = integer ? std::round(v * 32768.f) / 32768.f : v;
                }
            }
        }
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
    s = kThreeDl12BitHeader;
    s += '\n';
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
