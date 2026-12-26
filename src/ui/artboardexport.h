// Fichier › Exportation › Plans de travail vers fichiers… et Plans de travail en PDF… : les boîtes de Photoshop,
// l'export selon les règles de PhotoCraft (core/artboard.h : renderArtboard, artboardFileNames ; core/pdfexport.h).
#pragma once

#include "core/imagefile.h"
#include "fileexport.h"

#include <QColor>
#include <QFont>
#include <QImage>
#include <QString>
#include <QStringList>
#include <cstdint>
#include <optional>
#include <vector>

class QWidget;
class Session;

// « Options de nom » de « Inclure le nom du plan de travail »
struct ArtboardNameOptions {
    bool enabled = false;
    QString family = QStringLiteral("Arial");
    int weight = QFont::Normal; // le style de la police : Normal, Italique, Gras, Gras italique ou Noir (PhotoCraft)
    bool italic = false;
    double size = 12; // en points
    QColor text = Qt::black;
    QColor extension = Qt::white; // « Extension de la zone de travail »
};

struct ArtboardExportOptions {
    QString dir, prefix;
    bool selectedOnly = false; // Exporter les plans de travail sélectionnés
    bool overlapping = true;   // Inclure les zones de chevauchement (sinon : Contenu de plan de travail uniquement)
    bool background = true;    // Inclure l'arrière-plan dans l'exportation
    QString format = QStringLiteral("png"); // bmp, jpg, pdf, psd, tga, tif, png8, png
    double quality = 8;        // JPEG et PDF : 0 à 12, l'échelle de Photoshop
    bool icc = true;           // Inclure le profil ICC si le format le permet
    double pageDpi = 0;        // PDF : résolution des pages (0 : celle du document)
    bool zip = false;          // PDF : codage ZIP (sans perte) au lieu de JPEG
    bool reverse = false;      // PDF : Inverser l'ordre des pages
    bool perArtboard = false;  // PDF : un document par plan de travail (sinon un document à plusieurs pages)
    ArtboardNameOptions name;
    fileexport::Options options;
};

// Les plans de travail exportés : tous, ou ceux des calques sélectionnés ; du bas vers le haut du panneau Calques
std::vector<int> exportedArtboards(const Session* s, bool selectedOnly);
// Le plan b tel qu'il est écrit dans son fichier (fond, chevauchements, bordure du nom)
QImage artboardImage(const Session* s, int b, const ArtboardExportOptions& o);
// Écrit les fichiers ; renvoie leurs chemins (vide et error rempli en cas d'échec)
QStringList exportArtboardsToFiles(const Session* s, const ArtboardExportOptions& o, QString* error, QStringList* warnings = nullptr);
// warnings, s'il n'est pas nul : ce qu'il faut savoir des tons directs du document, écrits par-dessus chaque page, et un profil ICC que le PDF ne tient pas
QStringList exportArtboardsToPdf(const Session* s, const ArtboardExportOptions& o, QString* error, QStringList* warnings = nullptr);

// Fichier › Exportation › Compositions de calques vers fichiers… (PhotoCraft) : un fichier par composition,
// « <préfixe>_<rang>_<nom>[_<commentaire>].<ext> » ; comps vide : toutes
struct LayerCompExportOptions {
    QString dir, prefix, format = QStringLiteral("png");
    bool index = true;
    std::vector<uint32_t> comps;
    double quality = 8;
    bool icc = true; // Inclure le profil ICC si le format le permet
    // PDF : codage JPEG, une page RVB aplatie sur du blanc ; faux : ZIP, sans perte, textes et formes en vecteurs
    bool pdfJpeg = false;
    std::optional<bool> maximize; // PSD : Maximiser la compatibilité ; vide : le réglage des Préférences
    img::TiffCompression tiff = img::TiffCompression::None;
    fileexport::Options options;
};
QImage layerCompImage(const Session* s, uint32_t comp);
// warnings : ce que les fichiers ne gardent pas, une ligne par sorte
QStringList exportLayerCompsToFiles(const Session* s, const LayerCompExportOptions& o, QString* error, QStringList* warnings = nullptr);
// selected : la composition choisie dans le panneau (0 : aucune)
bool runLayerCompsToFiles(QWidget* parent, Session* s, uint32_t selected);

// Les boîtes ; faux si annulées ou en échec
bool runArtboardsToFiles(QWidget* parent, Session* s);
bool runArtboardsToPdf(QWidget* parent, Session* s);
