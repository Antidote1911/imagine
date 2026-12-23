// Disposition Bloc du texte dynamique, d'après PhotoCraft (crates/text/src/layout/block.rs)
#include "textblock.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace img::block {

namespace {

constexpr size_t kMaxBalancedWords = 256, kMaxLineWords = 64;
constexpr int kWidthSteps = 32;
constexpr double kHeightEps = 0.5;     // dépassement admis du cadre
constexpr double kMinLineShare = 0.35; // ligne la plus courte, en part de la largeur visée
constexpr double kMaxContrast = 3;     // rapport de deux lignes voisines qui compte encore
constexpr double kBaseGap = 0.11;      // intervalle à 0 % d'interligne, en part de la hauteur de la ligne

// Remplit chaque ligne jusqu'à w ; rend les fins de ligne
std::vector<size_t> greedyBreaks(const Segment& s, double w)
{
    std::vector<size_t> ends;
    double width = 0;
    for (size_t i = 0; i < s.words.size(); ++i) {
        const Word& word = s.words[i];
        if (i > 0 && width + word.lead + word.width > w) {
            ends.push_back(i);
            width = word.width;
        } else {
            width += word.lead + word.width;
        }
    }
    ends.push_back(s.words.size());
    return ends;
}

// Des lignes proches de w sans le dépasser, longues et courtes en alternance : par programmation dynamique sur (fin de la
// ligne, nombre de mots). Une ligne coûte ln²(largeur / w), un changement de largeur rapporte |ln du rapport|
std::vector<size_t> balancedBreaks(const Segment& s, double w)
{
    constexpr size_t D = kMaxLineWords;
    const size_t n = s.words.size();
    if (n == 0) return {0};
    std::vector<std::pair<double, double>> spans;
    double at = 0;
    for (const Word& word : s.words) {
        spans.emplace_back(at + word.lead, at + word.lead + word.width);
        at += word.lead + word.width;
    }
    const auto width = [&](size_t i, size_t j) { return std::max(1e-3, spans[j - 1].second - (i == 0 ? 0.0 : spans[i].first)); };
    if (n > D && width(0, n) * static_cast<double>(D) < w * static_cast<double>(n)) return greedyBreaks(s, w);
    const double most = std::log(kMaxContrast);
    struct Cell {
        double cost = 0, ln = 0;
        size_t before = 0; // mots de la ligne d'avant ; 0 : aucune
        bool set = false;
    };
    const auto chain = [&](bool lone) -> std::optional<std::vector<size_t>> {
        std::vector<Cell> best((n + 1) * D);
        const auto cell = [&](size_t j, size_t d) -> Cell& { return best[j * D + d - 1]; };
        for (size_t j = 1; j <= n; ++j)
            for (size_t d = 1; d <= std::min(D, j); ++d) {
                const size_t i = j - d;
                const double v = width(i, j);
                if (d > 1 && v > w) break;
                if (!(j == n || d == D || v >= kMinLineShare * w || (lone && d == 1))) continue;
                const double ln = std::log(v / w), own = ln * ln;
                Cell made;
                if (i == 0) {
                    made = {own, ln, 0, true};
                } else {
                    for (size_t p = 1; p <= std::min(D, i); ++p) {
                        const Cell& b = cell(i, p);
                        if (!b.set) continue;
                        const double cost = b.cost + own - std::min(most, std::abs(b.ln - ln));
                        if (!made.set || cost < made.cost) made = {cost, ln, p, true};
                    }
                }
                cell(j, d) = made;
            }
        size_t d = 0;
        for (size_t k = 1; k <= std::min(D, n); ++k)
            if (cell(n, k).set && (d == 0 || cell(n, k).cost < cell(n, d).cost)) d = k;
        if (d == 0) return std::nullopt;
        std::vector<size_t> ends;
        for (size_t j = n; d > 0;) {
            ends.push_back(j);
            const size_t before = cell(j, d).before;
            j -= d;
            d = before;
        }
        std::reverse(ends.begin(), ends.end());
        return ends;
    };
    if (auto ends = chain(false)) return *ends;
    if (auto ends = chain(true)) return *ends;
    return greedyBreaks(s, w);
}

double finite(double v) { return std::isfinite(v) ? v : 0; }

} // namespace

Extent Extent::max(const Extent& o) const
{
    return {std::max(top, o.top), std::max(below, o.below), std::max(bottom, o.bottom), std::max(height, o.height)};
}

std::pair<int, int> Text::range(const Row& r) const
{
    const Segment& s = segments[r.segment];
    const auto word = [&](size_t i) { return i < s.words.size() ? s.words[i].start : s.end; };
    return {r.first == 0 ? s.start : word(r.first), word(r.end)};
}

double Text::width(const Row& r, double spacing) const
{
    // Les espaces d'avant le premier mot d'un segment se dessinent, ceux d'une coupure non
    double w = 0;
    for (size_t i = r.first; i < r.end; ++i) {
        const Word& word = segments[r.segment].words[i];
        w += word.width + (i > r.first ? word.lead * spacing : r.first == 0 ? word.lead : 0);
    }
    return w;
}

Extent Text::extent(const Row& r) const
{
    const Segment& s = segments[r.segment];
    if (r.first >= r.end) return s.empty;
    Extent e = s.words[r.first].extent;
    for (size_t i = r.first + 1; i < r.end; ++i) e = e.max(s.words[i].extent);
    return e;
}

std::pair<double, double> Text::span(const Row& r, const Frame& frame) const
{
    const Paragraph& p = paragraph(r);
    const double start = finite(p.style.indentLeft) + (startsParagraph(r) ? finite(p.style.indentFirst) : 0), end = finite(p.style.indentRight);
    return {frame.x + (p.rtl ? end : start), std::max(1.0, frame.width - start - end)};
}

double Text::size(const Row& r) const
{
    double size = kMinSize;
    for (size_t i = r.first; i < r.end; ++i) size = std::max(size, segments[r.segment].words[i].size);
    return size;
}

double Text::scale(const Row& r, double natural, const Frame& frame) const
{
    if (r.first >= r.end || !(natural > 0) || !std::isfinite(natural)) return 1;
    const double size = this->size(r);
    return std::clamp(span(r, frame).second / natural, kMinSize / size, kMaxSize / size);
}

std::pair<std::vector<double>, double> Text::stack(const std::vector<Row>& rows, const std::vector<Extent>& extents, double spacing) const
{
    const double gap = dynamic.lineSpacing + (vertical ? 0 : kBaseGap);
    std::vector<double> baselines;
    double at = 0, bottom = 0;
    for (size_t i = 0; i < rows.size(); ++i) {
        at += extents[i].top;
        if (i > 0) {
            at += extents[i - 1].below + gap * extents[i - 1].height;
            if (startsParagraph(rows[i])) at += spacing * (finite(paragraph(rows[i - 1]).style.spaceAfter) + finite(paragraph(rows[i]).style.spaceBefore));
        }
        baselines.push_back(at);
        bottom = std::max(bottom, at + extents[i].bottom);
    }
    return {std::move(baselines), bottom};
}

double Text::shrink(const std::vector<Row>& rows, const std::vector<Extent>& extents, const Frame& frame) const
{
    const double height = stack(rows, extents, 1).second;
    return height > frame.height + kHeightEps ? frame.height / height : 1;
}

std::vector<Row> Text::chooseRows(const Frame& frame) const
{
    double widestWord = 1e-3;
    for (const Segment& s : segments)
        for (const Word& w : s.words) widestWord = std::max(widestWord, w.width);
    double widest = widestWord;
    for (size_t i = 0; i < segments.size(); ++i) widest = std::max(widest, width({i, 0, segments[i].words.size()}, 1));
    const auto height = [&](const std::vector<Row>& rows) {
        std::vector<Extent> extents;
        for (const Row& r : rows) extents.push_back(extent(r).scaled(scale(r, width(r, dynamic.wordSpacing), frame)));
        return stack(rows, extents, 1).second;
    };
    std::vector<Row> best = breaks(widest);
    double bestHeight = height(best);
    if (bestHeight > frame.height + kHeightEps || widest <= widestWord) return best;
    std::vector<Row> tried = best;
    for (int step = 0; step < kWidthSteps; ++step) {
        std::vector<Row> rows = breaks(widestWord * std::pow(widest / widestWord, static_cast<double>(step) / kWidthSteps));
        if (rows == tried || rows.size() > kMaxLines) continue;
        const double h = height(rows);
        if (h <= frame.height + kHeightEps && h > bestHeight) {
            best = rows;
            bestHeight = h;
        }
        tried = std::move(rows);
    }
    return best;
}

std::vector<Row> Text::breaks(double width) const
{
    const double w = width * 1.0001; // une ligne juste aussi large tient, quels que soient les arrondis
    size_t words = 0;
    for (const Segment& s : segments) words += s.words.size();
    std::vector<Row> rows;
    for (size_t i = 0; i < segments.size(); ++i) {
        size_t first = 0;
        for (const size_t end : words > kMaxBalancedWords ? greedyBreaks(segments[i], w) : balancedBreaks(segments[i], w)) {
            rows.push_back({i, first, end});
            first = end;
        }
    }
    return rows;
}

} // namespace img::block
