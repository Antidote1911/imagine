#include "mergehdr.h"
#include "startfolder.h"

#include "core/color.h"
#include "curveeditor.h"
#include "hdrpresets.h"
#include "imageio.h"
#include "psdfiles.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace mergehdr {

namespace {
const char* kGroup = "mergeHdr";

// Nombre tapé avec un point ou une virgule ; « f/ » permis devant une ouverture
std::optional<double> number(QString text)
{
    text = text.trimmed();
    if (text.startsWith(QLatin1String("f/"), Qt::CaseInsensitive)) text = text.mid(2);
    bool ok = false;
    const double v = text.replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
    if (!ok || !std::isfinite(v)) return std::nullopt;
    return v;
}
} // namespace

std::optional<double> evOf(double t, double f, double iso)
{
    if (!(std::isfinite(t) && std::isfinite(f) && std::isfinite(iso)) || t <= 0 || f <= 0 || iso <= 0) return std::nullopt;
    const double n = std::max(f, 0.1);
    const double factor = t * iso / 100 / (n * n);
    if (!std::isfinite(factor) || factor <= 0) return std::nullopt;
    const double ev = std::log2(factor);
    if (!std::isfinite(ev)) return std::nullopt;
    return ev;
}

std::optional<double> seconds(const QString& text)
{
    const QString t = text.trimmed();
    std::optional<double> v;
    if (const int slash = t.indexOf(QLatin1Char('/')); slash >= 0) {
        const auto n = number(t.left(slash)), d = number(t.mid(slash + 1));
        if (n && d && *d != 0) v = *n / *d;
    } else {
        v = number(t);
    }
    if (!v || !std::isfinite(*v) || *v <= 0) return std::nullopt;
    return v;
}

img::HdrPreset Settings::preset() const
{
    img::HdrPreset p{tone, otherExposure, otherGamma, reserved};
    if (tone.method == img::HdrToning::Method::ExposureGamma) {
        std::swap(p.tone.exposure, p.globalExposure);
        std::swap(p.tone.gamma, p.globalGamma);
    }
    return p;
}

void Settings::setPreset(const img::HdrPreset& p)
{
    tone = p.tone;
    reserved = p.reserved;
    otherExposure = p.globalExposure;
    otherGamma = p.globalGamma;
    if (tone.method == img::HdrToning::Method::ExposureGamma) {
        std::swap(tone.exposure, otherExposure);
        std::swap(tone.gamma, otherGamma);
    }
}

void Settings::save() const
{
    QSettings s;
    s.beginGroup(QLatin1String(kGroup));
    s.setValue(QStringLiteral("removeGhosts"), removeGhosts);
    s.setValue(QStringLiteral("mode"), mode);
    const auto data = img::writeHdt(preset());
    if (!data.empty())
        s.setValue(QStringLiteral("tonePreset"), QByteArray(reinterpret_cast<const char*>(data.data()), static_cast<qsizetype>(data.size())));
}

Settings Settings::load()
{
    Settings r;
    QSettings s;
    s.beginGroup(QLatin1String(kGroup));
    r.removeGhosts = s.value(QStringLiteral("removeGhosts"), false).toBool();
    r.mode = s.value(QStringLiteral("mode"), 16).toInt();
    if (r.mode != 32 && r.mode != 8) r.mode = 16;
    const auto bytes = s.value(QStringLiteral("tonePreset")).toByteArray();
    if (const auto p = img::readHdt({reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size())})) {
        r.setPreset(*p);
        return r;
    }
    // Réglages des versions antérieures à la prise en charge des fichiers .hdt.
    r.tone.method = static_cast<img::HdrToning::Method>(std::clamp(s.value(QStringLiteral("method"), 0).toInt(), 0, 3));
    const auto f = [&](const char* key, float def, float lo, float hi) { return std::clamp(s.value(QLatin1String(key), def).toFloat(), lo, hi); };
    r.tone.radius = f("radius", r.tone.radius, 1, 500);
    r.tone.strength = f("strength", r.tone.strength, 0.1f, 4);
    r.tone.gamma = f("gamma", r.tone.gamma, 0.01f, 9.99f);
    r.tone.exposure = f("exposure", r.tone.exposure, -5, 5);
    r.tone.detail = f("detail", r.tone.detail, -100, 300);
    r.tone.shadow = f("shadow", r.tone.shadow, -100, 100);
    r.tone.highlight = f("highlight", r.tone.highlight, -100, 100);
    r.tone.vibrance = f("vibrance", r.tone.vibrance, -100, 100);
    r.tone.saturation = f("saturation", r.tone.saturation, -100, 100);
    return r;
}

Preview::Preview(int w, int h, const std::vector<const Pixels*>& images, const std::vector<double>& exposures)
    : exposures_(exposures)
{
    if (w <= 0 || h <= 0 || images.size() < 2 || images.size() != exposures.size()) return;
    if (std::ranges::any_of(images, [=](const auto* p) { return !p || p->size() != static_cast<size_t>(w) * h; })) return;
    size_ = QSize(w, h);
    if (w > 512 || h > 384) size_.scale(512, 384, Qt::KeepAspectRatio);
    size_ = size_.expandedTo(QSize(1, 1));
    scale_ = std::min(float(size_.width()) / w, float(size_.height()) / h);
    const int pw = size_.width(), ph = size_.height();
    for (const auto* source : images) {
        if (w == pw && h == ph) {
            images_.push_back(*source);
            continue;
        }
        // Moyenne pondérée par l'alpha, y compris au bord transparent créé par l'alignement.
        Pixels& small = images_.emplace_back(static_cast<size_t>(pw) * ph);
        for (int y = 0; y < ph; ++y) {
            const int y0 = int(int64_t(y) * h / ph), y1 = int(int64_t(y + 1) * h / ph);
            for (int x = 0; x < pw; ++x) {
                const int x0 = int(int64_t(x) * w / pw), x1 = int(int64_t(x + 1) * w / pw);
                auto& out = small[static_cast<size_t>(y) * pw + x];
                for (int sy = y0; sy < y1; ++sy)
                    for (int sx = x0; sx < x1; ++sx) {
                        const auto& p = (*source)[static_cast<size_t>(sy) * w + sx];
                        for (int c = 0; c < 3; ++c) out[c] += p[c] * p[3];
                        out[3] += p[3];
                    }
                if (out[3] > 0)
                    for (int c = 0; c < 3; ++c) out[c] /= out[3];
                out[3] /= float(x1 - x0) * (y1 - y0);
            }
        }
    }
}

QImage Preview::render(const Settings& settings)
{
    if (images_.empty()) return {};
    const int w = size_.width(), h = size_.height();
    auto& merged = merged_[settings.removeGhosts ? 1 : 0];
    if (merged.empty()) {
        std::vector<const Pixels*> refs;
        for (const auto& source : images_) refs.push_back(&source);
        img::hdr::MergeOptions options;
        options.exposures = exposures_;
        options.removeGhosts = settings.removeGhosts;
        merged = img::hdr::merge(w, h, refs, options).px;
    }
    auto px = merged;
    if (settings.mode != 32) {
        auto tone = settings.tone;
        tone.radius = std::max(1.f, tone.radius * scale_);
        img::hdr::toneMap(px, w, h, tone);
    }
    QImage image(size_, QImage::Format_RGB32);
    const auto channel = [&](float v) {
        if (!std::isfinite(v)) return 0;
        v = std::clamp(v, 0.f, 1.f);
        if (settings.mode == 32) v = img::linearToSrgb(v);
        return static_cast<int>(std::lround(255 * v));
    };
    for (int y = 0; y < h; ++y) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const auto& p = px[static_cast<size_t>(y) * w + x];
            line[x] = qRgb(channel(p[0]), channel(p[1]), channel(p[2]));
        }
    }
    return image;
}

} // namespace mergehdr

// ---------------------------------------------------------------- fichiers sources

HdrSourcesDialog::HdrSourcesDialog(QWidget* parent, bool hasDocuments, std::function<std::pair<QStringList, bool>()> openFiles)
    : QDialog(parent), openFiles_(std::move(openFiles))
{
    setObjectName(QStringLiteral("mergeHdrSources"));
    setWindowTitle(tr("Fusion HDR Pro"));
    auto* outer = new QHBoxLayout(this);
    auto* group = new QGroupBox(tr("Fichiers sources"));
    auto* main = new QVBoxLayout(group);
    auto* intro = new QLabel(tr("Choisissez au moins deux fichiers d'une série d'expositions à fusionner pour créer une image à grande gamme dynamique."));
    intro->setWordWrap(true);
    main->addWidget(intro);
    auto* top = new QHBoxLayout;
    top->addWidget(new QLabel(tr("Utiliser :")));
    use_ = new QComboBox;
    use_->setObjectName(QStringLiteral("hdrUse"));
    use_->addItems({tr("Fichiers"), tr("Dossier")});
    top->addWidget(use_);
    top->addStretch();
    main->addLayout(top);
    auto* row = new QHBoxLayout;
    list_ = new QListWidget;
    list_->setObjectName(QStringLiteral("hdrSources"));
    list_->setSelectionMode(QAbstractItemView::SingleSelection);
    row->addWidget(list_, 1);
    auto* side = new QVBoxLayout;
    browse_ = new QPushButton(tr("Parcourir…"));
    remove_ = new QPushButton(tr("Supprimer"));
    addOpen_ = new QPushButton(tr("Ajouter les fichiers ouverts"));
    browse_->setObjectName(QStringLiteral("hdrBrowse"));
    remove_->setObjectName(QStringLiteral("hdrRemove"));
    addOpen_->setObjectName(QStringLiteral("hdrAddOpen"));
    addOpen_->setEnabled(hasDocuments);
    for (QPushButton* b : {browse_, remove_, addOpen_}) side->addWidget(b);
    side->addStretch();
    row->addLayout(side);
    main->addLayout(row, 1);
    align_ = new QCheckBox(tr("Tenter d'aligner automatiquement les images sources"));
    align_->setObjectName(QStringLiteral("hdrAlign"));
    align_->setChecked(QSettings().value(QStringLiteral("mergeHdr/align"), true).toBool());
    main->addWidget(align_);
    outer->addWidget(group, 1);
    // OK et Annuler sur le côté, comme dans Photoshop
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, Qt::Vertical);
    ok_ = buttons->button(QDialogButtonBox::Ok);
    ok_->setText(tr("OK"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
    outer->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        QSettings().setValue(QStringLiteral("mergeHdr/align"), align_->isChecked());
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(browse_, &QPushButton::clicked, this, [this] {
        const QString dir = lastFolder();
        if (use_->currentIndex() == 1) {
            const QString folder = QFileDialog::getExistingDirectory(this, tr("Choisir un dossier"), dir);
            if (!folder.isEmpty()) addFolder(folder);
        } else {
            addFiles(QFileDialog::getOpenFileNames(this, tr("Ouvrir"), dir));
        }
    });
    connect(remove_, &QPushButton::clicked, this, [this] {
        qDeleteAll(list_->selectedItems());
        refresh();
    });
    connect(addOpen_, &QPushButton::clicked, this, &HdrSourcesDialog::addOpenFiles);
    connect(list_, &QListWidget::itemSelectionChanged, this, &HdrSourcesDialog::refresh);
    resize(600, 360);
    refresh();
}

QStringList HdrSourcesDialog::files() const
{
    QStringList out;
    for (int i = 0; i < list_->count(); ++i) out << list_->item(i)->data(Qt::UserRole).toString();
    return out;
}

bool HdrSourcesDialog::align() const { return align_->isChecked(); }

void HdrSourcesDialog::addFiles(const QStringList& paths)
{
    const QStringList have = files();
    for (const QString& path : paths) {
        if (path.isEmpty() || have.contains(path) || files().contains(path)) continue;
        auto* item = new QListWidgetItem(QFileInfo(path).fileName(), list_);
        item->setData(Qt::UserRole, path);
        item->setToolTip(path);
    }
    refresh();
}

void HdrSourcesDialog::addFolder(const QString& folder)
{
    // Les images du dossier, par ordre de nom
    QStringList patterns = psdfiles::patterns();
    for (const QString& f : imageio::readableSuffixes()) patterns << QStringLiteral("*.") + f;
    patterns << QStringLiteral("*.imagine");
    QStringList paths;
    for (const QFileInfo& f : QDir(folder).entryInfoList(patterns, QDir::Files, QDir::Name)) paths << f.absoluteFilePath();
    addFiles(paths);
}

void HdrSourcesDialog::addOpenFiles()
{
    if (!openFiles_) return;
    const auto [paths, skipped] = openFiles_();
    addFiles(paths);
    if (skipped) QMessageBox::information(this, tr("Fusion HDR Pro"), tr("Les documents doivent être enregistrés avant de pouvoir être fusionnés."));
}

void HdrSourcesDialog::refresh()
{
    // L'alignement (qui garde sa coche) et OK attendent deux fichiers
    const bool ready = list_->count() >= 2;
    ok_->setEnabled(ready);
    align_->setEnabled(ready);
    remove_->setEnabled(!list_->selectedItems().isEmpty());
}

// ---------------------------------------------------------------- IL manuels

namespace {
const QStringList kTimes = {QStringLiteral("1/2000"), QStringLiteral("1/1000"), QStringLiteral("1/500"), QStringLiteral("1/250"),
                            QStringLiteral("1/125"),  QStringLiteral("1/60"),   QStringLiteral("1/30"),  QStringLiteral("1/15"),
                            QStringLiteral("1/8"),    QStringLiteral("1/4"),    QStringLiteral("1/2"),   QStringLiteral("1"),
                            QStringLiteral("2"),      QStringLiteral("4"),      QStringLiteral("8"),     QStringLiteral("16")};
const QStringList kStops = {QStringLiteral("1.0"), QStringLiteral("1.4"), QStringLiteral("2.0"),  QStringLiteral("2.8"),
                            QStringLiteral("4.0"), QStringLiteral("5.6"), QStringLiteral("8.0"),  QStringLiteral("11.0"),
                            QStringLiteral("16.0"), QStringLiteral("22.0"), QStringLiteral("32.0")};
const QStringList kIsos = {QStringLiteral("25"), QStringLiteral("50"), QStringLiteral("100"), QStringLiteral("200"),
                           QStringLiteral("400"), QStringLiteral("800"), QStringLiteral("1600")};
} // namespace

HdrManualEvDialog::HdrManualEvDialog(QWidget* parent, std::vector<Source> sources) : QDialog(parent), sources_(std::move(sources))
{
    setObjectName(QStringLiteral("mergeHdrManualEv"));
    setWindowTitle(tr("Définir l'IL manuellement"));
    // De la plus claire à la plus sombre (les égales gardent l'ordre de la liste)
    order_.resize(sources_.size());
    std::iota(order_.begin(), order_.end(), 0);
    std::stable_sort(order_.begin(), order_.end(), [this](int a, int b) { return sources_[a].brightness > sources_[b].brightness; });
    set_.resize(sources_.size());
    seen_.assign(sources_.size(), false);
    auto* outer = new QHBoxLayout(this);
    auto* left = new QVBoxLayout;
    preview_ = new QLabel;
    preview_->setFixedSize(220, 160);
    preview_->setAlignment(Qt::AlignCenter);
    left->addWidget(preview_);
    auto* nav = new QHBoxLayout;
    prev_ = new QPushButton(QStringLiteral("<"));
    next_ = new QPushButton(QStringLiteral(">"));
    prev_->setObjectName(QStringLiteral("hdrEvPrevious"));
    next_->setObjectName(QStringLiteral("hdrEvNext"));
    caption_ = new QLabel;
    caption_->setObjectName(QStringLiteral("hdrEvCaption"));
    caption_->setAlignment(Qt::AlignCenter);
    nav->addWidget(prev_);
    nav->addWidget(caption_, 1);
    nav->addWidget(next_);
    left->addLayout(nav);
    name_ = new QLabel;
    name_->setAlignment(Qt::AlignCenter);
    left->addWidget(name_);
    outer->addLayout(left);
    auto* right = new QVBoxLayout;
    byCamera_ = new QRadioButton(tr("Durée d'exposition, ouverture et ISO"));
    byEv_ = new QRadioButton(tr("IL"));
    byCamera_->setObjectName(QStringLiteral("hdrEvByCamera"));
    byEv_->setObjectName(QStringLiteral("hdrEvByEv"));
    byCamera_->setChecked(true);
    auto* radios = new QButtonGroup(this);
    radios->addButton(byCamera_);
    radios->addButton(byEv_);
    right->addWidget(byCamera_);
    auto* form = new QFormLayout;
    const auto combo = [](const QStringList& items, const QString& def, const char* name) {
        auto* c = new QComboBox;
        c->setObjectName(QLatin1String(name));
        c->setEditable(true);
        c->addItems(items);
        c->setCurrentText(def);
        return c;
    };
    time_ = combo(kTimes, QStringLiteral("1/60"), "hdrEvTime");
    f_ = combo(kStops, QStringLiteral("4.0"), "hdrEvStop");
    iso_ = combo(kIsos, QStringLiteral("100"), "hdrEvIso");
    form->addRow(tr("Durée d'exposition :"), time_);
    form->addRow(tr("Ouverture :"), f_);
    form->addRow(tr("ISO :"), iso_);
    right->addLayout(form);
    right->addWidget(byEv_);
    ev_ = new QDoubleSpinBox;
    ev_->setObjectName(QStringLiteral("hdrEvValue"));
    ev_->setRange(-1000, 1000);
    ev_->setDecimals(2);
    ev_->setValue(0);
    right->addWidget(ev_);
    right->addStretch();
    outer->addLayout(right, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, Qt::Vertical);
    ok_ = buttons->button(QDialogButtonBox::Ok);
    ok_->setText(tr("OK"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
    outer->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        store();
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(prev_, &QPushButton::clicked, this, [this] { step(-1); });
    connect(next_, &QPushButton::clicked, this, [this] { step(1); });
    connect(byCamera_, &QRadioButton::toggled, this, &HdrManualEvDialog::refresh);
    for (QComboBox* c : {time_, f_, iso_}) connect(c, &QComboBox::currentTextChanged, this, &HdrManualEvDialog::refresh);
    connect(ev_, &QDoubleSpinBox::valueChanged, this, &HdrManualEvDialog::refresh);
    if (!sources_.empty()) seen_[0] = true;
    load();
    refresh();
}

std::optional<double> HdrManualEvDialog::currentEv() const
{
    if (byEv_->isChecked()) {
        const double v = ev_->value();
        if (!std::isfinite(std::pow(2.0, v)) || std::pow(2.0, v) <= 0) return std::nullopt;
        return v;
    }
    const auto t = mergehdr::seconds(time_->currentText());
    QString fs = f_->currentText().trimmed(), is = iso_->currentText().trimmed();
    if (fs.startsWith(QLatin1String("f/"), Qt::CaseInsensitive)) fs = fs.mid(2);
    bool okF = false, okI = false;
    const double f = QString(fs).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&okF);
    const double iso = QString(is).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&okI);
    if (!t || !okF || !okI) return std::nullopt;
    return mergehdr::evOf(*t, f, iso);
}

void HdrManualEvDialog::store()
{
    if (order_.empty()) return;
    Values v;
    v.byEv = byEv_->isChecked();
    v.time = time_->currentText();
    v.f = f_->currentText();
    v.iso = iso_->currentText();
    v.ev = ev_->value();
    set_[at_] = v;
}

void HdrManualEvDialog::load()
{
    // Une image déjà réglée reprend ses valeurs ; sinon les champs gardent ce qui vient d'être tapé
    if (order_.empty() || !set_[at_]) return;
    const Values& v = *set_[at_];
    (v.byEv ? byEv_ : byCamera_)->setChecked(true);
    time_->setCurrentText(v.time);
    f_->setCurrentText(v.f);
    iso_->setCurrentText(v.iso);
    ev_->setValue(v.ev);
}

void HdrManualEvDialog::step(int delta)
{
    const int to = std::clamp(at_ + delta, 0, static_cast<int>(order_.size()) - 1);
    if (to == at_) return;
    store();
    at_ = to;
    seen_[at_] = true;
    load();
    refresh();
}

void HdrManualEvDialog::refresh()
{
    const int n = static_cast<int>(order_.size());
    if (n == 0) return;
    const Source& s = sources_[order_[at_]];
    preview_->setPixmap(QPixmap::fromImage(s.preview.scaled(preview_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    caption_->setText(tr("Image %1 sur %2").arg(at_ + 1).arg(n));
    name_->setText(s.name);
    prev_->setEnabled(at_ > 0);
    next_->setEnabled(at_ + 1 < n);
    const bool camera = byCamera_->isChecked();
    for (QWidget* w : {static_cast<QWidget*>(time_), static_cast<QWidget*>(f_), static_cast<QWidget*>(iso_)}) w->setEnabled(camera);
    ev_->setEnabled(!camera);
    ok_->setEnabled(std::ranges::all_of(seen_, [](bool b) { return b; }) && currentEv().has_value());
}

std::vector<double> HdrManualEvDialog::evs() const
{
    // Dans l'ordre de la liste ; une image jamais réglée prend les valeurs de la boîte telles quelles
    std::vector<double> out(sources_.size(), 0);
    const std::optional<double> fallback = currentEv();
    for (size_t k = 0; k < order_.size(); ++k) {
        std::optional<double> ev;
        if (const auto& v = set_[k]) {
            if (v->byEv) ev = v->ev;
            else if (const auto t = mergehdr::seconds(v->time)) {
                bool okF = false, okI = false;
                const double f = QString(v->f).remove(QStringLiteral("f/")).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&okF);
                const double iso = QString(v->iso).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&okI);
                if (okF && okI) ev = mergehdr::evOf(*t, f, iso);
            }
        }
        out[order_[k]] = ev.value_or(fallback.value_or(0));
    }
    return out;
}

// ---------------------------------------------------------------- réglages

MergeHdrSettingsDialog::MergeHdrSettingsDialog(QWidget* parent, const mergehdr::Settings& initial, mergehdr::Preview* preview)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("mergeHdrSettings"));
    setWindowTitle(tr("Fusion HDR Pro"));
    auto* row = new QHBoxLayout(this);
    auto* form = new QFormLayout;
    row->addLayout(form);
    ghosts_ = new QCheckBox(tr("Supprimer les fantômes"));
    ghosts_->setObjectName(QStringLiteral("hdrRemoveGhosts"));
    ghosts_->setChecked(initial.removeGhosts);
    form->addRow(ghosts_);
    mode_ = new QComboBox;
    mode_->setObjectName(QStringLiteral("hdrMode"));
    mode_->addItem(tr("32 bits"), 32);
    mode_->addItem(tr("16 bits"), 16);
    mode_->addItem(tr("8 bits"), 8);
    mode_->setCurrentIndex(std::max(0, mode_->findData(initial.mode)));
    form->addRow(tr("Mode :"), mode_);
    const auto controls = hdrpresets::create();
    names_ = controls.names;
    presets_ = controls.row;
    form->addRow(QObject::tr("Paramètre prédéfini :"), presets_);
    method_ = new QComboBox;
    method_->setObjectName(QStringLiteral("hdrMethod"));
    // Dans l'ordre de HdrToning::Method
    method_->addItems({tr("Adaptation locale"), tr("Égaliser l'histogramme"), tr("Exposition et gamma"), tr("Compression des tons clairs")});
    method_->setCurrentIndex(static_cast<int>(initial.tone.method));
    form->addRow(tr("Méthode :"), method_);
    tabs_ = new QTabWidget;
    tabs_->setObjectName(QStringLiteral("hdrTabs"));
    auto* settingsPage = new QWidget;
    auto* values = new QFormLayout(settingsPage);
    tabs_->addTab(settingsPage, QObject::tr("Tonalité"));
    auto* curvePage = new QWidget;
    auto* curveLayout = new QVBoxLayout(curvePage);
    curve_ = new CurveEditor([this] {
        preset_.tone.curve = curve_->points();
        preset_.tone.corners = curve_->corners();
        edited();
    });
    curve_->setObjectName(QStringLiteral("hdrCurve"));
    curveLayout->addWidget(curve_, 1, Qt::AlignCenter);
    curveLayout->addWidget(hdrpresets::bindCorner(curve_));
    tabs_->addTab(curvePage, QObject::tr("Courbe et histogramme"));
    form->addRow(tabs_);
    const auto spin = [&](const QString& label, const char* name, double lo, double hi, double value, int decimals, double step, const QString& suffix = {}) {
        auto* s = new QDoubleSpinBox;
        s->setObjectName(QLatin1String(name));
        s->setRange(lo, hi);
        s->setDecimals(decimals);
        s->setSingleStep(step);
        s->setValue(value);
        s->setSuffix(suffix);
        values->addRow(label, s);
        return s;
    };
    const img::HdrToning& t = initial.tone;
    radius_ = spin(tr("Rayon :"), "hdrRadius", 1, 500, t.radius, 0, 1, QStringLiteral(" px"));
    strength_ = spin(tr("Intensité :"), "hdrStrength", 0.1, 4, t.strength, 2, 0.01);
    smooth_ = new QCheckBox(QObject::tr("Contours plus lisses"));
    smooth_->setObjectName(QStringLiteral("hdrSmooth"));
    values->addRow(smooth_);
    gamma_ = spin(tr("Gamma :"), "hdrGamma", 0.01, 9.99, t.gamma, 2, 0.01);
    exposure_ = spin(tr("Exposition :"), "hdrExposure", -5, 5, t.exposure, 2, 0.1);
    detail_ = spin(tr("Détails :"), "hdrDetail", -100, 300, t.detail, 0, 1, QStringLiteral(" %"));
    shadow_ = spin(tr("Ton foncé :"), "hdrShadow", -100, 100, t.shadow, 0, 1, QStringLiteral(" %"));
    highlight_ = spin(tr("Ton clair :"), "hdrHighlight", -100, 100, t.highlight, 0, 1, QStringLiteral(" %"));
    vibrance_ = spin(tr("Vibrance :"), "hdrVibrance", -100, 100, t.vibrance, 0, 1, QStringLiteral(" %"));
    saturation_ = spin(tr("Saturation :"), "hdrSaturation", -100, 100, t.saturation, 0, 1, QStringLiteral(" %"));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("OK"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    timer_ = new QTimer(this);
    timer_->setSingleShot(true);
    timer_->setInterval(55);
    connect(mode_, &QComboBox::currentIndexChanged, this, &MergeHdrSettingsDialog::refresh);
    connect(ghosts_, &QCheckBox::toggled, this, [this] { timer_->start(); });
    using Tone = img::HdrToning;
    connect(method_, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (restoring_) return;
        preset_.tone.method = static_cast<Tone::Method>(index);
        showExposure();
        edited();
        refresh();
    });
    const auto bindValue = [this](QDoubleSpinBox* field, float Tone::*member) {
        connect(field, &QDoubleSpinBox::valueChanged, this, [this, member](double value) {
            if (restoring_) return;
            const bool global = preset_.tone.method == Tone::Method::ExposureGamma;
            if (global && member == &Tone::gamma) preset_.globalGamma = static_cast<float>(value);
            else if (global && member == &Tone::exposure) preset_.globalExposure = static_cast<float>(value);
            else preset_.tone.*member = static_cast<float>(value);
            edited();
        });
    };
    bindValue(radius_, &Tone::radius);
    bindValue(strength_, &Tone::strength);
    bindValue(gamma_, &Tone::gamma);
    bindValue(exposure_, &Tone::exposure);
    bindValue(detail_, &Tone::detail);
    bindValue(shadow_, &Tone::shadow);
    bindValue(highlight_, &Tone::highlight);
    bindValue(vibrance_, &Tone::vibrance);
    bindValue(saturation_, &Tone::saturation);
    connect(smooth_, &QCheckBox::toggled, this, [this](bool on) {
        if (restoring_) return;
        preset_.tone.smoothEdges = on;
        edited();
    });
    const auto defaults = mergehdr::Settings{}.preset();
    hdrpresets::bind(controls, [this] { return preset_; }, [this](const img::HdrPreset& p) { restore(p); }, defaults);
    const auto saved = img::writeHdt(initial.preset());
    if (saved != img::writeHdt(defaults)) {
        const auto data = QByteArray(reinterpret_cast<const char*>(saved.data()), static_cast<qsizetype>(saved.size()));
        names_->setCurrentIndex(std::max(1, names_->findData(data)));
    }
    if (preview) {
        auto* image = new QLabel;
        image->setObjectName(QStringLiteral("hdrPreview"));
        image->setAlignment(Qt::AlignCenter);
        image->setFixedSize(512, 384);
        image->setBackgroundRole(QPalette::Dark);
        image->setAutoFillBackground(true);
        row->insertWidget(0, image);
        connect(timer_, &QTimer::timeout, this, [this, preview, image] {
            const QImage result = preview->render(settings());
            if (result.isNull()) return;
            std::array<int, 256> histogram{};
            for (int y = 0; y < result.height(); ++y) {
                const auto* line = reinterpret_cast<const QRgb*>(result.constScanLine(y));
                for (int x = 0; x < result.width(); ++x) ++histogram[qGray(line[x])];
            }
            curve_->setHistogram(histogram, QColor(220, 220, 220));
            image->setPixmap(QPixmap::fromImage(result.scaled(image->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        });
    }
    restore(initial.preset());
}

void MergeHdrSettingsDialog::showExposure()
{
    const QSignalBlocker g(gamma_), e(exposure_);
    const bool global = preset_.tone.method == img::HdrToning::Method::ExposureGamma;
    preset_.globalGamma = std::min(preset_.globalGamma, 9.0f); // Exposition et gamma s'arrête à 9 (PhotoCraft #14016)
    gamma_->setMaximum(global ? 9 : 9.99);
    gamma_->setValue(global ? preset_.globalGamma : preset_.tone.gamma);
    exposure_->setValue(global ? preset_.globalExposure : preset_.tone.exposure);
}

void MergeHdrSettingsDialog::restore(const img::HdrPreset& preset)
{
    restoring_ = true;
    preset_ = preset;
    const auto& t = preset_.tone;
    method_->setCurrentIndex(static_cast<int>(t.method));
    showExposure();
    radius_->setValue(t.radius);
    strength_->setValue(t.strength);
    detail_->setValue(t.detail);
    shadow_->setValue(t.shadow);
    highlight_->setValue(t.highlight);
    vibrance_->setValue(t.vibrance);
    saturation_->setValue(t.saturation);
    smooth_->setChecked(t.smoothEdges);
    curve_->setPoints(t.curve);
    curve_->setCorners(t.corners);
    curve_->selectionChanged();
    restoring_ = false;
    refresh();
}

void MergeHdrSettingsDialog::edited()
{
    names_->setCurrentIndex(1);
    timer_->start();
}

void MergeHdrSettingsDialog::refresh()
{
    // 32 bits garde la radiance telle quelle : aucune méthode. Chaque méthode n'active que ses réglages
    const bool toned = mode_->currentData().toInt() != 32;
    using M = img::HdrToning::Method;
    const auto m = static_cast<M>(method_->currentIndex());
    const bool local = toned && m == M::LocalAdaptation, gammaToo = toned && (m == M::LocalAdaptation || m == M::ExposureGamma);
    method_->setEnabled(toned);
    presets_->setEnabled(toned);
    if (!local) tabs_->setCurrentIndex(0);
    tabs_->setTabEnabled(1, local);
    smooth_->setEnabled(local);
    timer_->start();
    for (QWidget* w : {radius_, strength_, detail_, shadow_, highlight_, vibrance_, saturation_}) w->setEnabled(local);
    for (QWidget* w : {gamma_, exposure_}) w->setEnabled(gammaToo);
}

mergehdr::Settings MergeHdrSettingsDialog::settings() const
{
    mergehdr::Settings s;
    s.removeGhosts = ghosts_->isChecked();
    s.mode = mode_->currentData().toInt();
    s.setPreset(preset_);
    return s;
}
