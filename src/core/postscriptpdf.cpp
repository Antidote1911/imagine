// Écriture du PDF d'une page (voir postscriptpdf.h). Il ne sert qu'à PDFium, dans la mémoire : la compression est la plus
// rapide, et les ressources de la page servent aussi aux cellules des motifs.
#include "postscriptpdf.h"

#include "translate.h"

#include <zlib.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>

namespace img::ps {

namespace {
constexpr size_t kMaxSegments = 20'000'000;
constexpr size_t kMaxObjects = 100'000; // images, dégradés, motifs

void number(std::string& out, double v)
{
    const float f = std::isfinite(v) ? static_cast<float>(std::clamp(v, -3.0e7, 3.0e7)) : 0.0f;
    char b[80];
    const auto r = std::to_chars(b, b + sizeof b, f, std::chars_format::fixed);
    out.append(b, r.ptr);
    out.push_back(' ');
}

template <class V> std::string array(const V& values)
{
    std::string s = "[";
    for (const double v : values) number(s, v);
    return s + "]";
}

std::string unitRange(size_t n)
{
    std::string s = "[";
    for (size_t i = 0; i < n; ++i) s += "0 1 ";
    return s + "]";
}

std::string pdfName(std::string_view n)
{
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string s = "/";
    for (const char ch : n.substr(0, 120)) {
        const auto c = static_cast<uint8_t>(ch);
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '+') s.push_back(ch);
        else if (c) s += {'#', kHex[c >> 4], kHex[c & 15]};
    }
    return s;
}

const char* deviceSpace(int comps) { return comps == 1 ? "/DeviceGray" : comps == 4 ? "/DeviceCMYK" : "/DeviceRGB"; }

std::string deflated(std::string_view data)
{
    uLongf n = compressBound(static_cast<uLong>(data.size()));
    std::string out(n, '\0');
    if (compress2(reinterpret_cast<Bytef*>(out.data()), &n, reinterpret_cast<const Bytef*>(data.data()), static_cast<uLong>(data.size()), 1) != Z_OK) return {};
    out.resize(n);
    return out;
}

bool drawsNothing(const SegPath& p)
{
    return std::ranges::all_of(p, [](const Seg& s) { return s.k == Seg::K::Move; });
}

void ref(std::string& out, size_t n) { out += std::to_string(n) + " 0 R "; }
} // namespace

Out::Out(Pt origin) : origin_(origin) { op({1, 0, 0, 1, -origin.x, -origin.y}, "cm"); }

void Out::op(std::initializer_list<double> v, const char* name)
{
    for (const double x : v) number(p_.c, x);
    p_.c += name;
    p_.c.push_back('\n');
}

void Out::sync(const ClipPtr& clip)
{
    if (p_.applied.empty() ? !clip : p_.applied.back() == clip) return;
    const auto target = clipChain(clip);
    size_t common = 0;
    while (common < target.size() && common < p_.applied.size() && target[common] == p_.applied[common]) ++common;
    while (p_.applied.size() > common) {
        p_.applied.pop_back();
        op({}, "Q");
        p_.state = std::move(p_.saved.back());
        p_.saved.pop_back();
    }
    for (size_t i = common; i < target.size(); ++i) {
        op({}, "q");
        p_.saved.push_back(p_.state);
        p_.applied.push_back(target[i]);
        path(target[i]->path);
        paintPath(target[i]->eo, true);
    }
}

void Out::path(const SegPath& p)
{
    segments_ += p.size();
    if (segments_ > kMaxSegments) fatal(translate("core", "Le programme PostScript trace trop de segments."));
    for (const Seg& s : p) {
        switch (s.k) {
        case Seg::K::Move: op({s.p[0], s.p[1]}, "m"); break;
        case Seg::K::Line: op({s.p[0], s.p[1]}, "l"); break;
        case Seg::K::Curve: op({s.p[0], s.p[1], s.p[2], s.p[3], s.p[4], s.p[5]}, "c"); break;
        case Seg::K::Close: op({}, "h"); break;
        }
    }
}

void Out::paintPath(bool eo, bool clip) { op({}, clip ? (eo ? "W* n" : "W n") : (eo ? "f*" : "f")); }

std::optional<size_t> Out::spotSpace(SpotSpace s)
{
    if (const auto it = std::ranges::find(spots_, s); it != spots_.end()) return static_cast<size_t>(it - spots_.begin());
    if (spots_.size() >= kMaxSpotSpaces) return std::nullopt;
    spots_.push_back(std::move(s));
    return spots_.size() - 1;
}

void Out::setOverprint(bool on)
{
    if (p_.state.overprint == on) return;
    op({}, on ? "/OP1 gs" : "/OP0 gs");
    p_.state.overprint = on;
    overprinted_ = true;
}

void Out::setInk(const Ink& ink, bool stroke)
{
    std::optional<Ink>& now = stroke ? p_.state.stroke : p_.state.fill;
    if (now == ink) return;
    if (ink.spot) {
        if (!now || now->spot != ink.spot) p_.c += "/CS" + std::to_string(*ink.spot) + (stroke ? " CS\n" : " cs\n");
        for (const double t : ink.tints) number(p_.c, t);
        p_.c += stroke ? "SCN\n" : "scn\n";
    } else {
        for (int i = 0; i < ink.color.n; ++i) number(p_.c, ink.color.v[static_cast<size_t>(i)]);
        p_.c += ink.color.n == 1 ? (stroke ? "G\n" : "g\n") : ink.color.n == 3 ? (stroke ? "RG\n" : "rg\n") : (stroke ? "K\n" : "k\n");
    }
    now = ink;
}

void Out::fill(const ClipPtr& clip, const SegPath& p, bool eo, const Paint& paint)
{
    if (drawsNothing(p)) return;
    sync(clip);
    setOverprint(paint.overprint);
    setInk(paint.ink, false);
    path(p);
    paintPath(eo, false);
    painted_ = true;
}

// Le tracé est dans l'espace du périphérique, et la plume dans celui de l'utilisateur
void Out::stroke(const GState& g, const SegPath& p, const Paint& paint)
{
    if (drawsNothing(p)) return;
    const auto inv = g.ctm.inv();
    if (!inv) return;
    sync(g.clip);
    setOverprint(paint.overprint);
    setInk(paint.ink, true);
    SegPath user;
    user.reserve(p.size());
    for (const Seg& s : p) user.push_back(s.map(*inv));
    op({}, "q");
    const auto& m = g.ctm.v;
    op({m[0], m[1], m[2], m[3], m[4], m[5]}, "cm");
    op({std::max(g.lineWidth, 0.0)}, "w");
    op({static_cast<double>(g.cap)}, "J");
    op({static_cast<double>(g.join)}, "j");
    op({std::max(g.miter, 1.0)}, "M");
    if (dashesOk(user, g.dash)) {
        p_.c += array(g.dash);
        op({g.dashPhase}, "d");
    }
    path(user);
    op({}, "S");
    op({}, "Q");
    painted_ = true;
}

constexpr size_t kFirstImage = 6; // le numéro d'objet de la première (finish)

void Out::image(const ClipPtr& clip, const M& cm, PdfImage img, const Ink* ink, bool overprint)
{
    if (images_.size() >= kMaxObjects) fatal(translate("core", "Le programme PostScript contient trop d'images."));
    if (!cm.finite() || img.w == 0 || img.h == 0) return;
    sync(clip);
    setOverprint(overprint);
    if (ink) setInk(*ink, false);
    Object o;
    using S = PdfImage::Space;
    o.dict = "/Type/XObject/Subtype/Image/Width " + std::to_string(img.w) + "/Height " + std::to_string(img.h) + "/BitsPerComponent " + std::to_string(img.bpc);
    if (img.space == S::Mask) o.dict += "/ImageMask true";
    else {
        const char* space = deviceSpace(img.space == S::Gray ? 1 : img.space == S::Rgb ? 3 : 4);
        if (img.indexed) {
            static constexpr char kHex[] = "0123456789ABCDEF";
            std::string table;
            for (const char c : img.lookup) table += {kHex[static_cast<uint8_t>(c) >> 4], kHex[static_cast<uint8_t>(c) & 15]};
            o.dict += "/ColorSpace[/Indexed" + std::string(space) + " " + std::to_string(img.hival) + "<" + table + ">]";
        } else o.dict += "/ColorSpace" + std::string(space);
    }
    if (!img.decode.empty()) o.dict += "/Decode" + array(img.decode);
    if (img.interpolate) o.dict += "/Interpolate true";
    o.dict += img.dct ? "/Filter/DCTDecode" : "/Filter/FlateDecode";
    o.data = img.dct ? std::move(img.data) : deflated(img.data);
    if (!img.maskColors.empty()) {
        o.dict += "/Mask[";
        for (const int c : img.maskColors) o.dict += std::to_string(c) + " ";
        o.dict += "]";
    } else if (img.mask) {
        Object m;
        m.dict = "/Type/XObject/Subtype/Image/ImageMask true/BitsPerComponent 1/Width " + std::to_string(img.mask->w) + "/Height " + std::to_string(img.mask->h) + "/Filter/FlateDecode";
        if (!img.mask->decode.empty()) m.dict += "/Decode" + array(img.mask->decode);
        m.data = deflated(img.mask->data);
        o.dict += "/Mask " + std::to_string(kFirstImage + images_.size()) + " 0 R";
        images_.push_back(std::move(m));
    }
    op({}, "q");
    op({cm.v[0], cm.v[1], cm.v[2], cm.v[3], cm.v[4], cm.v[5]}, "cm");
    p_.c += "/Im" + std::to_string(images_.size()) + " Do\nQ\n";
    images_.push_back(std::move(o));
    painted_ = true;
}

void Out::beginCell()
{
    outer_.push_back(std::move(p_));
    outerWork_.push_back(work_);
    p_ = Page{};
}

void Out::dropCell()
{
    p_ = std::move(outer_.back());
    outer_.pop_back();
    outerWork_.pop_back();
}

void Out::addWork(double n)
{
    work_ += n;
    if (!(work_ <= maxWork_)) fatal(translate("core", "Le programme PostScript est trop long à exécuter."));
}

size_t Out::endCell(const std::array<double, 4>& box, Pt step, const M& matrix)
{
    for (size_t i = 0; i < p_.applied.size(); ++i) p_.c += "Q\n";
    Object o;
    o.dict = "/Type/Pattern/PatternType 1/PaintType 1/TilingType 1/Resources 5 0 R/Filter/FlateDecode/BBox" + array(box) + "/XStep ";
    number(o.dict, step.x);
    o.dict += "/YStep ";
    number(o.dict, step.y);
    // L'espace du motif va vers l'espace par défaut de la page, que le contenu a déplacé jusqu'à l'origine
    o.dict += "/Matrix" + array(matrix.then({{1, 0, 0, 1, -origin_.x, -origin_.y}}).v);
    o.data = deflated(p_.c);
    const double scale = std::abs(matrix.v[0] * matrix.v[3] - matrix.v[1] * matrix.v[2]);
    const TileWork cost{std::abs(step.x * step.y) * scale, std::abs((box[2] - box[0]) * (box[3] - box[1])) * scale, work_ - outerWork_.back()};
    dropCell();
    if (tilings_.size() >= kMaxObjects) fatal(translate("core", "Le programme PostScript contient trop de motifs."));
    tilings_.push_back(std::move(o));
    tileWork_.push_back(cost);
    return tilings_.size() - 1;
}

void Out::fillTiling(const ClipPtr& clip, const SegPath& p, bool eo, size_t n, bool overprint)
{
    if (drawsNothing(p)) return;
    // Chaque cellule posée se paie, et ce que contient une cellule quand elles sont assez peu pour être redessinées
    if (auto b = pathBox(p); b && n < tileWork_.size()) {
        if (outer_.empty()) b = {std::max((*b)[0], origin_.x), std::max((*b)[1], origin_.y), std::min((*b)[2], origin_.x + page_.x), std::min((*b)[3], origin_.y + page_.y)};
        const TileWork& t = tileWork_[n];
        const double area = std::max((*b)[2] - (*b)[0], 0.0) * std::max((*b)[3] - (*b)[1], 0.0), cells = area / std::max(t.step, 1e-12) + 1;
        addWork(cells * (1 + 2000 * std::min(t.cell / pageArea(), 1.0)) + std::min(cells, 16.0) * t.inside);
    }
    sync(clip);
    setOverprint(overprint);
    p_.c += "/Pattern cs /P" + std::to_string(n) + " scn\n";
    p_.state.fill.reset();
    path(p);
    paintPath(eo, false);
    painted_ = true;
}

void Out::shade(const ClipPtr& clip, const SegPath* inside, bool eo, const M& m, PdfShading s, bool overprint)
{
    if (shadings_.size() >= kMaxObjects) fatal(translate("core", "Le programme PostScript contient trop de dégradés."));
    if (!m.finite() || !m.inv()) return;
    const auto comps = static_cast<size_t>(s.comps);
    Object sh;
    std::optional<Object> fn;
    sh.dict = "/ShadingType " + std::to_string(static_cast<int>(s.k)) + "/ColorSpace" + deviceSpace(s.comps);
    if (s.k <= PdfShading::K::Radial) {
        sh.stream = false;
        fn.emplace();
        const bool grid = s.k == PdfShading::K::Function;
        const std::string n = std::to_string(s.samples);
        fn->dict = "/FunctionType 0/BitsPerSample 8/Filter/FlateDecode/Range" + unitRange(comps) + "/Domain" + (grid ? array(s.coords) : "[0 1]") + "/Size[" + n +
                   (grid ? " " + n : "") + "]";
        fn->data = deflated(s.colors);
        if (grid) sh.dict += "/Domain" + array(s.coords) + "/Matrix" + array(s.matrix.v);
        else sh.dict += "/Coords" + array(s.coords) + "/Extend[" + (s.extend[0] ? "true " : "false ") + (s.extend[1] ? "true]" : "false]");
    } else {
        double x0 = std::numeric_limits<double>::max(), y0 = x0, x1 = -x0, y1 = -x0;
        for (const Pt& p : s.points) {
            if (!std::isfinite(p.x) || !std::isfinite(p.y)) return;
            x0 = std::min(x0, p.x), y0 = std::min(y0, p.y), x1 = std::max(x1, p.x), y1 = std::max(y1, p.y);
        }
        if (s.points.empty()) return;
        x1 = std::max(x1, x0 + 1e-3), y1 = std::max(y1, y0 + 1e-3);
        const size_t per = s.k == PdfShading::K::Triangles ? 1 : s.k == PdfShading::K::Coons ? 12 : 16, corners = per == 1 ? 1 : 4;
        std::string data;
        const auto coord = [&](double v, double lo, double hi) {
            const auto q = static_cast<uint32_t>(std::round(std::clamp((v - lo) / (hi - lo), 0.0, 1.0) * 4294967295.0));
            for (int k = 24; k >= 0; k -= 8) data.push_back(static_cast<char>(q >> k));
        };
        for (size_t i = 0; (i + 1) * per <= s.points.size() && (i + 1) * corners * comps <= s.colors.size(); ++i) {
            data.push_back('\0');
            for (size_t k = 0; k < per; ++k) coord(s.points[i * per + k].x, x0, x1), coord(s.points[i * per + k].y, y0, y1);
            data.append(s.colors, i * corners * comps, corners * comps);
        }
        // Chaque carreau se paie selon la part de la page qu'il peut couvrir
        const double scale = std::abs(m.v[0] * m.v[3] - m.v[1] * m.v[2]) / pageArea();
        for (size_t i = 0; (i + 3) <= s.points.size(); i += per == 1 ? 3 : per) {
            double a0 = s.points[i].x, b0 = s.points[i].y, a1 = a0, b1 = b0;
            for (size_t k = 1; k < (per == 1 ? 3 : per) && i + k < s.points.size(); ++k) {
                const Pt& p = s.points[i + k];
                a0 = std::min(a0, p.x), b0 = std::min(b0, p.y), a1 = std::max(a1, p.x), b1 = std::max(b1, p.y);
            }
            addWork(std::min((a1 - a0) * (b1 - b0) * scale, 1.0) * (per == 1 ? 2'000 : 100'000));
        }
        std::string decode = "[";
        for (const double v : {x0, x1, y0, y1}) number(decode, v);
        for (size_t i = 0; i < comps; ++i) decode += "0 1 ";
        sh.dict += "/BitsPerCoordinate 32/BitsPerComponent 8/BitsPerFlag 8/Filter/FlateDecode/Decode" + decode + "]";
        sh.data = deflated(data);
    }
    sync(clip);
    setOverprint(overprint);
    op({}, "q");
    if (inside) {
        path(*inside);
        paintPath(eo, true);
    }
    // PDFium saute la rangée de pixels qui passe juste par un sommet de triangle : un décalage invisible l'évite
    const double nudge = s.k == PdfShading::K::Triangles ? 0.0037 : 0;
    op({m.v[0], m.v[1], m.v[2], m.v[3], m.v[4] + nudge, m.v[5] + nudge}, "cm");
    if (s.box) {
        const auto& b = *s.box;
        op({b[0], b[1], b[2] - b[0], b[3] - b[1]}, "re");
        op({}, "W n");
    }
    p_.c += "/Sh" + std::to_string(shadings_.size()) + " sh\nQ\n";
    shadings_.emplace_back(std::move(sh), std::move(fn));
    painted_ = true;
}

std::vector<uint8_t> Out::finish(double width, double height)
{
    while (!outer_.empty()) dropCell();
    for (size_t i = 0; i < p_.applied.size(); ++i) p_.c += "Q\n";
    std::string out = "%PDF-1.5\n%\xE2\xE3\xCF\xD3\n";
    std::vector<size_t> at;
    const auto write = [&](const Object& o) {
        at.push_back(out.size());
        out += std::to_string(at.size()) + " 0 obj\n<<" + o.dict;
        if (o.stream) {
            out += "/Length " + std::to_string(o.data.size()) + ">>\nstream\n";
            out += o.data;
            out += "\nendstream\nendobj\n";
        } else out += ">>\nendobj\n";
    };
    // 1 catalogue, 2 pages, 3 page, 4 contenu, 5 ressources, puis images, dégradés et leur fonction, motifs, tons directs
    const size_t images = kFirstImage, shadings = images + images_.size(), tilings = shadings + 2 * shadings_.size(), spots = tilings + tilings_.size(), states = spots + spots_.size();
    std::string res = "/ColorSpace<<";
    for (size_t i = 0; i < spots_.size(); ++i) {
        const SpotSpace& s = spots_[i];
        res += "/CS" + std::to_string(i);
        if (s.names.size() == 1) res += "[/Separation" + pdfName(s.names[0]);
        else {
            res += "[/DeviceN[";
            for (const std::string& n : s.names) res += pdfName(n);
            res += "]";
        }
        res += deviceSpace(s.comps) + std::string(" ");
        ref(res, spots + i);
        res += "]";
    }
    res += ">>/XObject<<";
    for (size_t i = 0; i < images_.size(); ++i) ref(res += "/Im" + std::to_string(i) + " ", images + i);
    res += ">>/Shading<<";
    for (size_t i = 0; i < shadings_.size(); ++i) ref(res += "/Sh" + std::to_string(i) + " ", shadings + 2 * i);
    res += ">>/Pattern<<";
    for (size_t i = 0; i < tilings_.size(); ++i) ref(res += "/P" + std::to_string(i) + " ", tilings + i);
    res += ">>";
    if (overprinted_) {
        ref(res += "/ExtGState<</OP1 ", states);
        ref(res += "/OP0 ", states + 1);
        res += ">>";
    }
    std::string box = "/MediaBox[0 0 ";
    number(box, std::max(width, 1.0));
    number(box, std::max(height, 1.0));
    write({"/Type/Catalog/Pages 2 0 R", {}, false});
    write({"/Type/Pages/Count 1/Kids[3 0 R]", {}, false});
    write({"/Type/Page/Parent 2 0 R/Contents 4 0 R/Resources 5 0 R" + box + "]", {}, false});
    write({"/Filter/FlateDecode", deflated(p_.c), true});
    write({res, {}, false});
    for (const Object& o : images_) write(o);
    for (size_t i = 0; i < shadings_.size(); ++i) {
        auto& [sh, fn] = shadings_[i];
        if (fn) {
            sh.dict += "/Function ";
            ref(sh.dict, shadings + 2 * i + 1);
        }
        write(sh);
        write(fn ? *fn : Object{{}, {}, false});
    }
    for (const Object& o : tilings_) write(o);
    for (const SpotSpace& s : spots_) {
        std::string d = "/FunctionType 0/BitsPerSample 8/Filter/FlateDecode/Domain" + unitRange(s.names.size()) + "/Range" + unitRange(static_cast<size_t>(s.comps)) + "/Size[";
        for (size_t i = 0; i < s.names.size(); ++i) d += std::to_string(s.size) + " ";
        write({d + "]", deflated(s.samples), true});
    }
    if (overprinted_) {
        write({"/Type/ExtGState/OP true/op true", {}, false});
        write({"/Type/ExtGState/OP false/op false", {}, false});
    }
    const size_t xref = out.size();
    out += "xref\n0 " + std::to_string(at.size() + 1) + "\n0000000000 65535 f \n";
    for (const size_t pos : at) {
        const std::string n = std::to_string(pos);
        out += std::string(n.size() < 10 ? 10 - n.size() : 0, '0') + n + " 00000 n \n";
    }
    out += "trailer\n<</Root 1 0 R/Size " + std::to_string(at.size() + 1) + ">>\nstartxref\n" + std::to_string(xref) + "\n%%EOF\n";
    return {out.begin(), out.end()};
}

} // namespace img::ps
