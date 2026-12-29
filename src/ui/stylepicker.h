// Panneau Styles, comme celui de Photoshop : styles prédéfinis par groupes (vignette et nom), puis ceux de
// l'utilisateur (gardés dans les réglages de l'application ; un nouveau va après les groupes). Un clic applique le style aux
// calques sélectionnés, Maj + clic l'ajoute à leurs effets. Boutons du bas : Effacer le style, Créer un groupe
// (Nouveau groupe…), Créer un style, Supprimer le style.
#pragma once

#include "core/stylepresets.h"

#include <QIcon>
#include <QObject>
#include <QWidget>

#include <optional>

class QComboBox;
class QListWidget;
class QMenu;
class QToolButton;
class QTreeWidget;

class QSettings;

class StyleLibrary : public QObject {
    Q_OBJECT
public:
    static StyleLibrary& instance();
    void reload(); // relit ce qui est enregistré
    const std::vector<img::StyleGroup>& groups() const { return groups_; }
    // Après les groupes, hors d'eux (PhotoCraft #32118) : dans un groupe sans nom, toujours le dernier, retiré une fois vide
    void add(img::StylePreset preset);
    size_t namedGroups() const; // le nombre de groupes, sans celui-là
    bool remove(int group, int index); // seulement les styles de l'utilisateur
    bool rename(int group, int index, const QString& name); // index -1 pour le groupe lui-même
    bool isUser(int group) const;      // groupe de l'utilisateur
    int moveGroup(int group, int before); // son nouveau rang, −1 si rien ne bouge ; l'ordre est gardé (PhotoCraft #3658)
    QString nextName() const; // « Style 1 », « Style 2 »…
    int newGroup();           // Nouveau groupe… : « Groupe », « Groupe 1 »… à la fin ; rend sa place
    // Charger… (style.presets.importAsl) : un groupe au nom du fichier, qui remplace un groupe de l'utilisateur du même
    // nom (un nom de groupe prédéfini devient « nom 2 ») ; noms uniques dans toute la bibliothèque ; les motifs du
    // fichier entrent dans la bibliothèque des motifs. Erreur (vide si réussi) et remarques.
    QString importFile(const QString& path, QStringList* notes = nullptr);
    // Enregistrer… (style.presets.exportAsl) : les styles donnés en .asl ; erreur ou vide, et remarques
    static QString exportFile(const QString& path, const std::vector<img::StylePreset>& styles, QStringList* notes = nullptr);
    void resetForTests(); // les seuls styles prédéfinis
    // Migrer les paramètres prédéfinis : les groupes de l'utilisateur des réglages donnés dont le nom manque ici ; rend leur nombre
    int migrateFrom(QSettings& other);

signals:
    void changed();

private:
    StyleLibrary() { reload(); }
    void save() const;
    void changedLibrary();
    size_t insertGroup(img::StyleGroup group); // après les autres groupes, avant les styles hors d'eux ; rend sa place
    std::vector<img::StyleGroup> groups_;
};

QIcon styleIcon(const img::StylePreset& preset, int size);

// Boîte « Nouveau style » : nom, « Inclure les effets de calque », « Inclure les options de fusion de calque »
struct NewStyle {
    QString name;
    bool effects = true, blending = true;
};
std::optional<NewStyle> askNewStyle(QWidget* parent, const QString& name, const img::StylePreset& preview);

class StylePicker : public QWidget {
    Q_OBJECT
public:
    explicit StylePicker(QWidget* parent = nullptr, bool panel = true);
    void choose(int group, int index, bool add); // pour les tests
    void setStyleable(bool on);                  // un calque actif peut-il recevoir un style
    bool styleable() const;
    std::optional<img::StylePreset> selectedStyle() const; // style choisi dans la liste
    void fillMenu(QMenu& menu);                  // lignes du menu du panneau (PhotoCraft, PresetPanelMenu)

signals:
    void chosen(const img::StylePreset& preset, bool add);
    void clearRequested();
    void newRequested();
    void message(const QString& text); // barre d'état

private:
    void rebuild();
    void rebuildGrid();
    void showGrid(bool enabled);
    class QTreeWidgetItem* rowOf(int group, int index) const; // la ligne d'un groupe (index −1) ou d'un style
    QTreeWidget* tree_;
    QComboBox* groupFilter_;
    QListWidget* grid_;
    QToolButton *clear_, *add_, *remove_;
};
