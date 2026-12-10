// Barre d'options, sous les menus : les réglages de l'outil actif, dans l'ordre de Photoshop.
// Les réglages qui ne sont pas encore faits sont présents mais grisés.
#pragma once

#include "toolstate.h"

#include <QToolBar>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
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
    void cropCommitRequested();
    void cropCancelRequested();
    void transformEdited(); // une valeur de la transformation a été tapée dans la barre
    void transformCommitRequested();
    void transformCancelRequested();

private:
    struct BrushPage {
        img::BrushSettings* settings = nullptr;
        QToolButton* preset = nullptr;
        QSlider *size = nullptr, *hardness = nullptr;
        QSpinBox *opacity = nullptr, *flow = nullptr;
        QToolButton* pressureSize = nullptr;
    };
    QWidget* brushPage(BrushPage& page, img::BrushSettings* settings, bool eraser);
    // Page des outils de sélection : les quatre modes, puis les réglages de la famille d'outils.
    struct SelectPage {
        QWidget* widget = nullptr;
        QToolButton* ops[4] = {};
        QCheckBox* antialias = nullptr;
    };
    void selectPage(SelectPage& page, bool marquee);
    QWidget* movePage();
    QWidget* cropPage();
    QWidget* transformPage();
    QWidget* bucketPage();
    QWidget* gradientPage();
    QWidget* eyedropperPage();
    QWidget* viewPage(bool zoomTool);
    void syncBrush(BrushPage& page);

    ToolState* tools_;
    QStackedWidget* stack_;
    QToolButton* toolIcon_;
    BrushPage brush_, eraser_;
    SelectPage marquee_, lasso_;
    QWidget* crop_ = nullptr;
    // Transformation manuelle
    QWidget* transform_ = nullptr;
    QDoubleSpinBox *transformX_ = nullptr, *transformY_ = nullptr, *transformW_ = nullptr, *transformH_ = nullptr;
    QDoubleSpinBox *transformAngle_ = nullptr, *transformSkewX_ = nullptr, *transformSkewY_ = nullptr;
    QToolButton* transformLink_ = nullptr;
    QComboBox* transformMethod_ = nullptr;
    QCheckBox* cropDelete_ = nullptr;
    QWidget *move_, *bucket_, *gradient_, *eyedropper_, *hand_, *zoom_, *empty_;
    // Pot de peinture
    QComboBox* bucketMode_ = nullptr;
    QSpinBox *bucketOpacity_ = nullptr, *bucketTolerance_ = nullptr;
    QCheckBox *bucketAntialias_ = nullptr, *bucketContiguous_ = nullptr, *bucketAllLayers_ = nullptr;
    // Dégradé
    QToolButton* gradientPreview_ = nullptr;
    QToolButton* gradientTypes_[5] = {};
    QComboBox* gradientMode_ = nullptr;
    QSpinBox* gradientOpacity_ = nullptr;
    QCheckBox *gradientReverse_ = nullptr, *gradientDither_ = nullptr;
    QToolButton *zoomIn_ = nullptr, *zoomOut_ = nullptr;
    bool syncing_ = false;
};
