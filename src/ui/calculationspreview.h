// Image › Opérations. Le canevas montre la couche calculée sans toucher au document.
#pragma once

#include "core/applyimage.h"

#include <QFutureWatcher>
#include <QPointer>
#include <QTimer>

#include <functional>

class CanvasWidget;

class CalculationsPreview {
public:
    CalculationsPreview(CanvasWidget* canvas, std::function<img::Calculation()> settings);
    ~CalculationsPreview();
    void update(bool enabled);
    std::vector<float> takeResult();

private:
    struct Job;
    QPointer<CanvasWidget> canvas_;
    std::function<img::Calculation()> settings_;
    QTimer timer_;
    QFutureWatcher<void> watcher_;
    std::shared_ptr<Job> current_;
    bool busy_ = false, enabled_ = false;
    void start();
};
