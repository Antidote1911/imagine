#include "histogrampanel.h"

#include "core/imagefile.h"
#include "core/parallel.h"

#include "session.h"

#include <QActionGroup>
#include <QComboBox>
#include <QMenu>
#include <QSettings>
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
    channelRow_ = new QWidget;
    auto* top = new QHBoxLayout(channelRow_);
    top->setContentsMargins(0, 0, 0, 0);
    top->addWidget(new QLabel(tr("Couche :")));
    channel_ = new QComboBox;
    listChannels(mode_);
    top->addWidget(channel_, 1);
    v->addWidget(channelRow_);
    graph_ = new QWidget;
    graph_->setFixedHeight(kGraphHeight + 2);
    graph_->setMinimumWidth(258);
    graph_->setMouseTracking(true);
    graph_->installEventFilter(this);
    v->addWidget(graph_);
    sourceRow_ = new QWidget;
    auto* src = new QHBoxLayout(sourceRow_);
    src->setContentsMargins(0, 0, 0, 0);
    src->addWidget(new QLabel(tr("Source :")));
    source_ = new QComboBox;
    source_->addItems({tr("Image entière"), tr("Calque sélectionné"), tr("Composite de réglage")});
    if (auto* model = qobject_cast<QStandardItemModel*>(source_->model())) model->item(2)->setEnabled(false); // pas encore fait
    src->addWidget(source_, 1);
    v->addWidget(sourceRow_);
    statsBox_ = new QWidget;
    auto* stats = new QGridLayout(statsBox_);
    stats->setContentsMargins(0, 0, 0, 0);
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
    v->addWidget(statsBox_);
    // Vue de toutes les couches : un petit graphique par couche de couleur, sous les statistiques
    allBox_ = new QWidget;
    allBox_->setLayout(new QVBoxLayout);
    allBox_->layout()->setContentsMargins(0, 4, 0, 0);
    allBox_->layout()->setSpacing(2);
    v->addWidget(allBox_);
    v->addStretch();
    const QSettings settings;
    view_ = static_cast<View>(std::clamp(settings.value(QStringLiteral("histogram/view"), 0).toInt(), 0, 2));
    showStats_ = settings.value(QStringLiteral("histogram/statistics"), true).toBool();
    inColor_ = settings.value(QStringLiteral("histogram/inColor"), false).toBool();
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
    listChannels(mode_); // petits graphiques
    applyView();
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

// Entrées de PhotoCraft : composite, couches, Luminosité et Couleurs ; pas de Couleurs en Lab, un gris n'a que Gris
void HistogramPanel::listChannels(img::ColorMode mode)
{
    mode_ = mode;
    QList<std::pair<QString, int>> items;
    switch (mode) {
    case img::ColorMode::Bitmap:
    case img::ColorMode::Grayscale:
    case img::ColorMode::Duotone: items = {{tr("Gris"), 0}}; break;
    case img::ColorMode::Lab: items = {{tr("Clarté"), 0}, {QStringLiteral("a"), 1}, {QStringLiteral("b"), 2}, {tr("Luminosité"), 4}}; break;
    case img::ColorMode::Cmyk:
        items = {{tr("CMJN"), 0}, {tr("Cyan"), 1}, {tr("Magenta"), 2}, {tr("Jaune"), 3}, {tr("Noir"), 5}, {tr("Luminosité"), 4}, {tr("Couleurs"), -1}};
        break;
    default: items = {{tr("RVB"), 0}, {tr("Rouge"), 1}, {tr("Vert"), 2}, {tr("Bleu"), 3}, {tr("Luminosité"), 4}, {tr("Couleurs"), -1}};
    }
    const QSignalBlocker quiet(channel_);
    channel_->clear();
    entries_.clear();
    for (const auto& [name, bins] : items) {
        channel_->addItem(name);
        entries_.push_back(bins);
    }
    if (!allBox_) return;
    // Couches de couleur de la vue de toutes les couches : celles du mode, sans composite ni Luminosité
    for (auto& [w, c] : small_) delete w;
    small_.clear();
    for (QLabel* l : allBox_->findChildren<QLabel*>(Qt::FindDirectChildrenOnly)) delete l;
    if (items.size() < 2) return;
    for (const auto& [name, bins] : items) {
        if (bins < 0 || bins == 4 || (bins == 0 && mode_ != img::ColorMode::Lab)) continue;
        allBox_->layout()->addWidget(new QLabel(name));
        auto* g = new QWidget;
        g->setFixedHeight(kGraphHeight / 2 + 2);
        g->installEventFilter(this);
        allBox_->layout()->addWidget(g);
        small_.emplace_back(g, bins);
    }
}

// Niveaux de l'entrée choisie ; Couleurs : ceux du composite (statistiques)
const std::array<uint32_t, 256>& HistogramPanel::shownBins() const
{
    const int i = channel_->currentIndex() < 0 ? 0 : entries_[static_cast<size_t>(channel_->currentIndex())];
    return hist_.bins[static_cast<size_t>(std::max(i, 0))];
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
        if (doc.color.format.mode != mode_) {
            listChannels(doc.color.format.mode);
            applyView();
        }
        const bool plain = doc.color.format.plainRgb8();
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
            std::vector<uint8_t> rows(plain ? static_cast<size_t>(std::max(area.w, 1)) * bh * 4 : 0), cover(static_cast<size_t>(std::max(area.w, 1)));
            const img::Rect r{area.x, y0, area.w, bh};
            const auto channels = static_cast<size_t>(doc.color.format.channels());
            std::vector<float> exact(plain ? 0 : static_cast<size_t>(std::max(area.w, 1)) * static_cast<size_t>(bh) * channels);
            if (!plain && layerOnly) img::readNative(layer->pixels, doc.color, r.translated(-layer->x, -layer->y), exact.data());
            else if (!plain) img::mergedNative(doc, r, exact.data());
            else if (layerOnly) layer->pixels.readRect(r.translated(-layer->x, -layer->y), rows.data(), area.w * 4);
            else doc.composite(r, rows.data(), area.w * 4);
            for (int y = 0; y < bh; ++y) {
                if (masked) doc.selection().readRow(y0 + y, area.x, area.w, cover.data());
                if (!plain) img::addToHistogram(parts[k], doc.color, &exact[static_cast<size_t>(y) * static_cast<size_t>(area.w) * channels], area.w, masked ? cover.data() : nullptr);
                else img::addToHistogram(parts[k], &rows[static_cast<size_t>(y) * area.w * 4], area.w, masked ? cover.data() : nullptr);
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
    const auto& bins = shownBins();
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

void HistogramPanel::paintBins(QWidget* w, int ch, bool colored)
{
    QPainter p(w);
    const QRect r = w->rect().adjusted(1, 1, -1, -1);
    p.fillRect(w->rect(), palette().color(QPalette::Window).darker(130));
    const bool cmyk = mode_ == img::ColorMode::Cmyk;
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
    // Plage survolée ou glissée : en clair derrière les barres du graphique principal
    if (range_ && w == graph_) {
        const int x0 = r.left() + range_->first * r.width() / 256, x1 = r.left() + (range_->second + 1) * r.width() / 256;
        p.fillRect(QRect(x0, r.top(), std::max(1, x1 - x0), r.height()), QColor(255, 255, 255, 40));
    }
    static const QColor gray(200, 200, 200);
    // Teinte de chaque couche, dans l'ordre de HistChannel
    const QColor inks[6] = {gray, {0, 170, 200}, {200, 50, 150}, {200, 180, 0}, gray, {120, 120, 120}};
    const QColor lights[6] = {gray, {220, 60, 60}, {60, 200, 60}, {70, 110, 230}, gray, gray};
    if (ch < 0) { // Couleurs : les couches superposées, leurs recouvrements en couleurs mêlées
        const std::vector<size_t> layers = cmyk ? std::vector<size_t>{1, 2, 3, 5} : std::vector<size_t>{1, 2, 3};
        const QColor plus[6] = {gray, {200, 0, 0}, {0, 200, 0}, {0, 0, 200}, gray, gray};
        uint32_t top = 0;
        for (size_t c : layers) top = std::max(top, peak(hist_.bins[c]));
        p.setCompositionMode(QPainter::CompositionMode_Plus);
        for (size_t c : layers) draw(hist_.bins[c], cmyk ? inks[c].darker(170) : plus[c], top);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    } else {
        const auto& bins = hist_.bins[static_cast<size_t>(ch)];
        const bool lab = mode_ == img::ColorMode::Lab;
        // Hors de la vue compacte, une couche est grise sauf avec « Afficher les couches en couleur »
        draw(bins, !colored || lab ? gray : cmyk ? inks[ch] : lights[ch], peak(bins));
    }
}

bool HistogramPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Paint)
        for (const auto& [w, c] : small_)
            if (watched == w) {
                paintBins(w, c, inColor_);
                return true;
            }
    if (watched != graph_) return QWidget::eventFilter(watched, event);
    switch (event->type()) {
    case QEvent::Paint:
        paintBins(graph_, entries_[static_cast<size_t>(std::max(channel_->currentIndex(), 0))], view_ == View::Compact || inColor_);
        return true;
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

void HistogramPanel::applyView()
{
    const bool expanded = view_ != View::Compact;
    channelRow_->setVisible(expanded);
    sourceRow_->setVisible(expanded);
    statsBox_->setVisible(expanded && showStats_);
    allBox_->setVisible(view_ == View::AllChannels && !small_.empty());
    graph_->update();
    for (const auto& [w, c] : small_) w->update();
}

void HistogramPanel::setView(View v)
{
    view_ = v;
    QSettings().setValue(QStringLiteral("histogram/view"), static_cast<int>(v));
    applyView();
}

void HistogramPanel::setShowStatistics(bool on)
{
    showStats_ = on;
    QSettings().setValue(QStringLiteral("histogram/statistics"), on);
    applyView();
}

void HistogramPanel::setChannelsInColor(bool on)
{
    inColor_ = on;
    QSettings().setValue(QStringLiteral("histogram/inColor"), on);
    applyView();
}

// Menu du panneau, dans l'ordre de PhotoCraft (ScopePanel::panel_rows)
void HistogramPanel::fillMenu(QMenu& menu)
{
    menu.addAction(tr("Actualisation sans cache"), this, &HistogramPanel::refreshNow)->setEnabled(session_ != nullptr);
    menu.addSeparator();
    auto* views = new QActionGroup(&menu);
    const std::pair<View, QString> rows[] = {{View::Compact, tr("Vue compacte")}, {View::Expanded, tr("Vue étendue")},
                                             {View::AllChannels, tr("Vue de toutes les couches")}};
    for (const auto& [v, label] : rows) {
        QAction* a = menu.addAction(label, this, [this, v] { setView(v); });
        a->setCheckable(true);
        a->setChecked(view_ == v);
        views->addAction(a);
    }
    menu.addSeparator();
    QAction* stats = menu.addAction(tr("Afficher les statistiques"), this, [this](bool on) { setShowStatistics(on); });
    stats->setCheckable(true);
    stats->setChecked(showStats_);
    QAction* color = menu.addAction(tr("Afficher les couches en couleur"), this, [this](bool on) { setChannelsInColor(on); });
    color->setCheckable(true);
    color->setChecked(inColor_);
}
