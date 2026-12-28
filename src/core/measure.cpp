#include "measure.h"
#include "number.h"

#include "colormanage.h"
#include "colormode.h"
#include "document.h"
#include "translate.h"

#include <algorithm>
#include <bit>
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
    // (« 100000 », jamais « 1e+05 » : PhotoCraft #7016)
    char a[400], b[400];
    const auto ea = std::to_chars(a, a + sizeof a, pixelLength, std::chars_format::fixed).ptr;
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

// Élément d'un pixel d'après ses voisins déjà numérotés (none : aucun), réunis
uint32_t join(std::vector<uint32_t>& parent, std::initializer_list<uint32_t> nb)
{
    constexpr uint32_t none = std::numeric_limits<uint32_t>::max();
    uint32_t best = none;
    for (uint32_t n : nb)
        if (n != none) best = std::min(best, root(parent, n));
    if (best == none) {
        parent.push_back(static_cast<uint32_t>(parent.size()));
        return parent.back();
    }
    for (uint32_t n : nb)
        if (n != none) parent[root(parent, n)] = best; // best est la plus petite des racines
    return best;
}

double grayRange(SampleType depth)
{
    return depth == SampleType::U8 ? 255.0 : depth == SampleType::U16 ? 32768.0 : 1.0;
}

// Un nombre pair de valeurs donne la plus basse des deux du milieu. En 8 bits, un nombre impair donne la valeur juste sous
// celle du milieu, et un seul pixel 0 : la plus petite valeur qui a sous elle ou à son niveau la moitié des pixels, arrondie
// vers le bas (PhotoCraft #30395) ; en 16 bits, celle du milieu. L'arrondi étant croissant, il suffit d'arrondir cette valeur.
// En 32 bits, un document RVB ou Niveaux de gris n'a pas de médiane (PhotoCraft #30397) ; les autres modes gardent les hautes
// lumières et font la moyenne des deux valeurs du milieu.
std::optional<double> median(std::vector<float>& v, PixelFormat format)
{
    const bool real = format.sample == SampleType::F32;
    if (real && (format.mode == ColorMode::Rgb || format.mode == ColorMode::Grayscale)) return std::nullopt;
    const size_t rank = format.sample == SampleType::U8 ? v.size() / 2 : (v.size() + 1) / 2;
    if (!rank) return 0;
    const auto mid = v.begin() + static_cast<std::ptrdiff_t>(rank - 1);
    std::nth_element(v.begin(), mid, v.end());
    const double g = *mid;
    if (real) return v.size() % 2 ? g : (g + *std::min_element(mid + 1, v.end())) / 2;
    const double scale = format.sample == SampleType::U16 ? 32768.0 : 65535.0;
    return std::round(std::clamp(g, 0.0, 1.0) * scale) / scale * grayRange(format.sample);
}

size_t grayBin(double raw, PixelFormat format)
{
    if (format.mode == ColorMode::Grayscale && format.sample == SampleType::F32 && raw > 1 && std::isfinite(raw))
        return static_cast<size_t>(std::fmod(std::round(raw * 255), 256));
    return static_cast<size_t>(std::lround(std::clamp(raw, 0.0, 1.0) * 255));
}

// Lire par bandes dans la profondeur du document. La valeur de gris porte sur la couleur droite,
// les histogrammes de couleur sur les couches fusionnées sur du blanc (encres inversées en CMJN).
bool readGray(const Document& doc, Rect r, std::vector<float>& gray, std::vector<std::vector<uint8_t>>& levels)
{
    const PixelFormat f = doc.color.format;
    const bool color = f.mode == ColorMode::Rgb || f.mode == ColorMode::Cmyk || f.mode == ColorMode::Lab;
    const size_t channels = color ? static_cast<size_t>(f.channels()) : 4;
    gray.resize(static_cast<size_t>(r.w) * r.h);
    std::shared_ptr<const ColorTransform> transform;
    if (color) {
        const bool hdr = f.sample == SampleType::F32;
        const auto src = documentProfile(doc.color);
        const auto dst = hdr ? linearGray() : workingProfile(ColorMode::Grayscale);
        transform = ColorTransform::make(hdr ? linearVariant(src) : src, dst, colorSettings().intent, colorSettings().blackPoint);
        if (!transform) return false;
        levels.assign(channels - 1, std::vector<uint8_t>(gray.size()));
    }
    const int rows = std::min(r.h, std::max(1, 262144 / r.w));
    std::vector<float> px(static_cast<size_t>(rows) * r.w * channels);
    for (int y = 0; y < r.h; y += rows) {
        const Rect band{r.x, r.y + y, r.w, std::min(rows, r.h - y)};
        if (color) doc.compositeChannels(band, px.data(), false);
        else doc.compositeNative(band, px.data());
        for (size_t j = 0; j < static_cast<size_t>(band.w) * band.h; ++j) {
            const size_t i = static_cast<size_t>(y) * r.w + j;
            const float* p = &px[j * channels];
            const float a = p[channels - 1];
            if (a <= 0) gray[i] = 1;
            else if (transform) transform->exact(p, &gray[i]);
            else if (f.mode == ColorMode::Grayscale) gray[i] = p[0];
            else gray[i] = 0.30f * p[0] + 0.59f * p[1] + 0.11f * p[2];
            for (size_t c = 0; c < levels.size(); ++c) {
                const float white = f.mode == ColorMode::Lab && c > 0 ? 128.f / 255.f : 1.f;
                const float value = f.mode == ColorMode::Cmyk ? 1 - p[c] * a : p[c] * a + white * (1 - a);
                levels[c][i] = static_cast<uint8_t>(std::lround(std::clamp(value, 0.f, 1.f) * 255));
            }
        }
    }
    return true;
}

} // namespace

std::vector<Feature> measureFeatures(const std::vector<bool>& mask, const std::vector<float>& gray, int w, int h, int ox, int oy,
                                     const std::vector<std::vector<uint8_t>>& levels, PixelFormat format)
{
    constexpr uint32_t none = std::numeric_limits<uint32_t>::max();
    // Éléments 4-connexes en deux passes (union-find) : deux carrés qui se touchent par un coin restent séparés. Les
    // pixels non sélectionnés forment des régions 8-connexes ; la région 0 est l'extérieur de l'image
    std::vector<uint32_t> label(static_cast<size_t>(w) * h, none), parent, region(label.size(), none), regionParent{0};
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            if (mask[i]) label[i] = join(parent, {x > 0 ? label[i - 1] : none, y > 0 ? label[i - w] : none});
            else
                region[i] = join(regionParent, {x == 0 || y == 0 || x + 1 == w || y + 1 == h ? 0 : none, x > 0 ? region[i - 1] : none, y > 0 ? region[i - w] : none,
                                                x > 0 && y > 0 ? region[i - w - 1] : none, y > 0 && x + 1 < w ? region[i - w + 1] : none});
        }
    for (uint32_t& r : region)
        if (r != none) r = root(regionParent, r);
    // Numéros compacts, dans l'ordre du premier pixel ; autour de l'élément : la région du pixel au-dessus de lui
    std::vector<uint32_t> index(parent.size(), none), around;
    for (size_t i = 0; i < label.size(); ++i) {
        if (label[i] == none) continue;
        const uint32_t r = root(parent, label[i]);
        if (index[r] == none) {
            index[r] = static_cast<uint32_t>(around.size());
            around.push_back(i < static_cast<size_t>(w) ? 0 : region[i - w]);
        }
        label[i] = index[r];
    }
    const uint32_t n = static_cast<uint32_t>(around.size());
    std::vector<Feature> feats(n);
    // Périmètre : carrés marchants sur la grille des centres des pixels, entourée de pixels non sélectionnés. Les trous
    // de l'élément comptent comme pleins : leurs bords n'ajoutent rien. Un coin compte entier (1) quand les coins aux
    // deux bouts de ses bords droits tournent comme lui (un rectangle), et coupé (√½) sur un bord en escalier
    const auto at = [&](int x, int y) { return x < 0 || y < 0 || x >= w || y >= h ? none : label[static_cast<size_t>(y) * w + x]; };
    const auto regionAt = [&](int x, int y) { return x < 0 || y < 0 || x >= w || y >= h ? 0u : region[static_cast<size_t>(y) * w + x]; };
    const auto cell = [&](int x, int y, uint32_t s) {
        unsigned m = 0;
        const int px[4] = {x, x + 1, x + 1, x}, py[4] = {y, y, y + 1, y + 1};
        for (unsigned i = 0; i < 4; ++i)
            if (at(px[i], py[i]) != none || regionAt(px[i], py[i]) != s) m |= 1u << i;
        return m;
    };
    const auto square = [&](int x, int y, unsigned m, uint32_t s) {
        constexpr struct {
            unsigned a, b;
            int dx, dy;
        } sides[4] = {{0, 1, 0, -1}, {1, 2, 1, 0}, {3, 2, 0, 1}, {0, 3, -1, 0}};
        for (const auto& e : sides) {
            if ((m >> e.a & 1) == (m >> e.b & 1)) continue; // le contour ne passe pas par ce côté
            unsigned end = 0;
            int cx = x, cy = y;
            do {
                cx += e.dx;
                cy += e.dy;
                end = cell(cx, cy, s);
            } while (end == 0b0011 || end == 0b0110 || end == 0b1100 || end == 0b1001);
            if (std::popcount(end) != std::popcount(m)) return false;
        }
        return true;
    };
    const double half = std::numbers::sqrt2 / 2;
    for (int y = -1; y < h; ++y)
        for (int x = -1; x < w; ++x) {
            const uint32_t c[4] = {at(x, y), at(x + 1, y), at(x + 1, y + 1), at(x, y + 1)};
            const uint32_t* f = std::find_if(c, c + 4, [](uint32_t v) { return v != none; });
            if (f == c + 4) continue;
            // Deux éléments qui se touchent par un coin : chacun est mesuré comme si l'autre n'était pas là
            const auto apart = [&](int a, int b) { return c[a] != none && c[b] != none && c[a] != c[b]; };
            if (apart(0, 2) || apart(1, 3)) {
                for (unsigned i = 0; i < 4; ++i)
                    if (c[i] != none) feats[c[i]].perimeter += square(x, y, 1u << i, around[c[i]]) ? 1 : half;
                continue;
            }
            const unsigned m = cell(x, y, around[*f]);
            double& p = feats[*f].perimeter;
            if (m == 0b0101 || m == 0b1010) p += 2 * half;
            else if (std::popcount(m) == 2) p += 1;
            else if (std::popcount(m) % 2) p += square(x, y, m, around[*f]) ? 1 : half;
        }
    // Surface, cadre et valeurs de gris
    std::vector<double> sums(n, 0);
    const double range = grayRange(format.sample);
    const bool whole = format.sample == SampleType::U16 || (format.sample == SampleType::U8 && format.mode == ColorMode::Grayscale);
    std::vector<std::vector<float>> values(n);
    for (Feature& f : feats) {
        f.grayMin = std::numeric_limits<double>::max();
        f.grayMax = std::numeric_limits<double>::lowest();
        f.histograms.assign(!levels.empty() ? levels.size() : !gray.empty(), std::vector<uint64_t>(256, 0));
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
                const float raw = gray[static_cast<size_t>(y) * w + x];
                // Le journal arrondit chaque gris 16 bits avant la moyenne, mais classe la valeur brute (#16582) ; en Niveaux
                // de gris 8 bits aussi. Les niveaux entiers s'ajoutent exactement (#30403).
                const double level = std::round(std::clamp(static_cast<double>(raw), 0.0, 1.0) * range), g = whole ? level / range : raw;
                f.grayMin = std::min(f.grayMin, g);
                f.grayMax = std::max(f.grayMax, g);
                sums[l] += whole ? level : g;
                if (levels.empty()) f.histograms[0][grayBin(raw, format)]++;
                values[l].push_back(raw);
            }
            for (size_t k = 0; k < levels.size(); ++k) f.histograms[k][levels[k][static_cast<size_t>(y) * w + x]]++;
        }
    for (uint32_t i = 0; i < n; ++i) {
        Feature& f = feats[i];
        if (gray.empty()) {
            f.grayMin = f.grayMax = 0;
            continue;
        }
        f.grayMean = sums[i] / std::max(1.0, f.area) * (whole ? 1 : range);
        f.grayMin *= range;
        f.grayMax *= range;
        f.grayMedian = median(values[i], format);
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
            for (int x = 0; x < r.w; ++x) mask[static_cast<size_t>(y) * r.w + x] = row[static_cast<size_t>(x)] >= 127;
        }
    }
    std::vector<float> gray;
    std::vector<std::vector<uint8_t>> levels;
    if (withGray && !readGray(doc, r, gray, levels)) return std::nullopt;
    SelectionMeasure out;
    out.features = measureFeatures(mask, gray, r.w, r.h, r.x, r.y, levels, doc.color.format);
    if (out.features.empty()) return std::nullopt;
    // Résumé : surfaces et périmètres additionnés, moyenne pondérée par la surface, médiane de tous les pixels
    Feature& s = out.summary;
    s.histograms.assign(out.features.front().histograms.size(), std::vector<uint64_t>(256, 0));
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
        for (size_t c = 0; c < s.histograms.size(); ++c)
            for (size_t k = 0; k < 256; ++k) s.histograms[c][k] += f.histograms[c][k];
    }
    s.grayMean = weighted / std::max(1.0, s.area);
    if (withGray) {
        size_t used = 0;
        for (size_t i = 0; i < count; ++i)
            if (mask[i]) gray[used++] = gray[i];
        gray.resize(used);
        s.grayMedian = median(gray, doc.color.format);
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

// Aire : six chiffres significatifs, jamais moins de quatre décimales ni plus de 400 ; 0 et les valeurs non finies telles
// quelles (PhotoCraft #24928, round_area)
double roundArea(double v)
{
    if (!std::isfinite(v) || v == 0) return v;
    const int decimals = static_cast<int>(std::clamp(5 - std::floor(std::log10(std::abs(v))), 4.0, 400.0));
    char buf[720];
    const auto [end, ec] = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::fixed, decimals);
    if (ec != std::errc()) return v;
    double r = v;
    std::from_chars(buf, end, r);
    return r;
}

std::string sourceName(MeasureSource s)
{
    switch (s) {
    case MeasureSource::Ruler: return img::translate("core", "Outil Règle");
    case MeasureSource::Count: return img::translate("core", "Outil Compteur");
    default: return img::translate("core", "Sélection");
    }
}

void featureValues(LogRow& row, const Feature& f, double factor)
{
    auto& v = row.values;
    v[DataPoint::Area] = roundArea(f.area * factor * factor);
    v[DataPoint::Perimeter] = round4(f.perimeter * factor);
    v[DataPoint::Circularity] = round4(f.circularity());
    v[DataPoint::Height] = round4(f.bounds.h * factor);
    v[DataPoint::Width] = round4(f.bounds.w * factor);
    v[DataPoint::GrayMin] = round4(f.grayMin);
    v[DataPoint::GrayMax] = round4(f.grayMax);
    v[DataPoint::GrayMean] = round4(f.grayMean);
    // Sans médiane, la colonne reste, sa cellule est vide
    if (f.grayMedian) v[DataPoint::GrayMedian] = round4(*f.grayMedian);
    else v[DataPoint::GrayMedian] = std::string();
    v[DataPoint::IntegratedDensity] = round4(f.area * f.grayMean);
    v[DataPoint::Histogram] = f.histograms;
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
    size_t counted = 0, visible = 0;
    for (const CountGroup& g : doc.countGroups) {
        counted += g.points.size();
        if (g.visible) visible += g.points.size(); // un groupe masqué n'est pas enregistré
    }
    MeasureSource source = MeasureSource::Selection;
    if (wanted) source = *wanted;
    else if (!doc.selection().empty()) source = MeasureSource::Selection;
    else if (ruler) source = MeasureSource::Ruler;
    else if (counted > 0) source = MeasureSource::Count;
    else return img::translate("core", "Aucune sélection, ligne de règle ni repère de comptage à mesurer.");
    // Le numéro n'est pris qu'une fois les lignes faites : une mesure qui échoue n'use pas d'étiquette
    int& counter = source == MeasureSource::Ruler ? nextRuler : source == MeasureSource::Count ? nextCount : nextMeasurement;
    const std::string label = img::arg(source == MeasureSource::Ruler   ? img::translate("core", "Règle %1")
                                       : source == MeasureSource::Count ? img::translate("core", "Comptage %1")
                                                                        : img::translate("core", "Mesure %1"),
                                       std::to_string(counter + 1));
    const double factor = doc.scale.factor();
    const auto base = [&](const std::string& name) {
        LogRow r;
        r.values[DataPoint::Label] = name;
        r.values[DataPoint::DateTime] = dateTime;
        r.values[DataPoint::Document] = documentName;
        r.values[DataPoint::Source] = sourceName(source);
        r.values[DataPoint::Scale] = doc.scale.describe();
        r.values[DataPoint::ScaleUnits] = doc.scale.units;
        if (const double f = doc.scale.pixelLength / doc.scale.logicalLength; std::isfinite(f) && f > 0) r.values[DataPoint::ScaleFactor] = f; // pixels par unité logique ; vide : échelle non valable
        return r;
    };
    std::vector<LogRow> made;
    switch (source) {
    case MeasureSource::Selection: {
        bool gray = false;
        for (DataPoint p : {DataPoint::GrayMin, DataPoint::GrayMax, DataPoint::GrayMean, DataPoint::GrayMedian, DataPoint::IntegratedDensity, DataPoint::Histogram})
            gray = gray || enabled(p);
        const auto m = measureSelection(doc, gray);
        made.push_back(base(label));
        made.back().values[DataPoint::Count] = m ? static_cast<double>(m->features.size()) : 0.0;
        if (!m) break; // une sélection trop faible pour former un élément : une ligne, sans mesure
        featureValues(made.back(), m->summary, factor);
        if (m->features.size() > 1)
            for (size_t i = 0; i < m->features.size(); ++i) {
                made.push_back(base(img::arg(img::translate("core", "Élément %1"), std::to_string(i + 1))));
                featureValues(made.back(), m->features[i], factor); // le nombre reste vide
            }
        break;
    }
    case MeasureSource::Ruler: {
        if (!ruler) return img::translate("core", "Il n'y a pas de ligne de règle à mesurer.");
        const auto length = [&](const auto& end) { return std::hypot(end.x - ruler->start.x, end.y - ruler->start.y); };
        const auto row = [&](const std::string& name, std::optional<double> count, double pixels, double angle) {
            made.push_back(base(name));
            if (count) made.back().values[DataPoint::Count] = *count;
            made.back().values[DataPoint::Length] = round4(pixels * factor);
            made.back().values[DataPoint::Angle] = angle;
        };
        if (!ruler->protractor) {
            row(label, 1.0, length(ruler->end), round4(rulerAngle(*ruler)));
            break;
        }
        // Rapporteur : le total et l'angle entre les branches, puis chaque branche et sa direction, à six décimales (PhotoCraft #16511)
        const auto round6 = [](double v) { return std::round(v * 1e6) / 1e6; };
        const auto& far = *ruler->protractor;
        RulerLine second = *ruler, first = *ruler;
        first.protractor.reset();
        second.protractor.reset();
        second.end.x = far.x;
        second.end.y = far.y;
        const auto leg = [&](int k) { return label + " - " + img::arg(img::translate("core", "Élément %1"), std::to_string(k)); };
        row(label, 2.0, length(ruler->end) + length(far), round6(rulerAngle(*ruler)));
        row(leg(1), std::nullopt, length(ruler->end), round6(rulerAngle(first)));
        row(leg(2), std::nullopt, length(far), round6(rulerAngle(second)));
        break;
    }
    case MeasureSource::Count:
        if (!counted) return img::translate("core", "Il n'y a pas de repère de comptage à mesurer.");
        made.push_back(base(label));
        made.back().values[DataPoint::Count] = static_cast<double>(visible);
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
    ++counter;
    for (LogRow& r : made) {
        r.id = ++nextRow;
        rows.push_back(std::move(r));
    }
    return {};
}

static std::vector<DataPoint> logColumns(const MeasurementLog& log, const std::vector<const LogRow*>& rows)
{
    std::vector<DataPoint> out;
    if (rows.empty()) return out;
    for (int i = 0; i < kDataPointCount; ++i) {
        const auto p = static_cast<DataPoint>(i);
        if (log.enabled(p) || std::any_of(rows.begin(), rows.end(), [&](const LogRow* r) { return r->values.contains(p); })) out.push_back(p);
    }
    return out;
}

std::vector<DataPoint> MeasurementLog::columns() const
{
    std::vector<const LogRow*> all;
    for (const LogRow& r : rows) all.push_back(&r);
    return logColumns(*this, all);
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
    // Histogramme : les niveaux séparés par des espaces, les couches par des points-virgules
    std::string out;
    for (const auto& channel : std::get<std::vector<std::vector<uint64_t>>>(v)) {
        if (!out.empty()) out += "; ";
        for (size_t i = 0; i < channel.size(); ++i) out += (i ? " " : "") + std::to_string(channel[i]);
    }
    return out;
}

static std::string delimitedRows(const MeasurementLog& log, const std::vector<uint64_t>& ids, char separator)
{
    const auto field = [separator](const MeasureValue& v) {
        std::string s = formatMeasure(v);
        if (std::holds_alternative<std::string>(v)) {
            // Un texte qu'un tableur lirait comme une formule reçoit une apostrophe (injection CSV, règle de PhotoCraft)
            const size_t i = s.find_first_not_of(' ');
            const std::string t = i == std::string::npos ? std::string() : s.substr(i);
            const auto starts = [&](const char* p) { return t.rfind(p, 0) == 0; };
            bool formula = !t.empty() && (t[0] == '=' || t[0] == '@' || t[0] == '\t' || t[0] == '\r' || t[0] == '\n' || starts("\xEF\xBC\x9D") || starts("\xEF\xBC\xA0"));
            if (!formula && !t.empty() && (t[0] == '+' || t[0] == '-' || starts("\xEF\xBC\x8B") || starts("\xEF\xBC\x8D"))) {
                double ignored = 0;
                formula = !parseDecimal(t, ignored);
            }
            if (formula) s = "'" + s;
        }
        if (s.find(separator) != std::string::npos || s.find_first_of("\"\n\r") != std::string::npos) {
            std::string q = "\"";
            for (char c : s) q += c == '"' ? std::string("\"\"") : std::string(1, c);
            return q + "\"";
        }
        return s;
    };
    std::vector<const LogRow*> chosen;
    for (const LogRow& r : log.rows)
        if (ids.empty() || std::find(ids.begin(), ids.end(), r.id) != ids.end()) chosen.push_back(&r);
    const std::vector<DataPoint> cols = logColumns(log, chosen);
    std::string out;
    for (size_t i = 0; i < cols.size(); ++i) {
        if (i) out += separator;
        out += field(dataPointName(cols[i]));
    }
    out += '\n';
    for (const LogRow* r : chosen) {
        const size_t start = out.size();
        for (size_t i = 0; i < cols.size(); ++i) {
            if (i) out += separator;
            const auto it = r->values.find(cols[i]);
            if (it != r->values.end()) out += field(it->second);
        }
        if (out.size() == start && !cols.empty()) out += "\"\""; // une seule cellule vide ferait une ligne vide, que les lecteurs sautent
        out += '\n';
    }
    return out;
}

std::string MeasurementLog::csv(const std::vector<uint64_t>& ids) const
{
    return delimitedRows(*this, ids, ',');
}

std::string MeasurementLog::tsv(const std::vector<uint64_t>& ids) const
{
    return delimitedRows(*this, ids, '\t');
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
    const double marginX = std::max(2.0, std::round(w * 0.05)), marginY = std::max(2.0, std::round(h * 0.05));
    const double barH = std::min(std::max(std::round(fontPx / 4), 4.0), h / 4);
    const double textH = showText && !textTop ? fontPx * 2.25 : 0;
    // La barre reste sur l'image quand le texte dessous ne tient pas ; une barre presque aussi large que l'image
    // est ramenée depuis le bord droit (règles de PhotoCraft)
    const double y = std::max(0.0, h - marginY - barH - textH);
    const double x = std::min(marginX, w - px);
    const int x0 = static_cast<int>(std::lround(x)), y0 = static_cast<int>(std::lround(y));
    return Rect{x0, y0, static_cast<int>(std::lround(x + px)) - x0, static_cast<int>(std::lround(y + barH)) - y0};
}

double scaleTextBaseline(const Document& doc, const Rect& bar, double fontPx, bool textTop)
{
    if (textTop) return bar.y - fontPx * 0.3;
    const double margin = std::max(2.0, std::round(doc.height() * 0.05));
    return std::min(bar.bottom() + fontPx * 2, std::max(doc.height() - margin - fontPx * 0.25, bar.bottom() + fontPx));
}

} // namespace img
