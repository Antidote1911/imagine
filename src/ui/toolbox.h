// Barre d'outils verticale, dans l'ordre et avec les groupes de Photoshop. Un bouton par groupe : un clic
// prend l'outil courant du groupe, un appui long (ou un clic droit) ouvre le menu des outils du groupe.
// Les outils qui ne sont pas encore faits sont grisés.
#pragma once

#include "toolstate.h"

#include <QToolBar>

#include <vector>

class ColorWell;
class QToolButton;

class ToolBox : public QToolBar {
    Q_OBJECT
public:
    explicit ToolBox(ToolState* tools, QWidget* parent = nullptr);

    void setCurrent(Tool tool);
    // Raccourci clavier : prend l'outil courant du groupe de cette lettre ; s'il est déjà actif, ou avec
    // cycle = true (Maj + lettre), passe à l'outil suivant du groupe.
    void selectByKey(char key, bool cycle);
    ColorWell* colorWell() const { return well_; }

signals:
    void toolSelected(Tool tool);

private:
    struct Group {
        std::vector<Tool> tools;
        Tool current;
        QToolButton* button;
    };
    void showGroupTool(Group& g, Tool tool);

    ToolState* tools_;
    std::vector<Group> groups_;
    ColorWell* well_;
};
