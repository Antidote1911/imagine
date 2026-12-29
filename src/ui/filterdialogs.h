// Filtres du menu Filtre : boîtes de dialogue (avec aperçu en direct sur le calque) et filtres sans réglage.
#pragma once

#include "livepreview.h"
#include "session.h"

#include <QSize>
#include <QString>

#include <functional>
#include <optional>

#include "core/filter.h"
#include "core/plugin.h"

#include <memory>

class QWidget;
class CanvasWidget;

// Calque de filtre autonome : création (index négatif) ou édition de ses paramètres.
void runFilterLayer(QWidget* parent, Session* session, img::FilterLayer::Kind kind, const QString& name, int index = -1, const QColor& background = Qt::white);

// Séparation de fréquences du calque actif : boîte à deux volets, puis le groupe des deux calques ; faux si annulée
bool runFrequencySeparation(QWidget* parent, Session* session);

// Graine des filtres aléatoires (Ajout de bruit, Nuages…) : une nouvelle à chaque appel, sauf quand un filtre
// dynamique est reconstruit (setFilterSeedOverride) ; lastFilterSeed rend la dernière donnée, gardée avec le filtre
uint32_t filterSeed();
std::optional<uint32_t> setFilterSeedOverride(std::optional<uint32_t> seed); // rend la graine imposée jusque-là
uint32_t imposedFilterSeed(); // la graine imposée, sinon 0 : un filtre au grain fixe
std::optional<uint32_t> lastFilterSeed();
void clearFilterSeed();

// Calcul d'un filtre : l'image en flottants et sa place dans le document (w, h, x0, y0), avec ce qu'il lit et change du
// calque hors du document
struct FilterFn {
    std::function<void(img::FloatImage&, int, int, int, int)> fn;
    // Effets dont les poignées dépendent des limites de la cible au moment du rendu.
    std::function<decltype(fn)(const img::FilterArea&, const img::Mask&)> atBounds;
    std::function<img::FilterExact(const img::FilterArea&, const img::Mask&)> exactAtBounds; // de même hors du RVB 8 bits, à la place d'exact
    std::optional<img::Displacement> displacement; // la carte à incorporer sur un objet dynamique
    img::FilterReach reach = img::FilterReach::Canvas;
    img::FilterExact exact; // ce qu'il reçoit d'un document qui n'est pas en RVB 8 bits
    // Pendant un geste, l'aperçu ne calcule que la partie visible, à la résolution affichée (LiveFilter) : le même filtre
    // pour une image réduite de scale, la réduction qu'il accepte et les pixels qu'il lit autour d'un point
    std::function<FilterFn(double scale)> partial;
    double smallest = 0;
    int overlap = -1;
    bool whole = false; // un pixel un peu sélectionné prend le résultat entier
    bool clears = false; // laisse des pixels vides même si les pixels transparents sont verrouillés (Translation)
    std::shared_ptr<const FilterFn> locked; // à sa place quand les pixels transparents sont verrouillés (Médiane)
    FilterFn() = default;
    template <class F>
        requires std::is_invocable_v<F&, img::FloatImage&, int, int, int, int>
    FilterFn(F f, img::FilterReach r = img::FilterReach::Canvas, img::FilterExact e = {}) : fn(std::move(f)), reach(r), exact(std::move(e))
    {
    }
    FilterFn&& withPartial(int reach, std::function<FilterFn(double scale)> make, double least = 0) &&
    {
        partial = std::move(make);
        smallest = least;
        overlap = reach;
        return std::move(*this);
    }
    void operator()(img::FloatImage& px, int w, int h, int x0, int y0) const { fn(px, w, h, x0, y0); }
};

// Filtre prêt à appliquer à la cible de la session (alpha gardé selon Session::filterKeepsAlpha)
Session::Filter makeFilter(bool keepAlpha, FilterFn fn);
inline Session::Filter makeFilter(Session* session, FilterFn fn)
{
    const bool keepAlpha = session->filterKeepsAlpha() && !fn.clears;
    return makeFilter(keepAlpha, std::move(fn));
}

// Ce que l'aperçu d'une boîte calcule de ce filtre pendant un geste
LiveFilter liveFilter(Session* session, const FilterFn& fn);

struct LastDisplacement;

// Dernier filtre appliqué (Filtre › Dernier filtre) : son nom et son calcul
struct LastFilter {
    QString name;
    FilterFn fn;
    // Module externe : l'erreur de sa dernière exécution (alors l'état d'historique est retiré)
    std::shared_ptr<std::optional<img::plugin::Error>> pluginError{};
    bool layerCopy = false;
    int overlap = -1; // module externe : contexte utile autour de la sélection (-1 : toute l'image)
    std::shared_ptr<const LastDisplacement> displacement{}; // carte originale pour Alt + clic, même après fermeture de la source
    bool rgbOrGray = false; // Filtre de développement RAW : refusé dans les autres modes de document, même sur un masque (PhotoCraft #27219)
    bool gallery = false;   // la Galerie de filtres, et non un seul de ses effets ouvert par son nom : refusée dans les mêmes documents
    bool wholeLayer = false; // un calque de pixels change en entier, sélection ou non (Correction de l'objectif, Grand-angle adaptatif)
    std::function<FilterFn(Session*)> renew{}; // un calcul qui lit le document : refait d'après celui où on le reprend
};

// filter sans la sélection, sur un calque de pixels ; un objet dynamique, un masque et des couches ciblées la gardent
Session::Filter onWholeLayer(const Session* session, Session::Filter filter);

// Module externe WebAssembly : son calcul avec ces paramètres (canvas : taille du document) ; une erreur est
// rangée dans error et laisse les pixels intacts
FilterFn pluginFilterFn(std::shared_ptr<img::plugin::Plugin> plugin, img::json::Value params, QSize canvas,
                        std::shared_ptr<std::optional<img::plugin::Error>> error);
// Filtre d'un module externe : en cas d'erreur, la cible garde ses pixels et la zone rendue est vide (aucun état
// d'historique)
Session::Filter makePluginFilter(Session* session, FilterFn fn, std::shared_ptr<std::optional<img::plugin::Error>> error, bool layerCopy = false, int overlap = -1);
// Nom du module dans le menu Filtre et l'historique (« … » à la fin quand il a des réglages)
QString pluginMenuName(const img::plugin::Plugin& plugin);
// Valeurs retenues des réglages du module (comme les filtres de Photoshop)
img::json::Value pluginRememberedParams(const img::plugin::Plugin& plugin);
// Boîte générée d'après le manifeste, avec son aperçu (PluginPreview) ; à OK, rend le filtre appliqué
std::optional<LastFilter> runPluginFilter(QWidget* parent, Session* session, std::shared_ptr<img::plugin::Plugin> plugin,
                                          const std::optional<img::json::Value>& stored = {}); // stored : ceux d'un filtre dynamique
// Un module externe en filtre dynamique (PhotoCraft « plugin.run ») : son identifiant et ses réglages, tous résolus
inline constexpr const char* kPluginFilter = "plugin.run";
struct RecordedPlugin {
    std::string id;
    img::json::Value params;
};
std::string pluginFilterValue(const img::plugin::Plugin& plugin, const img::json::Value& params);
std::optional<RecordedPlugin> recordedPlugin(const std::vector<std::string>& values);
// Son calcul ; vide : le module n'est pas installé, ou ses réglages sont abîmés
Session::Filter recordedPluginFilter(Session* session, const std::vector<std::string>& values);

// Boîtes de dialogue ; à OK, rendent le filtre appliqué (pour « Dernier filtre »)
std::optional<LastFilter> runGaussianBlur(QWidget* parent, Session* session);
std::optional<LastFilter> runBoxBlur(QWidget* parent, Session* session);
std::optional<LastFilter> runSurfaceBlur(QWidget* parent, Session* session);
std::optional<LastFilter> runUnsharpMask(QWidget* parent, Session* session);
std::optional<LastFilter> runAddNoise(QWidget* parent, Session* session);
std::optional<LastFilter> runMedian(QWidget* parent, Session* session);
std::optional<LastFilter> runDustAndScratches(QWidget* parent, Session* session);
std::optional<LastFilter> runHighPass(QWidget* parent, Session* session);
std::optional<LastFilter> runMinimum(QWidget* parent, Session* session);
std::optional<LastFilter> runMaximum(QWidget* parent, Session* session);
std::optional<LastFilter> runOffset(QWidget* parent, Session* session, const std::function<QColor()>& background);
std::optional<LastFilter> runMosaic(QWidget* parent, Session* session);
std::optional<LastFilter> runEmboss(QWidget* parent, Session* session);
std::optional<LastFilter> runMotionBlur(QWidget* parent, Session* session);
std::optional<LastFilter> runRadialBlur(QWidget* parent, Session* session);
std::optional<LastFilter> runTwirl(QWidget* parent, Session* session);
std::optional<LastFilter> runPinch(QWidget* parent, Session* session);
std::optional<LastFilter> runSpherize(QWidget* parent, Session* session);
std::optional<LastFilter> runRipple(QWidget* parent, Session* session);
std::optional<LastFilter> runWave(QWidget* parent, Session* session);
std::optional<LastFilter> runPolarCoordinates(QWidget* parent, Session* session);
std::optional<LastFilter> runDiffuse(QWidget* parent, Session* session);
std::optional<LastFilter> runTraceContour(QWidget* parent, Session* session);
std::optional<LastFilter> runWind(QWidget* parent, Session* session);
std::optional<LastFilter> runOilPaint(QWidget* parent, Session* session);
std::optional<LastFilter> runExtrude(QWidget* parent, Session* session);
QByteArray encodeDenoisePreset(const img::DenoiseSpec& spec);
std::optional<img::DenoiseSpec> decodeDenoisePreset(const QByteArray& data);
std::optional<LastFilter> runReduceNoise(QWidget* parent, Session* session);
// Source placée, sans les effets qui pourraient avoir élargi ses bords.
img::Layer beforeSmartFilters(const img::Layer& layer);
std::optional<LastFilter> runLensFlare(QWidget* parent, Session* session);
std::optional<LastFilter> runShapeBlur(QWidget* parent, Session* session);
QString missingBlurShape(const std::vector<std::string>& values); // le nom de la forme de Photoshop qu'une étape demande et qu'aucun .csh n'a donnée
std::optional<FilterFn> recordedLighting(const std::vector<std::string>& values, img::Rect canvas);
std::optional<LastFilter> runLightingEffects(QWidget* parent, Session* session, CanvasWidget* view);
// Galerie d'effets de flou ; first : le flou coché à l'ouverture (0 profondeur de champ, 1 diaphragme,
// 2 inclinaison-décalage, 3 tracé, 4 rotation)
std::optional<FilterFn> recordedBlurGallery(const std::vector<std::string>& values);
std::optional<LastFilter> runBlurGallery(QWidget* parent, Session* session, CanvasWidget* view, int first);
std::optional<LastFilter> runLensBlur(QWidget* parent, Session* session, CanvasWidget* view);
// Source sans document : demander le fichier après OK. Une carte déjà ouverte permet l'aperçu.
struct DisplaceSource {
    QString name;
    const img::Document* doc = nullptr;
};
// Une carte prise dans le document actif. Une action la retrouve par sa clé, faite des noms des calques et de leurs groupes
struct DisplaceLayer {
    img::DisplaceLink::Source source = img::DisplaceLink::Source::Below;
    uint64_t layer = 0;
};
inline constexpr int kRecordedKeyRole = Qt::UserRole + 71; // clé d'un élément de liste, relevée avec son rang (ActionsPanel)
inline constexpr char kRankIsData[] = "rankIsData"; // liste réordonnée : le rang relevé est la donnée (un entier) de la ligne
inline constexpr char kRankWithoutSeparators[] = "rankWithoutSeparators"; // liste dont le rang relevé ne compte pas les traits
inline constexpr const char* kRecordedMissing = "recordedMissing"; // la clé qu'une action n'a pas retrouvée
// only : cette carte seule, sans liste (ligne de commande)
std::optional<LastFilter> runDisplaceLayer(QWidget* parent, Session* session, const DisplaceLayer& only);
std::optional<LastFilter> runDisplace(QWidget* parent, Session* session, const std::vector<DisplaceSource>& sources,
                                      const std::function<bool(img::Document&)>& choose, std::shared_ptr<const LastDisplacement> previous = {});
std::optional<LastFilter> runDeinterlace(QWidget* parent, Session* session);
std::optional<LastFilter> runCustom(QWidget* parent, Session* session);
std::optional<LastFilter> runHsbHsl(QWidget* parent, Session* session);
std::optional<LastFilter> runColorToAlpha(QWidget* parent, Session* session);
std::optional<LastFilter> runRelight(QWidget* parent, Session* session);
std::optional<LastFilter> runCrystallize(QWidget* parent, Session* session);
std::optional<LastFilter> runPointillize(QWidget* parent, Session* session, const QColor& background);
std::optional<LastFilter> runMezzotint(QWidget* parent, Session* session);
std::optional<LastFilter> runColorHalftone(QWidget* parent, Session* session);
std::optional<LastFilter> runShear(QWidget* parent, Session* session);
std::optional<LastFilter> runZigZag(QWidget* parent, Session* session);
std::optional<LastFilter> runSmartBlur(QWidget* parent, Session* session);
std::optional<LastFilter> runFibers(QWidget* parent, Session* session, const QColor& foreground, const QColor& background);
std::optional<LastFilter> runSmartSharpen(QWidget* parent, Session* session);
std::optional<LastFilter> runTiles(QWidget* parent, Session* session, const QColor& foreground, const QColor& background);
