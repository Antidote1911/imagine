// Dégradés prédéfinis : liste par groupes (panneau Dégradés et sélecteur de l'outil Dégradé) et aperçu d'un dégradé.
#pragma once

#include "presetimport.h"

#include "core/gradientpresets.h"

#include <QIcon>
#include <QTreeWidget>

#include <optional>

// Aperçu d'un dégradé (damier sous les parties transparentes)
QIcon gradientPresetIcon(const img::GradientStops& stops, QSize size);

// Bibliothèque des dégradés (panneau Dégradés, sélecteurs) : les groupes de PhotoCraft au départ, puis les .grd
// importés ; gardée dans les réglages comme un .grd (groupe, sous-groupe et dossier en chemin)
class QSettings;
class QMimeData;
class QMenu;

class GradientStore : public QObject {
    Q_OBJECT
public:
    static GradientStore& instance();
    const std::vector<img::GradientGroup>& groups() const { return groups_; }
    void setGroups(std::vector<img::GradientGroup> groups);
    int moveGroup(int group, int before); // son nouveau rang, −1 si rien ne bouge
    // À la fin, renommés (« Bleus 1 ») si leur nom est pris, sauf avec sameName
    void append(std::vector<img::GradientGroup> groups, bool sameName = false);
    void reset(); // les dégradés par défaut
    void reload();
    // Migrer les paramètres prédéfinis : les groupes des réglages donnés dont le nom manque ici, ajoutés à la fin ; rend leur nombre
    int migrateFrom(QSettings& other);
    // Nouveau dégradé (gradient.presets.new) : dans le premier groupe (« Paramètres prédéfinis » s'il n'y en a pas),
    // nom unique dans la bibliothèque (« nom 2 »…, « Personnalisé » s'il est vide) ; rend le nom retenu
    QString add(img::GradientPreset preset, const QString& name);
    // Import d'un .grd avec ses dossiers, dans un groupe au nom du fichier.
    PresetImport importFile(const QString& path, QWidget* parent = nullptr);
    // Export (gradient.presets.exportGrd) des dégradés donnés, chacun avec son chemin de groupes ; erreur ou vide
    static QString exportFile(const QString& path, const std::vector<std::pair<img::GradientPreset, std::vector<std::string>>>& items);

signals:
    void changed();

private:
    GradientStore();
    void save();
    std::vector<img::GradientGroup> groups_;
};

// Groupes repliables de dégradés ; un clic sur un dégradé émet chosen(preset)
class GradientPicker : public QTreeWidget {
    Q_OBJECT
public:
    explicit GradientPicker(QWidget* parent = nullptr);
    // Redessine les aperçus (les dégradés qui suivent les couleurs de premier plan et d'arrière-plan)
    void setColors(const QColor& foreground, const QColor& background);
    const std::vector<img::GradientGroup>& groups() const { return groups_; }
    // Pour les tests : choisit le dégradé du groupe g, rang i (dégradés du groupe lui-même, hors sous-groupes)
    void choose(int group, int index);
    // Choisit la ligne de ce nom, sans émettre chosen
    void showPreset(const QString& name);
    // Dégradé choisi dans la liste et le chemin de ses groupes (groupe, sous-groupe)
    std::optional<std::pair<img::GradientPreset, std::vector<std::string>>> selectedPreset() const;

    // Panneau Dégradés : un dégradé se glisse sur l'image, qui le dépose (CanvasWidget, Session::dropGradient)
    void enablePanelActions();
    void fillMenu(QMenu& menu, QAbstractItemView* view = nullptr);
    // Menu d'un sélecteur d'outil (PhotoCraft #18646) : ces commandes demandent d'abord, dans une boîte posée sur owner
    void renameSelected(QWidget* owner);
    void deleteRow(QWidget* owner = nullptr);
    void exportSelected(QWidget* owner);
    static void askAppendDefaults(QWidget* owner);
    static constexpr const char* kMime = "application/x-imagine-gradient";
    static std::optional<img::GradientPreset> presetFromMime(const QMimeData* data);

signals:
    void chosen(const img::GradientPreset& preset);

protected:
    QStringList mimeTypes() const override;
    QMimeData* mimeData(const QList<QTreeWidgetItem*>& items) const override;
    bool dropMimeData(QTreeWidgetItem* parent, int index, const QMimeData* data, Qt::DropAction action) override;

private:
    void rebuild();
    void rebuildIcons();
    bool event(QEvent* e) override;
    bool panel_ = false;
    bool rebuilding_ = false;
    void renameRow(QTreeWidgetItem* item);
    std::vector<std::pair<img::GradientPreset, std::vector<std::string>>> selectedGradients() const;
    const img::GradientPreset* presetAt(const QTreeWidgetItem* item) const;
    std::vector<img::GradientGroup> groups_;
    QColor foreground_ = Qt::black, background_ = Qt::white;
};
