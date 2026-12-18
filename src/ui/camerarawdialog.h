// Filtre › Filtre de développement RAW… (Maj+Ctrl+A) : l'espace de travail Développement RAW de PhotoCraft
// (craft-imaging ui/raw_develop) : l'aperçu à gauche (une copie réduite à 900 pixels de côté, rayons gardés à l'échelle
// de l'image), à droite l'histogramme et les sections Lumière (Auto), Couleur, Effets, Courbe, Mélangeur de couleurs,
// Étalonnage des couleurs, Détails et Étalonnage ; le menu des paramètres (Rétablir l'ouverture, Valeurs par défaut,
// Charger et Enregistrer les paramètres en .xmp), Avant, OK et Annuler. Ctrl+Z et Ctrl+Maj+Z annulent et rétablissent.
// Calcul : core/cameraraw.h.
#pragma once

#include "filterdialogs.h"

#include "core/cameraraw.h"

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

    const img::CameraRaw& settings() const { return state_; }
    void setSettings(const img::CameraRaw& s, bool record = true);
    void autoTone(); // le bouton Auto du panneau Lumière
    bool undo();
    bool redo();
    void resetToOpen();
    void resetToDefault();
    void setBefore(bool on);
    const QImage& image() const { return shown_; }
    bool loadSettings(const QString& path, QString* error = nullptr);
    bool saveSettings(const QString& path, QString* error = nullptr) const;
    FilterFn filter() const; // ce que OK applique

    // Les réglages en texte (champ caché que les actions et les filtres dynamiques retiennent)
    static QString encode(const img::CameraRaw& s);
    static img::CameraRaw decode(const QString& text);

private:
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
    std::vector<float> proxy_; // la copie réduite, RVBA droit
    int pw_ = 1, ph_ = 1;
    float pixelScale_ = 1;
    QImage before_, shown_;
    img::CameraRaw open_, state_;
    std::vector<img::CameraRaw> history_;
    size_t historyAt_ = 0;
    QString lastKey_;
    qint64 lastAt_ = 0;
    bool loading_ = false, pending_ = false;
    std::vector<Row> rows_;
    CameraRawPreview* view_ = nullptr;
    CameraRawHistogram* histogram_ = nullptr;
    CurveEditor* curve_ = nullptr;
    QComboBox* vignetteStyle_ = nullptr;
    QStackedWidget* mixer_ = nullptr;
    QCheckBox* beforeBox_ = nullptr;
    QLineEdit* encoded_ = nullptr;
};

// Edition › Préférences › Paramètres RAW par défaut et Camera Raw .xmp (Charger et Enregistrer les paramètres) : les
// réglages lus d'un fichier (par-dessus base, comme Charger les paramètres de Camera Raw) ; ignored : les réglages du
// fichier qu'Imagine n'a pas (comme PhotoCraft). Vide en cas d'échec, avec la raison
std::optional<img::CameraRaw> loadCameraRawXmp(const QByteArray& bytes, const img::CameraRaw& base, QStringList* ignored, QString* error);
QByteArray saveCameraRawXmp(const img::CameraRaw& p);

std::optional<LastFilter> runCameraRawFilter(QWidget* parent, Session* session);
CameraRawDialog* currentCameraRawDialog();
// Le calcul appliqué par OK (et Dernier filtre)
FilterFn cameraRawFilter(const img::CameraRaw& p);
