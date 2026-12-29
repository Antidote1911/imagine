#include "histogrampanel.h"

#include "icons.h"
#include "session.h"

#include "core/colormanage.h"
#include <QActionGroup>
#include <QComboBox>
#include <QFutureWatcher>
#include <QKeyEvent>
#include <QMenu>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPromise>
#include <QThreadPool>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <memory>

namespace {
constexpr int kGraphHeight = 100;
const QString kDash = QStringLiteral("–");

QString channelKey(img::ColorMode mode, int channel)
{
    if (channel == 0) return QStringLiteral("composite");
    if (channel == -1) return QStringLiteral("colors");
    if (channel == 4) return QStringLiteral("luminosity");
    if (mode == img::ColorMode::Lab) return channel == 1 ? QStringLiteral("a") : QStringLiteral("b");
    if (mode == img::ColorMode::Cmyk) {
        if (channel == 5) return QStringLiteral("black");
        return channel == 1 ? QStringLiteral("cyan") : channel == 2 ? QStringLiteral("magenta") : QStringLiteral("yellow");
    }
    return channel == 1 ? QStringLiteral("red") : channel == 2 ? QStringLiteral("green") : QStringLiteral("blue");
}

int markerLevel(const img::Readout& color, int channel)
{
    const auto bin = [](float v) { return qRound(std::clamp(v, 0.f, 1.f) * 255); };
    const auto& rgb = color.rgb;
    if (channel == 4) return bin(0.30f * rgb[0] + 0.59f * rgb[1] + 0.11f * rgb[2]);
    if (color.format.mode == img::ColorMode::Cmyk) {
        const auto& ink = color.cmyk;
        if (channel > 0) return bin(1 - ink[channel == 5 ? 3 : channel - 1]);
        return bin(1 - (ink[0] + ink[1] + ink[2] + ink[3]) / 4);
    }
    if (color.format.mode == img::ColorMode::Lab)
        return channel == 1 || channel == 2 ? bin((color.lab[channel] + 128) / 255) : bin(color.lab[0] / 100);
    if (channel >= 1 && channel <= 3) return bin(rgb[channel - 1]);
    return (bin(rgb[0]) + bin(rgb[1]) + bin(rgb[2])) / 3;
}

struct Counts {
    img::Histogram current;
    std::optional<img::Histogram> original;
};

// Conserver la pile et la sélection courantes, en remettant seulement la cible du réglage à son état initial.
std::optional<img::Document> beforePreview(Session& session)
{
    const auto& doc = session.doc();
    const auto* active = doc.activeLayer();
    if (!active) return {};
    if (session.previewing()) {
        img::Document before = doc;
        if (const auto plane = session.paintTargetBeforePreview()) {
            auto& target = before.layer(doc.active());
            if (session.editingMask() && target.mask) before.chosenMask()->pixels = plane->pixels;
            else target.pixels = plane->pixels;
        } else session.history().revert(before);
        return before;
    }
    if (!active->adjustment) return {};
    img::Document saved = doc;
    session.history().revert(saved);
    for (const auto& layer : saved.layers()) {
        if (layer.uid != active->uid || !layer.adjustment || layer.adjustment == active->adjustment) continue;
        if (img::encodeAdjustment(*layer.adjustment) == img::encodeAdjustment(*active->adjustment)) return {};
        img::Document before = doc;
        before.layer(doc.active()).adjustment = layer.adjustment;
        return before;
    }
    return {};
}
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
    channel_->setObjectName(QStringLiteral("histogramChannel"));
    top->addWidget(channel_, 1);
    const auto refreshButton = [this](QWidget* parent, const QString& icon, const QString& name) {
        auto* button = new QToolButton(parent);
        button->setObjectName(name);
        button->setAutoRaise(true);
        button->setIcon(icons::get(icon));
        button->setToolTip(tr("Actualisation sans cache"));
        button->setAccessibleName(button->toolTip());
        connect(button, &QToolButton::clicked, this, &HistogramPanel::uncachedRefresh);
        return button;
    };
    top->addWidget(refreshButton(channelRow_, QStringLiteral("refresh-cw"), QStringLiteral("histogramRefresh")));
    v->addWidget(channelRow_);
    graph_ = new QWidget;
    graph_->setObjectName(QStringLiteral("histogramGraph"));
    graph_->setFixedHeight(kGraphHeight + 2);
    graph_->setMinimumWidth(258);
    graph_->setFocusPolicy(Qt::StrongFocus);
    graph_->setAccessibleName(tr("Histogramme"));
    auto* escape = new QShortcut(QKeySequence(Qt::Key_Escape), graph_);
    escape->setContext(Qt::WidgetShortcut);
    connect(escape, &QShortcut::activated, this, &HistogramPanel::clearRange);
    warning_ = refreshButton(graph_, QStringLiteral("triangle-alert"), QStringLiteral("histogramWarning"));
    warning_->setFixedSize(22, 22);
    warning_->setToolTip(tr("Affichage approximatif ou en attente. Cliquer pour compter tous les pixels."));
    warning_->hide();
    graph_->setMouseTracking(true);
    graph_->installEventFilter(this);
    // Le volet de la colonne d'icônes n'a pas le bouton de menu des panneaux ancrés.
    graph_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(graph_, &QWidget::customContextMenuRequested, this, [this](QPoint pos) {
        QMenu menu(graph_);
        fillMenu(menu);
        menu.exec(graph_->mapToGlobal(pos));
    });
    v->addWidget(graph_);
    sourceRow_ = new QWidget;
    auto* src = new QHBoxLayout(sourceRow_);
    src->setContentsMargins(0, 0, 0, 0);
    src->addWidget(new QLabel(tr("Source :")));
    source_ = new QComboBox;
    source_->setObjectName(QStringLiteral("histogramSource"));
    source_->addItems({tr("Image entière"), tr("Calque sélectionné")});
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
    cacheLevels_ = std::clamp(settings.value(QStringLiteral("prefs/cacheLevels"), 4).toInt(), 1, img::kMaxHistogramLevel);
    preferredChannel_ = settings.value(QStringLiteral("histogram/channel")).toString();
    view_ = static_cast<View>(std::clamp(settings.value(QStringLiteral("histogram/view"), 0).toInt(), 0, 2));
    preferredSource_ = static_cast<img::HistSource>(std::clamp(settings.value(QStringLiteral("histogram/source"), 0).toInt(), 0, 2));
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
        preferredChannel_ = channel_->currentData().toString();
        QSettings().setValue(QStringLiteral("histogram/channel"), preferredChannel_);
        updateStats();
        graph_->update();
    });
    connect(source_, &QComboBox::currentIndexChanged, this, [this](int index) {
        preferredSource_ = static_cast<img::HistSource>(index);
        QSettings().setValue(QStringLiteral("histogram/source"), index);
        clearRange(); // les niveaux relevés étaient ceux de l'autre source ; changer de couche les garde (PhotoCraft #30367)
        refreshNow();
    });
    listChannels(mode_); // petits graphiques
    applyView();
    setSession(nullptr);
}

void HistogramPanel::setSession(Session* session)
{
    if (session_ != session) {
        exact_ = false;
        seenLayer_.reset();
        hist_ = {};
        original_.reset();
        range_.reset();
        rangeSelected_ = false;
        dragStart_ = -1;
    }
    if (session_) disconnect(session_, nullptr, this, nullptr);
    session_ = session;
    setEnabled(session != nullptr);
    if (session) {
        connect(session, &Session::pixelsChanged, this, &HistogramPanel::invalidate);
        connect(session, &Session::selectionChanged, this, [this] {
            ++selections_;
            invalidate();
        });
        connect(session, &Session::historyChanged, this, &HistogramPanel::invalidate);
        connect(session, &Session::layersChanged, this, [this] {
            syncSources();
            // Un autre calque choisi ne change aucun pixel : le compte de la même source reste, et un compte sans cache aussi ; une
            // autre source se compte au même niveau (PhotoCraft #125)
            const bool exact = exact_ && session_->revision() == revision_;
            if (session_->revision() == revision_ && subject() == counted_) return;
            invalidate();
            exact_ = exact;
        });
        connect(session, &Session::sizeChanged, this, &HistogramPanel::invalidate);
    }
    if (session && !isVisible() && int64_t(session->doc().width()) * session->doc().height() > (1 << 20)) invalidate();
    else refreshNow();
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
        channel_->addItem(name, channelKey(mode, bins));
        entries_.push_back(bins);
    }
    channel_->setCurrentIndex(std::max(0, channel_->findData(preferredChannel_)));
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
    if (index >= 0 && index < channel_->count()) channel_->setCurrentIndex(index);
}

void HistogramPanel::setSource(int index)
{
    if (index >= 0 && index < source_->count()) source_->setCurrentIndex(index);
}

void HistogramPanel::syncSources()
{
    // Un changement de calque ou de vue peut rendre la source indisponible sans effacer le choix.
    const QSignalBlocker quiet(source_);
    const img::Document* doc = session_ ? &session_->doc() : nullptr;
    const bool multiple = doc && doc->layerCount() > 1;
    const bool adjustment = multiple && doc->activeLayer() && doc->activeLayer()->isAdjustment();
    if (adjustment && source_->count() == 2) source_->addItem(tr("Composite de réglage"));
    else if (!adjustment && source_->count() == 3) source_->removeItem(2);
    // La vue compacte garde la source choisie dans les autres : elle n'a que le menu en moins (PhotoCraft e0f8666455)
    sourceRow_->setVisible(multiple && view_ != View::Compact);
    const auto source = multiple ? img::resolveHistSource(*doc, preferredSource_) : img::HistSource::EntireImage;
    // Un autre calque à qui le composite de réglage ne va pas : l'image entière reste choisie ensuite (PhotoCraft 9aa30f24a6)
    if (doc) {
        const uint64_t layer = doc->activeLayer() ? doc->activeLayer()->uid : 0;
        const auto before = std::exchange(seenLayer_, layer);
        if (before && *before != layer && preferredSource_ == img::HistSource::AdjustmentComposite && source != preferredSource_) {
            preferredSource_ = img::HistSource::EntireImage;
            QSettings().setValue(QStringLiteral("histogram/source"), int(preferredSource_));
        }
    }
    source_->setCurrentIndex(static_cast<int>(source));
}

void HistogramPanel::setSamplers(const std::vector<std::optional<img::Readout>>& colors)
{
    if (colors.empty() && samplers_.empty()) return;
    samplers_ = colors;
    graph_->update();
}

void HistogramPanel::setCacheLevels(int levels)
{
    levels = std::clamp(levels, 1, img::kMaxHistogramLevel);
    if (levels == cacheLevels_) return;
    cacheLevels_ = levels;
    if (session_) invalidate();
}

void HistogramPanel::uncachedRefresh()
{
    exact_ = true;
    clearRange(); // PhotoCraft #30367
    refreshNow();
}

void HistogramPanel::invalidate()
{
    ++generation_;
    exact_ = false;
    stale_ = true;
    warning_->show();
    if (isVisible() && !timer_->isActive()) timer_->start();
}

HistogramPanel::Subject HistogramPanel::subject() const
{
    const int source = source_->currentIndex();
    const img::Layer* active = session_ && source > 0 ? session_->doc().activeLayer() : nullptr;
    return {session_, source, active ? active->uid : 0, selections_};
}

void HistogramPanel::refreshNow()
{
    timer_->stop();
    const uint64_t generation = ++generation_;
    syncSources();
    if (session_ && session_->doc().color.format.mode != mode_) {
        listChannels(session_->doc().color.format.mode);
        applyView();
    }
    pending_ = false;
    counted_ = subject();
    revision_ = session_ ? session_->revision() : 0;
    if (!session_) {
        stale_ = false;
        hist_ = {};
        original_.reset();
        return updatePlot();
    }
    const auto& doc = session_->doc();
    const int limit = exact_ ? 1 : cacheLevels_;
    const auto source = static_cast<img::HistSource>(source_->currentIndex());
    if (int64_t(doc.width()) * doc.height() <= (1 << 20)) {
        hist_ = img::computeHistogram(doc, source, limit);
        original_.reset();
        if (const auto before = beforePreview(*session_)) original_ = img::computeHistogram(*before, source, limit);
        stale_ = false;
        return updatePlot();
    }
    // Une seule tâche à la fois. Les tuiles en lecture sont partagées avec le document par copie à l'écriture.
    stale_ = true;
    updatePlot();
    if (running_) {
        pending_ = true;
        return;
    }
    running_ = true;
    auto* watcher = new QFutureWatcher<Counts>(this);
    auto job = std::make_shared<QPromise<Counts>>();
    job->start();
    connect(watcher, &QFutureWatcher<Counts>::finished, this, [this, watcher, generation, counted = subject(), mode = doc.color.format.mode] {
        watcher->deleteLater();
        running_ = false;
        // Des retouches qui se suivent : montrer ce compte, encore marqué périmé, sans attendre une pause (PhotoCraft 899e69f24f)
        if (session_ && counted == subject() && mode == session_->doc().color.format.mode && watcher->future().resultCount()) {
            const auto counts = watcher->result();
            hist_ = counts.current;
            original_ = counts.original;
            if (generation == generation_) stale_ = false;
            updatePlot();
        }
        if (pending_ && !timer_->isActive()) refreshNow();
    });
    watcher->setFuture(job->future());
    QThreadPool::globalInstance()->start(img::withColorSettings([job, input = img::Document(doc), before = beforePreview(*session_), source, limit] {
        try {
            Counts counts;
            counts.current = img::computeHistogram(input, source, limit);
            if (before) counts.original = img::computeHistogram(*before, source, limit);
            job->addResult(std::move(counts));
        } catch (const std::bad_alloc&) {
            // Garder le dernier graphique et le bouton de recalcul si la mémoire manque.
        }
        job->finish();
    }));
}

void HistogramPanel::updatePlot()
{
    warning_->setVisible(session_ && (stale_ || hist_.cacheLevel > 1));
    updateStats();
    graph_->update();
    for (const auto& [w, c] : small_) w->update();
}

void HistogramPanel::inspect(int lo, int hi)
{
    lo = std::clamp(lo, 0, 255);
    hi = std::clamp(hi, 0, 255);
    range_ = std::make_pair(std::min(lo, hi), std::max(lo, hi));
    updateStats();
    graph_->update();
}

void HistogramPanel::clearRange()
{
    rangeSelected_ = false;
    dragStart_ = -1;
    range_.reset();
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
    cache_->setText(QString::number(hist_.cacheLevel));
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
    // L'aperçu reste en plein, le tracé fin montre les niveaux d'avant le réglage.
    if (original_) {
        const auto& before = original_->bins[std::max(0, ch)];
        const auto scale = ch < 0 ? peak(before) : std::max(1u, peak(hist_.bins[ch]));
        if (scale) {
            QPainterPath outline;
            outline.moveTo(r.bottomLeft());
            for (int i = 0; i < 256; ++i) {
                const double height = std::min(1., double(before[i]) / scale) * (r.height() - 1);
                outline.lineTo(r.left() + (i + 0.5) * r.width() / 256, r.bottom() - height);
            }
            p.setPen(QColor(246, 246, 246, 210));
            p.drawPath(outline);
        }
    }
    if (w != graph_) return;
    if (rangeSelected_ && range_) {
        p.setPen(palette().color(QPalette::Highlight));
        for (int level : {range_->first, range_->second + 1}) {
            const int x = std::min(r.right(), r.left() + level * r.width() / 256);
            p.drawLine(x, r.top(), x, r.bottom());
        }
    }
    QFont font = p.font();
    font.setPixelSize(11);
    p.setFont(font);
    for (size_t i = 0; i < samplers_.size(); ++i) {
        if (!samplers_[i]) continue;
        const int x = r.left() + markerLevel(*samplers_[i], ch) * (r.width() - 1) / 255;
        const int y = r.bottom() - 15;
        const QString label = QString::number(i + 1);
        const int width = p.fontMetrics().horizontalAdvance(label) + 4;
        const QRect badge(x + width + 2 <= r.right() ? x + 2 : x - width - 2, y - 7, width, 14);
        p.fillRect(badge, QColor(22, 22, 22, 210));
        p.setPen(Qt::white);
        p.drawLine(x, y, x, r.bottom());
        p.drawText(badge, Qt::AlignCenter, label);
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
    case QEvent::Resize:
        warning_->move(graph_->width() - warning_->width() - 3, 3);
        return false;
    case QEvent::ShortcutOverride:
    case QEvent::KeyPress: {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() != Qt::Key_Left && key->key() != Qt::Key_Right) return false;
        event->accept();
        if (event->type() == QEvent::ShortcutOverride) return true;
        const int step = key->key() == Qt::Key_Left ? -1 : 1;
        auto [lo, hi] = rangeSelected_ && range_ ? *range_ : std::pair{128, 128};
        if (key->modifiers().testFlag(Qt::ShiftModifier)) lo = std::clamp(lo + step, 0, hi);
        else hi = std::clamp(hi + step, lo, 255);
        rangeSelected_ = true;
        inspect(lo, hi);
        return true;
    }
    case QEvent::MouseButtonDblClick:
        if (static_cast<QMouseEvent*>(event)->button() != Qt::LeftButton) return false;
        clearRange();
        uncachedRefresh();
        return true;
    case QEvent::Paint:
        paintBins(graph_, entries_[static_cast<size_t>(std::max(channel_->currentIndex(), 0))], view_ == View::Compact || inColor_);
        return true;
    case QEvent::MouseButtonPress: {
        auto* e = static_cast<QMouseEvent*>(event);
        if (e->button() != Qt::LeftButton) return false;
        rangeSelected_ = false;
        dragStart_ = levelAt(e->position().x());
        inspect(dragStart_, dragStart_);
        return true;
    }
    case QEvent::MouseMove: {
        auto* e = static_cast<QMouseEvent*>(event);
        const int level = levelAt(e->position().x());
        if ((e->buttons() & Qt::LeftButton) && dragStart_ >= 0) {
            rangeSelected_ = dragStart_ != level;
            inspect(dragStart_, level);
        } else if (!rangeSelected_) inspect(level, level);
        return true;
    }
    case QEvent::MouseButtonRelease: {
        const auto* e = static_cast<QMouseEvent*>(event);
        if (e->button() != Qt::LeftButton || dragStart_ < 0) return false;
        const int end = levelAt(e->position().x());
        rangeSelected_ = dragStart_ != end;
        inspect(dragStart_, end);
        dragStart_ = -1;
        return true;
    }
    case QEvent::Leave:
        if (dragStart_ < 0 && !rangeSelected_) clearRange();
        return false;
    default:
        return QWidget::eventFilter(watched, event);
    }
}

void HistogramPanel::applyView()
{
    const bool expanded = view_ != View::Compact;
    channelRow_->setVisible(expanded);
    statsBox_->setVisible(expanded && showStats_);
    allBox_->setVisible(view_ == View::AllChannels && !small_.empty());
    graph_->update();
    for (const auto& [w, c] : small_) w->update();
}

void HistogramPanel::setView(View v)
{
    const bool changeSource = (view_ == View::Compact) != (v == View::Compact);
    view_ = v;
    QSettings().setValue(QStringLiteral("histogram/view"), static_cast<int>(v));
    applyView();
    if (changeSource) syncSources();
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
    menu.addAction(tr("Actualisation sans cache"), this, &HistogramPanel::uncachedRefresh)->setEnabled(session_ != nullptr);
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
