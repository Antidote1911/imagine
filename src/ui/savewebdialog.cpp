#include "savewebdialog.h"
#include "filebands.h"
#include "startfolder.h"
#include "actionrecorder.h"

#include "colorpicker.h"
#include "documentio.h"
#include "fileinfodialog.h"
#include "icons.h"
#include "imageio.h"
#include "webpformat.h"
#include "session.h"

#include "core/xmp.h"
#include "core/geometry.h"
#include "core/gif.h"
#include "core/slices.h"

#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QCoreApplication>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHash>
#include <QImageReader>
#include <QImageWriter>
#include <QKeyEvent>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScopedValueRollback>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabBar>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <set>

using img::web::Format;
using img::web::Settings;

namespace {

constexpr int kProxy = 2048; // côté le plus long des aperçus (règle de PhotoCraft)
constexpr double kSpeeds[] = {28.8, 56.6, 128, 256, 512, 1024, 2048, 8192};
constexpr img::Resample kResamples[] = {img::Resample::Nearest, img::Resample::Bilinear, img::Resample::Bicubic, img::Resample::BicubicSmoother,
                                        img::Resample::BicubicSharper};

QString formatName(Format f)
{
    switch (f) {
    case Format::Gif: return QStringLiteral("GIF");
    case Format::Png8: return QStringLiteral("PNG-8");
    case Format::Png24: return QStringLiteral("PNG-24");
    case Format::Jpeg: return QStringLiteral("JPEG");
    case Format::Webp: return QStringLiteral("WebP");
    case Format::Wbmp: return QStringLiteral("WBMP");
    }
    return {};
}

// Poids d'un fichier : octets, puis Ko au dixième (comme les légendes de PhotoCraft)
QString fileSize(qint64 bytes)
{
    if (bytes < 1024) return QObject::tr("%1 octets").arg(bytes);
    if (bytes < 1024 * 1024) return QObject::tr("%1K").arg(QLocale().toString(bytes / 1024.0, 'f', 1));
    return QObject::tr("%1M").arg(QLocale().toString(bytes / (1024.0 * 1024.0), 'f', 1));
}

QString colorsText(int n) { return n == 1 ? QObject::tr("1 couleur") : QObject::tr("%1 couleurs").arg(n); }

QString speedText(double kbps)
{
    if (kbps >= 1024) return QObject::tr("%1 Mbit/s").arg(QLocale().toString(kbps / 1024, 'g', 3));
    return QObject::tr("%1 Kbit/s").arg(QLocale().toString(kbps, 'g', 3));
}

// Image → calque d'un document, pour le rééchantillonnage du cœur
QImage resized(const QImage& image, int w, int h, img::Resample method)
{
    if (image.width() == w && image.height() == h) return image.convertToFormat(QImage::Format_RGBA8888);
    const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    img::Document d(rgba.width(), rgba.height());
    d.addLayer("image");
    d.layer(0).pixels.writeRect({0, 0, rgba.width(), rgba.height()}, rgba.constBits(), rgba.bytesPerLine());
    img::resizeDocument(d, w, h, method);
    QImage out(w, h, QImage::Format_RGBA8888_Premultiplied);
    out.fill(Qt::transparent);
    const img::Layer& l = d.layer(0);
    l.pixels.readRect({-l.x, -l.y, w, h}, out.bits(), out.bytesPerLine());
    return out.convertToFormat(QImage::Format_RGBA8888);
}

// Les informations gardées selon le choix Métadonnées
img::Document::FileInfo metadataOf(const img::Document::FileInfo& info, img::web::Metadata m)
{
    img::Document::FileInfo out;
    switch (m) {
    case img::web::Metadata::None: return out;
    case img::web::Metadata::All: return info;
    case img::web::Metadata::CopyrightAndContact:
        out.author = info.author;
        out.authorTitle = info.authorTitle;
        [[fallthrough]];
    case img::web::Metadata::Copyright:
        out.copyright = info.copyright;
        out.copyrightStatus = info.copyrightStatus;
        out.copyrightUrl = info.copyrightUrl;
        return out;
    }
    return out;
}

QByteArray bytesOf(const std::vector<uint8_t>& v) { return QByteArray(reinterpret_cast<const char*>(v.data()), static_cast<qsizetype>(v.size())); }

} // namespace

namespace saveweb {

// Table des couleurs : une case par couleur de la palette, les couleurs décalées marquées d'un losange blanc ;
// clic, Ctrl + clic et Maj + clic choisissent, double-clic décale la couleur
class ColorTableView : public QWidget {
public:
    explicit ColorTableView(SaveForWebDialog* dialog) : dialog_(dialog)
    {
        setObjectName(QStringLiteral("webColorTable"));
        setMinimumHeight(4 * kCell + 2);
        setFocusPolicy(Qt::ClickFocus);
    }
    void setColors(std::vector<img::Rgb8> colors)
    {
        if (colors != colors_) selection_.clear();
        colors_ = std::move(colors);
        updateGeometry();
        update();
    }
    std::vector<img::Rgb8> selectedColors() const
    {
        std::vector<img::Rgb8> out;
        for (int i : selection_)
            if (i < static_cast<int>(colors_.size())) out.push_back(colors_[static_cast<size_t>(i)]);
        return out;
    }
    void selectAll()
    {
        selection_.clear();
        for (int i = 0; i < static_cast<int>(colors_.size()); ++i) selection_.insert(i);
        update();
    }
    QSize sizeHint() const override { return {columns() * kCell + 2, rows() * kCell + 2}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override
    {
        const int c = std::max(1, (w - 2) / kCell);
        return std::max(4, (static_cast<int>(colors_.size()) + c - 1) / c) * kCell + 2;
    }

protected:
    static constexpr int kCell = 16;
    int columns() const { return std::max(1, (width() - 2) / kCell); }
    int rows() const { return std::max(4, (static_cast<int>(colors_.size()) + columns() - 1) / columns()); }
    int at(QPointF p) const
    {
        const int c = static_cast<int>(p.x() - 1) / kCell, r = static_cast<int>(p.y() - 1) / kCell;
        if (c < 0 || c >= columns() || r < 0) return -1;
        const int i = r * columns() + c;
        return i < static_cast<int>(colors_.size()) ? i : -1;
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), palette().color(QPalette::Base));
        const auto& shifted = dialog_->shifted();
        for (int i = 0; i < static_cast<int>(colors_.size()); ++i) {
            const img::Rgb8 c = colors_[static_cast<size_t>(i)];
            const QRect cell(1 + (i % columns()) * kCell, 1 + (i / columns()) * kCell, kCell - 1, kCell - 1);
            p.fillRect(cell, QColor(c[0], c[1], c[2]));
            if (std::any_of(shifted.begin(), shifted.end(), [&](const auto& s) { return s.second == c; })) {
                p.setPen(Qt::black);
                p.setBrush(Qt::white);
                const QPoint m = cell.bottomRight() - QPoint(4, 4);
                p.drawPolygon(QPolygon({m + QPoint(0, -3), m + QPoint(3, 0), m + QPoint(0, 3), m + QPoint(-3, 0)}));
            }
            if (selection_.count(i)) {
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(palette().color(QPalette::Highlight), 2));
                p.drawRect(cell.adjusted(1, 1, -1, -1));
            }
        }
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        const int i = at(e->position());
        if (i < 0) {
            selection_.clear();
        } else if (e->modifiers() & Qt::ShiftModifier && anchor_ >= 0) {
            for (int k = std::min(anchor_, i); k <= std::max(anchor_, i); ++k) selection_.insert(k);
        } else if (e->modifiers() & Qt::ControlModifier) {
            if (!selection_.erase(i)) selection_.insert(i);
            anchor_ = i;
        } else {
            selection_ = {i};
            anchor_ = i;
        }
        update();
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override
    {
        const int i = at(e->position());
        if (i < 0) return;
        const img::Rgb8 c = colors_[static_cast<size_t>(i)];
        const QColor picked = ColorPickerDialog::getColor(QColor(c[0], c[1], c[2]), this, QObject::tr("Choisir une couleur"));
        if (picked.isValid()) dialog_->shiftColors({c}, {static_cast<uint8_t>(picked.red()), static_cast<uint8_t>(picked.green()), static_cast<uint8_t>(picked.blue())});
    }

private:
    SaveForWebDialog* dialog_;
    std::vector<img::Rgb8> colors_;
    std::set<int> selection_;
    int anchor_ = -1;
};

} // namespace saveweb

// ------------------------------------------------------------------ boîte

// Le titre de la page est celui du document, quel que soit le nom de fichier tapé (PhotoCraft #28225)
static std::string webPageTitle(const Session* session)
{
    QString title = session->path().isEmpty() ? session->title() : QFileInfo(session->path()).completeBaseName();
    for (QChar& c : title)
        if (c.category() == QChar::Other_Control || QStringLiteral("<>:\"/\\|?*").contains(c)) c = QLatin1Char('_');
    title = title.trimmed();
    return (title.isEmpty() ? QCoreApplication::translate("SaveForWebDialog", "Sans titre") : title).toStdString();
}

SaveForWebDialog::SaveForWebDialog(QWidget* parent, Session* session) : QDialog(parent), session_(session)
{
    setWindowTitle(tr("Enregistrer pour le web (hérité)"));
    setObjectName(QStringLiteral("saveForWeb"));
    setSizeGripEnabled(true);
    original_ = session->render().convertToFormat(QImage::Format_RGBA8888);
    if (original_.isNull()) original_ = QImage(1, 1, QImage::Format_RGBA8888), original_.fill(Qt::transparent);
    base_ = session->path().isEmpty() ? session->title() : QFileInfo(session->path()).completeBaseName();
    width_ = original_.width();
    height_ = original_.height();

    // Réglages de la dernière fois (sauf la taille, propre à chaque document)
    QSettings st;
    st.beginGroup(QStringLiteral("saveForWeb"));
    settings_.format = static_cast<Format>(std::clamp(st.value(QStringLiteral("format"), int(settings_.format)).toInt(), 0, 5));
    settings_.table = static_cast<img::web::Table>(std::clamp(st.value(QStringLiteral("table"), int(settings_.table)).toInt(), 0, 6));
    settings_.colors = std::clamp(st.value(QStringLiteral("colors"), settings_.colors).toInt(), 2, 256);
    settings_.dither = static_cast<img::DitherKind>(std::clamp(st.value(QStringLiteral("dither"), int(settings_.dither)).toInt(), 0, 3));
    settings_.ditherAmount = std::clamp(st.value(QStringLiteral("ditherAmount"), settings_.ditherAmount).toInt(), 0, 100);
    settings_.transparency = st.value(QStringLiteral("transparency"), settings_.transparency).toBool();
    settings_.transparencyDither = static_cast<img::DitherKind>(std::clamp(st.value(QStringLiteral("transparencyDither"), 0).toInt(), 0, 3));
    settings_.transparencyAmount = std::clamp(st.value(QStringLiteral("transparencyAmount"), 100).toInt(), 0, 100);
    if (const QColor m(st.value(QStringLiteral("matte"), QStringLiteral("#ffffff")).toString()); m.isValid())
        settings_.matte = img::Rgb8{static_cast<uint8_t>(m.red()), static_cast<uint8_t>(m.green()), static_cast<uint8_t>(m.blue())};
    settings_.interlaced = st.value(QStringLiteral("interlaced"), false).toBool();
    settings_.webSnap = std::clamp(st.value(QStringLiteral("webSnap"), 0).toInt(), 0, 100);
    settings_.lossy = std::clamp(st.value(QStringLiteral("lossy"), 0).toInt(), 0, 100);
    settings_.quality = std::clamp(st.value(QStringLiteral("quality"), settings_.quality).toInt(), 0, 100);
    settings_.lossless = st.value(QStringLiteral("lossless"), false).toBool();
    settings_.progressive = st.value(QStringLiteral("progressive"), false).toBool();
    settings_.optimized = st.value(QStringLiteral("optimized"), true).toBool();
    settings_.embedIcc = st.value(QStringLiteral("embedIcc"), false).toBool();
    settings_.metadata = static_cast<img::web::Metadata>(std::clamp(st.value(QStringLiteral("metadata"), int(settings_.metadata)).toInt(), 0, 3));
    settings_.convertToSrgb = st.value(QStringLiteral("convertToSrgb"), true).toBool();
    view_ = static_cast<View>(std::clamp(st.value(QStringLiteral("view"), int(TwoUp)).toInt(), 0, 3));
    resample_ = std::clamp(st.value(QStringLiteral("resample"), 2).toInt(), 0, 4);
    html_ = st.value(QStringLiteral("html"), false).toBool();
    slices_ = std::clamp(st.value(QStringLiteral("slices"), 0).toInt(), 0, 1); // Tranches sélectionnées : propres au document
    st.endGroup();

    auto* main = new QHBoxLayout(this);
    // À gauche : onglets, aperçus, zoom
    auto* left = new QVBoxLayout;
    tabs_ = new QTabBar;
    tabs_->setObjectName(QStringLiteral("webTabs"));
    for (const QString& t : {tr("Original"), tr("Optimisé"), tr("2 vignettes"), tr("4 vignettes")}) tabs_->addTab(t);
    view_ = static_cast<View>(std::clamp(QSettings().value(QStringLiteral("saveForWeb/view"), int(TwoUp)).toInt(), int(Original), int(FourUp)));
    tabs_->setCurrentIndex(view_);
    connect(tabs_, &QTabBar::currentChanged, this, [this](int i) {
        QSettings().setValue(QStringLiteral("saveForWeb/view"), i); // la boîte se rouvre sur cet onglet (PhotoCraft #9174)
        setView(static_cast<View>(i));
    });
    left->addWidget(tabs_);
    paneArea_ = new QWidget;
    paneArea_->setMinimumSize(480, 400);
    auto* grid = new QGridLayout(paneArea_);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(4);
    for (int i = 0; i < 4; ++i) {
        auto* p = new exportui::Pane(viewState_, [this] { viewChanged(); }, [this, i] { selectPane(i); });
        p->setObjectName(QStringLiteral("webPane%1").arg(i));
        panes_[static_cast<size_t>(i)] = p;
    }
    left->addWidget(paneArea_, 1);
    // Zoom, vitesse, aperçu dans le navigateur
    auto* bar = new QHBoxLayout;
    auto* fit = new QPushButton(tr("Ajuster"));
    connect(fit, &QPushButton::clicked, this, [this] {
        viewState_.fit = true;
        viewChanged();
    });
    bar->addWidget(fit);
    zoom_ = new QComboBox;
    zoom_->setObjectName(QStringLiteral("webZoom"));
    for (double z : exportui::kZooms) zoom_->addItem(QStringLiteral("%1 %").arg(QLocale().toString(z * 100, 'g', 4)), z);
    connect(zoom_, &QComboBox::activated, this, [this](int i) {
        const QSize out(width_, height_);
        if (viewState_.fit) viewState_.cx = out.width() / 2.0, viewState_.cy = out.height() / 2.0;
        viewState_.fit = false;
        viewState_.zoom = zoom_->itemData(i).toDouble();
        viewChanged();
    });
    bar->addWidget(zoom_);
    auto* actual = new QPushButton(tr("100 %"));
    connect(actual, &QPushButton::clicked, this, [this] {
        if (viewState_.fit) viewState_.cx = width_ / 2.0, viewState_.cy = height_ / 2.0;
        viewState_.fit = false;
        viewState_.zoom = 1;
        viewChanged();
    });
    bar->addWidget(actual);
    bar->addStretch();
    bar->addWidget(new QLabel(tr("Téléchargement :")));
    speedBox_ = new QComboBox;
    speedBox_->setObjectName(QStringLiteral("webSpeed"));
    for (double s : kSpeeds) speedBox_->addItem(speedText(s), s);
    speedBox_->setCurrentIndex(1);
    connect(speedBox_, &QComboBox::currentIndexChanged, this, [this] {
        speed_ = speedBox_->currentData().toDouble();
        refresh();
    });
    bar->addWidget(speedBox_);
    auto* browser = new QPushButton(tr("Aperçu dans le navigateur"));
    browser->setObjectName(QStringLiteral("webBrowser"));
    connect(browser, &QPushButton::clicked, this, &SaveForWebDialog::previewInBrowser);
    bar->addWidget(browser);
    left->addLayout(bar);
    // Un document animé (deux images de montage ou plus) : la lecture dans les aperçus (PhotoCraft)
    current_ = original_;
    if (const auto& timeline = session_->doc().timeline; timeline && timeline->duration > 1) {
        frame_ = timeline->current;
        auto* row = new QHBoxLayout;
        framePlay_ = new QToolButton;
        framePlay_->setObjectName(QStringLiteral("webFramePlay"));
        framePlay_->setCheckable(true);
        framePlay_->setIcon(icons::get(QStringLiteral("play")));
        framePlay_->setToolTip(tr("Lire l'animation"));
        framePlay_->setAccessibleName(framePlay_->toolTip());
        frameLabel_ = new QLabel(tr("%1 / %2").arg(frame_ + 1).arg(timeline->duration));
        frameLabel_->setObjectName(QStringLiteral("webFrame"));
        row->addWidget(framePlay_);
        row->addWidget(frameLabel_);
        row->addStretch();
        left->addLayout(row);
        frameTimer_ = new QTimer(this);
        frameTimer_->setInterval(std::clamp(static_cast<int>(std::lround(1000.0 / static_cast<double>(timeline->fps))), 1, 1'000'000));
        connect(frameTimer_, &QTimer::timeout, this, &SaveForWebDialog::advanceFrame);
        connect(framePlay_, &QToolButton::toggled, this, [this](bool on) {
            framePlay_->setIcon(icons::get(on ? QStringLiteral("pause") : QStringLiteral("play")));
            on ? frameTimer_->start() : frameTimer_->stop();
        });
    }
    left->addWidget(new QLabel(tr("Glisser pour défiler · Ctrl + molette pour zoomer · Double-clic pour ajuster")));
    main->addLayout(left, 3);

    // À droite : paramètres, puis boutons
    auto* right = new QVBoxLayout;
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* column = new QWidget;
    buildSettings(column);
    scroll->setWidget(column);
    scroll->setMinimumWidth(column->minimumSizeHint().width() + 24); // la table des couleurs suit la largeur
    right->addWidget(scroll, 1);
    auto* buttons = new QDialogButtonBox;
    QPushButton* save = buttons->addButton(tr("Enregistrer…"), QDialogButtonBox::AcceptRole);
    save->setObjectName(QStringLiteral("webSave"));
    save->setDefault(true);
    QPushButton* cancel = buttons->addButton(QDialogButtonBox::Cancel);
    cancel->setText(tr("Annuler"));
    QPushButton* done = buttons->addButton(tr("Terminé"), QDialogButtonBox::ActionRole);
    done->setObjectName(QStringLiteral("webDone"));
    connect(save, &QPushButton::clicked, this, &SaveForWebDialog::saveClicked);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(done, &QPushButton::clicked, this, [this] {
        remember();
        QDialog::done(QDialog::Rejected); // Terminé : réglages gardés, rien d'écrit
    });
    right->addWidget(buttons);
    main->addLayout(right, 2);

    resize(1080, 760);
    syncControls();
    layoutPanes();
    refresh();
}

SaveForWebDialog::~SaveForWebDialog() = default;

void SaveForWebDialog::buildSettings(QWidget* column)
{
    auto* v = new QVBoxLayout(column);
    // Paramètre prédéfini, et le menu de l'optimisation
    auto* presetRow = new QHBoxLayout;
    preset_ = new QComboBox;
    preset_->setObjectName(QStringLiteral("webPreset"));
    preset_->addItem(tr("[Sans nom]"));
    // Noms de la version française de Photoshop ; la donnée garde le nom de PhotoCraft
    const QHash<QString, QString> names{{QStringLiteral("GIF 128 Dithered"), tr("GIF 128 avec simulation")},
                                        {QStringLiteral("GIF 128 No Dither"), tr("GIF 128 sans simulation")},
                                        {QStringLiteral("GIF 32 Dithered"), tr("GIF 32 avec simulation")},
                                        {QStringLiteral("GIF 32 No Dither"), tr("GIF 32 sans simulation")},
                                        {QStringLiteral("GIF 64 Dithered"), tr("GIF 64 avec simulation")},
                                        {QStringLiteral("GIF 64 No Dither"), tr("GIF 64 sans simulation")},
                                        {QStringLiteral("GIF Restrictive"), tr("GIF restrictif")},
                                        {QStringLiteral("JPEG High"), tr("JPEG élevée")},
                                        {QStringLiteral("JPEG Low"), tr("JPEG faible")},
                                        {QStringLiteral("JPEG Medium"), tr("JPEG moyenne")},
                                        {QStringLiteral("PNG-24"), tr("PNG-24")},
                                        {QStringLiteral("PNG-8 128 Dithered"), tr("PNG-8 128 avec simulation")}};
    for (const std::string& n : img::web::presetNames()) {
        const QString key = QString::fromStdString(n);
        preset_->addItem(names.value(key, key), key);
    }
    connect(preset_, &QComboBox::activated, this, [this](int i) {
        if (i <= 0) return;
        if (const auto p = img::web::preset(preset_->itemData(i).toString().toStdString())) {
            Settings s = *p;
            // Ce qui tient au document reste : conversion, métadonnées
            s.convertToSrgb = settings_.convertToSrgb;
            s.metadata = settings_.metadata;
            setSettings(s);
            preset_->setCurrentIndex(i);
        }
    });
    presetRow->addWidget(new QLabel(tr("Paramètre prédéfini :")));
    presetRow->addWidget(preset_, 1);
    auto* presetMenu = new QToolButton;
    presetMenu->setIcon(icons::get(QStringLiteral("ellipsis")));
    presetMenu->setPopupMode(QToolButton::InstantPopup);
    presetMenu->setAutoRaise(true);
    auto* pm = new QMenu(presetMenu);
    pm->addAction(tr("Optimiser selon la taille du fichier…"))->setEnabled(false); // pas fait (PhotoCraft non plus)
    presetMenu->setMenu(pm);
    presetRow->addWidget(presetMenu);
    v->addLayout(presetRow);

    auto* formatForm = new QFormLayout;
    format_ = new QComboBox;
    format_->setObjectName(QStringLiteral("webFormat"));
    // L'ordre du menu est indépendant des valeurs enregistrées avec les réglages (PhotoCraft #26480).
    for (Format f : {Format::Gif, Format::Jpeg, Format::Png8, Format::Png24, Format::Wbmp, Format::Webp})
        format_->addItem(formatName(f), static_cast<int>(f));
    formatForm->addRow(tr("Format :"), format_);
    v->addLayout(formatForm);

    formatPages_ = new QStackedWidget;
    // GIF et PNG-8
    {
        auto* page = new QWidget;
        auto* f = new QFormLayout(page);
        f->setContentsMargins(0, 0, 0, 0);
        table_ = new QComboBox;
        table_->setObjectName(QStringLiteral("webTable"));
        table_->addItems({tr("Perceptive"), tr("Sélective"), tr("Adaptative"), tr("Restrictive (Web)"), tr("Exacte"), tr("Noir et blanc"), tr("Niveaux de gris")});
        f->addRow(tr("Table des couleurs :"), table_);
        colors_ = new QSpinBox;
        colors_->setObjectName(QStringLiteral("webColors"));
        colors_->setRange(2, 256);
        f->addRow(tr("Couleurs :"), colors_);
        dither_ = new QComboBox;
        dither_->setObjectName(QStringLiteral("webDither"));
        dither_->addItems({tr("Sans simulation"), tr("Diffusion"), tr("Motif"), tr("Bruit")});
        f->addRow(tr("Simulation :"), dither_);
        amount_ = new QSpinBox;
        amount_->setRange(0, 100);
        amount_->setSuffix(QStringLiteral(" %"));
        f->addRow(tr("Quantité :"), amount_);
        transparency_ = new QCheckBox(tr("Transparence"));
        transparency_->setObjectName(QStringLiteral("webTransparency"));
        f->addRow(transparency_);
        trRows_ = new QWidget;
        auto* tf = new QFormLayout(trRows_);
        tf->setContentsMargins(0, 0, 0, 0);
        trDither_ = new QComboBox;
        trDither_->addItems({tr("Sans simulation de transparence"), tr("Diffusion"), tr("Motif"), tr("Bruit")});
        tf->addRow(tr("Simulation de transparence :"), trDither_);
        trAmountRow_ = new QWidget;
        trAmount_ = new QSpinBox(trAmountRow_);
        trAmount_->setRange(0, 100);
        trAmount_->setSuffix(QStringLiteral(" %"));
        tf->addRow(tr("Quantité :"), trAmount_);
        f->addRow(trRows_);
        interlaced_ = new QCheckBox(tr("Entrelacé"));
        f->addRow(interlaced_);
        webSnap_ = new QSpinBox;
        webSnap_->setRange(0, 100);
        webSnap_->setSuffix(QStringLiteral(" %"));
        f->addRow(tr("Accrochage Web :"), webSnap_);
        lossy_ = new QSpinBox;
        lossy_->setRange(0, 100);
        lossy_->setObjectName(QStringLiteral("webLossy"));
        f->addRow(tr("Perte :"), lossy_);
        formatPages_->addWidget(page);
    }
    // PNG-24
    {
        auto* page = new QWidget;
        auto* f = new QVBoxLayout(page);
        f->setContentsMargins(0, 0, 0, 0);
        pngTransparency_ = new QCheckBox(tr("Transparence"));
        pngInterlaced_ = new QCheckBox(tr("Entrelacé"));
        f->addWidget(pngTransparency_);
        f->addWidget(pngInterlaced_);
        formatPages_->addWidget(page);
    }
    // JPEG
    {
        auto* page = new QWidget;
        auto* f = new QFormLayout(page);
        f->setContentsMargins(0, 0, 0, 0);
        quality_ = new QSpinBox;
        quality_->setObjectName(QStringLiteral("webQuality"));
        quality_->setRange(0, 100);
        f->addRow(tr("Qualité :"), quality_);
        progressive_ = new QCheckBox(tr("Progressif"));
        optimizedBox_ = new QCheckBox(tr("Optimisé"));
        embedJpeg_ = new QCheckBox(tr("Incorporer le profil colorimétrique"));
        f->addRow(progressive_);
        f->addRow(optimizedBox_);
        f->addRow(embedJpeg_);
        formatPages_->addWidget(page);
    }
    // WebP
    {
        auto* page = new QWidget;
        auto* f = new QFormLayout(page);
        f->setContentsMargins(0, 0, 0, 0);
        lossless_ = new QCheckBox(tr("Sans perte"));
        f->addRow(lossless_);
        webpQuality_ = new QSpinBox;
        webpQuality_->setRange(0, 100);
        f->addRow(tr("Qualité :"), webpQuality_);
        webpTransparency_ = new QCheckBox(tr("Transparence"));
        embedWebp_ = new QCheckBox(tr("Incorporer le profil colorimétrique"));
        f->addRow(webpTransparency_);
        f->addRow(embedWebp_);
        formatPages_->addWidget(page);
    }
    // WBMP : la simulation seulement, sans Bruit
    {
        auto* page = new QWidget;
        auto* f = new QFormLayout(page);
        f->setContentsMargins(0, 0, 0, 0);
        wbmpDither_ = new QComboBox;
        wbmpDither_->addItems({tr("Sans simulation"), tr("Diffusion"), tr("Motif")});
        f->addRow(tr("Simulation :"), wbmpDither_);
        formatPages_->addWidget(page);
    }
    v->addWidget(formatPages_);

    // Table des couleurs
    tableSection_ = new QGroupBox(tr("Table des couleurs"));
    {
        auto* t = new QVBoxLayout(tableSection_);
        tableView_ = new saveweb::ColorTableView(this);
        t->addWidget(tableView_);
        auto* row = new QHBoxLayout;
        tableCount_ = new QLabel;
        tableCount_->setObjectName(QStringLiteral("webTableCount"));
        row->addWidget(tableCount_);
        row->addStretch();
        const auto tool = [&](const char* icon, const QString& tip, bool on) {
            auto* b = new QToolButton;
            b->setIcon(icons::get(QString::fromLatin1(icon)));
            b->setToolTip(tip);
            b->setAutoRaise(true);
            b->setEnabled(on);
            row->addWidget(b);
            return b;
        };
        QToolButton* web = tool("box", tr("Passer à la palette Web"), true);
        connect(web, &QToolButton::clicked, this, [this] { shiftToWeb(tableView_->selectedColors()); });
        tool("lock", tr("Verrouiller les couleurs"), false);
        tool("square-dashed", tr("Rendre les couleurs transparentes"), false);
        tool("trash-2", tr("Supprimer la couleur"), false);
        auto* menuButton = tool("ellipsis", tr("Menu de la table des couleurs"), true);
        menuButton->setPopupMode(QToolButton::InstantPopup);
        auto* menu = new QMenu(menuButton);
        menu->addAction(tr("Sélectionner toutes les couleurs"), this, [this] { tableView_->selectAll(); });
        menu->addAction(tr("Annuler le décalage de toutes les couleurs"), this, &SaveForWebDialog::unshiftAll);
        menu->addSeparator();
        for (const QString& o : {tr("Ordre : non trié"), tr("Ordre : teinte"), tr("Ordre : luminance"), tr("Ordre : popularité")}) menu->addAction(o)->setEnabled(false);
        menuButton->setMenu(menu);
        t->addLayout(row);
    }
    v->addWidget(tableSection_);

    // Cache, sRVB, métadonnées, tranches
    auto* out = new QFormLayout;
    outputForm_ = out;
    matteRow_ = new QWidget;
    {
        auto* h = new QHBoxLayout(matteRow_);
        h->setContentsMargins(0, 0, 0, 0);
        matte_ = new QToolButton;
        matte_->setObjectName(QStringLiteral("webMatte"));
        matte_->setFixedSize(40, 22);
        connect(matte_, &QToolButton::clicked, this, [this] {
            const img::Rgb8 m = settings_.matte.value_or(img::Rgb8{255, 255, 255});
            // Le cache suit le sélecteur ouvert ; Annuler rend celui d'avant et les couleurs modifiées (PhotoCraft #8725)
            const QColor start(m[0], m[1], m[2]);
            const auto show = [this, start, matte = settings_.matte, shifted = shifted_](const QColor& picked) {
                settings_.matte = picked == start ? matte : img::Rgb8{static_cast<uint8_t>(picked.red()), static_cast<uint8_t>(picked.green()), static_cast<uint8_t>(picked.blue())};
                syncControls();
                settingsChanged(true);
                if (picked == start) shifted_ = shifted, refresh();
            };
            const QColor c = ColorPickerDialog::getColor(start, this, tr("Choisir la couleur du cache"), show);
            if (!c.isValid()) return;
            settings_.matte = img::Rgb8{static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue())};
            syncControls();
            settingsChanged(true);
        });
        h->addWidget(matte_);
        h->addStretch();
    }
    out->addRow(tr("Cache :"), matteRow_);
    srgb_ = new QCheckBox(tr("Convertir en sRVB"));
    srgb_->setObjectName(QStringLiteral("webSrgb"));
    out->addRow(srgb_);
    metadata_ = new QComboBox;
    metadata_->addItems({tr("Sans"), tr("Copyright"), tr("Copyright et coordonnées"), tr("Toutes")});
    out->addRow(tr("Métadonnées :"), metadata_);
    v->addLayout(out);
    slicesRows_ = new QWidget;
    {
        auto* f = new QFormLayout(slicesRows_);
        f->setContentsMargins(0, 0, 0, 0);
        slicesBox_ = new QComboBox;
        slicesBox_->setObjectName(QStringLiteral("webSlices"));
        slicesBox_->addItems({tr("Toutes les tranches"), tr("Toutes les tranches utilisateur"), tr("Tranches sélectionnées")});
        f->addRow(tr("Tranches :"), slicesBox_);
        htmlBox_ = new QCheckBox(tr("Enregistrer le HTML et les images"));
        htmlBox_->setObjectName(QStringLiteral("webHtml"));
        f->addRow(htmlBox_);
        connect(slicesBox_, &QComboBox::currentIndexChanged, this, [this](int i) { slices_ = i; });
        connect(htmlBox_, &QCheckBox::toggled, this, [this](bool on) { html_ = on; });
    }
    slicesRows_->setVisible(!session_->doc().slices.empty());
    v->addWidget(slicesRows_);

    // Taille de l'image
    auto* size = new QGroupBox(tr("Taille de l'image"));
    {
        auto* f = new QFormLayout(size);
        widthBox_ = new QSpinBox;
        widthBox_->setObjectName(QStringLiteral("webWidth"));
        widthBox_->setRange(1, 300000);
        widthBox_->setSuffix(tr(" px"));
        heightBox_ = new QSpinBox;
        heightBox_->setObjectName(QStringLiteral("webHeight"));
        heightBox_->setRange(1, 300000);
        heightBox_->setSuffix(tr(" px"));
        percent_ = new QDoubleSpinBox;
        percent_->setObjectName(QStringLiteral("webPercent"));
        percent_->setRange(0.01, 1000);
        percent_->setDecimals(2);
        percent_->setSuffix(QStringLiteral(" %"));
        link_ = new QCheckBox(tr("Conserver les proportions"));
        link_->setChecked(true);
        resampleBox_ = new QComboBox;
        resampleBox_->addItems({tr("Au plus proche"), tr("Bilinéaire"), tr("Bicubique"), tr("Bicubique plus lisse"), tr("Bicubique plus net")});
        f->addRow(tr("L :"), widthBox_);
        f->addRow(tr("H :"), heightBox_);
        f->addRow(link_);
        f->addRow(tr("Pourcentage :"), percent_);
        f->addRow(tr("Qualité :"), resampleBox_);
        connect(widthBox_, &QSpinBox::valueChanged, this, [this] { sizeEdited(0); });
        connect(heightBox_, &QSpinBox::valueChanged, this, [this] { sizeEdited(1); });
        connect(percent_, &QDoubleSpinBox::valueChanged, this, [this] { sizeEdited(2); });
        connect(resampleBox_, &QComboBox::currentIndexChanged, this, [this](int i) {
            if (syncing_) return;
            resample_ = i;
            refresh();
        });
    }
    v->addWidget(size);
    v->addStretch();

    // Toute commande de réglage relit les réglages
    for (QComboBox* c : {format_, table_, dither_, trDither_, metadata_, wbmpDither_})
        connect(c, &QComboBox::currentIndexChanged, this, [this] { readControls(); });
    for (QSpinBox* s : {colors_, amount_, trAmount_, webSnap_, lossy_, quality_, webpQuality_}) connect(s, &QSpinBox::valueChanged, this, [this] { readControls(); });
    for (QCheckBox* c : {transparency_, interlaced_, progressive_, optimizedBox_, embedJpeg_, lossless_, webpTransparency_, embedWebp_, pngTransparency_,
                         pngInterlaced_, srgb_})
        connect(c, &QCheckBox::toggled, this, [this] { readControls(); });
}

void SaveForWebDialog::syncControls()
{
    syncing_ = true;
    const Settings& s = settings_;
    format_->setCurrentIndex(format_->findData(static_cast<int>(s.format)));
    const bool idx = img::web::indexed(s.format);
    formatPages_->setCurrentIndex(idx ? 0 : s.format == Format::Png24 ? 1 : s.format == Format::Jpeg ? 2 : s.format == Format::Webp ? 3 : 4);
    table_->setCurrentIndex(static_cast<int>(s.table));
    colors_->setValue(s.colors);
    dither_->setCurrentIndex(static_cast<int>(s.dither));
    wbmpDither_->setCurrentIndex(s.dither == img::DitherKind::Noise ? 1 : static_cast<int>(s.dither));
    amount_->setValue(s.ditherAmount);
    amount_->setEnabled(s.dither == img::DitherKind::Diffusion);
    transparency_->setChecked(s.transparency);
    trRows_->setVisible(s.transparency);
    trDither_->setCurrentIndex(static_cast<int>(s.transparencyDither));
    trAmount_->setValue(s.transparencyAmount);
    trAmount_->setEnabled(s.transparencyDither == img::DitherKind::Diffusion);
    interlaced_->setChecked(s.interlaced);
    pngInterlaced_->setChecked(s.interlaced);
    pngTransparency_->setChecked(s.transparency);
    webpTransparency_->setChecked(s.transparency);
    webSnap_->setValue(s.webSnap);
    lossy_->setValue(s.lossy);
    lossy_->setVisible(s.format == Format::Gif);
    if (QWidget* label = static_cast<QFormLayout*>(lossy_->parentWidget()->layout())->labelForField(lossy_)) label->setVisible(s.format == Format::Gif);
    quality_->setValue(s.quality);
    webpQuality_->setValue(s.quality);
    webpQuality_->setEnabled(!s.lossless);
    progressive_->setChecked(s.progressive);
    optimizedBox_->setChecked(s.optimized);
    embedJpeg_->setChecked(s.embedIcc);
    embedWebp_->setChecked(s.embedIcc);
    lossless_->setChecked(s.lossless);
    tableSection_->setVisible(idx);
    // Cache : sauf PNG-24 et WebP transparents (règle de PhotoCraft, has_matte)
    outputForm_->setRowVisible(matteRow_, !(s.format == Format::Png24 || s.format == Format::Webp) || !s.transparency);
    const img::Rgb8 m = s.matte.value_or(img::Rgb8{255, 255, 255});
    QPixmap swatch(32, 16);
    swatch.fill(QColor(m[0], m[1], m[2]));
    matte_->setIcon(swatch);
    matte_->setIconSize(swatch.size());
    matte_->setToolTip(QColor(m[0], m[1], m[2]).name());
    srgb_->setChecked(s.convertToSrgb);
    metadata_->setCurrentIndex(static_cast<int>(s.metadata));
    widthBox_->setValue(width_);
    heightBox_->setValue(height_);
    percent_->setValue(100.0 * width_ / std::max(1, original_.width()));
    resampleBox_->setCurrentIndex(resample_);
    slicesBox_->setCurrentIndex(slices_);
    slicesBox_->setItemData(2, session_->selectedSlices().empty() ? QVariant(0) : QVariant(), Qt::UserRole - 1); // sans tranche choisie : grisée
    htmlBox_->setChecked(html_);
    // Le nom du paramètre prédéfini qui correspond, sinon [Sans nom]
    int presetIndex = 0;
    for (int i = 1; i < preset_->count(); ++i) {
        auto p = img::web::preset(preset_->itemData(i).toString().toStdString());
        if (!p) continue;
        p->convertToSrgb = s.convertToSrgb, p->metadata = s.metadata;
        if (*p == s) presetIndex = i;
    }
    preset_->setCurrentIndex(presetIndex);
    syncing_ = false;
}

void SaveForWebDialog::readControls()
{
    if (syncing_) return;
    const Settings before = settings_;
    Settings& s = settings_;
    s.format = static_cast<Format>(format_->currentData().toInt());
    // Les cases d'une page ne valent que pour leur format ; la transparence et l'entrelacement sont communs
    QObject* from = sender();
    s.table = static_cast<img::web::Table>(table_->currentIndex());
    s.colors = colors_->value();
    if (from == wbmpDither_) s.dither = static_cast<img::DitherKind>(wbmpDither_->currentIndex());
    else if (from == dither_) s.dither = static_cast<img::DitherKind>(dither_->currentIndex());
    s.ditherAmount = amount_->value();
    if (from == transparency_) s.transparency = transparency_->isChecked();
    if (from == pngTransparency_) s.transparency = pngTransparency_->isChecked();
    if (from == webpTransparency_) s.transparency = webpTransparency_->isChecked();
    s.transparencyDither = static_cast<img::DitherKind>(trDither_->currentIndex());
    s.transparencyAmount = trAmount_->value();
    if (from == interlaced_) s.interlaced = interlaced_->isChecked();
    if (from == pngInterlaced_) s.interlaced = pngInterlaced_->isChecked();
    s.webSnap = webSnap_->value();
    s.lossy = lossy_->value();
    if (from == quality_) s.quality = quality_->value();
    if (from == webpQuality_) s.quality = webpQuality_->value();
    s.progressive = progressive_->isChecked();
    s.optimized = optimizedBox_->isChecked();
    if (from == embedJpeg_) s.embedIcc = embedJpeg_->isChecked();
    if (from == embedWebp_) s.embedIcc = embedWebp_->isChecked();
    s.lossless = lossless_->isChecked();
    s.convertToSrgb = srgb_->isChecked();
    s.metadata = static_cast<img::web::Metadata>(metadata_->currentIndex());
    if (s == before) return;
    // Un changement de la réduction de la palette efface les couleurs décalées
    const bool reduction = s.format != before.format || s.table != before.table || s.colors != before.colors;
    syncControls();
    settingsChanged(reduction);
}

void SaveForWebDialog::setSettings(const Settings& s)
{
    const bool reduction = s.format != settings_.format || s.table != settings_.table || s.colors != settings_.colors;
    settings_ = s;
    syncControls();
    settingsChanged(reduction);
}

void SaveForWebDialog::settingsChanged(bool reduction)
{
    if (reduction) shifted_.clear();
    refresh();
}

void SaveForWebDialog::setView(View v)
{
    view_ = v;
    if (tabs_->currentIndex() != v) tabs_->setCurrentIndex(v);
    if (v == Original) selectedPane_ = 0;
    else if (selectedPane_ == 0 || (v != FourUp && selectedPane_ > 1)) selectedPane_ = 1;
    layoutPanes();
    refresh();
}

void SaveForWebDialog::layoutPanes()
{
    auto* grid = static_cast<QGridLayout*>(paneArea_->layout());
    for (exportui::Pane* p : panes_) {
        grid->removeWidget(p);
        p->hide();
    }
    std::vector<int> shown;
    switch (view_) {
    case Original: shown = {0}; break;
    case Optimized: shown = {1}; break;
    case TwoUp: shown = {0, 1}; break;
    case FourUp: shown = {0, 1, 2, 3}; break;
    }
    // Deux aperçus côte à côte si l'image est plus haute que large, l'un sous l'autre sinon (Photoshop)
    const bool wide = original_.width() > original_.height();
    for (size_t k = 0; k < shown.size(); ++k) {
        exportui::Pane* p = panes_[static_cast<size_t>(shown[k])];
        const int r = view_ == FourUp ? static_cast<int>(k) / 2 : view_ == TwoUp && wide ? static_cast<int>(k) : 0;
        const int c = view_ == FourUp ? static_cast<int>(k) % 2 : view_ == TwoUp && !wide ? static_cast<int>(k) : 0;
        grid->addWidget(p, r, c);
        p->show();
        p->setSelected(shown.size() > 1 && shown[k] == selectedPane_);
    }
}

void SaveForWebDialog::selectPane(int pane)
{
    selectedPane_ = pane;
    for (int i = 0; i < 4; ++i) panes_[static_cast<size_t>(i)]->setSelected(view_ != Original && view_ != Optimized && i == pane);
    // Les réglages montrés sont ceux de l'aperçu choisi : une variante de 4 vignettes devient les réglages
    if (pane >= 2) {
        const Settings s = paneSettings(pane);
        selectedPane_ = 1;
        setSettings(s);
        selectPane(1);
        return;
    }
    tableView_->setColors(shownTable());
    tableCount_->setText(colorsText(static_cast<int>(shownTable().size())));
}

void SaveForWebDialog::viewChanged()
{
    if (!viewState_.fit) {
        int best = 0;
        for (int i = 0; i < zoom_->count(); ++i)
            if (std::abs(zoom_->itemData(i).toDouble() - viewState_.zoom) < std::abs(zoom_->itemData(best).toDouble() - viewState_.zoom)) best = i;
        zoom_->setCurrentIndex(best);
    }
    for (exportui::Pane* p : panes_) p->update();
}

std::array<Settings, 2> SaveForWebDialog::fourUpVariants(const Settings& s)
{
    std::array<Settings, 2> out{s, s};
    for (int k = 0; k < 2; ++k) {
        const int divisor = k == 0 ? 2 : 4;
        Settings& v = out[static_cast<size_t>(k)];
        if (s.format == Format::Jpeg || (s.format == Format::Webp && !s.lossless)) {
            v.quality = std::max(1, static_cast<int>(std::lround(double(s.quality) / divisor)));
        } else if (img::web::indexed(s.format)) {
            v.colors = std::max(2, static_cast<int>(std::lround(double(s.colors) / divisor)));
        } else {
            v.format = divisor == 2 ? Format::Png8 : Format::Gif;
            v.colors = 256 / divisor;
        }
    }
    return out;
}

int SaveForWebDialog::downloadSeconds(qint64 bytes, double kbps) { return static_cast<int>(std::ceil(double(bytes) * 8.0 / (kbps * 1000.0))); }

Settings SaveForWebDialog::paneSettings(int pane) const
{
    if (pane <= 1) return settings_;
    return fourUpVariants(settings_)[static_cast<size_t>(pane - 2)];
}

void SaveForWebDialog::sizeEdited(int which)
{
    if (syncing_) return;
    const int w0 = original_.width(), h0 = original_.height();
    int w = widthBox_->value(), h = heightBox_->value();
    if (which == 2) {
        const double k = percent_->value() / 100;
        w = std::max(1, static_cast<int>(std::lround(w0 * k)));
        h = std::max(1, static_cast<int>(std::lround(h0 * k)));
    } else if (link_->isChecked()) {
        if (which == 0) h = std::max(1, static_cast<int>(std::lround(double(h0) * w / w0)));
        else w = std::max(1, static_cast<int>(std::lround(double(w0) * h / h0)));
    }
    setOutputSize(w, h);
}

void SaveForWebDialog::setOutputSize(int w, int h)
{
    width_ = std::max(1, w);
    height_ = std::max(1, h);
    syncing_ = true;
    widthBox_->setValue(width_);
    heightBox_->setValue(height_);
    percent_->setValue(100.0 * width_ / std::max(1, original_.width()));
    syncing_ = false;
    refresh();
}

// L'image à la taille de sortie (proxy : 2048 pixels au plus sur le grand côté), convertie en sRVB si demandé
QImage SaveForWebDialog::source(bool proxy, double* ratio) const
{
    const double k = proxy ? std::min(1.0, double(kProxy) / std::max(width_, height_)) : 1.0;
    const int w = std::max(1, static_cast<int>(std::lround(width_ * k))), h = std::max(1, static_cast<int>(std::lround(height_ * k)));
    if (ratio) *ratio = double(width_) * height_ / (double(w) * h);
    QImage image = resized(original_, w, h, kResamples[resample_]);
    return image;
}

SaveForWebDialog::Encoded SaveForWebDialog::encode(const Settings& s, bool proxy) const { return encodeImage(source(proxy), s); }

SaveForWebDialog::Encoded SaveForWebDialog::encodeImage(QImage image, const Settings& s) const { return encodeWebImage(std::move(image), s, session_->doc(), shifted_); }

WebEncoded encodeWebImage(QImage image, const img::web::Settings& s, const img::Document& doc, const std::vector<std::pair<img::Rgb8, img::Rgb8>>& shifted_)
{
    using Format = img::web::Format;
    WebEncoded e;
    const img::IccProfilePtr shown = imageio::shownProfile(doc);
    img::IccProfilePtr profile = shown;
    if (s.convertToSrgb && profile) {
        imageio::convertToSrgb(image, profile);
        profile = nullptr;
    }
    image = image.convertToFormat(QImage::Format_RGBA8888);
    const int w = image.width(), h = image.height();
    const std::vector<img::RgbaF> px = imageio::rgbaFloats(image);
    const img::Rgb8 m8 = s.matte.value_or(img::Rgb8{255, 255, 255});
    const auto over = [&](const img::RgbaF& p, int k) { return static_cast<uint8_t>(std::lround(std::clamp(p[static_cast<size_t>(k)] * p[3] + m8[static_cast<size_t>(k)] / 255.f * (1 - p[3]), 0.f, 1.f) * 255)); };
    const img::Document::FileInfo info = metadataOf(doc.info, s.metadata);
    // « Toutes » : le paquet entier du document (PhotoCraft, web_xmp)
    const QByteArray xmp = s.metadata == img::web::Metadata::All ? QByteArray::fromStdString(img::documentXmp(doc)) : info.empty() ? QByteArray() : fileInfoXmp(info).toUtf8();
    const QByteArray exif = s.metadata == img::web::Metadata::All ? documentExif(doc, w, h, s.format == Format::Webp) : QByteArray(); // et l'EXIF de la photo (PhotoCraft #7436)
    const img::IccProfilePtr embedded = s.embedIcc ? (profile ? profile : img::IccProfile::builtin("srgb")) : nullptr;
    img::web::PngExtras extras;
    extras.dpi = doc.resolution;
    extras.xmp = xmp.toStdString();
    extras.exif.assign(exif.begin(), exif.end());
    if (embedded) extras.icc = embedded->bytes();
    switch (s.format) {
    case Format::Png24: {
        const bool alpha = s.transparency && std::any_of(px.begin(), px.end(), [](const img::RgbaF& p) { return p[3] < 1; });
        const int k = alpha ? 4 : 3;
        std::vector<uint8_t> data;
        data.reserve(px.size() * static_cast<size_t>(k));
        e.look = QImage(w, h, QImage::Format_RGBA8888);
        for (size_t i = 0; i < px.size(); ++i) {
            uint8_t c[4];
            for (int q = 0; q < 3; ++q) c[q] = alpha ? static_cast<uint8_t>(std::lround(px[i][static_cast<size_t>(q)] * 255)) : over(px[i], q);
            c[3] = alpha ? static_cast<uint8_t>(std::lround(px[i][3] * 255)) : 255;
            data.insert(data.end(), c, c + k);
            uchar* d = e.look.scanLine(static_cast<int>(i / static_cast<size_t>(w))) + (i % static_cast<size_t>(w)) * 4;
            std::copy(c, c + 4, d);
        }
        if (xmp.isEmpty() && exif.isEmpty()) extras.dpi = 0; // la résolution accompagne les métadonnées (PhotoCraft)
        extras.icc = s.embedIcc && embedded ? embedded->bytes() : std::vector<uint8_t>{};
        e.bytes = bytesOf(img::web::encodePng(w, h, k, data, s.interlaced, extras));
        break;
    }
    case Format::Jpeg:
    case Format::Webp: {
        const bool webp = s.format == Format::Webp;
        const bool alpha = webp && s.transparency && std::any_of(px.begin(), px.end(), [](const img::RgbaF& p) { return p[3] < 1; });
        QImage out(w, h, alpha ? QImage::Format_RGBA8888 : QImage::Format_RGB888);
        for (int y = 0; y < h; ++y) {
            uchar* d = out.scanLine(y);
            for (int x = 0; x < w; ++x) {
                const img::RgbaF& p = px[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)];
                if (alpha) {
                    for (int q = 0; q < 4; ++q) d[x * 4 + q] = static_cast<uchar>(std::lround(p[static_cast<size_t>(q)] * 255));
                } else {
                    for (int q = 0; q < 3; ++q) d[x * 3 + q] = over(p, q);
                }
            }
        }
        if (webp) {
            if (embedded) imageio::tag(out, embedded);
            QBuffer buffer(&e.bytes);
            buffer.open(QIODevice::WriteOnly);
            QImageWriter writer(&buffer, imageio::kWebpFormat);
            writer.setSubType(s.lossless ? "lossless" : "lossy");
            writer.setQuality(s.quality);
            if (!xmp.isEmpty()) out.setText(QString::fromLatin1(kXmpKey), QString::fromUtf8(xmp));
            if (!exif.isEmpty()) out.setText(QString::fromLatin1(imageio::kExifKey), QString::fromLatin1(exif.toBase64()));
            if (!writer.write(out)) {
                e.error = writer.errorString();
                return e;
            }
        } else {
            // Comme Photoshop, la chrominance est entière au-delà de la qualité 50 (PhotoCraft #4823)
            imageio::WriteOptions options;
            options.quality = std::max(1, s.quality);
            options.jpegFormat = s.progressive ? imageio::JpegFormat::Progressive : s.optimized ? imageio::JpegFormat::Optimized : imageio::JpegFormat::Baseline;
            options.jpegFullChroma = s.quality > 50;
            options.jpegRestarts = false;
            e.bytes = imageio::jpegImage(out, embedded, doc.resolution, options);
            if (e.bytes.isEmpty()) {
                e.error = SaveForWebDialog::tr("L'image n'a pas pu être encodée.");
                return e;
            }
            e.bytes = jpegWithExif(jpegWithXmp(std::move(e.bytes), xmp, &e.error), exif);
            if (e.bytes.isEmpty()) return e;
        }
        e.look.loadFromData(e.bytes);
        if (e.look.isNull()) e.look = out;
        e.look = e.look.convertToFormat(QImage::Format_RGBA8888);
        break;
    }
    case Format::Wbmp: {
        const std::vector<bool> white = img::web::toWbmp(px, w, s);
        e.look = QImage(w, h, QImage::Format_RGBA8888);
        for (size_t i = 0; i < white.size(); ++i) {
            uchar* d = e.look.scanLine(static_cast<int>(i / static_cast<size_t>(w))) + (i % static_cast<size_t>(w)) * 4;
            const uchar v = white[i] ? 255 : 0;
            d[0] = d[1] = d[2] = v, d[3] = 255;
        }
        e.bytes = bytesOf(img::web::encodeWbmp(w, h, white));
        e.colors = 2;
        break;
    }
    case Format::Gif:
    case Format::Png8: {
        std::string error;
        img::web::Indexed r = img::web::reduce(px, w, s, {}, {}, &error);
        if (r.palette.empty()) {
            e.error = QString::fromStdString(error);
            return e;
        }
        // Couleurs décalées de la table : chaque entrée de cette couleur prend la nouvelle
        for (size_t i = 0; i < r.palette.size(); ++i) {
            if (static_cast<int>(i) == r.transparent) continue;
            for (const auto& [from, to] : shifted_)
                if (r.table.size() > i && r.table[i] == from) r.palette[i] = to;
        }
        e.table = r.table;
        e.colors = static_cast<int>(r.palette.size());
        e.look = QImage(w, h, QImage::Format_RGBA8888);
        for (size_t i = 0; i < r.indices.size(); ++i) {
            const uint8_t k = r.indices[i];
            const img::Rgb8 c = r.palette[k];
            uchar* d = e.look.scanLine(static_cast<int>(i / static_cast<size_t>(w))) + (i % static_cast<size_t>(w)) * 4;
            d[0] = c[0], d[1] = c[1], d[2] = c[2], d[3] = k == r.transparent ? 0 : 255;
        }
        if (s.format == Format::Gif) {
            std::vector<img::Rgba8> pal;
            for (const img::Rgb8& c : r.palette) pal.push_back({c[0], c[1], c[2], 255});
            e.bytes = bytesOf(img::encodeGif(w, h, r.indices, pal, r.transparent, s.interlaced));
        } else {
            img::web::PngExtras x;
            x.dpi = extras.dpi;
            x.xmp = extras.xmp;
            x.exif = extras.exif;
            e.bytes = bytesOf(img::web::encodeIndexedPng(w, h, r.indices, r.palette, r.transparent, s.interlaced, x));
        }
        break;
    }
    }
    return e;
}

std::vector<img::Rgb8> SaveForWebDialog::shownTable() const
{
    const int pane = view_ == Original ? 1 : std::clamp(selectedPane_, 1, 3);
    return encoded_[static_cast<size_t>(pane)].table;
}

void SaveForWebDialog::shiftColors(const std::vector<img::Rgb8>& from, const img::Rgb8& to)
{
    for (const img::Rgb8& c : from) {
        std::erase_if(shifted_, [&](const auto& s) { return s.first == c; });
        if (c != to) shifted_.push_back({c, to});
    }
    refresh();
}

void SaveForWebDialog::shiftToWeb(const std::vector<img::Rgb8>& from)
{
    for (const img::Rgb8& c : from) {
        img::Rgb8 web{};
        for (size_t k = 0; k < 3; ++k) web[k] = static_cast<uint8_t>(std::lround(c[k] / 51.0) * 51);
        shiftColors({c}, web);
    }
}

void SaveForWebDialog::unshiftAll()
{
    shifted_.clear();
    refresh();
}

QString SaveForWebDialog::caption(int pane) const { return panes_[static_cast<size_t>(pane)]->caption(); }

void SaveForWebDialog::refresh()
{
    const QSize out(width_, height_);
    // Original : l'image à la taille de sortie
    {
        double ratio = 1;
        const QImage picture = source(true, &ratio);
        panes_[0]->setPicture(picture, out);
        panes_[0]->setCaption(tr("Original"), tr("%1  ·  %2 × %3 px").arg(base_).arg(width_).arg(height_));
    }
    for (int i = 1; i < 4; ++i) {
        const bool shown = (i == 1 && view_ != Original) || (i > 1 && view_ == FourUp);
        if (!shown) continue;
        const Settings s = paneSettings(i);
        double ratio = 1;
        source(true, &ratio);
        Encoded e = encode(s, true);
        ratio_[static_cast<size_t>(i)] = ratio;
        const qint64 bytes = static_cast<qint64>(e.bytes.size() * ratio);
        QString first, second;
        if (!e.error.isEmpty()) {
            first = tr("Échec de l'encodage");
            second = e.error;
        } else {
            first = tr("%1  %2").arg(QString::fromLatin1(img::web::extension(s.format)).toUpper(), fileSize(bytes));
            if (ratio > 1.001) first += tr("  ·  Aperçu réduit");
            second = tr("%1 s à %2").arg(downloadSeconds(bytes, speed_)).arg(speedText(speed_));
            if (img::web::indexed(s.format) && e.colors > 0) second += QStringLiteral("  ·  ") + colorsText(e.colors);
        }
        panes_[static_cast<size_t>(i)]->setPicture(e.look, out);
        panes_[static_cast<size_t>(i)]->setCaption(first, second);
        encoded_[static_cast<size_t>(i)] = std::move(e);
    }
    tableView_->setColors(shownTable());
    tableCount_->setText(colorsText(static_cast<int>(shownTable().size())));
    emit encodedForTests();
}

void SaveForWebDialog::remember() const
{
    QSettings st;
    st.beginGroup(QStringLiteral("saveForWeb"));
    const Settings& s = settings_;
    st.setValue(QStringLiteral("format"), int(s.format));
    st.setValue(QStringLiteral("table"), int(s.table));
    st.setValue(QStringLiteral("colors"), s.colors);
    st.setValue(QStringLiteral("dither"), int(s.dither));
    st.setValue(QStringLiteral("ditherAmount"), s.ditherAmount);
    st.setValue(QStringLiteral("transparency"), s.transparency);
    st.setValue(QStringLiteral("transparencyDither"), int(s.transparencyDither));
    st.setValue(QStringLiteral("transparencyAmount"), s.transparencyAmount);
    const img::Rgb8 m = s.matte.value_or(img::Rgb8{255, 255, 255});
    st.setValue(QStringLiteral("matte"), QColor(m[0], m[1], m[2]).name());
    st.setValue(QStringLiteral("interlaced"), s.interlaced);
    st.setValue(QStringLiteral("webSnap"), s.webSnap);
    st.setValue(QStringLiteral("lossy"), s.lossy);
    st.setValue(QStringLiteral("quality"), s.quality);
    st.setValue(QStringLiteral("lossless"), s.lossless);
    st.setValue(QStringLiteral("progressive"), s.progressive);
    st.setValue(QStringLiteral("optimized"), s.optimized);
    st.setValue(QStringLiteral("embedIcc"), s.embedIcc);
    st.setValue(QStringLiteral("metadata"), int(s.metadata));
    st.setValue(QStringLiteral("convertToSrgb"), s.convertToSrgb);
    st.setValue(QStringLiteral("view"), int(view_));
    st.setValue(QStringLiteral("resample"), resample_);
    st.setValue(QStringLiteral("html"), html_);
    st.setValue(QStringLiteral("slices"), std::min(slices_, 1));
    st.endGroup();
}

void SaveForWebDialog::advanceFrame() { showFrame((frame_ + 1) % std::max(1, session_->doc().timeline ? session_->doc().timeline->duration : 1)); }

void SaveForWebDialog::showFrame(int frame)
{
    img::Document doc = session_->doc();
    if (!frameLabel_ || !img::setTimelineFrame(doc, frame)) return;
    frame_ = doc.timeline->current;
    QImage image(doc.width(), doc.height(), QImage::Format_RGBA8888_Premultiplied);
    doc.composite(doc.bounds(), image.bits(), image.bytesPerLine());
    original_ = image.convertToFormat(QImage::Format_RGBA8888);
    frameLabel_->setText(tr("%1 / %2").arg(frame_ + 1).arg(doc.timeline->duration));
    refresh(); // les couleurs décalées de la table restent
}

bool SaveForWebDialog::saveTo(const QString& path, QString* error)
{
    const QScopedValueRollback image(original_, current_); // l'image actuelle du document, non celle de l'aperçu
    written_.clear();
    QString kept; // seul path a été demandé
    const auto fail = [&](const QString& why) {
        if (error) *error = kept.isEmpty() ? why : kept;
        return false;
    };
    const auto write = [&](const QString& file, const QByteArray& bytes) {
        kept = documentio::keptOriginal(!played_ && QFileInfo(file) == QFileInfo(path) ? nullptr : session_, file);
        if (!kept.isEmpty()) return false;
        QDir().mkpath(QFileInfo(file).absolutePath());
        QFile f(file);
        if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size()) return false;
        written_ << file;
        filebands::exported(file);
        return true;
    };
    const img::Document& doc = session_->doc();
    const QString ext = QString::fromLatin1(img::web::extension(settings_.format));
    // Sans tranche (ou une seule) : l'image entière dans le fichier choisi
    if (doc.slices.empty() || whole_) {
        const Encoded e = encode(settings_);
        if (!e.error.isEmpty()) return fail(e.error);
        if (!write(path, e.bytes)) return fail(tr("« %1 » n'a pas pu être écrit.").arg(QFileInfo(path).fileName()));
        return true;
    }
    // Tranches : chacune dans « images », à côté de la page HTML ; nommées d'après le fichier choisi
    const QFileInfo chosen(path);
    const QString dir = chosen.absolutePath();
    const std::string base = chosen.completeBaseName().toStdString();
    const img::Rect canvas{0, 0, doc.width(), doc.height()};
    const std::vector<img::ResolvedSlice> all = img::resolveSlices(canvas, doc.slices, base);
    const std::vector<uint32_t>& selected = session_->selectedSlices();
    const auto picked = [&](const img::ResolvedSlice& r) {
        if (slices_ == 1) return r.origin != img::Slice::Origin::Auto;
        if (slices_ == 2) return r.id && std::find(selected.begin(), selected.end(), *r.id) != selected.end();
        return true;
    };
    if (slices_ == 2 && selected.empty()) return fail(tr("Aucune tranche n'est sélectionnée."));
    const double sx = double(width_) / std::max(1, doc.width()), sy = double(height_) / std::max(1, doc.height());
    const auto scaled = [&](const img::Rect& r) {
        const int x0 = static_cast<int>(std::lround(r.x * sx)), y0 = static_cast<int>(std::lround(r.y * sy));
        const int x1 = static_cast<int>(std::lround(r.right() * sx)), y1 = static_cast<int>(std::lround(r.bottom() * sy));
        return img::Rect{x0, y0, x1 - x0, y1 - y0}.intersected({0, 0, width_, height_});
    };
    // Une tranche que son format ne peut pas tenir se dit avant d'écrire la première (PhotoCraft #12213)
    using enum img::web::Format;
    const int limit = settings_.format == Webp ? 16383 : settings_.format == Jpeg || settings_.format == Gif ? 65535 : 0;
    for (const img::ResolvedSlice& r : all) {
        const img::Rect piece = scaled(r.rect);
        const auto sl = std::ranges::find_if(doc.slices, [&](const img::Slice& one) { return r.id && one.id == *r.id; });
        if (!limit || !picked(r) || (sl != doc.slices.end() && sl->kind == img::Slice::Kind::NoImage) || std::max(piece.w, piece.h) <= limit) continue;
        return fail(tr("La tranche %1 dépasse la limite de %2 × %2 pixels du format %3.").arg(r.number).arg(limit).arg(formatName(settings_.format)));
    }
    // L'image entière, une fois, puis chaque morceau
    const QImage whole = source(false);
    const std::string images = "images";
    std::set<std::string> used;
    // Des images d'espacement seulement si le tableau en a besoin ; avec une case sans image, on ne sait pas lesquelles la
    // tiennent ouverte : elles restent (PhotoCraft #28224)
    bool spaced = false;
    if (html_) {
        std::vector<img::Rect> rects;
        bool imagesOnly = true;
        for (const img::ResolvedSlice& r : all) {
            const img::Rect piece = scaled(r.rect);
            if (piece.empty()) continue;
            rects.push_back(piece);
            const auto sl = std::ranges::find_if(doc.slices, [&](const img::Slice& one) { return r.id && one.id == *r.id; });
            if (!picked(r) || (sl != doc.slices.end() && sl->kind == img::Slice::Kind::NoImage)) imagesOnly = false;
        }
        spaced = rects.size() > 1 && (!imagesOnly || img::web::needsSpacer(rects));
    }
    if (spaced) used.insert("spacer.gif");
    const auto unique = [&](const std::string& stem, const std::string& e) {
        std::string name = stem + "." + e;
        for (int k = 2;; ++k) {
            std::string lower = name;
            for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (used.insert(lower).second) return name;
            name = stem + "_" + std::to_string(k) + "." + e;
        }
    };
    std::vector<img::web::HtmlCell> cells;
    std::set<uint32_t> texted;
    for (const img::ResolvedSlice& r : all) {
        const img::Rect piece = scaled(r.rect);
        if (piece.empty()) continue;
        const img::Slice* stored = nullptr;
        if (r.id)
            for (const img::Slice& sl : doc.slices)
                if (sl.id == *r.id) stored = &sl;
        if (!picked(r)) {
            if (html_) cells.push_back({piece, {}, {}});
            continue;
        }
        if (stored && stored->kind == img::Slice::Kind::NoImage) {
            std::string text;
            if (texted.insert(stored->id).second) text = stored->cellHtml ? stored->cellText : img::web::htmlEscape(stored->cellText);
            std::string bg;
            if (stored->backgroundKind == 2) {
                char buf[24];
                std::snprintf(buf, sizeof buf, " bgcolor=\"#%02X%02X%02X\"", stored->background.r, stored->background.g, stored->background.b);
                bg = buf;
            }
            cells.push_back({piece, bg, text});
            continue;
        }
        // Le morceau, encodé seul
        const Encoded e = encodeImage(whole.copy(piece.x, piece.y, piece.w, piece.h), settings_);
        if (!e.error.isEmpty()) return fail(e.error);
        const std::string name = unique(img::web::sliceFileName(r.name), ext.toStdString());
        const std::string rel = images + "/" + name;
        if (!write(dir + QLatin1Char('/') + QString::fromStdString(rel), e.bytes))
            return fail(tr("« %1 » n'a pas pu être écrit.").arg(QString::fromStdString(name)));
        const std::string alt = stored ? img::web::htmlEscape(stored->alt) : std::string();
        std::string body = "\n\t\t\t<img src=\"" + img::web::htmlEscape(rel) + "\" width=\"" + std::to_string(piece.w) + "\" height=\"" + std::to_string(piece.h) +
                           "\" alt=\"" + alt + "\">";
        if (stored && img::web::safeSliceUrl(stored->url)) {
            const std::string target = stored->target.empty() ? std::string() : " target=\"" + img::web::htmlEscape(stored->target) + "\"";
            body = "\n\t\t\t<a href=\"" + img::web::htmlEscape(stored->url) + "\"" + target + ">" + body + "</a>";
        }
        cells.push_back({piece, {}, img::web::pageLines(body)});
    }
    if (html_) {
        const std::string spacer = spaced ? images + "/spacer.gif" : std::string();
        if (spaced) {
            const std::vector<uint8_t> gif = img::encodeGif(1, 1, {0}, {{0, 0, 0, 255}}, 0);
            if (!write(dir + QLatin1Char('/') + QString::fromStdString(spacer), bytesOf(gif))) return fail(tr("« spacer.gif » n'a pas pu être écrit."));
        }
        const std::string page = img::web::htmlTable(webPageTitle(session_), width_, height_, cells, spacer);
        const QString htmlPath = dir + QLatin1Char('/') + QString::fromStdString(base) + QStringLiteral(".html");
        if (!write(htmlPath, QByteArray::fromStdString(page))) return fail(tr("« %1 » n'a pas pu être écrit.").arg(QFileInfo(htmlPath).fileName()));
    }
    return true;
}

void SaveForWebDialog::saveClicked()
{
    const bool slices = !session_->doc().slices.empty();
    const QString ext = QString::fromLatin1(img::web::extension(settings_.format));
    const QString suggested = base_ + QLatin1Char('.') + (slices && html_ ? QStringLiteral("html") : ext);
    const QString filter = slices && html_ ? tr("HTML et images (*.html)") : tr("%1 (*.%2)").arg(formatName(settings_.format), ext);
    QString path = QFileDialog::getSaveFileName(this, tr("Enregistrer une version optimisée"), startFile(exportFolder(session_->saveFolder(), session_->path()), suggested), filter); // PhotoCraft #1866
    if (!path.isEmpty()) save(path);
}

void SaveForWebDialog::save(const QString& path)
{
    const bool slices = !session_->doc().slices.empty();
    const QString suggested = base_ + QLatin1Char('.') + (slices && html_ ? QStringLiteral("html") : QString::fromLatin1(img::web::extension(settings_.format)));
    QString error;
    if (!saveTo(path, &error)) {
        QMessageBox::warning(this, windowTitle(), error);
        return; // un échec ne déplace pas la prochaine exportation
    }
    session_->setSaveFolder(QFileInfo(path).absolutePath());
    rememberExportFolder(session_->saveFolder());
    remember();
    // Le nom proposé : l'étape ne garde que le dossier, et chaque document y prendra le sien (PhotoCraft #5305)
    const bool own = QFileInfo(path).fileName() == suggested;
    img::atn::WebExport step{.path = (own ? QFileInfo(path).absolutePath() : QFileInfo(path).absoluteFilePath()).toStdString(), .folder = own, .settings = settings_};
    if (width_ != session_->doc().width() || height_ != session_->doc().height()) step.width = width_, step.height = height_, step.resample = resample_;
    if (slices) step.slices = slices_, step.html = html_;
    step.shifted = shifted_;
    saved_ = std::move(step);
    accept();
}

bool SaveForWebDialog::play(const img::atn::WebExport& step, QString* error)
{
    played_ = true;
    settings_ = step.settings;
    shifted_ = step.shifted;
    width_ = step.width > 0 ? step.width : session_->doc().width();
    height_ = step.height > 0 ? step.height : session_->doc().height();
    resample_ = step.resample;
    const bool sliced = step.slices >= 0 && !session_->doc().slices.empty();
    whole_ = step.slices < 0;
    slices_ = std::max(step.slices, 0);
    html_ = sliced && step.html;
    QString path = QString::fromStdString(step.path);
    const QString ext = QLatin1Char('.') + QString::fromLatin1(img::web::extension(settings_.format));
    if (step.folder) path = QDir(path).filePath(QString(base_).replace(QLatin1Char('/'), QLatin1Char('_')) + ext);
    else if (step.html && !sliced) path = QFileInfo(path).absoluteDir().filePath(QFileInfo(path).completeBaseName() + ext); // il n'y a plus de page à écrire
    return saveTo(path, error);
}

void SaveForWebDialog::previewInBrowser()
{
    // Le fichier optimisé et une page qui le montre avec ses réglages, dans un dossier temporaire
    const QScopedValueRollback shown(original_, current_);
    const QString dir = QDir::temp().filePath(QStringLiteral("imagine-web-%1").arg(QCoreApplication::applicationPid()));
    QDir().mkpath(dir);
    const Encoded e = encode(settings_);
    if (!e.error.isEmpty()) return;
    const QString name = base_ + QLatin1Char('.') + QString::fromLatin1(img::web::extension(settings_.format));
    QFile image(QDir(dir).filePath(name));
    if (!image.open(QIODevice::WriteOnly)) return;
    image.write(e.bytes);
    image.close();
    const QString html = QStringLiteral("<html><head><meta charset=\"utf-8\"><title>%1</title></head><body bgcolor=\"#FFFFFF\">"
                                        "<img src=\"%2\" width=\"%3\" height=\"%4\"><br><font size=\"-1\">%5<br>%6 × %7 · %8</font></body></html>")
                             .arg(base_.toHtmlEscaped(), QUrl::toPercentEncoding(name), QString::number(width_), QString::number(height_),
                                  formatName(settings_.format), QString::number(width_), QString::number(height_), fileSize(e.bytes.size()));
    QFile page(QDir(dir).filePath(QStringLiteral("apercu.html")));
    if (!page.open(QIODevice::WriteOnly)) return;
    page.write(html.toUtf8());
    page.close();
    QDesktopServices::openUrl(QUrl::fromLocalFile(page.fileName()));
}

bool runSaveForWeb(QWidget* parent, Session* session)
{
    SaveForWebDialog dialog(parent, session);
    const bool accepted = dialog.exec() == QDialog::Accepted;
    if (accepted && dialog.saved()) recorder::instead({img::atn::webOp(*dialog.saved())});
    return accepted;
}
