// Les polices de PostScript (en-tête privé de core/postscript*.cpp) : programmes de glyphes Type 1, CFF et TrueType, CMap et
// polices composites. Porté de craft-libs, crates/ps/src/read : font.rs, type1.rs, cff.rs, type42.rs, composite.rs.
#pragma once

#include "postscriptvm.h"

namespace img::ps {

// Un contour dans l'espace du glyphe, et son avance. Les lecteurs rendent aussi le travail fait (cost), même sans glyphe
struct Glyph {
    SegPath path;
    Pt width;
};
using GlyphPtr = std::shared_ptr<const Glyph>;

const std::array<std::string_view, 256>& standardEncoding();
const std::array<std::string_view, 256>& isoLatin1Encoding();
const std::array<std::string_view, 256>& symbolEncoding();
const std::array<std::string_view, 256>& dingbatsEncoding();
inline constexpr size_t kCffStandardStrings = 391;
std::string cffStandardString(size_t sid); // sid < kCffStandardStrings
char32_t glyphUnicode(std::string_view name, bool dingbats = false); // 0 : inconnu

// ---------- CFF ----------

class CffSet {
public:
    using Range = std::pair<size_t, size_t>; // début et fin dans les données
    struct Private {
        std::vector<Range> subrs;
        double defaultWidth = 0, nominalWidth = 0;
    };
    struct Font {
        std::string name;
        std::vector<double> matrix, box;
        std::vector<std::string> names;                      // par glyphe (polices à noms)
        std::vector<std::pair<uint8_t, uint32_t>> encoding;  // code et glyphe
        bool cid = false;
        std::string registry, ordering;
        int64_t supplement = 0;
        std::unordered_map<uint32_t, uint32_t> byCid;        // CID et glyphe
        std::vector<Range> charstrings;
        std::vector<Private> privates;
        std::vector<uint8_t> fdSelect;
    };
    std::vector<Font> fonts;

    static std::shared_ptr<const CffSet> parse(std::string data); // nul si illisible
    GlyphPtr glyph(size_t font, uint32_t gid, size_t& cost) const;

private:
    struct Run;
    std::string_view bytes(Range r) const { return std::string_view(data_).substr(r.first, r.second - r.first); }
    bool exec(std::string_view code, const Font& font, const Private& priv, Run& run, int depth) const;

    std::string data_;
    std::vector<Range> gsubrs_;
};

// ---------- Type 1 et TrueType ----------

// La source d'un glyphe Type 1 et de ses sous-programmes : la chaîne chiffrée d'un nom, d'un numéro ; rien si elle manque
struct Type1Source {
    std::function<std::optional<std::string_view>(std::string_view)> charstring;
    std::function<std::optional<std::string_view>(size_t)> subr;
    int64_t lenIV = 4;
};
GlyphPtr type1Glyph(const Type1Source& font, std::string_view name, size_t& cost);

GlyphPtr trueTypeGlyph(std::string_view sfnt, uint32_t gid, size_t& cost); // en fractions du cadratin

// ---------- Polices de l'interpréteur ----------

// Un CMap : ses étendues de codes, les CID de chacune, et celui dont il part
struct CMap {
    std::vector<std::pair<std::string, std::string>> codespace;
    struct Range {
        std::string lo, hi;
        uint32_t cid;
    };
    std::vector<Range> ranges;
    std::optional<size_t> parent;
    bool identity = false, vertical = false;
};

struct FontCaches {
    std::map<std::pair<uint64_t, std::string>, GlyphPtr> glyphs; // nul : ce glyphe ne se lit pas
    std::map<std::tuple<const Arr*, uint32_t, uint32_t>, std::shared_ptr<const std::string>> sfnts;
    std::vector<std::shared_ptr<const CffSet>> cff;
    std::vector<CMap> cmaps;
};

void addFid(Interp& ip, Dict* font);
Dict* findFont(Interp& ip, const Obj& key);
void installFonts(Interp& ip);

} // namespace img::ps
