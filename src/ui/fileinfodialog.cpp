#include "fileinfodialog.h"

#include "core/heiffile.h"
#include "core/pngtext.h"
#include "session.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QXmlStreamReader>
#include <QtEndian>

namespace {

QString escaped(const std::string& s) { return QString::fromStdString(s).toHtmlEscaped(); }

// Identifiant APP1 du XMP standard, zéro terminal compris.
const QByteArray xmpTag = QByteArrayLiteral("http://ns.adobe.com/xap/1.0/\0");

QByteArray jpegXmp(QFile& file)
{
    if (file.read(2) != QByteArrayLiteral("\xff\xd8")) return {};
    // Les métadonnées précèdent le premier balayage. Sauter notamment EXIF (autre APP1) et ICC (APP2).
    char c;
    while (file.getChar(&c) && uchar(c) == 0xff) {
        do {
            if (!file.getChar(&c)) return {};
        } while (uchar(c) == 0xff);
        const uchar marker = uchar(c);
        if (!marker || marker == 0xda || marker == 0xd9 || marker == 0xd8) break;
        if (marker == 1 || (marker >= 0xd0 && marker <= 0xd7)) continue;
        char length[2];
        if (file.read(length, 2) != 2) break;
        const int size = int(qFromBigEndian<quint16>(length)) - 2;
        if (size < 0 || size > file.size() - file.pos()) break;
        if (marker == 0xe1) {
            const QByteArray body = file.read(size);
            if (body.startsWith(xmpTag)) return body.mid(xmpTag.size());
        } else if (file.skip(size) != size) break;
    }
    return {};
}

} // namespace

QByteArray jpegWithXmp(QByteArray jpeg, const QByteArray& xmp, QString* error)
{
    if (xmp.isEmpty()) return jpeg;
    constexpr int maxBody = 65535 - 2;
    if (xmp.size() > maxBody - xmpTag.size()) {
        if (error) *error = QObject::tr("Les métadonnées XMP dépassent la limite d’un segment JPEG (%1 octets).").arg(maxBody - xmpTag.size());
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

img::Document::FileInfo fileInfoFromXmp(const QString& xmp)
{
    img::Document::FileInfo f;
    QXmlStreamReader x(xmp);
    QString element;
    QStringList keywords;
    while (!x.atEnd()) {
        x.readNext();
        if (x.isStartElement()) {
            const QString name = x.name().toString();
            if (name != QLatin1String("li") && name != QLatin1String("Alt") && name != QLatin1String("Seq") && name != QLatin1String("Bag"))
                element = name;
            // Valeur en attribut (forme abrégée de RDF)
            for (const QXmlStreamAttribute& a : x.attributes()) {
                const QString n = a.name().toString();
                const std::string v = a.value().toString().toStdString();
                if (n == QLatin1String("AuthorsPosition")) f.authorTitle = v;
                else if (n == QLatin1String("WebStatement")) f.copyrightUrl = v;
                else if (n == QLatin1String("Marked")) f.copyrightStatus = v == "True" ? 1 : 2;
            }
        } else if (x.isCharacters() && !x.isWhitespace()) {
            const std::string v = x.text().toString().toStdString();
            if (element == QLatin1String("title")) f.title = v;
            else if (element == QLatin1String("creator")) f.author = f.author.empty() ? v : f.author + "; " + v;
            else if (element == QLatin1String("description")) f.description = v;
            else if (element == QLatin1String("subject")) keywords << QString::fromStdString(v);
            else if (element == QLatin1String("rights")) f.copyright = v;
            else if (element == QLatin1String("AuthorsPosition")) f.authorTitle = v;
            else if (element == QLatin1String("WebStatement")) f.copyrightUrl = v;
            else if (element == QLatin1String("Marked")) f.copyrightStatus = v == "True" ? 1 : 2;
        } else if (x.isEndElement() && x.name() == QLatin1String("Description")) {
            element.clear();
        }
    }
    if (x.hasError()) return {};
    f.keywords = keywords.join(QStringLiteral("; ")).toStdString();
    return f;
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

img::Document::FileInfo fileInfoFromFile(const QString& path, const QImage& image)
{
    QFile f(path);
    if (f.open(QIODevice::ReadOnly)) {
        const QByteArray head = f.peek(8);
        if (head.startsWith("\xff\xd8")) {
            const QByteArray xmp = jpegXmp(f);
            if (!xmp.isEmpty()) {
                const auto info = fileInfoFromXmp(QString::fromUtf8(xmp));
                if (!info.empty()) return info;
            }
            if (image.isNull()) {
                // Le lecteur par bandes ne construit pas de QImage. Lire les commentaires de l’en-tête seulement.
                QImageReader reader(path, "jpeg");
                img::Document::FileInfo info;
                info.title = reader.text(QStringLiteral("Title")).toStdString();
                info.author = reader.text(QStringLiteral("Author")).toStdString();
                info.description = reader.text(QStringLiteral("Description")).toStdString();
                info.copyright = reader.text(QStringLiteral("Copyright")).toStdString();
                return info;
            }
        } else if (head.startsWith("\x89PNG")) {
            const QByteArray all = f.readAll();
            const auto xmp = img::pngText(std::vector<uint8_t>(all.begin(), all.end()), kXmpKey);
            if (xmp) return fileInfoFromXmp(QString::fromStdString(*xmp));
        }
    }
    return fileInfoFromImage(image);
}

img::GpsRows gpsFromFile(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 2LL * 1024 * 1024 * 1024) return {};
    QByteArray copy;
    const uchar* bytes = f.map(0, f.size());
    if (!bytes) {
        copy = f.readAll();
        bytes = reinterpret_cast<const uchar*>(copy.constData());
    }
    const std::span<const uint8_t> file(bytes, static_cast<size_t>(f.size()));
    if (img::isHeif(file.first(std::min<size_t>(file.size(), 65536)))) return img::readGps(img::heifExif(file), {});
    const img::MetadataBlocks blocks = img::metadataBlocks(file);
    return img::readGps(blocks.exif, blocks.xmp);
}

QByteArray pngWithXmp(const QByteArray& png, const img::Document::FileInfo& info)
{
    if (info.empty()) return png;
    const std::vector<uint8_t> out =
        img::pngWithText(std::vector<uint8_t>(png.begin(), png.end()), kXmpKey, fileInfoXmp(info).toStdString());
    return out.empty() ? png : QByteArray(reinterpret_cast<const char*>(out.data()), static_cast<qsizetype>(out.size()));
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

FileInfoDialog::FileInfoDialog(QWidget* parent, const img::Document::FileInfo& f, const QString& documentName, const img::GpsRows& gps)
    : QDialog(parent)
{
    setWindowTitle(documentName);
    auto* main = new QVBoxLayout(this);
    auto* row = new QHBoxLayout;
    auto* categories = new QListWidget;
    categories->setObjectName(QStringLiteral("fileInfoCategories"));
    categories->setFixedWidth(190);
    const QStringList names = {tr("Élémentaire"),          tr("Données de l'appareil photo"), tr("Origine"),       tr("IPTC"),
                               tr("Extension IPTC"),       tr("Données GPS"),                 tr("Données audio"), tr("Données vidéo"),
                               tr("Historique"),           tr("DICOM"),                       tr("Balises de ressource"), tr("Données brutes")};
    for (const QString& n : names) {
        auto* item = new QListWidgetItem(n, categories);
        if (n != names.first() && n != names.last() && n != names[5]) item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
    }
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
    for (int i = 0; i < gpsNames.size(); ++i) {
        if (i == 0 || i == 3) gpsForm->addRow(new QLabel(QStringLiteral("<b>%1</b>").arg(i ? tr("Position du sujet") : tr("Position de l'appareil photo"))));
        if (i == 6) gpsForm->addRow(new QLabel);
        auto* e = line(gps[static_cast<size_t>(i)], QStringLiteral("fileInfoGps%1").arg(i));
        e->setReadOnly(true);
        e->setCursorPosition(0);
        gpsForm->addRow(gpsNames[i], e);
    }
    for (int i = 1; i < names.size() - 1; ++i) pages->addWidget(i == 5 ? gpsPage : new QWidget);
    raw_ = new QPlainTextEdit;
    raw_->setObjectName(QStringLiteral("fileInfoRaw"));
    raw_->setReadOnly(true);
    raw_->setLineWrapMode(QPlainTextEdit::NoWrap);
    pages->addWidget(raw_);
    connect(categories, &QListWidget::currentRowChanged, this, [this, pages](int r) {
        if (r == pages->count() - 1) raw_->setPlainText(fileInfoXmp(info()));
        pages->setCurrentIndex(std::max(0, r));
    });
    categories->setCurrentRow(0);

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
    FileInfoDialog dlg(parent, session->doc().info, session->title(), session->doc().gps);
    if (dlg.exec() != QDialog::Accepted) return false;
    session->setFileInfo(dlg.info());
    return true;
}
