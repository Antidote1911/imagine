// Panneau Formes (Fenêtre › Formes), comme Photoshop : en haut la taille, puis les formes prédéfinies rangées par
// groupe (vignette de la pointe, nom, aperçu du trait), en bas les boutons du panneau (Paramètres de forme ; créer un
// groupe, créer une forme et supprimer, grisés). Un clic choisit la forme de l'outil actif.
#pragma once

#include <QPixmap>
#include <QWidget>

#include "core/brushpresets.h"

class QSlider;
class QSpinBox;
class QTreeWidget;
class ToolState;

// Formes prédéfinies de l'utilisateur (Edition › Définir une forme prédéfinie…), gardées d'une séance à l'autre ;
// elles suivent les formes intégrées, hors des groupes, comme dans Photoshop
class BrushLibrary : public QObject {
    Q_OBJECT
public:
    static BrushLibrary& instance();
    const std::vector<img::BrushPreset>& user() const { return user_; }
    void add(img::BrushPreset preset);
    // Nom proposé : celui du document enregistré (« Nom 2 »… s'il est pris), sinon « Forme échantillon 1 »…
    QString nextName(const QString& document = {}) const;
    // Forme numéro index : les formes intégrées, puis celles de l'utilisateur
    const img::BrushPreset* at(int index) const;
    int count() const;

signals:
    void changed();

private:
    BrushLibrary();
    void save() const;
    std::vector<img::BrushPreset> user_;
};

// Remplit une liste (panneau Formes, sélecteur de la barre d'options) : groupes intégrés, puis formes de
// l'utilisateur ; chaque élément porte son numéro (BrushLibrary::at) dans Qt::UserRole
void fillBrushPresetList(QTreeWidget* list, int iconWidth, int iconHeight);

// Marque dans une de ces listes la forme nommée, ou aucune
void markBrushPreset(QTreeWidget* list, const std::string& name);

// Vignette d'une forme prédéfinie : la pointe, puis un court trait en S (aussi pour le sélecteur de la barre d'options)
QPixmap brushPresetThumbnail(const img::BrushSettings& preset, int w, int h);

class BrushesPanel : public QWidget {
    Q_OBJECT
public:
    explicit BrushesPanel(ToolState* tools, QWidget* parent = nullptr);
    void refresh(); // relit la taille de l'outil actif
    // Pour les tests : choisit la forme prédéfinie nommée
    bool choose(const QString& name);
    QTreeWidget* list() const { return list_; }

signals:
    void changed();              // la forme de l'outil a changé
    void brushToolNeeded();      // forme choisie avec un outil qui n'en a pas : le Pinceau devient actif
    void brushSettingsRequested(); // bouton du panneau Paramètres de forme

private:
    void apply(const img::BrushPreset& preset);

    ToolState* tools_;
    QSlider* sizeSlider_ = nullptr;
    QSpinBox* size_ = nullptr;
    QTreeWidget* list_ = nullptr;
    bool syncing_ = false;
};
