// Fichier › Automatisation › Correction de l'objectif… : corrige toutes les images d'un dossier d'après leur objectif
// (règles de PhotoCraft, engine-core/src/cmd/lens_cmds.rs : profil choisi d'après la focale EXIF, image aplatie,
// fichier enregistré sous le même nom dans le dossier de destination).
#pragma once

#include "core/nativepixels.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <optional>

class QWidget;

struct LensBatchSettings {
    QString input, output, profilePath;
    QByteArray lensfunProfile; // une fiche complète, indépendante du cache réseau
    QString format = QStringLiteral("psd"); // jpg, png, psd, tif
    bool recursive = false;
    bool matchBest = true;                   // Correspondance du meilleur profil (focale EXIF)
    bool distortion = true, ca = false, vignette = false, autoScale = true;
    int edge = 1; // Extension du contour, Transparence, Couleur noire, Couleur blanche
    // Les réglages du dernier passage, gardés jusqu'à la fermeture du logiciel ; jamais les dossiers (PhotoCraft)
    void load();
    void save() const;
};

std::optional<LensBatchSettings> askLensBatch(QWidget* parent);
// Pourquoi la Correction de l'objectif ne prend pas ce mode ; vide : elle le prend. Un filtre dynamique déjà posé s'y calcule encore
// (PhotoCraft #30206)
QString lensModeRefusal(const img::PixelFormat& format);
// Corrige et enregistre ; written reçoit les fichiers écrits, errors les échecs (« nom : raison »)
void runLensBatch(const LensBatchSettings& settings, QStringList& written, QStringList& errors);
