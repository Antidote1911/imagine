#include "fileinfodialog.h"

#include "core/exif.h"
#include "core/heiffile.h"
#include "core/pngtext.h"
#include "core/xmp.h"
#include "session.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QXmlStreamReader>
#include <QtEndian>

namespace {

QString escaped(const std::string& s) { return QString::fromStdString(s).toHtmlEscaped(); }

// Identifiant APP1 du XMP standard, zéro terminal compris.
const QByteArray xmpTag = QByteArrayLiteral("http://ns.adobe.com/xap/1.0/\0");
constexpr int kMaxSegment = 65535 - 2;

struct FileMetadata {
    std::string xmp;
    img::GpsRows gps;
    img::CameraRows camera;
    std::vector<uint8_t> exif; // le bloc entier, sauf celui d'un TIFF ou d'un RAW, qui est tout le fichier
};

FileMetadata metadataOf(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QByteArray copy;
    const uchar* bytes = f.map(0, f.size());
    if (!bytes) {
        if (f.size() > 2LL * 1024 * 1024 * 1024) return {};
        copy = f.readAll();
        bytes = reinterpret_cast<const uchar*>(copy.constData());
    }
    const std::span<const uint8_t> file(bytes, static_cast<size_t>(f.size()));
    if (img::isHeif(file.first(std::min<size_t>(file.size(), 65536)))) {
        std::vector<uint8_t> exif = img::heifExif(file);
        return {{}, img::readGps(exif, {}), img::readCamera(exif, {}), std::move(exif)};
    }
    const img::MetadataBlocks blocks = img::metadataBlocks(file);
    std::vector<uint8_t> exif;
    // Un TIFF ou un RAW : ses répertoires EXIF et GPS seuls (PhotoCraft #4876)
    if (blocks.exif.data() == file.data()) exif = img::exifBlock(img::exifFields(file));
    else exif.assign(blocks.exif.begin(), blocks.exif.end());
    return {blocks.xmp, img::readGps(blocks.exif, blocks.xmp), img::readCamera(blocks.exif, blocks.xmp), std::move(exif)};
}

img::Document::FileInfo infoOf(const std::string& xmp, const QString& path, const QImage& image)
{
    if (const auto info = img::readFileInfo(xmp); !info.empty()) return info;
    if (!image.isNull()) return fileInfoFromImage(image);
    // Les lecteurs par bandes ne construisent pas de QImage. Lire les commentaires de l’en-tête seulement.
    img::Document::FileInfo info;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return info;
    const bool png = f.peek(4) == "\x89PNG";
    if (!png && !f.peek(2).startsWith("\xff\xd8")) return info;
    QImageReader reader(&f, png ? "png" : "jpeg");
    if (const QString packet = png ? reader.text(QString::fromLatin1(kXmpKey)) : QString(); !packet.isEmpty()) return fileInfoFromXmp(packet);
    info.title = reader.text(QStringLiteral("Title")).toStdString();
    info.author = reader.text(QStringLiteral("Author")).toStdString();
    info.description = reader.text(QStringLiteral("Description")).toStdString();
    info.copyright = reader.text(QStringLiteral("Copyright")).toStdString();
    return info;
}

} // namespace

QByteArray jpegWithXmp(QByteArray jpeg, const QByteArray& xmp, QString* error)
{
    if (xmp.isEmpty()) return jpeg;
    if (xmp.size() > kMaxSegment - xmpTag.size()) {
        if (error) *error = QObject::tr("Les métadonnées XMP dépassent la limite d’un segment JPEG (%1 octets).").arg(kMaxSegment - xmpTag.size());
        return {};
    }
    // Garder JFIF en tête, sans toucher au profil ICC ni aux données compressées.
    qsizetype at = 2;
    if (jpeg.size() >= 6 && jpeg.startsWith("\xff\xd8\xff\xe0")) at = 4 + qFromBigEndian<quint16>(jpeg.constData() + 4);
    if (!jpeg.startsWith("\xff\xd8\xff") || (at != 2 && at < 6) || at >= jpeg.size() || uchar(jpeg[at]) != 0xff) {
        if (error) *error = QObject::tr("En-tête JPEG invalide.");
        return {};
    }
    QByteArray segment = QByteArrayLiteral("\xff\xe1\0\0");
    qToBigEndian<quint16>(quint16(2 + xmpTag.size() + xmp.size()), segment.data() + 2);
    segment += xmpTag;
    segment += xmp;
    jpeg.insert(at, segment);
    return jpeg;
}

QByteArray jpegWithExif(QByteArray jpeg, const QByteArray& exif)
{
    static const QByteArray tag("Exif\0\0", 6);
    if (exif.isEmpty() || exif.size() > kMaxSegment - tag.size() || !jpeg.startsWith("\xff\xd8\xff")) return jpeg;
    qsizetype at = 2;
    if (jpeg.size() >= 6 && uchar(jpeg[3]) == 0xe0) at = 4 + qFromBigEndian<quint16>(jpeg.constData() + 4);
    QByteArray segment = QByteArrayLiteral("\xff\xe1\0\0");
    qToBigEndian<quint16>(quint16(2 + tag.size() + exif.size()), segment.data() + 2);
    return at <= jpeg.size() ? jpeg.insert(at, segment + tag + exif) : jpeg;
}

QByteArray documentExif(const img::Document& doc, int width, int height, bool addDensity)
{
    if (!doc.exif) return {};
    const std::vector<uint8_t> out = img::exportExif(*doc.exif, doc.resolution, width, height, addDensity);
    return QByteArray(reinterpret_cast<const char*>(out.data()), qsizetype(out.size()));
}

QByteArray jpegWithDocumentXmp(QByteArray jpeg, const img::Document& doc, QString* error)
{
    const auto fits = [](const std::string& x) { return qsizetype(x.size()) <= kMaxSegment - xmpTag.size(); };
    std::string xmp = img::documentXmp(doc);
    if (!fits(xmp)) xmp = img::flatXmp(std::move(xmp));
    if (!fits(xmp)) xmp = doc.info.empty() ? std::string() : fileInfoXmp(doc.info).toStdString();
    return jpegWithXmp(std::move(jpeg), QByteArray::fromStdString(xmp), error);
}

QString fileInfoXmp(const img::Document::FileInfo& f)
{
    const auto alt = [](const std::string& v) {
        return QStringLiteral("<rdf:Alt><rdf:li xml:lang=\"x-default\">%1</rdf:li></rdf:Alt>").arg(escaped(v));
    };
    QStringList body;
    if (!f.title.empty()) body << QStringLiteral("   <dc:title>%1</dc:title>").arg(alt(f.title));
    if (!f.author.empty()) body << QStringLiteral("   <dc:creator><rdf:Seq><rdf:li>%1</rdf:li></rdf:Seq></dc:creator>").arg(escaped(f.author));
    if (!f.description.empty()) body << QStringLiteral("   <dc:description>%1</dc:description>").arg(alt(f.description));
    if (!f.keywords.empty()) {
        QStringList items;
        for (const QString& k : QString::fromStdString(f.keywords).split(QLatin1Char(';'), Qt::SkipEmptyParts))
            items << QStringLiteral("<rdf:li>%1</rdf:li>").arg(k.trimmed().toHtmlEscaped());
        body << QStringLiteral("   <dc:subject><rdf:Bag>%1</rdf:Bag></dc:subject>").arg(items.join(QString()));
    }
    if (!f.copyright.empty()) body << QStringLiteral("   <dc:rights>%1</dc:rights>").arg(alt(f.copyright));
    if (!f.authorTitle.empty()) body << QStringLiteral("   <photoshop:AuthorsPosition>%1</photoshop:AuthorsPosition>").arg(escaped(f.authorTitle));
    if (f.copyrightStatus != 0) body << QStringLiteral("   <xmpRights:Marked>%1</xmpRights:Marked>").arg(f.copyrightStatus == 1 ? QStringLiteral("True") : QStringLiteral("False"));
    if (!f.copyrightUrl.empty()) body << QStringLiteral("   <xmpRights:WebStatement>%1</xmpRights:WebStatement>").arg(escaped(f.copyrightUrl));
    return QStringLiteral("<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">\n"
                          " <rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">\n"
                          "  <rdf:Description rdf:about=\"\"\n"
                          "    xmlns:dc=\"http://purl.org/dc/elements/1.1/\"\n"
                          "    xmlns:photoshop=\"http://ns.adobe.com/photoshop/1.0/\"\n"
                          "    xmlns:xmpRights=\"http://ns.adobe.com/xap/1.0/rights/\">\n%1\n"
                          "  </rdf:Description>\n"
                          " </rdf:RDF>\n"
                          "</x:xmpmeta>")
        .arg(body.join(QLatin1Char('\n')));
}

img::Document::FileInfo fileInfoFromXmp(const QString& xmp) { return img::readFileInfo(xmp.toStdString()); }

QString xmpHistory(const QString& xmp)
{
    static const auto rdf = QLatin1String("http://www.w3.org/1999/02/22-rdf-syntax-ns#"), photoshop = QLatin1String("http://ns.adobe.com/photoshop/1.0/"),
                      meta = QLatin1String("adobe:ns:meta/");
    if (!xmp.contains(QLatin1String("History"))) return {};
    QXmlStreamReader x(xmp.startsWith(QChar(0xFEFF)) ? xmp.mid(1) : xmp);
    std::optional<QString> found;
    // Seulement les descriptions placées dans l'élément RDF même : une description imbriquée parle d'autre chose
    const auto description = [&] {
        const bool here = !found && x.namespaceUri() == rdf && x.name() == QLatin1String("Description");
        const auto attributes = x.attributes();
        while (x.readNextStartElement()) {
            if (!here || found || x.namespaceUri() != photoshop || x.name() != QLatin1String("History")) {
                x.skipCurrentElement();
                continue;
            }
            QString text;
            bool simple = true;
            for (int depth = 1; depth > 0 && !x.atEnd();) {
                x.readNext();
                if (x.isStartElement()) simple = false, ++depth;
                else if (x.isEndElement()) --depth;
                else if (x.isCharacters() || x.isEntityReference()) text += x.text();
            }
            if (simple) found = text;
        }
        if (here && !found && attributes.hasAttribute(photoshop, QLatin1String("History"))) found = attributes.value(photoshop, QLatin1String("History")).toString();
    };
    const auto body = [&] {
        while (x.readNextStartElement()) description();
    };
    const auto isRdf = [&] { return x.namespaceUri() == rdf && x.name() == QLatin1String("RDF"); };
    if (x.readNextStartElement()) {
        if (isRdf()) body();
        else if (x.namespaceUri() == meta && (x.name() == QLatin1String("xmpmeta") || x.name() == QLatin1String("xapmeta"))) {
            bool first = true;
            while (x.readNextStartElement()) {
                if (first && isRdf()) first = false, body();
                else x.skipCurrentElement();
            }
        }
    }
    while (!x.atEnd()) x.readNext(); // un paquet mal formé plus loin n'a pas d'historique
    return x.hasError() ? QString() : found.value_or(QString());
}

std::string newDocumentXmp(const img::Document& doc)
{
    QDateTime now = QDateTime::currentDateTime();
    now = now.toOffsetFromUtc(now.offsetFromUtc()); // la date locale et son décalage
    QString text = now.toString(Qt::ISODate);
    if (text.endsWith(QLatin1Char('Z'))) text.replace(text.size() - 1, 1, QStringLiteral("+00:00"));
    return img::startingXmp(doc, QStringLiteral("Imagine %1").arg(QCoreApplication::applicationVersion()).trimmed().toStdString(), text.toStdString());
}

img::Document::FileInfo fileInfoFromImage(const QImage& image)
{
    const QString xmp = image.text(QString::fromLatin1(kXmpKey));
    if (!xmp.isEmpty()) return fileInfoFromXmp(xmp);
    // Mots-clés PNG courants (tEXt)
    img::Document::FileInfo f;
    f.title = image.text(QStringLiteral("Title")).toStdString();
    f.author = image.text(QStringLiteral("Author")).toStdString();
    f.description = image.text(QStringLiteral("Description")).toStdString();
    f.copyright = image.text(QStringLiteral("Copyright")).toStdString();
    return f;
}

img::Document::FileInfo fileInfoFromFile(const QString& path, const QImage& image) { return infoOf(metadataOf(path).xmp, path, image); }

void readFileMetadata(const QString& path, const QImage& image, img::Document& doc)
{
    FileMetadata m = metadataOf(path);
    if (!m.exif.empty()) doc.exif = std::make_shared<const std::vector<uint8_t>>(std::move(m.exif));
    doc.gps = m.gps;
    doc.camera = m.camera;
    if (doc.psd && m.xmp.empty()) return; // calques d'un TIFF : le paquet est venu avec eux
    doc.xmp = m.xmp;
    doc.info = infoOf(m.xmp, path, image);
}

QByteArray pngWithExif(const QByteArray& png, const QByteArray& exif)
{
    if (exif.isEmpty()) return png;
    const std::vector<uint8_t> out = img::pngWithExif(std::vector<uint8_t>(png.begin(), png.end()), std::vector<uint8_t>(exif.begin(), exif.end()));
    return out.empty() ? png : QByteArray(reinterpret_cast<const char*>(out.data()), static_cast<qsizetype>(out.size()));
}

QByteArray pngWithStereo(const QByteArray& png, int mode)
{
    if (mode != 0 && mode != 1) return png;
    const std::vector<uint8_t> out = img::pngWithStereo(std::vector<uint8_t>(png.begin(), png.end()), mode);
    return out.empty() ? png : QByteArray(reinterpret_cast<const char*>(out.data()), static_cast<qsizetype>(out.size()));
}

QByteArray pngWithXmp(const QByteArray& png, const QByteArray& xmp)
{
    if (xmp.isEmpty()) return png;
    const std::vector<uint8_t> out = img::pngWithText(std::vector<uint8_t>(png.begin(), png.end()), kXmpKey, xmp.toStdString());
    return out.empty() ? png : QByteArray(reinterpret_cast<const char*>(out.data()), static_cast<qsizetype>(out.size()));
}

QByteArray pngWithXmp(const QByteArray& png, const img::Document::FileInfo& info)
{
    return info.empty() ? png : pngWithXmp(png, fileInfoXmp(info).toUtf8());
}

img::Document::FileInfo copyrightAndContact(const img::Document::FileInfo& info)
{
    img::Document::FileInfo f;
    f.author = info.author;
    f.authorTitle = info.authorTitle;
    f.copyrightStatus = info.copyrightStatus;
    f.copyright = info.copyright;
    f.copyrightUrl = info.copyrightUrl;
    return f;
}

FileInfoDialog::FileInfoDialog(QWidget* parent, const img::Document& doc, const QString& documentName)
    : QDialog(parent), xmp_(doc.xmp)
{
    const img::Document::FileInfo& f = doc.info;
    const QString stem = QFileInfo(documentName).completeBaseName(); // sans l'extension (PhotoCraft #13824)
    setWindowTitle(stem.isEmpty() ? documentName : stem);
    auto* main = new QVBoxLayout(this);
    auto* row = new QHBoxLayout;
    auto* categories = new QListWidget;
    categories->setObjectName(QStringLiteral("fileInfoCategories"));
    categories->setFixedWidth(190);
    const QStringList names = {tr("Élémentaire"),          tr("Données de l'appareil photo"), tr("Origine"),       tr("IPTC"),
                               tr("Extension IPTC"),       tr("Données GPS"),                 tr("Données audio"), tr("Données vidéo"),
                               tr("Historique"),           tr("DICOM"),                       tr("Balises de ressource"), tr("Données brutes")};
    categories->addItems(names);
    for (const auto& [i, tip] : {std::pair{1, tr("Les propriétés TIFF et Exif les plus importantes")}, {2, tr("Informations sur l'origine de la ressource")},
                                 {3, tr("Propriétés du schéma principal de l'International Press Telecommunications Council")}, {11, tr("Le paquet XMP sous sa forme RDF/XML")}})
        categories->item(i)->setToolTip(tip);
    row->addWidget(categories);
    auto* pages = new QStackedWidget;
    row->addWidget(pages, 1);
    main->addLayout(row, 1);

    auto* basic = new QWidget;
    auto* form = new QFormLayout(basic);
    const auto line = [](const std::string& v, const QString& name) {
        auto* e = new QLineEdit(QString::fromStdString(v));
        e->setObjectName(name);
        return e;
    };
    const auto text = [](const std::string& v, const QString& name) {
        auto* e = new QPlainTextEdit(QString::fromStdString(v));
        e->setObjectName(name);
        e->setFixedHeight(64);
        return e;
    };
    title_ = line(f.title, QStringLiteral("fileInfoTitle"));
    author_ = line(f.author, QStringLiteral("fileInfoAuthor"));
    authorTitle_ = line(f.authorTitle, QStringLiteral("fileInfoAuthorTitle"));
    description_ = text(f.description, QStringLiteral("fileInfoDescription"));
    keywords_ = text(f.keywords, QStringLiteral("fileInfoKeywords"));
    status_ = new QComboBox;
    status_->setObjectName(QStringLiteral("fileInfoCopyrightStatus"));
    status_->addItems({tr("Inconnu"), tr("Protégé par copyright"), tr("Domaine public")});
    status_->setCurrentIndex(std::clamp(f.copyrightStatus, 0, 2));
    copyright_ = text(f.copyright, QStringLiteral("fileInfoCopyright"));
    copyrightUrl_ = line(f.copyrightUrl, QStringLiteral("fileInfoCopyrightUrl"));
    form->addRow(tr("Titre du document :"), title_);
    form->addRow(tr("Auteur :"), author_);
    form->addRow(tr("Titre de l'auteur :"), authorTitle_);
    form->addRow(tr("Description :"), description_);
    form->addRow(tr("Mots-clés :"), keywords_);
    auto* hint = new QLabel(tr("ⓘ Vous pouvez séparer plusieurs valeurs par des points-virgules ou des virgules."));
    hint->setEnabled(false);
    form->addRow(QString(), hint);
    form->addRow(tr("Etat du copyright :"), status_);
    form->addRow(tr("Mention de copyright :"), copyright_);
    form->addRow(tr("URL des informations de copyright :"), copyrightUrl_);
    pages->addWidget(basic);
    // Données GPS (PhotoCraft #13834) : toutes les lignes, en lecture seule, même sans données dans le fichier
    auto* gpsPage = new QWidget;
    auto* gpsForm = new QFormLayout(gpsPage);
    const QStringList gpsNames = {tr("Position :"), tr("Altitude :"), tr("Direction de l'image :"), tr("Destination :"), tr("Relèvement :"),
                                  tr("Distance :"), tr("Horodatage (GMT) :"), tr("Déplacement du récepteur :"), tr("Méthode de traitement :"),
                                  tr("Système géodésique :"), tr("Informations sur la zone :"), tr("Correction différentielle :"), tr("Version des balises :")};
    const auto readOnly = [&](QFormLayout* rows, const QString& name, const std::string& value, const QString& object) {
        auto* e = line(value, object);
        e->setReadOnly(true);
        e->setCursorPosition(0);
        rows->addRow(name, e);
    };
    for (int i = 0; i < gpsNames.size(); ++i) {
        if (i == 0 || i == 3) gpsForm->addRow(new QLabel(QStringLiteral("<b>%1</b>").arg(i ? tr("Position du sujet") : tr("Position de l'appareil photo"))));
        if (i == 6) gpsForm->addRow(new QLabel);
        readOnly(gpsForm, gpsNames[i], doc.gps[static_cast<size_t>(i)], QStringLiteral("fileInfoGps%1").arg(i));
    }
    // Données de l'appareil photo : dix lignes toujours là, puis les quatre que PhotoCraft n'ajoute que si le fichier les a
    auto* cameraPage = new QWidget;
    auto* cameraForm = new QFormLayout(cameraPage);
    const QStringList cameraNames = {tr("Marque :"), tr("Modèle :"), tr("Propriétaire :"), tr("Objectif :"), tr("Distance focale :"), tr("Exposition :"),
                                     tr("Taille de l'image :"), tr("Orientation :"), tr("Résolution :"), tr("Flash :"), tr("Date de la prise de vue :"),
                                     tr("Ouverture :"), tr("Sensibilité ISO :"), tr("Distance focale (35 mm) :")};
    for (int i = 0; i < cameraNames.size(); ++i) {
        const std::string& value = doc.camera[static_cast<size_t>(i)];
        if (i == 0 || i == 4) cameraForm->addRow(new QLabel(QStringLiteral("<b>%1</b>").arg(i ? tr("Informations sur la prise de vue") : tr("Informations sur l'appareil photo"))));
        if (i < 10 || !value.empty()) readOnly(cameraForm, cameraNames[i], value, QStringLiteral("fileInfoCamera%1").arg(i));
    }
    // Historique : le journal que Photoshop range dans le fichier, en lecture seule
    auto* history = new QPlainTextEdit(xmpHistory(QString::fromStdString(doc.xmp)));
    history->setObjectName(QStringLiteral("fileInfoHistory"));
    history->setReadOnly(true);
    for (int i = 1; i < names.size() - 1; ++i) pages->addWidget(i == 1 ? cameraPage : i == 5 ? gpsPage : i == 8 ? static_cast<QWidget*>(history) : new QWidget);
    raw_ = new QPlainTextEdit;
    raw_->setObjectName(QStringLiteral("fileInfoRaw"));
    raw_->setReadOnly(true);
    raw_->setLineWrapMode(QPlainTextEdit::NoWrap);
    pages->addWidget(raw_);
    connect(categories, &QListWidget::currentRowChanged, this, [this, pages](int r) {
        if (r == pages->count() - 1) raw_->setPlainText(QString::fromStdString(img::xmpText(img::fileInfoPreview(xmp_, info()))));
        pages->setCurrentIndex(std::max(0, r));
        QSettings().setValue(QStringLiteral("fileInfo/category"), r);
    });
    // La boîte se rouvre sur la dernière page montrée
    categories->setCurrentRow(std::clamp(QSettings().value(QStringLiteral("fileInfo/category")).toInt(), 0, categories->count() - 1));

    auto* bottom = new QHBoxLayout;
    auto* templates = new QPushButton(tr("Modèles…"));
    templates->setEnabled(false);
    bottom->addWidget(templates);
    bottom->addStretch();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("OK"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    bottom->addWidget(buttons);
    main->addLayout(bottom);
    resize(760, 520);
}

img::Document::FileInfo FileInfoDialog::info() const
{
    img::Document::FileInfo f;
    f.title = title_->text().toStdString();
    f.author = author_->text().toStdString();
    f.authorTitle = authorTitle_->text().toStdString();
    f.description = description_->toPlainText().toStdString();
    f.keywords = keywords_->toPlainText().toStdString();
    f.copyrightStatus = status_->currentIndex();
    f.copyright = copyright_->toPlainText().toStdString();
    f.copyrightUrl = copyrightUrl_->text().toStdString();
    return f;
}

bool runFileInfo(QWidget* parent, Session* session)
{
    FileInfoDialog dlg(parent, session->doc(), session->title());
    if (dlg.exec() != QDialog::Accepted) return false;
    session->setFileInfo(dlg.info());
    return true;
}
