#include "rawseries.h"

#include "batchdialog.h"
#include "camerarawdialog.h"
#include "documentio.h"
#include "fileinfodialog.h"
#include "imageio.h"
#include "psdfiles.h"
#include "session.h"

#include "core/colormanage.h"
#include "core/camerasettings.h"
#include "core/exif.h"
#include "core/filter.h"
#include "core/colormode.h"
#include "core/geometry.h"
#include "core/gps.h"
#include "core/imagefile.h"
#include "core/nativepixels.h"
#include "theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGuiApplication>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QScreen>
#include <QShortcut>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <map>

namespace rawio
{
namespace
{
constexpr int kThumb = 176;

// Les réglages en texte, un par un : « nom » → valeur, sans ceux d'usine
std::map<std::string, std::string> tokens(const img::CameraRaw& p)
{
    std::map<std::string, std::string> out;
    const std::string text = img::crEncode(p);
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find(';', at), text.size()), equal = text.find('=', at);
        if (equal < end) out[text.substr(at, equal - at)] = text.substr(equal + 1, end - equal - 1);
        at = end + 1;
    }
    return out;
}

img::CameraRaw settingsOf(const std::map<std::string, std::string>& tokens)
{
    std::string text;
    for (const auto& [name, value] : tokens) text += (text.empty() ? "" : ";") + name + "=" + value;
    return img::crDecode(text).value_or(img::CameraRaw{});
}

unsigned pieceOf(const std::string& name)
{
    static const std::map<std::string, unsigned> single{{"exposure", Exposure}, {"contrast", Contrast}, {"highlights", Highlights}, {"shadows", Shadows},
                                                        {"whites", Whites}, {"blacks", Blacks}, {"temperature", Balance}, {"tint", Balance},
                                                        {"vibrance", Vibrance}, {"saturation", Vibrance}, {"texture", Presence}, {"clarity", Presence},
                                                        {"dehaze", Presence}, {"shadowTint", Calibration}};
    if (const auto at = single.find(name); at != single.end()) return at->second;
    static const std::pair<const char*, unsigned> groups[] = {{"vignette", Vignette}, {"grain", Grain}, {"curve", Curve}, {"pointCurve", Curve}, {"sharpen", Detail},
                                                              {"noise", Detail}, {"hsl", Mixer}, {"grade", Grading}, {"calibration", Calibration}};
    for (const auto& [prefix, piece] : groups)
        if (name.starts_with(prefix)) return piece;
    return 0;
}

// Le fichier .xmp associé : celui qui existe, sinon celui à écrire
QString sidecar(const QString& path)
{
    const QFileInfo file(path);
    // Un nom qui commence par un point et n'a pas d'extension reste entier (PhotoCraft #28701)
    const QString stem = file.completeBaseName(), base = file.absoluteDir().filePath(stem.isEmpty() ? file.fileName() : stem);
    return !QFile::exists(base + ".xmp") && QFile::exists(base + ".XMP") ? base + ".XMP" : base + ".xmp";
}

QByteArray readAll(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

std::span<const uint8_t> bytesOf(const QByteArray& data) { return {reinterpret_cast<const uint8_t*>(data.constData()), size_t(data.size())}; }

QString property(const QString& xmp, const QString& name)
{
    const QRegularExpression at(QStringLiteral("\\b%1\\s*(?:=\\s*[\"']([^\"']*)[\"']|>([^<]*)<)").arg(QRegularExpression::escape(name)));
    const auto m = at.match(xmp);
    return (m.captured(1).isEmpty() ? m.captured(2) : m.captured(1)).trimmed();
}

QStringList labelNames()
{
    return {RawSeriesDialog::tr("Sélection"), RawSeriesDialog::tr("Deuxième"), RawSeriesDialog::tr("Approuvé"), RawSeriesDialog::tr("Révision"), RawSeriesDialog::tr("À faire")};
}
const QColor kLabelColors[] = {QColor(214, 60, 60), QColor(222, 186, 40), QColor(70, 160, 70), QColor(60, 110, 210), QColor(150, 80, 190)};

// Les valeurs du document, dans la courbe où elles se mélangent (PhotoCraft #28745 : 1,84), puis de retour
void mapPhoto(img::Document& doc, double power)
{
    auto& layer = *doc.activeLayer();
    const auto area = doc.bounds().translated(-layer.x, -layer.y);
    std::vector<float> line(size_t(doc.width()) * 4);
    for (int y = 0; y < doc.height(); ++y) {
        const img::Rect row{area.x, area.y + y, area.w, 1};
        img::readRgba(layer.pixels, &doc.color, row, line.data());
        for (size_t i = 0; i < line.size(); ++i)
            if (i % 4 != 3) line[i] = std::pow(std::max(line[i], 0.f), float(power));
        img::writeRgba(layer.pixels, &doc.color, row, line.data());
    }
}

// Une photo développée, à la taille, dans l'espace et à la profondeur demandés
bool developed(const Photo& photo, const SaveImages& o, const Defaults& defaults, img::Document& doc, QString& error)
{
    const QByteArray data = readAll(photo.path);
    if (data.isEmpty()) {
        error = RawSeriesDialog::tr("Lecture impossible.");
        return false;
    }
    img::RawCurve curve;
    if (!decode(bytesOf(data), defaults, o.resolution, doc, error, curve)) return false;
    const Recipe& recipe = photo.recipe;
    developInto(doc, recipe, curve);
    readFileMetadata(photo.path, {}, doc);
    // La taille d'abord : ni l'espace ni les 8 bits ne changent alors le mélange des pixels
    if (const QSize to = o.fitted({doc.width(), doc.height()}); to != QSize(doc.width(), doc.height())) {
        mapPhoto(doc, 1.8 / 1.84);
        img::resizeDocument(doc, to.width(), to.height(), img::Resample::Bicubic);
        mapPhoto(doc, 1.84 / 1.8);
    }
    const auto profile = img::IccProfile::builtin(o.space.toStdString());
    if (!profile || !img::convertToProfile(doc, profile, {.intent = o.intent})) {
        error = QCoreApplication::translate("RawOpen", "Conversion du profil RAW impossible.");
        return false;
    }
    sharpenOutput(doc, o.sharpen, o.amount, o.resolution);
    if (o.format == QLatin1String("jpg") || o.depth == 8) img::convertDepth(doc, img::SampleType::U8, false, "", "");
    doc.resolution = o.resolution;
    if (o.format == QLatin1String("jpg")) img::keepMetadata(doc, o.metadata, o.noPlace);
    return true;
}

bool encoded(const img::Document& doc, const SaveImages& o, QByteArray& bytes, QString& error, QString& note)
{
    if (o.format == QLatin1String("psd")) return false; // écrit par psdfiles
    imageio::WriteOptions options;
    const int lowest = o.format == QLatin1String("jpg") && o.limit ? 0 : o.quality;
    for (int quality = o.quality; quality >= lowest; --quality) {
        options.quality = img::jpegQualityPercent(quality);
        bytes = documentio::encodeImage(doc, o.format, options, doc, error);
        if (bytes.isEmpty()) return false;
        if (!o.limit || lowest == o.quality || bytes.size() <= qint64(o.limitK) * 1024) return true;
    }
    if (o.limit && o.format == QLatin1String("jpg") && bytes.size() > qint64(o.limitK) * 1024) note = RawSeriesDialog::tr("plus de %1 Ko même à la qualité 0").arg(o.limitK);
    return true;
}
} // namespace

void sharpenOutput(img::Document& doc, int medium, int level, double ppi)
{
    if (medium < 1 || medium > 3 || level < 0 || level > 2) return;
    // Le papier, vu de près, prend un rayon qui suit la résolution ; l'écran montre toujours un pixel pour un pixel
    constexpr float amounts[3][3] = {{25, 45, 86}, {48, 92, 178}, {42, 80, 155}};
    const double dots = std::isfinite(ppi) && ppi > 0 ? ppi : 300;
    const float amount = amounts[medium - 1][level], radius = medium == 1 ? 0.85f : float(std::clamp(1.9 * std::pow(dots / 300, 0.75), 0.1, 1000.0));
    img::applyFilter(doc.layer(0), doc.bounds(), {}, false, [=](img::FloatImage& px, int w, int h, int, int) { img::unsharpMask(px, w, h, amount, radius, 0, true); }, false,
                     img::FilterReach::Layer, {img::FilterSamples::Channels});
}

img::CameraRaw withPieces(const img::CameraRaw& from, const img::CameraRaw& onto, unsigned pieces)
{
    auto out = tokens(onto);
    std::erase_if(out, [&](const auto& t) { return pieceOf(t.first) & pieces; });
    for (const auto& t : tokens(from))
        if (pieceOf(t.first) & pieces) out.insert(t);
    return settingsOf(out);
}

unsigned modifiedPieces(const img::CameraRaw& settings, const img::CameraRaw& defaults)
{
    const auto a = tokens(settings), b = tokens(defaults);
    unsigned out = 0;
    for (const auto& [x, y] : {std::pair{&a, &b}, std::pair{&b, &a}})
        for (const auto& [name, value] : *x)
            if (const auto at = y->find(name); at == y->end() || at->second != value) out |= pieceOf(name);
    return out;
}

img::CameraRaw withEdit(const img::CameraRaw& before, const img::CameraRaw& after, const img::CameraRaw& onto)
{
    const auto a = tokens(before), b = tokens(after);
    auto out = tokens(onto);
    for (const auto& [name, value] : a)
        if (!b.contains(name)) out.erase(name); // revenu à la valeur d'usine
    for (const auto& [name, value] : b)
        if (const auto at = a.find(name); at == a.end() || at->second != value) out[name] = value;
    return settingsOf(out);
}

int labelOf(const QString& name)
{
    static const char* colors[] = {"Red", "Yellow", "Green", "Blue", "Purple"};
    for (int i = 0; i < 5; ++i)
        if (name.compare(QLatin1String(kLabels[i]), Qt::CaseInsensitive) == 0 || name.compare(QLatin1String(colors[i]), Qt::CaseInsensitive) == 0) return i;
    return name.compare(QLatin1String("Violet"), Qt::CaseInsensitive) == 0 ? 4 : -1;
}

QString SaveImages::presetGroup(const QString& name) { return QStringLiteral("cameraRaw/savePresets/") + QString::fromLatin1(name.toUtf8().toHex()); }

QStringList SaveImages::presets()
{
    QSettings s;
    s.beginGroup(QStringLiteral("cameraRaw/savePresets"));
    QStringList out;
    for (const QString& group : s.childGroups()) out << QString::fromUtf8(QByteArray::fromHex(group.toLatin1()));
    out.sort(Qt::CaseInsensitive);
    return out;
}

void SaveImages::removePreset(const QString& name) { QSettings().remove(presetGroup(name)); }

SaveImages SaveImages::withPreset(const QString& name) const
{
    SaveImages o = *this;
    if (name.startsWith(QLatin1Char(':'))) o = load(presetGroup(name.mid(1)));
    else if (name == QLatin1String("jpeg")) o.format = QStringLiteral("jpg"), o.quality = 10, o.depth = 8; // l'emplacement et les noms restent
    o.preset = name;
    return o;
}

SaveImages SaveImages::load(const QString& group)
{
    SaveImages o;
    QSettings s;
    s.beginGroup(group);
    o.preset = s.value("preset").toString();
    o.metadata = img::KeptMetadata(std::clamp(s.value("metadata", int(o.metadata)).toInt(), 0, int(img::KeptMetadata::All)));
    o.noPlace = s.value("noPlace", o.noPlace).toBool();
    o.newFolder = s.value("newFolder", o.newFolder).toBool();
    o.folder = s.value("folder").toString();
    const QVariantList kinds = s.value("parts").toList();
    const QStringList texts = s.value("texts").toStringList();
    if (!kinds.isEmpty()) {
        o.parts.clear();
        for (int i = 0; i < std::min<int>(kinds.size(), 4); ++i)
            o.parts.push_back({img::BatchName(std::clamp(kinds[i].toInt(), 0, int(img::BatchName::Text))), texts.value(i).toStdString()});
    }
    o.begin = std::max(0, s.value("begin", o.begin).toInt());
    o.upperExtension = s.value("upper", o.upperExtension).toBool();
    o.format = s.value("format", o.format).toString();
    o.quality = std::clamp(s.value("quality", o.quality).toInt(), 0, 12);
    o.limit = s.value("limit", o.limit).toBool();
    o.limitK = std::max(1, s.value("limitK", o.limitK).toInt());
    o.space = s.value("space", o.space).toString();
    o.depth = s.value("depth", o.depth).toInt() == 16 ? 16 : 8;
    o.intent = img::RenderingIntent(std::clamp(s.value("intent", int(o.intent)).toInt(), 0, 3));
    o.resize = s.value("resize", o.resize).toBool();
    o.fit = Fit(std::clamp(s.value("fit", int(o.fit)).toInt(), 0, 5));
    o.width = std::max(1, s.value("width", o.width).toInt());
    o.height = std::max(1, s.value("height", o.height).toInt());
    o.side = std::max(1, s.value("side", o.side).toInt());
    o.megapixels = std::max(.1, s.value("megapixels", o.megapixels).toDouble());
    o.percent = std::max(1., s.value("percent", o.percent).toDouble());
    o.dontEnlarge = s.value("dontEnlarge", o.dontEnlarge).toBool();
    o.resolution = std::max(1, s.value("resolution", o.resolution).toInt());
    o.sharpen = std::clamp(s.value("sharpen", o.sharpen).toInt(), 0, 3);
    o.amount = std::clamp(s.value("amount", o.amount).toInt(), 0, 2);
    return o;
}

void SaveImages::save(const QString& group) const
{
    QSettings s;
    s.beginGroup(group);
    QVariantList kinds;
    QStringList texts;
    for (const auto& p : parts) kinds << int(p.kind), texts << QString::fromStdString(p.text);
    const std::pair<const char*, QVariant> values[] = {{"newFolder", newFolder}, {"folder", folder}, {"parts", kinds}, {"texts", texts}, {"begin", begin},
                                                       {"upper", upperExtension}, {"format", format}, {"quality", quality}, {"limit", limit}, {"limitK", limitK},
                                                       {"space", space}, {"depth", depth}, {"intent", int(intent)}, {"resize", resize}, {"fit", int(fit)},
                                                       {"width", width}, {"height", height}, {"side", side}, {"megapixels", megapixels}, {"percent", percent},
                                                       {"dontEnlarge", dontEnlarge}, {"resolution", resolution}, {"sharpen", sharpen}, {"amount", amount},
                                                       {"preset", preset}, {"metadata", int(metadata)}, {"noPlace", noPlace}};
    for (const auto& [name, value] : values) s.setValue(QLatin1String(name), value);
}

QSize SaveImages::fitted(QSize size) const
{
    if (!resize || size.isEmpty()) return size;
    const double w = size.width(), h = size.height(), longest = std::max(w, h), shortest = std::min(w, h);
    double scale = 1;
    switch (fit) {
    case Fit::Box: scale = std::min(width / w, height / h); break;
    case Fit::Dimensions: scale = std::min(std::max(width, height) / longest, std::min(width, height) / shortest); break;
    case Fit::LongSide: scale = side / longest; break;
    case Fit::ShortSide: scale = side / shortest; break;
    case Fit::Megapixels: scale = std::sqrt(megapixels * 1e6 / (w * h)); break;
    case Fit::Percent: scale = percent / 100; break;
    }
    if (dontEnlarge) scale = std::min(scale, 1.);
    return {std::max(1, int(std::lround(w * scale))), std::max(1, int(std::lround(h * scale)))};
}

bool SaveImages::numbers() const
{
    return std::ranges::any_of(parts, [](const img::BatchNamePart& p) { return p.kind >= img::BatchName::Serial1 && p.kind <= img::BatchName::Serial4; });
}

QString SaveImages::name(const QString& source, const QString& date, int index) const
{
    img::BatchDate day;
    const QDate taken = QDate::fromString(date.left(10), QStringLiteral("yyyy-MM-dd")), use = taken.isValid() ? taken : QDate::currentDate();
    day = {use.year(), use.month(), use.day()};
    const QString extension = QLatin1Char('.') + (upperExtension ? format.toUpper() : format);
    std::string out;
    for (const img::BatchNamePart& p : parts) {
        // Les lettres suivent le rang du fichier, les numéros celui de départ
        const bool letter = p.kind == img::BatchName::LetterLower || p.kind == img::BatchName::LetterUpper;
        out += img::batchFileName({p}, QFileInfo(source).completeBaseName().toStdString(), extension.toStdString(), letter ? index + 1 : begin + index, day);
    }
    if (out.empty()) out = QFileInfo(source).completeBaseName().toStdString();
    return QString::fromStdString(out) + extension;
}

SaveReport saveImages(const QList<Photo>& photos, const SaveImages& options, const std::function<bool(int)>& progress)
{
    SaveReport report;
    const Defaults defaults = Defaults::load();
    for (int i = 0; i < photos.size(); ++i) {
        if (progress && !progress(i)) {
            report.stopped = true;
            break;
        }
        const Photo& photo = photos[i];
        const QString shown = QFileInfo(photo.path).fileName();
        img::Document doc;
        QString error, note;
        QByteArray bytes;
        const auto failed = [&] { report.errors << RawSeriesDialog::tr("%1 : %2").arg(shown, error); };
        const bool psd = options.format == QLatin1String("psd");
        if (!developed(photo, options, defaults, doc, error) || (!psd && !encoded(doc, options, bytes, error, note))) {
            failed();
            continue;
        }
        const QByteArray raw = readAll(photo.path);
        const auto blocks = img::metadataBlocks(bytesOf(raw));
        const QString date = QString::fromStdString(img::readCamera(blocks.exif, blocks.xmp)[10]);
        const QDir folder(options.newFolder ? options.folder : QFileInfo(photo.path).absolutePath());
        const QString name = options.name(photo.path, date, i), stem = name.left(name.lastIndexOf('.')), extension = name.mid(name.lastIndexOf('.'));
        // Le nom se prend en créant le fichier : rien n'est jamais remplacé
        QFile file(folder.filePath(name));
        for (int n = 1; !file.open(QIODevice::WriteOnly | QIODevice::NewOnly) && QFileInfo::exists(file.fileName()); ++n) file.setFileName(folder.filePath(stem + '_' + QString::number(n) + extension));
        if (!file.isOpen()) {
            error = RawSeriesDialog::tr("impossible d'écrire dans « %1 »").arg(QDir::toNativeSeparators(folder.path()));
            failed();
            continue;
        }
        bool ok = psd || file.write(bytes) == bytes.size();
        if (!ok) error = file.errorString();
        file.close();
        if (ok && file.error() != QFileDevice::NoError) ok = false, error = file.errorString();
        if (ok && psd) ok = psdfiles::write(file.fileName(), doc, error);
        if (!ok) {
            file.remove();
            failed();
            continue;
        }
        report.files << file.fileName();
        if (!note.isEmpty()) report.warnings << RawSeriesDialog::tr("%1 : %2").arg(QFileInfo(file).fileName(), note);
    }
    return report;
}

std::optional<img::CameraRaw> previousSettings()
{
    const QSettings s;
    if (!s.contains("cameraRaw/previous")) return {};
    return img::crDecode(s.value("cameraRaw/previous").toString().toStdString());
}
void rememberSettings(const img::CameraRaw& settings) { QSettings().setValue("cameraRaw/previous", QString::fromStdString(img::crEncode(settings))); }

std::optional<QList<Photo>> openSeries(QWidget* parent, const QStringList& paths, QStringList* notes, QStringList* previews)
{
    RawSeriesDialog dlg(parent, paths);
    const bool accepted = dlg.shown() >= 0 && dlg.exec() == QDialog::Accepted;
    if (notes) *notes = dlg.notes;
    const bool none = dlg.shown() < 0;
    if (previews && (accepted || none))
        for (const QString& path : dlg.unreadable()) {
            const QByteArray data = readAll(path);
            if (img::Document doc; openPreview(bytesOf(data), 300, doc, nullptr)) *previews << path;
        }
    if (none && previews && !previews->isEmpty()) return QList<Photo>();
    if (!accepted) return {};
    return dlg.photos;
}
} // namespace rawio

// ---------------------------------------------------------------- Synchroniser, Copier les paramètres

RawGroupsDialog::RawGroupsDialog(QWidget* parent, bool copy, const img::CameraRaw& shown, const img::CameraRaw& defaults) : QDialog(parent)
{
    using namespace rawio;
    setObjectName("rawGroups");
    setWindowTitle(copy ? tr("Copier les paramètres") : tr("Synchroniser"));
    modified_ = modifiedPieces(shown, defaults);
    auto* layout = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    layout->addLayout(form);
    subset_ = new QComboBox;
    subset_->setObjectName("rawSubset");
    form->addRow(tr("Sous-ensemble"), subset_);
    subset_->addItem(tr("Tous les paramètres"), AllPieces);
    subset_->addItem(tr("Modifiés"), modified_);
    subset_->addItem(tr("Aucun"), 0u);
    const auto row = [&](const QString& name, unsigned pieces, int indent = 0) {
        auto* box = new QCheckBox(name);
        box->setProperty("pieces", pieces);
        auto* line = new QHBoxLayout;
        line->addSpacing(indent);
        line->addWidget(box);
        layout->addLayout(line);
        connect(box, &QCheckBox::clicked, this, [this, box, pieces] {
            if (pieces == Light) // la case du groupe coche ses six curseurs
                for (const Row& r : light_) r.box->setChecked(box->checkState() != Qt::Unchecked);
            update();
        });
        return Row{box, pieces};
    };
    rows_.push_back(row(tr("Lumière"), Light));
    const std::pair<QString, unsigned> light[] = {{tr("Exposition"), Exposure}, {tr("Contraste"), Contrast}, {tr("Tons clairs"), Highlights},
                                                  {tr("Ombres"), Shadows}, {tr("Blancs"), Whites}, {tr("Noirs"), Blacks}};
    for (const auto& [name, piece] : light) light_.push_back(row(name, piece, 24));
    const std::pair<QString, unsigned> groups[] = {{tr("Balance des blancs"), Balance}, {tr("Vibrance et saturation"), Vibrance}, {tr("Texture, clarté et correction du voile"), Presence},
                                                   {tr("Vignetage"), Vignette}, {tr("Grain"), Grain}, {tr("Courbe"), Curve}, {tr("Détails"), Detail},
                                                   {tr("Mélangeur de couleurs"), Mixer}, {tr("Étalonnage des couleurs"), Grading}, {tr("Étalonnage"), Calibration}};
    for (const auto& [name, piece] : groups) rows_.push_back(row(name, piece));
    for (const Row& r : rows_) subset_->addItem(r.box->text(), r.pieces);
    subset_->addItem(tr("Personnalisé"), QVariant());
    connect(subset_, &QComboBox::activated, this, [this] {
        if (subset_->currentData().isValid()) choose(subset_->currentData().toUInt());
    });
    auto* tools = new QHBoxLayout;
    auto* all = new QPushButton(tr("Tout cocher"));
    auto* none = new QPushButton(tr("Tout décocher"));
    for (auto* b : {all, none}) b->setAutoDefault(false), tools->addWidget(b);
    layout->addLayout(tools);
    connect(all, &QPushButton::clicked, this, [this] { choose(AllPieces); });
    connect(none, &QPushButton::clicked, this, [this] { choose(0); });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(copy ? tr("Copier") : tr("OK"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    choose(copy ? AllPieces : modified_ ? modified_ : AllPieces);
}

unsigned RawGroupsDialog::pieces() const
{
    unsigned out = 0;
    for (const Row& r : light_)
        if (r.box->isChecked()) out |= r.pieces;
    for (const Row& r : rows_)
        if (r.pieces != rawio::Light && r.box->isChecked()) out |= r.pieces;
    return out;
}

void RawGroupsDialog::choose(unsigned pieces)
{
    for (const auto* list : {&light_, &rows_})
        for (const Row& r : *list)
            if (r.pieces != rawio::Light) r.box->setChecked((r.pieces & pieces) == r.pieces);
    update();
}

void RawGroupsDialog::update()
{
    const unsigned now = pieces(), light = now & rawio::Light;
    rows_.front().box->setTristate(light && light != rawio::Light);
    rows_.front().box->setCheckState(!light ? Qt::Unchecked : light == rawio::Light ? Qt::Checked : Qt::PartiallyChecked);
    int at = subset_->count() - 1;
    for (int i = 0; i < subset_->count() - 1; ++i)
        if (subset_->itemData(i).toUInt() == now) {
            at = i;
            break;
        }
    subset_->setCurrentIndex(at);
    if (auto* buttons = findChild<QDialogButtonBox*>()) buttons->button(QDialogButtonBox::Ok)->setEnabled(now != 0);
}

// ---------------------------------------------------------------- Options d'enregistrement

RawSaveDialog::RawSaveDialog(QWidget* parent, const rawio::SaveImages& o, const QString& first, const QString& date, int count)
    : QDialog(parent), first_(first), date_(date)
{
    using rawio::SaveImages;
    setObjectName("rawSaveOptions");
    setWindowTitle(tr("Options d'enregistrement"));
    auto* layout = new QVBoxLayout(this);
    auto* top = new QHBoxLayout;
    top->addWidget(new QLabel(tr("Paramètre prédéfini")));
    presets_ = new QComboBox;
    presets_->setObjectName("rawSavePreset");
    presets_->setAccessibleName(tr("Paramètre prédéfini"));
    top->addWidget(presets_, 1);
    auto* keep = new QPushButton(tr("Enregistrer le paramètre prédéfini…"));
    keep->setObjectName("rawSavePresetAs");
    forget_ = new QPushButton(tr("Supprimer"));
    forget_->setObjectName("rawSavePresetDelete");
    for (auto* b : {keep, forget_}) b->setAutoDefault(false), top->addWidget(b);
    layout->addLayout(top);
    connect(presets_, &QComboBox::activated, this, [this] { apply(options().withPreset(presets_->currentData().toString())); });
    connect(keep, &QPushButton::clicked, this, &RawSaveDialog::savePreset);
    connect(forget_, &QPushButton::clicked, this, [this] {
        rawio::SaveImages::removePreset(presets_->currentData().toString().mid(1));
        last_.preset.clear();
        listPresets();
        update();
    });
    auto* columns = new QHBoxLayout; // deux colonnes : la boîte tient sur un écran de 800 pixels de haut
    layout->addLayout(columns);
    auto* column = new QVBoxLayout;
    columns->addLayout(column, 1);
    const auto group = [&](const QString& title) {
        auto* box = new QGroupBox(title);
        column->addWidget(box);
        return new QFormLayout(box);
    };
    const auto combo = [this](const char* name, const QStringList& items, int at) {
        auto* box = new QComboBox;
        box->setObjectName(QLatin1String(name));
        box->addItems(items);
        box->setCurrentIndex(at);
        connect(box, &QComboBox::currentIndexChanged, this, &RawSaveDialog::update);
        return box;
    };
    const auto spin = [this](const char* name, int low, int high, int value, const QString& suffix = {}) {
        auto* box = new QSpinBox;
        box->setObjectName(QLatin1String(name));
        box->setRange(low, high);
        box->setValue(value);
        box->setSuffix(suffix);
        connect(box, &QSpinBox::valueChanged, this, &RawSaveDialog::update);
        return box;
    };
    auto* where = group(tr("Destination"));
    destination_ = combo("rawSaveDestination", {tr("Enregistrer au même emplacement"), tr("Enregistrer dans un nouvel emplacement")}, o.newFolder);
    where->addRow(destination_);
    auto* line = new QHBoxLayout;
    folderEdit_ = new QLineEdit(o.folder);
    folderEdit_->setObjectName("rawSaveFolder");
    choose_ = new QPushButton(tr("Choisir…"));
    choose_->setAutoDefault(false);
    line->addWidget(folderEdit_, 1);
    line->addWidget(choose_);
    where->addRow(tr("Dossier"), line);
    connect(folderEdit_, &QLineEdit::textChanged, this, &RawSaveDialog::update);
    connect(choose_, &QPushButton::clicked, this, [this] {
        if (const QString dir = QFileDialog::getExistingDirectory(this, tr("Choisir le dossier de destination"), folderEdit_->text()); !dir.isEmpty()) folderEdit_->setText(dir);
    });

    auto* naming = group(tr("Dénomination de fichier"));
    example_ = new QLabel;
    example_->setObjectName("rawSaveExample");
    naming->addRow(tr("Exemple :"), example_);
    auto* cells = new QGridLayout;
    QStringList labels = BatchDialog::namingLabels();
    for (int i = 0; i < 4; ++i) {
        auto* box = new QComboBox;
        box->setObjectName(QStringLiteral("rawSavePart%1").arg(i));
        box->addItems(labels);
        box->setEditable(true); // un texte saisi, comme dans Traitement par lots
        const auto part = i < int(o.parts.size()) ? o.parts[i] : img::BatchNamePart{};
        if (part.kind == img::BatchName::Text) box->setEditText(QString::fromStdString(part.text));
        else box->setCurrentIndex(int(part.kind));
        connect(box, &QComboBox::editTextChanged, this, &RawSaveDialog::update);
        parts_.push_back(box);
        cells->addWidget(box, i / 2, i % 2);
    }
    naming->addRow(cells);
    naming->addRow(tr("N° de série de départ"), begin_ = spin("rawSaveBegin", 0, 999999, o.begin));
    naming->addRow(tr("Extension de fichier"), case_ = combo("rawSaveCase", {tr("minuscules"), tr("MAJUSCULES")}, o.upperExtension));

    auto* format = group(tr("Format"));
    format_ = combo("rawSaveFormat", {}, -1);
    const QStringList writable = imageio::writableSuffixes();
    const std::pair<const char*, const char*> formats[] = {{"JPEG", "jpg"}, {"JPEG XL", "jxl"}, {"AVIF", "avif"}, {"OpenEXR", "exr"}, {"TIFF", "tif"}, {"Photoshop", "psd"}, {"PNG", "png"}};
    for (const auto& [name, suffix] : formats)
        if (writable.contains(QLatin1String(suffix)) || QLatin1String(suffix) == QLatin1String("psd")) format_->addItem(QLatin1String(name), QLatin1String(suffix));
    format_->setCurrentIndex(std::max(0, format_->findData(o.format)));
    format->addRow(tr("Format"), format_);
    jpeg_ = new QWidget;
    auto* jpegRows = new QVBoxLayout(jpeg_);
    jpegRows->setContentsMargins(0, 0, 0, 0);
    auto* kept = new QHBoxLayout;
    jpegRows->addLayout(kept);
    kept->addWidget(new QLabel(tr("Métadonnées")));
    kept->addWidget(metadata_ = combo("rawSaveMetadata", {tr("Copyright uniquement"), tr("Copyright et coordonnées uniquement"), tr("Tout sauf les paramètres de développement"),
                                                          tr("Tout sauf l'appareil photo et le développement"), tr("Tout")}, int(o.metadata)), 1);
    noPlace_ = new QCheckBox(tr("Supprimer les informations de lieu"));
    noPlace_->setObjectName("rawSaveNoPlace");
    noPlace_->setChecked(o.noPlace);
    connect(noPlace_, &QCheckBox::toggled, this, &RawSaveDialog::update);
    jpegRows->addWidget(noPlace_);
    auto* jpeg = new QHBoxLayout;
    jpegRows->addLayout(jpeg);
    jpeg->addWidget(new QLabel(tr("Qualité")));
    jpeg->addWidget(quality_ = spin("rawSaveQuality", 0, 12, o.quality));
    limit_ = new QCheckBox(tr("Limiter la taille du fichier à"));
    limit_->setObjectName("rawSaveLimit");
    limit_->setChecked(o.limit);
    connect(limit_, &QCheckBox::toggled, this, &RawSaveDialog::update);
    jpeg->addWidget(limit_);
    jpeg->addWidget(limitK_ = spin("rawSaveLimitK", 1, 999999, o.limitK, tr(" Ko")));
    format->addRow(jpeg_);

    column->addStretch();
    column = new QVBoxLayout;
    columns->addLayout(column, 1);
    auto* color = group(tr("Espace colorimétrique"));
    space_ = combo("rawSaveSpace", {}, -1);
    for (const auto& [name, id] : {std::pair{"Adobe RGB (1998)", "adobe-rgb-compat"}, std::pair{"Display P3", "display-p3"}, std::pair{"ProPhoto RGB", "prophoto-compat"}, std::pair{"sRGB", "srgb"}})
        space_->addItem(QLatin1String(name), QLatin1String(id));
    space_->setCurrentIndex(std::max(0, space_->findData(o.space)));
    color->addRow(tr("Espace"), space_);
    color->addRow(tr("Profondeur"), depth_ = combo("rawSaveDepth", {tr("8 bits/couche"), tr("16 bits/couche")}, o.depth == 16));
    color->addRow(tr("Mode de rendu"), intent_ = combo("rawSaveIntent", {tr("Perception"), tr("Colorimétrie relative"), tr("Saturation"), tr("Colorimétrie absolue")}, int(o.intent)));

    auto* sizing = group(tr("Taille de l'image"));
    resize_ = new QCheckBox(tr("Redimensionner"));
    resize_->setObjectName("rawSaveResize");
    resize_->setChecked(o.resize);
    connect(resize_, &QCheckBox::toggled, this, &RawSaveDialog::update);
    fit_ = combo("rawSaveFit", {tr("Largeur et hauteur"), tr("Dimensions"), tr("Grand côté"), tr("Petit côté"), tr("Mégapixels"), tr("Pourcentage")}, int(o.fit));
    sizing->addRow(resize_, fit_);
    auto* values = new QHBoxLayout;
    values->addWidget(width_ = spin("rawSaveWidth", 1, 300000, o.width, tr(" px")));
    values->addWidget(height_ = spin("rawSaveHeight", 1, 300000, o.height, tr(" px")));
    values->addWidget(side_ = spin("rawSaveSide", 1, 300000, o.side, tr(" px")));
    megapixels_ = new QDoubleSpinBox;
    megapixels_->setObjectName("rawSaveMegapixels");
    megapixels_->setRange(.1, 1000);
    megapixels_->setDecimals(1);
    megapixels_->setValue(o.megapixels);
    megapixels_->setSuffix(tr(" Mpx"));
    percent_ = new QDoubleSpinBox;
    percent_->setObjectName("rawSavePercent");
    percent_->setRange(1, 1000);
    percent_->setDecimals(1);
    percent_->setValue(o.percent);
    percent_->setSuffix(QStringLiteral(" %"));
    values->addWidget(megapixels_);
    values->addWidget(percent_);
    sizing->addRow(values);
    dontEnlarge_ = new QCheckBox(tr("Ne pas agrandir"));
    dontEnlarge_->setObjectName("rawSaveDontEnlarge");
    dontEnlarge_->setChecked(o.dontEnlarge);
    sizing->addRow(dontEnlarge_);
    sizing->addRow(tr("Résolution"), resolution_ = spin("rawSaveResolution", 1, 9999, o.resolution, tr(" pixels/pouce")));

    auto* output = group(tr("Netteté de sortie"));
    auto* sharpening = new QHBoxLayout;
    sharpening->addWidget(sharpen_ = combo("rawSaveSharpen", {tr("Aucune"), tr("Écran"), tr("Papier mat"), tr("Papier brillant")}, o.sharpen));
    sharpening->addWidget(amount_ = combo("rawSaveAmount", {tr("Faible"), tr("Standard"), tr("Élevé")}, o.amount));
    output->addRow(sharpening);
    column->addStretch();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    ok_ = buttons->button(QDialogButtonBox::Ok);
    ok_->setText(count > 1 ? tr("Enregistrer %1 images").arg(count) : tr("Enregistrer"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(dontEnlarge_, &QCheckBox::toggled, this, &RawSaveDialog::update);
    for (QDoubleSpinBox* box : {megapixels_, percent_}) connect(box, &QDoubleSpinBox::valueChanged, this, &RawSaveDialog::update);
    last_ = options();
    last_.preset = o.preset;
    listPresets();
    update();
}

void RawSaveDialog::listPresets()
{
    presets_->clear();
    presets_->addItem(tr("Personnalisé"), QString());
    presets_->addItem(tr("Enregistrer au format JPEG"), QStringLiteral("jpeg"));
    const QStringList own = rawio::SaveImages::presets();
    if (!own.isEmpty()) presets_->insertSeparator(presets_->count());
    for (const QString& name : own) presets_->addItem(name, QLatin1Char(':') + name);
    if (last_.preset.startsWith(QLatin1Char(':')) && !own.contains(last_.preset.mid(1))) last_.preset.clear();
}

void RawSaveDialog::savePreset()
{
    bool ok = false;
    const QString now = last_.preset.startsWith(QLatin1Char(':')) ? last_.preset.mid(1) : QString();
    const QString name = QInputDialog::getText(this, tr("Enregistrer le paramètre prédéfini"), tr("Nom :"), QLineEdit::Normal, now, &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    if (name != now && rawio::SaveImages::presets().contains(name) &&
        QMessageBox::question(this, tr("Enregistrer le paramètre prédéfini"), tr("Remplacer le paramètre prédéfini « %1 » ?").arg(name)) != QMessageBox::Yes)
        return;
    last_ = options();
    last_.preset = QLatin1Char(':') + name;
    last_.save(rawio::SaveImages::presetGroup(name));
    listPresets();
    update();
}

void RawSaveDialog::apply(const rawio::SaveImages& o)
{
    applying_ = true;
    destination_->setCurrentIndex(o.newFolder);
    folderEdit_->setText(o.folder);
    for (size_t i = 0; i < parts_.size(); ++i) {
        const auto part = i < o.parts.size() ? o.parts[i] : img::BatchNamePart{};
        if (part.kind == img::BatchName::Text) parts_[i]->setEditText(QString::fromStdString(part.text));
        else parts_[i]->setCurrentIndex(int(part.kind)), parts_[i]->setEditText(parts_[i]->itemText(int(part.kind)));
    }
    begin_->setValue(o.begin);
    case_->setCurrentIndex(o.upperExtension);
    format_->setCurrentIndex(std::max(0, format_->findData(o.format)));
    quality_->setValue(o.quality);
    limit_->setChecked(o.limit);
    limitK_->setValue(o.limitK);
    metadata_->setCurrentIndex(int(o.metadata));
    noPlace_->setChecked(o.noPlace);
    space_->setCurrentIndex(std::max(0, space_->findData(o.space)));
    depth_->setCurrentIndex(o.depth == 16);
    intent_->setCurrentIndex(int(o.intent));
    resize_->setChecked(o.resize);
    fit_->setCurrentIndex(int(o.fit));
    width_->setValue(o.width);
    height_->setValue(o.height);
    side_->setValue(o.side);
    megapixels_->setValue(o.megapixels);
    percent_->setValue(o.percent);
    dontEnlarge_->setChecked(o.dontEnlarge);
    resolution_->setValue(o.resolution);
    sharpen_->setCurrentIndex(o.sharpen);
    amount_->setCurrentIndex(o.amount);
    applying_ = false;
    last_ = options();
    last_.preset = o.preset;
    update();
}

rawio::SaveImages RawSaveDialog::options() const
{
    rawio::SaveImages o;
    o.preset = last_.preset;
    o.metadata = img::KeptMetadata(metadata_->currentIndex());
    o.noPlace = noPlace_->isChecked();
    o.newFolder = destination_->currentIndex() == 1;
    o.folder = folderEdit_->text().trimmed();
    o.parts.clear();
    for (const QComboBox* box : parts_) {
        const int at = box->findText(box->currentText(), Qt::MatchExactly | Qt::MatchCaseSensitive);
        if (at >= 0) o.parts.push_back({img::BatchName(at), {}});
        else o.parts.push_back({img::BatchName::Text, box->currentText().toStdString()});
    }
    o.begin = begin_->value();
    o.upperExtension = case_->currentIndex() == 1;
    o.format = format_->currentData().toString();
    o.quality = quality_->value();
    o.limit = limit_->isChecked();
    o.limitK = limitK_->value();
    o.space = space_->currentData().toString();
    o.depth = depth_->currentIndex() == 1 ? 16 : 8;
    o.intent = img::RenderingIntent(intent_->currentIndex());
    o.resize = resize_->isChecked();
    o.fit = rawio::SaveImages::Fit(fit_->currentIndex());
    o.width = width_->value();
    o.height = height_->value();
    o.side = side_->value();
    o.megapixels = megapixels_->value();
    o.percent = percent_->value();
    o.dontEnlarge = dontEnlarge_->isChecked();
    o.resolution = resolution_->value();
    o.sharpen = sharpen_->currentIndex();
    o.amount = amount_->currentIndex();
    return o;
}

void RawSaveDialog::update()
{
    if (!forget_ || !presets_->count() || applying_) return; // la boîte se construit encore
    using Fit = rawio::SaveImages::Fit;
    const rawio::SaveImages o = options();
    if (!(o == last_)) last_ = o, last_.preset.clear();
    presets_->setCurrentIndex(std::max(0, presets_->findData(last_.preset)));
    forget_->setEnabled(last_.preset.startsWith(QLatin1Char(':')));
    folderEdit_->setEnabled(o.newFolder);
    choose_->setEnabled(o.newFolder);
    begin_->setEnabled(o.numbers());
    const bool jpeg = o.format == QLatin1String("jpg");
    jpeg_->setVisible(jpeg);
    limitK_->setEnabled(o.limit);
    depth_->setEnabled(!jpeg);
    fit_->setEnabled(o.resize);
    width_->setVisible(o.fit == Fit::Box || o.fit == Fit::Dimensions);
    height_->setVisible(o.fit == Fit::Box || o.fit == Fit::Dimensions);
    side_->setVisible(o.fit == Fit::LongSide || o.fit == Fit::ShortSide);
    megapixels_->setVisible(o.fit == Fit::Megapixels);
    percent_->setVisible(o.fit == Fit::Percent);
    for (QWidget* w : std::initializer_list<QWidget*>{width_, height_, side_, megapixels_, percent_, dontEnlarge_}) w->setEnabled(o.resize);
    amount_->setEnabled(o.sharpen != 0);
    example_->setText(o.name(first_, date_, 0));
    ok_->setEnabled(!o.newFolder || QFileInfo(o.folder).isDir());
}

// ---------------------------------------------------------------- La fenêtre et son film fixe

namespace
{
std::pair<unsigned, img::CameraRaw> gCopied{0, {}}; // Copier les paramètres : tant qu'Imagine tourne
bool sameRecipe(const rawio::Recipe& a, const rawio::Recipe& b) { return a.settings == b.settings && a.crop == b.crop; }
} // namespace

RawSeriesDialog::RawSeriesDialog(QWidget* parent, const QStringList& paths) : QDialog(parent), defaults_(rawio::Defaults::load())
{
    setObjectName("rawSeries");
    pool_.setMaxThreadCount(1); // une photo décodée à la fois : ses pixels tiennent de la place
    auto* outer = new QVBoxLayout(this);
    auto* middle = new QHBoxLayout;
    outer->addLayout(middle, 1);
    film_ = new QListWidget;
    film_->setObjectName("rawFilmstrip");
    film_->setAccessibleName(tr("Film fixe"));
    film_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    // La vignette, puis dessous le nom, la note et les marques
    film_->setViewMode(QListView::IconMode);
    film_->setFlow(QListView::TopToBottom);
    film_->setWrapping(false);
    film_->setMovement(QListView::Static);
    film_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    film_->setContextMenuPolicy(Qt::CustomContextMenu);
    middle->addWidget(film_);
    place_ = new QVBoxLayout;
    middle->addLayout(place_, 1);
    for (const QString& path : paths) {
        Shot shot;
        shot.path = path;
        const QString side = QString::fromUtf8(rawio::readAll(rawio::sidecar(path)).left(4 << 20));
        shot.rating = shot.readRating = std::clamp(rawio::property(side, QStringLiteral("xmp:Rating")).toInt(), 0, 5);
        shot.label = shot.readLabel = rawio::labelOf(rawio::property(side, QStringLiteral("xmp:Label")));
        const int i = int(shots_.size());
        shots_.push_back(std::move(shot));
        auto* item = new QListWidgetItem(film_);
        item->setData(Qt::UserRole, i);
        item->setToolTip(QDir::toNativeSeparators(path));
        refresh(i);
    }

    auto* bar = new QHBoxLayout;
    outer->addLayout(bar);
    const auto button = [&](const char* name, const QString& text) {
        auto* b = new QPushButton(text);
        b->setObjectName(QLatin1String(name));
        b->setAutoDefault(false);
        bar->addWidget(b);
        return b;
    };
    connect(button("rawSaveImages", tr("Enregistrer les images…")), &QPushButton::clicked, this, &RawSeriesDialog::saveSelected);
    auto* more = button("rawSeriesMenu", tr("Film fixe"));
    connect(more, &QPushButton::clicked, this, [this, more] { menu(more->mapToGlobal(QPoint(0, 0))); });
    {
        const QSettings kept;
        gridZoom_ = std::clamp(kept.value("cameraRaw/gridSize", gridZoom_).toDouble(), .6, 3.);
        if (!std::isfinite(gridZoom_)) gridZoom_ = 1.2;
        grid_ = kept.value("cameraRaw/grid").toBool();
        sort_ = rawio::Sort(std::clamp(kept.value("cameraRaw/sort").toInt(), 0, int(rawio::Sort::Iso)));
        reverse_ = kept.value("cameraRaw/sortReverse").toBool();
    }
    gridButton_ = button("rawGrid", tr("Grille"));
    gridButton_->setCheckable(true);
    gridButton_->setToolTip(tr("Vue en grille (G)"));
    connect(gridButton_, &QPushButton::clicked, this, &RawSeriesDialog::setGrid);
    gridSize_ = new QSlider(Qt::Horizontal);
    gridSize_->setObjectName("rawGridSize");
    gridSize_->setAccessibleName(tr("Taille des vignettes"));
    gridSize_->setToolTip(tr("Taille des vignettes"));
    gridSize_->setRange(3, 15); // par cinquièmes, de 0,6 à 3
    gridSize_->setValue(qRound(gridZoom_ * 5));
    gridSize_->setFixedWidth(110);
    bar->addWidget(gridSize_);
    connect(gridSize_, &QSlider::valueChanged, this, [this](int v) {
        gridZoom_ = v / 5.;
        QSettings().setValue("cameraRaw/gridSize", gridZoom_);
        layFilm();
    });
    sorts_ = new QComboBox;
    sorts_->setObjectName("rawSort");
    sorts_->setAccessibleName(tr("Trier par"));
    bar->addWidget(sorts_);
    auto* backwards = new QCheckBox(tr("Ordre inverse"));
    backwards->setObjectName("rawSortReverse");
    backwards->setChecked(reverse_);
    bar->addWidget(backwards);
    connect(sorts_, &QComboBox::activated, this, [this] { sortBy(rawio::Sort(sorts_->currentData().toInt()), reverse_); });
    connect(backwards, &QCheckBox::toggled, this, [this](bool on) { sortBy(sort_, on); });
    auto* filters = filterBar();
    outer->insertWidget(0, filters);
    filters->hide();
    auto* filter = button("rawFilter", tr("Filtrer"));
    filter->setCheckable(true);
    connect(filter, &QPushButton::toggled, filters, &QWidget::setVisible);
    bar->addStretch();
    connect(button("rawCancel", tr("Annuler")), &QPushButton::clicked, this, &RawSeriesDialog::reject);
    connect(button("rawDone", tr("Terminé")), &QPushButton::clicked, this, &RawSeriesDialog::finish);
    auto* openButton = button("rawOpen", tr("Ouvrir"));
    openButton->setDefault(true);
    connect(openButton, &QPushButton::clicked, this, &RawSeriesDialog::open);

    connect(film_, &QListWidget::customContextMenuRequested, this, [this](QPoint at) { menu(film_->viewport()->mapToGlobal(at)); });
    connect(film_, &QListWidget::itemSelectionChanged, this, [this] {
        if (switching_) return;
        // Un clic simple montre la photo ; avec Ctrl ou Maj il ne change que la sélection, où la photo montrée reste
        const auto items = film_->selectedItems();
        const bool only = !(QGuiApplication::keyboardModifiers() & (Qt::ControlModifier | Qt::ShiftModifier));
        const int one = items.size() == 1 ? items.front()->data(Qt::UserRole).toInt() : -1;
        QTimer::singleShot(0, this, [this, one, only] {
            if (one >= 0 && one != shown_ && only) show(one);
            select(selected());
        });
    });

    const auto key = [this](const QString& keys, const std::function<void()>& run) {
        auto* s = new QShortcut(QKeySequence(keys), this);
        connect(s, &QShortcut::activated, this, run);
    };
    key(QStringLiteral("G"), [this] { setGrid(!grid_); });
    key(QStringLiteral("Ctrl+A"), [this] { select(filmOrder()); });
    const auto ask = [this](bool copying) {
        if (shown_ < 0) return;
        RawGroupsDialog dlg(this, copying, editor_->settings(), shots_[shown_].defaults);
        if (dlg.exec() != QDialog::Accepted) return;
        if (copying) copy(dlg.pieces());
        else synchronize(dlg.pieces());
    };
    key(QStringLiteral("Alt+S"), [this, ask] {
        if (selected().size() > 1) ask(false);
    });
    key(QStringLiteral("Ctrl+C"), [this] { copy(rawio::AllPieces); });
    key(QStringLiteral("Ctrl+Alt+C"), [ask] { ask(true); });
    key(QStringLiteral("Ctrl+V"), [this] { paste(); });
    for (int i = 0; i <= 5; ++i) key(QString::number(i), [this, i] { rate(i); });
    for (int i = 0; i < 4; ++i) key(QString::number(6 + i), [this, i] { setLabel(i); });
    key(QStringLiteral("Ctrl+Shift+0"), [this] { setLabel(4); });
    key(QStringLiteral("Alt+Del"), [this] { setRejected(!shots_[shown_].rejected); });

    drawing_ = new QTimer(this);
    drawing_->setSingleShot(true);
    drawing_->setInterval(120);
    connect(drawing_, &QTimer::timeout, this, [this] {
        for (int i = 0; i < int(shots_.size()); ++i)
            if (shots_[i].dirty) draw(i);
    });
    resize(QSize(1360, 860).boundedTo(screen()->availableSize() * .95));
    setGrid(grid_);
    listValues();
    for (int i = 0; i < int(shots_.size()) && shown_ < 0; ++i) show(i);
    for (int i = 0; i < int(shots_.size()); ++i) later(i);
}

RawSeriesDialog::~RawSeriesDialog()
{
    pool_.clear();
    pool_.waitForDone();
    delete editor_; // avant sa session
}

// Les réglages de départ d'une photo : ceux de son fichier .xmp ou des Paramètres RAW par défaut, et ceux du retour aux valeurs
// par défaut ; l'image n'est décodée que si les tonalités automatiques la demandent
bool RawSeriesDialog::start(int index)
{
    Shot& shot = shots_[index];
    if (shot.started || shot.unreadable) return shot.started;
    const QByteArray data = rawio::readAll(shot.path);
    const auto bytes = rawio::bytesOf(data);
    if (data.isEmpty()) {
        shot.unreadable = true;
        refresh(index);
        return false;
    }
    std::optional<img::Document> decoded;
    const auto pixels = [&]() -> const img::Document* {
        if (shot.small) return shot.small.get();
        QString error;
        img::RawCurve curve;
        if (!decoded && !rawio::decode(bytes, defaults_, 300, decoded.emplace(), error, curve)) decoded.reset();
        return decoded ? &*decoded : nullptr;
    };
    shot.now = shot.opened = rawio::startingRecipe(shot.path, bytes, pixels, defaults_, true, &notes);
    shot.defaults = rawio::startingRecipe(shot.path, bytes, pixels, defaults_, false).settings;
    shot.started = true;
    return true;
}

// La vignette : la photo décodée hors du fil de la fenêtre, puis développée ici à sa petite taille
void RawSeriesDialog::later(int index)
{
    pool_.start(img::withColorSettings([this, index, path = shots_[index].path, defaults = defaults_] {
        auto doc = std::make_shared<img::Document>();
        const QByteArray data = rawio::readAll(path);
        const auto blocks = img::metadataBlocks(rawio::bytesOf(data));
        const auto rows = img::readCamera(blocks.exif, blocks.xmp);
        const auto camera = img::readCameraInfo(blocks.exif.data(), blocks.exif.size());
        QString error;
        img::RawCurve curve;
        double scale = 0;
        QSize size;
        if (!data.isEmpty() && rawio::decode(rawio::bytesOf(data), defaults, 300, *doc, error, curve)) {
            size = {doc->width(), doc->height()};
            scale = std::min(1., 256. / std::max(size.width(), size.height()));
            if (scale < 1) img::resizeDocument(*doc, std::max(1, qRound(size.width() * scale)), std::max(1, qRound(size.height() * scale)), img::Resample::Bilinear);
        }
        QMetaObject::invokeMethod(this, [this, index, doc, curve, scale, size, rows, camera] {
            Shot& shot = shots_[index];
            const auto text = [&](int row) { return QString::fromStdString(rows[size_t(row)]); };
            shot.date = text(10);
            // Le modèle seul quand il commence déjà par la marque
            const QString make = text(0), model = text(1);
            shot.camera = model.startsWith(make.section(' ', 0, 0), Qt::CaseInsensitive) || model.isEmpty() ? (model.isEmpty() ? make : model) : make + ' ' + model;
            shot.lens = text(3);
            shot.aperture = camera.fNumber, shot.focal = camera.focal, shot.shutter = camera.exposureTime, shot.iso = camera.iso;
            shot.size = size;
            if (scale > 0) {
                shot.small = doc;
                shot.scale = scale;
                shot.curve = curve;
                if (start(index)) draw(index);
            } else shot.unreadable = true;
            refresh(index);
            listValues();
            if (sort_ != rawio::Sort::Added) arrange();
        }, Qt::QueuedConnection);
    }));
}

QStringList RawSeriesDialog::unreadable() const
{
    QStringList out;
    for (const Shot& shot : shots_)
        if (shot.unreadable) out << shot.path;
    return out;
}

void RawSeriesDialog::draw(int index)
{
    Shot& shot = shots_[index];
    shot.dirty = false;
    if (!shot.small || !shot.started) return;
    img::Document doc = *shot.small;
    rawio::developInto(doc, shot.now, shot.curve, float(shot.scale));
    if (!img::convertToProfile(doc, img::IccProfile::builtin("srgb"), {})) return;
    const auto& layer = *doc.activeLayer();
    std::vector<float> px(size_t(doc.width()) * doc.height() * 4);
    img::readRgba(layer.pixels, &doc.color, doc.bounds().translated(-layer.x, -layer.y), px.data());
    QImage picture(doc.width(), doc.height(), QImage::Format_RGB32);
    for (int y = 0; y < doc.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(picture.scanLine(y));
        for (int x = 0; x < doc.width(); ++x) {
            const float* p = &px[(size_t(y) * doc.width() + x) * 4];
            const auto level = [](float v) { return int(std::lround(std::clamp(v, 0.f, 1.f) * 255)); };
            line[x] = qRgb(level(p[0]), level(p[1]), level(p[2]));
        }
    }
    shot.picture = picture;
    refresh(index);
}

void RawSeriesDialog::refresh(int index)
{
    const Shot& shot = shots_[index];
    for (int i = 0; i < film_->count(); ++i) {
        auto* item = film_->item(i);
        if (item->data(Qt::UserRole).toInt() != index) continue;
        QStringList text{film_->fontMetrics().elidedText(QFileInfo(shot.path).fileName(), Qt::ElideMiddle, thumb())}, marks, first;
        if (shot.rating) first << QString(shot.rating, QChar(0x2605));
        if (shot.label >= 0) first << rawio::labelNames()[shot.label];
        if (!first.isEmpty()) text << first.join(QStringLiteral(" · "));
        if (shot.rejected) marks << tr("Rejetée");
        if (shot.trash) marks << tr("À supprimer");
        if (shot.unreadable) marks << tr("Illisible");
        if (!marks.isEmpty()) text << marks.join(QStringLiteral(" · "));
        item->setText(text.join('\n'));
        item->setForeground(shot.label >= 0 ? QBrush(rawio::kLabelColors[shot.label]) : QBrush());
        // La vignette au milieu d'une case de taille fixe : les noms s'alignent, quelle que soit l'orientation
        const double ratio = devicePixelRatioF();
        QPixmap cell(QSize(thumb(), thumb() * 3 / 4) * ratio);
        cell.fill(Qt::transparent);
        if (!shot.picture.isNull()) {
            const QImage fitted = shot.picture.scaled(cell.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
            QPainter(&cell).drawImage((cell.width() - fitted.width()) / 2, (cell.height() - fitted.height()) / 2, fitted);
        }
        cell.setDevicePixelRatio(ratio);
        item->setSizeHint({thumb() + 12, thumb() * 3 / 4 + 3 * film_->fontMetrics().lineSpacing() + 12});
        QIcon icon(cell);
        icon.addPixmap(cell, QIcon::Selected); // sans la teinte de la sélection
        item->setIcon(icon);
        if (shot.unreadable) item->setFlags(Qt::NoItemFlags);
    }
}

bool RawSeriesDialog::show(int index)
{
    if (index < 0 || index >= int(shots_.size())) return false;
    if (index == shown_) return true;
    edited();
    if (!start(index)) return false;
    const QByteArray data = rawio::readAll(shots_[index].path);
    img::Document doc;
    QString error;
    img::RawCurve curve;
    if (!rawio::decode(rawio::bytesOf(data), defaults_, 300, doc, error, curve)) {
        shots_[index].unreadable = true;
        notes << tr("%1 : %2").arg(QFileInfo(shots_[index].path).fileName(), error);
        refresh(index);
        return false;
    }
    if (editor_) {
        editor_->edited = nullptr;
        delete editor_;
        editor_ = nullptr;
    }
    session_ = std::make_unique<Session>(std::move(doc), QFileInfo(shots_[index].path).fileName());
    shown_ = index;
    const Shot& shot = shots_[index];
    editor_ = new CameraRawDialog(this, session_.get());
    editor_->setWindowFlags(Qt::Widget);
    editor_->opening(shot.path, shot.opened.settings, shot.opened.crop, curve);
    if (!sameRecipe(shot.now, shot.opened)) editor_->setRecipe(shot.now.settings, shot.now.crop);
    if (auto* box = editor_->findChild<QDialogButtonBox*>()) box->hide();
    connect(editor_, &QDialog::rejected, this, &RawSeriesDialog::reject); // Échap
    last_ = editor_->settings();
    editor_->edited = [this] { edited(); };
    editor_->resetter = [this](bool toDefault) { reset(toDefault); };
    place_->addWidget(editor_);
    editor_->setVisible(!grid_);
    setWindowTitle(tr("Camera Raw (%1)").arg(QFileInfo(shot.path).fileName()));
    for (int i = 0; i < film_->count(); ++i)
        if (film_->item(i)->data(Qt::UserRole).toInt() == index) film_->scrollToItem(film_->item(i));
    select({index});
    return true;
}

QList<int> RawSeriesDialog::filmOrder() const
{
    QList<int> out;
    for (int i = 0; i < film_->count(); ++i)
        if (!film_->item(i)->isHidden() && (film_->item(i)->flags() & Qt::ItemIsSelectable)) out << film_->item(i)->data(Qt::UserRole).toInt();
    return out;
}

QList<int> RawSeriesDialog::selected() const
{
    QList<int> out;
    for (int i = 0; i < film_->count(); ++i) {
        const auto* item = film_->item(i);
        const int shot = item->data(Qt::UserRole).toInt();
        if (shot == shown_ || (item->isSelected() && !item->isHidden())) out << shot;
    }
    return out;
}

void RawSeriesDialog::select(const QList<int>& shots)
{
    switching_ = true;
    for (int i = 0; i < film_->count(); ++i) {
        const int shot = film_->item(i)->data(Qt::UserRole).toInt();
        film_->item(i)->setSelected(shot == shown_ || shots.contains(shot));
    }
    switching_ = false;
}

void RawSeriesDialog::put(int index, const img::CameraRaw& settings, const img::RawCrop* crop)
{
    if (!start(index)) return;
    Shot& shot = shots_[index];
    shot.now.settings = settings;
    if (crop) shot.now.crop = *crop;
    shot.dirty = true;
    drawing_->start();
    if (index != shown_) return;
    last_ = settings; // une photo après l'autre a reçu ce réglage : il ne se répand pas une seconde fois
    editor_->setRecipe(settings, shot.now.crop);
}

// Une retouche de la photo montrée : ce qu'elle change passe aux autres photos choisies, réglage par réglage
void RawSeriesDialog::edited()
{
    if (!editor_ || shown_ < 0) return;
    const img::CameraRaw now = editor_->settings();
    Shot& shot = shots_[shown_];
    if (now == last_ && shot.now.crop == editor_->crop()) return;
    const img::CameraRaw before = std::exchange(last_, now);
    shot.now = {now, editor_->crop()};
    shot.dirty = true;
    drawing_->start();
    if (before == now) return;
    for (int i : selected())
        if (i != shown_ && start(i)) put(i, rawio::withEdit(before, now, shots_[i].now.settings));
}

void RawSeriesDialog::synchronize(unsigned pieces)
{
    edited();
    if (shown_ < 0) return;
    const img::CameraRaw from = shots_[shown_].now.settings;
    for (int i : selected())
        if (i != shown_ && start(i)) put(i, rawio::withPieces(from, shots_[i].now.settings, pieces));
}

void RawSeriesDialog::copy(unsigned pieces)
{
    edited();
    if (shown_ >= 0 && pieces) gCopied = {pieces, shots_[shown_].now.settings};
}

void RawSeriesDialog::paste()
{
    edited();
    if (!gCopied.first) return;
    for (int i : selected())
        if (start(i)) put(i, rawio::withPieces(gCopied.second, shots_[i].now.settings, gCopied.first));
}

void RawSeriesDialog::reset(bool toDefault)
{
    edited();
    for (int i : selected())
        if (start(i)) {
            const img::RawCrop none;
            const rawio::Recipe opened = shots_[i].opened;
            put(i, toDefault ? shots_[i].defaults : opened.settings, toDefault ? &none : &opened.crop);
        }
}
void RawSeriesDialog::resetToOpen() { reset(false); }
void RawSeriesDialog::resetToDefault() { reset(true); }

void RawSeriesDialog::applyPrevious()
{
    edited();
    if (const auto settings = rawio::previousSettings())
        for (int i : selected()) put(i, *settings);
}

void RawSeriesDialog::mark(const std::function<void(Shot&)>& change)
{
    for (int i : selected()) {
        change(shots_[i]);
        refresh(i);
    }
    arrange();
}
void RawSeriesDialog::rate(int stars) { mark([&](Shot& s) { s.rating = std::clamp(stars, 0, 5); }); }
void RawSeriesDialog::setLabel(int label)
{
    // La même étiquette une seconde fois l'enlève
    const bool off = std::ranges::all_of(selected(), [&](int i) { return shots_[i].label == label; });
    mark([&](Shot& s) { s.label = off ? -1 : label; });
}
void RawSeriesDialog::setRejected(bool on) { mark([&](Shot& s) { s.rejected = on; }); }
void RawSeriesDialog::setTrash(bool on) { mark([&](Shot& s) { s.trash = on; }); }

int RawSeriesDialog::thumb() const { return grid_ ? qRound(rawio::kThumb * gridZoom_) : rawio::kThumb; }

// Le film fixe à gauche de l'image, ou la grille à sa place : la même liste, avec sa sélection
void RawSeriesDialog::layFilm()
{
    static_cast<QBoxLayout*>(place_->parent())->setStretchFactor(place_, grid_ ? 0 : 1); // caché, il garderait sa largeur
    film_->setFlow(grid_ ? QListView::LeftToRight : QListView::TopToBottom);
    film_->setWrapping(grid_);
    film_->setResizeMode(grid_ ? QListView::Adjust : QListView::Fixed);
    film_->setSpacing(grid_ ? 4 : 0);
    film_->setIconSize({thumb(), thumb() * 3 / 4});
    film_->setMinimumWidth(grid_ ? 0 : rawio::kThumb + 36);
    film_->setMaximumWidth(grid_ ? QWIDGETSIZE_MAX : rawio::kThumb + 36);
    film_->setAccessibleName(grid_ ? tr("Vue en grille") : tr("Film fixe"));
    for (int i = 0; i < int(shots_.size()); ++i) refresh(i);
}

void RawSeriesDialog::setGrid(bool on)
{
    grid_ = on;
    QSettings().setValue("cameraRaw/grid", on);
    gridButton_->setChecked(on);
    gridSize_->setVisible(on);
    if (editor_) editor_->setVisible(!on);
    layFilm();
    for (int i = 0; i < film_->count(); ++i)
        if (film_->item(i)->data(Qt::UserRole).toInt() == shown_) film_->scrollToItem(film_->item(i));
}

QWidget* RawSeriesDialog::filterBar()
{
    auto* bar = new QWidget;
    bar->setObjectName("rawFilterBar");
    auto* row = new QHBoxLayout(bar);
    row->setContentsMargins(0, 0, 0, 0);
    const auto again = [this] { filterBy(rawio::Filter(filter_)); };
    const auto combo = [&](const char* name, const QString& label) {
        auto* box = new QComboBox;
        box->setObjectName(QLatin1String(name));
        box->setAccessibleName(label);
        box->setSizeAdjustPolicy(QComboBox::AdjustToContents);
        row->addWidget(box);
        return box;
    };
    auto* compare = combo("rawFilterCompare", tr("Note"));
    compare->addItems({tr("Au moins"), tr("Exactement"), tr("Au plus")});
    connect(compare, &QComboBox::currentIndexChanged, this, [this, again](int i) { filter_.compare = rawio::Filter::Compare(i), again(); });
    auto* stars = combo("rawFilterStars", tr("Étoiles"));
    stars->addItem(tr("Toutes les notes"));
    for (int i = 1; i <= 5; ++i) stars->addItem(QString(i, QChar(0x2605)));
    connect(stars, &QComboBox::currentIndexChanged, this, [this, again](int i) { filter_.stars = i, again(); });
    const auto toggle = [&](const QString& name, const QString& text, const std::function<void(bool)>& set, const QColor& color = {}) {
        auto* b = new QToolButton;
        b->setObjectName(name);
        b->setCheckable(true);
        b->setText(text);
        b->setToolTip(text);
        if (color.isValid()) { // les étiquettes : leur couleur seule, le nom dans la bulle
            QPixmap dot(12, 12);
            dot.fill(color);
            b->setIcon(dot);
            b->setAccessibleName(text);
        }
        connect(b, &QToolButton::toggled, this, [set, again](bool on) { set(on), again(); });
        row->addWidget(b);
    };
    for (int i = 0; i <= 5; ++i)
        toggle(QStringLiteral("rawFilterLabel%1").arg(i), i < 5 ? rawio::labelNames()[i] : tr("Sans étiquette"), [this, i](bool on) {
            const int label = i < 5 ? i : -1;
            filter_.labels.removeAll(label);
            if (on) filter_.labels << label;
        }, i < 5 ? rawio::kLabelColors[i] : QColor());
    toggle("rawFilterRejected", tr("Rejetées"), [this](bool on) { filter_.rejected = on; });
    toggle("rawFilterTrash", tr("À supprimer"), [this](bool on) { filter_.trash = on; });
    const auto values = [&](QComboBox*& box, const char* name, const QString& label, QString rawio::Filter::* field) {
        box = combo(name, label);
        connect(box, &QComboBox::activated, this, [this, box, field, again] { filter_.*field = box->currentData().toString(), again(); });
    };
    values(dates_, "rawFilterDate", tr("Date"), &rawio::Filter::date);
    values(types_, "rawFilterType", tr("Type"), &rawio::Filter::type);
    values(cameras_, "rawFilterCamera", tr("Appareil photo"), &rawio::Filter::camera);
    values(lenses_, "rawFilterLens", tr("Objectif"), &rawio::Filter::lens);
    row->addStretch();
    return bar;
}

bool RawSeriesDialog::sortable(rawio::Sort key) const
{
    using S = rawio::Sort;
    return std::ranges::any_of(shots_, [key](const Shot& s) {
        switch (key) {
        case S::Date: return !s.date.isEmpty();
        case S::Pixels: case S::Aspect: return !s.size.isEmpty();
        case S::Aperture: return s.aperture > 0;
        case S::Focal: return s.focal > 0;
        case S::Shutter: return s.shutter > 0;
        case S::Iso: return s.iso > 0;
        default: return true;
        }
    });
}

void RawSeriesDialog::listValues()
{
    const QString names[] = {tr("Ordre d'ajout"), tr("Date de prise de vue"), tr("Nom du fichier"), tr("Type de fichier"), tr("Dimensions"), tr("Proportions"),
                             tr("Note"), tr("Étiquette"), tr("Ouverture"), tr("Focale"), tr("Vitesse d'obturation"), tr("ISO")};
    sorts_->clear();
    for (int i = 0; i < int(std::size(names)); ++i)
        if (sortable(rawio::Sort(i))) sorts_->addItem(tr("Trier par : %1").arg(names[i]), i);
    sorts_->setCurrentIndex(std::max(0, sorts_->findData(int(sort_))));
    const auto fill = [&](QComboBox* box, const QString& now, const auto& of) {
        QStringList all;
        for (const Shot& s : shots_)
            if (const QString v = of(s); !v.isEmpty()) all << v;
        all.sort();
        all.removeDuplicates();
        box->clear();
        box->addItem(tr("%1 : tous").arg(box->accessibleName()), QString());
        for (const QString& v : all) box->addItem(v, v);
        box->setCurrentIndex(std::max(0, box->findData(now)));
        box->setVisible(!all.isEmpty());
    };
    fill(dates_, filter_.date, [](const Shot& s) { return s.date.left(10); });
    fill(types_, filter_.type, [](const Shot& s) { return QFileInfo(s.path).suffix().toLower(); });
    fill(cameras_, filter_.camera, [](const Shot& s) { return s.camera; });
    fill(lenses_, filter_.lens, [](const Shot& s) { return s.lens; });
}

void RawSeriesDialog::sortBy(rawio::Sort key, bool reverse)
{
    sort_ = key;
    reverse_ = reverse;
    QSettings s;
    s.setValue("cameraRaw/sort", int(key));
    s.setValue("cameraRaw/sortReverse", reverse);
    sorts_->setCurrentIndex(std::max(0, sorts_->findData(int(key))));
    arrange();
}
void RawSeriesDialog::filterBy(const rawio::Filter& filter)
{
    filter_ = filter;
    arrange();
}

void RawSeriesDialog::arrange()
{
    using S = rawio::Sort;
    const QList<int> chosen = selected();
    const S by = sortable(sort_) ? sort_ : S::Added;
    const auto file = [&](int i) { return QFileInfo(shots_[i].path).fileName().toLower(); };
    const auto type = [&](int i) { return QFileInfo(shots_[i].path).suffix().toLower(); };
    const auto area = [](const Shot& s) { return qint64(s.size.width()) * s.size.height(); };
    const auto known = [](auto a, auto b, bool hasA, bool hasB) { return hasA && hasB ? a < b : hasA && !hasB; }; // une photo sans la donnée vient après
    const auto more = [&](double a, double b) { return known(a, b, a > 0, b > 0); };
    const auto less = [&](int a, int b) {
        const Shot &x = shots_[a], &y = shots_[b];
        switch (by) {
        case S::Date: return known(x.date, y.date, !x.date.isEmpty(), !y.date.isEmpty());
        case S::Name: return file(a) < file(b);
        case S::Type: return type(a) != type(b) ? type(a) < type(b) : file(a) < file(b);
        case S::Pixels: return more(double(area(x)), double(area(y)));
        case S::Aspect: return more(x.size.isEmpty() ? 0 : double(x.size.width()) / x.size.height(), y.size.isEmpty() ? 0 : double(y.size.width()) / y.size.height());
        case S::Rating: return x.rating < y.rating;
        case S::Label: return known(x.label, y.label, x.label >= 0, y.label >= 0);
        case S::Aperture: return more(x.aperture, y.aperture);
        case S::Focal: return more(x.focal, y.focal);
        case S::Shutter: return more(x.shutter, y.shutter);
        case S::Iso: return more(x.iso, y.iso);
        default: return a < b;
        }
    };
    const auto shows = [&](const Shot& s) {
        using F = rawio::Filter;
        const F& f = filter_;
        const bool stars = !f.stars || (f.compare == F::AtLeast ? s.rating >= f.stars : f.compare == F::Exactly ? s.rating == f.stars : s.rating <= f.stars);
        const auto same = [](const QString& want, const QString& have) { return want.isEmpty() || want == have; };
        return stars && (f.labels.isEmpty() || f.labels.contains(s.label)) && (!f.rejected || s.rejected) && (!f.trash || s.trash) && same(f.date, s.date.left(10)) &&
               same(f.type, QFileInfo(s.path).suffix().toLower()) && same(f.camera, s.camera) && same(f.lens, s.lens);
    };
    switching_ = true;
    std::vector<QListWidgetItem*> items;
    while (film_->count()) items.push_back(film_->takeItem(0));
    std::ranges::sort(items, {}, [](const QListWidgetItem* i) { return i->data(Qt::UserRole).toInt(); });
    std::ranges::stable_sort(items, [&](const QListWidgetItem* a, const QListWidgetItem* b) {
        const int x = a->data(Qt::UserRole).toInt(), y = b->data(Qt::UserRole).toInt();
        return less(x, y);
    });
    if (reverse_) std::ranges::reverse(items);
    for (auto* item : items) {
        const int i = item->data(Qt::UserRole).toInt();
        film_->addItem(item);
        item->setHidden(!shows(shots_[i]));
    }
    switching_ = false;
    select(chosen);
}

void RawSeriesDialog::menu(QPoint at)
{
    if (shown_ < 0) return;
    QMenu menu(this);
    const auto add = [&](const QString& text, const QString& keys, const std::function<void()>& run, bool enabled = true) {
        auto* a = menu.addAction(keys.isEmpty() ? text : text + '\t' + theme::shownKeys(QKeySequence(keys)));
        a->setEnabled(enabled);
        connect(a, &QAction::triggered, this, run);
        return a;
    };
    const auto ask = [this](bool copying) {
        RawGroupsDialog dlg(this, copying, editor_->settings(), shots_[shown_].defaults);
        if (dlg.exec() != QDialog::Accepted) return;
        if (copying) copy(dlg.pieces());
        else synchronize(dlg.pieces());
    };
    add(tr("Tout sélectionner"), QStringLiteral("Ctrl+A"), [this] { select(filmOrder()); });
    {
        auto* a = add(tr("Vue en grille"), QStringLiteral("G"), [this] { setGrid(!grid_); });
        a->setCheckable(true);
        a->setChecked(grid_);
    }
    add(tr("Synchroniser…"), QStringLiteral("Alt+S"), [ask] { ask(false); }, selected().size() > 1);
    menu.addSeparator();
    add(tr("Copier les paramètres"), QStringLiteral("Ctrl+C"), [this] { copy(rawio::AllPieces); });
    add(tr("Copier les paramètres sélectionnés…"), QStringLiteral("Ctrl+Alt+C"), [ask] { ask(true); });
    add(tr("Coller les paramètres"), QStringLiteral("Ctrl+V"), [this] { paste(); }, gCopied.first != 0);
    add(tr("Appliquer les paramètres précédents"), {}, [this] { applyPrevious(); }, rawio::previousSettings().has_value());
    add(tr("Rétablir l'ouverture"), {}, [this] { resetToOpen(); });
    add(tr("Rétablir les valeurs par défaut"), {}, [this] { resetToDefault(); });
    menu.addSeparator();
    const Shot& shot = shots_[shown_];
    auto* stars = menu.addMenu(tr("Note"));
    for (int i = 0; i <= 5; ++i) {
        auto* a = stars->addAction(i ? QString(i, QChar(0x2605)) : tr("Aucune note"));
        a->setCheckable(true);
        a->setChecked(shot.rating == i);
        connect(a, &QAction::triggered, this, [this, i] { rate(i); });
    }
    auto* labels = menu.addMenu(tr("Étiquette"));
    for (int i = 0; i < 5; ++i) {
        auto* a = labels->addAction(rawio::labelNames()[i]);
        a->setCheckable(true);
        a->setChecked(shot.label == i);
        connect(a, &QAction::triggered, this, [this, i] { setLabel(i); });
    }
    const auto check = [&](const QString& text, const QString& keys, bool on, void (RawSeriesDialog::*set)(bool)) {
        auto* a = add(text, keys, [this, on, set] { (this->*set)(!on); });
        a->setCheckable(true);
        a->setChecked(on);
    };
    check(tr("Rejeter"), QStringLiteral("Alt+Del"), shot.rejected, &RawSeriesDialog::setRejected);
    check(tr("Marquer pour suppression"), {}, shot.trash, &RawSeriesDialog::setTrash);
    menu.addSeparator();
    add(tr("Enregistrer les images…"), {}, [this] { saveSelected(); });
    menu.exec(at);
}

void RawSeriesDialog::saveSelected()
{
    edited();
    QList<rawio::Photo> list;
    for (int i : selected())
        if (start(i)) list << rawio::Photo{shots_[i].path, shots_[i].now};
    if (list.isEmpty()) return;
    const int first = selected().front();
    RawSaveDialog dlg(this, rawio::SaveImages::load(), shots_[first].path, shots_[first].date, int(list.size()));
    if (dlg.exec() != QDialog::Accepted) return;
    rawio::SaveImages options = dlg.options();
    options.save();
    QProgressDialog wait(tr("Enregistrement des images…"), tr("Arrêter"), 0, int(list.size()), this);
    wait.setWindowModality(Qt::WindowModal);
    wait.setMinimumDuration(0);
    const auto report = rawio::saveImages(list, options, [&](int i) {
        wait.setLabelText(tr("Enregistrement de l'image %1 sur %2…").arg(i + 1).arg(list.size()));
        wait.setValue(i);
        return !wait.wasCanceled();
    });
    wait.reset();
    if (options.numbers()) options.begin += int(list.size()); // la suite reprend après le dernier numéro
    options.save();
    QStringList text;
    if (report.stopped) text << tr("Enregistrement arrêté : %1 images sur %2 écrites.").arg(report.files.size()).arg(list.size());
    text << report.errors << report.warnings;
    if (!text.isEmpty()) QMessageBox::warning(this, tr("Enregistrer les images"), text.join('\n'));
}

void RawSeriesDialog::open()
{
    edited();
    photos.clear();
    for (int i : selected())
        if (start(i)) photos << rawio::Photo{shots_[i].path, shots_[i].now};
    if (photos.isEmpty()) return;
    rawio::rememberSettings(shots_[shown_].now.settings);
    accept();
}

void RawSeriesDialog::finish()
{
    edited();
    QStringList problems, trash;
    for (int i = 0; i < int(shots_.size()); ++i) {
        const Shot& shot = shots_[i];
        if (shot.trash) {
            trash << shot.path;
            continue;
        }
        const bool marked = shot.rating != shot.readRating || shot.label != shot.readLabel;
        if (!marked && (!shot.started || sameRecipe(shot.now, shot.opened))) continue;
        const QString name = QFileInfo(shot.path).fileName();
        if (!defaults_.readXmp) {
            problems << tr("%1 : les réglages ne sont pas écrits, car les fichiers .xmp associés ne sont pas lus (Paramètres RAW par défaut).").arg(name);
            continue;
        }
        if (QFileInfo(shot.path).suffix().compare(QLatin1String("dng"), Qt::CaseInsensitive) == 0) { // ses réglages sont dans le fichier, qu'Imagine n'écrit pas
            problems << tr("%1 : les réglages d'un fichier DNG ne sont pas écrits.").arg(name);
            continue;
        }
        const QString side = rawio::sidecar(shot.path);
        const bool exists = QFile::exists(side);
        if (!start(i)) continue;
        const rawio::Recipe& recipe = shot.now;
        if (!exists && !shot.rating && shot.label < 0 && recipe.crop == img::RawCrop{} && recipe.settings == shot.defaults) continue;
        if (exists && !rawio::readAll(side).contains("x:xmptk=\"Imagine\"")) {
            problems << tr("%1 : le fichier .xmp associé vient d'une autre application, il n'est pas remplacé.").arg(name);
            continue;
        }
        QByteArray xmp = saveCameraRawXmp(recipe.settings, recipe.crop);
        QByteArray marks;
        if (shot.rating) marks += "\n   xmp:Rating=\"" + QByteArray::number(shot.rating) + '"';
        if (shot.label >= 0) marks += QByteArray("\n   xmp:Label=\"") + rawio::kLabels[shot.label] + '"';
        if (!marks.isEmpty()) xmp.replace("rdf:about=\"\"", "rdf:about=\"\"\n    xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\"" + marks);
        QString error;
        if (!documentio::writeBytes(side, xmp, error)) problems << tr("%1 : %2").arg(name, error);
    }
    for (const QString& path : trash)
        if (!QFile::moveToTrash(path)) problems << tr("%1 : impossible de le mettre à la corbeille.").arg(QFileInfo(path).fileName());
    if (!problems.isEmpty()) QMessageBox::warning(this, tr("Camera Raw"), problems.join('\n'));
    if (shown_ >= 0 && shots_[shown_].started) rawio::rememberSettings(shots_[shown_].now.settings);
    done(QDialog::Rejected); // rien ne s'ouvre
}
