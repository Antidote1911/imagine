#include "icons.h"

#include <QFile>
#include <QHash>
#include <QPainter>
#include <QSvgRenderer>

namespace icons {

QPixmap pixmap(const QString& name, int size, const QColor& color)
{
    QFile file(QStringLiteral(":/icons/%1.svg").arg(name));
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    if (!file.open(QIODevice::ReadOnly)) return pm;
    // Les fichiers tracent en « currentColor », que le moteur SVG de Qt ne connaît pas.
    QByteArray svg = file.readAll();
    svg.replace("currentColor", color.name().toLatin1());
    QSvgRenderer renderer(svg);
    QPainter p(&pm);
    renderer.render(&p, QRectF(0, 0, size, size));
    return pm;
}

QIcon get(const QString& name)
{
    static QHash<QString, QIcon> cache;
    const auto it = cache.constFind(name);
    if (it != cache.constEnd()) return *it;
    QIcon icon;
    for (int size : {20, 40}) {
        icon.addPixmap(pixmap(name, size, QColor(0xd2, 0xd2, 0xd6)), QIcon::Normal, QIcon::Off);
        icon.addPixmap(pixmap(name, size, Qt::white), QIcon::Normal, QIcon::On);
        icon.addPixmap(pixmap(name, size, QColor(0x5e, 0x5e, 0x64)), QIcon::Disabled, QIcon::Off);
    }
    cache.insert(name, icon);
    return icon;
}

} // namespace icons
