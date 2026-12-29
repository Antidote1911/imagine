#include "curvepresets.h"

#include "startfolder.h"
#include "tonalpresetrow.h"
#include "core/acv.h"

#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QSaveFile>
#include <QSettings>
#include <QSignalBlocker>
#include <QToolButton>

#include <algorithm>
#include <bit>
#include <cmath>

namespace curvepresets {
namespace {

using Space = img::Adjustment::ToneSpace;
using Points = img::CurvePoints;
using Adjustment = img::Adjustment;
constexpr int kMaxBytes = 1 << 20, kMaxPresets = 1000;

QStringList keys(Space space)
{
    if (space == Space::Cmyk) return {"cyan", "magenta", "yellow", "black"};
    if (space == Space::Lab) return {"lightness", "a", "b"};
    return {"red", "green", "blue"};
}

bool neutral(const Points& points)
{
    return points.empty() || (points.front().first == 0 && points.back().first == 1 &&
                              std::all_of(points.begin(), points.end(), [](const auto& p) { return std::abs(p.first - p.second) < 1e-6f; }));
}

std::optional<Points> parse(const QJsonValue& value, bool pencil)
{
    const QJsonArray rows = value.toArray();
    Points points;
    if (rows.size() == 256 && rows.first().isDouble()) {
        for (int i = 0; i < 256; ++i) {
            if (!rows.at(i).isDouble()) return {};
            points.emplace_back(i / 255.f, float(std::clamp(rows.at(i).toDouble(), 0., 255.) / 255.));
        }
        if (!pencil) points = img::mapToCurve(points);
    } else {
        if (rows.size() < 2 || rows.size() > 19) return {};
        for (const auto& v : rows) {
            const auto pair = v.toArray();
            if (pair.size() != 2) return {};
            const double x = pair.at(0).toDouble(-1), y = pair.at(1).toDouble(-1);
            if (x < -1e-6 || x > 255.000001 || y < -1e-6 || y > 255.000001) return {};
            points.emplace_back(float(std::clamp(x, 0., 255.) / 255.), float(std::clamp(y, 0., 255.) / 255.));
        }
        // Comme PhotoCraft, garder le dernier point à moins d'un demi-niveau.
        std::stable_sort(points.begin(), points.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        size_t used = 0;
        for (const auto& point : points) {
            if (used && point.first - points[used - 1].first < .5f / 255) --used;
            points[used++] = point;
        }
        if (used < 2) return {};
        points.resize(used);
        if (pencil) points = img::curveToMap(points);
    }
    return points;
}

QJsonArray array(const Points& curve, bool pencil)
{
    QJsonArray result;
    const auto level = [](float x) { return std::round(double(x) * 25500.) / 100.; };
    if (pencil) {
        for (float v : img::curveMapSamples(curve)) result.append(level(v));
    } else if (curve.empty()) {
        return {QJsonArray{0, 0}, QJsonArray{255, 255}};
    } else {
        for (const auto& [x, y] : curve) result.append(QJsonArray{level(x), level(y)});
    }
    return result;
}

} // namespace

std::optional<Preset> decode(const QByteArray& bytes, const QString& fallback)
{
    if (bytes.size() > kMaxBytes) return {};
    const auto root = QJsonDocument::fromJson(bytes).object();
    const auto label = root.value("name");
    if (root.value("photoCraftCurvePreset").toDouble() != 1 || !(label.isUndefined() || label.isNull() || label.isString())) return {};
    const QJsonObject data = root.value("curves").toObject();
    if (data.contains("photoCraftCurvePreset") || (data.contains("pencil") && !data.value("pencil").isBool())) return {};
    std::optional<Space> space;
    for (Space candidate : {Space::Rgb, Space::Cmyk, Space::Lab}) {
        for (const auto& key : keys(candidate)) {
            if (!data.contains(key)) continue;
            if (space && *space != candidate) return {};
            space = candidate;
        }
    }
    if (!space && !data.contains("points") && !data.contains("gray")) return {};
    const double smooth = data.value("smooth").toDouble(data.contains("smooth") ? -1 : 0);
    if (smooth < 0 || smooth > 10) return {};
    Adjustment a{.kind = Adjustment::Kind::Curves};
    a.toneSpace = space.value_or(Space::Rgb);
    a.curvePencil = data.value("pencil").toBool();
    const auto get = [&](const QString& key, Points& curve) {
        if (data.contains(key)) {
            auto parsed = parse(data.value(key), a.curvePencil);
            if (!parsed) return false;
            curve = std::move(*parsed);
        }
        if (a.curvePencil) {
            if (curve.empty()) curve = img::curveToMap({{0, 0}, {1, 1}});
            for (int n = 0; n < std::lround(smooth); ++n) img::smoothCurveMap(curve);
        }
        return true;
    };
    if (!get(data.contains("points") ? "points" : "gray", a.curveMaster)) return {};
    const auto names = keys(a.toneSpace);
    for (int i = 0; i < names.size(); ++i)
        if (!get(names[i], i == 3 ? a.curveBlack : a.curveChannels[size_t(i)])) return {};
    if (a.toneSpace == Space::Lab) {
        if (!data.contains("lightness")) a.curveChannels[0] = a.curveMaster;
        a.curveMaster.clear();
    }
    QString name = label.toString().trimmed();
    if (name.isEmpty()) name = fallback.trimmed();
    if (name.isEmpty()) return {};
    return Preset{QString::fromStdU32String(name.toStdU32String().substr(0, 255)), std::move(a)};
}

QByteArray encode(const Preset& preset)
{
    const auto& a = preset.adjustment;
    if (a.kind != Adjustment::Kind::Curves || preset.name.trimmed().isEmpty()) return {};
    QJsonObject channels;
    channels.insert("points", array(a.toneSpace == Space::Lab ? a.curveChannels[0] : a.curveMaster, a.curvePencil));
    const auto names = keys(a.toneSpace);
    for (int i = 0; i < names.size(); ++i)
        channels.insert(names.at(i), array(i == 3 ? a.curveBlack : a.curveChannels[size_t(i)], a.curvePencil));
    if (a.curvePencil) channels.insert("pencil", true);
    const auto data = QJsonDocument(QJsonObject{{"photoCraftCurvePreset", 1}, {"name", preset.name}, {"curves", channels}}).toJson();
    return decode(data, {}).has_value() ? data : QByteArray();
}

std::optional<Adjustment> adapt(const Adjustment& curves, Space space, unsigned channels)
{
    for (int i = 0; i < 4; ++i) {
        const auto& c = i == 3 ? curves.curveBlack : curves.curveChannels[size_t(i)];
        if (!neutral(c) && (curves.toneSpace != space || !(channels & (2u << i)))) return {};
    }
    if (!neutral(curves.curveMaster) && !(channels & 1u) && space != Space::Lab) return {};
    auto result = curves;
    if (curves.toneSpace != space) {
        result.toneSpace = space;
        result.curveChannels = {};
        result.curveBlack.clear();
        if (space == Space::Lab) {
            result.curveChannels[0] = result.curveMaster;
            result.curveMaster.clear();
        }
    }
    return result;
}

namespace {

img::AmpTarget mapTarget(Space space, unsigned mask)
{
    if (std::has_single_bit(mask)) return img::AmpTarget::Single;
    if (space == Space::Cmyk) return img::AmpTarget::Cmyk;
    return space == Space::Lab ? img::AmpTarget::Lab : img::AmpTarget::Rgb;
}

// Les formats ACV et AMP ne précisent pas le mode. L’ordre est celui des couches du document.
std::optional<Preset> fromPhotoshop(const QByteArray& data, const QString& name, Space space, unsigned mask, bool pencil)
{
    const std::span bytes(reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(data.size()));
    auto curves = pencil ? img::readAmp(bytes, mapTarget(space, mask)) : img::readAcv(bytes);
    if (!curves) return {};
    auto& all = *curves;
    if (std::has_single_bit(mask)) {
        auto first = std::move(all[0]);
        all = {};
        all[std::countr_zero(mask)] = std::move(first);
    } else if (space == Space::Lab && !neutral(all[0])) {
        if (!neutral(all[1])) return {};
        all[1] = std::move(all[0]);
        all[0].clear();
    }
    Adjustment a{.kind = Adjustment::Kind::Curves, .toneSpace = space};
    a.curvePencil = pencil;
    a.curveMaster = std::move(all[0]);
    for (size_t i = 0; i < 3; ++i) a.curveChannels[i] = std::move(all[i + 1]);
    a.curveBlack = std::move(all[4]);
    return Preset{name, std::move(a)};
}

QByteArray toPhotoshop(const Adjustment& a, unsigned mask)
{
    img::CurveRecords channels{a.curveMaster, a.curveChannels[0], a.curveChannels[1], a.curveChannels[2], a.curveBlack};
    if (std::has_single_bit(mask)) {
        auto first = std::move(channels[std::countr_zero(mask)]);
        channels = {};
        channels[0] = std::move(first);
    } else {
        for (size_t i = 0; i < channels.size(); ++i)
            if (!(mask & (1u << i))) channels[i].clear();
    }
    const auto data = a.curvePencil ? img::writeAmp(channels, mapTarget(a.toneSpace, mask)) : img::writeAcv(channels);
    return QByteArray(reinterpret_cast<const char*>(data.data()), static_cast<qsizetype>(data.size()));
}

const QString kLibrary = QStringLiteral("curves/presets");
constexpr int kCustom = 1, kUser = 2;

QString uniqueName(const QComboBox* names, const QString& base)
{
    QString name = base;
    for (int n = 2; names->findText(name) >= 0; ++n) name = base + QLatin1Char(' ') + QString::number(n);
    return name;
}

} // namespace

void populate(QWidget* row, QComboBox* channels, std::function<Adjustment()> current, std::function<void(const Adjustment&)> apply)
{
    const auto [names, gear, save, load, remove] = makeTonalPresetRow(row, QStringLiteral("curvePreset"), QObject::tr("Paramètres prédéfinis de Courbes"));
    names->addItems({QObject::tr("Par défaut"), QObject::tr("Personnalisé")});

    unsigned mask = 0;
    for (int i = 0; i < channels->count(); ++i) mask |= 1u << channels->itemData(i).toUInt();
    const auto initial = current();
    const auto space = initial.toneSpace;
    const auto fresh = Adjustment{.kind = Adjustment::Kind::Curves, .toneSpace = space};
    const auto initialBytes = encode({QStringLiteral("_"), initial});
    if (initialBytes != encode({QStringLiteral("_"), fresh})) names->setCurrentIndex(kCustom);
    // Garder dans les réglages les courbes des autres modes, même si ce document ne peut pas les utiliser.
    const auto list = QSettings().value(kLibrary).toList();
    for (const auto& entry : list) {
        if (names->count() >= kMaxPresets + kUser) break;
        const auto data = entry.toByteArray();
        const auto preset = decode(data, {});
        if (!preset) continue;
        const auto adjusted = adapt(preset->adjustment, space, mask);
        if (!adjusted) continue;
        names->addItem(uniqueName(names, preset->name), data);
        if (names->currentIndex() == kCustom && !initialBytes.isEmpty() && encode({QStringLiteral("_"), *adjusted}) == initialBytes)
            names->setCurrentIndex(names->count() - 1);
    }
    remove->setEnabled(names->currentIndex() >= kUser);
    QObject::connect(names, &QComboBox::currentIndexChanged, row, [=](int index) {
        remove->setEnabled(index >= kUser);
        if (index == 0) apply(fresh);
        if (index < kUser) return;
        const auto preset = decode(names->itemData(index).toByteArray(), {});
        if (preset) {
            if (const auto next = adapt(preset->adjustment, space, mask)) apply(*next);
        }
    });
    const auto add = [=](const Preset& preset, const QByteArray& data, bool select) {
        auto entries = QSettings().value(kLibrary).toList();
        if (entries.size() >= kMaxPresets) {
            QMessageBox::information(row, gear->toolTip(), QObject::tr("La liste des paramètres prédéfinis de Courbes est pleine."));
            return;
        }
        const auto name = uniqueName(names, preset.name);
        const auto stored = name == preset.name ? data : encode({name, preset.adjustment});
        if (stored.isEmpty()) return;
        entries.append(stored);
        QSettings().setValue(kLibrary, entries);
        names->addItem(name, stored);
        const QSignalBlocker block(names);
        names->setCurrentIndex(names->count() - 1);
        remove->setEnabled(true);
        if (select) {
            if (const auto next = adapt(preset.adjustment, space, mask)) apply(*next);
        }
    };
    const auto photoCraft = QObject::tr("Courbes PhotoCraft (*.pcrv)");
    const auto photoshop = QObject::tr("Courbes Photoshop (*.acv)");
    const auto map = QObject::tr("Courbes au crayon Photoshop (*.amp)");
    const auto filters = photoCraft + QStringLiteral(";;") + photoshop + QStringLiteral(";;") + map;
    QObject::connect(save, &QAction::triggered, row, [=] {
        QString selected = photoCraft;
        auto path = QFileDialog::getSaveFileName(row, save->text(), QStringLiteral("Courbes"), filters, &selected);
        if (path.isEmpty()) return;
        const QString chosen = path;
        if (QFileInfo(path).suffix().isEmpty())
            path += selected == photoshop ? QStringLiteral(".acv") : selected == map ? QStringLiteral(".amp") : QStringLiteral(".pcrv");
        if (!mayReplace(row, chosen, path)) return;
        const bool acv = path.endsWith(QLatin1String(".acv"), Qt::CaseInsensitive);
        const bool amp = path.endsWith(QLatin1String(".amp"), Qt::CaseInsensitive);
        Preset preset{QFileInfo(path).completeBaseName(), current()};
        if (amp && !preset.adjustment.curvePencil) img::setCurvesPencil(preset.adjustment, true);
        if (acv && preset.adjustment.curvePencil) {
            QMessageBox::information(row, save->text(), QObject::tr("Pour garder le tracé au crayon, choisissez le format AMP ou PhotoCraft. Pour un fichier ACV, passez en mode Points."));
            return;
        }
        const auto stored = encode(preset);
        const auto data = acv || amp ? toPhotoshop(preset.adjustment, mask) : stored;
        if (data.isEmpty() || stored.isEmpty()) {
            QMessageBox::warning(row, save->text(), QObject::tr("Chaque courbe doit contenir de 2 à 19 points distincts ou 256 niveaux au crayon."));
            return;
        }
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) {
            QMessageBox::warning(row, save->text(), f.errorString());
            return;
        }
        add(preset, stored, false);
    });
    QObject::connect(load, &QAction::triggered, row, [=] {
        const auto path = QFileDialog::getOpenFileName(row, load->text(), {}, QObject::tr("Courbes (*.pcrv *.acv *.amp)") + QStringLiteral(";;") + filters);
        if (path.isEmpty()) return;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(row, load->text(), file.errorString());
            return;
        }
        const auto name = QFileInfo(path).completeBaseName();
        const bool acv = path.endsWith(QLatin1String(".acv"), Qt::CaseInsensitive);
        const bool amp = path.endsWith(QLatin1String(".amp"), Qt::CaseInsensitive);
        const qint64 limit = amp ? qint64(img::kMaxAmpBytes) : acv ? qint64(img::kMaxAcvBytes) : kMaxBytes;
        if (file.size() > limit) { // la taille et la limite, en octets : arrondies, elles se confondraient (PhotoCraft #19829)
            const QLocale here;
            QMessageBox::warning(row, load->text(),
                                 QObject::tr("Ce fichier de courbes est trop gros : %1 octets, pour %2 octets au plus.").arg(here.toString(file.size()), here.toString(limit)));
            return;
        }
        const QByteArray bytes = file.read(limit + 1);
        const auto preset = acv || amp ? fromPhotoshop(bytes, name, space, mask, amp) : decode(bytes, name);
        if (!preset) {
            QMessageBox::warning(row, load->text(), acv || amp ? QObject::tr("Ce fichier de courbes Photoshop est invalide ou incompatible avec les couches disponibles.")
                                                        : QObject::tr("Ce fichier de courbes PhotoCraft est invalide."));
            return;
        }
        if (!adapt(preset->adjustment, space, mask)) {
            QMessageBox::warning(row, load->text(), QObject::tr("Les courbes du fichier ne correspondent pas aux couches disponibles."));
            return;
        }
        add(*preset, encode(*preset), true);
    });
    QObject::connect(remove, &QAction::triggered, row, [=] {
        const int index = names->currentIndex();
        if (index < kUser) return;
        auto entries = QSettings().value(kLibrary).toList();
        entries.removeOne(names->itemData(index));
        QSettings().setValue(kLibrary, entries);
        names->setCurrentIndex(kCustom);
        names->removeItem(index);
    });
}

void edited(QWidget* row)
{
    if (auto* names = row->findChild<QComboBox*>(QStringLiteral("curvePreset"))) names->setCurrentIndex(kCustom);
}

} // namespace curvepresets
