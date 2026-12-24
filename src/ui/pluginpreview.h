// Grand aperçu d'un module externe, dans sa boîte : zoom, déplacement et séparateur avant/après.
//
// Seule la zone visible est calculée, à la résolution affichée (copie réduite, longueurs « px » réduites
// d'autant), dans un fil à part : la boîte reste fluide quelle que soit la taille du document. Pendant qu'un
// réglage change, un calcul plus grossier est montré si la machine ne suit pas, puis affiné.
#pragma once

#include "core/mask.h"
#include "core/plugin.h"

#include <QElapsedTimer>
#include <QImage>
#include <QTimer>
#include <QWidget>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

class Session;

class PluginPreview : public QWidget {
    Q_OBJECT
public:
    // Calcul fourni par l'appelant (Galerie de filtres) : en pleine taille. px : la zone context (RVBA non
    // prémultiplié ; coordonnées du document) ; overlap : les pixels lus autour de la zone montrée.
    struct Process {
        std::function<void(img::FloatImage& px, const img::Rect& context, const img::json::Value& params)> apply;
        std::function<int(const img::json::Value& params)> overlap;
        // Deux images au lieu d'une (Séparation de fréquences), de part et d'autre de la ligne, sans tenir compte de la
        // sélection ; elle remplace apply. À la résolution affichée : px et params sont ceux d'une image réduite de scale
        std::function<void(img::FloatImage& left, img::FloatImage& right, int w, int h, double scale, const img::json::Value& params)> split = {};
        std::function<double(const img::json::Value& params)> smallest = {}; // réduction au-delà de laquelle split ou reduced ne vaut plus rien
        // Approximation d'apply le temps d'un geste, si la pleine taille ne suit pas : px, context et page (le document) sont
        // ceux d'une image réduite de scale. Au repos, apply
        std::function<void(img::FloatImage& px, const img::Rect& context, const img::Rect& page, double scale, const img::json::Value& params)> reduced = {};
        std::function<int(double scale, const img::json::Value& params)> reducedOverlap = {};
        QString leftName = {}, rightName = {};
    };
    PluginPreview(Session* session, std::shared_ptr<img::plugin::Plugin> plugin);
    PluginPreview(Session* session, Process process);
    ~PluginPreview() override;

    void setParams(const img::json::Value& params);
    void setEffectShown(bool on); // case Aperçu
    void setFitLimit(double zoom) { fitLimit_ = zoom; } // 1 : une petite image n'est pas agrandie à l'ouverture
    // Règle de la molette des espaces de travail (préférence « Zoom avec la molette de défilement ») ; sinon elle zoome
    // L'espace de travail a aussi les touches momentanées : Espace déplace, avec Ctrl zoom avant, avec Alt zoom arrière
    // (un clic zoome d'un cran, glisser zoome en continu)
    void setWheelZooms(bool on) { wheelZooms_ = on; }
    void stop(); // la boîte se ferme : le calcul en cours est abandonné
    // Glisser sur l'image règle une valeur au lieu de la déplacer : commencé vrai au début du geste, dx la distance parcourue.
    // Le bouton du milieu la déplace toujours
    void setAdjusts(std::function<void(bool started, double dx)> adjust) { adjust_ = std::move(adjust); }
    void setCompared(bool on);    // séparateur avant/après ; sans lui, tout l'aperçu montre le résultat

    void fit();
    void zoomTo(double scale); // autour du centre ; 1 : un pixel du document par pixel de l'écran
    void zoomAt(QPointF at, double factor);
    double zoom() const; // en pixels de l'écran
    double split() const { return split_; }
    void setSplit(double fraction);

    // Pour les tests : calculs finis, dernière erreur, couleur du résultat en un point du document
    bool settled() const { return !job_ && !wanted_ && !refine_.isActive(); }
    const std::optional<img::plugin::Error>& error() const { return error_; }
    QColor resultAt(QPoint doc) const;
    QColor leftAt(QPoint doc) const; // de deux images, celle de gauche

signals:
    void zoomChanged();
    void computing(int percent); // calcul fourni par bandes : avancement
    void computed(double ms);    // aperçu de la partie visible rendu

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void keyReleaseEvent(QKeyEvent*) override;
    void focusOutEvent(QFocusEvent*) override;

private:
    struct Result {
        QImage image, left;
        int level = 0;
        img::Rect area; // dans l'image réduite de ce niveau
        uint64_t revision = 0;
        bool ok = false;
        std::optional<img::plugin::Error> error;
        double ms = 0;
    };
    struct Job {
        std::thread thread;
        std::atomic<bool> cancel{false};
        bool refining = false;
        int level = 0;
        img::Rect area;
        uint64_t revision = 0;
        double expected = 0; // ms
    };

    QPointF toDoc(QPointF v) const { return (v - origin_) / scale_; }
    QRectF docRect() const;
    QRectF viewRect(const img::Rect& r, int level) const;
    int targetLevel() const;
    int seenLevel(double smallest) const; // le niveau le plus proche de la résolution affichée, sans passer sous smallest
    img::Rect wantedArea(int level, double grow) const;
    bool covers(int level, const img::Rect& area) const;
    void request(); // la vue ou les réglages ont changé
    void next();
    void start(int level, const img::Rect& area, bool refining);
    void finish(Result r);
    Result compute(int level, img::Rect area, const img::json::Value& params, const std::atomic<bool>& cancel);
    void moved();
    bool onSplit(QPointF p) const;
    void updateCursor(QPointF p);
    void drawSide(QPainter& p, const QRectF& clip, bool after) const;

    std::shared_ptr<img::plugin::Plugin> plugin_;
    Process process_;
    std::function<void(bool, double)> adjust_;
    img::json::Value params_;
    std::vector<QImage> levels_; // le calque cible, réduit de 2 en 2 (RVBA prémultiplié)
    img::Rect bounds_;
    img::Mask selection_;
    bool keepAlpha_ = false;
    // Filter Factory : la zone filtrée en pleine taille (sélection ou image, dans bounds_), RVBA non prémultiplié
    std::vector<uint8_t> ffInput_;
    img::Rect ffRect_;
    int planes_ = 4;
    // Document qui n'est pas en RVB 8 bits : le module reçoit ses couches. Niveau 0 lu dans target_, les suivants dans
    // exact_ (couches entrelacées, alpha non prémultiplié)
    std::shared_ptr<const img::DocumentColor> color_;
    img::Plane target_;
    std::vector<std::vector<float>> exact_;

    double scale_ = 1; // pixels de la vue par pixel du document
    QPointF origin_;
    bool fitted_ = true, effect_ = true, compared_ = true;
    double split_ = 0.5, fitLimit_ = 1;
    std::optional<bool> wheelZooms_;
    enum class Drag { None, Pan, Split, Zoom, Adjust } drag_ = Drag::None;
    QPointF from_;
    bool space_ = false, zoomOut_ = false, scrubbing_ = false;
    double zoomFrom_ = 1; // échelle au début du geste de zoom

    uint64_t revision_ = 1; // des réglages
    std::optional<Result> result_;
    std::optional<img::plugin::Error> error_;
    std::unique_ptr<Job> job_;
    bool wanted_ = false, stopped_ = false;
    QTimer refine_, busy_, stale_;
    bool showBusy_ = false;
    double msPerMegapixel_ = 120; // mesuré à chaque calcul
};
