// Formes de l'application (prédéfinies, puis celles de « Créer une forme personnalisée ») et leur liste par groupes :
// panneau Formes et sélecteur « Forme » de la barre d'options de l'outil Forme personnalisée.
#pragma once

#include "core/shapelibrary.h"

#include <QIcon>
#include <QObject>
#include <QTreeWidget>

// Bibliothèque commune à toutes les fenêtres ; les formes créées vont dans le dernier groupe, « Mes formes », et
// sont gardées dans les réglages de l'application
class QSettings;
class QMenu;

class ShapeLibrary : public QObject {
    Q_OBJECT
public:
    static ShapeLibrary& instance();
    void reload(); // relit ce qui est enregistré
    const std::vector<img::ShapeGroup>& groups() const { return groups_; }
    void add(img::ShapePreset shape);
    // Un fichier .csh dans un groupe à son nom ; rend l'erreur, vide si tout va bien
    QString importFile(const QString& path, QString* group = nullptr);
    void askImport(QWidget* parent);
    const img::ShapePreset* withId(const std::string& id) const; // la forme qu'une action de Photoshop désigne ; nullptr : aucune, ou plusieurs
    QString nextName() const; // « Forme 1 », « Forme 2 »…
    // Gestionnaire des paramètres prédéfinis : les formes numérotées dans l'ordre de la liste, groupes à la suite ; un
    // groupe vidé disparaît. Toute la liste est alors gardée d'une séance à l'autre
    QStringList names() const;
    void rename(int index, const QString& name);
    void remove(int index);
    int addGroup();
    int moveGroup(int group, int before);
    int moveShape(int group, int index, int toGroup, int before);
    void renameGroup(int group, const QString& name);
    void removeGroup(int group);
    void reset(); // pour les tests : les formes intégrées seules
    // Migrer les paramètres prédéfinis : les groupes des réglages donnés dont le nom manque ici ; rend leur nombre
    int migrateFrom(QSettings& other);

signals:
    void changed();
    void renamed(const img::ShapePreset& previous, const QString& name);

private:
    ShapeLibrary() { reload(); }
    void save() const;
    void saveLibrary();
    std::vector<img::ShapeGroup> groups_;
    bool edited_ = false; // liste retouchée par le Gestionnaire : gardée entière
};

QIcon shapeIcon(const img::Path& path, QSize size);

class ShapePicker : public QTreeWidget {
    Q_OBJECT
public:
    // folded : tous les groupes sont fermés au départ (sélecteur de la barre d'options, PhotoCraft)
    explicit ShapePicker(QWidget* parent = nullptr, bool folded = false);
    void enablePanelActions();
    void fillMenu(QMenu& menu);
    void newGroup(); // aussitôt à renommer
    void deleteRow(); // après question
    static const img::ShapePreset* presetFromMime(const QMimeData* data);
    void choose(int group, int index); // pour les tests

signals:
    void chosen(const img::ShapePreset& shape);

protected:
    bool event(QEvent* e) override;
    Qt::DropActions supportedDropActions() const override { return Qt::CopyAction; }
    bool dropMimeData(QTreeWidgetItem* parent, int index, const QMimeData* data, Qt::DropAction action) override;
    QStringList mimeTypes() const override;
    QMimeData* mimeData(const QList<QTreeWidgetItem*>& items) const override;

private:
    void rebuild();
    bool moveShape(QModelIndex source, int destination, int before);
    void renameRow(QTreeWidgetItem* item);
    bool foldedAtFirst_ = false;
};
