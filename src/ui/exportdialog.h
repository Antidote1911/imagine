// Fichier › Exportation › Exporter sous… : la boîte de Photoshop. À gauche « Tout mettre à l'échelle » (une taille
// et un suffixe par fichier), au milieu l'aperçu du fichier tel qu'il sera écrit, à droite les paramètres du
// fichier (PNG, JPG, GIF, SVG, WebP), la taille de l'image, la taille de la zone de travail, les métadonnées et l'espace
// colorimétrique. L'image exportée est l'image fusionnée du document.
#pragma once

#include <QDialog>
#include <QImage>
#include <QJsonObject>

#include "core/document.h"
#include "core/webexport.h"
#include "session.h"
#include "exportpreview.h"

#include <optional>

class QCheckBox;
class QComboBox;
class QLabel;
class QDoubleSpinBox;
class QSpinBox;
class QVBoxLayout;

class ExportAsDialog : public QDialog {
    Q_OBJECT
public:
    // layer : Calque › Exporter sous, les calques choisis, chacun seul, rogné à ses pixels visibles et nommé d'après lui ; la
    // boîte montre le premier, plusieurs vont dans un dossier
    ExportAsDialog(QWidget* parent, Session* session, bool layer = false);
    // Écrit les fichiers : un chemin de fichier pour une seule taille, un dossier pour plusieurs. Rend faux et
    // remplit error en cas d'échec.
    bool exportTo(const QString& pathOrFolder, QString* error = nullptr);
    // Le fichier tel qu'il sera écrit à l'échelle factor (aperçu et tests)
    QByteArray encoded(double factor, QImage* decoded = nullptr) const;
    QString suffix() const; // extension du format choisi
    bool empty() const { return source_.isNull(); }
    void accept() override; // écrit les fichiers ; une action rejouée reprend leur emplacement sans le demander

protected:
    void keyPressEvent(QKeyEvent* e) override;

private:
    void updatePreview();
    void viewChanged();
    void resetAll();
    void addRow(double factor, const QString& suffix);
    void rowsChanged(); // le bouton + se grise à dix tailles
    class QToolButton* add_ = nullptr;
    // L'état de la boîte pour une étape du panneau Actions, avec le fichier ou le dossier choisi
    QString state() const;
    void setState(const QString& text);
    void applySettings(const QJsonObject& o); // format, taille, métadonnées et couleurs d'une étape ou d'un préréglage
    // Les préréglages nommés (PhotoCraft #5344) : ces réglages sans l'emplacement, les plans ni la zone de travail
    struct Named {
        QString name;
        QJsonObject settings;
    };
    std::vector<Named> named_;
    QComboBox* preset_ = nullptr;
    class QAction *renamePreset_ = nullptr, *deletePreset_ = nullptr;
    void loadPresets();
    void storePresets(const QString& chosen); // enregistre la liste et montre chosen
    QString askPresetName(const QString& title, const QString& proposed);
    void savePreset();
    void renamePreset();
    QString target_;
    class QLineEdit* state_ = nullptr;
    void sizeEdited(bool fromWidth);
    QImage rendered(const QImage& source, QRect image, QSize canvas, bool transparent, bool nearest = false) const;
    QByteArray encodedFrom(const Session::LayerAsset& source, double factor, QImage* decoded = nullptr, QImage* original = nullptr,
                           QString* error = nullptr) const;
    void showSizeWarning(bool on);

    Session* session_;
    QImage source_; // image fusionnée du document, ou premier calque
    std::vector<Session::LayerAsset> assets_; // le document, les calques choisis ou les plans de travail
    // Document à plusieurs plans de travail : la liste à cocher, un fichier par plan coché (PhotoCraft #18695)
    struct Board {
        QString name;
        int above = 0; // plans du même nom au-dessus, pour rejouer une étape
    };
    std::vector<Board> boards_;
    QString missing_; // plan de travail d'une étape que ce document n'a pas
    Session::LayerAsset whole_; // la réunion des plans : la taille de la boîte, et une étape d'avant la liste
    class QListWidget* boardList_ = nullptr;
    class QPushButton* export_ = nullptr;
    std::vector<size_t> chosen() const; // rangs des éléments écrits
    void boardsTicked();
    // Les fichiers à écrire dans le dossier ou au chemin target ; vide et error rempli si un nom ne va pas
    struct Output {
        size_t asset;
        double factor;
        QString path;
    };
    std::vector<Output> outputs(const QString& target, QString* error) const;
    bool pixelSize_ = false; // largeur ou hauteur saisie : chaque calque prend cette taille ; sinon chacun suit l'échelle
    QLabel* sizeWarning_ = nullptr;
    QComboBox* format_ = nullptr;
    class QRadioButton* copyright_ = nullptr;
    QCheckBox *transparency_ = nullptr, *smaller_ = nullptr, *embed_ = nullptr, *srgb_ = nullptr;
    QCheckBox* webpLossless_ = nullptr;
    QSpinBox* webpQuality_ = nullptr;
    QDoubleSpinBox* scale_ = nullptr;
    QSpinBox *quality_ = nullptr, *width_ = nullptr, *height_ = nullptr, *canvasW_ = nullptr, *canvasH_ = nullptr;
    QComboBox* resample_ = nullptr;
    exportui::ViewState view_;
    exportui::Pane *preview_ = nullptr, *original_ = nullptr;
    QComboBox *zoom_ = nullptr, *previewScale_ = nullptr, *previewLayer_ = nullptr;
    QLabel* info_ = nullptr;
    QWidget *alphaOptions_ = nullptr, *jpgOptions_ = nullptr, *webpOptions_ = nullptr;
    QVBoxLayout* rows_ = nullptr; // Tout mettre à l'échelle
    bool syncing_ = false;
};

// Noms de fichiers sans extension de plans de travail, dans l'ordre de la liste : caractères interdits remplacés, un nom déjà
// pris numéroté « -1 », « -2 », et chacun coupé pour tenir avec reserve octets de plus dans kMaxExportName (PhotoCraft #18695)
constexpr int kMaxExportName = 200;
QStringList boardFileStems(const QStringList& names, int reserve);
// Réglages d'encodage communs à Exporter sous et à l'exportation rapide
struct ExportEncoding {
    QString format = QStringLiteral("png"); // png, jpg, gif, webp
    bool transparency = true, smaller = false, embed = false;
    bool srgb = true;           // Convertir en sRVB
    img::IccProfilePtr profile; // profil des nombres de l'image (nullptr : sRVB)
    bool layer = false; // PNG d'un calque : les pixels vides sont blancs, 255, 255, 255, 0 (PhotoCraft 50c932a044)
    int quality = 90;
    int jpgStep = 0; // cran de 1 à 7 d'Exporter sous ; 0 : quality seule, comme l'exportation rapide
    bool webpLossless = true;
    bool progressive = false; // JPEG d'Exporter sous et de l’exportation rapide
    img::Document::FileInfo metadata; // vide : aucune métadonnée
    // Document en Couleurs indexées : sa table et l'entrée de ses pixels, gardées en PNG-8 et en GIF ; origin : la place du coin
    // de l'image dans le document, vide quand l'image a été redimensionnée ou posée sur une autre zone de travail
    std::optional<img::DocumentColor> indexed;
    std::optional<QPoint> origin;
    double dpi = 0; // résolution du document, écrite même sans métadonnées, sauf en WebP (PhotoCraft #10105) ; 0 : celle de l'image
};
// La table d'un document en Couleurs indexées et les entrées de l'image posée à origin, prêtes à écrire en RVB ; toSrgb : le
// profil d'où ses couleurs passent en sRVB (nullptr : inchangées). Vide : la palette se calcule.
std::optional<img::web::Indexed> documentEntries(const QImage& image, const img::DocumentColor& color, std::optional<QPoint> origin,
                                                 const img::IccProfilePtr& toSrgb);
// Le fichier encodé ; decoded : l'image relue (aperçu)
QByteArray encodeExport(QImage image, const ExportEncoding& e, QImage* decoded = nullptr, QString* error = nullptr);

// Ouvre la boîte ; rend vrai si des fichiers ont été écrits
bool runExportAs(QWidget* parent, Session* session, bool layer = false);
