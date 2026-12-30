// Montage et calques vidéo (Fenêtre › Montage, Calque › Calques vidéo) : modèle et commandes, d'après PhotoCraft
// (doc/src/video.rs, cmd/timeline_cmds.rs, cmd/video_cmds.rs).
//
// Un document peut avoir un montage : une durée et une tête de lecture, comptées en images. Un calque vidéo est un calque
// de pixels qui porte une pile d'images ; ses pixels montrent celle de la tête de lecture. Une retouche change ces pixels
// comme ceux d'un autre calque : store() les range dans leur image avant que la tête bouge, sync() montre la suivante.
#pragma once

#include "layer.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace img {

class Document;
struct DocumentColor;

inline constexpr int kMaxTimelineFrames = 1'000'000;
inline constexpr float kMaxTimelineFps = 1000.f;
inline bool validFps(double fps) { return static_cast<float>(fps) > 0 && fps <= kMaxTimelineFps; } // faux pour NaN, et pour ce qu'un float rend nul

struct Timeline {
    float fps = 30.f;
    int duration = 1;  // en images, au moins une
    int current = 0;   // tête de lecture
    int workStart = 0; // zone de travail : première image comprise, dernière exclue
    int workEnd = 1;

    static Timeline make(int duration, float fps);
    void clamp();
    void step(int delta);
    double time() const; // de la tête de lecture, en secondes
    bool operator==(const Timeline&) const = default;
};

// Une image d'un calque vidéo, partagée tant qu'elle ne change pas (entre les images affichées, celles d'origine et
// l'historique). Sa position compte dans le document, comme celle du calque.
using VideoFrame = std::shared_ptr<const Plane>;

struct VideoData {
    std::vector<VideoFrame> frames;                 // retouchées, au moins une
    std::optional<std::vector<VideoFrame>> originals; // métrage tel qu'il a été lu ; absent d'un calque vide
    std::string path;                               // fichier ou dossier du métrage ; vide : calque vidéo vide
    float fps = 30.f;
    bool showAltered = true; // Afficher la vidéo altérée ; sinon, le métrage
    int start = 0;           // image du montage où le plan commence ; avant elle, le calque ne montre rien

    int count() const { return static_cast<int>(frames.size()); }
    // Le calque montre-t-il ses images retouchées ? Un métrage gardé sans ses images d'origine les montre toujours
    bool showsFrames() const { return showAltered || (!originals && !path.empty()); }
    // Vidéo altérée masquée, un calque vide n'a rien à montrer : une image vide (PhotoCraft #30675)
    const std::vector<VideoFrame>& shown() const
    {
        static const std::vector<VideoFrame> nothing{std::make_shared<const Plane>()};
        return showsFrames() ? frames : originals ? *originals : nothing;
    }
    // L'image du plan à la tête de lecture, qui peut dépasser la dernière ; rien avant le début du plan
    std::optional<int> frameAt(const std::optional<Timeline>& t) const { return !t ? std::optional(0) : t->current < start ? std::nullopt : std::optional(t->current - start); }
};

// Le calque montre-t-il une vidéo ? (un calque vidéo devenu objet dynamique ou texte n'en est plus un)
bool isVideo(const Layer& l);
bool beforeClip(const Document& doc, const Layer& l); // calque vidéo dont le plan commence après la tête de lecture
std::string beforeClipRefusal();
// Pourquoi l'image montrée ne se retouche pas : avant le début du plan, ou vidéo altérée masquée (la retouche se perdrait) ; vide sinon
std::string videoPaintRefusal(const Document& doc, const Layer& l);
bool sameFrame(const Plane& a, const Plane& b); // mêmes pixels au même endroit

void syncVideo(Document& doc);  // les calques vidéo montrent leur image à la tête de lecture
void storeVideo(Document& doc); // leurs pixels retournent dans cette image (sauf si c'est le métrage qui est montré)

// Toutes les images de chaque calque vidéo de layers (retouchées et d'origine) passent par change, une seule fois
// chacune ; ce sont celles d'un document aux couleurs de color
void mapVideoFrames(std::vector<Layer>& layers, const DocumentColor& color, const std::function<void(Plane&)>& change);
void mapVideoFrames(Layer& layer, const std::function<void(Plane&)>& change);

// Pistes du panneau Montage : les calques sauf les groupes et l'arrière-plan, du haut vers le bas
struct TimelineTrack {
    std::string name;
    int layer = -1;
    int start = 0, length = 0; // plan de la piste, en images
};
std::vector<TimelineTrack> timelineTracks(const Document& doc);

// ---- Montage : aucune de ces commandes ne fait d'étape d'historique dans PhotoCraft
// Un nouveau montage dure 5 secondes (PhotoCraft #32228)
bool createTimeline(Document& doc, int duration = 150, float fps = 30.f); // faux : valeurs refusées, ou déjà un montage
bool deleteTimeline(Document& doc);
bool setTimelineFrame(Document& doc, int frame);
bool stepTimeline(Document& doc, int delta);
struct TimelineProps {
    std::optional<double> fps;
    std::optional<int> duration, workStart, workEnd;
};
bool setTimelineProps(Document& doc, const TimelineProps& props);

// ---- Calques vidéo : chaque commande rend un message d'erreur, vide si elle a réussi
enum class VideoCommand { InsertBlank, Duplicate, Delete, Restore, RestoreAll, ShowAltered };
std::string videoCommand(Document& doc, VideoCommand command); // sur le calque actif
// Cette commande peut-elle agir sur le seul calque choisi ? Dupliquer et Restaurer l'image demandent qu'elle soit retouchée, Restaurer
// toutes les images qu'une le soit (PhotoCraft #30678)
bool canVideoCommand(const Document& doc, VideoCommand command);
std::string addBlankVideoLayer(Document& doc, const std::string& baseName);
bool rasterizeVideo(Document& doc); // garde l'image affichée du calque actif

struct Footage {
    std::vector<VideoFrame> frames; // au format du document
    std::optional<float> fps;       // celle d'un GIF ou d'un WebP animé seul
    std::vector<std::string> warnings;
    bool still = false;             // un seul fichier d'image fixe
};
std::string addVideoLayer(Document& doc, const Footage& footage, const std::string& path, const std::string& baseName);
std::string replaceFootage(Document& doc, const Footage& footage, const std::string& path);
std::string interpretFootage(Document& doc, double fps);
std::string reloadFrame(Document& doc, const Footage& footage);
// Images par seconde d'une suite de durées (ms) : la plus fréquente, la première à égalité ; sous 20 ms, 100 ms
std::optional<float> fpsFromDelays(const std::vector<int>& delays);

} // namespace img
