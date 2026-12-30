#include "footage.h"

#include "core/imagefile.h"
#include "core/smartobject.h"
#include "core/tifflayers.h"
#include "psdfiles.h"
#include "session.h"
#include "webpformat.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>

#include <algorithm>

namespace footage {

namespace {

const char* const kNativeSuffix = "imagine";

QString say(const char* text) { return QCoreApplication::translate("Footage", text); }

QStringList imagesIn(const QString& dir)
{
    static const QStringList kinds{QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("tif"), QStringLiteral("tiff"),
                                   QStringLiteral("webp"), QStringLiteral("bmp"), QStringLiteral("gif"), QStringLiteral("tga"), QStringLiteral("exr"), QStringLiteral("hdr"),
                                   QLatin1String(kNativeSuffix), QStringLiteral("psd")};
    QStringList files;
    for (const QFileInfo& f : QDir(dir).entryInfoList(QDir::Files, QDir::Name))
        if (kinds.contains(f.suffix().toLower())) files << f.absoluteFilePath();
    return files;
}

bool animatedWebp(const QByteArray& b) { return imageio::isWebp(b) && b.size() > 20 && b.sliced(12, 4) == "VP8X" && (b[20] & 2); }

// Le GIF va-t-il jusqu'à son bloc de fin ?
bool gifComplete(const QByteArray& b)
{
    const auto at = [&](qsizetype i) { return i < b.size() ? uint8_t(b[i]) : uint8_t(0); };
    const auto table = [](uint8_t flags) { return flags & 0x80 ? qsizetype(3) << ((flags & 7) + 1) : 0; };
    qsizetype i = 13 + table(at(10));
    while (i < b.size()) {
        const uint8_t kind = at(i);
        if (kind == 0x3b) return true;
        if (kind == 0x2c) i += 11 + table(at(i + 9)); // image : descripteur, palette, taille des codes
        else if (kind == 0x21) i += 2;                // extension
        else return false;
        while (at(i)) i += 1 + at(i);
        ++i;
    }
    return false;
}

// Un Targa s'ouvre avec son alpha en couche « Alpha 1 » (comme dans Photoshop) : dans un métrage, c'est de la transparence
void targaTransparency(img::Document& doc)
{
    if (doc.layerCount() != 1 || doc.channels.size() != 1 || doc.channels[0].spot || !doc.color.format.plainRgb8()) return;
    const img::Rect r = doc.bounds();
    std::vector<uint8_t> px(static_cast<size_t>(r.w) * 4), a(px.size());
    img::TileBuffer& to = doc.layer(0).pixels;
    for (int y = 0; y < r.h; ++y) {
        const img::Rect row{0, y, r.w, 1};
        to.readRect(row, px.data(), static_cast<std::ptrdiff_t>(px.size()));
        doc.channels[0].plane.pixels.readRect(row, a.data(), static_cast<std::ptrdiff_t>(a.size()));
        for (size_t i = 0; i < px.size(); i += 4) {
            for (size_t c = 0; c < 3; ++c) px[i + c] = img::mul255(px[i + c], a[i]);
            px[i + 3] = a[i];
        }
        to.writeRect(row, px.data(), static_cast<std::ptrdiff_t>(px.size()));
    }
    doc.layer(0).background = false;
    doc.channels.clear();
}

} // namespace

bool load(const QString& path, const std::shared_ptr<const img::DocumentColor>& host, const ReadDocument& read, img::Footage& out, QString& error, quint64 maxBytes)
{
    const QFileInfo info(path);
    const QStringList files = info.isDir() ? imagesIn(path) : QStringList{path};
    if (files.isEmpty()) {
        error = say("Aucune image dans « %1 ».").arg(QDir(path).dirName());
        return false;
    }
    img::Footage found;
    std::vector<int> delays;
    quint64 kept = 0;
    const quint64 tileBytes = quint64{img::kTile} * img::kTile * quint64(host ? host->format.pixelBytes() : 4);
    const auto keep = [&](const img::Document& doc) {
        if (found.frames.size() >= size_t(img::kMaxTimelineFrames)) {
            error = say("Le métrage a plus de %1 images.").arg(img::kMaxTimelineFrames);
            return false;
        }
        auto frame = std::make_shared<img::Plane>();
        frame->pixels = img::flattenedFor(doc, host);
        kept += tileBytes * frame->pixels.tiles().size();
        if (kept > maxBytes) {
            error = say("Le métrage demande plus de %1 Mio d'images.").arg(maxBytes >> 20);
            return false;
        }
        found.frames.push_back(std::move(frame));
        return true;
    };
    for (const QString& file : files) {
        const QString name = QFileInfo(file).fileName();
        const auto unreadable = [&](const QString& why) {
            error = say("« %1 » n'a pas pu être lu :\n%2").arg(name, why);
            return false;
        };
        QFile in(file);
        if (!in.open(QIODevice::ReadOnly)) return unreadable(in.errorString());
        if (quint64(in.size()) > maxBytes) return unreadable(say("Le métrage demande plus de %1 Mio d'images.").arg(maxBytes >> 20));
        const QByteArray head = in.peek(64);
        // Un GIF, même fixe, ou un WebP animé donne toutes ses images
        if (const bool gif = head.startsWith("GIF8"); gif || animatedWebp(head)) {
            QByteArray data = in.readAll();
            QBuffer buffer(&data);
            buffer.open(QIODevice::ReadOnly);
            QImageReader reader(&buffer, gif ? QByteArray("gif") : QByteArray(imageio::kWebpFormat));
            reader.setAutoDetectImageFormat(false);
            reader.setAutoTransform(!gif);
            const int count = reader.imageCount();
            int got = 0;
            while (reader.canRead() && (count <= 0 || got < count)) {
                const QImage frame = reader.read();
                if (frame.isNull()) break;
                if (!keep(Session::documentFromImage(frame))) return false;
                delays.push_back(std::max(0, reader.nextImageDelay()));
                ++got;
            }
            if (!got) return unreadable(reader.errorString());
            if (got < count || (gif && !gifComplete(data)))
                found.warnings.push_back(say("« %1 » est incomplet : seules les %2 images lisibles sont importées.").arg(name, QString::number(got)).toStdString());
            continue;
        }
        if (img::isTiff({head.begin(), head.end()})) {
            const QByteArray data = in.readAll();
            const std::vector<uint8_t> bytes(data.begin(), data.end());
            bool complete = true;
            const std::vector<uint64_t> pages = img::tiffPages(bytes, complete);
            if (pages.size() > 1) {
                if (!complete)
                    return unreadable(say("Seules les %1 premières pages sont lisibles (la liste des pages est abîmée ou trop longue) : toutes ne seraient pas importées.").arg(pages.size()));
                for (size_t i = 0; i < pages.size(); ++i) {
                    img::FlatImage flat;
                    img::TiffLayers layers;
                    std::string why;
                    if (!img::decodeTiff(bytes, flat, why, &layers, pages[i])) return unreadable(say("Page %1 : %2").arg(i + 1).arg(QString::fromStdString(why)));
                    img::Document doc = img::documentFromFlat(flat, "1", "1");
                    if (!layers.layers.empty()) img::restoreTiffLayers(layers, doc, flat.warnings, psdfiles::layerReadOptions());
                    if (!keep(doc)) return false;
                }
                continue;
            }
        }
        // Une image fixe, sauf un WebP et la première image d'un PNG animé (PhotoCraft #30185)
        const QByteArray start = in.peek(65536);
        const qsizetype animated = start.startsWith("\x89PNG") ? start.indexOf("acTL") : -1;
        found.still = !info.isDir() && !(start.startsWith("RIFF") && start.mid(8, 4) == "WEBP") && (animated < 0 || animated > start.indexOf("IDAT"));
        in.close();
        img::Document doc;
        QString why;
        if (!read(file, doc, &why)) return unreadable(why);
        if (QFileInfo(file).suffix().compare(QLatin1String("tga"), Qt::CaseInsensitive) == 0) targaTransparency(doc);
        if (!keep(doc)) return false;
    }
    // Une suite de fichiers n'a pas de cadence à elle : seul un GIF ou un WebP lu seul en donne une
    if (files.size() == 1) found.fps = img::fpsFromDelays(delays);
    out = std::move(found);
    return true;
}

QString resolve(const QString& stored, const QString& document)
{
    if (stored.isEmpty() || stored.startsWith(QLatin1String("//")) || stored.startsWith(QLatin1String("\\\\"))) return {};
    if (QDir::isAbsolutePath(stored)) return stored;
    return document.isEmpty() ? QString() : QDir::cleanPath(QFileInfo(document).dir().absoluteFilePath(stored));
}

} // namespace footage
