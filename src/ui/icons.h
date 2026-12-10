// Icônes de l'interface (jeu Lucide, licence ISC), teintées selon l'état du bouton.
#pragma once

#include <QIcon>
#include <QPixmap>

namespace icons {

QIcon get(const QString& name);
QPixmap pixmap(const QString& name, int size, const QColor& color);

} // namespace icons
