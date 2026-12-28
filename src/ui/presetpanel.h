// Les panneaux Dégradés et Motifs partagent la grille, la liste et le réglage de taille des vignettes.
#pragma once

#include <QWidget>
#include <functional>

class GradientPicker;
class PatternPicker;
class QTreeWidget;
class QMenu;
class QAbstractItemView;

class PresetPanel : public QWidget {
    Q_OBJECT
public:
    explicit PresetPanel(GradientPicker* gradients);
    explicit PresetPanel(PatternPicker* patterns);
    void fillMenu(QMenu& menu);
    // Une des cinq vues d'un sélecteur (Texte seul, Petite et Grande vignette, Petite et Grande liste), sans les boutons du bas
    void setLook(int look);

private:
    explicit PresetPanel(QTreeWidget* list, bool gradients);
    QTreeWidget* list_;
    QAbstractItemView* active_ = nullptr;
};

// Sélecteur de dégradé d'un outil : la liste sous une barre à roue dentée et bouton Nouveau, avec les cinq vues, gardées sous
// key (PhotoCraft #18646). popup se ferme avant une question.
class GradientPickerBox : public QWidget {
    Q_OBJECT
public:
    GradientPickerBox(GradientPicker* picker, QMenu* popup, const QString& key, const QString& prefix, const std::function<void()>& create);
};
