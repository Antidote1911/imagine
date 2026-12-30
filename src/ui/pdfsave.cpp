#include "pdfsave.h"

#include "core/xmp.h"
#include "core/artboard.h"
#include "core/channels.h"
#include "core/document.h"
#include "core/paperimage.h"
#include "core/parallel.h"
#include "core/pdfwriter.h"
#include "documentio.h"
#include "pdfoptions.h"
#include "textrender.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QGlyphRun>
#include <QPainterPath>
#include <QRawFont>
#include <QTextBoundaryFinder>
#include <QTransform>

#include <algorithm>
#include <cmath>
#include <optional>
#include <set>

namespace {

struct PdfSave {
    Q_DECLARE_TR_FUNCTIONS(PdfSave)
};

// Les droits inscrits dans la police (table OS/2, fsType) permettent d'en incorporer les contours, en partie
bool outlinesPermitted(const QRawFont& font)
{
    const QByteArray os2 = font.fontTable("OS/2");
    if (os2.size() < 10) return false;
    const auto word = [&](qsizetype at) { return static_cast<unsigned>(static_cast<uchar>(os2[at]) << 8 | static_cast<uchar>(os2[at + 1])); };
    const unsigned version = word(0), type = word(8), use = type & 0xF;
    if (version <= 2 ? (use & 2) != 0 : use != 0 && use != 4 && use != 8) return false;
    return version < 2 || (type & 0x300) == 0; // sous-ensemble interdit, images seulement
}

// Police en couleurs (emoji) : des images ou des couches que de simples contours perdraient
bool colorFont(const QRawFont& font)
{
    for (const char* table : {"CBLC", "sbix", "COLR", "SVG "})
        if (!font.fontTable(table).isEmpty()) return true;
    return false;
}

// La graisse demandée manque à la police : Qt épaissit les caractères, pas leurs contours
bool syntheticBold(const QRawFont& font, const QFont& wanted)
{
    if (!font.fontTable("fvar").isEmpty() || wanted.weight() < QFont::DemiBold) return false;
    const QByteArray os2 = font.fontTable("OS/2");
    return os2.size() >= 6 && (static_cast<uchar>(os2[4]) << 8 | static_cast<uchar>(os2[5])) < 500;
}

// Calque de texte : ses contours, puis un morceau invisible par caractère ; rien si un contour simple ne peut pas le
// représenter (texte vertical, déformé, sur un tracé, faux gras, police protégée, texte coupé par son cadre)
std::optional<img::PdfVectorLayer> textVectors(const img::Layer& l, const img::DocumentColor& color)
{
    const img::TextContent& t = *l.text;
    if (l.vmask || t.vertical || t.warped() || t.onPath()) return std::nullopt;
    for (double v : t.m)
        if (!std::isfinite(v)) return std::nullopt;
    img::PdfVectorLayer out;
    const auto info = layoutText(t);
    if (!info || info->text.isEmpty()) return out;
    if (info->shownLines < static_cast<int>(info->lines.size())) {
        const int from = info->shownLines > 0 ? info->lines[static_cast<size_t>(info->shownLines - 1)].end : 0;
        if (!QStringView(info->text).mid(from).trimmed().isEmpty()) return std::nullopt;
    }
    for (const TextLayoutInfo::Span& span : info->spans) {
        if (span.style.has(img::TextContent::FauxBold)) return std::nullopt;
        for (float v : span.style.color)
            if (!(v >= 0 && v <= 1)) return std::nullopt;
        for (const TextLayoutInfo::Line& line : info->lines) {
            const int from = std::max(line.start, span.start), to = std::min(line.end, span.end);
            if (from >= to || !line.layout) continue;
            const QTextLine drawn = line.layout->lineAt(line.qtLine);
            for (const QGlyphRun& run : drawn.glyphRuns(from - line.start + drawn.textStart(), to - from))
                if (!outlinesPermitted(run.rawFont()) || colorFont(run.rawFont()) || syntheticBold(run.rawFont(), span.font)) return std::nullopt;
        }
    }
    const QTransform m(t.m[0], t.m[1], t.m[2], t.m[3], t.m[4], t.m[5]);
    for (const TextGlyph& g : textGlyphs(*info)) addPdfPath(out.paths, m.map(g.path), img::paperColor(color, g.color, g.inks ? &*g.inks : nullptr));

    // Un morceau par caractère visible ; il va jusqu'au suivant, ce qui garde les retours à la ligne et les espaces
    QTextBoundaryFinder cut(QTextBoundaryFinder::Grapheme, info->text);
    const QString typed = exportedText(info->text); // de même longueur
    int done = 0;
    for (int n = 0; n < info->shownLines; ++n) {
        const TextLayoutInfo::Line& line = info->lines[static_cast<size_t>(n)];
        const double height = std::max(1.0, line.ascent + line.descent) / 1.25; // la boîte d'un caractère va de -0,25 à 1
        // (PhotoCraft prend toute la hauteur : les lignes se chevauchent et se mélangent à la copie)
        for (int i = line.start; i < line.end;) {
            cut.setPosition(i);
            int next = static_cast<int>(cut.toNextBoundary());
            if (next <= i || next > line.end) next = line.end;
            const auto caret = [&](int at) { return line.carets[std::min(static_cast<size_t>(at - line.start), line.carets.size() - 1)]; };
            if (line.carets.empty()) return std::nullopt;
            const double a = caret(i), b = caret(next);
            const bool lastOne = next >= line.end;
            const int end = !lastOne ? next : n + 1 < info->shownLines ? info->lines[static_cast<size_t>(n + 1)].start : static_cast<int>(info->text.size());
            const std::u32string text = QStringView(typed).mid(done, std::max(end, next) - done).toString().toStdU32String();
            done = std::max(end, next);
            const double width = std::abs(b - a) / std::max<double>(1, QStringView(info->text).mid(i, next - i).toUcs4().size());
            const QPointF origin = m.map(QPointF(std::min(a, b), line.base));
            out.selection.push_back({text, {t.m[0] * width * 2, t.m[1] * width * 2, -t.m[2] * height, -t.m[3] * height, origin.x(), origin.y()}, n});
            i = next;
        }
    }
    return out;
}

} // namespace

void addPdfPath(std::vector<img::PdfPath>& out, const QPainterPath& path, img::PdfColor color)
{
    using Kind = img::PdfPathElement::Kind;
    img::PdfPath p;
    p.fill = std::move(color);
    p.evenOdd = path.fillRule() == Qt::OddEvenFill;
    for (int i = 0; i < path.elementCount(); ++i) {
        const QPainterPath::Element e = path.elementAt(i);
        if (e.isMoveTo()) {
            if (!p.elements.empty()) p.elements.push_back({Kind::Close, {}});
            p.elements.push_back({Kind::Move, {e.x, e.y}});
        } else if (e.isLineTo()) {
            p.elements.push_back({Kind::Line, {e.x, e.y}});
        } else if (e.type == QPainterPath::CurveToElement && i + 2 < path.elementCount()) {
            const QPainterPath::Element b = path.elementAt(i + 1), c = path.elementAt(i + 2);
            p.elements.push_back({Kind::Cubic, {e.x, e.y, b.x, b.y, c.x, c.y}});
            i += 2;
        }
    }
    if (p.elements.empty()) return;
    p.elements.push_back({Kind::Close, {}});
    out.push_back(std::move(p));
}

// Une page de l'image aplatie sur du blanc, dans le mode du document et avec son profil
img::PdfImagePage pdfPageOf(img::PaperImage image, double dpi, bool embed)
{
    img::PdfImagePage page;
    page.width = image.width;
    page.height = image.height;
    page.dpi = dpi;
    page.channels = image.channels;
    page.px = std::move(image.px);
    if (embed) page.profile = std::move(image.profile);
    return page;
}

namespace {

// L'image aplatie sur r, sauf en Multicouche, qui n'est que ses encres ; puis les tons directs
img::PdfImagePage pageOf(const img::Document& doc, img::Rect r, bool embed)
{
    img::PaperImage image;
    if (doc.color.format.mode != img::ColorMode::Multichannel) image = img::paperImage(doc, r);
    else image.width = r.w, image.height = r.h;
    img::PdfImagePage page = pdfPageOf(std::move(image), doc.resolution, embed);
    page.plates = img::pdfPlates(doc, r);
    return page;
}

} // namespace

QStringList pdfInkWarnings(const std::vector<img::PdfPlate>& plates)
{
    if (plates.empty()) return {};
    QStringList names, out;
    for (const img::PdfPlate& p : plates) names << QString::fromStdString(p.name);
    out << PdfSave::tr("Encres écrites en tons directs, en surimpression et en 8 bits : %1. Un lecteur qui ne simule pas la surimpression ne montre que la dernière.").arg(names.join(QStringLiteral(", ")));
    const std::vector<std::string> written = img::pdfInkNames(plates);
    for (size_t k = 0; k < plates.size(); ++k)
        if (written[k] != plates[k].name)
            out << PdfSave::tr("Le PDF réserve le nom « %1 » : l'encre y porte le nom « %2 ».").arg(QString::fromStdString(plates[k].name), QString::fromStdString(written[k]));
    return out;
}

QByteArray imageToPdf(const img::Document& doc, img::Rect r, bool embed)
{
    img::PdfImagePage page = pageOf(doc, r, embed);
    const std::string xmp = img::xmpWithPlates({}, page.plates);
    return QByteArray::fromStdString(img::documentPdf({std::move(page)}, xmp));
}

PdfSaveResult documentToPdfX(const img::Document& doc, const img::PdfXOptions& options, const QString& title)
{
    PdfSaveResult r;
    const img::PdfXResult x = img::documentPdfX(doc, options, title.toStdString(), QDateTime::currentSecsSinceEpoch());
    if (x.bytes.empty()) {
        r.error = pdfoptions::problem(doc, options);
        if (r.error.isEmpty()) r.error = PdfSave::tr("Les couleurs n'ont pas pu être converties vers le profil de destination.");
        return r;
    }
    r.bytes = QByteArray::fromStdString(x.bytes);
    r.warnings << PdfSave::tr("Le PDF est aplati : les calques, les masques modifiables et la transparence ne sont pas gardés.");
    if (std::ranges::any_of(doc.childrenOf(-1), [&](int k) { return doc.layer(k).artboard.has_value(); }))
        r.warnings << PdfSave::tr("Les plans de travail sont réunis sur une seule page.");
    if (!doc.notes.empty()) r.warnings << PdfSave::tr("Un PDF/X ne garde pas les annotations.");
    QStringList inks;
    for (const img::AlphaChannel& c : doc.channels)
        if (c.spot && !c.quickMask) inks << QString::fromStdString(c.name);
    if (!inks.isEmpty()) r.warnings << PdfSave::tr("Le PDF/X laisse de côté les tons directs (%1).").arg(inks.join(QStringLiteral(", ")));
    if (!x.to.empty()) r.warnings << PdfSave::tr("Couleurs converties de « %1 » vers « %2 ».").arg(QString::fromStdString(x.from), QString::fromStdString(x.to));
    return r;
}

PdfSaveResult documentToPdf(const img::Document& doc, bool embed)
{
    PdfSaveResult r;
    if (doc.width() <= 0 || doc.height() <= 0) {
        r.error = PdfSave::tr("Le document est vide.");
        return r;
    }
    const bool inks = doc.color.format.mode == img::ColorMode::Multichannel; // rien à aplatir
    if (inks && std::ranges::none_of(doc.channels, [](const img::AlphaChannel& c) { return !c.quickMask; })) {
        r.error = PdfSave::tr("Un document Multicouche sans couche n'a rien à écrire dans un PDF.");
        return r;
    }
    if (!inks) r.warnings << PdfSave::tr("Le PDF est aplati : les calques, les masques modifiables et la transparence ne sont pas gardés.");
    std::vector<img::PdfImagePage> pages;
    std::vector<int> boards;
    for (int k : doc.childrenOf(-1))
        if (doc.layer(k).artboard) boards.push_back(k);
    if (!boards.empty()) {
        // Toutes les pages sont en mémoire jusqu'à l'écriture : même limite que PhotoCraft
        uint64_t bytes = 0, largest = 0;
        const auto plates = static_cast<uint64_t>(std::ranges::count_if(doc.channels, [&](const img::AlphaChannel& c) { return !c.quickMask && (c.spot || inks); }));
        for (int b : boards) {
            const img::Rect rect = doc.layer(b).artboard->rect;
            const uint64_t px = static_cast<uint64_t>(std::max(0, rect.w)) * static_cast<uint64_t>(std::max(0, rect.h));
            bytes += px * ((inks ? 0 : static_cast<uint64_t>(img::paperChannels(doc.color))) + plates);
            largest = std::max(largest, px);
        }
        if (bytes + largest * 32 > 1ull << 30) {
            r.error = PdfSave::tr("Les plans de travail demandent trop de mémoire ; exportez-les en plusieurs fois.");
            return r;
        }
        for (const int& b : boards) {
            const img::Layer& l = doc.layer(b);
            if (l.artboard->rect.empty()) continue;
            img::cancellationPoint();
            const auto [one, rect] = img::artboardAlone(doc, b, false, true); // un plan masqué a aussi sa page
            img::PdfImagePage page = pageOf(one, rect, embed);
            page.label = l.name;
            pages.push_back(std::move(page));
            img::progress(img::kPdfComposed * static_cast<double>(&b - boards.data() + 1) / static_cast<double>(boards.size()));
        }
        if (pages.empty()) {
            r.error = PdfSave::tr("Les plans de travail n'ont pas de surface.");
            return r;
        }
        r.warnings << PdfSave::tr("Chaque plan de travail donne une page ; ses textes et ses formes deviennent des pixels.");
        if (!doc.notes.empty()) r.warnings << PdfSave::tr("Un PDF de plans de travail ne garde pas les annotations.");
    } else {
        // Du haut vers le bas, jusqu'au premier calque qui dépend de ce qu'il a dessous
        img::Document backdrop = doc;
        std::vector<img::PdfVectorLayer> vectors;
        std::set<char32_t> characters;
        for (int i = inks ? -1 : doc.layerCount() - 1; i >= 0; --i) {
            const img::Layer& l = doc.layer(i);
            if (!l.visible && l.depth == 0) { // masqué : avec ses enfants, il ne compte pas
                while (i > 0 && doc.layer(i - 1).depth > 0) --i;
                continue;
            }
            if (!img::pdfPlainLayer(l)) break;
            img::PdfVectorLayer v;
            if (l.text) {
                std::set<char32_t> all = characters;
                for (char32_t c : QString::fromStdString(l.text->text).toStdU32String()) all.insert(c);
                if (all.size() > img::PdfSelectionFont::kMaxChars) break;
                auto text = textVectors(l, doc.color);
                if (!text) break;
                characters = std::move(all);
                v = std::move(*text);
            } else {
                auto shape = img::pdfShape(l, doc.color);
                if (!shape) break;
                v.paths.push_back(std::move(*shape));
            }
            vectors.insert(vectors.begin(), std::move(v));
            backdrop.layer(i).visible = false;
        }
        img::PdfImagePage page = pageOf(backdrop, backdrop.bounds(), embed);
        page.vectors = std::move(vectors);
        page.notes = doc.notes;
        pages.push_back(std::move(page));
    }
    std::string xmp = img::documentXmp(doc);
    if (const QString lost = documentio::lostXmp(doc); !lost.isEmpty()) r.warnings << lost;
    if (!xmp.empty() && xmp.find("<?xpacket") == std::string::npos)
        xmp = "<?xpacket begin=\"\xEF\xBB\xBF\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n" + xmp + "\n<?xpacket end=\"w\"?>";
    const std::vector<img::PdfPlate>& plates = pages.front().plates; // les mêmes encres sur chaque page
    if (!plates.empty()) {
        r.warnings << pdfInkWarnings(plates);
        xmp = img::xmpWithPlates(std::move(xmp), plates);
    }
    img::progress(img::kPdfComposed);
    const img::ProgressPart part(img::kPdfComposed, 1);
    r.bytes = QByteArray::fromStdString(img::documentPdf(pages, xmp));
    if (r.bytes.isEmpty()) r.error = PdfSave::tr("Le PDF n'a pas pu être écrit.");
    return r;
}
