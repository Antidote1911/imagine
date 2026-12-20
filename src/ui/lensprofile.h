#pragma once
#include "core/lens.h"
#include "core/exif.h"
#include <QByteArray>
#include <QString>

img::CameraInfo cameraInfoForFile(const QString& path);
img::LensCalibrations readLensCalibrations(const QByteArray& data);
QByteArray lensProfileBytes(const QString& path);
std::optional<img::LensProfile> readLensProfile(const QByteArray& xml, const img::CameraInfo& camera = {});
std::optional<img::LensProfile> loadLensProfile(const QString& path, const img::CameraInfo& camera = {});

// Un préréglage transporte son profil complet afin de l’adapter aux EXIF de la prochaine image.
struct LensPreset {
    img::LensCorrection correction;
    bool autoScale = true;
    double genericFocal = 0;
    QByteArray xml;
};
QByteArray encodeLensPreset(const LensPreset& preset);
std::optional<LensPreset> decodeLensPreset(const QByteArray& data, const img::CameraInfo& camera = {});
