#include "opentype.h"
#include "textrender.h"

#include <QFontDatabase>
#include <QGuiApplication>
#include <QRawFont>

#include <hb-ot.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <set>

namespace {

using Tags = std::set<hb_tag_t>;

// Qt a déjà choisi la face, y compris dans une collection de polices. HarfBuzz lit ses tables à la demande.
hb_blob_t* tableFor(hb_face_t*, hb_tag_t tag, void* data)
{
    char name[5]{};
    hb_tag_to_string(tag, name);
    const QByteArray bytes = static_cast<QRawFont*>(data)->fontTable(name);
    return hb_blob_create(bytes.constData(), static_cast<unsigned>(bytes.size()), HB_MEMORY_MODE_DUPLICATE, nullptr, nullptr);
}

// Sans écriture ni langue, les commandes japonaises cherchent leur étiquette dans la face entière.
Tags readTags(QRawFont& font, hb_script_t script, hb_language_t language)
{
    std::unique_ptr<hb_face_t, decltype(&hb_face_destroy)> face(hb_face_create_for_tables(tableFor, &font, nullptr), hb_face_destroy);
    hb_tag_t scripts[HB_OT_MAX_TAGS_PER_SCRIPT], languages[HB_OT_MAX_TAGS_PER_LANGUAGE + 1];
    unsigned ns = HB_OT_MAX_TAGS_PER_SCRIPT, nl = HB_OT_MAX_TAGS_PER_LANGUAGE;
    hb_ot_tags_from_script_and_language(script, language, &ns, scripts, &nl, languages);
    languages[nl++] = HB_OT_TAG_DEFAULT_LANGUAGE;
    Tags tags;
    for (const hb_tag_t table : {HB_OT_TAG_GSUB, HB_OT_TAG_GPOS}) {
        unsigned si = HB_OT_LAYOUT_NO_SCRIPT_INDEX, li = HB_OT_LAYOUT_DEFAULT_LANGUAGE_INDEX;
        if (language) {
            // Les indices de repli restent valables même si la recherche exacte échoue.
            hb_ot_layout_table_select_script(face.get(), table, ns, scripts, &si, nullptr);
            if (si == HB_OT_LAYOUT_NO_SCRIPT_INDEX) continue;
            hb_ot_layout_script_select_language(face.get(), table, si, nl, languages, &li);
            hb_tag_t required;
            if (hb_ot_layout_language_get_required_feature(face.get(), table, si, li, nullptr, &required)) tags.insert(required);
        }
        for (unsigned offset = 0;;) {
            std::array<hb_tag_t, 64> buffer;
            unsigned n = buffer.size();
            if (language) hb_ot_layout_language_get_feature_tags(face.get(), table, si, li, offset, &n, buffer.data());
            else hb_ot_layout_table_get_feature_tags(face.get(), table, offset, &n, buffer.data());
            tags.insert(buffer.begin(), buffer.begin() + n);
            if (n < buffer.size()) break;
            offset += n;
        }
    }
    return tags;
}

// Plusieurs commandes et plusieurs plages peuvent lire les mêmes tables à chaque frappe.
const Tags& tagsFor(QRawFont& font, hb_script_t script = HB_SCRIPT_INVALID, hb_language_t language = HB_LANGUAGE_INVALID)
{
    using Key = std::tuple<QString, QString, hb_script_t, hb_language_t>;
    static std::map<Key, Tags> cache;
    static const auto connection = QObject::connect(qGuiApp, &QGuiApplication::fontDatabaseChanged, [] { cache.clear(); });
    const Key key{font.familyName(), font.styleName(), script, language};
    if (const auto it = cache.find(key); it != cache.end()) return it->second;
    if (cache.size() >= 512) cache.clear();
    return cache.emplace(key, readTags(font, script, language)).first->second;
}

void includeTags(OpenTypeFeatures& out, const Tags& tags)
{
    using OT = img::CharStyle;
    static constexpr std::pair<const char*, uint32_t> features[] = {
        {"liga", OT::Liga}, {"clig", OT::Liga}, {"calt", OT::Calt}, {"dlig", OT::Dlig}, {"swsh", OT::Swsh}, {"onum", OT::Onum},
        {"salt", OT::Salt}, {"titl", OT::Titl}, {"ornm", OT::Ornm}, {"ordn", OT::Ordn}, {"frac", OT::Frac}, {"lnum", OT::Lnum},
        {"pnum", OT::Pnum}, {"tnum", OT::Tnum}, {"hkna", OT::Hkna}, {"ital", OT::Ital}, {"jp78", OT::Jp78}, {"expt", OT::Expt}, {"trad", OT::Trad}};
    for (const auto& [name, bit] : features)
        if (tags.contains(hb_tag_from_string(name, 4))) out.bits |= bit;
    for (unsigned i = 1; i <= 20; ++i)
        if (tags.contains(HB_TAG('s', 's', '0' + i / 10, '0' + i % 10))) out.sets |= 1u << (i - 1);
}

hb_script_t scriptOf(const hb_glyph_info_t& ch)
{
    const hb_script_t script = hb_unicode_script(hb_unicode_funcs_get_default(), ch.codepoint);
    return script == HB_SCRIPT_COMMON || script == HB_SCRIPT_INHERITED ? HB_SCRIPT_INVALID : script;
}

// Au début de la plage, les chiffres et les espaces empruntent l'écriture précédente, sinon la suivante.
const hb_glyph_info_t* neighbour(const hb_glyph_info_t* start, const hb_glyph_info_t* at, const hb_glyph_info_t* end)
{
    if (at != end && scriptOf(*at) != HB_SCRIPT_INVALID) return at;
    for (auto p = at; p != start;)
        if (scriptOf(*--p) != HB_SCRIPT_INVALID) return p;
    for (auto p = at; p != end; ++p)
        if (scriptOf(*p) != HB_SCRIPT_INVALID) return p;
    return nullptr;
}

using Face = std::unique_ptr<hb_face_t, decltype(&hb_face_destroy)>;

// Les fonctions dont les glyphes sont des variantes, dans l'ordre où elles se lisent (PhotoCraft, text/glyphs.rs)
constexpr int kAlternateFeatures = 22;
hb_tag_t alternateTag(int feature) // 1 à 22
{
    if (feature <= 2) return feature == 1 ? HB_TAG('a', 'a', 'l', 't') : HB_TAG('s', 'a', 'l', 't');
    const int n = feature - 2;
    return HB_TAG('s', 's', '0' + n / 10, '0' + n % 10);
}

// Les variantes des glyphes d'une face, écriture par écriture : la mise en forme ne lit que les fonctions de celle du caractère
class AlternateReader {
public:
    explicit AlternateReader(hb_face_t* face) : face_(face) {}

    void read(char32_t ch, hb_codepoint_t glyph, std::vector<FontGlyph>& out)
    {
        if (QChar::isSpace(ch) || QChar::category(ch) == QChar::Other_Format) return; // rien à montrer
        const Lookups& of = lookups(hb_unicode_script(hb_unicode_funcs_get_default(), ch));
        if (!of.any) return;
        seen_.assign(1, glyph);
        for (int f = 1; f <= kAlternateFeatures; ++f) {
            const std::vector<unsigned>& list = of.of[static_cast<size_t>(f - 1)];
            if (list.empty()) continue;
            // Chaque recherche part de ce que la précédente a laissé. Celle qui propose plusieurs glyphes choisit par la valeur de la
            // fonction ; celle qui n'en donne qu'un le pose à toute valeur
            states_.assign(1, {0, glyph});
            for (const unsigned lookup : list) {
                next_.clear();
                for (const State& s : states_) {
                    std::array<hb_codepoint_t, 64> found;
                    unsigned n = found.size();
                    const unsigned total = hb_ot_layout_lookup_get_glyph_alternates(face_, lookup, s.glyph, 0, &n, found.data());
                    if (total == 0) next_.push_back(s);
                    else if (total == 1) next_.push_back({s.value, found[0]});
                    else if (s.value) next_.push_back({s.value, s.value <= n ? found[s.value - 1u] : s.glyph});
                    else for (unsigned i = 0; i < n; ++i) next_.push_back({static_cast<uint16_t>(i + 1), found[i]});
                }
                states_.swap(next_);
            }
            for (const State& s : states_) {
                if (std::find(seen_.begin(), seen_.end(), s.glyph) != seen_.end()) continue;
                seen_.push_back(s.glyph);
                out.push_back({ch, static_cast<uint8_t>(f), std::max<uint16_t>(s.value, 1)});
            }
        }
    }

private:
    struct State {
        uint16_t value;
        hb_codepoint_t glyph;
    };
    struct Lookups {
        std::array<std::vector<unsigned>, kAlternateFeatures> of;
        bool any = false;
    };

    const Lookups& lookups(hb_script_t script)
    {
        if (last_ && last_->first == script) return last_->second;
        const auto [it, fresh] = scripts_.try_emplace(script);
        last_ = &*it;
        Lookups& l = it->second;
        if (!fresh) return l;
        hb_tag_t scripts[HB_OT_MAX_TAGS_PER_SCRIPT], languages[HB_OT_MAX_TAGS_PER_LANGUAGE];
        unsigned ns = HB_OT_MAX_TAGS_PER_SCRIPT, nl = HB_OT_MAX_TAGS_PER_LANGUAGE;
        hb_ot_tags_from_script_and_language(script, hb_language_get_default(), &ns, scripts, &nl, languages);
        unsigned si = HB_OT_LAYOUT_NO_SCRIPT_INDEX, li = HB_OT_LAYOUT_DEFAULT_LANGUAGE_INDEX;
        hb_ot_layout_table_select_script(face_, HB_OT_TAG_GSUB, ns, scripts, &si, nullptr);
        if (si == HB_OT_LAYOUT_NO_SCRIPT_INDEX) return l;
        hb_ot_layout_script_select_language(face_, HB_OT_TAG_GSUB, si, nl, languages, &li);
        for (int f = 1; f <= kAlternateFeatures; ++f) {
            unsigned feature = 0;
            if (!hb_ot_layout_language_find_feature(face_, HB_OT_TAG_GSUB, si, li, alternateTag(f), &feature)) continue;
            std::vector<unsigned>& list = l.of[static_cast<size_t>(f - 1)];
            unsigned count = hb_ot_layout_feature_get_lookups(face_, HB_OT_TAG_GSUB, feature, 0, nullptr, nullptr);
            list.resize(count);
            hb_ot_layout_feature_get_lookups(face_, HB_OT_TAG_GSUB, feature, 0, &count, list.data());
            list.resize(count);
            std::sort(list.begin(), list.end());
            l.any |= !list.empty();
        }
        return l;
    }

    hb_face_t* face_;
    std::map<hb_script_t, Lookups> scripts_;
    std::pair<const hb_script_t, Lookups>* last_ = nullptr;
    std::vector<hb_codepoint_t> seen_;
    std::vector<State> states_, next_;
};

} // namespace

std::optional<img::GlyphAlternate> FontGlyph::alternate() const
{
    if (!feature) return std::nullopt;
    char name[4];
    hb_tag_to_string(alternateTag(feature), name);
    return img::GlyphAlternate{std::string(name, 4), value};
}

std::vector<FontGlyph> fontGlyphs(const QRawFont& font, const std::function<bool(char32_t)>& wanted, bool entire)
{
    std::vector<FontGlyph> out;
    if (!font.isValid()) return out;
    QRawFont raw = font;
    const Face face(hb_face_create_for_tables(tableFor, &raw, nullptr), hb_face_destroy);
    const std::unique_ptr<hb_set_t, decltype(&hb_set_destroy)> codes(hb_set_create(), hb_set_destroy);
    const std::unique_ptr<hb_map_t, decltype(&hb_map_destroy)> glyphs(hb_map_create(), hb_map_destroy);
    hb_face_collect_nominal_glyph_mapping(face.get(), glyphs.get(), codes.get());
    const auto shown = [&](char32_t u) {
        return u >= 0x20 && u != 0x7F && !(u >= 0x80 && u < 0xA0) && !QChar::isSurrogate(u) && !(u >= 0xFE00 && u <= 0xFE0F) && wanted(u);
    };
    if (hb_set_is_empty(codes.get())) { // une police sans table de caractères (points) : Qt seul la connaît
        for (char32_t u = 0x20; u <= 0x1FAFF; ++u)
            if (shown(u) && raw.supportsCharacter(u)) out.push_back({u});
        return out;
    }
    // Un espace insécable, par exemple, n'est ajouté que s'il ne reprend pas un glyphe déjà montré (PhotoCraft #30302).
    // Une coupure de ligne ou un caractère de contrôle ne sert jamais à insérer un glyphe.
    std::vector<char32_t> listed(entire ? hb_face_get_glyph_count(face.get()) : 0);
    if (entire)
        for (hb_codepoint_t u = HB_SET_VALUE_INVALID; hb_set_next(codes.get(), &u);) {
            const auto id = hb_map_get(glyphs.get(), u);
            if (!id || id >= listed.size() || !shown(u) || u == 0x2028 || u == 0x2029) continue;
            if (u == ' ' || !QChar::isSpace(u)) listed[id] = u;
            else if (!listed[id]) listed[id] = u;
        }
    AlternateReader alternates(face.get());
    for (hb_codepoint_t u = HB_SET_VALUE_INVALID; hb_set_next(codes.get(), &u);) {
        if (!shown(u)) continue;
        const auto id = hb_map_get(glyphs.get(), u);
        if (!id || (u != ' ' && QChar::isSpace(u) && (id >= listed.size() || listed[id] != u))) continue;
        const size_t first = out.size();
        out.push_back({u});
        alternates.read(u, id, out);
        for (size_t i = first; i < out.size(); ++i) out[i].base = id;
    }
    for (uint32_t id = 1; id < listed.size(); ++id)
        if (!listed[id]) out.push_back({.unencoded = id});
    return out;
}

void sortByGlyphId(std::vector<FontGlyph>& glyphs)
{
    std::ranges::stable_sort(glyphs, {}, [](const FontGlyph& g) { return g.unencoded ? g.unencoded : g.base; });
}

std::vector<FontGlyph> characterAlternates(const QRawFont& font, char32_t ch)
{
    std::vector<FontGlyph> out;
    if (!font.isValid()) return out;
    const QList<quint32> glyph = font.glyphIndexesForString(QString::fromUcs4(&ch, 1));
    if (glyph.isEmpty() || !glyph.front()) return out;
    QRawFont raw = font;
    const Face face(hb_face_create_for_tables(tableFor, &raw, nullptr), hb_face_destroy);
    AlternateReader(face.get()).read(ch, glyph.front(), out);
    return out;
}

// Qt n'énumère pas toujours les instances nommées d'une police chargée par l'application.
// Un texte de la table « name », en anglais ; vide : absent
static QString fontName(hb_face_t* face, hb_ot_name_id_t id)
{
    const auto lang = hb_language_from_string("en", -1);
    unsigned size = hb_ot_name_get_utf8(face, id, lang, nullptr, nullptr) + 1;
    QByteArray name(static_cast<qsizetype>(size), Qt::Uninitialized);
    hb_ot_name_get_utf8(face, id, lang, &size, name.data());
    return QString::fromUtf8(name.constData(), size);
}

static std::string readPostScriptName(const QString& family, const QString& style)
{
    const auto key = [](QString s) { return s.remove(QLatin1Char(' ')).toLower(); };
    if (!qGuiApp || family.isEmpty() || !QFontDatabase::hasFamily(family)) return {};
    const QFont wanted = textAxisFont(family, style);
    QRawFont raw = QRawFont::fromFont(wanted);
    if (!raw.isValid() || raw.familyName().compare(family, Qt::CaseInsensitive) != 0) return {};
    const Face face(hb_face_create_for_tables(tableFor, &raw, nullptr), hb_face_destroy);
    if (const unsigned count = hb_ot_var_get_named_instance_count(face.get()); hb_ot_var_get_axis_count(face.get())) {
        const QString name = style.isEmpty() ? QStringLiteral("Regular") : style;
        for (unsigned i = 0; i < count; ++i) {
            const QString own = fontName(face.get(), hb_ot_var_named_instance_get_subfamily_name_id(face.get(), i));
            if (key(own) != key(name)) continue;
            if (const auto id = hb_ot_var_named_instance_get_postscript_name_id(face.get(), i); id != HB_OT_NAME_ID_INVALID)
                if (const QString ps = fontName(face.get(), id); !ps.isEmpty()) return ps.toStdString();
            // Sans nom à elle : le préfixe des instances, ou la famille, et le style sans ses espaces (Adobe, note 5902)
            QString prefix = fontName(face.get(), HB_OT_NAME_ID_VARIATIONS_PS_PREFIX);
            if (prefix.isEmpty()) prefix = fontName(face.get(), HB_OT_NAME_ID_TYPOGRAPHIC_FAMILY);
            if (prefix.isEmpty()) prefix = fontName(face.get(), HB_OT_NAME_ID_FONT_FAMILY);
            if (prefix.isEmpty()) return {};
            return (prefix + QLatin1Char('-') + own).remove(QLatin1Char(' ')).toStdString();
        }
        return {};
    }
    // Le style demandé, pas celui que la police prend à sa place
    if (!style.isEmpty() && key(raw.styleName()) != key(style) &&
        (raw.weight() != wanted.weight() || (raw.style() != QFont::StyleNormal) != (wanted.style() != QFont::StyleNormal))) return {};
    return fontName(face.get(), HB_OT_NAME_ID_POSTSCRIPT_NAME).toStdString();
}

std::string installedPostScriptName(const std::string& family, const std::string& style)
{
    static std::mutex lock;
    static std::map<std::pair<std::string, std::string>, std::string> known;
    static const auto connection = qGuiApp ? QObject::connect(qGuiApp, &QGuiApplication::fontDatabaseChanged, qGuiApp, [] {
        const std::lock_guard guard(lock);
        known.clear();
    }) : QMetaObject::Connection();
    const std::lock_guard guard(lock);
    const auto [it, fresh] = known.try_emplace({family, style});
    if (fresh) it->second = readPostScriptName(QString::fromStdString(family), QString::fromStdString(style));
    return it->second;
}

std::vector<FontAxisRange> fontAxisRanges(const QRawFont& font, const QString& style)
{
    QRawFont raw = font;
    const Face face(hb_face_create_for_tables(tableFor, &raw, nullptr), hb_face_destroy);
    unsigned n = hb_ot_var_get_axis_count(face.get());
    if (!n) return {};
    std::vector<hb_ot_var_axis_info_t> axes(n);
    hb_ot_var_get_axis_infos(face.get(), 0, &n, axes.data());
    std::vector<float> coords;
    const unsigned count = hb_ot_var_get_named_instance_count(face.get());
    for (unsigned i = 0; i < count && !style.isEmpty(); ++i) {
        if (style.compare(fontName(face.get(), hb_ot_var_named_instance_get_subfamily_name_id(face.get(), i)), Qt::CaseInsensitive) != 0) continue;
        coords.resize(n);
        unsigned length = n;
        hb_ot_var_named_instance_get_design_coords(face.get(), i, &length, coords.data());
        coords.resize(length);
        break;
    }
    std::vector<FontAxisRange> out;
    for (unsigned i = 0; i < n; ++i) {
        const auto& a = axes[i];
        char tag[4];
        hb_tag_to_string(a.tag, tag);
        out.push_back({std::string(tag, 4), a.min_value, a.default_value, a.max_value, i < coords.size() ? std::optional(coords[i]) : std::nullopt});
    }
    return out;
}

bool fontHasFeature(const img::CharStyle& style, const char* tag)
{
    if (!style.family.empty() && !QFontDatabase::hasFamily(QString::fromStdString(style.family))) return false;
    QRawFont font = QRawFont::fromFont(textFont(style, img::TextContent::AntiAlias::Smooth, false));
    return font.isValid() && tagsFor(font).contains(hb_tag_from_string(tag, 4));
}

namespace {

// Une face lue par HarfBuzz et les langues qu'on lui a demandées
struct ShapedFace {
    QRawFont raw;
    std::unique_ptr<hb_face_t, decltype(&hb_face_destroy)> face{nullptr, hb_face_destroy};
    std::unique_ptr<hb_font_t, decltype(&hb_font_destroy)> font{nullptr, hb_font_destroy};
    std::map<hb_language_t, bool> own;
};

ShapedFace& shapedFace(const QRawFont& raw)
{
    static std::atomic<int> changes = 0;
    static const auto connection = QObject::connect(qGuiApp, &QGuiApplication::fontDatabaseChanged, [] { ++changes; });
    thread_local std::map<std::pair<QString, QString>, std::unique_ptr<ShapedFace>> known;
    thread_local int seen = 0;
    if (const int now = changes; seen != now || known.size() >= 64) known.clear(), seen = now;
    std::unique_ptr<ShapedFace>& at = known[{raw.familyName(), raw.styleName()}];
    if (!at) {
        at = std::make_unique<ShapedFace>();
        at->raw = raw;
        at->face.reset(hb_face_create_for_tables(tableFor, &at->raw, nullptr));
        at->font.reset(hb_font_create(at->face.get()));
    }
    return *at;
}

hb_language_t languageOf(const std::string& tag)
{
    QByteArray name = QByteArray::fromStdString(tag).trimmed().replace('_', '-');
    return name.isEmpty() ? HB_LANGUAGE_INVALID : hb_language_from_string(name.constData(), -1);
}

} // namespace

bool hasLocalForms(const QRawFont& font, const std::string& tag)
{
    const hb_language_t language = languageOf(tag);
    if (!language || language == hb_language_get_default() || !font.isValid()) return false;
    ShapedFace& face = shapedFace(font);
    const auto [it, fresh] = face.own.try_emplace(language, false);
    if (!fresh) return it->second;
    hb_tag_t languages[HB_OT_MAX_TAGS_PER_LANGUAGE], scripts[1];
    unsigned nl = HB_OT_MAX_TAGS_PER_LANGUAGE, ns = 0;
    hb_ot_tags_from_script_and_language(HB_SCRIPT_INVALID, language, &ns, scripts, &nl, languages);
    if (nl == 0) return false;
    // Une écriture au moins de la face a des règles pour cette langue
    for (unsigned s = 0; !it->second; ++s) {
        hb_tag_t script;
        unsigned n = 1, li;
        hb_ot_layout_table_get_script_tags(face.face.get(), HB_OT_TAG_GSUB, s, &n, &script);
        if (n == 0) break;
        it->second = hb_ot_layout_script_select_language(face.face.get(), HB_OT_TAG_GSUB, s, nl, languages, &li);
    }
    return it->second;
}

namespace {

using Buffer = std::unique_ptr<hb_buffer_t, decltype(&hb_buffer_destroy)>;

Buffer shaped(ShapedFace& face, const QString& text, int from, int to, hb_language_t language)
{
    Buffer b(hb_buffer_create(), hb_buffer_destroy);
    hb_buffer_add_utf16(b.get(), reinterpret_cast<const uint16_t*>(text.utf16()), static_cast<int>(text.size()), static_cast<unsigned>(from), to - from);
    hb_buffer_set_cluster_level(b.get(), HB_BUFFER_CLUSTER_LEVEL_MONOTONE_CHARACTERS);
    hb_buffer_set_language(b.get(), language);
    hb_buffer_guess_segment_properties(b.get());
    hb_shape(face.font.get(), b.get(), nullptr, 0);
    return b;
}

// Une mise en forme : ses glyphes par caractère de départ, dans l'ordre du texte
struct Cluster {
    const hb_glyph_info_t* glyphs;
    const hb_glyph_position_t* places;
    unsigned count;
    int next; // début du suivant
    int advance() const
    {
        int sum = 0;
        for (unsigned k = 0; k < count; ++k) sum += places[k].x_advance;
        return sum;
    }
};

std::map<int, Cluster> clustersOf(const Buffer& b, int to)
{
    unsigned n = 0;
    const hb_glyph_info_t* const g = hb_buffer_get_glyph_infos(b.get(), &n);
    const hb_glyph_position_t* const p = hb_buffer_get_glyph_positions(b.get(), &n);
    std::map<int, Cluster> out;
    for (unsigned i = 0, e; i < n; i = e) {
        for (e = i + 1; e < n && g[e].cluster == g[i].cluster;) ++e;
        out.emplace(static_cast<int>(g[i].cluster), Cluster{g + i, p + i, e - i, to});
    }
    for (auto it = out.begin(); it != out.end(); ++it)
        if (const auto after = std::next(it); after != out.end()) it->second.next = after->first;
    return out;
}

// Chaque morceau d'une seule écriture : la mise en forme prend celle de son premier caractère
void forEachScript(const QString& text, int from, int to, const std::function<void(int, int, QChar::Script)>& fn)
{
    const auto step = [&](int i) { return i + 1 < to && text[i].isHighSurrogate() && text[i + 1].isLowSurrogate() ? 2 : 1; };
    const auto scriptAt = [&](int i) { return step(i) == 2 ? QChar::script(QChar::surrogateToUcs4(text[i], text[i + 1])) : text[i].script(); };
    for (int i = from; i < to;) {
        const auto script = scriptAt(i);
        int e = i + step(i);
        while (e < to && (scriptAt(e) == script || scriptAt(e) <= QChar::Script_Common)) e += step(e);
        if (script > QChar::Script_Common) fn(i, e, script);
        i = e;
    }
}

} // namespace

std::vector<LocalForm> localForms(const QRawFont& raw, const QString& text, int from, int to, const std::string& tag)
{
    std::vector<LocalForm> out;
    if (from >= to || !hasLocalForms(raw, tag)) return out;
    ShapedFace& face = shapedFace(raw);
    const double em = hb_face_get_upem(face.face.get());
    forEachScript(text, from, to, [&](int a, int b, QChar::Script) {
        const Buffer usual = shaped(face, text, a, b, hb_language_get_default()), local = shaped(face, text, a, b, languageOf(tag));
        const std::map<int, Cluster> theirs = clustersOf(local, b);
        // Caractère par caractère : là où les lettres liées ne sont pas les mêmes, les glyphes de Qt restent
        for (const auto& [at, was] : clustersOf(usual, b)) {
            const auto it = theirs.find(at);
            if (it == theirs.end() || it->second.next != was.next) continue;
            const Cluster& now = it->second;
            if (now.count == was.count) {
                for (unsigned k = 0; k < now.count; ++k)
                    if (const auto g = now.glyphs[k].codepoint; g != was.glyphs[k].codepoint && g != 0 && std::abs(now.places[k].x_advance - was.places[k].x_advance) * 20 <= em)
                        out.push_back({at, was.glyphs[k].codepoint, {{g}}});
            } else if (was.count == 1 && std::abs(now.advance() - was.advance()) * 20 <= em) {
                LocalForm form{at, was.glyphs[0].codepoint, {}};
                double pen = 0;
                for (unsigned k = 0; k < now.count; ++k) {
                    const hb_glyph_position_t& p = now.places[k];
                    form.local.push_back({now.glyphs[k].codepoint, (pen + p.x_offset) / em, -p.y_offset / em});
                    pen += p.x_advance;
                }
                if (std::ranges::none_of(form.local, [](const LocalGlyph& g) { return g.glyph == 0; })) out.push_back(std::move(form));
            }
        }
    });
    return out;
}

std::vector<int> unboundLetters(const QRawFont& raw, const QString& text, int from, int to, const std::string& tag)
{
    std::vector<int> out;
    if (from >= to || !hasLocalForms(raw, tag)) return out;
    ShapedFace& face = shapedFace(raw);
    forEachScript(text, from, to, [&](int a, int b, QChar::Script script) {
        // Les lettres arabes ou indiennes tiennent les unes aux autres : seules les ligatures de celles-ci se défont
        if (script != QChar::Script_Latin && script != QChar::Script_Greek && script != QChar::Script_Cyrillic) return;
        const Buffer usual = shaped(face, text, a, b, hb_language_get_default()), local = shaped(face, text, a, b, languageOf(tag));
        const std::map<int, Cluster> bound = clustersOf(usual, b);
        for (const auto& [at, cluster] : clustersOf(local, b))
            if (!bound.contains(at) && !text[at].isMark()) out.push_back(at);
    });
    return out;
}

bool geminate(const QRawFont& raw, const QString& text, int index, const std::string& tag)
{
    if (!QByteArray::fromStdString(tag).toLower().startsWith("ca") || index < 0 || index + 3 > text.size()) return false;
    const QString three = text.mid(index, 3);
    if (three[0].toLower() != u'l' || three[1] != QChar(0xB7) || three[2].toLower() != u'l' || !hasLocalForms(raw, tag)) return false;
    ShapedFace& face = shapedFace(raw);
    const auto width = [&](const QString& s, hb_language_t language) {
        const Buffer b = shaped(face, s, 0, static_cast<int>(s.size()), language);
        return Cluster{nullptr, hb_buffer_get_glyph_positions(b.get(), nullptr), hb_buffer_get_length(b.get()), 0}.advance();
    };
    const QString joined = QString(QChar(three[0] == u'l' ? 0x140 : 0x13F)) + three[2];
    const int local = width(three, languageOf(tag));
    return raw.supportsCharacter(joined[0]) && local != width(three, hb_language_get_default()) && local == width(joined, hb_language_get_default());
}

bool hasSmallCaps(const QFont& font)
{
    static std::mutex busy;
    static std::map<std::pair<QString, QString>, bool> cache;
    static const auto connection = QObject::connect(qGuiApp, &QGuiApplication::fontDatabaseChanged, [] {
        const std::scoped_lock lock(busy);
        cache.clear();
    });
    QRawFont raw = QRawFont::fromFont(font);
    const std::pair key{raw.familyName(), raw.styleName()};
    const std::scoped_lock lock(busy);
    if (const auto it = cache.find(key); it != cache.end()) return it->second;
    return cache[key] = readTags(raw, HB_SCRIPT_INVALID, HB_LANGUAGE_INVALID).contains(HB_TAG('s', 'm', 'c', 'p'));
}

std::optional<OpenTypeFeatures> offeredOpenType(const std::vector<OpenTypeTarget>& targets)
{
    if (targets.empty()) return std::nullopt;
    OpenTypeFeatures out;
    for (const auto& [layer, from, to] : targets) {
        const auto runs = layer->charRuns();
        if (layer->text.size() > size_t(std::numeric_limits<int>::max())) return std::nullopt;
        // Avant la composition, le tampon donne un point de code par caractère et sa position en octets.
        std::unique_ptr<hb_buffer_t, decltype(&hb_buffer_destroy)> buffer(hb_buffer_create(), hb_buffer_destroy);
        unsigned count = 0;
        const hb_glyph_info_t* chars = nullptr;
        for (size_t i = 0; i < runs.size(); ++i) {
            const size_t a = std::max(from, runs[i].start);
            const size_t b = std::min(to, i + 1 < runs.size() ? runs[i + 1].start : layer->text.size());
            if (a >= b && !layer->text.empty()) continue;
            const auto& style = runs[i].style;
            const QByteArray primary = QByteArray::fromStdString(style.language).trimmed().replace('_', '-').split('-').first();
            if (!style.family.empty() && !QFontDatabase::hasFamily(QString::fromStdString(style.family)))
                return std::nullopt;
            QRawFont font = QRawFont::fromFont(textFont(style, img::TextContent::AntiAlias::Smooth, false));
            if (!font.isValid()) return std::nullopt;
            // Sans langue, comme dans un PSD ouvert : tout ce que la police sait faire (PhotoCraft #32343)
            const hb_language_t language = primary.isEmpty() ? HB_LANGUAGE_INVALID : hb_language_from_string(primary.constData(), -1);
            if (!chars && !layer->text.empty()) {
                hb_buffer_add_utf8(buffer.get(), layer->text.data(), static_cast<int>(layer->text.size()), 0, -1);
                if (!hb_buffer_allocation_successful(buffer.get())) return std::nullopt;
                chars = hb_buffer_get_glyph_infos(buffer.get(), &count);
            }
            if (!count) {
                includeTags(out, tagsFor(font, HB_SCRIPT_INVALID, language));
                continue;
            }
            const auto* at = std::lower_bound(chars, chars + count, a, [](const auto& ch, size_t pos) { return ch.cluster < pos; });
            std::set<hb_script_t> seen;
            const auto add = [&](const hb_glyph_info_t* ch) {
                if (ch && !font.supportsCharacter(ch->codepoint)) return false;
                const auto script = ch ? scriptOf(*ch) : HB_SCRIPT_INVALID;
                if (seen.insert(script).second) includeTags(out, tagsFor(font, language ? script : HB_SCRIPT_INVALID, language));
                return true;
            };
            if (!add(neighbour(chars, at, chars + count))) return std::nullopt;
            for (auto p = at; p != chars + count && p->cluster < b; ++p) {
                const auto script = scriptOf(*p);
                if (script != HB_SCRIPT_INVALID && !seen.contains(script) && !add(p)) return std::nullopt;
            }
        }
    }
    return out;
}
