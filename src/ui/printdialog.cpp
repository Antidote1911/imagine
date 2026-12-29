#include "printdialog.h"

#include "core/colormanage.h"
#include "core/document.h"
#include "colordialogs.h"
#include "colorpicker.h"
#include "documentio.h"
#include "filebands.h"
#include "fileinfodialog.h"
#include "pdfsave.h"
#include "session.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGlyphRun>
#include <QGridLayout>
#include <QGroupBox>
#include <QHash>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPageSetupDialog>
#include <QPainter>
#include <QPainterPath>
#include <QRawFont>
#include <QRegularExpression>
#include <QTextBoundaryFinder>
#include <QTextLayout>
#include <QPrinter>
#include <QPrinterInfo>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>

const char* const kPdfPrinter = QT_TRANSLATE_NOOP("PrintDialog", "Enregistrer au format PDF");

namespace {

constexpr double kCm = 72.0 / 2.54; // points par centimètre

// Unités de la position et de la taille, dans l'ordre de Photoshop (PhotoCraft #14136)
struct LengthUnit {
    const char *key, *name, *suffix;
    double points;
};
constexpr LengthUnit kUnits[] = {{"in", QT_TRANSLATE_NOOP("PrintDialog", "Pouces"), QT_TRANSLATE_NOOP("PrintDialog", " po"), 72},
                                 {"cm", QT_TRANSLATE_NOOP("PrintDialog", "Centimètres"), " cm", kCm},
                                 {"mm", QT_TRANSLATE_NOOP("PrintDialog", "Millimètres"), " mm", kCm / 10},
                                 {"pt", QT_TRANSLATE_NOOP("PrintDialog", "Points"), " pt", 1},
                                 {"pica", QT_TRANSLATE_NOOP("PrintDialog", "Picas"), QT_TRANSLATE_NOOP("PrintDialog", " picas"), 12}};

// Formats de papier proposés
const QPageSize::PageSizeId kPapers[] = {QPageSize::A4, QPageSize::A3, QPageSize::A5, QPageSize::Letter, QPageSize::Legal, QPageSize::Tabloid};

// Les autres formats de PhotoCraft, en points
struct OtherPaper {
    const char *key, *name;
    double w, h;
};
constexpr OtherPaper kOtherPapers[] = {{"4x6", QT_TRANSLATE_NOOP("PrintDialog", "4 × 6 po"), 288, 432},
                                       {"5x7", QT_TRANSLATE_NOOP("PrintDialog", "5 × 7 po"), 360, 504},
                                       {"postcard", QT_TRANSLATE_NOOP("PrintDialog", "Carte postale japonaise (100 × 148 mm)"), 283.46, 419.53},
                                       {"double-postcard", QT_TRANSLATE_NOOP("PrintDialog", "Carte postale japonaise double (148 × 200 mm)"), 419.53, 566.93},
                                       {"b5", QT_TRANSLATE_NOOP("PrintDialog", "JIS B5 (182 × 257 mm)"), 515.91, 728.50},
                                       {"b4", QT_TRANSLATE_NOOP("PrintDialog", "JIS B4 (257 × 364 mm)"), 728.50, 1031.81},
                                       {"a6", "A6", 297.64, 419.53},
                                       {"l", QT_TRANSLATE_NOOP("PrintDialog", "Photo L (89 × 127 mm)"), 252.28, 360},
                                       {"2l", QT_TRANSLATE_NOOP("PrintDialog", "Photo 2L (127 × 178 mm)"), 360, 504.57},
                                       {"kg", QT_TRANSLATE_NOOP("PrintDialog", "Photo KG (102 × 152 mm)"), 289.13, 430.87},
                                       {"6cut", QT_TRANSLATE_NOOP("PrintDialog", "Photo 6-cut (203 × 254 mm)"), 575.43, 720},
                                       {"4cut", QT_TRANSLATE_NOOP("PrintDialog", "Photo 4-cut (254 × 305 mm)"), 720, 864.57}};
constexpr double kMinPaper = 36.01, kMaxPaper = 14400; // points

// Une taille personnalisée s'écrit « custom:largeurxhauteur », en points (PhotoCraft #3893)
QString customPaper(const QSizeF& s) { return QStringLiteral("custom:%1x%2").arg(s.width(), 0, 'f', 2).arg(s.height(), 0, 'f', 2); }

// Le format de cette taille, à l'arrondi d'un pilote près, sinon la taille personnalisée
QString paperKey(const QSizeF& s)
{
    const auto near = [&](double w, double h) { return std::abs(w - s.width()) <= 0.3 && std::abs(h - s.height()) <= 0.3; };
    for (QPageSize::PageSizeId id : kPapers)
        if (const QSizeF q = QPageSize(id).definitionSize() * (QPageSize(id).definitionUnits() == QPageSize::Millimeter ? 72 / 25.4 : 72.0); near(q.width(), q.height())) return QPageSize::key(id);
    for (const OtherPaper& p : kOtherPapers)
        if (near(p.w, p.h)) return QString::fromLatin1(p.key);
    return customPaper(s);
}

QPageSize pageSize(const QString& key)
{
    if (key.startsWith(QLatin1String("custom:"))) {
        const QStringList sides = key.mid(7).split(QLatin1Char('x'));
        const double w = sides.value(0).toDouble(), h = sides.value(1).toDouble();
        if (w >= kMinPaper && h >= kMinPaper && w <= kMaxPaper && h <= kMaxPaper) return QPageSize(QSizeF(w, h), QPageSize::Point, QString(), QPageSize::ExactMatch);
    }
    for (const OtherPaper& p : kOtherPapers)
        if (key == QLatin1String(p.key)) return QPageSize(QSizeF(p.w, p.h), QPageSize::Point, QCoreApplication::translate("PrintDialog", p.name), QPageSize::ExactMatch);
    for (QPageSize::PageSizeId id : kPapers)
        if (QPageSize::key(id) == key) return QPageSize(id);
    return QPageSize(QPageSize::A4);
}

// Taille de la feuille en points, orientation comprise
QSizeF paperPoints(const PrintOptions& o)
{
    const bool exact = o.paper.startsWith(QLatin1String("custom:")) || std::any_of(std::begin(kOtherPapers), std::end(kOtherPapers), [&](const OtherPaper& p) { return o.paper == QLatin1String(p.key); });
    const QPageSize page = pageSize(o.paper);
    const QSizeF s = exact && page.definitionUnits() == QPageSize::Point ? page.definitionSize() : page.size(QPageSize::Point);
    return o.orientation == QPageLayout::Landscape ? s.transposed() : s;
}

// Zone que l'imprimante peut couvrir, en points ; rien pour un fichier PDF ou si le pilote ne la donne pas
std::optional<img::PrintRect> printableArea(const PrintOptions& o)
{
    if (o.printer.isEmpty() || o.printer == QLatin1String(kPdfPrinter)) return std::nullopt;
    static QHash<QString, QMarginsF> known; // l'aperçu la relit à chaque réglage
    const QSizeF paper = paperPoints(o);
    const QString key = QStringList{o.printer, o.paper, QString::number(o.orientation)}.join(QLatin1Char('\n'));
    auto it = known.find(key);
    if (it == known.end()) {
        const QPrinterInfo info = QPrinterInfo::printerInfo(o.printer);
        if (info.isNull()) return std::nullopt;
        QPrinter printer(info, QPrinter::HighResolution);
        printer.setPageLayout(QPageLayout(pageSize(o.paper), o.orientation, QMarginsF(), QPageLayout::Point));
        it = known.insert(key, printer.pageLayout().minimumMargins());
    }
    const QMarginsF m = *it;
    const img::PrintRect r{m.left(), m.top(), paper.width() - m.left() - m.right(), paper.height() - m.top() - m.bottom()};
    if (!(r.w > 0 && r.h > 0) || m.isNull()) return std::nullopt;
    // Emulsion vers le bas : la feuille est retournée, sa zone imprimable aussi
    return o.emulsionDown ? img::PrintRect{paper.width() - r.x - r.w, r.y, r.w, r.h} : r;
}

// Ce qui est imprimé : le document, ou le rectangle de la sélection
img::Rect printedRect(const Session* s, bool selectionOnly)
{
    return selectionOnly && s->doc().hasSelection() ? s->doc().selection().bounds() : s->doc().bounds();
}

const img::RenderingIntent kIntents[] = {img::RenderingIntent::Perceptual, img::RenderingIntent::Saturation, img::RenderingIntent::RelativeColorimetric,
                                         img::RenderingIntent::AbsoluteColorimetric};

// L'image à imprimer dans ses couleurs d'impression, aplatie sur du blanc. L'image est aplatie avant d'être convertie : ses modes de
// fusion se calculent dans le document (PhotoCraft convertit les calques, puis aplatit). Vide : error dit pourquoi
img::PaperImage printedImage(const img::Document& doc, img::Rect r, const PrintOptions& o, QString& error)
{
    const PrintColors colors = o.colorsFor(doc.color.format.mode);
    img::PaperImage image;
    if (colors == PrintColors::Application) {
        const img::IccProfilePtr to = img::resolveProfile(o.profile.toStdString());
        const auto t = to && to->isOutputCapable() ? img::ColorTransform::make(img::paperSource(doc.color), to, o.intent, o.blackPoint) : nullptr;
        if (!t || (t->outputs() != 1 && t->outputs() != 3 && t->outputs() != 4)) {
            error = QObject::tr("Le profil d'imprimante « %1 » est introuvable ou ne convient pas à l'impression.").arg(colorui::profileLabel(o.profile));
            return {};
        }
        image = img::paperImage(doc, r, t);
        image.profile = to;
    } else {
        image = img::paperImage(doc, r);
        if (colors != PrintColors::Printer) image.profile = nullptr;
    }
    if (image.empty()) error = QObject::tr("Le document est vide.");
    return image;
}

// Une couleur sRVB dans les couches de l'image imprimée ; le blanc reste celui du papier
img::PdfColor pageColor(const QColor& c, const img::PaperImage& image, const PrintOptions& o, bool converted)
{
    if (c == QColor(Qt::white)) return image.channels == 4 ? img::PdfColor{0, 0, 0, 0} : img::PdfColor(static_cast<size_t>(image.channels), 1.0);
    const float rgb[4] = {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF()), 0};
    if (image.profile)
        if (const auto t = converted ? img::ColorTransform::make(img::IccProfile::builtin("srgb"), image.profile, o.intent, o.blackPoint)
                                     : img::ColorTransform::make(img::IccProfile::builtin("srgb"), image.profile);
            t && t->outputs() == image.channels) {
            float v[4] = {};
            t->exact(rgb, v);
            img::PdfColor out;
            for (int k = 0; k < image.channels; ++k) out.push_back(std::clamp(static_cast<double>(v[k]), 0.0, 1.0));
            return out;
        }
    if (image.channels == 1) return {img::rgbToGray({rgb[0], rgb[1], rgb[2]})};
    if (image.channels == 3) return {rgb[0], rgb[1], rgb[2]};
    const auto k = img::rgbToCmyk({rgb[0], rgb[1], rgb[2]});
    return {k[0], k[1], k[2], k[3]};
}

// La plaque d'une encre : un gris où l'encre pleine est noire
img::PaperImage plateOf(const img::PaperImage& inks, size_t ink)
{
    img::PaperImage out;
    out.width = inks.width;
    out.height = inks.height;
    out.channels = 1;
    out.px.resize(inks.px.size() / 4);
    for (size_t i = 0; i < out.px.size(); ++i) out.px[i] = static_cast<uint8_t>(255 - inks.px[i * 4 + ink]);
    return out;
}

// Les plaques sont sur du papier blanc : la couleur de Fond n'y a pas de sens (PhotoCraft la refuse)
PrintOptions plateOptions(PrintOptions o)
{
    o.background = Qt::white;
    return o;
}

// L'image pour le moteur d'impression de Qt ; vide si cette version de Qt n'a pas d'image CMJN
QImage deviceImage(const img::PaperImage& image)
{
    QImage::Format format = image.channels == 1 ? QImage::Format_Grayscale8 : QImage::Format_RGB888;
    if (image.channels == 4) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        format = QImage::Format_CMYK8888;
#else
        return {};
#endif
    }
    QImage out(image.width, image.height, format);
    if (out.isNull()) return {};
    const size_t row = static_cast<size_t>(image.width) * static_cast<size_t>(image.channels);
    for (int y = 0; y < image.height; ++y) std::memcpy(out.scanLine(y), image.px.data() + static_cast<size_t>(y) * row, row);
    return out;
}

// Le titre de l'onglet que la fenêtre donne avant d'imprimer ; sans vue, le même sans son zoom (PhotoCraft #14142)
QString labelOf(Session* s)
{
    if (const QString title = s->property("printTitle").toString(); !title.isEmpty()) return title;
    const img::Layer* layer = s->doc().activeLayer();
    const QString mode = colorui::modeAndDepth(s->doc().color);
    return QStringLiteral("%1 (%2)").arg(s->title(), layer && !layer->background ? QString::fromStdString(layer->name) + QStringLiteral(", ") + mode : mode) +
           (s->isModified() ? QStringLiteral(" *") : QString());
}
QString descriptionOf(Session* s) { return QString::fromStdString(s->doc().info.description); }

} // namespace

void PrintOptions::load()
{
    QSettings st;
    st.beginGroup(QStringLiteral("print"));
    printer = st.value(QStringLiteral("printer"), printer).toString();
    copies = st.value(QStringLiteral("copies"), copies).toInt();
    orientation = st.value(QStringLiteral("landscape"), false).toBool() ? QPageLayout::Landscape : QPageLayout::Portrait;
    paper = st.value(QStringLiteral("paper"), paper).toString();
    settings.center = st.value(QStringLiteral("center"), true).toBool();
    settings.top = st.value(QStringLiteral("top"), 0.0).toDouble();
    settings.left = st.value(QStringLiteral("left"), 0.0).toDouble();
    settings.scale = st.value(QStringLiteral("scale"), 100.0).toDouble();
    settings.scaleToFit = st.value(QStringLiteral("scaleToFit"), false).toBool();
    settings.marks.cornerCrop = st.value(QStringLiteral("cornerCrop"), false).toBool();
    settings.marks.centerCrop = st.value(QStringLiteral("centerCrop"), false).toBool();
    settings.marks.registration = st.value(QStringLiteral("registration"), false).toBool();
    settings.marks.bleed = st.value(QStringLiteral("bleed"), 0.0).toDouble();
    settings.border = std::clamp(st.value(QStringLiteral("border"), 0.0).toDouble(), 0.0, img::kMaxPrintBorder);
    background = QColor(st.value(QStringLiteral("background"), QStringLiteral("#ffffff")).toString());
    if (!background.isValid()) background = Qt::white;
    labels = st.value(QStringLiteral("labels"), false).toBool();
    description = st.value(QStringLiteral("description"), false).toBool();
    colors = static_cast<PrintColors>(std::clamp(st.value(QStringLiteral("colors"), 0).toInt(), 0, 3));
    profile = st.value(QStringLiteral("profile"), profile).toString();
    if (profile.trimmed().isEmpty()) profile = PrintOptions().profile;
    intent = static_cast<img::RenderingIntent>(std::clamp(st.value(QStringLiteral("intent"), static_cast<int>(intent)).toInt(), 0, 3));
    blackPoint = st.value(QStringLiteral("blackPoint"), blackPoint).toBool();
    emulsionDown = st.value(QStringLiteral("emulsionDown"), false).toBool();
    negative = st.value(QStringLiteral("negative"), false).toBool();
}

void PrintOptions::save() const
{
    QSettings st;
    st.beginGroup(QStringLiteral("print"));
    st.setValue(QStringLiteral("printer"), printer);
    st.setValue(QStringLiteral("copies"), copies);
    st.setValue(QStringLiteral("landscape"), orientation == QPageLayout::Landscape);
    st.setValue(QStringLiteral("paper"), paper);
    st.setValue(QStringLiteral("center"), settings.center);
    st.setValue(QStringLiteral("top"), settings.top);
    st.setValue(QStringLiteral("left"), settings.left);
    st.setValue(QStringLiteral("scale"), settings.scale);
    st.setValue(QStringLiteral("scaleToFit"), settings.scaleToFit);
    st.setValue(QStringLiteral("cornerCrop"), settings.marks.cornerCrop);
    st.setValue(QStringLiteral("centerCrop"), settings.marks.centerCrop);
    st.setValue(QStringLiteral("registration"), settings.marks.registration);
    st.setValue(QStringLiteral("bleed"), settings.marks.bleed);
    st.setValue(QStringLiteral("border"), settings.border);
    st.setValue(QStringLiteral("background"), background.name());
    st.setValue(QStringLiteral("labels"), labels);
    st.setValue(QStringLiteral("description"), description);
    st.setValue(QStringLiteral("colors"), static_cast<int>(colors));
    st.setValue(QStringLiteral("profile"), profile);
    st.setValue(QStringLiteral("intent"), static_cast<int>(intent));
    st.setValue(QStringLiteral("blackPoint"), blackPoint);
    st.setValue(QStringLiteral("emulsionDown"), emulsionDown);
    st.setValue(QStringLiteral("negative"), negative);
}

void paintPrintPage(QPainter& p, const QSizeF& paper, const QImage& source, const img::PrintLayout& layout, const PrintOptions& o,
                    const QString& label, const QString& description)
{
    p.save();
    p.fillRect(QRectF(QPointF(0, 0), paper), o.background);
    if (o.emulsionDown) { // Emulsion vers le bas : la feuille en miroir, de gauche à droite
        p.translate(paper.width(), 0);
        p.scale(-1, 1);
    }
    QImage image = source;
    if (o.negative) { // Négatif : chaque couche s'inverse, encres comprises
        if (image.hasAlphaChannel()) image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        if (image.format() == QImage::Format_CMYK8888) {
            for (int y = 0; y < image.height(); ++y)
                for (uchar *v = image.scanLine(y), *end = v + image.width() * 4; v < end; ++v) *v = static_cast<uchar>(255 - *v);
        } else
#endif
            image.invertPixels(QImage::InvertRgb);
    }
    const img::PrintRect& r = layout.image;
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(QRectF(r.x, r.y, r.w, r.h), image);
    if (o.settings.border > 0) { // Contour noir centré sur le bord de l'image, sous les repères (PhotoCraft #14147)
        QPen frame(Qt::black, o.settings.border);
        frame.setJoinStyle(Qt::MiterJoin);
        p.setPen(frame);
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(r.x, r.y, r.w, r.h));
    }
    QPen pen(Qt::black);
    pen.setWidthF(0.3);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    for (const img::PrintSegment& s : img::printMarkSegments(o.settings.marks, r)) p.drawLine(QPointF(s.x0, s.y0), QPointF(s.x1, s.y1));
    for (const auto& c : img::registrationCenters(o.settings.marks, r)) p.drawEllipse(QPointF(c[0], c[1]), 5.0, 5.0);
    if (const auto stars = img::registrationStars(o.settings.marks, r); !stars.empty()) {
        QPainterPath path;
        for (const auto& w : stars) path.addPolygon(QPolygonF{{w[0][0], w[0][1]}, {w[1][0], w[1][1]}, {w[2][0], w[2][1]}, {w[3][0], w[3][1]}, {w[0][0], w[0][1]}});
        p.fillPath(path, Qt::black);
    }
    QFont font(QStringLiteral("Helvetica"));
    font.setPixelSize(8);
    p.setFont(font);
    const double pad = o.settings.marks.any() ? 30 : 6;
    if (o.labels && !label.isEmpty()) p.drawText(QPointF(r.x, r.y - pad), label); // Etiquettes : au-dessus de l'image
    if (o.description && !description.isEmpty()) // Description (Fichier › Informations) : sous l'image
        p.drawText(QRectF(r.x, r.y + r.h + pad, std::max(r.w, 200.0), 200), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, description);
    p.restore();
}

namespace {

// Les traits d'une couleur, en points
void addStroke(std::vector<img::PdfPath>& out, const QPainterPath& path, const img::PdfColor& color, double width)
{
    const size_t before = out.size();
    addPdfPath(out, path, {});
    if (out.size() == before) return;
    img::PdfPath& p = out.back();
    p.fill.reset();
    if (path.elementCount() == 2) p.elements.pop_back(); // un segment ne se referme pas
    img::PdfStroke s;
    s.color = color;
    s.width = width;
    s.cap = 2; // carré, comme le crayon de Qt
    p.stroke = s;
}

// Un texte de 8 points : ses contours, et des morceaux invisibles pour le sélectionner. at : début de la ligne de base de la
// première ligne ; width : largeur où le texte se replie (0 : une seule ligne)
void addText(img::PdfVectorLayer& out, const QString& text, QPointF at, double width, const img::PdfColor& color)
{
    constexpr double kUnit = 0.05; // mise en page à 160 pixels, pour des avances et des contours exacts
    QFont font(QStringLiteral("Helvetica"));
    font.setPixelSize(static_cast<int>(8 / kUnit));
    font.setHintingPreference(QFont::PreferNoHinting);
    int number = out.selection.empty() ? 0 : out.selection.back().line + 1;
    double y = 0;
    bool first = true;
    for (const QString& paragraph : text.split(QRegularExpression(QStringLiteral("\r\n|\r|\n")))) {
        QTextLayout layout(paragraph, font);
        QTextOption option;
        option.setWrapMode(width > 0 ? QTextOption::WrapAtWordBoundaryOrAnywhere : QTextOption::NoWrap);
        layout.setTextOption(option);
        layout.beginLayout();
        for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
            line.setLineWidth(width > 0 ? width / kUnit : 1e6);
            if (first) y = -line.ascent();
            first = false;
            line.setPosition({0, y});
            y += line.height();
        }
        layout.endLayout();
        const QTransform m = QTransform::fromTranslate(at.x(), at.y()).scale(kUnit, kUnit);
        for (const QGlyphRun& run : layout.glyphRuns()) {
            const auto glyphs = run.glyphIndexes();
            const auto places = run.positions();
            for (qsizetype i = 0; i < glyphs.size(); ++i) {
                QPainterPath glyph = run.rawFont().pathForGlyph(glyphs[i]);
                glyph.setFillRule(Qt::WindingFill);
                addPdfPath(out.paths, m.map(glyph.translated(places[i])), color);
            }
        }
        QTextBoundaryFinder cut(QTextBoundaryFinder::Grapheme, paragraph);
        for (int n = 0; n < layout.lineCount(); ++n, ++number) {
            const QTextLine line = layout.lineAt(n);
            const double height = (line.ascent() + line.descent()) * kUnit / 1.25;
            for (int i = line.textStart(), end = i + line.textLength(); i < end;) {
                cut.setPosition(i);
                int next = static_cast<int>(cut.toNextBoundary());
                if (next <= i || next > end) next = end;
                const double a = line.cursorToX(i), b = line.cursorToX(next);
                const std::u32string piece = paragraph.mid(i, next - i).toStdU32String();
                const QPointF origin = m.map(QPointF(std::min(a, b), line.y() + line.ascent()));
                out.selection.push_back({piece, {std::abs(b - a) * kUnit / static_cast<double>(piece.size()) * 2, 0, 0, -height, origin.x(), origin.y()}, number});
                i = next;
            }
        }
    }
    // La police invisible n'a que 255 caractères : au-delà, le texte n'est que des contours
    std::set<char32_t> used;
    for (const img::PdfSelection& s : out.selection) used.insert(s.text.begin(), s.text.end());
    if (used.size() > img::PdfSelectionFont::kMaxChars) out.selection.clear();
}

// La feuille d'un fichier PDF : la même que paintPrintPage, avec l'image dans ses couches et son profil, et les tons directs
img::PdfImagePage pdfSheet(img::PaperImage image, std::vector<img::PdfPlate> plates, const QSizeF& paper, const img::PrintLayout& layout, const PrintOptions& o, bool converted, const QString& label,
                           const QString& description)
{
    const img::PrintRect& r = layout.image;
    img::PdfSheet sheet;
    sheet.width = paper.width();
    sheet.height = paper.height();
    sheet.image = {r.x, r.y, r.w, r.h};
    sheet.mirror = o.emulsionDown;
    if (o.background != QColor(Qt::white)) sheet.background = pageColor(o.background, image, o, converted);
    const img::PdfColor black = image.channels == 4 ? img::PdfColor{0, 0, 0, 1} : img::PdfColor(static_cast<size_t>(image.channels), 0.0);
    if (o.negative)
        for (uint8_t& v : image.px) v = static_cast<uint8_t>(255 - v);
    if (o.negative)
        for (img::PdfPlate& plate : plates)
            for (uint8_t& v : plate.px) v = static_cast<uint8_t>(255 - v);
    img::PdfVectorLayer v;
    if (o.settings.border > 0) {
        QPainterPath frame;
        frame.addRect(QRectF(r.x, r.y, r.w, r.h));
        addStroke(v.paths, frame, black, o.settings.border);
    }
    for (const img::PrintSegment& s : img::printMarkSegments(o.settings.marks, r)) {
        QPainterPath line(QPointF(s.x0, s.y0));
        line.lineTo(s.x1, s.y1);
        addStroke(v.paths, line, black, 0.3);
    }
    for (const auto& c : img::registrationCenters(o.settings.marks, r)) {
        QPainterPath circle;
        circle.addEllipse(QPointF(c[0], c[1]), 5.0, 5.0);
        addStroke(v.paths, circle, black, 0.3);
    }
    for (const auto& w : img::registrationStars(o.settings.marks, r)) {
        QPainterPath star;
        star.addPolygon(QPolygonF{{w[0][0], w[0][1]}, {w[1][0], w[1][1]}, {w[2][0], w[2][1]}, {w[3][0], w[3][1]}});
        addPdfPath(v.paths, star, black);
    }
    const double pad = o.settings.marks.any() ? 30 : 6;
    if (o.labels && !label.isEmpty()) addText(v, label, {r.x, r.y - pad}, 0, black);
    if (o.description && !description.isEmpty()) addText(v, description, {r.x, r.y + r.h + pad + 8}, std::max(r.w, 200.0), black);
    img::PdfImagePage page = pdfPageOf(std::move(image), 72);
    page.sheet = sheet;
    page.plates = std::move(plates);
    if (!v.paths.empty()) page.vectors.push_back(std::move(v));
    return page;
}

bool printToPdf(Session* session, const PrintOptions& o, const QString& path, QString& error)
{
    const img::Document& doc = session->doc();
    const img::Rect area = printedRect(session, o.selectionOnly);
    const QSizeF paper = paperPoints(o);
    const auto layout = img::printLayout(area.w, area.h, doc.resolution, paper.width(), paper.height(), o.settings);
    if (!layout) {
        error = QObject::tr("Le fond perdu ne laisse aucune image dans la zone de coupe.");
        return false;
    }
    img::PaperImage image = printedImage(doc, area, o, error);
    if (image.empty()) return false;
    const PrintColors colors = o.colorsFor(doc.color.format.mode);
    // Les encres du document, comme Enregistrer sous en PDF (PhotoCraft ne les imprime pas)
    std::vector<img::PdfPlate> spots = img::pdfPlates(doc, area);
    std::string xmp;
    std::vector<img::PdfImagePage> pages;
    if (colors == PrintColors::Separations) {
        const QString inks[] = {QObject::tr("Cyan"), QObject::tr("Magenta"), QObject::tr("Jaune"), QObject::tr("Noir")};
        for (size_t k = 0; k < 4; ++k) {
            pages.push_back(pdfSheet(plateOf(image, k), {}, paper, *layout, plateOptions(o), false, labelOf(session), descriptionOf(session)));
            pages.back().label = inks[k].toStdString();
        }
        for (const img::PdfPlate& spot : spots) { // chaque ton direct a sa plaque, à la suite
            img::PaperImage plate;
            plate.width = area.w;
            plate.height = area.h;
            plate.channels = 1;
            plate.px = spot.px;
            for (uint8_t& v : plate.px) v = static_cast<uint8_t>(255 - v);
            pages.push_back(pdfSheet(std::move(plate), {}, paper, *layout, plateOptions(o), false, labelOf(session), descriptionOf(session)));
            pages.back().label = spot.name;
        }
    } else {
        xmp = img::xmpWithPlates({}, spots);
        const bool only = doc.color.format.mode == img::ColorMode::Multichannel && !spots.empty(); // l'image n'est que ses encres
        pages.push_back(pdfSheet(std::move(image), std::move(spots), paper, *layout, o, colors == PrintColors::Application, labelOf(session), descriptionOf(session)));
        if (only) pages.back().px.clear();
    }
    const QByteArray bytes = QByteArray::fromStdString(img::documentPdf(pages, xmp, session->title().toStdString()));
    if (bytes.isEmpty()) {
        error = QObject::tr("Le PDF n'a pas pu être écrit.");
        return false;
    }
    return documentio::writeBytes(path, bytes, error);
}

} // namespace

bool printOnDevice(QPrinter& printer, Session* session, const PrintOptions& o, QString* error)
{
    const img::Document& doc = session->doc();
    const img::Rect area = printedRect(session, o.selectionOnly);
    const QSizeF paper = paperPoints(o);
    const auto layout = img::printLayout(area.w, area.h, doc.resolution, paper.width(), paper.height(), o.settings, printableArea(o));
    const auto fail = [&](const QString& why) {
        if (error) *error = why;
        return false;
    };
    if (!layout) return fail(QObject::tr("Le fond perdu ne laisse aucune image dans la zone de coupe."));
    QString why;
    img::PaperImage image = printedImage(doc, area, o, why);
    if (image.empty()) return fail(why);
    const PrintColors colors = o.colorsFor(doc.color.format.mode);
    PrintOptions page = colors == PrintColors::Separations ? plateOptions(o) : o;
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    constexpr bool kInks = false; // ces moteurs d'impression prennent du RVB
#else
    constexpr bool kInks = QT_VERSION >= QT_VERSION_CHECK(6, 8, 0);
#endif
    if (colors == PrintColors::Application) {
        if (image.channels == 4 && !kInks) return fail(QObject::tr("Ce profil d'imprimante est en CMJN ; l'imprimante reçoit ici du RVB. Choisissez le profil RVB de l'imprimante, ou imprimez dans un fichier PDF."));
        // Qt envoie le Fond tel quel : sa couleur est convertie comme l'image
        if (page.background != QColor(Qt::white)) {
            const img::PdfColor c = pageColor(page.background, image, o, true);
            const auto f = [&c](size_t i) { return static_cast<float>(c[i]); };
            page.background = c.size() == 4 ? QColor::fromCmykF(f(0), f(1), f(2), f(3)) : c.size() == 1 ? QColor::fromRgbF(f(0), f(0), f(0)) : QColor::fromRgbF(f(0), f(1), f(2));
        }
    } else if (colors == PrintColors::Printer ? image.profile != nullptr || image.channels == 4 : image.channels == 4 && !kInks) {
        // Qt n'envoie pas de profil : un pilote prend le RVB pour du sRVB
        const auto t = img::ColorTransform::make(img::paperSource(doc.color), img::IccProfile::builtin("srgb"));
        if (t) image = img::paperImage(doc, area, t);
    }
    printer.setDocName(session->title());
    printer.setCopyCount(o.copies);
    printer.setFullPage(true);
    printer.setPageLayout(QPageLayout(pageSize(o.paper), o.orientation, QMarginsF()));
    QPainter p;
    if (!p.begin(&printer)) return fail(QObject::tr("L'imprimante « %1 » n'est pas disponible.").arg(o.printer));
    p.setRenderHint(QPainter::LosslessImageRendering); // sinon Qt envoie l'image en JPEG et change ses valeurs
    // Coordonnées en points : la feuille entière, origine en haut à gauche
    const QRectF full = printer.paperRect(QPrinter::DevicePixel);
    p.scale(full.width() / paper.width(), full.height() / paper.height());
    const size_t sheets = colors == PrintColors::Separations ? 4 : 1;
    for (size_t k = 0; k < sheets; ++k) {
        if (k > 0 && !printer.newPage()) return fail(QObject::tr("L'imprimante « %1 » n'est pas disponible.").arg(o.printer));
        paintPrintPage(p, paper, deviceImage(sheets == 4 ? plateOf(image, k) : image), *layout, page, labelOf(session), descriptionOf(session));
    }
    p.end();
    return true;
}

QString printInkNote(const img::Document& doc, const PrintOptions& o)
{
    const std::vector<img::PdfPlate> inks = img::pdfPlates(doc, {0, 0, 1, 1}); // les noms seuls
    if (inks.empty()) return {};
    QStringList names;
    for (const img::PdfPlate& p : inks) names << QString::fromStdString(p.name);
    const QString all = names.join(QStringLiteral(", "));
    if (o.printer == QLatin1String(kPdfPrinter)) {
        if (o.colorsFor(doc.color.format.mode) == PrintColors::Separations) return QObject::tr("Chaque ton direct a sa page, après les encres du document : %1.").arg(all);
        return pdfInkWarnings(inks).join(QLatin1Char('\n'));
    }
    if (doc.color.format.mode == img::ColorMode::Multichannel) return QObject::tr("L'imprimante reçoit les couleurs de l'écran, pas les encres (%1). Un fichier PDF les garde.").arg(all);
    return QObject::tr("Les tons directs ne sont pas envoyés à l'imprimante (%1). Un fichier PDF les garde.").arg(all);
}

bool printDocument(QWidget* parent, Session* session, const PrintOptions& o, QString pdfPath, QString* error)
{
    if (o.printer == QLatin1String(kPdfPrinter)) {
        if (pdfPath.isEmpty()) {
            const QString dir = session->path().isEmpty() ? QDir::homePath() : QFileInfo(session->path()).path();
            pdfPath = QFileDialog::getSaveFileName(parent, QObject::tr("Enregistrer au format PDF"),
                                                   dir + QLatin1Char('/') + session->title() + QStringLiteral(".pdf"), QStringLiteral("PDF (*.pdf)"));
            if (pdfPath.isEmpty()) return false;
        }
        QString why;
        const bool ok = printToPdf(session, o, pdfPath, why);
        if (ok) filebands::exportNoticed(why);
        else if (error) *error = why;
        return ok;
    }
    QPrinter printer(QPrinter::HighResolution);
    if (!o.printer.isEmpty()) printer.setPrinterName(o.printer);
    return printOnDevice(printer, session, o, error);
}

PrintDialog::PrintDialog(QWidget* parent, Session* session) : QDialog(parent), session_(session)
{
    setWindowTitle(tr("Paramètres d'impression Photoshop"));
    PrintOptions o;
    o.load();
    auto* main = new QHBoxLayout(this);

    // Aperçu de la feuille
    auto* left = new QVBoxLayout;
    preview_ = new QLabel;
    preview_->setObjectName(QStringLiteral("printPreview"));
    preview_->setMinimumSize(320, 400);
    preview_->setAlignment(Qt::AlignCenter);
    left->addWidget(preview_, 1);
    warning_ = new QLabel;
    warning_->setObjectName(QStringLiteral("printWarning"));
    warning_->setWordWrap(true);
    left->addWidget(warning_);
    inkNote_ = new QLabel;
    inkNote_->setObjectName(QStringLiteral("printInkNote"));
    inkNote_->setWordWrap(true);
    left->addWidget(inkNote_);
    // Epreuve dans l'aperçu : quand Imagine gère les couleurs ; les deux autres cases complètent la première
    const auto proofBox = [&](QCheckBox*& box, const QString& text, const char* name) {
        box = new QCheckBox(text);
        box->setObjectName(QLatin1String(name));
        left->addWidget(box);
    };
    proofBox(match_, tr("Correspondance des couleurs"), "printMatch");
    proofBox(gamut_, tr("Couleurs non imprimables"), "printGamut");
    proofBox(paperWhite_, tr("Afficher le blanc du papier"), "printPaperWhite");
    match_->setChecked(true);
    main->addLayout(left, 1);

    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setMinimumWidth(400);
    auto* panel = new QWidget;
    auto* right = new QVBoxLayout(panel);
    scroll->setWidget(panel);

    auto* setup = new QGroupBox(tr("Configuration d'imprimante"));
    auto* setupForm = new QFormLayout(setup);
    printer_ = new QComboBox;
    printer_->setObjectName(QStringLiteral("printPrinter"));
    const QString defaultPrinter = QPrinterInfo::defaultPrinterName();
    for (const QString& name : QPrinterInfo::availablePrinterNames()) printer_->addItem(name, name);
    printer_->addItem(tr(kPdfPrinter), QString::fromLatin1(kPdfPrinter));
    const QString wanted = o.printer.isEmpty() ? defaultPrinter : o.printer;
    printer_->setCurrentIndex(std::max(0, printer_->findData(wanted)));
    setupForm->addRow(tr("Imprimante :"), printer_);
    copies_ = new QSpinBox;
    copies_->setObjectName(QStringLiteral("printCopies"));
    copies_->setRange(1, 999);
    copies_->setValue(o.copies);
    auto* settingsButton = new QPushButton(tr("Paramètres d'impression…"));
    auto* copiesRow = new QHBoxLayout;
    copiesRow->addWidget(copies_);
    copiesRow->addWidget(settingsButton);
    setupForm->addRow(tr("Copies :"), copiesRow);
    paper_ = new QComboBox;
    paper_->setObjectName(QStringLiteral("printPaper"));
    for (QPageSize::PageSizeId id : kPapers) paper_->addItem(QPageSize::name(id), QPageSize::key(id));
    for (const OtherPaper& p : kOtherPapers) paper_->addItem(tr(p.name), QString::fromLatin1(p.key));
    paper_->addItem(tr("Personnalisé"), QStringLiteral("custom"));
    setupForm->addRow(tr("Format du papier :"), paper_);
    setupForm_ = setupForm;
    for (QDoubleSpinBox** side : {&paperWidth_, &paperHeight_}) {
        *side = new QDoubleSpinBox;
        (*side)->setDecimals(2);
        (*side)->setKeyboardTracking(false);
    }
    paperWidth_->setObjectName(QStringLiteral("printPaperWidth"));
    paperHeight_->setObjectName(QStringLiteral("printPaperHeight"));
    setupForm->addRow(tr("Largeur du papier :"), paperWidth_);
    setupForm->addRow(tr("Hauteur du papier :"), paperHeight_);
    setPaper(o.paper);
    portrait_ = new QRadioButton(tr("Portrait"));
    landscape_ = new QRadioButton(tr("Paysage"));
    landscape_->setObjectName(QStringLiteral("printLandscape"));
    (o.orientation == QPageLayout::Landscape ? landscape_ : portrait_)->setChecked(true);
    auto* orient = new QHBoxLayout;
    orient->addWidget(portrait_);
    orient->addWidget(landscape_);
    setupForm->addRow(tr("Mise en page :"), orient);
    right->addWidget(setup);

    auto* color = new QGroupBox(tr("Gestion des couleurs"));
    colorForm_ = new QFormLayout(color);
    const img::ColorMode mode = session->doc().color.format.mode;
    colorNote_ = new QLabel;
    colorNote_->setObjectName(QStringLiteral("printColorNote"));
    colorNote_->setWordWrap(true);
    colorForm_->addRow(colorNote_);
    const img::IccProfilePtr own = img::embeddedProfile(session->doc().color);
    documentProfile_ = new QLabel(own ? QString::fromStdString(own->description()) : mode == img::ColorMode::Lab ? colorui::modeName(mode) : tr("%1 sans profil").arg(colorui::modeName(mode)));
    documentProfile_->setObjectName(QStringLiteral("printDocumentProfile"));
    colorForm_->addRow(tr("Profil du document :"), documentProfile_);
    handling_ = new QComboBox;
    handling_->setObjectName(QStringLiteral("printColors"));
    handling_->addItems({tr("L'imprimante gère les couleurs"), tr("Imagine gère les couleurs"), tr("Séparations"), tr("Pas de gestion des couleurs")});
    if (auto* model = qobject_cast<QStandardItemModel*>(handling_->model())) model->item(static_cast<int>(PrintColors::Separations))->setEnabled(mode == img::ColorMode::Cmyk);
    handling_->setCurrentIndex(static_cast<int>(o.colorsFor(mode)));
    colorForm_->addRow(tr("Gestion des couleurs :"), handling_);
    // Les profils intégrés de PhotoCraft, puis les profils de sortie installés ; un profil retenu qui manque reste dans la liste
    profile_ = new QComboBox;
    profile_->setObjectName(QStringLiteral("printProfile"));
    const std::vector<std::string> builtins{"coated-cmyk", "srgb", "adobe-rgb-compat", "display-p3", "gray-gamma-2.2"};
    colorui::addProfiles(profile_, builtins, [](const colorui::InstalledProfile& p) { return p.output; });
    if (profile_->findData(o.profile) < 0) profile_->addItem(QFileInfo(o.profile).completeBaseName(), o.profile);
    if (profile_->count() > static_cast<int>(builtins.size())) profile_->insertSeparator(static_cast<int>(builtins.size()));
    profile_->setCurrentIndex(profile_->findData(o.profile));
    profile_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    profile_->setMinimumContentsLength(28);
    colorForm_->addRow(tr("Profil de l'imprimante :"), profile_);
    intent_ = new QComboBox;
    intent_->setObjectName(QStringLiteral("printIntent"));
    intent_->addItems({tr("Perception"), tr("Saturation"), tr("Colorimétrie relative"), tr("Colorimétrie absolue")});
    intent_->setCurrentIndex(static_cast<int>(std::ranges::find(kIntents, o.intent) - std::begin(kIntents)));
    colorForm_->addRow(tr("Mode de rendu :"), intent_);
    blackPoint_ = new QCheckBox(tr("Compensation du point noir"));
    blackPoint_->setObjectName(QStringLiteral("printBlackPoint"));
    blackPointKept_ = o.blackPoint;
    colorForm_->addRow(blackPoint_);
    right->addWidget(color);

    auto* pos = new QGroupBox(tr("Position et taille"));
    auto* posLayout = new QVBoxLayout(pos);
    auto* posRow = new QHBoxLayout;
    center_ = new QCheckBox(tr("Centrer"));
    center_->setObjectName(QStringLiteral("printCenter"));
    center_->setChecked(o.settings.center);
    const auto cmSpin = [](const QString& name, double lo, double hi) {
        auto* s = new QDoubleSpinBox;
        s->setObjectName(name);
        s->setRange(lo, hi);
        s->setDecimals(2);
        s->setKeyboardTracking(false);
        return s;
    };
    units_ = new QComboBox;
    units_->setObjectName(QStringLiteral("printUnits"));
    for (const LengthUnit& u : kUnits) units_->addItem(tr(u.name), QString::fromLatin1(u.key));
    units_->setCurrentIndex(std::max(0, units_->findData(QSettings().value(QStringLiteral("print/units"), QStringLiteral("cm")))));
    top_ = cmSpin(QStringLiteral("printTop"), -100000, 100000);
    left_ = cmSpin(QStringLiteral("printLeft"), -100000, 100000);
    topInches_ = o.settings.top;
    leftInches_ = o.settings.left;
    posRow->addWidget(center_);
    posRow->addWidget(new QLabel(tr("Haut :")));
    posRow->addWidget(top_);
    posRow->addWidget(new QLabel(tr("Gauche :")));
    posRow->addWidget(left_);
    posLayout->addWidget(new QLabel(tr("Position")));
    posLayout->addLayout(posRow);
    posLayout->addWidget(new QLabel(tr("Taille d'impression mise à l'échelle")));
    fit_ = new QCheckBox(tr("Mise à l'échelle du support"));
    fit_->setObjectName(QStringLiteral("printFit"));
    fit_->setChecked(o.settings.scaleToFit);
    posLayout->addWidget(fit_);
    auto* sizeForm = new QFormLayout;
    scale_ = new QDoubleSpinBox;
    scale_->setObjectName(QStringLiteral("printScale"));
    scale_->setRange(0.01, 1500); // PhotoCraft #14135
    scale_->setDecimals(2);
    scale_->setSuffix(QStringLiteral(" %"));
    scale_->setKeyboardTracking(false);
    scale_->setValue(o.settings.scale);
    height_ = cmSpin(QStringLiteral("printHeight"), 0, 10000000);
    width_ = cmSpin(QStringLiteral("printWidth"), 0, 10000000);
    sizeForm->addRow(tr("Echelle :"), scale_);
    sizeForm->addRow(tr("Hauteur :"), height_);
    sizeForm->addRow(tr("Largeur :"), width_);
    sizeForm->addRow(tr("Unités :"), units_);
    unitChanged();
    resolution_ = new QLabel;
    resolution_->setObjectName(QStringLiteral("printResolution"));
    sizeForm->addRow(tr("Résolution d'impression :"), resolution_);
    posLayout->addLayout(sizeForm);
    selection_ = new QCheckBox(tr("Imprimer la zone sélectionnée"));
    selection_->setObjectName(QStringLiteral("printSelection"));
    selection_->setEnabled(session->doc().hasSelection());
    posLayout->addWidget(selection_);
    right->addWidget(pos);

    auto* marks = new QGroupBox(tr("Repères d'impression"));
    auto* marksLayout = new QGridLayout(marks);
    const auto check = [](const QString& text, const QString& name, bool on) {
        auto* c = new QCheckBox(text);
        c->setObjectName(name);
        c->setChecked(on);
        return c;
    };
    cornerCrop_ = check(tr("Repères de coupe aux angles"), QStringLiteral("printCornerCrop"), o.settings.marks.cornerCrop);
    centerCrop_ = check(tr("Repères de coupe au centre"), QStringLiteral("printCenterCrop"), o.settings.marks.centerCrop);
    registration_ = check(tr("Repères de montage"), QStringLiteral("printRegistration"), o.settings.marks.registration);
    // Description : le texte de Fichier › Informations. Celui de Modifier… reste dans cette boîte jusqu'à Imprimer ou Terminé
    pendingDescription_ = descriptionOf(session);
    description_ = check(tr("Description"), QStringLiteral("printDescription"), o.description);
    description_->setEnabled(!pendingDescription_.isEmpty());
    auto* editDescription = new QPushButton(tr("Modifier…"));
    editDescription->setObjectName(QStringLiteral("printEditDescription"));
    connect(editDescription, &QPushButton::clicked, this, [this] {
        bool ok = false;
        const QString text = QInputDialog::getMultiLineText(this, tr("Modifier la description"), tr("Description :"), pendingDescription_, &ok);
        if (!ok) return;
        pendingDescription_ = text;
        description_->setEnabled(!text.isEmpty());
        updatePreview();
    });
    labels_ = check(tr("Etiquettes"), QStringLiteral("printLabels"), o.labels);
    marksLayout->addWidget(cornerCrop_, 0, 0);
    marksLayout->addWidget(description_, 0, 1);
    marksLayout->addWidget(editDescription, 0, 2);
    marksLayout->addWidget(centerCrop_, 1, 0);
    marksLayout->addWidget(labels_, 1, 1);
    marksLayout->addWidget(registration_, 2, 0);
    right->addWidget(marks);

    auto* functions = new QGroupBox(tr("Fonctions"));
    auto* fnLayout = new QGridLayout(functions);
    emulsion_ = check(tr("Emulsion vers le bas"), QStringLiteral("printEmulsion"), o.emulsionDown);
    negative_ = check(tr("Négatif"), QStringLiteral("printNegative"), o.negative);
    fnLayout->addWidget(emulsion_, 0, 0);
    fnLayout->addWidget(negative_, 0, 1);
    auto* background = new QPushButton(tr("Fond…"));
    background->setObjectName(QStringLiteral("printBackground"));
    background_ = o.background;
    auto* border = new QPushButton(tr("Contour…"));
    border->setObjectName(QStringLiteral("printBorder"));
    border_ = o.settings.border;
    auto* bleed = new QPushButton(tr("Fond perdu…"));
    bleed->setObjectName(QStringLiteral("printBleed"));
    bleed_ = o.settings.marks.bleed;
    fnLayout->addWidget(background, 1, 0);
    fnLayout->addWidget(border, 1, 1);
    fnLayout->addWidget(bleed, 1, 2);
    right->addWidget(functions);

    auto* postscript = new QGroupBox(tr("Options PostScript"));
    auto* psLayout = new QVBoxLayout(postscript);
    for (const QString& t : {tr("Mire d'étalonnage"), tr("Interpolation"), tr("Inclure les données vectorielles")}) {
        auto* c = new QCheckBox(t);
        c->setEnabled(false);
        psLayout->addWidget(c);
    }
    right->addWidget(postscript);
    right->addStretch();
    auto* side = new QVBoxLayout;
    side->addWidget(scroll, 1);
    // Boutons dans l'ordre de Photoshop : Annuler, Terminé, Imprimer
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    auto* cancel = new QPushButton(tr("Annuler"));
    auto* doneButton = new QPushButton(tr("Terminé"));
    doneButton->setObjectName(QStringLiteral("printDone"));
    auto* print = new QPushButton(tr("Imprimer"));
    print->setDefault(true);
    for (QPushButton* b : {cancel, doneButton, print}) buttons->addWidget(b);
    side->addLayout(buttons);
    main->addLayout(side);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setMinimumWidth(panel->sizeHint().width() + 24);
    resize(1000, 720);

    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(print, &QPushButton::clicked, this, &QDialog::accept);
    connect(doneButton, &QPushButton::clicked, this, [this] { // Terminé : garde les réglages sans imprimer
        options().save();
        done(2);
    });
    connect(settingsButton, &QPushButton::clicked, this, [this] {
        // La boîte de mise en page du système : format et orientation
        QPrinter printer;
        if (printer_->currentData().toString() != QLatin1String(kPdfPrinter)) printer.setPrinterName(printer_->currentData().toString());
        printer.setPageLayout(QPageLayout(pageSize(paperChoice()),
                                          landscape_->isChecked() ? QPageLayout::Landscape : QPageLayout::Portrait, QMarginsF()));
        QPageSetupDialog dlg(&printer, this);
        if (dlg.exec() != QDialog::Accepted) return;
        const QPageLayout l = printer.pageLayout();
        setPaper(paperKey(l.pageSize().size(QPageSize::Point)));
        showPaperSize();
        updatePreview();
        (l.orientation() == QPageLayout::Landscape ? landscape_ : portrait_)->setChecked(true);
    });
    connect(background, &QPushButton::clicked, this, [this] {
        const auto show = [this](const QColor& c) { // PhotoCraft #9886
            background_ = QColor(c.red(), c.green(), c.blue());
            updatePreview();
        };
        if (const QColor c = ColorPickerDialog::getColor(background_, this, tr("Couleur d'arrière-plan"), show); c.isValid()) show(c);
    });
    connect(border, &QPushButton::clicked, this, [this] {
        bool ok = false;
        const double mm = QInputDialog::getDouble(this, tr("Contour"), tr("Largeur (mm) :"), border_ / kCm * 10, 0, 3.5, 2, &ok); // 0,15 pouce au plus
        if (!ok) return;
        border_ = std::min(mm / 10 * kCm, img::kMaxPrintBorder);
        updatePreview();
    });
    connect(bleed, &QPushButton::clicked, this, [this] {
        bool ok = false;
        const double mm = QInputDialog::getDouble(this, tr("Fond perdu"), tr("Largeur (mm) :"), bleed_ / kCm * 10, 0, 76.2, 2, &ok); // 3 pouces au plus
        if (!ok) return;
        const double before = bleed_;
        const auto fits = [this](double widthMm) {
            bleed_ = widthMm / 10 * kCm;
            const PrintOptions o = options();
            const img::Rect area = printedRect(session_, o.selectionOnly);
            const QSizeF paper = paperPoints(o);
            return img::printLayout(area.w, area.h, session_->doc().resolution, paper.width(), paper.height(), o.settings, printableArea(o));
        };
        if (!fits(mm)) {
            // Refusé : l'alerte nomme la plus grande largeur acceptée, à deux décimales (PhotoCraft) ; le fond perdu reste
            QString message = tr("Ce fond perdu ne convient pas à la mise en page.");
            if (const auto none = fits(0)) {
                double hundredths = std::max(0.0, std::ceil(std::min(none->image.w, none->image.h) / 2 / kCm * 10 * 100) - 1);
                while (hundredths > 0 && !fits(hundredths / 100)) hundredths -= 1;
                message = hundredths <= 0 ? tr("Tout fond perdu ne laisse aucune image dans la zone de coupe à cette taille d'impression. Saisissez 0 mm pour n'en avoir aucun.")
                                          : tr("Un fond perdu aussi large ne laisse aucune image dans la zone de coupe. Choisissez une largeur de %1 mm au plus.")
                                                .arg(QLocale().toString(hundredths / 100, 'f', 2));
            }
            bleed_ = before;
            QMessageBox box(QMessageBox::Warning, tr("Fond perdu"), message, QMessageBox::Ok, this);
            box.setObjectName(QStringLiteral("bleedRefused"));
            box.exec();
            return;
        }
        updatePreview();
    });
    for (QCheckBox* c : {fit_, selection_, cornerCrop_, centerCrop_, registration_, labels_, description_, emulsion_, negative_})
        connect(c, &QCheckBox::toggled, this, &PrintDialog::updatePreview);
    connect(center_, &QCheckBox::toggled, this, &PrintDialog::positionChanged);
    for (QDoubleSpinBox* s : {top_, left_})
        connect(s, &QDoubleSpinBox::valueChanged, this, [this, s](double v) {
            if (syncing_) return;
            (s == top_ ? topInches_ : leftInches_) = v * unitPoints() / 72;
            updatePreview();
        });
    connect(units_, &QComboBox::currentIndexChanged, this, [this] {
        unitChanged();
        updatePreview();
    });
    connect(scale_, &QDoubleSpinBox::valueChanged, this, [this] { scaleEdited(0); });
    connect(height_, &QDoubleSpinBox::valueChanged, this, [this] { scaleEdited(1); });
    connect(width_, &QDoubleSpinBox::valueChanged, this, [this] { scaleEdited(2); });
    connect(paper_, &QComboBox::currentIndexChanged, this, [this] {
        // Personnalisé part du format montré jusque-là
        if (paper_->currentData().toString() != QLatin1String("custom")) customPaper_ = pageSize(paperChoice()).size(QPageSize::Point);
        showPaperSize();
        updatePreview();
    });
    for (QDoubleSpinBox* side : {paperWidth_, paperHeight_})
        connect(side, &QDoubleSpinBox::valueChanged, this, [this, side](double v) {
            if (syncing_) return;
            const double points = std::clamp(v * unitPoints(), kMinPaper, kMaxPaper);
            if (side == paperWidth_) customPaper_.setWidth(points);
            else customPaper_.setHeight(points);
            updatePreview();
        });
    connect(printer_, &QComboBox::currentIndexChanged, this, &PrintDialog::updatePreview);
    connect(portrait_, &QRadioButton::toggled, this, &PrintDialog::updatePreview);
    connect(handling_, &QComboBox::currentIndexChanged, this, &PrintDialog::colorsChanged);
    for (QComboBox* c : {profile_, intent_}) connect(c, &QComboBox::currentIndexChanged, this, &PrintDialog::updatePreview);
    for (QCheckBox* c : {gamut_, paperWhite_}) connect(c, &QCheckBox::toggled, this, &PrintDialog::updatePreview);
    connect(match_, &QCheckBox::toggled, this, &PrintDialog::colorsChanged);
    connect(blackPoint_, &QCheckBox::toggled, this, [this](bool on) {
        if (blackPoint_->isEnabled()) blackPointKept_ = on;
        updatePreview();
    });
    colorsChanged();
    positionChanged();
}

// Les réglages du profil ne servent que si Imagine gère les couleurs ; sans gestion des couleurs, ils disparaissent (PhotoCraft)
void PrintDialog::colorsChanged()
{
    const auto colors = static_cast<PrintColors>(handling_->currentIndex());
    const bool managed = colors == PrintColors::Application, shown = colors != PrintColors::None;
    colorNote_->setText(colors == PrintColors::Printer ? tr("Pensez à activer la gestion des couleurs de l'imprimante dans la boîte de dialogue des paramètres d'impression.")
                                                       : tr("Pensez à désactiver la gestion des couleurs de l'imprimante dans la boîte de dialogue des paramètres d'impression."));
    for (QWidget* row : std::initializer_list<QWidget*>{colorNote_, documentProfile_, profile_, intent_, blackPoint_}) colorForm_->setRowVisible(row, shown);
    profile_->setEnabled(managed);
    intent_->setEnabled(managed);
    {
        const QSignalBlocker quiet(blackPoint_);
        blackPoint_->setEnabled(managed);
        blackPoint_->setChecked(managed && blackPointKept_); // décochée sans changer le choix gardé
    }
    match_->setEnabled(managed);
    gamut_->setEnabled(managed && match_->isChecked());
    paperWhite_->setEnabled(managed && match_->isChecked());
    updatePreview();
}

PrintOptions PrintDialog::options() const
{
    PrintOptions o;
    o.printer = printer_->currentData().toString();
    o.copies = copies_->value();
    o.orientation = landscape_->isChecked() ? QPageLayout::Landscape : QPageLayout::Portrait;
    o.paper = paperChoice();
    o.settings.center = center_->isChecked();
    o.settings.top = topInches_;
    o.settings.left = leftInches_;
    o.settings.scale = scale_->value();
    o.settings.scaleToFit = fit_->isChecked();
    o.settings.marks = {cornerCrop_->isChecked(), centerCrop_->isChecked(), registration_->isChecked(), bleed_};
    o.settings.border = border_;
    o.background = background_;
    o.colors = static_cast<PrintColors>(handling_->currentIndex());
    o.profile = profile_->currentData().toString();
    o.intent = kIntents[static_cast<size_t>(std::clamp(intent_->currentIndex(), 0, 3))];
    o.blackPoint = blackPointKept_;
    o.labels = labels_->isChecked();
    o.description = description_->isChecked() && description_->isEnabled();
    o.emulsionDown = emulsion_->isChecked();
    o.negative = negative_->isChecked();
    o.selectionOnly = selection_->isChecked() && session_->doc().hasSelection();
    return o;
}

double PrintDialog::unitPoints() const { return kUnits[std::max(0, units_->currentIndex())].points; }

void PrintDialog::unitChanged()
{
    const LengthUnit& u = kUnits[std::max(0, units_->currentIndex())];
    syncing_ = true;
    for (QDoubleSpinBox* s : {top_, left_, height_, width_}) s->setSuffix(tr(u.suffix));
    top_->setValue(topInches_ * 72 / u.points);
    left_->setValue(leftInches_ * 72 / u.points);
    syncing_ = false;
    showPaperSize();
}

QString PrintDialog::paperChoice() const
{
    const QString key = paper_->currentData().toString();
    return key == QLatin1String("custom") ? customPaper(customPaper_) : key;
}

void PrintDialog::setPaper(const QString& key)
{
    customPaper_ = pageSize(key).definitionUnits() == QPageSize::Point ? pageSize(key).definitionSize() : pageSize(key).size(QPageSize::Point);
    paper_->setCurrentIndex(std::max(0, paper_->findData(key.startsWith(QLatin1String("custom:")) ? QStringLiteral("custom") : key)));
}

void PrintDialog::showPaperSize()
{
    const LengthUnit& u = kUnits[std::max(0, units_->currentIndex())];
    const bool was = std::exchange(syncing_, true);
    for (QDoubleSpinBox* side : {paperWidth_, paperHeight_}) {
        side->setSuffix(tr(u.suffix));
        side->setRange(std::ceil(kMinPaper / u.points * 100) / 100, std::floor(kMaxPaper / u.points * 100) / 100);
        side->setValue((side == paperWidth_ ? customPaper_.width() : customPaper_.height()) / u.points);
        setupForm_->setRowVisible(side, paper_->currentData().toString() == QLatin1String("custom"));
    }
    syncing_ = was;
}

void PrintDialog::positionChanged()
{
    top_->setEnabled(!center_->isChecked());
    left_->setEnabled(!center_->isChecked());
    updatePreview();
}

// Echelle, hauteur et largeur restent liées par la taille de l'image et sa résolution
void PrintDialog::scaleEdited(int which)
{
    if (syncing_) return;
    const img::Rect area = printedRect(session_, selection_->isChecked());
    const double res = std::max(session_->doc().resolution, 1.0);
    const double unit = unitPoints(), across = area.w / res * 72 / unit, down = area.h / res * 72 / unit;
    syncing_ = true;
    if (which == 1) scale_->setValue(height_->value() / down * 100);
    else if (which == 2) scale_->setValue(width_->value() / across * 100);
    syncing_ = false;
    updatePreview();
}

// L'aperçu montre l'image en couleurs de l'écran, ou l'épreuve de l'imprimante quand Imagine gère les couleurs
QImage PrintDialog::shownImage(const PrintOptions& o, QColor& paper) const
{
    QImage& kept = reduced_[o.selectionOnly ? 1 : 0]; // la boîte est modale : le document ne change pas sous elle
    if (kept.isNull()) {
        const img::Rect r = printedRect(session_, o.selectionOnly);
        QImage whole = session_->render().copy(r.x, r.y, r.w, r.h);
        constexpr int kSide = 1024;
        if (std::max(r.w, r.h) > kSide) whole = whole.scaled(kSide, kSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        kept = QImage(whole.size(), QImage::Format_RGBA8888_Premultiplied);
        kept.fill(Qt::white);
        QPainter(&kept).drawImage(0, 0, whole);
    }
    img::ViewColor view;
    if (o.colorsFor(session_->doc().color.format.mode) == PrintColors::Application && match_->isChecked()) {
        view.proof = true;
        view.setup.kind = img::ProofKind::Custom;
        view.setup.profile = o.profile.toStdString();
        view.setup.intent = o.intent;
        view.setup.blackPoint = o.blackPoint;
        view.setup.paper = paperWhite_->isChecked();
        view.gamutWarning = gamut_->isChecked();
    }
    QImage image = kept;
    if (const img::DisplayFilter f = img::displayFilter(session_->doc().color, view)) f(image.bits(), image.width(), image.height(), image.bytesPerLine());
    if (view.setup.paper && paper == QColor(Qt::white)) { // le blanc du papier, sur toute la feuille
        img::ViewColor sheet = view;
        sheet.gamutWarning = false;
        QImage one(1, 1, QImage::Format_RGBA8888_Premultiplied);
        one.fill(Qt::white);
        if (const img::DisplayFilter f = img::displayFilter(session_->doc().color, sheet)) f(one.bits(), 1, 1, one.bytesPerLine());
        paper = one.pixelColor(0, 0);
    }
    return image;
}

QImage PrintDialog::pagePreview() const
{
    PrintOptions o = options();
    const img::Rect area = printedRect(session_, o.selectionOnly);
    const QSizeF paper = paperPoints(o);
    const auto layout = img::printLayout(area.w, area.h, session_->doc().resolution, paper.width(), paper.height(), o.settings, printableArea(o));
    const double k = std::min(300 / paper.width(), 380 / paper.height());
    QImage page(QSize(int(paper.width() * k), int(paper.height() * k)), QImage::Format_ARGB32_Premultiplied);
    page.fill(Qt::white);
    if (layout) {
        QPainter p(&page);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(k, k);
        const QImage image = shownImage(o, o.background);
        paintPrintPage(p, paper, image, *layout, o, labelOf(session_), pendingDescription_);
    }
    return page;
}

void PrintDialog::updatePreview()
{
    const PrintOptions o = options();
    const img::Rect area = printedRect(session_, o.selectionOnly);
    const QSizeF paper = paperPoints(o);
    const auto layout = img::printLayout(area.w, area.h, session_->doc().resolution, paper.width(), paper.height(), o.settings, printableArea(o));
    scale_->setEnabled(!fit_->isChecked());
    height_->setEnabled(!fit_->isChecked());
    width_->setEnabled(!fit_->isChecked());
    if (layout) {
        const double unit = unitPoints();
        syncing_ = true;
        if (fit_->isChecked()) scale_->setValue(layout->scale * 100);
        height_->setValue(layout->image.h / unit);
        width_->setValue(layout->image.w / unit);
        if (center_->isChecked()) {
            topInches_ = layout->image.y / 72;
            leftInches_ = layout->image.x / 72;
            top_->setValue(layout->image.y / unit);
            left_->setValue(layout->image.x / unit);
        }
        syncing_ = false;
        resolution_->setText(tr("%1 ppp").arg(std::lround(session_->doc().resolution / layout->scale)));
    }
    // Comme Photoshop : avertir quand l'image sort de la zone imprimable
    const bool outside = layout && (layout->image.x < 0 || layout->image.y < 0 || layout->image.x + layout->image.w > paper.width() + 0.01 ||
                                    layout->image.y + layout->image.h > paper.height() + 0.01);
    warning_->setText(!layout ? tr("Le fond perdu ne laisse aucune image dans la zone de coupe.")
                      : outside ? tr("L'image dépasse de la zone imprimable du papier.")
                                : QString());
    inkNote_->setText(printInkNote(session_->doc(), o));
    inkNote_->setVisible(!inkNote_->text().isEmpty());
    QPixmap shown = QPixmap::fromImage(pagePreview());
    {
        QPainter p(&shown);
        p.setPen(QColor(120, 120, 120));
        p.drawRect(shown.rect().adjusted(0, 0, -1, -1));
    }
    preview_->setPixmap(shown);
}

// Imprimer et Terminé écrivent la description modifiée, Annuler la laisse ; des blancs autour ne sont pas une modification
// (PhotoCraft, Print › Edit Description)
void PrintDialog::done(int result)
{
    if (result != QDialog::Rejected && pendingDescription_.trimmed() != descriptionOf(session_).trimmed()) {
        img::Document::FileInfo info = session_->doc().info;
        info.description = pendingDescription_.toStdString();
        session_->setFileInfo(info);
    }
    if (result != QDialog::Rejected) QSettings().setValue(QStringLiteral("print/units"), units_->currentData());
    QDialog::done(result);
}

bool runPrint(QWidget* parent, Session* session)
{
    PrintDialog dlg(parent, session);
    const int r = dlg.exec();
    if (r != QDialog::Accepted) return false;
    const PrintOptions o = dlg.options();
    o.save();
    QString error;
    if (!printDocument(parent, session, o, QString(), &error)) {
        if (!error.isEmpty()) QMessageBox::warning(parent, QObject::tr("Impression impossible"), error);
        return false;
    }
    return true;
}

QString lastPrintInkNote(const Session* session)
{
    PrintOptions o;
    o.load();
    o.printer = oneCopyPrinter(o.printer, QPrinterInfo::availablePrinterNames(), QPrinterInfo::defaultPrinterName());
    return printInkNote(session->doc(), o);
}

QString oneCopyPrinter(const QString& kept, const QStringList& available, const QString& defaultPrinter)
{
    if (kept == QLatin1String(kPdfPrinter)) return kept;
    if (!kept.isEmpty() && (available.isEmpty() || available.contains(kept))) return kept;
    return defaultPrinter.isEmpty() ? QString::fromLatin1(kPdfPrinter) : defaultPrinter;
}

// Imprimer une copie : les derniers réglages, une copie, sans boîte de dialogue
bool printOneCopy(QWidget* parent, Session* session)
{
    PrintOptions o;
    o.load();
    o.copies = 1;
    o.printer = oneCopyPrinter(o.printer, QPrinterInfo::availablePrinterNames(), QPrinterInfo::defaultPrinterName());
    QString error;
    if (!printDocument(parent, session, o, QString(), &error)) {
        if (!error.isEmpty()) QMessageBox::warning(parent, QObject::tr("Impression impossible"), error);
        return false;
    }
    return true;
}
