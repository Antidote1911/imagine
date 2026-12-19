#include "layercss.h"

#include "document.h"
#include "filllayer.h"
#include "geometry.h"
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

Rect unite(Rect a, Rect b)
{
    if (a.w <= 0 || a.h <= 0) return b;
    if (b.w <= 0 || b.h <= 0) return a;
    const int x0 = std::min(a.x, b.x), y0 = std::min(a.y, b.y);
    const int x1 = std::max(a.x + a.w, b.x + b.w), y1 = std::max(a.y + a.h, b.y + b.h);
    return {x0, y0, x1 - x0, y1 - y0};
}

// Rectangle placé d'un calque, dans le document
Rect layerBounds(const Document& doc, int i)
{
    const Layer& l = doc.layer(i);
    if (l.group) {
        Rect r{};
        for (int c : doc.childrenOf(i)) r = unite(r, layerBounds(doc, c));
        return r.w > 0 && r.h > 0 ? r : doc.bounds();
    }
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

std::string rule(const Document& doc, int i, int z, const std::string& defaultFamily)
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
        props.emplace_back("line-height", cssNumber(1.2)); // interlignage automatique
        props.emplace_back("text-align", t.align == TextContent::Align::Center ? "center" : t.align == TextContent::Align::Right ? "right" : "left");
        if (t.box) origin = t.map(0, 0); // texte de paragraphe : placé à son cadre, dimensionné par son texte
        else sized = false;              // texte de point : sa position seulement
    } else if (l.fill) {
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
    const Layer& l = doc.layer(picked[0]);
    if (isShape(l) && !l.visible) return false; // forme masquée (mesuré par PhotoCraft)
    return hasCss(l);
}

std::string layerCss(const Document& doc, const std::string& defaultFamily)
{
    if (!canCopyCss(doc)) return {};
    std::map<int, int> z;
    int n = 0;
    stackPlaces(doc, -1, n, z);
    std::vector<int> order;
    panelOrder(doc, -1, false, doc.selectedLayers()[0], order);
    std::string css;
    for (int i : order) css += rule(doc, i, z[i], defaultFamily);
    return css;
}

} // namespace img
