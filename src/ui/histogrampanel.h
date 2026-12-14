// Panneau Histogramme, vue étendue de Photoshop : couche (RVB, Rouge, Vert, Bleu, Luminosité, Couleurs), source
// (Image entière, Calque sélectionné), graphique, puis les statistiques ; le survol d'un niveau ou le glisser
// d'une plage donne Niveau, Nombre et Pourcentage. La sélection limite les pixels comptés.
#pragma once

#include "core/histogram.h"

#include <QPointer>
#include <QWidget>

#include <optional>

class QComboBox;
class QLabel;
class QTimer;
class Session;

class HistogramPanel : public QWidget {
    Q_OBJECT
public:
    explicit HistogramPanel(QWidget* parent = nullptr);
    void setSession(Session* session);
    const img::Histogram& histogram() const { return hist_; }
    // Pour les tests : recalcule tout de suite, choisit la couche et la source, survole un niveau
    void refreshNow();
    void setChannel(int index);
    void setSource(int index);
    void inspect(int lo, int hi);
    QString statsText() const;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void showEvent(QShowEvent* e) override;

private:
    bool stale_ = false; // compte à refaire quand le panneau se montrera
    void updateStats();
    int levelAt(double x) const;

    QPointer<Session> session_;
    img::Histogram hist_;
    QComboBox *channel_, *source_;
    QWidget* graph_;
    QLabel *mean_, *dev_, *median_, *pixels_, *level_, *count_, *percent_, *cache_;
    QTimer* timer_;
    std::optional<std::pair<int, int>> range_; // niveaux survolés ou glissés
    int dragStart_ = -1;
};
