#include "opentype.h"
#include "textrender.h"

#include <QFontDatabase>
#include <QGuiApplication>
#include <QRawFont>

#include <hb-ot.h>

#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <memory>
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

} // namespace

bool fontHasFeature(const img::CharStyle& style, const char* tag)
{
    if (!style.family.empty() && !QFontDatabase::hasFamily(QString::fromStdString(style.family))) return false;
    QRawFont font = QRawFont::fromFont(textFont(style, img::TextContent::AntiAlias::Smooth, false));
    return font.isValid() && tagsFor(font).contains(hb_tag_from_string(tag, 4));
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
            if (primary.isEmpty() || (!style.family.empty() && !QFontDatabase::hasFamily(QString::fromStdString(style.family)))) return std::nullopt;
            QRawFont font = QRawFont::fromFont(textFont(style, img::TextContent::AntiAlias::Smooth, false));
            if (!font.isValid()) return std::nullopt;
            const hb_language_t language = hb_language_from_string(primary.constData(), -1);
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
                if (seen.insert(script).second) includeTags(out, tagsFor(font, script, language));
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
