// Aperçu d'une boîte de filtre ou de réglage sur l'image, calculé dans un fil à part : la boîte et le curseur restent
// fluides quelle que soit la taille du document.
//
// Pendant qu'un réglage change, seule la partie visible est calculée, à la résolution affichée (jusqu'à trois crans
// en dessous si la machine ne suit pas) ; la partie montrée par l'aperçu de la boîte l'est en pleine résolution. Au repos, le
// calque entier est calculé par le filtre même qu'applique OK. Un calcul complet périmé est abandonné.
#pragma once

#include "session.h"

#include <QObject>
#include <QPointer>
#include <QTimer>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

class CanvasWidget;
class FilterPane;

struct LiveFilter {
    Session::Filter full; // le calque entier, comme à OK
    // Le même filtre pour une image réduite de scale (0,5 : deux fois plus petite), scale = 1 compris. Vide : le filtre n'a
    // pas d'aperçu partiel, seul full est calculé
    std::function<Session::Filter(double scale)> partial;
    double smallest = 0; // réduction en dessous de laquelle le résultat s'éloigne trop (un rayon sous un pixel)
    int overlap = -1;    // pixels lus autour d'un point ; -1 : le filtre dépend de l'image entière
    // À la place de full, quand le résultat n'est pas celui du filtre sur la cible (objet dynamique, calque de filtre) : calcule
    // tout, ou au moins seen, les parties visibles du document ; dans le fil de calcul. Rend ce qui le montre, dans celui de
    // l'interface
    std::function<std::function<void()>(const std::vector<img::Rect>& seen)> whole = {};
    // À la place de partial, quand ce qui est montré est plus que le résultat du filtre : prépare l'image réduite level fois de
    // moitié, et rend ce qui en écrit une zone (RVBA prémultiplié). Dans le fil de calcul
    using Picture = std::function<void(const img::Rect& area, uint8_t* out, std::ptrdiff_t stride)>;
    std::function<Picture(int level)> picture = {};
};

// Ce que l'aperçu change quand ce n'est pas simplement la cible de la session
struct LiveTarget {
    std::function<img::Plane()> base; // l'image que reçoit le filtre ; demandée une fois, dans le fil de calcul
    img::Mask mask;       // dose le résultat (vide : partout)
    bool masksFilter = false; // le filtre reçoit lui-même ce masque comme sélection
    img::Rect content;    // le contenu placé d'un objet dynamique (FilterArea)
    bool partial = true;  // une partie peut être calculée seule
    std::function<void(const img::Plane& made, const img::Rect& changed)> show; // dans le fil de l'interface
    // Le filtre et ceux qui le suivent, pour une partie de l'image (vide : lui seul)
    std::function<Session::PartialFilter(Session::PartialFilter)> through = {};
    std::function<img::Plane()> under = {}; // ce que mask laisse voir, si ce n'est pas base
};

class LivePreview : public QObject {
    Q_OBJECT
public:
    // En dessous, un filtre sur une seule cible se calcule tout de suite, sans fil à part
    static constexpr int kSmallArea = 1 << 18;

    LivePreview(QObject* parent, Session* session, CanvasWidget* canvas);
    ~LivePreview() override;

    void setPane(FilterPane* pane); // l'aperçu de la boîte
    // Montre ce filtre dès que possible ; faux si l'aperçu doit passer par Session::previewFilter (petite image, objet
    // dynamique, action en cours d'enregistrement)
    bool request(LiveFilter filter);
    void setTarget(LiveTarget target); // avant la première demande
    // En dessous, le calque entier est calculé à chaque changement ; pour les essais, 0 : toujours une partie d'abord
    void setImmediateMs(double ms) { immediateMs_ = ms; }
    void stop(); // case Aperçu décochée ou boîte fermée : attend la fin des calculs, abandonnés

    // Le résultat complet des derniers réglages est montré
    bool settled() const { return !wanted_ && !current_ && !rest_.isActive(); }
    bool started() const { return target_.has_value(); } // une demande au moins a été prise
    // Et rien ne l'a remplacé depuis : OK peut le garder tel quel
    bool complete() const { return settled() && complete_ == revision_ && revision_ > 0; }
    // OK attend le résultat complet : il est calculé sans pause ni aperçu partiel de plus, puis idle() est émis
    void hurry();

signals:
    void idle(); // plus rien à calculer
    void shown(bool complete, double ms); // une image de plus : partielle, ou complète

private:
    struct Region {
        img::Rect area; // dans l'image réduite de level
        int level = 0;
        int overlap = -1;
        Session::Filter filter;
        LiveFilter::Picture picture; // s'il y en a une, elle remplace le filtre
        double ms = 0; // par mégapixel lu, mesuré
    };
    struct Job {
        std::thread thread;
        std::atomic<bool> cancel{false};
        bool complete = false, resting = false, ok = false;
        uint64_t id = 0, revision = 0;
        std::vector<Region> regions; // vide : calcul complet
        img::Plane made;
        std::function<void()> show; // résultat de LiveFilter::whole
        img::Rect changed;
        double ms = 0;
    };
    // Le calque d'avant, réduit de 2 en 2 (RVBA prémultiplié) ; construit et lu par le calcul partiel, un seul à la fois
    struct Level {
        int w = 0, h = 0;
        std::vector<uint8_t> px;
        img::Mask selection;
    };

    bool begin(); // la cible de la session ; faux si l'aperçu ne peut pas être calculé à part
    void next();
    void start(std::unique_ptr<Job> job);
    void finish(uint64_t id);
    bool abandon(); // le calcul en cours est à jeter ; faux s'il faut attendre qu'il s'arrête
    std::vector<Region> regions() const;
    img::Rect seen() const; // la partie du document visible dans la vue
    std::vector<img::Rect> composed() const; // les tuiles qu'elle compose pour la montrer, et celles de l'aperçu de la boîte
    img::Rect contextOf(const img::Rect& area, int level, int overlap) const;
    img::Rect extent(int level) const;
    const img::Plane& base();
    const Level& reduced(int level, bool under = false); // base(), ou ce que le masque laisse voir
    void compute(Job& job);
    void computeRegion(Region& region, img::TileBuffer& out);
    void put(const img::Rect& area, int level, const std::vector<uint8_t>& px, img::TileBuffer& out) const; // l'image réduite, dans le calque

    QPointer<Session> session_;
    QPointer<CanvasWidget> canvas_;
    QPointer<FilterPane> pane_;
    std::optional<LiveTarget> target_;
    bool smart_ = false; // la cible est un objet dynamique
    std::vector<img::Plane> inks_; // les encres d'avant, immuables pendant les calculs
    std::mutex baseMutex_;
    std::optional<img::Plane> base_; // la cible sans l'aperçu
    img::Rect bounds_;
    std::vector<Level> levels_, underLevels_;
    std::optional<img::Plane> under_; // LiveTarget::under

    LiveFilter filter_;
    uint64_t revision_ = 0, lastId_ = 0, complete_ = 0; // complete_ : le dernier réglage montré en entier
    bool wanted_ = false, hurried_ = false;
    std::vector<std::unique_ptr<Job>> jobs_; // celui en cours et ceux, abandonnés, qui s'arrêtent
    Job* current_ = nullptr;
    QTimer rest_;
    std::vector<double> msPerMegapixel_; // par réduction ; 0 : pas encore mesuré
    double completeMs_ = 0, immediateMs_ = 40;
};
