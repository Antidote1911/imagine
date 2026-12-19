// Les panneaux Dégradés et Motifs partagent la grille, la liste et le réglage de taille des vignettes.
#pragma once

#include <QWidget>

class GradientPicker;
class PatternPicker;
class QTreeWidget;
class QMenu;
class QAbstractItemView;

class PresetPanel : public QWidget {
    Q_OBJECT
public:
    explicit PresetPanel(GradientPicker* gradients);
    explicit PresetPanel(PatternPicker* patterns);
    void fillMenu(QMenu& menu);

private:
    explicit PresetPanel(QTreeWidget* list, bool gradients);
    QTreeWidget* list_;
    QAbstractItemView* active_ = nullptr;
};
