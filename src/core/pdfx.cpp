#include "pdfx.h"

#include "colormanage.h"
#include "document.h"
#include "paperimage.h"
#include "pdfsyntax.h"
#include "pdfwriter.h"
#include "xmp.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace img {

namespace {

using namespace pdfsyntax;

constexpr double kMmToPoints = 72.0 / 25.4;

// Ce que Info et l'XMP nomment GTS_PDFXVersion
const char* versionKey(PdfXStandard s)
{
    return s == PdfXStandard::X1a2001 ? "PDF/X-1:2001" : s == PdfXStandard::X3_2002 ? "PDF/X-3:2002" : "PDF/X-4";
}

std::string_view profileClass(const IccProfile& p)
{
    return p.bytes().size() < 16 ? std::string_view() : std::string_view(reinterpret_cast<const char*>(p.bytes().data()) + 12, 4);
}

// Un profil réduit à son en-tête ne décrit aucune couleur
bool readsColors(const IccProfilePtr& p)
{
    return ColorTransform::make(p, IccProfile::builtin("lab-d50"), RenderingIntent::RelativeColorimetric, false) != nullptr;
}

// Un lien entre appareils ou un profil abstrait n'a pas d'espace de couleur à lui
bool describesColor(const IccProfilePtr& p, ColorMode mode)
{
    if (!p || p->space() != spaceOf(mode)) return false;
    const std::string_view c = profileClass(*p);
    return (c == "scnr" || c == "mntr" || c == "prtr" || c == "spac") && readsColors(p);
}

bool converts(const PdfXOptions& o) { return o.convert || !pdfXKeepsIccColor(o.standard); }

// Le nombre tel que le fichier l'écrit, au centième de point
double written(double v)
{
    const std::string text = fixed(v, 2);
    double out = 0;
    std::from_chars(text.data(), text.data() + text.size(), out);
    return out;
}

struct PageBoxes {
    double w = 0, h = 0;
    std::array<double, 4> trim{};
    bool valid = false; // la rogne garde une surface, une fois arrondie
};
PageBoxes boxes(const Document& doc, double bleedMm)
{
    const double scale = 72.0 / std::max(1.0, doc.resolution), b = std::max(0.0, bleedMm) * kMmToPoints;
    PageBoxes p{doc.width() * scale, doc.height() * scale, {}, false};
    p.trim = {written(b), written(b), written(p.w - b), written(p.h - b)};
    p.valid = std::isfinite(b) && p.trim[2] > p.trim[0] && p.trim[3] > p.trim[1];
    return p;
}

// Une chaîne PDF : telle quelle en ASCII imprimable, sinon en UTF-16
std::string text(const std::string& s)
{
    if (!std::ranges::all_of(s, [](char c) { return c >= 0x20 && c < 0x7F; })) return "<FEFF" + utf16Hex(utf32(s)) + ">";
    std::string out = "(";
    for (char c : s) {
        if (c == '(' || c == ')' || c == '\\') out += '\\';
        out += c;
    }
    return out + ")";
}

// Les caractères que l'XML ne peut pas tenir deviennent des espaces, dans Info comme dans l'XMP : les deux doivent s'accorder
std::string cleanTitle(const std::string& title)
{
    std::string out;
    for (size_t i = 0; i < title.size(); ++i) {
        const auto c = static_cast<unsigned char>(title[i]);
        const auto next = [&](size_t k) { return i + k < title.size() ? static_cast<unsigned char>(title[i + k]) : 0; };
        if (c < 0x20 || c == 0x7F) out += ' ';
        else if (c == 0xC2 && next(1) >= 0x80 && next(1) < 0xA0) out += ' ', ++i; // U+0080 à U+009F
        else if (c == 0xEF && next(1) == 0xBF && next(2) >= 0xBE) out += ' ', i += 2; // U+FFFE et U+FFFF
        else out += title[i];
    }
    const size_t first = out.find_first_not_of(' ');
    return first == std::string::npos ? "Untitled" : out.substr(first, out.find_last_not_of(' ') - first + 1);
}

// 32 chiffres hexadécimaux tirés des pixels, des valeurs d'Info et de l'heure (deux passes FNV-1a)
std::string fileId(const uint8_t* data, size_t size, std::initializer_list<std::string_view> info, uint64_t salt)
{
    const auto pass = [&](uint64_t seed) {
        uint64_t h = seed ^ salt;
        const auto add = [&](uint8_t b) { h = (h ^ b) * 0x100000001b3ull; };
        for (std::string_view s : info) {
            for (char c : s) add(static_cast<uint8_t>(c));
            add(0);
        }
        for (size_t i = 0; i < size; ++i) add(data[i]);
        return h;
    };
    char out[40];
    std::snprintf(out, sizeof out, "%016llx%016llx", static_cast<unsigned long long>(pass(0xcbf29ce484222325ull)), static_cast<unsigned long long>(pass(0x84222325cbf29ce4ull)));
    return out;
}

struct Written {
    std::string pdf, xmp; // D:20251009085320+00'00' et 2025-10-09T08:53:20+00:00
};
Written dates(int64_t seconds)
{
    using namespace std::chrono;
    const sys_seconds at{std::chrono::seconds(std::max<int64_t>(0, seconds))};
    const auto day = floor<days>(at);
    const year_month_day d(day);
    const hh_mm_ss t(at - day);
    const int v[6] = {static_cast<int>(d.year()), static_cast<int>(static_cast<unsigned>(d.month())), static_cast<int>(static_cast<unsigned>(d.day())),
                      static_cast<int>(t.hours().count()), static_cast<int>(t.minutes().count()), static_cast<int>(t.seconds().count())};
    char pdf[96], xmp[96];
    std::snprintf(pdf, sizeof pdf, "D:%04d%02d%02d%02d%02d%02d+00'00'", v[0], v[1], v[2], v[3], v[4], v[5]);
    std::snprintf(xmp, sizeof xmp, "%04d-%02d-%02dT%02d:%02d:%02d+00:00", v[0], v[1], v[2], v[3], v[4], v[5]);
    return {pdf, xmp};
}

std::string xmpPacket(const std::string& title, const std::string& id, const std::string& date, PdfXStandard standard)
{
    const std::string doc = "uuid:" + id.substr(0, 8) + "-" + id.substr(8, 4) + "-" + id.substr(12, 4) + "-" + id.substr(16, 4) + "-" + id.substr(20);
    return "<?xpacket begin=\"\xEF\xBB\xBF\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n"
           "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">\n"
           " <rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">\n"
           "  <rdf:Description rdf:about=\"\"\n"
           "    xmlns:dc=\"http://purl.org/dc/elements/1.1/\"\n"
           "    xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\"\n"
           "    xmlns:pdf=\"http://ns.adobe.com/pdf/1.3/\"\n"
           "    xmlns:xmpMM=\"http://ns.adobe.com/xap/1.0/mm/\"\n"
           "    xmlns:pdfxid=\"http://www.npes.org/pdfx/ns/id/\">\n"
           "   <dc:format>application/pdf</dc:format>\n"
           "   <dc:title><rdf:Alt><rdf:li xml:lang=\"x-default\">" + xmpEscaped(title) + "</rdf:li></rdf:Alt></dc:title>\n"
           "   <xmp:CreateDate>" + date + "</xmp:CreateDate>\n"
           "   <xmp:ModifyDate>" + date + "</xmp:ModifyDate>\n"
           "   <xmp:MetadataDate>" + date + "</xmp:MetadataDate>\n"
           "   <xmp:CreatorTool>Imagine</xmp:CreatorTool>\n"
           "   <pdf:Producer>Imagine</pdf:Producer>\n"
           "   <pdf:Trapped>False</pdf:Trapped>\n"
           "   <xmpMM:DocumentID>" + doc + "</xmpMM:DocumentID>\n"
           "   <xmpMM:InstanceID>" + doc + "</xmpMM:InstanceID>\n"
           "   <xmpMM:VersionID>1</xmpMM:VersionID>\n"
           "   <xmpMM:RenditionClass>default</xmpMM:RenditionClass>\n"
           "   <pdfxid:GTS_PDFXVersion>" + versionKey(standard) + "</pdfxid:GTS_PDFXVersion>\n"
           "  </rdf:Description>\n"
           " </rdf:RDF>\n"
           "</x:xmpmeta>\n"
           "<?xpacket end=\"w\"?>";
}

} // namespace

const char* pdfXId(PdfXStandard s) { return s == PdfXStandard::X1a2001 ? "x1a2001" : s == PdfXStandard::X3_2002 ? "x3-2002" : "x4-2008"; }
const char* pdfXName(PdfXStandard s) { return s == PdfXStandard::X1a2001 ? "PDF/X-1a:2001" : s == PdfXStandard::X3_2002 ? "PDF/X-3:2002" : "PDF/X-4:2008"; }

std::optional<PdfXStandard> pdfXFromId(std::string_view id)
{
    std::string s(id);
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    if (s == "x1a2001" || s == "x1a" || s == "x1a-2001") return PdfXStandard::X1a2001;
    if (s == "x3-2002" || s == "x3" || s == "x32002") return PdfXStandard::X3_2002;
    if (s == "x4-2008" || s == "x4" || s == "x42008") return PdfXStandard::X4;
    return std::nullopt;
}

bool pdfXTakesIcc(PdfXStandard s, int major) { return major == 2 || (major == 4 && s == PdfXStandard::X4); }
bool pdfXKeepsIccColor(PdfXStandard s) { return s != PdfXStandard::X1a2001; }
int iccMajor(const IccProfile& p) { return p.bytes().size() > 8 ? p.bytes()[8] : 0; }

bool pdfXTakesOutput(const IccProfilePtr& p)
{
    return p && p->space() == IccSpace::Cmyk && profileClass(*p) == "prtr" && p->isOutputCapable() && readsColors(p);
}

IccProfilePtr pdfXOutput(const Document& doc, const PdfXOptions& o)
{
    if (o.profile) return o.profile;
    if (o.output == "document") return doc.color.format.mode == ColorMode::Cmyk ? documentProfile(doc.color) : nullptr;
    return o.output == "working-cmyk" ? workingProfile(ColorMode::Cmyk) : resolveProfile(o.output);
}

bool pdfXKeepsNumbers(const Document& doc, const PdfXOptions& o)
{
    const DocumentColor& c = doc.color;
    // Le gris sort en encre noire, sauf s'il garde un profil que le document porte
    if (c.format.mode == ColorMode::Grayscale) return converts(o) || !embeddedProfile(c);
    if (c.format.mode != ColorMode::Cmyk) return false;
    // Le même profil par ses octets : deux profils de même nom peuvent différer
    const IccProfilePtr own = documentProfile(c), to = pdfXOutput(doc, o);
    return own && to && own->bytes() == to->bytes();
}

PdfXProblem pdfXProblem(const Document& doc, const PdfXOptions& o)
{
    const DocumentColor& c = doc.color;
    const ColorMode m = c.format.mode;
    if (doc.width() <= 0 || doc.height() <= 0 || (m != ColorMode::Rgb && m != ColorMode::Grayscale && m != ColorMode::Cmyk)) return PdfXProblem::Mode;
    if (!boxes(doc, o.bleedMm).valid) return PdfXProblem::NoTrim;
    const IccProfilePtr to = pdfXOutput(doc, o);
    if (!to) return PdfXProblem::NoOutput;
    if (!pdfXTakesOutput(to)) return PdfXProblem::OutputKind;
    if (!pdfXTakesIcc(o.standard, iccMajor(*to))) return PdfXProblem::OutputVersion;
    if (pdfXKeepsNumbers(doc, o)) return PdfXProblem::None;
    const IccProfilePtr from = paperSource(c);
    if (!describesColor(from, m)) return PdfXProblem::Source;
    if (!converts(o) && !pdfXTakesIcc(o.standard, iccMajor(*from))) return PdfXProblem::SourceVersion;
    return PdfXProblem::None;
}

PdfXResult documentPdfX(const Document& doc, const PdfXOptions& o, const std::string& title, int64_t seconds)
{
    PdfXResult r;
    if (r.problem = pdfXProblem(doc, o); r.problem != PdfXProblem::None) return r;
    const IccProfilePtr output = pdfXOutput(doc, o), source = pdfXKeepsNumbers(doc, o) ? nullptr : paperSource(doc.color);
    const RenderingIntent intent = colorSettings().intent;
    ColorTransformPtr to;
    if (source && converts(o)) {
        to = ColorTransform::make(source, output, intent, colorSettings().blackPoint);
        if (!to) {
            r.problem = PdfXProblem::Convert;
            return r;
        }
        r.from = source->description();
        r.to = output->description();
    }
    // Le papier reste du papier : la conversion pose le blanc à une fraction d'encre près, un voile sur toute la page. La
    // colorimétrie absolue, elle, montre le blanc du papier d'origine
    const PaperImage image = paperImage(doc, doc.bounds(), to, to && doc.color.format.mode != ColorMode::Cmyk && intent != RenderingIntent::AbsoluteColorimetric);
    if (image.px.empty()) {
        r.problem = PdfXProblem::Convert;
        return r;
    }
    const IccProfilePtr tagged = to ? nullptr : source;
    const PageBoxes page = boxes(doc, o.bleedMm);
    const std::string name = cleanTitle(title), condition = text(output->description()), when = std::to_string(output->hash());
    const std::string id = fileId(image.px.data(), image.px.size(), {name, pdfXId(o.standard), output->description(), fixed(o.bleedMm, 4), when}, static_cast<uint64_t>(seconds));
    const Written date = dates(seconds);
    const bool x4 = o.standard == PdfXStandard::X4;

    std::string pdf = std::string(x4 ? "%PDF-1.6" : "%PDF-1.3") + "\n%\xE2\xE3\xCF\xD3\n";
    std::vector<size_t> offsets;
    const auto object = [&](const std::string& body) {
        offsets.push_back(pdf.size());
        pdf += std::to_string(offsets.size()) + " 0 obj\n" + body + "\nendobj\n";
    };
    const auto stream = [&](const std::string& dict, const std::string& data) {
        object("<< " + dict + " /Length " + std::to_string(data.size()) + " >>\nstream\n" + data + "\nendstream");
    };
    // Objets : 1 catalogue, 2 pages, 3 page, 4 contenu, 5 image, 6 profil de sortie, 7 Info, puis le profil de l'image et l'XMP
    const std::string w = fixed(page.w, 2), h = fixed(page.h, 2);
    // « Custom » : le profil joint définit la condition. Un nom du registre ne se déduit pas d'un profil
    object("<< /Type /Catalog /Pages 2 0 R" + (x4 ? " /Metadata " + std::to_string(tagged ? 9 : 8) + " 0 R" : std::string()) +
           " /OutputIntents [<< /Type /OutputIntent /S /GTS_PDFX /OutputConditionIdentifier (Custom) /OutputCondition " + condition + " /Info " + condition +
           " /DestOutputProfile 6 0 R >>] >>");
    object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>");
    std::string trim;
    for (double v : page.trim) trim += (trim.empty() ? "" : " ") + fixed(v, 2);
    object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + w + " " + h + "] /BleedBox [0 0 " + w + " " + h + "] /TrimBox [" + trim +
           "] /Resources << /XObject << /Im0 5 0 R >> >> /Contents 4 0 R >>");
    const std::string content = "q 1 g 0 0 " + w + " " + h + " re f Q\nq " + fixed(page.w, 3) + " 0 0 " + fixed(page.h, 3) + " 0 0 cm /Im0 Do Q\n";
    stream("/Filter /FlateDecode", deflate(reinterpret_cast<const uint8_t*>(content.data()), content.size()));
    const std::string device = image.channels == 1 ? "/DeviceGray" : image.channels == 4 ? "/DeviceCMYK" : "/DeviceRGB";
    const std::string pixels = deflate(image.px.data(), image.px.size());
    if (pixels.empty()) {
        r.problem = PdfXProblem::Convert;
        return r;
    }
    stream("/Type /XObject /Subtype /Image /Width " + std::to_string(image.width) + " /Height " + std::to_string(image.height) + " /ColorSpace " +
               (tagged ? std::string("[/ICCBased 8 0 R]") : device) + " /BitsPerComponent 8 /Filter /FlateDecode",
           pixels);
    stream("/N 4 /Filter /FlateDecode", deflate(output->bytes().data(), output->bytes().size()));
    object("<< /Title " + text(name) + " /Creator (Imagine) /Producer (Imagine) /CreationDate (" + date.pdf + ") /ModDate (" + date.pdf +
           ") /Trapped /False /GTS_PDFXVersion (" + versionKey(o.standard) + ")" +
           (o.standard == PdfXStandard::X1a2001 ? " /GTS_PDFXConformance (PDF/X-1a:2001)" : "") + " >>");
    if (tagged)
        stream("/N " + std::to_string(tagged->channels()) + " /Alternate " + device + " /Filter /FlateDecode", deflate(tagged->bytes().data(), tagged->bytes().size()));
    // Sans compression : un outil de contrôle le lit sans rien décoder
    if (x4) stream("/Type /Metadata /Subtype /XML", xmpPacket(name, id, date.xmp, o.standard));
    const size_t xref = pdf.size();
    const std::string count = std::to_string(offsets.size() + 1);
    pdf += "xref\n0 " + count + "\n0000000000 65535 f \n";
    char row[40];
    for (size_t at : offsets) {
        std::snprintf(row, sizeof row, "%010zu 00000 n \n", at);
        pdf += row;
    }
    pdf += "trailer\n<< /Size " + count + " /Root 1 0 R /Info 7 0 R /ID [<" + id + "> <" + id + ">] >>\nstartxref\n" + std::to_string(xref) + "\n%%EOF\n";
    r.bytes = std::move(pdf);
    return r;
}

} // namespace img
