#include "toolstate.h"

#include "colorpicker.h"

#include "patternpicker.h"

#include "core/layer.h"
#include "core/smartobject.h"
#include "core/shapes.h"
#include "core/psd/atn.h"
#include "i18n.h"
#include "preferences.h"
#include "textrender.h"
#include "shortcutsdialog.h"

#include <cmath>
#include <numbers>

#include <QCoreApplication>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QSettings>

#include <algorithm>
#include <utility>
#include <array>
#include <limits>

namespace {

// Noms du catalogue français de PhotoCraft. QT_TRANSLATE_NOOP en toutes lettres : lupdate ne suit pas une macro
const std::array kTools{
    ToolInfo{Tool::Move, QT_TRANSLATE_NOOP("Tools", "Outil Déplacement"), "move", 'V', true},
    ToolInfo{Tool::Artboard, QT_TRANSLATE_NOOP("Tools", "Outil Plan de travail"), "frame", 'V', true},
    ToolInfo{Tool::RectMarquee, QT_TRANSLATE_NOOP("Tools", "Outil Sélection rectangulaire"), "square-dashed", 'M', true},
    ToolInfo{Tool::EllipseMarquee, QT_TRANSLATE_NOOP("Tools", "Outil Sélection elliptique"), "ellipse-dashed", 'M', true},
    ToolInfo{Tool::SingleRowMarquee, QT_TRANSLATE_NOOP("Tools", "Outil Sélection de ligne unique"), "grip-horizontal", 0, true},
    ToolInfo{Tool::SingleColumnMarquee, QT_TRANSLATE_NOOP("Tools", "Outil Sélection de colonne unique"), "grip-vertical", 0, true},
    ToolInfo{Tool::Lasso, QT_TRANSLATE_NOOP("Tools", "Outil Lasso"), "lasso", 'L', true},
    ToolInfo{Tool::PolygonLasso, QT_TRANSLATE_NOOP("Tools", "Outil Lasso polygonal"), "lasso-polygon", 'L', true},
    ToolInfo{Tool::MagneticLasso, QT_TRANSLATE_NOOP("Tools", "Outil Lasso magnétique"), "magnet", 'L', true},
    ToolInfo{Tool::SelectionBrush, QT_TRANSLATE_NOOP("Tools", "Outil Pinceau de sélection"), "lasso-select", 'L', true},
    ToolInfo{Tool::ObjectSelection, QT_TRANSLATE_NOOP("Tools", "Outil Sélection d'objet"), "square-dashed-mouse-pointer", 'W', true},
    ToolInfo{Tool::QuickSelection, QT_TRANSLATE_NOOP("Tools", "Outil Sélection rapide"), "quick-selection", 'W', true},
    ToolInfo{Tool::MagicWand, QT_TRANSLATE_NOOP("Tools", "Outil Baguette magique"), "wand", 'W', true},
    ToolInfo{Tool::Crop, QT_TRANSLATE_NOOP("Tools", "Outil Recadrage"), "crop", 'C', true},
    ToolInfo{Tool::PerspectiveCrop, QT_TRANSLATE_NOOP("Tools", "Outil Recadrage perspective"), "ratio", 'C', true},
    ToolInfo{Tool::Slice, QT_TRANSLATE_NOOP("Tools", "Outil Tranche"), "slice", 'C', true},
    ToolInfo{Tool::SliceSelect, QT_TRANSLATE_NOOP("Tools", "Outil Sélection de tranche"), "slice-select", 'C', true},
    ToolInfo{Tool::Frame, QT_TRANSLATE_NOOP("Tools", "Outil Cadre"), "frame-image", 'K', true},
    ToolInfo{Tool::Eyedropper, QT_TRANSLATE_NOOP("Tools", "Outil Pipette"), "pipette", 'I', true},
    ToolInfo{Tool::ColorSampler, QT_TRANSLATE_NOOP("Tools", "Outil de prélèvement de couleur"), "crosshair", 'I', true},
    ToolInfo{Tool::Ruler, QT_TRANSLATE_NOOP("Tools", "Outil Règle"), "ruler", 'I', true},
    ToolInfo{Tool::Note, QT_TRANSLATE_NOOP("Tools", "Outil Note"), "sticky-note", 'I', true},
    ToolInfo{Tool::Count, QT_TRANSLATE_NOOP("Tools", "Outil Compteur"), "hash", 'I', true},
    ToolInfo{Tool::SpotHealing, QT_TRANSLATE_NOOP("Tools", "Outil Correcteur localisé"), "bandage", 'J', true},
    ToolInfo{Tool::Remove, QT_TRANSLATE_NOOP("Tools", "Outil Retirer"), "bandage-sparkle", 'J', true},
    ToolInfo{Tool::Healing, QT_TRANSLATE_NOOP("Tools", "Outil Pinceau correcteur"), "bandage", 'J', true},
    ToolInfo{Tool::Patch, QT_TRANSLATE_NOOP("Tools", "Outil Pièce"), "puzzle", 'J', true},
    ToolInfo{Tool::ContentAwareMove, QT_TRANSLATE_NOOP("Tools", "Outil Déplacement selon le contenu"), "move-diagonal", 'J', true},
    ToolInfo{Tool::RedEye, QT_TRANSLATE_NOOP("Tools", "Outil Yeux rouges"), "red-eye", 'J', true},
    ToolInfo{Tool::Brush, QT_TRANSLATE_NOOP("Tools", "Outil Pinceau"), "brush", 'B', true},
    ToolInfo{Tool::Pencil, QT_TRANSLATE_NOOP("Tools", "Outil Crayon"), "pencil", 'B', true},
    ToolInfo{Tool::ColorReplacement, QT_TRANSLATE_NOOP("Tools", "Outil Remplacement de couleur"), "palette", 'B', true},
    ToolInfo{Tool::MixerBrush, QT_TRANSLATE_NOOP("Tools", "Outil Pinceau mélangeur"), "paintbrush", 'B', true},
    ToolInfo{Tool::AdjustmentBrush, QT_TRANSLATE_NOOP("Tools", "Outil Pinceau de réglage"), "sliders-horizontal", 0, true},
    ToolInfo{Tool::CloneStamp, QT_TRANSLATE_NOOP("Tools", "Outil Tampon de clonage"), "stamp", 'S', true},
    ToolInfo{Tool::PatternStamp, QT_TRANSLATE_NOOP("Tools", "Outil Tampon de motif"), "grid-3x3", 'S', true},
    ToolInfo{Tool::HistoryBrush, QT_TRANSLATE_NOOP("Tools", "Outil Pinceau d'historique"), "history-brush", 'Y', true},
    ToolInfo{Tool::ArtHistoryBrush, QT_TRANSLATE_NOOP("Tools", "Outil Pinceau d'historique artistique"), "sparkles", 'Y', true},
    ToolInfo{Tool::Eraser, QT_TRANSLATE_NOOP("Tools", "Outil Gomme"), "eraser", 'E', true},
    ToolInfo{Tool::BackgroundEraser, QT_TRANSLATE_NOOP("Tools", "Outil Gomme d'arrière-plan"), "eraser-background", 'E', true},
    ToolInfo{Tool::MagicEraser, QT_TRANSLATE_NOOP("Tools", "Outil Gomme magique"), "eraser-magic", 'E', true},
    ToolInfo{Tool::Gradient, QT_TRANSLATE_NOOP("Tools", "Outil Dégradé"), "gradient", 'G', true},
    ToolInfo{Tool::PaintBucket, QT_TRANSLATE_NOOP("Tools", "Outil Pot de peinture"), "paint-bucket", 'G', true},
    ToolInfo{Tool::OutlineFill, QT_TRANSLATE_NOOP("Tools", "Outil Remplissage de contour"), "outline-fill", 'G', true},
    ToolInfo{Tool::Blur, QT_TRANSLATE_NOOP("Tools", "Outil Flou"), "droplet", 0, true},
    ToolInfo{Tool::Sharpen, QT_TRANSLATE_NOOP("Tools", "Outil Netteté"), "triangle", 0, true},
    ToolInfo{Tool::Smudge, QT_TRANSLATE_NOOP("Tools", "Outil Doigt"), "pointer", 0, true},
    ToolInfo{Tool::Dodge, QT_TRANSLATE_NOOP("Tools", "Outil Éclaircir"), "sun", 'O', true},
    ToolInfo{Tool::Burn, QT_TRANSLATE_NOOP("Tools", "Outil Assombrir"), "flame", 'O', true},
    ToolInfo{Tool::Sponge, QT_TRANSLATE_NOOP("Tools", "Outil Éponge"), "droplets", 'O', true},
    ToolInfo{Tool::Pen, QT_TRANSLATE_NOOP("Tools", "Outil Plume"), "pen-tool", 'P', true},
    ToolInfo{Tool::FreeformPen, QT_TRANSLATE_NOOP("Tools", "Outil Plume libre"), "pen-line", 'P', true},
    ToolInfo{Tool::CurvaturePen, QT_TRANSLATE_NOOP("Tools", "Outil Plume de courbure"), "spline", 'P', true},
    ToolInfo{Tool::AddAnchorPoint, QT_TRANSLATE_NOOP("Tools", "Outil Ajout de point d'ancrage"), "plus", 0, true},
    ToolInfo{Tool::DeleteAnchorPoint, QT_TRANSLATE_NOOP("Tools", "Outil Suppression de point d'ancrage"), "minus", 0, true},
    ToolInfo{Tool::ConvertPoint, QT_TRANSLATE_NOOP("Tools", "Outil Conversion de point"), "chevron-up", 0, true},
    ToolInfo{Tool::Type, QT_TRANSLATE_NOOP("Tools", "Outil Texte horizontal"), "type", 'T', true},
    ToolInfo{Tool::VerticalType, QT_TRANSLATE_NOOP("Tools", "Outil Texte vertical"), "type-vertical", 'T', true},
    ToolInfo{Tool::VerticalTypeMask, QT_TRANSLATE_NOOP("Tools", "Outil Masque de texte vertical"), "type-mask-vertical", 'T', true},
    ToolInfo{Tool::HorizontalTypeMask, QT_TRANSLATE_NOOP("Tools", "Outil Masque de texte horizontal"), "type-mask", 'T', true},
    ToolInfo{Tool::PathSelection, QT_TRANSLATE_NOOP("Tools", "Outil Sélection de tracé"), "mouse-pointer-2", 'A', true},
    ToolInfo{Tool::DirectSelection, QT_TRANSLATE_NOOP("Tools", "Outil Sélection directe"), "mouse-pointer", 'A', true},
    ToolInfo{Tool::Rectangle, QT_TRANSLATE_NOOP("Tools", "Outil Rectangle"), "square", 'U', true},
    ToolInfo{Tool::EllipseShape, QT_TRANSLATE_NOOP("Tools", "Outil Ellipse"), "circle", 'U', true},
    ToolInfo{Tool::Triangle, QT_TRANSLATE_NOOP("Tools", "Outil Triangle"), "triangle", 'U', true},
    ToolInfo{Tool::Polygon, QT_TRANSLATE_NOOP("Tools", "Outil Polygone"), "hexagon", 'U', true},
    ToolInfo{Tool::Star, QT_TRANSLATE_NOOP("Tools", "Outil Étoile"), "star", 'U', true},
    ToolInfo{Tool::Line, QT_TRANSLATE_NOOP("Tools", "Outil Trait"), "slash", 'U', true},
    ToolInfo{Tool::CustomShape, QT_TRANSLATE_NOOP("Tools", "Outil Forme personnalisée"), "shapes", 'U', true},
    ToolInfo{Tool::Hand, QT_TRANSLATE_NOOP("Tools", "Outil Main"), "hand", 'H', true},
    ToolInfo{Tool::RotateView, QT_TRANSLATE_NOOP("Tools", "Outil Rotation de la vue"), "rotate-cw", 'R', true},
    ToolInfo{Tool::Zoom, QT_TRANSLATE_NOOP("Tools", "Outil Zoom"), "search", 'Z', true},
};

} // namespace

const ToolInfo& toolInfo(Tool tool)
{
    return *std::find_if(kTools.begin(), kTools.end(), [tool](const ToolInfo& i) { return i.tool == tool; });
}

const std::vector<AdjustmentBrushEntry>& adjustmentBrushEntries()
{
    using K = img::Adjustment::Kind;
    static const std::vector<AdjustmentBrushEntry> entries = {
        {QT_TRANSLATE_NOOP("Tools", "Lumière"), K::Light},
        {QT_TRANSLATE_NOOP("Tools", "Couleur et vibrance"), K::Vibrance},
        {QT_TRANSLATE_NOOP("Tools", "Clarté et correction du voile"), K::ClarityDehaze},
        {QT_TRANSLATE_NOOP("Tools", "Grain"), K::Grain, true},
        {QT_TRANSLATE_NOOP("Tools", "Niveaux"), K::Levels},
        {QT_TRANSLATE_NOOP("Tools", "Courbes"), K::Curves},
        {QT_TRANSLATE_NOOP("Tools", "Exposition"), K::Exposure, true},
        {QT_TRANSLATE_NOOP("Tools", "Teinte/Saturation"), K::HueSaturation},
        {QT_TRANSLATE_NOOP("Tools", "Balance des couleurs"), K::ColorBalance},
        {QT_TRANSLATE_NOOP("Tools", "Noir et blanc"), K::BlackWhite},
        {QT_TRANSLATE_NOOP("Tools", "Filtre photo"), K::PhotoFilter},
        {QT_TRANSLATE_NOOP("Tools", "Mélangeur de couches"), K::ChannelMixer},
        {QT_TRANSLATE_NOOP("Tools", "Correspondance de couleurs"), K::ColorLookup},
        {QT_TRANSLATE_NOOP("Tools", "Correction sélective"), K::SelectiveColor, true},
        {QT_TRANSLATE_NOOP("Tools", "Négatif"), K::Invert},
        {QT_TRANSLATE_NOOP("Tools", "Isohélie"), K::Posterize},
        {QT_TRANSLATE_NOOP("Tools", "Seuil"), K::Threshold},
        {QT_TRANSLATE_NOOP("Tools", "Courbe de transfert de dégradé"), K::GradientMap},
    };
    return entries;
}

img::Adjustment::Kind heldAdjustment(img::Adjustment::Kind kind, const img::PixelFormat& f)
{
    using K = img::Adjustment::Kind;
    using enum img::ColorMode;
    const bool classic = f.mode == Grayscale || f.mode == Cmyk || f.mode == Lab || (f.mode == Rgb && f.sample == img::SampleType::F32);
    return kind == K::Light && classic ? K::BrightnessContrast : kind;
}

img::Adjustment adjustmentBrushLayer(const AdjustmentBrushEntry& entry, const img::PixelFormat& f)
{
    return img::adjustmentBrushStart(heldAdjustment(*entry.kind, f));
}

bool adjustmentBrushPaints(const AdjustmentBrushEntry& entry, const img::Layer* active)
{
    using K = img::Adjustment::Kind;
    if (!active || !active->adjustment || !active->mask) return false;
    const K kind = active->adjustment->kind;
    return kind == *entry.kind || (*entry.kind == K::Light && kind == K::BrightnessContrast);
}

bool adjustmentBrushNeedsMask(const AdjustmentBrushEntry& entry, const img::Layer* active)
{
    using K = img::Adjustment::Kind;
    if (!active || !active->adjustment || active->mask) return false;
    const K kind = active->adjustment->kind;
    return kind == *entry.kind || (*entry.kind == K::Light && kind == K::BrightnessContrast);
}

int adjustmentBrushEntryOf(img::Adjustment::Kind kind)
{
    if (kind == img::Adjustment::Kind::BrightnessContrast) kind = img::Adjustment::Kind::Light;
    const auto& e = adjustmentBrushEntries();
    for (size_t i = 0; i < e.size(); ++i)
        if (e[i].kind == kind) return static_cast<int>(i);
    return -1;
}

bool adjustmentBrushOffered(const AdjustmentBrushEntry& entry, const img::PixelFormat& f)
{
    using K = img::Adjustment::Kind;
    using enum img::ColorMode;
    if (!entry.kind) return false;
    const K kind = *entry.kind;
    const bool real = f.sample == img::SampleType::F32;
    if (kind == K::Vibrance && ((f.mode == Rgb && real) || f.mode == Grayscale || f.mode == Cmyk || f.mode == Lab)) return false;
    // Clarté et correction du voile et Grain : RVB 8 et 16 bits seulement (PhotoCraft #25442) ; en Couleurs indexées, où le
    // trait est refusé, les entrées restent celles du RVB
    if ((kind == K::ClarityDehaze || kind == K::Grain) && (real || (f.mode != Rgb && f.mode != Indexed))) return false;
    if (real && (kind == K::Invert || kind == K::Posterize || kind == K::Threshold || kind == K::GradientMap)) return false;
    switch (f.mode) {
    case Grayscale:
        return kind != K::HueSaturation && kind != K::ColorBalance && kind != K::BlackWhite && kind != K::PhotoFilter &&
               kind != K::ChannelMixer && kind != K::ColorLookup && kind != K::SelectiveColor;
    case Cmyk: return kind != K::Exposure && kind != K::BlackWhite;
    case Lab: return kind != K::Exposure && kind != K::BlackWhite && kind != K::ChannelMixer && kind != K::SelectiveColor;
    default: return true;
    }
}

bool adjustmentBrushUnavailable(const AdjustmentBrushEntry& entry, const img::PixelFormat& f)
{
    using K = img::Adjustment::Kind;
    if (!entry.kind || adjustmentBrushOffered(entry, f)) return false;
    if (f.mode == img::ColorMode::Grayscale) return *entry.kind == K::Vibrance || *entry.kind == K::Grain;
    return *entry.kind == K::Vibrance && (f.mode == img::ColorMode::Lab || (f.mode == img::ColorMode::Rgb && f.sample == img::SampleType::F32));
}

int adjustmentBrushEntryIn(int entry, const img::PixelFormat& f)
{
    const auto& e = adjustmentBrushEntries();
    if (entry >= 0 && entry < static_cast<int>(e.size()) && adjustmentBrushOffered(e[static_cast<size_t>(entry)], f)) return entry;
    for (size_t i = 0; i < e.size(); ++i)
        if (adjustmentBrushOffered(e[i], f)) return static_cast<int>(i);
    return entry;
}

bool followAdjustmentLayer(ToolState& tools, const img::Layer* active, const img::PixelFormat& format)
{
    const uint64_t uid = active ? active->uid : 0;
    auto& ab = tools.adjustmentBrush;
    bool changed = false;
    if (ab.followed != uid) {
        ab.followed = uid;
        const int entry = active && active->adjustment ? adjustmentBrushEntryOf(active->adjustment->kind) : -1;
        changed = entry >= 0 && entry != ab.entry;
        if (changed) ab.entry = entry;
    }
    // Soustraire ne vaut que sur le masque d'un calque de réglage : un trait qui en crée un ajoute (PhotoCraft #31618)
    if (ab.subtract && !adjustmentBrushInto(tools, active, format)) {
        ab.subtract = false;
        changed = true;
    }
    return changed;
}

bool adjustmentBrushInto(const ToolState& tools, const img::Layer* active, const img::PixelFormat& format)
{
    const int used = adjustmentBrushEntryIn(tools.adjustmentBrush.entry, format);
    return used >= 0 && used < static_cast<int>(adjustmentBrushEntries().size()) && adjustmentBrushEntries()[static_cast<size_t>(used)].kind &&
           adjustmentBrushPaints(adjustmentBrushEntries()[static_cast<size_t>(used)], active) && !active->mask->dynamic;
}

bool adjustmentBrushMode(ToolState& tools, bool subtract, const img::Layer* active, const img::PixelFormat& format)
{
    if (tools.tool != Tool::AdjustmentBrush || tools.colorPair != ToolState::ColorPair::Mask || !adjustmentBrushInto(tools, active, format)) return false;
    auto& ab = tools.adjustmentBrush;
    ab.subtract = subtract;
    ab.ownColor = false;
    ab.seen = tools.foreground = subtract ? Qt::black : Qt::white;
    tools.background = subtract ? Qt::white : Qt::black;
    return true;
}

void ToolState::takeStampPattern(const std::string& key)
{
    const img::Pattern* found = nullptr;
    for (const img::PatternGroup& g : PatternLibrary::instance().groups())
        for (const img::Pattern& p : g.items)
            if (!found && p.id == key) found = &p;
    if (!found) found = PatternLibrary::instance().find(key);
    if (found) patternStampPattern = *found;
}

void ToolState::setPairColors(ColorPair pair, const Colors& colors)
{
    if (pair != colorPair) {
        asideColors[static_cast<size_t>(pair)] = colors;
        return;
    }
    foreground = colors[0];
    background = colors[1];
}

void ToolState::noteRecentBrush()
{
    if (!hasBrushPreset() || brushPreset().empty()) return;
    const RecentBrush now{brushPreset(), brushPresetRank(tool), tool, activeBrush().size};
    auto& list = holdRecentBrushes ? waitingBrushes : recentBrushes;
    std::erase_if(list, [&](const RecentBrush& r) { return r.tool == now.tool && r.name == now.name && r.rank == now.rank; });
    list.insert(holdRecentBrushes ? list.end() : list.begin(), now);
    if (!holdRecentBrushes && list.size() > kRecentBrushes) list.resize(kRecentBrushes);
}

void ToolState::releaseRecentBrushes()
{
    holdRecentBrushes = false;
    for (const RecentBrush& r : std::exchange(waitingBrushes, {})) {
        std::erase_if(recentBrushes, [&](const RecentBrush& o) { return r.tool == o.tool && r.name == o.name && r.rank == o.rank; });
        recentBrushes.insert(recentBrushes.begin(), r);
    }
    if (recentBrushes.size() > kRecentBrushes) recentBrushes.resize(kRecentBrushes);
}

std::optional<ToolState::PickedValues> ToolState::PickedValues::of(const ColorPickerDialog& picker)
{
    if (const auto inks = picker.pickedInks()) return PickedValues{picker.color(), img::ColorMode::Cmyk, *inks};
    if (const auto lab = picker.pickedLab()) return PickedValues{picker.color(), img::ColorMode::Lab, {(*lab)[0] / 100, ((*lab)[1] + 128) / 255, ((*lab)[2] + 128) / 255}};
    return std::nullopt;
}

void ToolState::PickedValues::showIn(ColorPickerDialog& picker) const
{
    if (mode == img::ColorMode::Cmyk) picker.setPickedInks(v);
    else picker.setPickedLab({v[0] * 100, v[1] * 255 - 128, v[2] * 255 - 128});
}

std::optional<std::array<float, 4>> ToolState::pickedValues(bool ofBackground, img::ColorMode mode) const
{
    const std::optional<PickedValues>& p = picks[ofBackground ? 1 : 0];
    return p && p->mode == mode && p->shown == (ofBackground ? background : foreground) ? std::optional(p->v) : std::nullopt;
}

void ToolState::swapColors()
{
    std::swap(foreground, background);
    std::swap(picks[0], picks[1]);
}

bool ToolState::showColorPair(ColorPair pair)
{
    if (pair == colorPair) return false;
    asidePicks[static_cast<size_t>(colorPair)] = picks;
    picks = asidePicks[static_cast<size_t>(pair)];
    asideColors[static_cast<size_t>(colorPair)] = {foreground, background};
    colorPair = pair;
    foreground = asideColors[static_cast<size_t>(pair)][0];
    background = asideColors[static_cast<size_t>(pair)][1];
    return true;
}

void ToolState::resetColors()
{
    const bool mask = colorPair == ColorPair::Mask;
    foreground = mask ? Qt::white : Qt::black;
    background = mask ? Qt::black : Qt::white;
    picks = {};
}

void adjustmentBrushColor(ToolState& tools, const img::Layer* active)
{
    auto& ab = tools.adjustmentBrush;
    if (ab.seen == tools.foreground) return;
    ab.seen = tools.foreground;
    if (tools.tool != Tool::AdjustmentBrush) return;
    const bool onMask = ab.entry >= 0 && ab.entry < static_cast<int>(adjustmentBrushEntries().size()) &&
                        adjustmentBrushPaints(adjustmentBrushEntries()[static_cast<size_t>(ab.entry)], active);
    const bool black = tools.foreground == QColor(Qt::black), white = tools.foreground == QColor(Qt::white);
    ab.ownColor = onMask && !black && !white;
    if (onMask) ab.subtract = black;
}

namespace {
QStringList defaultToolKeys(Tool tool)
{
    const char key = toolInfo(tool).key;
    return key ? QStringList{QString(QLatin1Char(key))} : QStringList{};
}

QStringList validToolKeys(const QStringList& letters)
{
    QStringList result;
    for (const auto& letter : letters) {
        if (letter.size() != 1 || letter.front() < u'A' || letter.front() > u'Z' || result.contains(letter)) continue;
        if (!fixedLetterCommand(letter.front().toLatin1()).isEmpty()) continue;
        result << letter;
        if (result.size() > maxShortcutAlternates) break;
    }
    return result;
}

std::map<Tool, QStringList>& ownKeys()
{
    static auto keys = [] {
        std::map<Tool, QStringList> out;
        const QVariantMap saved = QSettings().value(QStringLiteral("toolbar/letters")).toMap();
        for (const ToolInfo& i : kTools)
            if (const auto it = saved.constFind(QString::number(static_cast<int>(i.tool))); it != saved.constEnd()) {
                // Anciennes préférences et fichiers .tbr, une lettre seule ou une chaîne vide.
                out[i.tool] = validToolKeys(it->toStringList());
            }
        return out;
    }();
    return keys;
}
} // namespace

QStringList toolBindings(Tool tool)
{
    const auto& keys = ownKeys();
    const auto it = keys.find(tool);
    return it == keys.end() ? defaultToolKeys(tool) : it->second;
}

bool defaultToolLetter(char key)
{
    return std::ranges::any_of(kTools, [&](const ToolInfo& i) { return i.done && i.key == key && toolBindings(i.tool) == defaultToolKeys(i.tool); });
}

char toolKey(Tool tool)
{
    const auto list = toolBindings(tool);
    return list.isEmpty() ? 0 : list.front().front().toLatin1();
}

void setToolBindings(const std::map<Tool, QStringList>& changes)
{
    auto& keys = ownKeys();
    for (const auto& [tool, list] : changes) {
        const auto letters = validToolKeys(list);
        if (letters == defaultToolKeys(tool)) keys.erase(tool);
        else keys[tool] = letters;
    }
    QVariantMap saved;
    for (const auto& [tool, letters] : keys) {
        const auto id = QString::number(static_cast<int>(tool));
        if (letters.size() <= 1) saved.insert(id, letters.value(0));
        else saved.insert(id, letters);
    }
    QSettings s;
    if (saved.isEmpty()) s.remove(QStringLiteral("toolbar/letters"));
    else s.setValue(QStringLiteral("toolbar/letters"), saved);
}

void setToolKeys(const std::map<Tool, char>& changes)
{
    // Personnaliser la barre d'outils ne modifie que la première lettre. Une ligne
    // laissée sans raccourci efface toutes les lettres de l'outil.
    std::map<Tool, QStringList> bindings;
    for (const auto& [tool, key] : changes) {
        auto& list = bindings[tool];
        if (!key) continue;
        list = toolBindings(tool).mid(1);
        list.prepend(QString(QLatin1Char(key)));
    }
    setToolBindings(bindings);
}

QString fixedLetterCommand(char key)
{
    if (key == 'D') return QCoreApplication::translate("Tools", "Couleurs par défaut");
    if (key == 'X') return QCoreApplication::translate("Tools", "Permuter les couleurs");
    if (key == 'F') return QCoreApplication::translate("Tools", "Mode d'affichage");
    return {};
}

namespace {
constexpr std::pair<Tool, const char*> kFileKeys[] = {
    {Tool::Move, "arwT"}, {Tool::Artboard, "ArtT"}, {Tool::RectMarquee, "rgmt"}, {Tool::EllipseMarquee, "elmt"},
    {Tool::SingleRowMarquee, "srmt"}, {Tool::SingleColumnMarquee, "scmt"}, {Tool::Lasso, "laso"},
    {Tool::PolygonLasso, "pgon"}, {Tool::MagneticLasso, "mlas"}, {Tool::SelectionBrush, "slbr"},
    {Tool::ObjectSelection, "mgla"}, {Tool::QuickSelection, "qksl"}, {Tool::MagicWand, "wand"},
    {Tool::Crop, "crop"}, {Tool::PerspectiveCrop, "pcrp"}, {Tool::Slice, "SlcT"}, {Tool::SliceSelect, "SlST"},
    {Tool::Frame, "FpoT"}, {Tool::Eyedropper, "eyed"}, {Tool::ColorSampler, "cols"}, {Tool::Ruler, "meaT"},
    {Tool::Note, "TxtA"}, {Tool::Count, "coun"}, {Tool::SpotHealing, "sphB"}, {Tool::Remove, "caft"},
    {Tool::Healing, "stmm"}, {Tool::Patch, "ptch"}, {Tool::ContentAwareMove, "rcmp"}, {Tool::RedEye, "rdey"},
    {Tool::Brush, "pntb"}, {Tool::Pencil, "penc"}, {Tool::ColorReplacement, "crbt"}, {Tool::MixerBrush, "wetb"},
    {Tool::AdjustmentBrush, "adjb"}, {Tool::CloneStamp, "stam"}, {Tool::PatternStamp, "stmp"},
    {Tool::HistoryBrush, "hstB"}, {Tool::ArtHistoryBrush, "ahbt"}, {Tool::Eraser, "eras"},
    {Tool::BackgroundEraser, "sera"}, {Tool::MagicEraser, "mera"}, {Tool::Gradient, "bndT"},
    {Tool::PaintBucket, "buck"}, {Tool::OutlineFill, "OtFl"}, {Tool::Blur, "blur"}, {Tool::Sharpen, "shar"}, {Tool::Smudge, "smud"},
    {Tool::Dodge, "dodg"}, {Tool::Burn, "burn"}, {Tool::Sponge, "dsat"}, {Tool::Pen, "penT"},
    {Tool::FreeformPen, "mpen"}, {Tool::CurvaturePen, "cpen"}, {Tool::AddAnchorPoint, "aknt"},
    {Tool::DeleteAnchorPoint, "dknt"}, {Tool::ConvertPoint, "cknt"}, {Tool::Type, "txBx"},
    {Tool::VerticalType, "txBV"}, {Tool::VerticalTypeMask, "vtyS"}, {Tool::HorizontalTypeMask, "typS"},
    {Tool::PathSelection, "pcsT"}, {Tool::DirectSelection, "ptha"}, {Tool::Rectangle, "Rect"},
    {Tool::EllipseShape, "Elps"}, {Tool::Triangle, "TrSh"}, {Tool::Polygon, "Poly"}, {Tool::Star, "Star"},
    {Tool::Line, "linT"}, {Tool::CustomShape, "CuSh"}, {Tool::Hand, "hand"}, {Tool::RotateView, "rott"},
    {Tool::Zoom, "zoom"},
};
} // namespace

const char* toolFileKey(Tool tool)
{
    for (const auto& [t, key] : kFileKeys)
        if (t == tool) return key;
    return "";
}

std::optional<Tool> toolOfFileKey(const std::string& key)
{
    for (const auto& [t, k] : kFileKeys)
        if (key == k) return t;
    return std::nullopt;
}

QString toolName(Tool tool)
{
    return QCoreApplication::translate("Tools", toolInfo(tool).name);
}

// « Outil Pinceau » ou « Brush Tool » : le mot « outil » est devant ou derrière selon la langue
QString toolShortName(Tool tool)
{
    QString name = toolName(tool);
    if (name.startsWith(QLatin1String("Outil "))) name.remove(0, 6);
    else if (name.endsWith(QLatin1String(" Tool"))) name.chop(5);
    if (!name.isEmpty()) name[0] = name[0].toUpper();
    return name;
}

const std::vector<std::vector<Tool>>& toolGroups()
{
    using enum Tool;
    static const std::vector<std::vector<Tool>> groups{
        {Move, Artboard},
        {RectMarquee, EllipseMarquee, SingleRowMarquee, SingleColumnMarquee},
        {SelectionBrush, Lasso, PolygonLasso, MagneticLasso},
        {ObjectSelection, QuickSelection, MagicWand},
        {Crop, PerspectiveCrop, Slice, SliceSelect},
        {Frame},
        {Eyedropper, ColorSampler, Ruler, Note, Count},
        {SpotHealing, Remove, Healing, Patch, ContentAwareMove, RedEye},
        {Brush, Pencil, ColorReplacement, MixerBrush},
        {CloneStamp, PatternStamp},
        {HistoryBrush, ArtHistoryBrush},
        {Eraser, BackgroundEraser, MagicEraser},
        {Gradient, PaintBucket, OutlineFill},
        {Blur, Sharpen, Smudge},
        {AdjustmentBrush},
        {Dodge, Burn, Sponge},
        {Pen, FreeformPen, CurvaturePen, AddAnchorPoint, DeleteAnchorPoint, ConvertPoint},
        {Type, VerticalType, VerticalTypeMask, HorizontalTypeMask},
        {PathSelection, DirectSelection},
        {Rectangle, EllipseShape, Triangle, Polygon, Star, Line, CustomShape},
        {Hand, RotateView},
        {Zoom},
    };
    return groups;
}

// ---------------------------------------------------------------- transformation manuelle

const std::vector<std::pair<const char*, QColor>>& WarpGuides::colors()
{
    static const std::vector<std::pair<const char*, QColor>> list{
        {QT_TRANSLATE_NOOP("OptionsBar", "Classique"), QColor()},
        {QT_TRANSLATE_NOOP("OptionsBar", "Par défaut"), QColor(0x78, 0xad, 0xf6)},
        {QT_TRANSLATE_NOOP("OptionsBar", "Vert"), QColor(0x00, 0x80, 0x00)},
        {QT_TRANSLATE_NOOP("OptionsBar", "Chartreuse"), QColor(0x7f, 0xff, 0x00)},
        {QT_TRANSLATE_NOOP("OptionsBar", "Jaune"), QColor(0xff, 0xff, 0x00)},
        {QT_TRANSLATE_NOOP("OptionsBar", "Orange"), QColor(0xff, 0xa5, 0x00)},
        {QT_TRANSLATE_NOOP("OptionsBar", "Rouge"), QColor(0xff, 0x00, 0x00)},
        {QT_TRANSLATE_NOOP("OptionsBar", "Magenta"), QColor(0xff, 0x00, 0xff)},
        {QT_TRANSLATE_NOOP("OptionsBar", "Violet"), QColor(0x80, 0x00, 0x80)},
        {QT_TRANSLATE_NOOP("OptionsBar", "Indigo"), QColor(0x4b, 0x00, 0x82)},
        {QT_TRANSLATE_NOOP("OptionsBar", "Fuchsia"), QColor(0xff, 0x00, 0xff)},
        {QT_TRANSLATE_NOOP("OptionsBar", "Écume de mer"), QColor(0x1c, 0x84, 0x88)},
        {QT_TRANSLATE_NOOP("OptionsBar", "Blanc"), QColor(0xff, 0xff, 0xff)},
        {QT_TRANSLATE_NOOP("OptionsBar", "Noir"), QColor(0x00, 0x00, 0x00)}};
    return list;
}

void WarpGuides::setShow(Show s)
{
    show = s;
    if (s != Show::Always) other = s;
}

WarpGuides WarpGuides::load()
{
    const QSettings s;
    WarpGuides g;
    const auto whole = [&](const char* key, int value, int low, int high) {
        const int v = s.value(QStringLiteral("transform/warpGuides/") + QLatin1String(key), value).toInt();
        return std::clamp(v, low, high);
    };
    g.color = whole("color", g.color, 0, static_cast<int>(colors().size()) - 1);
    g.opacity = whole("opacity", g.opacity, 1, 100);
    g.density = whole("density", g.density, 1, 10);
    g.other = whole("other", static_cast<int>(g.other), 0, 2) == static_cast<int>(Show::Never) ? Show::Never : Show::Auto;
    g.setShow(static_cast<Show>(whole("show", static_cast<int>(g.show), 0, 2)));
    return g;
}

void WarpGuides::save() const
{
    QSettings s;
    const std::pair<const char*, int> values[] = {{"color", color}, {"opacity", opacity}, {"density", density}, {"show", static_cast<int>(show)}, {"other", static_cast<int>(other)}};
    for (const auto& [key, value] : values) s.setValue(QStringLiteral("transform/warpGuides/") + QLatin1String(key), value);
}

void TransformState::start(const QRectF& sourceBox)
{
    const bool keepLink = link;
    const img::Resample keepMethod = method;
    const bool keepPicked = methodPicked;
    *this = TransformState();
    link = keepLink;
    method = keepMethod;
    methodPicked = keepPicked;
    active = true;
    box = sourceBox;
    x = box.center().x();
    y = box.center().y();
}

void TransformState::startPath(const std::array<double, 4>& b)
{
    const auto span = [](double lo, double hi) {
        return hi - lo >= 1 ? std::pair{lo, hi} : std::pair{std::floor(lo), std::max(std::ceil(hi), std::floor(lo) + 1)};
    };
    const auto [x0, x1] = span(b[0], b[2]);
    const auto [y0, y1] = span(b[1], b[3]);
    start(QRectF(QPointF(x0, y0), QPointF(x1, y1)));
    const QPointF middle((b[0] + b[2]) / 2, (b[1] + b[3]) / 2);
    if (middle != box.center()) setReference(middle);
}

// Échelle, angle et inclinaison horizontale d'une application affine ; faux si elle écrase la boîte
static bool affineParts(const img::Homography& h, TransformState& t)
{
    const double w = h.m[8], a = h.m[0] / w, c = h.m[1] / w, b = h.m[3] / w, d = h.m[4] / w;
    const double sx = std::hypot(a, b);
    if (!(sx > 0)) return false;
    const double cs = a / sx, sn = b / sx, u = cs * c + sn * d, v = cs * d - sn * c;
    if (v == 0 || !std::isfinite(v)) return false;
    constexpr double toDeg = 180 / 3.14159265358979323846;
    const auto tidy = [](double x) { return std::abs(x - std::round(x)) < 1e-9 ? std::round(x) + 0.0 : x; };
    t.scaleX = sx;
    t.scaleY = v;
    t.angle = tidy(std::atan2(b, a) * toDeg);
    t.skewX = tidy(std::atan(u / v) * toDeg);
    t.skewY = 0;
    return true;
}

static bool isAffine(const img::Homography& h)
{
    return std::abs(h.m[6]) < 1e-12 * std::abs(h.m[8]) && std::abs(h.m[7]) < 1e-12 * std::abs(h.m[8]);
}

bool TransformState::place(const QRectF& source, const img::Homography& pose)
{
    const auto inverse = pose.inverted();
    if (!inverse || source.isEmpty()) return false;
    const auto at = [&pose](QPointF p) {
        const auto [u, v] = pose.apply(p.x(), p.y());
        return QPointF(u, v);
    };
    const std::array<QPointF, 4> corners{at(source.topLeft()), at(source.topRight()), at(source.bottomRight()), at(source.bottomLeft())};
    double area = 0;
    for (size_t i = 0; i < 4; ++i) {
        const QPointF p = corners[i], q = corners[(i + 1) % 4];
        if (!std::isfinite(p.x()) || !std::isfinite(p.y())) return false;
        area += p.x() * q.y() - q.x() * p.y();
    }
    if (std::abs(area) <= 1e-9) return false;
    TransformState t = *this;
    t.placed = Placed{*inverse, box, corners};
    t.box = source;
    if (isAffine(pose)) {
        if (!affineParts(pose, t)) return false;
        const QPointF c = at(source.center());
        t.x = c.x();
        t.y = c.y();
    } else {
        t.quad = corners;
        // Taille et angle d'après les côtés les plus longs, point de référence à la moyenne des quatre coins, qui n'est pas
        // le croisement des diagonales (PhotoCraft #25396, #28332)
        const auto longer = [](QPointF a, QPointF b) { return std::hypot(b.x(), b.y()) > std::hypot(a.x(), a.y()) + 1e-9 ? b : a; };
        const QPointF u = longer(corners[1] - corners[0], corners[2] - corners[3]), v = longer(corners[3] - corners[0], corners[2] - corners[1]);
        const double w = std::hypot(u.x(), u.y());
        t.scaleX = w / source.width();
        t.scaleY = (u.x() * v.y() - u.y() * v.x()) / w / source.height();
        t.angle = std::atan2(u.y(), u.x()) * 180 / 3.14159265358979323846;
        const QPointF mean = (corners[0] + corners[1] + corners[2] + corners[3]) / 4;
        const auto [px, py] = inverse->apply(mean.x(), mean.y());
        if (std::isfinite(px) && std::isfinite(py)) t.ref = QPointF(px, py);
    }
    *this = std::move(t);
    return true;
}

std::optional<img::Homography> TransformState::docProjection() const
{
    const auto now = boxProjection();
    if (!now || !placed) return now;
    if (!warp && !held && isIdentity()) return img::Homography{};
    img::Homography h = *now * placed->inverse;
    const double w = h.m[8];
    if (!(std::abs(w) > 1e-12)) return std::nullopt;
    // Le bruit des flottants (l'aller et retour par le placement) ne coûte pas une rangée de pixels
    for (double& v : h.m) {
        v /= w;
        if (std::abs(v - std::round(v)) < 1e-9) v = std::round(v);
    }
    return h;
}

QPointF TransformState::referenceStart() const
{
    if (!placed) return reference();
    const auto opening = placed->inverse.inverted();
    if (!opening) return reference();
    const auto [u, v] = opening->apply(reference().x(), reference().y());
    return {u, v};
}

TransformState TransformState::overDocument() const
{
    if (!placed) return *this;
    TransformState t = *this;
    t.placed.reset();
    t.box = placed->frame;
    if (warp) return t; // la grille est déjà dans le document
    const auto h = docProjection();
    if (!h) return t;
    t.ref = referenceStart();
    const QPointF p = pivot();
    t.x = p.x();
    t.y = p.y();
    t.quad.reset();
    if (isAffine(*h) && affineParts(*h, t)) return t;
    const auto at = [&h](QPointF q) {
        const auto [u, v] = h->apply(q.x(), q.y());
        return QPointF(u, v);
    };
    t.quad = std::array<QPointF, 4>{at(t.box.topLeft()), at(t.box.topRight()), at(t.box.bottomRight()), at(t.box.bottomLeft())};
    return t;
}

void TransformState::linear(double m[4], bool withScale) const
{
    constexpr double toRad = 3.14159265358979323846 / 180;
    const double cs = std::cos(angle * toRad), sn = std::sin(angle * toRad);
    const double kx = std::tan(skewX * toRad), ky = std::tan(skewY * toRad);
    // R = [cs -sn; sn cs], K = [1 kx; ky 1] ; m = R K (S), rangé ligne par ligne
    const double k[4] = {cs - sn * ky, cs * kx - sn, sn + cs * ky, sn * kx + cs};
    const double sx = withScale ? scaleX : 1, sy = withScale ? scaleY : 1;
    m[0] = k[0] * sx, m[1] = k[1] * sy, m[2] = k[2] * sx, m[3] = k[3] * sy;
}

void ToolState::rememberTurn(img::Turn turn, QPointF center, QPointF to, QObject* session, QSize canvas)
{
    TransformState t;
    t.ref = center;
    t.x = to.x(), t.y = to.y();
    switch (turn) {
    case img::Turn::Rotate180: t.angle = 180; break;
    case img::Turn::Rotate90Cw: t.angle = 90; break;
    case img::Turn::Rotate90Ccw: t.angle = -90; break;
    case img::Turn::FlipHorizontal: t.scaleX = -1; break;
    case img::Turn::FlipVertical: t.scaleY = -1; break;
    }
    t.method = img::Resample::Nearest; // des pixels déplacés, jamais mélangés
    lastTurns.push_back({std::move(t), session, canvas});
}

std::optional<ToolState::Turn> ToolState::turnFor(const QObject* session, QSize canvas) const
{
    for (auto it = lastTurns.rbegin(); it != lastTurns.rend(); ++it)
        if (it->session == session || it->canvas == canvas) return *it;
    return std::nullopt;
}

void TransformState::preset(img::Turn turn)
{
    using T = img::Turn;
    if (quad && (turn == T::FlipHorizontal || turn == T::FlipVertical)) {
        // Haut et bas debout, les deux autres côtés à plat : un quart de tour, qui se reflète comme à l'écran
        const auto along = [this](size_t from, size_t to, bool upright) {
            const QPointF d = (*quad)[to] - (*quad)[from];
            const double off = upright ? std::atan2(std::abs(d.x()), std::abs(d.y())) : std::atan2(std::abs(d.y()), std::abs(d.x()));
            return std::hypot(d.x(), d.y()) > 1e-9 && qRadiansToDegrees(off) < 1e-6;
        };
        const bool quarter = along(0, 1, true) && along(3, 2, true) && along(0, 3, false) && along(1, 2, false);
        if ((turn == T::FlipHorizontal) != quarter) scaleAlongSides(-1, 1);
        else scaleAlongSides(1, -1);
        return;
    }
    if (quad) {
        const QPointF c = pivot();
        for (QPointF& p : *quad) {
            const QPointF d = p - c;
            p = turn == T::Rotate180 ? c - d : turn == T::Rotate90Cw ? c + QPointF(-d.y(), d.x()) : c + QPointF(d.y(), -d.x());
        }
        return;
    }
    const int way = turn == T::Rotate90Cw ? 1 : turn == T::Rotate90Ccw ? -1 : 0;
    const bool follows = way != 0 && quarterTurns * way > 0 && quarterLeft == std::array{scaleX, scaleY, angle};
    quarterTurns = follows ? (quarterTurns + way) % 4 : way;
    if (follows && std::abs(quarterTurns) == 3 && angle == 0) scaleX = -scaleX, scaleY = -scaleY, angle = 180;
    const double quarter = std::fmod(std::abs(angle), 180.0);
    const bool upright = skewX == 0 && skewY == 0 && std::abs(quarter - 90) < 1e-6;
    switch (turn) {
    case T::Rotate180: angle += 180; break;
    case T::Rotate90Cw: angle += 90; break;
    case T::Rotate90Ccw: angle -= 90; break;
    case T::FlipHorizontal: (upright ? scaleY : scaleX) *= -1; break;
    case T::FlipVertical: (upright ? scaleX : scaleY) *= -1; break;
    }
    // Dans ]-180, 180]
    angle = std::fmod(angle, 360.0);
    if (angle > 180) angle -= 360;
    if (angle <= -180) angle += 360;
    if (std::abs(quarterTurns) == 2 && scaleX > 0 && scaleY > 0 && std::abs(angle - 180) < 1e-9) scaleX = -scaleX, scaleY = -scaleY, angle = 0;
    quarterLeft = {scaleX, scaleY, angle};
}

void TransformState::setReference(QPointF source)
{
    if (!quad) {
        const img::Affine a = matrix();
        x = a.a * source.x() + a.c * source.y() + a.tx;
        y = a.b * source.x() + a.d * source.y() + a.ty;
    }
    ref = source;
}

void TransformState::setPivot(QPointF to)
{
    const auto h = boxProjection();
    const auto back = h ? h->inverted() : std::nullopt;
    if (!back) return;
    const auto [u, v] = back->apply(to.x(), to.y());
    if (!std::isfinite(u) || !std::isfinite(v)) return;
    // Au 1/1024 de pixel : une boîte non transformée le reste exactement
    setReference({std::round(u * 1024) / 1024, std::round(v * 1024) / 1024});
}

int TransformState::anchor() const
{
    constexpr double near = 0.05; // pixels du document (PhotoCraft)
    const QPointF p = pivot();
    for (int i = 0; i < 9; ++i) {
        const QPointF d = map(anchorPoint(i)) - p;
        if (std::hypot(d.x(), d.y()) < near) return i;
    }
    return -1;
}

TransformState::Readout TransformState::readout() const
{
    if (!quad || box.width() <= 0 || box.height() <= 0) return {scaleX, scaleY, angle, skewX, skewY};
    const std::array<QPointF, 4>& q = *quad;
    if (kept) {
        bool same = true;
        for (size_t i = 0; i < 3; ++i) {
            const QPointF off = q[i + 1] - q[0] - kept->second[i];
            same = same && std::hypot(off.x(), off.y()) < 1e-6;
        }
        if (same) return kept->first;
    }
    // Le plus long du haut et du bas, le plus long de la gauche et de la droite ; à égalité le bas et la droite (PhotoCraft #28330)
    const auto longer = [](QPointF a, QPointF b) { return std::hypot(b.x(), b.y()) >= std::hypot(a.x(), a.y()) - 1e-9 ? b : a; };
    const QPointF u = longer(q[1] - q[0], q[2] - q[3]) / box.width(), v = longer(q[3] - q[0], q[2] - q[1]) / box.height();
    const double wide = std::hypot(u.x(), u.y()), high = std::hypot(v.x(), v.y());
    const auto lean = [](double by, double along) { return std::abs(along) < 1e-12 ? 0 : qRadiansToDegrees(std::atan(by / along)); };
    // Un côté à plat ou debout : l'angle est nul, une boîte retournée se lit en tailles négatives
    if (std::abs(u.y()) <= 1e-6 * wide) return {u.x(), v.y(), 0, lean(v.x(), v.y()), 0};
    if (std::abs(v.x()) <= 1e-6 * high) return {u.x(), v.y(), 0, 0, lean(u.y(), u.x())};
    const double turned = std::atan2(u.y(), u.x()), cs = std::cos(turned), sn = std::sin(turned);
    const double gx = v.x() * cs + v.y() * sn, sy = -v.x() * sn + v.y() * cs;
    return {wide, sy, qRadiansToDegrees(turned), lean(gx, sy), 0};
}

void TransformState::keepReadout(const Readout& shown)
{
    if (!quad) return;
    const std::array<QPointF, 4>& q = *quad;
    kept.emplace(shown, std::array{q[1] - q[0], q[2] - q[0], q[3] - q[0]});
}

void TransformState::scaleAlongSides(double kx, double ky)
{
    const auto h = homography();
    if (!h) return;
    // Le point de référence de la boîte ne va pas toujours au pivot : au centre, c'est la moyenne des coins
    const QPointF to = pivot();
    const auto back = h->inverted();
    if (!back) return;
    const auto [cx, cy] = back->apply(to.x(), to.y());
    std::array<QPointF, 4> moved;
    const std::array<QPointF, 4> corners{box.topLeft(), box.topRight(), box.bottomRight(), box.bottomLeft()};
    for (size_t i = 0; i < 4; ++i) {
        const auto [x, y] = h->apply(cx + (corners[i].x() - cx) * kx, cy + (corners[i].y() - cy) * ky);
        if (!std::isfinite(x) || !std::isfinite(y)) return;
        moved[i] = {x, y};
    }
    quad = moved;
}

void TransformState::resize(bool horizontal, double factor, bool linked)
{
    const Readout now = readout();
    const double mine = horizontal ? now.scaleX : now.scaleY;
    const double k = mine != 0 ? factor / mine : 1;
    if (!quad) {
        if (linked && mine != 0) (horizontal ? scaleY : scaleX) *= k; // proportions gardées
        (horizontal ? scaleX : scaleY) = factor;
        return;
    }
    if (mine == 0) return;
    if (linked && k > 0) { // la même échelle partout garde la forme
        const QPointF c = pivot();
        for (QPointF& p : *quad) p = c + (p - c) * k;
        keepReadout({now.scaleX * k, now.scaleY * k, now.angle, now.skewX, now.skewY});
        return;
    }
    const double kx = horizontal ? k : linked ? std::abs(k) : 1, ky = horizontal ? (linked ? std::abs(k) : 1) : k;
    scaleAlongSides(kx, ky);
    const QPointF d = (*quad)[0] + (*quad)[2] - (*quad)[1] - (*quad)[3];
    if (std::hypot(d.x(), d.y()) < 1e-6) keepReadout({now.scaleX * kx, now.scaleY * ky, now.angle, now.skewX, now.skewY});
}

void TransformState::turnTo(double degrees)
{
    if (quad) {
        Readout now = readout();
        const double turn = qDegreesToRadians(degrees - now.angle), cs = std::cos(turn), sn = std::sin(turn);
        const QPointF c = pivot();
        for (QPointF& p : *quad) {
            const QPointF d = p - c;
            p = c + QPointF(d.x() * cs - d.y() * sn, d.x() * sn + d.y() * cs);
        }
        now.angle = degrees;
        keepReadout(now);
    } else angle = degrees;
}

void TransformState::skewTo(double x, double y)
{
    if (quad) {
        // La carte linéaire des anciens côtés vers les nouveaux, à échelle et angle égaux
        TransformState from, to;
        const Readout now = readout();
        from.scaleX = to.scaleX = now.scaleX, from.scaleY = to.scaleY = now.scaleY, from.angle = to.angle = now.angle;
        from.skewX = now.skewX, from.skewY = now.skewY, to.skewX = x, to.skewY = y;
        double a[4], b[4];
        from.linear(a, true);
        to.linear(b, true);
        const double det = a[0] * a[3] - a[1] * a[2];
        if (std::abs(det) < 1e-12) return;
        const QPointF c = pivot();
        for (QPointF& p : *quad) {
            const QPointF d = p - c;
            const double u = (d.x() * a[3] - d.y() * a[1]) / det, v = (d.y() * a[0] - d.x() * a[2]) / det;
            p = c + QPointF(b[0] * u + b[1] * v, b[2] * u + b[3] * v);
        }
        keepReadout({now.scaleX, now.scaleY, now.angle, x, y});
    } else {
        skewX = x;
        skewY = y;
    }
}

void TransformState::movePivotTo(QPointF to)
{
    if (quad) {
        const QPointF d = to - pivot();
        for (QPointF& c : *quad) c += d;
    } else {
        x = to.x();
        y = to.y();
    }
}

img::Affine TransformState::matrix() const
{
    double m[4];
    linear(m, true);
    const QPointF p0 = reference();
    img::Affine a{m[0], m[2], m[1], m[3], 0, 0};
    a.tx = x - (a.a * p0.x() + a.c * p0.y());
    a.ty = y - (a.b * p0.x() + a.d * p0.y());
    return a;
}

void TransformState::makeQuad()
{
    if (quad) return;
    const Readout shown = readout();
    quad = std::array<QPointF, 4>{map(box.topLeft()), map(box.topRight()), map(box.bottomRight()), map(box.bottomLeft())};
    keepReadout(shown);
}

std::optional<img::Homography> TransformState::boxProjection() const
{
    return quad ? homography() : std::optional(img::homographyOf(matrix()));
}

// Passer d'une grille au cadre sans toucher aux pixels. Une grille restée plane sur la boîte
// (même fractionnée) laisse simplement la main à la transformation affine ou aux quatre coins.
bool TransformState::leaveWarp()
{
    if (!warp) return true;
    if (std::exchange(typeWarp, false)) { // la boîte ne garde pas ce style : ses changements sont perdus (PhotoCraft)
        warp.reset();
        nudged = {0, 0};
        return true;
    }
    const auto start = boxProjection();
    if (!start || !start->inverted()) return false;
    const auto moved = docProjection(); // la grille est dans le document, la boîte d'un objet dynamique dans son contenu
    if (!moved) return false;
    const QRectF from = warpFrame();
    const auto mesh = warp->toMesh();
    const auto flat = img::BezierMesh::fit([&](double u, double v) {
        return img::P2{from.left() + u * from.width(), from.top() + v * from.height()};
    }, mesh.us, mesh.vs);
    const double epsilon = 1e-6 * std::max(1.0, from.width() + from.height());
    const bool plain = std::equal(flat.points.begin(), flat.points.end(), mesh.points.begin(), mesh.points.end(), [&](img::P2 p, img::P2 q) {
        const auto [x, y] = moved->apply(p[0], p[1]);
        return std::abs(x - q[0]) <= epsilon && std::abs(y - q[1]) <= epsilon;
    });
    if (!plain || stored) held = HeldWarp{*warp, flatGrid(), start->m};
    warp.reset();
    pendingSplit.reset();
    return true;
}

// Reporter le mouvement de la boîte sur chaque point de contrôle. Toujours repartir de la
// grille de départ évite de cumuler les arrondis pendant les glissements.
std::optional<img::Warp> TransformState::carriedWarp() const
{
    if (!held) return std::nullopt;
    const auto now = boxProjection();
    if (!now || !now->inverted()) return std::nullopt;
    if (now->m == held->start) return held->grid;
    auto mesh = carriedMesh(held->grid.toMesh());
    if (!mesh) return std::nullopt;
    img::Warp result;
    result.bounds = held->grid.bounds;
    result.mesh = std::move(mesh);
    result.keepCorners(held->grid.corners);
    return result;
}

std::optional<img::BezierMesh> TransformState::carriedMesh(const img::BezierMesh& from) const
{
    if (!held) return std::nullopt;
    const auto now = boxProjection();
    if (!now || !now->inverted()) return std::nullopt;
    if (now->m == held->start) return from;
    const auto inverse = img::Homography{held->start}.inverted();
    if (!inverse) return std::nullopt;
    const auto map = *now * *inverse;
    img::BezierMesh mesh = from;
    for (auto& p : mesh.points) {
        const auto [x, y] = map.apply(p[0], p[1]);
        if (!std::isfinite(x) || !std::isfinite(y)) return std::nullopt;
        p = {x, y};
    }
    return mesh;
}

img::BezierMesh TransformState::flatGrid() const
{
    const img::BezierMesh mesh = warp->toMesh();
    if (!flat) return mesh;
    return img::BezierMesh::fit([this](double u, double v) { return flat->eval(u, v); }, mesh.us, mesh.vs);
}

bool TransformState::hasWarpGrid(size_t columns, size_t rows) const
{
    if (!warp) return false;
    const auto even = [](const std::vector<double>& knots, size_t n) {
        if (knots.size() != n + 1) return false;
        for (size_t i = 0; i <= n; ++i)
            if (std::abs(knots[i] - double(i) / double(n)) >= 1e-4) return false;
        return true;
    };
    const img::BezierMesh mesh = warp->toMesh();
    return even(mesh.us, columns) && even(mesh.vs, rows);
}

bool TransformState::warpStartsFlat(size_t columns, size_t rows) const
{
    return warp && flat && warp->style == img::WarpStyle::Custom && warp->mesh && (warp->mesh->us.size() > 2 || warp->mesh->vs.size() > 2) &&
           !hasWarpGrid(columns, rows);
}

bool TransformState::warpGridLoses(size_t columns, size_t rows) const
{
    if (!warpStartsFlat(columns, rows)) return false;
    constexpr double tolerance = 1e-3; // une grille lue dans un fichier est plane à peu près à ce point (PhotoCraft)
    const img::BezierMesh none = flatGrid();
    const auto& points = warp->mesh->points;
    return !std::equal(points.begin(), points.end(), none.points.begin(), none.points.end(), [](img::P2 p, img::P2 q) {
        return std::abs(p[0] - q[0]) <= tolerance && std::abs(p[1] - q[1]) <= tolerance;
    });
}

void TransformState::setWarpGrid(size_t columns, size_t rows)
{
    if (!warp || warp->style == img::WarpStyle::Cylinder) return; // ni grille ni fractionnement sur un cylindre
    if (!warpStartsFlat(columns, rows)) {
        warp = img::resizeWarp(*warp, columns, rows);
        return;
    }
    img::Warp none;
    none.bounds = warp->bounds;
    none.mesh = flat;
    warp = img::resizeWarp(none, columns, rows);
    flat = warp->mesh;
}

void TransformState::warpFromBox()
{
    if (!warp || !stored || !stored->overSource) return;
    warp->bounds = stored->box;
    stored->overSource = false;
}

void TransformState::nudgeWarp(double dx, double dy)
{
    if (!warp) return;
    warp->moveBy(dx, dy);
    nudged = {nudged[0] + dx, nudged[1] + dy};
    if (std::hypot(nudged[0], nudged[1]) < 1e-9) nudged = {0, 0}; // des flèches opposées, dans une vue tournée
    if (flat)
        for (img::P2& p : flat->points) p[0] += dx, p[1] += dy;
}

void TransformState::setWarpStyle(img::WarpStyle style)
{
    if (!warp || style == img::WarpStyle::Custom) return;
    if (style == img::WarpStyle::Cylinder) {
        if (warp->style == style) return;
        warpFromBox();
        if (auto c = img::Warp::cylinderFor(warp->bounds)) {
            c->moveBy(nudged[0], nudged[1]);
            warp = std::move(*c);
        } else {
            warp = img::resizeWarp(*warp, 1); // une boîte trop mince garde sa forme (PhotoCraft)
        }
        return;
    }
    warpFromBox();
    warp->style = style;
    warp->mesh.reset();
    warp->values.clear();
    warp->moved = nudged;
}

void TransformState::warpType(const img::TextContent& t)
{
    img::Warp w;
    w.style = img::WarpStyle::Arc;
    const auto frame = typeWarpBox(t);
    const QRectF b = frame ? QRectF(frame->doc) : box;
    w.bounds = {b.left(), b.top(), b.right(), b.bottom()};
    if (t.cylindrical()) {
        if (frame && t.drawsCylinder()) {
            const auto v = frame->toDocument(*t.cylinder);
            if (auto c = img::Warp::cylinder({v.begin(), v.end()}, w.bounds)) w = std::move(*c);
        }
    } else if (t.warped()) {
        w.style = static_cast<img::WarpStyle>(t.warpStyle);
        w.vertical = t.warpVertical;
        w.bend = t.warpBend;
        w.hDistort = t.warpHDistort;
        w.vDistort = t.warpVDistort;
    }
    warp = w;
    typeWarp = true;
}

img::Warp TransformState::typeWarpAtRest() const
{
    img::Warp w = *warp;
    if (w.style == img::WarpStyle::Cylinder) w.moveBy(-nudged[0], -nudged[1]);
    return w;
}

void TransformState::resetWarp()
{
    if (!warp) return;
    nudged = {0, 0};
    if (typeWarp) {
        const img::Box bounds = warp->bounds;
        warpType({});
        warp->bounds = bounds;
        return;
    }
    warpFromBox();
    img::Warp flat;
    flat.bounds = warp->bounds;
    flat.mesh = img::BezierMesh::identity(flat.bounds, 1, 1);
    warp = std::move(flat);
    this->flat = warp->mesh;
    pendingSplit.reset();
    if (stored) stored->edited = true;
}

bool TransformState::makeWarp()
{
    if (warp) return true;
    if (held) {
        warp = carriedWarp();
        if (!warp) return false;
        flat = carriedMesh(held->flat);
        held.reset();
        return true;
    }
    img::Warp w;
    const QRectF b = warpFrame();
    const auto moved = placed ? docProjection() : std::nullopt;
    if (placed && !moved) return false;
    w.bounds = {b.left(), b.top(), b.right(), b.bottom()};
    w.mesh = img::BezierMesh::fit(
        [this, b, &moved](double s, double t) {
            const QPointF at(b.left() + s * b.width(), b.top() + t * b.height());
            if (moved) {
                const auto [x, y] = moved->apply(at.x(), at.y());
                return img::P2{x, y};
            }
            const QPointF p = map(at);
            return img::P2{p.x(), p.y()};
        },
        {0, 1}, {0, 1});
    warp = std::move(w);
    flat = warp->mesh;
    nudged = {0, 0};
    return true;
}

std::optional<img::Homography> TransformState::homography() const
{
    if (!quad) return std::nullopt;
    img::Quad q;
    for (size_t i = 0; i < 4; ++i) q[i] = {(*quad)[i].x(), (*quad)[i].y()};
    return img::Homography::rectToQuad({box.left(), box.top(), box.right(), box.bottom()}, q);
}

bool TransformState::isIdentity() const
{
    if (warp) return warp->isIdentity();
    if (held) return false;
    const std::array<QPointF, 4> corners{box.topLeft(), box.topRight(), box.bottomRight(), box.bottomLeft()};
    if (placed) {
        for (size_t i = 0; i < 4; ++i) {
            const QPointF d = map(corners[i]) - placed->corners[i];
            const double tol = 1e-9 * std::max({1.0, std::abs(placed->corners[i].x()), std::abs(placed->corners[i].y())});
            if (!(std::abs(d.x()) <= tol && std::abs(d.y()) <= tol)) return false;
        }
        return true;
    }
    if (!quad) return matrix().isIdentity();
    for (size_t i = 0; i < 4; ++i)
        if (std::abs((*quad)[i].x() - corners[i].x()) > 1e-9 || std::abs((*quad)[i].y() - corners[i].y()) > 1e-9) return false;
    return true;
}

QPointF TransformState::map(QPointF p) const
{
    if (warp) {
        const auto [x, y] = warp->map(p.x(), p.y());
        return {x, y};
    }
    if (quad) {
        if (const auto h = homography()) {
            const auto [x, y] = h->apply(p.x(), p.y());
            return {x, y};
        }
    }
    const img::Affine a = matrix();
    return {a.a * p.x() + a.c * p.y() + a.tx, a.b * p.x() + a.d * p.y() + a.ty};
}

// Formes et réglages de départ de PhotoCraft (tool_options.rs)
RetouchToolSettings defaultRetouch(Tool tool)
{
    RetouchToolSettings r;
    switch (tool) {
    case Tool::Blur:
    case Tool::Sharpen:
        r.retouch.kind = tool == Tool::Blur ? img::RetouchKind::Blur : img::RetouchKind::Sharpen;
        r.brush = startBrush(20, 1);
        r.brush.spacing = 0.1f;
        break;
    case Tool::Smudge:
        r.retouch.kind = img::RetouchKind::Smudge;
        r.brush = startBrush(13, 0);
        break;
    case Tool::Dodge: r.retouch.kind = img::RetouchKind::Dodge; break;
    case Tool::Burn: r.retouch.kind = img::RetouchKind::Burn; break;
    case Tool::BackgroundEraser:
        r.retouch.kind = img::RetouchKind::BackgroundErase;
        r.retouch.tolerance = 0.5f;
        r.retouch.pressureTolerance = true; // PhotoCraft : bg_tolerance_control « penPressure »
        r.brush = startBrush(13, 1);
        break;
    case Tool::ColorReplacement:
        r.retouch.kind = img::RetouchKind::ColorReplace;
        r.retouch.mode = img::BlendMode::Color;
        r.brush = penBrush(13, 1);
        break;
    case Tool::Sponge:
        r.retouch.kind = img::RetouchKind::Sponge;
        r.brush.flow = 0.5f;
        break;
    default: break;
    }
    return r;
}

img::Path ToolState::shapePath(Tool tool, const ShapeSettings& s, double x, double y, double w, double h)
{
    switch (tool) {
    case Tool::Rectangle: return img::roundedRectShape(x, y, w, h, s.radii);
    case Tool::EllipseShape: return img::ellipseShape(std::min(x, x + w), std::min(y, y + h), std::abs(w), std::abs(h));
    case Tool::Triangle: return img::roundCorners(img::triangleShape(x, y, w, h), s.triangleRadius);
    case Tool::Polygon: {
        double ratio = s.starIndent > 0 ? 1 - std::clamp(s.starIndent, 1.0, 99.0) / 100 : 1;
        const bool star = ratio < 1;
        if (star && s.starOfApothem) ratio *= std::cos(std::numbers::pi / std::clamp(s.sides, 3, 100));
        // Une étoile n'arrondit que ses pointes, comme dans Photoshop (règle de PhotoCraft)
        const img::Path p = s.polygonInscribed ? img::polygonShape(std::min(x, x + w), std::min(y, y + h), std::abs(w), std::abs(h), s.sides, ratio)
                                               : img::polygonInBox(x, y, w, h, s.sides, ratio);
        img::Path rounded = img::roundCorners(p, s.polygonRadius, [star](size_t i) { return !star || i % 2 == 0; });
        if (!star || !s.smoothIndents || p.subpaths.empty()) return rounded;
        std::vector<img::PathPoint> indents; // les sommets impairs
        for (size_t i = 1; i < p.subpaths[0].knots.size(); i += 2) indents.push_back(p.subpaths[0].knots[i].anchor);
        return img::smoothIndents(std::move(rounded), indents);
    }
    case Tool::Star: // règle de PhotoCraft : rayon intérieur à 0,5, seules les pointes s'arrondissent
        return img::roundCorners(img::polygonShape(std::min(x, x + w), std::min(y, y + h), std::abs(w), std::abs(h), std::clamp(s.starPoints, 3, 20), 0.5),
                                 s.radii[0], [](size_t i) { return i % 2 == 0; });
    case Tool::CustomShape: return img::fitPath(customShape(s).path, std::min(x, x + w), std::min(y, y + h), std::abs(w), std::abs(h), false);
    case Tool::Line:
        return img::lineShape({x, y}, {x + w, y + h}, s.weight, s.arrowStart, s.arrowEnd, s.arrowWidth, s.arrowLength, s.arrowConcavity);
    default: return {};
    }
}

std::optional<img::LiveShape> ToolState::shapeLive(Tool tool, const ShapeSettings& s, double x, double y, double w, double h)
{
    switch (tool) {
    case Tool::Rectangle: return img::liveRect(x, y, w, h, s.radii);
    case Tool::EllipseShape: return img::liveEllipse(x, y, w, h);
    case Tool::Triangle: return img::liveTriangle(x, y, w, h, s.triangleRadius);
    case Tool::Polygon: {
        const double ratio = s.starIndent > 0 ? 1 - std::clamp(s.starIndent, 1.0, 99.0) / 100 : 1;
        return img::livePolygon(x, y, w, h, s.sides, ratio, s.polygonRadius, !s.polygonInscribed);
    }
    case Tool::Star: return img::livePolygon(x, y, w, h, std::clamp(s.starPoints, 3, 20), 0.5, s.radii[0], false);
    case Tool::Line: return img::liveLine({x, y}, {x + w, y + h}, s.weight, s.arrowStart, s.arrowEnd, s.arrowWidth, s.arrowLength, s.arrowConcavity);
    default: return std::nullopt;
    }
}

Tool ToolState::frameShapeTool(int shape)
{
    switch (shape) {
    case 1: return Tool::EllipseShape;
    case 2: return Tool::Triangle;
    case 3: return Tool::Polygon;
    case 4: return Tool::CustomShape;
    default: return Tool::Rectangle;
    }
}

ToolState::ShapeSettings ToolState::frameShapeSettings() const
{
    // Un seul rayon pour les trois formes qui s'arrondissent (Rectangle, Triangle, Polygone), comme PhotoCraft
    ShapeSettings s = frame.s;
    s.radii = {frame.radius, frame.radius, frame.radius, frame.radius};
    s.triangleRadius = s.polygonRadius = frame.radius;
    s.starOfApothem = true;
    s.polygonInscribed = false; // le polygone remplit la boîte du cadre (PhotoCraft #22430)
    return s;
}

QString ToolState::shapeBaseName(Tool tool)
{
    switch (tool) {
    case Tool::Rectangle: return QCoreApplication::translate("ToolState", "Rectangle");
    case Tool::EllipseShape: return QCoreApplication::translate("ToolState", "Ellipse");
    case Tool::Triangle: return QCoreApplication::translate("ToolState", "Triangle");
    case Tool::Polygon: return QCoreApplication::translate("ToolState", "Polygone");
    case Tool::Star: return QCoreApplication::translate("ToolState", "Étoile");
    case Tool::Line: return QCoreApplication::translate("ToolState", "Trait");
    default: return QCoreApplication::translate("ToolState", "Forme");
    }
}

img::TextContent ToolState::startText()
{
    img::TextContent t;
    if (qGuiApp && QFontDatabase::hasFamily(QStringLiteral("Inter"))) {
        t.family = "Inter";
        t.style = "Regular";
    }
    t.size = 50;
    // La langue de l'interface (PhotoCraft : « en » donne l'anglais des États-Unis)
    t.language = i18n::english() ? "en-US" : "fr";
    return t;
}

void ToolState::showText(const img::TextContent& t, size_t from, size_t to, double points, const std::vector<const img::TextContent*>& others, const img::TextContent* bottom,
                         std::optional<Range> paragraphs)
{
    // Plusieurs calques dans une boîte de transformation modifiée : le corps vu une fois la boîte appliquée (PhotoCraft #26497)
    const auto scaleOf = [&](const img::TextContent& of) {
        if (!textBox || others.empty()) return of.shownScale();
        const auto& b = *textBox;
        const double k = std::hypot(b[0] * of.m[2] + b[2] * of.m[3], b[1] * of.m[2] + b[3] * of.m[3]);
        return std::isfinite(k) && k > 1e-3 ? k : of.shownScale();
    };
    const double s = scaleOf(t);
    const std::string sheet = text.charStyle;
    text.runs.clear();
    text.firstStyle() = t.styleAt(from).shown(s, points);
    text.charStyle = sheet;
    text.antialias = t.antialias;
    text.vertical = t.vertical; // le bouton d'orientation, masque de texte compris (PhotoCraft #34015)
    text.fractionalWidths = t.fractionalWidths;
    const auto [pFrom, pTo] = paragraphs.value_or(Range{from, to});
    const img::ParaStyle& para = t.paraAt(t.paragraphsIn(pFrom, pTo).first);
    img::ParaPatch::all(para.scaled(points)).apply(text);
    paraMixed = t.mixedParagraphs(pFrom, pTo);
    paraChosen = 0;
    textMixed = t.mixed(from, to);
    // Comparer les tailles affichées : les calques choisis peuvent avoir des échelles différentes.
    for (const img::TextContent* other : others) {
        textMixed.add(img::CharPatch::between(text, other->firstStyle().shown(scaleOf(*other), points)));
        textMixed.add(other->mixed(0, other->text.size()));
        paraMixed |= img::ParaPatch::between(para, other->firstPara()).fields | other->mixedParagraphs(0, other->text.size());
    }
    // Plusieurs calques dont les styles diffèrent : la famille reste vide même si elle est commune (#17900).
    if (!others.empty() && (textMixed.fields & img::CharPatch::FontStyle)) textMixed.fields |= img::CharPatch::Family;
    // Une bascule n'est enfoncée que si tous les caractères l'ont
    text.styles &= static_cast<uint8_t>(~textMixed.styles);
    text.openType &= ~textMixed.openType;
    text.stylisticSets &= ~textMixed.stylisticSets;
    keepAllCaps_ = false;
    if (!others.empty()) {
        using S = img::CharStyle;
        // Gras, italique et soulignement : enfoncés dès qu'un caractère les a ; un clic les retire partout (PhotoCraft #25366)
        const auto any = [&](const img::TextContent& of) {
            text.fractionalWidths |= of.fractionalWidths; // (PhotoCraft #29630)
            for (const auto& r : of.charRuns()) text.styles |= r.style.styles & (S::FauxBold | S::FauxItalic | S::Underline);
        };
        any(t);
        for (const auto* other : others) any(*other);
        // Tout en capitales et le lissage suivent le calque du bas, hors textes déformés ; l'alignement toujours
        const img::TextContent& low = bottom ? *bottom : t;
        if (!t.warped() && std::ranges::none_of(others, [](const auto* o) { return o->warped(); })) {
            if (low.firstStyle().styles & S::AllCaps) {
                keepAllCaps_ = textMixed.styles & (S::AllCaps | S::SmallCaps);
                text.styles |= S::AllCaps;
            }
            text.antialias = low.antialias;
        }
        text.align = low.align;
        text.justify = low.justify;
        paraMixed &= ~img::ParaPatch::Alignment;
    }
    // La liste : celle du calque du bas parmi plusieurs
    const img::TextContent& listed = !others.empty() && bottom ? *bottom : t;
    const auto [first, last] = others.empty() ? t.paragraphsIn(pFrom, pTo) : listed.paragraphsIn(0, listed.text.size());
    using List = img::TextContent::List;
    const List list = listed.listAt(first);
    bool same = list != List::None;
    for (size_t i = first; i <= last && same; ++i)
        same = listed.listAt(i) != List::None && img::TextContent::bulleted(listed.listAt(i)) == img::TextContent::bulleted(list);
    text.lists = same ? std::vector{list} : std::vector<List>();
    listChosen = false;
    textShown = text;
    textChosen = 0;
    textChosenAxes.clear();
    resetText = false;
    textIsDefault = false;
}

void ToolState::resetNextCharacters()
{
    const float size = textDefault.size;
    const std::string language = textDefault.language;
    textDefault.takeCharacter(startText());
    textDefault.size = size;
    textDefault.language = language;
    showTextDefaults(size);
}

void ToolState::showTextDefaults(float size)
{
    text = textDefault;
    text.size = size;
    text.color = toolRgb(newTextColor(), true);
    text.inks.reset();
    textMixed = {};
    paraMixed = paraChosen = 0;
    listChosen = false;
    keepAllCaps_ = false;
    textShown = text;
    textChosen = 0;
    textChosenAxes.clear();
    resetText = false;
    textIsDefault = true;
}

namespace {

// Style de la famille : le même nom, sinon Regular, sinon le premier
std::string styleIn(const QStringList& styles, const std::string& style)
{
    if (styles.contains(QString::fromStdString(style))) return style;
    return styles.isEmpty() || styles.contains(QStringLiteral("Regular")) ? "Regular" : styles.first().toStdString();
}

} // namespace

// Une police ou un style choisis ont leur largeur et leur inclinaison : celles des axes d'avant ne suivent pas (PhotoCraft #27104)
void ToolState::dropShapeAxes()
{
    for (const char* tag : {"wdth", "slnt"}) {
        text.setAxis(tag, std::nullopt);
        textChosenAxes.emplace_back(tag);
    }
}

void ToolState::setTextFamily(const QString& family)
{
    const bool other = mixedText(img::CharPatch::Family) || family.toStdString() != text.family;
    if (other) dropShapeAxes();
    text.family = family.toStdString();
    // Une autre famille part de son premier style, sans garder celui d'avant (PhotoCraft #17344). La liste de Qt n'a pas
    // d'ordre sûr : Regular d'abord, s'il y est
    text.style = styleIn(QFontDatabase::styles(family), other ? "Regular" : text.style);
    chooseText(img::CharPatch::Family);
    if (other) chooseText(img::CharPatch::FontStyle);
}

void ToolState::setTextStyle(const QString& style)
{
    text.style = style.toStdString();
    chooseText(img::CharPatch::FontStyle);
    text.setAxis("wght", std::nullopt);
    textChosenAxes.emplace_back("wght");
    dropShapeAxes();
}

void ToolState::setTextAxis(const std::string& tag, double value)
{
    text.setAxis(tag, static_cast<float>(value));
    textChosenAxes.push_back(tag);
}

bool ToolState::mixedAxis(const std::string& tag) const
{
    const auto in = [&](const std::vector<std::string>& list) { return std::ranges::find(list, tag) != list.end(); };
    return in(textMixed.axes) && !in(textChosenAxes);
}

void ToolState::setTextSize(double size)
{
    text.size = static_cast<float>(std::clamp(size, 0.01, 1296.0)); // Photoshop : 0,01 à 1 296 pt
    chooseText(img::CharPatch::Size);
}

QColor ToolState::textColor() const
{
    return mixedText(img::CharPatch::Color) ? QColor(Qt::white) : codedColor(text.color);
}

void ToolState::setTextColor(const QColor& c)
{
    text.color = toolRgb(c, true);
    text.inks.reset(); // des encres d'un fichier ne valent plus
    chooseText(img::CharPatch::Color);
}

void ToolState::setTextAlign(int k)
{
    // Les trois premiers : alignement simple, qui retire la justification ; les autres : la dernière ligne alignée comme dit
    using P = img::ParaStyle;
    text.align = k < 3 ? static_cast<P::Align>(k) : k == 4 ? P::Align::Center : k == 5 ? P::Align::Right : P::Align::Left;
    text.justify = k < 3 ? P::Justify::None : static_cast<P::Justify>(k - 2);
    paraChosen |= img::ParaPatch::Alignment;
}

int ToolState::textAlign() const
{
    if (mixedParagraph(img::ParaPatch::Alignment)) return -1;
    return text.justify == img::ParaStyle::Justify::None ? int(text.align) : 2 + int(text.justify);
}

img::ParaPatch ToolState::paraChange() const
{
    img::ParaPatch p = img::ParaPatch::between(textShown, text);
    p.fields |= paraChosen;
    return p;
}

img::CharPatch ToolState::textChange() const
{
    img::CharPatch p = img::CharPatch::between(textShown, text);
    p.fields |= textChosen;
    for (const std::string& tag : textChosenAxes) p.addAxis(tag);
    if (resetText) { // la langue de chaque caractère reste (PhotoCraft #17954)
        p = img::CharPatch::all(text);
        p.fields &= ~img::CharPatch::Language;
    }
    p.value = text;
    using S = img::CharStyle;
    // Le bouton était enfoncé pour le calque du bas : sur des calques mélangés, le clic met tout en capitales
    if (keepAllCaps_ && (p.styles & S::AllCaps) && !(text.styles & (S::AllCaps | S::SmallCaps))) p.value.styles |= S::AllCaps;
    // L'un exclut l'autre, aussi pour les caractères qui avaient l'autre
    if (p.styles & p.value.styles & (S::AllCaps | S::SmallCaps)) p.styles |= S::AllCaps | S::SmallCaps;
    if (p.styles & p.value.styles & (S::Superscript | S::Subscript)) p.styles |= S::Superscript | S::Subscript;
    return p;
}

static void applyCharChange(img::TextContent& t, size_t from, size_t to, img::CharPatch p, double points = 1)
{
    p.fields &= ~img::CharPatch::Sheet;
    const QStringList styles = p.fields & img::CharPatch::Family ? QFontDatabase::styles(QString::fromStdString(p.value.family)) : QStringList();
    if (!p.empty())
        t.restyle(from, to, [&, s = t.shownScale()](img::CharStyle& c) {
            p.apply(c, s, points);
            if (!styles.isEmpty()) c.style = styleIn(styles, c.style); // chaque plage garde son style s'il existe
        });
}

void ToolState::previewTextFamily(img::TextContent& t, size_t from, size_t to, const QString& family) const
{
    img::CharStyle chosen = textShown;
    chosen.family = family.toStdString();
    const bool other = mixedText(img::CharPatch::Family) || chosen.family != textShown.family;
    if (other) chosen.style = styleIn(QFontDatabase::styles(family), "Regular");
    img::CharPatch patch = img::CharPatch::between(textShown, chosen);
    patch.fields |= img::CharPatch::Family;
    if (other) patch.fields |= img::CharPatch::FontStyle; // comme setTextFamily
    patch.value = chosen;
    applyCharChange(t, from, to, patch);
}

void ToolState::previewTextColor(img::TextContent& t, size_t from, size_t to, const QColor& color) const
{
    img::CharPatch patch;
    patch.fields = img::CharPatch::Color;
    patch.value = textShown;
    patch.value.color = toolRgb(color, true);
    patch.value.inks.reset();
    applyCharChange(t, from, to, patch);
}

img::atn::TextOptions ToolState::chosenTextOptions() const
{
    img::atn::TextOptions o{textChange(), paraChange(), {}, {}};
    o.chars.fields &= ~img::CharPatch::Sheet;
    o.paras.fields &= ~img::ParaPatch::Sheet;
    if (listChosen) o.list = textList();
    if (text.antialias != textShown.antialias) o.antialias = text.antialias;
    return o;
}

void ToolState::applyTextOptions(img::TextContent& t, size_t from, size_t to, const img::atn::TextOptions& o, double points, std::optional<Range> paragraphs)
{
    applyCharChange(t, from, to, o.chars, points);
    const img::ParaPatch& p = o.paras;
    const auto [pFrom, pTo] = paragraphs.value_or(Range{from, to});
    if (p.fields) t.restyleParagraphs(pFrom, pTo, [&](img::ParaStyle& s) { p.apply(s, points); });
    if (o.list)
        for (auto [i, last] = t.paragraphsIn(pFrom, pTo); i <= last; ++i) t.setList(i, *o.list);
    if (o.antialias) t.antialias = *o.antialias;
}

void ToolState::applyTextChange(img::TextContent& t, size_t from, size_t to, double points, std::optional<Range> paragraphs) const
{
    applyTextOptions(t, from, to, chosenTextOptions(), points, paragraphs);
}

void ToolState::setTextList(img::TextContent::List list)
{
    text.lists = list == img::TextContent::List::None ? std::vector<img::TextContent::List>() : std::vector{list};
    listChosen = true;
}

void ToolState::keepTextChange(uint32_t fields)
{
    img::CharPatch p = textChange();
    p.fields &= fields;
    p.apply(textDefault);
    img::ParaPatch para = paraChange();
    if (fields != ~0u) para.fields &= img::ParaPatch::Alignment | img::ParaPatch::Direction;
    else {
        if (text.antialias != textShown.antialias) textDefault.antialias = text.antialias;
        if (listChosen) textDefault.lists = text.lists;
    }
    para.apply(textDefault);
}

img::ShapePreset ToolState::customShape(const ShapeSettings& s)
{
    if (s.custom) return *s.custom;
    static const img::ShapePreset first = img::builtinShapes().front().items.front();
    return first;
}

std::optional<img::ShapeStroke> ToolState::shapeStroke(const ShapeSettings& s)
{
    if (!s.stroke.isValid() || s.strokeWidth <= 0) return std::nullopt;
    img::ShapeStroke st;
    st.width = static_cast<float>(s.strokeWidth);
    st.color = toolRgb(s.stroke, true);
    st.paint = s.strokePaint;
    st.align = s.strokeAlign;
    st.cap = s.strokeCap;
    st.join = s.strokeJoin;
    if (s.strokeDash == 3) {
        st.dashes = s.customDashes;
        st.dashOffset = s.dashOffset;
    } else st.dashes = img::strokeDashes(s.strokeDash);
    return st;
}

std::array<double, 4> CloneSlot::matrix() const
{
    // Source → destination : échelle (avec les symétries), puis rotation ; la rotation est dans le sens inverse des
    // aiguilles d'une montre à l'écran (sens horaire en y vers le bas). La matrice voulue est l'inverse.
    const double sx = std::max(width / 100.0, 1e-3) * (flipH ? -1.0 : 1.0);
    const double sy = std::max(height / 100.0, 1e-3) * (flipV ? -1.0 : 1.0);
    const double a = -rotation * M_PI / 180.0;
    const double s = std::sin(a), c = std::cos(a);
    const double f[4] = {c * sx, -s * sy, s * sx, c * sy};
    const double det = f[0] * f[3] - f[1] * f[2];
    return {f[3] / det, -f[1] / det, -f[2] / det, f[0] / det};
}

// ---------------------------------------------------------------- outil Recadrage

namespace {
const char* const kLengthUnits[6] = {"px", "in", "cm", "mm", "pt", "pc"};
QString trimmed(double value, int decimals)
{
    QString t = QString::number(value, 'f', decimals);
    while (t.contains(QLatin1Char('.')) && (t.endsWith(QLatin1Char('0')) || t.endsWith(QLatin1Char('.')))) {
        const bool point = t.endsWith(QLatin1Char('.'));
        t.chop(1);
        if (point) break;
    }
    return t;
}
double lengthPixels(const CropLength& l, double dpi)
{
    const double points = Preferences::pointsPerInch();
    if (l.unit == CropLength::Columns) { // n colonnes et leurs n − 1 gouttières ; une fraction aussi
        const auto [width, gutter] = Preferences::columns();
        return (l.value * (width + gutter) - gutter) * dpi / points;
    }
    const double perUnit[6] = {1, dpi, dpi / 2.54, dpi / 25.4, dpi / points, dpi / (points / 12)};
    return l.value * perUnit[std::clamp(l.unit, 0, 5)];
}
// Une borne de 0,003 pouce vaut 0,00762 cm ou 0,0762 mm
int lengthDecimals(int unit) { return unit == 2 ? 5 : unit == 3 ? 4 : 3; }
QString lengthNumber(const CropLength& l) { return trimmed(l.value, lengthDecimals(l.unit)); }
double side3(double v) { return std::round(v * 1000) / 1000; }
} // namespace

double CropLength::pixels(double ppi) const { return lengthPixels(*this, ppi); }

CropLength CropLength::in(int other, double ppi) const
{
    if (other != Columns) return {pixels(ppi) / lengthPixels({1, other}, ppi), other};
    const auto [width, gutter] = Preferences::columns();
    return {(pixels(ppi) * Preferences::pointsPerInch() / ppi + gutter) / (width + gutter), other};
}

std::optional<CropSettings::Target> CropSettings::target(double dpi) const
{
    if (ratio != Size || width.value <= 0 || height.value <= 0) return std::nullopt;
    const double ppi = fieldPpi(), at = ppi > 0 ? ppi : dpi;
    return Target{lengthPixels(width, at), lengthPixels(height, at), ppi};
}

double CropSettings::ratioOf(QSize document, double dpi) const
{
    switch (ratio) {
    case Free: return 0;
    case Original: return document.isEmpty() ? 0 : double(document.width()) / document.height();
    case Sides: return sideHeight > 0 ? sideWidth / sideHeight : 0;
    case Size: break;
    }
    const auto t = target(dpi);
    return t ? t->width / t->height : 0;
}

void CropSettings::setSide(int side, double value)
{
    (side == 0 ? sideWidth : sideHeight) = value > 0 ? side3(std::clamp(value, 1.0, 300000.0)) : 0;
    ratio = sideWidth > 0 && sideHeight > 0 ? Sides : Free;
}

void CropSettings::clear()
{
    if (ratio == Size) width = height = {}, resolution = 0, perCentimeter = false; // l'unité revient aux pixels par pouce (PhotoCraft #11977)
    else ratio = Free, sideWidth = sideHeight = 0;
}

void CropSettings::swapFields()
{
    if (ratio == Size) std::swap(width, height);
    else std::swap(sideWidth, sideHeight);
}

bool CropSettings::swap(QSize document)
{
    if (ratio == Free) return false;
    if (ratio == Original) sideWidth = document.width(), sideHeight = document.height(), ratio = Sides;
    swapFields();
    return true;
}

void CropSettings::frontImage(QSize document, double dpi)
{
    ratio = Size;
    width = {double(document.width()), 0}, height = {double(document.height()), 0};
    resolution = std::round((perCentimeter ? dpi / 2.54 : dpi) * 100) / 100;
}

std::pair<double, double> CropLength::limits(double ppi) const
{
    // De 1 à 300 000 pixels à la résolution du champ, 72 px/in quand il est vide (PhotoCraft #27137), arrondis comme le
    // champ les montre : 0,003 à 1 000 pouces à 300 px/in
    const double at = ppi > 0 ? ppi : 72, step = std::pow(10, lengthDecimals(unit));
    const auto bound = [&](double pixels) { return std::round(CropLength{pixels, 0}.in(unit, at).value * step) / step; };
    return {bound(1), bound(300000)};
}

double CropSettings::fieldPpi() const { return resolution * (perCentimeter ? 2.54 : 1); }

void CropSettings::setPerCentimeter(bool on, double high, int decimals)
{
    if (on == perCentimeter) return;
    const double ppi = fieldPpi(), step = std::pow(10, decimals);
    perCentimeter = on;
    if (ppi <= 0) return;
    const double v = ppi / (on ? 2.54 : 1), most = std::floor(high / (on ? 2.54 : 1) * step) / step;
    resolution = std::min(std::round(v * step) / step, most);
}

CropLength CropSettings::parseLength(const QString& text, int unit)
{
    QString t = text.trimmed().toLower();
    if (t.endsWith(QLatin1String("po"))) t = t.chopped(2) + QLatin1String("in");
    for (int u = 0; u < 6; ++u)
        if (t.endsWith(QLatin1String(kLengthUnits[u]))) {
            unit = u;
            t.chop(2);
            break;
        }
    bool ok = false;
    const double v = t.trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
    return ok && std::isfinite(v) ? CropLength{v, unit} : CropLength{std::numeric_limits<double>::quiet_NaN(), unit};
}

CropLength CropSettings::parseSize(const QString& text, int unit)
{
    const QString t = text.trimmed();
    const bool columns = t.endsWith(QLatin1String("col"), Qt::CaseInsensitive);
    CropLength l = parseLength(columns ? t.chopped(3) : t, columns || unit == CropLength::Columns ? -1 : unit); // −1 : sans unité tapée
    if (columns && l.unit >= 0) l.value = std::numeric_limits<double>::quiet_NaN(); // « 2 cm col »
    if (l.unit < 0) l.unit = CropLength::Columns;
    return l;
}

QString CropSettings::unitSuffix(int unit)
{
    if (unit == CropLength::Columns) return QStringLiteral(" col");
    return QLatin1Char(' ') + QLatin1String(kLengthUnits[std::clamp(unit, 0, 5)]);
}

QString CropSettings::lengthText(const CropLength& l)
{
    return l.value > 0 ? lengthNumber(l) + unitSuffix(l.unit) : QString();
}

QString CropSettings::presetName() const
{
    if (ratio == Sides) return trimmed(sideWidth, 3) + QStringLiteral(" : ") + trimmed(sideHeight, 3);
    if (ratio != Size || width.value <= 0 || height.value <= 0) return {};
    QString name = (width.unit == height.unit ? lengthNumber(width) : lengthText(width)) + QStringLiteral(" x ") + lengthText(height);
    if (resolution > 0) name += QLatin1Char(' ') + trimmed(resolution, 2) + (perCentimeter ? QStringLiteral(" px/cm") : QLatin1Char(' ') + QCoreApplication::translate("CropSettings", "ppp"));
    return name;
}

QStringList CropSettings::save() const
{
    QStringList out{QString::number(ratio)};
    for (const double v : {sideWidth, sideHeight, width.value, double(width.unit), height.value, double(height.unit), resolution, double(perCentimeter)})
        out << QString::number(v, 'g', 12);
    return out;
}

void CropSettings::load(const QStringList& f)
{
    if (f.size() != 9) return;
    const auto number = [&](int i, double hi) { return std::clamp(f[i].toDouble(), 0.0, hi); };
    ratio = static_cast<Ratio>(static_cast<int>(number(0, 3)));
    sideWidth = number(1, 300000), sideHeight = number(2, 300000);
    if (ratio == Size) {
        width = {number(3, 1e9), static_cast<int>(number(4, 6))}, height = {number(5, 1e9), static_cast<int>(number(6, 6))};
        resolution = number(7, 1e9), perCentimeter = number(8, 1) > 0;
    }
    if (ratio == Sides && (sideWidth <= 0 || sideHeight <= 0)) ratio = Free;
}

bool CropSettings::samePreset(const CropSettings& o) const
{
    if (ratio != o.ratio) return false;
    if (ratio == Sides) return sideWidth == o.sideWidth && sideHeight == o.sideHeight;
    return ratio != Size || (width == o.width && height == o.height && resolution == o.resolution && perCentimeter == o.perCentimeter);
}

const std::vector<CropSettings>& CropSettings::presets()
{
    static const std::vector<CropSettings> list = [] {
        std::vector<CropSettings> v(2);
        v[1].ratio = Original;
        for (const auto& [w, h] : {std::pair{1, 1}, {4, 5}, {5, 7}, {2, 3}, {16, 9}}) {
            CropSettings& c = v.emplace_back();
            c.setSide(0, w), c.setSide(1, h);
        }
        const struct { double w, h; int unit; double dpi; } sizes[8] = {{4, 5, 1, 300}, {8.5, 11, 1, 300}, {1024, 768, 0, 92}, {1280, 800, 0, 113},
                                                                        {1366, 768, 0, 135}, {4, 6, 1, 300}, {5, 7, 1, 300}, {8, 10, 1, 300}};
        for (const auto& s : sizes) {
            CropSettings& c = v.emplace_back();
            c.ratio = Size, c.width = {s.w, s.unit}, c.height = {s.h, s.unit}, c.resolution = s.dpi;
        }
        return v;
    }();
    return list;
}

// Info-bulles enrichies (PhotoCraft #17389) : une ligne sur ce que fait l'outil
QString toolAbout(Tool tool)
{
    switch (tool) {
    case Tool::Move: return QCoreApplication::translate("Tools", "Déplace les calques et les pixels sélectionnés.");
    case Tool::Artboard: return QCoreApplication::translate("Tools", "Ajoute, déplace et redimensionne les plans de travail.");
    case Tool::RectMarquee: return QCoreApplication::translate("Tools", "Sélectionne un rectangle ; Maj pour un carré.");
    case Tool::EllipseMarquee: return QCoreApplication::translate("Tools", "Sélectionne une ellipse ; Maj pour un cercle.");
    case Tool::SingleRowMarquee: return QCoreApplication::translate("Tools", "Sélectionne une rangée de pixels sur toute la largeur de l'image.");
    case Tool::SingleColumnMarquee: return QCoreApplication::translate("Tools", "Sélectionne une colonne de pixels sur toute la hauteur de l'image.");
    case Tool::Lasso: return QCoreApplication::translate("Tools", "Sélectionne une forme tracée à main levée.");
    case Tool::PolygonLasso: return QCoreApplication::translate("Tools", "Sélectionne une forme à bords droits, un clic par sommet.");
    case Tool::MagneticLasso: return QCoreApplication::translate("Tools", "Sélectionne en suivant les contours que longe le pointeur.");
    case Tool::SelectionBrush: return QCoreApplication::translate("Tools", "Ajoute ou retire de la sélection au pinceau.");
    case Tool::ObjectSelection: return QCoreApplication::translate("Tools", "Sélectionne l'objet contenu dans le cadre ou le lasso tracé.");
    case Tool::QuickSelection: return QCoreApplication::translate("Tools", "Étend la sélection aux zones semblables à mesure que vous peignez.");
    case Tool::MagicWand: return QCoreApplication::translate("Tools", "Sélectionne d'un clic les pixels de couleur semblable.");
    case Tool::Crop: return QCoreApplication::translate("Tools", "Recadre ou agrandit la zone de travail, et peut la redresser.");
    case Tool::PerspectiveCrop: return QCoreApplication::translate("Tools", "Recadre une zone à quatre coins et redresse sa perspective.");
    case Tool::Slice: return QCoreApplication::translate("Tools", "Découpe l'image en tranches pour l'exportation.");
    case Tool::SliceSelect: return QCoreApplication::translate("Tools", "Choisit, déplace et redimensionne les tranches.");
    case Tool::Frame: return QCoreApplication::translate("Tools", "Trace un cadre qui contient et masque une image.");
    case Tool::Eyedropper: return QCoreApplication::translate("Tools", "Prend une couleur de l'image comme couleur de premier plan.");
    case Tool::ColorSampler: return QCoreApplication::translate("Tools", "Pose des points dont le panneau Informations montre les valeurs.");
    case Tool::Ruler: return QCoreApplication::translate("Tools", "Mesure les distances et les angles dans l'image.");
    case Tool::Note: return QCoreApplication::translate("Tools", "Épingle une note de texte sur l'image.");
    case Tool::Count: return QCoreApplication::translate("Tools", "Numérote les éléments sur lesquels vous cliquez, pour les compter.");
    case Tool::SpotHealing: return QCoreApplication::translate("Tools", "Efface les taches et les défauts à partir de la zone qui les entoure.");
    case Tool::Remove: return QCoreApplication::translate("Tools", "Peint sur un objet pour le retirer et reconstituer ce qu'il cachait.");
    case Tool::Healing: return QCoreApplication::translate("Tools", "Répare une zone avec les pixels d'un point source choisi.");
    case Tool::Patch: return QCoreApplication::translate("Tools", "Remplace une zone sélectionnée par les pixels d'une autre zone.");
    case Tool::ContentAwareMove: return QCoreApplication::translate("Tools", "Déplace une sélection et remplit le trou qu'elle laisse.");
    case Tool::RedEye: return QCoreApplication::translate("Tools", "Supprime d'un clic les yeux rouges des photos au flash.");
    case Tool::Brush: return QCoreApplication::translate("Tools", "Peint dans la couleur de premier plan avec la forme en cours.");
    case Tool::Pencil: return QCoreApplication::translate("Tools", "Peint des traits à bords nets, sans lissage.");
    case Tool::ColorReplacement: return QCoreApplication::translate("Tools", "Peint une nouvelle couleur sur les couleurs sous la forme.");
    case Tool::MixerBrush: return QCoreApplication::translate("Tools", "Peint avec une couleur humide qui se mêle à l'image.");
    case Tool::AdjustmentBrush: return QCoreApplication::translate("Tools", "Peint un réglage sur une partie de l'image.");
    case Tool::CloneStamp: return QCoreApplication::translate("Tools", "Peint une copie de l'image prise à un point source choisi.");
    case Tool::PatternStamp: return QCoreApplication::translate("Tools", "Peint avec un motif.");
    case Tool::HistoryBrush: return QCoreApplication::translate("Tools", "Repeint un état antérieur de l'image.");
    case Tool::ArtHistoryBrush: return QCoreApplication::translate("Tools", "Repeint un état antérieur avec des touches stylisées.");
    case Tool::Eraser: return QCoreApplication::translate("Tools", "Efface les pixels vers la transparence ou la couleur d'arrière-plan.");
    case Tool::BackgroundEraser: return QCoreApplication::translate("Tools", "Efface la couleur sous le centre de la forme et garde les contours.");
    case Tool::MagicEraser: return QCoreApplication::translate("Tools", "Efface d'un clic les pixels de couleur semblable.");
    case Tool::Gradient: return QCoreApplication::translate("Tools", "Remplit d'un passage entre des couleurs le long d'une ligne tracée.");
    case Tool::OutlineFill: return QCoreApplication::translate("Tools", "Remplit la forme que vous dessinez ou en trace le contour.");
    case Tool::PaintBucket: return QCoreApplication::translate("Tools", "Remplit de la couleur de premier plan les pixels de couleur semblable.");
    case Tool::Blur: return QCoreApplication::translate("Tools", "Adoucit la zone sur laquelle vous peignez.");
    case Tool::Sharpen: return QCoreApplication::translate("Tools", "Accentue la netteté de la zone sur laquelle vous peignez.");
    case Tool::Smudge: return QCoreApplication::translate("Tools", "Étale la couleur comme un doigt dans la peinture fraîche.");
    case Tool::Dodge: return QCoreApplication::translate("Tools", "Éclaircit la zone sur laquelle vous peignez.");
    case Tool::Burn: return QCoreApplication::translate("Tools", "Assombrit la zone sur laquelle vous peignez.");
    case Tool::Sponge: return QCoreApplication::translate("Tools", "Augmente ou diminue la saturation là où vous peignez.");
    case Tool::Pen: return QCoreApplication::translate("Tools", "Trace des tracés et des formes à partir de points d'ancrage et de courbes.");
    case Tool::FreeformPen: return QCoreApplication::translate("Tools", "Trace un tracé qui suit le pointeur.");
    case Tool::CurvaturePen: return QCoreApplication::translate("Tools", "Trace des tracés lisses à partir des points cliqués.");
    case Tool::AddAnchorPoint: return QCoreApplication::translate("Tools", "Ajoute un point d'ancrage à un tracé.");
    case Tool::DeleteAnchorPoint: return QCoreApplication::translate("Tools", "Supprime un point d'ancrage d'un tracé.");
    case Tool::ConvertPoint: return QCoreApplication::translate("Tools", "Fait passer un point d'ancrage d'un sommet à une courbe.");
    case Tool::Type: return QCoreApplication::translate("Tools", "Ajoute un texte qui court en travers de la page.");
    case Tool::VerticalType: return QCoreApplication::translate("Tools", "Ajoute un texte qui court de haut en bas de la page.");
    case Tool::VerticalTypeMask: return QCoreApplication::translate("Tools", "Crée une sélection en forme de texte vertical.");
    case Tool::HorizontalTypeMask: return QCoreApplication::translate("Tools", "Crée une sélection en forme de texte horizontal.");
    case Tool::PathSelection: return QCoreApplication::translate("Tools", "Choisit et déplace des tracés et des formes entiers.");
    case Tool::DirectSelection: return QCoreApplication::translate("Tools", "Choisit et déplace des points d'ancrage et des segments.");
    case Tool::Rectangle: return QCoreApplication::translate("Tools", "Trace des rectangles et des rectangles arrondis.");
    case Tool::EllipseShape: return QCoreApplication::translate("Tools", "Trace des ellipses et des cercles.");
    case Tool::Triangle: return QCoreApplication::translate("Tools", "Trace des triangles.");
    case Tool::Polygon: return QCoreApplication::translate("Tools", "Trace des formes avec le nombre de côtés choisi.");
    case Tool::Star: return QCoreApplication::translate("Tools", "Trace des étoiles avec le nombre de branches choisi.");
    case Tool::Line: return QCoreApplication::translate("Tools", "Trace des lignes droites et des flèches.");
    case Tool::CustomShape: return QCoreApplication::translate("Tools", "Trace une forme de la bibliothèque de formes.");
    case Tool::Hand: return QCoreApplication::translate("Tools", "Fait défiler la vue en la faisant glisser.");
    case Tool::RotateView: return QCoreApplication::translate("Tools", "Fait pivoter la vue sans changer l'image.");
    case Tool::Zoom: return QCoreApplication::translate("Tools", "Agrandit ou réduit la vue là où vous cliquez.");
    }
    return {};
}
