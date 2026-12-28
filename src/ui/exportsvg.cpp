#include "exportsvg.h"

#include "core/artboard.h"
#include "core/layersvg.h"
#include "exportdialog.h"
#include "fileinfodialog.h"
#include "imageio.h"

#include <QPainter>
#include <QRegularExpression>
#include <QSvgRenderer>
#include <QXmlStreamWriter>

namespace svgexport {
namespace {

bool simpleShape(const img::Layer& l, const QRect& crop, bool padded)
{
    if (!l.shape || l.depth || l.group || l.clipped || l.mask || l.style || !l.advanced.isDefault() || l.blend != img::BlendMode::Normal
        || !l.fill || l.fill->kind != img::FillContent::Kind::Solid || !l.vmask) return false;
    const auto& mask = *l.vmask;
    if (!mask.enabled || mask.inverted || mask.feather != 0 || mask.density != 1 || mask.path.subpaths.size() != 1) return false;
    const auto& sub = mask.path.subpaths.front();
    if (mask.path.appliedOp(0) != img::PathOp::Combine || sub.knots.size() < 2) return false;
    const bool stroke = l.stroke && l.stroke->width > 0 && l.stroke->opacity > 0;
    if (stroke && (l.stroke->paint || !l.stroke->dashes.empty() || (sub.closed && l.stroke->align != img::StrokeAlign::Center))) return false;
    // Un canevas agrandi ne doit pas dévoiler une partie du tracé hors du document.
    if (padded) {
        const auto bounds = mask.path.controlBounds();
        const double margin = stroke ? img::strokeReach(*l.stroke) : 0;
        if (!bounds || (*bounds)[0] - margin < crop.x() || (*bounds)[1] - margin < crop.y()
            || (*bounds)[2] + margin > crop.x() + crop.width() || (*bounds)[3] + margin > crop.y() + crop.height()) return false;
    }
    return true;
}

QString color(const std::array<float, 3>& rgb)
{
    return QColor::fromRgbF(rgb[0], rgb[1], rgb[2]).name();
}

void writeShape(QXmlStreamWriter& xml, const img::Layer& l, QPoint origin)
{
    const auto aligned = img::alignedShapeMask(l);
    const img::Path& path = aligned ? aligned->path : l.vmask->path;
    xml.writeStartElement("path");
    xml.writeAttribute("d", QString::fromStdString(img::svgPathData(path, origin.x(), origin.y())));
    xml.writeAttribute("fill", color(l.fill->color));
    if (path.rule == img::FillRule::EvenOdd) xml.writeAttribute("fill-rule", "evenodd");
    if (l.fillOpacity != 255) xml.writeAttribute("fill-opacity", QString::number(l.fillOpacity / 255.0));
    if (l.opacity != 255) xml.writeAttribute("opacity", QString::number(l.opacity / 255.0));
    if (l.stroke && l.stroke->width > 0 && l.stroke->opacity > 0) {
        const auto& st = *l.stroke;
        xml.writeAttribute("stroke", color(st.color));
        xml.writeAttribute("stroke-width", QString::number(st.width));
        xml.writeAttribute("stroke-opacity", QString::number(st.opacity));
        xml.writeAttribute("stroke-linecap", st.cap == img::LineCap::Butt ? "butt" : st.cap == img::LineCap::Round ? "round" : "square");
        xml.writeAttribute("stroke-linejoin", st.join == img::LineJoin::Miter ? "miter" : st.join == img::LineJoin::Round ? "round" : "bevel");
        xml.writeAttribute("stroke-miterlimit", QString::number(st.miterLimit));
    }
    xml.writeEndElement();
}

bool empty(const QImage& image)
{
    for (int y = 0; y < image.height(); ++y) {
        const uchar* row = image.constScanLine(y);
        for (int x = 0; x < image.width(); ++x)
            if (row[4 * x + 3]) return false;
    }
    return true;
}

} // namespace

Artwork artwork(const img::Document& doc, const Session::LayerAsset& asset, QRect target, QSize canvas)
{
    const bool single = asset.layer >= 0;
    if (asset.clipping || asset.layer >= doc.layerCount() || (!single && asset.image.size() != QSize(doc.width(), doc.height()))) return {asset.image, {}};
    const auto profile = imageio::shownProfile(doc);
    if (doc.color.format.mode != img::ColorMode::Rgb || doc.color.format.sample == img::SampleType::F32
        || (profile && profile->hash() != img::IccProfile::builtin("srgb")->hash()) || !img::artboardArea(doc).empty())
        return {asset.image, {}};

    const int top = single ? asset.layer : doc.layerCount() - 1;
    const QRect crop(asset.origin, asset.image.size());
    const bool padded = !target.contains(QRect(QPoint(), canvas));
    // Seules les formes au-dessus du composite peuvent en être détachées sans
    // modifier l'action des réglages, styles et modes de fusion des autres calques.
    std::vector<int> shapes;
    int i = top;
    for (; i >= 0 && (!single || i == top); --i) {
        const auto& l = doc.layer(i);
        if (!single && !l.visible) continue;
        if (!simpleShape(l, crop, padded)) break;
        shapes.push_back(i);
    }
    if (shapes.empty()) return {asset.image, {}};

    Artwork result;
    QXmlStreamWriter xml(&result.paths);
    for (auto it = shapes.rbegin(); it != shapes.rend(); ++it) writeShape(xml, doc.layer(*it), asset.origin);
    if (!single && i >= 0) {
        img::Document background = doc;
        for (int index : shapes) background.layer(index).visible = false;
        QImage pixels(asset.image.size(), QImage::Format_RGBA8888_Premultiplied);
        if (pixels.isNull()) return {asset.image, {}};
        background.composite(background.bounds(), pixels.bits(), pixels.bytesPerLine());
        if (!empty(pixels)) result.pixels = pixels;
    }
    return result;
}

QByteArray quick(const img::Document& doc, const QImage& image, const ExportEncoding& options, QString* error)
{
    Session::LayerAsset document;
    document.image = image;
    if (const img::Rect r = img::artboardArea(doc); !r.empty()) {
        document.image = image.copy(r.x, r.y, r.w, r.h);
        document.origin = {r.x, r.y};
    }
    const QRect target = document.image.rect();
    return encode(artwork(doc, document, target, target.size()), target.size(), target, target.size(), options, nullptr, error);
}

QByteArray encode(const Artwork& artwork, QSize source, QRect target, QSize canvas, const ExportEncoding& options,
                  QImage* decoded, QString* error)
{
    if (error) error->clear();
    const auto& paths = artwork.paths;
    const auto& metadata = options.metadata;
    QByteArray png;
    if (!artwork.pixels.isNull()) {
        ExportEncoding raster;
        raster.profile = options.profile;
        raster.transparency = options.transparency;
        png = encodeExport(artwork.pixels, raster, nullptr, error);
        if (png.isEmpty()) return {};
    }
    const QByteArray w = QByteArray::number(canvas.width()), h = QByteArray::number(canvas.height());
    const QByteArray size = "width=\"" + w + "\" height=\"" + h + "\"";
    QByteArray data = "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" " + size
                      + " viewBox=\"0 0 " + w + " " + h + "\">\n";
    if (!metadata.empty()) {
        // Un champ importé peut contenir des caractères de contrôle interdits en XML 1.0.
        const QRegularExpression invalid(QStringLiteral("[\\x00-\\x08\\x0b\\x0c\\x0e-\\x1f\\x{fffe}\\x{ffff}]"));
        data += "<metadata>" + fileInfoXmp(metadata).remove(invalid).toUtf8() + "</metadata>\n";
    }
    if (!png.isEmpty()) {
        data += "<image " + size + " preserveAspectRatio=\"none\" xlink:href=\"data:image/png;base64,";
        data += png.toBase64();
        data += "\"/>\n";
    } else if (!options.transparency) {
        data += "<rect " + size + " fill=\"white\"/>\n";
    }
    if (!paths.isEmpty()) {
        data += "<g transform=\"translate(" + QByteArray::number(target.x()) + " " + QByteArray::number(target.y()) + ") scale("
                + QByteArray::number(double(target.width()) / source.width(), 'g', 15) + " "
                + QByteArray::number(double(target.height()) / source.height(), 'g', 15) + ")\">\n";
        data += paths;
        data += "\n</g>\n";
    }
    data += "</svg>\n";

    if (decoded) {
        *decoded = {};
        QSvgRenderer renderer(data);
        if (!renderer.isValid()) {
            if (error) *error = QObject::tr("Impossible de lire l’aperçu SVG.");
            return {};
        }
        *decoded = QImage(canvas, QImage::Format_ARGB32_Premultiplied);
        if (!decoded->isNull()) {
            decoded->fill(Qt::transparent);
            QPainter p(decoded);
            renderer.render(&p);
        }
    }
    return data;
}

} // namespace svgexport
