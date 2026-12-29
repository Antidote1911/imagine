// Fichier › Exportation › Enregistrer pour le web (hérité)… : la boîte de PhotoCraft (Photoshop). À gauche les onglets
// Original, Optimisé, 2 vignettes et 4 vignettes au-dessus des aperçus (ils partagent le zoom et le défilement ; légendes :
// format, poids, temps de téléchargement, nombre de couleurs), sous eux le zoom et la vitesse ; à droite les paramètres
// (paramètre prédéfini, format et ses réglages, table des couleurs, cache, sRVB, métadonnées, tranches, taille de
// l'image). Enregistrer… écrit le fichier, ou les tranches et la page HTML ; Terminé garde les réglages sans écrire.
#pragma once

#include "core/psd/atn.h"
#include "core/webexport.h"
#include "exportpreview.h"
#include "core/document.h"

#include <QDialog>
#include <QImage>

#include <array>
#include <optional>

class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QSlider;
class QSpinBox;
class QDoubleSpinBox;
class QTabBar;
class QToolButton;
class QStackedWidget;
class QTimer;
class QWidget;
class Session;

namespace saveweb {
class ColorTableView;
} // namespace saveweb

// Un fichier tel qu'il sera écrit : look, ce que montre le fichier ; colors, couleurs de la palette ; table, couleurs
// générées
struct WebEncoded {
    QByteArray bytes;
    QImage look;
    int colors = -1;
    std::vector<img::Rgb8> table;
    QString error;
};
// L'encodage d'Enregistrer pour le web, pour une image (prémultipliée ou non) du document doc (profil, résolution,
// informations) ; shifted : couleurs décalées de la table (d'origine, nouvelle)
WebEncoded encodeWebImage(QImage image, const img::web::Settings& s, const img::Document& doc, const std::vector<std::pair<img::Rgb8, img::Rgb8>>& shifted = {});

class SaveForWebDialog : public QDialog {
    Q_OBJECT
public:
    enum View { Original, Optimized, TwoUp, FourUp };
    SaveForWebDialog(QWidget* parent, Session* session);
    ~SaveForWebDialog() override;

    img::web::Settings settings() const { return settings_; }
    void setSettings(const img::web::Settings& s); // met à jour les commandes
    View view() const { return view_; }
    void setView(View v);
    QSize outputSize() const { return {width_, height_}; }
    void setOutputSize(int w, int h);

    // Un fichier tel qu'il sera écrit : réglages s, image à la taille de sortie (proxy : réduite à 2048 pixels au plus,
    // pour les aperçus) ; look : ce que montre le fichier ; colors : couleurs de la palette ; table : couleurs générées
    using Encoded = WebEncoded;
    Encoded encode(const img::web::Settings& s, bool proxy = false) const;
    Encoded encodeImage(QImage image, const img::web::Settings& s) const; // une image donnée (un morceau de tranche)
    // Enregistrer : le fichier, ou les tranches (dans « images ») et la page HTML ; rend faux et remplit error en cas d'échec
    bool saveTo(const QString& path, QString* error = nullptr);
    void save(const QString& path); // enregistre et ferme ; un refus se dit et la boîte reste
    // Une étape d'action : ses réglages, sans ceux de la dernière fois, et rien ne remplace un fichier dont le document vient
    bool play(const img::atn::WebExport& step, QString* error);
    const std::optional<img::atn::WebExport>& saved() const { return saved_; } // l'étape du dernier enregistrement
    QStringList written() const { return written_; } // fichiers écrits par le dernier enregistrement

    // Table des couleurs : couleurs décalées (d'origine, nouvelle), appliquées à la palette générée
    void shiftColors(const std::vector<img::Rgb8>& from, const img::Rgb8& to);
    void shiftToWeb(const std::vector<img::Rgb8>& from); // Passer à la palette Web
    void unshiftAll();
    const std::vector<std::pair<img::Rgb8, img::Rgb8>>& shifted() const { return shifted_; }
    std::vector<img::Rgb8> shownTable() const; // couleurs de la table montrée (aperçu choisi)
    QString caption(int pane) const;           // légende d'un aperçu (tests)

    // Les quatre variantes de 4 vignettes : réglages, puis deux réglages moins coûteux (règle de PhotoCraft)
    static std::array<img::web::Settings, 2> fourUpVariants(const img::web::Settings& s);
    static int downloadSeconds(qint64 bytes, double kbps);

    // Vue commune des aperçus : ajustée, ou zoom (pixels d'écran par pixel du fichier) et centre (en pixels du fichier)
    using ViewState = exportui::ViewState;
    ViewState& viewState() { return viewState_; }
    void selectPane(int pane);
    void viewChanged(); // zoom ou défilement d'un aperçu : tous suivent

signals:
    void encodedForTests();

private:
    void buildSettings(QWidget* column);
    void syncControls();
    void readControls();
    void settingsChanged(bool reduction);
    void refresh();
    void layoutPanes();
    void saveClicked();
    void remember() const;
    void sizeEdited(int which); // 0 largeur, 1 hauteur, 2 pourcentage
    QImage source(bool proxy, double* ratio = nullptr) const;
    img::web::Settings paneSettings(int pane) const; // 1 : réglages ; 2, 3 : variantes de 4 vignettes
    void previewInBrowser();
    void showFrame(int frame); // animation : les aperçus montrent une image du montage, l'écriture garde l'image actuelle
    void advanceFrame();

    Session* session_;
    QImage original_; // image fusionnée du document, RVBA droits
    QImage current_;  // la même, à la tête de lecture du document, pour l'écriture
    int frame_ = 0;   // image du montage montrée
    QToolButton* framePlay_ = nullptr;
    QLabel* frameLabel_ = nullptr;
    QTimer* frameTimer_ = nullptr;
    QString base_;
    img::web::Settings settings_;
    View view_ = TwoUp;
    int width_ = 1, height_ = 1;
    int resample_ = 2; // index de la liste (Bicubique)
    double speed_ = 56.6;
    std::vector<std::pair<img::Rgb8, img::Rgb8>> shifted_;
    std::array<Encoded, 4> encoded_; // 1 à 3 : aperçus encodés
    std::array<double, 4> ratio_{1, 1, 1, 1};
    int selectedPane_ = 1;
    ViewState viewState_;
    bool syncing_ = false;
    QStringList written_;
    int slices_ = 0;      // 0 toutes, 1 utilisateur, 2 sélectionnées
    bool html_ = false;   // Enregistrer le HTML et les images
    bool played_ = false, whole_ = false; // une étape d'action ; l'image entière, malgré les tranches
    std::optional<img::atn::WebExport> saved_;

    QTabBar* tabs_ = nullptr;
    QWidget* paneArea_ = nullptr;
    std::array<exportui::Pane*, 4> panes_{};
    QComboBox *zoom_ = nullptr, *speedBox_ = nullptr;
    QComboBox *preset_ = nullptr, *format_ = nullptr, *table_ = nullptr, *dither_ = nullptr, *trDither_ = nullptr, *metadata_ = nullptr,
              *wbmpDither_ = nullptr, *resampleBox_ = nullptr, *slicesBox_ = nullptr;
    QSpinBox *colors_ = nullptr, *amount_ = nullptr, *trAmount_ = nullptr, *webSnap_ = nullptr, *quality_ = nullptr, *webpQuality_ = nullptr,
             *lossy_ = nullptr, *widthBox_ = nullptr, *heightBox_ = nullptr;
    QDoubleSpinBox* percent_ = nullptr;
    QCheckBox *transparency_ = nullptr, *interlaced_ = nullptr, *progressive_ = nullptr, *optimizedBox_ = nullptr, *embedJpeg_ = nullptr,
              *lossless_ = nullptr, *webpTransparency_ = nullptr, *embedWebp_ = nullptr, *pngTransparency_ = nullptr, *pngInterlaced_ = nullptr,
              *srgb_ = nullptr, *link_ = nullptr, *htmlBox_ = nullptr;
    QToolButton* matte_ = nullptr;
    QStackedWidget* formatPages_ = nullptr;
    QFormLayout* outputForm_ = nullptr;
    QWidget *tableSection_ = nullptr, *matteRow_ = nullptr, *trRows_ = nullptr, *trAmountRow_ = nullptr, *slicesRows_ = nullptr;
    saveweb::ColorTableView* tableView_ = nullptr;
    QLabel* tableCount_ = nullptr;

    friend class UiTest;
};

// Ouvre la boîte sur le document ; rend vrai si des fichiers ont été écrits
bool runSaveForWeb(QWidget* parent, Session* session);
