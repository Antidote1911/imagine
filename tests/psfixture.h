// Des EPS et des polices fabriqués pour les essais de core/postscript.h (repris des essais de craft-libs, crates/ps)
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace psfixture {

using Text = std::string;

inline Text eps(const Text& body) { return "%!PS-Adobe-3.0 EPSF-3.0\n%%BoundingBox: 10 20 110 70\n%%EndComments\n" + body + "\n%%EOF\n"; }

inline Text hex(const Text& data)
{
    Text out;
    for (size_t i = 0; i < data.size(); ++i) {
        const auto c = static_cast<uint8_t>(data[i]);
        out += "0123456789abcdef"[c >> 4];
        out += "0123456789abcdef"[c & 15];
        if (i % 40 == 39) out += '\n';
    }
    return out;
}

inline Text be(uint32_t v, int bytes)
{
    Text out;
    for (int i = bytes; i-- > 0;) out += static_cast<char>(v >> (8 * i));
    return out;
}
inline Text be16s(const std::vector<int>& v)
{
    Text out;
    for (const int x : v) out += be(static_cast<uint32_t>(x) & 0xFFFF, 2);
    return out;
}
inline Text le32(uint32_t v)
{
    const Text b = be(v, 4);
    return {b.rbegin(), b.rend()};
}

// L'en-tête binaire du DOS : le programme, puis un aperçu TIFF
inline Text dosEps(const Text& ps, const Text& tiff)
{
    const auto n = static_cast<uint32_t>(ps.size());
    return "\xC5\xD0\xD3\xC6" + le32(30) + le32(n) + le32(0) + le32(0) + le32(30 + n) + le32(static_cast<uint32_t>(tiff.size())) + "\xFF\xFF" + ps + tiff;
}

// Le chiffrement d'eexec (clé 55665) et des chaînes de glyphes (4330), précédé de quatre octets
inline Text encrypted(const Text& plain, uint16_t key)
{
    Text out;
    uint16_t r = key;
    for (const char p : Text("\1\2\3\4") + plain) {
        const auto c = static_cast<uint8_t>(static_cast<uint8_t>(p) ^ (r >> 8));
        r = static_cast<uint16_t>((c + r) * 52845u + 22719u);
        out += static_cast<char>(c);
    }
    return out;
}

// Un nombre dans une chaîne de glyphe
inline Text num(int v)
{
    if (v >= -107 && v <= 107) return Text(1, static_cast<char>(v + 139));
    if (v >= 108 && v <= 1131) return {static_cast<char>((v - 108) / 256 + 247), static_cast<char>((v - 108) % 256)};
    if (v <= -108 && v >= -1131) return {static_cast<char>((-v - 108) / 256 + 251), static_cast<char>((-v - 108) % 256)};
    return "\xFF" + be(static_cast<uint32_t>(v), 4);
}

// TrueType : .notdef vide, et un rectangle de 500 × 700 en x = 50, chasse 600, cadratin de 1000 ; un troisième glyphe fait
// du deuxième, décalé de 100 vers la droite
inline Text tinyTtf()
{
    const Text box = be16s({1, 50, 0, 550, 700, 3, 0}) + "\1\1\1\1" + be16s({50, 500, 0, -500, 0, 0, 700, 0});
    const Text composite = be16s({-1, 150, 0, 650, 700, 3, 1, 100, 0});
    const Text head = be(0x10000, 4) + be(0x10000, 4) + be(0, 4) + be(0x5F0F3CF5, 4) + be16s({0, 1000}) + Text(16, '\0') + be16s({0, 0, 600, 700, 0, 8, 2, 0, 0});
    const Text hhea = be(0x10000, 4) + be16s({800, -200, 0, 600, 0, 0, 550, 1, 0, 0, 0, 0, 0, 0, 0, 3});
    const auto half = [](const Text& t) { return static_cast<int>(t.size() / 2); };
    const std::pair<const char*, Text> tables[] = {{"glyf", box + composite},
                                                   {"head", head},
                                                   {"hhea", hhea},
                                                   {"hmtx", be16s({500, 0, 600, 50, 700, 150})},
                                                   {"loca", be16s({0, 0, half(box), half(box + composite)})},
                                                   {"maxp", be(0x5000, 4) + be16s({3})}};
    Text out = be(0x10000, 4) + be16s({6}) + Text(6, '\0'), body;
    for (const auto& [tag, data] : tables) {
        out += tag + be(0, 4) + be(static_cast<uint32_t>(12 + 16 * 6 + body.size()), 4) + be(static_cast<uint32_t>(data.size()), 4);
        body += data + Text((4 - data.size() % 4) % 4, '\0');
    }
    return out + body;
}

inline const char* kEncoding = "/Encoding 256 array def 0 1 255 { Encoding exch /.notdef put } for Encoding 65 /A put Encoding 66 /B put\n";

// La police /T42 : A est le rectangle, B le glyphe composé
inline Text type42(const Text& ttf = tinyTtf())
{
    Text strings;
    for (size_t i = 0; i < ttf.size(); i += 64) strings += "<" + hex(ttf.substr(i, 64)) + ">\n";
    return Text("/T42 11 dict dup begin /FontType 42 def /FontMatrix [1 0 0 1 0 0] def /PaintType 0 def /FontBBox [0 0 1 1] def\n") + kEncoding +
           "/CharStrings 3 dict dup /.notdef 0 put dup /A 1 put dup /B 2 put def /sfnts [ " + strings + " ] def end definefont pop\n";
}

// La police /T1, dans une section eexec comme les vraies : A est le rectangle, tracé par un sous-programme
inline Text type1()
{
    const Text sub = num(500) + "\6" + num(700) + "\7" + "\13";                                        // hlineto, vlineto, return
    const Text a = num(50) + num(600) + "\15" + num(0) + num(0) + "\25" + num(0) + "\12" + num(-500) + "\6\11\16"; // hsbw rmoveto callsubr hlineto closepath endchar
    const auto entry = [](const Text& cs) { return std::to_string(cs.size() + 4) + " RD " + encrypted(cs, 4330) + " "; };
    const Text priv = "dup /Private 8 dict dup begin /RD { string currentfile exch readstring pop } executeonly def /ND { def } def /NP { put } def\n/lenIV 4 def /Subrs 1 array\ndup 0 " +
                      entry(sub) + "NP\nND\n2 index /CharStrings 2 dict dup begin\n/.notdef " + entry(num(0) + num(250) + "\15\16") + "ND\n/A " + entry(a) +
                      "ND\nend end\nreadonly put noaccess put\ndup /FontName get exch definefont pop\nmark currentfile closefile\n";
    return Text("11 dict begin /FontName /T1 def /FontType 1 def /PaintType 0 def /FontMatrix [0.001 0 0 0.001 0 0] readonly def /FontBBox {0 0 600 700} readonly def\n") + kEncoding +
           "currentdict end\ncurrentfile eexec\n" + hex(encrypted(priv, 55665)) + "\n" + Text(64, '0') + "\ncleartomark\n";
}

inline Text cffIndex(const std::vector<Text>& items)
{
    Text out = be(static_cast<uint32_t>(items.size()), 2);
    if (items.empty()) return out;
    uint32_t at = 1;
    out += "\4" + be(at, 4);
    for (const Text& i : items) out += be(at += static_cast<uint32_t>(i.size()), 4);
    for (const Text& i : items) out += i;
    return out;
}

// Un jeu CFF d'un glyphe : le rectangle, chasse 600. Police à noms : « A » ; police à CID : le CID 5
inline Text tinyCff(bool cid)
{
    const auto five = [](uint32_t v) { return "\35" + be(v, 4); }; // un entier de cinq octets : les positions ne changent pas la longueur
    const Text box = num(-100) + num(50) + num(0) + "\25" + num(500) + num(0) + "\5" + num(0) + num(700) + "\5" + num(-500) + num(0) + "\5\16";
    const Text glyphs = cffIndex({"\16", box}), charset = {'\0', '\0', cid ? '\5' : '\42'}, priv = five(700) + "\25";
    const Text strings = cffIndex({"Adobe", "Identity"}), start = Text("\1\0\4\4", 4) + cffIndex({"T"});
    const auto top = [&](uint32_t at) {
        const uint32_t cs = at + 3, pr = cs + static_cast<uint32_t>(glyphs.size()), size = static_cast<uint32_t>(priv.size()), fd = pr + size;
        const Text dict = five(size) + five(pr) + "\22", array = cffIndex({dict});
        Text t = five(at) + "\17" + five(cs) + "\21" + dict;
        if (cid) t = five(391) + five(392) + five(0) + "\14\36" + five(6) + "\14\42" + five(fd) + "\14\44" + five(fd + static_cast<uint32_t>(array.size())) + "\14\45" + t;
        return std::pair(cffIndex({t}), cid ? array + Text(3, '\0') : Text());
    };
    const auto at = static_cast<uint32_t>(start.size() + top(0).first.size() + strings.size() + 2);
    const auto [tops, tail] = top(at);
    return start + tops + strings + Text(2, '\0') + charset + glyphs + priv + tail;
}

inline Text startData(const Text& cff, const Text& body)
{
    return eps("/FontSetInit /ProcSet findresource begin\n/T " + std::to_string(cff.size()) + " StartData " + cff + "\n" + body);
}

// Les données d'une police CID aux programmes Type 1 : la table des CID, celle des sous-programmes, puis les glyphes ; le CID 5
// est le rectangle, chasse 600
inline Text cidGlyphs()
{
    const Text sub = encrypted(num(500) + "\6" + num(700) + "\7" + "\13", 4330);
    const Text box = encrypted(num(50) + num(600) + "\15" + num(0) + num(0) + "\25" + num(0) + "\12" + num(-500) + "\6\11\16", 4330);
    const auto first = static_cast<uint32_t>(7 * 3 + 2 * 2), glyph = first + static_cast<uint32_t>(sub.size()), end = glyph + static_cast<uint32_t>(box.size());
    Text map;
    for (int cid = 0; cid < 7; ++cid) map += Text(1, '\0') + be(cid < 6 ? glyph : end, 2);
    return map + be(first, 2) + be(glyph, 2) + sub + box;
}
inline Text cidType1(const Text& data, const Text& body)
{
    return eps("/CIDInit /ProcSet findresource begin 20 dict begin /CIDFontName /T def /CIDFontType 0 def /CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >> def\n"
               "/FontMatrix [0.001 0 0 0.001 0 0] def /FontBBox [0 0 600 700] def /CIDCount 6 def /CIDMapOffset 0 def /FDBytes 1 def /GDBytes 2 def\n"
               "/FDArray [ << /FontType 1 /FontMatrix [1 0 0 1 0 0] /PaintType 0 /Private << /SubrMapOffset 21 /SDBytes 2 /SubrCount 1 /lenIV 4 >> >> ] def\n"
               "(Hex) " + std::to_string(data.size()) + " StartData " + hex(data) + ">\n" + body);
}

// Un fichier qui se sert de presque tout : tracés, masque, images et filtres, dégradés, maille, motif, ton direct, polices
inline Text sampler()
{
    return eps(type1() + type42() +
               "gsave 0 0 1 0 setcmykcolor 10 20 50 30 rectfill grestore\n"
               "gsave 60 45 translate newpath 0 0 10 0 360 arc clip newpath -20 -20 40 40 rectfill grestore\n"
               "/T1 20 selectfont 12 24 moveto (AA) show /T42 findfont 20 scalefont setfont (AB) show\n"
               "[/Separation (Or) /DeviceCMYK { dup 0.2 mul exch 0 exch 0 }] setcolorspace 0.5 setcolor 70 30 10 10 rectfill\n"
               "/DeviceRGB setcolorspace << /ShadingType 2 /ColorSpace /DeviceRGB /Coords [10 60 60 60] /BBox [10 55 60 65]\n"
               "  /Function << /FunctionType 2 /Domain [0 1] /C0 [1 0 0] /C1 [0 0 1] /N 1 >> >> shfill\n"
               "<< /ShadingType 4 /ColorSpace /DeviceRGB /DataSource [0 80 50 1 0 0  0 100 50 0 1 0  0 90 68 0 0 1] >> shfill\n"
               "<< /PatternType 1 /PaintType 1 /TilingType 1 /BBox [0 0 4 4] /XStep 4 /YStep 4 /PaintProc { pop 1 0 0 setrgbcolor 0 0 2 4 rectfill } >>\n"
               "  matrix makepattern setpattern 85 22 20 10 rectfill\n"
               "gsave 62 22 translate 6 6 scale 2 2 8 [2 0 0 -2 0 2] currentfile /ASCIIHexDecode filter /RunLengthDecode filter false 3 colorimage\n"
               "0bff0000 00ff00 0000ff ffffff80>\ngrestore\n"
               "gsave 95 35 translate 10 10 scale 8 8 true [8 0 0 -8 0 8] <8142241818244281> imagemask grestore\n"
               "save 1 0 0 setrgbcolor 2 setlinewidth [4 2] 0 setdash newpath 12 68 moveto 108 68 lineto stroke restore showpage");
}

} // namespace psfixture
