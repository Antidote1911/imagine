// Les panneaux Dégradés et Motifs partagent la grille, la liste et le réglage de taille des vignettes.
#pragma once

#include <QWidget>
#include <functional>

class GradientPicker;
class PatternPicker;
class QTreeWidget;
class QMenu;
class QAbstractItemView;
class QHBoxLayout;
class QToolButton;
namespace img {
struct GradientPreset;
}

class PresetPanel : public QWidget {
    Q_OBJECT
public:
    explicit PresetPanel(GradientPicker* gradients);
    explicit PresetPanel(PatternPicker* patterns);
    void fillMenu(QMenu& menu);
    // Une des cinq vues d'un sélecteur (Texte seul, Petite et Grande vignette, Petite et Grande liste), sans les boutons du bas
    void setLook(int look);
    // Panneaux, à droite du réglage de taille (PhotoCraft #10656) : Nouveau groupe et Nouveau dégradé (celui de l'outil,
    // aussitôt à renommer), ou Nouveau motif, rendu à l'appelant qui le grise ; puis Supprimer
    void addGradientButtons(std::function<img::GradientPreset()> current);
    QToolButton* addPatternButtons();

private:
    explicit PresetPanel(QTreeWidget* list, bool gradients);
    QToolButton* footerButton(const QString& name, const QString& icon, const QString& title);
    QTreeWidget* list_;
    QHBoxLayout* footer_ = nullptr;
    QAbstractItemView* active_ = nullptr;
};

// Sélecteur de dégradé d'un outil : la liste sous une barre à roue dentée et bouton Nouveau, avec les cinq vues, gardées sous
// key (PhotoCraft #18646). popup se ferme avant une question.
class GradientPickerBox : public QWidget {
    Q_OBJECT
public:
    GradientPickerBox(GradientPicker* picker, QMenu* popup, const QString& key, const QString& prefix, const std::function<void()>& create);
};
