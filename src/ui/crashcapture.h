// Capture native minimale. Aucune allocation Qt ni écriture de texte dans le gestionnaire de panne.
#pragma once

#include <QJsonObject>

class QFile;

namespace crashcapture {
QJsonObject install(QFile& output);
QJsonObject memory();
void uninstall();
QJsonObject decode(const QByteArray& data);
}
