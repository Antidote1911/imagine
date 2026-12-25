#include "layercss.h"

#include "document.h"
#include "filllayer.h"
#include "geometry.h"
#include "liveshape.h"
#include "textlayer.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>
#include <vector>

namespace img {

namespace {

std::string decimals(double v)
{
    // to_chars : un point décimal quelle que soit la langue du programme
    char buf[64];
    const auto r = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::fixed, 3);
    std::string s(buf, r.ptr);
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s == "-0" ? "0" : s;
}

std::string rgb(const std::array<float, 3>& c)
{
    const auto v = [](float x) { return static_cast<int>(std::lround(std::clamp(x, 0.0f, 1.0f) * 255)); };
    return "rgb(" + std::to_string(v(c[0])) + ", " + std::to_string(v(c[1])) + ", " + std::to_string(v(c[2])) + ")";
}

bool isShape(const Layer& l) { return l.fill && l.vmask; }

bool hasCss(const Layer& l)
{
    if (l.adjustment || l.filterLayer) return false;
    if (l.fill) return l.vmask.has_value();
    return true;
}

// Rectangle placé d'un calque, dans le document
Rect layerBounds(const Document& doc, int i)
{
    const Layer& l = doc.layer(i);
    if (l.group) return l.artboard && !l.artboard->rect.empty() ? l.artboard->rect : doc.bounds();
    if (l.fill) { // forme : le contour de son tracé, dans la zone de travail
        if (!l.vmask) return {};
        const auto b = l.vmask->path.controlBounds();
        if (!b) return {};
        const int x0 = static_cast<int>(std::floor((*b)[0])), y0 = static_cast<int>(std::floor((*b)[1]));
        const int x1 = static_cast<int>(std::ceil((*b)[2])), y1 = static_cast<int>(std::ceil((*b)[3]));
        return Rect{x0, y0, x1 - x0, y1 - y0}.intersected(doc.bounds());
    }
    return contentBounds(l);
}

// Rang de chaque calque depuis le bas : la fin d'un groupe prend une place sous son contenu, le groupe une au-dessus
void stackPlaces(const Document& doc, int parent, int& n, std::map<int, int>& out)
{
    for (int i : doc.childrenOf(parent)) {
        if (doc.layer(i).group) {
            ++n;
            stackPlaces(doc, i, n, out);
        }
        out[i] = ++n;
    }
}

// Les calques écrits, en haut d'abord : le calque choisi et tout le contenu d'un groupe choisi
void panelOrder(const Document& doc, int parent, bool inside, int picked, std::vector<int>& out)
{
    const std::vector<int> children = doc.childrenOf(parent);
    for (auto it = children.rbegin(); it != children.rend(); ++it) {
        const bool take = inside || *it == picked;
        if (take) out.push_back(*it);
        if (doc.layer(*it).group) panelOrder(doc, *it, take, picked, out);
    }
}

// Le tracé est celui que dessine la forme dynamique : chaque ancre de l'un est une ancre de l'autre, à un centième de pixel
// près, dans un ordre et un sens quelconques. Un rectangle étiré d'un seul côté garde un rayon par coin, mais ses coins sont
// devenus elliptiques
bool draws(const LiveShape& live, const Path& path)
{
    const auto anchors = [](const Path& p) {
        std::vector<PathPoint> out;
        for (const Subpath& s : p.subpaths)
            for (const Knot& k : s.knots) out.push_back(k.anchor);
        return out;
    };
    const auto among = [](const std::vector<PathPoint>& some, const std::vector<PathPoint>& all) {
        return std::ranges::all_of(some, [&](PathPoint p) { return std::ranges::any_of(all, [&](PathPoint q) { return std::abs(p.x - q.x) < 0.01 && std::abs(p.y - q.y) < 0.01; }); });
    };
    const auto have = anchors(path), want = anchors(livePath(live));
    return among(have, want) && among(want, have);
}

// Une valeur pour quatre coins égaux, sinon haut gauche, haut droit, bas droit, bas gauche ; vide : rien à écrire
std::string borderRadius(const VectorMask& m)
{
    const LiveShape* live = liveShape(m);
    if (!live) return {};
    if (live->kind == LiveShape::Kind::Ellipse) return "50%";
    if (live->kind != LiveShape::Kind::Rect || std::ranges::none_of(live->radii, [](double r) { return r > 0; }) || !draws(*live, m.path)) return {};
    const auto px = [](double r) { return cssNumber(std::max(r, 0.0)) + "px"; };
    if (std::ranges::all_of(live->radii, [&](double r) { return r == live->radii[0]; })) return px(live->radii[0]);
    std::string all;
    for (double r : live->radii) all += (all.empty() ? "" : " ") + px(r);
    return all;
}

std::string rule(const Document& doc, int i, int z, const std::string& defaultFamily, const CssInkOf& ink)
{
    const Layer& l = doc.layer(i);
    if (!hasCss(l)) return {};
    std::vector<std::pair<std::string, std::string>> props;
    Rect bounds = layerBounds(doc, i);
    bool sized = true;
    std::optional<std::pair<double, double>> origin;
    const double pxPerPt = std::max(doc.resolution, 1.0) / 72.0;
    if (l.text) {
        const TextContent& t = *l.text;
        props.emplace_back("font-size", cssNumber(t.size * pxPerPt) + "px");
        props.emplace_back("font-family", cssQuoted(t.family.empty() ? defaultFamily : t.family));
        props.emplace_back("color", rgb(t.color));
        const double lineHeight = t.leading > 0 && t.size > 0 ? double(t.leading) / t.size : t.autoLeading / 100.0; // interlignage automatique du paragraphe
        props.emplace_back("line-height", cssNumber(lineHeight));
        props.emplace_back("text-align", t.justify != ParaStyle::Justify::None ? "justify"
                                         : t.align == TextContent::Align::Center ? "center"
                                         : t.align == TextContent::Align::Right  ? "right"
                                                                                 : "left");
        if (t.box) { // texte de paragraphe : placé à son cadre, plus bas d'un interlignage choisi, et dimensionné par son texte
            origin = t.map(0, 0);
            if (t.leading > 0) origin->second += t.leading * pxPerPt;
        } else { // texte de point : sa position seulement
            sized = false;
            const auto close = [](double a, double b) { return std::abs(a - b) < 1e-6; };
            const bool plain = close(t.m[0], pxPerPt) && close(t.m[3], pxPerPt) && close(t.m[1], 0) && close(t.m[2], 0) && !t.warped() && !t.vertical && !t.shape;
            if (auto m = ink && plain && bounds.w > 0 && bounds.h > 0 ? ink(t) : std::nullopt) {
                for (double& v : m->ink) v *= pxPerPt;
                m->baseline *= pxPerPt, m->cap *= pxPerPt;
                const double size = t.size * pxPerPt; // Photoshop part de la hauteur de ligne qu'il écrit
                const auto at = cssPointText(bounds, *m, size, std::round(lineHeight * 1000) / 1000 * size);
                if (std::isfinite(at.first) && std::isfinite(at.second)) origin = at;
            }
        }
    } else if (l.fill) {
        if (const std::string radius = borderRadius(*l.vmask); !radius.empty()) props.emplace_back("border-radius", radius);
        if (l.fill->kind == FillContent::Kind::Solid) props.emplace_back("background-color", rgb(l.fill->color));
        else props.emplace_back("background-image", "url(" + cssQuoted(l.name + ".png") + ")");
    } else if (!l.group) {
        props.emplace_back("background-image", "url(" + cssQuoted(l.name + ".png") + ")");
    }
    if (bounds.w <= 0 || bounds.h <= 0) return {};
    if (l.opacity < 255) props.emplace_back("opacity", cssNumber(l.opacity / 255.0));
    props.emplace_back("position", "absolute");
    const auto at = origin.value_or(std::pair<double, double>{bounds.x, bounds.y});
    props.emplace_back("left", cssPosition(at.first) + "px");
    props.emplace_back("top", cssPosition(at.second) + "px");
    if (sized) {
        props.emplace_back("width", cssNumber(bounds.w) + "px");
        props.emplace_back("height", cssNumber(bounds.h) + "px");
    }
    props.emplace_back("z-index", std::to_string(z));
    std::string out = "." + cssClassName(l.name) + " {\n";
    for (const auto& [k, v] : props) out += "  " + k + ": " + v + ";\n";
    return out + "}\n";
}

} // namespace

std::string cssNumber(double v) { return decimals(std::isfinite(v) ? std::round(v * 1000) / 1000 : 0); }

std::string cssPosition(double v) { return decimals(std::isfinite(v) ? std::floor(v * 1000 + 1e-6) / 1000 : 0); }

// Mesuré par PhotoCraft dans Photoshop, en Arial et Times New Roman. À gauche : les pixels moins l'écart de l'encre à
// l'origine. En haut : sans jambage, la ligne est centrée sur les pixels ; avec un jambage, sur la moitié des capitales
// au-dessus de la ligne de base que donnent les pixels
std::pair<double, double> cssPointText(Rect pix, const CssInk& m, double size, double lineHeight)
{
    const double left = pix.x - m.ink[0];
    // Un « o » descend un peu sous la ligne de base, un « g » d'un cinquième du corps
    if (m.ink[3] - m.baseline > 0.05 * size) return {left, pix.y - (m.ink[1] - m.baseline) - (lineHeight + m.cap) / 2};
    return {left, (pix.y + pix.bottom()) / 2.0 - lineHeight / 2};
}

std::string cssClassName(const std::string& name)
{
    // Tout caractère autre qu'une lettre, un chiffre ou « _ » devient « _ » (les octets UTF-8 non ASCII restent :
    // ce sont des lettres pour CSS) ; un « _ » devant un chiffre initial
    std::string s;
    for (unsigned char c : name) s += (std::isalnum(c) || c == '_' || c >= 0x80) ? static_cast<char>(c) : '_';
    if (s.empty()) return "layer";
    if (s[0] >= '0' && s[0] <= '9') s.insert(s.begin(), '_');
    return s;
}

std::string cssQuoted(const std::string& s)
{
    std::string out = "\"";
    for (unsigned char c : s) {
        if (c == 0) out += "\xEF\xBF\xBD";
        else if (c < 0x20 || c == 0x7f) {
            char buf[8];
            std::snprintf(buf, sizeof buf, "\\%x ", c);
            out += buf;
        } else if (c == '"' || c == '\\') out += '\\', out += static_cast<char>(c);
        else out += static_cast<char>(c);
    }
    return out + "\"";
}

bool canCopyCss(const Document& doc)
{
    const std::vector<int> picked = doc.selectedLayers();
    if (picked.size() != 1) return false;
    switch (doc.color.format.mode) { // grisée dans ces modes, et pour un objet dynamique (mesuré par PhotoCraft, #18301)
    case ColorMode::Cmyk:
    case ColorMode::Grayscale:
    case ColorMode::Lab:
    case ColorMode::Indexed: return false;
    default: break;
    }
    const Layer& l = doc.layer(picked[0]);
    if (l.smart) return false;
    if (isShape(l) && !l.visible) return false; // forme masquée (mesuré par PhotoCraft)
    return hasCss(l);
}

std::string layerCss(const Document& doc, const std::string& defaultFamily, const CssInkOf& ink)
{
    if (!canCopyCss(doc)) return {};
    std::map<int, int> z;
    int n = 0;
    stackPlaces(doc, -1, n, z);
    std::vector<int> order;
    panelOrder(doc, -1, false, doc.selectedLayers()[0], order);
    std::string css;
    for (int i : order) css += rule(doc, i, z[i], defaultFamily, ink);
    return css;
}

} // namespace img
