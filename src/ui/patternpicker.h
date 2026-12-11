// Motifs de l'application (intégrés, puis ceux de « Utiliser comme motif ») et leur liste par groupes : panneau
// Motifs, sélecteurs de motif de la barre d'options et de la boîte Remplir.
#pragma once

#include "core/pattern.h"

#include <QIcon>
#include <QObject>
#include <QTreeWidget>

// Bibliothèque commune à toutes les fenêtres ; les motifs ajoutés vont dans le dernier groupe, « Mes motifs »
class PatternLibrary : public QObject {
    Q_OBJECT
public:
    static PatternLibrary& instance();
    const std::vector<img::PatternGroup>& groups() const { return groups_; }
    const img::Pattern* find(const std::string& name) const;
    void add(img::Pattern pattern);

signals:
    void changed();

private:
    PatternLibrary();
    std::vector<img::PatternGroup> groups_;
};

QIcon patternIcon(const img::Pattern& pattern, QSize size);

class PatternPicker : public QTreeWidget {
    Q_OBJECT
public:
    explicit PatternPicker(QWidget* parent = nullptr);
    void choose(int group, int index); // pour les tests

signals:
    void chosen(const img::Pattern& pattern);

private:
    void rebuild();
};
