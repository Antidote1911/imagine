// Panneau Paramètres de forme (Fenêtre › Paramètres de forme, F5), comme Photoshop : à gauche le bouton Formes et
// la liste des sections (case à cocher pour les sections qui s'activent), à droite les réglages de la section
// choisie, en bas l'aperçu du trait. Les réglages sont ceux de la forme de l'outil actif (pinceau, crayon, gomme…).
// Le cadenas d'une section garde ses réglages quand une autre forme est choisie. Règles de PhotoCraft (crates/paint et
// ui-egui/src/panels/brush_sections.rs).
#pragma once

#include <QSet>
#include <QWidget>

#include <functional>

#include "core/brush.h"

class QCheckBox;
class QComboBox;
class QAction;
class QLabel;
class QMenu;
class QListWidget;
class QSlider;
class QSpinBox;
class QStackedWidget;
class QToolButton;
class ToolState;

// Champ entier d'une forme : une saisie hors de la plage est bornée, avec une alerte (brushpicker.cpp)
QSpinBox* newBrushNumber(bool live = false); // live : un nombre de la plage s'applique pendant la frappe

class BrushSettingsPanel : public QWidget {
    Q_OBJECT
public:
    explicit BrushSettingsPanel(ToolState* tools, QWidget* parent = nullptr);
    // Relit la forme de l'outil actif (changement d'outil, de taille…)
    void refresh();
    // Pour les tests : la section affichée (0 Forme de la pointe, 1 Dynamique de forme, 2 Diffusion…)
    void showSection(int index);
    int section() const;
    void setSectionLocked(int index, bool locked); // le cadenas de la section
    std::function<bool()> inBitmap; // le document actif est en mode Bitmap
    void fillMenu(QMenu& menu); // lignes du menu du panneau (PhotoCraft, brush_panel::panel_rows)

signals:
    void changed();          // un réglage a changé (la barre d'options et le curseur suivent)
    void brushesRequested(); // bouton Formes : le panneau Formes

private:
    struct Slider; // curseur et champ liés
    QListWidget* tipGrid(bool secondary);
    QWidget* tipPage();
    QWidget* shapeDynamicsPage();
    QWidget* scatteringPage();
    QWidget* colorDynamicsPage();
    QWidget* transferPage();
    QWidget* texturePage();
    QWidget* dualBrushPage();
    QWidget* posePage();
    QWidget* maskMode(const QString& objectName, std::function<img::MaskMode&(img::BrushSettings&)> mode, bool dual = false);
    QWidget* emptyPage(const QString& note);
    // Un curseur en % (ou en unités) relié à un réglage de la forme
    QWidget* slider(const QString& objectName, const QString& label, int min, int max, const QString& suffix,
                    std::function<int(const img::BrushSettings&)> get, std::function<void(img::BrushSettings&, int)> set);
    // Liste Contrôle d'un réglage dynamique (avec le nombre de pas du Fondu) ; angle : ses pilotages propres
    // overridden : le bouton de pression de la barre d'options du Crayon a pris la ligne (triangle d'avertissement, Pression
    // de la plume montrée et grisée, règle de PhotoCraft)
    // rotation : la liste propose la Rotation (partout sauf l'opacité et le flux)
    QWidget* control(const QString& objectName, bool angle, std::function<img::BrushDynamic&(img::BrushSettings&)> dynamic,
                     std::function<bool()> overridden = {}, bool rotation = true);
    bool takesPressureSize() const;
    bool takesPressureOpacity() const;
    bool heldByPressure(int section) const; // Dynamique de forme ou Transfert, coché par un bouton de pression
    QWidget* check(const QString& objectName, const QString& label, std::function<bool(const img::BrushSettings&)> get,
                   std::function<void(img::BrushSettings&, bool)> set);
    void edit(const std::function<void(img::BrushSettings&)>& f);
    void enablePage();
    void updatePreview();
    int currentPreset() const; // la forme prédéfinie choisie pour l'outil actif, ou -1
    void updatePreset(std::optional<bool> toolSettings);

    ToolState* tools_;
    QListWidget* sections_ = nullptr;
    QStackedWidget* pages_ = nullptr;
    QLabel* preview_ = nullptr;
    QToolButton* update_ = nullptr; // « Mettre à jour la forme actuelle avec ces réglages »
    QAction* updateTool_ = nullptr;
    QToolButton* create_ = nullptr; // « Créer une forme »
    std::vector<std::function<void()>> readers_; // relisent chaque commande
    QSet<QString> openCurves_; // courbes de réponse ouvertes, par ligne Contrôle
    bool syncing_ = false;
};
