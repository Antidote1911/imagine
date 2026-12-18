// Documents Krita (.kra, .krz), en lecture (PhotoCraft crates/io/src/kra.rs, craft-kra) : une archive ZIP dont la
// première entrée, stockée, est « mimetype » = application/x-krita, maindoc.xml (l'arbre des calques), un fichier de
// tuiles par calque de peinture et par masque sous « <image>/layers/ », le profil dans « <image>/annotations/icc » et le
// rendu de Krita dans mergedimage.png. Calques de peinture RVBA et gris en 8 et 16 bits, groupes (passe-transmission,
// repliés), masques de transparence, modes de Krita ; un espace de couleurs que le portage ne lit pas ouvre l'image
// fusionnée de Krita, sans calques.
#pragma once

#include "core/document.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <vector>

namespace krafile {

bool isSuffix(const QString& suffix); // « kra », « krz »
bool matches(const QByteArray& head); // par l'entrée mimetype
bool decode(const QByteArray& bytes, img::Document& doc, QString& error, QStringList* warnings = nullptr);
bool read(const QString& path, img::Document& doc, QString& error, QStringList* warnings = nullptr);
// Décompression LZF (liblzf) en exactement expected octets ; vide et faux si les données sont abîmées
bool lzfDecompress(const uint8_t* src, size_t n, size_t expected, std::vector<uint8_t>& out);

} // namespace krafile
