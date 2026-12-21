// Fichier › Automatisation › Fusion HDR Pro… : les trois boîtes de PhotoCraft (crates/ui-egui/src/dialogs/
// hdr_sources_dialog.rs, hdr_manual_ev.rs et le formulaire de la commande dans menus/view_cmds/dialogs.rs).
// 1. Fichiers sources : Utiliser (Fichiers ou Dossier), la liste, Parcourir…, Supprimer, Ajouter les fichiers ouverts,
//    Tenter d'aligner automatiquement les images sources ; OK attend deux fichiers.
// 2. Définir l'IL manuellement, quand une source n'a pas de données d'exposition : les images de la plus claire à la plus
//    sombre, Durée d'exposition / Ouverture / ISO ou IL ; OK attend que chaque image ait été vue.
// 3. Réglages : Supprimer les fantômes, Mode (32, 16 ou 8 bits), Méthode et ses réglages.
#pragma once

#include "core/hdrmerge.h"
#include "core/hdt.h"

#include <QDialog>
#include <QImage>
#include <QStringList>

#include <functional>
#include <optional>
#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QPushButton;
class QRadioButton;
class QTabWidget;
class QTimer;
class CurveEditor;

namespace mergehdr {

// Ce que la boîte des réglages donne à la commande
struct Settings {
    bool removeGhosts = false;
    int mode = 16; // 32, 16 ou 8
    img::HdrToning tone = defaultTone(); // couple actif pour le moteur
    float otherGamma = 1, otherExposure = 0;
    uint8_t reserved = 0;
    img::HdrPreset preset() const;
    void setPreset(const img::HdrPreset& preset);
    static img::HdrToning defaultTone()
    {
        img::HdrToning t;
        t.radius = 6; // les valeurs de la commande de PhotoCraft
        t.strength = 0.53f;
        return t;
    }
    void save() const;
    static Settings load();
};

// La fusion de travail est calculée sur des sources déjà alignées. On ne la
// refait que lors du premier passage avec ou sans suppression des fantômes.
class Preview {
public:
    using Pixels = std::vector<img::hdr::Px>;
    Preview(int w, int h, const std::vector<const Pixels*>& images, const std::vector<double>& exposures);
    QImage render(const Settings& settings);

private:
    QSize size_;
    float scale_ = 1;
    std::vector<double> exposures_;
    std::vector<Pixels> images_;
    Pixels merged_[2];
};

// IL d'une durée d'exposition (s), d'une ouverture et d'une sensibilité ISO ; vide si l'une est invalide
std::optional<double> evOf(double seconds, double fNumber, double iso);
// Durée tapée : « 1/60 », « 0,5 », « 2 »
std::optional<double> seconds(const QString& text);

} // namespace mergehdr

class HdrSourcesDialog : public QDialog {
    Q_OBJECT
public:
    // openFiles : les documents ouverts enregistrés et inchangés, et s'il en reste d'autres
    HdrSourcesDialog(QWidget* parent, bool hasDocuments, std::function<std::pair<QStringList, bool>()> openFiles);
    QStringList files() const;
    bool align() const;
    void addFiles(const QStringList& paths); // sans doublon
    void addFolder(const QString& folder);
    void addOpenFiles();

private:
    void refresh();
    QComboBox* use_;
    QListWidget* list_;
    QPushButton *browse_, *remove_, *addOpen_, *ok_;
    QCheckBox* align_;
    std::function<std::pair<QStringList, bool>()> openFiles_;
};

class HdrManualEvDialog : public QDialog {
    Q_OBJECT
public:
    struct Source {
        QString name;
        QImage preview;
        double brightness = 0;
    };
    explicit HdrManualEvDialog(QWidget* parent, std::vector<Source> sources);
    // Un IL par source, dans l'ordre de la liste (plus grand : plus clair)
    std::vector<double> evs() const;
    void step(int delta); // < et >
    int shown() const { return at_; }

private:
    void store();
    void load();
    void refresh();
    std::optional<double> currentEv() const;
    std::vector<Source> sources_;
    std::vector<int> order_; // de la plus claire à la plus sombre
    struct Values {
        bool byEv = false;
        QString time, f, iso;
        double ev = 0;
    };
    std::vector<std::optional<Values>> set_;
    std::vector<bool> seen_;
    int at_ = 0;
    QLabel *preview_, *caption_, *name_;
    QRadioButton *byCamera_, *byEv_;
    QComboBox *time_, *f_, *iso_;
    QDoubleSpinBox* ev_;
    QPushButton *prev_, *next_, *ok_;
};

class MergeHdrSettingsDialog : public QDialog {
    Q_OBJECT
public:
    MergeHdrSettingsDialog(QWidget* parent, const mergehdr::Settings& initial, mergehdr::Preview* preview = nullptr);
    mergehdr::Settings settings() const;

private:
    void refresh();
    void restore(const img::HdrPreset& preset);
    void showExposure();
    void edited();
    img::HdrPreset preset_;
    bool restoring_ = false;
    QTimer* timer_;
    QTabWidget* tabs_;
    CurveEditor* curve_;
    QCheckBox *ghosts_, *smooth_;
    QComboBox *mode_, *method_, *names_;
    QWidget* presets_;
    QDoubleSpinBox *radius_, *strength_, *gamma_, *exposure_, *detail_, *shadow_, *highlight_, *vibrance_, *saturation_;
};
