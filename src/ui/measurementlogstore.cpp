#include "measurementlogstore.h"

#include "core/measure.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <cmath>
#include <limits>

namespace measurementlog {
namespace {

using Histogram = std::vector<std::vector<uint64_t>>;
constexpr qint64 kMaxBytes = 128 * 1024 * 1024;

QJsonValue encode(const img::MeasureValue& value)
{
    if (const auto* number = std::get_if<double>(&value)) return std::isfinite(*number) ? QJsonValue(*number) : QJsonValue();
    if (const auto* text = std::get_if<std::string>(&value)) return QString::fromStdString(*text);
    QJsonArray channels;
    for (const auto& channel : std::get<Histogram>(value)) {
        QJsonArray bins;
        if (channel.size() != 256) return {};
        for (const auto n : channel) {
            if (n > uint64_t(std::numeric_limits<qint64>::max())) return {};
            bins.append(qint64(n));
        }
        channels.append(bins);
    }
    return channels;
}

bool decode(img::DataPoint point, const QJsonValue& value, img::MeasureValue& out)
{
    if (point == img::DataPoint::Histogram) {
        if (!value.isArray()) return false;
        Histogram channels;
        for (const auto& channel : value.toArray()) {
            const auto bins = channel.toArray();
            if (bins.size() != 256) return false;
            auto& data = channels.emplace_back();
            data.reserve(256);
            for (const auto& bin : bins) {
                const auto n = bin.toInteger(-1);
                if (n < 0) return false;
                data.push_back(uint64_t(n));
            }
        }
        out = std::move(channels);
    } else if (point <= img::DataPoint::ScaleUnits) {
        if (!value.isString()) return false;
        out = value.toString().toStdString();
    } else if (point == img::DataPoint::GrayMedian && value.isString()) {
        if (!value.toString().isEmpty()) return false;
        out = std::string(); // document 32 bits, sans médiane : la cellule est vide
    } else {
        if (!value.isDouble() || !std::isfinite(value.toDouble())) return false;
        out = value.toDouble();
    }
    return true;
}

} // namespace

bool write(const QString& path, const img::MeasurementLog& log)
{
    QJsonArray rows;
    for (const auto& row : log.rows) {
        QJsonObject data;
        for (const auto& [point, value] : row.values) {
            const auto cell = encode(value);
            if (cell.isNull()) return false;
            data.insert(QLatin1String(img::dataPointKey(point)), cell);
        }
        rows.append(QJsonObject{{"id", qint64(row.id)}, {"values", data}});
    }
    const QJsonObject root{{"version", 1}, {"nextRow", qint64(log.nextRow)}, {"measurement", log.nextMeasurement},
                           {"ruler", log.nextRuler}, {"count", log.nextCount}, {"rows", rows}};
    const QByteArray json = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (json.size() > kMaxBytes || !QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    return file.write(json) == json.size() && file.commit();
}

bool read(const QString& path, img::MeasurementLog& log)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > kMaxBytes) return false;
    const auto root = QJsonDocument::fromJson(file.readAll()).object();
    if (root.value("version").toInt() != 1 || !root.value("rows").isArray()) return false;
    img::MeasurementLog next;
    next.dataPoints = log.dataPoints;
    const auto last = root.value("nextRow").toInteger(-1);
    if (last < 0 || last == std::numeric_limits<qint64>::max()) return false;
    next.nextRow = uint64_t(last);
    next.nextMeasurement = root.value("measurement").toInt(-1);
    next.nextRuler = root.value("ruler").toInt(-1);
    next.nextCount = root.value("count").toInt(-1);
    for (const int counter : {next.nextMeasurement, next.nextRuler, next.nextCount})
        if (counter < 0 || counter == std::numeric_limits<int>::max()) return false;

    for (const auto& entry : root.value("rows").toArray()) {
        const auto row = entry.toObject();
        const qint64 id = row.value("id").toInteger(-1);
        if (id <= 0 || id > last || (!next.rows.empty() && uint64_t(id) <= next.rows.back().id)) return false;
        const auto values = row.value("values").toObject();
        if (!row.value("values").isObject()) return false;
        auto& decoded = next.rows.emplace_back();
        decoded.id = uint64_t(id);
        for (int i = 0; i < img::kDataPointCount; ++i) {
            const auto point = static_cast<img::DataPoint>(i);
            const auto value = values.value(QLatin1String(img::dataPointKey(point)));
            if (!value.isUndefined() && !decode(point, value, decoded.values[point])) return false;
        }
        if (decoded.values.size() != size_t(values.size())) return false;
    }
    log = std::move(next);
    return true;
}

} // namespace measurementlog
