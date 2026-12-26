// Touches de chiffre (PhotoCraft, opacity_keys.rs) : 1 à 9 donnent 10 à 90 %, 0 donne 100 % ; deux chiffres tapés à la suite, la
// valeur exacte. L'outil décide de ce qu'elles règlent : l'opacité (Maj : le flux) de sa forme, celle du dégradé ou du pot de
// peinture, une tolérance, ou l'opacité des calques choisis (Maj : leur fond) quand il n'a pas d'opacité à lui. Alt + chiffre règle
// le lissage.
#include "canvaswidget.h"

#include "toolstate.h"

#include <QGuiApplication>
#include <QKeyEvent>

namespace {
enum class DigitTarget { Brush, Pencil, Opacity, Tolerance, Mixer, Layer, Exposure, None };

DigitTarget digitTarget(const ToolState& t)
{
    switch (t.tool) {
    case Tool::Brush: case Tool::Eraser: case Tool::CloneStamp: case Tool::HistoryBrush: case Tool::AdjustmentBrush: return DigitTarget::Brush;
    case Tool::Pencil: case Tool::ArtHistoryBrush: return DigitTarget::Pencil; // sans flux : Maj aussi règle l'opacité (PhotoCraft #31978)
    case Tool::Gradient: case Tool::PaintBucket: case Tool::MagicEraser: return DigitTarget::Opacity;
    case Tool::BackgroundEraser: case Tool::ColorReplacement: return DigitTarget::Tolerance;
    case Tool::MixerBrush: return DigitTarget::Mixer;
    case Tool::Burn: return DigitTarget::Exposure; // Densité − n'a pas de touches (PhotoCraft #33261)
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
