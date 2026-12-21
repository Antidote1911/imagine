#include "lensfun.h"
#include "core/zip.h"

#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <algorithm>
#include <cmath>

namespace lensfun {
namespace {
constexpr int maxProfile = 1024 * 1024;
constexpr size_t maxCatalog = 32 * 1024 * 1024;

// Ne garder que la fiche de l'objectif, avec sa provenance. Les montures,
// boîtiers et traductions des noms ne participent pas aux calculs.
bool readEntry(QXmlStreamReader& reader, Entry& entry)
{
    QXmlStreamWriter writer(&entry.xml);
    writer.writeStartElement("lens");
    writer.writeAttribute("source", "https://github.com/lensfun/lensfun");
    writer.writeAttribute("license", "CC BY-SA 3.0");
    bool geometry = false, rectilinear = true;
    while (reader.readNextStartElement()) {
        const auto tag = reader.name().toString();
        if (tag == "calibration") {
            writer.writeStartElement(tag);
            while (reader.readNextStartElement()) {
                const auto kind = reader.name();
                if (kind == QLatin1String("distortion") || kind == QLatin1String("tca") || kind == QLatin1String("vignetting")) {
                    geometry |= kind == QLatin1String("distortion");
                    writer.writeEmptyElement(kind.toString());
                    writer.writeAttributes(reader.attributes());
                }
                reader.skipCurrentElement();
                if (entry.xml.size() > maxProfile) return false;
            }
            writer.writeEndElement();
        } else if (tag == "mount") {
            if (entry.mounts.size() >= 128) return false;
            entry.mounts << reader.readElementText().trimmed();
        } else if ((tag == "model" || tag == "maker" || tag == "type" || tag == "cropfactor" || tag == "aspect-ratio") &&
                   !reader.attributes().hasAttribute("lang")) {
            const auto value = reader.readElementText().trimmed();
            if (value.size() > 512) return false;
            if (tag == "maker") entry.maker = value;
            if (tag == "cropfactor") entry.crop = value.toDouble();
            if (tag == "model") entry.model = value;
            if (tag == "type") rectilinear = value == "rectilinear";
            writer.writeTextElement(tag, value);
        } else reader.skipCurrentElement();
    }
    writer.writeEndElement();
    if (!rectilinear || !geometry || entry.model.isEmpty()) entry.xml.clear();
    return !reader.hasError() && entry.xml.size() <= maxProfile;
}

// Distorsion et aberration chromatique sont mesurées dans le repère Hugin
// (unité au milieu du grand côté), le vignetage dans celui de la demi-diagonale.
bool calibration(const QXmlStreamReader& reader, double cropRatio, double aspect, img::LensCalibration& c)
{
    const auto fields = reader.attributes();
    const auto model = fields.value("model");
    const auto tag = reader.name();
    bool valid = true;
    const auto number = [&](const char* key, std::optional<double> fallback = {}) {
        if (fallback && !fields.hasAttribute(key)) return *fallback;
        bool ok;
        const double v = fields.value(key).toDouble(&ok);
        if (!ok || !std::isfinite(v) || std::abs(v) > 1e6) valid = false;
        return v;
    };
    c.focal = number("focal");
    if (!valid || c.focal <= 0) return false;
    const auto make = [&](int index) -> img::LensModel& {
        auto& m = c.profile.models[index].emplace();
        m.halfDiagonal = true;
        return m;
    };
    const double h = cropRatio * std::hypot(aspect, 1.);
    if (tag == QLatin1String("distortion")) {
        auto& m = make(img::GeometryModel);
        if (model == QLatin1String("poly5")) {
            m.radial[0] = number("k1", 0) * h * h;
            m.radial[1] = number("k2", 0) * std::pow(h, 4);
        } else {
            const bool poly3 = model == QLatin1String("poly3");
            if (!poly3 && model != QLatin1String("ptlens")) return false;
            // Les coefficients nuls peuvent être omis dans la base.
            const double a = poly3 ? 0 : number("a", 0), b = number(poly3 ? "k1" : "b", 0), k = poly3 ? 0 : number("c", 0);
            // Ramener la pente au centre à 1 avant de corriger les bords.
            const double d = 1 - a - b - k;
            if (d < .1 || d > 10) return false;
            const double r = h / d;
            m.oddRadial = {k * r / d, a * r * r * r / d};
            m.radial[0] = b * r * r / d;
        }
    } else if (tag == QLatin1String("tca")) {
        const bool linear = model == QLatin1String("linear");
        if (!linear && model != QLatin1String("poly3")) return false;
        for (const bool red : {true, false}) {
            auto& m = make(red ? img::RedModel : img::BlueModel);
            m.scale = number(linear ? (red ? "kr" : "kb") : (red ? "vr" : "vb"), 1);
            if (m.scale < .1 || m.scale > 10) return false;
            m.oddRadial[0] = number(red ? "cr" : "cb", 0) * h / m.scale;
            m.radial[0] = number(red ? "br" : "bb", 0) * h * h / m.scale;
        }
    } else if (tag == QLatin1String("vignetting") && model == QLatin1String("pa")) {
        const double fNumber = number("aperture");
        c.distance = number("distance");
        if (fNumber <= 0 || c.distance < 0) return false;
        c.aperture = 2 * std::log2(fNumber);
        const double s = cropRatio * cropRatio;
        make(img::VignetteModel).radial = {number("k1") * s, number("k2") * s * s, number("k3") * s * s * s};
    } else return false;
    return valid;
}
} // namespace

std::optional<img::LensProfile> profile(const QByteArray& xml, const img::CameraInfo& camera)
{
    if (xml.size() > maxProfile || !xml.startsWith("<lens ") || xml.contains("<!")) return {};
    QXmlStreamReader reader(xml);
    if (!reader.readNextStartElement() || reader.name() != QLatin1String("lens")) return {};
    QString maker, model;
    double crop = 0, aspect = 1.5;
    img::LensCalibrations data;
    while (reader.readNextStartElement()) {
        const auto tag = reader.name().toString();
        if (tag == "maker") maker = reader.readElementText();
        else if (tag == "model") model = reader.readElementText();
        else if (tag == "type") {
            if (reader.readElementText() != "rectilinear") return {};
        } else if (tag == "cropfactor") {
            if (!data.empty()) return {};
            crop = reader.readElementText().toDouble();
        } else if (tag == "aspect-ratio") {
            const auto parts = reader.readElementText().split(':');
            if (parts.size() != 2 || parts[1].toDouble() <= 0) return {};
            aspect = parts[0].toDouble() / parts[1].toDouble();
        } else if (tag == "calibration") {
            if (!(crop >= .1 && crop <= 100 && aspect >= .1 && aspect <= 10)) return {};
            double ratio = 1;
            if (camera.focal > 0 && camera.focal35 > 0) ratio = crop * camera.focal / camera.focal35;
            if (!std::isfinite(ratio) || ratio < .01 || ratio > 100) return {};
            while (reader.readNextStartElement()) {
                if (data.size() >= 4096 || !calibration(reader, ratio, aspect, data.emplace_back())) return {};
                reader.skipCurrentElement();
            }
        } else reader.skipCurrentElement();
    }
    while (!reader.atEnd()) reader.readNext();
    if (reader.hasError() || data.empty() || model.isEmpty() || model.size() > 512 || maker.size() > 512) return {};
    auto& p = data.front().profile;
    p.make = maker.toStdString();
    p.lens = model.toStdString();
    p.name = "Lensfun · " + p.lens;
    const double focal = camera.focal > 0 ? camera.focal : camera.focal35 / crop;
    return img::interpolateLens(data, focal, camera.fNumber, camera.subjectDistance);
}

std::vector<Entry> catalog(const QByteArray& archive)
{
    if (size_t(archive.size()) > maxCatalog) return {};
    const std::vector<uint8_t> bytes(archive.begin(), archive.end());
    const auto zip = img::ZipReader::open(bytes);
    if (!zip) return {};
    std::vector<Entry> result;
    size_t remaining = maxCatalog;
    for (const auto& file : zip->entries()) {
        if (!file.name.starts_with("lensfun-master/data/db/") || !file.name.ends_with(".xml")) continue;
        const auto data = zip->read(file.name, std::min<size_t>(remaining, 8 * 1024 * 1024));
        if (!data) return {};
        remaining -= data->size();
        QByteArray xml(reinterpret_cast<const char*>(data->data()), qsizetype(data->size()));
        xml.replace("<!DOCTYPE lensdatabase SYSTEM \"lensfun-database.dtd\">", "");
        if (xml.contains("<!DOCTYPE")) return {};
        QXmlStreamReader reader(xml);
        if (!reader.readNextStartElement() || reader.name() != QLatin1String("lensdatabase")) return {};
        while (reader.readNextStartElement()) {
            if (reader.name() != QLatin1String("lens")) {
                reader.skipCurrentElement();
                continue;
            }
            Entry entry;
            if (!readEntry(reader, entry) || result.size() >= 16384) return {};
            if (!entry.xml.isEmpty()) result.push_back(std::move(entry));
        }
        while (!reader.atEnd()) reader.readNext();
        if (reader.hasError()) return {};
    }
    return result;
}
} // namespace lensfun
