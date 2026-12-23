#include "paintcursors.h"

#include "icons.h"
#include "toolstate.h"
#include "core/brushcursor.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>
#include <functional>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

CapsLock::CapsLock()
{
    if (qApp) qApp->installEventFilter(this);
}

CapsLock& CapsLock::instance()
{
    static CapsLock* self = new CapsLock; // vit autant que l'application
    return *self;
}

bool CapsLock::read() const
{
#ifdef Q_OS_WIN
    return (GetKeyState(VK_CAPITAL) & 1) != 0;
#else
    return seen_ && last_;
#endif
}

bool CapsLock::on() const
{
    return forced_.value_or(read());
}

void CapsLock::force(std::optional<bool> state)
{
    const bool before = on();
    forced_ = state;
    if (on() != before) emit changed();
}

bool CapsLock::eventFilter(QObject*, QEvent* event)
{
    if (event->type() != QEvent::KeyPress && event->type() != QEvent::KeyRelease) return false;
    const auto* key = static_cast<QKeyEvent*>(event);
    if (!key->spontaneous()) return false;
    const bool before = on();
#ifndef Q_OS_WIN
    // X11 et Wayland : le bit 1 des modificateurs natifs est le verrou, dans l'état d'avant la touche
    const bool locked = key->nativeModifiers() & 2;
    if (key->key() == Qt::Key_CapsLock) {
        if (event->type() == QEvent::KeyPress && !key->isAutoRepeat()) last_ = !locked, seen_ = true;
    } else {
        last_ = locked, seen_ = true;
    }
#endif
    if (on() != before) emit changed();
    return false;
}

namespace paintcursors {
namespace {

constexpr int kHaloAlpha = 64; // PhotoCraft, TONED_HALO_ALPHA

QColor line(bool dark)
{
    return dark ? QColor(Qt::black) : QColor(Qt::white);
}

QColor halo(bool dark)
{
    return dark ? QColor(255, 255, 255, kHaloAlpha) : QColor(0, 0, 0, kHaloAlpha);
}

// Traits d'un point de large sur un halo d'un point de plus de chaque côté
void strokeLines(QPainter& p, const QLineF* lines, int count, bool dark)
{
    p.setPen(QPen(halo(dark), 3, Qt::SolidLine, Qt::FlatCap));
    p.drawLines(lines, count);
    p.setPen(QPen(line(dark), 1, Qt::SolidLine, Qt::FlatCap));
    p.drawLines(lines, count);
}

QCursor centred(int half, qreal ratio, const std::function<void(QPainter&, QPointF)>& paint)
{
    QPixmap image(QSize(2 * half + 1, 2 * half + 1) * ratio);
    image.setDevicePixelRatio(ratio);
    image.fill(Qt::transparent);
    QPainter p(&image);
    // Le point actif est le pixel du milieu : le dessin se centre sur son centre
    paint(p, QPointF(half + 0.5, half + 0.5));
    p.end();
    return QCursor(image, half, half);
}

} // namespace

void paintRing(QPainter& p, const QPainterPath& outline, double haloWidth, bool dark)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(Qt::NoBrush);
    // Les raccords arrondis évitent les pics aux angles aigus des pointes fines.
    p.setPen(QPen(halo(dark), haloWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(outline);
    p.setPen(QPen(line(dark), haloWidth / 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(outline);
    p.restore();
}

void paintCentre(QPainter& p, QPointF at, bool dark)
{
    const QLineF lines[] = {{at - QPointF(kCentreArm, 0), at + QPointF(kCentreArm, 0)}, {at - QPointF(0, kCentreArm), at + QPointF(0, kCentreArm)}};
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    strokeLines(p, lines, 2, dark);
    p.restore();
}

void paintSmallTipArms(QPainter& p, QPointF at, double extent, bool dark)
{
    const double from = std::max(extent, 0.0) + kSmallTipGap, to = from + kSmallTipArm;
    QLineF lines[4];
    int n = 0;
    for (const QPointF d : {QPointF(1, 0), QPointF(-1, 0), QPointF(0, 1), QPointF(0, -1)}) lines[n++] = QLineF(at + d * from, at + d * to);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    strokeLines(p, lines, 4, dark);
    p.restore();
}

void paintPrecise(QPainter& p, QPointF at)
{
    // Point d'un pixel, bras de 3,5 à 8,5 points du centre ; le halo blanc dépasse d'un point partout, bouts compris, et
    // laisse le vide entre le point et les bras (PhotoCraft, precise_crosshair). Des rectangles pleins : nets à toute échelle
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(Qt::NoPen);
    for (const double grow : {1.0, 0.0}) {
        p.setBrush(grow > 0 ? QColor(Qt::white) : QColor(Qt::black));
        const double w = 0.5 + grow;
        p.drawRect(QRectF(at.x() - w, at.y() - w, 2 * w, 2 * w));
        const double from = 3.5 - grow, to = 8.5 + grow;
        p.drawRect(QRectF(at.x() + from, at.y() - w, to - from, 2 * w));
        p.drawRect(QRectF(at.x() - to, at.y() - w, to - from, 2 * w));
        p.drawRect(QRectF(at.x() - w, at.y() + from, 2 * w, to - from));
        p.drawRect(QRectF(at.x() - w, at.y() - to, 2 * w, to - from));
    }
    p.restore();
}

void paintToolIcon(QPainter& p, const QString& icon, QPointF at, qreal ratio)
{
    // L'icône blanche décalée d'un point dans les huit directions fait le halo de la noire
    const int side = static_cast<int>(std::lround(kIconSide * ratio));
    const auto scaled = [&](const QColor& c) {
        QPixmap pm = icons::pixmap(icon, side, c);
        pm.setDevicePixelRatio(ratio);
        return pm;
    };
    const QPixmap white = scaled(Qt::white), black = scaled(Qt::black);
    const QPointF corner = at - QPointF(kIconSide / 2.0, kIconSide / 2.0);
    for (int dx = -1; dx <= 1; ++dx)
        for (int dy = -1; dy <= 1; ++dy)
            if (dx || dy) p.drawPixmap(corner + QPointF(dx, dy), white);
    p.drawPixmap(corner, black);
}

QCursor precise(qreal ratio)
{
    return centred(10, ratio, [](QPainter& p, QPointF at) { paintPrecise(p, at); });
}

QCursor toolIcon(const QString& icon, qreal ratio)
{
    return centred(kIconSide / 2 + 1, ratio, [&](QPainter& p, QPointF at) { paintToolIcon(p, icon, at, ratio); });
}

QCursor sampleTarget(qreal ratio)
{
    // PhotoCraft (sample_target) : cercle de 5 points de rayon au trait le plus gras, blanc sur halo noir, croix au centre
    return centred(8, ratio, [](QPainter& p, QPointF at) {
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(Qt::black, 3));
        p.drawEllipse(at, 5.0, 5.0);
        const QLineF lines[] = {{at - QPointF(kCentreArm, 0), at + QPointF(kCentreArm, 0)}, {at - QPointF(0, kCentreArm), at + QPointF(0, kCentreArm)}};
        p.setPen(QPen(Qt::black, 3, Qt::SolidLine, Qt::FlatCap));
        p.drawLines(lines, 2);
        p.setPen(QPen(Qt::white, 1));
        p.drawEllipse(at, 5.0, 5.0);
        p.setPen(QPen(Qt::white, 1, Qt::SolidLine, Qt::FlatCap));
        p.drawLines(lines, 2);
    });
}

QPixmap preview(bool painting, int cursor, bool centre, int weight, qreal ratio)
{
    // 65 × 38 points ; trait d'exemple de 5 points de large, rouge pour la peinture, cyan pour les autres outils ; le
    // curseur est posé au bout du trait
    const QSize size(65, 38);
    QPixmap image(size * ratio);
    image.setDevicePixelRatio(ratio);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    const QPointF end = painting ? QPointF(46, 19) : QPointF(42, 22);
    QPainterPath stroke(QPointF(7, 28));
    stroke.lineTo(25, 21);
    stroke.lineTo(end);
    p.setPen(QPen(painting ? QColor(255, 0, 0) : QColor(0, 255, 255), 5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawPath(stroke);
    // Le bout du trait tombe sur un centre de pixel, comme le point actif d'un curseur
    const QPointF at(std::floor(end.x()) + 0.5, std::floor(end.y()) + 0.5);
    if (!painting) {
        if (cursor == 1) {
            // Croix ouverte des autres outils : bras de 2 à 9 points, noirs sur halo blanc
            QLineF lines[4];
            int n = 0;
            for (const QPointF d : {QPointF(1, 0), QPointF(-1, 0), QPointF(0, 1), QPointF(0, -1)}) lines[n++] = QLineF(at + d * 2, at + d * 9);
            p.setPen(QPen(Qt::white, 3.2, Qt::SolidLine, Qt::FlatCap));
            p.drawLines(lines, 4);
            p.setPen(QPen(Qt::black, 1.2, Qt::SolidLine, Qt::FlatCap));
            p.drawLines(lines, 4);
        } else {
            // La Pipette, sa pointe (en bas à gauche de l'icône) sur le point actif
            const int side = static_cast<int>(std::lround(kIconSide * ratio));
            const auto scaled = [&](const QColor& c) {
                QPixmap pm = icons::pixmap(QStringLiteral("pipette"), side, c);
                pm.setDevicePixelRatio(ratio);
                return pm;
            };
            const QPixmap white = scaled(Qt::white), black = scaled(Qt::black);
            const QPointF corner = at - QPointF(2, 22);
            for (int dx = -1; dx <= 1; ++dx)
                for (int dy = -1; dy <= 1; ++dy)
                    if (dx || dy) p.drawPixmap(corner + QPointF(dx, dy), white);
            p.drawPixmap(corner, black);
        }
        return image;
    }
    switch (static_cast<img::PaintingCursor>(std::clamp(cursor, 0, 3))) {
    case img::PaintingCursor::Standard: paintToolIcon(p, QLatin1String(toolInfo(Tool::Brush).icon), at, ratio); break;
    case img::PaintingCursor::Precise: paintPrecise(p, at); break;
    case img::PaintingCursor::NormalTip:
    case img::PaintingCursor::FullSizeTip: {
        // Cercle de 5 ou 10 points de rayon, blanc sur halo noir : il n'a pas d'image sous lui pour choisir sa couleur.
        // Le bord extérieur reste celui du trait le plus gras
        const double width = img::brushOutlineWidth(weight);
        const double radius = (cursor == 3 ? 10 : 5) + (3 - width) / 2;
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(Qt::black, width));
        p.drawEllipse(at, radius, radius);
        p.setPen(QPen(Qt::white, width / 3));
        p.drawEllipse(at, radius, radius);
        if (centre) {
            const QLineF lines[] = {{at - QPointF(kCentreArm, 0), at + QPointF(kCentreArm, 0)}, {at - QPointF(0, kCentreArm), at + QPointF(0, kCentreArm)}};
            p.setPen(QPen(Qt::black, 3, Qt::SolidLine, Qt::FlatCap));
            p.drawLines(lines, 2);
            p.setPen(QPen(Qt::white, 1, Qt::SolidLine, Qt::FlatCap));
            p.drawLines(lines, 2);
        }
        break;
    }
    }
    return image;
}

} // namespace paintcursors
