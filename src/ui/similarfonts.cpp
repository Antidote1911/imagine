#include "similarfonts.h"

#include "core/matchfont.h"

#include <QFontDatabase>
#include <QFontMetricsF>
#include <QImage>
#include <QPainter>
#include <QRawFont>

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

namespace similarfonts {
namespace {

namespace mf = img::matchfont;

const QString kLetters = QStringLiteral("aegkrstyGMQRS&25"); // ceux dont la forme varie le plus d'une police à l'autre

struct Face {
    std::vector<std::optional<mf::Glyph>> glyphs; // un par caractère de kLetters
    double x = 0;                                 // hauteur d'x, en part de celle des capitales
};

// Rien pour une police qui n'a pas ces lettres, ni après cancel, relu à chaque lettre : fermer la liste n'attend qu'une d'elles
std::optional<Face> faceOf(const QString& family, const std::atomic<bool>& cancel)
{
    const QStringList styles = QFontDatabase::styles(family);
    QString style = styles.value(0);
    for (const char* plain : {"Regular", "Book", "Roman", "Normal"})
        if (styles.contains(QLatin1String(plain))) {
            style = QLatin1String(plain);
            break;
        }
    QFont font = QFontDatabase::font(family, style, 12);
    font.setPixelSize(static_cast<int>(mf::kTemplatePx));
    font.setStyleStrategy(QFont::StyleStrategy(QFont::NoFontMerging | QFont::PreferAntialias));
    const QRawFont raw = QRawFont::fromFont(font);
    if (!raw.isValid() || !std::ranges::all_of(kLetters, [&](QChar c) { return raw.supportsCharacter(c); })) return std::nullopt;
    const QFontMetricsF fm(font);
    Face out;
    out.x = raw.capHeight() > 0 ? raw.xHeight() / raw.capHeight() : 0;
    int drawn = 0;
    for (const QChar c : kLetters) {
        if (cancel) return std::nullopt;
        const int w = std::clamp(static_cast<int>(std::ceil(fm.horizontalAdvance(c))) + 48, 1, 1024), h = std::clamp(static_cast<int>(std::ceil(fm.height())) + 48, 1, 1024);
        QImage im(w, h, QImage::Format_Alpha8);
        im.fill(0);
        {
            QPainter p(&im);
            p.setFont(font);
            p.setPen(Qt::black);
            p.drawText(QPointF(24, 24 + fm.ascent()), QString(c));
        }
        mf::Coverage cov{w, h, std::vector<float>(static_cast<size_t>(w) * static_cast<size_t>(h))};
        for (int y = 0; y < h; ++y) {
            const uchar* row = im.constScanLine(y);
            for (int x = 0; x < w; ++x) cov.ink[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] = row[x] / 255.0f;
        }
        std::vector<mf::Glyph> one = mf::glyphsOf(cov, 0, 0);
        out.glyphs.push_back(one.size() == 1 ? std::optional(std::move(one[0])) : std::nullopt); // une lettre en morceaux ne compte pas
        drawn += out.glyphs.back().has_value();
    }
    return drawn * 2 >= kLetters.size() ? std::optional(std::move(out)) : std::nullopt;
}

// Distance moyenne, caractère par caractère ; rien s'ils en ont trop peu en commun
std::optional<double> distance(const Face& a, const Face& b)
{
    double sum = 0;
    int n = 0;
    for (size_t i = 0; i < a.glyphs.size(); ++i)
        if (a.glyphs[i] && b.glyphs[i]) sum += mf::distance(*a.glyphs[i], *b.glyphs[i]), ++n;
    if (n * 2 < kLetters.size()) return std::nullopt;
    return sum / n + 0.1 * std::abs(a.x - b.x);
}

} // namespace

QStringList nearest(const QString& reference, const std::atomic<bool>& cancel)
{
    static std::mutex lock;
    static std::map<QString, QStringList> known;
    static QStringList knownFor; // les familles d'alors
    const QStringList families = QFontDatabase::families();
    {
        const std::lock_guard g(lock);
        if (knownFor != families) known.clear(), knownFor = families;
        if (const auto it = known.find(reference); it != known.end()) return it->second;
    }
    const auto from = faceOf(reference, cancel);
    if (!from) return {};
    std::vector<std::pair<double, QString>> scored;
    for (const QString& family : families) {
        if (cancel) return {};
        if (family == reference || QFontDatabase::isPrivateFamily(family)) continue;
        const auto face = faceOf(family, cancel);
        if (const auto d = face ? distance(*from, *face) : std::nullopt) scored.emplace_back(*d, family);
    }
    std::ranges::stable_sort(scored, {}, &std::pair<double, QString>::first);
    QStringList out;
    for (const auto& [d, family] : scored) {
        if (out.size() >= kMost) break;
        out << family;
    }
    const std::lock_guard g(lock);
    if (knownFor == families) known[reference] = out;
    return out;
}

} // namespace similarfonts
