#include "camerarawview.h"
#include "camerarawdialog.h"
#include "icons.h"
#include "core/geometry.h"

#include <QPromise>
#include <QThreadPool>
#include <QApplication>
#include <QButtonGroup>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDoubleSpinBox>
#include <QGestureEvent>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSettings>
#include <QShortcut>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>
#include <numbers>

namespace
{
constexpr int presets[] = {6, 12, 25, 33, 50, 66, 100, 200, 300, 400, 800, 1600};
constexpr double zones[] = {0, .1, .25, .75, .9, 1};
constexpr const char* keys[] = {"blacks", "shadows", "exposure", "highlights", "whites"};
QColor channels(int bits)
{
    return QColor(bits & 1 ? 255 : 0, bits & 2 ? 255 : 0, bits & 4 ? 255 : 0);
}
int code(float v)
{
    return std::isfinite(v) ? int(std::clamp(v, 0.f, 1.f) * 255 + .5f) : 0;
}
} // namespace

class CameraRawHistogram : public QWidget
{
    Q_OBJECT
  public:
    CameraRawHistogram(CameraRawPreview* view, QVBoxLayout* side) : view_(view), side_(side)
    {
        setObjectName("cameraRawHistogram");
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setMinimumHeight(116);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        side->addWidget(this);
        floating_ = new QDialog(view_->dialog_, Qt::Tool);
        floating_->setWindowTitle(tr("Histogramme"));
        floating_->setObjectName("crFloatingScope");
        floating_->setLayout(new QVBoxLayout);
        connect(floating_, &QDialog::finished, this, [this] {
            QSettings().setValue("cameraRaw/scopeGeometry", floating_->saveGeometry());
            side_->insertWidget(0, this);
            show();
        });
        skin_ = QSettings().value("cameraRaw/skin", true).toBool();
    }
    QSize sizeHint() const override { return {300, vectors_ ? 292 : 116}; }
    void detach()
    {
        if (floating_->isVisible()) {
            floating_->close();
            return;
        }
        floating_->layout()->addWidget(this);
        if (!floating_->restoreGeometry(QSettings().value("cameraRaw/scopeGeometry").toByteArray())) floating_->resize(480, 380);
        floating_->show();
        show();
    }
    void vectors(bool on)
    {
        vectors_ = on;
        if (auto* button = view_->dialog_->findChild<QToolButton*>("crScopes")) {
            QSignalBlocker guard(button);
            button->setChecked(on);
        }
        setMinimumHeight(on ? 245 : 116);
        updateGeometry();
        analyze();
    }
    void analyze()
    {
        hist_.count(view_->developed_);
        if (vectors_) {
            bins_.fill(0);
            const QSize size = view_->proxySize_;
            const int step = std::max(1, int(std::ceil(std::sqrt(size.width() * size.height() / 8192.))));
            for (int y = 0; y < size.height(); y += step)
                for (int x = 0; x < size.width(); x += step) {
                    const auto b = view_->bounds_;
                    if (region_ && !view_->selection_.at(b.x + int((x + .5) * b.w / size.width()), b.y + int((y + .5) * b.h / size.height())))
                        continue;
                    const float* p = &view_->developed_[(size_t(y) * size.width() + x) * 4];
                    if (p[3] > 0 && std::all_of(p, p + 4, [](float v) { return std::isfinite(v); })) ++bins_[bin(p)];
                }
        }
        update();
    }

  private:
    int bin(const float* p) const
    {
        float rgb[3] = {p[0], p[1], p[2]};
        if (view_->toScreen_) view_->toScreen_->fast(p, rgb);
        return img::crVectorBin(std::clamp(rgb[0], 0.f, 1.f), std::clamp(rgb[1], 0.f, 1.f), std::clamp(rgb[2], 0.f, 1.f));
    }
    int plotHeight() const { return vectors_ ? std::max(102, height() / 3) : height(); }
    int zone(double x) const
    {
        for (int i = 0; i < 4; ++i)
            if (x < zones[i + 1] * width()) return i;
        return 4;
    }
    QDoubleSpinBox* control(int i) const { return view_->dialog_->findChild<QDoubleSpinBox*>(QStringLiteral("cr_") + QLatin1String(keys[i])); }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor(29, 29, 29));
        const int h = plotHeight();
        const int active = drag_ >= 0 ? drag_ : hover_;
        if (active >= 0) p.fillRect(QRectF(zones[active] * width(), 0, (zones[active + 1] - zones[active]) * width(), h), QColor(54, 54, 54));
        p.setRenderHint(QPainter::Antialiasing);
        p.setCompositionMode(QPainter::CompositionMode_Plus);
        unsigned top = 1;
        for (const auto& ch : hist_.bins)
            for (int i = 1; i < 255; ++i)
                top = std::max(top, ch[i]);
        for (int c = 0; c < 3; ++c) {
            const auto& ch = hist_.bins[c];
            QPainterPath path;
            path.moveTo(0, h);
            for (int i = 0; i < 256; ++i) {
                double n = ch[i];
                if (i >= 3 && i <= 252) n = (ch[i - 2] + 4. * ch[i - 1] + 6. * ch[i] + 4. * ch[i + 1] + ch[i + 2]) / 16.;
                path.lineTo(.5 + i * (width() - 1.) / 255., h - std::min(n / top, 1.) * (h - 21));
            }
            path.lineTo(width(), h);
            p.fillPath(path, channels(1 << c).darker(120));
        }
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        for (int i = 0; i < 2; ++i) {
            int x = i ? width() - 19 : 3;
            p.setPen(QPen(i ? (view_->highlights_ ? Qt::white : Qt::gray) : (view_->shadows_ ? Qt::white : Qt::gray), 1.5));
            p.setBrush(channels(int(hist_.clipped >> (3 * i))));
            p.drawPolygon(QPolygon{{x, 16}, {x + 8, 3}, {x + 16, 16}});
        }
        p.setPen(Qt::white);
        QString label = view_->readout(view_->hover_);
        if (active >= 0) label = control(active)->accessibleName() + "  " + control(active)->text();
        p.drawText(QRect(23, 0, width() - 46, 20), Qt::AlignCenter, label);
        if (!vectors_) return;
        const double radius = std::min(width(), height() - h) * .5 - 9;
        p.translate(width() * .5, (height() + h) * .5);
        p.setPen(QColor(84, 84, 84));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(), radius, radius);
        p.drawEllipse(QPointF(), radius * .5, radius * .5);
        p.drawLine(QPointF(-radius, 0), QPointF(radius, 0));
        p.drawLine(QPointF(0, -radius), QPointF(0, radius));
        if (skin_) p.drawLine(QPointF(), QPointF(.866, -.5) * radius);
        const auto pos = [radius](int index) {
            double a = 2 * std::numbers::pi * (index / 64) / 128.;
            return QPointF(std::cos(a), -std::sin(a)) * (radius * (index % 64) / 63.);
        };
        for (int i = 0; i < 128 * 64; ++i)
            if (bins_[i]) {
                p.setPen(QPen(QColor::fromHsvF(float(i / 64) / 128, float(i % 64) / 63, 1), 1.5 + std::log1p(bins_[i]) * .6));
                p.drawPoint(pos(i));
            }
        if (!label.isEmpty() && active < 0) {
            auto pt = view_->hover_;
            const int x = int(pt.x() * view_->proxySize_.width() / view_->size_.width()),
                      y = int(pt.y() * view_->proxySize_.height() / view_->size_.height());
            if (QRect({}, view_->proxySize_).contains(x, y)) {
                p.setPen(Qt::white);
                p.drawEllipse(pos(bin(&view_->developed_[(size_t(y) * view_->proxySize_.width() + x) * 4])), 4, 4);
            }
        }
    }
    void contextMenuEvent(QContextMenuEvent* e) override
    {
        QMenu menu(this);
        auto toggle = [&menu](const QString& name, bool on) {
            auto* a = menu.addAction(name);
            a->setCheckable(true);
            a->setChecked(on);
            return a;
        };
        auto* vec = toggle(tr("Vectorscope"), vectors_);
        auto* reg = toggle(tr("Sélection seulement"), region_);
        reg->setEnabled(vectors_ && !view_->selection_.empty());
        auto* skin = toggle(tr("Axe des tons chair"), skin_);
        skin->setEnabled(vectors_);
        menu.addSeparator();
        auto* rgb = toggle(tr("RVB"), !view_->lab_);
        auto* lab = toggle(tr("Lab"), view_->lab_);
        auto* move = menu.addAction(floating_->isVisible() ? tr("Ancrer l’histogramme") : tr("Détacher l’histogramme"));
        auto* a = menu.exec(e->globalPos());
        if (a == vec) vectors(!vectors_);
        if (a == reg) {
            region_ = !region_;
            analyze();
        }
        if (a == skin) {
            skin_ = !skin_;
            QSettings().setValue("cameraRaw/skin", skin_);
            update();
        }
        if (a == lab || a == rgb) {
            view_->lab_ = a == lab;
            QSettings().setValue("cameraRaw/lab", view_->lab_);
            view_->readings();
        }
        if (a == move) detach();
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton || e->position().y() > plotHeight()) return;
        double x = e->position().x();
        if (e->position().y() < 21 && (x < 22 || x > width() - 22)) {
            view_->toggleClip(x < 22 ? -1 : 1);
            return;
        }
        drag_ = zone(x);
        start_ = x;
        value_ = control(drag_)->value();
        if (e->modifiers() & Qt::AltModifier) view_->diagnostic(drag_ < 2 ? -1 : 1);
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton && e->position().y() > 20 && e->position().y() < plotHeight())
            control(zone(e->position().x()))->setValue(0);
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        const auto x = e->position().x();
        hover_ = e->position().y() < plotHeight() ? zone(x) : -1;
        setCursor(hover_ < 0 ? Qt::ArrowCursor : Qt::SizeHorCursor);
        if (hover_ >= 0) setToolTip(control(hover_)->accessibleName());
        if (drag_ >= 0) {
            auto* box = control(drag_);
            box->setValue(value_ + (x - start_) / width() * (box->maximum() - box->minimum()) * (e->modifiers() & Qt::ShiftModifier ? .1 : 1.));
        }
        update();
    }
    void mouseReleaseEvent(QMouseEvent*) override
    {
        drag_ = -1;
        view_->diagnostic(0);
        update();
    }
    void leaveEvent(QEvent*) override
    {
        hover_ = -1;
        update();
    }
    CameraRawPreview* view_;
    QVBoxLayout* side_;
    QDialog* floating_;
    img::CrHistogram hist_;
    std::array<unsigned, 128 * 64> bins_{};
    bool vectors_ = false, region_ = false, skin_ = true;
    int hover_ = -1, drag_ = -1;
    double start_ = 0, value_ = 0;
};

// La zone b du calque, réduite à pw × ph points par la moyenne
static std::vector<float> reduced(const img::Plane& plane, const img::Rect& b, int pw, int ph)
{
    std::vector<float> out(size_t(pw) * ph * 4);
    if (int64_t(b.w) * b.h > 512LL * 1024 * 1024) {
        // Les calques très clairsemés peuvent dépasser de loin la taille du document.
        for (int y = 0; y < ph; ++y)
            for (int x = 0; x < pw; ++x)
                img::readRgba(plane.pixels, plane.pixels.color().get(), {b.x + int((x + .5) * b.w / pw), b.y + int((y + .5) * b.h / ph), 1, 1},
                              &out[(size_t(y) * pw + x) * 4]);
    } else {
        std::vector<float> line(size_t(b.w) * 4);
        std::vector<double> sum(size_t(pw) * 4);
        for (int y = 0; y < ph; ++y) {
            std::fill(sum.begin(), sum.end(), 0.);
            const int y0 = int(int64_t(y) * b.h / ph), y1 = int(int64_t(y + 1) * b.h / ph);
            for (int yy = y0; yy < y1; ++yy) {
                img::readRgba(plane.pixels, plane.pixels.color().get(), {b.x, b.y + yy, b.w, 1}, line.data());
                for (int x = 0; x < pw; ++x) {
                    const int end = int(int64_t(x + 1) * b.w / pw);
                    for (int xx = int(int64_t(x) * b.w / pw); xx < end; ++xx) {
                        auto* q = &line[size_t(xx) * 4];
                        for (int c = 0; c < 3; ++c)
                            sum[x * 4 + c] += double(q[c]) * q[3];
                        sum[x * 4 + 3] += q[3];
                    }
                }
            }
            for (int x = 0; x < pw; ++x) {
                auto* to = &out[(size_t(y) * pw + x) * 4];
                const double a = sum[x * 4 + 3];
                for (int c = 0; c < 3; ++c)
                    to[c] = a > 0 ? float(sum[x * 4 + c] / a) : 0.f;
                to[3] = float(a / ((int64_t(x + 1) * b.w / pw - int64_t(x) * b.w / pw) * (y1 - y0)));
            }
        }
    }
    return out;
}

CameraRawPreview::CameraRawPreview(CameraRawDialog* dialog, Session* session, QHBoxLayout* tools, QVBoxLayout* side)
    : QWidget(dialog), dialog_(dialog), plane_(*session->paintTarget()), selection_(session->doc().selection()),
      bounds_(session->doc().bounds().united(img::contentBounds(plane_))), size_(bounds_.w, bounds_.h)
{
    setObjectName("cameraRawView");
    setMinimumSize(480, 360);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    grabGesture(Qt::PinchGesture);
    lab_ = QSettings().value("cameraRaw/lab", false).toBool();
    const auto canvas = session->doc().bounds();
    if (plane_.pixels.fillValue().a || int64_t(bounds_.w) * bounds_.h > std::max<int64_t>(1LL << 26, int64_t(canvas.w) * canvas.h)) {
        bounds_ = canvas;
        size_ = QSize(bounds_.w, bounds_.h);
    }
    const auto& color = session->doc().color;
    floating_ = color.format.sample == img::SampleType::F32;
    auto srgb = img::IccProfile::builtin("srgb");
    auto profile = color.profile && color.profile->space() == img::IccSpace::Rgb ? color.profile
                   : img::linearLight(color.format)                              ? img::IccProfile::builtin("linear-srgb")
                                                                                 : srgb;
    if (profile != srgb) toScreen_ = img::ColorTransform::make(profile, srgb);
    toLab_ = img::ColorTransform::make(profile, img::IccProfile::builtin("lab-d50"));
    // La copie rapide se construit par lignes, même pour un calque qui déborde.
    auto b = bounds_.translated(-plane_.x, -plane_.y);
    const double ratio = std::min(1., 900. / std::max(b.w, b.h));
    proxySize_ = {std::max(1, qRound(b.w * ratio)), std::max(1, qRound(b.h * ratio))};
    const int pw = proxySize_.width(), ph = proxySize_.height();
    proxy_ = reduced(plane_, b, pw, ph);
    histogram_ = new CameraRawHistogram(this, side);
    values_ = new QLabel;
    values_->setObjectName("crReadouts");
    values_->setAlignment(Qt::AlignCenter);
    values_->setWordWrap(true);
    values_->setVisible(false);
    side->addWidget(values_);
    auto key = [this](QKeySequence seq, auto action) {
        auto* shortcut = new QShortcut(seq, dialog_);
        connect(shortcut, &QShortcut::activated, this, action);
    };
    auto button = [tools](const QString& name, const QString& icon, const QString& tip) {
        auto* btn = new QToolButton;
        btn->setObjectName(name);
        btn->setIcon(icons::get(icon));
        btn->setAutoRaise(true);
        btn->setToolTip(tip);
        btn->setAccessibleName(tip);
        tools->addWidget(btn);
        return btn;
    };
    auto* group = new QButtonGroup(this);
    auto tool = [&](Tool which, const QString& name, const QString& icon, const QString& label, int k) {
        auto* btn = button(name, icon, label);
        btn->setCheckable(true);
        group->addButton(btn);
        connect(btn, &QToolButton::clicked, this, [this, which] {
            tool_ = which;
            setCursor(tool_ == Main ? Qt::OpenHandCursor : Qt::CrossCursor);
        });
        key(QKeySequence(k), [btn] { btn->click(); });
        if (which == Loupe) btn->click();
    };
    tool(Loupe, "crZoom", "zoom-in", tr("Loupe (Z)"), Qt::Key_Z);
    tool(Main, "crHand", "hand", tr("Main (H)"), Qt::Key_H);
    tool(Pipette, "crSampler", "pipette", tr("Échantillonnage de couleur (S)"), Qt::Key_S);
    zooms_ = new QComboBox;
    zooms_->setObjectName("crZoomLevel");
    zooms_->setProperty("actionSkip", true); // le cadrage ne fait pas partie du développement enregistré
    zooms_->addItem(tr("Adapter à la vue"), 0);
    for (int v : presets)
        zooms_->addItem(QString::number(v) + " %", v);
    connect(zooms_, &QComboBox::activated, this, [this](int i) { setZoom(zooms_->itemData(i).toDouble() * .01, rect().center()); });
    tools->addWidget(zooms_);
    auto* actual = new QToolButton;
    actual->setObjectName("crActual");
    actual->setText("100 %");
    tools->addWidget(actual);
    connect(actual, &QToolButton::clicked, this, [this] { setZoom(1, rect().center()); });
    key(QKeySequence("Ctrl+0"), [this] { setZoom(0, rect().center()); });
    key(QKeySequence("Ctrl+Alt+0"), [actual] { actual->click(); });
    key(QKeySequence("Ctrl++"), [this] { setZoom(zoom() * 1.25, rect().center()); });
    key(QKeySequence("Ctrl+="), [this] { setZoom(zoom() * 1.25, rect().center()); });
    key(QKeySequence("Ctrl+-"), [this] { setZoom(zoom() * .8, rect().center()); });
    key(QKeySequence("U"), [this] { toggleClip(-1); });
    key(QKeySequence("O"), [this] { toggleClip(1); });
    auto* scope = button("crScopes", "crosshair", tr("Vectorscope"));
    scope->setCheckable(true);
    connect(scope, &QToolButton::toggled, histogram_, &CameraRawHistogram::vectors);
    auto* detach = button("crDetach", "app-window", tr("Détacher ou ancrer l’histogramme"));
    connect(detach, &QToolButton::clicked, histogram_, &CameraRawHistogram::detach);
    qApp->installEventFilter(this);
    delay_.setSingleShot(true);
    connect(&delay_, &QTimer::timeout, this, &CameraRawPreview::refine);
    connect(&watcher_, &QFutureWatcher<Frame>::finished, this, [this] {
        const auto id = running_;
        running_ = 0;
        if (id != generation_) {
            delay_.start(80);
            return;
        }
        if (const Frame done = watcher_.result(); done.rgb.isNull() || done.rgb.size() == size_) {
            detail_ = done;
            failed_ = done.rgb.isNull();
        } else {
            screen_ = done;
            ++screenRuns_;
        }
        refresh();
        refine(); // après la taille de l'écran, la taille réelle
    });
}

CameraRawPreview::Frame CameraRawPreview::frame(const std::vector<float>& px, QSize size, const std::shared_ptr<const img::ColorTransform>& toScreen)
{
    Frame out{QImage(size, QImage::Format_ARGB32_Premultiplied), QImage(size, QImage::Format_Grayscale8)};
    if (out.rgb.isNull() || out.clipping.isNull()) return {};
    for (int y = 0; y < size.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(out.rgb.scanLine(y));
        auto* mask = out.clipping.scanLine(y);
        for (int x = 0; x < size.width(); ++x) {
            const float* p = &px[(size_t(y) * size.width() + x) * 4];
            mask[x] = img::crClipping(p);
            float rgb[3] = {p[0], p[1], p[2]};
            if (toScreen) toScreen->fast(p, rgb);
            line[x] = qPremultiply(qRgba(code(rgb[0]), code(rgb[1]), code(rgb[2]), code(p[3])));
        }
    }
    return out;
}

void CameraRawPreview::develop(const img::CameraRaw& settings, bool before)
{
    settings_ = before ? img::CameraRaw{} : settings;
    ++generation_;
    detail_ = screen_ = {};
    failed_ = false;
    img::CrInputs in;
    in.encodingGamma = gamma_;
    in.pixelScale = float(proxySize_.width()) / float(size_.width());
    // Un curseur de couleur, de détail ou d'effet repart de l'image d'après les tons (PhotoCraft #32312)
    const auto [tone, rest] = img::cameraRawSplit(settings_);
    const bool split = !tone.isIdentity() && !rest.isIdentity();
    if (split && (toned_.empty() || tonedFor_ != tone)) {
        toned_ = proxy_;
        img::cameraRawDevelop(toned_, proxySize_.width(), proxySize_.height(), tone, in, true); // seule la dernière étape borne à 0 … 1
        tonedFor_ = tone;
        ++toneRuns_;
    }
    developed_ = split ? toned_ : proxy_;
    img::cameraRawDevelop(developed_, proxySize_.width(), proxySize_.height(), split ? rest : settings_, in, floating_);
    proxyImage_ = frame(developed_, proxySize_, toScreen_);
    histogram_->analyze();
    delay_.start(120);
    refresh();
}

// Un seul développement de détail à la fois. Une réponse périmée ne remplace jamais l’aperçu courant.
void CameraRawPreview::refine()
{
    if (running_ || refined() || failed_ || size_ == proxySize_ || zoom() <= double(proxySize_.width()) / size_.width()) return;
    // Vue de loin, l'image est d'abord développée à une taille que l'écran montre toute (PhotoCraft #33211)
    int block = 1;
    while (block * 2 * zoom() <= 1) block *= 2;
    QSize size((size_.width() + block - 1) / block, (size_.height() + block - 1) / block);
    if (!screen_.rgb.isNull() || size.width() <= proxySize_.width() || settings_.isIdentity()) size = size_;
    if (size == size_ && int64_t(size_.width()) * size_.height() > 64LL * 1024 * 1024) {
        failed_ = true;
        update();
        return;
    }
    running_ = generation_;
    auto job = std::make_shared<QPromise<Frame>>();
    watcher_.setFuture(job->future());
    QThreadPool::globalInstance()->start([job, size, plane = plane_, b = bounds_, settings = settings_, floating = floating_, gamma = gamma_, transform = toScreen_] {
        job->start();
        try {
            const auto from = b.translated(-plane.x, -plane.y);
            std::vector<float> pixels;
            if (size.width() < b.w) pixels = reduced(plane, from, size.width(), size.height());
            else {
                pixels.resize(size_t(b.w) * b.h * 4);
                img::readRgba(plane.pixels, plane.pixels.color().get(), from, pixels.data());
            }
            img::cameraRawDevelop(pixels, size.width(), size.height(), settings, {0, float(size.width()) / float(b.w), gamma}, floating);
            job->addResult(frame(pixels, size, transform));
        } catch (const std::bad_alloc&) {
            job->addResult(Frame{});
        }
        job->finish();
    });
    update();
}

void CameraRawPreview::toggleClip(int side)
{
    bool& on = side < 0 ? shadows_ : highlights_;
    on = !on;
    histogram_->update();
    refresh();
}
void CameraRawPreview::diagnostic(int side)
{
    if (diagnostic_ != side) {
        diagnostic_ = side;
        refresh();
    }
}
void CameraRawPreview::refresh()
{
    overlay_ = {};
    const auto& mask = shown().clipping;
    if (shadows_ || highlights_ || diagnostic_) {
        overlay_ = QImage(mask.size(), QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < overlay_.height(); ++y) {
            const auto* flags = mask.constScanLine(y);
            auto* row = reinterpret_cast<QRgb*>(overlay_.scanLine(y));
            for (int x = 0; x < overlay_.width(); ++x) {
                int lo = flags[x] & 7, hi = flags[x] >> 3;
                if (diagnostic_)
                    row[x] = channels(diagnostic_ > 0 ? hi : 7 ^ lo).rgb();
                else
                    row[x] = highlights_ && hi ? qRgb(255, 0, 0) : shadows_ && lo ? qRgb(0, 0, 255) : 0;
            }
        }
    }
    readings();
    update();
}

QString CameraRawPreview::readout(QPointF pos) const
{
    if (!QRectF({}, size_).contains(pos) || developed_.empty()) return {};
    const int x = std::min(proxySize_.width() - 1, int(pos.x() * proxySize_.width() / size_.width()));
    const int y = std::min(proxySize_.height() - 1, int(pos.y() * proxySize_.height() / size_.height()));
    const auto* p = &developed_[(size_t(y) * proxySize_.width() + x) * 4];
    if (p[3] <= 0) return QStringLiteral("—");
    if (lab_ && toLab_) {
        float l[3];
        toLab_->exact(p, l);
        return QStringLiteral("L %1  a %2  b %3").arg(qRound(l[0] * 100)).arg(qRound(l[1] * 255 - 128)).arg(qRound(l[2] * 255 - 128));
    }
    return tr("R %1  V %2  B %3").arg(code(p[0])).arg(code(p[1])).arg(code(p[2]));
}
void CameraRawPreview::readings()
{
    QStringList list;
    for (size_t i = 0; i < points_.size(); ++i)
        list << QStringLiteral("%1 · %2").arg(i + 1).arg(readout(points_[i]));
    values_->setText(list.join("    "));
    values_->setVisible(!list.isEmpty());
    histogram_->update();
}

double CameraRawPreview::zoom() const
{
    if (scale_) return scale_;
    return std::min((width() - 20.) / size_.width(), (height() - 20.) / size_.height()) * devicePixelRatioF();
}
QRectF CameraRawPreview::target() const
{
    const auto s = zoom() / devicePixelRatioF();
    const QPointF mid(width() * .5, height() * .5);
    QSizeF size = QSizeF(size_) * s;
    return {mid - (scale_ ? center_ * s : QPointF(size.width() / 2, size.height() / 2)), size};
}
QPointF CameraRawPreview::source(QPointF pos) const
{
    return (pos - target().topLeft()) * (devicePixelRatioF() / zoom());
}
QPointF CameraRawPreview::screen(QPointF pos) const
{
    return target().topLeft() + pos * (zoom() / devicePixelRatioF());
}
void CameraRawPreview::setCenter(QPointF center)
{
    auto clamp = [](double x, double span, double half) { return span <= half * 2 ? span * .5 : std::clamp(x, half, span - half); };
    const double h = devicePixelRatioF() * .5 / zoom();
    center_ = {clamp(center.x(), size_.width(), width() * h), clamp(center.y(), size_.height(), height() * h)};
    update();
}
void CameraRawPreview::setZoom(double value, QPointF anchor)
{
    const auto pt = source(anchor);
    scale_ = value > 0 ? std::clamp(value, .001, 16.) : 0;
    setCenter(pt - (anchor - QPointF(width() * .5, height() * .5)) * (devicePixelRatioF() / zoom()));
    int idx = zooms_->findData(qRound(scale_ * 100));
    if (zooms_->count() > int(std::size(presets)) + 1) zooms_->removeItem(zooms_->count() - 1);
    if (scale_ && (idx <= 0 || idx >= zooms_->count())) {
        idx = zooms_->count();
        zooms_->addItem(QString::number(scale_ * 100, 'f', 1) + " %", scale_ * 100);
    }
    zooms_->setCurrentIndex(idx);
    delay_.start(80);
}
void CameraRawPreview::resizeEvent(QResizeEvent*)
{
    setCenter(center_);
    delay_.start(80);
}

void CameraRawPreview::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.fillRect(rect(), palette().color(QPalette::Window).darker(115));
    const auto dest = target();
    const auto visible = dest.intersected(rect());
    p.save();
    p.setClipRect(visible);
    for (int y = int(visible.top()); y < visible.bottom(); y += 8)
        for (int x = int(visible.left()); x < visible.right(); x += 8)
            p.fillRect(x, y, 8, 8, ((x / 8 + y / 8) & 1) ? QColor(204, 204, 204) : Qt::white);
    p.setRenderHint(QPainter::SmoothPixmapTransform, zoom() < 1 || (!refined() && size_ != proxySize_));
    p.drawImage(dest, shown().rgb);
    if (!overlay_.isNull()) p.drawImage(dest, overlay_);
    const auto& crop = dialog_->crop();
    if (crop != img::RawCrop{}) {
        const QRectF box(dest.x() + dest.width() * crop.left, dest.y() + dest.height() * crop.top,
                         dest.width() * (crop.right - crop.left), dest.height() * (crop.bottom - crop.top));
        QTransform rotation;
        rotation.translate(box.center().x(), box.center().y()).rotate(crop.angle).translate(-box.center().x(), -box.center().y());
        auto corners = rotation.map(QPolygonF(box));
        QPainterPath veil;
        veil.addRect(dest);
        veil.addPolygon(corners);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillPath(veil, QColor(0, 0, 0, 145));
        p.setPen(QPen(Qt::white, 1));
        p.drawPolygon(corners);
    }
    p.restore();
    for (size_t i = 0; i < points_.size(); ++i) {
        auto pos = screen(points_[i]);
        p.setBrush(QColor(0, 0, 0, 190));
        p.setPen(Qt::white);
        p.drawEllipse(pos, 9, 9);
        p.drawText(QRectF(pos - QPointF(9, 9), QSizeF(18, 18)), Qt::AlignCenter, QString::number(i + 1));
    }
    if (drag_ == Zone) {
        p.setPen(QPen(Qt::white, 1, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(start_, last_).normalized());
    }
    if (failed_ || running_) {
        p.setPen(Qt::white);
        p.setBackgroundMode(Qt::OpaqueMode);
        p.setBackground(QColor(0, 0, 0, 180));
        p.drawText(rect().adjusted(10, 10, -10, -10), Qt::AlignBottom | Qt::AlignLeft,
                   failed_ ? tr("Aperçu réduit uniquement") : tr("Calcul du détail…"));
    }
}
bool CameraRawPreview::eventFilter(QObject* obj, QEvent* event)
{
    if (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease) {
        auto* k = static_cast<QKeyEvent*>(event);
        auto* w = qobject_cast<QWidget*>(obj);
        if (k->key() == Qt::Key_Space && !k->isAutoRepeat() && w && (w == dialog_ || dialog_->isAncestorOf(w))) {
            space_ = event->type() == QEvent::KeyPress;
            setCursor(space_ || tool_ == Main ? Qt::OpenHandCursor : Qt::CrossCursor);
            return true;
        }
    }
    if (obj == dialog_ && event->type() == QEvent::WindowDeactivate) space_ = false;
    return QWidget::eventFilter(obj, event);
}
bool CameraRawPreview::event(QEvent* e)
{
    if (e->type() == QEvent::Gesture) {
        auto* ge = static_cast<QGestureEvent*>(e);
        if (auto* pinch = static_cast<QPinchGesture*>(ge->gesture(Qt::PinchGesture))) {
            setZoom(zoom() * pinch->scaleFactor(), pinch->centerPoint());
            ge->accept(pinch);
            return true;
        }
    }
    return QWidget::event(e);
}
void CameraRawPreview::wheelEvent(QWheelEvent* e)
{
    if (e->modifiers() & Qt::AltModifier)
        setZoom(zoom() * std::pow(1.25, e->angleDelta().y() / 120.), e->position());
    else if (scale_)
        setCenter(center_ - QPointF(e->angleDelta()) * (devicePixelRatioF() * .5 / zoom()));
    e->accept();
}
void CameraRawPreview::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton && e->button() != Qt::MiddleButton) return;
    start_ = last_ = e->position();
    startScale_ = zoom();
    if (e->button() == Qt::MiddleButton || space_ || tool_ == Main) {
        drag_ = Pan;
        setCursor(Qt::ClosedHandCursor);
    } else if (e->modifiers() & Qt::ControlModifier)
        drag_ = Zone;
    else if (tool_ == Pipette) {
        moving_ = -1;
        for (int i = 0; i < int(points_.size()); ++i)
            if (QLineF(screen(points_[i]), start_).length() <= 10) {
                moving_ = i;
                break;
            }
        if (e->modifiers() & Qt::AltModifier) {
            if (moving_ >= 0) points_.erase(points_.begin() + moving_);
        } else {
            if (moving_ < 0 && points_.size() < 9 && target().contains(start_)) {
                moving_ = int(points_.size());
                points_.push_back(source(start_));
            }
            if (moving_ >= 0) drag_ = Sonde;
        }
        readings();
        update();
    } else
        drag_ = Zoom;
}
void CameraRawPreview::mouseMoveEvent(QMouseEvent* e)
{
    const auto pt = e->position();
    if (drag_ == Pan && scale_) setCenter(center_ - (pt - last_) * (devicePixelRatioF() / zoom()));
    if (drag_ == Zoom) setZoom(startScale_ * std::exp2((pt.x() - start_.x()) / 150.), start_);
    if (drag_ == Sonde && target().contains(pt)) {
        points_[moving_] = source(pt);
        readings();
    }
    last_ = pt;
    hover_ = source(pt);
    histogram_->update();
    update();
}
void CameraRawPreview::leaveEvent(QEvent*)
{
    hover_ = {-1, -1};
    histogram_->update();
}
void CameraRawPreview::mouseReleaseEvent(QMouseEvent* e)
{
    if (drag_ == Zoom && (e->position() - start_).manhattanLength() < 3) setZoom(qFuzzyCompare(startScale_, 1.) ? 0 : 1, start_);
    if (drag_ == Zone) {
        auto r = QRectF(start_, e->position()).normalized().intersected(target());
        if (r.width() > 3 && r.height() > 3) {
            auto mid = source(r.center());
            setZoom(zoom() * std::min(width() / r.width(), height() / r.height()), r.center());
            setCenter(mid);
        }
    }
    drag_ = Aucun;
    setCursor(space_ || tool_ == Main ? Qt::OpenHandCursor : Qt::CrossCursor);
    update();
}
void CameraRawPreview::contextMenuEvent(QContextMenuEvent* e)
{
    QMenu menu(this);
    auto* fit = menu.addAction(zooms_->itemText(0));
    fit->setData(0);
    for (int v : presets)
        menu.addAction(QString::number(v) + " %")->setData(v);
    if (auto* a = menu.exec(e->globalPos())) setZoom(a->data().toInt() * .01, e->pos());
}

#include "camerarawview.moc"
