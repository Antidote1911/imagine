#include "pdfexport.h"

#include "pdfx.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <zlib.h>

namespace img {

namespace {

std::string deflate(const uint8_t* data, std::size_t size)
{
    uLongf len = compressBound(static_cast<uLong>(size));
    std::string out(len, '\0');
    if (compress2(reinterpret_cast<Bytef*>(out.data()), &len, data, static_cast<uLong>(size), Z_BEST_COMPRESSION) != Z_OK) return {};
    out.resize(len);
    return out;
}

// Une chaîne de texte PDF : en UTF-16BE (avec marque d'ordre), en hexadécimal, pour les accents du titre
std::string textString(const std::string& utf8)
{
    std::u16string u;
    for (std::size_t i = 0; i < utf8.size();) {
        const auto c = static_cast<unsigned char>(utf8[i]);
        char32_t cp = c;
        int n = 0;
        if (c >= 0xF0) cp = c & 0x07, n = 3;
        else if (c >= 0xE0) cp = c & 0x0F, n = 2;
        else if (c >= 0xC0) cp = c & 0x1F, n = 1;
        ++i;
        for (int k = 0; k < n && i < utf8.size(); ++k, ++i) cp = (cp << 6) | (static_cast<unsigned char>(utf8[i]) & 0x3F);
        if (cp >= 0x10000) {
            cp -= 0x10000;
            u.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
            u.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
        } else {
            u.push_back(static_cast<char16_t>(cp));
        }
    }
    std::string out = "<FEFF";
    char buf[8];
    for (char16_t ch : u) {
        std::snprintf(buf, sizeof buf, "%04X", static_cast<unsigned>(ch));
        out += buf;
    }
    return out + ">";
}

uint32_t be32(const std::vector<uint8_t>& b, std::size_t at)
{
    return static_cast<uint32_t>(b[at]) << 24 | static_cast<uint32_t>(b[at + 1]) << 16 | static_cast<uint32_t>(b[at + 2]) << 8 | b[at + 3];
}

// La version du PDF qui connaît cette révision ICC (ISO 32000-1, table 67 ; ISO 32000-2, table 66)
const char* pdfVersionFor(const std::vector<uint8_t>& icc)
{
    if (icc.empty()) return "1.4";
    const int major = icc[8], minor = icc[9] >> 4;
    if (major == 2) return minor == 3 || minor == 4 ? "1.5" : "1.4";
    return minor == 0 ? "1.5" : minor == 1 ? "1.6" : minor == 2 ? "1.7" : "2.0";
}

} // namespace

std::vector<uint8_t> pdfRgbProfile(const IccProfilePtr& p)
{
    if (!p || p->bytes().size() < 132) return {};
    const std::vector<uint8_t>& all = p->bytes();
    const std::size_t size = be32(all, 0);
    if (size < 132 || size > all.size()) return {};
    // Le moteur de couleur lit comme XYZ un espace de connexion inconnu, et laisse de côté une balise abîmée : le lecteur du
    // PDF, lui, reçoit les octets d'origine
    const std::string pcs(all.begin() + 20, all.begin() + 24);
    if (pcs != "XYZ " && pcs != "Lab ") return {};
    const uint32_t tags = be32(all, 128);
    if (tags > (size - 132) / 12) return {};
    for (uint32_t i = 0; i < tags; ++i)
        if (uint64_t{be32(all, 136 + i * std::size_t{12})} + be32(all, 140 + i * std::size_t{12}) > size) return {};
    if ((all[8] != 2 && all[8] != 4) || !describesColor(p, ColorMode::Rgb)) return {};
    return {all.begin(), all.begin() + static_cast<std::ptrdiff_t>(size)};
}

std::string imagePdf(const std::vector<PdfPage>& pages, const std::string& title, const std::string& xmp)
{
    if (pages.empty()) return {};
    // Le profil du document, le même pour toutes les pages
    std::vector<uint8_t> profile;
    for (const PdfPage& p : pages)
        if (profile = pdfRgbProfile(p.profile); !profile.empty()) break;
    const std::string version = pdfVersionFor(profile);
    std::string pdf = "%PDF-" + version + "\n%\xE2\xE3\xCF\xD3\n";
    std::vector<std::size_t> offsets(1, 0); // objet 0 : l'entrée libre de la table
    const auto begin = [&](int id) {
        if (static_cast<std::size_t>(id) >= offsets.size()) offsets.resize(static_cast<std::size_t>(id) + 1, 0);
        offsets[static_cast<std::size_t>(id)] = pdf.size();
        pdf += std::to_string(id) + " 0 obj\n";
    };
    const auto stream = [&](int id, const std::string& dict, const std::string& data) {
        begin(id);
        pdf += "<<" + dict + " /Length " + std::to_string(data.size()) + ">>\nstream\n";
        pdf += data;
        pdf += "\nendstream\nendobj\n";
    };
    // Objets : 1 catalogue, 2 arbre des pages, 3 informations ; puis par page : page, contenu, image, masque
    const int perPage = 4;
    // Le profil est l'objet suivant
    const int profileId = 4 + static_cast<int>(pages.size()) * perPage;
    const std::string rgb = !profile.empty() ? "[/ICCBased " + std::to_string(profileId) + " 0 R]" : "/DeviceRGB";
    // Viennent après lui, s'il y en a : les tons directs de chaque page, leur surimpression, puis les métadonnées
    int next = profileId + (profile.empty() ? 0 : 1);
    std::vector<int> firstPlate;
    bool plates = false;
    for (const PdfPage& p : pages) {
        firstPlate.push_back(next);
        next += static_cast<int>(p.plates.size());
        plates = plates || !p.plates.empty();
    }
    const int overprint = next, metadata = next + plates;
    std::string kids;
    for (std::size_t p = 0; p < pages.size(); ++p) kids += std::to_string(4 + static_cast<int>(p) * perPage) + " 0 R ";
    begin(1);
    pdf += "<</Type /Catalog /Pages 2 0 R" + (xmp.empty() ? std::string() : " /Metadata " + std::to_string(metadata) + " 0 R") + ">>\nendobj\n";
    begin(2);
    pdf += "<</Type /Pages /Kids [" + kids + "] /Count " + std::to_string(pages.size()) + ">>\nendobj\n";
    begin(3);
    pdf += "<</Producer " + textString("Imagine") + (title.empty() ? std::string() : " /Title " + textString(title)) + ">>\nendobj\n";
    for (std::size_t p = 0; p < pages.size(); ++p) {
        const PdfPage& pg = pages[p];
        const std::size_t count = static_cast<std::size_t>(pg.width) * static_cast<std::size_t>(pg.height);
        if (pg.width <= 0 || pg.height <= 0 || (pg.jpeg.empty() && pg.rgb.size() != count * 3)) return {};
        if (std::ranges::any_of(pg.plates, [&](const PdfPlate& s) { return s.px.size() != count; })) return {};
        const bool masked = pg.alpha.size() == count;
        const int page = 4 + static_cast<int>(p) * perPage, content = page + 1, image = page + 2, mask = page + 3;
        const std::string w = std::to_string(pg.width), h = std::to_string(pg.height);
        begin(page);
        // Taille de la page en points, trois décimales au plus
        const auto points = [&pg](int pixels) {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%lld", static_cast<long long>(std::llround(pixels * 72000.0 / std::max(1.0, pg.dpi))));
            std::string s = buf;
            if (s.size() < 4) s.insert(0, 4 - s.size(), '0');
            s.insert(s.size() - 3, 1, '.');
            while (s.back() == '0') s.pop_back();
            if (s.back() == '.') s.pop_back();
            return s;
        };
        const std::string pw = points(pg.width), ph = points(pg.height);
        std::string inks, drawn = "q " + pw + " 0 0 " + ph + " 0 0 cm /Im0 Do Q";
        for (std::size_t s = 0; s < pg.plates.size(); ++s) {
            const std::string name = "/Sp" + std::to_string(s);
            inks += " " + name + " " + std::to_string(firstPlate[p] + static_cast<int>(s)) + " 0 R";
            drawn += "\nq /GS0 gs " + pw + " 0 0 " + ph + " 0 0 cm " + name + " Do Q";
        }
        pdf += "<</Type /Page /Parent 2 0 R /MediaBox [0 0 " + pw + " " + ph + "] /Resources <</XObject <</Im0 " +
               std::to_string(image) + " 0 R" + inks + ">>" + (inks.empty() ? std::string() : " /ExtGState <</GS0 " + std::to_string(overprint) + " 0 R>>") + ">> /Contents " + std::to_string(content) + " 0 R>>\nendobj\n";
        stream(content, "", drawn);
        std::string dict = " /Type /XObject /Subtype /Image /Width " + w + " /Height " + h + " /ColorSpace " + rgb + " /BitsPerComponent 8";
        if (masked) dict += " /SMask " + std::to_string(mask) + " 0 R";
        if (!pg.jpeg.empty()) stream(image, dict + " /Filter /DCTDecode", pg.jpeg);
        else stream(image, dict + " /Filter /FlateDecode", deflate(pg.rgb.data(), pg.rgb.size()));
        if (masked)
            stream(mask, " /Type /XObject /Subtype /Image /Width " + w + " /Height " + h + " /ColorSpace /DeviceGray /BitsPerComponent 8 /Matte [1 1 1] /Filter /FlateDecode",
                   deflate(pg.alpha.data(), pg.alpha.size()));
        else {
            begin(mask); // objet réservé, sans usage : la numérotation reste régulière
            pdf += "null\nendobj\n";
        }
        const std::vector<std::string> names = pdfInkNames(pg.plates);
        for (std::size_t s = 0; s < pg.plates.size(); ++s)
            stream(firstPlate[p] + static_cast<int>(s), " /Type /XObject /Subtype /Image /Width " + w + " /Height " + h + " /ColorSpace " + pdfInkSpace(pg.plates[s], names[s]) +
                                                            " /BitsPerComponent 8 /Filter /FlateDecode", deflate(pg.plates[s].px.data(), pg.plates[s].px.size()));
    }
    if (!profile.empty()) stream(profileId, " /N 3 /Alternate /DeviceRGB /Filter /FlateDecode", deflate(profile.data(), profile.size()));
    if (plates) {
        begin(overprint);
        pdf += std::string(kPdfOverprint) + "\nendobj\n";
    }
    if (!xmp.empty()) stream(metadata, " /Type /Metadata /Subtype /XML", xmp);
    const std::size_t xref = pdf.size();
    pdf += "xref\n0 " + std::to_string(offsets.size()) + "\n0000000000 65535 f \n";
    char buf[32];
    for (std::size_t k = 1; k < offsets.size(); ++k) {
        std::snprintf(buf, sizeof buf, "%010zu 00000 n \n", offsets[k]);
        pdf += buf;
    }
    // Le PDF 2.0 demande un identifiant : les deux sont égaux dans un fichier neuf
    std::string id;
    if (version == "2.0") {
        const std::string hex = pdfFileId(reinterpret_cast<const uint8_t*>(pdf.data()), pdf.size(), {}, 0);
        id = " /ID [<" + hex + "> <" + hex + ">]";
    }
    pdf += "trailer\n<</Size " + std::to_string(offsets.size()) + " /Root 1 0 R /Info 3 0 R" + id + ">>\nstartxref\n" + std::to_string(xref) + "\n%%EOF\n";
    return pdf;
}

bool writeImagePdf(const std::string& path, const std::vector<PdfPage>& pages, const std::string& title, const std::string& xmp)
{
    const std::string pdf = imagePdf(pages, title, xmp);
    if (pdf.empty()) return false;
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f.write(pdf.data(), static_cast<std::streamsize>(pdf.size()));
    return bool(f);
}

} // namespace img
