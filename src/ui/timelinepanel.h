// Panneau Montage (Fenêtre › Montage), d'après PhotoCraft (panels/timeline_ui.rs) : créer le montage, le lire en boucle à
// sa cadence, déplacer la tête de lecture, et une piste par calque plus la piste audio, en lecture seule.
#pragma once

#include "core/video.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QWidget>

#include <functional>

class QLabel;
class QSlider;
class QStackedWidget;
class QTimer;
class QToolButton;
class Session;

// Les pistes : le nom, le plan sur la durée du montage et la tête de lecture
class TimelineTracks : public QWidget {
    Q_OBJECT

public:
    explicit TimelineTracks(QWidget* parent = nullptr);
    void setTracks(std::vector<img::TimelineTrack> tracks, int duration);
    void setCurrent(int frame);
    int count() const { return static_cast<int>(tracks_.size()) + 1; } // avec la piste audio
    QString describe(int row) const;
    QRect clipRect(int row) const; // vide : pas de plan
    int playheadX() const;

    static constexpr int kRowHeight = 22, kNameWidth = 120;

protected:
    void paintEvent(QPaintEvent* event) override;
    bool event(QEvent* event) override;

private:
    QRectF lane(int row) const;
    double xOf(int frame) const;
    std::vector<img::TimelineTrack> tracks_;
    int duration_ = 1, current_ = 0;
};

class TimelinePanel : public QWidget {
    Q_OBJECT

public:
    explicit TimelinePanel(QWidget* parent = nullptr);
    void setSession(Session* session);
    bool playing() const { return playing_; }
    void stop();
    TimelineTracks* tracks() const { return tracks_; }
    QSize sizeHint() const override { return {600, 220}; }

    std::function<qint64()> clock; // en nanosecondes ; les essais donnent la leur
    std::function<bool()> ready;   // faux pendant un tracé : la lecture attend, les boutons ne font rien

signals:
    void rateRequested(); // clic sur la cadence

public slots:
    void advance(); // l'image que montre l'horloge

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void refresh();
    void refreshHead();
    void toggle();
    void stopButton();
    void step(int delta);
    void seek(int frame);
    void setPlaying(bool on);
    void schedule();
    bool change(const std::function<bool(img::Document&)>& edit);
    double position() const; // secondes depuis le début du montage

    QPointer<Session> session_;
    QStackedWidget* pages_;
    QToolButton *play_, *stop_, *back_, *forward_, *delete_;
    QLabel *frame_, *time_, *defaults_;
    QToolButton* fps_;
    class QPushButton* create_;
    QSlider* playhead_;
    TimelineTracks* tracks_;
    QTimer* timer_;
    QElapsedTimer elapsed_;
    bool playing_ = false;
    qint64 startedAt_ = 0;
    double startedFrom_ = 0;
};
