#include "layercomps.h"

#include "document.h"
#include "geometry.h"

#include <algorithm>
#include <numeric>

namespace img {

bool CompAppearance::operator==(const CompAppearance& o) const
{
    // Le style se compare par objet : chaque modification d'un style en crée un nouveau
    return blend == o.blend && opacity == o.opacity && fillOpacity == o.fillOpacity && style == o.style;
}

const CompLayerState* LayerComp::state(uint64_t uid) const
{
    for (const CompLayerState& s : states)
        if (s.layer == uid) return &s;
    return nullptr;
}

const LayerComp* LayerComps::find(uint32_t id) const
{
    for (const LayerComp& c : list)
        if (c.id == id) return &c;
    return nullptr;
}

LayerComp* LayerComps::find(uint32_t id)
{
    for (LayerComp& c : list)
        if (c.id == id) return &c;
    return nullptr;
}

int LayerComps::indexOf(uint32_t id) const
{
    for (size_t k = 0; k < list.size(); ++k)
        if (list[k].id == id) return static_cast<int>(k);
    return -1;
}

std::optional<std::pair<int, int>> compPosition(const Layer& l)
{
    if (l.artboard) return std::pair{l.artboard->rect.x, l.artboard->rect.y};
    if (l.group || l.adjustment || l.filterLayer || l.fill) return std::nullopt;
    const Rect r = contentBounds(l);
    if (r.empty()) return std::nullopt;
    return std::pair{r.x, r.y};
}

std::vector<CompLayerState> captureStates(const Document& doc)
{
    std::vector<CompLayerState> states;
    for (const Layer& l : doc.layers())
        states.push_back({l.uid, l.visible, compPosition(l), CompAppearance{l.blend, l.opacity, l.fillOpacity, l.style}});
    return states;
}

namespace {

uint32_t nextCompId(const LayerComps& comps)
{
    uint32_t id = 1;
    for (const LayerComp& c : comps.list) id = std::max(id, c.id + 1);
    while (id == 0 || comps.find(id)) ++id;
    return id;
}

int indexOfUid(const Document& doc, uint64_t uid)
{
    for (int i = 0; i < doc.layerCount(); ++i)
        if (doc.layer(i).uid == uid) return i;
    return -1;
}

// Où l'application de la composition laisse un calque qu'elle ne connaît pas, depuis sa place du dernier état : le plan de
// travail qui le contient l'emporte avec lui
std::optional<std::pair<int, int>> carriedPosition(const Document& doc, const LayerComp& comp, const LayerComp& backup, uint64_t uid,
                                                   std::optional<std::pair<int, int>> kept)
{
    if (!kept) return kept;
    for (int up = doc.parentOf(indexOfUid(doc, uid)); up >= 0; up = doc.parentOf(up)) {
        const CompLayerState* to = comp.state(doc.layer(up).uid);
        const CompLayerState* from = backup.state(doc.layer(up).uid);
        if (to && from && to->position && from->position)
            return std::pair{kept->first + to->position->first - from->position->first, kept->second + to->position->second - from->position->second};
    }
    return kept;
}

// La disposition now est-elle encore ce que comp rétablit ?
bool matchesComp(const Document& doc, const LayerComp& comp, const std::vector<CompLayerState>& now)
{
    // Un calque retenu et supprimé depuis est une modification que le dernier état ne connaît pas
    if (missingLayers(doc, comp) > 0) return false;
    for (const CompLayerState& live : now) {
        const CompLayerState* saved = comp.state(live.layer);
        if (!saved) {
            // Ajouté après la capture : masqué par l'application, et sinon tel que le dernier état le retient
            const CompLayerState* kept = doc.comps.lastState ? doc.comps.lastState->state(live.layer) : nullptr;
            if (!kept || (comp.visibility && live.visible != false)) return false;
            if (comp.position && carriedPosition(doc, comp, *doc.comps.lastState, live.layer, kept->position) != live.position) return false;
            if (comp.appearance && kept->appearance && kept->appearance != live.appearance) return false;
            continue;
        }
        if (comp.visibility && saved->visible && saved->visible != live.visible) return false;
        if (comp.position && saved->position && saved->position != live.position) return false;
        if (comp.appearance && saved->appearance && saved->appearance != live.appearance) return false;
    }
    return true;
}

// now est-elle exactement ce que comp retient, calque pour calque, pour ce qu'elle rétablit ?
bool recordsLayout(const LayerComp& comp, const std::vector<CompLayerState>& now)
{
    return comp.states.size() == now.size() && std::ranges::all_of(now, [&](const CompLayerState& live) {
        const CompLayerState* saved = comp.state(live.layer);
        return saved && (!comp.visibility || !saved->visible || saved->visible == live.visible) && (!comp.position || !saved->position || saved->position == live.position) &&
               (!comp.appearance || !saved->appearance || saved->appearance == live.appearance);
    });
}

// comp rétablit-elle, pour chaque calque de states, toutes les propriétés demandées qu'ils retiennent ?
bool recordsAll(const LayerComp& comp, bool visibility, bool position, bool appearance, const std::vector<CompLayerState>& states)
{
    return std::ranges::all_of(states, [&](const CompLayerState& held) {
        const CompLayerState* own = comp.state(held.layer);
        return own && (!visibility || !held.visible || (comp.visibility && own->visible)) && (!position || !held.position || (comp.position && own->position)) &&
               (!appearance || !held.appearance || (comp.appearance && own->appearance));
    });
}

// Une copie marquée sans être appliquée vaut la composition source si elle retient la disposition et tout ce que source rétablit
bool standsInFor(const LayerComp* marked, const LayerComp& source, const std::vector<CompLayerState>& now)
{
    return marked && recordsLayout(*marked, now) && recordsAll(*marked, source.visibility, source.position, source.appearance, source.states);
}

// La disposition actuelle correspond-elle encore à la composition d'où elle vient ? (ce qu'elle rétablit)
bool matchesLastComp(const Document& doc, const std::vector<CompLayerState>& now)
{
    const LayerComp* marked = doc.comps.find(doc.comps.lastApplied);
    if (!doc.comps.layout) return marked && matchesComp(doc, *marked, now);
    const LayerComp* source = doc.comps.find(*doc.comps.layout);
    return source && (matchesComp(doc, *source, now) || standsInFor(marked, *source, now));
}

} // namespace

std::string nextLayerCompName(const Document& doc, const std::string& base)
{
    for (size_t n = 1;; ++n) {
        const std::string name = base + " " + std::to_string(n);
        if (std::none_of(doc.comps.list.begin(), doc.comps.list.end(), [&](const LayerComp& c) { return c.name == name; })) return name;
    }
}

uint32_t newLayerComp(Document& doc, std::string name, std::string comment, bool visibility, bool position, bool appearance)
{
    LayerComp c;
    c.id = nextCompId(doc.comps);
    c.name = std::move(name);
    c.comment = std::move(comment);
    c.visibility = visibility;
    c.position = position;
    c.appearance = appearance;
    c.states = captureStates(doc);
    doc.comps.list.push_back(std::move(c));
    doc.comps.lastApplied = doc.comps.list.back().id;
    doc.comps.layout.reset();
    return doc.comps.lastApplied;
}

void applyCompStates(Document& doc, const LayerComp& comp, bool all)
{
    const bool vis = all || comp.visibility, pos = all || comp.position, app = all || comp.appearance;
    // Les parents avant les enfants : un plan déplacé emporte ses calques, placés ensuite à leur position
    std::vector<int> order(static_cast<size_t>(doc.layerCount()));
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return doc.layer(a).depth < doc.layer(b).depth; });
    std::vector<uint64_t> uids;
    for (int i : order) uids.push_back(doc.layer(i).uid);
    for (uint64_t uid : uids) {
        const CompLayerState* st = comp.state(uid);
        const int i = indexOfUid(doc, uid);
        if (!st && vis && !all && i >= 0) doc.layer(i).visible = false; // ajouté après la capture (PhotoCraft #18786)
        if (!st || i < 0) continue;
        if (pos && st->position) {
            const auto now = compPosition(doc.layer(i));
            if (now && *now != *st->position) doc.moveLayerBy(i, st->position->first - now->first, st->position->second - now->second);
        }
        Layer& l = doc.layer(i);
        if (vis && st->visible) l.visible = *st->visible;
        if (app && st->appearance) {
            l.blend = st->appearance->blend;
            l.opacity = st->appearance->opacity;
            l.fillOpacity = st->appearance->fillOpacity;
            l.style = st->appearance->style;
        }
    }
}

bool applyLayerComp(Document& doc, uint32_t id)
{
    const LayerComp* found = doc.comps.find(id);
    if (!found) return false;
    const LayerComp comp = *found;
    // Le dernier état du document : la disposition d'avant, sauf si elle est encore celle de la composition
    // appliquée en dernier (on passe d'une composition à l'autre sans rien changer) ; pris au moins une fois
    std::vector<CompLayerState> states = captureStates(doc);
    if (!doc.comps.lastState || (states != doc.comps.left && !matchesLastComp(doc, states))) {
        LayerComp last;
        last.id = 0;
        last.name = "Last Document State";
        last.states = std::move(states);
        doc.comps.lastState = std::move(last);
    }
    applyCompStates(doc, comp, false);
    doc.comps.lastApplied = id;
    doc.comps.layout.reset();
    doc.comps.left = captureStates(doc);
    return true;
}

bool stepLayerComp(Document& doc, int delta)
{
    const int n = static_cast<int>(doc.comps.list.size());
    if (n == 0) return false;
    const int cur = doc.comps.indexOf(doc.comps.lastApplied);
    const int next = cur >= 0 ? ((cur + delta) % n + n) % n : (delta > 0 ? 0 : n - 1);
    return applyLayerComp(doc, doc.comps.list[static_cast<size_t>(next)].id);
}

bool restoreLastDocumentState(Document& doc)
{
    if (!doc.comps.lastState) return false;
    const LayerComp last = *doc.comps.lastState;
    applyCompStates(doc, last, true);
    doc.comps.lastApplied = 0;
    doc.comps.layout.reset();
    doc.comps.left.clear();
    return true;
}

bool updateLayerComp(Document& doc, uint32_t id, int what)
{
    LayerComp* c = doc.comps.find(id);
    if (!c) return false;
    const std::vector<CompLayerState> now = captureStates(doc);
    // Sans composition d'où viendraient les calques, celle qui a la marque en tient lieu dès qu'elle retient toute la disposition
    const auto settle = [&] {
        LayerComps& all = doc.comps;
        if (all.layout && !all.find(*all.layout) && all.lastApplied == id && recordsLayout(*c, now) && recordsAll(*c, true, true, true, now)) all.layout.reset();
    };
    if (what == 0) {
        c->states = now;
        settle();
        return true;
    }
    // Une seule propriété : rafraîchie sur tous les calques, les autres gardées comme retenues
    // Un calque qu'elle ne connaissait pas y entre masqué, comme l'application le masque, si elle retient la visibilité
    const std::optional<bool> hidden = c->visibility ? std::optional(false) : std::nullopt;
    std::vector<CompLayerState> states;
    for (const CompLayerState& n : now) {
        CompLayerState st = c->state(n.layer) ? *c->state(n.layer) : CompLayerState{n.layer, hidden, std::nullopt, std::nullopt};
        if (what == 1) st.visible = n.visible;
        else if (what == 2) st.position = n.position;
        else st.appearance = n.appearance;
        states.push_back(std::move(st));
    }
    c->states = std::move(states);
    settle();
    return true;
}

bool deleteLayerComp(Document& doc, uint32_t id)
{
    const int k = doc.comps.indexOf(id);
    if (k < 0) return false;
    LayerComps& comps = doc.comps;
    if (comps.layout == id) {
        // Une copie inchangée, qui a la marque, retient encore cette disposition ; sinon plus aucune
        const LayerComp &gone = comps.list[static_cast<size_t>(k)], *marked = comps.find(comps.lastApplied);
        const bool same = marked && gone.visibility == marked->visibility && gone.position == marked->position && gone.appearance == marked->appearance &&
                          recordsLayout(gone, marked->states) && recordsLayout(*marked, gone.states);
        comps.layout = same ? std::nullopt : std::optional(0u);
    }
    comps.list.erase(comps.list.begin() + k);
    // La copie supprimée rend la marque à la composition d'où viennent les calques
    if (comps.lastApplied == id) {
        comps.lastApplied = comps.layout && comps.find(*comps.layout) ? *comps.layout : 0;
        comps.layout.reset();
    }
    return true;
}

uint32_t duplicateLayerComp(Document& doc, uint32_t id, const std::string& copySuffix)
{
    const int k = doc.comps.indexOf(id);
    if (k < 0) return 0;
    LayerComp c = doc.comps.list[static_cast<size_t>(k)];
    c.id = nextCompId(doc.comps);
    // La copie d'une copie prend un numéro, s'il est libre ; elle devient la composition appliquée (PhotoCraft #30506)
    const std::string numbered = c.name + " 2";
    if (!copySuffix.empty() && c.name.ends_with(copySuffix) && std::ranges::none_of(doc.comps.list, [&](const LayerComp& o) { return o.name == numbered; })) c.name = numbered;
    else c.name += copySuffix;
    // Marquée sans être appliquée : on garde d'où viennent les calques, sinon la prochaine application prendrait leur disposition
    // pour une modification, ou raterait celle que la copie ne retient pas
    if (!doc.comps.layout) doc.comps.layout = doc.comps.lastApplied;
    if (!doc.comps.find(*doc.comps.layout)) doc.comps.layout = 0;
    doc.comps.lastApplied = c.id;
    doc.comps.list.insert(doc.comps.list.begin() + k + 1, std::move(c));
    return doc.comps.list[static_cast<size_t>(k) + 1].id;
}

uint32_t markedForFile(const Document& doc)
{
    const LayerComps& comps = doc.comps;
    if (!comps.layout) return comps.lastApplied;
    const LayerComp *source = comps.find(*comps.layout), *marked = comps.find(comps.lastApplied);
    if (!source) return 0;
    if (!marked) return source->id;
    if (marked->visibility == source->visibility && marked->position == source->position && marked->appearance == source->appearance && marked->states == source->states)
        return marked->id;
    const std::vector<CompLayerState> now = captureStates(doc);
    return !recordsLayout(*source, now) && standsInFor(marked, *source, now) ? marked->id : source->id;
}

int missingLayers(const Document& doc, const LayerComp& comp)
{
    int n = 0;
    for (const CompLayerState& s : comp.states) n += indexOfUid(doc, s.layer) < 0;
    return n;
}

bool clearCompWarnings(Document& doc, uint32_t id)
{
    bool changed = false;
    for (LayerComp& c : doc.comps.list) {
        if (id != 0 && c.id != id) continue;
        const size_t before = c.states.size();
        std::erase_if(c.states, [&](const CompLayerState& s) { return indexOfUid(doc, s.layer) < 0; });
        changed = changed || c.states.size() != before;
    }
    return changed;
}

namespace {

std::string sanitize(const std::string& text, bool spaceToDash)
{
    std::string out = text;
    for (char& c : out) {
        if (c == ' ' && spaceToDash) c = '-';
        else if (std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos || static_cast<unsigned char>(c) < 32) c = '_';
    }
    return out;
}

// Le début de text qui tient en max octets, sans couper un caractère, sans espaces à la fin
std::string clipBytes(const std::string& text, size_t max)
{
    if (text.size() <= max) return text;
    size_t n = max;
    while (n > 0 && (static_cast<unsigned char>(text[n]) & 0xC0) == 0x80) --n;
    std::string out = text.substr(0, n);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

} // namespace

std::string compFileName(const std::string& prefix, int index, const std::string& name, const std::string& comment, const std::string& ext,
                         bool spaceToDash)
{
    constexpr size_t kMax = 255;
    std::string idx;
    if (index >= 0) {
        idx = std::to_string(index);
        idx = "_" + std::string(idx.size() < 4 ? 4 - idx.size() : 0, '0') + idx;
    }
    std::string p = sanitize(prefix, spaceToDash), n = sanitize(name, spaceToDash);
    std::string c = comment.find_first_not_of(" \t\r\n") == std::string::npos ? std::string() : sanitize(comment, spaceToDash);
    const auto total = [&] { return p.size() + idx.size() + 1 + n.size() + (c.empty() ? 0 : 1 + c.size()) + 1 + ext.size(); };
    if (total() > kMax && !c.empty()) {
        const size_t over = total() - kMax;
        c = over >= c.size() ? std::string() : clipBytes(c, c.size() - over);
    }
    if (total() > kMax) {
        const size_t over = total() - kMax;
        n = over >= n.size() ? std::string() : clipBytes(n, n.size() - over);
    }
    if (total() > kMax) {
        const size_t over = total() - kMax;
        p = over >= p.size() ? std::string() : clipBytes(p, p.size() - over);
    }
    return p + idx + "_" + n + (c.empty() ? std::string() : "_" + c) + "." + ext;
}

} // namespace img
