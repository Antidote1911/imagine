#include "layersvg.h"

#include "document.h"
#include "effects.h"
#include "filllayer.h"
#include "geometry.h"
#include "layercss.h"
#include "textlayer.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <optional>

namespace img {

namespace {

using Color = std::array<float, 3>;

std::string px(double v)
{
    std::string s = svgNumber(v);
    while (s.back() == '0') s.pop_back();
    if (s.back() == '.') s.pop_back();
    return s + "px";
}

int byteOf(float v) { return static_cast<int>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255)); }

std::string rgb(const Color& c)
{
    return "rgb(" + std::to_string(byteOf(c[0])) + ", " + std::to_string(byteOf(c[1])) + ", " + std::to_string(byteOf(c[2])) + ")";
}

std::string hex(const Color& c)
{
    char buf[8];
    std::snprintf(buf, sizeof buf, "#%02x%02x%02x", byteOf(c[0]), byteOf(c[1]), byteOf(c[2]));
    return buf;
}

// La couleur d'un remplissage : unie, ou la première d'un dégradé ; un motif n'en a pas
std::optional<Color> fillColor(const FillContent& f)
{
    if (f.kind == FillContent::Kind::Solid) return f.color;
    if (f.kind == FillContent::Kind::Gradient && !f.stops.empty()) return f.stops.front().second;
    return std::nullopt;
}

std::string escaped(const std::string& s, bool text)
{
    std::string out;
    for (unsigned char c : s) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '"' && !text) out += "&quot;";
        else if (c == ' ' && text) out += "&#32;";
        else if (c == '\t') out += "&#9;";
        else if (c >= 0x20) out += static_cast<char>(c);
    }
    return out;
}

// Ce que montre le calque i à pleine opacité, seul, sur la zone de travail (masques, contour et effets compris)
Rect shownBounds(const Document& doc, int i, std::vector<std::string>* omitted = nullptr)
{
    const int start = doc.subtreeStart(i), base = doc.depth(i);
    std::vector<Layer> block(doc.layers().begin() + start, doc.layers().begin() + i + 1);
    std::vector<bool> filterBase(block.size());
    for (Layer& l : block) {
        l.depth -= base;
        const auto depth = static_cast<size_t>(l.depth);
        if (!l.clipped) filterBase[depth] = l.filterLayer != nullptr;
        else if (filterBase[depth]) l.clipped = false;
        if (l.filterLayer && omitted) omitted->push_back(l.name);
    }
    std::erase_if(block, [](const Layer& l) { return l.filterLayer != nullptr; });
    block.back().visible = true;
    block.back().opacity = 255;
    block.back().fromArtboard = doc.inArtboard(i);
    block.back().clipped = false;
    Document solo(doc.width(), doc.height());
    solo.light = doc.light;
    solo.resolution = doc.resolution;
    const int top = static_cast<int>(block.size()) - 1;
    solo.restore(std::move(block), top);
    constexpr int kRows = 64;
    std::vector<uint8_t> row(static_cast<size_t>(doc.width()) * 4 * kRows);
    int x0 = doc.width(), y0 = doc.height(), x1 = -1, y1 = -1;
    for (int y = 0; y < doc.height(); y += kRows) {
        const int h = std::min(kRows, doc.height() - y);
        std::fill(row.begin(), row.end(), uint8_t{0});
        solo.composite({0, y, doc.width(), h}, row.data(), doc.width() * 4);
        for (int dy = 0; dy < h; ++dy)
            for (int x = 0; x < doc.width(); ++x) {
                if (!row[(static_cast<size_t>(dy) * static_cast<size_t>(doc.width()) + static_cast<size_t>(x)) * 4 + 3]) continue;
                x0 = std::min(x0, x);
                x1 = std::max(x1, x);
                y0 = std::min(y0, y + dy);
                y1 = std::max(y1, y + dy);
            }
    }
    return x1 < 0 ? Rect{} : Rect{x0, y0, x1 - x0 + 1, y1 - y0 + 1};
}

// Un sous-tracé fermé part de son point le plus haut (le plus à gauche à égalité), dans le sens horaire
std::vector<Knot> normalized(const Subpath& s)
{
    std::vector<Knot> k = s.knots;
    if (!s.closed || k.size() < 2) return k;
    double area = 0; // y vers le bas : une somme positive tourne dans le sens horaire
    for (size_t i = 0; i < k.size(); ++i) {
        const PathPoint a = k[i].anchor, b = k[(i + 1) % k.size()].anchor;
        area += a.x * b.y - b.x * a.y;
    }
    if (area < 0) {
        std::reverse(k.begin(), k.end());
        for (Knot& n : k) std::swap(n.in, n.out);
    }
    const auto first = std::min_element(k.begin(), k.end(), [](const Knot& a, const Knot& b) {
        return std::abs(a.anchor.y - b.anchor.y) > 1e-6 ? a.anchor.y < b.anchor.y : a.anchor.x < b.anchor.x;
    });
    std::rotate(k.begin(), first, k.end());
    return k;
}

struct Writer {
    const Document& doc;
    const std::string& defaultFamily;
    const SvgTextLayout& layout;
    double ox = 0, oy = 0; // coin haut gauche de ce que montre le calque copié
    int filters = 0;

    std::string fade(const Layer& l) const { return l.opacity < 255 ? " opacity=\"" + svgOpacity(l.opacity / 255.0) + "\"" : std::string(); }

    std::string path(const Layer& l) const
    {
        std::string s = "<path fill-rule=\"evenodd\"";
        if (l.stroke && l.stroke->width > 0 && l.stroke->opacity > 0) {
            static const char* const caps[] = {"butt", "round", "square"};
            static const char* const joins[] = {"miter", "round", "bevel"};
            s += " stroke=\"" + rgb(l.stroke->color) + "\" stroke-width=\"" + px(l.stroke->width) + "\" stroke-linecap=\"" +
                 caps[static_cast<size_t>(l.stroke->cap)] + "\" stroke-linejoin=\"" + joins[static_cast<size_t>(l.stroke->join)] + "\"";
            if (l.stroke->opacity < 1) s += " stroke-opacity=\"" + svgOpacity(l.stroke->opacity) + "\"";
        }
        if (l.fillOpacity < 255) s += " fill-opacity=\"" + svgOpacity(l.fillOpacity / 255.0) + "\"";
        const std::optional<Color> c = fillColor(*l.fill);
        s += fade(l) + " fill=\"" + (c ? rgb(*c) : "none") + "\"\n";
        return s + "d=\"" + svgPathData(l.vmask->path, ox, oy) + "\"/>\n";
    }

    std::string image(int i) const
    {
        const Rect b = shownBounds(doc, i);
        if (b.empty()) return {};
        return "<image x=\"" + px(b.x - ox) + "\" y=\"" + px(b.y - oy) + "\" width=\"" + px(b.w) + "\" height=\"" + px(b.h) + "\"" + fade(doc.layer(i)) +
               " xlink:href=\"data:image/png;base64,\"/>\n";
    }

    std::string text(int i) const
    {
        const Layer& l = doc.layer(i);
        const TextContent& t = *l.text;
        if (t.text.empty() && t.lists.empty()) return {};
        std::vector<SvgTextLine> lines = layout ? layout(t) : std::vector<SvgTextLine>{};
        if (lines.empty()) lines = {{t.text, t.map(0, 0).first, t.map(0, 0).second}};
        std::string s = "<text kerning=\"auto\" font-family=\"" + escaped(t.family.empty() ? defaultFamily : t.family, false) + "\" font-size=\"" +
                        px(t.size) + "\" x=\"" + px(lines[0].x - ox) + "\" y=\"" + px(lines[0].y - oy) + "\"" +
                        fade(l) + " fill=\"#000000\">";
        // Texte de paragraphe : chaque ligne suivante part du bord gauche des pixels du texte, sans ses effets
        const Rect own = contentBounds(l);
        const double left = own.empty() ? shownBounds(doc, i).x : own.x;
        for (size_t k = 0; k < lines.size(); ++k) {
            std::string line = lines[k].text;
            while (!line.empty() && (line.back() == '\n' || line.back() == '\r' || (t.box && line.back() == ' '))) line.pop_back();
            std::string place;
            if (k && t.box) place = " x=\"" + px(left - ox) + "\" dy=\"1.2em\"";
            else if (k) place = " x=\"" + px(lines[k].x - ox) + "\" y=\"" + px(lines[k].y - oy) + "\"";
            s += "<tspan" + place + " fill=\"" + hex(t.color) + "\">" + escaped(line, true) + "</tspan>";
        }
        return s + "</text>\n";
    }

    std::string layer(int i, bool nested)
    {
        const Layer& l = doc.layer(i);
        if (nested && (!l.visible || l.smart)) return {};
        std::string element;
        if (l.group)
            for (int c : doc.childrenOf(i)) element += layer(c, true);
        else if (l.adjustment || l.filterLayer) return {};
        else if (l.fill) element = l.vmask ? path(l) : std::string();
        else if (l.text) element = text(i);
        else element = image(i);
        if (element.empty() || !l.style || !l.style->enabled) return element;
        const auto shadow = std::find_if(l.style->items.begin(), l.style->items.end(), [](const Effect& e) { return e.kind == FxKind::DropShadow && e.enabled; });
        if (shadow == l.style->items.end()) return element;
        const std::string id = "Filter_" + std::to_string(filters++);
        const double a = (shadow->globalLight ? doc.light.angle : shadow->angle) * std::numbers::pi / 180;
        // Deux flous en boîte de la taille de l'ombre ont la variance de ce flou gaussien
        const double size = shadow->size, deviation = std::sqrt(std::max(0.0, (size * size - 1) / 6));
        return "<defs>\n<filter id=\"" + id + "\" filterUnits=\"userSpaceOnUse\">\n<feOffset in=\"SourceAlpha\" dx=\"" +
               svgNumber(std::round(-std::cos(a) * shadow->distance)) + "\" dy=\"" + svgNumber(std::round(std::sin(a) * shadow->distance)) +
               "\" result=\"offset\"/>\n<feGaussianBlur in=\"offset\" stdDeviation=\"" + svgNumber(deviation) +
               "\" result=\"blur\"/>\n<feFlood flood-color=\"" + rgb(shadow->color) +
               "\" result=\"flood\"/>\n<feComposite in=\"flood\" in2=\"blur\" operator=\"in\" result=\"color\"/>\n"
               "<feComponentTransfer in=\"color\" result=\"shadow\">\n<feFuncA type=\"linear\" slope=\"" + svgOpacity(shadow->opacity) +
               "\"/>\n</feComponentTransfer>\n<feMerge>\n<feMergeNode in=\"shadow\"/>\n<feMergeNode in=\"SourceGraphic\"/>\n</feMerge>\n</filter>\n</defs>\n"
               "<g filter=\"url(#" + id + ")\">\n" + element + "</g>\n";
    }
};

} // namespace

std::string svgPathData(const Path& path, double ox, double oy)
{
    const auto at = [=](PathPoint p) { return svgNumber(p.x - ox) + "," + svgNumber(p.y - oy); };
    const auto same = [](PathPoint a, PathPoint b) { return std::abs(a.x - b.x) < 1e-9 && std::abs(a.y - b.y) < 1e-9; };
    std::string d;
    const auto add = [&d](const std::string& s) { d += (d.empty() ? "" : " ") + s; };
    for (const Subpath& sub : path.subpaths) {
        const std::vector<Knot> k = normalized(sub);
        if (k.empty()) continue;
        add("M" + at(k[0].anchor));
        for (size_t i = 0; i < (sub.closed ? k.size() : k.size() - 1); ++i) {
            const Knot &a = k[i], &b = k[(i + 1) % k.size()];
            if (same(a.out, a.anchor) && same(b.in, b.anchor)) add("L" + at(b.anchor));
            else add("C" + at(a.out) + " " + at(b.in) + " " + at(b.anchor));
        }
        if (sub.closed) add("Z");
    }
    return d;
}

std::string svgNumber(double v)
{
    // to_chars : un point décimal quelle que soit la langue du programme
    char buf[400];
    const auto r = std::to_chars(buf, buf + sizeof buf, std::isfinite(v) ? v : 0.0, std::chars_format::fixed, 3);
    const std::string s(buf, r.ptr);
    return s == "-0.000" ? "0.000" : s;
}

std::string svgOpacity(double v) { return svgNumber(std::round(std::clamp(v, 0.0, 1.0) * 255 + 1e-3) / 255); }

std::string layerSvg(const Document& doc, const std::string& defaultFamily, const SvgTextLayout& layout, std::vector<std::string>* omitted)
{
    if (!canCopyCss(doc)) return {};
    const int i = doc.selectedLayers()[0];
    const Rect b = shownBounds(doc, i, omitted);
    Writer w{doc, defaultFamily, layout, double(b.x), double(b.y)};
    return "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\"" + std::to_string(b.w) + "px\" height=\"" +
           std::to_string(b.h) + "px\">\n" + w.layer(i, false) + "</svg>";
}

} // namespace img
