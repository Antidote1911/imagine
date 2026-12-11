// Edition › Barre d'outils… : la boîte « Personnaliser la barre d'outils » de Photoshop. À gauche la barre d'outils
// (un élément par groupe, ses autres outils en dessous), à droite les outils supplémentaires ; on glisse les
// outils d'une liste à l'autre, sur un outil pour l'ajouter à son groupe ou entre deux pour en faire un groupe.
#pragma once

#include "toolbox.h"

#include <QDialog>

class QTreeWidget;

class ToolbarDialog : public QDialog {
    Q_OBJECT
public:
    ToolbarDialog(const ToolbarLayout& layout, QWidget* parent);
    ToolbarLayout toolbarLayout() const;
    void setToolbarLayout(const ToolbarLayout& layout);
    QTreeWidget* toolsList() const { return bar_; }
    QTreeWidget* extrasList() const { return extras_; }

private:
    void normalize(); // après un dépôt : un groupe par élément de premier niveau, pas plus de deux niveaux
    QTreeWidget *bar_ = nullptr, *extras_ = nullptr;
};
