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
};

class LivePreview : public QObject {
    Q_OBJECT
public:
    // En dessous, un filtre se calcule tout de suite, sans fil à part
    static constexpr int kSmallArea = 1 << 18;

    LivePreview(QObject* parent, Session* session, CanvasWidget* canvas);
    ~LivePreview() override;

    void setPane(FilterPane* pane); // l'aperçu de la boîte
    // Montre ce filtre dès que possible ; faux si l'aperçu doit passer par Session::previewFilter (petite image, objet
    // dynamique, action en cours d'enregistrement)
    bool request(LiveFilter filter);
    void stop(); // case Aperçu décochée ou boîte fermée : attend la fin des calculs, abandonnés

    // Le résultat complet des derniers réglages est montré
    bool settled() const { return !wanted_ && !current_ && !rest_.isActive(); }

signals:
    void shown(bool complete, double ms); // une image de plus : partielle, ou complète

private:
    struct Region {
        img::Rect area; // dans l'image réduite de level
        int level = 0;
        int overlap = -1;
        Session::Filter filter;
        double ms = 0; // par mégapixel lu, mesuré
    };
    struct Job {
        std::thread thread;
        std::atomic<bool> cancel{false};
        bool complete = false, resting = false, ok = false;
        uint64_t id = 0, revision = 0;
        std::vector<Region> regions; // vide : calcul complet
        img::TileBuffer pixels;
        img::Rect changed;
        double ms = 0;
    };
    // Le calque d'avant, réduit de 2 en 2 (RVBA prémultiplié) ; construit et lu par le calcul partiel, un seul à la fois
    struct Level {
        int w = 0, h = 0;
        std::vector<uint8_t> px;
        img::Mask selection;
    };

    void next();
    void start(std::unique_ptr<Job> job);
    void finish(uint64_t id);
    bool abandon(); // le calcul en cours est à jeter ; faux s'il faut attendre qu'il s'arrête
    std::vector<Region> regions() const;
    img::Rect seen() const; // la partie du document visible dans la vue
    img::Rect contextOf(const img::Rect& area, int level, int overlap) const;
    img::Rect extent(int level) const;
    const Level& reduced(int level);
    void compute(Job& job);
    void computeRegion(Region& region, img::TileBuffer& out);

    QPointer<Session> session_;
    QPointer<CanvasWidget> canvas_;
    QPointer<FilterPane> pane_;
    std::optional<img::Plane> base_; // la cible sans l'aperçu
    img::Rect bounds_;
    img::Mask selection_;
    std::vector<Level> levels_;

    LiveFilter filter_;
    uint64_t revision_ = 0, lastId_ = 0;
    bool wanted_ = false;
    std::vector<std::unique_ptr<Job>> jobs_; // celui en cours et ceux, abandonnés, qui s'arrêtent
    Job* current_ = nullptr;
    QTimer rest_;
    std::vector<double> msPerMegapixel_; // par réduction ; 0 : pas encore mesuré
    double completeMs_ = 0;
};
