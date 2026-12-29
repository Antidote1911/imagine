#include "paintcursors.h"

#include "icons.h"
#include "toolstate.h"
#include "core/brushcursor.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QHash>
#include <QKeyEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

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

// Curseur gardé sous un nom ; box : ce qu'il couvre autour du point actif, en points
QCursor kept(const QString& name, QRect box, qreal ratio, const std::function<void(QPainter&)>& paint)
{
    static QHash<QString, QCursor> made;
    const QString key = name + QLatin1Char('@') + QString::number(ratio);
    if (const auto it = made.constFind(key); it != made.constEnd()) return *it;
    QPixmap image(box.size() * ratio);
    image.setDevicePixelRatio(ratio);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(QPointF(-box.topLeft()) + QPointF(0.5, 0.5)); // le centre du pixel actif
    paint(p);
    p.end();
    if (made.size() > 256) made.clear(); // le cercle du Lasso magnétique change à chaque zoom
    return *made.insert(key, QCursor(image, -box.left(), -box.top()));
}

// Icône de side points, coin en haut à gauche à corner, d'une encre sur un halo d'un point dans les huit directions
void paintIcon(QPainter& p, const QString& icon, double side, QPointF corner, qreal ratio, QColor ink, QColor around)
{
    const auto scaled = [&](const QColor& c) {
        QPixmap pm = icons::pixmap(icon, static_cast<int>(std::lround(side * ratio)), c);
        pm.setDevicePixelRatio(ratio);
        return pm;
    };
    const QPixmap under = scaled(around), over = scaled(ink);
    for (int dx = -1; dx <= 1; ++dx)
        for (int dy = -1; dy <= 1; ++dy)
            if (dx || dy) p.drawPixmap(corner + QPointF(dx, dy), under);
    p.drawPixmap(corner, over);
}

void paintArrow(QPainter& p, bool hollow)
{
    static const QPolygonF shape({{0, 0}, {0, 16}, {3.6, 12.6}, {6.8, 19}, {9.6, 17.8}, {6.6, 11.6}, {11.5, 11.5}});
    p.setPen(QPen(hollow ? Qt::black : Qt::white, 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(hollow ? Qt::white : Qt::black);
    p.drawPolygon(shape);
}

// Traits noirs sur halo blanc
void paintStrokes(QPainter& p, const QPainterPath& path)
{
    p.setBrush(Qt::NoBrush);
    for (const auto& [color, width] : {std::pair(Qt::white, 3), std::pair(Qt::black, 1)}) {
        p.setPen(QPen(color, width, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
        p.drawPath(path);
    }
}

// Cercle et croix au centre, blancs sur halo noir
void paintTarget(QPainter& p, QPointF at, double radius)
{
    p.setBrush(Qt::NoBrush);
    const QLineF lines[] = {{at - QPointF(kCentreArm, 0), at + QPointF(kCentreArm, 0)}, {at - QPointF(0, kCentreArm), at + QPointF(0, kCentreArm)}};
    for (const auto& [color, width] : {std::pair(Qt::black, 3), std::pair(Qt::white, 1)}) {
        p.setPen(QPen(color, width));
        p.drawEllipse(at, radius, radius);
        p.setPen(QPen(color, width, Qt::SolidLine, Qt::FlatCap));
        p.drawLines(lines, 2);
    }
}

// Signe centré en at, traits d'un point sur un halo d'un point de plus (PhotoCraft, pointer_art.rs badge)
void paintMark(QPainter& p, QPointF at, Mark mark, QColor ink, QColor around)
{
    constexpr double h = 3.5; // demi-côté
    const double d = 0.8 * h, s = h * std::sqrt(0.5);
    QPainterPath path;
    const auto stroke = [&](QPointF a, QPointF b) {
        path.moveTo(at + a);
        path.lineTo(at + b);
    };
    switch (mark) {
    case Mark::None: return;
    case Mark::Star:
        stroke({-s, -s}, {s, s});
        stroke({-s, s}, {s, -s});
        [[fallthrough]];
    case Mark::Add: stroke({0, -h}, {0, h}); [[fallthrough]];
    case Mark::Subtract: stroke({-h, 0}, {h, 0}); break;
    case Mark::Intersect:
        stroke({-d, -d}, {d, d});
        stroke({-d, d}, {d, -d});
        break;
    case Mark::Close: path.addEllipse(at, d, d); break;
    case Mark::Continue: stroke({-0.7 * h, h}, {0.7 * h, -h}); break;
    case Mark::Arrow:
        stroke({-h, 0}, {h, 0});
        stroke({h, 0}, {0.4 * h, -0.6 * h});
        stroke({h, 0}, {0.4 * h, 0.6 * h});
        break;
    case Mark::Scissors:
        stroke({h, -0.5 * h}, {-h, 0.5 * h});
        stroke({h, 0.5 * h}, {-h, -0.5 * h});
        for (const double y : {-0.5 * h, 0.5 * h}) path.addEllipse(at + QPointF(-h, y), 0.35 * h, 0.35 * h);
        break;
    case Mark::Copy: // une feuille derrière une autre
        for (const double off : {-h / 3, h / 3}) path.addRect(QRectF(at + QPointF(off - 0.7 * h, off - 0.7 * h), QSizeF(1.4 * h, 1.4 * h)));
        break;
    }
    p.setBrush(Qt::NoBrush);
    for (const auto& [color, width] : {std::pair(around, 3), std::pair(ink, 1)}) {
        p.setPen(QPen(color, width, Qt::SolidLine, Qt::FlatCap));
        p.drawPath(path);
    }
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
    paintIcon(p, icon, kIconSide, at - QPointF(kIconSide / 2.0, kIconSide / 2.0), ratio, Qt::black, Qt::white);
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
    return circle(5, ratio);
}

void paintCross(QPainter& p, QPointF at)
{
    QLineF lines[4];
    int n = 0;
    for (const QPointF d : {QPointF(1, 0), QPointF(-1, 0), QPointF(0, 1), QPointF(0, -1)}) lines[n++] = QLineF(at + d * 2, at + d * 9);
    p.setPen(QPen(Qt::white, 3.2, Qt::SolidLine, Qt::FlatCap));
    p.drawLines(lines, 4);
    p.setPen(QPen(Qt::black, 1.2, Qt::SolidLine, Qt::FlatCap));
    p.drawLines(lines, 4);
}

QCursor cross(qreal ratio)
{
    return kept(QStringLiteral("croix"), QRect(-10, -10, 21, 21), ratio, [](QPainter& p) { paintCross(p, {}); });
}

QCursor crossWithIcon(const QString& icon, qreal ratio)
{
    return kept(QStringLiteral("croix/") + icon, QRect(-10, -10, 36, 36), ratio, [&](QPainter& p) {
        paintCross(p, {});
        paintIcon(p, icon, 14, {10, 10}, ratio, Qt::black, Qt::white);
    });
}

QCursor crossWithMark(Mark mark, qreal ratio)
{
    return kept(QStringLiteral("croix-signe/%1").arg(static_cast<int>(mark)), QRect(-10, -10, 28, 28), ratio, [&](QPainter& p) {
        paintCross(p, {});
        paintMark(p, {12, 12}, mark, Qt::black, Qt::white);
    });
}

QCursor arrowWithIcon(const QString& icon, qreal ratio, Mark mark)
{
    const int more = mark == Mark::None ? 0 : 4; // le signe, au coin de l'icône, en dépasse
    return kept(QStringLiteral("fleche/%1/%2").arg(icon).arg(static_cast<int>(mark)), QRect(-2, -2, 33 + more, 35 + more), ratio, [&](QPainter& p) {
        paintIcon(p, icon, 18, {10, 12}, ratio, Qt::white, Qt::black);
        paintMark(p, {28, 30}, mark, Qt::white, Qt::black);
        paintArrow(p, false);
    });
}

QCursor arrowWithMark(Mark mark, qreal ratio)
{
    // Un peu plus loin que PhotoCraft (12, 12), qui pose le signe à côté de la flèche du système : la nôtre est plus large
    return kept(QStringLiteral("fleche-signe/%1").arg(static_cast<int>(mark)), QRect(-2, -2, 25, 25), ratio, [&](QPainter& p) {
        paintMark(p, {16, 16}, mark, Qt::white, Qt::black);
        paintArrow(p, false);
    });
}

QCursor iconAt(const QString& icon, QPointF tip, qreal ratio, Mark mark)
{
    const int more = mark == Mark::None ? 2 : 6;
    const QRect box = QRectF(-tip, QSizeF(kIconSide, kIconSide)).toAlignedRect().adjusted(-2, -2, more, more);
    return kept(QStringLiteral("icone/%1/%2/%3/%4").arg(icon).arg(tip.x()).arg(tip.y()).arg(static_cast<int>(mark)), box, ratio, [&](QPainter& p) {
        paintIcon(p, icon, kIconSide, -tip - QPointF(0.5, 0.5), ratio, Qt::black, Qt::white);
        paintMark(p, QPointF(kIconSide, kIconSide) - tip, mark, Qt::black, Qt::white);
    });
}

QCursor arrow(bool hollow, qreal ratio, Mark mark)
{
    const QString key = hollow ? QStringLiteral("fleche-creuse/%1") : QStringLiteral("fleche-pleine/%1");
    return kept(key.arg(static_cast<int>(mark)), mark == Mark::None ? QRect(-2, -2, 16, 24) : QRect(-2, -2, 25, 25), ratio, [&](QPainter& p) {
        paintMark(p, {16, 16}, mark, Qt::white, Qt::black);
        paintArrow(p, hollow);
    });
}

QCursor objectSelection(qreal ratio)
{
    return kept(QStringLiteral("objet"), QRect(-10, -10, 25, 23), ratio, [](QPainter& p) {
        QPainterPath path;
        const auto stroke = [&](QPointF a, QPointF b) {
            path.moveTo(a);
            path.lineTo(b);
        };
        stroke({-8, 0}, {8, 0});
        stroke({0, -8}, {0, 8});
        // Le rectangle : des tirets de 2 points, un vide d'un point entre eux
        const QPointF corners[] = {{4, 4}, {12, 4}, {12, 10}, {4, 10}, {4, 4}};
        for (int i = 0; i < 4; ++i) {
            const QLineF side(corners[i], corners[i + 1]);
            for (double t = 0; t < side.length(); t += 3) stroke(side.pointAt(t / side.length()), side.pointAt(std::min(t + 2, side.length()) / side.length()));
        }
        paintStrokes(p, path);
    });
}

// Le texte vertical descend dans le cadre, sous la barre (PhotoCraft #12063)
QCursor verticalType(bool boxed, qreal ratio)
{
    return kept(boxed ? QStringLiteral("texte-vertical") : QStringLiteral("masque-vertical"), boxed ? QRect(-12, -7, 25, 23) : QRect(-9, -6, 19, 13), ratio, [boxed](QPainter& p) {
        QPainterPath beam;
        beam.moveTo(-5.5, 0);
        beam.lineTo(5.5, 0);
        for (const double x : {-5.5, 5.5}) {
            beam.moveTo(x, -2.5);
            beam.lineTo(x, 2.5);
        }
        std::vector<QPointF> dots; // quatre par côté, les coins compris
        if (boxed) {
            for (int i = 0; i < 4; ++i)
                for (const double y : {-4., 12.}) dots.emplace_back(-9 + 6 * i, y);
            for (int i = 1; i < 3; ++i)
                for (const double x : {-9., 9.}) dots.emplace_back(x, -4 + 16 * i / 3.);
        }
        p.setPen(Qt::NoPen);
        for (const auto& [color, half] : {std::pair(Qt::white, 1.5), std::pair(Qt::black, 0.5)})
            for (const QPointF& d : dots) p.fillRect(QRectF(d - QPointF(half, half), QSizeF(2 * half, 2 * half)), color);
        paintStrokes(p, beam);
    });
}

// Un clic commencerait un nouveau texte : le point actif est sur la ligne de base (PhotoCraft #12060)
QCursor newText(qreal ratio)
{
    return kept(QStringLiteral("nouveau-texte"), QRect(-12, -16, 25, 27), ratio, [](QPainter& p) {
        QPainterPath beam;
        const auto stroke = [&](QPointF a, QPointF b) {
            beam.moveTo(a);
            beam.lineTo(b);
        };
        stroke({0, -10}, {0, 4});
        stroke({-3, -10}, {3, -10});
        stroke({-3, 4}, {3, 4});
        stroke({-3, 0}, {3, 0}); // la ligne de base
        p.setPen(Qt::NoPen);
        for (const auto& [color, half] : {std::pair(Qt::white, 1.5), std::pair(Qt::black, 0.5)}) {
            const auto dot = [&](double x, double y) { p.fillRect(QRectF(x - half, y - half, 2 * half, 2 * half), color); };
            for (int i = 0; i <= 6; ++i) // les coins compris
                for (const double y : {-13., 7.}) dot(-9 + 3 * i, y);
            for (int i = 1; i < 6; ++i)
                for (const double x : {-9., 9.}) dot(x, -13 + 20 * i / 6.);
        }
        paintStrokes(p, beam);
    });
}

QCursor noteSheet(qreal ratio)
{
    return kept(QStringLiteral("note"), QRect(-3, -3, 19, 22), ratio, [](QPainter& p) {
        QPainterPath path;
        path.addPolygon(QPolygonF({{0, 0}, {8, 0}, {12, 4}, {12, 15}, {0, 15}, {0, 0}}));
        path.addPolygon(QPolygonF({{8, 0}, {8, 4}, {12, 4}}));
        for (const double y : {6.5, 9.5, 12.5}) {
            path.moveTo(2.5, y);
            path.lineTo(9.5, y);
        }
        paintStrokes(p, path);
    });
}

QCursor fourDots(qreal ratio)
{
    return kept(QStringLiteral("points"), QRect(-5, -5, 11, 11), ratio, [](QPainter& p) {
        p.setPen(Qt::NoPen);
        for (const auto& [color, radius] : {std::pair(Qt::white, 1.0), std::pair(Qt::black, 0.5)}) {
            p.setBrush(color);
            for (const QPointF d : {QPointF(3, 0), QPointF(-3, 0), QPointF(0, 3), QPointF(0, -3)}) p.drawEllipse(d, radius, radius);
        }
    });
}

QCursor circle(double radius, qreal ratio)
{
    const int half = static_cast<int>(std::ceil(radius)) + 3;
    return kept(QStringLiteral("cercle/%1").arg(radius), QRect(-half, -half, 2 * half + 1, 2 * half + 1), ratio,
                [&](QPainter& p) { paintTarget(p, {}, radius); });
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
            paintCross(p, at);
        } else {
            // La Pipette, sa pointe (en bas à gauche de l'icône) sur le point actif
            paintIcon(p, QStringLiteral("pipette"), kIconSide, at - QPointF(2, 22), ratio, Qt::black, Qt::white);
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
