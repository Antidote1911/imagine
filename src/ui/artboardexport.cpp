#include "artboardexport.h"

#include "colorpicker.h"
#include "core/artboard.h"
#include "core/document.h"
#include "core/imagefile.h"
#include "core/layercomps.h"
#include "core/pdfexport.h"
#include "documentio.h"
#include "filebands.h"
#include "pdfsave.h"
#include "scaledslider.h"
#include "session.h"
#include "imageio.h"
#include "jpegwriter.h"
#include "psdfiles.h"

#include <QApplication>
#include <QBuffer>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImageWriter>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadioButton>
#include <QHash>
#include <QSaveFile>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

// Le contexte de traduction des textes de ce fichier
struct ArtboardExport {
    Q_DECLARE_TR_FUNCTIONS(ArtboardExport)
};

// Le nom du document sans extension : préfixe par défaut, comme Photoshop
QString documentStem(const Session* s)
{
    const QString base = s->path().isEmpty() ? s->title() : QFileInfo(s->path()).completeBaseName();
    return base.isEmpty() ? QStringLiteral("Imagine") : base;
}

// La qualité JPEG de Photoshop (0 à 12) pour l'encodeur de Qt (0 à 100)
int qtQuality(double quality) { return std::clamp(static_cast<int>(std::lround(quality * 100.0 / 12.0)), 1, 100); }

// Réglages des images déjà rendues, communs aux plans et aux compositions.
template<class Export>
bool writeFile(const img::Document& doc, QImage image, const QString& path, const Export& o, QString* error)
{
    imageio::WriteOptions settings;
    settings.quality = qtQuality(o.quality);
    settings.embed = o.icc;
    return fileexport::write(doc, std::move(image), path, o.format, settings, o.options, error);
}

// La largeur de la bordure du nom autour d'un plan de w × h
int nameBorder(int w, int h) { return static_cast<int>(std::lround((w + h) / 20.0)); }

// Inclure le nom du plan de travail (PhotoCraft) : une bordure de (l + h) / 20 px de chaque côté, de la couleur
// « Extension de la zone de travail », et le nom dans la bordure du haut, son encre alignée sur le bord gauche du
// plan et centrée dans la hauteur de la bordure ; ce qui dépasse la bordure est coupé
QImage withNameBorder(const QImage& board, const QString& name, const ArtboardNameOptions& o, double dpi)
{
    const int b = nameBorder(board.width(), board.height());
    QImage out(board.width() + 2 * b, board.height() + 2 * b, QImage::Format_ARGB32_Premultiplied);
    out.fill(o.extension);
    QPainter p(&out);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(b, b, board.width(), board.height(), Qt::transparent);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    p.drawImage(b, b, board);
    QFont font(o.family, -1, o.weight, o.italic);
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(o.size * dpi / 72.0))));
    QPainterPath text;
    text.addText(0, 0, font, name);
    const QRectF ink = text.boundingRect();
    if (!ink.isEmpty()) {
        p.setRenderHint(QPainter::Antialiasing);
        p.setClipRect(0, 0, out.width(), b);
        p.translate(std::round(b - ink.left()), std::round(b / 2.0 - (ink.top() + ink.bottom()) / 2.0));
        p.fillPath(text, o.text);
    }
    p.end();
    return out;
}

// Un nom de fichier sûr (le préfixe d'un document à plusieurs pages)
QString portable(QString name)
{
    for (QChar& c : name)
        if (QStringLiteral("/\\:*?\"<>|").contains(c) || c.unicode() < 32) c = QLatin1Char('_');
    return name.isEmpty() ? QStringLiteral("_") : name;
}

// Les tons directs du document sur un plan ; la bordure du nom, s'il en a une, n'a pas d'encre
std::vector<img::PdfPlate> boardPlates(const img::Document& doc, const img::Rect& r, bool named)
{
    std::vector<img::PdfPlate> plates = img::pdfPlates(doc, r);
    if (!named) return plates;
    const int b = nameBorder(r.w, r.h);
    const auto inner = static_cast<std::size_t>(r.w), wide = static_cast<std::size_t>(r.w + 2 * b), edge = static_cast<std::size_t>(b);
    for (img::PdfPlate& p : plates) {
        std::vector<uint8_t> px(wide * static_cast<std::size_t>(r.h + 2 * b));
        for (std::size_t y = 0; y < static_cast<std::size_t>(r.h); ++y) std::copy_n(p.px.data() + y * inner, inner, px.data() + (y + edge) * wide + edge);
        p.px = std::move(px);
    }
    return plates;
}

img::PdfPage pdfPage(const QImage& image, const ArtboardExportOptions& o, bool keepAlpha)
{
    const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
    img::PdfPage page;
    page.width = rgba.width();
    page.height = rgba.height();
    const auto count = static_cast<std::size_t>(page.width) * static_cast<std::size_t>(page.height);
    std::vector<uint8_t> alpha(count);
    bool translucent = false;
    QImage rgb(rgba.size(), QImage::Format_RGB888);
    for (int y = 0; y < rgba.height(); ++y) {
        const uchar* src = rgba.constScanLine(y);
        uchar* dst = rgb.scanLine(y);
        for (int x = 0; x < rgba.width(); ++x) {
            const uchar a = src[x * 4 + 3];
            alpha[static_cast<std::size_t>(y) * static_cast<std::size_t>(page.width) + static_cast<std::size_t>(x)] = a;
            translucent = translucent || a < 255;
            // Sur du blanc, même avec un masque doux
            for (int c = 0; c < 3; ++c)
                dst[x * 3 + c] = static_cast<uchar>((src[x * 4 + c] * a + 255 * (255 - a) + 127) / 255);
        }
    }
    page.dpi = o.pageDpi;
    if (keepAlpha && translucent) page.alpha = std::move(alpha);
    if (o.zip) {
        page.rgb.resize(count * 3);
        for (int y = 0; y < rgb.height(); ++y)
            std::memcpy(page.rgb.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(page.width) * 3, rgb.constScanLine(y),
                        static_cast<std::size_t>(page.width) * 3);
    } else if (o.quality >= 12) { // la qualité maximale garde la couleur de chaque pixel, ce que l'écriture de Qt ne fait que selon sa version
        img::FlatImage flat;
        flat.allocate(rgb.width(), rgb.height(), {});
        for (int y = 0; y < rgb.height(); ++y) {
            const uchar* src = rgb.constScanLine(y);
            for (int x = 0; x < rgb.width(); ++x) {
                uint8_t* dst = flat.at(static_cast<std::size_t>(y) * static_cast<std::size_t>(page.width) + static_cast<std::size_t>(x));
                std::copy_n(src + static_cast<std::ptrdiff_t>(x) * 3, 3, dst);
                dst[3] = 255;
            }
        }
        imageio::WriteOptions options;
        options.quality = 100;
        options.jpegFormat = imageio::JpegFormat::Optimized;
        std::vector<uint8_t> file;
        if (imageio::encodeJpeg(img::bandsOf(flat), img::memorySink(file), options)) page.jpeg.assign(file.begin(), file.end());
    } else {
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        QImageWriter writer(&buffer, "jpeg");
        writer.setQuality(qtQuality(o.quality));
        writer.write(rgb);
        page.jpeg = buffer.data().toStdString();
    }
    return page;
}

} // namespace

std::vector<int> exportedArtboards(const Session* s, bool selectedOnly)
{
    const img::Document& doc = s->doc();
    std::vector<int> boards;
    if (selectedOnly) {
        for (int i : doc.selectedLayers())
            if (const int b = img::artboardOf(doc, i); b >= 0 && std::find(boards.begin(), boards.end(), b) == boards.end()) boards.push_back(b);
        std::sort(boards.begin(), boards.end());
    } else {
        for (int k : doc.childrenOf(-1))
            if (doc.layer(k).artboard) boards.push_back(k);
    }
    return boards;
}

QImage artboardImage(const Session* s, int b, const ArtboardExportOptions& o)
{
    const img::Document& doc = s->doc();
    const std::vector<uint8_t> px = img::renderArtboard(doc, b, o.overlapping, o.background);
    if (px.empty()) return {};
    const img::Rect r = doc.layer(b).artboard->rect;
    QImage image(r.w, r.h, QImage::Format_RGBA8888_Premultiplied);
    for (int y = 0; y < r.h; ++y)
        std::memcpy(image.scanLine(y), px.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(r.w) * 4, static_cast<std::size_t>(r.w) * 4);
    if (o.name.enabled) image = withNameBorder(image, QString::fromStdString(doc.layer(b).name), o.name, doc.resolution);
    return image;
}

QStringList exportArtboardsToFiles(const Session* s, const ArtboardExportOptions& o, QString* error, QStringList* warnings)
{
    if (o.format == QLatin1String("pdf")) { // PDF : un seul document à plusieurs pages, « <préfixe>.pdf »
        ArtboardExportOptions pdf = o;
        pdf.perArtboard = false;
        pdf.background = true; // les pages PDF ont un fond
        pdf.pageDpi = 72;
        return exportArtboardsToPdf(s, pdf, error, warnings);
    }
    const std::vector<int> boards = exportedArtboards(s, o.selectedOnly);
    const bool psd = o.format == QLatin1String("psd"); // garde les calques, le fond et les espaces du nom ; pas de nom du plan (PhotoCraft)
    const std::vector<std::string> names = img::artboardFileNames(s->doc(), boards, o.prefix.toStdString(), !psd);
    // Inclure le profil ICC : un document RVB ou gris sans profil reçoit celui de l'espace de travail (PhotoCraft #19312)
    const img::DocumentColor& color = s->doc().color;
    const bool untagged = o.icc && !color.profile && !img::linearLight(color.format) &&
                          (color.format.mode == img::ColorMode::Rgb || color.format.mode == img::ColorMode::Grayscale);
    const auto tagged = [&](img::Document doc) {
        if (untagged) doc.color.setProfile(img::workingProfile(color.format.mode));
        return doc;
    };
    const std::optional<img::Document> source = untagged && !psd ? std::optional(tagged(s->doc())) : std::nullopt;
    QStringList files;
    for (std::size_t k = 0; k < boards.size(); ++k) {
        const QString to = o.dir + QLatin1Char('/') + QString::fromStdString(names[k]) + QLatin1Char('.') + (psd ? QStringLiteral("psd") : fileexport::suffix(o.format));
        if (const QString kept = documentio::keptOriginal(s, to); !kept.isEmpty()) {
            if (error) *error = kept;
            return {};
        }
        if (psd) {
            QString why;
            if (!psdfiles::write(to, tagged(img::artboardDocument(s->doc(), boards[k], o.overlapping, ArtboardExport::tr("Arrière-plan de %1").toStdString())), why, nullptr, std::nullopt, o.icc)) {
                if (error) *error = ArtboardExport::tr("« %1 » n'a pas pu être exporté :\n%2").arg(QFileInfo(to).fileName(), why);
                return {};
            }
            files << to;
            continue;
        }
        QImage image = artboardImage(s, boards[k], o);
        if (!writeFile(source ? *source : s->doc(), std::move(image), to, o, error)) return {};
        files << to;
    }
    return files;
}

QStringList exportArtboardsToPdf(const Session* s, const ArtboardExportOptions& o, QString* error, QStringList* warnings)
{
    std::vector<int> boards = exportedArtboards(s, o.selectedOnly);
    if (o.reverse) std::reverse(boards.begin(), boards.end());
    // Inclure l'arrière-plan décoché : la page reçoit un masque doux, transparente là où le plan est vide
    std::vector<img::PdfPage> pages;
    const img::IccProfilePtr profile = o.icc ? imageio::shownProfile(s->doc()) : nullptr;
    const bool tag = !img::pdfRgbProfile(profile).empty();
    for (int b : boards) {
        const img::Layer& l = s->doc().layer(b);
        // Seul le fond blanc d'un plan visible et non vide se laisse de côté (PhotoCraft)
        ArtboardExportOptions one = o;
        one.background = o.background || !l.visible || l.artboard->background != img::Artboard::Background::White || s->doc().childrenOf(b).empty();
        if (one.pageDpi <= 0) one.pageDpi = s->doc().resolution;
        pages.push_back(pdfPage(artboardImage(s, b, one), one, !one.background));
        // Les pages sont en RVB : seul un profil RVB du document les décrit
        if (tag) pages.back().profile = profile;
        pages.back().plates = boardPlates(s->doc(), l.artboard->rect, o.name.enabled);
    }
    QStringList files;
    if (pages.empty()) return files;
    const std::string xmp = img::xmpWithPlates({}, pages.front().plates); // les mêmes encres sur chaque page
    if (warnings) {
        *warnings << pdfInkWarnings(pages.front().plates);
        if (o.icc && s->doc().color.profile && !tag) *warnings << ArtboardExport::tr("Le profil ICC du document n'a pas pu être incorporé au PDF.");
    }
    const auto write = [&](const QString& path, const std::vector<img::PdfPage>& some, const QString& title) {
        if (const QString kept = documentio::keptOriginal(s, path); !kept.isEmpty()) {
            if (error) *error = kept;
            return false;
        }
        if (!img::writeImagePdf(QDir::toNativeSeparators(path).toStdString(), some, title.toStdString(), xmp)) {
            if (error) *error = ArtboardExport::tr("« %1 » n'a pas pu être exporté.").arg(QFileInfo(path).fileName());
            return false;
        }
        files << path;
        filebands::exported(path);
        return true;
    };
    if (o.perArtboard) {
        const std::vector<std::string> names = img::artboardFileNames(s->doc(), boards, o.prefix.toStdString(), false);
        for (std::size_t k = 0; k < boards.size(); ++k)
            if (!write(o.dir + QLatin1Char('/') + QString::fromStdString(names[k]) + QStringLiteral(".pdf"), {pages[k]},
                       QString::fromStdString(s->doc().layer(boards[k]).name)))
                return {};
    } else {
        const QString stem = o.prefix.isEmpty() ? documentStem(s) : o.prefix;
        if (!write(o.dir + QLatin1Char('/') + portable(stem) + QStringLiteral(".pdf"), pages, documentStem(s))) return {};
    }
    return files;
}

namespace {

// La partie commune des deux boîtes : Destination, Préfixe, Exporter les plans de travail sélectionnés,
// Inclure les zones de chevauchement / Contenu de plan de travail uniquement, Inclure l'arrière-plan
struct CommonFields {
    QLineEdit* dest = nullptr;
    QLineEdit* prefix = nullptr;
    QCheckBox* selected = nullptr;
    QRadioButton* overlapping = nullptr;
    QRadioButton* contentOnly = nullptr;
    QCheckBox* background = nullptr;
    QCheckBox* name = nullptr;
    ArtboardNameOptions nameOptions;

    void build(QDialog& dlg, QFormLayout* form, Session* s, const QString& key)
    {
        QSettings settings;
        auto* destRow = new QHBoxLayout;
        dest = new QLineEdit(settings.value(key + QStringLiteral("Dir"), s->path().isEmpty() ? QDir::homePath() : QFileInfo(s->path()).path()).toString());
        dest->setObjectName(QStringLiteral("artboardsDir"));
        auto* browse = new QPushButton(ArtboardExport::tr("Parcourir…"));
        destRow->addWidget(dest, 1);
        destRow->addWidget(browse);
        QObject::connect(browse, &QPushButton::clicked, &dlg, [this, &dlg] {
            const QString d = QFileDialog::getExistingDirectory(&dlg, ArtboardExport::tr("Destination"), dest->text());
            if (!d.isEmpty()) dest->setText(d);
        });
        prefix = new QLineEdit(documentStem(s));
        prefix->setObjectName(QStringLiteral("artboardsPrefix"));
        selected = new QCheckBox(ArtboardExport::tr("Exporter les plans de travail sélectionnés"));
        selected->setObjectName(QStringLiteral("artboardsSelected"));
        selected->setEnabled(!exportedArtboards(s, true).empty());
        overlapping = new QRadioButton(ArtboardExport::tr("Inclure les zones de chevauchement"));
        overlapping->setObjectName(QStringLiteral("artboardsOverlapping"));
        contentOnly = new QRadioButton(ArtboardExport::tr("Contenu de plan de travail uniquement"));
        contentOnly->setObjectName(QStringLiteral("artboardsContentOnly"));
        (settings.value(key + QStringLiteral("ContentOnly"), false).toBool() ? contentOnly : overlapping)->setChecked(true);
        auto* group = new QButtonGroup(&dlg);
        group->addButton(overlapping);
        group->addButton(contentOnly);
        background = new QCheckBox(ArtboardExport::tr("Inclure l'arrière-plan dans l'exportation"));
        background->setObjectName(QStringLiteral("artboardsBackground"));
        background->setChecked(settings.value(key + QStringLiteral("Background"), true).toBool());
        form->addRow(ArtboardExport::tr("Destination :"), destRow);
        form->addRow(ArtboardExport::tr("Préfixe du nom de fichier :"), prefix);
        form->addRow(QString(), selected);
        form->addRow(QString(), overlapping);
        form->addRow(QString(), contentOnly);
        form->addRow(ArtboardExport::tr("Exporter :"), background);
    }

    // Inclure le nom du plan de travail, avec ses Options de nom…
    void buildName(QDialog& dlg, QFormLayout* form)
    {
        auto* row = new QHBoxLayout;
        name = new QCheckBox(ArtboardExport::tr("Inclure le nom du plan de travail"));
        name->setObjectName(QStringLiteral("artboardsName"));
        auto* options = new QPushButton(ArtboardExport::tr("Options de nom…"));
        options->setObjectName(QStringLiteral("artboardsNameOptions"));
        options->setEnabled(false);
        QObject::connect(name, &QCheckBox::toggled, options, &QWidget::setEnabled);
        row->addWidget(name);
        row->addWidget(options);
        row->addStretch(1);
        form->addRow(QString(), row);
        QObject::connect(options, &QPushButton::clicked, &dlg, [this, &dlg] { editNameOptions(&dlg); });
    }

    void editNameOptions(QWidget* parent)
    {
        // La boîte « Options de nom » : Police, Style, Taille, Couleur du texte, Extension de la zone de travail
        QDialog box(parent);
        box.setObjectName(QStringLiteral("artboardNameOptionsDialog"));
        box.setWindowTitle(ArtboardExport::tr("Options de nom"));
        auto* form = new QFormLayout(&box);
        auto* family = new QFontComboBox;
        family->setObjectName(QStringLiteral("artboardNameFont"));
        family->setCurrentFont(QFont(nameOptions.family));
        // Les cinq styles de PhotoCraft ; celui que la famille n'a pas prend le plus proche
        auto* style = new QComboBox;
        style->setObjectName(QStringLiteral("artboardNameStyle"));
        style->setToolTip(ArtboardExport::tr("Choisir le style de la police"));
        const struct {
            QString text;
            int weight;
            bool italic;
        } styles[] = {{ArtboardExport::tr("Normal"), QFont::Normal, false},
                      {ArtboardExport::tr("Italique"), QFont::Normal, true},
                      {ArtboardExport::tr("Gras"), QFont::Bold, false},
                      {ArtboardExport::tr("Gras italique"), QFont::Bold, true},
                      {ArtboardExport::tr("Noir"), QFont::Black, false}};
        for (const auto& one : styles) {
            style->addItem(one.text);
            if (one.weight == nameOptions.weight && one.italic == nameOptions.italic) style->setCurrentIndex(style->count() - 1);
        }
        auto* size = new QDoubleSpinBox;
        size->setRange(0.1, 1296);
        size->setDecimals(1);
        size->setSuffix(ArtboardExport::tr(" pt"));
        size->setValue(nameOptions.size);
        const auto colorChoice = [&box](QColor& color, const QString& title) {
            auto* combo = new QComboBox;
            combo->addItems({ArtboardExport::tr("Blanc"), ArtboardExport::tr("Noir"), ArtboardExport::tr("Autre…")});
            combo->setCurrentIndex(color == Qt::white ? 0 : color == Qt::black ? 1 : 2);
            QObject::connect(combo, &QComboBox::activated, &box, [&color, &box, combo, title](int k) {
                if (k == 0) color = Qt::white;
                else if (k == 1) color = Qt::black;
                else if (const QColor c = ColorPickerDialog::getColor(color, &box, title); c.isValid()) color = c;
                combo->setCurrentIndex(color == Qt::white ? 0 : color == Qt::black ? 1 : 2);
            });
            return combo;
        };
        ArtboardNameOptions edited = nameOptions;
        form->addRow(ArtboardExport::tr("Police :"), family);
        form->addRow(ArtboardExport::tr("Style :"), style);
        form->addRow(ArtboardExport::tr("Taille :"), size);
        form->addRow(ArtboardExport::tr("Couleur du texte :"), colorChoice(edited.text, ArtboardExport::tr("Sélecteur de couleurs (couleur du texte)")));
        form->addRow(ArtboardExport::tr("Extension de la zone de travail :"),
                     colorChoice(edited.extension, ArtboardExport::tr("Sélecteur de couleurs (couleur de l'extension de la zone de travail)")));
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        form->addRow(buttons);
        QObject::connect(buttons, &QDialogButtonBox::accepted, &box, &QDialog::accept);
        QObject::connect(buttons, &QDialogButtonBox::rejected, &box, &QDialog::reject);
        if (box.exec() != QDialog::Accepted) return;
        edited.family = family->currentFont().family();
        edited.weight = styles[style->currentIndex()].weight;
        edited.italic = styles[style->currentIndex()].italic;
        edited.size = size->value();
        nameOptions = edited;
    }

    ArtboardExportOptions options() const
    {
        ArtboardExportOptions o;
        o.dir = dest->text();
        o.prefix = prefix->text();
        o.selectedOnly = selected->isChecked();
        o.overlapping = overlapping->isChecked();
        o.background = background->isChecked();
        o.name = nameOptions;
        o.name.enabled = name && name->isChecked();
        return o;
    }

    bool checkDir(QWidget* parent) const
    {
        const QString dir = dest->text();
        if (!dir.isEmpty() && QDir(dir).exists()) return true; // jamais créé (PhotoCraft)
        QMessageBox::warning(parent, ArtboardExport::tr("Exportation impossible"), ArtboardExport::tr("Le dossier « %1 » n'existe pas.").arg(dir));
        return false;
    }

    void save(const QString& key) const
    {
        QSettings settings;
        settings.setValue(key + QStringLiteral("Dir"), dest->text());
        settings.setValue(key + QStringLiteral("ContentOnly"), contentOnly->isChecked());
        settings.setValue(key + QStringLiteral("Background"), background->isChecked());
    }
};

QSpinBox* qualityBox(int value)
{
    auto* quality = new QSpinBox;
    quality->setObjectName(QStringLiteral("artboardsQuality"));
    quality->setRange(0, 12);
    quality->setValue(value);
    return quality;
}

QDialogButtonBox* runButtons(QDialog& dlg)
{
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    buttons->addButton(ArtboardExport::tr("Exécuter"), QDialogButtonBox::AcceptRole);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    return buttons;
}

// Les avertissements sous le message de fin
QString inkNote(const QStringList& warnings) { return warnings.isEmpty() ? QString() : QStringLiteral("\n\n") + warnings.join(QLatin1Char('\n')); }

} // namespace

bool runArtboardsToFiles(QWidget* parent, Session* s)
{
    if (exportedArtboards(s, false).empty()) return false;
    // La boîte de Photoshop : Destination, Préfixe du nom de fichier, Exporter les plans de travail sélectionnés,
    // Inclure les zones de chevauchement ou Contenu de plan de travail uniquement, Inclure l'arrière-plan,
    // Type de fichier et ses options, Inclure le profil ICC, Inclure le nom du plan de travail
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("artboardsToFilesDialog"));
    dlg.setWindowTitle(ArtboardExport::tr("Plans de travail vers fichiers"));
    auto* form = new QFormLayout(&dlg);
    CommonFields common;
    const QString key = QStringLiteral("export/artboards");
    common.build(dlg, form, s, key);
    QSettings settings;
    const fileexport::FormatFields fields(form, key, QStringLiteral("artboards"));
    auto* type = fields.type;
    auto* quality = qualityBox(settings.value(key + QStringLiteral("Quality"), 8).toInt());
    auto* qualityLabel = new QLabel(ArtboardExport::tr("Qualité :"));
    const auto syncQuality = [=] {
        const QString f = type->currentData().toString();
        quality->setEnabled(f == QLatin1String("jpg") || f == QLatin1String("pdf"));
        qualityLabel->setEnabled(quality->isEnabled());
    };
    QObject::connect(type, &QComboBox::currentIndexChanged, &dlg, syncQuality);
    syncQuality();
    form->addRow(qualityLabel, quality);
    common.buildName(dlg, form);
    form->addRow(runButtons(dlg));
    do { // un dossier introuvable garde la boîte ouverte, avec ses réglages (PhotoCraft)
        if (dlg.exec() != QDialog::Accepted) return false;
    } while (!common.checkDir(parent));
    common.save(key);
    settings.setValue(key + QStringLiteral("Quality"), quality->value());
    ArtboardExportOptions o = common.options();
    o.options = fields.save();
    o.icc = fields.icc->isChecked();
    o.format = type->currentData().toString();
    o.quality = quality->value();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString error;
    QStringList warnings;
    const QStringList files = exportArtboardsToFiles(s, o, &error, &warnings);
    QApplication::restoreOverrideCursor();
    if (!error.isEmpty()) {
        QMessageBox::warning(parent, ArtboardExport::tr("Exportation impossible"), error);
        return false;
    }
    QMessageBox::information(parent, ArtboardExport::tr("Plans de travail vers fichiers"),
                             ArtboardExport::tr("Le script Plans de travail vers fichiers a abouti (%n fichier(s)).", nullptr,
                                                         static_cast<int>(files.size())) + inkNote(warnings));
    return true;
}

bool runArtboardsToPdf(QWidget* parent, Session* s)
{
    if (exportedArtboards(s, false).empty()) return false;
    // La boîte de PhotoCraft : les réglages communs, Codage (ZIP ou JPEG et sa qualité), Document à plusieurs pages ou
    // Un document par plan de travail, Inverser l'ordre des pages ; puis, de Photoshop, le profil ICC et le nom du plan
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("artboardsToPdfDialog"));
    dlg.setWindowTitle(ArtboardExport::tr("Plans de travail en PDF"));
    auto* form = new QFormLayout(&dlg);
    CommonFields common;
    const QString key = QStringLiteral("export/artboardsPdf");
    common.build(dlg, form, s, key);
    QSettings settings;
    auto* multi = new QRadioButton(ArtboardExport::tr("Document à plusieurs pages"));
    multi->setObjectName(QStringLiteral("artboardsMultiPage"));
    auto* perBoard = new QRadioButton(ArtboardExport::tr("Un document par plan de travail"));
    perBoard->setObjectName(QStringLiteral("artboardsPerArtboard"));
    (settings.value(key + QStringLiteral("PerArtboard"), false).toBool() ? perBoard : multi)->setChecked(true);
    auto* docGroup = new QButtonGroup(&dlg);
    docGroup->addButton(multi);
    docGroup->addButton(perBoard);
    auto* encoding = new QComboBox;
    encoding->setObjectName(QStringLiteral("artboardsEncoding"));
    encoding->addItem(ArtboardExport::tr("ZIP"), true);
    encoding->addItem(ArtboardExport::tr("JPEG"), false);
    encoding->setCurrentIndex(settings.value(key + QStringLiteral("Zip"), false).toBool() ? 0 : 1);
    auto* quality = new QDoubleSpinBox; // garde une décimale, comme 7,6
    quality->setObjectName(QStringLiteral("artboardsQuality"));
    quality->setRange(0, 12);
    quality->setDecimals(1);
    quality->setValue(settings.value(key + QStringLiteral("Quality"), 8).toDouble());
    auto* qualitySlider = new ScaledSlider(TrackScale::Linear);
    qualitySlider->setRange(0, 120);
    qualitySlider->setValue(static_cast<int>(std::lround(quality->value() * 10)));
    QObject::connect(qualitySlider, &QSlider::valueChanged, quality, [quality](int v) { quality->setValue(v / 10.0); });
    QObject::connect(quality, &QDoubleSpinBox::valueChanged, qualitySlider, [qualitySlider](double v) { qualitySlider->setValue(static_cast<int>(std::lround(v * 10))); });
    auto* qualityRow = new QHBoxLayout;
    qualityRow->addWidget(qualitySlider, 1);
    qualityRow->addWidget(quality);
    auto* reverse = new QCheckBox(ArtboardExport::tr("Inverser l'ordre des pages"));
    reverse->setObjectName(QStringLiteral("artboardsReverse"));
    reverse->setChecked(settings.value(key + QStringLiteral("Reverse"), false).toBool());
    auto* qualityLabel = new QLabel(ArtboardExport::tr("Qualité :"));
    const auto syncQuality = [=] {
        qualitySlider->setEnabled(!encoding->currentData().toBool());
        quality->setEnabled(!encoding->currentData().toBool());
        qualityLabel->setEnabled(quality->isEnabled());
    };
    QObject::connect(encoding, &QComboBox::currentIndexChanged, &dlg, syncQuality);
    syncQuality();
    auto* icc = new QCheckBox(ArtboardExport::tr("Inclure le profil ICC"));
    icc->setObjectName(QStringLiteral("artboardsIcc"));
    icc->setChecked(settings.value(key + QStringLiteral("Icc"), true).toBool());
    form->addRow(ArtboardExport::tr("Codage :"), encoding);
    form->addRow(qualityLabel, qualityRow);
    form->addRow(ArtboardExport::tr("Document :"), multi);
    form->addRow(QString(), perBoard);
    form->addRow(QString(), reverse);
    form->addRow(QString(), icc);
    common.buildName(dlg, form);
    form->addRow(runButtons(dlg));
    // Une destination absente : rien n'est écrit, aucun dossier n'est créé, et la boîte reste ouverte (PhotoCraft)
    while (true) {
        if (dlg.exec() != QDialog::Accepted) return false;
        if (!common.dest->text().trimmed().isEmpty() && QDir(common.dest->text()).exists()) break;
        QMessageBox::warning(parent, ArtboardExport::tr("Plans de travail en PDF"), ArtboardExport::tr("La destination n'existe pas."));
    }
    common.save(key);
    settings.setValue(key + QStringLiteral("PerArtboard"), perBoard->isChecked());
    settings.setValue(key + QStringLiteral("Reverse"), reverse->isChecked());
    settings.setValue(key + QStringLiteral("Zip"), encoding->currentData().toBool());
    settings.setValue(key + QStringLiteral("Quality"), quality->value());
    settings.setValue(key + QStringLiteral("Icc"), icc->isChecked());
    ArtboardExportOptions o = common.options();
    o.icc = icc->isChecked();
    o.format = QStringLiteral("pdf");
    o.perArtboard = perBoard->isChecked();
    o.zip = encoding->currentData().toBool();
    o.reverse = reverse->isChecked();
    o.quality = quality->value();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString error;
    QStringList warnings;
    const QStringList files = exportArtboardsToPdf(s, o, &error, &warnings);
    QApplication::restoreOverrideCursor();
    if (!error.isEmpty()) {
        QMessageBox::warning(parent, ArtboardExport::tr("Exportation impossible"), error);
        return false;
    }
    QMessageBox::information(parent, ArtboardExport::tr("Plans de travail en PDF"),
                             ArtboardExport::tr("L'exportation des plans de travail en PDF a réussi.") + QLatin1Char('\n') + o.dir + inkNote(warnings));
    return true;
}

namespace {

// Ce qu'une page JPEG (RVB 8 bits) changerait et que le codage ZIP garde ; vide : rien (PhotoCraft kept_by_the_pdf_writer)
QString keptByZipPdf(const img::Document& doc)
{
    switch (doc.color.format.mode) {
    case img::ColorMode::Cmyk: return ArtboardExport::tr("les couleurs CMJN");
    case img::ColorMode::Grayscale: return ArtboardExport::tr("la page en niveaux de gris");
    case img::ColorMode::Multichannel: return ArtboardExport::tr("les couches");
    default: break;
    }
    if (std::ranges::any_of(doc.childrenOf(-1), [&](int k) { return doc.layer(k).artboard.has_value(); }))
        return ArtboardExport::tr("une page par plan de travail");
    return {};
}

} // namespace

QImage layerCompImage(const Session* s, uint32_t comp)
{
    // Le document tel que la composition le montre (une copie : le document ouvert ne change pas)
    const img::LayerComp* c = s->doc().comps.find(comp);
    if (!c) return {};
    img::Document copy = s->doc();
    img::applyCompStates(copy, *c, false);
    QImage image(copy.width(), copy.height(), QImage::Format_RGBA8888_Premultiplied);
    copy.composite(copy.bounds(), image.bits(), image.bytesPerLine());
    return image;
}

QStringList exportLayerCompsToFiles(const Session* s, const LayerCompExportOptions& o, QString* error, QStringList* warnings)
{
    const img::LayerComps& comps = s->doc().comps;
    const QString ext = fileexport::suffix(o.format);
    const auto warn = [&](const QStringList& more) {
        if (!warnings) return;
        for (const QString& m : more)
            if (!warnings->contains(m)) *warnings << m;
    };
    QStringList files;
    std::vector<std::string> names;
    QStringList taken; // sans la casse : un disque qui ne la distingue pas n'en garderait qu'un (PhotoCraft)
    for (size_t k = 0; k < comps.list.size(); ++k) {
        const img::LayerComp& c = comps.list[k];
        if (!o.comps.empty() && std::find(o.comps.begin(), o.comps.end(), c.id) == o.comps.end()) continue;
        const std::string name = img::compFileName(o.prefix.toStdString(), o.index ? static_cast<int>(k) : -1, c.name, c.comment,
                                                   ext.toStdString(), ext == QLatin1String("png"));
        // Sans rang, deux compositions du même nom donneraient le même fichier : rien n'est écrit (PhotoCraft)
        const QString key = QString::fromStdString(name).toLower();
        if (taken.contains(key)) {
            if (error) *error = ArtboardExport::tr("Deux compositions de calques donnent le même nom de fichier « %1 ».").arg(QString::fromStdString(name));
            return {};
        }
        names.push_back(name);
        taken << key;
    }
    size_t n = 0;
    for (size_t k = 0; k < comps.list.size(); ++k) {
        const img::LayerComp& c = comps.list[k];
        if (!o.comps.empty() && std::find(o.comps.begin(), o.comps.end(), c.id) == o.comps.end()) continue;
        const QString path = o.dir + QLatin1Char('/') + QString::fromStdString(names[n++]);
        if (const QString kept = documentio::keptOriginal(s, path); !kept.isEmpty()) {
            if (error) *error = kept;
            return {};
        }
        if (o.format == QLatin1String("psd")) { // le document avec ses calques, dans l'état de la composition
            img::Document comp = s->doc();
            img::applyCompStates(comp, c, false);
            comp.comps.lastApplied = c.id;
            comp.comps.layout.reset();
            QString why;
            if (!psdfiles::write(path, comp, why, nullptr, o.maximize, o.icc)) {
                if (error) *error = ArtboardExport::tr("« %1 » n'a pas pu être exporté :\n%2").arg(QFileInfo(path).fileName(), why);
                return {};
            }
            filebands::exportNoticed(why);
            files << path;
            continue;
        }
        if (o.format == QLatin1String("tif")) { // garde les calques et les compositions, comme le PSD (PhotoCraft #13948)
            img::Document comp = s->doc();
            img::applyCompStates(comp, c, false);
            comp.comps.lastApplied = c.id;
            comp.comps.layout.reset();
            imageio::WriteOptions settings;
            settings.embed = o.icc;
            settings.tiff = o.tiff;
            if (o.tiff == img::TiffCompression::Jpeg) {
                settings.tiffTransparency = false;
                settings.tiffLayout.jpegQuality = std::clamp(static_cast<int>(std::lround(o.quality)), 0, 12);
            }
            QString why;
            QStringList notes;
            const QByteArray bytes = imageio::write(comp, o.format, settings, why, &notes);
            warn(notes);
            QSaveFile out(path);
            if (bytes.isEmpty() || !out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit()) {
                if (error) *error = ArtboardExport::tr("« %1 » n'a pas pu être exporté :\n%2").arg(QFileInfo(path).fileName(), bytes.isEmpty() ? why : out.errorString());
                return {};
            }
            files << path;
            filebands::exported(path);
            continue;
        }
        QImage image = layerCompImage(s, c.id);
        if (const QString kept = o.pdfJpeg ? keptByZipPdf(s->doc()) : QString(); o.format == QLatin1String("pdf") && o.pdfJpeg && kept.isEmpty()) {
            ArtboardExportOptions one;
            one.pageDpi = s->doc().resolution;
            one.quality = o.quality;
            auto profile = imageio::shownProfile(s->doc());
            if (!o.icc || (profile && img::pdfRgbProfile(profile).empty())) { // un profil que le PDF ne peut pas tenir : pixels convertis
                imageio::convertToSrgb(image, profile);
                profile = nullptr;
            }
            img::PdfPage page = pdfPage(image, one, false);
            if (o.icc) page.profile = profile ? profile : img::IccProfile::builtin("srgb");
            if (std::ranges::any_of(s->doc().channels, [](const img::AlphaChannel& ch) { return ch.spot && !ch.quickMask; }))
                warn({ArtboardExport::tr("Les tons directs ne sont pas écrits : un PDF en codage JPEG n'en contient pas.")});
            if (!img::writeImagePdf(QDir::toNativeSeparators(path).toStdString(), {std::move(page)}, documentStem(s).toStdString())) {
                if (error) *error = ArtboardExport::tr("« %1 » n'a pas pu être exporté.").arg(QFileInfo(path).fileName());
                return {};
            }
            filebands::exported(path);
        } else if (o.format == QLatin1String("pdf")) {
            // Comme Enregistrer sous : les textes et les formes simples du haut restent en vecteurs
            img::Document comp = s->doc();
            img::applyCompStates(comp, c, false);
            const PdfSaveResult pdf = documentToPdf(comp, o.icc);
            if (!kept.isEmpty()) warn({ArtboardExport::tr("Codage ZIP, et non JPEG, pour garder %1.").arg(kept)});
            warn(pdf.warnings);
            QFile out(path);
            if (pdf.bytes.isEmpty() || !out.open(QIODevice::WriteOnly) || out.write(pdf.bytes) != pdf.bytes.size()) {
                if (error) *error = ArtboardExport::tr("« %1 » n'a pas pu être exporté.").arg(QFileInfo(path).fileName());
                return {};
            }
            filebands::exported(path);
        } else {
            if (!writeFile(s->doc(), std::move(image), path, o, error)) return {};
        }
        files << path;
    }
    return files;
}

bool runLayerCompsToFiles(QWidget* parent, Session* s, uint32_t selected)
{
    if (s->doc().comps.list.empty()) return false;
    // La boîte de Photoshop : Destination, Préfixe du nom de fichier, Sélection uniquement, Index, Type de fichier,
    // Inclure le profil ICC, puis les options du type choisi, gardées pour chaque type (PhotoCraft #13949)
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("layerCompsToFilesDialog"));
    dlg.setWindowTitle(ArtboardExport::tr("Compositions de calques vers fichiers"));
    auto* form = new QFormLayout(&dlg);
    QSettings settings;
    const QString key = QStringLiteral("export/layerComps");
    auto* destRow = new QHBoxLayout;
    // Le dossier de la dernière exécution s'il existe encore ; sinon celui du document, vide s'il n'est pas enregistré
    const QString kept = settings.value(key + QStringLiteral("Dir")).toString();
    auto* dest = new QLineEdit(!kept.isEmpty() && QFileInfo(kept).isDir() ? kept : s->path().isEmpty() ? QString() : QFileInfo(s->path()).path());
    dest->setObjectName(QStringLiteral("compsDir"));
    auto* browse = new QPushButton(ArtboardExport::tr("Parcourir…"));
    destRow->addWidget(dest, 1);
    destRow->addWidget(browse);
    QObject::connect(browse, &QPushButton::clicked, &dlg, [dest, &dlg] {
        const QString d = QFileDialog::getExistingDirectory(&dlg, ArtboardExport::tr("Destination"), dest->text());
        if (!d.isEmpty()) dest->setText(d);
    });
    auto* prefix = new QLineEdit(documentStem(s));
    prefix->setObjectName(QStringLiteral("compsPrefix"));
    auto* selectedOnly = new QCheckBox(ArtboardExport::tr("Compositions de calques sélectionnées uniquement"));
    selectedOnly->setObjectName(QStringLiteral("compsSelectedOnly"));
    selectedOnly->setEnabled(selected != 0);
    auto* index = new QCheckBox(ArtboardExport::tr("Index"));
    index->setObjectName(QStringLiteral("compsIndex"));
    index->setChecked(true);
    form->addRow(ArtboardExport::tr("Destination :"), destRow);
    form->addRow(ArtboardExport::tr("Préfixe du nom de fichier :"), prefix);
    form->addRow(QString(), selectedOnly);
    form->addRow(QString(), index);
    const fileexport::FormatFields fields(form, key, QStringLiteral("comps"));
    auto* type = fields.type;
    // Codage d'un PDF, compression d'un TIFF, qualité du JPEG (une décimale), et compatibilité d'un PSD
    auto* encoding = new QComboBox;
    encoding->setObjectName(QStringLiteral("compsEncoding"));
    encoding->addItem(ArtboardExport::tr("ZIP"), false);
    encoding->addItem(ArtboardExport::tr("JPEG"), true);
    encoding->setCurrentIndex(settings.value(key + QStringLiteral("PdfJpeg"), false).toBool() ? 1 : 0);
    auto* compression = new QComboBox;
    compression->setObjectName(QStringLiteral("compsTiffCompression"));
    compression->addItem(ArtboardExport::tr("Sans"), int(img::TiffCompression::None));
    compression->addItem(QStringLiteral("LZW"), int(img::TiffCompression::Lzw));
    compression->addItem(QStringLiteral("ZIP"), int(img::TiffCompression::Deflate));
    const img::Document& doc = s->doc();
    if (img::supportsTiffJpeg(doc.color.format, doc.width()) && std::ranges::none_of(doc.channels, [](const img::AlphaChannel& c) { return !c.quickMask; }))
        compression->addItem(ArtboardExport::tr("JPEG (fond blanc)"), int(img::TiffCompression::Jpeg));
    compression->setCurrentIndex(std::max(0, compression->findData(settings.value(key + QStringLiteral("TiffCompression"), int(img::TiffCompression::None)))));
    // Une qualité pour chaque type qui en a une
    QHash<QString, QDoubleSpinBox*> qualities;
    const auto addQuality = [&](const QString& format, const QString& name) {
        auto* box = new QDoubleSpinBox;
        box->setObjectName(name);
        box->setRange(0, 12);
        box->setDecimals(1);
        box->setValue(settings.value(key + (format == QLatin1String("jpg") ? QStringLiteral("Quality") : QStringLiteral("Quality-") + format), 8).toDouble());
        qualities.insert(format, box);
    };
    addQuality(QStringLiteral("jpg"), QStringLiteral("compsQuality"));
    addQuality(QStringLiteral("pdf"), QStringLiteral("compsPdfQuality"));
    addQuality(QStringLiteral("tif"), QStringLiteral("compsTiffQuality"));
    auto* maximize = new QCheckBox(ArtboardExport::tr("Maximiser la compatibilité"));
    maximize->setObjectName(QStringLiteral("compsMaximize"));
    maximize->setChecked(settings.value(key + QStringLiteral("Maximize"), true).toBool());
    form->addRow(ArtboardExport::tr("Codage :"), encoding);
    form->addRow(ArtboardExport::tr("Compression TIFF :"), compression);
    for (auto* box : std::as_const(qualities)) form->addRow(ArtboardExport::tr("Qualité :"), box);
    form->addRow(QString(), maximize);
    const auto syncType = [=] {
        const QString f = type->currentData().toString();
        form->setRowVisible(encoding, f == QLatin1String("pdf"));
        form->setRowVisible(compression, f == QLatin1String("tif"));
        form->setRowVisible(maximize, f == QLatin1String("psd"));
        for (auto it = qualities.begin(); it != qualities.end(); ++it) form->setRowVisible(it.value(), f == it.key());
        qualities[QStringLiteral("pdf")]->setEnabled(encoding->currentData().toBool());
        qualities[QStringLiteral("tif")]->setEnabled(compression->currentData().toInt() == int(img::TiffCompression::Jpeg));
    };
    for (QComboBox* box : {type, encoding, compression}) QObject::connect(box, &QComboBox::currentIndexChanged, &dlg, syncType);
    syncType();
    form->addRow(new QLabel(ArtboardExport::tr("Précisez le format et l'emplacement d'enregistrement de chaque composition de calques.")));
    form->addRow(runButtons(dlg));
    // Une destination absente n'est jamais créée ; la boîte reste ouverte avec ses réglages (PhotoCraft #13953)
    while (true) {
        if (dlg.exec() != QDialog::Accepted) return false;
        if (!dest->text().trimmed().isEmpty() && QDir(dest->text()).exists()) break;
        QMessageBox::warning(parent, ArtboardExport::tr("Exportation impossible"),
                             dest->text().trimmed().isEmpty() ? ArtboardExport::tr("Indiquez une destination.") : ArtboardExport::tr("Le dossier « %1 » n'existe pas.").arg(dest->text()));
    }
    const QString dir = dest->text();
    settings.setValue(key + QStringLiteral("Dir"), dir);
    settings.setValue(key + QStringLiteral("Quality"), qualities[QStringLiteral("jpg")]->value());
    settings.setValue(key + QStringLiteral("Quality-pdf"), qualities[QStringLiteral("pdf")]->value());
    settings.setValue(key + QStringLiteral("Quality-tif"), qualities[QStringLiteral("tif")]->value());
    settings.setValue(key + QStringLiteral("PdfJpeg"), encoding->currentData());
    settings.setValue(key + QStringLiteral("TiffCompression"), compression->currentData());
    settings.setValue(key + QStringLiteral("Maximize"), maximize->isChecked());
    LayerCompExportOptions o;
    o.options = fields.save();
    o.icc = fields.icc->isChecked();
    o.dir = dir;
    o.prefix = prefix->text();
    o.format = type->currentData().toString();
    o.index = index->isChecked();
    if (const auto* box = qualities.value(o.format)) o.quality = box->value();
    o.pdfJpeg = encoding->currentData().toBool();
    o.tiff = static_cast<img::TiffCompression>(compression->currentData().toInt());
    o.maximize = maximize->isChecked();
    if (selectedOnly->isChecked() && selected) o.comps = {selected};
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString error;
    QStringList warnings;
    const QStringList files = exportLayerCompsToFiles(s, o, &error, &warnings);
    QApplication::restoreOverrideCursor();
    if (!error.isEmpty()) {
        QMessageBox::warning(parent, ArtboardExport::tr("Exportation impossible"), error);
        return false;
    }
    // Comme Photoshop, le document reste sur la dernière composition exportée, un état d'historique pour chacune (PhotoCraft)
    std::vector<uint32_t> applied = o.comps;
    if (applied.empty())
        for (const img::LayerComp& c : s->doc().comps.list) applied.push_back(c.id);
    for (const uint32_t id : applied)
        s->editLayers([id](img::Document& d) { return img::applyLayerComp(d, id); }, QCoreApplication::translate("LayerCompsPanel", "Appliquer la composition de calques"), true);
    QMessageBox::information(parent, ArtboardExport::tr("Compositions de calques vers fichiers"),
                             ArtboardExport::tr("Le script Compositions de calques vers fichiers a abouti (%n fichier(s)).", nullptr,
                                                static_cast<int>(files.size())) + inkNote(warnings));
    return true;
}
