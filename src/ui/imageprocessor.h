// Fichier › Scripts › Processeur d'images… : enregistre une série d'images (les images ouvertes ou celles d'un
// dossier) au format JPEG, chacune dans un sous-dossier « JPEG » de l'emplacement choisi, avec redimensionnement
// facultatif. Règles de PhotoCraft : l'image est ajustée à la boîte sans être agrandie, une sortie qui existe déjà
// prend le nom « nom_1.jpg », la qualité de 0 à 12 devient 1 à 100.
#pragma once

#include "core/document.h"

#include <QDialog>
#include <QStringList>

#include <functional>
#include <vector>

class QCheckBox;
class QLabel;
class QLineEdit;
class QRadioButton;
class QSpinBox;
class Session;

struct ImageProcessorSettings {
    bool useOpen = true;     // images ouvertes, sinon le dossier inputDir
    QString inputDir;
    bool subfolders = false; // inclure tous les sous-dossiers
    bool sameLocation = true; // sinon outputDir
    QString outputDir;
    bool keepStructure = false; // conserver la structure de dossiers (avec les sous-dossiers)
    bool jpeg = true;
    int quality = 5; // 0 à 12
    bool jpegResize = false;
    int jpegWidth = 0, jpegHeight = 0;
    bool srgb = true;
    QString copyright;
    bool icc = true;
    void load();
    void save() const;
};

// Une image à traiter : son nom sans extension, le dossier de son fichier (vide : document jamais enregistré), son
// chemin relatif au dossier source (sous-dossiers) et la façon de la lire
struct ProcessorSource {
    QString stem, dir, relDir;
    std::function<bool(img::Document&, QString& error)> load;
};

// La qualité JPEG de Photoshop (0 à 12) en qualité d'encodeur (1 à 100)
int jpegQuality(int photoshopQuality);
// Les fichiers d'image d'un dossier (et de ses sous-dossiers), triés par nom
QStringList processorFolderFiles(const QString& dir, bool subfolders);
// Traite les images ; written reçoit les fichiers écrits, errors les échecs (« nom : raison »)
void processImages(const ImageProcessorSettings& settings, const std::vector<ProcessorSource>& sources, QStringList& written,
                   QStringList& errors);

class ImageProcessorDialog : public QDialog {
    Q_OBJECT
public:
    ImageProcessorDialog(QWidget* parent, bool hasOpenImages);
    ImageProcessorSettings settings() const;

private:
    void updateState();
    void validate();
    bool hasOpen_;
    QRadioButton *useOpen_ = nullptr, *useFolder_ = nullptr, *sameLocation_ = nullptr, *otherFolder_ = nullptr;
    QCheckBox *subfolders_ = nullptr, *keepStructure_ = nullptr, *jpeg_ = nullptr, *jpegResize_ = nullptr, *srgb_ = nullptr, *icc_ = nullptr;
    QSpinBox *quality_ = nullptr, *jpegWidth_ = nullptr, *jpegHeight_ = nullptr;
    QLineEdit* copyright_ = nullptr;
    QLabel *inputDir_ = nullptr, *outputDir_ = nullptr;
    QString inputPath_, outputPath_;
};
