// Fichiers PSD et PSB dans l'interface : ce que core/psd ne sait pas faire sans Qt (vignette JPEG, paquet XMP, contenu
// d'un objet dynamique qui n'est pas un PSD), et les documents à calques que les exports écrivent.
#pragma once

#include "core/psd/psd.h"

#include <QString>
#include <QStringList>

class Session;

namespace psdfiles {

// « *.psd », « *.psb » et « *.psdt » (modèle) : les boîtes Ouvrir, Importer…
QStringList patterns();
bool isSuffix(const QString& suffix); // en minuscules
// Le contenu d'abord : un PSD mal nommé s'ouvre, une image nommée .psd aussi (par Qt)
bool matches(const QString& path);
img::PsdReadOptions layerReadOptions(); // contenu des objets dynamiques dans un PSD ou un TIFF à calques
bool read(const QString& path, img::Document& doc, QString& error, QStringList* notes = nullptr);
// Écrit dans un fichier temporaire puis remplace. PSB si le nom finit par .psb, ou si big le dit ; maximize : image fusionnée véritable
// (Préférences › Gestion des fichiers, si rien n'est demandé)
bool write(const QString& path, const img::Document& doc, QString& error, QStringList* notes = nullptr, std::optional<bool> maximize = std::nullopt,
           bool embedProfile = true, std::optional<bool> preview = std::nullopt, std::optional<bool> big = std::nullopt);

// Le calque seul, dans ses groupes, tous visibles ; trim : le canevas réduit à ses pixels (PhotoCraft, Calques vers
// fichiers). Vide si le calque ne montre rien et que trim est demandé
std::optional<img::Document> layerDocument(const img::Document& doc, int layer, bool trim);

} // namespace psdfiles
