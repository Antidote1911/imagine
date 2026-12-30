#include "timelinepanel.h"

#include "icons.h"
#include "session.h"

#include <QApplication>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

// ---------------------------------------------------------------- pistes

TimelineTracks::TimelineTracks(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("timelineTracks"));
    setAccessibleName(tr("Pistes"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setTracks({}, 1);
}

void TimelineTracks::setTracks(std::vector<img::TimelineTrack> tracks, int duration)
{
    tracks_ = std::move(tracks);
    duration_ = std::max(1, duration);
    setFixedHeight(count() * kRowHeight);
    QStringList rows;
    for (int i = 0; i < count(); ++i) rows << describe(i);
    setAccessibleDescription(rows.join(QLatin1Char('\n')));
    update();
}

void TimelineTracks::setCurrent(int frame)
{
    current_ = frame;
    update();
}

QString TimelineTracks::describe(int row) const
{
    if (row >= static_cast<int>(tracks_.size())) return tr("%1 : aucun plan").arg(tr("Piste audio"));
    const img::TimelineTrack& t = tracks_[static_cast<size_t>(row)];
    return tr("%1 : plan de l'image %2 à l'image %3").arg(QString::fromStdString(t.name), QString::number(t.start + 1), QString::number(t.start + t.length));
}

QRectF TimelineTracks::lane(int row) const
{
    const double left = std::min(kNameWidth, width());
    return {left, row * kRowHeight + 1.0, width() - left, kRowHeight - 2.0};
}

double TimelineTracks::xOf(int frame) const
{
    const QRectF r = lane(0);
    return r.left() + r.width() * std::min(1.0, frame / static_cast<double>(duration_));
}

QRect TimelineTracks::clipRect(int row) const
{
    if (row < 0 || row >= static_cast<int>(tracks_.size())) return {};
    const img::TimelineTrack& t = tracks_[static_cast<size_t>(row)];
    return QRectF(QPointF(xOf(t.start), lane(row).top() + 2), QPointF(xOf(t.start + t.length), lane(row).bottom() - 2)).toRect();
}

int TimelineTracks::playheadX() const { return static_cast<int>(xOf(current_) + lane(0).width() / duration_ / 2); }

void TimelineTracks::paintEvent(QPaintEvent* event)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor accent = palette().color(QPalette::Highlight);
    QColor soft = accent;
    soft.setAlpha(70);
    const int x = playheadX();
    const int last = std::min(count() - 1, event->rect().bottom() / kRowHeight);
    for (int row = event->rect().top() / kRowHeight; row <= last; ++row) {
        const QString name = row < static_cast<int>(tracks_.size()) ? QString::fromStdString(tracks_[static_cast<size_t>(row)].name) : tr("Piste audio");
        const QRect at(4, row * kRowHeight, std::min(kNameWidth, width()) - 8, kRowHeight);
        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(at, Qt::AlignVCenter | Qt::AlignLeft, fontMetrics().elidedText(name, Qt::ElideRight, at.width()));
        const QRectF r = lane(row);
        p.setPen(Qt::NoPen);
        p.setBrush(palette().color(QPalette::Base));
        p.drawRoundedRect(r, 3, 3);
        if (const QRect clip = clipRect(row); !clip.isEmpty()) {
            p.setBrush(soft);
            p.setPen(accent);
            p.drawRoundedRect(QRectF(clip).adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
        }
        p.fillRect(QRectF(x, r.top(), 1, r.height()), accent);
    }
}

bool TimelineTracks::event(QEvent* event)
{
    if (event->type() == QEvent::ToolTip) { // le nom peut être coupé
        const auto* help = static_cast<QHelpEvent*>(event);
        QToolTip::showText(help->globalPos(), describe(std::clamp(help->pos().y() / kRowHeight, 0, count() - 1)), this);
        return true;
    }
    return QWidget::event(event);
}

// ---------------------------------------------------------------- panneau

TimelinePanel::TimelinePanel(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("timelinePanel"));
    setFocusPolicy(Qt::StrongFocus);
    elapsed_.start();
    clock = [this] { return elapsed_.nsecsElapsed(); };

    pages_ = new QStackedWidget;
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(8, 8, 8, 8);
    outer->addWidget(pages_);

    auto* none = new QLabel(tr("Ouvrez un document pour utiliser le montage."));
    none->setObjectName(QStringLiteral("timelineNotice"));
    none->setAlignment(Qt::AlignCenter);
    none->setWordWrap(true);
    pages_->addWidget(none);

    auto* empty = new QWidget;
    auto* centre = new QVBoxLayout(empty);
    auto* create = create_ = new QPushButton(tr("Créer un montage vidéo"));
    create->setObjectName(QStringLiteral("timelineCreate"));
    auto* defaults = defaults_ = new QLabel(tr("150 images à 30 i/s"));
    defaults->setObjectName(QStringLiteral("timelineDefaults"));
    defaults->setAlignment(Qt::AlignCenter);
    defaults->setWordWrap(true);
    defaults->setEnabled(false);
    centre->addStretch();
    centre->addWidget(create, 0, Qt::AlignHCenter);
    centre->addWidget(defaults);
    centre->addStretch();
    pages_->addWidget(empty);
    connect(create, &QPushButton::clicked, this, [this] { change([](img::Document& d) { return img::createTimeline(d); }); });

    auto* page = new QWidget;
    auto* column = new QVBoxLayout(page);
    column->setContentsMargins(0, 0, 0, 0);
    auto* row = new QHBoxLayout;
    row->setSpacing(4);
    column->addLayout(row);
    const auto button = [row](const char* name, const char* icon, const QString& tip) {
        auto* b = new QToolButton;
        b->setObjectName(QLatin1String(name));
        b->setIcon(icons::get(QLatin1String(icon)));
        b->setToolTip(tip);
        b->setAccessibleName(tip);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::TabFocus);
        row->addWidget(b);
        return b;
    };
    const auto text = [row](const char* name, bool muted, bool mono) {
        auto* l = new QLabel;
        l->setObjectName(QLatin1String(name));
        if (mono) l->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        l->setEnabled(!muted);
        row->addWidget(l);
        return l;
    };
    auto* first = button("timelineFirst", "chevrons-left", tr("Aller à la première image"));
    back_ = button("timelineBack", "step-back", tr("Reculer d'une image (Gauche)"));
    play_ = button("timelinePlay", "play", tr("Lecture/Arrêt (Espace)"));
    forward_ = button("timelineForward", "step-forward", tr("Avancer d'une image (Droite)"));
    stop_ = button("timelineStop", "square", tr("Arrêter"));
    row->addSpacing(8);
    frame_ = text("timelineFrame", false, true);
    row->addSpacing(8);
    time_ = text("timelineTime", true, true);
    row->addStretch();
    delete_ = button("timelineDelete", "trash-2", tr("Supprimer le montage"));
    fps_ = new QToolButton;
    fps_->setObjectName(QStringLiteral("timelineFps"));
    fps_->setAutoRaise(true);
    fps_->setToolTip(tr("Changer la cadence"));
    row->addWidget(fps_);
    connect(fps_, &QToolButton::clicked, this, [this] {
        setPlaying(false);
        emit rateRequested();
    });
    playhead_ = new QSlider(Qt::Horizontal);
    playhead_->setObjectName(QStringLiteral("timelinePlayhead"));
    playhead_->setAccessibleName(tr("Tête de lecture"));
    playhead_->setToolTip(tr("Tête de lecture"));
    playhead_->setPageStep(1);
    column->addWidget(playhead_);
    tracks_ = new TimelineTracks;
    auto* scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFocusPolicy(Qt::NoFocus);
    auto* held = new QWidget;
    auto* stack = new QVBoxLayout(held);
    stack->setContentsMargins(0, 0, 0, 0);
    stack->addWidget(tracks_);
    stack->addStretch();
    scroll->setWidget(held);
    column->addWidget(scroll, 1);
    pages_->addWidget(page);

    connect(play_, &QToolButton::clicked, this, &TimelinePanel::toggle);
    connect(first, &QToolButton::clicked, this, [this] { // PhotoCraft #32234
        setPlaying(false);
        change([](img::Document& d) { return img::setTimelineFrame(d, 0); });
    });
    connect(stop_, &QToolButton::clicked, this, &TimelinePanel::stopButton);
    connect(back_, &QToolButton::clicked, this, [this] { step(-1); });
    connect(forward_, &QToolButton::clicked, this, [this] { step(1); });
    connect(delete_, &QToolButton::clicked, this, [this] {
        setPlaying(false);
        change(&img::deleteTimeline);
    });
    connect(playhead_, &QSlider::sliderPressed, this, [this] { setPlaying(false); });
    connect(playhead_, &QSlider::valueChanged, this, &TimelinePanel::seek);

    timer_ = new QTimer(this);
    timer_->setSingleShot(true);
    timer_->setTimerType(Qt::PreciseTimer);
    connect(timer_, &QTimer::timeout, this, &TimelinePanel::advance);
    refresh();
}

void TimelinePanel::setSession(Session* session)
{
    if (session_ == session) return;
    setPlaying(false);
    if (session_) disconnect(session_, nullptr, this, nullptr);
    session_ = session;
    if (session_) {
        connect(session_, &Session::timelineChanged, this, &TimelinePanel::refresh);
        connect(session_, &Session::layersChanged, this, &TimelinePanel::refresh);
        connect(session_, &Session::historyChanged, this, &TimelinePanel::refresh); // nom d'un calque, arrière-plan devenu calque
    }
    refresh();
}

void TimelinePanel::refresh()
{
    const img::Timeline* t = session_ && session_->doc().timeline ? &*session_->doc().timeline : nullptr;
    pages_->setCurrentIndex(t ? 2 : session_ ? 1 : 0);
    if (!t) {
        // Les Couleurs indexées et le Bitmap n'ont pas de calques, donc pas de pistes (PhotoCraft #32230)
        const auto mode = session_ ? session_->doc().color.format.mode : img::ColorMode::Rgb;
        const bool refused = mode == img::ColorMode::Indexed || mode == img::ColorMode::Bitmap;
        create_->setEnabled(!refused);
        defaults_->setText(refused ? session_->layerModeRefusal() : tr("150 images à 30 i/s"));
        return setPlaying(false);
    }
    fps_->setText(tr("%1 i/s").arg(static_cast<double>(t->fps), 0, 'f', t->fps == std::floor(t->fps) ? 0 : 2));
    {
        const QSignalBlocker block(playhead_);
        playhead_->setRange(0, t->duration - 1);
    }
    playhead_->setVisible(t->duration > 1);
    tracks_->setTracks(img::timelineTracks(session_->doc()), t->duration);
    refreshHead();
}

void TimelinePanel::refreshHead()
{
    const img::Timeline& t = *session_->doc().timeline;
    frame_->setText(tr("Image %1 / %2").arg(t.current + 1).arg(t.duration));
    time_->setText(tr("%1 s").arg(locale().toString(t.time(), 'f', 2)));
    const QSignalBlocker block(playhead_);
    playhead_->setValue(t.current);
    tracks_->setCurrent(t.current);
}

bool TimelinePanel::change(const std::function<bool(img::Document&)>& edit)
{
    return session_ && (!ready || ready()) && session_->changeTimeline(edit);
}

double TimelinePanel::position() const
{
    const img::Timeline& t = *session_->doc().timeline;
    const double length = t.duration / static_cast<double>(t.fps);
    return std::fmod(startedFrom_ + static_cast<double>(clock() - startedAt_) * 1e-9, length);
}

void TimelinePanel::setPlaying(bool on)
{
    if (playing_ != on) {
        playing_ = on;
        play_->setIcon(icons::get(on ? QStringLiteral("pause") : QStringLiteral("play")));
    }
    if (!on) return timer_->stop();
    startedAt_ = clock();
    startedFrom_ = session_->doc().timeline->time();
    schedule();
}

// La prochaine image à son heure exacte : la lecture ne prend pas de retard, elle saute des images s'il le faut
void TimelinePanel::schedule()
{
    const double fps = static_cast<double>(session_->doc().timeline->fps), at = position();
    timer_->start(std::clamp(static_cast<int>(std::ceil(((std::floor(at * fps + 1e-6) + 1) / fps - at) * 1000)), 1, 10'000'000));
}

void TimelinePanel::advance()
{
    if (!playing_ || !session_ || !session_->doc().timeline) return;
    const img::Timeline& t = *session_->doc().timeline;
    // Sous une boîte, un aperçu ou un tracé, la tête attend sur son image, et l'horloge avec elle : la lecture repart de
    // là sans sauter d'images (PhotoCraft #30095)
    if ((ready && !ready()) || session_->previewing() || QApplication::activeModalWidget()) {
        startedAt_ = clock();
        startedFrom_ = t.time();
        return schedule();
    }
    const int frame = std::clamp(static_cast<int>(std::floor(position() * static_cast<double>(t.fps) + 1e-6)), 0, t.duration - 1);
    if (frame != t.current) change([frame](img::Document& d) { return img::setTimelineFrame(d, frame); });
    if (playing_) schedule();
}

void TimelinePanel::stop() { setPlaying(false); }

void TimelinePanel::toggle()
{
    if (session_ && session_->doc().timeline) setPlaying(!playing_);
}

void TimelinePanel::stopButton()
{
    if (playing_) setPlaying(false); // le premier appui s'arrête ici, le second revient au début
    else change([](img::Document& d) { return img::setTimelineFrame(d, 0); });
}

void TimelinePanel::step(int delta)
{
    setPlaying(false);
    change([delta](img::Document& d) { return img::stepTimeline(d, delta); });
}

void TimelinePanel::seek(int frame)
{
    setPlaying(false);
    if (!change([frame](img::Document& d) { return img::setTimelineFrame(d, frame); }) && session_ && session_->doc().timeline) refreshHead();
}

void TimelinePanel::keyPressEvent(QKeyEvent* event)
{
    if (event->modifiers() == Qt::NoModifier && session_ && session_->doc().timeline) {
        if (event->key() == Qt::Key_Space) {
            if (!event->isAutoRepeat()) toggle();
            return;
        }
        if (event->key() == Qt::Key_Left || event->key() == Qt::Key_Right) return step(event->key() == Qt::Key_Left ? -1 : 1);
    }
    QWidget::keyPressEvent(event);
}

void TimelinePanel::hideEvent(QHideEvent* event)
{
    if (!event->spontaneous()) setPlaying(false); // panneau fermé ; une fenêtre réduite, elle, continue
    QWidget::hideEvent(event);
}
