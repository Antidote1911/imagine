// Les panneaux Dégradés et Motifs partagent la grille, la liste et le réglage de taille des vignettes.
#pragma once

#include <QWidget>
#include <functional>

class GradientPicker;
class PatternPicker;
class QTreeWidget;
class QMenu;
class QAbstractItemView;
class QMimeData;
class QTreeWidgetItem;

// Un dossier de la bibliothèque glissé dans sa liste ou sa grille change de place (PhotoCraft #3658). type : la bibliothèque,
// pour qu'un dossier de motifs ne tombe pas parmi les dégradés ; from : le rang du dossier glissé
QMimeData* presetFolderMime(const char* type, int from);
// Dossier glissé (−1 : ce n'en est pas un) et le rang devant lequel il tombe : sur un dossier, devant lui ; parmi ce qu'il contient, après
int presetFolderFrom(const char* type, const QMimeData* data);
int presetFolderPlace(const QTreeWidget* list, QTreeWidgetItem* parent, int index);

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
