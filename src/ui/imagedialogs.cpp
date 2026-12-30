#include "imagedialogs.h"
#include "actionspanel.h"
#include "filterdialogs.h"
#include "scaledslider.h"
#include "screenzoom.h"
#include "newdocdialog.h"
#include "preferences.h"
#include "imageio.h"
#include "layercolors.h"

#include "core/colormanage.h"
#include "core/artboard.h"
#include "core/blendnative.h"
#include "core/fileformat.h"
#include "core/selectmodify.h"
#include "colorpicker.h"
#include "blendcombo.h"
#include "icons.h"
#include "toolcolor.h"
#include "toolstate.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QMessageBox>
#include <QLineEdit>
#include <QFormLayout>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLocale>
#include <QRadioButton>
#include <QSettings>
#include <QShortcut>
#include <QSpinBox>
#include <QToolButton>

#include <QFutureWatcher>
#include <QPromise>
#include <QThreadPool>
#include <QPainter>
#include <QMenu>
#include <QPointer>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QTimer>
#include <QtMath>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace {


QDialogButtonBox* okCancel(QDialog* dlg)
{
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dlg);
    QObject::connect(buttons, &QDialogButtonBox::accepted, dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dlg, &QDialog::reject);
    return buttons;
}

// Poids de l’image aplatie, sans les couches alpha ni les calques (PhotoCraft, sizing.rs).
double flatBytesPerPixel(const img::Document& doc)
{
    const auto format = doc.color.format;
    if (format.mode == img::ColorMode::Bitmap) return 1.0 / 8;
    if (format.mode == img::ColorMode::Indexed) return 1;
    int count = format.colors();
    if (format.mode == img::ColorMode::Multichannel) {
        const auto inks = std::count_if(doc.channels.begin(), doc.channels.end(), [](const auto& channel) { return channel.spot; });
        if (inks) count = static_cast<int>(inks);
    }
    return count * img::sampleBytes(format.sample);
}

constexpr int columnUnit = 7;

struct SizeUnits {
    const Preferences& prefs;
    double bytes;

    QString memorySize(double w, double h) const
    {
        const double total = std::ceil(std::round(w) * std::round(h) * bytes);
        const QLocale locale;
        if (total < 1024) return QCoreApplication::translate("ImageDialogs", "%1 o").arg(locale.toString(qint64(total)));
        if (total < 1024 * 1024) return QCoreApplication::translate("ImageDialogs", "%1 Ko").arg(locale.toString(total / 1024, 'f', 1));
        if (total < 1024 * 1024 * 1024) return QCoreApplication::translate("ImageDialogs", "%1 Mo").arg(locale.toString(total / 1048576, 'f', 1));
        return QCoreApplication::translate("ImageDialogs", "%1 Go").arg(locale.toString(total / 1073741824, 'f', 1));
    }

    // Une gouttière entre deux colonnes. Une fraction de la première colonne n'en a pas.
    // Les écarts négatifs de « Relative » se calculent dans le même sens que les positifs.
    double show(double px, int unit, double original, double ppi) const
    {
        if (unit == 0) return px * 100 / original;
        if (unit != columnUnit) return pixelsToUnit(px, unit - 1, ppi);
        const double pt = std::abs(px) * Preferences::pointsPerInch() / ppi;
        const double gap = pt > prefs.columnWidth ? prefs.columnGutter : 0;
        return std::copysign((pt + gap) / (prefs.columnWidth + gap), px);
    }

    double pixels(double value, int unit, double original, double ppi) const
    {
        if (unit == 0) return value * original / 100;
        if (unit == 1) return value;
        if (unit != columnUnit) return value * ppi / pixelsToUnit(1, unit - 1, 1);
        const double n = std::abs(value);
        return std::copysign((n * prefs.columnWidth + std::max(0., n - 1) * prefs.columnGutter) * ppi / Preferences::pointsPerInch(), value);
    }
};

// Un seul calcul à la fois sur un instantané. Le zoom agrandit les pixels d’arrivée,
// sans changer ni leur position dans le document ni le filtre de rééchantillonnage. Tout se compte en pixels de l'écran.
class SizePreview final : public QWidget {
public:
    explicit SizePreview(const img::Document& doc) : doc_(doc)
    {
        setObjectName(QStringLiteral("imageSizePreview"));
        setFixedSize(300, 300);
        setCursor(Qt::OpenHandCursor);
        setToolTip(QCoreApplication::translate("ImageDialogs", "Faites glisser pour vous déplacer et tournez la molette pour zoomer."));
        refresh_.setSingleShot(true);
        connect(&refresh_, &QTimer::timeout, this, [this] { renderArea(); });
        connect(&watcher_, &QFutureWatcher<QImage>::finished, this, [this] {
            const bool obsolete = cancel_->load();
            cancel_.reset();
            if (obsolete) {
                if (!refresh_.isActive()) renderArea();
                return;
            }
            result_ = watcher_.result();
            destination_ = pending_;
            shownZoom_ = zoom_;
            update();
        });
    }

    ~SizePreview() override
    {
        if (cancel_) *cancel_ = true;
    }

    void request(QSize size, img::Resample method, bool scaleStyles, int noise)
    {
        if (size == size_ && method == method_ && scaleStyles == scaleStyles_ && noise == noise_) return;
        noise_ = noise;
        size_ = size;
        method_ = method;
        scaleStyles_ = scaleStyles;
        schedule(75);
    }

    void zoomBy(int steps)
    {
        zoom_ = std::clamp(zoom_ + steps, 0, 3);
        schedule(0);
    }

protected:
    bool event(QEvent* e) override
    {
        if (e->type() == QEvent::DevicePixelRatioChange) schedule(0);
        return QWidget::event(e);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton) return;
        setCursor(Qt::ClosedHandCursor);
        last_ = e->position();
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (!(e->buttons() & Qt::LeftButton)) return;
        const auto delta = (last_ - e->position()) / screenzoom::scale(1 << zoom_, *this);
        last_ = e->position();
        center_ += QPointF(delta.x() / size_.width(), delta.y() / size_.height());
        schedule(16);
    }
    void mouseReleaseEvent(QMouseEvent*) override { setCursor(Qt::OpenHandCursor); }
    void wheelEvent(QWheelEvent* e) override
    {
        if (e->angleDelta().y()) zoomBy(e->angleDelta().y() > 0 ? 1 : -1);
        e->accept();
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), palette().dark());
        if (result_.isNull()) return;
        const double point = screenzoom::scale(1, *this);
        const QRectF at(QPointF(destination_.topLeft()) * point, QSizeF(destination_.size()) * point);
        Checkerboard::current.paint(p, at.toAlignedRect().intersected(rect()));
        p.drawImage(at, result_);
        const QRect badge(6, height() - 28, 58, 22);
        p.fillRect(badge, QColor(0, 0, 0, 180));
        p.setPen(Qt::white);
        p.drawText(badge, Qt::AlignCenter, QStringLiteral("%1 %").arg(100 << shownZoom_));
    }

private:
    void schedule(int delay)
    {
        if (cancel_) *cancel_ = true;
        refresh_.start(delay);
    }

    void renderArea()
    {
        if (cancel_ || size_.isEmpty()) return;
        const int zoom = 1 << zoom_, wide = qRound(screenzoom::shown(width(), *this)), high = qRound(screenzoom::shown(height(), *this));
        const auto clampCenter = [](double fraction, int extent, int visible) {
            const double half = std::min(.5, double(visible) / (2 * extent));
            return std::clamp(fraction, half, 1 - half);
        };
        center_ = {clampCenter(center_.x(), size_.width(), wide / zoom), clampCenter(center_.y(), size_.height(), high / zoom)};
        const QPoint origin(qRound(wide * .5 - center_.x() * size_.width() * zoom),
                            qRound(high * .5 - center_.y() * size_.height() * zoom));
        const QPoint first(img::floorDiv(-origin.x(), zoom), img::floorDiv(-origin.y(), zoom));
        const QPoint last(img::floorDiv(wide - 1 - origin.x(), zoom), img::floorDiv(high - 1 - origin.y(), zoom));
        const QRect view = QRect(first, last).intersected(QRect(QPoint(), size_));
        if (view.isEmpty()) return;
        pending_ = QRect(origin + view.topLeft() * zoom, view.size() * zoom);
        cancel_ = std::make_shared<std::atomic_bool>(false);
        auto job = std::make_shared<QPromise<QImage>>();
        job->start();
        watcher_.setFuture(job->future());
        QThreadPool::globalInstance()->start(img::withColorSettings([job, cancel = cancel_, doc = img::Document(doc_), view, size = size_, method = method_, scaleStyles = scaleStyles_, noise = noise_]() mutable {
            QImage image(view.size(), QImage::Format_RGBA8888_Premultiplied);
            const img::Rect area{view.x(), view.y(), view.width(), view.height()};
            try {
                const auto profile = imageio::shownProfile(doc);
                if (!image.isNull() && img::previewImageSize(std::move(doc), size.width(), size.height(), method, area,
                                                            image.bits(), image.bytesPerLine(), cancel.get(), scaleStyles, noise))
                    imageio::convertToSrgb(image, profile);
                else image = {};
            } catch (const std::bad_alloc&) {
                image = {};
            }
            job->addResult(std::move(image));
            job->finish();
        }));
    }

    const img::Document& doc_;
    QTimer refresh_;
    QFutureWatcher<QImage> watcher_;
    std::shared_ptr<std::atomic_bool> cancel_;
    QImage result_;
    QSize size_;
    QRect destination_, pending_;
    QPointF last_, center_{.5, .5};
    int zoom_ = 0, shownZoom_ = 0;
    img::Resample method_ = img::Resample::Automatic;
    bool scaleStyles_ = true;
    int noise_ = 0;
};

} // namespace

std::optional<ImageSizeChoice> askImageSize(QWidget* parent, const img::Document& doc, const Preferences& prefs, const std::optional<img::atn::ImageSize>& given)
{
    const int width = doc.width(), height = doc.height(), maxSide = img::kMaxDocumentSide;
    const bool nearestOnly = doc.color.format.mode == img::ColorMode::Indexed || doc.color.format.mode == img::ColorMode::Bitmap;
    const SizeUnits units{prefs, flatBytesPerPixel(doc)};
    const double ppi = doc.resolution;
    QDialog dlg(parent);
    dlg.setWindowTitle(QCoreApplication::translate("ImageDialogs", "Taille de l'image"));
    auto* layout = new QHBoxLayout(&dlg);
    layout->setSpacing(16);
    auto* preview = new SizePreview(doc);
    layout->addWidget(preview);
    auto* grid = new QGridLayout;
    layout->addLayout(grid);
    auto* size = new QLabel;
    size->setObjectName(QStringLiteral("imageMemorySize"));
    auto* dims = new QLabel;
    auto* w = new QDoubleSpinBox;
    auto* h = new QDoubleSpinBox;
    w->setObjectName(QStringLiteral("imageWidth"));
    h->setObjectName(QStringLiteral("imageHeight"));
    auto* wUnit = new QComboBox;
    auto* hUnit = new QComboBox;
    wUnit->setObjectName(QStringLiteral("imageUnit"));
    // Unités de Photoshop ; les unités physiques passent par la résolution
    for (QComboBox* u : {wUnit, hUnit})
        u->addItems({QCoreApplication::translate("ImageDialogs", "Pourcentage"), QCoreApplication::translate("ImageDialogs", "Pixels"), QCoreApplication::translate("ImageDialogs", "Pouces"), QCoreApplication::translate("ImageDialogs", "Centimètres"), QCoreApplication::translate("ImageDialogs", "Millimètres"), QCoreApplication::translate("ImageDialogs", "Points"), QCoreApplication::translate("ImageDialogs", "Picas"), QCoreApplication::translate("ImageDialogs", "Colonnes")});
    auto* link = new QToolButton;
    link->setIcon(icons::get(QStringLiteral("link")));
    link->setToolTip(QCoreApplication::translate("ImageDialogs", "Conserver les proportions"));
    link->setCheckable(true);
    link->setChecked(true);
    auto* resolution = new QDoubleSpinBox;
    resolution->setObjectName(QStringLiteral("imageResolution"));
    resolution->setDecimals(2);
    auto* resolutionUnit = new QComboBox;
    resolutionUnit->addItems({QCoreApplication::translate("ImageDialogs", "Pixels/pouce"), QCoreApplication::translate("ImageDialogs", "Pixels/centimètre")});
    auto* resample = new QCheckBox(QCoreApplication::translate("ImageDialogs", "Rééchantillonnage :"));
    resample->setObjectName(QStringLiteral("imageResample"));
    resample->setChecked(true);
    auto* method = new QComboBox;
    method->addItem(QCoreApplication::translate("ImageDialogs", "Automatique"), static_cast<int>(img::Resample::Automatic));
    method->setObjectName(QStringLiteral("imageMethod"));
    method->insertSeparator(1);
    method->addItem(QCoreApplication::translate("ImageDialogs", "Conserver les détails (agrandissement)"), static_cast<int>(img::Resample::PreserveDetails));
    method->addItem(QCoreApplication::translate("ImageDialogs", "Bicubique plus lisse (agrandissement)"), static_cast<int>(img::Resample::BicubicSmoother));
    method->addItem(QCoreApplication::translate("ImageDialogs", "Bicubique plus net (réduction)"), static_cast<int>(img::Resample::BicubicSharper));
    method->addItem(QCoreApplication::translate("ImageDialogs", "Bicubique (dégradés lisses)"), static_cast<int>(img::Resample::Bicubic));
    method->addItem(QCoreApplication::translate("ImageDialogs", "Au plus proche (contours nets)"), static_cast<int>(img::Resample::Nearest));
    method->addItem(QCoreApplication::translate("ImageDialogs", "Bilinéaire"), static_cast<int>(img::Resample::Bilinear));
    // Couleurs indexées et Bitmap : Automatique et Au plus proche seulement (PhotoCraft #14791)
    if (nearestOnly)
        for (int k = method->count() - 1; k >= 0; --k)
            if (const int m = method->itemData(k).toInt(); k > 1 && m != static_cast<int>(img::Resample::Nearest)) method->removeItem(k);
    // Toujours Automatique au départ, quelle que soit la préférence d'interpolation (PhotoCraft #31667)
    method->setCurrentIndex(0);

    grid->addWidget(new QLabel(QCoreApplication::translate("ImageDialogs", "Taille de l'image :")), 0, 0);
    grid->addWidget(size, 0, 1);
    // Options de la boîte. La case cachée porte l'état : les actions la relèvent avec les autres champs.
    auto* scaleStyles = new QCheckBox;
    scaleStyles->setObjectName(QStringLiteral("imageScaleStyles"));
    scaleStyles->setChecked(true);
    auto* options = new QToolButton;
    options->setIcon(icons::get(QStringLiteral("settings")));
    options->setToolTip(QCoreApplication::translate("ImageDialogs", "Options de taille de l'image"));
    options->setAccessibleName(options->toolTip());
    options->setAutoRaise(true);
    options->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(options);
    options->setMenu(menu);
    auto* scaleAction = menu->addAction(QCoreApplication::translate("ImageDialogs", "Mettre à l'échelle les styles"));
    scaleAction->setObjectName(QStringLiteral("imageScaleStylesAction"));
    scaleAction->setCheckable(true);
    scaleAction->setChecked(true);
    QObject::connect(scaleAction, &QAction::toggled, scaleStyles, &QCheckBox::setChecked);
    QObject::connect(scaleStyles, &QCheckBox::toggled, scaleAction, &QAction::setChecked);
    grid->addWidget(options, 0, 2, Qt::AlignRight);
    grid->addWidget(new QLabel(QCoreApplication::translate("ImageDialogs", "Dimensions :")), 1, 0);
    grid->addWidget(dims, 1, 1, 1, 2);
    grid->addWidget(new QLabel(QCoreApplication::translate("ImageDialogs", "Largeur :")), 2, 0);
    grid->addWidget(w, 2, 1);
    grid->addWidget(wUnit, 2, 2);
    grid->addWidget(link, 2, 3, 2, 1);
    grid->addWidget(new QLabel(QCoreApplication::translate("ImageDialogs", "Hauteur :")), 3, 0);
    grid->addWidget(h, 3, 1);
    grid->addWidget(hUnit, 3, 2);
    grid->addWidget(new QLabel(QCoreApplication::translate("ImageDialogs", "Résolution :")), 4, 0);
    grid->addWidget(resolution, 4, 1);
    grid->addWidget(resolutionUnit, 4, 2);
    grid->addWidget(resample, 5, 0);
    grid->addWidget(method, 5, 1, 1, 2);
    grid->setVerticalSpacing(9);
    grid->setRowStretch(7, 1);
    grid->addWidget(okCancel(&dlg), 8, 0, 1, 4);
    scaleStyles->setParent(&dlg); // en dernier : les champs des actions déjà enregistrées gardent leur rang
    scaleStyles->hide();
    // Pour Conserver les détails seulement ; après les autres champs, pour la même raison (PhotoCraft #14792)
    auto* noiseLabel = new QLabel(QCoreApplication::translate("ImageDialogs", "Réduire le bruit :"));
    auto* noise = new QSpinBox;
    noise->setObjectName(QStringLiteral("imageNoise"));
    noise->setRange(0, 100);
    noise->setSuffix(QStringLiteral(" %"));
    noise->setValue(given ? given->noise : QSettings().value(QStringLiteral("imageSize/noise"), 0).toInt());
    grid->addWidget(noiseLabel, 6, 0);
    grid->addWidget(noise, 6, 1);
    const auto details = [=] { return resample->isChecked() && method->currentData().toInt() == static_cast<int>(img::Resample::PreserveDetails); };
    const auto showNoise = [=] {
        noiseLabel->setVisible(details());
        noise->setVisible(details());
    };
    showNoise();
    QObject::connect(method, &QComboBox::currentIndexChanged, &dlg, showNoise);
    QObject::connect(resample, &QCheckBox::toggled, &dlg, showNoise);
    // Alt+1 à Alt+8 : la méthode, dans l'ordre de Photoshop ; Alt+3, Conserver les détails 2.0, n'existe pas (PhotoCraft #14789)
    constexpr std::pair<int, img::Resample> kKeys[] = {{1, img::Resample::Automatic}, {2, img::Resample::PreserveDetails}, {4, img::Resample::BicubicSmoother},
                                                       {5, img::Resample::BicubicSharper}, {6, img::Resample::Bicubic}, {7, img::Resample::Nearest}, {8, img::Resample::Bilinear}};
    for (const auto& [digit, kind] : kKeys)
        QObject::connect(new QShortcut(QKeySequence(Qt::ALT | static_cast<Qt::Key>(Qt::Key_0 + digit)), &dlg), &QShortcut::activated, &dlg, [=, kind = kind] {
            if (const int k = method->findData(static_cast<int>(kind)); k >= 0 && resample->isChecked()) method->setCurrentIndex(k);
        });

    // État : la taille en pixels et la résolution en pixels par pouce ; les champs les montrent dans leur unité
    double pw = width, ph = height, res = ppi;
    wUnit->setCurrentIndex(1);
    hUnit->setCurrentIndex(1);
    bool syncing = false;
    int sized = 0; // dernier côté tapé : 1 la largeur, 2 la hauteur
    const auto updatePreview = [&] {
        preview->request({qRound(pw), qRound(ph)}, nearestOnly ? img::Resample::Nearest : static_cast<img::Resample>(method->currentData().toInt()),
                         scaleStyles->isChecked(), details() ? noise->value() : 0);
    };
    QObject::connect(noise, &QSpinBox::valueChanged, &dlg, updatePreview);
    QObject::connect(scaleStyles, &QCheckBox::toggled, &dlg, updatePreview);
    QObject::connect(method, &QComboBox::currentIndexChanged, &dlg, updatePreview);
    const auto show = [&] {
        updatePreview();
        syncing = true;
        const int u = wUnit->currentIndex();
        for (QDoubleSpinBox* f : {w, h}) {
            f->setDecimals(u == 1 ? 0 : 2);
            f->setRange(u == 1 ? 1 : 0.01, 1e7);
        }
        w->setValue(units.show(pw, u, width, res));
        h->setValue(units.show(ph, u, height, res));
        const bool perCm = resolutionUnit->currentIndex() == 1;
        resolution->setRange(perCm ? 0.4 : 1, perCm ? 11811 : 30000);
        resolution->setValue(perCm ? res / 2.54 : res);
        size->setText(std::lround(pw) == width && std::lround(ph) == height ? units.memorySize(pw, ph)
                                                                            : QCoreApplication::translate("ImageDialogs", "%1 (était %2)").arg(units.memorySize(pw, ph), units.memorySize(width, height)));
        dims->setText(QCoreApplication::translate("ImageDialogs", "%1 px × %2 px").arg(std::lround(pw)).arg(std::lround(ph)));
        // Sans rééchantillonnage, les pixels ne changent pas : seule la résolution et la taille physique bougent
        for (auto* uBox : {wUnit, hUnit})
            for (int i : {0, 1}) uBox->setItemData(i, resample->isChecked() ? QVariant() : QVariant(0), Qt::UserRole - 1);
        syncing = false;
    };
    const auto edited = [&](bool widthEdited) {
        if (syncing) return;
        const int u = wUnit->currentIndex();
        const double limit = maxSide;
        if (!resample->isChecked()) {
            // Sans rééchantillonnage : une taille physique change la résolution (les pixels restent)
            if (u >= 2) {
                const double inches = widthEdited ? units.pixels(w->value(), u, width, 1) : units.pixels(h->value(), u, height, 1);
                if (inches > 0) res = std::clamp((widthEdited ? pw : ph) / inches, 1.0, 30000.0);
            }
            show();
            return;
        }
        sized = widthEdited ? 1 : 2;
        if (widthEdited) {
            pw = std::clamp(units.pixels(w->value(), u, width, res), 1.0, limit);
            if (link->isChecked()) ph = std::clamp(pw * height / width, 1.0, limit);
        } else {
            ph = std::clamp(units.pixels(h->value(), u, height, res), 1.0, limit);
            if (link->isChecked()) pw = std::clamp(ph * width / height, 1.0, limit);
        }
        show();
    };
    QObject::connect(w, &QDoubleSpinBox::valueChanged, &dlg, [&] { edited(true); });
    QObject::connect(h, &QDoubleSpinBox::valueChanged, &dlg, [&] { edited(false); });
    QObject::connect(resolution, &QDoubleSpinBox::valueChanged, &dlg, [&](double v) {
        if (syncing) return;
        const double before = res;
        res = resolutionUnit->currentIndex() == 1 ? v * 2.54 : v;
        // Avec rééchantillonnage, dans une unité physique, la taille imprimée reste et le nombre de pixels suit ; en pixels ou en
        // pourcentage, ce sont les pixels qui restent (PhotoCraft #6979)
        if (resample->isChecked() && before > 0 && wUnit->currentIndex() >= 2) {
            pw = std::clamp(pw * res / before, 1.0, double(maxSide));
            ph = std::clamp(ph * res / before, 1.0, double(maxSide));
        }
        show();
    });
    QObject::connect(resolutionUnit, &QComboBox::currentIndexChanged, &dlg, [&] { show(); });
    QObject::connect(resample, &QCheckBox::toggled, &dlg, [&](bool on) {
        method->setEnabled(on);
        if (!on) { // les pixels d'origine, proportions liées
            pw = width;
            ph = height;
            link->setChecked(true);
            if (wUnit->currentIndex() <= 1) wUnit->setCurrentIndex(2);
        }
        link->setEnabled(on);
        show();
    });
    const auto unitChanged = [&](int index) {
        if (syncing) return;
        syncing = true;
        wUnit->setCurrentIndex(index);
        hUnit->setCurrentIndex(index);
        syncing = false;
        show();
    };
    QObject::connect(wUnit, &QComboBox::currentIndexChanged, &dlg, unitChanged);
    QObject::connect(hUnit, &QComboBox::currentIndexChanged, &dlg, unitChanged);
    show();
    if (given) {
        resample->setChecked(given->method.has_value());
        if (given->method) scaleStyles->setChecked(given->scaleStyles);
        if (given->method)
            if (const int k = method->findData(static_cast<int>(*given->method)); k >= 0) method->setCurrentIndex(k);
        if (given->resolution > 0) resolution->setValue(given->resolution);
        if (given->width > 0 || given->height > 0) {
            wUnit->setCurrentIndex(given->percent ? 0 : given->points ? 5 : 1);
            if (given->width > 0 && given->height > 0) link->setChecked(false);
            if (given->width > 0) w->setValue(given->width);
            if (given->height > 0) h->setValue(given->height);
        }
    }

    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    ImageSizeChoice choice{static_cast<int>(std::lround(pw)), static_cast<int>(std::lround(ph)), static_cast<img::Resample>(method->currentData().toInt()), res,
                           scaleStyles->isChecked(), {}};
    // Ce qui a été demandé : une résolution seule, un côté si les proportions sont liées, ou les deux
    img::atn::ImageSize& a = choice.asked;
    if (!resample->isChecked()) {
        a.resolution = res;
        return choice;
    }
    a.method = choice.method;
    a.scaleStyles = choice.scaleStyles;
    if (details()) {
        a.noise = noise->value();
        QSettings().setValue(QStringLiteral("imageSize/noise"), a.noise);
    }
    if (res != ppi) a.resolution = res;
    const auto same = [&] {
        const auto to = img::atn::resolve(a, width, height, ppi);
        return to.width == choice.width && to.height == choice.height;
    };
    if (!sized && a.resolution > 0 && same()) return choice;
    const int u = wUnit->currentIndex();
    a.percent = u == 0;
    a.points = u >= 2;
    const auto side = [&](bool typed, const QDoubleSpinBox* field, double px, int original) {
        if (u == 1) return std::round(px);
        if (typed) return u == 0 ? field->value() : units.pixels(field->value(), u, original, 72);
        return u == 0 ? px * 100 / original : px * 72 / res;
    };
    for (const bool typed : {true, false})
        for (const bool both : {false, true}) {
            if (!both && !link->isChecked()) continue;
            a.width = both || sized != 2 ? side(typed, w, pw, width) : 0;
            a.height = both || sized == 2 ? side(typed, h, ph, height) : 0;
            if (same()) return choice;
        }
    return choice;
}

std::optional<CanvasChoice> askCanvasSize(QWidget* parent, const img::Document& doc, const Preferences& prefs, const std::optional<img::atn::CanvasSize>& given)
{
    const int width = doc.width(), height = doc.height(), maxSide = img::kMaxDocumentSide;
    const bool hasBackground = doc.hasBackground();
    const double ppi = doc.resolution;
    const SizeUnits units{prefs, flatBytesPerPixel(doc)};
    QDialog dlg(parent);
    dlg.setWindowTitle(QCoreApplication::translate("ImageDialogs", "Taille de la zone de travail"));
    auto* layout = new QVBoxLayout(&dlg);

    auto* current = new QGroupBox(QCoreApplication::translate("ImageDialogs", "Taille actuelle : %1").arg(units.memorySize(width, height)));
    auto* currentGrid = new QGridLayout(current);
    currentGrid->addWidget(new QLabel(QCoreApplication::translate("ImageDialogs", "Largeur :")), 0, 0);
    currentGrid->addWidget(new QLabel(QCoreApplication::translate("ImageDialogs", "%1 pixels").arg(width)), 0, 1);
    currentGrid->addWidget(new QLabel(QCoreApplication::translate("ImageDialogs", "Hauteur :")), 1, 0);
    currentGrid->addWidget(new QLabel(QCoreApplication::translate("ImageDialogs", "%1 pixels").arg(height)), 1, 1);
    layout->addWidget(current);

    auto* next = new QGroupBox;
    auto* grid = new QGridLayout(next);
    auto* w = new QDoubleSpinBox;
    auto* h = new QDoubleSpinBox;
    w->setObjectName(QStringLiteral("canvasWidth"));
    h->setObjectName(QStringLiteral("canvasHeight"));
    auto* wUnit = new QComboBox;
    auto* hUnit = new QComboBox;
    wUnit->setObjectName(QStringLiteral("canvasUnit"));
    for (QComboBox* u : {wUnit, hUnit})
        u->addItems({QCoreApplication::translate("ImageDialogs", "Pourcentage"), QCoreApplication::translate("ImageDialogs", "Pixels"), QCoreApplication::translate("ImageDialogs", "Pouces"), QCoreApplication::translate("ImageDialogs", "Centimètres"), QCoreApplication::translate("ImageDialogs", "Millimètres"), QCoreApplication::translate("ImageDialogs", "Points"), QCoreApplication::translate("ImageDialogs", "Picas"), QCoreApplication::translate("ImageDialogs", "Colonnes")});
    auto* relative = new QCheckBox(QCoreApplication::translate("ImageDialogs", "Relative"));
    grid->addWidget(new QLabel(QCoreApplication::translate("ImageDialogs", "Largeur :")), 0, 0);
    grid->addWidget(w, 0, 1);
    grid->addWidget(wUnit, 0, 2);
    grid->addWidget(new QLabel(QCoreApplication::translate("ImageDialogs", "Hauteur :")), 1, 0);
    grid->addWidget(h, 1, 1);
    grid->addWidget(hUnit, 1, 2);
    relative->setObjectName(QStringLiteral("canvasRelative"));
    grid->addWidget(relative, 2, 1);
    // Position : neuf cases, celle qui est cochée reste fixe et la zone de travail grandit autour
    grid->addWidget(new QLabel(QCoreApplication::translate("ImageDialogs", "Position :")), 3, 0, Qt::AlignTop);
    auto* anchors = new QButtonGroup(&dlg);
    auto* anchorGrid = new QGridLayout;
    anchorGrid->setSpacing(1);
    for (int i = 0; i < 9; ++i) {
        auto* b = new QToolButton;
        b->setCheckable(true);
        b->setFixedSize(22, 22);
        anchors->addButton(b, i);
        anchorGrid->addWidget(b, i / 3, i % 3);
    }
    anchors->button(4)->setChecked(true);
    const auto markAnchor = [anchors] {
        for (int i = 0; i < 9; ++i) anchors->button(i)->setIcon(i == anchors->checkedId() ? icons::get(QStringLiteral("circle-dot")) : QIcon());
    };
    QObject::connect(anchors, &QButtonGroup::idClicked, &dlg, markAnchor);
    markAnchor();
    grid->addLayout(anchorGrid, 3, 1, Qt::AlignLeft);
    layout->addWidget(next);

    auto* colorRow = new QHBoxLayout;
    auto* colorLabel = new QLabel(QCoreApplication::translate("ImageDialogs", "Couleur d'arrière-plan de la zone de travail :"));
    colorLabel->setEnabled(hasBackground); // PhotoCraft #14546
    colorRow->addWidget(colorLabel);
    auto* color = new QComboBox;
    color->addItems({QCoreApplication::translate("ImageDialogs", "Premier plan"), QCoreApplication::translate("ImageDialogs", "Arrière-plan"), QCoreApplication::translate("ImageDialogs", "Blanc"), QCoreApplication::translate("ImageDialogs", "Noir"), QCoreApplication::translate("ImageDialogs", "Gris"), QCoreApplication::translate("ImageDialogs", "Autre…")});
    color->setObjectName(QStringLiteral("canvasColor"));
    color->setCurrentIndex(static_cast<int>(CanvasColor::Background));
    color->setEnabled(hasBackground); // sans calque Arrière-plan, la zone ajoutée est transparente
    colorRow->addWidget(color);
    layout->addLayout(colorRow);
    layout->addWidget(okCancel(&dlg));

    // État : la nouvelle taille en pixels ; les champs la montrent dans leur unité, en absolu ou en écart
    int nw = width, nh = height;
    bool syncing = false;
    const auto newSize = [&] { return QSize(nw, nh); };
    const auto shown = [&](int px, int original) {
        const int u = wUnit->currentIndex();
        const double v = relative->isChecked() ? px - original : px;
        return units.show(v, u, original, ppi);
    };
    const auto pixels = [&](double v, int original) {
        const int u = wUnit->currentIndex();
        const double px = units.pixels(v, u, original, ppi);
        const double total = relative->isChecked() ? original + px : px;
        return static_cast<int>(std::lround(std::clamp(total, 1., double(maxSide))));
    };
    const auto show = [&] {
        syncing = true;
        const int u = wUnit->currentIndex();
        for (QDoubleSpinBox* f : {w, h}) {
            f->setDecimals(u == 1 ? 0 : 2);
            f->setRange(-1e7, 1e7);
        }
        w->setValue(shown(nw, width));
        h->setValue(shown(nh, height));
        next->setTitle(QCoreApplication::translate("ImageDialogs", "Nouvelle taille : %1").arg(units.memorySize(nw, nh)));
        syncing = false;
    };
    QObject::connect(w, &QDoubleSpinBox::valueChanged, &dlg, [&](double v) {
        if (syncing) return;
        nw = pixels(v, width);
        next->setTitle(QCoreApplication::translate("ImageDialogs", "Nouvelle taille : %1").arg(units.memorySize(nw, nh)));
    });
    QObject::connect(h, &QDoubleSpinBox::valueChanged, &dlg, [&](double v) {
        if (syncing) return;
        nh = pixels(v, height);
        next->setTitle(QCoreApplication::translate("ImageDialogs", "Nouvelle taille : %1").arg(units.memorySize(nw, nh)));
    });
    QObject::connect(relative, &QCheckBox::toggled, &dlg, [&] { show(); }); // la taille finale reste
    const auto unitChanged = [&](int index) {
        if (syncing) return;
        syncing = true;
        wUnit->setCurrentIndex(index);
        hUnit->setCurrentIndex(index);
        syncing = false;
        show();
    };
    QObject::connect(wUnit, &QComboBox::currentIndexChanged, &dlg, unitChanged);
    QObject::connect(hUnit, &QComboBox::currentIndexChanged, &dlg, unitChanged);
    // La boîte reprend l'unité, « Relative » et la couleur du dernier OK ; la position repart du centre
    QSettings settings;
    wUnit->setCurrentIndex(std::clamp(settings.value(QStringLiteral("canvasSize/unit"), 1).toInt(), 0, wUnit->count() - 1));
    relative->setChecked(settings.value(QStringLiteral("canvasSize/relative"), false).toBool());
    color->setCurrentIndex(std::clamp(settings.value(QStringLiteral("canvasSize/color"), color->currentIndex()).toInt(), 0, color->count() - 1));
    show();
    if (given) {
        relative->setChecked(given->relative);
        wUnit->setCurrentIndex(given->percent ? 0 : given->points ? 5 : 1);
        if (given->hasWidth) w->setValue(given->width);
        if (given->hasHeight) h->setValue(given->height);
        anchors->button((given->anchorY + 1) * 3 + given->anchorX + 1)->setChecked(true);
        markAnchor();
        static constexpr std::string_view order = "fbwkgc"; // CanvasColor
        if (const size_t k = order.find(given->color); k != std::string_view::npos) color->setCurrentIndex(static_cast<int>(k));
    }

    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    settings.setValue(QStringLiteral("canvasSize/unit"), wUnit->currentIndex());
    settings.setValue(QStringLiteral("canvasSize/relative"), relative->isChecked());
    if (hasBackground) settings.setValue(QStringLiteral("canvasSize/color"), color->currentIndex());
    const QSize s = newSize();
    // Case de gauche, du milieu ou de droite : toute la différence va à droite, des deux côtés ou à gauche
    const int col = anchors->checkedId() % 3, row = anchors->checkedId() / 3;
    const int dx = width - s.width(), dy = height - s.height(); // ce qui est retiré (négatif : ajouté)
    const int left = col == 0 ? 0 : col == 1 ? dx / 2 : dx;
    const int top = row == 0 ? 0 : row == 1 ? dy / 2 : dy;
    CanvasChoice choice{QRect(left, top, s.width(), s.height()), static_cast<CanvasColor>(color->currentIndex())};
    img::atn::CanvasSize& a = choice.asked;
    const int u = wUnit->currentIndex();
    a.hasWidth = a.hasHeight = true;
    a.percent = u == 0;
    a.points = u >= 2;
    a.relative = relative->isChecked();
    a.anchorX = col - 1;
    a.anchorY = row - 1;
    a.color = "fbwkgc"[std::clamp(color->currentIndex(), 0, 5)];
    const auto side = [&](bool typed, const QDoubleSpinBox* field, int px, int original) {
        if (typed && u != 1) return u == 0 ? field->value() : units.pixels(field->value(), u, original, 72);
        const double v = a.relative ? px - original : px;
        return u == 0 ? v * 100 / original : u == 1 ? v : v * 72 / ppi;
    };
    for (const bool typed : {true, false}) {
        a.width = side(typed, w, nw, width);
        a.height = side(typed, h, nh, height);
        const img::Rect to = img::atn::resolve(a, width, height, ppi);
        if (to.w == nw && to.h == nh) break;
    }
    return choice;
}

std::optional<TrimChoice> askTrim(QWidget* parent, bool transparentOff)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(QCoreApplication::translate("ImageDialogs", "Rogner"));
    auto* layout = new QVBoxLayout(&dlg);
    auto* basis = new QGroupBox(QCoreApplication::translate("ImageDialogs", "D'après"));
    auto* basisLayout = new QVBoxLayout(basis);
    auto* transparent = new QRadioButton(QCoreApplication::translate("ImageDialogs", "Pixels transparents"));
    auto* topLeft = new QRadioButton(QCoreApplication::translate("ImageDialogs", "Couleur du pixel supérieur gauche"));
    auto* bottomRight = new QRadioButton(QCoreApplication::translate("ImageDialogs", "Couleur du pixel inférieur droit"));
    topLeft->setChecked(true);
    transparent->setObjectName(QStringLiteral("trimTransparent"));
    transparent->setEnabled(!transparentOff);
    for (QRadioButton* b : {transparent, topLeft, bottomRight}) basisLayout->addWidget(b);
    layout->addWidget(basis);
    auto* away = new QGroupBox(QCoreApplication::translate("ImageDialogs", "Rogner"));
    auto* awayGrid = new QGridLayout(away);
    auto* top = new QCheckBox(QCoreApplication::translate("ImageDialogs", "Haut"));
    auto* left = new QCheckBox(QCoreApplication::translate("ImageDialogs", "Gauche"));
    auto* bottom = new QCheckBox(QCoreApplication::translate("ImageDialogs", "Bas"));
    auto* right = new QCheckBox(QCoreApplication::translate("ImageDialogs", "Droite"));
    for (QCheckBox* c : {top, left, bottom, right}) c->setChecked(true);
    awayGrid->addWidget(top, 0, 0);
    awayGrid->addWidget(left, 0, 1);
    awayGrid->addWidget(bottom, 1, 0);
    awayGrid->addWidget(right, 1, 1);
    layout->addWidget(away);
    layout->addWidget(okCancel(&dlg));

    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    if (transparent->property(kRecordedMissing).toBool()) return std::nullopt; // une action demande un choix refusé ici : rien n'est rogné
    TrimChoice c;
    c.basis = transparent->isChecked() ? img::TrimBasis::Transparent : topLeft->isChecked() ? img::TrimBasis::TopLeftColor : img::TrimBasis::BottomRightColor;
    c.sides = {top->isChecked(), bottom->isChecked(), left->isChecked(), right->isChecked()};
    return c;
}

std::optional<double> askRotation(QWidget* parent, double start)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(QCoreApplication::translate("ImageDialogs", "Rotation de la zone de travail"));
    auto* layout = new QVBoxLayout(&dlg);
    auto* row = new QHBoxLayout;
    row->addWidget(new QLabel(QCoreApplication::translate("ImageDialogs", "Angle :")));
    auto* angle = new QDoubleSpinBox;
    angle->setRange(-359.99, 359.99);
    angle->setDecimals(2);
    angle->setSuffix(QStringLiteral(" °"));
    angle->setSingleStep(0.01); // PhotoCraft #14462
    angle->setValue(std::abs(start));
    angle->selectAll();
    row->addWidget(angle);
    auto* cw = new QRadioButton(QCoreApplication::translate("ImageDialogs", "Horaire"));
    auto* ccw = new QRadioButton(QCoreApplication::translate("ImageDialogs", "Antihoraire"));
    (start < 0 ? ccw : cw)->setChecked(true);
    row->addWidget(cw);
    row->addWidget(ccw);
    layout->addLayout(row);
    layout->addWidget(okCancel(&dlg));
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return ccw->isChecked() ? -angle->value() : angle->value();
}

void warnIfOutlineHidden(QWidget* parent, const img::Mask& selection, bool includeEmpty)
{
    if (selection.empty() ? !includeEmpty : img::hasVisibleOutline(selection)) return;
    QMessageBox::warning(parent, QCoreApplication::applicationName(),
                         QCoreApplication::translate("ImageDialogs", "Avertissement : aucun pixel n'est sélectionné à plus de 50 %. Les contours de la sélection ne seront pas visibles."));
}

std::optional<ModifyChoice> askSelectionModify(QWidget* parent, const QString& title, const QString& label, double min, double max, int decimals,
                                               ModifyChoice current, bool boundsOption)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(title);
    auto* layout = new QVBoxLayout(&dlg);
    auto* row = new QHBoxLayout;
    row->addWidget(new QLabel(label));
    auto* value = new QDoubleSpinBox;
    value->setObjectName(QStringLiteral("value"));
    value->setRange(min, max);
    value->setDecimals(decimals);
    value->setValue(current.value);
    row->addWidget(value);
    row->addWidget(new QLabel(QCoreApplication::translate("ImageDialogs", "pixels")));
    row->addStretch();
    layout->addLayout(row);
    QCheckBox* bounds = nullptr;
    if (boundsOption) {
        bounds = new QCheckBox(QCoreApplication::translate("ImageDialogs", "Appliquer l'effet aux limites de la zone de travail"));
        bounds->setObjectName(QStringLiteral("atCanvasBounds"));
        bounds->setChecked(current.atCanvasBounds);
        layout->addWidget(bounds);
    }
    layout->addWidget(okCancel(&dlg));
    value->selectAll();
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return ModifyChoice{value->value(), bounds && bounds->isChecked()};
}

std::optional<uint8_t> askLocks(QWidget* parent, const img::Document& doc)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(QCoreApplication::translate("ImageDialogs", "Verrouiller les calques"));
    auto* layout = new QVBoxLayout(&dlg);
    auto* box = new QGroupBox(QCoreApplication::translate("ImageDialogs", "Verrouiller :"));
    auto* grid = new QGridLayout(box);
    auto* transparency = new QCheckBox(QCoreApplication::translate("ImageDialogs", "Transparence"));
    auto* image = new QCheckBox(QCoreApplication::translate("ImageDialogs", "Image"));
    auto* position = new QCheckBox(QCoreApplication::translate("ImageDialogs", "Position"));
    auto* nesting = new QCheckBox(QCoreApplication::translate("ImageDialogs", "Empêcher l'imbrication automatique dans les plans de travail"));
    nesting->setObjectName(QStringLiteral("lockAutoNest"));
    auto* all = new QCheckBox(QCoreApplication::translate("ImageDialogs", "Tout"));
    all->setObjectName(QStringLiteral("lockAll"));
    uint8_t shown = 0;
    for (int i : doc.selectedLayers())
        if (!doc.layer(i).background) shown = doc.layer(i).locks; // rangés de bas en haut : le dernier est le plus haut
    const std::pair<QCheckBox*, uint8_t> controls[] = {{transparency, img::LockTransparency}, {image, img::LockPixels},
                                                      {position, img::LockPosition}, {nesting, img::LockAutoNest}, {all, img::LockAll}};
    for (const auto& [check, bit] : controls) check->setChecked(shown & bit);
    grid->addWidget(transparency, 0, 0);
    grid->addWidget(image, 0, 1);
    grid->addWidget(position, 1, 0);
    grid->addWidget(nesting, 1, 1);
    grid->addWidget(all, 2, 0);
    // Le verrou global désactive les autres sans faire perdre leurs réglages individuels.
    const auto sync = [=] {
        for (QCheckBox* c : {transparency, image, position, nesting}) c->setEnabled(!all->isChecked());
    };
    QObject::connect(all, &QCheckBox::clicked, &dlg, sync);
    sync();
    layout->addWidget(box);
    layout->addWidget(okCancel(&dlg));
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    uint8_t locks = 0;
    for (const auto& [check, bit] : controls)
        if (check->isChecked()) locks |= bit;
    return locks;
}

namespace {
// Opacité de « Nouveau calque » : vidée, elle vaut 0 % (PhotoCraft #17372). Maj + flèche avance de dix, Alt + flèche d'un, sans
// ouvrir le curseur ; Page précédente et Page suivante ne font rien (#19639)
class LayerOpacityField final : public QSpinBox {
protected:
    // Ce que vaut le texte tapé (PhotoCraft #19641, #19646) : une fraction ou 1e2 s'arrondissent, un nombre que la langue ne lit
    // pas vaut 0, un texte sans chiffre garde la valeur
    double typed(QString text) const
    {
        text = text.remove(QLatin1Char('%')).trimmed();
        if (text.isEmpty()) return 0;
        QLocale own = locale();
        own.setNumberOptions(QLocale::RejectGroupSeparator);
        bool ok = false;
        const double v = own.toDouble(text, &ok);
        if (ok) return v;
        return std::ranges::any_of(text, [](QChar c) { return c.isDigit(); }) ? 0 : value();
    }
    QValidator::State validate(QString& text, int&) const override
    {
        const double v = typed(text);
        return v >= minimum() && std::round(v) <= maximum() ? QValidator::Acceptable : QValidator::Invalid;
    }
    int valueFromText(const QString& text) const override { return static_cast<int>(std::clamp(std::round(typed(text)), 0.0, 100.0)); }
    void keyPressEvent(QKeyEvent* e) override
    {
        const bool up = e->key() == Qt::Key_Up;
        if (e->key() == Qt::Key_PageUp || e->key() == Qt::Key_PageDown) return e->accept();
        const Qt::KeyboardModifiers mods = e->modifiers() & (Qt::ShiftModifier | Qt::AltModifier | Qt::ControlModifier);
        if ((up || e->key() == Qt::Key_Down) && (mods == Qt::ShiftModifier || mods == Qt::AltModifier)) {
            interpretText();
            const int step = mods == Qt::ShiftModifier ? 10 : 1;
            setValue(value() + (up ? step : -step));
            selectAll();
            return e->accept();
        }
        QSpinBox::keyPressEvent(e);
    }
};

// Boîte « Nouveau groupe » ou « Nouveau calque » de Photoshop
// full : 0 nom, couleur, mode, opacité ; 1 avec le masque d'écrêtage (calques de réglage et de remplissage) ; 2 avec
// aussi la couleur neutre (Calque › Nouveau › Calque…)
std::optional<GroupChoice> askNameModeOpacity(QWidget* parent, const QString& title, const QString& name, bool group, int full, img::PixelFormat format, const GroupChoice* given = nullptr)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(title);
    auto* layout = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout;
    auto* nameEdit = new QLineEdit(name);
    nameEdit->setObjectName(QStringLiteral("layerName"));
    nameEdit->selectAll();
    // Une touche d'accès par ligne, Alt + lettre (PhotoCraft #18168). Dans l'ordre de Photoshop : Nom, masque d'écrêtage, Couleur, Mode, Opacité, couleur neutre
    auto* clip = new QCheckBox(QCoreApplication::translate("ImageDialogs", "&Utiliser le calque précédent pour créer un masque d'écrêtage"), &dlg);
    clip->setObjectName(QStringLiteral("clipPrevious"));
    auto* color = new QComboBox;
    color->setObjectName(QStringLiteral("layerColor"));
    for (int c = 0; c < static_cast<int>(layerColors().size()); ++c) color->addItem(layerColorIcon(c), layerColorName(c));
    auto* mode = new QComboBox;
    mode->setObjectName(QStringLiteral("layerMode"));
    fillBlendModes(mode);
    setPassThroughOffered(mode, group);
    selectBlendMode(mode, group ? img::BlendMode::PassThrough : img::BlendMode::Normal);
    greyBlendModes(mode, group ? img::greyedGroupModes(format) : img::greyedLayerModes(format));
    auto* opacity = new LayerOpacityField;
    opacity->setRange(0, 100);
    opacity->setValue(100);
    opacity->setSuffix(QStringLiteral(" %"));
    opacity->setObjectName(QStringLiteral("layerOpacity"));
    addSliderArrow(opacity, SliderEscape::LastStep, false); // PhotoCraft #17373, #25807, #19642, #19644, #19645
    opacity->setToolTip(QCoreApplication::translate("ImageDialogs", "Minimum : 0 %, maximum : 100 %")); // PhotoCraft #19643
    opacity->setProperty("sliderTip", opacity->toolTip());
    form->addRow(QCoreApplication::translate("ImageDialogs", "&Nom :"), nameEdit);
    if (full >= 1) form->addRow(QString(), clip);
    form->addRow(QCoreApplication::translate("ImageDialogs", "&Couleur :"), color);
    form->addRow(QCoreApplication::translate("ImageDialogs", "&Mode :"), mode);
    form->addRow(QCoreApplication::translate("ImageDialogs", "&Opacité :"), opacity);
    layout->addLayout(form);
    auto* neutral = new QCheckBox(&dlg);
    neutral->setObjectName(QStringLiteral("fillNeutral"));
    auto* swatch = new QLabel(&dlg); // la couleur neutre du mode, barrée s'il n'en a pas (PhotoCraft #17371)
    swatch->setObjectName(QStringLiteral("neutralSwatch"));
    swatch->setAttribute(Qt::WA_TransparentForMouseEvents);
    const auto updateNeutral = [&] {
        const auto n = neutralColor(blendModeOf(mode));
        neutral->setEnabled(n.has_value());
        if (!n) neutral->setChecked(false);
        neutral->setText(n ? QCoreApplication::translate("ImageDialogs", "&Remplir avec une couleur neutre pour le mode %1 (%2)").arg(mode->currentText(), n->second)
                           : QCoreApplication::translate("ImageDialogs", "(Il n'existe aucune couleur neutre pour le mode %1.)").arg(mode->currentText()));
        const qreal scale = dlg.devicePixelRatioF();
        QPixmap chip(QSize(16, 16) * scale);
        chip.setDevicePixelRatio(scale);
        chip.fill(n ? QColor(n->first.r, n->first.g, n->first.b) : dlg.palette().color(QPalette::Window));
        QPainter p(&chip);
        p.setPen(dlg.palette().color(n ? QPalette::Active : QPalette::Disabled, QPalette::Text));
        p.drawRect(0, 0, 15, 15);
        if (!n) p.setRenderHint(QPainter::Antialiasing), p.drawLine(1, 15, 15, 1);
        swatch->setPixmap(chip);
    };
    clip->setVisible(full >= 1);
    neutral->setVisible(full >= 2);
    swatch->setVisible(full >= 2);
    if (full >= 2) {
        auto* row = new QHBoxLayout;
        row->addWidget(neutral);
        row->addWidget(swatch);
        row->addStretch();
        layout->addLayout(row);
        updateNeutral();
        QObject::connect(mode, &QComboBox::currentIndexChanged, &dlg, updateNeutral);
    }
    layout->addWidget(okCancel(&dlg));
    if (given) {
        if (!given->name.isEmpty()) nameEdit->setText(given->name);
        clip->setChecked(given->clip);
        color->setCurrentIndex(given->color);
        selectBlendMode(mode, given->mode);
        opacity->setValue(given->opacity);
        neutral->setChecked(given->neutral && neutral->isEnabled());
    }
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    GroupChoice c;
    // Un groupe perd les espaces autour de son nom (PhotoCraft #25802)
    const QString typed = group ? nameEdit->text().trimmed() : nameEdit->text();
    c.name = typed.isEmpty() ? name : typed;
    c.mode = blendModeOf(mode);
    c.opacity = opacity->value();
    c.color = color->currentIndex();
    c.clip = full >= 1 && clip->isChecked();
    if (full >= 2 && neutral->isChecked())
        if (const auto n = neutralColor(c.mode)) c.neutral = n->first;
    return c;
}
} // namespace

std::optional<GroupChoice> askNewGroup(QWidget* parent, const QString& name, bool fromLayers, img::PixelFormat format)
{
    return askNameModeOpacity(parent, fromLayers ? QCoreApplication::translate("ImageDialogs", "Nouveau groupe d'après des calques") : QCoreApplication::translate("ImageDialogs", "Nouveau groupe"), name, true, 0, format);
}

namespace {
// Une taille en pixels entiers, tapée aussi dans une autre unité (3 cm : 85 px à 72 ppp) ; un texte qui n'en est pas une vaut le
// minimum, sans alerte (PhotoCraft #18316), ou laisse la valeur du champ quand own est nul (PhotoCraft #25783)
class FrameSideField final : public QDoubleSpinBox {
public:
    FrameSideField(double ppi, double own) : ppi_(ppi), own_(own) {}

protected:
    QValidator::State validate(QString&, int&) const override { return QValidator::Acceptable; }
    double valueFromText(const QString& text) const override
    {
        // « px » reste au bout du champ quand on tape une autre unité
        const QString typed = (text.endsWith(suffix()) ? text.chopped(suffix().size()) : text).trimmed();
        if (own_ > 0 && typed.endsWith(QLatin1Char('%'))) { // de la taille du calque (PhotoCraft #20578)
            const double share = CropSettings::parseLength(typed.chopped(1), 0).value;
            return std::isfinite(share) ? std::round(share / 100 * own_) : none();
        }
        const CropLength l = CropSettings::parseLength(typed, 0);
        return std::isfinite(l.value) ? std::round(l.value * Preferences::unitPixels(l.unit, 0, ppi_)) : none();
    }

private:
    double none() const { return own_ > 0 ? minimum() : value(); }
    double ppi_, own_;
};
} // namespace

std::optional<ArtboardChoice> askArtboard(QWidget* parent, const QString& title, const QString& name, QSize size, double ppi)
{
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("artboardDialog"));
    dlg.setWindowTitle(title);
    auto* form = new QFormLayout(&dlg);
    auto* nameEdit = new QLineEdit(name);
    nameEdit->setObjectName(QStringLiteral("artboardName"));
    form->addRow(QCoreApplication::translate("ImageDialogs", "Nom :"), nameEdit);
    auto* preset = new QComboBox;
    preset->setObjectName(QStringLiteral("artboardDialogPreset"));
    preset->addItem(QCoreApplication::translate("ImageDialogs", "Personnalisé"), -1);
    for (size_t k = 0; k < img::artboardPresets().size(); ++k) preset->addItem(QString::fromUtf8(img::artboardPresets()[k].name), static_cast<int>(k));
    form->addRow(QCoreApplication::translate("ImageDialogs", "Définir le plan de travail sur le paramètre prédéfini :"), preset);
    const auto side = [ppi](const QString& objectName, int v) {
        auto* sp = new FrameSideField(ppi, 0);
        sp->setObjectName(objectName);
        sp->setRange(4, 32000);
        sp->setDecimals(0);
        sp->setSuffix(QStringLiteral(" px"));
        sp->setValue(v);
        return sp;
    };
    auto* width = side(QStringLiteral("artboardDialogWidth"), size.width());
    auto* height = side(QStringLiteral("artboardDialogHeight"), size.height());
    form->addRow(QCoreApplication::translate("ImageDialogs", "Largeur :"), width);
    form->addRow(QCoreApplication::translate("ImageDialogs", "Hauteur :"), height);
    auto* background = new QComboBox;
    background->setObjectName(QStringLiteral("artboardDialogBackground"));
    background->addItems({QCoreApplication::translate("ImageDialogs", "Blanc"), QCoreApplication::translate("ImageDialogs", "Noir"), QCoreApplication::translate("ImageDialogs", "Transparent"), QCoreApplication::translate("ImageDialogs", "Autre…")});
    form->addRow(QCoreApplication::translate("ImageDialogs", "Fond du plan de travail :"), background);
    QColor other(Qt::white);
    QObject::connect(background, &QComboBox::activated, &dlg, [&](int i) {
        if (i != 3) return;
        const QColor c = ColorPickerDialog::getColor(other, &dlg, QCoreApplication::translate("ImageDialogs", "Sélecteur de couleurs (couleur du fond du plan de travail)"), true);
        if (c.isValid()) other = c;
    });
    QObject::connect(preset, &QComboBox::currentIndexChanged, &dlg, [&] {
        const int k = preset->currentData().toInt();
        if (k < 0) return;
        width->setValue(img::artboardPresets()[static_cast<size_t>(k)].width);
        height->setValue(img::artboardPresets()[static_cast<size_t>(k)].height);
    });
    // Une autre taille que celle du préréglage : Personnalisé
    for (QDoubleSpinBox* side : {width, height})
        QObject::connect(side, &QDoubleSpinBox::valueChanged, &dlg, [preset, width, height] {
            const int k = preset->currentData().toInt();
            if (k < 0) return;
            const auto& p = img::artboardPresets()[static_cast<size_t>(k)];
            const bool filling = !width->hasFocus() && !height->hasFocus() && (width->value() == p.width) != (height->value() == p.height);
            if (!filling && (width->value() != p.width || height->value() != p.height)) preset->setCurrentIndex(0);
        });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    ArtboardChoice c;
    c.name = nameEdit->text().trimmed().isEmpty() ? name : nameEdit->text().trimmed();
    c.width = qRound(width->value());
    c.height = qRound(height->value());
    c.board.background = static_cast<img::Artboard::Background>(background->currentIndex());
    if (const int k = preset->currentData().toInt(); k >= 0) c.board.preset = img::artboardPresets()[static_cast<size_t>(k)].name;
    c.board.color = toToolColor(other);
    return c;
}

std::optional<FrameChoice> askFrame(QWidget* parent, const QString& name, QSizeF size, double ppi, bool ownSize)
{
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("frameDialog"));
    dlg.setWindowTitle(QCoreApplication::translate("ImageDialogs", "Ajouter un cadre au calque"));
    auto* form = new QFormLayout(&dlg);
    auto* nameEdit = new QLineEdit(name);
    nameEdit->setObjectName(QStringLiteral("frameName"));
    form->addRow(QCoreApplication::translate("ImageDialogs", "Nom :"), nameEdit);
    const auto side = [ownSize, ppi](const QString& objectName, double v) {
        auto* sp = new FrameSideField(ppi, v);
        sp->setObjectName(objectName);
        sp->setRange(4, 32000);
        sp->setDecimals(0);
        sp->setSuffix(QStringLiteral(" px"));
        sp->setValue(std::clamp(v, 4.0, 32000.0));
        if (ownSize) sp->setProperty(ActionsPanel::kProposedValue, sp->value());
        return sp;
    };
    auto* width = side(QStringLiteral("frameWidth"), size.width());
    auto* height = side(QStringLiteral("frameHeight"), size.height());
    form->addRow(QCoreApplication::translate("ImageDialogs", "Largeur :"), width);
    form->addRow(QCoreApplication::translate("ImageDialogs", "Hauteur :"), height);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    FrameChoice c;
    c.name = nameEdit->text().trimmed().isEmpty() ? name : nameEdit->text().trimmed();
    c.width = ActionsPanel::keepsProposed(width) ? 0 : width->value();
    c.height = ActionsPanel::keepsProposed(height) ? 0 : height->value();
    return c;
}

std::optional<GroupChoice> askNewLayer(QWidget* parent, const QString& name, int full, img::PixelFormat format, const GroupChoice* given)
{
    return askNameModeOpacity(parent, QCoreApplication::translate("ImageDialogs", "Nouveau calque"), name, false, full, format, given);
}

std::optional<std::pair<img::Rgba8, QString>> neutralColor(img::BlendMode mode)
{
    // Règle de PhotoCraft (celle de Photoshop) : blanc pour les modes qui assombrissent, noir pour ceux qui
    // éclaircissent et les différences, gris à 50 % pour les modes de lumière
    using B = img::BlendMode;
    switch (mode) {
    case B::Darken: case B::Multiply: case B::ColorBurn: case B::LinearBurn: case B::DarkerColor: case B::Divide:
        return std::pair{img::Rgba8{255, 255, 255, 255}, QCoreApplication::translate("ImageDialogs", "blanc")};
    case B::Lighten: case B::Screen: case B::ColorDodge: case B::Add: case B::LighterColor: case B::Difference:
    case B::Exclusion: case B::Subtract:
        return std::pair{img::Rgba8{0, 0, 0, 255}, QCoreApplication::translate("ImageDialogs", "noir")};
    case B::Overlay: case B::SoftLight: case B::HardLight: case B::VividLight: case B::LinearLight: case B::PinLight:
        return std::pair{img::Rgba8{128, 128, 128, 255}, QCoreApplication::translate("ImageDialogs", "gris à 50 %")};
    default: return std::nullopt;
    }
}

bool askDeleteLayers(QWidget* parent, const img::Document& doc)
{
    const QString question = doc.selectedLayers().size() > 1
                                 ? QCoreApplication::translate("LayersPanel", "Supprimer les calques sélectionnés ?")
                                 : QCoreApplication::translate("LayersPanel", "Supprimer le calque « %1 » ?").arg(QString::fromStdString(doc.activeLayer()->name));
    QMessageBox box(QMessageBox::Question, QCoreApplication::translate("LayersPanel", "Calques"), question, QMessageBox::NoButton, parent);
    box.setTextFormat(Qt::PlainText);
    box.setObjectName(QStringLiteral("layerTrashPrompt"));
    auto* remove = box.addButton(QCoreApplication::translate("LayersPanel", "Supprimer"), QMessageBox::DestructiveRole);
    box.setDefaultButton(box.addButton(QCoreApplication::translate("LayersPanel", "Annuler"), QMessageBox::RejectRole));
    box.exec();
    return box.clickedButton() == remove;
}

bool askMenuDelete(QWidget* parent, const QString& question)
{
    const QString key = QStringLiteral("dialogs/menuDeleteLayerSkip");
    if (QSettings().value(key).toBool()) return true;
    QMessageBox box(QMessageBox::Warning, QCoreApplication::translate("LayersPanel", "Calques"), question, QMessageBox::Yes | QMessageBox::No, parent);
    box.setTextFormat(Qt::PlainText);
    box.setObjectName(QStringLiteral("menuDeletePrompt"));
    box.button(QMessageBox::Yes)->setText(QCoreApplication::translate("LayersPanel", "Oui"));
    box.button(QMessageBox::No)->setText(QCoreApplication::translate("LayersPanel", "Non"));
    box.setDefaultButton(QMessageBox::Yes);
    auto* skip = new QCheckBox(QCoreApplication::translate("LayersPanel", "Ne plus afficher"));
    box.setCheckBox(skip);
    if (box.exec() != QMessageBox::Yes) return false;
    if (skip->isChecked()) QSettings().setValue(key, true);
    return true;
}

namespace {
// Qt déclenche la commande d'un menu pendant l'appui ou le relâchement que le menu reçoit
class MenuPicks final : public QObject {
public:
    using QObject::QObject;
    static inline bool now = false;

protected:
    bool eventFilter(QObject* o, QEvent* e) override
    {
        if ((e->type() == QEvent::MouseButtonRelease || e->type() == QEvent::KeyPress) && qobject_cast<QMenu*>(o)) {
            now = true;
            QTimer::singleShot(0, this, [] { now = false; });
        }
        return false;
    }
};
} // namespace

void watchMenuPicks()
{
    static QPointer<MenuPicks> picks;
    if (!picks) qApp->installEventFilter(picks = new MenuPicks(qApp));
}

bool pickedInMenu() { return MenuPicks::now; }

std::optional<bool> askDeleteGroup(QWidget* parent)
{
    // Même question et mêmes boutons que Photoshop
    QMessageBox box(QMessageBox::Question, QCoreApplication::translate("ImageDialogs", "Imagine"), QCoreApplication::translate("ImageDialogs", "Supprimer le groupe et son contenu, ou le groupe seulement ?"), QMessageBox::NoButton, parent);
    QPushButton* all = box.addButton(QCoreApplication::translate("ImageDialogs", "Groupe et contenu"), QMessageBox::DestructiveRole);
    QPushButton* only = box.addButton(QCoreApplication::translate("ImageDialogs", "Groupe seulement"), QMessageBox::AcceptRole);
    box.addButton(QCoreApplication::translate("ImageDialogs", "Annuler"), QMessageBox::RejectRole);
    box.setDefaultButton(all);
    box.exec();
    if (box.clickedButton() == all) return true;
    if (box.clickedButton() == only) return false;
    return std::nullopt;
}
