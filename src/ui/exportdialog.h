// Fichier › Exportation › Exporter sous… : la boîte de Photoshop. À gauche « Tout mettre à l'échelle » (une taille
// et un suffixe par fichier), au milieu l'aperçu du fichier tel qu'il sera écrit, à droite les paramètres du
// fichier (PNG, JPG, GIF), la taille de l'image, la taille de la zone de travail, les métadonnées et l'espace
// colorimétrique. L'image exportée est l'image fusionnée du document.
#pragma once

#include <QDialog>
#include <QImage>

#include "core/document.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QSpinBox;
class QVBoxLayout;
class Session;

class ExportAsDialog : public QDialog {
    Q_OBJECT
public:
    // layer : Calque › Exporter sous, le calque actif seul, rogné à ses pixels visibles et nommé d'après lui
    ExportAsDialog(QWidget* parent, Session* session, bool layer = false);
    // Écrit les fichiers : un chemin de fichier pour une seule taille, un dossier pour plusieurs. Rend faux et
    // remplit error en cas d'échec.
    bool exportTo(const QString& pathOrFolder, QString* error = nullptr);
    // Le fichier tel qu'il sera écrit à l'échelle factor (aperçu et tests)
    QByteArray encoded(double factor, QImage* decoded = nullptr) const;
    QString suffix() const; // extension du format choisi
    bool empty() const { return source_.isNull(); }

private:
    void updatePreview();
    void resetAll();
    void sizeEdited(bool fromWidth);
    QImage rendered(double factor) const;

    Session* session_;
    QImage source_; // image fusionnée du document
    QComboBox* format_ = nullptr;
    class QRadioButton* copyright_ = nullptr;
    QCheckBox *transparency_ = nullptr, *smaller_ = nullptr, *embed_ = nullptr, *srgb_ = nullptr;
    QSpinBox *quality_ = nullptr, *width_ = nullptr, *height_ = nullptr, *scale_ = nullptr, *canvasW_ = nullptr, *canvasH_ = nullptr;
    QComboBox* resample_ = nullptr;
    QLabel *preview_ = nullptr, *info_ = nullptr;
    QWidget *pngOptions_ = nullptr, *jpgOptions_ = nullptr;
    QVBoxLayout* rows_ = nullptr; // Tout mettre à l'échelle
    bool syncing_ = false;
    QString base_; // nom des fichiers
};

// Réglages d'encodage communs à Exporter sous et à l'exportation rapide
struct ExportEncoding {
    QString format = QStringLiteral("png"); // png, jpg, gif
    bool transparency = true, smaller = false, embed = false;
    int quality = 90;
    img::Document::FileInfo metadata; // vide : aucune métadonnée
};
// Le fichier encodé ; decoded : l'image relue (aperçu)
QByteArray encodeExport(QImage image, const ExportEncoding& e, QImage* decoded = nullptr);

// Ouvre la boîte ; rend vrai si des fichiers ont été écrits
bool runExportAs(QWidget* parent, Session* session, bool layer = false);
