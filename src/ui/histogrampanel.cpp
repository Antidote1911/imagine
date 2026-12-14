#include "histogrampanel.h"

#include "core/parallel.h"

#include "session.h"

#include <QComboBox>
#include <QStandardItemModel>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <vector>

namespace {
constexpr int kGraphHeight = 100;
const QString kDash = QStringLiteral("–");
} // namespace

HistogramPanel::HistogramPanel(QWidget* parent) : QWidget(parent)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(8, 6, 8, 6);
    auto* top = new QHBoxLayout;
    top->addWidget(new QLabel(tr("Couche :")));
    channel_ = new QComboBox;
    channel_->addItems({tr("RVB"), tr("Rouge"), tr("Vert"), tr("Bleu"), tr("Luminosité"), tr("Couleurs")});
    top->addWidget(channel_, 1);
    v->addLayout(top);
    graph_ = new QWidget;
    graph_->setFixedHeight(kGraphHeight + 2);
    graph_->setMinimumWidth(258);
    graph_->setMouseTracking(true);
    graph_->installEventFilter(this);
    v->addWidget(graph_);
    auto* src = new QHBoxLayout;
    src->addWidget(new QLabel(tr("Source :")));
    source_ = new QComboBox;
    source_->addItems({tr("Image entière"), tr("Calque sélectionné"), tr("Composite de réglage")});
    if (auto* model = qobject_cast<QStandardItemModel*>(source_->model())) model->item(2)->setEnabled(false); // pas encore fait
    src->addWidget(source_, 1);
    v->addLayout(src);
    auto* stats = new QGridLayout;
    stats->setHorizontalSpacing(8);
    stats->setVerticalSpacing(1);
    const auto cell = [stats](int row, int col, const QString& name) {
        stats->addWidget(new QLabel(name), row, col);
        auto* value = new QLabel(kDash);
        stats->addWidget(value, row, col + 1);
        return value;
    };
    mean_ = cell(0, 0, tr("Moyenne :"));
    dev_ = cell(1, 0, tr("Écart type :"));
    median_ = cell(2, 0, tr("Médiane :"));
    pixels_ = cell(3, 0, tr("Pixels :"));
    level_ = cell(0, 2, tr("Niveau :"));
    count_ = cell(1, 2, tr("Nombre :"));
    percent_ = cell(2, 2, tr("Pourcentage :"));
    cache_ = cell(3, 2, tr("Niveau de cache :"));
    stats->setColumnStretch(1, 1);
    stats->setColumnStretch(3, 1);
    v->addLayout(stats);
    v->addStretch();
    timer_ = new QTimer(this);
    timer_->setSingleShot(true);
    timer_->setInterval(250);
    // Panneau caché (replié en icône, onglet derrière un autre) : le compte attend qu'il se montre
    connect(timer_, &QTimer::timeout, this, [this] {
        if (session_ && !isVisible()) stale_ = true;
        else refreshNow();
    });
    connect(channel_, &QComboBox::currentIndexChanged, this, [this] {
        updateStats();
        graph_->update();
    });
    connect(source_, &QComboBox::currentIndexChanged, this, &HistogramPanel::refreshNow);
    setSession(nullptr);
}

void HistogramPanel::setSession(Session* session)
{
    if (session_) disconnect(session_, nullptr, this, nullptr);
    session_ = session;
    setEnabled(session != nullptr);
    if (session) {
        connect(session, &Session::pixelsChanged, timer_, qOverload<>(&QTimer::start));
        connect(session, &Session::selectionChanged, timer_, qOverload<>(&QTimer::start));
        connect(session, &Session::layersChanged, timer_, qOverload<>(&QTimer::start));
        connect(session, &Session::sizeChanged, timer_, qOverload<>(&QTimer::start));
    }
    refreshNow();
}

void HistogramPanel::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    if (stale_) refreshNow();
}

void HistogramPanel::setChannel(int index)
{
    channel_->setCurrentIndex(index);
}

void HistogramPanel::setSource(int index)
{
    source_->setCurrentIndex(index);
}

void HistogramPanel::refreshNow()
{
    timer_->stop();
    stale_ = false;
    hist_ = {};
    if (session_) {
        const img::Document& doc = session_->doc();
        const img::Layer* layer = doc.activeLayer();
        const bool layerOnly = source_->currentIndex() == 1 && layer && layer->hasPixels();
        // « Composite de réglage » (pas encore fait) compte comme l'image entière
        const bool masked = doc.hasSelection();
        const img::Rect area = masked ? doc.selection().bounds().intersected(doc.bounds()) : doc.bounds();
        // Bandes de 64 lignes comptées en parallèle, puis réunies
        const int band = 64;
        const int bands = area.h > 0 ? (area.h + band - 1) / band : 0;
        std::vector<img::Histogram> parts(static_cast<size_t>(bands));
        img::parallelFor(static_cast<size_t>(bands), [&](size_t k) {
            const int y0 = area.y + static_cast<int>(k) * band;
            const int bh = std::min(band, area.bottom() - y0);
            std::vector<uint8_t> rows(static_cast<size_t>(std::max(area.w, 1)) * bh * 4), cover(static_cast<size_t>(std::max(area.w, 1)));
            const img::Rect r{area.x, y0, area.w, bh};
            if (layerOnly) layer->pixels.readRect(r.translated(-layer->x, -layer->y), rows.data(), area.w * 4);
            else doc.composite(r, rows.data(), area.w * 4);
            for (int y = 0; y < bh; ++y) {
                if (masked) doc.selection().readRow(y0 + y, area.x, area.w, cover.data());
                img::addToHistogram(parts[k], &rows[static_cast<size_t>(y) * area.w * 4], area.w, masked ? cover.data() : nullptr);
            }
        });
        for (const img::Histogram& h : parts) {
            for (size_t c = 0; c < h.bins.size(); ++c)
                for (size_t b = 0; b < 256; ++b) hist_.bins[c][b] += h.bins[c][b];
            hist_.pixels += h.pixels;
        }
    }
    updateStats();
    graph_->update();
}

void HistogramPanel::inspect(int lo, int hi)
{
    range_ = std::make_pair(std::min(lo, hi), std::max(lo, hi));
    updateStats();
    graph_->update();
}

void HistogramPanel::updateStats()
{
    const int ch = std::min(channel_->currentIndex(), 4); // Couleurs : statistiques du composite RVB
    const auto& bins = hist_.channel(static_cast<img::HistChannel>(ch == 5 ? 0 : ch));
    const QLocale loc;
    uint64_t visible = 0;
    for (uint32_t b : bins) visible += b;
    if (!session_ || (visible == 0 && hist_.pixels == 0)) {
        for (QLabel* l : {mean_, dev_, median_, pixels_, level_, count_, percent_, cache_}) l->setText(kDash);
        return;
    }
    const img::HistogramStats s = img::histogramStats(bins, range_ ? range_->first : 0, range_ ? range_->second : 0);
    mean_->setText(loc.toString(s.mean, 'f', 2));
    dev_->setText(loc.toString(s.stdDev, 'f', 2));
    median_->setText(QString::number(s.median));
    pixels_->setText(loc.toString(static_cast<qulonglong>(hist_.pixels)));
    cache_->setText(QStringLiteral("1"));
    if (range_) {
        level_->setText(range_->first == range_->second ? QString::number(range_->first) : QStringLiteral("%1..%2").arg(range_->first).arg(range_->second));
        count_->setText(loc.toString(static_cast<qulonglong>(s.count)));
        percent_->setText(loc.toString(s.percentile, 'f', 2));
    } else {
        for (QLabel* l : {level_, count_, percent_}) l->setText(QString());
    }
}

QString HistogramPanel::statsText() const
{
    QStringList parts;
    for (const QLabel* l : findChildren<QLabel*>()) parts << l->text();
    return parts.join(QLatin1Char(' '));
}

int HistogramPanel::levelAt(double x) const
{
    const QRectF r = QRectF(graph_->rect()).adjusted(1, 1, -1, -1);
    return std::clamp(static_cast<int>((x - r.left()) / r.width() * 256), 0, 255);
}

bool HistogramPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (watched != graph_) return QWidget::eventFilter(watched, event);
    switch (event->type()) {
    case QEvent::Paint: {
        QPainter p(graph_);
        const QRect r = graph_->rect().adjusted(1, 1, -1, -1);
        p.fillRect(graph_->rect(), palette().color(QPalette::Window).darker(130));
        const int ch = channel_->currentIndex();
        const auto draw = [&](const std::array<uint32_t, 256>& bins, const QColor& color, uint32_t top) {
            if (top == 0) return;
            p.setPen(color);
            for (int i = 0; i < 256; ++i) {
                const int x0 = r.left() + i * r.width() / 256, x1 = r.left() + (i + 1) * r.width() / 256;
                const int h = static_cast<int>(std::lround(static_cast<double>(r.height()) * bins[i] / top));
                if (h)
                    for (int x = x0; x < std::max(x1, x0 + 1); ++x) p.drawLine(x, r.bottom(), x, r.bottom() - h + 1);
            }
        };
        const auto peak = [](const std::array<uint32_t, 256>& b) { return *std::max_element(b.begin(), b.end()); };
        // Plage survolée ou glissée : en clair derrière les barres
        if (range_) {
            const int x0 = r.left() + range_->first * r.width() / 256, x1 = r.left() + (range_->second + 1) * r.width() / 256;
            p.fillRect(QRect(x0, r.top(), std::max(1, x1 - x0), r.height()), QColor(255, 255, 255, 40));
        }
        if (ch == 5) { // Couleurs : les trois couches superposées, leurs recouvrements en couleurs mêlées
            uint32_t top = 0;
            for (int c = 1; c <= 3; ++c) top = std::max(top, peak(hist_.bins[static_cast<size_t>(c)]));
            p.setCompositionMode(QPainter::CompositionMode_Plus);
            draw(hist_.bins[1], QColor(200, 0, 0), top);
            draw(hist_.bins[2], QColor(0, 200, 0), top);
            draw(hist_.bins[3], QColor(0, 0, 200), top);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        } else {
            static const QColor colors[5] = {QColor(200, 200, 200), QColor(220, 60, 60), QColor(60, 200, 60), QColor(70, 110, 230),
                                             QColor(200, 200, 200)};
            const auto& bins = hist_.bins[static_cast<size_t>(ch)];
            draw(bins, colors[ch], peak(bins));
        }
        return true;
    }
    case QEvent::MouseButtonPress: {
        auto* e = static_cast<QMouseEvent*>(event);
        dragStart_ = levelAt(e->position().x());
        inspect(dragStart_, dragStart_);
        return true;
    }
    case QEvent::MouseMove: {
        auto* e = static_cast<QMouseEvent*>(event);
        const int level = levelAt(e->position().x());
        inspect((e->buttons() & Qt::LeftButton) && dragStart_ >= 0 ? dragStart_ : level, level);
        return true;
    }
    case QEvent::MouseButtonRelease:
        dragStart_ = -1;
        return true;
    case QEvent::Leave:
        if (dragStart_ < 0) {
            range_.reset();
            updateStats();
            graph_->update();
        }
        return false;
    default:
        return QWidget::eventFilter(watched, event);
    }
}
