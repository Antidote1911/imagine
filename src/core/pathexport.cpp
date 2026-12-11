#include "pathexport.h"

#include <charconv>
#include <cmath>

namespace img {

namespace {

// Nombre à quatre décimales, point décimal quelle que soit la langue du système
std::string num(double v)
{
    char buf[64];
    const auto r = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::fixed, 4);
    return std::string(buf, r.ptr);
}

std::string commentText(const std::string& s)
{
    std::string out;
    for (char c : s) {
        if (c == '(' || c == ')') out += '_';                 // les parenthèses fermeraient le titre
        else out += static_cast<unsigned char>(c) < 0x20 ? ' ' : c; // pas de caractère de contrôle
    }
    return out;
}

} // namespace

std::string pathsToIllustrator(const std::vector<const Path*>& paths, const std::string& title, int width, int height, double resolution)
{
    const double k = 72.0 / std::max(resolution, 1.0);
    const double w = width * k, h = height * k;
    std::string s = "%!PS-Adobe-2.0 EPSF-1.2\n%%Creator: Imagine\n";
    s += "%%Title: (" + commentText(title) + ")\n";
    s += "%%BoundingBox: 0 0 " + std::to_string(static_cast<long long>(std::ceil(w))) + " " + std::to_string(static_cast<long long>(std::ceil(h))) + "\n";
    s += "%%HiResBoundingBox: 0 0 " + num(w) + " " + num(h) + "\n%AI3_Cropmarks: 0 0 " + num(w) + " " + num(h) + "\n";
    s += "%%DocumentProcessColors: Black\n%%EndComments\n%%EndProlog\n%%BeginSetup\n%%EndSetup\n";
    const auto pt = [&](const PathPoint& p) { return num(p.x * k) + " " + num(h - p.y * k); };
    for (const Path* path : paths) {
        bool any = false;
        for (const Subpath& sp : path->subpaths) any = any || !sp.knots.empty();
        if (!any) continue;
        s += "%Adobe_Photoshop_Path_Begin:<< /defaultFill false >>\n";
        for (const Subpath& sp : path->subpaths) {
            if (sp.knots.empty()) continue;
            s += "*u\n";
            switch (sp.op) {
            case PathOp::Exclude: s += "%AI3_Note:<< /operation /xor /defaultFill false >>\n"; break;
            case PathOp::Subtract: s += "%AI3_Note:<< /operation /subtract >>\n"; break;
            case PathOp::Intersect: s += "%AI3_Note:<< /operation /intersect >>\n"; break;
            case PathOp::Combine: s += "%AI3_Note:<< /operation /union >>\n"; break;
            }
            s += "1 XR\n" + pt(sp.knots[0].anchor) + " m\n";
            const size_t n = sp.knots.size();
            const size_t segments = sp.closed ? n : n - 1;
            for (size_t i = 0; i < segments; ++i) {
                const Knot& a = sp.knots[i];
                const Knot& b = sp.knots[(i + 1) % n];
                const bool straight = a.out == a.anchor && b.in == b.anchor;
                // L'opérateur suit le point d'arrivée : en minuscule pour un point lisse
                if (straight) s += pt(b.anchor) + (b.smooth ? " l\n" : " L\n");
                else s += pt(a.out) + " " + pt(b.in) + " " + pt(b.anchor) + (b.smooth ? " c\n" : " C\n");
            }
            s += sp.closed ? "n\n" : "N\n"; // sans peinture : n ferme le tracé, N le laisse ouvert
            s += "*U\n";
        }
        s += "%Adobe_Photoshop_Path_End\n";
    }
    s += "%%PageTrailer\n%%Trailer\n%%EOF\n";
    return s;
}

} // namespace img
