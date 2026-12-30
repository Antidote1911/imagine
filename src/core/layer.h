#pragma once

#include "adjust.h"
#include "blend.h"
#include "blendcurves.h"
#include "filllayer.h"
#include "filterlayer.h"
#include "liveshape.h"
#include "path.h"
#include "stroke.h"
#include "textlayer.h"
#include "tilebuffer.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace img {

struct LayerStyle; // effects.h
struct VideoData;  // video.h
struct SmartObject; // smartobject.h
struct DynamicMask; // dynamicmask.h
namespace psd {
struct LayerData; // psd/psddata.h
}

// Surface de pixels posée dans le document : le pixel (0, 0) du tampon se trouve en (x, y), et le tampon
// peut dépasser du document. Les outils de peinture travaillent sur une surface : un calque ou son masque.
struct Plane {
    int x = 0, y = 0;
    TileBuffer pixels;

    // Zone occupée dans le document (alignée sur les tuiles).
    Rect bounds() const { return pixels.bounds().translated(x, y); }
    Rgba8 pixelAt(int docX, int docY) const { return pixels.pixel(docX - x, docY - y); }
};

// Décale les pixels de p qui sont dans canvas de (dx, dy) en les faisant revenir par le bord opposé (Aperçu du
// motif) ; rend faux si le décalage est un multiple de la zone
bool wrapPlane(Plane& p, Rect canvas, int dx, int dy);

// Identifiant de calque, unique dans la session : la Forme d'historique retrouve le même calque dans un état passé
inline uint64_t newLayerUid()
{
    static std::atomic<uint64_t> next{0};
    return ++next;
}

// Identifiant de masque, à part de ceux des calques : la ligne de commande montre ces derniers, qui doivent se suivre
inline uint64_t newMaskId()
{
    static std::atomic<uint64_t> next{0};
    return ++next;
}

// Masques composés (Imagine, sans équivalent dans PhotoCraft) : ce qu'un masque fait du résultat a des masques qui le
// précèdent, b étant sa valeur effective. Les formules sont exactes en noir et blanc et continues entre les deux ; l'ordre
// des valeurs est celui du fichier.
enum class MaskOp : uint8_t {
    Add,       // a + b - ab
    Subtract,  // a (1 - b)
    Intersect, // a b
    Exclude,   // a + b - 2ab
};

// Masque de fusion : une image en niveaux de gris (gris opaque dans les trois couches), 255 laisse voir le
// calque, 0 le cache. Hors de ses tuiles, il vaut partout la valeur de remplissage du tampon.
struct LayerMask : Plane {
    bool enabled = true; // désactivé : le calque s'affiche en entier (Maj + clic sur la vignette)
    bool linked = true;  // lié : il suit les déplacements et transformations du calque
    // Panneau Propriétés, non destructifs : densité (0 à 1 ; 0,5 ne cache plus qu'à moitié) et contour progressif
    // (en pixels, 0 à 1000), appliqués à l'affichage et à la fusion (règles de PhotoCraft)
    float density = 1.f;
    float feather = 0.f;

    // Masques composés. Le masque du calque (Layer::mask) est le premier de sa liste et porte les autres dans more : ils
    // partent, se copient et se remplacent avec lui. more est vide dans un masque de cette liste.
    bool inverted = false;             // noir et blanc échangés à la lecture, avant la densité ; les pixels ne changent pas
    MaskOp op = MaskOp::Intersect;     // le premier masque actif part de rien (ajouter, exclure) ou de tout (croiser, soustraire)
    uint64_t id = newMaskId();         // reste le même dans l'historique et quand l'ordre change
    std::string name;                  // vide : « Masque » et son rang
    std::vector<LayerMask> more;

    // Masque dynamique (dynamicmask.h) : pixels garde ses valeurs calculées. Partagé entre les états de l'historique (on le
    // remplace, on ne le modifie pas) ; vide : un masque peint
    std::shared_ptr<const DynamicMask> dynamic;

    explicit LayerMask(uint8_t outside = 255) { pixels.setFillValue({outside, outside, outside, 255}); }
    uint8_t outside() const { return pixels.fillValue().r; }
    uint8_t value(int docX, int docY) const { return pixelAt(docX, docY).r; }

    // Au plus ce nombre de masques par calque, fichiers compris
    static constexpr int kMaxCount = 64;
    int count() const { return 1 + static_cast<int>(more.size()); }
    LayerMask& at(int k) { return k == 0 ? *this : more[static_cast<size_t>(k - 1)]; }
    const LayerMask& at(int k) const { return k == 0 ? *this : more[static_cast<size_t>(k - 1)]; }
    // La liste entière, chaque masque sans les autres ; put la remet, le premier devenant le masque du calque
    std::vector<LayerMask> take()
    {
        std::vector<LayerMask> all = std::move(more);
        more.clear();
        all.insert(all.begin(), std::move(*this));
        return all;
    }
    void put(std::vector<LayerMask> all) // au moins un masque
    {
        std::vector<LayerMask> rest(std::make_move_iterator(all.begin() + 1), std::make_move_iterator(all.end()));
        *this = std::move(all.front());
        more = std::move(rest);
        // Seul, ajouter et exclure valent croiser : le calque redevient un calque à un masque ordinaire
        if (more.empty() && op != MaskOp::Subtract) op = MaskOp::Intersect;
    }
    int indexOf(uint64_t mask) const // -1 : pas dans la liste
    {
        for (int k = 0; k < count(); ++k)
            if (at(k).id == mask) return k;
        return -1;
    }
    template <class F> void each(F&& f)
    {
        for (int k = 0; k < count(); ++k) f(at(k));
    }
    template <class F> void each(F&& f) const
    {
        for (int k = 0; k < count(); ++k) f(at(k));
    }
    // f sur les masques qui suivent le calque
    template <class F> void eachLinked(F&& f)
    {
        each([&](LayerMask& m) {
            if (m.linked) f(m);
        });
    }
    // f sur les masques qu'emporte une transformation du calque : ceux qui lui sont liés ; un calque sans pixels à lui (own :
    // réglage, filtre, remplissage) transforme aussi ses masques déliés, s'ils le sont tous
    template <class F> void eachCarried(bool own, F&& f)
    {
        const bool all = own && !follows();
        each([&](LayerMask& m) {
            if (all || m.linked) f(m);
        });
    }
    template <class F> bool any(F&& f) const
    {
        for (int k = 0; k < count(); ++k)
            if (f(at(k))) return true;
        return false;
    }
    bool shown() const // au moins un masque agit
    {
        return any([](const LayerMask& m) { return m.enabled; });
    }
    bool follows() const // au moins un masque suit le calque
    {
        return any([](const LayerMask& m) { return m.linked; });
    }
    bool loose() const // un masque actif ne suit pas le calque
    {
        return any([](const LayerMask& m) { return m.enabled && !m.linked; });
    }
    bool feathered() const
    {
        return any([](const LayerMask& m) { return m.enabled && m.feather > 0; });
    }
    // Plusieurs masques, ou un seul qui soustrait : sa valeur n'est plus celle de ses pixels, densité et contour compris
    bool composed() const { return !more.empty() || op == MaskOp::Subtract; }
};

// Masque vectoriel (Calque › Masque vectoriel, calques de forme) : un tracé en pixels du document. Le calque se voit
// dans le tracé ; inverted l'inverse. Un tracé vide laisse tout voir, ou tout cacher s'il est inversé (règle de
// PhotoCraft : « Tout faire apparaître » et « Tout masquer »).
struct VectorMask {
    Path path;
    bool inverted = false;
    bool enabled = true;
    bool linked = true;
    // Panneau Propriétés : densité (0 à 1) et contour progressif (px), comme ceux du masque de fusion (PhotoCraft)
    float density = 1.f;
    float feather = 0.f;
    // Forme dynamique d'un calque de forme et le tracé qu'elle a donné : elle ne vaut que si path est encore ce tracé
    std::optional<LiveShape> live;
    Path liveStamp;
    bool operator==(const VectorMask&) const = default;
};
// La forme dynamique du masque, nulle si son tracé a été retouché depuis
const LiveShape* liveShape(const VectorMask& m);
// Le tracé devient celui de la forme dynamique s
void setLiveShape(VectorMask& m, const LiveShape& s);
// Après une retouche du tracé : la forme dynamique suit un tracé qui reste la même forme (sous-tracé déplacé par la
// Sélection de tracé) ; sinon elle disparaît et le tracé est un tracé normal
void followLiveShape(VectorMask& m);
// Le tracé transformé point par point par f ; la forme dynamique suit une transformation affine qui la garde (règle de
// PhotoCraft), sinon le tracé devient ordinaire
void mapVectorMask(VectorMask& m, const std::function<std::pair<double, double>(double, double)>& f);
void translateVectorMask(VectorMask& m, double dx, double dy);
// Couverture (0..255) du masque vectoriel sur le rectangle r, ligne par ligne, avec sa densité et son contour
// progressif ; canvas (s'il n'est pas vide) borne le flou, le masque continuant au-delà avec ses valeurs de bord
std::vector<uint8_t> vectorMaskCoverage(const VectorMask& m, Rect r, Rect canvas = {});
// La même de 0 à 1, sans l'arrondi à 8 bits
std::vector<float> vectorMaskCoverageExact(const VectorMask& m, Rect r, Rect canvas = {});

// Verrous du panneau Calques (bits de Layer::locks).
enum Lock : uint8_t {
    LockTransparency = 1, // « Verrouiller les pixels transparents » : la peinture garde l'alpha
    LockPixels = 2,       // « Verrouiller les pixels de l'image » : pas de peinture
    LockPosition = 4,     // « Verrouiller la position » : pas de déplacement ni de transformation
    LockAll = 8,          // « Tout verrouiller » : tous les verrous, plus le mode de fusion et l'opacité
    LockAutoNest = 16,    // le déplacement ne change pas le plan de travail du calque
};

// Style de calque › Options de fusion › Fusion conditionnelle : une paire de curseurs (point noir et point
// blanc, chacun en deux moitiés avec Alt), sur 0..255. En dessous du point noir ou au-dessus du point blanc, le
// pixel est caché ; entre les deux moitiés d'un point, il passe progressivement (règle mesurée de PhotoCraft
// pour les documents 8 bits : les deux bouts d'un point séparé comptent).
struct BlendRange {
    uint8_t black[2] = {0, 0};
    uint8_t white[2] = {255, 255};
    bool full() const { return black[0] == 0 && black[1] == 0 && white[0] == 255 && white[1] == 255; }
    bool operator==(const BlendRange&) const = default;
    // levels : document RVB 8 bits, où un point scindé compte ses deux extrémités ; la rampe simple ailleurs
    float weight(float v, bool levels = true) const
    {
        const auto ramp = [levels](float lo, float hi, float x) {
            if (hi <= lo) return x >= lo ? 1.f : 0.f;
            const float end = levels ? lo - 1 : lo, t = (x - end) / (hi - end);
            return t < 0 ? 0.f : t > 1 ? 1.f : t;
        };
        return ramp(black[0], black[1], v) * ramp(255.f - white[1], 255.f - white[0], 255.f - v);
    }
};

// Style de calque › Options de fusion › Fusion avancée et Fusion conditionnelle (valeurs par défaut : celles de
// Photoshop)
struct AdvancedBlending {
    uint8_t excluded = 0; // Couches : bit 0 R, 1 V, 2 B décoché (la couche garde la valeur de dessous)
    // Fusion si : Gris, puis les couches du document (R, V, B ; C, M, J, N ; L, a, b ; la seule d'une image en gris) ;
    // pour chacun, « Ce calque » puis « Calque sous-jacent ». En CMJN et en Lab, Couches (bit 3 : Noir) et Fusion si
    // sont gardés sans être appliqués (PhotoCraft)
    std::array<std::array<BlendRange, 2>, 5> blendIf{};
    // Courbes de fusion (blendcurves.h), qui s'ajoutent à Fusion si et agissent dans tous les modes
    BlendCurves curves{};
    uint8_t knockout = 0;          // Masquage : 0 sans, 1 faible, 2 fort
    bool blendInterior = false;    // Fusionner les effets intérieurs en tant que groupe
    bool blendClipped = true;      // Fusionner les calques écrêtés en tant que groupe
    bool transparencyShapes = true; // Les calques transparents définissent la forme
    bool maskHidesEffects = false;  // Le masque de fusion masque les effets
    bool vmaskHidesEffects = false; // Le masque vectoriel masque les effets
    bool blendIfActive() const
    {
        for (size_t i = 0; i < 4; ++i) // le Noir n'agit dans aucun mode
            for (const BlendRange& r : blendIf[i])
                if (!r.full()) return true;
        return false;
    }
    // Fusion si ou une courbe : le résultat du calque dépend de la valeur des pixels. Pour un rendu en RVB ou en gris
    bool limits(ColorMode m) const { return blendIfActive() || curves.active(m); }
    bool isDefault() const { return *this == AdvancedBlending{}; }
    bool operator==(const AdvancedBlending&) const = default;
};

// Plan de travail (outil Plan de travail) : groupe de premier niveau qui découpe ses calques à son rectangle et peint son
// fond dessous (modèle de PhotoCraft, crates/doc/src/comps.rs)
struct Artboard {
    enum class Background : uint8_t { White, Black, Transparent, Custom };
    Rect rect;
    Background background = Background::White;
    ToolColor color{255, 255, 255, 255}; // fond « Autre » (non prémultiplié)
    std::string preset{}; // taille prédéfinie choisie ; redimensionner le plan ne le change pas (PhotoCraft #31352)
    bool operator==(const Artboard&) const = default;
    // Couleur du fond, prémultipliée (alpha 0 : transparent)
    Rgba8 fill() const
    {
        switch (background) {
        case Background::White: return {255, 255, 255, 255};
        case Background::Black: return {0, 0, 0, 255};
        case Background::Transparent: return {0, 0, 0, 0};
        case Background::Custom: break;
        }
        const auto pm = [&](uint8_t c) { return static_cast<uint8_t>((c * color.a + 127) / 255); };
        return {pm(color.r), pm(color.g), pm(color.b), color.a};
    }
};

// Calques liés par propriété (propertylink.h) : les calques de même group partagent les propriétés parts (0 : aucun lien)
struct PropertyLink {
    uint32_t group = 0;
    uint16_t parts = 0;
    explicit operator bool() const { return group != 0; }
    bool operator==(const PropertyLink&) const = default;
};

// Calque de pixels. La copie est légère (tuiles partagées) et garde l'identifiant.
struct Layer : Plane {
    uint64_t uid = newLayerUid();
    // Identifiant à la création d'un calque passé par l'arrière-plan, valable tant que uid est renamedUid ; suit l'historique
    uint64_t renamedUid = 0, createdUid = 0;
    uint64_t firstUid() const { return renamedUid == uid ? createdUid : uid; }
    void renameUid(uint64_t to)
    {
        createdUid = firstUid();
        uid = renamedUid = to;
    }
    std::string name; // UTF-8
    bool visible = true;
    uint8_t opacity = 255;
    BlendMode blend = BlendMode::Normal;
    uint8_t locks = 0;
    uint8_t groupLocks = 0; // verrous des groupes qui contiennent le calque, tenus par Document::refreshGroupLocks()
    std::optional<LayerMask> mask;
    std::optional<VectorMask> vmask; // masque vectoriel (le tracé d'un calque de forme)
    // Calque de forme : calque de remplissage dont le masque vectoriel est la forme (Plume et outils de forme
    // en mode Forme). Son tracé se modifie avec les outils de tracé.
    bool shape = false;
    bool alignEdges = false; // Aligner les bords : ajuster le rendu, sans modifier le tracé
    // Forme sans fond : son Fond est alors à 0, et son contour seul fait le calque (PhotoCraft #16271). Sans valeur dès que le Fond ne l'est plus
    bool noFill = false;
    bool unfilled() const { return noFill && shape && fillOpacity == 0; }
    // Le fond d'une forme inversée continue hors de la zone de travail : ce bord n'en est pas un pour les effets (PhotoCraft #9048)
    bool fillsPastCanvas() const { return shape && fill && !unfilled() && vmask && vmask->enabled && vmask->inverted; }
    // Un Fond réglé à la main, même à 0 %, laisse à la forme son fond
    void setFillOpacity(uint8_t v)
    {
        fillOpacity = v;
        noFill = false;
    }
    // Contour d'un calque de forme (barre d'options : Contour), peint par-dessus le fond le long du tracé
    std::optional<ShapeStroke> stroke;
    // Calque de texte : son texte modifiable ; ses pixels sont le rendu du texte (fait par l'interface)
    std::shared_ptr<const TextContent> text;
    // Objet dynamique : son contenu et son placement ; ses pixels sont le rendu du contenu (core/smartobject.h),
    // partagé entre les états de l'historique (on le remplace, on ne le modifie pas)
    std::shared_ptr<const SmartObject> smart;
    // Calque vidéo : sa pile d'images ; ses pixels sont celle de la tête de lecture (core/video.h). Partagé entre les
    // états de l'historique (on le remplace, on ne le modifie pas)
    std::shared_ptr<const VideoData> video;
    // Groupe : entrée sans pixels de la pile ; ses enfants sont les calques juste en dessous (Document).
    bool group = false;
    bool expanded = true; // groupe ouvert dans le panneau Calques
    // Cadre (outil Image) : groupe fermé dont le masque vectoriel est la forme du cadre et le seul enfant son image ;
    // stroke est alors le contour du cadre (core/frame.h)
    bool frame = false;
    std::optional<Artboard> artboard; // plan de travail : ce groupe en est un (core/artboard.h)
    // Groupe pris dans un plan de travail pour un document à part (copie, contenu d'un objet dynamique) : ses effets y gardent le
    // cadre qu'ils avaient (PhotoCraft from_artboard)
    bool fromArtboard = false;
    int depth = 0;        // 0 : niveau supérieur ; un enfant a la profondeur de son groupe plus un
    bool selected = false; // sélectionné avec le calque actif dans le panneau Calques
    // Calque « Arrière-plan » de Photoshop : toujours en bas de la pile, opaque, en mode Normal, sans masque
    bool background = false;
    // Calque de réglage : sans pixels, il applique son réglage à ce qui est dessous dans sa pile, dosé par son
    // masque et son opacité (partagé entre les états de l'historique : on le remplace, on ne le modifie pas)
    std::shared_ptr<const Adjustment> adjustment;
    std::shared_ptr<const FilterLayer> filterLayer;
    bool isAdjustment() const { return adjustment != nullptr; }
    // Calque de remplissage : sans pixels, son contenu (couleur unie, dégradé) est calculé à la fusion
    std::shared_ptr<const FillContent> fill;
    // Pixels d'un remplissage qu'Imagine ne sait pas calculer (dégradé de bruit d'un PSD), tels que Photoshop les a rendus :
    // montrés à la place du remplissage tant qu'il ne change pas (PhotoCraft, fill_cache)
    struct FillRendering {
        std::shared_ptr<const FillContent> fill; // celui qu'ils montrent
        Plane pixels;                            // par rapport à la position du calque
    };
    std::shared_ptr<const FillRendering> fillRendering;
    bool showsFillRendering() const;
    // Masque d'écrêtage : le calque ne s'affiche que dans la forme du premier calque non écrêté au-dessous
    bool clipped = false;
    // Opacité de fond (« Fond » du panneau Calques) : comme l'opacité, sauf pour les huit modes spéciaux
    uint8_t fillOpacity = 255;
    // Couleur du calque dans le panneau (0 : aucune ; 1 à 11 : Rouge, Orange, Jaune, Vert, Vert d'eau, Bleu,
    // Indigo, Magenta, Fuchsia, Violet, Gris)
    uint8_t color = 0;
    // Calques liés (Calque › Lier les calques) : même numéro non nul ; ils se déplacent ensemble
    uint32_t link = 0;
    PropertyLink shared; // Calque › Lier par propriété, sans rapport avec link
    // Style de calque (Calque › Style de calque) : partagé entre les états de l'historique, on le remplace
    std::shared_ptr<const LayerStyle> style;
    AdvancedBlending advanced; // Options de fusion › Fusion avancée et Fusion conditionnelle
    bool hasPixels() const { return !group && !adjustment && !filterLayer && !fill; }
    std::shared_ptr<const psd::LayerData> psd; // calque lu dans un PSD : ses blocs d'origine, pour les réécrire

    // Le calque « Arrière-plan » a toujours ses pixels transparents et sa position verrouillés
    uint8_t allLocks() const { return locks | groupLocks; } // les siens et ceux de ses groupes
    bool transparencyLocked() const { return background || (allLocks() & (LockTransparency | LockAll)); }
    bool pixelsLocked() const { return allLocks() & (LockPixels | LockAll); }
    bool positionLocked() const { return background || (allLocks() & (LockPosition | LockAll)); }
};

// Le calque de ces pixels, à leur place dans le document, sans le remplissage
Layer renderedFillLayer(const Layer& layer);

// Masque temporaire ajusté à la grille des pixels si le calque de forme le demande.
// Sans valeur, le masque d’origine convient tel quel.
std::optional<VectorMask> alignedShapeMask(const Layer& layer);
enum class EffectShape; // effects.h
EffectShape effectShape(const Layer& layer, Rect canvas); // d'où vient la forme de ses effets
// Le masque ou le tracé a un bord doux : ses pixels à demi couverts ne disent pas où il passe
inline bool softEdge(const Layer& l) { return (l.mask && l.mask->shown()) || (l.vmask && (l.vmask->density < 1 || l.vmask->feather > 0)); }
// La forme de ces effets sur r, sans le masque de fusion : l'alpha du calque, sur r agrandi d'un pixel, et la couverture du tracé
// là où le fond est transparent (PhotoCraft effect_shape)
std::vector<float> pathEffectShape(const Layer& layer, Rect r, Rect canvas, const std::vector<float>& alpha);
// Le gamma où le calque se fond : celui de Couleurs… pour un texte, sinon 1 (PhotoCraft text_gamma)
float textGamma(const Layer& layer);

} // namespace img
