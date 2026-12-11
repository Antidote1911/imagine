// Panneau Styles, comme celui de Photoshop : styles prédéfinis par groupes (vignette et nom), puis ceux de
// l'utilisateur (« Mes styles », gardés dans les réglages de l'application). Un clic applique le style aux
// calques sélectionnés, Maj + clic l'ajoute à leurs effets. Boutons du bas : Effacer le style, Créer un groupe
// (grisé), Créer un style, Supprimer le style.
#pragma once

#include "core/stylepresets.h"

#include <QIcon>
#include <QObject>
#include <QWidget>

#include <optional>

class QToolButton;
class QTreeWidget;

class StyleLibrary : public QObject {
    Q_OBJECT
public:
    static StyleLibrary& instance();
    const std::vector<img::StyleGroup>& groups() const { return groups_; }
    void add(img::StylePreset preset);
    bool remove(int group, int index); // seulement les styles de l'utilisateur
    bool isUser(int group) const;
    QString nextName() const; // « Style 1 », « Style 2 »…

signals:
    void changed();

private:
    StyleLibrary();
    void save() const;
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
    explicit StylePicker(QWidget* parent = nullptr);
    void choose(int group, int index, bool add); // pour les tests
    void setStyleable(bool on);                  // un calque actif peut-il recevoir un style

signals:
    void chosen(const img::StylePreset& preset, bool add);
    void clearRequested();
    void newRequested();

private:
    void rebuild();
    QTreeWidget* tree_;
    QToolButton *clear_, *add_, *remove_;
};
