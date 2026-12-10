// Barre d'options, sous les menus : les réglages de l'outil actif, dans l'ordre de Photoshop.
// Les réglages qui ne sont pas encore faits sont présents mais grisés.
#pragma once

#include "toolstate.h"

#include <QToolBar>

class QCheckBox;
class QSlider;
class QSpinBox;
class QStackedWidget;
class QToolButton;

class OptionsBar : public QToolBar {
    Q_OBJECT
public:
    explicit OptionsBar(ToolState* tools, QWidget* parent = nullptr);

    // À appeler quand l'outil ou ses réglages changent ailleurs (barre d'outils, raccourcis).
    void refresh();

signals:
    void changed();
    void zoomActualRequested();
    void fitOnScreenRequested();

private:
    struct BrushPage {
        img::BrushSettings* settings = nullptr;
        QToolButton* preset = nullptr;
        QSlider *size = nullptr, *hardness = nullptr;
        QSpinBox *opacity = nullptr, *flow = nullptr;
        QToolButton* pressureSize = nullptr;
    };
    QWidget* brushPage(BrushPage& page, img::BrushSettings* settings, bool eraser);
    QWidget* eyedropperPage();
    QWidget* viewPage(bool zoomTool);
    void syncBrush(BrushPage& page);

    ToolState* tools_;
    QStackedWidget* stack_;
    QToolButton* toolIcon_;
    BrushPage brush_, eraser_;
    QWidget *eyedropper_, *hand_, *zoom_, *empty_;
    QToolButton *zoomIn_ = nullptr, *zoomOut_ = nullptr;
    bool syncing_ = false;
};
