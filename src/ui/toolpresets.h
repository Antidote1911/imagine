// Outils prédéfinis, comme dans Photoshop : un outil et ses options sous un nom (Fenêtre › Outils prédéfinis, et le
// sélecteur d'outils prédéfinis en tête de la barre d'options). « Inclure la couleur » garde aussi la couleur de premier
// plan. Les outils prédéfinis sont gardés d'une séance à l'autre.
#pragma once

#include "toolstate.h"

#include <QColor>
#include <QObject>
#include <QVariantMap>
#include <QWidget>

#include <optional>
#include <vector>

class QCheckBox;
class QListWidget;
class QToolButton;

struct ToolPreset {
    QString name;
    Tool tool = Tool::Brush;
    QVariantMap options;           // d'après captureToolOptions()
    std::optional<QColor> color;   // « Inclure la couleur »
};

// Options d'un outil (forme et réglages de sa barre d'options que garde Imagine)
QVariantMap captureToolOptions(const ToolState& tools, Tool tool);
void applyToolOptions(ToolState& tools, Tool tool, const QVariantMap& options);
// L'outil a une couleur de peinture (« Inclure la couleur » est proposé)
bool toolPaintsColor(Tool tool);

class ToolPresetLibrary : public QObject {
    Q_OBJECT
public:
    static ToolPresetLibrary& instance();
    const std::vector<ToolPreset>& presets() const { return presets_; }
    void add(ToolPreset preset);
    void remove(int index);
    void rename(int index, const QString& name);
    QString nextName(Tool tool) const; // « Pinceau 1 », « Pinceau 2 »…

signals:
    void changed();

private:
    ToolPresetLibrary();
    void save() const;
    std::vector<ToolPreset> presets_;
};

// Liste des outils prédéfinis, partagée par le panneau et le sélecteur de la barre d'options : « Outil actif
// seulement » ne montre que ceux de l'outil choisi ; un clic choisit l'outil prédéfini
class ToolPresetList : public QWidget {
    Q_OBJECT
public:
    // compact : sélecteur de la barre d'options (bouton Créer à droite de la case)
    ToolPresetList(ToolState* tools, bool compact, QWidget* parent = nullptr);
    void refresh();
    QListWidget* list() const { return list_; }
    QCheckBox* currentOnly() const { return currentOnly_; }

signals:
    void chosen(int index);    // numéro dans ToolPresetLibrary
    void createRequested();    // « Créer un outil prédéfini »

private:
    ToolState* tools_;
    QListWidget* list_ = nullptr;
    QCheckBox* currentOnly_ = nullptr;
    QToolButton* delete_ = nullptr;
};
