#include "lensprofile.h"
#include "lensfun.h"
#include "core/heiffile.h"
#include "rawopen.h"
#include <QFile>
#include <QXmlStreamReader>
#include <cmath>
#include <QMap>
#include <QJsonObject>
#include <QJsonDocument>
#include <algorithm>

img::CameraInfo cameraInfoForFile(const QString& path)
{
    QFile f(path);
    if (path.isEmpty() || !f.open(QIODevice::ReadOnly)) return {};
    QByteArray data = f.peek(65536);
    auto bytes = [&] { return std::span(reinterpret_cast<const uint8_t*>(data.constData()), size_t(data.size())); };
    const bool raw = rawio::matches(path, {}, data);
    const bool heif = img::isHeif(bytes());
    if (raw || heif) {
        if (f.size() > 2LL * 1024 * 1024 * 1024) return {};
        data = f.readAll();
        return raw ? img::rawCameraInfo(bytes()) : img::heifCameraInfo(bytes());
    }
    data = f.read(4 * 1024 * 1024);
    return img::readCameraInfo(bytes().data(), bytes().size());
}

namespace
{
constexpr int limit = 4 * 1024 * 1024;
const QStringList models = {"PerspectiveModel", "ChromaticGreenModel", "ChromaticRedGreenModel", "ChromaticBlueGreenModel", "VignetteModel"};

// Les champs RDF existent en attributs, en éléments simples ou sous un rdf:Description.
struct Node {
    QString name, text;
    QMap<QString, QString> fields;
    std::vector<Node> children;
};

bool tree(QXmlStreamReader& xml, Node& node, int depth, int& count, int& attributes)
{
    if (depth > 32 || ++count > 32768 || xml.attributes().size() > 80 || (attributes += int(xml.attributes().size())) > 98304) return false;
    node.name = xml.name().toString();
    for (const auto& a : xml.attributes()) node.fields[a.name().toString()] = a.value().toString().trimmed();
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isDTD() || xml.isEntityReference()) return false;
        if (xml.isStartElement()) {
            Node child;
            if (!tree(xml, child, depth + 1, count, attributes)) return false;
            if (!child.text.isEmpty() && child.children.empty()) node.fields[child.name] = child.text;
            if (child.name == "Description" && (models.contains(node.name) || node.name == "FisheyeModel"))
                node.fields.insert(child.fields);
            node.children.push_back(std::move(child));
        } else if (xml.isCharacters()) node.text += xml.text();
        else if (xml.isEndElement()) {
            node.text = node.text.trimmed();
            return true;
        }
    }
    return false;
}

struct Metadata {
    QString name, make, model, lens;
    double focal = 0, sensor = 0, distance = 0;
    std::optional<double> aperture;
};

bool metadata(const Node& n, Metadata& meta)
{
    meta.make = n.fields.value("Make", meta.make);
    meta.model = n.fields.value("Model", n.fields.value("CameraPrettyName", meta.model));
    meta.lens = n.fields.value("Lens", n.fields.value("LensPrettyName", meta.lens));
    if (n.fields.contains("LensPrettyName")) meta.name = n.fields["LensPrettyName"];
    if (meta.name.isEmpty()) meta.name = n.fields.value("ProfileName");
    // Les libellés hérités sont copiés dans chaque calibration.
    if (meta.name.size() > 1024 || meta.make.size() > 1024 || meta.model.size() > 1024 || meta.lens.size() > 1024) return false;
    for (const auto& key : {"FocalLength", "SensorFormatFactor", "ApertureValue", "FNumber", "FocusDistance"}) {
        const auto it = n.fields.constFind(key);
        if (it == n.fields.cend()) continue;
        bool ok = false;
        const double value = it->toDouble(&ok);
        if (!ok || !std::isfinite(value) || std::abs(value) > 1e6) return false;
        if (it.key() == "ApertureValue") meta.aperture = value;
        else if (it.key() == "FocusDistance") meta.distance = value;
        else if (value <= 0) return false;
        else if (it.key() == "FNumber") meta.aperture = 2 * std::log2(value);
        else if (it.key() == "FocalLength") meta.focal = value;
        else meta.sensor = value;
    }
    return true;
}

bool readModel(const Node& n, int index, const Metadata& meta, img::LensProfile& profile)
{
    if (profile.models[index]) return false;
    auto& m = profile.models[index].emplace();
    m.fisheye = n.name == "FisheyeModel";
    bool valid = true;
    const auto number = [&](const QString& name, double fallback = 0.) -> double {
        if (!n.fields.contains(name)) return fallback;
        bool ok = false;
        const double v = n.fields[name].toDouble(&ok);
        if (!ok || !std::isfinite(v) || std::abs(v) > 1e6) valid = false;
        return v;
    };
    // La focale normalisée est relative au grand côté du capteur. Certains profils
    // n'indiquent que les millimètres et le facteur de recadrage.
    const auto& base = profile.models[img::GeometryModel];
    const double normalized = meta.focal * meta.sensor / 36.;
    const bool inherit = index != img::GeometryModel && base.has_value();
    m.focal = {number("FocalLengthX", inherit ? base->focal[0] : normalized),
               number("FocalLengthY", inherit ? base->focal[1] : normalized)};
    m.center = {number("ImageXCenter", inherit ? base->center[0] : .5), number("ImageYCenter", inherit ? base->center[1] : .5)};
    m.scale = number("ScaleFactor", 1);
    m.tangential = {number("TangentialDistortParam1"), number("TangentialDistortParam2")};
    for (int i = 0; i < 3; ++i)
        m.radial[i] = number((index == img::VignetteModel ? "VignetteModelParam" : "RadialDistortParam") + QString::number(i + 1));
    return valid && m.focal[0] >= 1e-6 && m.focal[1] >= 1e-6 && m.focal[0] <= 1e6 && m.focal[1] <= 1e6 && m.scale > 0;
}

bool extras(const Node& n, const Metadata& meta, img::LensProfile& profile)
{
    for (const auto& child : n.children) {
        const int idx = int(models.indexOf(child.name));
        if (idx > 0 && !readModel(child, idx, meta, profile)) return false;
        if (child.name == "Description" && !extras(child, meta, profile)) return false;
    }
    return true;
}

bool scan(const Node& n, Metadata meta, img::LensCalibrations& out)
{
    if (!metadata(n, meta)) return false;
    bool found = false;
    for (const auto& child : n.children) {
        if (child.name != "PerspectiveModel" && child.name != "FisheyeModel") continue;
        if (found || out.size() >= 4096) return false;
        found = true;
        auto params = meta;
        if (!metadata(child, params)) return false;
        auto& c = out.emplace_back();
        c.focal = params.focal;
        c.aperture = params.aperture;
        c.distance = params.distance;
        c.profile.name = params.name.isEmpty() ? "LCP" : params.name.toStdString();
        c.profile.make = params.make.toStdString();
        c.profile.model = params.model.toStdString();
        c.profile.lens = params.lens.toStdString();
        if (!readModel(child, img::GeometryModel, params, c.profile) || !extras(child, params, c.profile) || !extras(n, params, c.profile))
            return false;
        if (out.front().profile.models[0]->fisheye != c.profile.models[0]->fisheye) return false;
    }
    if (!found)
        for (const auto& child : n.children)
            if (!child.children.empty() && !scan(child, meta, out)) return false;
    return true;
}
} // namespace

img::LensCalibrations readLensCalibrations(const QByteArray& data)
{
    if (data.size() > limit) return {};
    QXmlStreamReader xml(data);
    img::LensCalibrations result;
    int count = 0, attributes = 0;
    bool seen = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isDTD() || xml.isEntityReference()) return {};
        if (xml.isStartElement() && xml.name() == QLatin1String("CameraProfiles")) {
            Node root;
            if (seen || !tree(xml, root, 0, count, attributes) || !scan(root, {}, result)) return {};
            seen = true;
        }
    }
    if (xml.hasError() || (result.size() > 1 && std::ranges::any_of(result, [](const auto& c) { return !c.focal; }))) return {};
    return result;
}

std::optional<img::LensProfile> readLensProfile(const QByteArray& data, const img::CameraInfo& camera)
{
    if (data.startsWith("<lens ")) return lensfun::profile(data, camera);
    return img::interpolateLens(readLensCalibrations(data), camera.focal > 0 ? camera.focal : camera.focal35, camera.fNumber, camera.subjectDistance);
}

QByteArray lensProfileBytes(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.read(limit + 1);
}

std::optional<img::LensProfile> loadLensProfile(const QString& path, const img::CameraInfo& camera)
{
    return readLensProfile(lensProfileBytes(path), camera);
}

namespace {
struct Control {
    const char* key;
    double img::LensCorrection::*member;
    double min = -100, max = 100;
};
constexpr Control controls[] = {
    {"distortion", &img::LensCorrection::distortion}, {"redCyan", &img::LensCorrection::redCyan},
    {"greenMagenta", &img::LensCorrection::greenMagenta}, {"blueYellow", &img::LensCorrection::blueYellow},
    {"vignette", &img::LensCorrection::vignetteAmount}, {"midpoint", &img::LensCorrection::vignetteMidpoint, 0, 100},
    {"vertical", &img::LensCorrection::vertical}, {"horizontal", &img::LensCorrection::horizontal},
    {"angle", &img::LensCorrection::angle, -360, 360}, {"scale", &img::LensCorrection::scale, 50, 150}};
} // namespace

QByteArray encodeLensPreset(const LensPreset& preset)
{
    const auto& c = preset.correction;
    QJsonObject json{{"imagineLens", 1}, {"edge", int(c.edge)}, {"autoScale", preset.autoScale},
                     {"correctCa", c.correctCa}, {"correctDistortion", c.correctDistortion}, {"correctVignette", c.correctVignette},
                     {"genericFocal", preset.genericFocal}, {"profile", QString::fromLatin1(preset.xml.toBase64())}};
    for (const auto& field : controls) json[field.key] = c.*field.member;
    return QJsonDocument(json).toJson();
}

std::optional<LensPreset> decodeLensPreset(const QByteArray& data, const img::CameraInfo& camera)
{
    if (data.size() > 2 * limit) return {};
    const auto json = QJsonDocument::fromJson(data).object();
    const int edge = json["edge"].toInt(-1);
    if (json["imagineLens"].toInt() != 1 || edge < 0 || edge > 3 || !json["profile"].isString()) return {};
    for (const auto* key : {"autoScale", "correctCa", "correctDistortion", "correctVignette"})
        if (!json[key].isBool()) return {};
    LensPreset result;
    result.genericFocal = json["genericFocal"].toDouble(-1);
    if (result.genericFocal < 0 || result.genericFocal > 1e6) return {};
    auto& c = result.correction;
    c.edge = img::LensEdge(edge);
    c.correctCa = json["correctCa"].toBool();
    c.correctVignette = json["correctVignette"].toBool();
    c.correctDistortion = json["correctDistortion"].toBool();
    result.autoScale = json["autoScale"].toBool();
    for (const auto& field : controls) {
        const double v = json[field.key].toDouble(field.min - 1);
        if (v < field.min || v > field.max) return {};
        c.*field.member = v;
    }
    const auto encoded = json["profile"].toString();
    if (!encoded.isEmpty()) {
        result.xml = QByteArray::fromBase64(encoded.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
        c.profile = readLensProfile(result.xml, camera);
        if (!c.profile || result.genericFocal > 0) return {};
    } else if (result.genericFocal > 0)
        c.profile = img::genericLensProfile(result.genericFocal);
    return result;
}
