#include "channelspanel.h"

#include "actionrecorder.h"

#include "channeldialogs.h"
#include "colordialogs.h"
#include "deletekey.h"
#include "escapewatch.h"
#include "icons.h"
#include "imagedialogs.h"
#include "samerows.h"
#include "session.h"

#include "core/channels.h"
#include "core/channelshortcuts.h"

#include <QApplication>
#include <QBoxLayout>
#include <QListWidget>
#include <optional>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <utility>

namespace {

img::Mask::Op operationFrom(Qt::KeyboardModifiers mods)
{
    const bool shift = mods & Qt::ShiftModifier, alt = mods & Qt::AltModifier;
    return shift && alt ? img::Mask::Op::Intersect : shift ? img::Mask::Op::Add : alt ? img::Mask::Op::Subtract : img::Mask::Op::Replace;
}

constexpr int kVisibleRole = Qt::UserRole + 1;
constexpr int kShortcutRole = Qt::UserRole + 2;
constexpr int kTargetRole = Qt::UserRole + 3;
constexpr int kItalicRole = Qt::UserRole + 4; // couche provisoire (masque de fusion) : nom en italique
constexpr int kEyeWidth = 30, kThumbW = 44, kThumbH = 34, kRowHeight = 42;

// Vignettes de l'image : une ligne du document par ligne de vignette (sur blanc là où elle est transparente)
struct Samples {
    int w = 0, h = 0, colors = 0;
    std::vector<uint8_t> rgb;  // w × h × 3
    std::vector<float> tones;  // w × h × colors : les couches de couleur
};
Samples sampleImage(const img::Document& doc)
{
    Samples s;
    const double scale = std::min(kThumbW / double(doc.width()), kThumbH / double(doc.height()));
    s.w = std::max(1, int(doc.width() * scale));
    s.h = std::max(1, int(doc.height() * scale));
    s.colors = img::panelColors(doc);
    const bool plain = doc.color.format.plainRgb8(); // les tons sont ceux de l'image
    const auto n = static_cast<size_t>(s.colors);
    s.rgb.resize(static_cast<size_t>(s.w) * s.h * 3);
    s.tones.resize(static_cast<size_t>(s.w) * s.h * n);
    std::vector<uint8_t> row(static_cast<size_t>(doc.width()) * 4);
    std::vector<float> tones(static_cast<size_t>(doc.width()) * n);
    for (int y = 0; y < s.h; ++y) {
        std::fill(row.begin(), row.end(), uint8_t(0));
        const img::Rect line{0, int((y + 0.5) / scale), doc.width(), 1};
        doc.composite(line, row.data(), doc.width() * 4);
        if (n && !plain) img::channelTones(doc, line, tones.data());
        for (int x = 0; x < s.w; ++x) {
            const auto from = static_cast<size_t>(std::min(doc.width() - 1, int((x + 0.5) / scale))), to = static_cast<size_t>(y) * s.w + x;
            const uint8_t* p = row.data() + from * 4;
            for (size_t k = 0; k < 3; ++k) s.rgb[to * 3 + k] = static_cast<uint8_t>(p[k] + 255 - p[3]);
            for (size_t k = 0; k < n; ++k) s.tones[to * n + k] = plain ? s.rgb[to * 3 + k] / 255.f : tones[from * n + k];
        }
    }
    return s;
}

QPixmap imageThumbnail(const Samples& s, int channel, const img::DocumentColor& color)
{
    QImage im(s.w, s.h, QImage::Format_RGB32);
    for (int y = 0; y < s.h; ++y)
        for (int x = 0; x < s.w; ++x) {
            const size_t at = static_cast<size_t>(y) * s.w + x;
            const uint8_t* v = s.rgb.data() + at * 3;
            const int g = channel < 0 ? 0 : static_cast<int>(std::lround(s.tones[at * static_cast<size_t>(s.colors) + static_cast<size_t>(channel)] * 255));
            const auto tint = img::channelTint(color.format.mode, channel, static_cast<uint8_t>(g));
            im.setPixel(x, y, channel < 0 ? qRgb(v[0], v[1], v[2]) : qRgb(tint[0], tint[1], tint[2]));
        }
    if (channel < 0) { // l'image telle que l'écran la montre (profil du document) ; une couche seule reste ses valeurs
        im = im.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
        colorui::toScreen(color, im);
    }
    return QPixmap::fromImage(im);
}

// Vignette d'un masque (couche alpha ou masque de fusion) en gris ; ink : une encre, sombre là où il y en a
QPixmap maskThumbnail(const img::Document& doc, const img::LayerMask& m, bool ink = false)
{
    const double scale = std::min(kThumbW / double(doc.width()), kThumbH / double(doc.height()));
    const int w = std::max(1, int(doc.width() * scale)), h = std::max(1, int(doc.height() * scale));
    QImage im(w, h, QImage::Format_RGB32);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t v = 0;
            img::readMaskRow(m, int((x + 0.5) / scale), int((y + 0.5) / scale), 1, &v);
            if (ink) v = static_cast<uint8_t>(255 - v);
            im.setPixel(x, y, qRgb(v, v, v));
        }
    return QPixmap::fromImage(im);
}

class ChannelDelegate : public QStyledItemDelegate {
public:
    using Clicked = std::function<void(int row, QMouseEvent* e, bool eye, bool thumb, bool dbl)>;
    ChannelDelegate(QObject* parent, Clicked clicked) : QStyledItemDelegate(parent), clicked_(std::move(clicked)) {}

    static QRect thumbBox(const QRect& r) { return {r.left() + kEyeWidth + 6, r.center().y() - kThumbH / 2, kThumbW, kThumbH}; }
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return {120, kRowHeight}; }

    void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& index) const override
    {
        const QRect r = opt.rect;
        const bool target = index.data(kTargetRole).toBool();
        p->fillRect(r, target ? QColor(82, 82, 82) : QColor(50, 50, 50));
        p->setPen(QColor(30, 30, 30));
        p->drawLine(r.bottomLeft(), r.bottomRight());
        p->drawLine(r.left() + kEyeWidth, r.top(), r.left() + kEyeWidth, r.bottom());
        if (index.data(kVisibleRole).toBool())
            p->drawPixmap(r.left() + (kEyeWidth - 16) / 2, r.center().y() - 8, icons::pixmap(QStringLiteral("eye"), 16, QColor(0xd2, 0xd2, 0xd6)));
        const QPixmap thumb = index.data(Qt::DecorationRole).value<QPixmap>();
        const QRect box = thumbBox(r);
        const QRect t(box.center().x() - thumb.width() / 2, box.center().y() - thumb.height() / 2, thumb.width(), thumb.height());
        p->drawPixmap(t.topLeft(), thumb);
        p->setPen(QColor(30, 30, 30));
        p->drawRect(t.adjusted(-1, -1, 0, 0));
        p->setPen(QColor(0xdc, 0xdc, 0xde));
        const QString shortcut = index.data(kShortcutRole).toString();
        const int sw = QFontMetrics(opt.font).horizontalAdvance(shortcut) + 10;
        const QRect name(box.right() + 9, r.top(), r.right() - box.right() - 9 - sw, r.height());
        QFont f = opt.font;
        f.setItalic(index.data(kItalicRole).toBool());
        p->setFont(f);
        p->drawText(name, Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(f).elidedText(index.data().toString(), Qt::ElideRight, name.width()));
        p->setFont(opt.font);
        p->setPen(QColor(0xa0, 0xa0, 0xa4));
        p->drawText(QRect(r.right() - sw, r.top(), sw - 6, r.height()), Qt::AlignVCenter | Qt::AlignRight, shortcut);
    }

    bool editorEvent(QEvent* e, QAbstractItemModel*, const QStyleOptionViewItem& opt, const QModelIndex& index) override
    {
        if (e->type() != QEvent::MouseButtonPress && e->type() != QEvent::MouseButtonDblClick) return false;
        auto* me = static_cast<QMouseEvent*>(e);
        if (me->button() != Qt::LeftButton) return false;
        const bool eye = me->position().x() < opt.rect.left() + kEyeWidth;
        const bool thumb = thumbBox(opt.rect).contains(me->position().toPoint());
        const bool dbl = e->type() == QEvent::MouseButtonDblClick;
        // Double-clic sur le nom : renommage par l'éditeur de la liste (couches alpha seulement)
        if (dbl && !eye && !thumb) return false;
        clicked_(index.row(), me, eye, thumb, dbl);
        return true;
    }

    void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& opt, const QModelIndex&) const override
    {
        const QRect box = thumbBox(opt.rect);
        editor->setGeometry(box.right() + 9, opt.rect.center().y() - 12, opt.rect.right() - box.right() - 60, 24);
    }

private:
    Clicked clicked_;
};

QToolButton* button(const char* icon, const QString& tip, const char* name)
{
    auto* b = new QToolButton;
    b->setIcon(icons::get(QLatin1String(icon)));
    b->setIconSize({16, 16});
    b->setToolTip(tip);
    b->setAutoRaise(true);
    b->setObjectName(QLatin1String(name));
    return b;
}

} // namespace

ChannelsPanel::~ChannelsPanel() = default;

ChannelsPanel::ChannelsPanel(QWidget* parent) : QWidget(parent)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 4, 0, 0);
    root->setSpacing(4);
    list_ = new QListWidget;
    list_->setObjectName(QStringLiteral("channelList"));
    list_->setFrameShape(QFrame::NoFrame);
    list_->setStyleSheet(QStringLiteral("QListWidget { background: #323232; border: none; }"));
    list_->setEditTriggers(QAbstractItemView::DoubleClicked);
    list_->setSelectionMode(QAbstractItemView::NoSelection);
    list_->setItemDelegate(new ChannelDelegate(list_, [this](int row, QMouseEvent* e, bool eye, bool thumb, bool dbl) {
        const Qt::KeyboardModifiers mods = e->modifiers();
        QTimer::singleShot(0, this, [this, row, mods, eye, thumb, dbl, serial = orderSerial_] {
            if (!session_ || serial != orderSerial_) return;
            const int c = channelOfRow(row);
            if (eye) {
                if (dbl) return;
                setEye(row, !list_->item(row)->data(kVisibleRole).toBool());
            } else if (dbl && thumb && c == kMask) {
                if (aimMask(maskOfRow(row))) emit maskOptionsRequested();
            } else if (dbl && alphaOf(c) >= 0 && (thumb || session_->doc().channels[static_cast<size_t>(alphaOf(c))].quickMask)) {
                emit optionsRequested(alphaOf(c));
            } else if (!dbl) {
                click(row, mods);
            }
        });
    }));
    root->addWidget(list_, 1);
    list_->viewport()->installEventFilter(this);
    // La couche alpha choisie part, même avec une sélection ; le mode Masque reste, et la touche agit comme dans l'image. Les
    // couches de couleur et le masque du calque n'y répondent pas (PhotoCraft #28364)
    new DeleteKey(list_, [this](bool press) {
        if (!session_) return false;
        const int k = session_->alphaRow();
        const bool quick = session_->quickMaskTargeted();
        if (k < 0 && !quick) return false;
        if (press && quick) emit deletePressed();
        else if (press && session_->deleteChannel(session_->alphaTarget())) recorder::add({.kind = recorder::Kind::DeleteChannel});
        return true;
    });
    dropLine_ = new QWidget(list_->viewport());
    dropLine_->setObjectName(QStringLiteral("channelDropLine"));
    dropLine_->setStyleSheet(QStringLiteral("background: #4a90e2;"));
    dropLine_->hide();
    // Clic droit sur une couche : le menu de Photoshop
    list_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(list_, &QWidget::customContextMenuRequested, this, [this](QPoint pos) {
        if (!session_) return;
        QMenu menu;
        fillMenu(menu, list_->indexAt(pos).row());
        if (contextChoice_ >= 0) { // tests : sans ouvrir le menu
            const QList<QAction*> actions = menu.actions();
            QAction* a = actions.value(contextChoice_);
            contextChoice_ = -1;
            if (a && a->isEnabled()) a->trigger();
            return;
        }
        menu.exec(list_->viewport()->mapToGlobal(pos));
    });
    auto* foot = new QHBoxLayout;
    foot->setContentsMargins(6, 2, 6, 4);
    foot->addStretch();
    load_ = button("circle-dashed", tr("Récupérer la couche comme sélection"), "loadChannel");
    save_ = button("circle-dot", tr("Mémoriser la sélection comme couche"), "saveChannel");
    add_ = button("square-plus", tr("Créer une couche"), "newChannel");
    remove_ = button("trash-2", tr("Supprimer la couche actuelle"), "deleteChannel");
    for (QToolButton* b : {load_, save_, add_, remove_}) foot->addWidget(b);
    for (QToolButton* b : {load_, save_, add_}) b->installEventFilter(this);
    root->addLayout(foot);

    // Maj, Alt et Maj+Alt ajoutent, soustraient et intersectent, comme sur la vignette d'une ligne (PhotoCraft #29065)
    connect(load_, &QToolButton::clicked, this, [this] {
        if (!session_) return;
        const img::Mask::Op op = operationFrom(std::exchange(addMods_, {}));
        if (maskRow_ && session_->editingMask() && session_->alphaTarget() < 0) {
            session_->selectFromLayer(session_->doc().active(), true, op);
            recorder::add({.kind = recorder::Kind::LoadChannel, .v = {double(op), recorder::Op::LayerMask}});
        } else if (session_->alphaRow() >= 0) {
            if (!session_->loadSelection(Session::SelectionSource::Channel, session_->alphaTarget(), false, op)) return;
            recorder::add({.kind = recorder::Kind::LoadChannel, .v = {double(op), recorder::Op::Target}});
        } else { // la composite, ou la première couleur ciblée : comme Ctrl + clic sur sa ligne (PhotoCraft)
            const int c = session_->allColorsTargeted() ? -1 : std::countr_zero(session_->colorTarget());
            if (!session_->selectionFromColorChannel(c, op)) return;
            recorder::add({.kind = recorder::Kind::LoadChannel, .v = {double(op), recorder::Op::Composite, 0, double(c + 1)}});
        }
        warnIfOutlineHidden(this, session_->doc().selection(), true);
    });
    connect(save_, &QToolButton::clicked, this, [this] {
        if (std::exchange(addMods_, {}) & Qt::AltModifier) {
            emit saveSelectionRequested();
            return;
        }
        if (session_ && session_->saveSelection(-1, QString(), img::Mask::Op::Replace)) recorder::add({.kind = recorder::Kind::SaveSelection});
    });
    connect(add_, &QToolButton::clicked, this, [this] {
        if (!session_) return;
        const bool alt = addMods_ & Qt::AltModifier;
        const bool spot = addMods_ == Qt::ControlModifier; // Ctrl : la boîte d'une couche de ton direct (PhotoCraft 695036a728)
        addMods_ = {};
        if (spot) {
            if (session_->canNewSpot()) emit newSpotRequested();
        } else if (alt) emit newChannelRequested(); // Alt : la boîte d'abord
        else if (const img::AlphaChannel fresh = newChannelStart(QString()); session_->newChannel(fresh)) {
            recorder::add({.kind = recorder::Kind::NewChannel, .v = {double(fresh.selectedAreas), fresh.color[0], fresh.color[1], fresh.color[2], std::round(fresh.opacity * 100)}});
        }
    });
    connect(remove_, &QToolButton::clicked, this, [this] {
        if (session_ && maskRow_ && session_->editingMask() && session_->alphaTarget() < 0) {
            emit deleteMaskRequested();
            return;
        }
        if (session_ && session_->alphaRow() >= 0 && session_->deleteChannel(session_->alphaTarget())) recorder::add({.kind = recorder::Kind::DeleteChannel});
    });
    connect(list_, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        if (building_ || !session_) return;
        const int c = channelOfRow(list_->row(item));
        const int k = alphaOf(c);
        if (k < 0) return;
        img::AlphaChannel o = session_->doc().channels[static_cast<size_t>(k)];
        const std::string name = item->text().trimmed().toStdString();
        if (name.empty() || name == o.name) {
            rebuild();
            return;
        }
        const std::string old = std::exchange(o.name, name);
        const bool own = k == session_->alphaRow();
        session_->setChannelOptions(k, o, o.spot ? tr("Options de couche de ton direct") : tr("Options de couche"));
        if (!own) recorder::add({.kind = recorder::Kind::SelectChannel, .text = old});
        recorder::add({.kind = recorder::Kind::RenameChannel, .text = name});
    });
    rebuild();
}

void ChannelsPanel::setSession(Session* session)
{
    if (session_ == session) return;
    // Un glisser en cours finit avec son document
    if (eyeRow_ >= 0 || dragRow_ >= 0) eyesDropped_ = true;
    eyeRow_ = dragRow_ = -1;
    eyeEscape_.reset();
    if (std::exchange(dragging_, false)) {
        dropLine_->hide();
        list_->viewport()->unsetCursor();
    }
    ++orderSerial_; // le clic qui n'aurait pas encore agi
    if (session_) disconnect(session_, nullptr, this, nullptr);
    session_ = session;
    if (session_) {
        // Plusieurs signaux d'une même action : une seule reconstruction
        for (auto signal : {&Session::layersChanged, &Session::historyChanged, &Session::selectionChanged})
            connect(session_, signal, this, &ChannelsPanel::scheduleRebuild);
    }
    rebuild();
}

int ChannelsPanel::alphaOf(int channel) const
{
    if (!session_ || channel < 0) return -1;
    const int k = channel - img::alphaBase(session_->doc());
    return k >= 0 && k < static_cast<int>(session_->doc().channels.size()) ? k : -1;
}

// Une nouvelle couche, une touche de couche ou une commande : la liste défile jusqu'à la ligne devenue active. Une autre
// image, une couche supprimée ou déplacée la laissent où elle est (PhotoCraft #29241)
void ChannelsPanel::reveal()
{
    Shown now{.session = session_, .active = -2, .name = {}, .channels = {}};
    const int row = targetRow();
    now.active = channelOfRow(row);
    for (const img::AlphaChannel& c : session_->doc().channels) now.channels.push_back(c.name);
    const int k = alphaOf(now.active);
    if (k >= 0) now.name = now.channels[static_cast<size_t>(k)];
    const Shown before = std::exchange(shown_, now);
    if (row < 0 || before.session != now.session || before.active == now.active) return;
    const auto holds = [](const Shown& s, const std::string& n) { return std::count(s.channels.begin(), s.channels.end(), n); };
    // C'est la couche active qui doit avoir disparu, pas une autre avant elle
    const bool deleted = now.active == -1 && !before.name.empty() && holds(now, before.name) < holds(before, before.name);
    const bool renumbered = k >= 0 && now.channels != before.channels && now.name == before.name && holds(before, now.name) == 1 && holds(now, now.name) == 1 &&
                            std::all_of(now.channels.begin(), now.channels.end(), [&](const std::string& n) { return holds(before, n) > 0; });
    if (!deleted && !renumbered) list_->scrollToItem(list_->item(row));
}

// Œil du masque : la surimpression, ou l'image ; celui du composite sur le masque seul en gris : la surimpression (PhotoCraft)
void ChannelsPanel::setEye(int row, bool on)
{
    const int c = channelOfRow(row);
    if (c == kMask) {
        if (on && maskOfRow(row) != session_->doc().chosenMaskIndex() && !aimMask(maskOfRow(row))) return; // la vue montre le masque choisi
        session_->setMaskView(on ? 2 : 0);
    } else if (c == -1 && session_->maskView() == 1) session_->setMaskView(2);
    else {
        session_->setChannelVisible(c, on);
        const int k = alphaOf(c);
        recorder::add(k >= 0 ? recorder::Op{.kind = recorder::Kind::ShowChannel, .v = {double(on)}, .text = session_->doc().channels[static_cast<size_t>(k)].name}
                             : recorder::Op{.kind = recorder::Kind::ColorChannel, .v = {double(c), double(on)}});
    }
}

std::vector<bool> ChannelsPanel::eyes() const
{
    std::vector<bool> on;
    const img::Document& doc = session_->doc();
    for (int row = 0; row < static_cast<int>(rows_.size()); ++row) {
        const int c = channelOfRow(row), k = alphaOf(c);
        on.push_back(k >= 0 ? doc.channels[static_cast<size_t>(k)].visible : c >= 0 && c < img::panelColors(doc) && doc.colorShown[static_cast<size_t>(c)]);
    }
    return on;
}

// Les yeux à montrer d'abord : il en reste toujours un pendant que les autres se referment
void ChannelsPanel::restoreEyes()
{
    eyeEscape_.reset();
    eyeRow_ = -1;
    eyesDropped_ = true;
    ++orderSerial_; // le clic qui n'aurait pas encore agi
    if (!session_ || eyesBefore_.size() != rows_.size()) return;
    const std::vector<bool> before = eyesBefore_;
    for (const bool on : {true, false}) {
        if (!on) session_->setMaskView(maskViewBefore_);
        const std::vector<bool> now = eyes();
        for (int row = 0; row < static_cast<int>(before.size()); ++row)
            if (before[static_cast<size_t>(row)] == on && now[static_cast<size_t>(row)] != on) setEye(row, on);
    }
}

bool ChannelsPanel::aimMask(int k)
{
    if (!session_->hasMask() || k < 0 || k >= session_->doc().activeLayer()->mask->count()) return false;
    if (session_->alphaTarget() >= 0) session_->selectChannel(-1, false);
    const bool other = k != session_->doc().chosenMaskIndex();
    session_->chooseMask(k);
    session_->maskChosenInChannels();
    if (other) recorder::maskEdit(recorder::Op::MaskChosen, 0, k);
    else recorder::add({.kind = recorder::Kind::TargetMask, .v = {1}});
    return true;
}

void ChannelsPanel::click(int row, Qt::KeyboardModifiers mods)
{
    if (!session_) return;
    const int c = channelOfRow(row);
    if (c == kMask) {
        // Le masque de fusion : Ctrl + clic en fait la sélection, un clic le cible
        if (mods & Qt::ControlModifier) {
            const img::Mask::Op op = operationFrom(mods);
            const int k = maskOfRow(row);
            if (k != session_->doc().chosenMaskIndex() && !aimMask(k)) return;
            session_->selectFromLayer(session_->doc().active(), true, op);
            const int rank = session_->hasMask() && session_->doc().activeLayer()->mask->count() > 1 ? k + 1 : 0;
            recorder::add({.kind = recorder::Kind::LoadChannel, .v = {double(op), recorder::Op::LayerMask, 0, double(rank)}});
            warnIfOutlineHidden(this, session_->doc().selection(), true);
            return;
        }
        aimMask(maskOfRow(row));
        return;
    }
    if (mods & Qt::ControlModifier) {
        // Ctrl + clic : sélection d'après la couche (la composite : la luminosité ; une couleur : ses valeurs)
        const img::Mask::Op op = operationFrom(mods);
        const int k = alphaOf(c);
        if (k >= 0) {
            if (session_->loadSelection(Session::SelectionSource::Channel, k, false, op))
                recorder::add({.kind = recorder::Kind::LoadChannel, .v = {double(op), recorder::Op::Channel}, .text = session_->doc().channels[static_cast<size_t>(k)].name});
        } else if (session_->selectionFromColorChannel(c, op)) {
            recorder::add({.kind = recorder::Kind::LoadChannel, .v = {double(op), recorder::Op::Composite, 0, double(c + 1)}});
        }
        warnIfOutlineHidden(this, session_->doc().selection(), true); // aucun pixel à plus de 50 % (PhotoCraft #29168)
        return;
    }
    const bool add = mods & Qt::ShiftModifier;
    session_->selectChannel(c, add);
    const int k = alphaOf(c);
    if (k >= 0) recorder::add({.kind = recorder::Kind::SelectChannel, .v = {0, 0, double(add)}, .text = session_->doc().channels[static_cast<size_t>(k)].name});
    else recorder::add({.kind = recorder::Kind::SelectChannel, .v = {double(c), double(session_->doc().color.format.mode), double(add)}});
    if (alphaOf(c) < 0) session_->setEditingMask(false); // le composite ou une couleur : la cible redevient les pixels
}

void ChannelsPanel::setShortcutLayout(img::ChannelKeys layout)
{
    if (layout_ == layout) return;
    layout_ = layout;
    scheduleRebuild();
}

void ChannelsPanel::rebuild()
{
    building_ = true;
    const int scrolled = list_->verticalScrollBar()->value();
    rows_.clear();
    const bool on = session_ != nullptr;
    setEnabled(on);
    if (!on) {
        list_->clear();
        building_ = false;
        return;
    }
    const img::Document& doc = session_->doc();
    const uint8_t targets = session_->colorTarget();
    const int colors = img::panelColors(doc);
    const auto shortcut = [&](int slot) {
        // En gris, Ctrl+1 et Ctrl+~ mènent tous les deux à la composite. La ligne montre Ctrl+1.
        for (int digit = 1; digit <= 9; ++digit)
            if (img::channelSlot(layout_, digit) == slot) return QStringLiteral("Ctrl+%1").arg(digit);
        return img::channelSlot(layout_, 0) == slot ? QStringLiteral("Ctrl+~") : QString();
    };
    std::optional<SameRows> same(list_);
    const img::Layer* active = doc.activeLayer();
    maskRow_ = active && active->mask;
    const bool gray = session_->maskView() == 1, maskTarget = maskRow_ && session_->editingMask() && session_->alphaTarget() < 0;
    // Vignettes de l'image : seulement quand le panneau est visible (recalculées à son ouverture)
    const Samples samples = isVisible() ? sampleImage(doc) : Samples{};
    QStringList names = colorChannelNames(doc.color.format.mode);
    // La couche d'un document en Bichromie porte le nom de ses encres : une ou deux (PhotoCraft #30456)
    if (doc.color.format.mode == img::ColorMode::Duotone && doc.color.duotone && names.size() == 1) {
        const size_t inks = doc.color.duotone->inks.size();
        if (inks == 1) names[0] = tr("Monochrome");
        else if (inks == 2) names[0] = tr("Bichromie");
    }
    for (int c = img::hasComposite(doc) ? -1 : 0; c < colors; ++c) { // Multicouche : ses encres seules
        auto* it = same->next(c < 0 ? compositeChannelName(doc.color.format.mode) : names[c]);
        rows_.push_back(c);
        it->setFlags(it->flags() & ~Qt::ItemIsEditable);
        it->setData(kVisibleRole, !gray && (c < 0 ? img::allColorsShown(doc) : doc.colorShown[static_cast<size_t>(c)]));
        it->setData(kTargetRole, !maskTarget && (c < 0 ? session_->allColorsTargeted() : bool(targets & (1 << c))));
        it->setData(kShortcutRole, shortcut(c + 3));
        if (!samples.rgb.empty()) it->setData(Qt::DecorationRole, imageThumbnail(samples, c, doc.color));
    }
    firstMask_ = same->used();
    const int masks = maskRow_ ? active->mask->count() : 0;
    for (int m = 0; m < masks; ++m) { // masques composés : une ligne chacun, nommée comme dans le panneau Calques
        const img::LayerMask& mask = active->mask->at(m);
        const QString layer = QString::fromStdString(active->name);
        const bool chosen = m == doc.chosenMaskIndex();
        auto* it = same->next(masks == 1 ? tr("%1 Masque").arg(layer) : tr("%1 : %2").arg(layer, Session::maskName(mask, m)));
        rows_.push_back(kMask);
        it->setFlags(it->flags() & ~Qt::ItemIsEditable);
        it->setData(kItalicRole, true);
        it->setData(kVisibleRole, chosen && session_->maskView() != 0);
        it->setData(kTargetRole, chosen && maskTarget);
        if (chosen) it->setData(kShortcutRole, QStringLiteral("\\")); // le masque en surimpression (PhotoCraft #29107)
        it->setData(Qt::DecorationRole, maskThumbnail(doc, mask));
    }
    for (size_t k = 0; k < doc.channels.size(); ++k) {
        const img::AlphaChannel& a = doc.channels[k];
        auto* it = same->next(QString::fromStdString(a.name));
        rows_.push_back(img::alphaBase(doc) + static_cast<int>(k));
        it->setFlags(it->flags() | Qt::ItemIsEditable);
        it->setData(kVisibleRole, a.visible);
        it->setData(kTargetRole, session_->allInks() ? a.spot : session_->alphaTarget() == static_cast<int>(k) || session_->jointAlpha() == static_cast<int>(k));
        if (!a.quickMask || (layout_ == img::ChannelKeys::Standard && ((colors == 3 && doc.color.format.mode == img::ColorMode::Rgb && k == 0) || !img::hasComposite(doc))))
            it->setData(kShortcutRole, shortcut(colors + 3 + static_cast<int>(k)));
        // Un ton direct et le mode Masque en italique, mais pas les encres d'un document Multicouche, qui sont son image (PhotoCraft)
        it->setData(kItalicRole, a.quickMask || (a.spot && img::hasComposite(doc)));
        QPixmap thumb = maskThumbnail(doc, a.plane, a.spot);
        if (a.spot) { // son encre, dans le coin de la vignette
            const int side = std::max(4, static_cast<int>(std::lround(std::min(thumb.width(), thumb.height()) * 0.3)));
            QPainter(&thumb).fillRect(thumb.width() - side, thumb.height() - side, side, side, QColor::fromRgbF(a.color[0], a.color[1], a.color[2]));
        }
        it->setData(Qt::DecorationRole, thumb);
    }
    same.reset();
    // Toutes les encres d'un document Multicouche ne sont pas une couche à charger ni à supprimer (PhotoCraft #19850)
    load_->setEnabled(session_->alphaRow() >= 0 || maskTarget || (session_->alphaTarget() < 0 && img::hasComposite(doc) && !session_->allInks()));
    save_->setEnabled(doc.hasSelection());
    add_->setEnabled(doc.color.format.mode != img::ColorMode::Bitmap); // PhotoCraft : un bitmap n'a pas d'autre couche
    remove_->setEnabled(session_->alphaTarget() >= 0 ? session_->canDeleteChannel(session_->alphaRow()) : maskTarget);
    building_ = false;
    list_->doItemsLayout();
    list_->verticalScrollBar()->setValue(scrolled);
    reveal();
}

void ChannelsPanel::updateThumbnails() { rebuild(); }

void ChannelsPanel::scheduleRebuild()
{
    if (pending_) return;
    pending_ = true;
    QTimer::singleShot(0, this, [this] {
        pending_ = false;
        rebuild();
    });
}

bool ChannelsPanel::eventFilter(QObject* watched, QEvent* e)
{
    if ((watched == add_ || watched == load_ || watched == save_) && (e->type() == QEvent::MouseButtonPress || e->type() == QEvent::MouseButtonRelease))
        addMods_ = static_cast<QMouseEvent*>(e)->modifiers();
    if (watched != list_->viewport()) return QWidget::eventFilter(watched, e);
    switch (e->type()) {
    case QEvent::MouseButtonPress: {
        auto* me = static_cast<QMouseEvent*>(e);
        dragging_ = eyesDropped_ = false;
        dragRow_ = eyeRow_ = -1;
        if (me->button() != Qt::LeftButton || !session_ || me->modifiers() != Qt::NoModifier) break;
        const int row = list_->indexAt(me->position().toPoint()).row();
        if (row >= 0 && me->position().x() < kEyeWidth) { // l'appui bascule cet œil ; le glisser donne son état aux suivants
            eyeRow_ = row;
            eyeOn_ = !list_->item(row)->data(kVisibleRole).toBool();
            eyesBefore_ = eyes();
            maskViewBefore_ = session_->maskView();
            eyeEscape_ = std::make_unique<EscapeWatch>([this] { restoreEyes(); });
        }
        if (row >= 0 && me->position().x() >= kEyeWidth) {
            dragRow_ = row;
            dragFrom_ = me->position().toPoint();
        }
        break;
    }
    case QEvent::MouseMove: {
        if (auto* me = static_cast<QMouseEvent*>(e); eyeRow_ >= 0 && session_) {
            const int row = list_->indexAt(me->position().toPoint()).row();
            if (!(me->buttons() & Qt::LeftButton)) {
                eyeRow_ = -1;
                eyeEscape_.reset();
            } else if (row >= 0 && row != eyeRow_) {
                eyeRow_ = row;
                if (list_->item(row)->data(kVisibleRole).toBool() != eyeOn_) setEye(row, eyeOn_);
            }
            return true;
        }
        if (eyesDropped_ && static_cast<QMouseEvent*>(e)->buttons() & Qt::LeftButton) return true;
        if (dragRow_ < 0) break;
        auto* me = static_cast<QMouseEvent*>(e);
        const QPoint pos = me->position().toPoint();
        if (!dragging_ && (pos - dragFrom_).manhattanLength() < QApplication::startDragDistance()) break;
        dragging_ = true;
        list_->viewport()->setCursor(Qt::ClosedHandCursor);
        // La couche Masque peut aller sur les boutons, mais reste en fin de liste.
        const int from = alphaOf(channelOfRow(dragRow_));
        const QModelIndex at = list_->indexAt(pos);
        if (from >= 0 && !session_->doc().channels[static_cast<size_t>(from)].quickMask && at.isValid() && alphaOf(channelOfRow(at.row())) >= 0) {
            const QRect r = list_->visualRect(at);
            const int y = pos.y() < r.center().y() ? r.top() : r.bottom() + 1;
            dropLine_->setGeometry(0, y - 1, list_->viewport()->width(), 2);
            dropLine_->show();
            dropLine_->raise();
        } else {
            dropLine_->hide();
        }
        return true;
    }
    case QEvent::MouseButtonRelease: {
        eyeRow_ = -1;
        eyeEscape_.reset();
        eyesDropped_ = false;
        const bool was = dragging_;
        dragging_ = false;
        dropLine_->hide();
        list_->viewport()->unsetCursor();
        if (was) {
            dropAt(static_cast<QMouseEvent*>(e)->position().toPoint());
            dragRow_ = -1;
            return true;
        }
        dragRow_ = -1;
        break;
    }
    default: break;
    }
    return QWidget::eventFilter(watched, e);
}

void ChannelsPanel::dropAt(QPoint pos)
{
    if (!session_) return;
    const int row = dragRow_, c = channelOfRow(row), k = alphaOf(c);
    ++orderSerial_;
    const QPoint global = list_->viewport()->mapToGlobal(pos);
    const auto over = [&](QToolButton* b) { return b->isVisible() && b->rect().contains(b->mapFromGlobal(global)); };
    // Sur un bouton du bas, comme dans Photoshop
    const std::string dragged = k >= 0 ? session_->doc().channels[static_cast<size_t>(k)].name : std::string();
    if (over(remove_)) {
        if (c == kMask) {
            if (aimMask(maskOfRow(row))) emit deleteMaskRequested();
        } else if (k >= 0 && session_->deleteChannel(k)) recorder::add({.kind = recorder::Kind::DeleteChannel, .text = dragged});
        return;
    }
    if (over(add_)) {
        const QString copy = QString::fromStdString(session_->doc().channelCopyName(list_->item(row)->text().toStdString(), Session::copySuffix()));
        if (!session_->canDuplicateChannel(c)) return;
        if (c == kMask && maskOfRow(row) != session_->doc().chosenMaskIndex() && !aimMask(maskOfRow(row))) return; // la copie vient du masque choisi
        // Avant la copie, qui passe devant le masque temporaire et décale son numéro
        recorder::duplicatedChannel(*session_, c, copy.toStdString(), false, recorder::Op::ThisDocument);
        session_->duplicateChannel(c, copy);
        return;
    }
    if (over(load_)) {
        click(row, Qt::ControlModifier);
        return;
    }
    if (k < 0) return;
    const QModelIndex at = list_->indexAt(pos);
    if (!at.isValid()) return;
    const int target = alphaOf(channelOfRow(at.row()));
    if (target < 0) return;
    // Rang parmi les couches restantes une fois la couche ôtée (PhotoCraft reorder)
    const QRect r = list_->visualRect(at);
    int to = target + (pos.y() < r.center().y() ? 0 : 1);
    if (to > k) --to;
    if (session_->moveChannel(k, to)) recorder::add({.kind = recorder::Kind::MoveChannel, .v = {double(to)}, .text = dragged});
}

void ChannelsPanel::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    scheduleRebuild();
}

void ChannelsPanel::fillPanelMenu(QMenu& menu)
{
    if (session_) fillMenu(menu, targetRow());
}

int ChannelsPanel::targetRow() const
{
    // Toutes les couleurs ciblées, la composite l'est aussi : c'est sa ligne
    if (list_->count() && list_->item(0)->data(kTargetRole).toBool() && channelOfRow(0) == -1) return 0;
    int row = -1;
    for (int i = 0; i < list_->count(); ++i) {
        if (!list_->item(i)->data(kTargetRole).toBool()) continue;
        if (row >= 0) return -1;
        row = i;
    }
    return row;
}

void ChannelsPanel::fillMenu(QMenu& menu, int row)
{
    {
        const int c = row >= 0 ? channelOfRow(row) : -2;
        const int k = alphaOf(c); // couche alpha ou de ton direct
        const bool mask = c == kMask;
        const int rank = maskOfRow(row);
        const QString name = row >= 0 ? list_->item(row)->text() : QString();
        menu.addAction(tr("Dupliquer la couche…"), this, [this, c, name, rank] {
            if (rank >= 0 && rank != session_->doc().chosenMaskIndex() && !aimMask(rank)) return;
            emit duplicateRequested(c, name);
        })
            ->setEnabled(row >= 0 && session_->canDuplicateChannel(c));
        menu.addAction(tr("Supprimer la couche"), this, [this, k, mask, rank] {
            if (mask) {
                if (aimMask(rank)) emit deleteMaskRequested();
                return;
            }
            const std::string name = session_->doc().channels[static_cast<size_t>(k)].name;
            if (session_->deleteChannel(k)) recorder::add({.kind = recorder::Kind::DeleteChannel, .text = name});
        })->setEnabled(k >= 0 ? session_->canDeleteChannel(k) : mask);
        menu.addSeparator();
        menu.addAction(tr("Nouvelle couche…"), this, [this] { emit newChannelRequested(); })->setEnabled(add_->isEnabled());
        menu.addAction(tr("Nouvelle couche de ton direct…"), this, [this] { emit newSpotRequested(); })->setEnabled(session_->canNewSpot());
        menu.addSeparator();
        // Sur la ligne du mode Masque, l'entrée porte le nom de la boîte qu'elle ouvre (PhotoCraft #28366)
        const bool quick = k >= 0 && session_->doc().channels[static_cast<size_t>(k)].quickMask;
        menu.addAction(quick ? tr("Options du mode Masque…") : tr("Options de couche…"), this, [this, k, mask, rank] {
            if (mask && aimMask(rank)) emit maskOptionsRequested();
            else if (!mask) emit optionsRequested(k);
        })->setEnabled(k >= 0 || mask);
        // Fin du menu du panneau de Photoshop
        menu.addSeparator();
        const img::Document& doc = session_->doc();
        const int target = k >= 0 ? k : session_->alphaRow();
        menu.addAction(tr("Fusionner la couche de ton direct"), this, [this, target] { emit mergeSpotRequested(target); })
            ->setEnabled(session_->canMergeSpot(target));
        menu.addAction(tr("Diviser les couches"), this, [this] { emit splitRequested(); })->setEnabled(img::canSplit(doc) && !session_->inQuickMask());
        menu.addAction(tr("Fusionner les couches…"), this, [this] { emit mergeRequested(); })->setEnabled(img::canMergeChannels(doc, doc));
    }
}
