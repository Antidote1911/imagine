// Formes de l'application (prédéfinies, puis celles de « Créer une forme personnalisée ») et leur liste par groupes :
// panneau Formes et sélecteur « Forme » de la barre d'options de l'outil Forme personnalisée.
#pragma once

#include "core/shapelibrary.h"

#include <QIcon>
#include <QObject>
#include <QTreeWidget>

// Bibliothèque commune à toutes les fenêtres ; les formes créées vont dans le dernier groupe, « Mes formes », et
// sont gardées dans les réglages de l'application
class ShapeLibrary : public QObject {
    Q_OBJECT
public:
    static ShapeLibrary& instance();
    const std::vector<img::ShapeGroup>& groups() const { return groups_; }
    void add(img::ShapePreset shape);
    QString nextName() const; // « Forme 1 », « Forme 2 »…

signals:
    void changed();

private:
    ShapeLibrary();
    void save() const;
    std::vector<img::ShapeGroup> groups_;
};

QIcon shapeIcon(const img::Path& path, QSize size);

class ShapePicker : public QTreeWidget {
    Q_OBJECT
public:
    explicit ShapePicker(QWidget* parent = nullptr);
    void choose(int group, int index); // pour les tests

signals:
    void chosen(const img::ShapePreset& shape);

private:
    void rebuild();
};
