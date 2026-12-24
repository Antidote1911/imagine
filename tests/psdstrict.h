// Contrôle strict d'un PSD ou d'un PSB écrit par Imagine, d'après « Adobe Photoshop File Formats Specification »
// (https://www.adobe.com/devnet-apps/photoshop/fileformatashtml/). Il ne partage aucun code avec src/core/psd : le
// lecteur d'Imagine tolère beaucoup et ferait les mêmes erreurs que l'écriture. Là où la spécification se tait ou dit
// autre chose que les fichiers de Photoshop, la règle porte la mention « usage » : elle est déduite de fichiers
// existants et non d'Adobe. Une conformité ici ne dit pas que Photoshop ouvre le fichier.
#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <zlib.h>

namespace psdstrict {

using View = std::span<const uint8_t>;

struct Fault {
    std::string what;
};

struct In {
    View d;
    size_t at = 0;
    size_t left() const { return d.size() - at; }
    View take(uint64_t n)
    {
        if (n > left()) throw Fault{"dépasse la fin (" + std::to_string(n) + " octets voulus, " + std::to_string(left()) + " restants)"};
        const View v = d.subspan(at, static_cast<size_t>(n));
        at += static_cast<size_t>(n);
        return v;
    }
    uint64_t be(int n)
    {
        uint64_t v = 0;
        for (const uint8_t b : take(static_cast<uint64_t>(n))) v = v << 8 | b;
        return v;
    }
    uint8_t u8() { return static_cast<uint8_t>(be(1)); }
    uint16_t u16() { return static_cast<uint16_t>(be(2)); }
    int16_t i16() { return static_cast<int16_t>(be(2)); }
    uint32_t u32() { return static_cast<uint32_t>(be(4)); }
    int32_t i32() { return static_cast<int32_t>(be(4)); }
    float f32() { return std::bit_cast<float>(u32()); }
    double f64() { return std::bit_cast<double>(be(8)); }
    std::string tag()
    {
        const View v = take(4);
        return {v.begin(), v.end()};
    }
    std::string pascal(size_t align)
    {
        const size_t start = at;
        const View v = take(u8());
        while ((at - start) % align)
            if (u8()) throw Fault{"remplissage non nul après une chaîne Pascal"};
        return {v.begin(), v.end()};
    }
};

struct Box {
    int64_t top, left, bottom, right;
    int64_t w() const { return right - left; }
    int64_t h() const { return bottom - top; }
};

class Checker {
public:
    std::vector<std::string> faults;
    bool kept = false; // le document garde des blocs d'un autre programme : leurs chaînes peuvent n'avoir pas de zéro final
    std::set<std::string> unknown; // clés et ressources sans règle : seule leur longueur est contrôlée

    void run(View file)
    {
        try {
            document(file);
        } catch (const Fault& f) {
            fault(f.what);
        }
    }

private:
    struct Path_ {
        Checker& c;
        size_t n;
        Path_(Checker& c, const std::string& s) : c(c), n(c.path_.size()) { c.path_ += (n ? " › " : "") + s; }
        ~Path_() { c.path_.resize(n); }
    };

    void fault(const std::string& s) { faults.push_back(path_ + " : " + s); }
    void expect(bool ok, const std::string& s)
    {
        if (!ok) fault(s);
    }
    static void need(bool ok, const std::string& s)
    {
        if (!ok) throw Fault{s};
    }
    template <class F> void inside(const std::string& name, F f)
    {
        const Path_ p(*this, name);
        try {
            f();
        } catch (const Fault& e) {
            fault(e.what);
        }
    }
    static Box box(In& r)
    {
        const int64_t t = r.i32(), l = r.i32(), b = r.i32(), x = r.i32();
        return {t, l, b, x};
    }
    void padding(In& r, size_t most)
    {
        expect(r.left() <= most, std::to_string(r.left()) + " octets en trop");
        while (r.left())
            if (r.u8()) return fault("remplissage non nul");
    }

    // ------------------------------------------------------------ valeurs

    // Longueur en unités UTF-16, zéro final compris. terminated : la spécification veut le zéro final.
    std::string unicode(In& r, bool terminated)
    {
        const uint32_t n = r.u32();
        need(n <= r.left() / 2, "chaîne Unicode plus longue que ses données");
        std::string ascii;
        bool high = false, last = false;
        for (uint32_t i = 0; i < n; ++i) {
            const uint16_t u = r.u16();
            const bool low = u >= 0xDC00 && u < 0xE000;
            expect(low == high, "suite UTF-16 invalide");
            high = u >= 0xD800 && u < 0xDC00;
            last = u == 0;
            expect(!last || i + 1 == n, "zéro au milieu d'une chaîne Unicode");
            if (u) ascii += u < 128 ? static_cast<char>(u) : '?';
        }
        expect(!high, "suite UTF-16 coupée");
        if (terminated && !kept) expect(last, "chaîne Unicode sans zéro final : « " + ascii + " »");
        return ascii;
    }
    std::string id(In& r)
    {
        const uint32_t n = r.u32();
        const View v = r.take(n ? n : 4);
        for (const uint8_t c : v) need(c >= 0x20 && c < 0x7F, "identifiant de descripteur illisible");
        return {v.begin(), v.end()};
    }
    void number(double v) { expect(std::isfinite(v), "nombre non fini"); }

    void value(In& r, int depth)
    {
        need(depth < 60, "descripteur trop profond");
        const std::string t = r.tag();
        if (t == "Objc" || t == "GlbO") descriptor(r, depth + 1);
        else if (t == "VlLs") {
            const uint32_t n = r.u32();
            need(n <= r.left() / 4, "liste plus longue que ses données");
            for (uint32_t i = 0; i < n; ++i) value(r, depth + 1);
        } else if (t == "doub") number(r.f64());
        else if (t == "UntF" || t == "UnFl") { // UnFl : usage
            const std::string u = r.tag();
            expect(u == "#Ang" || u == "#Rsl" || u == "#Rlt" || u == "#Nne" || u == "#Prc" || u == "#Pxl" || u == "#Pnt" || u == "#Mlm", "unité inconnue « " + u + " »");
            uint32_t n = t == "UntF" ? 1 : r.u32();
            need(n <= r.left() / 8, "suite de nombres plus longue que ses données");
            while (n--) number(r.f64());
        } else if (t == "TEXT") unicode(r, true);
        else if (t == "enum") id(r), id(r);
        else if (t == "long") r.i32();
        else if (t == "comp") r.be(8);
        else if (t == "bool") expect(r.u8() <= 1, "booléen différent de 0 et 1");
        else if (t == "type" || t == "GlbC") unicode(r, true), id(r);
        else if (t == "alis" || t == "tdta" || t == "Pth ") r.take(r.u32()); // Pth : usage
        else if (t == "ObAr") { // usage : nombre d'éléments, puis un descripteur de colonnes
            r.u32();
            descriptor(r, depth + 1);
        } else if (t == "obj ") {
            for (uint32_t n = r.u32(); n--;) {
                const std::string k = r.tag();
                unicode(r, true);
                id(r);
                if (k == "prop") id(r);
                else if (k == "Enmr") id(r), id(r);
                else if (k == "rele" || k == "Idnt" || k == "indx") r.u32();
                else if (k == "name") unicode(r, true);
                else need(k == "Clss", "référence inconnue « " + k + " »");
            }
        } else throw Fault{"type de descripteur inconnu « " + t + " »"};
    }
    std::set<std::string> descriptor(In& r, int depth = 0)
    {
        unicode(r, true);
        id(r);
        const uint32_t n = r.u32();
        need(n <= r.left() / 9, "descripteur plus long que ses données");
        std::set<std::string> keys;
        for (uint32_t i = 0; i < n; ++i) {
            const std::string key = id(r);
            const Path_ p(*this, key);
            expect(keys.insert(key).second, "clé répétée dans un descripteur");
            value(r, depth);
        }
        return keys;
    }
    std::set<std::string> versioned(In& r)
    {
        expect(r.u32() == 16, "version de descripteur différente de 16");
        return descriptor(r);
    }

    static bool blendKey(const std::string& k)
    {
        static const std::set<std::string> keys = {"pass", "norm", "diss", "dark", "mul ", "idiv", "lbrn", "dkCl", "lite", "scrn", "div ", "lddg", "lgCl", "over", "sLit",
                                                   "hLit", "vLit", "lLit", "pLit", "hMix", "diff", "smud", "fsub", "fdiv", "hue ", "sat ", "colr", "lum "};
        return keys.contains(k);
    }

    // ------------------------------------------------------------ pixels

    void packbits(In& r, uint64_t rows, uint64_t row, bool big)
    {
        need(rows <= r.left() / (big ? 4 : 2), "table des longueurs RLE coupée");
        std::vector<uint32_t> counts(static_cast<size_t>(rows));
        for (uint32_t& c : counts) c = big ? r.u32() : r.u16();
        for (size_t y = 0; y < counts.size(); ++y) {
            In line{r.take(counts[y])};
            uint64_t n = 0;
            while (line.left()) {
                const int h = static_cast<int8_t>(line.u8());
                if (h == -128) continue;
                if (h >= 0) line.take(static_cast<uint64_t>(h) + 1), n += static_cast<uint64_t>(h) + 1;
                else line.u8(), n += static_cast<uint64_t>(1 - h);
            }
            need(n == row, "rangée RLE " + std::to_string(y) + " de " + std::to_string(n) + " octets au lieu de " + std::to_string(row));
        }
    }
    void zip(View v, uint64_t size)
    {
        z_stream z{};
        need(inflateInit(&z) == Z_OK, "zlib");
        std::vector<uint8_t> chunk(1 << 16);
        z.next_in = const_cast<Bytef*>(v.data());
        z.avail_in = static_cast<uInt>(v.size());
        uint64_t n = 0;
        int s = Z_OK;
        while (s == Z_OK) {
            z.next_out = chunk.data();
            z.avail_out = static_cast<uInt>(chunk.size());
            s = inflate(&z, Z_NO_FLUSH);
            n += chunk.size() - z.avail_out;
        }
        const auto rest = z.avail_in;
        inflateEnd(&z);
        expect(s == Z_STREAM_END, "flux ZIP incomplet");
        expect(n == size, "flux ZIP de " + std::to_string(n) + " octets au lieu de " + std::to_string(size));
        expect(!rest, "octets en trop après le flux ZIP");
    }
    void pixels(In& r, uint16_t compression, int64_t w, int64_t h, int planes, int depth, bool big)
    {
        const uint64_t row = (static_cast<uint64_t>(w) * static_cast<uint64_t>(depth) + 7) / 8, rows = static_cast<uint64_t>(h) * static_cast<uint64_t>(planes);
        if (compression == 0) r.take(row * rows);
        else if (compression == 1) packbits(r, rows, row, big);
        else if (compression == 2 || compression == 3) {
            expect(compression == 2 || depth > 1, "prédiction en 1 bit");
            zip(r.take(r.left()), row * rows);
        } else throw Fault{"compression inconnue " + std::to_string(compression)};
        expect(!r.left(), std::to_string(r.left()) + " octets après les pixels");
    }

    // ------------------------------------------------------------ tracés, motifs

    void path(In& r)
    {
        expect(r.d.size() - r.at >= 26, "tracé sans enregistrement");
        bool first = true;
        uint32_t knots = 0;
        bool open = false;
        while (r.left() >= 26) {
            In k{r.take(26)};
            const uint16_t s = k.u16();
            expect(s == 6 || !first, "le premier enregistrement d'un tracé doit être le sélecteur 6");
            if (s == 6) {
                expect(first, "règle de remplissage au milieu d'un tracé");
                padding(k, 24);
            } else if (s == 8) {
                expect(k.u16() <= 1, "remplissage initial différent de 0 et 1");
                padding(k, 22);
            } else if (s == 0 || s == 3) {
                expect(!knots, "sous-tracé commencé avant la fin du précédent");
                knots = k.u16();
                open = s == 3;
                expect(knots > 0, "sous-tracé vide"); // usage
            } else if (s == 1 || s == 2 || s == 4 || s == 5) {
                expect(knots > 0, "nœud hors d'un sous-tracé");
                expect((s >= 4) == open, "nœud ouvert dans un sous-tracé fermé, ou l'inverse");
                if (knots) --knots;
                for (int i = 0; i < 6; ++i) {
                    const int32_t v = k.i32();
                    expect(v >= -(1 << 28) && v < 1 << 28, "point de tracé hors de -16 à 16");
                }
            } else fault("sélecteur de tracé inconnu " + std::to_string(s));
            first = false;
        }
        expect(!knots, "sous-tracé dont il manque des nœuds");
    }
    void patterns(In& r)
    {
        while (r.left() >= 4) {
            const uint32_t n = r.u32();
            In p{r.take(n)};
            r.take(std::min<size_t>((4 - n % 4) % 4, r.left())); // usage : aligné à 4
            expect(p.u32() == 1, "version de motif");
            const uint32_t mode = p.u32();
            expect(mode <= 9 && mode != 5 && mode != 6, "mode de motif");
            p.i16();
            p.i16();
            unicode(p, true);
            expect(!p.pascal(1).empty(), "motif sans identifiant");
            if (mode == 2) {
                p.take(768);
                if (p.left() >= 8 && (p.d[p.at] || p.d[p.at + 1])) p.take(4); // usage : nombre de couleurs et transparente
            }
            expect(p.u32() == 3, "version de la liste de couches d'un motif");
            In list{p.take(p.u32())};
            const Box area = box(list);
            expect(area.w() > 0 && area.h() > 0, "motif vide");
            const uint32_t channels = list.u32();
            need(channels <= 56, "trop de couches dans un motif");
            int written = 0;
            for (uint32_t c = 0; c < channels + 2; ++c) {
                if (!list.u32()) continue;
                const uint32_t length = list.u32();
                if (!length) continue;
                ++written;
                expect(c != channels, "transparence d'un motif rangée comme masque d'utilisateur"); // usage : refusé (PhotoCraft, #8054)
                In a{list.take(length)};
                const uint32_t depth = a.u32();
                const Box b = box(a);
                expect(depth == a.u16() && (depth == 1 || depth == 8 || depth == 16 || depth == 32), "profondeur de motif");
                expect(b.w() == area.w() && b.h() == area.h(), "couche de motif d'une autre taille");
                const uint8_t compression = a.u8();
                // usage : 1 est du RLE dans les fichiers, et non du ZIP comme l'écrit la spécification
                pixels(a, compression, b.w(), b.h(), 1, static_cast<int>(depth), false);
            }
            const int colors = mode == 3 || mode == 9 ? 3 : mode == 4 ? 4 : 1;
            expect(written >= colors, "motif à qui il manque des couches");
            padding(list, 0);
            padding(p, 3);
        }
        padding(r, 3);
    }

    // ------------------------------------------------------------ blocs

    void color(In& r) { r.take(10); }

    void legacyEffects(In& r)
    {
        expect(r.u16() == 0, "version des effets");
        static const std::map<std::string, std::vector<uint32_t>> sizes = {{"cmnS", {7}}, {"dsdw", {41, 51}}, {"isdw", {41, 51}}, {"oglw", {32, 42}}, {"iglw", {33, 43}}, {"bevl", {58, 78}}, {"sofi", {34}}};
        for (uint16_t n = r.u16(); n--;) {
            expect(r.tag() == "8BIM", "signature d'effet");
            const std::string k = r.tag();
            const uint32_t size = r.u32();
            const auto known = sizes.find(k);
            need(known != sizes.end(), "effet inconnu « " + k + " »");
            expect(std::ranges::find(known->second, size) != known->second.end(), "taille de l'effet « " + k + " »");
            r.take(size);
        }
    }
    void levels(In& r)
    {
        const auto record = [&] {
            const int a = r.i16(), b = r.i16(), c = r.i16(), d = r.i16(), g = r.i16();
            expect(a >= 0 && a <= 253 && b >= 2 && b <= 255 && a < b, "entrée des niveaux");
            expect(c >= 0 && c <= 255 && d >= 0 && d <= 255, "sortie des niveaux");
            expect(g >= 10 && g <= 999, "gamma des niveaux");
        };
        expect(r.u16() == 2, "version des niveaux");
        for (int i = 0; i < 27; ++i) record();
        r.take(20); // réservés
        if (r.left() < 8) return;
        expect(r.tag() == "Lvls" && r.u16() == 3, "niveaux supplémentaires");
        const uint16_t n = r.u16();
        expect(n >= 29, "nombre de niveaux");
        for (int i = 29; i < n; ++i) record();
    }
    void curves(In& r)
    {
        const bool map = r.u8();
        const auto curve = [&] {
            if (map) return void(r.take(256));
            const uint16_t n = r.u16();
            expect(n >= 2 && n <= 19, "nombre de points d'une courbe");
            int before = -1;
            for (int i = 0; i < n; ++i) {
                const int out = r.i16(), in = r.i16();
                expect(out >= 0 && out <= 255 && in <= 255, "point de courbe hors de 0 à 255");
                expect(in > before, "points de courbe dans le désordre");
                before = in;
            }
        };
        const uint16_t version = r.u16();
        expect(version == 1 || version == 4, "version des courbes");
        const uint32_t count = r.u32();
        for (int i = version == 1 ? std::popcount(count) : static_cast<int>(count); i > 0; --i) curve();
        if (r.left() < 10) return;
        expect(r.tag() == "Crv ", "courbes supplémentaires");
        r.u16();
        for (uint32_t n = r.u32(); n--;) r.u16(), curve();
    }
    void gradientMap(In& r)
    {
        const uint16_t version = r.u16();
        expect(version == 1 || version == 3, "version de la courbe de transfert de dégradé"); // 3 : usage
        expect(r.u8() <= 1 && r.u8() <= 1, "booléens de la courbe de transfert de dégradé");
        if (version == 3) r.tag();
        unicode(r, false);
        uint32_t before = 0;
        const uint16_t colors = r.u16();
        expect(colors >= 1, "dégradé sans couleur");
        for (int i = 0; i < colors; ++i) {
            const uint32_t at = r.u32(), mid = r.u32();
            expect(at >= before && at <= 4096 && mid <= 100, "étape de dégradé");
            before = at;
            r.u16();
            r.take(8);
            r.u16(); // usage : sorte de couleur
        }
        before = 0;
        const uint16_t alphas = r.u16();
        expect(alphas >= 1, "dégradé sans opacité");
        for (int i = 0; i < alphas; ++i) {
            const uint32_t at = r.u32(), mid = r.u32();
            expect(at >= before && at <= 4096 && mid <= 100 && r.u16() <= 255, "étape d'opacité");
            before = at;
        }
        expect(r.u16() == 2, "taille de l'extension du dégradé");
        r.u16();
        expect(r.u16() == 32, "longueur de la fin du dégradé");
        r.take(32);
        expect(r.u16() == 0, "fin du dégradé"); // « Dummy », hors des 32 octets
    }
    void engine(In& r)
    {
        const View v = r.take(r.left());
        int dict = 0, list = 0;
        for (size_t i = 0; i < v.size(); ++i) {
            if (v[i] == '(') {
                need(i + 2 < v.size() && v[i + 1] == 0xFE && v[i + 2] == 0xFF, "chaîne du moteur de texte sans marque d'ordre");
                size_t start = i + 1, bytes = 0;
                for (++i; i < v.size() && v[i] != ')'; ++i, ++bytes)
                    if (v[i] == '\\') ++i;
                need(i < v.size(), "chaîne du moteur de texte non fermée");
                expect(bytes % 2 == 0, "chaîne du moteur de texte coupée à l'octet " + std::to_string(start));
            } else if (v[i] == '<' && i + 1 < v.size() && v[i + 1] == '<') ++dict, ++i;
            else if (v[i] == '>' && i + 1 < v.size() && v[i + 1] == '>') --dict, ++i;
            else if (v[i] == '[') ++list;
            else if (v[i] == ']') --list;
            need(dict >= 0 && list >= 0, "données du moteur de texte mal emboîtées");
        }
        expect(!dict && !list, "données du moteur de texte non fermées");
    }
    void linked(In& all)
    {
        while (all.left() >= 8) {
            const uint64_t n = all.be(8);
            In r{all.take(n)};
            all.take(std::min<size_t>((4 - n % 4) % 4, all.left())); // usage : aligné à 4
            const std::string type = r.tag();
            expect(type == "liFD" || type == "liFE" || type == "liFA", "sorte de fichier lié « " + type + " »");
            const uint32_t version = r.u32();
            expect(version >= 1 && version <= 8, "version de fichier lié"); // 8 : usage
            const std::string uid = r.pascal(1);
            const Path_ p(*this, uid);
            expect(!uid.empty(), "fichier lié sans identifiant");
            expect(linked_.insert(uid).second, "identifiant de fichier lié répété");
            const std::string name = unicode(r, true);
            const std::string kind = r.tag();
            r.tag();
            const uint64_t size = r.be(8);
            if (r.u8()) versioned(r);
            if (type == "liFE") {
                versioned(r);
                if (version > 3) r.take(8 + 8);
                r.be(8);
            }
            if (type == "liFA") expect(r.be(8) == 0, "alias");
            if (type == "liFD" || (type == "liFE" && version != 2)) {
                const View bytes = r.take(size);
                if (kind.starts_with("8BP") && bytes.size() > 4 && std::string(bytes.begin(), bytes.begin() + 4) == "8BPS") {
                    Checker inner;
                    inner.kept = kept;
                    inner.run(bytes);
                    for (const std::string& f : inner.faults) fault("contenu › " + f);
                    unknown.merge(inner.unknown);
                }
            }
            if (version >= 5) unicode(r, true);
            if (version >= 6) number(r.f64());
            if (version >= 7) expect(r.u8() <= 1, "verrou d'élément");
            if (type == "liFE" && version == 2) r.take(size);
            padding(r, 3);
        }
        padding(all, 3);
    }
    void filterEffects(In& r)
    {
        expect(r.u32() <= 3, "version des effets de filtre");
        // Spécification : une suite de même longueur ; usage : une suite par objet dynamique, alignée à 4
        do {
            const uint64_t n = r.be(8);
            In all{r.take(n)};
            effectItems(all);
            In pad{r.take(std::min<size_t>((4 - n % 4) % 4, r.left()))};
            padding(pad, 3);
        } while (r.left() >= 8);
        padding(r, 3);
    }
    void effectItems(In& all)
    {
        while (all.left()) {
            expect(!all.pascal(1).empty(), "effet de filtre sans identifiant");
            expect(all.u32() == 1, "version d'un effet de filtre");
            In e{all.take(all.be(8))};
            const Box b = box(e);
            const uint32_t depth = e.u32(), channels = e.u32();
            need(channels <= 56 && b.w() >= 0 && b.h() >= 0, "effet de filtre");
            for (uint32_t c = 0; c < channels + 2; ++c) {
                if (!e.u32()) continue;
                In a{e.take(e.be(8))};
                if (!a.left()) continue;
                const uint16_t compression = a.u16();
                pixels(a, compression, b.w(), b.h(), 1, static_cast<int>(depth), true); // usage : longueurs RLE de 4 octets
            }
            padding(e, 0);
            if (!all.left() || !all.u8()) continue;
            const Box m = box(all);
            In a{all.take(all.be(8))};
            const uint16_t compression = a.u16();
            pixels(a, compression, m.w(), m.h(), 1, static_cast<int>(depth), true);
        }
    }

    // Contenu d'un bloc ; faux si sa sorte n'a pas de règle. most : remplissage admis à la fin.
    bool content(const std::string& k, In& r)
    {
        const auto one = [&](size_t extra) { // un octet, puis trois de remplissage
            expect(r.u8() <= extra, "valeur hors limites");
            padding(r, 3);
            expect(r.d.size() == 4, "longueur différente de 4");
        };
        if (k == "luni") {
            const std::string n = unicode(r, false);
            unicodeName_ = n;
        } else if (k == "lyid") {
            const uint32_t v = r.u32();
            expect(v > 0, "identifiant de calque nul"); // usage
            expect(ids_.insert(v).second, "identifiant de calque répété " + std::to_string(v));
        } else if (k == "lsct" || k == "lsdk") {
            section_ = static_cast<int>(r.u32());
            expect(section_ <= 3, "sorte de section");
            if (r.left() >= 8) {
                expect(r.tag() == "8BIM", "signature du mode de fusion d'un groupe");
                expect(blendKey(r.tag()), "mode de fusion d'un groupe");
            }
            if (r.left() >= 4) expect(r.u32() <= 1, "sous-type de section");
        } else if (k == "clbl" || k == "infx" || k == "tsly" || k == "lmgm" || k == "vmgm") one(1);
        else if (k == "knko") one(2); // 2, défonce profonde : usage
        else if (k == "iOpa") one(255); // usage
        else if (k == "lspf") expect((r.u32() & 0x7FFFFFF0u) == 0, "protections inconnues"); // au-delà des bits 0 à 2 : usage
        else if (k == "lclr") {
            expect(r.u16() <= 11, "couleur de calque");
            expect(!r.u16() && !r.u16() && !r.u16(), "couleur de calque : zéros attendus");
        } else if (k == "fxrp") number(r.f64()), number(r.f64());
        else if (k == "lnsr" || k == "ffxi" || k == "sn2P" || k == "lyvr") r.u32();
        else if (k == "brst") {
            std::set<uint32_t> seen;
            while (r.left() >= 4) {
                const uint32_t c = r.u32();
                expect(c < 56 && seen.insert(c).second, "couche exclue");
            }
        } else if (k == "SoCo" || k == "GdFl" || k == "PtFl" || k == "vstk" || k == "blwh" || k == "vibA" || k == "CgEd" || k == "pths" || k == "anFX" || k == "cinf" || k == "artb" ||
                   k == "artd" || k == "abdd" || k == "PxSc") versioned(r);
        else if (k == "vscg") {
            const std::string kind = r.tag();
            expect(kind == "SoCo" || kind == "GdFl" || kind == "PtFl", "sorte de fond « " + kind + " »");
            versioned(r);
        } else if (k == "vogk") expect(r.u32() == 1, "version de l'origine vectorielle"), versioned(r);
        else if (k == "lfx2" || k == "lfxs" || k == "lmfx") expect(r.u32() == 0, "version des effets"), versioned(r); // lfxs, lmfx : usage
        else if (k == "lrFX") legacyEffects(r);
        else if (k == "vmsk" || k == "vsms") {
            expect(r.u32() == 3, "version du masque vectoriel");
            expect(r.u32() <= 7, "drapeaux du masque vectoriel");
            path(r);
        } else if (k == "TySh") {
            expect(r.u16() == 1, "version de TySh");
            for (int i = 0; i < 6; ++i) number(r.f64());
            expect(r.u16() == 50, "version du texte");
            const auto keys = versioned(r);
            for (const char* key : {"Txt ", "textGridding", "Ornt", "AntA", "TextIndex", "EngineData"}) expect(keys.contains(key), std::string("texte sans ") + key); // usage
            expect(r.u16() == 1, "version de la déformation du texte");
            versioned(r);
            // Spécification : quatre doubles ; usage : quatre entiers de 32 bits
            expect(r.left() >= 16, "rectangle du texte absent");
            r.take(r.left() >= 32 ? 32 : 16);
        } else if (k == "Txt2") engine(r); // usage : sans la longueur que la spécification met en tête
        else if (k == "SoLd" || k == "SoLE") {
            expect(r.tag() == "soLD", "sorte d'objet dynamique");
            const uint32_t v = r.u32();
            expect(v == 4 || v == 5, "version d'objet dynamique");
            const auto keys = versioned(r);
            for (const char* key : {"Idnt", "placed", "PgNm", "totalPages", "Annt", "Type", "Trnf", "warp", "Sz  "}) expect(keys.contains(key), std::string("objet dynamique sans ") + key); // usage
        } else if (k == "PlLd" || k == "plLd") {
            expect(r.tag() == "plcL" && r.u32() == 3, "version d'objet importé");
            expect(!r.pascal(1).empty(), "objet importé sans identifiant");
            r.take(12);
            expect(r.u32() <= 3, "sorte d'objet importé");
            for (int i = 0; i < 8; ++i) number(r.f64());
            expect(r.u32() == 0, "version de la déformation");
            versioned(r);
        } else if (k == "lnkD" || k == "lnk2" || k == "lnk3" || k == "lnkE") linked(r); // lnkE : usage
        else if (k == "Patt" || k == "Pat2" || k == "Pat3") patterns(r);
        else if (k == "FXid" || k == "FEid") filterEffects(r);
        else if (k == "shmd") {
            for (uint32_t n = r.u32(); n--;) {
                const std::string sig = r.tag();
                expect(sig == "8BIM" || sig == "8ELE", "signature d'une métadonnée"); // 8ELE : usage
                const std::string key = r.tag();
                expect(r.u8() <= 1, "métadonnée");
                expect(r.be(3) == 0, "remplissage de métadonnée");
                In d{r.take(r.u32())};
                if (key == "tmln" || key == "cmls" || key == "mlst") versioned(d), padding(d, 3);
            }
        } else if (k == "FMsk") r.take(12);
        else if (k == "LMsk") r.take(13);
        else if (k == "Anno") {
            expect(r.u16() == 2 && r.u16() == 1, "version des annotations");
            for (uint32_t n = r.u32(); n--;) {
                const uint32_t length = r.u32();
                need(length >= 4, "annotation");
                In a{r.take(length - 4)};
                const std::string t = a.tag();
                expect(t == "txtA" || t == "sndA", "sorte d'annotation");
                a.take(4 + 32 + 10);
                for (int i = 0; i < 3; ++i) a.pascal(2);
                const uint32_t inner = a.u32();
                need(inner >= 12, "annotation");
                In d{a.take(inner - 4)};
                const std::string kind = d.tag();
                expect(kind == "txtC" || kind == "sndM", "contenu d'annotation");
                d.take(d.u32());
                padding(d, 3);
                padding(a, 3);
            }
        } else if (k == "brit") {
            for (int i = 0; i < 2; ++i) {
                const int v = r.i16();
                expect(v >= -150 && v <= 150, "luminosité ou contraste");
            }
            r.u16();
            expect(r.u8() <= 1, "luminosité en Lab");
        } else if (k == "levl") levels(r);
        else if (k == "curv") curves(r);
        else if (k == "expA") {
            expect(r.u16() == 1, "version de l'exposition");
            for (int i = 0; i < 3; ++i) number(r.f32());
            if (r.left()) r.u8(); // usage : Photoshop y met 1
        } else if (k == "hue2" || k == "hue ") {
            expect(r.u16() == 2 && r.u8() <= 1, "version de la teinte");
            r.u8();
            for (int i = 0; i < 6; ++i) {
                const int v = r.i16();
                expect(std::abs(v) <= (i % 3 ? 100 : 180), "teinte, saturation ou luminosité");
            }
            for (int i = 0; i < 6; ++i) {
                for (int j = 0; j < 4; ++j) {
                    const int v = r.i16();
                    expect(v >= 0 && v <= 360, "plage de teintes"); // usage
                }
                for (int j = 0; j < 3; ++j) expect(std::abs(r.i16()) <= (j ? 100 : 180), "réglage d'une plage de teintes");
            }
        } else if (k == "blnc") {
            for (int i = 0; i < 9; ++i) expect(std::abs(r.i16()) <= 100, "balance des couleurs");
            expect(r.u8() <= 1, "luminosité conservée");
        } else if (k == "phfl") {
            const uint16_t v = r.u16();
            expect(v == 2 || v == 3, "version du filtre photo");
            r.take(v == 3 ? 12 : 10);
            expect(r.u32() <= 100 && r.u8() <= 1, "densité du filtre photo");
        } else if (k == "mixr") {
            expect(r.u16() == 1 && r.u16() <= 1, "version du mélangeur");
            expect(r.left() >= 20 && r.left() % 10 <= 3, "taille du mélangeur"); // au-delà d'un groupe : usage
            while (r.left() >= 10)
                for (int i = 0; i < 5; ++i) expect(std::abs(r.i16()) <= 200, "valeur du mélangeur");
        } else if (k == "clrL") expect(r.u16() == 1, "version de la table de couleurs"), versioned(r);
        else if (k == "nvrt" || k == "Mtrn" || k == "MTrn" || k == "Mt16" || k == "Mt32") expect(!r.left(), "bloc sans donnée attendu");
        else if (k == "post") {
            const uint16_t v = r.u16();
            expect(v >= 2 && v <= 255, "niveaux d'isohélie");
        } else if (k == "thrs") {
            const uint16_t v = r.u16();
            expect(v >= 1 && v <= 255, "seuil");
        } else if (k == "grdm") gradientMap(r);
        else if (k == "selc") {
            expect(r.u16() == 1 && r.u16() <= 1, "version de la correction sélective");
            if (kept && r.left() < 8) return true; // bloc réduit à son en-tête dans gen_rgb8.psb
            expect(r.be(8) == 0, "premier jeu de la correction sélective");
            for (int i = 0; i < 36 && (r.left() || !kept); ++i) expect(std::abs(r.i16()) <= 100, "correction sélective");
        } else return false;
        return true;
    }

    // Suite de blocs étiquetés. global : ceux du document, alignés à 4 sans que leur longueur le dise (usage).
    void blocks(In& r, bool global, std::set<std::string>& keys)
    {
        static const std::set<std::string> wide = {"LMsk", "Lr16", "Lr32", "Layr", "Mt16", "Mt32", "Mtrn", "Alph", "FMsk", "lnk2", "FEid", "FXid", "PxSD"};
        static const std::set<std::string> wideToo = {"lnk3", "lnkE", "pths", "extd", "extn", "FELS", "cinf", "artd"}; // usage
        while (r.left()) {
            const std::string sig = r.tag();
            need(sig == "8BIM" || sig == "8B64", "signature de bloc absente, après « " + (keys.empty() ? std::string() : last_) + " »");
            const std::string k = r.tag();
            last_ = k;
            const bool big = big_ && (wide.contains(k) || wideToo.contains(k));
            expect((sig == "8B64") == big, "signature " + sig + " du bloc « " + k + " »"); // usage
            const uint64_t n = r.be(big ? 8 : 4);
            inside(k, [&] {
                // usage : la spécification ne demande qu'une longueur paire, Photoshop refuse un bloc de calque non
                // aligné à 4 (PhotoCraft, #8070) et compte aussi le remplissage de FEid
                if (!global || k == "FEid" || k == "FXid") expect(n % 4 == 0, "longueur de bloc non alignée à 4");
                expect(keys.insert(k).second || k == "Patt" || k == "Pat2" || k == "Pat3" || k == "lnk2" || k == "lnkD" || k == "lnk3" || k == "lnkE", "bloc répété"); // usage
                In d{r.take(n)};
                if (global) {
                    In pad{r.take(std::min<size_t>((4 - n % 4) % 4, r.left()))};
                    padding(pad, 3);
                }
                if (global && (k == "Layr" || k == "Lr16" || k == "Lr32")) {
                    expect((k == "Lr16") == (depth_ == 16) && (k == "Lr32") == (depth_ == 32), "calques d'une autre profondeur");
                    return layers(d);
                }
                if (content(k, d)) padding(d, kept ? 7 : 3); // un bloc gardé a déjà son propre remplissage
                else unknown.insert(k);
            });
        }
    }

    // ------------------------------------------------------------ calques

    struct Record {
        Box box, mask{}, real{};
        std::vector<std::pair<int, uint64_t>> channels;
        std::string name;
    };

    int colors() const { return mode_ == 3 || mode_ == 9 ? 3 : mode_ == 4 ? 4 : mode_ == 7 ? 0 : 1; }

    void mask(In& r, Record& l, bool& has)
    {
        has = true;
        l.mask = box(r);
        const uint8_t background = r.u8(), flags = r.u8();
        expect(l.mask.w() >= 0 && l.mask.h() >= 0, "rectangle de masque retourné");
        expect(background == 0 || background == 255, "fond de masque différent de 0 et 255");
        expect(flags < 32, "drapeaux de masque inconnus");
        // usage : Photoshop met le vrai masque avant les réglages, à l'inverse de la spécification
        const auto real = [&] {
            expect(r.u8() < 32, "drapeaux du vrai masque");
            const uint8_t b = r.u8();
            expect(b == 0 || b == 255, "fond du vrai masque");
            l.real = box(r);
        };
        if (!(flags & 16)) {
            if (r.left() == 2) return expect(r.u16() == 0, "remplissage du masque");
            return real();
        }
        size_t size = 1;
        const auto of = [](uint8_t p) { return (p & 1 ? 1u : 0u) + (p & 2 ? 8u : 0u) + (p & 4 ? 1u : 0u) + (p & 8 ? 8u : 0u); };
        if (r.left() >= 19 && r.left() != size + of(r.d[r.at])) real();
        const uint8_t p = r.u8();
        expect(p > 0 && p < 16, "réglages de masque");
        if (p & 1) r.u8();
        if (p & 2) {
            const double f = r.f64();
            expect(f >= 0 && f <= 1000, "contour progressif du masque");
        }
        if (p & 4) r.u8();
        if (p & 8) {
            const double f = r.f64();
            expect(f >= 0 && f <= 1000, "contour progressif du masque vectoriel");
        }
        padding(r, 3);
    }

    void layers(In& r)
    {
        const int signedCount = r.i16();
        const int count = std::abs(signedCount);
        layerCount_ = count;
        negative_ = signedCount < 0;
        std::vector<Record> all(static_cast<size_t>(count));
        int depth = 0, index = 0;
        for (Record& l : all) {
            inside("calque " + std::to_string(index++), [&] {
                l.box = box(r);
                expect(l.box.w() >= 0 && l.box.h() >= 0, "rectangle retourné");
                expect(l.box.w() <= 300000 && l.box.h() <= 300000, "calque trop grand"); // usage, la spécification ne limite que l'image
                const uint16_t n = r.u16();
                need(n <= 59, "trop de couches");
                std::set<int> seen;
                for (int c = 0; c < n; ++c) {
                    const int id = r.i16();
                    expect(id >= -3 && id < std::max(1, colors()) && seen.insert(id).second, "identifiant de couche " + std::to_string(id));
                    l.channels.emplace_back(id, r.be(big_ ? 8 : 4));
                }
                for (int c = 0; c < colors(); ++c) expect(seen.contains(c), "couche de couleur " + std::to_string(c) + " absente"); // usage
                expect(r.tag() == "8BIM", "signature du mode de fusion");
                const std::string blend = r.tag();
                expect(blendKey(blend), "mode de fusion « " + blend + " »");
                r.u8();
                expect(r.u8() <= 1, "écrêtage différent de 0 et 1");
                const uint8_t flags = r.u8();
                expect(flags < 64, "drapeaux de calque inconnus"); // au-delà du bit 4 : usage
                expect(r.u8() == 0, "octet de remplissage non nul");
                In extra{r.take(r.u32())};
                In m{extra.take(extra.u32())};
                bool hasMask = false;
                if (m.d.size()) mask(m, l, hasMask);
                expect(!seen.contains(-2) || hasMask, "couche de masque sans masque");
                expect(!seen.contains(-3) || hasMask, "vrai masque sans masque");
                const View ranges = extra.take(extra.u32());
                expect(ranges.size() % 8 == 0, "plages de fusion");
                for (size_t i = 0; i + 4 <= ranges.size(); i += 4)
                    expect(ranges[i] <= ranges[i + 1] && ranges[i + 1] <= ranges[i + 2] && ranges[i + 2] <= ranges[i + 3], "plage de fusion dans le désordre"); // usage
                l.name = extra.pascal(4);
                section_ = 0;
                unicodeName_.clear();
                std::set<std::string> keys;
                blocks(extra, false, keys);
                expect(keys.contains("luni") && keys.contains("lyid"), "calque sans nom Unicode ou sans identifiant"); // usage
                if (keys.contains("luni")) expect(unicodeName_.size() >= std::min<size_t>(l.name.size(), 255), "nom Unicode plus court que le nom");
                expect(!keys.contains("lfx2") && !keys.contains("lfxs") && !keys.contains("lmfx") || (flags & 32), "effets sans leur drapeau"); // usage (PhotoCraft, #16908)
                expect(!keys.contains("SoLd") || !keys.contains("SoLE"), "objet dynamique double");
                if (section_ == 3) ++depth;
                else if (section_ == 1 || section_ == 2) {
                    expect(depth > 0, "groupe sans séparateur de fin");
                    depth = std::max(0, depth - 1);
                } else expect(blend != "pass", "mode Transfert hors d'un groupe"); // usage
            });
        }
        expect(!depth, "séparateur de groupe sans groupe");
        index = 0;
        for (const Record& l : all) {
            const Path_ p(*this, "calque " + std::to_string(index++));
            for (const auto& [id, n] : l.channels)
                inside("couche " + std::to_string(id), [&] {
                    const Box& b = id == -2 ? l.mask : id == -3 ? l.real : l.box;
                    need(n >= 2, "longueur inférieure à 2");
                    In d{r.take(n)};
                    const uint16_t compression = d.u16();
                    pixels(d, compression, b.w(), b.h(), 1, depth_, big_);
                });
        }
        padding(r, 3);
    }

    // ------------------------------------------------------------ ressources

    void resource(uint16_t id, const std::string& name, In& r)
    {
        const size_t size = r.d.size();
        const auto exactly = [&](size_t n) {
            expect(size == n, "longueur " + std::to_string(size) + " au lieu de " + std::to_string(n));
            r.take(std::min(size, n));
        };
        const int extra = channels_ - colors();
        if (id >= 2000 && id <= 2997) {
            expect(!name.empty(), "tracé enregistré sans nom");
            expect(size % 26 == 0, "longueur qui n'est pas un multiple de 26");
            return path(r);
        }
        switch (id) {
        case 1005:
            for (int i = 0; i < 2; ++i) {
                expect(r.u32() > 0, "résolution nulle");
                const uint16_t unit = r.u16(), shown = r.u16();
                expect(unit >= 1 && unit <= 2 && shown >= 1 && shown <= 5, "unité de résolution");
            }
            break;
        case 1006: {
            int n = 0;
            for (; r.left(); ++n) r.pascal(1);
            expect(n == extra, std::to_string(n) + " noms pour " + std::to_string(extra) + " couches alpha"); // usage
            break;
        }
        case 1045: {
            int n = 0;
            for (; r.left(); ++n) unicode(r, true);
            expect(n == extra, std::to_string(n) + " noms Unicode pour " + std::to_string(extra) + " couches alpha"); // usage
            break;
        }
        case 1053: {
            std::set<uint32_t> seen;
            expect(size == static_cast<size_t>(extra) * 4, "nombre d'identifiants de couche"); // usage
            while (r.left()) expect(seen.insert(r.u32()).second, "identifiant de couche répété");
            break;
        }
        case 1007: exactly(static_cast<size_t>(extra) * 14); break;
        case 1077:
            expect(r.u32() == 1, "version");
            expect(size == 4 + static_cast<size_t>(extra) * 13, "nombre de couches décrites");
            while (r.left()) {
                r.take(10);
                expect(r.u16() <= 100 && r.u8() <= 2, "opacité ou sorte de couche");
            }
            break;
        case 1011: expect(size == 8 || size == 9, "longueur"); r.take(size); break;
        case 1022: expect(r.u16() < channels_, "couche de masque rapide absente"), expect(r.u8() <= 1, "masque rapide vide"); break;
        case 1024: target_ = r.u16(); break;
        case 1025: expect(size % 26 == 0, "longueur qui n'est pas un multiple de 26"); path(r); break;
        case 1026: links_ = size / 2; exactly(size / 2 * 2); break;
        case 1072: enabled_ = size; r.take(size); break;
        case 1032: {
            expect(r.u32() == 1, "version");
            r.take(8);
            for (uint32_t n = r.u32(); n--;) r.i32(), expect(r.u8() <= 1, "sens d'un repère");
            break;
        }
        case 1033:
        case 1036: {
            expect(r.u32() == 1, "format de vignette");
            const uint64_t w = r.u32(), h = r.u32(), row = r.u32(), total = r.u32(), packed = r.u32();
            expect(w && h && row == (w * 24 + 31) / 32 * 4 && total == row * h && packed == size - 28, "tailles de la vignette");
            expect(r.u16() == 24 && r.u16() == 1, "profondeur de la vignette");
            const View jpeg = r.take(r.left());
            expect(jpeg.size() > 3 && jpeg[0] == 0xFF && jpeg[1] == 0xD8, "vignette qui n'est pas un JPEG");
            break;
        }
        case 1037: { // spécification : 0 à 359 ; usage : -180 à 180
            const int v = r.i32();
            expect(v >= -180 && v <= 360, "angle global");
            break;
        }
        case 1049: {
            const int v = r.i32();
            expect(v >= 0 && v <= 90, "élévation globale");
            break;
        }
        case 1034: case 1040: case 1041: case 1042: expect(r.u8() <= 1, "booléen"); break;
        case 1039: {
            expect(r.u32() == size, "taille du profil ICC");
            r.take(32);
            expect(r.tag() == "acsp", "signature du profil ICC");
            r.take(r.left());
            break;
        }
        case 1044: seed_ = r.u32(); break;
        case 1046: {
            const uint16_t n = r.u16();
            expect(mode_ == 2 && n >= 1 && n <= 256, "nombre de couleurs");
            break;
        }
        case 1047: expect(mode_ == 2 && r.u16() < 256, "couleur transparente"); break;
        case 1057:
            expect(r.u32() == 1, "version");
            real_ = r.u8();
            expect(real_ <= 1, "booléen");
            unicode(r, false);
            unicode(r, false);
            r.u32();
            break;
        case 1060: {
            const View v = r.take(size);
            expect(std::string_view(reinterpret_cast<const char*>(v.data()), v.size()).find("<x:xmpmeta") != std::string_view::npos ||
                       std::string_view(reinterpret_cast<const char*>(v.data()), v.size()).find("<rdf:RDF") != std::string_view::npos, "paquet XMP");
            break;
        }
        case 1061: exactly(16); break;
        case 1062: exactly(14); break;
        case 1064: {
            const uint32_t v = r.u32();
            expect(v == 1 || v == 2, "version");
            const double x = r.f64();
            expect(std::isfinite(x) && x > 0, "rapport des pixels");
            break;
        }
        case 1065: case 1074: case 1075: case 1076: case 1078: case 1080: case 1082: case 1083: case 1088: case 3000: versioned(r); break;
        case 1067: {
            expect(r.u16() == 1, "version");
            exactlyRest(r, static_cast<size_t>(r.u16()) * 14);
            break;
        }
        case 1069: {
            const uint16_t n = r.u16();
            for (int i = 0; i < n; ++i) selected_.push_back(r.u32());
            break;
        }
        case 1038: case 1073: {
            const uint32_t version = r.u32();
            expect(version >= 1 && version <= 3, "version");
            for (uint32_t n = r.u32(); n--;) {
                if (version == 3) {
                    // La spécification dit 1 pour la version 3, et réserve à la version 2 les positions réelles et la
                    // profondeur, qu'Imagine écrit : il met 2. Non tranché, faute d'un fichier de Photoshop.
                    const uint32_t each = r.u32();
                    expect(each == 1 || each == 2, "version d'un échantillonneur");
                }
                r.take(8);
                r.i16();
                if (version >= 2) r.u16(); // la spécification ne le dit que de la version 2
            }
            break;
        }
        case 1050: {
            const uint32_t v = r.u32();
            expect(v >= 6 && v <= 8, "version");
            if (v > 6) versioned(r);
            else {
                box(r);
                unicode(r, false);
                for (uint32_t n = r.u32(); n--;) {
                    r.u32();
                    r.u32();
                    if (r.u32() == 1) r.u32();
                    unicode(r, false);
                    r.u32();
                    box(r);
                    for (int i = 0; i < 4; ++i) unicode(r, false);
                    r.u8();
                    unicode(r, false);
                    r.take(8 + 4);
                }
                if (r.left()) versioned(r);
            }
            break;
        }
        case 1092: // usage
            expect(r.u32() == 2, "version");
            r.take(8);
            for (uint32_t n = r.u32(); n--;) r.i32(), expect(r.u8() <= 1, "sens d'un repère"), r.take(4);
            break;
        case 2999: r.pascal(1), r.take(4), r.take(std::min<size_t>(2, r.left())); break;
        case 10000: exactly(10); break;
        default: unknown.insert(std::to_string(id)); r.take(size);
        }
        if (id == 2999 && kept) r.take(r.left()); // la fin d'une ressource gardée est rendue telle quelle
        padding(r, 0);
    }
    void exactlyRest(In& r, size_t n)
    {
        expect(r.left() == n, "longueur");
        r.take(std::min(n, r.left()));
    }

    // ------------------------------------------------------------ document

    // Le format de Duotone Options (.ado) ; la spécification dit celui de cette section non documenté
    void duotone(In& r)
    {
        const Path_ p(*this, "bichromie");
        expect(r.u16() == 1, "version");
        const uint16_t count = r.u16();
        expect(count >= 1 && count <= 4, "nombre d'encres");
        r.take(40);
        for (int i = 0; i < 4; ++i) {
            expect(r.u8() < 64, "nom d'encre trop long");
            r.take(63);
        }
        for (int i = 0; i < 4; ++i) {
            for (int k = 0; k < 13; ++k) {
                const int v = r.i16();
                expect(v <= 1000 && v >= (k == 0 || k == 12 ? 0 : -1), "courbe d'encre"); // Photoshop refuse -1 aux bouts
            }
            r.u16();
        }
        r.take(2 + 110);
    }

    void document(View file)
    {
        In r{file};
        expect(r.tag() == "8BPS", "signature");
        const uint16_t version = r.u16();
        expect(version == 1 || version == 2, "version");
        big_ = version == 2;
        expect(r.be(6) == 0, "octets réservés non nuls");
        channels_ = r.u16();
        const uint32_t height = r.u32(), width = r.u32();
        depth_ = r.u16();
        mode_ = r.u16();
        const uint32_t side = big_ ? 300000 : 30000;
        expect(channels_ >= 1 && channels_ <= 56 && channels_ >= colors(), "nombre de couches");
        need(width >= 1 && height >= 1 && width <= side && height <= side, "dimensions");
        need(depth_ == 1 || depth_ == 8 || depth_ == 16 || depth_ == 32, "profondeur");
        need(mode_ <= 9 && mode_ != 5 && mode_ != 6, "mode de couleur");
        expect((depth_ == 1) == (mode_ == 0), "le mode Bitmap va avec 1 bit"); // usage
        if (mode_ == 2 || mode_ == 8) expect(depth_ == 8, "profondeur du mode"); // usage

        const uint32_t table = r.u32();
        In data{r.take(table)};
        if (mode_ == 2) expect(table == 768, "table de couleurs de " + std::to_string(table) + " octets");
        else if (mode_ == 8) duotone(data);
        else if (depth_ != 32) expect(!table, "données de mode inattendues"); // en 32 bits, Photoshop y met le réglage HDR : usage

        In res{r.take(r.u32())};
        std::set<int> seen;
        while (res.left()) {
            const std::string sig = res.tag();
            need(sig == "8BIM", "signature de ressource absente");
            const uint16_t id = res.u16();
            inside("ressource " + std::to_string(id), [&] {
                expect(seen.insert(id).second, "ressource répétée"); // usage
                const std::string name = res.pascal(2);
                const uint32_t n = res.u32();
                In d{res.take(n)};
                if (n % 2) expect(res.u8() == 0, "remplissage non nul");
                resource(id, name, d);
            });
        }

        In section{r.take(r.be(big_ ? 8 : 4))};
        std::set<std::string> keys;
        if (section.d.size()) {
            const Path_ p(*this, "calques et masques");
            const uint64_t n = section.be(big_ ? 8 : 4);
            expect(n % 2 == 0, "longueur impaire des informations de calques");
            In info{section.take(n)};
            if (n) {
                expect(depth_ <= 8, "calques de plus de 8 bits hors de leur bloc"); // usage
                layers(info);
            }
            In overlay{section.take(section.u32())};
            if (overlay.d.size()) {
                overlay.take(10);
                expect(overlay.u16() <= 100, "opacité du masque général");
                const uint8_t kind = overlay.u8();
                expect(kind <= 1 || kind == 128, "sorte du masque général");
                padding(overlay, 3);
            }
            blocks(section, true, keys);
        }

        // Ce que les ressources disent des calques
        const Path_ p(*this, "renvois");
        const auto count = static_cast<size_t>(layerCount_);
        if (target_ >= 0) expect(!count || target_ < layerCount_, "calque actif " + std::to_string(target_) + " absent");
        if (links_ != SIZE_MAX) expect(links_ == count, std::to_string(links_) + " numéros de lien pour " + std::to_string(count) + " calques");
        if (enabled_ != SIZE_MAX) expect(enabled_ == count, std::to_string(enabled_) + " groupes actifs pour " + std::to_string(count) + " calques");
        for (const uint32_t id : selected_) expect(ids_.contains(id), "calque choisi absent " + std::to_string(id));
        if (seed_ >= 0 && !ids_.empty()) expect(seed_ >= static_cast<int64_t>(*ids_.rbegin()), "graine des identifiants trop petite");
        const bool marked = keys.contains("Mtrn") || keys.contains("MTrn") || keys.contains("Mt16") || keys.contains("Mt32");
        expect(!marked || negative_, "transparence annoncée sans couche alpha de l'image fusionnée"); // usage
        expect(!negative_ || channels_ > colors(), "transparence annoncée sans couche de plus");

        const Path_ q(*this, "image fusionnée");
        const uint16_t compression = r.u16();
        pixels(r, compression, width, height, channels_, depth_, big_);
    }

    std::string path_, last_, unicodeName_;
    bool big_ = false, negative_ = false;
    int channels_ = 0, depth_ = 0, mode_ = 0, layerCount_ = 0, section_ = 0, target_ = -1, real_ = -1;
    int64_t seed_ = -1;
    size_t links_ = SIZE_MAX, enabled_ = SIZE_MAX;
    std::set<uint32_t> ids_;
    std::vector<uint32_t> selected_;
    std::set<std::string> linked_;
};

} // namespace psdstrict
