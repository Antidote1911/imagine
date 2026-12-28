#include "video.h"

#include "colormode.h"
#include "document.h"
#include "geometry.h"
#include "nativepixels.h"
#include "translate.h"

#include <ranges>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <unordered_set>

namespace img {

Timeline Timeline::make(int duration, float fps)
{
    Timeline t;
    t.duration = std::max(1, duration);
    t.fps = fps;
    t.workEnd = t.duration;
    t.clamp();
    return t;
}

void Timeline::clamp()
{
    duration = std::max(1, duration);
    if (!std::isfinite(fps) || fps <= 0) fps = 30.f;
    current = std::clamp(current, 0, duration - 1);
    workStart = std::clamp(workStart, 0, duration - 1);
    workEnd = std::clamp(workEnd, workStart + 1, duration);
}

void Timeline::step(int delta)
{
    current = static_cast<int>(std::clamp<int64_t>(static_cast<int64_t>(current) + delta, 0, std::max(1, duration) - 1));
}

double Timeline::time() const { return current / static_cast<double>(std::max(fps, 1e-3f)); }

bool isVideo(const Layer& l) { return l.video && !l.video->frames.empty() && l.hasPixels() && !l.smart && !l.text; }

bool beforeClip(const Document& doc, const Layer& l) { return isVideo(l) && !l.video->frameAt(doc.timeline); }

std::string beforeClipRefusal() { return translate("core", "Le plan du calque vidéo n'a pas commencé à la tête de lecture."); }
std::string videoPaintRefusal(const Document& doc, const Layer& l)
{
    if (beforeClip(doc, l)) return beforeClipRefusal();
    if (isVideo(l) && !l.video->showsFrames()) return translate("core", "La vidéo modifiée de ce calque est masquée. Affichez-la pour la retoucher.");
    return {};
}

bool sameFrame(const Plane& a, const Plane& b)
{
    if (a.x == b.x && a.y == b.y && a.pixels.sameTiles(b.pixels)) return true;
    const TileBuffer::Map &ta = a.pixels.tiles(), &tb = b.pixels.tiles();
    if ((a.x - b.x) % kTile == 0 && (a.y - b.y) % kTile == 0) { // mêmes carreaux : comparer tuile à tuile
        const int dx = (a.x - b.x) / kTile, dy = (a.y - b.y) / kTile;
        const std::shared_ptr<const Tile> none = std::make_shared<Tile>();
        const auto zero = [](const Tile& t) {
            const auto none = [](uint8_t v) { return v == 0; };
            return std::all_of(t.px.begin(), t.px.end(), none) && (!t.native || std::all_of(t.native->px.begin(), t.native->px.end(), none));
        };
        const auto same = [&](const Tile& s, const Tile& t) {
            if (&s == &t) return true;
            if (s.nativeProxy || t.nativeProxy) return false; // peinte, valeurs exactes pas encore refaites
            if (s.px != t.px) return false;
            if (!s.native || !t.native) return (!s.native && !t.native) || (zero(s) && zero(t));
            return s.native == t.native || (s.native->format == t.native->format && s.native->px == t.native->px);
        };
        for (const auto& [key, t] : ta) {
            const auto o = openTile(t);
            const auto it = tb.find(tileKey(tileKeyX(key) + dx, tileKeyY(key) + dy));
            if (!same(*o, it == tb.end() ? *none : *openTile(it->second))) return false;
        }
        for (const auto& [key, t] : tb)
            if (!ta.contains(tileKey(tileKeyX(key) - dx, tileKeyY(key) - dy)) && !same(*openTile(t), *none)) return false;
        return true;
    }
    const Rect ra = a.bounds(), rb = b.bounds(), r = ra.united(rb);
    for (const Plane* p : {&a, &b}) // une valeur exacte ne se compare qu'à carreaux égaux
        for (const auto& [key, t] : p->pixels.tiles())
            if (t->native) return false;
    std::vector<uint8_t> u(static_cast<size_t>(r.w) * 4), v(u.size());
    for (int y = r.y; y < r.bottom(); ++y) {
        a.pixels.readRect(Rect{r.x, y, r.w, 1}.translated(-a.x, -a.y), u.data(), static_cast<std::ptrdiff_t>(u.size()));
        b.pixels.readRect(Rect{r.x, y, r.w, 1}.translated(-b.x, -b.y), v.data(), static_cast<std::ptrdiff_t>(v.size()));
        if (u != v) return false;
    }
    return true;
}

namespace {

// L'image montrée : la dernière, une fois le plan fini ; rien avant son début
std::optional<size_t> playhead(const Document& doc, const VideoData& v, size_t frames)
{
    const auto at = v.frameAt(doc.timeline);
    if (!at || !frames) return std::nullopt;
    return std::min(static_cast<size_t>(std::max(0, *at)), frames - 1);
}

VideoFrame blankFrame() { return std::make_shared<const Plane>(); }

std::string frameLimit() { return arg(translate("core", "Un calque vidéo est limité à %1 images."), std::to_string(kMaxTimelineFrames)); }

// La durée ne diminue jamais ; une zone de travail qui allait jusqu'à la fin la suit, une zone resserrée reste
void growDuration(Timeline& t, int frames)
{
    const int old = t.duration;
    t.duration = std::max({t.duration, frames, 1});
    if (t.workEnd >= old) t.workEnd = t.duration;
    t.clamp();
}

// Place pour un plan de frames images à partir de start. Refusé au-delà de la limite du montage, sauf si la fin du plan ne
// recule pas : un plan enregistré déjà trop loin se raccourcit (wasEnd : sa fin d'avant, 0 pour un nouveau)
std::string makeRoom(Timeline& t, int start, int frames, int64_t wasEnd)
{
    const int64_t end = static_cast<int64_t>(start) + frames;
    if (end > wasEnd && end > std::max(kMaxTimelineFrames, t.duration))
        return arg(arg(translate("core", "Le plan finirait à l'image %1, et un montage est limité à %2 images."), std::to_string(end)), std::to_string(kMaxTimelineFrames));
    growDuration(t, static_cast<int>(std::min<int64_t>(end, std::max(kMaxTimelineFrames, t.duration))));
    return {};
}

// Retouche du calque vidéo actif, puis affichage de son image. edit reçoit celle du plan à la tête de lecture, rien avant son début
// seek, s'il est rempli par edit : l'image où aller avant de l'afficher, pour que le trait suivant la peigne (PhotoCraft #30673)
std::string editVideo(Document& doc, const std::function<std::string(VideoData&, std::optional<size_t>)>& edit, const std::optional<int>* seek = nullptr)
{
    Layer* l = doc.activeLayer();
    if (!l || !isVideo(*l)) return translate("core", "Sélectionnez un calque vidéo.");
    storeVideo(doc);
    VideoData v = *l->video;
    const int64_t wasEnd = static_cast<int64_t>(v.start) + v.count();
    if (std::string error = edit(v, playhead(doc, v, v.frames.size())); !error.empty()) return error;
    if (doc.timeline) {
        if (std::string error = makeRoom(*doc.timeline, v.start, v.count(), wasEnd); !error.empty()) return error;
        if (seek && *seek) doc.timeline->current = std::min(v.start + **seek, doc.timeline->duration - 1);
    }
    l->video = std::make_shared<const VideoData>(std::move(v));
    syncVideo(doc);
    return {};
}

std::string nextName(const Document& doc, const std::string& base)
{
    std::unordered_set<std::string> names;
    for (const Layer& l : doc.layers()) names.insert(l.name);
    for (size_t n = 1;; ++n)
        if (std::string name = base + " " + std::to_string(n); !names.contains(name)) return name;
}

// Au-dessus du groupe actif, à son niveau. Un plan de travail reçoit le calque (PhotoCraft #31253, #30671).
void place(Document& doc, const std::string& name, VideoData v)
{
    const Layer* active = doc.activeLayer();
    int at;
    if (active && active->group && (active->locks || !active->artboard)) {
        Layer l;
        l.name = name;
        doc.insertLayers({std::move(l)});
        at = doc.active();
    } else at = doc.addLayer(name);
    Layer& l = doc.layer(at);
    static_cast<Plane&>(l) = *v.frames.front();
    l.video = std::make_shared<const VideoData>(std::move(v));
    syncVideo(doc);
}

} // namespace

void syncVideo(Document& doc)
{
    for (int i = 0; i < doc.layerCount(); ++i) {
        if (!isVideo(doc.layers()[static_cast<size_t>(i)])) continue;
        Layer& l = doc.layer(i);
        const std::vector<VideoFrame>& shown = l.video->shown();
        if (shown.empty()) continue;
        const auto at = playhead(doc, *l.video, shown.size());
        static_cast<Plane&>(l) = at ? *shown[*at] : Plane();
        doc.tagged(l);
    }
}

void storeVideo(Document& doc)
{
    for (int i = 0; i < doc.layerCount(); ++i) {
        const Layer& l = doc.layers()[static_cast<size_t>(i)];
        if (!isVideo(l) || !l.video->showsFrames()) continue; // le métrage montré n'est pas une retouche, ni un calque vide masqué
        const auto at = playhead(doc, *l.video, l.video->frames.size());
        if (!at || sameFrame(l, *l.video->frames[*at])) continue;
        VideoData v = *l.video;
        v.frames[*at] = std::make_shared<const Plane>(static_cast<const Plane&>(l));
        doc.layer(i).video = std::make_shared<const VideoData>(std::move(v));
    }
}

namespace {

void mapFrames(Layer& l, const std::function<void(Plane&)>& change, std::unordered_map<const Plane*, VideoFrame>& done)
{
    if (!l.video) return;
    VideoData v = *l.video;
    const auto apply = [&](std::vector<VideoFrame>& frames) {
        for (VideoFrame& f : frames) {
            if (!f) continue;
            VideoFrame& to = done[f.get()];
            if (!to) {
                auto p = std::make_shared<Plane>(*f);
                change(*p);
                to = std::move(p);
            }
            f = to;
        }
    };
    apply(v.frames);
    if (v.originals) apply(*v.originals);
    l.video = std::make_shared<const VideoData>(std::move(v));
}

} // namespace

void mapVideoFrames(std::vector<Layer>& layers, const DocumentColor& color, const std::function<void(Plane&)>& change)
{
    if (std::none_of(layers.begin(), layers.end(), [](const Layer& l) { return l.video != nullptr; })) return;
    const auto host = color.format.plainRgb8() ? nullptr : std::make_shared<const DocumentColor>(color);
    std::unordered_map<const Plane*, VideoFrame> done; // les pointeurs restent valides : layers garde ses vidéos d'avant
    std::vector<std::shared_ptr<const VideoData>> before;
    for (const Layer& l : layers) before.push_back(l.video);
    for (Layer& l : layers)
        mapFrames(l, [&](Plane& p) {
            p.pixels.setColor(host);
            change(p);
        }, done);
}

void mapVideoFrames(Layer& layer, const std::function<void(Plane&)>& change)
{
    std::unordered_map<const Plane*, VideoFrame> done;
    const auto before = layer.video;
    mapFrames(layer, change, done);
}

std::vector<TimelineTrack> timelineTracks(const Document& doc)
{
    std::vector<TimelineTrack> out;
    if (!doc.timeline) return out;
    const int duration = std::max(1, doc.timeline->duration);
    for (int i = doc.layerCount() - 1; i >= 0; --i) {
        const Layer& l = doc.layer(i);
        if (l.group || l.background) continue;
        // Un montage raccourci peut finir avant le début d'un plan
        const int start = l.video ? l.video->start : 0;
        out.push_back({l.name, i, start, l.video ? std::clamp(l.video->count(), 1, std::max(1, duration - start)) : duration});
    }
    return out;
}

// ---------------------------------------------------------------- montage

namespace {

// PhotoCraft timeline_cmds::with_timeline : range les retouches, change la tête ou les réglages, montre l'image
bool withTimeline(Document& doc, const std::function<void(Timeline&)>& change)
{
    if (!doc.timeline) return false;
    storeVideo(doc);
    change(*doc.timeline);
    doc.timeline->clamp();
    syncVideo(doc);
    return true;
}

} // namespace

bool createTimeline(Document& doc, int duration, float fps)
{
    // Une piste par calque : rien à monter dans les modes sans calques (PhotoCraft #32230)
    if (doc.color.format.mode == ColorMode::Indexed || doc.color.format.mode == ColorMode::Bitmap) return false;
    if (doc.timeline || duration < 1 || duration > kMaxTimelineFrames || !validFps(fps)) return false;
    storeVideo(doc);
    doc.timeline = Timeline::make(duration, fps);
    syncVideo(doc);
    return true;
}

bool deleteTimeline(Document& doc)
{
    if (!doc.timeline) return false;
    storeVideo(doc);
    doc.timeline.reset();
    syncVideo(doc);
    return true;
}

bool setTimelineFrame(Document& doc, int frame)
{
    return withTimeline(doc, [&](Timeline& t) { t.current = std::max(0, frame); });
}

bool stepTimeline(Document& doc, int delta)
{
    return withTimeline(doc, [&](Timeline& t) { t.step(delta); });
}

bool setTimelineProps(Document& doc, const TimelineProps& p)
{
    if ((p.fps && !validFps(*p.fps)) || (p.duration && (*p.duration < 1 || *p.duration > kMaxTimelineFrames))) return false;
    if (!doc.timeline) return false;
    const float fps = p.fps ? static_cast<float>(*p.fps) : doc.timeline->fps;
    if (p.fps && !p.duration && !p.workStart && !p.workEnd && fps == doc.timeline->fps) return true; // la même cadence ne touche à rien
    // Sans calque vidéo, une nouvelle cadence garde la durée en secondes et change le nombre d'images ; les images d'une
    // vidéo, elles, restent (PhotoCraft #32231)
    std::optional<int> duration = p.duration;
    if (!duration && fps != doc.timeline->fps && validFps(doc.timeline->fps) && std::none_of(doc.layers().begin(), doc.layers().end(), isVideo))
        duration = static_cast<int>(std::clamp(std::round(double{fps} * doc.timeline->duration / doc.timeline->fps), 1.0, double{kMaxTimelineFrames}));
    return withTimeline(doc, [&](Timeline& t) {
        t.fps = fps;
        if (duration && !p.duration) { // une zone de travail resserrée reste où elle est
            if (t.workStart == 0 && t.workEnd >= t.duration) t.workEnd = *duration;
            t.duration = *duration;
        }
        if (p.duration) {
            const int old = t.duration;
            t.duration = *p.duration;
            if (t.workEnd >= old) t.workEnd = t.duration; // elle allait jusqu'à la fin : elle la suit
        }
        if (p.workStart) t.workStart = *p.workStart;
        if (p.workEnd) t.workEnd = *p.workEnd;
    });
}

// ---------------------------------------------------------------- calques vidéo

std::string videoCommand(Document& doc, VideoCommand command)
{
    std::optional<int> seek;
    return editVideo(doc, [&](VideoData& v, std::optional<size_t> at) -> std::string {
        if (!at && command != VideoCommand::RestoreAll && command != VideoCommand::ShowAltered) return beforeClipRefusal();
        const size_t cur = at.value_or(0);
        const auto room = [&] {
            const size_t n = std::max(v.frames.size(), v.originals ? v.originals->size() : 0);
            return n < static_cast<size_t>(kMaxTimelineFrames);
        };
        const auto original = [&](size_t i) { return v.originals && i < v.originals->size() ? (*v.originals)[i] : blankFrame(); };
        const auto insert = [](std::vector<VideoFrame>& list, size_t at, VideoFrame f) {
            list.insert(list.begin() + static_cast<std::ptrdiff_t>(std::min(at, list.size())), std::move(f));
        };
        switch (command) {
        case VideoCommand::InsertBlank: {
            if (!room()) return frameLimit();
            insert(v.frames, cur + 1, blankFrame());
            if (v.originals) insert(*v.originals, cur + 1, blankFrame());
            seek = static_cast<int>(cur) + 1;
            break;
        }
        case VideoCommand::Duplicate: {
            if (!room()) return frameLimit();
            if (v.originals) insert(*v.originals, cur + 1, original(cur));
            insert(v.frames, cur + 1, VideoFrame(v.frames[cur]));
            seek = static_cast<int>(cur) + 1;
            break;
        }
        case VideoCommand::Delete:
            if (v.frames.size() < 2) break;
            v.frames.erase(v.frames.begin() + static_cast<std::ptrdiff_t>(cur));
            if (v.originals && cur < v.originals->size()) v.originals->erase(v.originals->begin() + static_cast<std::ptrdiff_t>(cur));
            break;
        case VideoCommand::Restore:
            v.frames[cur] = original(cur);
            break;
        case VideoCommand::RestoreAll: {
            const VideoFrame blank = blankFrame();
            for (size_t i = 0; i < v.frames.size(); ++i) v.frames[i] = v.originals && i < v.originals->size() ? (*v.originals)[i] : blank;
            break;
        }
        case VideoCommand::ShowAltered: v.showAltered = !v.showAltered; break;
        }
        return {};
    }, &seek);
}

// Ce que la commande a à faire (PhotoCraft #30678). Une image gommée jusqu'au bout compte comme vide
bool canVideoCommand(const Document& doc, VideoCommand command)
{
    const Layer* l = doc.activeLayer();
    if (!l || !isVideo(*l) || doc.selectedLayers().size() > 1) return false;
    const VideoData& v = *l->video;
    const bool footage = !v.path.empty();
    const auto at = playhead(doc, v, v.frames.size());
    // Les pixels du calque sont l'image montrée, avec la retouche pas encore rangée
    const bool own = at && v.showsFrames();
    const auto blank = [](const Plane& p) { return p.pixels.tiles().empty() || contentBounds(p).empty(); };
    const auto painted = [&](size_t i) {
        const Plane& frame = own && i == *at ? static_cast<const Plane&>(*l) : *v.frames[i];
        if (!v.originals) return footage || !blank(frame);
        if (i >= v.originals->size()) return !blank(frame);
        const Plane& original = *(*v.originals)[i];
        return &frame != &original && !sameFrame(frame, original);
    };
    switch (command) {
    case VideoCommand::InsertBlank:
    case VideoCommand::Delete: return !footage; // les images d'un métrage sont celles de son fichier
    case VideoCommand::Duplicate: return !footage && at && painted(*at);
    case VideoCommand::Restore: return at && painted(*at);
    case VideoCommand::RestoreAll:
        for (size_t i = 0; i < v.frames.size(); ++i)
            if ((!i || (own && (i == *at || i - 1 == *at)) || v.originals || v.frames[i] != v.frames[i - 1]) && painted(i)) return true;
        return false;
    case VideoCommand::ShowAltered: return true;
    }
    return false;
}

std::string addBlankVideoLayer(Document& doc, const std::string& baseName)
{
    const int n = doc.timeline ? std::max(1, doc.timeline->duration) : 1;
    if (n > kMaxTimelineFrames) return frameLimit();
    storeVideo(doc);
    if (!doc.timeline) doc.timeline = Timeline::make(1, doc.width() == 1920 && doc.height() == 1080 ? 29.97f : 30.f); // PhotoCraft #30668
    VideoData v;
    v.frames.assign(static_cast<size_t>(n), blankFrame());
    v.fps = doc.timeline->fps;
    place(doc, nextName(doc, baseName), std::move(v));
    return {};
}

bool rasterizeVideo(Document& doc)
{
    Layer* l = doc.activeLayer();
    if (!l || !isVideo(*l) || beforeClip(doc, *l)) return false;
    l->video.reset(); // ses pixels sont déjà l'image affichée
    return true;
}

std::string addVideoLayer(Document& doc, const Footage& footage, const std::string& path, const std::string& baseName)
{
    if (footage.frames.empty()) return translate("core", "Le métrage n'a aucune image.");
    const int n = static_cast<int>(footage.frames.size());
    storeVideo(doc);
    VideoData v;
    v.fps = footage.fps.value_or(30.f);
    v.frames = footage.frames;
    v.originals = footage.frames;
    v.path = path;
    if (doc.timeline) { // le plan commence à la tête de lecture
        v.start = doc.timeline->current;
        if (std::string error = makeRoom(*doc.timeline, v.start, n, 0); !error.empty()) return error;
    } else doc.timeline = Timeline::make(n, v.fps);
    place(doc, nextName(doc, baseName), std::move(v));
    return {};
}

std::string replaceFootage(Document& doc, const Footage& footage, const std::string& path)
{
    if (footage.frames.empty()) return translate("core", "Le métrage n'a aucune image.");
    return editVideo(doc, [&](VideoData& v, std::optional<size_t>) {
        v.frames = footage.frames;
        v.originals = footage.frames;
        v.path = path;
        if (footage.fps) v.fps = *footage.fps; // celle du nouveau fichier (PhotoCraft #31785)
        return std::string{};
    });
}

std::string interpretFootage(Document& doc, double fps)
{
    if (!validFps(fps)) return translate("core", "La cadence doit être supérieure à 0 et d'au plus 1000 images par seconde.");
    return editVideo(doc, [&](VideoData& v, std::optional<size_t>) {
        v.fps = static_cast<float>(fps);
        return std::string{};
    });
}

std::string reloadFrame(Document& doc, const Footage& footage)
{
    if (const Layer* l = doc.activeLayer(); l && isVideo(*l) && l->video->path.empty())
        return translate("core", "Ce calque n'a pas de fichier à recharger.");
    return editVideo(doc, [&](VideoData& v, std::optional<size_t> cur) -> std::string {
        if (!cur) return beforeClipRefusal();
        const size_t at = *cur;
        if (at >= footage.frames.size())
            return arg(arg(translate("core", "Le métrage n'a plus que %1 images : il n'a pas d'image %2 à recharger."), std::to_string(footage.frames.size())),
                       std::to_string(at + 1));
        // Un calque enregistré sans son métrage : rien ne dit si l'image montrée est peinte, elle reste
        const bool legacy = !v.originals;
        if (legacy) {
            const VideoFrame blank = blankFrame();
            v.originals.emplace();
            for (size_t i = 0; i < v.frames.size(); ++i) v.originals->push_back(i < footage.frames.size() ? footage.frames[i] : blank);
        }
        const VideoFrame& fresh = footage.frames[at];
        const bool unpainted = !legacy && (at >= v.originals->size() || sameFrame(*v.frames[at], *(*v.originals)[at]));
        if (at < v.originals->size()) (*v.originals)[at] = fresh;
        if (unpainted) v.frames[at] = fresh;
        return {};
    });
}

std::optional<float> fpsFromDelays(const std::vector<int>& delays)
{
    std::unordered_map<int, int> counts;
    std::vector<int> order;
    for (int d : delays) {
        d = d < 20 ? 100 : d;
        if (counts[d]++ == 0) order.push_back(d);
    }
    int best = 0, n = 0;
    for (const int d : order)
        if (counts[d] > n) best = d, n = counts[d];
    if (!n) return std::nullopt;
    return 1000.f / static_cast<float>(best);
}

} // namespace img
