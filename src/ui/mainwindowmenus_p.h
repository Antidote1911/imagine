// Entrées du catalogue et tables communes aux menus et à leurs commandes.
#pragma once

#include "mainwindow.h"
#include "i18n.h"

#include <span>
#include <tuple>
#include <utility>

namespace mainwindow {

// Arborescence des menus de Photoshop, en français et en anglais (tools/gen_menus.py).
struct MenuEntry {
    const char *pathFr, *labelFr, *shortcut, *id, *pathEn, *labelEn;
    // Commande sans ligne de menu (chemin précédé de « - ») : raccourcis seulement, comme dans PhotoCraft
    bool hidden() const { return pathEn[0] == '-'; }
    // Chemin (sans la marque « - ») et libellé dans la langue de l'interface
    QString path() const
    {
        const QString path = QString::fromUtf8((i18n::english() ? pathEn : pathFr) + (hidden() ? 1 : 0));
        if (!i18n::english() || i18n::language() == QLatin1String("en")) return path;
        QStringList parts = path.split(QLatin1Char('/'));
        // « / » sépare les menus : celui d'une traduction devient une barre semblable
        for (QString& part : parts) part = QString::fromUtf8(i18n::fromEnglish(part.toUtf8().constData())).replace(QLatin1Char('/'), QChar(0x2215));
        return parts.join(QLatin1Char('/'));
    }
    const char* label() const { return i18n::english() ? i18n::fromEnglish(labelEn) : labelFr; }
};

std::span<const MenuEntry> menusForRun(bool legacyUndo = false);
QString channelCommand(int slot, bool load);

inline constexpr const char* kFontPreviewIds[] = {"type.fontPreviewSize.off", "type.fontPreviewSize.small", "type.fontPreviewSize.medium", "type.fontPreviewSize.large",
                                           "type.fontPreviewSize.extraLarge", "type.fontPreviewSize.huge"};

// Texte › OpenType : commandes à bascule et fonction de chacune ; Chiffres : combinaisons de lnum, onum, pnum, tnum
using OT = img::TextContent::OpenType;
inline constexpr std::pair<const char*, uint32_t> kOpenTypeToggles[] = {
    {"type.openType.standardLigatures", OT::Liga},  {"type.openType.contextualAlternates", OT::Calt}, {"type.openType.discretionaryLigatures", OT::Dlig},
    {"type.openType.swash", OT::Swsh},              {"type.openType.oldstyle", OT::Onum},             {"type.openType.stylisticAlternates", OT::Salt},
    {"type.openType.titlingAlternates", OT::Titl},  {"type.openType.ornaments", OT::Ornm},            {"type.openType.ordinals", OT::Ordn},
    {"type.openType.fractions", OT::Frac},          {"type.openType.justificationAlternates", OT::Jalt},
};
// Lignes du japonais : Kana et Italiques romains, puis les trois formes japonaises (une au plus)
inline constexpr std::tuple<const char*, uint32_t, const char*> kJapaneseToggles[] = {{"type.openType.kana", OT::Hkna, "hkna"},
                                                                                {"type.openType.romanItalics", OT::Ital, "ital"}};
inline constexpr std::tuple<const char*, uint32_t, const char*> kJapaneseForms[] = {
    {"type.openType.japanese78", OT::Jp78, "jp78"}, {"type.openType.japaneseExpert", OT::Expt, "expt"}, {"type.openType.japaneseTraditional", OT::Trad, "trad"}};
inline constexpr uint32_t kNumeralMask = OT::Lnum | OT::Onum | OT::Pnum | OT::Tnum;
inline constexpr const char* kNumeralIds[9] = {"type.openType.numerals.default",          "type.openType.numerals.lining",
                                        "type.openType.numerals.oldstyle",         "type.openType.numerals.proportional",
                                        "type.openType.numerals.tabular",          "type.openType.numerals.proportionalLining",
                                        "type.openType.numerals.tabularLining",    "type.openType.numerals.proportionalOldstyle",
                                        "type.openType.numerals.tabularOldstyle"};
inline constexpr uint32_t kNumeralBits[9] = {0, OT::Lnum, OT::Onum, OT::Pnum, OT::Tnum, OT::Pnum | OT::Lnum, OT::Tnum | OT::Lnum, OT::Pnum | OT::Onum, OT::Tnum | OT::Onum};

struct FilterLayerCommand {
    const char* suffix;
    img::FilterLayer::Kind kind;
};
inline constexpr FilterLayerCommand filterLayers[] = {
    {"blur.blur", img::FilterLayer::Kind::Blur},
    {"blur.blurMore", img::FilterLayer::Kind::BlurMore},
    {"blur.gaussianBlur", img::FilterLayer::Kind::GaussianBlur},
    {"blur.boxBlur", img::FilterLayer::Kind::BoxBlur},
    {"blur.motionBlur", img::FilterLayer::Kind::MotionBlur},
    {"blur.surfaceBlur", img::FilterLayer::Kind::SurfaceBlur},
    {"sharpen.sharpen", img::FilterLayer::Kind::Sharpen},
    {"sharpen.sharpenMore", img::FilterLayer::Kind::SharpenMore},
    {"sharpen.sharpenEdges", img::FilterLayer::Kind::SharpenEdges},
    {"sharpen.unsharpMask", img::FilterLayer::Kind::UnsharpMask},
    {"sharpen.smartSharpen", img::FilterLayer::Kind::SmartSharpen},
    {"noise.addNoise", img::FilterLayer::Kind::AddNoise},
    {"noise.despeckle", img::FilterLayer::Kind::Despeckle},
    {"noise.median", img::FilterLayer::Kind::Median},
    {"noise.dustAndScratches", img::FilterLayer::Kind::DustAndScratches},
    {"pixelate.mosaic", img::FilterLayer::Kind::Mosaic},
    {"stylize.emboss", img::FilterLayer::Kind::Emboss},
    {"stylize.findEdges", img::FilterLayer::Kind::FindEdges},
    {"stylize.solarize", img::FilterLayer::Kind::Solarize},
    {"other.highPass", img::FilterLayer::Kind::HighPass},
    {"other.minimum", img::FilterLayer::Kind::Minimum},
    {"other.maximum", img::FilterLayer::Kind::Maximum},
    {"distort.displace", img::FilterLayer::Kind::Displace},
    {"pixelate.facet", img::FilterLayer::Kind::Facet},
    {"pixelate.fragment", img::FilterLayer::Kind::Fragment},
    {"pixelate.crystallize", img::FilterLayer::Kind::Crystallize},
    {"pixelate.mezzotint", img::FilterLayer::Kind::Mezzotint},
    {"stylize.diffuse", img::FilterLayer::Kind::Diffuse},
    {"stylize.traceContour", img::FilterLayer::Kind::TraceContour},
    {"stylize.wind", img::FilterLayer::Kind::Wind},
    {"other.hsbHsl", img::FilterLayer::Kind::HsbHsl},
    {"video.ntscColors", img::FilterLayer::Kind::NtscColors},
    {"blur.smartBlur", img::FilterLayer::Kind::SmartBlur},
    {"other.custom", img::FilterLayer::Kind::Custom},
    {"pixelate.colorHalftone", img::FilterLayer::Kind::ColorHalftone},
    {"pixelate.pointillize", img::FilterLayer::Kind::Pointillize},
    {"noise.reduceNoise", img::FilterLayer::Kind::ReduceNoise},
    {"stylize.oilPaint", img::FilterLayer::Kind::OilPaint},
    {"blur.lensBlur", img::FilterLayer::Kind::LensBlur},
};

// Les filtres que PhotoCraft applique à toutes les encres d'un document Multicouche en un seul état (#27246)
inline constexpr const char* kInkFilters[] = {"filter.blur.boxBlur", "filter.blur.gaussianBlur", "filter.blur.motionBlur", "filter.blur.radialBlur",
                                              "filter.blur.shapeBlur", "filter.blur.surfaceBlur", "filter.distort.displace", "filter.distort.pinch",
                                              "filter.distort.ripple", "filter.distort.shear", "filter.distort.spherize", "filter.distort.twirl",
                                              "filter.distort.wave", "filter.distort.zigZag",
                                              // PhotoCraft 0.26
                                              "filter.other.offset", "filter.other.maximum", "filter.other.minimum", "filter.pixelate.facet",
                                              "filter.pixelate.fragment", "filter.pixelate.mosaic", "filter.sharpen.unsharpMask", "filter.stylize.emboss",
                                              "filter.stylize.traceContour", "filter.noise.dustAndScratches", "filter.noise.median",
                                              "filter.stylize.wind"}; // #32467

// Calque › Style de calque : la commande de chaque effet
inline constexpr std::pair<const char*, img::FxKind> kStyleCommands[] = {
    {"layer.layerStyle.bevelEmboss", img::FxKind::BevelEmboss},         {"layer.layerStyle.stroke", img::FxKind::Stroke},
    {"layer.layerStyle.innerShadow", img::FxKind::InnerShadow},         {"layer.layerStyle.innerGlow", img::FxKind::InnerGlow},
    {"layer.layerStyle.satin", img::FxKind::Satin},                     {"layer.layerStyle.colorOverlay", img::FxKind::ColorOverlay},
    {"layer.layerStyle.gradientOverlay", img::FxKind::GradientOverlay}, {"layer.layerStyle.patternOverlay", img::FxKind::PatternOverlay},
    {"layer.layerStyle.outerGlow", img::FxKind::OuterGlow},             {"layer.layerStyle.dropShadow", img::FxKind::DropShadow}};

} // namespace mainwindow
