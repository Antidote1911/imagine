// Touches de chiffre (PhotoCraft, opacity_keys.rs) : 1 à 9 donnent 10 à 90 %, 0 donne 100 % ; deux chiffres tapés à la suite, la
// valeur exacte. L'outil décide de ce qu'elles règlent : l'opacité (Maj : le flux) de sa forme, celle du dégradé ou du pot de
// peinture, une tolérance, ou l'opacité des calques choisis (Maj : leur fond) quand il n'a pas d'opacité à lui. Alt + chiffre règle
// le lissage. Puis les touches de mode de fusion (PhotoCraft, blend_keys.rs).
#include "canvaswidget.h"

#include "actionrecorder.h"
#include "blendcombo.h"
#include "session.h"
#include "toolstate.h"

#include "core/blendnative.h"

#include <QComboBox>
#include <QGuiApplication>
#include <QKeyEvent>

#include <algorithm>
#include <array>
#include <optional>
#include <vector>

namespace {
enum class DigitTarget { Brush, Pencil, Opacity, Tolerance, Mixer, Layer, Exposure, Strength, None };

DigitTarget digitTarget(const ToolState& t)
{
    switch (t.tool) {
    case Tool::Brush: case Tool::Eraser: case Tool::CloneStamp: case Tool::HistoryBrush: case Tool::AdjustmentBrush: return DigitTarget::Brush;
    case Tool::Pencil: case Tool::ArtHistoryBrush: return DigitTarget::Pencil; // sans flux : Maj aussi règle l'opacité (PhotoCraft #31978)
    case Tool::Gradient: case Tool::PaintBucket: case Tool::MagicEraser: return DigitTarget::Opacity;
    case Tool::BackgroundEraser: case Tool::ColorReplacement: return DigitTarget::Tolerance;
    case Tool::MixerBrush: return DigitTarget::Mixer;
    case Tool::Burn: return DigitTarget::Exposure; // Densité − n'a pas de touches (PhotoCraft #33261)
    case Tool::Blur: return DigitTarget::Strength; // Netteté et Doigt n'ont pas de touches
    default: return t.painting() ? DigitTarget::None : DigitTarget::Layer; // leur nombre est une intensité, une exposition ou une tolérance
    }
}
} // namespace

// Le chiffre de la touche. La rangée du haut se lit par la place de la touche : Maj + 1 y donne « ! », et sur un clavier français
// c'est la touche seule qui donne « & »
int digitOfKey(const QKeyEvent& e)
{
    if (e.key() >= Qt::Key_0 && e.key() <= Qt::Key_9) return e.key() - Qt::Key_0;
    if (e.modifiers() & Qt::KeypadModifier) return -1;
#ifdef Q_OS_WIN
    const quint32 v = e.nativeVirtualKey();
    return v >= '0' && v <= '9' ? static_cast<int>(v - '0') : -1;
#else
    const QString platform = QGuiApplication::platformName();
    if (platform != QLatin1String("xcb") && !platform.startsWith(QLatin1String("wayland"))) return -1;
    const quint32 code = e.nativeScanCode(); // numéros X11 : 10 à 18 pour 1 à 9, 19 pour 0
    return code >= 10 && code <= 19 ? static_cast<int>((code - 9) % 10) : -1;
#endif
}

bool CanvasWidget::digitKey(const QKeyEvent* e)
{
    const Qt::KeyboardModifiers mods = e->modifiers() & ~(Qt::KeypadModifier | Qt::GroupSwitchModifier);
    if (e->isAutoRepeat() || drag_ != Drag::None || isTransforming() || (mods & ~(Qt::ShiftModifier | Qt::AltModifier))) return false;
    const int digit = digitOfKey(*e);
    if (digit < 0) return false;
    ToolState& t = *tools_;
    const auto changed = [this] {
        emit toolOptionsChanged();
        emit brushResized(); // les panneaux de forme montrent les mêmes valeurs
        update();
    };
    if (mods & Qt::AltModifier) {
        const bool field = t.tool == Tool::Brush || t.tool == Tool::Pencil || t.tool == Tool::Eraser || t.tool == Tool::MixerBrush;
        if (mods != Qt::AltModifier || !field) return false;
        firstDigit_.reset(); // 4, Alt + 3, 5 : 50 %, pas 45 %
        t.activeBrush().smoothing.enabled = true;
        t.activeBrush().smoothing.amount = digit ? static_cast<float>(digit) / 10 : 1.0f;
        changed();
        return true;
    }
    const DigitTarget target = digitTarget(t);
    if (target == DigitTarget::None) return false;
    bool second = mods & Qt::ShiftModifier;
    constexpr qint64 kPairMs = 800; // deux chiffres plus proches font une valeur exacte
    const qint64 now = static_cast<qint64>(e->timestamp());
    int percent = digit ? digit * 10 : 100;
    if (firstDigit_ && firstDigit_->second == second && now >= firstDigit_->at && now - firstDigit_->at < kPairMs) {
        percent = firstDigit_->digit * 10 + digit;
        firstDigit_.reset();
    } else {
        firstDigit_ = FirstDigit{digit, second, now};
    }
    const float v = static_cast<float>(percent) / 100;
    switch (target) {
    case DigitTarget::Brush:
    case DigitTarget::Pencil: {
        img::BrushSettings& b = t.activeBrush();
        // Avec l'accumulation, les rôles s'échangent ; la gomme en Crayon ou en Pavé n'en a pas
        if (target == DigitTarget::Brush && b.buildUp && !(t.tool == Tool::Eraser && t.eraserMode != EraserMode::Brush)) second = !second;
        if (second && target == DigitTarget::Brush) b.flow = std::max(v, 0.01f);
        else b.opacity = percent == 0 && (t.tool == Tool::Brush || target == DigitTarget::Pencil) ? 1.0f : std::max(v, 0.01f); // 00 : 100 %
        break;
    }
    case DigitTarget::Opacity:
        if (t.tool == Tool::MagicEraser) t.magicEraser.opacity = percent ? percent : t.magicEraser.opacity;
        else if (t.tool == Tool::PaintBucket) t.bucket.opacity = percent ? percent : 100;
        else if (!second) t.gradient.opacity = std::max(percent, 1);
        break;
    case DigitTarget::Tolerance:
        if (!second && percent) t.retouchSettings(t.tool).retouch.tolerance = v;
        break;
    case DigitTarget::Exposure:
        if (!second && percent) t.retouchSettings(t.tool).retouch.exposure = v;
        break;
    case DigitTarget::Strength: t.retouchSettings(t.tool).retouch.strength = percent ? v : 1; break; // Maj aussi ; 00 : 100 % (PhotoCraft #33384)
    case DigitTarget::Mixer: (second ? t.mixer.flow : t.mixer.wet) = v; break;
    case DigitTarget::Layer: {
        const std::vector<int> chosen = session_->doc().selectedLayers();
        if (chosen.empty() || (chosen.size() == 1 && (session_->doc().layer(chosen[0]).background || (session_->doc().layer(chosen[0]).allLocks() & img::LockAll)))) return true;
        emit layerOpacityTyped(percent, second);
        return true;
    }
    case DigitTarget::None: return false;
    }
    changed();
    return true;
}

namespace {
// Maj + Alt + lettre, comme dans Photoshop
std::optional<img::BlendMode> blendOfLetter(int key)
{
    using enum img::BlendMode;
    static constexpr std::pair<int, img::BlendMode> kLetters[] = {
        {Qt::Key_N, Normal}, {Qt::Key_I, Dissolve}, {Qt::Key_P, PassThrough}, {Qt::Key_K, Darken}, {Qt::Key_M, Multiply}, {Qt::Key_B, ColorBurn},
        {Qt::Key_A, LinearBurn}, {Qt::Key_G, Lighten}, {Qt::Key_S, Screen}, {Qt::Key_D, ColorDodge}, {Qt::Key_W, Add}, {Qt::Key_O, Overlay},
        {Qt::Key_F, SoftLight}, {Qt::Key_H, HardLight}, {Qt::Key_V, VividLight}, {Qt::Key_J, LinearLight}, {Qt::Key_Z, PinLight}, {Qt::Key_L, HardMix},
        {Qt::Key_E, Difference}, {Qt::Key_X, Exclusion}, {Qt::Key_U, Hue}, {Qt::Key_T, Saturation}, {Qt::Key_C, Color}, {Qt::Key_Y, Luminosity},
        {Qt::Key_Q, Behind}, {Qt::Key_R, Clear}};
    for (const auto& [letter, mode] : kLetters)
        if (letter == key) return mode;
    return std::nullopt;
}

// Maj + « + » ou « − » : le mode suivant ou précédent. Selon le clavier, Maj donne « = », « + » ou « _ »
int blendStepOf(int key) { return key == Qt::Key_Plus || key == Qt::Key_Equal ? 1 : key == Qt::Key_Minus || key == Qt::Key_Underscore ? -1 : 0; }

// Où vont ces touches selon l'outil : son propre menu Mode, rien (son mode n'a pas de touches, elles ne vont pas au calque),
// les calques choisis, quelques lettres pour le calque actif (Remplacement de couleur), ou le court menu de la Goutte d'eau
enum class BlendTarget { Tool, Nothing, Layers, LayerLetters, Blur };

BlendTarget blendTarget(Tool tool)
{
    switch (tool) {
    case Tool::Brush: case Tool::Pencil: case Tool::PaintBucket: case Tool::Gradient: case Tool::CloneStamp: case Tool::PatternStamp:
    case Tool::HistoryBrush: case Tool::Healing: return BlendTarget::Tool;
    case Tool::SpotHealing: case Tool::Sharpen: case Tool::Smudge: case Tool::Dodge: case Tool::Burn: case Tool::Sponge:
    case Tool::ArtHistoryBrush: case Tool::OutlineFill: return BlendTarget::Nothing; // le Remplissage de contour, propre à Imagine, a son Mode
    case Tool::ColorReplacement: return BlendTarget::LayerLetters; // PhotoCraft #11928
    case Tool::Blur: return BlendTarget::Blur;
    default: return BlendTarget::Layers;
    }
}
} // namespace

bool CanvasWidget::takesBlendKey(const QKeyEvent& e) const
{
    // La transformation manuelle laisse ces touches à l'outil. Les déformations de la marionnette et de la perspective les gardent.
    if ((drag_ != Drag::None && drag_ != Drag::Transform) || isPuppetWarping() || isPerspectiveWarping() || isEditingText()) return false;
    const Qt::KeyboardModifiers mods = e.modifiers() & ~(Qt::KeypadModifier | Qt::GroupSwitchModifier);
    if (mods == Qt::ShiftModifier) return blendStepOf(e.key()) != 0;
    return mods == (Qt::ShiftModifier | Qt::AltModifier) && blendOfLetter(e.key());
}

// Un pas ou une lettre pour les calques choisis, en une étape. Le pas part du mode du calque actif et passe les modes grisés ;
// l'Arrière-plan reste Normal, Transfert ne va qu'aux groupes. single : seulement quand un seul calque est choisi
void CanvasWidget::layerBlendKey(int step, std::optional<img::BlendMode> letter, bool single)
{
    const img::Document& d = session_->doc();
    const img::Layer* active = d.activeLayer();
    const std::vector<int> chosen = d.selectedLayers();
    if (!active || chosen.empty() || (single && chosen.size() != 1)) return;
    if ((step || chosen.size() == 1) && active->background) return;
    QComboBox list; // la liste du panneau Calques
    fillBlendModes(&list);
    setPassThroughOffered(&list, active->group);
    greyBlendModes(&list, img::greyedModes(d.color.format));
    selectBlendMode(&list, active->blend);
    const int row = blendRow(&list, step, letter.value_or(img::BlendMode::Normal));
    if (row < 0) return;
    const auto picked = static_cast<img::BlendMode>(list.itemData(row).toInt());
    session_->setSelectedBlend(picked);
    recorder::add({.kind = recorder::Kind::SetLayer, .v = {-1, double(picked)}});
}

// Vraie dès que la touche en est une, même sans effet : sa lettre ne choisit alors pas d'outil
bool CanvasWidget::blendKey(const QKeyEvent* e)
{
    if (!takesBlendKey(*e)) return false;
    if (e->isAutoRepeat()) return true;
    using enum img::BlendMode;
    const std::optional<img::BlendMode> letter = e->modifiers() & Qt::AltModifier ? blendOfLetter(e->key()) : std::nullopt;
    const int step = letter ? 0 : blendStepOf(e->key());
    switch (blendTarget(tools_->tool)) {
    case BlendTarget::Nothing: break;
    case BlendTarget::Tool: emit toolModeKey(step, letter.value_or(Normal)); break;
    case BlendTarget::Layers: layerBlendKey(step, letter, false); break;
    case BlendTarget::LayerLetters:
        if (letter == Normal || letter == Multiply || letter == Hue || letter == Luminosity) layerBlendKey(0, letter, true);
        break;
    case BlendTarget::Blur: { // sans étape d'historique ; la lettre d'un mode que son menu n'a pas va au calque (PhotoCraft #33380)
        static constexpr std::array kModes = {Normal, Darken, Lighten, Hue, Saturation, Color, Luminosity}; // l'ordre du menu
        img::BlendMode& own = tools_->retouchSettings(Tool::Blur).retouch.mode;
        if (step) {
            const auto at = std::ranges::find(kModes, own);
            const int n = static_cast<int>(kModes.size()), i = at == kModes.end() ? 0 : static_cast<int>(at - kModes.begin());
            own = kModes[static_cast<size_t>((i + step + n) % n)];
        } else if (std::ranges::find(kModes, *letter) != kModes.end()) {
            own = *letter;
        } else {
            layerBlendKey(0, letter, true);
            break;
        }
        emit toolOptionsChanged();
        break;
    }
    }
    return true;
}
