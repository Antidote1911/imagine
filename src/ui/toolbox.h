// Barre d'outils verticale, dans l'ordre et avec les groupes de Photoshop. Un bouton par groupe : un clic
// prend l'outil courant du groupe, un appui long (ou un clic droit) ouvre le menu des outils du groupe.
// Les outils qui ne sont pas encore faits sont grisés. Edition › Barre d'outils… la personnalise : groupes
// réordonnés, outils mis de côté sous le bouton « … » (Outils supplémentaires).
#pragma once

#include "toolstate.h"

#include <QToolBar>

#include <vector>

class ColorWell;
class QToolButton;
class QVBoxLayout;

// Disposition de la barre : les groupes de haut en bas, puis les outils supplémentaires
struct ToolbarLayout {
    std::vector<std::vector<Tool>> groups;
    std::vector<Tool> extras;
    static ToolbarLayout defaults();
    static ToolbarLayout load(); // la disposition enregistrée (les outils absents reviennent à leur place)
    void save() const;
    bool operator==(const ToolbarLayout&) const = default;
};

class ToolBox : public QToolBar {
    Q_OBJECT
public:
    explicit ToolBox(ToolState* tools, QWidget* parent = nullptr);

    void setCurrent(Tool tool);
    // Raccourci clavier : prend l'outil courant du groupe de cette lettre ; s'il est déjà actif, ou avec
    // cycle = true (Maj + lettre), passe à l'outil suivant du groupe.
    void selectByKey(char key, bool cycle);
    ColorWell* colorWell() const { return well_; }
    QToolButton* quickMaskButton() const { return quickMask_; } // Mode Masque (Q)
    void setToolbarLayout(const ToolbarLayout& layout);
    const ToolbarLayout& toolbarLayout() const { return layout_; }
    int groupCount() const { return static_cast<int>(groups_.size()); }
    QToolButton* extrasButton() const { return extras_; }

signals:
    void toolSelected(Tool tool);
    void customizeRequested(); // « Modifier la barre d'outils… » du bouton « … »
    void toolDoubleClicked(Tool tool); // double-clic sur un outil (Zoom : 100 %, Main : taille écran)

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Group {
        std::vector<Tool> tools;
        Tool current;
        QToolButton* button;
    };
    void showGroupTool(Group& g, Tool tool);
    void rebuild();

    ToolState* tools_;
    ToolbarLayout layout_;
    std::vector<Group> groups_;
    QWidget* groupsBox_ = nullptr;
    QVBoxLayout* groupsLayout_ = nullptr;
    QToolButton* extras_ = nullptr;
    ColorWell* well_;
    QToolButton* quickMask_ = nullptr;
};
