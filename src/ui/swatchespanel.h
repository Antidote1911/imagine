// Panneau « Nuancier », celui de PhotoCraft : les nuances rangées en groupes (dossiers repliables), en carrés jointifs.
// Clic : couleur de premier plan ; Alt + clic ou Ctrl + clic : arrière-plan. Double-clic : renommer. Suppr : supprimer.
// En bas : Créer un groupe, Créer une nuance, Supprimer. Menu du panneau : nouvelle nuance, nouveau groupe, importer,
// remplacer, exporter (.aco, .act, .ase), réinitialiser (règles de PhotoCraft, swatch_cmds.rs et swatches/menu.rs).
#pragma once

#include "core/swatchfile.h"

#include <QColor>
#include <QObject>
#include <QSet>
#include <QWidget>

#include <functional>
#include <optional>
#include <vector>

class QLineEdit;
class QMenu;
class QScrollArea;
class QToolButton;
struct ToolState;

// La bibliothèque de nuances, partagée par tous les nuanciers ouverts et gardée dans les réglages (fichier .ase)
class SwatchStore : public QObject {
    Q_OBJECT
public:
    static SwatchStore& instance();
    void reload(); // relit ce qui est enregistré
    const std::vector<img::SwatchGroup>& groups() const { return groups_; }
    void setGroups(std::vector<img::SwatchGroup> groups);
    int count() const;
    // Ajoute une nuance RVB au groupe group (−1 : le premier, créé s'il manque) ; nom rendu unique (« nom 2 »…) ;
    // rend la place de la nuance
    std::pair<int, int> add(const QColor& color, const QString& name, int group = -1);
    QString nextName() const;                     // le premier « Nuancier N » libre
    int newGroup();                               // « Groupe », « Groupe 1 »… à la fin ; rend sa place
    void remove(int group, int index);
    void removeGroup(int group, bool keepSwatches); // keepSwatches : dans le groupe du dessus (Photoshop)
    // « before » est une position d’insertion avant retrait. Rend la place finale ou −1 en cas d’erreur.
    int moveGroup(int group, int before);
    int moveSwatch(int group, int index, int toGroup, int before);
    void rename(int group, int index, const QString& name);
    void renameGroup(int group, const QString& name);
    void reset(); // les nuances par défaut
    // Fichiers : erreur (vide si réussi) et remarques de ce que le format n'a pas gardé
    QString importFile(const QString& path, bool replace, QStringList* notes = nullptr);
    QString exportFile(const QString& path, img::SwatchFormat format, QStringList* notes = nullptr) const;
    static QColor display(const img::SwatchEntry& e); // couleur affichée (sRVB)

signals:
    void changed();

private:
    SwatchStore() { reload(); }
    void save();
    std::vector<img::SwatchGroup> groups_;
};

// Les nuances de la bibliothèque au bas d'un menu de fond ou de contour, en carrés jointifs : un clic en choisit une et
// referme le menu (PhotoCraft #33937)
void addSwatches(QMenu* menu, std::function<void(const QColor&)> choose);

class SwatchesPanel : public QWidget {
    Q_OBJECT
public:
    explicit SwatchesPanel(ToolState* tools, QWidget* parent = nullptr);
    void fillMenu(QMenu& menu); // lignes du menu du panneau (PhotoCraft, SwatchesMenu::rows)
    // Nuances dans l'ordre des groupes, pour les tests
    int swatchCount() const;
    QColor swatch(int i) const;
    // Nuance ou groupe (index −1) choisi
    struct Pick {
        int group = -1, index = -1;
    };
    Pick selected() const { return selected_; }
    void select(Pick p);
    void choose(Pick p); // comme un clic : la nuance devient la couleur de premier plan
    void newSwatch(); // la couleur de premier plan dans le groupe de la nuance choisie
    void newGroup();
    void deleteSelected();
    bool collapsed(int group) const;
    void setCollapsed(int group, bool on);

signals:
    void changed();             // une couleur de l'outil a changé
    void foregroundPicked();   // après changed() : un clic sur une nuance, qui recolore ce qui est sélectionné
    void message(const QString&); // remarques d'un import ou d'un export

private:
    friend class SwatchGrid;
    ToolState* tools_;
    class SwatchGrid* grid_;
    QLineEdit* search_;
    QScrollArea* scroll_;
    QToolButton* delete_;
    Pick selected_;
    QSet<QString> collapsed_; // groupes repliés, par nom
    QSet<QString> filteredCollapsed_;
    QString filter_;
    void refresh();
    void use(Pick p, bool background);
    void importOrReplace(bool replace);
    void exportAs(img::SwatchFormat format);
};
