#include "measure.h"

#include "document.h"
#include "translate.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <numbers>

namespace img {

std::string MeasurementScale::describe() const
{
    // Comme PhotoCraft : la longueur en pixels sans décimales inutiles, la longueur logique à 4 décimales ; point décimal
    // quelle que soit la langue (std::to_chars ne suit pas la locale)
    char a[64], b[64];
    const auto ea = std::to_chars(a, a + sizeof a, pixelLength).ptr;
    const auto eb = std::to_chars(b, b + sizeof b, logicalLength, std::chars_format::fixed, 4).ptr;
    return std::string(a, ea) + " pixels = " + std::string(b, eb) + " " + units;
}

double Feature::circularity() const
{
    return perimeter > 0 ? std::min(1.0, 4 * std::numbers::pi * area / (perimeter * perimeter)) : 0.0;
}

namespace {

uint32_t root(std::vector<uint32_t>& parent, uint32_t i)
{
    while (parent[i] != i) {
        parent[i] = parent[parent[i]];
        i = parent[i];
    }
    return i;
}

double median(std::vector<uint16_t>& v)
{
    if (v.empty()) return 0;
    const size_t mid = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(mid), v.end());
    double m = v[mid];
    if (v.size() % 2 == 0) m = (m + *std::max_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(mid))) / 2;
    return m / 65535.0;
}

} // namespace

std::vector<Feature> measureFeatures(const std::vector<bool>& mask, const std::vector<float>& gray, int w, int h, int ox, int oy)
{
    constexpr uint32_t none = std::numeric_limits<uint32_t>::max();
    // Composantes 8-connexes en deux passes (union-find)
    std::vector<uint32_t> label(static_cast<size_t>(w) * h, none), parent;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            if (!mask[i]) continue;
            uint32_t nb[4] = {none, none, none, none};
            if (x > 0) nb[0] = label[i - 1];
            if (y > 0) {
                nb[1] = label[i - w];
                if (x > 0) nb[2] = label[i - w - 1];
                if (x + 1 < w) nb[3] = label[i - w + 1];
            }
            uint32_t best = none;
            for (uint32_t n : nb)
                if (n != none) best = std::min(best, root(parent, n));
            if (best == none) {
                best = static_cast<uint32_t>(parent.size());
                parent.push_back(best);
            } else {
                for (uint32_t n : nb)
                    if (n != none) {
                        const uint32_t r = root(parent, n);
                        if (r != best) {
                            const uint32_t a = std::min(r, best), b = std::max(r, best);
                            parent[b] = a;
                            best = a;
                        }
                    }
            }
            label[i] = best;
        }
    // Numéros compacts, dans l'ordre du premier pixel
    std::vector<uint32_t> index(parent.size(), none);
    uint32_t n = 0;
    for (uint32_t& l : label) {
        if (l == none) continue;
        const uint32_t r = root(parent, l);
        if (index[r] == none) index[r] = n++;
        l = index[r];
    }
    std::vector<Feature> feats(n);
    // Périmètre : carrés marchants sur la grille des centres des pixels, entourée de pixels non sélectionnés
    const auto at = [&](int x, int y) { return x < 0 || y < 0 || x >= w || y >= h ? none : label[static_cast<size_t>(y) * w + x]; };
    const double half = std::numbers::sqrt2 / 2;
    for (int y = -1; y < h; ++y)
        for (int x = -1; x < w; ++x) {
            const uint32_t c[4] = {at(x, y), at(x + 1, y), at(x + 1, y + 1), at(x, y + 1)};
            int inside = 0;
            for (uint32_t v : c) inside += v != none;
            double len = 0;
            if (inside == 1 || inside == 3) len = half;
            else if (inside == 2) len = (c[0] != none) == (c[2] != none) ? 2 * half : 1.0;
            if (len > 0)
                for (uint32_t v : c)
                    if (v != none) {
                        feats[v].perimeter += len;
                        break;
                    }
        }
    // Surface, cadre et valeurs de gris
    std::vector<double> sums(n, 0);
    std::vector<std::vector<uint16_t>> values(n);
    for (Feature& f : feats) {
        f.grayMin = std::numeric_limits<double>::max();
        f.grayMax = std::numeric_limits<double>::lowest();
    }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const uint32_t l = label[static_cast<size_t>(y) * w + x];
            if (l == none) continue;
            Feature& f = feats[l];
            f.area += 1;
            const Rect r{x + ox, y + oy, 1, 1};
            f.bounds = f.bounds.empty() ? r : f.bounds.united(r);
            if (!gray.empty()) {
                const double g = gray[static_cast<size_t>(y) * w + x];
                f.grayMin = std::min(f.grayMin, g);
                f.grayMax = std::max(f.grayMax, g);
                sums[l] += g;
                f.histogram[static_cast<size_t>(std::lround(std::clamp(g, 0.0, 1.0) * 255))]++;
                values[l].push_back(static_cast<uint16_t>(std::lround(std::clamp(g, 0.0, 1.0) * 65535)));
            }
        }
    for (uint32_t i = 0; i < n; ++i) {
        Feature& f = feats[i];
        if (gray.empty()) {
            f.grayMin = f.grayMax = 0;
            continue;
        }
        f.grayMean = sums[i] / std::max(1.0, f.area) * 255;
        f.grayMin *= 255;
        f.grayMax *= 255;
        f.grayMedian = median(values[i]) * 255;
    }
    return feats;
}

std::optional<SelectionMeasure> measureSelection(const Document& doc, bool withGray)
{
    const Mask& sel = doc.selection();
    const bool all = sel.empty();
    const Rect r = all ? doc.bounds() : sel.bounds().intersected(doc.bounds());
    if (r.empty()) return std::nullopt;
    const size_t count = static_cast<size_t>(r.w) * r.h;
    std::vector<bool> mask(count, all);
    if (!all) {
        std::vector<uint8_t> row(static_cast<size_t>(r.w));
        for (int y = 0; y < r.h; ++y) {
            sel.readRow(r.y + y, r.x, r.w, row.data());
            for (int x = 0; x < r.w; ++x) mask[static_cast<size_t>(y) * r.w + x] = row[static_cast<size_t>(x)] >= 128;
        }
    }
    std::vector<float> gray;
    if (withGray) {
        std::vector<uint8_t> px(count * 4);
        doc.composite(r, px.data(), static_cast<std::ptrdiff_t>(r.w) * 4);
        gray.resize(count);
        for (size_t i = 0; i < count; ++i) {
            const uint8_t* p = &px[i * 4];
            const float a = p[3] / 255.f;
            const auto c = [&](int k) { return a > 0 ? std::min(1.f, p[k] / 255.f / a) : 0.f; }; // couleurs non prémultipliées
            gray[i] = 0.30f * c(0) + 0.59f * c(1) + 0.11f * c(2);
        }
    }
    SelectionMeasure out;
    out.features = measureFeatures(mask, gray, r.w, r.h, r.x, r.y);
    if (out.features.empty()) return std::nullopt;
    // Résumé : surfaces et périmètres additionnés, moyenne pondérée par la surface, médiane de tous les pixels
    Feature& s = out.summary;
    s.grayMin = std::numeric_limits<double>::max();
    s.grayMax = std::numeric_limits<double>::lowest();
    double weighted = 0;
    for (const Feature& f : out.features) {
        s.area += f.area;
        s.perimeter += f.perimeter;
        s.bounds = s.bounds.empty() ? f.bounds : s.bounds.united(f.bounds);
        s.grayMin = std::min(s.grayMin, f.grayMin);
        s.grayMax = std::max(s.grayMax, f.grayMax);
        weighted += f.grayMean * f.area;
        for (size_t k = 0; k < 256; ++k) s.histogram[k] += f.histogram[k];
    }
    s.grayMean = weighted / std::max(1.0, s.area);
    if (withGray) {
        std::vector<uint16_t> v;
        for (size_t i = 0; i < count; ++i)
            if (mask[i]) v.push_back(static_cast<uint16_t>(std::lround(std::clamp(gray[i], 0.f, 1.f) * 65535)));
        s.grayMedian = median(v) * 255;
    } else {
        s.grayMin = s.grayMax = 0;
    }
    return out;
}

// ---------------------------------------------------------------- journal des mesures

namespace {

constexpr const char* kKeys[kDataPointCount] = {
    "label",
    "dateTime",
    "document",
    "source",
    "scale",
    "scaleUnits",
    "scaleFactor",
    "count",
    "area",
    "perimeter",
    "circularity",
    "height",
    "width",
    "grayMin",
    "grayMax",
    "grayMean",
    "grayMedian",
    "integratedDensity",
    "histogram",
    "length",
    "angle",
};

double round4(double v) { return std::round(v * 10000) / 10000; }

std::string sourceName(MeasureSource s)
{
    switch (s) {
    case MeasureSource::Ruler: return img::translate("core", "Outil Règle");
    case MeasureSource::Count: return img::translate("core", "Outil Comptage");
    default: return img::translate("core", "Sélection");
    }
}

void featureValues(LogRow& row, const Feature& f, size_t count, double factor)
{
    auto& v = row.values;
    v[DataPoint::Count] = static_cast<double>(count);
    v[DataPoint::Area] = round4(f.area * factor * factor);
    v[DataPoint::Perimeter] = round4(f.perimeter * factor);
    v[DataPoint::Circularity] = round4(f.circularity());
    v[DataPoint::Height] = round4(f.bounds.h * factor);
    v[DataPoint::Width] = round4(f.bounds.w * factor);
    v[DataPoint::GrayMin] = round4(f.grayMin);
    v[DataPoint::GrayMax] = round4(f.grayMax);
    v[DataPoint::GrayMean] = round4(f.grayMean);
    v[DataPoint::GrayMedian] = round4(f.grayMedian);
    v[DataPoint::IntegratedDensity] = round4(f.area * f.grayMean);
    v[DataPoint::Histogram] = std::vector<uint64_t>(f.histogram.begin(), f.histogram.end());
}

} // namespace

const char* dataPointKey(DataPoint p) { return kKeys[static_cast<size_t>(p)]; }

std::string dataPointName(DataPoint p)
{
    switch (p) {
    case DataPoint::Label: return img::translate("core", "Étiquette");
    case DataPoint::DateTime: return img::translate("core", "Date et heure");
    case DataPoint::Document: return img::translate("core", "Document");
    case DataPoint::Source: return img::translate("core", "Source");
    case DataPoint::Scale: return img::translate("core", "Échelle");
    case DataPoint::ScaleUnits: return img::translate("core", "Unités d'échelle");
    case DataPoint::ScaleFactor: return img::translate("core", "Facteur d'échelle");
    case DataPoint::Count: return img::translate("core", "Nombre");
    case DataPoint::Area: return img::translate("core", "Surface");
    case DataPoint::Perimeter: return img::translate("core", "Périmètre");
    case DataPoint::Circularity: return img::translate("core", "Circularité");
    case DataPoint::Height: return img::translate("core", "Hauteur");
    case DataPoint::Width: return img::translate("core", "Largeur");
    case DataPoint::GrayMin: return img::translate("core", "Valeur de gris (minimale)");
    case DataPoint::GrayMax: return img::translate("core", "Valeur de gris (maximale)");
    case DataPoint::GrayMean: return img::translate("core", "Valeur de gris (moyenne)");
    case DataPoint::GrayMedian: return img::translate("core", "Valeur de gris (médiane)");
    case DataPoint::IntegratedDensity: return img::translate("core", "Densité intégrée");
    case DataPoint::Histogram: return img::translate("core", "Histogramme");
    case DataPoint::Length: return img::translate("core", "Longueur");
    case DataPoint::Angle: return img::translate("core", "Angle");
    }
    return {};
}

std::vector<DataPoint> availableDataPoints(MeasureSource s)
{
    std::vector<DataPoint> out;
    for (int i = 0; i <= static_cast<int>(DataPoint::ScaleFactor); ++i) out.push_back(static_cast<DataPoint>(i));
    switch (s) {
    case MeasureSource::Selection:
        for (int i = static_cast<int>(DataPoint::Count); i <= static_cast<int>(DataPoint::Histogram); ++i) out.push_back(static_cast<DataPoint>(i));
        break;
    case MeasureSource::Ruler: out.insert(out.end(), {DataPoint::Count, DataPoint::Length, DataPoint::Angle}); break;
    case MeasureSource::Count: out.push_back(DataPoint::Count); break;
    }
    return out;
}

double rulerAngle(const RulerLine& r)
{
    const double dx = r.end.x - r.start.x, dy = r.end.y - r.start.y;
    double a = std::atan2(-dy, dx) * 180 / std::numbers::pi;
    if (r.protractor) {
        const double ex = r.protractor->x - r.start.x, ey = r.protractor->y - r.start.y;
        a = std::abs(a - std::atan2(-ey, ex) * 180 / std::numbers::pi);
        if (a > 180) a = 360 - a;
    }
    return a;
}

std::string MeasurementLog::record(const Document& doc, const std::string& documentName, const std::string& dateTime,
                                   const std::optional<RulerLine>& ruler, std::optional<MeasureSource> wanted)
{
    size_t counted = 0;
    for (const CountGroup& g : doc.countGroups) counted += g.points.size();
    MeasureSource source = MeasureSource::Selection;
    if (wanted) source = *wanted;
    else if (!doc.selection().empty()) source = MeasureSource::Selection;
    else if (ruler) source = MeasureSource::Ruler;
    else if (counted > 0) source = MeasureSource::Count;
    // Le numéro n'est pris qu'une fois les lignes faites : une mesure qui échoue n'use pas d'étiquette
    const std::string label = img::arg(source == MeasureSource::Count ? img::translate("core", "Comptage %1") : img::translate("core", "Mesure %1"), std::to_string(nextMeasurement + 1));
    const double factor = doc.scale.factor();
    const auto base = [&](const std::string& name) {
        LogRow r;
        r.values[DataPoint::Label] = name;
        r.values[DataPoint::DateTime] = dateTime;
        r.values[DataPoint::Document] = documentName;
        r.values[DataPoint::Source] = sourceName(source);
        r.values[DataPoint::Scale] = doc.scale.describe();
        r.values[DataPoint::ScaleUnits] = doc.scale.units;
        r.values[DataPoint::ScaleFactor] = factor;
        return r;
    };
    std::vector<LogRow> made;
    switch (source) {
    case MeasureSource::Selection: {
        bool gray = false;
        for (DataPoint p : {DataPoint::GrayMin, DataPoint::GrayMax, DataPoint::GrayMean, DataPoint::GrayMedian, DataPoint::IntegratedDensity, DataPoint::Histogram})
            gray = gray || enabled(p);
        const auto m = measureSelection(doc, gray);
        if (!m) return img::translate("core", "La sélection est vide.");
        made.push_back(base(label));
        featureValues(made.back(), m->summary, m->features.size(), factor);
        if (m->features.size() > 1)
            for (size_t i = 0; i < m->features.size(); ++i) {
                made.push_back(base(img::arg(img::translate("core", "Élément %1"), std::to_string(i + 1))));
                featureValues(made.back(), m->features[i], 1, factor);
            }
        break;
    }
    case MeasureSource::Ruler: {
        if (!ruler) return img::translate("core", "Il n'y a pas de ligne de règle à mesurer.");
        made.push_back(base(label));
        made.back().values[DataPoint::Count] = 1.0;
        made.back().values[DataPoint::Length] = round4(std::hypot(ruler->end.x - ruler->start.x, ruler->end.y - ruler->start.y) * factor);
        made.back().values[DataPoint::Angle] = round4(rulerAngle(*ruler));
        break;
    }
    case MeasureSource::Count:
        made.push_back(base(label));
        made.back().values[DataPoint::Count] = static_cast<double>(counted);
        break;
    }
    // Seuls les points de données choisis et proposés par la source sont gardés ; aucun : l'alerte de Photoshop
    const std::vector<DataPoint> offered = availableDataPoints(source);
    bool any = false;
    for (LogRow& r : made) {
        std::erase_if(r.values, [&](const auto& kv) { return !enabled(kv.first) || std::find(offered.begin(), offered.end(), kv.first) == offered.end(); });
        any = any || !r.values.empty();
    }
    if (!any)
        return img::arg(img::translate("core", "Aucun point de données de mesure n'est actuellement activé pour : %1.\n"
                                               "Les points de données doivent être définis avant de pouvoir enregistrer des mesures."),
                        sourceName(source));
    ++nextMeasurement;
    for (LogRow& r : made) {
        r.id = ++nextRow;
        rows.push_back(std::move(r));
    }
    return {};
}

std::vector<DataPoint> MeasurementLog::columns() const
{
    std::vector<DataPoint> out;
    for (int i = 0; i < kDataPointCount; ++i) {
        const auto p = static_cast<DataPoint>(i);
        if (std::any_of(rows.begin(), rows.end(), [&](const LogRow& r) { return r.values.contains(p); })) out.push_back(p);
    }
    return out;
}

void MeasurementLog::remove(const std::vector<uint64_t>& ids)
{
    std::erase_if(rows, [&](const LogRow& r) { return std::find(ids.begin(), ids.end(), r.id) != ids.end(); });
}

std::string formatMeasure(const MeasureValue& v)
{
    if (const double* d = std::get_if<double>(&v)) {
        char b[64];
        std::string s(b, std::to_chars(b, b + sizeof b, *d, std::chars_format::fixed, 4).ptr);
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
        return s == "-0" ? "0" : s;
    }
    if (const auto* t = std::get_if<std::string>(&v)) return *t;
    std::string out;
    for (uint64_t n : std::get<std::vector<uint64_t>>(v)) {
        if (!out.empty()) out += ' ';
        out += std::to_string(n);
    }
    return out;
}

std::string MeasurementLog::csv(const std::vector<uint64_t>& ids) const
{
    const auto field = [](const MeasureValue& v) {
        std::string s = formatMeasure(v);
        if (std::holds_alternative<std::string>(v)) {
            // Un texte qu'un tableur lirait comme une formule reçoit une apostrophe (injection CSV, règle de PhotoCraft)
            const size_t i = s.find_first_not_of(' ');
            const std::string t = i == std::string::npos ? std::string() : s.substr(i);
            const auto starts = [&](const char* p) { return t.rfind(p, 0) == 0; };
            bool formula = !t.empty() && (t[0] == '=' || t[0] == '@' || t[0] == '\t' || t[0] == '\r' || t[0] == '\n' || starts("\xEF\xBC\x9D") || starts("\xEF\xBC\xA0"));
            if (!formula && !t.empty() && (t[0] == '+' || t[0] == '-' || starts("\xEF\xBC\x8B") || starts("\xEF\xBC\x8D"))) {
                char* end = nullptr;
                std::strtod(t.c_str(), &end);
                formula = !end || *end != 0;
            }
            if (formula) s = "'" + s;
        }
        if (s.find_first_of(",\"\n\r") != std::string::npos) {
            std::string q = "\"";
            for (char c : s) q += c == '"' ? std::string("\"\"") : std::string(1, c);
            return q + "\"";
        }
        return s;
    };
    std::vector<const LogRow*> chosen;
    for (const LogRow& r : rows)
        if (ids.empty() || std::find(ids.begin(), ids.end(), r.id) != ids.end()) chosen.push_back(&r);
    std::vector<DataPoint> cols;
    for (int i = 0; i < kDataPointCount; ++i) {
        const auto p = static_cast<DataPoint>(i);
        if (std::any_of(chosen.begin(), chosen.end(), [&](const LogRow* r) { return r->values.contains(p); })) cols.push_back(p);
    }
    std::string out;
    for (size_t i = 0; i < cols.size(); ++i) out += (i ? "," : "") + field(dataPointName(cols[i]));
    out += '\n';
    for (const LogRow* r : chosen) {
        for (size_t i = 0; i < cols.size(); ++i) {
            if (i) out += ',';
            const auto it = r->values.find(cols[i]);
            if (it != r->values.end()) out += field(it->second);
        }
        out += '\n';
    }
    return out;
}

double niceScaleLength(const Document& doc)
{
    const double target = doc.width() / 5.0 * doc.scale.factor();
    const double e = std::pow(10.0, std::floor(std::log10(target)));
    for (double m : {5.0, 2.0, 1.0})
        if (m * e <= target) return m * e;
    return e;
}

std::optional<Rect> scaleBarRect(const Document& doc, double length, double fontPx, bool showText, bool textTop)
{
    const double px = length / doc.scale.factor(), w = doc.width(), h = doc.height();
    if (!(length > 0) || !std::isfinite(length) || px < 1 || px > w || h < 8) return std::nullopt;
    const double margin = std::max(2.0, std::round(std::min(w, h) * 0.03));
    const double barH = std::clamp(std::round(fontPx / 4), 2.0, h / 4);
    const double textH = showText ? fontPx * 1.25 : 0;
    // La barre reste sur l'image quand le texte dessous ne tient pas ; une barre presque aussi large que l'image
    // est ramenée depuis le bord droit (règles de PhotoCraft)
    const double y = std::max(0.0, textTop ? h - margin - barH : h - margin - barH - textH);
    const double x = std::min(margin, w - px);
    const int x0 = static_cast<int>(std::lround(x)), y0 = static_cast<int>(std::lround(y));
    return Rect{x0, y0, static_cast<int>(std::lround(x + px)) - x0, static_cast<int>(std::lround(y + barH)) - y0};
}

} // namespace img
