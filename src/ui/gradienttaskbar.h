#pragma once

#include "contexttaskbar.h"
#include "core/livegradient.h"

class CanvasWidget;
class GradientPicker;
class QComboBox;
class QSlider;
struct ToolState;
namespace img {
struct Layer;
}

// Barre des tâches d'un calque Dégradé. Les gestes de l'outil et la barre partagent l'arrêt choisi.
class GradientTaskBar : public CommandTaskBar {
    Q_OBJECT
public:
    GradientTaskBar(CanvasWidget* canvas, ToolState* tools);
    void refresh();
    QRectF anchor();
    static bool available(const CanvasWidget& canvas);

signals:
    void propertiesRequested();

private:
    const img::Layer* target() const;
    void change(const img::FillContent& fill, const QString& label);
    void editStop();
    void setOpacity(int value);
    void finishOpacity();

    uint64_t heldLayer_ = 0;
    img::GradientLine heldLine_;
    float heldRatio_ = 1;
    img::GradientType heldStyle_ = img::GradientType::Linear;
    CanvasWidget* canvas_;
    ToolState* tools_;
    QToolButton *swatch_, *stop_, *reverse_, *opacity_;
    GradientPicker* presets_;
    QComboBox* style_;
    QMenu* sliderMenu_;
    QSlider* slider_;
    struct Drag {
        uint64_t uid;
        int index;
        img::FillContent original;
    };
    std::optional<Drag> drag_;
};
