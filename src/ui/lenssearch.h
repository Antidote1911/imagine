#pragma once

#include <QByteArray>

class QWidget;
namespace img { struct CameraInfo; }

namespace lensfun {
// XML du profil choisi. Un tableau vide signifie que l'utilisateur a annulé.
QByteArray choose(QWidget* parent, const img::CameraInfo& camera);
} // namespace lensfun
