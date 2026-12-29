// Panneau Histogramme, vue étendue de Photoshop : couche (RVB, Rouge, Vert, Bleu, Luminosité, Couleurs), source
// (Image entière, Calque sélectionné, Composite de réglage), graphique, puis les statistiques. Le survol d'un niveau ou le glisser
// d'une plage donne Niveau, Nombre et Pourcentage. La sélection limite les pixels comptés.
#pragma once

#include "core/histogram.h"
#include "core/readout.h"

#include <QPointer>
#include <QWidget>

#include <optional>
#include <vector>

class QComboBox;
class QMenu;
class QLabel;
class QTimer;
class QToolButton;
class Session;

class HistogramPanel : public QWidget {
    Q_OBJECT
public:
    explicit HistogramPanel(QWidget* parent = nullptr);
    void setSession(Session* session);
    void setCacheLevels(int levels);
    void setSamplers(const std::vector<std::optional<img::Readout>>& colors);
    void uncachedRefresh();
    bool hasOriginal() const { return original_.has_value(); }
    const img::Histogram& histogram() const { return hist_; }
    // Pour les tests : recalcule tout de suite, choisit la couche et la source, survole un niveau
    void refreshNow();
    void setChannel(int index);
    void setSource(int index);
    void inspect(int lo, int hi);
    QString statsText() const;
    // Vues et réglages du menu du panneau (PhotoCraft : vue compacte, statistiques affichées, couches en gris)
    enum class View { Compact, Expanded, AllChannels };
    View view() const { return view_; }
    void setView(View v);
    bool showsStatistics() const { return showStats_; }
    void setShowStatistics(bool on);
    bool channelsInColor() const { return inColor_; }
    void setChannelsInColor(bool on);
    void fillMenu(QMenu& menu); // lignes du menu du panneau

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void showEvent(QShowEvent* e) override;

private:
    bool stale_ = false; // compte à refaire quand le panneau se montrera
    void invalidate();
    void updatePlot();
    void updateStats();
    void clearRange();
    int levelAt(double x) const;
    void listChannels(img::ColorMode mode); // entrées du menu Couche d'un mode
    const std::array<uint32_t, 256>& shownBins() const;
    void applyView();
    void syncSources();
    void paintBins(QWidget* w, int channel, bool colored);
    View view_ = View::Compact;
    bool showStats_ = true, inColor_ = false;
    QWidget *channelRow_ = nullptr, *sourceRow_ = nullptr, *statsBox_ = nullptr, *allBox_ = nullptr;
    std::vector<std::pair<QWidget*, int>> small_; // vue de toutes les couches : graphique et couche de chacun

    QPointer<Session> session_;
    img::Histogram hist_;
    std::optional<img::Histogram> original_;
    std::vector<std::optional<img::Readout>> samplers_;
    int cacheLevels_ = 4;
    bool exact_ = false, running_ = false, pending_ = false;
    uint64_t generation_ = 0;
    // Ce que l'histogramme compte : un compte fini le montre même si les pixels ont encore changé depuis
    struct Subject {
        const Session* session = nullptr;
        int source = 0;
        uint64_t layer = 0, selection = 0;
        bool operator==(const Subject&) const = default;
    };
    Subject subject() const;
    Subject counted_;          // ce que compte l'histogramme montré ou en cours, à cette révision du document
    uint64_t revision_ = 0;
    uint64_t selections_ = 0; // changements de sélection
    std::optional<uint64_t> seenLayer_; // le calque actif à la dernière liste des sources ; vide : un autre document
    QToolButton* warning_;
    QString preferredChannel_;
    img::HistSource preferredSource_ = img::HistSource::EntireImage;
    std::vector<int> entries_; // couche de l'histogramme de chaque entrée ; −1 : Couleurs
    img::ColorMode mode_ = img::ColorMode::Rgb;
    QComboBox *channel_, *source_;
    QWidget* graph_;
    QLabel *mean_, *dev_, *median_, *pixels_, *level_, *count_, *percent_, *cache_;
    QTimer* timer_;
    std::optional<std::pair<int, int>> range_; // niveaux survolés ou glissés
    int dragStart_ = -1;
    bool rangeSelected_ = false;
};
