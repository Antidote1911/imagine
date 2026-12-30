#include "tifflayers.h"
#include "psd/psd.h"
#include "psd/descriptor.h"
#include "psd/psdfile.h"
#include "psd/psdmap.h"
#include "translate.h"
#include <cstring>
#include <algorithm>
#include <map>

namespace img
{
namespace
{
using namespace psd;

// Les TIFF Intel de Photoshop inversent aussi les signatures et les longueurs des
// blocs. Les données comprimées et les plages de fusion restent dans leur ordre.
// À la lecture, un bloc de structure inconnue, ou connu mais abîmé, garde sa signature inversée (« MIB8 ») : le lecteur de PSD
// l'écarte et le signale sans regarder son contenu (PhotoCraft, transcode.rs). À l'écriture, l'un comme l'autre fait tout refuser :
// dropIntelUnknown les a retirés avant.
// Une longueur qui sort de la pile, une liste de calques ou des longueurs de rangées coupées font refuser dans les deux sens.
struct Intel {
    std::span<uint8_t> data;
    bool big;
    IntelDirection direction;
    size_t pos = 0;
    size_t left() const { return data.size() - pos; }
    void require(bool ok) const
    {
        if (!ok) throw PsdError("TIFF");
    }
    std::span<uint8_t> take(size_t n)
    {
        require(n <= left());
        auto bytes = data.subspan(pos, n);
        pos += n;
        return bytes;
    }
    uint64_t number(size_t n)
    {
        auto bytes = take(n);
        if (direction == IntelDirection::Read) std::reverse(bytes.begin(), bytes.end());
        uint64_t v = 0;
        for (uint8_t byte : bytes)
            v = v * 256 + byte;
        if (direction == IntelDirection::Write) std::reverse(bytes.begin(), bytes.end());
        return v;
    }
    std::string key()
    {
        auto bytes = take(4);
        if (direction == IntelDirection::Read) std::reverse(bytes.begin(), bytes.end());
        std::string value(bytes.begin(), bytes.end());
        if (direction == IntelDirection::Write) std::reverse(bytes.begin(), bytes.end());
        return value;
    }
    int height()
    {
        auto y = int32_t(number(4));
        number(4);
        auto b = int32_t(number(4));
        number(4);
        require(b >= y && int64_t(b) - y <= kMaxSide);
        return b - y;
    }
    Intel part(bool wide = false)
    {
        const auto n = number(wide ? 8 : 4);
        require(n <= left());
        return {take(size_t(n)), big, direction};
    }
    void fields(size_t count, size_t width)
    {
        require(count <= left() / width);
        for (size_t i = 0; i < count; ++i) number(width);
    }
    void unicode() { fields(size_t(number(4)), 2); }
    void descriptor()
    {
        require(number(4) == 16);
        pos += convertIntelDescriptor(data.subspan(pos), direction);
    }
    void padding(size_t most = 3)
    {
        require(left() <= most);
        for (uint8_t b : take(left())) require(!b);
    }
    // Presque tous les blocs apparus depuis CS6 sont un descripteur, parfois précédé d'une version (PhotoCraft,
    // descriptor_shaped). Lu d'un bout à l'autre sans rien laisser que du bourrage, il n'y a pas de doute ; sinon rien ne change.
    bool descriptorShaped(size_t zeros = 3)
    {
        for (const size_t skip : {size_t{0}, size_t{4}}) {
            if (left() < skip + 4) return false;
            const auto version = data.subspan(pos + skip, 4);
            if (version[direction == IntelDirection::Read ? 0 : 3] != 16) continue;
            Bytes copy(data.begin() + static_cast<std::ptrdiff_t>(pos), data.end());
            Intel attempt{copy, big, direction};
            try {
                if (skip) attempt.number(4);
                attempt.descriptor();
                attempt.padding(zeros);
            } catch (const PsdError&) {
                continue;
            }
            std::ranges::copy(copy, data.begin() + static_cast<std::ptrdiff_t>(pos));
            pos = data.size();
            return true;
        }
        return false;
    }
    void metadata()
    {
        const auto count = number(4);
        require(count <= left() / 16);
        for (size_t i = 0; i < count; ++i) {
            const size_t start = pos;
            require(key() == "8BIM");
            auto id = key();
            take(4);
            if (!part().intact([&](Intel& item) { return item.metadataItem(id); })) setAside(start);
        }
        padding();
    }
    // Le bourrage d'un bloc appartient à son dernier élément, et s'y ajoute à chaque fois que cet élément change de place
    bool metadataItem(const std::string& id)
    {
        if (!left() || descriptorShaped(left())) return true;
        if (id == "mdyn") { // un nombre, et le bourrage du bloc s'il est le dernier
            number(4);
            padding(left());
            return true;
        }
        require(id != "cmls" && id != "mlst" && id != "cust" && id != "tmln" && id != "sgrp" && id != "cinf");
        return false;
    }
    // Faux si le contenu est à écarter : structure inconnue ou, à la lecture, champs coupés ou incohérents. Un contenu abîmé peut
    // être resté converti à moitié : personne ne le lit
    template <class Convert>
    bool intact(Convert convert)
    {
        try {
            return convert(*this);
        } catch (const PsdError&) {
            if (direction == IntelDirection::Write) throw;
            return false;
        }
    }
    // Remet la signature d'un bloc, ou d'un élément de « shmd », dans l'ordre Intel
    void setAside(size_t signature)
    {
        require(direction == IntelDirection::Read);
        std::ranges::reverse(data.subspan(signature, 4));
    }
    // La fin du bloc, une provenance, n'est décrite nulle part : seule la forme vide des TIFF de Photoshop 28.1 est reconnue
    bool credentials()
    {
        Bytes copy(data.begin(), data.end());
        Intel attempt{copy, big, direction};
        if (attempt.number(4) != 3) return false;
        attempt.descriptor();
        require(attempt.left() >= 8);
        if (attempt.left() > 11 || std::ranges::any_of(attempt.take(attempt.left()), [](uint8_t b) { return b != 0; })) return false;
        std::ranges::copy(copy, data.begin());
        pos = data.size();
        return true;
    }
    // Longueur qui compte ses quatre octets
    Intel counted()
    {
        const auto n = number(4);
        require(n >= 4);
        return {take(size_t(n - 4)), big, direction};
    }
    // Annotations : le texte et le son gardent leur ordre (le texte porte sa propre marque d'ordre)
    void annotations()
    {
        fields(2, 2);
        const auto count = number(4);
        require(count <= left() / 4);
        for (size_t i = 0; i < count; ++i) {
            auto note = counted();
            note.key();
            note.take(2); // ouverte, drapeaux
            note.number(2);
            note.fields(8, 4); // icône, fenêtre
            note.fields(5, 2); // couleur
            for (int k = 0; k < 3; ++k) { // auteur, nom, date
                const auto n = size_t(note.number(1));
                note.take(n + (n + 1) % 2);
            }
            auto content = note.counted();
            content.key();
            content.take(size_t(content.number(4)));
        }
        padding();
    }
    void path()
    {
        require(number(4) == 3);
        number(4);
        while (left() >= 26) {
            auto selector = number(2);
            Intel record{take(24), big, direction};
            if (selector == 0 || selector == 3) record.fields(3, 2); // nombre de nœuds, opération, indicateur du sous-tracé
            else if (selector >= 1 && selector <= 5) record.fields(6, 4);
            else if (selector == 7) record.fields(5, 4); // cadre et résolution
            else if (selector == 8) record.number(2);
            else require(selector == 6);
        }
        padding();
    }
    void patterns()
    {
        while (left() >= 4) {
            auto p = part();
            require(p.number(4) == 1);
            const auto mode = p.number(4);
            p.fields(2, 2);
            p.unicode();
            p.take(size_t(p.number(1)));
            if (mode == 2) {
                p.take(768);
                // Certains programmes ajoutent quatre octets après la palette
                p.require(p.left() >= 4);
                const auto next = p.data.subspan(p.pos, 4);
                const uint8_t low = next[direction == IntelDirection::Read ? 0 : 3];
                if (low != 3 || next[0] + next[1] + next[2] + next[3] != 3) p.take(4);
            }
            require(p.number(4) == 3);
            auto planes = p.part();
            planes.height();
            const auto count = planes.number(4);
            require(count <= 64);
            for (size_t i = 0; i < count + 2 && planes.left() >= 4; ++i) {
                if (!planes.number(4)) continue;
                auto channel = planes.part();
                if (!channel.left()) continue;
                channel.number(4);
                const auto rows = channel.height();
                const auto depth = channel.number(2);
                const auto compression = channel.number(1);
                require((depth == 1 || depth == 8 || depth == 16 || depth == 32) && compression <= 1);
                // Les longueurs des rangées RLE suivent l'ordre du TIFF, les pixels restent tels quels.
                if (compression) channel.fields(size_t(rows), 2);
            }
            planes.padding();
            p.padding();
            take((4 - p.data.size() % 4) % 4);
        }
        padding();
    }
    // Les styles actuels (lfx2) ont aussi une copie de compatibilité lrFX, en champs de taille fixe.
    void effects()
    {
        require(number(2) == 0);
        const auto count = number(2);
        require(count <= left() / 12);
        for (size_t i = 0; i < count; ++i) {
            require(key() == "8BIM");
            const auto id = key();
            auto fx = part();
            const auto version = fx.number(4);
            require(version <= 2);
            if (id == "cmnS") fx.take(3);
            else if (id == "sofi") {
                fx.fields(2, 4);
                fx.fields(5, 2);
                fx.take(2);
            } else if (id == "bevl") {
                fx.fields(7, 4);
                fx.fields(10, 2);
                fx.take(6);
            } else {
                const bool shadow = id == "dsdw" || id == "isdw";
                require(shadow || id == "oglw" || id == "iglw");
                fx.fields(shadow ? 4 : 2, 4);
                fx.fields(5, 2);
                fx.fields(2, 4);
                fx.take(shadow || (id == "iglw" && version == 2) ? 3 : 2);
            }
            if (fx.left()) fx.fields(id == "bevl" ? 10 : 5, 2);
            require(!fx.left());
        }
        padding();
    }
    void placed()
    {
        require(key() == "plcL" && number(4) == 3);
        take(size_t(number(1)));
        fields(4, 4);
        fields(8, 8);
        if (left() >= 4) {
            number(4);
            if (left() >= 4) descriptor();
        }
        padding();
    }
    void linkedFiles()
    {
        while (left() >= 8) {
            auto item = part(true);
            const auto kind = item.key();
            require(kind == "liFD" || kind == "liFE" || kind == "liFA");
            auto version = item.number(4);
            require(version >= 1 && version <= 8);
            item.take(size_t(item.number(1)));
            item.unicode();
            item.fields(2, 4); // type, créateur
            auto size = item.number(8);
            if (item.number(1)) item.descriptor();
            if (kind == "liFE") {
                item.descriptor(); // référence externe, sans accès à la source
                if (version >= 4) {
                    item.number(4); // année
                    item.take(4);   // mois, jour, heure et minute
                    item.number(8); // secondes
                }
                const auto fileSize = item.number(8);
                // La version 2 d'Imagine range la copie du fichier après sa taille.
                // En version 8, Photoshop donne la taille du fichier distant même sans copie.
                if (version == 2 && item.left() >= fileSize) size = fileSize;
            }
            if (kind == "liFA") item.take(8); // alias : huit octets, sans fichier
            // Le contenu incorporé ou mis en cache garde son propre ordre d'octets.
            else item.take(size_t(size));
            if (version >= 5) item.unicode();
            if (version >= 6) item.number(8);
            if (version >= 7) item.take(1);
            if (version == 8) item.descriptor();
            item.padding();
            take((4 - item.data.size() % 4) % 4);
        }
        padding();
    }
    // FEid et FXid gardent les pixels antérieurs aux filtres dynamiques et leur éventuel masque.
    // Les longueurs des lignes RLE y sont sur quatre octets, même dans un document de taille ordinaire.
    void filterPlane(int rows)
    {
        auto plane = part(true);
        const auto compression = plane.number(2);
        require(compression <= 3);
        if (compression == 1) plane.fields(size_t(rows), 4);
    }
    void filters()
    {
        const auto version = number(4);
        require(version >= 1 && version <= 3);
        while (left() >= 8) {
            auto section = part(true);
            while (section.left()) {
                section.take(size_t(section.number(1)));
                section.number(4);
                auto planes = section.part(true);
                const int rows = planes.height();
                planes.number(4);
                const auto count = planes.number(4);
                require(count <= kMaxChannels);
                for (size_t i = 0; i < count + 2; ++i)
                    if (planes.number(4)) planes.filterPlane(rows);
                planes.padding();
                if (section.left() && section.number(1)) {
                    const int maskRows = section.height();
                    section.filterPlane(maskRows);
                }
            }
            take((4 - section.data.size() % 4) % 4);
        }
        padding();
    }
    void text()
    {
        require(number(2) == 1);
        fields(6, 8);
        // Le texte et EngineData restent en ordre Macintosh, même entre la matrice
        // et la déformation écrites en ordre Intel. Lire pour en trouver la fin.
        // D'autres programmes l'écrivent dans l'ordre du fichier (PhotoCraft, type_descriptor).
        require(left() >= 2);
        if (direction == IntelDirection::Read && data[pos] == 50 && data[pos + 1] == 0) {
            number(2);
            descriptor();
        } else {
            Reader mac(data.subspan(pos));
            require(mac.u16() == 50);
            readVersioned(mac);
            take(mac.pos());
        }
        require(number(2) == 1);
        descriptor();
        fields(4, 4);
        padding();
    }
    void levels()
    {
        require(number(2) == 2);
        fields(29 * 5, 2);
        if (left() >= 4) {
            require(key() == "Lvls" && number(2) == 3);
            auto count = number(2);
            require(count >= 29);
            fields(size_t(count - 29) * 5, 2);
        }
        padding();
    }
    void curves()
    {
        const bool pencil = number(1) != 0;
        const auto version = number(2);
        require(version == 1 || version == 4);
        const auto curve = [&] {
            if (pencil) take(256); // table de valeurs sur un octet
            else fields(size_t(number(2)) * 2, 2);
        };
        for (auto mask = number(4); mask; mask >>= 1)
            if (mask & 1) curve();
        // La copie étendue numérote les couches explicitement.
        if (left() >= 4) {
            require(key() == "Crv " && number(2) == (pencil ? 3 : 4));
            const auto count = number(4);
            require(count <= kMaxChannels);
            for (size_t i = 0; i < count; ++i) {
                number(2);
                curve();
            }
        }
        padding();
    }
    void gradientMap()
    {
        const auto version = number(2);
        require(version == 1 || version == 3);
        take(2); // inverser, simuler
        if (version == 3) key();
        unicode();
        const auto stops = [&](size_t words) {
            const auto count = number(2);
            require(count <= left() / (8 + 2 * words));
            for (size_t i = 0; i < count; ++i) {
                fields(2, 4); // position, milieu
                fields(words, 2);
            }
        };
        stops(6);
        stops(1);
        fields(2, 2);
        if (left() >= 2) {
            require(number(2) == 32);
            number(2);
            number(4);
            fields(2, 2);
            number(4);
            fields(9, 2);
            fields(left() / 2, 2); // un nombre de plus chez Photoshop, davantage chez d'autres programmes (PhotoCraft)
        }
        padding();
    }
    bool adjustment(std::string_view id)
    {
        if (id == "curv") curves();
        else if (id == "levl") levels();
        else if (id == "grdm") gradientMap();
        else if (id == "thrs" || id == "post") number(2);
        else if (id == "selc" || id == "mixr") {
            require(number(2) == 1);
            fields(left() / 2, 2);
        } else if (id == "brit" || id == "blnc") {
            fields(id == "brit" ? 3 : 9, 2);
            take(1);
        } else if (id == "expA") {
            require(number(2) == 1);
            fields(3, 4);
            if (left()) take(1); // indicateur facultatif après les trois flottants
        } else if (id == "phfl") {
            const auto version = number(2);
            require(version == 2 || version == 3);
            if (version == 2) fields(5, 2);
            else fields(3, 4);
            number(4);
            take(1);
        } else if (id == "hue2") {
            require(number(2) == 2);
            take(2);
            fields(48, 2); // teinte globale, coloration et six plages
            if (left() >= 36) fields(18, 2);
            if (left() >= 56) fields(7, 8);
        } else if (id == "clrL") {
            require(number(2) == 1);
            descriptor();
        } else return false;
        padding();
        return true;
    }
    // Bourrage après un bloc : il varie selon les programmes, la signature suivante ou la fin l'arrête (comme dans un PSD)
    static size_t gap(View after, IntelDirection direction)
    {
        for (size_t n = 0; n < 4; ++n) {
            if (n == after.size()) return n;
            if (after.size() - n < 4) continue;
            const std::string_view sig(reinterpret_cast<const char*>(after.data() + n), 4);
            if (direction == IntelDirection::Read ? sig == "MIB8" || sig == "46B8" : sig == "8BIM" || sig == "8B64") return n;
        }
        return 0;
    }
    static bool holdsLayers(std::string_view id) { return id == "Layr" || id == "Lr16" || id == "Lr32"; }
    void blocks(bool layer = false)
    {
        while (left() >= 12) {
            const size_t start = pos;
            auto sig = key(), id = key();
            require(sig == "8BIM" || sig == "8B64");
            if (!part(big && longLength(id)).block(id, layer)) setAside(start);
            take(gap(data.subspan(pos), direction));
        }
        require(left() < 4);
    }
    // Le contenu d'un bloc, dont on a déjà la clé et la longueur. Faux s'il faut l'écarter ; la liste des calques ne s'écarte pas
    bool block(const std::string& id, bool layer)
    {
        if (!layer && holdsLayers(id)) return content(id, layer);
        return intact([&](Intel& in) { return in.content(id, layer); });
    }
    // Faux si sa structure est inconnue : il n'a pas changé
    bool content(const std::string& id, bool layer)
    {
        if (data.empty()) return true;
        if (!layer && holdsLayers(id))
            records();
        else if (id == "luni") unicode();
        else if (id == "shmd") metadata();
        else if (id == "TySh") text();
        else if (id == "vmsk" || id == "vsms") path();
        else if (id == "lrFX") effects();
        else if (id == "FEid" || id == "FXid" || id == "FELS") filters();
        else if (id == "PlLd" || id == "plLd") placed();
        else if (id == "Anno") annotations();
        else if (id == "SoLd" || id == "SoLE") {
            require(key() == "soLD");
            number(4);
            descriptor();
            padding();
        } else if (id == "lnk2" || id == "lnk3" || id == "lnkD" || id == "lnkE") linkedFiles();
        else if (id == "Patt" || id == "Pat2" || id == "Pat3") patterns();
        else if (id == "LMsk" || id == "FMsk") {
            fields(6, 2);
            if (id == "LMsk") take(std::min<size_t>(2, left()));
            padding();
        } else if (id == "vstk" || id == "cinf" || id == "GenI" || id == "OCIO" || id == "SoCo" || id == "GdFl" || id == "PtFl" || id == "frgb" ||
                   id == "pths" || id == "artb" || id == "artd" || id == "abdd" || id == "TlpD" || id == "CgEd" || id == "vibA" || id == "blwh") {
            descriptor();
            padding();
        } else if (id == "CAI ") {
            return credentials();
        } else if (id == "vscg" || id == "lfx2" || id == "lfxs" || id == "lmfx" || id == "vogk") {
            number(4);
            descriptor();
            padding();
        } else if (id == "lsct" || id == "lsdk" || id == "lyid" || id == "lspf" || id == "lnsr" || id == "lyvr" || id == "vowv" || id == "clbl" || id == "infx" ||
                   id == "knko" || id == "iOpa" || id == "tsly" || id == "lmgm" || id == "vmgm" || id == "brst" || id == "ffxi" || id == "fxrp") {
            if (id == "fxrp") {
                number(8);
                number(8);
            } else if (id != "clbl" && id != "infx" && id != "knko" && id != "iOpa" && id != "tsly" && id != "lmgm" && id != "vmgm")
                while (left() >= 4)
                    number(4);
        } else if (id == "sn2P") {
            number(4);
            padding();
        } else if (id == "Txt2" || id == "pcFr" || id == "pcFc" || id == "pcFs" || id == "pcIm" || id == "imAd") {
            // Texte du moteur typographique, JSON et marques de cadre, réglage d'Imagine : leur encodage est indépendant du TIFF.
        } else if (id == "lclr") {
            while (left() >= 2)
                number(2);
        } else if (id != "Mtrn" && id != "Mt16" && id != "Mt32" && !(layer && adjustment(id)))
            return descriptorShaped();
        return true;
    }
    struct PlaneSize {
        int id;
        uint64_t n;
        int rows;
    };
    // Les longueurs des rangées RLE, seuls champs d'un plan qui suivent l'ordre du TIFF
    void plane(int rows)
    {
        if (left() && number(2) == 1) fields(size_t(rows), big ? 4 : 2);
    }
    // La liste des calques, sans leurs pixels
    std::vector<PlaneSize> recordList()
    {
        std::vector<PlaneSize> channels;
        int count = std::abs(int(int16_t(number(2))));
        require(size_t(count) <= left() / 34);
        for (int i = 0; i < count; ++i) {
            int rows = height(), n = int(number(2));
            require(n <= kMaxChannels);
            size_t base = channels.size();
            for (int j = 0; j < n; ++j)
                channels.push_back({int16_t(number(2)), number(big ? 8 : 4), rows});
            const auto sig = key();
            require(sig == "8BIM" || sig == "8B64");
            key();
            take(4);
            auto ex = part();
            auto mask = ex.part();
            if (mask.left()) {
                const int maskRows = mask.height();
                mask.take(1);
                const bool parameters = mask.number(1) & 16;
                int real = maskRows;
                const auto readReal = [&] {
                    if (mask.left() < 18) return;
                    mask.take(2);
                    real = mask.height();
                };
                // Photoshop met le vrai masque avant les réglages. Ce choix ne dépend que d'octets seuls et de la longueur.
                const bool first = parameters && realBeforeParameters(mask.data);
                if (first) readReal();
                if (parameters) {
                    int params = int(mask.number(1));
                    if (params & 1) mask.take(1);
                    if (params & 2) mask.number(8);
                    if (params & 4) mask.take(1);
                    if (params & 8) mask.number(8);
                }
                if (!first) readReal();
                for (size_t j = base; j < channels.size(); ++j)
                    if (channels[j].id <= -2) channels[j].rows = channels[j].id == -2 ? maskRows : real;
            }
            ex.part();
            size_t name = size_t(ex.number(1));
            ex.take(name + (4 - (name + 1) % 4) % 4);
            ex.blocks(true);
        }
        return channels;
    }
    void records()
    {
        for (const auto& ch : recordList()) Intel{take(size_t(ch.n)), big, direction}.plane(ch.rows);
    }
};

// Pile en ordre Intel restée dans le fichier : lue comme si elle était en ordre Macintosh. La conversion garde les positions,
// donc seuls les champs convertis sont tenus en mémoire (blocs, liste des calques, longueurs des rangées), et les pixels y sont
// lus à la demande.
class IntelStack
{
public:
    IntelStack(const FileSource& file, uint64_t at, uint64_t size, bool big) : file_(file), at_(at), size_(size), big_(big)
    {
        uint64_t pos = 0;
        while (size_ - pos >= 12) {
            Bytes head = load(pos, 12);
            const std::string id{char(head[7]), char(head[6]), char(head[5]), char(head[4])};
            const bool wide = big_ && longLength(id);
            if (wide) head = load(pos, 16);
            Intel fields = intel(head);
            const auto sig = fields.key();
            fields.key();
            fields.require(sig == "8BIM" || sig == "8B64");
            const uint64_t n = fields.number(wide ? 8 : 4), body = pos + head.size();
            if (n > size_ - body) throw PsdError("TIFF");
            const bool pile = Intel::holdsLayers(id);
            Bytes data;
            bool known = true;
            if (n && !pile) {
                data = load(body, n);
                known = intel(data).block(id, false);
                if (!known) intel(head).setAside(0);
            }
            keep(pos, std::move(head));
            if (n && pile) layers(body, n);
            else if (known) keep(body, std::move(data)); // sinon le fichier garde ces octets
            pos = body + n;
            Bytes after = load(pos, std::min<uint64_t>(8, size_ - pos));
            after.resize(Intel::gap(after, IntelDirection::Read));
            const size_t skip = after.size();
            keep(pos, std::move(after));
            pos += skip;
        }
        if (size_ - pos >= 4) throw PsdError("TIFF");
    }
    bool read(uint64_t at, std::span<uint8_t> to) const
    {
        const uint64_t end = at + to.size();
        auto part = parts_.upper_bound(at);
        if (part != parts_.begin()) {
            --part;
            if (at - part->first < part->second.size() && end - part->first <= part->second.size()) {
                std::copy_n(part->second.begin() + static_cast<std::ptrdiff_t>(at - part->first), to.size(), to.begin());
                return true;
            }
        }
        if (at > size_ || to.size() > size_ - at || !file_.read(at_ + at, to)) return false;
        for (; part != parts_.end() && part->first < end; ++part) {
            const uint64_t from = std::max(at, part->first), stop = std::min(end, part->first + part->second.size());
            if (from < stop) std::copy_n(part->second.begin() + static_cast<std::ptrdiff_t>(from - part->first), stop - from, to.begin() + static_cast<std::ptrdiff_t>(from - at));
        }
        return true;
    }

private:
    Intel intel(Bytes& b) const { return {b, big_, IntelDirection::Read}; }
    void keep(uint64_t at, Bytes b)
    {
        // Les petits morceaux qui se suivent n'en font qu'un : un fichier fait de blocs minuscules resterait sinon bien plus gros en mémoire
        if (b.empty()) return;
        if (!parts_.empty() && b.size() < 65536)
            if (auto& [from, held] = *parts_.rbegin(); from + held.size() == at) {
                held.insert(held.end(), b.begin(), b.end());
                return;
            }
        parts_.emplace_hint(parts_.end(), at, std::move(b));
    }
    Bytes load(uint64_t at, uint64_t n) const
    {
        if (at > size_ || n > size_ - at) throw PsdError("TIFF");
        Bytes b(static_cast<size_t>(n));
        if (n && !file_.read(at_ + at, b)) throw PsdError("TIFF");
        return b;
    }
    void layers(uint64_t at, uint64_t n)
    {
        const uint64_t end = at + n;
        Bytes list;
        const auto more = [&](uint64_t size) {
            if (size > end - at - list.size()) throw PsdError("TIFF");
            const Bytes b = load(at + list.size(), size);
            list.insert(list.end(), b.begin(), b.end());
        };
        // Nombre en ordre Intel, à la fin de ce qui est lu
        const auto last = [&](size_t width) {
            uint64_t v = 0;
            for (size_t i = 0; i < width; ++i) v = v << 8 | list[list.size() - 1 - i];
            return v;
        };
        more(2);
        const int count = std::abs(int(int16_t(last(2))));
        for (int i = 0; i < count; ++i) {
            more(18); // cadre et nombre de couches
            more(last(2) * (big_ ? 10 : 6) + 16); // couches, mode de fusion, réglages et longueur du reste
            more(last(4));
        }
        const auto channels = intel(list).recordList();
        uint64_t pos = at + list.size();
        keep(at, std::move(list));
        for (const auto& ch : channels) {
            if (ch.n > end - pos) throw PsdError("TIFF");
            if (ch.n) {
                Bytes head = load(pos, std::min<uint64_t>(2, ch.n));
                if (head[0] == 1 && ch.n > 2) head = load(pos, std::min<uint64_t>(ch.n, 2 + uint64_t(ch.rows) * (big_ ? 4 : 2)));
                intel(head).plane(ch.rows);
                keep(pos, std::move(head));
            }
            pos += ch.n;
        }
    }
    const FileSource& file_;
    uint64_t at_, size_;
    bool big_;
    std::map<uint64_t, Bytes> parts_; // par position, sans chevauchement
};

bool layerHeader(View data, bool& big)
{
    if (data.size() < 48 || data[35]) return false;
    const std::string_view header(reinterpret_cast<const char*>(data.data()), 35);
    big = header == "Adobe Photoshop Document Data V0002";
    return big || header == "Adobe Photoshop Document Data Block";
}
} // namespace

bool setTiffLayerByteOrder(TiffLayers& layers, bool bigEndian)
{
    using namespace psd;
    if (layers.write) return bigEndian != layers.intel;
    if (layers.layers.empty()) return true;
    bool big;
    if (!layerHeader(layers.layers, big)) return false;
    auto data = std::span(layers.layers).subspan(36);
    const std::string_view sig(reinterpret_cast<const char*>(data.data()), 4);
    const bool intel = sig == "MIB8" || sig == "46B8";
    if (!intel && sig != "8BIM" && sig != "8B64") return false;
    if (intel == !bigEndian) return true;
    try {
        Intel{data, big, intel ? IntelDirection::Read : IntelDirection::Write}.blocks();
        return true;
    } catch (const PsdError&) {
        return false;
    }
}

psd::IntelOrder intelOrder(bool big)
{
    using namespace psd;
    return {[big](Bytes& b) { Intel{b, big, IntelDirection::Write}.blocks(); },
            [big](Bytes& b) {
                std::vector<int> rows;
                for (const auto& c : Intel{b, big, IntelDirection::Write}.recordList()) rows.push_back(c.rows);
                return rows;
            }};
}

std::vector<std::string> dropIntelUnknown(psd::File& f)
{
    using namespace psd;
    const bool big = f.header.big;
    const auto converts = [big](Bytes data, auto convert) { // data : une copie
        Intel in{data, big, IntelDirection::Write};
        try {
            return convert(in);
        } catch (const PsdError&) {
            return false;
        }
    };
    const auto item = [](const std::string& key, size_t size) {
        std::string shown = key;
        for (char& c : shown)
            if (c < ' ' || c > '~') c = '?';
        while (shown.ends_with(' ')) shown.pop_back();
        return arg(arg(translate("core", "%1 : %2 octets"), shown), std::to_string(size));
    };
    // « shmd » sans ses éléments qui ne se convertissent pas ; vide s'il ne se lit pas ou n'a plus rien
    const auto metadata = [&](const Bytes& d, std::vector<std::string>& dropped) {
        Writer kept;
        uint32_t count = 0;
        try {
            Reader r(d);
            for (uint32_t n = r.u32(); n > 0; --n) {
                const size_t at = r.pos();
                r.tag();
                const std::string id = r.tag();
                r.skip(4);
                const uint32_t size = r.u32();
                const size_t from = r.pos();
                r.skip(size);
                const View all(d);
                if (converts(Bytes(all.begin() + static_cast<std::ptrdiff_t>(from), all.begin() + static_cast<std::ptrdiff_t>(from + size)),
                             [&](Intel& in) { return in.metadataItem(id); }))
                    kept.bytes(all.subspan(at, r.pos() - at)), ++count;
                else dropped.push_back(item("shmd " + id, size));
            }
        } catch (const PsdError&) {
            return Bytes{};
        }
        if (!count) return Bytes{};
        Writer out;
        out.u32(count);
        out.bytes(kept.out);
        return std::move(out.out);
    };
    const auto clean = [&](std::vector<Block>& blocks, bool layer) {
        std::vector<std::string> gone;
        std::erase_if(blocks, [&](Block& b) {
            if (!b.data || b.data->empty()) return false;
            const auto fits = [&](const Bytes& d) {
                Bytes padded = d;
                padded.resize(d.size() + (4 - d.size() % 4) % 4); // un bloc de calque compte son bourrage
                return converts(std::move(padded), [&](Intel& in) { return in.content(b.key, layer); });
            };
            if (fits(*b.data)) return false;
            if (b.key == "shmd") {
                std::vector<std::string> items;
                if (Bytes rest = metadata(*b.data, items); !rest.empty() && fits(rest)) {
                    b.data = share(std::move(rest));
                    gone.insert(gone.end(), items.begin(), items.end());
                    return false;
                }
            }
            gone.push_back(item(b.key, b.data->size()));
            return true;
        });
        std::string list;
        for (const std::string& one : gone) list += (list.empty() ? "" : ", ") + one;
        return list;
    };
    std::vector<std::string> notes;
    for (LayerRecord& l : f.layers)
        if (const std::string gone = clean(l.blocks, true); !gone.empty())
            notes.push_back(layerNote(l.unicodeName(), arg(translate("core", "des données ne se convertissent pas en ordre Intel et ne sont pas dans ce TIFF (%1) ; l'ordre Macintosh les garde"), gone)));
    if (const std::string gone = clean(f.blocks, false); !gone.empty())
        notes.push_back(arg(translate("core", "Des données du document ne se convertissent pas en ordre Intel et ne sont pas dans ce TIFF (%1) ; l'ordre Macintosh les garde."), gone));
    return notes;
}

bool restoreTiffLayers(const TiffLayers& layers, Document& flat, std::vector<std::string>& warnings, PsdReadOptions options)
{
    using namespace psd;
    if (layers.layers.empty() && !layers.size) return false;
    auto fallback = [&] {
        warnings.push_back(translate("core", "Les calques TIFF sont illisibles. Seule l’image fusionnée est ouverte."));
        return false;
    };
    try {
        // La pile restée dans le fichier y est lue par le lecteur de PSD, à travers IntelStack en ordre Intel
        Bytes held(layers.file ? static_cast<size_t>(std::min<uint64_t>(layers.size, 48)) : 0);
        if (layers.file && !layers.file->read(layers.at, held)) return fallback();
        bool big;
        if (!layerHeader(layers.file ? View(held) : View(layers.layers), big)) return fallback();
        const bool inFile = layers.file;
        const uint8_t* const first = (inFile ? held : layers.layers).data() + 36;
        const bool intel = !std::memcmp(first, "MIB8", 4) || !std::memcmp(first, "46B8", 4);
        std::optional<IntelStack> stack;
        if (inFile && intel) stack.emplace(*layers.file, layers.at + 36, layers.size - 36, big);
        const View data = inFile ? View() : View(layers.layers).subspan(36);
        const uint64_t size = inFile ? layers.size - 36 : data.size();
        const auto f = flat.color.format;
        const auto mode = f.mode == ColorMode::Cmyk ? Mode::Cmyk : f.mode == ColorMode::Lab ? Mode::Lab : f.colors() == 1 ? Mode::Gray : Mode::Rgb;
        // Réutiliser la lecture, les contrôles de taille et les ressources du PSD.
        // L’image fusionnée et les couches supplémentaires ont déjà été lues dans le TIFF.
        Writer w;
        w.tag("8BPS");
        w.u16(big ? 2 : 1);
        w.u32(0);
        w.u16(0);
        w.u16(uint16_t(f.colors()));
        w.u32(uint32_t(flat.height()));
        w.u32(uint32_t(flat.width()));
        w.u16(uint16_t(sampleBytes(f.sample) * 8));
        w.u16(uint16_t(mode));
        w.u32(0);
        w.length(layers.resources.size(), false);
        w.bytes(layers.resources);
        auto section = w.begin(big);
        w.length(0, big);
        w.u32(0);
        auto begin = w.out.size();
        w.bytes(data);
        if (!inFile && intel) Intel{std::span(w.out).subspan(begin), big, IntelDirection::Read}.blocks();
        const uint64_t after = begin - section + size;
        for (size_t i = 0; i < (big ? 8u : 4u); ++i) w.out[section - 1 - i] = static_cast<uint8_t>(after >> (8 * i));
        Document doc;
        std::string error;
        options.keepMerged = false;
        // En-tête en mémoire, puis la pile là où elle est
        const FileSource whole{begin + size, [&](uint64_t at, std::span<uint8_t> to) {
                                   if (at < begin) {
                                       const size_t n = std::min(to.size(), begin - static_cast<size_t>(at));
                                       std::copy_n(w.out.begin() + static_cast<std::ptrdiff_t>(at), n, to.begin());
                                       to = to.subspan(n);
                                       at += n;
                                   }
                                   if (to.empty()) return true;
                                   return stack ? stack->read(at - begin, to) : layers.file->read(layers.at + 36 + (at - begin), to);
                               }};
        if (!(inFile ? readPsdFile(whole, doc, error, &warnings, options) : readPsd(w.out, doc, error, &warnings, options))) return fallback();
        doc.psdMerged.reset(); // cet en-tête de PSD est le nôtre, pas celui du fichier
        doc.resolution = flat.resolution;
        doc.channels = std::move(flat.channels);
        if (flat.color.profile) doc.color.setProfile(flat.color.profile);
        flat = std::move(doc);
        return true;
    } catch (const PsdError&) {
        return fallback();
    } catch (const std::bad_alloc&) {
        return fallback();
    }
}
} // namespace img
