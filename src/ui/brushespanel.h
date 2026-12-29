// Panneau Formes (Fenêtre › Formes), comme Photoshop : en haut la taille, puis les formes prédéfinies rangées par
// groupe (vignette de la pointe, nom, aperçu du trait), en bas les boutons du panneau (Paramètres de forme ; créer un
// groupe, créer une forme et supprimer). Un clic choisit la forme de l'outil actif.
#pragma once

#include "presetimport.h"

#include <QIcon>
#include <QPixmap>
#include <QWidget>

#include "core/brushpresets.h"

#include <functional>
#include <optional>

class QLineEdit;
class QSlider;
class QSpinBox;
class QToolButton;
class QTreeWidget;
class ToolState;

// Formes prédéfinies : les formes intégrées, puis celles de l'utilisateur (Edition › Définir une forme prédéfinie…), hors
// des groupes, comme dans Photoshop. Le panneau et le Gestionnaire des paramètres prédéfinis partagent la liste ;
// elle est gardée d'une séance à l'autre (une forme intégrée par son nom d'origine)
// Plusieurs formes peuvent porter le même nom (PhotoCraft #20690) : rank compte les précédentes, sans tenir compte de la casse
struct BrushRef {
    std::string name;
    int rank = 0;
};
using BrushRefMap = std::function<std::optional<BrushRef>(const BrushRef&)>; // moc lit mal ce type écrit dans un signal

class BrushLibrary : public QObject {
    Q_OBJECT
public:
    static BrushLibrary& instance();
    void add(img::BrushPreset preset);
    // Une conversion multiple ajoute un groupe entier, avec les noms donnés même s'ils sont déjà pris, et ne recharge les
    // listes qu'une fois. Sans groupe, un nom pris reçoit un numéro.
    void addConverted(std::vector<img::BrushPreset> presets, const QString& group);
    PresetImport importAbr(const QString& path, QWidget* parent = nullptr);
    bool exportAbr(const QString& path, const QList<int>& indices, QString& message) const;
    bool askImport(QWidget* parent);
    // Une image devient une pointe à son nom : la fenêtre principale, qui sait la lire, le fait (PhotoCraft #3279). Rend le
    // message d'erreur, vide si la forme est ajoutée
    std::function<QString(const QString& path)> importImage;
    void askExport(QWidget* parent, const QList<int>& indices) const;
    void reload(); // recharge les formes enregistrées, pointes partagées comprises
    QIcon thumbnail(int index, int width, int height) const;
    // Nom proposé : celui du document enregistré (« Nom 2 »… s'il est pris), sinon « Forme échantillon 1 »…
    QString nextName(const QString& document = {}) const;
    void countSampled() { ++sampled_; } // une forme vient de garder « Forme échantillon N »
    // Forme numéro index, dans l'ordre de la liste
    const img::BrushPreset* at(int index) const;
    int count() const;
    // Gestionnaire des paramètres prédéfinis (règles de PhotoCraft) : un nom déjà pris (sans tenir compte de la casse)
    // est refusé, sauf pour changer la casse d'un nom déjà partagé ; une forme intégrée renommée devient une forme de
    // l'utilisateur
    bool rename(int index, const QString& name);
    bool renameGroup(const QStringList& path, const QString& name); // groupe puis éventuels sous-dossiers
    void remove(int index);
    void remove(QSet<int> indices); // en une fois ; les outils oublient les formes qui ne sont plus dans la liste
    // Les formes rangées dans un groupe ou un de ses dossiers (chemin de kFolderPath : le groupe, puis les dossiers)
    QSet<int> under(const QStringList& path) const;
    // Les formes indices quittent leur place pour un nouveau groupe, à la fin de la liste : un groupe n'existe que par ses
    // formes, comme dans PhotoCraft (brush.presets.move). Faux si le nom est vide ou pris.
    bool group(const QSet<int>& indices, const QString& name);
    bool hasGroup(const QString& name) const;
    // Les formes indices, dans leur ordre, vont dans le dossier into (chemin de kFolderPath ; vide : hors des groupes), devant la
    // forme before, ou après la dernière du dossier (-1). folder : le dossier qu'elles forment, qui garde son nom et ses
    // sous-dossiers ; faux s'il irait en lui-même, ou là où un autre porte son nom (PhotoCraft brush.presets.move, moveGroup)
    bool place(const QSet<int>& indices, const QStringList& into, int before, const QStringList& folder = {});
    bool placeAfter(const QSet<int>& indices, const QStringList& into, int after); // derrière la forme after, même si elle est de celles-là
    // La forme de ce nom, sans tenir compte de la casse, ou -1 ; rank : laquelle de celles qui le portent
    int indexOf(const std::string& name, int rank = 0) const;
    int rankOf(int index) const; // le rank qui retrouve la forme numéro index
    // La forme numéro index prend les réglages brush sur place : son nom, son groupe et son rang restent ; une forme
    // intégrée devient une forme de l'utilisateur. toolSettings : la choisir rend aussi le mode, l'opacité, le flux et les
    // boutons de pression ; sans valeur, elle garde son choix (PhotoCraft #20093)
    bool update(int index, const img::BrushSettings& brush, std::optional<bool> toolSettings = std::nullopt);
    void move(int index, int to);
    void reset(); // pour les tests : les formes intégrées seules

signals:
    void changed();
    // Des formes ont changé de nom ou de place, ou sont parties : now rend où est celle d'avant, ou rien
    void rearranged(const BrushRefMap& now);

private:
    struct Entry {
        img::BrushPreset preset;
        std::string builtin; // nom d'origine d'une forme intégrée, vide pour une forme de l'utilisateur
        mutable QIcon preview{};
        quint64 id = nextId();
    };
    static quint64 nextId();
    // Enregistre et annonce un changement de la liste ; change rend faux s'il n'a rien fait
    bool edit(const std::function<bool()>& change);
    BrushLibrary();
    void readSettings();
    void save() const;
    std::vector<Entry> all_;
    int sampled_ = 0; // le dernier N, sans qu'il soit enregistré
};

// Remplit une liste (panneau Formes, sélecteur de la barre d'options) : groupes intégrés, puis formes de
// l'utilisateur ; chaque élément porte son numéro (BrushLibrary::at) dans Qt::UserRole
void fillBrushPresetList(QTreeWidget* list, int iconWidth, int iconHeight, bool editable = false);
// Les dossiers ouverts ou fermés comme ils sont gardés, après une recherche
void restoreBrushFolders(QTreeWidget* list);

// Ne montre que les formes dont le nom contient text, avec leurs groupes ouverts. Un groupe trouvé par son nom montre tout son
// contenu (groupContents, le sélecteur) ou son en-tête seul (le panneau, PhotoCraft #17657) ; vide, tout revient
void searchBrushList(QTreeWidget* list, const QString& text, bool groupContents);

// Marque dans une de ces listes la forme nommée, ou aucune
void markBrushPreset(QTreeWidget* list, const std::string& name, int rank = 0);

// Vignette d'une forme prédéfinie : la pointe, puis un court trait en S (aussi pour le sélecteur de la barre d'options)
QPixmap brushPresetThumbnail(const img::BrushSettings& preset, int w, int h);
// La pointe seule : à sa taille, ou réduite au carré de côté side
QPixmap brushTipThumbnail(const img::BrushSettings& preset, int side, const QColor& ink = {220, 220, 220});

class BrushesPanel : public QWidget {
    Q_OBJECT
public:
    explicit BrushesPanel(ToolState* tools, QWidget* parent = nullptr);
    void refresh(); // relit la taille de l'outil actif
    // Pour les tests : choisit la forme prédéfinie nommée
    bool choose(const QString& name);
    void choose(int index) { apply(index); } // Edition › Rechercher
    void fillMenu(QMenu& menu);
    static void fillLibraryMenu(QMenu& menu, QTreeWidget* list, ToolState* tools, QWidget* parent);
    QTreeWidget* list() const { return list_; }

signals:
    void changed();              // la forme de l'outil a changé
    void foregroundChanged();    // la forme contient aussi une couleur
    void brushToolNeeded();      // forme choisie avec un outil qui n'en a pas : le Pinceau devient actif
    void brushSettingsRequested(); // bouton du panneau Paramètres de forme

private:
    void apply(int index);
    void showGrid(bool on);
    void createGroup();
    void enableButtons();
    void rowMenu(class QTreeWidgetItem* item, QPoint globalPos);

    ToolState* tools_;
    class ScaledSlider* sizeSlider_ = nullptr;
    QSpinBox* size_ = nullptr;
    QTreeWidget* list_ = nullptr;
    QSlider* thumbs_ = nullptr; // taille des cases de la vue en grille
    QToolButton *group_ = nullptr, *create_ = nullptr, *remove_ = nullptr;
    QLineEdit* search_ = nullptr;
    std::optional<std::pair<int, BrushRef>> unmarked_; // l'outil et sa forme quand la recherche a effacé le surlignage
    bool syncing_ = false;
};
