// Filtre › Filtre de développement RAW… (Maj+Ctrl+A) : l'espace de travail Développement RAW de PhotoCraft
// (craft-imaging ui/raw_develop) : l'aperçu à gauche (aperçu rapide puis détail à la résolution
// de l'image), à droite l'histogramme et les sections Lumière (Auto), Couleur, Effets, Courbe, Mélangeur de couleurs,
// Étalonnage des couleurs, Détails et Étalonnage ; le menu des paramètres (Rétablir l'ouverture, Valeurs par défaut,
// Charger et Enregistrer les paramètres en .xmp), Avant, OK et Annuler. Ctrl+Z et Ctrl+Maj+Z annulent et rétablissent.
// Calcul : core/cameraraw.h.
#pragma once

#include "filterdialogs.h"

#include "core/cameraraw.h"
#include "core/rawfile.h"

#include <QDialog>
#include <QByteArray>
#include <QImage>
#include <QStringList>

#include <functional>
#include <optional>
#include <vector>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QStackedWidget;
class QVBoxLayout;
class CameraRawPreview;
class CameraRawHistogram;
class CurveEditor;

class CameraRawDialog : public QDialog {
    Q_OBJECT
public:
    CameraRawDialog(QWidget* parent, Session* session);
    ~CameraRawDialog() override;

    img::CameraRaw settings() const; // avec la courbe du document, que le filtre garde
    void opening(const QString& path, const img::CameraRaw& initial, img::RawCrop crop, const img::RawCurve& curve, bool edit = false);
    const img::RawCrop& crop() const { return crop_; }
    const QString& suggestedXmp() const { return suggestedXmp_; } // proposé par Enregistrer les paramètres
    void setSettings(const img::CameraRaw& s, bool record = true);
    void setRecipe(const img::CameraRaw& s, const img::RawCrop& crop); // les réglages et le cadrage, en un état d'historique
    // Plusieurs photos ouvertes ensemble : après un changement, et à la place de Rétablir l'ouverture (faux) ou les valeurs par défaut (vrai)
    std::function<void()> edited;
    std::function<void(bool toDefault)> resetter;
    void autoTone(); // le bouton Auto du panneau Lumière
    bool undo();
    bool redo();
    void resetToOpen();
    void resetToDefault();
    void setBefore(bool on);
    const QImage& image() const;
    bool loadSettings(const QString& path, QString* error = nullptr);
    bool saveSettings(const QString& path, QString* error = nullptr) const;
    FilterFn filter() const; // ce que OK applique

    // Les réglages en texte (champ caché que les actions et les filtres dynamiques retiennent)
    static QString encode(const img::CameraRaw& s);
    static img::CameraRaw decode(const QString& text);

private:
    float gamma_ = 0; // la courbe du document (cameraRawGamma) ; 0 à l'ouverture d'un fichier RAW, toujours en ProPhoto
    struct Row {
        std::function<float(const img::CameraRaw&)> get;
        std::function<void(img::CameraRaw&, float)> set;
        class CrSlider* slider;
    };
    void addRow(QVBoxLayout* into, const QString& key, const QString& label, double min, double max, double step,
                std::function<float(const img::CameraRaw&)> get, std::function<void(img::CameraRaw&, float)> set);
    QVBoxLayout* section(QVBoxLayout* column, const QString& key, const QString& title, bool open);
    void changed(const QString& key, const img::CameraRaw& s);
    void syncWidgets();
    void schedule();
    void develop();

    Session* session_;
    img::CameraRaw open_, state_;
    struct Entry { img::CameraRaw settings; img::RawCrop crop; };
    img::RawCrop crop_, initialCrop_;
    QString suggestedXmp_;
    std::array<class QDoubleSpinBox*, 5> framing_{};
    std::vector<Entry> history_;
    size_t historyAt_ = 0;
    QString lastKey_;
    qint64 lastAt_ = 0;
    bool loading_ = false, pending_ = false;
    std::vector<Row> rows_;
    CameraRawPreview* view_ = nullptr;

    CurveEditor* curve_ = nullptr;
    QComboBox* vignetteStyle_ = nullptr;
    QStackedWidget* mixer_ = nullptr;
    QCheckBox* beforeBox_ = nullptr;
    QLineEdit* encoded_ = nullptr;
};

// Edition › Préférences › Paramètres RAW par défaut et Camera Raw .xmp (Charger et Enregistrer les paramètres) : les
// réglages lus d'un fichier (par-dessus base, comme Charger les paramètres de Camera Raw) ; ignored : les réglages du
// fichier qu'Imagine n'a pas (comme PhotoCraft). Vide en cas d'échec, avec la raison
std::optional<img::CameraRaw> loadCameraRawXmp(const QByteArray& bytes, const img::CameraRaw& base, QStringList* ignored, QString* error, img::RawCrop* crop = nullptr,
                                               int* applied = nullptr); // applied : nombre de réglages lus
QByteArray saveCameraRawXmp(const img::CameraRaw& p, const img::RawCrop& crop = {});

std::optional<LastFilter> runCameraRawFilter(QWidget* parent, Session* session);
CameraRawDialog* currentCameraRawDialog();
// Le calcul appliqué par OK (et Dernier filtre)
FilterFn cameraRawFilter(const img::CameraRaw& p, uint32_t seed = 0); // seed : le grain
