#include "exportdialog.h"
#include "startfolder.h"

#include "core/artboard.h"
#include "core/document.h"
#include "core/geometry.h"
#include "core/variables.h"
#include "core/gif.h"
#include "core/webexport.h"
#include "exportsvg.h"
#include "fileinfodialog.h"
#include "icons.h"
#include "imageio.h"
#include "presetguard.h"
#include "rawopen.h"
#include "session.h"
#include "webpformat.h"

#include <QBuffer>
#include <QCheckBox>
#include <QColorSpace>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImageReader>
#include <QImageWriter>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

namespace {

// Tailles de « Tout mettre à l'échelle », comme dans Photoshop
const double kFactors[] = {0.1, 0.25, 0.3, 0.33, 0.5, 0.75, 1, 1.25, 1.5, 2, 3};
constexpr int kMaxScaleRows = 10; // PhotoCraft #13734
// Qualité JPG de 1 à 7 (6 par défaut) et la qualité de l'encodeur de chaque cran (PhotoCraft 17097270a4)
constexpr int kJpgQuality[] = {20, 35, 50, 65, 75, 93, 100};
// Une ancienne qualité sur 100 donne le cran le plus proche
int jpgStep(int quality)
{
    if (quality <= 7) return std::max(quality, 1);
    int best = 0;
    for (int i = 1; i < 7; ++i)
        if (std::abs(kJpgQuality[i] - quality) < std::abs(kJpgQuality[best] - quality)) best = i;
    return best + 1;
}

constexpr int kMaxSide = 300000;
constexpr size_t kMaxPresets = 256;
constexpr int kMaxPresetName = 255;
constexpr char kPresetKey[] = "exportAs/presets";
constexpr const char* kPresetFormats[] = {"png", "jpg", "gif", "svg", "webp", "ico"};
constexpr int kIcoSide = 256; // ICO : pas plus grand (PhotoCraft #4744)

// Les réglages d'un préréglage enregistré valent-ils encore ? Un préréglage abîmé est laissé de côté, pas les autres
bool validPreset(const QJsonObject& o)
{
    const auto within = [&](const char* key, double lo, double hi) {
        const double v = o.value(QLatin1String(key)).toDouble(-1);
        return v >= lo && v <= hi;
    };
    return std::ranges::any_of(kPresetFormats, [&](const char* f) { return o.value(QStringLiteral("format")).toString() == QLatin1String(f); }) &&
           within("quality", 1, 7) && within("webpQuality", 1, 100) && (o.contains(QStringLiteral("width")) ? within("width", 1, kMaxSide) : within("scale", 1, 7500));
}
int sideMin(int source) { return std::max(1, int(std::lround(source / 100.0))); }
int sideMax(int source) { return int(std::clamp(std::floor(source * 75.0), 1.0, double(kMaxSide))); }
bool roundedSize(double exact) { return std::abs(exact - std::round(exact)) > 1e-6; }

QString factorText(double f) { return QLocale().toString(f, 'g', 3) + QStringLiteral("x"); }

// Image → calque d'un document d'une couche, pour le rééchantillonnage du cœur
img::Document documentOf(const QImage& image)
{
    const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    img::Document d(rgba.width(), rgba.height());
    d.addLayer("image");
    d.layer(0).pixels.writeRect({0, 0, rgba.width(), rgba.height()}, rgba.constBits(), rgba.bytesPerLine());
    return d;
}

QString deviceSafe(const QString& name) { return QString::fromStdString(img::portableDeviceName(name.toStdString())); }

bool blank(const QString& name)
{
    return std::ranges::all_of(name, [](QChar ch) { return ch.isSpace() || ch == QLatin1Char('.'); });
}

// Les n premiers octets en UTF-8, sans couper un caractère
QString headBytes(const QString& name, int n)
{
    QByteArray bytes = name.toUtf8();
    if (n <= 0) return {};
    if (bytes.size() <= n) return name;
    while (n > 0 && (static_cast<uchar>(bytes[n]) & 0xC0) == 0x80) --n;
    return QString::fromUtf8(bytes.left(n));
}

// Deux noms ne font qu'un fichier là où la casse ne compte pas
QString fileKey(const QString& name) { return name.normalized(QString::NormalizationForm_C).toCaseFolded(); }

} // namespace

QStringList boardFileStems(const QStringList& names, int reserve)
{
    QStringList out;
    QSet<QString> used;
    for (const QString& name : names) {
        QString base = name;
        for (QChar& ch : base)
            if (QStringLiteral("<>:\"/\\|?*").contains(ch) || ch.unicode() < 32) ch = QLatin1Char('_');
        const QString layer = QCoreApplication::translate("Session", "calque");
        base = blank(base) ? layer : deviceSafe(base);
        const auto capped = [&](const QString& number) {
            const int limit = std::max(0, kMaxExportName - reserve - int(number.size()));
            const auto cut = [&](int n) {
                const QString head = headBytes(base, n);
                return deviceSafe((blank(head) ? layer : head) + number);
            };
            const QString stem = cut(limit);
            return stem.toUtf8().size() > limit + number.size() && limit > 0 ? cut(limit - 1) : stem; // « CON » coupé prend un octet de plus
        };
        QString stem = capped({});
        for (int n = 1; used.contains(fileKey(stem)); ++n) stem = capped(QStringLiteral("-%1").arg(n));
        used.insert(fileKey(stem));
        out << stem;
    }
    return out;
}

// Entrée valide un champ sans lancer l'exportation, qui ne part que du bouton Exporter (PhotoCraft #13740)
void ExportAsDialog::keyPressEvent(QKeyEvent* e)
{
    if (e->key() != Qt::Key_Return && e->key() != Qt::Key_Enter) QDialog::keyPressEvent(e);
}

ExportAsDialog::ExportAsDialog(QWidget* parent, Session* session, bool layer) : QDialog(parent), session_(session)
{
    setWindowTitle(tr("Exporter sous"));
    if (layer) assets_ = session->selectedAssets();
    if (assets_.empty()) {
        Session::LayerAsset document;
        document.name = session->path().isEmpty() ? session->title() : QFileInfo(session->path()).completeBaseName();
        if (!layer) document.image = session->render();
        // Les plans qui ont une partie dans le canevas, du haut vers le bas du panneau Calques ; un seul : pas de liste
        const img::Document& doc = session->doc();
        QHash<QString, int> above;
        for (int i = doc.layerCount() - 1; !layer && i >= 0; --i) {
            const img::Layer& l = doc.layer(i);
            if (!l.artboard || l.depth) continue;
            const QString name = QString::fromStdString(l.name);
            const int rank = above[name]++;
            const img::Rect r = l.artboard->rect.intersected(doc.bounds());
            if (r.empty()) continue;
            boards_.push_back({name, rank});
            assets_.push_back({name, document.image.copy(r.x, r.y, r.w, r.h), -1, {r.x, r.y}});
        }
        if (assets_.size() < 2) {
            boards_.clear();
            assets_.clear();
        }
        if (const img::Rect r = img::artboardArea(session->doc()); !layer && !r.empty()) {
            document.origin = {r.x, r.y};
            document.image = document.image.copy(r.x, r.y, r.w, r.h);
        }
        if (document.image.isNull()) {
            document.image = QImage(1, 1, QImage::Format_RGBA8888_Premultiplied);
            document.image.fill(Qt::transparent);
        }
        whole_ = document;
        if (assets_.empty()) assets_.push_back(std::move(document));
    }
    source_ = boards_.empty() ? assets_.front().image : whole_.image;
    QSettings settings;
    auto* main = new QHBoxLayout(this);

    // Tout mettre à l'échelle
    auto* left = new QVBoxLayout;
    left->addWidget(new QLabel(tr("Tout mettre à l'échelle")));
    auto* head = new QHBoxLayout;
    head->addWidget(new QLabel(tr("Taille")));
    head->addWidget(new QLabel(tr("Suffixe")));
    left->addLayout(head);
    rows_ = new QVBoxLayout;
    left->addLayout(rows_);
    // Les tailles de la dernière exportation (PhotoCraft #13734)
    const QJsonArray kept = QJsonDocument::fromJson(settings.value(QStringLiteral("exportAs/scaleAll")).toByteArray()).array();
    const bool valid = !kept.isEmpty() && kept.size() <= kMaxScaleRows && std::ranges::all_of(kept, [](const QJsonValue& row) {
        return std::ranges::find(kFactors, row.toArray().at(0).toDouble()) != std::end(kFactors) && row.toArray().at(1).toString().size() <= 64;
    });
    if (valid)
        for (const QJsonValue& row : kept) addRow(row.toArray().at(0).toDouble(), row.toArray().at(1).toString());
    else addRow(1, QString());
    auto* add = add_ = new QToolButton;
    add->setObjectName(QStringLiteral("addScale"));
    add->setIcon(icons::get(QStringLiteral("plus")));
    add->setToolTip(tr("Ajouter une taille"));
    add->setAutoRaise(true);
    connect(add, &QToolButton::clicked, this, [this] {
        // La taille suivante qui n'est pas encore prise, avec son suffixe « @2x »
        QList<double> used;
        for (auto* c : findChildren<QComboBox*>(QStringLiteral("scaleSize"))) used << c->currentData().toDouble();
        double next = 2;
        for (double f : {0.5, 0.75, 0.25, 2.0, 0.33, 1.5, 0.1, 3.0, 1.25}) // ordre de Photoshop
            if (!used.contains(f)) {
                next = f;
                break;
            }
        addRow(next, QStringLiteral("@%1x").arg(next));
        rowsChanged();
        updatePreview();
    });
    left->addWidget(add, 0, Qt::AlignLeft);
    rowsChanged();
    if (!boards_.empty()) {
        auto* title = new QLabel(tr("Plans de travail"));
        left->addWidget(title);
        boardList_ = new QListWidget;
        boardList_->setObjectName(QStringLiteral("exportBoards"));
        boardList_->setProperty("actionSkip", true); // l'étape les garde par leur nom, avec le reste de l'état
        boardList_->setToolTip(tr("Chaque plan de travail coché est écrit dans son propre fichier."));
        boardList_->setMaximumWidth(260);
        for (size_t i = 0; i < boards_.size(); ++i) {
            const QSize size = assets_[i].image.size();
            auto* item = new QListWidgetItem(tr("%1 (%2 × %3 px)").arg(boards_[i].name, QString::number(size.width()), QString::number(size.height())), boardList_);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            item->setCheckState(Qt::Checked);
        }
        left->addWidget(boardList_, 1);
        connect(boardList_, &QListWidget::itemChanged, this, &ExportAsDialog::boardsTicked);
    } else {
        left->addStretch();
    }
    main->addLayout(left);

    // La navigation ne modifie ni les champs enregistrés dans une action ni les fichiers exportés.
    auto* middle = new QWidget;
    middle->setProperty("actionSkip", true);
    middle->setMinimumSize(420, 360);
    auto* column = new QVBoxLayout(middle);
    column->setContentsMargins(0, 0, 0, 0);
    auto* top = new QHBoxLayout;
    previewLayer_ = new QComboBox;
    previewLayer_->setObjectName(QStringLiteral("exportPreviewLayer"));
    previewLayer_->setToolTip(tr("Calque à prévisualiser"));
    previewLayer_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    for (size_t i = 0; i < assets_.size(); ++i) previewLayer_->addItem(assets_[i].name, int(i));
    previewLayer_->setVisible(assets_.size() > 1);
    top->addWidget(previewLayer_, 1);
    previewScale_ = new QComboBox;
    previewScale_->setObjectName(QStringLiteral("exportPreviewScale"));
    previewScale_->setToolTip(tr("Taille à prévisualiser"));
    top->addWidget(previewScale_);
    info_ = new QLabel;
    info_->setObjectName(QStringLiteral("exportInfo"));
    info_->setWordWrap(true);
    info_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    top->addWidget(info_, 1);
    column->addLayout(top);
    auto* panes = new QHBoxLayout;
    panes->setSpacing(4);
    original_ = new exportui::Pane(view_, [this] { viewChanged(); });
    original_->setObjectName(QStringLiteral("exportOriginal"));
    original_->hide();
    preview_ = new exportui::Pane(view_, [this] { viewChanged(); });
    preview_->setObjectName(QStringLiteral("exportPreview"));
    for (auto* p : {original_, preview_}) {
        p->setToolTip(tr("Molette pour zoomer, glisser pour déplacer, double-clic pour ajuster."));
        panes->addWidget(p, 1);
    }
    column->addLayout(panes, 1);
    auto* bar = new QHBoxLayout;
    auto* compare = new QCheckBox(tr("Côte à côte"));
    compare->setObjectName(QStringLiteral("exportCompare"));
    connect(compare, &QCheckBox::toggled, original_, &QWidget::setVisible);
    bar->addWidget(compare);
    bar->addStretch();
    auto* fit = new QPushButton(tr("Ajuster"));
    fit->setObjectName(QStringLiteral("exportFit"));
    auto* actual = new QPushButton(tr("100 %"));
    actual->setObjectName(QStringLiteral("exportActual"));
    fit->setAutoDefault(false);
    actual->setAutoDefault(false);
    zoom_ = new QComboBox;
    zoom_->setObjectName(QStringLiteral("exportZoom"));
    zoom_->addItem(tr("Ajusté"), 0.);
    for (double z : exportui::kZooms) zoom_->addItem(QStringLiteral("%1 %").arg(QLocale().toString(z * 100, 'g', 4)), z);
    const auto setZoom = [this](double z) {
        const auto size = preview_->output();
        if (view_.fit) view_ = {false, 1., size.width() / 2., size.height() / 2.};
        view_.fit = z <= 0;
        view_.zoom = z;
        viewChanged();
    };
    connect(fit, &QPushButton::clicked, this, [setZoom] { setZoom(0); });
    connect(actual, &QPushButton::clicked, this, [setZoom] { setZoom(1); });
    connect(zoom_, &QComboBox::currentIndexChanged, this, [this, setZoom] { setZoom(zoom_->currentData().toDouble()); });
    bar->addWidget(fit);
    bar->addWidget(zoom_);
    bar->addWidget(actual);
    column->addLayout(bar);
    main->addWidget(middle, 1);

    // Paramètres
    auto* right = new QVBoxLayout;
    auto* presetBar = new QWidget;
    presetBar->setProperty("actionSkip", true); // l'étape garde les réglages eux-mêmes
    auto* presetRow = new QHBoxLayout(presetBar);
    presetRow->setContentsMargins(0, 0, 0, 0);
    presetRow->addWidget(new QLabel(tr("Préréglage :")));
    preset_ = new QComboBox;
    preset_->setObjectName(QStringLiteral("exportPreset"));
    preset_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    preset_->setMinimumContentsLength(14);
    presetRow->addWidget(preset_, 1);
    auto* presetOptions = new QToolButton;
    presetOptions->setObjectName(QStringLiteral("exportPresetMenu"));
    presetOptions->setIcon(icons::get(QStringLiteral("ellipsis")));
    presetOptions->setToolTip(tr("Options des préréglages"));
    presetOptions->setPopupMode(QToolButton::InstantPopup);
    auto* presetActions = new QMenu(presetOptions);
    presetActions->addAction(tr("Enregistrer le préréglage…"), this, &ExportAsDialog::savePreset)->setObjectName(QStringLiteral("exportPresetSave"));
    renamePreset_ = presetActions->addAction(tr("Renommer le préréglage…"), this, &ExportAsDialog::renamePreset);
    renamePreset_->setObjectName(QStringLiteral("exportPresetRename"));
    deletePreset_ = presetActions->addAction(tr("Supprimer le préréglage"), this, [this] {
        const int row = preset_->currentIndex() - 1;
        if (row < 0) return;
        named_.erase(named_.begin() + row);
        storePresets({});
    });
    deletePreset_->setObjectName(QStringLiteral("exportPresetDelete"));
    presetOptions->setMenu(presetActions);
    presetRow->addWidget(presetOptions);
    right->addWidget(presetBar);
    auto* file = new QGroupBox(tr("Paramètres du fichier"));
    auto* fileForm = new QFormLayout(file);
    format_ = new QComboBox;
    format_->setObjectName(QStringLiteral("exportFormat"));
    format_->addItem(QStringLiteral("PNG"), QStringLiteral("png"));
    format_->addItem(QStringLiteral("JPG"), QStringLiteral("jpg"));
    format_->addItem(QStringLiteral("GIF"), QStringLiteral("gif"));
    format_->addItem(QStringLiteral("SVG"), QStringLiteral("svg"));
    format_->addItem(QStringLiteral("WebP"), QStringLiteral("webp"));
    format_->addItem(QStringLiteral("ICO"), QStringLiteral("ico"));
    fileForm->addRow(tr("Format :"), format_);
    alphaOptions_ = new QWidget;
    auto* alphaLayout = new QVBoxLayout(alphaOptions_);
    alphaLayout->setContentsMargins(0, 0, 0, 0);
    transparency_ = new QCheckBox(tr("Transparence"));
    transparency_->setObjectName(QStringLiteral("exportTransparency"));
    smaller_ = new QCheckBox(tr("Fichier plus petit (8 bits)"));
    smaller_->setObjectName(QStringLiteral("exportSmaller"));
    alphaLayout->addWidget(transparency_);
    alphaLayout->addWidget(smaller_);
    fileForm->addRow(alphaOptions_);
    const auto qualityRow = [this](QSpinBox*& spin, const QString& name, int maximum) {
        auto* row = new QWidget;
        auto* layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->addWidget(new QLabel(tr("Qualité :")));
        auto* slider = new QSlider(Qt::Horizontal);
        slider->setRange(1, maximum);
        spin = new QSpinBox;
        spin->setObjectName(name);
        spin->setRange(1, maximum);
        spin->setKeyboardTracking(false);
        connect(slider, &QSlider::valueChanged, spin, &QSpinBox::setValue);
        connect(spin, &QSpinBox::valueChanged, slider, &QSlider::setValue);
        layout->addWidget(slider, 1);
        layout->addWidget(spin);
        return row;
    };
    jpgOptions_ = qualityRow(quality_, QStringLiteral("exportQuality"), 7);
    fileForm->addRow(jpgOptions_);
    webpLossless_ = new QCheckBox(tr("Sans perte"));
    webpLossless_->setObjectName(QStringLiteral("exportWebpLossless"));
    alphaLayout->addWidget(webpLossless_);
    webpOptions_ = qualityRow(webpQuality_, QStringLiteral("exportWebpQuality"), 100);
    connect(webpLossless_, &QCheckBox::toggled, webpOptions_, &QWidget::setDisabled);
    fileForm->addRow(webpOptions_);
    right->addWidget(file);

    auto* size = new QGroupBox(tr("Taille de l'image"));
    auto* sizeForm = new QFormLayout(size);
    const auto spin = [](const QString& name, int lo, int hi, const QString& suffix) {
        auto* s = new QSpinBox;
        s->setObjectName(name);
        s->setRange(lo, hi);
        s->setSuffix(suffix);
        s->setKeyboardTracking(false);
        return s;
    };
    width_ = spin(QStringLiteral("exportWidth"), 1, 300000, tr(" px"));
    height_ = spin(QStringLiteral("exportHeight"), 1, 300000, tr(" px"));
    scale_ = new QDoubleSpinBox;
    scale_->setObjectName(QStringLiteral("exportScale"));
    scale_->setRange(1, 7500);
    scale_->setDecimals(2);
    scale_->setSuffix(QStringLiteral(" %"));
    scale_->setKeyboardTracking(false);
    resample_ = new QComboBox;
    resample_->setObjectName(QStringLiteral("exportResample"));
    // L'ordre de Photoshop (PhotoCraft #13737)
    resample_->addItem(tr("Bicubique (dégradés plus lisses)"), static_cast<int>(img::Resample::Bicubic));
    resample_->addItem(tr("Bicubique automatique"), static_cast<int>(img::Resample::BicubicAutomatic));
    resample_->addItem(tr("Bicubique plus net (réduction)"), static_cast<int>(img::Resample::BicubicSharper));
    resample_->addItem(tr("Bicubique plus lisse (agrandissement)"), static_cast<int>(img::Resample::BicubicSmoother));
    resample_->addItem(tr("Bilinéaire"), static_cast<int>(img::Resample::Bilinear));
    resample_->addItem(tr("Au plus proche (contours nets)"), static_cast<int>(img::Resample::Nearest));
    resample_->addItem(tr("Conserver les détails (agrandissement)"), static_cast<int>(img::Resample::PreserveDetails));
    sizeForm->addRow(tr("Largeur :"), width_);
    sizeForm->addRow(tr("Hauteur :"), height_);
    // Les tailles de la liste de Photoshop, et l'avertissement d'une taille arrondie ou bornée (PhotoCraft ccf5caeb88)
    auto* scaleRow = new QHBoxLayout;
    auto* presets = new QToolButton;
    presets->setObjectName(QStringLiteral("exportScalePresets"));
    presets->setToolTip(tr("Échelles prédéfinies"));
    presets->setPopupMode(QToolButton::InstantPopup);
    presets->setArrowType(Qt::DownArrow);
    auto* presetMenu = new QMenu(presets);
    for (int p : {10, 25, 33, 50, 75, 100, 125, 150, 200, 300, 400, 500})
        presetMenu->addAction(QStringLiteral("%1 %").arg(p), this, [this, p] {
            scale_->setValue(p);
            if (scale_->value() != p) showSizeWarning(true);
        });
    presets->setMenu(presetMenu);
    sizeWarning_ = new QLabel(QStringLiteral("⚠"));
    sizeWarning_->setObjectName(QStringLiteral("exportSizeWarning"));
    sizeWarning_->setStyleSheet(QStringLiteral("color:#e0a030;"));
    sizeWarning_->setToolTip(tr("Cette taille n'a pas pu être tenue exactement : elle a été arrondie ou limitée. Pour une taille exacte, utilisez Taille de la zone de travail ou mettez le calque à l'échelle."));
    scaleRow->addWidget(scale_, 1);
    scaleRow->addWidget(presets);
    scaleRow->addWidget(sizeWarning_);
    sizeForm->addRow(tr("Echelle :"), scaleRow);
    sizeForm->addRow(tr("Rééchantillonnage :"), resample_);
    right->addWidget(size);

    auto* canvas = new QGroupBox(tr("Taille de la zone de travail"));
    auto* canvasForm = new QFormLayout(canvas);
    canvasW_ = spin(QStringLiteral("exportCanvasWidth"), 1, 300000, tr(" px"));
    canvasH_ = spin(QStringLiteral("exportCanvasHeight"), 1, 300000, tr(" px"));
    canvasForm->addRow(tr("Largeur :"), canvasW_);
    canvasForm->addRow(tr("Hauteur :"), canvasH_);
    auto* resetCanvas = new QPushButton(tr("Rétablir"));
    canvasForm->addRow(resetCanvas);
    right->addWidget(canvas);

    auto* meta = new QGroupBox(tr("Métadonnées"));
    auto* metaLayout = new QVBoxLayout(meta);
    auto* none = new QRadioButton(tr("Aucune"));
    none->setObjectName(QStringLiteral("exportNoMetadata"));
    none->setChecked(true);
    copyright_ = new QRadioButton(tr("Copyright et coordonnées"));
    copyright_->setObjectName(QStringLiteral("exportCopyright"));
    metaLayout->addWidget(none);
    metaLayout->addWidget(copyright_);
    right->addWidget(meta);

    auto* color = new QGroupBox(tr("Espace colorimétrique"));
    auto* colorLayout = new QVBoxLayout(color);
    srgb_ = new QCheckBox(tr("Convertir en sRVB"));
    srgb_->setObjectName(QStringLiteral("exportSrgb"));
    embed_ = new QCheckBox(tr("Incorporer le profil colorimétrique"));
    embed_->setObjectName(QStringLiteral("exportEmbed"));
    colorLayout->addWidget(srgb_);
    colorLayout->addWidget(embed_);
    right->addWidget(color);
    right->addStretch();

    auto* buttons = new QDialogButtonBox;
    QPushButton* resetAllButton = buttons->addButton(tr("Tout rétablir"), QDialogButtonBox::ResetRole);
    export_ = buttons->addButton(tr("Exporter"), QDialogButtonBox::AcceptRole);
    buttons->addButton(tr("Annuler"), QDialogButtonBox::RejectRole);
    right->addWidget(buttons);
    main->addLayout(right);
    for (QPushButton* b : findChildren<QPushButton*>()) b->setAutoDefault(false);

    // Dernières valeurs, comme Photoshop
    format_->setCurrentIndex(std::max(0, format_->findData(settings.value(QStringLiteral("exportAs/format"), QStringLiteral("png")))));
    transparency_->setChecked(settings.value(QStringLiteral("exportAs/transparency"), true).toBool());
    smaller_->setChecked(settings.value(QStringLiteral("exportAs/smaller"), false).toBool());
    quality_->setValue(jpgStep(settings.value(QStringLiteral("exportAs/quality"), 6).toInt()));
    webpLossless_->setChecked(settings.value(QStringLiteral("exportAs/webpLossless"), true).toBool());
    webpQuality_->setValue(settings.value(QStringLiteral("exportAs/webpQuality"), 85).toInt());
    srgb_->setChecked(settings.value(QStringLiteral("exportAs/srgb"), true).toBool());
    embed_->setChecked(settings.value(QStringLiteral("exportAs/embed"), false).toBool());
    copyright_->setChecked(settings.value(QStringLiteral("exportAs/copyright"), false).toBool());
    resetAll();

    auto* timer = new QTimer(this);
    timer->setSingleShot(true);
    timer->setInterval(120);
    connect(timer, &QTimer::timeout, this, &ExportAsDialog::updatePreview);
    const auto later = [timer] { timer->start(); };
    connect(format_, &QComboBox::currentIndexChanged, this, later);
    connect(copyright_, &QRadioButton::toggled, this, later);
    connect(previewLayer_, &QComboBox::currentIndexChanged, this, &ExportAsDialog::updatePreview);
    connect(previewScale_, &QComboBox::currentIndexChanged, this, &ExportAsDialog::updatePreview);
    for (QCheckBox* c : {transparency_, smaller_, srgb_, embed_, webpLossless_}) connect(c, &QCheckBox::toggled, this, later);
    connect(quality_, &QSpinBox::valueChanged, this, later);
    connect(webpQuality_, &QSpinBox::valueChanged, this, later);
    connect(resample_, &QComboBox::currentIndexChanged, this, later);
    connect(width_, &QSpinBox::valueChanged, this, [this, later] {
        sizeEdited(true);
        later();
    });
    connect(height_, &QSpinBox::valueChanged, this, [this, later] {
        sizeEdited(false);
        later();
    });
    connect(scale_, &QDoubleSpinBox::valueChanged, this, [this, later] {
        if (syncing_) return;
        syncing_ = true;
        pixelSize_ = false;
        const double w = source_.width() * scale_->value() / 100.0, h = source_.height() * scale_->value() / 100.0;
        width_->setValue(std::max(1, int(std::lround(w))));
        height_->setValue(std::max(1, int(std::lround(h))));
        showSizeWarning(roundedSize(w) || roundedSize(h));
        canvasW_->setValue(width_->value());
        canvasH_->setValue(height_->value());
        syncing_ = false;
        later();
    });
    for (QSpinBox* s : {canvasW_, canvasH_}) connect(s, &QSpinBox::valueChanged, this, later);
    connect(resetCanvas, &QPushButton::clicked, this, [this, later] {
        canvasW_->setValue(width_->value());
        canvasH_->setValue(height_->value());
        later();
    });
    connect(resetAllButton, &QPushButton::clicked, this, [this, later] {
        resetAll();
        later();
    });
    connect(export_, &QPushButton::clicked, this, [this] {
        setProperty("playedValues", false); // l'emplacement se redemande
        accept();
    });
    state_ = new QLineEdit(this);
    state_->setObjectName(QStringLiteral("recordedState"));
    state_->hide();
    connect(state_, &QLineEdit::textChanged, this, &ExportAsDialog::setState);
    connect(format_, &QComboBox::currentIndexChanged, this, [this, meta, color] {
        const QString f = format_->currentData().toString();
        meta->setEnabled(f != QLatin1String("gif") && f != QLatin1String("ico"));
        color->setVisible(f != QLatin1String("svg")); // les couleurs SVG sont toujours en sRVB
        alphaOptions_->setVisible(f != QLatin1String("jpg"));
        smaller_->setVisible(f == QLatin1String("png"));
        jpgOptions_->setVisible(f == QLatin1String("jpg"));
        webpLossless_->setVisible(f == QLatin1String("webp"));
        webpOptions_->setVisible(f == QLatin1String("webp"));
    });
    emit format_->currentIndexChanged(format_->currentIndex());
    loadPresets();
    connect(preset_, &QComboBox::currentIndexChanged, this, [this](int row) {
        renamePreset_->setEnabled(row > 0);
        deletePreset_->setEnabled(row > 0);
        if (row <= 0) return;
        resetAll(); // la taille d'un préréglage remplace celle qui était saisie
        applySettings(named_[size_t(row - 1)].settings);
        updatePreview();
    });
    updatePreview();
}

void ExportAsDialog::loadPresets()
{
    const QByteArray text = QSettings().value(QLatin1String(kPresetKey)).toByteArray();
    bool lost = false;
    if (!text.isEmpty()) {
        const QJsonDocument json = QJsonDocument::fromJson(text);
        lost = !json.isArray();
        for (const QJsonValue& v : json.array()) {
            const QString name = v.toObject().value(QStringLiteral("name")).toString().trimmed();
            const QJsonObject settings = v.toObject().value(QStringLiteral("settings")).toObject();
            const bool taken = std::ranges::any_of(named_, [&](const Named& p) { return !p.name.compare(name, Qt::CaseInsensitive); });
            if (name.isEmpty() || name.size() > kMaxPresetName || taken || named_.size() >= kMaxPresets || !validPreset(settings)) lost = true;
            else named_.push_back({name, settings});
        }
    }
    if (lost) presetguard::keep(QLatin1String(kPresetKey), tr("Préréglages d'Exporter sous"), true);
    preset_->addItem(tr("Aucun"));
    for (const Named& p : named_) preset_->addItem(p.name);
    renamePreset_->setEnabled(false);
    deletePreset_->setEnabled(false);
}

void ExportAsDialog::storePresets(const QString& chosen)
{
    QJsonArray list;
    for (const Named& p : named_) list << QJsonObject{{QStringLiteral("name"), p.name}, {QStringLiteral("settings"), p.settings}};
    if (presetguard::mayWrite(QLatin1String(kPresetKey))) QSettings().setValue(QLatin1String(kPresetKey), QJsonDocument(list).toJson(QJsonDocument::Compact));
    const QSignalBlocker block(preset_);
    preset_->clear();
    preset_->addItem(tr("Aucun"));
    for (const Named& p : named_) preset_->addItem(p.name);
    const auto it = std::ranges::find(named_, chosen, &Named::name);
    preset_->setCurrentIndex(chosen.isEmpty() || it == named_.end() ? 0 : int(it - named_.begin()) + 1);
    renamePreset_->setEnabled(preset_->currentIndex() > 0);
    deletePreset_->setEnabled(preset_->currentIndex() > 0);
}

QString ExportAsDialog::askPresetName(const QString& title, const QString& proposed)
{
    QInputDialog ask(this);
    ask.setObjectName(QStringLiteral("exportPresetName"));
    ask.setWindowTitle(title);
    ask.setLabelText(tr("Nom :"));
    ask.setTextValue(proposed);
    if (auto* field = ask.findChild<QLineEdit*>()) field->setMaxLength(kMaxPresetName);
    return ask.exec() == QDialog::Accepted ? ask.textValue().trimmed() : QString();
}

void ExportAsDialog::savePreset()
{
    const int row = preset_->currentIndex() - 1;
    const QString name = askPresetName(tr("Enregistrer le préréglage"), row >= 0 ? named_[size_t(row)].name : QString());
    if (name.isEmpty()) return;
    QJsonObject settings = QJsonDocument::fromJson(state().toUtf8()).object();
    for (const char* key : {"target", "boards", "sizes", "canvas"}) settings.remove(QLatin1String(key));
    // Un nom déjà pris, à la casse près, remplace ce préréglage à sa place
    const auto it = std::ranges::find_if(named_, [&](const Named& p) { return !p.name.compare(name, Qt::CaseInsensitive); });
    if (it != named_.end()) {
        if (QMessageBox::question(this, tr("Enregistrer le préréglage"), tr("Le préréglage « %1 » existe déjà. Voulez-vous le remplacer ?").arg(it->name)) != QMessageBox::Yes) return;
        *it = {name, settings};
    } else if (named_.size() >= kMaxPresets) {
        QMessageBox::warning(this, tr("Enregistrer le préréglage"), tr("Vous pouvez enregistrer jusqu'à %1 préréglages.").arg(kMaxPresets));
        return;
    } else named_.push_back({name, settings});
    storePresets(name);
}

void ExportAsDialog::renamePreset()
{
    const int row = preset_->currentIndex() - 1;
    if (row < 0) return;
    const QString name = askPresetName(tr("Renommer le préréglage"), named_[size_t(row)].name);
    if (name.isEmpty()) return;
    for (size_t i = 0; i < named_.size(); ++i)
        if (i != size_t(row) && !named_[i].name.compare(name, Qt::CaseInsensitive)) {
            QMessageBox::warning(this, tr("Renommer le préréglage"), tr("Un autre préréglage porte déjà ce nom."));
            return;
        }
    named_[size_t(row)].name = name;
    storePresets(name);
}

void ExportAsDialog::addRow(double factor, const QString& suffix)
{
    auto* row = new QWidget;
    row->setObjectName(QStringLiteral("scaleRow"));
    auto* l = new QHBoxLayout(row);
    l->setContentsMargins(0, 0, 0, 0);
    auto* size = new QComboBox;
    size->setObjectName(QStringLiteral("scaleSize"));
    for (double f : kFactors) size->addItem(factorText(f), f);
    size->setCurrentIndex(std::max(0, size->findData(factor)));
    auto* text = new QLineEdit(suffix);
    text->setObjectName(QStringLiteral("scaleSuffix"));
    text->setPlaceholderText(tr("Aucun"));
    text->setFixedWidth(70);
    l->addWidget(size);
    l->addWidget(text);
    auto* remove = new QToolButton;
    remove->setIcon(icons::get(QStringLiteral("minus")));
    remove->setToolTip(tr("Supprimer cette taille"));
    remove->setAutoRaise(true);
    remove->setEnabled(rows_->count() > 0); // la première taille reste
    connect(remove, &QToolButton::clicked, this, [this, row] {
        row->hide();
        row->setParent(nullptr);
        row->deleteLater();
        rowsChanged();
        updatePreview();
    });
    l->addWidget(remove);
    rows_->addWidget(row);
    connect(size, &QComboBox::currentIndexChanged, this, &ExportAsDialog::updatePreview);
}

void ExportAsDialog::rowsChanged()
{
    if (add_) add_->setEnabled(findChildren<QWidget*>(QStringLiteral("scaleRow")).size() < kMaxScaleRows);
}

void ExportAsDialog::accept()
{
    const std::vector<size_t> which = chosen();
    if (which.empty() || !missing_.isEmpty()) {
        QString error;
        outputs({}, &error);
        QMessageBox::warning(this, tr("Exportation impossible"), error);
        return property("playedValues").toBool() ? reject() : void();
    }
    const QString base = boards_.empty() ? assets_.front().name : boardFileStems({boards_[which.front()].name}, 0).front();
    QString dir = exportFolder(session_->saveFolder(), session_->path());
    if (dir.isEmpty()) dir = QDir::homePath();
    const auto suffixes = findChildren<QLineEdit*>(QStringLiteral("scaleSuffix"));
    const bool played = property("playedValues").toBool() && !target_.isEmpty(), folder = suffixes.size() > 1 || which.size() > 1;
    QString target = played ? target_ : QString();
    if (played) {
        if (folder && !QDir().mkpath(target)) target.clear();
    } else if (!folder) {
        target = QFileDialog::getSaveFileName(this, tr("Exporter"), startFile(dir, base + suffixes[0]->text() + QLatin1Char('.') + suffix()),
                                              QStringLiteral("%1 (*.%2)").arg(format_->currentText(), suffix()));
    } else {
        target = QFileDialog::getExistingDirectory(this, tr("Choisir un dossier pour les fichiers exportés"), startFolder(dir));
    }
    if (target.isEmpty()) return played ? reject() : void();
    QString error;
    if (!exportTo(target, &error)) {
        QMessageBox::warning(this, tr("Exportation impossible"), error);
        return played ? reject() : void();
    }
    target_ = QFileInfo(target).absoluteFilePath();
    if (!played) {
        session_->setSaveFolder(folder ? target_ : QFileInfo(target_).path());
        rememberExportFolder(session_->saveFolder());
    }
    {
        const QSignalBlocker block(state_);
        state_->setText(state());
    }
    QDialog::accept();
}

QString ExportAsDialog::state() const
{
    QJsonArray sizes;
    const auto factors = findChildren<QComboBox*>(QStringLiteral("scaleSize"));
    const auto suffixes = findChildren<QLineEdit*>(QStringLiteral("scaleSuffix"));
    for (int i = 0; i < factors.size(); ++i) sizes << QJsonArray{factors[i]->currentData().toDouble(), suffixes.value(i)->text()};
    QJsonObject o{{QStringLiteral("target"), target_}, {QStringLiteral("sizes"), sizes}, {QStringLiteral("format"), suffix()},
                  {QStringLiteral("transparency"), transparency_->isChecked()}, {QStringLiteral("smaller"), smaller_->isChecked()}, {QStringLiteral("quality"), quality_->value()},
                  {QStringLiteral("webpLossless"), webpLossless_->isChecked()}, {QStringLiteral("webpQuality"), webpQuality_->value()},
                  {QStringLiteral("resample"), resample_->currentData().toInt()}, {QStringLiteral("copyright"), copyright_->isChecked()},
                  {QStringLiteral("srgb"), srgb_->isChecked()}, {QStringLiteral("embed"), embed_->isChecked()}};
    if (!boards_.empty()) {
        QJsonArray boards;
        for (const size_t i : chosen()) boards << QJsonArray{boards_[i].name, boards_[i].above};
        o.insert(QStringLiteral("boards"), boards);
    }
    // Une échelle vaut pour tout document ; des pixels saisis restent des pixels
    if (pixelSize_) o.insert(QStringLiteral("width"), width_->value());
    else o.insert(QStringLiteral("scale"), scale_->value());
    if (canvasW_->value() != width_->value() || canvasH_->value() != height_->value()) o.insert(QStringLiteral("canvas"), QJsonArray{canvasW_->value(), canvasH_->value()});
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

void ExportAsDialog::setState(const QString& text)
{
    const QJsonObject o = QJsonDocument::fromJson(text.toUtf8()).object();
    if (o.isEmpty()) return;
    target_ = o.value(QStringLiteral("target")).toString();
    if (const QJsonArray boards = o.value(QStringLiteral("boards")).toArray(); !boards.isEmpty()) {
        // Les plans de l'étape, par leur nom et leur rang parmi ceux du même nom ; un plan absent arrête l'étape
        missing_.clear();
        std::vector<bool> on(boards_.size(), false);
        for (const QJsonValue& v : boards) {
            const Board wanted{v.toArray().at(0).toString(), v.toArray().at(1).toInt()};
            const auto it = std::ranges::find_if(boards_, [&](const Board& b) { return b.name == wanted.name && b.above == wanted.above; });
            if (it != boards_.end()) on[size_t(it - boards_.begin())] = true;
            else missing_ = wanted.name;
        }
        if (boardList_) {
            const QSignalBlocker block(boardList_);
            for (size_t i = 0; i < on.size(); ++i) boardList_->item(int(i))->setCheckState(on[i] ? Qt::Checked : Qt::Unchecked);
        }
        boardsTicked();
    } else if (!boards_.empty()) { // une étape d'avant la liste : la réunion des plans, dans un seul fichier
        boards_.clear();
        assets_ = {whole_};
        boardList_->hide();
        boardsTicked();
    }
    if (const QJsonArray sizes = o.value(QStringLiteral("sizes")).toArray(); !sizes.isEmpty() && sizes.size() <= 100) {
        for (QWidget* row : findChildren<QWidget*>(QStringLiteral("scaleRow"))) {
            row->hide();
            row->setParent(nullptr);
            row->deleteLater();
            rows_->removeWidget(row);
        }
        for (const QJsonValue& size : sizes) addRow(size.toArray().at(0).toDouble(1), size.toArray().at(1).toString());
        rowsChanged();
    }
    applySettings(o);
    if (const QJsonArray canvas = o.value(QStringLiteral("canvas")).toArray(); canvas.size() == 2) {
        canvasW_->setValue(canvas.at(0).toInt(canvasW_->value()));
        canvasH_->setValue(canvas.at(1).toInt(canvasH_->value()));
    }
    updatePreview();
}

void ExportAsDialog::applySettings(const QJsonObject& o)
{
    const auto check = [&](QCheckBox* box, const char* key) { box->setChecked(o.value(QLatin1String(key)).toBool(box->isChecked())); };
    const auto choose = [](QComboBox* box, const QVariant& data) {
        if (const int i = box->findData(data); i >= 0) box->setCurrentIndex(i);
    };
    choose(format_, o.value(QStringLiteral("format")).toString());
    check(transparency_, "transparency");
    check(smaller_, "smaller");
    check(webpLossless_, "webpLossless");
    check(srgb_, "srgb");
    check(embed_, "embed");
    quality_->setValue(o.value(QStringLiteral("quality")).toInt(quality_->value()));
    webpQuality_->setValue(o.value(QStringLiteral("webpQuality")).toInt(webpQuality_->value()));
    choose(resample_, o.value(QStringLiteral("resample")).toInt());
    (o.value(QStringLiteral("copyright")).toBool() ? copyright_ : findChild<QRadioButton*>(QStringLiteral("exportNoMetadata")))->setChecked(true);
    if (o.contains(QStringLiteral("width"))) {
        // Même largeur que celle du document : la saisie compte quand même
        width_->setValue(o.value(QStringLiteral("width")).toInt(width_->value()));
        pixelSize_ = true;
    } else scale_->setValue(o.value(QStringLiteral("scale")).toDouble(100));
}

void ExportAsDialog::resetAll()
{
    syncing_ = true;
    pixelSize_ = false;
    showSizeWarning(false);
    // De 1 à 7500 % de l'image, et 300 000 pixels au plus
    width_->setRange(sideMin(source_.width()), sideMax(source_.width()));
    height_->setRange(sideMin(source_.height()), sideMax(source_.height()));
    scale_->setMaximum(std::min(7500.0, std::floor(100.0 * kMaxSide / std::max(source_.width(), source_.height()))));
    width_->setValue(source_.width());
    height_->setValue(source_.height());
    scale_->setValue(100);
    canvasW_->setValue(source_.width());
    canvasH_->setValue(source_.height());
    resample_->setCurrentIndex(resample_->findData(static_cast<int>(img::Resample::BicubicAutomatic)));
    syncing_ = false;
}

// Largeur et hauteur restent proportionnelles ; l'échelle et la zone de travail suivent
void ExportAsDialog::sizeEdited(bool fromWidth)
{
    if (syncing_ || source_.isNull()) return;
    syncing_ = true;
    pixelSize_ = true;
    // Le côté saisi garde l'autre dans ses bornes : 100 × 10 000 prend au plus 3 000 px de large
    QSpinBox* edited = fromWidth ? width_ : height_;
    const int from = fromWidth ? source_.width() : source_.height(), other = fromWidth ? source_.height() : source_.width();
    const int most = std::max(edited->minimum(), int(std::floor(double(sideMax(other)) * from / other)));
    const bool limited = edited->value() > most;
    if (limited) edited->setValue(most);
    showSizeWarning(limited || roundedSize(double(other) * edited->value() / from));
    const double k = fromWidth ? double(width_->value()) / source_.width() : double(height_->value()) / source_.height();
    if (fromWidth) height_->setValue(std::max(1, int(std::lround(source_.height() * k))));
    else width_->setValue(std::max(1, int(std::lround(source_.width() * k))));
    scale_->setValue(k * 100);
    canvasW_->setValue(width_->value());
    canvasH_->setValue(height_->value());
    syncing_ = false;
}

void ExportAsDialog::showSizeWarning(bool on) { sizeWarning_->setVisible(on); }

QString ExportAsDialog::suffix() const { return format_->currentData().toString(); }

// L'image à la taille demandée (× factor), posée au centre de la zone de travail ; sans transparence, sur du blanc
QImage ExportAsDialog::rendered(const QImage& source, QRect image, QSize canvas, bool transparent, bool nearest) const
{
    const int w = image.width(), h = image.height();
    QImage scaled;
    if (w == source.width() && h == source.height()) {
        scaled = source.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    } else {
        img::Document d = documentOf(source);
        img::resizeDocument(d, w, h, nearest ? img::Resample::Nearest : static_cast<img::Resample>(resample_->currentData().toInt()));
        scaled = QImage(w, h, QImage::Format_RGBA8888_Premultiplied);
        if (scaled.isNull()) return {};
        scaled.fill(Qt::transparent);
        const img::Layer& l = d.layer(0);
        l.pixels.readRect({-l.x, -l.y, w, h}, scaled.bits(), scaled.bytesPerLine());
    }
    if (scaled.isNull()) return {};
    if (transparent && image.size() == canvas) return scaled;
    QImage out(canvas, QImage::Format_RGBA8888_Premultiplied);
    if (out.isNull()) return {};
    out.fill(transparent ? QColor(Qt::transparent) : QColor(Qt::white));
    QPainter p(&out);
    p.drawImage(image.topLeft(), scaled);
    p.end();
    return out;
}

std::optional<img::web::Indexed> documentEntries(const QImage& image, const img::DocumentColor& color, std::optional<QPoint> origin,
                                                 const img::IccProfilePtr& toSrgb)
{
    const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
    if (rgba.isNull()) return std::nullopt;
    img::DocumentColor from = color;
    if (!origin) from.indices = nullptr; // les couleurs seules désignent encore les entrées
    const QPoint at = origin.value_or(QPoint());
    auto kept = img::web::keepEntries(rgba.constBits(), rgba.width(), rgba.height(), static_cast<size_t>(rgba.bytesPerLine()), from, at.x(), at.y());
    if (kept && toSrgb) {
        QImage table(static_cast<int>(kept->palette.size()), 1, QImage::Format_RGBA8888);
        for (int i = 0; i < table.width(); ++i) {
            const img::Rgb8& c = kept->palette[static_cast<size_t>(i)];
            table.setPixel(i, 0, qRgb(c[0], c[1], c[2]));
        }
        imageio::convertToSrgb(table, toSrgb);
        for (int i = 0; i < table.width(); ++i) {
            const QRgb c = table.pixel(i, 0);
            kept->palette[static_cast<size_t>(i)] = {static_cast<uint8_t>(qRed(c)), static_cast<uint8_t>(qGreen(c)), static_cast<uint8_t>(qBlue(c))};
        }
        kept->table = kept->palette;
    }
    return kept;
}

namespace {

QByteArray encodeIndexed(const QImage& image, const ExportEncoding& e, const img::IccProfilePtr& profile, std::optional<img::web::Indexed> kept, QString* error)
{
    const bool gif = e.format == QLatin1String("gif");
    if (gif && (image.width() > 65535 || image.height() > 65535)) {
        if (error) *error = QObject::tr("Les dimensions d’un GIF ne peuvent pas dépasser 65 535 pixels.");
        return {};
    }
    if (!kept) {
        img::web::Settings settings;
        settings.format = gif ? img::web::Format::Gif : img::web::Format::Png8;
        settings.transparency = e.transparency;
        // Cache blanc du GIF. En PNG-8, les pixels retenus conservent leur propre couleur.
        if (!gif) settings.matte.reset();
        auto pixels = imageio::rgbaFloats(image);
        // Ordre des calculs de la fusion normale de PhotoCraft sur fond transparent.
        // Un écart d’un seul bit en flottant se propage par diffusion du tramage.
        if (settings.transparency && image.hasAlphaChannel()) {
            for (auto& pixel : pixels) {
                const float alpha = pixel[3];
                if (alpha <= 0 || alpha >= 1) continue;
                const float inverse = 1.f / alpha;
                for (size_t c = 0; c < 3; ++c) pixel[c] = (pixel[c] * alpha) * inverse;
            }
        }
        std::string why;
        kept = img::web::reduce(std::move(pixels), image.width(), settings, {}, {}, &why);
        if (kept->palette.empty()) {
            if (error) *error = why.empty() ? QObject::tr("Image trop grande.") : QString::fromStdString(why);
            return {};
        }
    }
    const img::web::Indexed& indexed = *kept;
    std::vector<uint8_t> data;
    if (gif) {
        std::vector<img::Rgba8> palette;
        palette.reserve(indexed.palette.size());
        for (const auto& c : indexed.palette) palette.push_back({c[0], c[1], c[2], 255});
        data = img::encodeGif(image.width(), image.height(), indexed.indices, palette, indexed.transparent);
    } else {
        img::web::PngExtras extras;
        if (e.embed) extras.icc = (profile ? profile : img::IccProfile::builtin("srgb"))->bytes();
        if (!e.metadata.empty()) extras.xmp = fileInfoXmp(e.metadata).toStdString();
        extras.dpi = image.dotsPerMeterX() * 0.0254;
        data = img::web::encodeIndexedPng(image.width(), image.height(), indexed.indices, indexed.palette, indexed.transparent, false, extras);
    }
    if (data.empty() && error) *error = QObject::tr("Impossible d’encoder les couleurs indexées.");
    return QByteArray(reinterpret_cast<const char*>(data.data()), qsizetype(data.size()));
}

} // namespace

QByteArray encodeExport(QImage image, const ExportEncoding& e, QImage* decoded, QString* error)
{
    if (decoded) *decoded = {};
    if (error) error->clear();
    const QString f = e.format;
    const bool transparent = f != QLatin1String("jpg") && e.transparency;
    if (!transparent && image.hasAlphaChannel()) { // sans transparence : sur du blanc
        QImage opaque(image.size(), QImage::Format_RGBA8888_Premultiplied);
        opaque.fill(Qt::white);
        QPainter(&opaque).drawImage(0, 0, image);
        opaque.setDotsPerMeterX(image.dotsPerMeterX());
        opaque.setDotsPerMeterY(image.dotsPerMeterY());
        image = opaque;
    }
    if (e.dpi > 0 && f != QLatin1String("webp")) {
        image.setDotsPerMeterX(static_cast<int>(std::lround(e.dpi / 0.0254)));
        image.setDotsPerMeterY(image.dotsPerMeterX());
    }
    const bool indexed = f == QLatin1String("gif") || (f == QLatin1String("png") && e.smaller);
    img::IccProfilePtr profile = e.profile;
    std::optional<img::web::Indexed> kept;
    if (indexed && e.indexed) kept = documentEntries(image, *e.indexed, e.origin, e.srgb ? profile : nullptr);
    // La palette est en RVB, même pour une image en niveaux de gris.
    if (profile && (e.srgb || (profile->space() == img::IccSpace::Gray && (indexed || f == QLatin1String("webp") || f == QLatin1String("ico") || image.hasAlphaChannel())))) {
        imageio::convertToSrgb(image, profile);
        profile = nullptr;
    }
    const bool gray = profile && profile->space() == img::IccSpace::Gray;
    QByteArray bytes;
    if (indexed) {
        bytes = encodeIndexed(image, e, profile, std::move(kept), error);
    } else {
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        const bool webp = f == QLatin1String("webp"), ico = f == QLatin1String("ico");
        QImageWriter writer(&buffer, webp ? imageio::kWebpFormat : f == QLatin1String("jpg") ? "jpeg" : ico ? "ico" : "png");
        if (f == QLatin1String("jpg")) {
            image = image.convertToFormat(gray ? QImage::Format_Grayscale8 : QImage::Format_RGB888);
        } else if (ico) {
            image = image.convertToFormat(QImage::Format_ARGB32);
        } else if (webp) {
            image = image.convertToFormat(QImage::Format_RGBA8888);
            writer.setSubType(e.webpLossless ? "lossless" : "lossy");
            writer.setQuality(e.quality);
        } else {
            image = image.convertToFormat(transparent ? QImage::Format_RGBA8888 : gray ? QImage::Format_Grayscale8 : QImage::Format_RGB888);
            for (int y = 0; e.layer && transparent && y < image.height(); ++y)
                for (uchar *p = image.scanLine(y), *end = p + image.width() * 4; p < end; p += 4)
                    if (!p[3]) p[0] = p[1] = p[2] = 255;
        }
        // Seuls les champs choisis peuvent partir, même si les pixels viennent directement d’un fichier.
        if (!image.textKeys().isEmpty()) {
            const QImage pixels(image.constBits(), image.width(), image.height(), image.bytesPerLine(), image.format());
            QImage clean = pixels.copy();
            clean.setDotsPerMeterX(image.dotsPerMeterX());
            clean.setDotsPerMeterY(image.dotsPerMeterY());
            image = std::move(clean);
        }
        image.setColorSpace(QColorSpace());
        if (e.embed) imageio::tag(image, profile ? profile : img::IccProfile::builtin("srgb"));
        else if (image.colorSpace().isValid()) image.setColorSpace({});
        // Conserver aussi le commentaire de copyright pour les lecteurs JPEG sans XMP.
        const bool meta = !e.metadata.empty();
        if (webp && meta) image.setText(QString::fromLatin1(kXmpKey), fileInfoXmp(e.metadata));
        if (f == QLatin1String("jpg")) {
            imageio::WriteOptions options;
            options.quality = e.quality;
            options.comment = QString::fromStdString(e.metadata.copyright);
            options.jpegFormat = e.progressive ? imageio::JpegFormat::Progressive : imageio::JpegFormat::Baseline;
            options.jpegRestarts = false;
            // Chrominance entière dès le cran 5, ou au-delà de 50 % (PhotoCraft #13722, #4823)
            options.jpegFullChroma = e.jpgStep ? e.jpgStep >= 5 : e.quality > 50;
            // Tables du cran 6 relevées dans Photoshop, dont aucune qualité sur 100 n'approche (PhotoCraft #13722)
            if (e.jpgStep == 6) options.jpegRows = {{{2, 2, 2, 2, 3, 4, 5, 6}, {3, 3, 5, 9, 13, 15, 15, 15}}};
            bytes = imageio::jpegImage(image, !e.embed ? nullptr : profile ? profile : img::IccProfile::builtin("srgb"), image.dotsPerMeterX() * 0.0254, options);
            if (bytes.isEmpty()) {
                if (error) *error = ExportAsDialog::tr("L'image n'a pas pu être encodée.");
                return {};
            }
        } else if (!writer.write(image)) {
            if (error) *error = writer.errorString();
            return {};
        }
        buffer.close();
        if (meta && f == QLatin1String("png")) bytes = pngWithXmp(bytes, e.metadata);
        if (meta && f == QLatin1String("jpg")) bytes = jpegWithXmp(std::move(bytes), fileInfoXmp(e.metadata).toUtf8(), error);
    }
    if (decoded) {
        QImage back;
        back.loadFromData(bytes, f == QLatin1String("webp") ? imageio::kWebpFormat : nullptr);
        if (back.isNull() && f == QLatin1String("gif")) { // sans lecteur GIF dans Qt : notre propre lecture
            int w = 0, h = 0, tr = -1;
            std::vector<uint8_t> idx;
            std::vector<img::Rgba8> pal;
            if (img::decodeGif(std::vector<uint8_t>(bytes.begin(), bytes.end()), w, h, idx, pal, tr)) {
                back = QImage(w, h, QImage::Format_ARGB32);
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x) {
                        const uint8_t v = idx[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)];
                        const img::Rgba8 c = v < pal.size() ? pal[v] : img::Rgba8{0, 0, 0, 255};
                        back.setPixel(x, y, v == tr ? qRgba(0, 0, 0, 0) : qRgba(c.r, c.g, c.b, 255));
                    }
            }
        }
        *decoded = back;
    }
    return bytes;
}

QByteArray ExportAsDialog::encoded(double factor, QImage* decoded) const
{
    const std::vector<size_t> which = chosen();
    return encodedFrom(assets_[which.empty() ? 0 : which.front()], factor, decoded);
}

std::vector<size_t> ExportAsDialog::chosen() const
{
    std::vector<size_t> out;
    for (size_t i = 0; i < assets_.size(); ++i)
        if (boards_.empty() || boardList_->item(int(i))->checkState() == Qt::Checked) out.push_back(i);
    return out;
}

void ExportAsDialog::boardsTicked()
{
    const std::vector<size_t> which = chosen();
    {
        const QSignalBlocker block(previewLayer_);
        previewLayer_->clear();
        for (const size_t i : which) previewLayer_->addItem(assets_[i].name, int(i));
    }
    previewLayer_->setVisible(which.size() > 1);
    if (export_) export_->setEnabled(!which.empty());
    updatePreview();
}

QByteArray ExportAsDialog::encodedFrom(const Session::LayerAsset& asset, double factor, QImage* decoded, QImage* original, QString* error) const
{
    const QImage& source = asset.image;
    // Un autre calque de la sélection : sa propre taille à l'échelle, ou la taille saisie en pixels
    const bool own = pixelSize_ || source.size() == source_.size();
    double iw = own ? width_->value() : std::lround(source.width() * scale_->value() / 100), ih = own ? height_->value() : std::lround(source.height() * scale_->value() / 100);
    if (!boards_.empty()) { // chaque plan garde ses proportions, à l'échelle de la taille saisie
        const double k = pixelSize_ ? double(width_->value()) / source_.width() : scale_->value() / 100;
        iw = std::max(1., std::round(source.width() * k));
        ih = std::max(1., std::round(source.height() * k));
    }
    const bool follows = canvasW_->value() == width_->value() && canvasH_->value() == height_->value();
    const int w = std::max(1, int(std::lround(iw * factor))), h = std::max(1, int(std::lround(ih * factor)));
    const int cw = follows ? w : std::max(1, int(std::lround(canvasW_->value() * factor))), ch = follows ? h : std::max(1, int(std::lround(canvasH_->value() * factor)));
    const QRect target((cw - w) / 2, (ch - h) / 2, w, h);
    const QSize canvas(cw, ch);
    ExportEncoding e;
    e.dpi = session_->doc().resolution;
    e.layer = asset.layer >= 0;
    e.format = suffix();
    e.transparency = transparency_->isChecked();
    e.smaller = smaller_->isChecked();
    e.webpLossless = webpLossless_->isChecked();
    e.quality = e.format == QLatin1String("webp") ? webpQuality_->value() : kJpgQuality[std::clamp(quality_->value(), 1, 7) - 1];
    if (e.format == QLatin1String("jpg")) e.jpgStep = std::clamp(quality_->value(), 1, 7);
    e.embed = embed_->isChecked();
    e.srgb = srgb_->isChecked();
    e.profile = imageio::shownProfile(session_->doc());
    e.progressive = e.format == QLatin1String("jpg"); // à toutes les qualités (PhotoCraft #13724)
    if (copyright_->isChecked()) e.metadata = copyrightAndContact(session_->doc().info); // « Copyright et coordonnées »
    // Couleurs indexées : à sa taille, ou réduit au plus proche sans conversion en sRVB, le document garde ses entrées (PhotoCraft)
    const bool sameSize = w == source.width() && h == source.height();
    if (session_->doc().color.format.mode == img::ColorMode::Indexed && (sameSize || !e.srgb)) {
        e.indexed = session_->doc().color;
        if (sameSize) e.origin = asset.origin - target.topLeft();
    }
    const bool transparent = e.format != QLatin1String("jpg") && e.transparency;
    const bool svg = e.format == QLatin1String("svg");
    if (e.format == QLatin1String("ico") && (cw > kIcoSide || ch > kIcoSide)) {
        if (error) *error = follows ? tr("Le format ICO est limité à 256 × 256 pixels ; réduisez l'échelle.") : tr("Le format ICO est limité à 256 × 256 pixels ; réduisez la zone de travail.");
        if (original) *original = rendered(source, target, canvas, true);
        return {};
    }
    QImage image;
    if (original || !svg) image = rendered(source, target, canvas, transparent, e.indexed.has_value());
    if (original) *original = image;
    if (!svg) return encodeExport(image, e, decoded, error);

    auto artwork = svgexport::artwork(session_->doc(), asset, target, canvas);
    if (!artwork.pixels.isNull()) {
        artwork.pixels = artwork.paths.isEmpty() && !image.isNull() ? image : rendered(artwork.pixels, target, canvas, transparent);
        if (artwork.pixels.isNull()) {
            if (error) *error = tr("Impossible de redimensionner l’image.");
            return {};
        }
    }
    return svgexport::encode(artwork, source.size(), target, canvas, e, decoded, error);
}

void ExportAsDialog::viewChanged()
{
    const QSignalBlocker block(zoom_);
    // Le déplacement à la molette peut produire un taux absent de la liste.
    if (zoom_->count() > int(std::size(exportui::kZooms)) + 1) zoom_->removeItem(zoom_->count() - 1);
    const double zoom = view_.fit ? 0 : view_.zoom;
    int index = zoom_->findData(zoom);
    if (index < 0) {
        index = zoom_->count();
        zoom_->addItem(QStringLiteral("%1 %").arg(QLocale().toString(zoom * 100, 'g', 4)), zoom);
    }
    zoom_->setCurrentIndex(index);
    original_->update();
    preview_->update();
}

void ExportAsDialog::updatePreview()
{
    const auto sizes = findChildren<QComboBox*>(QStringLiteral("scaleSize"));
    const int choice = std::clamp(previewScale_->currentIndex(), 0, std::max(0, int(sizes.size()) - 1));
    {
        const QSignalBlocker block(previewScale_);
        previewScale_->clear();
        for (auto* box : sizes) previewScale_->addItem(box->currentText(), box->currentData());
        previewScale_->setCurrentIndex(choice);
        previewScale_->setVisible(sizes.size() > 1);
    }
    const double factor = sizes.isEmpty() ? 1.0 : sizes[choice]->currentData().toDouble();
    if (previewLayer_->count() == 0) { // aucun plan coché
        original_->setPicture({}, {});
        preview_->setPicture({}, {});
        info_->clear();
        return;
    }
    const auto& source = assets_[size_t(std::max(0, previewLayer_->currentData().toInt()))];
    QImage decoded, before;
    QString error;
    const QByteArray bytes = encodedFrom(source, factor, &decoded, &before, &error);
    const auto profile = imageio::shownProfile(session_->doc());
    imageio::convertToSrgb(before, profile);
    if (!decoded.isNull() && embed_->isChecked() && !srgb_->isChecked() && suffix() != QLatin1String("gif") && suffix() != QLatin1String("svg") && suffix() != QLatin1String("ico") && profile
        && profile->space() == img::IccSpace::Rgb) imageio::convertToSrgb(decoded, profile);
    const QSize old = preview_->output();
    const QSize out = before.size();
    if (!view_.fit && !old.isEmpty() && old != out) {
        view_.cx *= double(out.width()) / old.width();
        view_.cy *= double(out.height()) / old.height();
    }
    original_->setPicture(before, out);
    original_->setCaption(tr("Original"), tr("Avant compression"));
    preview_->setPicture(decoded, out);
    preview_->setCaption(tr("Exportation"), decoded.isNull() ? tr("Aperçu indisponible") : format_->currentText());
    info_->setText(!error.isEmpty() ? error : tr("%1 × %2 px · %3").arg(out.width()).arg(out.height()).arg(QLocale().formattedDataSize(bytes.size())));
}

bool ExportAsDialog::exportTo(const QString& target, QString* error)
{
    const bool played = property("playedValues").toBool();
    if (!played) { // une étape rejouée laisse les réglages retenus (PhotoCraft)
        QSettings settings;
        settings.setValue(QStringLiteral("exportAs/format"), suffix());
        settings.setValue(QStringLiteral("exportAs/transparency"), transparency_->isChecked());
        settings.setValue(QStringLiteral("exportAs/smaller"), smaller_->isChecked());
        settings.setValue(QStringLiteral("exportAs/quality"), quality_->value());
        settings.setValue(QStringLiteral("exportAs/webpQuality"), webpQuality_->value());
        settings.setValue(QStringLiteral("exportAs/webpLossless"), webpLossless_->isChecked());
        settings.setValue(QStringLiteral("exportAs/embed"), embed_->isChecked());
        settings.setValue(QStringLiteral("exportAs/srgb"), srgb_->isChecked());
        settings.setValue(QStringLiteral("exportAs/copyright"), copyright_->isChecked());
        settings.setValue(QStringLiteral("exportAs/scaleAll"), QJsonDocument(QJsonDocument::fromJson(state().toUtf8()).object().value(QStringLiteral("sizes")).toArray()).toJson(QJsonDocument::Compact));
    }
    const std::vector<Output> files = outputs(target, error);
    if (files.empty()) return false;
    const bool folder = files.size() > 1;
    // Plusieurs tailles du document ou d'un calque : seul un dossier a été choisi, rien de ce qui s'y trouve n'est remplacé
    // (PhotoCraft #15028)
    const bool fresh = folder && !played && boards_.empty() && assets_.size() == 1;
    const auto taken = [](const QString& path) { return QFileInfo::exists(path) || QFileInfo(path).isSymLink(); };
    const QString exists = tr("« %1 » existe déjà ; rien n'a été écrit. Choisissez un autre dossier ou changez le suffixe.");
    if (fresh)
        for (const Output& f : files)
            if (taken(f.path)) {
                if (error) *error = exists.arg(QDir::toNativeSeparators(f.path));
                return false;
            }
    // Dans un dossier, ou à une étape rejouée, rien n'a demandé avant de remplacer : les originaux restent
    if (folder || played)
        for (const Output& f : files) {
            const QString name = QFileInfo(f.path).fileName();
            QString kept;
            if (rawio::isRawFile(f.path))
                kept = QCoreApplication::translate("MainWindow", "« %1 » est une photo RAW, qu'Imagine ne remplace pas. Enregistrez dans un autre fichier.").arg(name);
            else if (folder && !session_->path().isEmpty() && QFileInfo(f.path) == QFileInfo(session_->path()))
                kept = QCoreApplication::translate("MainWindow", "« %1 » est le fichier du document : choisissez un autre dossier pour la copie.").arg(name);
            if (kept.isEmpty()) continue;
            if (error) *error = kept;
            return false;
        }
    int written = 0;
    const auto failed = [&](const QString& why) {
        if (error) *error = written ? tr("%1\n%n fichier(s) écrit(s) avant l'erreur.", nullptr, written).arg(why) : why;
        return false;
    };
    for (const auto& [asset, factor, path] : files) {
        QString why;
        const QByteArray bytes = encodedFrom(assets_[asset], factor, nullptr, nullptr, &why);
        if (bytes.isEmpty()) return failed(why);
        // Un fichier apparu depuis le contrôle, pendant l'encodage par exemple, reste aussi (PhotoCraft #19404)
        if (fresh && taken(path)) return failed(tr("« %1 » existe déjà.").arg(QDir::toNativeSeparators(path)));
        if (folder && QFileInfo(path).isSymLink()) QFile::remove(path); // seul le dossier a été choisi : on n'écrit pas au bout d'un lien
        QSaveFile out(path);
        if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit())
            return failed(tr("« %1 » n'a pas pu être écrit :\n%2").arg(QFileInfo(path).fileName(), out.errorString()));
        ++written;
    }
    return true;
}

std::vector<ExportAsDialog::Output> ExportAsDialog::outputs(const QString& target, QString* error) const
{
    const auto fail = [&](const QString& why) {
        if (error) *error = why;
        return std::vector<Output>{};
    };
    if (!missing_.isEmpty()) return fail(tr("Le plan de travail « %1 » n'est pas dans ce document.").arg(missing_));
    const auto sizes = findChildren<QComboBox*>(QStringLiteral("scaleSize"));
    const auto suffixes = findChildren<QLineEdit*>(QStringLiteral("scaleSuffix"));
    const std::vector<size_t> which = chosen();
    if (which.empty()) return fail(tr("Aucun plan de travail n'est coché."));
    if (which.size() == 1 && sizes.size() == 1)
        return {{which.front(), sizes[0]->currentData().toDouble(), QFileInfo(target).suffix().isEmpty() ? target + QLatin1Char('.') + suffix() : target}};
    QStringList stems;
    if (boards_.empty()) {
        for (const size_t i : which) stems << assets_[i].name;
    } else {
        QStringList names;
        for (const size_t i : which) names << boards_[i].name;
        qsizetype longest = 0;
        for (const QLineEdit* s : suffixes) longest = std::max(longest, s->text().toUtf8().size());
        stems = boardFileStems(names, int(2 + suffix().size() + longest)); // le point, et l'octet d'un nom de périphérique
    }
    std::vector<Output> out;
    QSet<QString> taken;
    for (size_t k = 0; k < which.size(); ++k)
        for (int i = 0; i < sizes.size(); ++i) {
            // Rien n'est écrit si un nom ne va pas ; un signe qu'un nom de fichier ne peut pas avoir devient « _ » (PhotoCraft #13734)
            QString name = stems[qsizetype(k)] + QString(suffixes.value(i)->text()).replace(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f<>:\"/\\\\|?*]")), QStringLiteral("_"))
                           + QLatin1Char('.') + suffix();
            if (!boards_.empty()) {
                name = deviceSafe(name);
                if (name.toUtf8().size() > kMaxExportName) return fail(tr("Le nom de fichier « %1 » serait trop long ; raccourcissez le suffixe.").arg(name));
            }
            if (taken.contains(fileKey(name))) return fail(tr("Deux tailles donneraient le même fichier « %1 » ; donnez un suffixe à chacune.").arg(name));
            taken.insert(fileKey(name));
            out.push_back({which[k], sizes[i]->currentData().toDouble(), QDir(target).filePath(name)});
        }
    return out;
}

bool runExportAs(QWidget* parent, Session* session, bool layer)
{
    if (layer && session->selectedAssets().empty()) {
        QMessageBox::warning(parent, QObject::tr("Exportation impossible"), QObject::tr("Le calque n'a aucun pixel visible."));
        return false;
    }
    ExportAsDialog dlg(parent, session, layer);
    return dlg.exec() == QDialog::Accepted;
}
