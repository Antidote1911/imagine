#include "calculationspreview.h"

#include "canvaswidget.h"

#include "core/colormanage.h"
#include <QPromise>
#include <QThreadPool>

#include <cmath>
#include <utility>

struct CalculationsPreview::Job {
    std::atomic_bool cancelled{false};
    std::vector<float> values;
    QImage gray;

    void render(const img::Calculation& request)
    {
        values = request.run(&cancelled);
        if (values.empty()) return;
        const auto& doc = *request.sources[0].doc;
        gray = QImage(doc.width(), doc.height(), QImage::Format_Grayscale8);
        if (gray.isNull()) return;
        const float* src = values.data();
        for (int y = 0; y < gray.height(); ++y) {
            if (cancelled.load(std::memory_order_relaxed)) return;
            auto* row = gray.scanLine(y);
            for (int x = 0; x < gray.width(); ++x) row[x] = static_cast<uchar>(std::lround(*src++ * 255.f));
        }
    }
};

CalculationsPreview::CalculationsPreview(CanvasWidget* canvas, std::function<img::Calculation()> settings)
    : canvas_(canvas), settings_(std::move(settings))
{
    timer_.setSingleShot(true);
    QObject::connect(&timer_, &QTimer::timeout, &timer_, [this] { start(); });
    QObject::connect(&watcher_, &QFutureWatcher<void>::finished, &watcher_, [this] {
        busy_ = false;
        if (!enabled_ || !canvas_) return;
        if (current_) canvas_->setSelectionPreview(current_->gray);
        else if (!timer_.isActive()) start();
    });
}

CalculationsPreview::~CalculationsPreview()
{
    if (current_) current_->cancelled = true;
    if (canvas_) canvas_->setSelectionPreview({});
}

void CalculationsPreview::update(bool enabled)
{
    enabled_ = enabled;
    timer_.stop();
    if (current_) current_->cancelled = true;
    current_.reset();
    if (!canvas_) return;
    if (!enabled) canvas_->setSelectionPreview({});
    else timer_.start(25); // regrouper les changements rapides, notamment la saisie de l’opacité
}

void CalculationsPreview::start()
{
    if (busy_ || !canvas_) return;
    busy_ = true;
    current_ = std::make_shared<Job>();
    auto done = std::make_shared<QPromise<void>>();
    done->start();
    watcher_.setFuture(done->future());
    // Un seul calcul à la fois. Seuls les instantanés et les données de cette tâche passent au fil de travail.
    QThreadPool::globalInstance()->start(img::withColorSettings([job = current_, done, request = settings_()] {
        try {
            job->render(request);
        } catch (const std::bad_alloc&) {
            job->gray = {};
        }
        done->finish();
    }));
}

std::vector<float> CalculationsPreview::takeResult()
{
    timer_.stop();
    enabled_ = false;
    if (canvas_) canvas_->setSelectionPreview({});
    if (busy_) watcher_.waitForFinished();
    // Un changement invalide immédiatement la tâche en cours, même si OK précède le prochain affichage.
    if (current_) return std::move(current_->values);
    return settings_().run();
}
