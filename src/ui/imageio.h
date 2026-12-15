// Lecture et écriture des images à plat sans perdre le mode, la profondeur ni le profil. PNG, JPEG, BMP… passent par
// Qt ; TIFF, OpenEXR et Radiance HDR par core/imagefile.h (Qt ne les lit pas, ou dépend d'un module absent).
#pragma once

#include "core/imagefile.h"

#include <QByteArray>
#include <QImage>
#include <QString>
#include <QStringList>

namespace imageio {

QStringList readableSuffixes(); // minuscules : celles de Qt, plus tif, tiff, exr et hdr
QStringList writableSuffixes();

// Lit une image ; format vide : d'après le contenu. shown (facultatif) reçoit l'image de Qt (textes, métadonnées).
// warnings : ce que la lecture a laissé de côté
bool read(const QString& path, const QByteArray& format, img::Document& doc, QString& error, QImage* shown = nullptr, QStringList* warnings = nullptr);

struct WriteOptions {
    int quality = 92; // JPEG et WebP
    img::TiffCompression tiff = img::TiffCompression::None;
    QString comment;  // copyright, en commentaire dans un JPEG
    bool embed = true; // Inclure le profil ICC
};
// Le fichier d'une image aplatie ; vide en cas d'échec, avec sa raison
QByteArray write(const img::Document& doc, const QString& suffix, const WriteOptions& options, QString& error);

// Une image déjà rendue (plan de travail, composition, calque), aux nombres du profil donné (nullptr : sRVB)
QByteArray writeImage(const QImage& image, const img::IccProfilePtr& profile, const QString& suffix, const WriteOptions& options, QString& error);

// Exports 8 bits : profil des nombres que rend Document::composite (nullptr : sRVB), et passage en sRVB
img::IccProfilePtr shownProfile(const img::Document& doc);
void convertToSrgb(QImage& image, const img::IccProfilePtr& profile);
// Pose un profil sur l'image : Qt l'écrit alors dans le fichier
void tag(QImage& image, const img::IccProfilePtr& profile);

} // namespace imageio
