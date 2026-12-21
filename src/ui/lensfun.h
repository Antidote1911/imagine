#pragma once

#include "core/exif.h"
#include "core/lens.h"
#include <QByteArray>
#include <QStringList>

namespace lensfun {

// Le profil retenu est autonome. Il peut être réutilisé avec d'autres EXIF
// sans connexion ni dépendance envers le catalogue téléchargé.
struct Entry {
    QString maker, model;
    QStringList mounts;
    double crop = 0;
    QByteArray xml;
};
std::vector<Entry> catalog(const QByteArray& archive);
std::optional<img::LensProfile> profile(const QByteArray& xml, const img::CameraInfo& camera);
} // namespace lensfun
