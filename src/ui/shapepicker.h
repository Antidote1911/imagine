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

class ShapeLibrary : public QObject {
    Q_OBJECT
public:
    static ShapeLibrary& instance();
    const std::vector<img::ShapeGroup>& groups() const { return groups_; }
    void add(img::ShapePreset shape);
    QString nextName() const; // « Forme 1 », « Forme 2 »…
    // Gestionnaire des paramètres prédéfinis : les formes numérotées dans l'ordre de la liste, groupes à la suite ; un
    // groupe vidé disparaît. Toute la liste est alors gardée d'une séance à l'autre
    QStringList names() const;
    void rename(int index, const QString& name);
    void remove(int index);
    void reset(); // pour les tests : les formes intégrées seules
    // Migrer les paramètres prédéfinis : les groupes des réglages donnés dont le nom manque ici ; rend leur nombre
    int migrateFrom(QSettings& other);

signals:
    void changed();

private:
    ShapeLibrary();
    void save() const;
    std::vector<img::ShapeGroup> groups_;
    bool edited_ = false; // liste retouchée par le Gestionnaire : gardée entière
};

QIcon shapeIcon(const img::Path& path, QSize size);

class ShapePicker : public QTreeWidget {
    Q_OBJECT
public:
    explicit ShapePicker(QWidget* parent = nullptr);
    void enablePanelActions();
    static const img::ShapePreset* presetFromMime(const QMimeData* data);
    void choose(int group, int index); // pour les tests

signals:
    void chosen(const img::ShapePreset& shape);

protected:
    QStringList mimeTypes() const override;
    QMimeData* mimeData(const QList<QTreeWidgetItem*>& items) const override;

private:
    void rebuild();
};
