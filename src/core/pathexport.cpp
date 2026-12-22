#include "pathexport.h"

#include <algorithm>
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

// Dimension d'un cadre, en points : sans décimale pour un nombre entier
std::string points(double v)
{
    return std::abs(v - std::round(v)) < 1e-9 ? std::to_string(std::llround(v)) : num(v);
}

std::string commentText(const std::string& s)
{
    std::string out;
    for (char c : s) {
        if (c == '(' || c == ')' || c == '\\') out += '_';    // les parenthèses fermeraient le titre
        else out += static_cast<unsigned char>(c) < 0x20 ? ' ' : c; // pas de caractère de contrôle
    }
    return out;
}

} // namespace

std::string pathsToIllustrator(const std::vector<const Path*>& paths, const std::string& title, int width, int height, double resolution)
{
    const double k = 72.0 / std::max(resolution, 1.0);
    const double w = width * k, h = height * k;
    // Mise en page du fichier de référence : commentaires, prologue, état graphique, puis les tracés après « %%Note: »
    const std::string frame = points(w) + " " + points(h);
    std::string s = "%!PS-Adobe-2.0\n%%Creator: Imagine\n";
    s += "%%Title: (" + commentText(title) + ")\n";
    s += "%%DocumentNeededResources: procset Adobe_packedarray 2.0 0\n%%+ procset Adobe_IllustratorA_AI3 1.0 1\n%%ColorUsage: Black&White\n";
    s += "%%BoundingBox: 0 0 " + std::to_string(static_cast<long long>(std::ceil(w))) + " " + std::to_string(static_cast<long long>(std::ceil(h))) + "\n";
    s += "%%HiResBoundingBox: 0 0 " + frame + "\n%AI3_Cropmarks: 0 0 " + frame + "\n%%DocumentPreview: None\n%%EndComments\n";
    s += "%%BeginProlog\n%%IncludeResource: procset Adobe_packedarray 2.0 0\nAdobe_packedarray /initialize get exec\n"
         "%%IncludeResource: procset Adobe_IllustratorA_AI3 1.0 1\n%%EndProlog\n";
    s += "%%BeginSetup\nAdobe_IllustratorA_AI3 /initialize get exec\nn\n%%EndSetup\n";
    s += "0.0 0.0 0.0 1.0 k\n0 i 0 J 0 j 1 w 4 M []0 d\n%%Note:\n";
    const auto pt = [&](const PathPoint& p) { return num(p.x * k) + " " + num(h - p.y * k); };
    for (const Path* path : paths) {
        bool any = false;
        for (const Subpath& sp : path->subpaths) any = any || !sp.knots.empty();
        if (!any) continue;
        s += "%Adobe_Photoshop_Path_Begin:<< /defaultFill false >>\n";
        PathOp op = PathOp::Combine; // un contour joint porte l'opération de son composant
        for (const Subpath& sp : path->subpaths) {
            if (sp.op != PathOp::Join) op = sp.op;
            if (sp.knots.empty()) continue;
            s += "*u\n";
            switch (op) {
            case PathOp::Exclude: s += "%AI3_Note:<< /operation /xor /defaultFill false >>\n"; break;
            case PathOp::Subtract: s += "%AI3_Note:<< /operation /subtract >>\n"; break;
            case PathOp::Intersect: s += "%AI3_Note:<< /operation /intersect >>\n"; break;
            case PathOp::Join:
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
    s += "%%Trailer\n%%EOF";
    std::replace(s.begin(), s.end(), '\n', '\r'); // fins de ligne CR
    return s;
}

} // namespace img
