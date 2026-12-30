#include "pdfwriter.h"

#include "document.h"
#include "effects.h"
#include "paperimage.h"
#include "parallel.h"
#include "pdfsyntax.h"
#include "readout.h"
#include "xmp.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <zlib.h>

namespace img {

namespace pdfsyntax {

std::string fixed(double v, int decimals)
{
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, v);
    for (char& c : buf)
        if (c == ',') c = '.'; // la virgule d'une langue du système
    return buf;
}

std::string deflate(const uint8_t* data, size_t size, bool tells)
{
    z_stream z{};
    if (deflateInit(&z, 3) != Z_OK) return {};
    const std::unique_ptr<z_stream, decltype(&deflateEnd)> end(&z, deflateEnd);
    std::string out;
    size_t given = 0, written = 0;
    for (int state = Z_OK; state != Z_STREAM_END;) {
        if (z.avail_in == 0) {
            z.next_in = const_cast<Bytef*>(data + given);
            z.avail_in = static_cast<uInt>(std::min<size_t>(size - given, std::numeric_limits<uInt>::max()));
            given += z.avail_in;
        }
        // La sortie seule est découpée : le résultat est celui d'un seul appel
        constexpr size_t kPiece = 1 << 18;
        if (out.size() - written < kPiece) out.resize(std::max(out.size() + out.size() / 2, written + kPiece));
        z.next_out = reinterpret_cast<Bytef*>(out.data() + written);
        z.avail_out = static_cast<uInt>(kPiece);
        state = ::deflate(&z, given == size ? Z_FINISH : Z_NO_FLUSH);
        if (state != Z_OK && state != Z_STREAM_END) return {};
        written += kPiece - z.avail_out;
        if (!tells) continue;
        cancellationPoint();
        progress(size ? static_cast<double>(given - z.avail_in) / static_cast<double>(size) : 1);
    }
    out.resize(written);
    return out;
}

std::string utf16Hex(const std::u32string& text)
{
    std::string out;
    char buf[12];
    for (char32_t c : text) {
        if (c >= 0x10000) {
            c -= 0x10000;
            std::snprintf(buf, sizeof buf, "%04X%04X", static_cast<unsigned>(0xD800 + (c >> 10)), static_cast<unsigned>(0xDC00 + (c & 0x3FF)));
        } else {
            std::snprintf(buf, sizeof buf, "%04X", static_cast<unsigned>(c));
        }
        out += buf;
    }
    return out;
}

} // namespace pdfsyntax

namespace {

using namespace pdfsyntax;

constexpr double kNoteIcon = 20; // côté de l'icône d'une annotation, en points

// Écriture la plus courte qui redonne le même nombre, sans exposant
std::string num(double v)
{
    char buf[400];
    if (v == 0) v = 0; // pas de « -0 »
    const auto r = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::fixed);
    return {buf, r.ptr};
}

// Un nom du PDF : les délimiteurs, l'espace et les octets hors de l'ASCII en #xx
std::string pdfName(const std::string& s)
{
    std::string out = "/";
    char buf[8];
    for (char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (c >= 0x21 && c <= 0x7E && std::string_view("#()<>[]{}/%").find(ch) == std::string_view::npos) {
            out += ch;
        } else {
            std::snprintf(buf, sizeof buf, "#%02X", static_cast<unsigned>(c));
            out += buf;
        }
    }
    return s.empty() ? "/Spot" : out;
}

// Des nombres finis, et des couleurs dans les couches de la page
bool valid(const std::vector<PdfVectorLayer>& layers, size_t channels)
{
    const auto color = [channels](const PdfColor& c) { return c.size() == channels && std::all_of(c.begin(), c.end(), [](double v) { return std::isfinite(v); }); };
    for (const PdfVectorLayer& l : layers) {
        for (const PdfPath& p : l.paths) {
            for (const PdfPathElement& e : p.elements)
                for (double v : e.p)
                    if (!std::isfinite(v)) return false;
            if ((p.fill && !color(*p.fill)) || (p.stroke && !color(p.stroke->color))) return false;
            if (p.stroke && (!std::isfinite(p.stroke->width) || !std::isfinite(p.stroke->dashOffset))) return false;
        }
        for (const PdfSelection& s : l.selection)
            for (double v : s.matrix)
                if (!std::isfinite(v)) return false;
    }
    return true;
}

// Opérateurs d'une couleur : ceux du périphérique, ou l'espace /CS0 de la page quand elle a un profil
void color(std::string& out, const PdfColor& c, bool stroke, bool profiled)
{
    if (profiled) out += stroke ? "/CS0 CS " : "/CS0 cs ";
    for (double v : c) out += num(v) + " ";
    if (profiled) out += stroke ? "SC\n" : "sc\n";
    else out += c.size() == 1 ? (stroke ? "G\n" : "g\n") : c.size() == 4 ? (stroke ? "K\n" : "k\n") : stroke ? "RG\n" : "rg\n";
}

void path(std::string& out, const PdfPath& p, bool profiled)
{
    if (!p.fill && !p.stroke) return;
    if (p.fill) color(out, *p.fill, false, profiled);
    if (p.stroke) {
        const PdfStroke& s = *p.stroke;
        color(out, s.color, true, profiled);
        out += num(s.width) + " w " + std::to_string(s.cap) + " J " + std::to_string(s.join) + " j " + num(s.miterLimit) + " M\n[";
        for (double d : s.dashes) out += num(d) + " ";
        out += "] " + num(s.dashOffset) + " d\n";
    }
    for (const PdfPathElement& e : p.elements) {
        const int count = e.kind == PdfPathElement::Kind::Cubic ? 6 : e.kind == PdfPathElement::Kind::Close ? 0 : 2;
        for (int k = 0; k < count; ++k) out += num(e.p[static_cast<size_t>(k)]) + " ";
        out += e.kind == PdfPathElement::Kind::Move ? "m\n" : e.kind == PdfPathElement::Kind::Line ? "l\n" : count ? "c\n" : "h\n";
    }
    out += !p.fill ? "S\n" : p.stroke ? (p.evenOdd ? "B*\n" : "B\n") : (p.evenOdd ? "f*\n" : "f\n");
}

bool selection(std::string& out, const std::vector<PdfSelection>& spans, const PdfSelectionFont& font)
{
    bool open = false;
    int line = 0;
    for (const PdfSelection& s : spans) {
        const auto codes = font.encode(s.text);
        if (!codes) return false;
        if (!open || s.line != line) {
            if (open) out += "ET\n";
            out += "BT\n3 Tr\n/FSelect 1 Tf\n"; // mode 3 : invisible
            open = true;
            line = s.line;
        }
        out += "/Span << /ActualText <FEFF" + utf16Hex(s.text) + "> >> BDC\n";
        for (double v : s.matrix) out += num(v) + " ";
        out += "Tm\n<" + *codes + "> Tj\nEMC\n";
    }
    if (open) out += "ET\n";
    return true;
}

} // namespace

std::u32string utf32(const std::string& utf8)
{
    std::u32string out;
    for (size_t i = 0; i < utf8.size();) {
        const auto c = static_cast<unsigned char>(utf8[i++]);
        const int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        char32_t cp = n == 3 ? c & 0x07 : n == 2 ? c & 0x0F : n == 1 ? c & 0x1F : c;
        for (int k = 0; k < n && i < utf8.size(); ++k) cp = (cp << 6) | (static_cast<unsigned char>(utf8[i++]) & 0x3F);
        out.push_back(cp);
    }
    return out;
}

bool pdfReservedInk(const std::string& name) { return name == "All" || name == "None"; }

std::vector<std::string> pdfInkNames(const std::vector<PdfPlate>& plates)
{
    std::vector<std::string> names;
    for (const PdfPlate& p : plates) names.push_back(p.name);
    for (std::string& name : names) {
        if (!pdfReservedInk(name)) continue;
        const std::string spot = "Spot " + name;
        std::string free = spot;
        for (int n = 2; std::ranges::find(names, free) != names.end(); ++n) free = spot + " " + std::to_string(n);
        name = free;
    }
    return names;
}

std::string pdfInkSpace(const PdfPlate& plate, const std::string& name)
{
    std::string ink;
    for (float v : plate.cmyk) ink += (ink.empty() ? "" : " ") + fixed(std::isfinite(v) ? std::clamp(v, 0.f, 1.f) : 0, 4);
    return "[/Separation " + pdfName(name) + " /DeviceCMYK << /FunctionType 2 /Domain [0 1] /C0 [0 0 0 0] /C1 [" + ink + "] /N 1 >>]";
}

std::optional<std::string> PdfSelectionFont::encode(const std::u32string& text) const
{
    if (chars_.size() > kMaxChars) return std::nullopt;
    std::string out;
    char buf[4];
    for (char32_t c : text) {
        const auto it = chars_.find(c);
        if (it == chars_.end()) return std::nullopt;
        std::snprintf(buf, sizeof buf, "%02X", static_cast<unsigned>(std::distance(chars_.begin(), it) + 1) & 0xFF);
        out += buf;
    }
    return out;
}

std::array<std::string, 3> PdfSelectionFont::objects(size_t first) const
{
    const std::vector<char32_t> chars(chars_.begin(), chars_.end());
    const size_t count = std::min(chars.size(), kMaxChars);
    std::string differences, procs, widths;
    std::string cmap = "/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) "
                       "/Supplement 0 >> def\n/CMapName /ImagineUnicode def\n/CMapType 2 def\n1 begincodespacerange\n<00> <FF>\nendcodespacerange\n";
    for (size_t block = 0; block < count; block += 100) {
        const size_t end = std::min(count, block + 100);
        cmap += std::to_string(end - block) + " beginbfchar\n";
        for (size_t k = block; k < end; ++k) {
            char code[4];
            std::snprintf(code, sizeof code, "%02X", static_cast<unsigned>(k + 1) & 0xFF);
            cmap += std::string("<") + code + "> <" + utf16Hex({chars[k]}) + ">\n";
        }
        cmap += "endbfchar\n";
    }
    cmap += "endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n";
    for (size_t code = 1; code <= count; ++code) {
        differences += " /c" + std::to_string(code);
        procs += " /c" + std::to_string(code) + " " + std::to_string(first + 1) + " 0 R";
    }
    for (size_t k = 0; k < std::max<size_t>(count, 1); ++k) widths += "500 "; // un demi-cadratin : poppler estime le corps d'une police Type 3 d'après cette largeur
    const auto stream = [](const std::string& data) { return "<< /Length " + std::to_string(data.size()) + " >>\nstream\n" + data + "endstream"; };
    return {"<< /Type /Font /Subtype /Type3 /Name /FSelect /FontBBox [0 -250 500 1000] /FontMatrix [0.001 0 0 0.001 0 0] /CharProcs <<" + procs +
                " >> /Encoding << /Type /Encoding /Differences [1" + differences + "] >> /FirstChar 1 /LastChar " +
                std::to_string(std::max<size_t>(count, 1)) + " /Widths [" + widths + "] /Resources << >> /ToUnicode " + std::to_string(first + 2) + " 0 R >>",
            stream("500 0 0 -250 500 1000 d1\n"), stream(cmap)};
}

std::string documentPdf(const std::vector<PdfImagePage>& pages, const std::string& xmp, const std::string& title)
{
    if (pages.empty()) return {};
    PdfSelectionFont font;
    for (const PdfImagePage& p : pages) {
        const auto channels = static_cast<size_t>(p.channels);
        if (p.width <= 0 || p.height <= 0 || (channels != 1 && channels != 3 && channels != 4)) return {};
        const size_t pixels = static_cast<size_t>(p.width) * static_cast<size_t>(p.height);
        if ((p.px.size() != pixels * channels && !(p.px.empty() && !p.plates.empty())) || !valid(p.vectors, channels)) return {};
        if (std::ranges::any_of(p.plates, [&](const PdfPlate& s) { return s.px.size() != pixels; })) return {};
        if (p.profile && p.profile->channels() != p.channels) return {};
        if (p.sheet) {
            const PdfSheet& s = *p.sheet;
            const auto finite = [](double v) { return std::isfinite(v); };
            if (!(s.width > 0 && s.height > 0 && std::isfinite(s.width) && std::isfinite(s.height)) || !std::ranges::all_of(s.image, finite)) return {};
            if (!s.background.empty() && (s.background.size() != channels || !std::ranges::all_of(s.background, finite))) return {};
        }
        for (const PdfVectorLayer& v : p.vectors)
            for (const PdfSelection& s : v.selection) font.add(s.text);
    }
    // Les profils ICC, une fois chacun ; ceux de la version 4 datent du PDF 1.5 (4.0), puis 1.7 (4.2)
    std::vector<IccProfilePtr> profiles;
    bool recent = false;
    for (const PdfImagePage& p : pages) {
        if (!p.profile || std::any_of(profiles.begin(), profiles.end(), [&](const IccProfilePtr& q) { return q->bytes() == p.profile->bytes(); })) continue;
        profiles.push_back(p.profile);
        recent = recent || (p.profile->bytes().size() > 8 && p.profile->bytes()[8] >= 4);
    }
    std::string pdf = std::string(recent ? "%PDF-1.7" : "%PDF-1.4") + "\n%\xE2\xE3\xCF\xD3\n";
    std::vector<size_t> offsets;
    const auto object = [&](const std::string& body) {
        offsets.push_back(pdf.size());
        pdf += std::to_string(offsets.size()) + " 0 obj\n" + body + "\nendobj\n";
    };
    // Objets : 1 catalogue, 2 pages, puis page, contenu, image et tons directs de chaque page ; métadonnées, les trois
    // objets de la police de sélection, les étiquettes de pages, les profils, et la surimpression
    double raw = 1, packed = 0; // les octets d'image à compresser, et ceux qui le sont : l'avancement
    for (const PdfImagePage& p : pages) {
        raw += static_cast<double>(p.px.size());
        for (const PdfPlate& s : p.plates) raw += static_cast<double>(s.px.size());
    }
    std::vector<size_t> first;
    size_t after = 3;
    bool plates = false;
    for (const PdfImagePage& p : pages) {
        first.push_back(after);
        after += 2 + !p.px.empty() + p.plates.size();
        plates = plates || !p.plates.empty();
    }
    const size_t fontObject = after + (xmp.empty() ? 0 : 1);
    bool labels = false;
    std::string kids;
    for (size_t k = 0; k < pages.size(); ++k) {
        labels = labels || !pages[k].label.empty();
        kids += (k ? " " : "") + std::to_string(first[k]) + " 0 R";
    }
    const size_t firstProfile = fontObject + 3 + (labels ? 1 : 0);
    // Les annotations viennent après tout le reste : sans elles, le fichier ne change pas d'un octet
    size_t nextNote = firstProfile + profiles.size() + (plates ? 1 : 0) + (title.empty() ? 0 : 1);
    std::vector<std::string> notes;
    // L'espace de couleur d'une page : son profil, sinon celui du périphérique
    const auto device = [](int channels) { return std::string(channels == 1 ? "/DeviceGray" : channels == 4 ? "/DeviceCMYK" : "/DeviceRGB"); };
    const auto space = [&](const PdfImagePage& p) {
        if (!p.profile) return device(p.channels);
        size_t k = 0;
        while (profiles[k]->bytes() != p.profile->bytes()) ++k;
        return "[/ICCBased " + std::to_string(firstProfile + k) + " 0 R]";
    };
    object("<< /Type /Catalog /Pages 2 0 R" + (xmp.empty() ? std::string() : " /Metadata " + std::to_string(after) + " 0 R") +
           (labels ? " /PageLabels " + std::to_string(fontObject + 3) + " 0 R" : std::string()) + " >>");
    object("<< /Type /Pages /Kids [" + kids + "] /Count " + std::to_string(pages.size()) + " >>");
    for (size_t k = 0; k < pages.size(); ++k) {
        const PdfImagePage& p = pages[k];
        const size_t page = first[k];
        std::string images = p.px.empty() ? std::string() : " /Im0 " + std::to_string(page + 2) + " 0 R";
        for (size_t s = 0; s < p.plates.size(); ++s) images += " /Sp" + std::to_string(s) + " " + std::to_string(page + 2 + !p.px.empty() + s) + " 0 R";
        const double scale = p.sheet ? 1 : 72.0 / std::max(1.0, p.dpi);
        const double w = p.sheet ? p.sheet->width : p.width * scale, h = p.sheet ? p.sheet->height : p.height * scale;
        std::string annots;
        if (!p.sheet && p.height > 0) {
            // Placées par la hauteur telle qu'elle est écrite, arrondie : relues par elle, elles reviennent où elles étaient
            const double high = std::round(h * 100) / 100, unit = high / p.height;
            for (const Note& n : p.notes) {
                const double left = n.position.x * unit, top = high - n.position.y * unit;
                if (!std::isfinite(left) || !std::isfinite(top)) continue;
                const std::string at = std::to_string(nextNote), popup = std::to_string(nextNote + 1);
                nextNote += 2;
                std::string words = n.text;
                std::ranges::replace(words, '\n', '\r'); // un PDF sépare les paragraphes par un retour chariot
                const auto level = [](uint8_t v) { return fixed(v / 255.0, 3); };
                notes.push_back("<< /Type /Annot /Subtype /Text /Rect [" + fixed(left, 3) + " " + fixed(top - kNoteIcon, 3) + " " + fixed(left + kNoteIcon, 3) + " " +
                                fixed(top, 3) + "] /Contents <FEFF" + utf16Hex(utf32(words)) + "> /T <FEFF" + utf16Hex(utf32(n.author)) + "> /C [" + level(n.color.r) + " " +
                                level(n.color.g) + " " + level(n.color.b) + "] /Name /Comment /F 28 /Open false /Popup " + popup + " 0 R >>");
                // La fenêtre du texte : 240 × 140 pixels, à droite de l'icône et 20 pixels plus bas (PhotoCraft)
                notes.push_back("<< /Type /Annot /Subtype /Popup /Parent " + at + " 0 R /Rect [" + fixed(left + 20 * unit, 3) + " " + fixed(top - 160 * unit, 3) + " " +
                                fixed(left + 260 * unit, 3) + " " + fixed(top - 20 * unit, 3) + "] /F 28 /Open false >>");
                annots += (annots.empty() ? "" : " ") + at + " 0 R " + popup + " 0 R";
            }
        }
        object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + fixed(w, 2) + " " + fixed(h, 2) + "] /Resources << /XObject <<" + images + " >> /Font << /FSelect " +
               std::to_string(fontObject) + " 0 R >>" + (p.plates.empty() ? std::string() : " /ExtGState << /GS0 " + std::to_string(firstProfile + profiles.size()) + " 0 R >>") +
               (p.profile ? " /ColorSpace << /CS0 " + space(p) + " >>" : std::string()) + " >> /Contents " + std::to_string(page + 1) +
               " 0 R" + (annots.empty() ? std::string() : " /Annots [" + annots + "]") + " >>");
        // Une page blanche explicite : tous les lecteurs montrent du papier
        std::string content = "q ";
        if (p.sheet && !p.sheet->background.empty()) color(content, p.sheet->background, false, p.profile != nullptr);
        else content += "1 g ";
        content += "0 0 " + fixed(w, 2) + " " + fixed(h, 2) + " re f Q\n";
        const std::array<double, 4> at = p.sheet ? p.sheet->image : std::array<double, 4>{0, 0, w, h};
        const bool mirror = p.sheet && p.sheet->mirror;
        if (mirror) content += "q -1 0 0 1 " + fixed(w, 3) + " 0 cm\n";
        const std::string place = fixed(at[2], 3) + " 0 0 " + fixed(at[3], 3) + " " + fixed(at[0], 3) + " " + fixed(p.sheet ? h - at[1] - at[3] : 0, 3) + " cm ";
        if (!p.px.empty()) content += "q " + place + "/Im0 Do Q\n";
        if (!p.vectors.empty()) {
            content += "q\n" + num(scale) + " 0 0 " + num(-scale) + " 0 " + num(h) + " cm\n";
            for (const PdfVectorLayer& v : p.vectors) {
                for (const PdfPath& one : v.paths) path(content, one, p.profile != nullptr);
                if (!selection(content, v.selection, font)) return {};
            }
            content += "Q\n";
        }
        // En surimpression, une encre ne touche pas aux autres
        for (size_t s = 0; s < p.plates.size(); ++s) content += "q /GS0 gs " + place + "/Sp" + std::to_string(s) + " Do Q\n";
        if (mirror) content += "Q\n";
        const std::string z = deflate(reinterpret_cast<const uint8_t*>(content.data()), content.size());
        object("<< /Length " + std::to_string(z.size()) + " /Filter /FlateDecode >>\nstream\n" + z + "\nendstream");
        const auto image = [&](const std::string& colors, const std::vector<uint8_t>& px) {
            const ProgressPart part(packed / raw, (packed + static_cast<double>(px.size())) / raw);
            packed += static_cast<double>(px.size());
            const std::string data = deflate(px.data(), px.size(), true);
            object("<< /Type /XObject /Subtype /Image /Width " + std::to_string(p.width) + " /Height " + std::to_string(p.height) +
                   " /ColorSpace " + colors + " /BitsPerComponent 8 /Filter /FlateDecode /Length " + std::to_string(data.size()) + " >>\nstream\n" + data +
                   "\nendstream");
        };
        if (!p.px.empty()) image(space(p), p.px);
        const std::vector<std::string> inks = pdfInkNames(p.plates);
        for (size_t s = 0; s < p.plates.size(); ++s) image(pdfInkSpace(p.plates[s], inks[s]), p.plates[s].px);
    }
    // Sans compression : un lecteur de métadonnées trouve le paquet en parcourant le fichier
    if (!xmp.empty()) object("<< /Type /Metadata /Subtype /XML /Length " + std::to_string(xmp.size()) + " >>\nstream\n" + xmp + "\nendstream");
    for (const std::string& body : font.objects(fontObject)) object(body);
    if (labels) {
        // Chaque page a son entrée : une étiquette vaut jusqu'à la suivante
        std::string nums;
        for (size_t k = 0; k < pages.size(); ++k)
            nums += (k ? " " : "") + std::to_string(k) + (pages[k].label.empty() ? std::string(" << >>") : " << /P <FEFF" + utf16Hex(utf32(pages[k].label)) + "> >>");
        object("<< /Nums [" + nums + "] >>");
    }
    for (const IccProfilePtr& p : profiles) {
        const std::string z = deflate(p->bytes().data(), p->bytes().size());
        object("<< /N " + std::to_string(p->channels()) + " /Alternate " + device(p->channels()) + " /Filter /FlateDecode /Length " + std::to_string(z.size()) +
               " >>\nstream\n" + z + "\nendstream");
    }
    if (plates) object(kPdfOverprint);
    if (!title.empty()) object("<< /Title <FEFF" + utf16Hex(utf32(title)) + "> >>");
    const size_t info = title.empty() ? 0 : offsets.size();
    for (const std::string& n : notes) object(n);
    const size_t xref = pdf.size();
    const std::string size = std::to_string(offsets.size() + 1);
    pdf += "xref\n0 " + size + "\n0000000000 65535 f \n";
    char row[32];
    for (size_t at : offsets) {
        std::snprintf(row, sizeof row, "%010zu 00000 n \n", at);
        pdf += row;
    }
    pdf += "trailer\n<< /Size " + size + " /Root 1 0 R" + (info ? " /Info " + std::to_string(info) + " 0 R" : std::string()) + " >>\nstartxref\n" + std::to_string(xref) + "\n%%EOF\n";
    return pdf;
}

std::vector<PdfPlate> pdfPlates(const Document& doc, Rect r)
{
    std::vector<PdfPlate> out;
    if (r.empty()) return out;
    const bool inks = doc.color.format.mode == ColorMode::Multichannel;
    std::vector<float> row(static_cast<size_t>(r.w));
    for (const AlphaChannel& c : doc.channels) {
        if (c.quickMask || (!c.spot && !inks)) continue;
        PdfPlate p;
        p.name = c.name;
        if (c.spot) p.rgb = c.color, p.solidity = std::clamp(c.opacity, 0.f, 1.f);
        p.cmyk = rgbToCmyk(p.rgb, doc.color.format.mode == ColorMode::Cmyk ? doc.color.cmyk.get() : workingCmyk());
        p.px.resize(static_cast<size_t>(r.w) * static_cast<size_t>(r.h));
        for (int y = 0; y < r.h; ++y) {
            readMaskRow(c.plane, r.x, r.y + y, r.w, row.data());
            uint8_t* o = &p.px[static_cast<size_t>(y) * static_cast<size_t>(r.w)];
            for (float v : row) *o++ = static_cast<uint8_t>(std::lround(std::clamp(c.spot ? v : 1.f - v, 0.f, 1.f) * 255.f));
        }
        out.push_back(std::move(p));
    }
    return out;
}

std::string xmpWithPlates(std::string xmp, const std::vector<PdfPlate>& plates)
{
    if (plates.empty()) return xmp;
    std::string s = "  <rdf:Description rdf:about=\"\" xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\""
                    " xmlns:pcsp=\"http://ns.getartcraft.com/photocraft/spot-plates/1.0/\">\n   <pcsp:plates>\n    <rdf:Seq>\n";
    const auto two = [](float v) {
        const double r = std::round(static_cast<double>(v) * 100) / 100;
        return fixed(r == 0 ? 0 : r, 2);
    };
    for (size_t k = 0; k < plates.size(); ++k) {
        const PdfPlate& p = plates[k];
        const std::array<float, 3> lab = srgbToLab(p.rgb);
        char hex[8];
        const auto level = [&](size_t c) { return static_cast<unsigned>(std::lround(std::clamp(p.rgb[c], 0.f, 1.f) * 255)); };
        std::snprintf(hex, sizeof hex, "#%02X%02X%02X", level(0), level(1), level(2));
        const auto field = [&](const char* name, const std::string& value) { s += std::string("      <pcsp:") + name + ">" + value + "</pcsp:" + name + ">\n"; };
        s += "     <rdf:li rdf:parseType=\"Resource\">\n";
        field("index", std::to_string(k));
        field("name", xmpEscaped(p.name));
        field("labL", two(lab[0]));
        field("labA", two(lab[1]));
        field("labB", two(lab[2]));
        field("srgb", hex);
        field("solidity", std::to_string(std::lround(p.solidity * 100)));
        s += "     </rdf:li>\n";
    }
    s += "    </rdf:Seq>\n   </pcsp:plates>\n  </rdf:Description>\n";
    return xmpWithDescription(std::move(xmp), s);
}

bool pdfPlainLayer(const Layer& l)
{
    return l.visible && l.blend == BlendMode::Normal && l.opacity == 255 && l.fillOpacity == 255 && !l.clipped && !l.mask &&
           !(l.style && l.style->enabled && !l.style->items.empty()) && l.advanced.isDefault() && !l.group && l.depth == 0;
}

std::optional<PdfPath> pdfShape(const Layer& l, const DocumentColor& dc)
{
    if (!l.shape || !l.vmask || !l.vmask->enabled || l.vmask->inverted || l.vmask->density != 1.f || l.vmask->feather != 0.f) return std::nullopt;
    if (!l.fill && !l.stroke) return std::nullopt;
    const auto color = [&dc](const std::array<float, 3>& c, const ExactInks& inks) -> std::optional<PdfColor> {
        for (float v : c)
            if (!(v >= 0 && v <= 1)) return std::nullopt;
        return paperColor(dc, c, inks.find(c));
    };
    PdfPath out;
    if (l.fill) {
        if (l.fill->kind != FillContent::Kind::Solid || !(out.fill = color(l.fill->color, l.fill->inks))) return std::nullopt;
    }
    if (l.stroke) {
        const ShapeStroke& s = *l.stroke;
        const auto c = color(s.color, s.inks);
        if (s.align != StrokeAlign::Center || s.opacity != 1.f || !(s.width > 0) || !c) return std::nullopt;
        PdfStroke p;
        p.color = *c;
        p.width = s.width;
        p.cap = static_cast<int>(s.cap);
        p.join = static_cast<int>(s.join);
        p.miterLimit = s.miterLimit;
        for (float d : s.dashes) p.dashes.push_back(d * s.width);
        p.dashOffset = s.dashOffset * s.width;
        out.stroke = p;
    }
    const Path& path = l.vmask->path;
    if (path.subpaths.size() != 1) return std::nullopt;
    const Subpath& sub = path.subpaths[0];
    if (!sub.closed || sub.knots.size() < 2 || path.appliedOp(0) != PathOp::Combine) return std::nullopt;
    out.evenOdd = path.rule == FillRule::EvenOdd;
    out.elements.push_back({PdfPathElement::Kind::Move, {sub.knots[0].anchor.x, sub.knots[0].anchor.y}});
    for (size_t k = 0; k < sub.knots.size(); ++k) {
        const Knot &a = sub.knots[k], &b = sub.knots[(k + 1) % sub.knots.size()];
        out.elements.push_back({PdfPathElement::Kind::Cubic, {a.out.x, a.out.y, b.in.x, b.in.y, b.anchor.x, b.anchor.y}});
    }
    out.elements.push_back({PdfPathElement::Kind::Close, {}});
    return out;
}

} // namespace img
