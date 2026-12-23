// Lecture d'un métrage (calques vidéo, Images vidéo dans des calques), d'après PhotoCraft load_frames : une image, toutes
// les images d'un GIF, d'un WebP animé ou d'un TIFF de plusieurs pages, ou un dossier d'images dans l'ordre des noms.
// Aucun fichier vidéo n'est décodé.
#pragma once

#include "core/document.h"
#include "core/video.h"

#include <QString>

#include <functional>
#include <memory>

namespace footage {

// Lit un fichier d'image quelconque ; why : la raison de l'échec
using ReadDocument = std::function<bool(const QString& path, img::Document& doc, QString* why)>;

inline constexpr quint64 kMaxBytes = quint64{2} << 30; // tuiles gardées, et taille d'un fichier

// Les images de path, au format host (nul : RVB 8 bits). Faux : error dit pourquoi, out ne change pas
bool load(const QString& path, const std::shared_ptr<const img::DocumentColor>& host, const ReadDocument& read, img::Footage& out, QString& error,
          quint64 maxBytes = kMaxBytes);

// Chemin noté dans un document : absolu, ou relatif au dossier du document. Vide s'il n'est pas suivi (partage réseau,
// ou relatif dans un document sans fichier)
QString resolve(const QString& stored, const QString& document);

} // namespace footage
