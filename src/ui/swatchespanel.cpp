#include "swatchespanel.h"

#include "icons.h"
#include "toolcolor.h"
#include "toolstate.h"
#include "presetguard.h"

#include <QCoreApplication>
#include <QWidgetAction>
#include <QApplication>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {
const QString kLibraryKey = QStringLiteral("swatchLibrary");

QString fromStd(const std::string& s)
{
    return QString::fromStdString(s);
}

bool nameTaken(const std::vector<img::SwatchGroup>& groups, const QString& n)
{
    const std::string s = n.toStdString();
    for (const auto& g : groups)
        for (const auto& e : g.entries)
            if (e.name == s) return true;
    return false;
}

bool groupTaken(const std::vector<img::SwatchGroup>& groups, const QString& n)
{
    const std::string s = n.toStdString();
    return std::any_of(groups.begin(), groups.end(), [&](const img::SwatchGroup& g) { return g.name == s; });
}

// « nom », sinon « nom 2 », « nom 3 »… (PhotoCraft, unique_name_by) ; pour un groupe : « nom 1 », « nom 2 »… (unique_group)
QString numbered(const QString& base, int from, const std::function<bool(const QString&)>& taken)
{
    if (!taken(base)) return base;
    for (int i = from;; ++i)
        if (const QString n = QStringLiteral("%1 %2").arg(base).arg(i); !taken(n)) return n;
}

// Remarques d'un rapport, dans les mots de PhotoCraft (swatches.rs, words)
QStringList noteTexts(const img::SwatchReport& report, bool reading)
{
    using K = img::SwatchNote::Kind;
    QStringList out;
    for (const img::SwatchNote& n : report.notes) {
        const int c = static_cast<int>(n.count);
        switch (n.kind) {
        case K::BookColors:
            out << (reading ? QObject::tr("%n couleur de nuancier de couleurs lue en noir.", nullptr, c)
                            : QObject::tr("%n couleur de nuancier de couleurs laissée de côté.", nullptr, c));
            break;
        case K::Skipped: out << QObject::tr("%n couleur d'un modèle illisible ignorée.", nullptr, c); break;
        case K::GroupsFlattened: out << QObject::tr("Le format n'a pas de groupes : les nuances ont été écrites en une seule liste."); break;
        case K::ConvertedToRgb: out << QObject::tr("%n couleur convertie en RVB.", nullptr, c); break;
        case K::KindsDropped: out << QObject::tr("%n couleur globale ou de ton direct écrite en quadrichromie.", nullptr, c); break;
        case K::Truncated: out << QObject::tr("%n couleur au-delà des 256 que garde le format laissée de côté.", nullptr, c); break;
        case K::NamesCut: out << QObject::tr("%n nom raccourci à la longueur que garde le format.", nullptr, c); break;
        case K::TransparentKept: out << QObject::tr("%n couleur gardée transparente.", nullptr, c); break;
        case K::PaintsSkipped: out << QObject::tr("%n nuance de dégradé, de motif ou Sans non écrite.", nullptr, c); break;
        }
    }
    return out;
}
} // namespace

// ---------------------------------------------------------------- bibliothèque

SwatchStore& SwatchStore::instance()
{
    static SwatchStore store;
    return store;
}

void SwatchStore::reload()
{
    groups_.clear();
    QSettings s;
    const QByteArray saved = QByteArray::fromBase64(s.value(kLibraryKey).toByteArray());
    if (!saved.isEmpty()) {
        img::SwatchReadResult r = img::readSwatches(std::vector<uint8_t>(saved.begin(), saved.end()), "nuancier.ase");
        if (!r.error) groups_ = std::move(r.groups);
        else {
            presetguard::keep(kLibraryKey, QCoreApplication::translate("PresetGuard", "Nuancier"));
            groups_ = img::defaultSwatches();
        }
    }
    if (groups_.empty() && !s.contains(kLibraryKey)) {
        groups_ = img::defaultSwatches();
        // Nuances ajoutées par les versions précédentes (liste « swatches » des réglages) : à la fin du premier groupe
        const int n = s.beginReadArray(QStringLiteral("swatches"));
        for (int i = 0; i < n; ++i) {
            s.setArrayIndex(i);
            const QColor c(s.value(QStringLiteral("color")).toString());
            if (c.isValid() && !groups_.empty())
                groups_.front().entries.push_back(img::SwatchEntry::make(s.value(QStringLiteral("name")).toString().toStdString(),
                                                                         img::SwatchColor::rgb(c.redF(), c.greenF(), c.blueF())));
        }
        s.endArray();
    }
    emit changed();
}

void SwatchStore::save()
{
    const img::SwatchWriteResult w = img::writeSwatches(groups_, img::SwatchFormat::Ase);
    if (!w.error && presetguard::mayWrite(kLibraryKey)) QSettings().setValue(kLibraryKey, QByteArray(reinterpret_cast<const char*>(w.bytes.data()), static_cast<qsizetype>(w.bytes.size())).toBase64());
    emit changed();
}

void SwatchStore::setGroups(std::vector<img::SwatchGroup> groups)
{
    groups_ = std::move(groups);
    save();
}

int SwatchStore::count() const
{
    return static_cast<int>(img::countSwatches(groups_));
}

std::pair<int, int> SwatchStore::add(const QColor& color, const QString& name, int group)
{
    const QString unique = numbered(name.isEmpty() ? nextName() : name, 2, [this](const QString& n) { return nameTaken(groups_, n); });
    if (group < 0 || group >= static_cast<int>(groups_.size())) {
        if (groups_.empty()) groups_.push_back({tr("Nuances").toStdString(), {}});
        group = 0;
    }
    auto& entries = groups_[static_cast<size_t>(group)].entries;
    const auto v = toolRgb(color, false); // au-delà du blanc : la couleur montrée (PhotoCraft)
    entries.push_back(img::SwatchEntry::make(unique.toStdString(), img::SwatchColor::rgb(v[0], v[1], v[2])));
    const auto at = std::make_pair(group, static_cast<int>(entries.size()) - 1);
    save();
    return at;
}

QString SwatchStore::nextName() const
{
    for (int i = 1;; ++i)
        if (const QString n = tr("Nuancier %1").arg(i); !nameTaken(groups_, n)) return n;
}

int SwatchStore::newGroup()
{
    groups_.push_back({numbered(tr("Groupe"), 1, [this](const QString& n) { return groupTaken(groups_, n); }).toStdString(), {}});
    save();
    return static_cast<int>(groups_.size()) - 1;
}

void SwatchStore::remove(int group, int index)
{
    if (group < 0 || group >= static_cast<int>(groups_.size())) return;
    auto& entries = groups_[static_cast<size_t>(group)].entries;
    if (index < 0 || index >= static_cast<int>(entries.size())) return;
    entries.erase(entries.begin() + index);
    save();
}

void SwatchStore::removeGroup(int group, bool keepSwatches)
{
    if (group < 0 || group >= static_cast<int>(groups_.size())) return;
    img::SwatchGroup removed = std::move(groups_[static_cast<size_t>(group)]);
    groups_.erase(groups_.begin() + group);
    if (keepSwatches && !groups_.empty()) {
        auto& into = groups_[static_cast<size_t>(std::min(std::max(group - 1, 0), static_cast<int>(groups_.size()) - 1))].entries;
        into.insert(into.end(), removed.entries.begin(), removed.entries.end());
    }
    save();
}

int SwatchStore::moveGroup(int group, int before)
{
    const int count = static_cast<int>(groups_.size());
    if (group < 0 || group >= count || before < 0 || before > count) return -1;
    const int at = before > group ? before - 1 : before;
    if (at == group) return group;
    auto folder = std::move(groups_[static_cast<size_t>(group)]);
    groups_.erase(groups_.begin() + group);
    groups_.insert(groups_.begin() + at, std::move(folder));
    save();
    return at;
}

int SwatchStore::moveSwatch(int group, int index, int toGroup, int before)
{
    const int count = static_cast<int>(groups_.size());
    if (group < 0 || group >= count || toGroup < 0 || toGroup >= count) return -1;
    auto& from = groups_[static_cast<size_t>(group)].entries;
    auto& to = groups_[static_cast<size_t>(toGroup)].entries;
    if (index < 0 || index >= static_cast<int>(from.size()) || before < 0 || before > static_cast<int>(to.size())) return -1;
    const int at = group == toGroup && before > index ? before - 1 : before;
    if (group == toGroup && at == index) return index;
    // Le déplacement conserve le modèle d’origine, les tons directs et les teintes.
    auto swatch = std::move(from[static_cast<size_t>(index)]);
    from.erase(from.begin() + index);
    to.insert(to.begin() + at, std::move(swatch));
    save();
    return at;
}

void SwatchStore::rename(int group, int index, const QString& name)
{
    if (group < 0 || group >= static_cast<int>(groups_.size()) || name.trimmed().isEmpty()) return;
    auto& entries = groups_[static_cast<size_t>(group)].entries;
    if (index < 0 || index >= static_cast<int>(entries.size()) || fromStd(entries[static_cast<size_t>(index)].name) == name.trimmed()) return;
    entries[static_cast<size_t>(index)].name = numbered(name.trimmed(), 2, [this](const QString& n) { return nameTaken(groups_, n); }).toStdString();
    save();
}

void SwatchStore::renameGroup(int group, const QString& name)
{
    if (group < 0 || group >= static_cast<int>(groups_.size()) || name.trimmed().isEmpty()) return;
    if (fromStd(groups_[static_cast<size_t>(group)].name) == name.trimmed()) return;
    groups_[static_cast<size_t>(group)].name = numbered(name.trimmed(), 1, [this](const QString& n) { return groupTaken(groups_, n); }).toStdString();
    save();
}

void SwatchStore::reset()
{
    setGroups(img::defaultSwatches());
}

QString SwatchStore::importFile(const QString& path, bool replace, QStringList* notes)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return tr("Impossible de lire le fichier.");
    const QByteArray data = f.readAll();
    img::SwatchReadResult r = img::readSwatches(std::vector<uint8_t>(data.begin(), data.end()), QFileInfo(path).fileName().toStdString());
    if (r.error) return fromStd(img::swatchErrorText(*r.error));
    if (notes) *notes = noteTexts(r.report, true);
    std::vector<img::SwatchGroup> lib = replace ? std::vector<img::SwatchGroup>{} : groups_;
    // Noms uniques dans toute la bibliothèque, numérotés à la suite (PhotoCraft, swatches.import)
    for (img::SwatchGroup& g : r.groups) {
        g.name = numbered(fromStd(g.name), 1, [&lib](const QString& n) { return groupTaken(lib, n); }).toStdString();
        for (img::SwatchEntry& e : g.entries) {
            e.name = numbered(fromStd(e.name), 2, [&lib, &g, &e](const QString& n) {
                         if (nameTaken(lib, n)) return true;
                         for (const img::SwatchEntry& o : g.entries)
                             if (&o != &e && o.name == n.toStdString() && &o < &e) return true;
                         return false;
                     }).toStdString();
        }
        lib.push_back(std::move(g));
    }
    setGroups(std::move(lib));
    return {};
}

QString SwatchStore::exportFile(const QString& path, img::SwatchFormat format, QStringList* notes) const
{
    const img::SwatchWriteResult w = img::writeSwatches(groups_, format);
    if (w.error) return fromStd(img::swatchErrorText(*w.error));
    if (notes) *notes = noteTexts(w.report, false);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return tr("Impossible d'écrire le fichier.");
    f.write(reinterpret_cast<const char*>(w.bytes.data()), static_cast<qint64>(w.bytes.size()));
    return {};
}

QColor SwatchStore::display(const img::SwatchEntry& e)
{
    const img::SwatchColor* c = e.colorOf();
    if (!c) return Qt::transparent;
    const std::array<float, 3> rgb = c->toSrgb();
    return QColor::fromRgbF(std::clamp(rgb[0], 0.0f, 1.0f), std::clamp(rgb[1], 0.0f, 1.0f), std::clamp(rgb[2], 0.0f, 1.0f));
}

// ---------------------------------------------------------------- grille

// Les groupes en dossiers (une ligne de titre), les nuances en carrés jointifs dessous
class SwatchGrid : public QWidget {
public:
    explicit SwatchGrid(SwatchesPanel* panel) : QWidget(panel), panel_(panel)
    {
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        scrollTimer_.setInterval(50);
        connect(&scrollTimer_, &QTimer::timeout, this, [this] {
            auto* viewport = panel_->scroll_->viewport();
            const int direction = pointer_.y() < kCell ? -1 : pointer_.y() >= viewport->height() - kCell ? 1 : 0;
            if (!direction) return;
            auto* bar = panel_->scroll_->verticalScrollBar();
            const int old = bar->value();
            bar->setValue(old + direction * kCell);
            if (bar->value() != old) updateDrop(mapFrom(viewport, pointer_));
        });
        editor_ = new QLineEdit(this);
        editor_->setObjectName(QStringLiteral("swatchName"));
        editor_->hide();
        editor_->installEventFilter(this);
        connect(editor_, &QLineEdit::returnPressed, this, [this] { finishRename(true); });
        auto* cancel = new QShortcut(QKeySequence(Qt::Key_Escape), editor_);
        cancel->setContext(Qt::WidgetShortcut);
        connect(cancel, &QShortcut::activated, this, [this] { finishRename(false); });
    }
    static constexpr int kCell = 18, kHeader = 22, kMargin = 4;
    struct Item {
        QRect rect;
        SwatchesPanel::Pick pick;
    };
    void relayout()
    {
        items_.clear();
        const int cols = std::max(1, (width() - 2 * kMargin) / kCell);
        int y = kMargin;
        const auto& groups = SwatchStore::instance().groups();
        const QString& filter = panel_->filter_;
        QString hex = filter;
        if (hex.startsWith(QLatin1Char('#'))) hex.remove(0, 1);
        const bool byColor = hex.size() == 6;
        for (int g = 0; g < static_cast<int>(groups.size()); ++g) {
            const auto& group = groups[static_cast<size_t>(g)];
            const bool all = filter.isEmpty() || fromStd(group.name).contains(filter, Qt::CaseInsensitive);
            const bool folded = panel_->collapsed(g);
            items_.push_back({QRect(kMargin, y, width() - 2 * kMargin, kHeader), {g, -1}});
            int n = 0;
            if (!folded || !all) {
                for (int i = 0; i < static_cast<int>(group.entries.size()); ++i) {
                    const auto& entry = group.entries[static_cast<size_t>(i)];
                    if (!all && !fromStd(entry.name).contains(filter, Qt::CaseInsensitive) &&
                        !(byColor && entry.colorOf() && SwatchStore::display(entry).name().endsWith(hex, Qt::CaseInsensitive))) continue;
                    // La position dans la grille change, l’indice dans la bibliothèque reste le même.
                    if (!folded)
                        items_.push_back({QRect(kMargin + (n % cols) * kCell, y + kHeader + (n / cols) * kCell, kCell, kCell), {g, i}});
                    ++n;
                    if (folded) break;
                }
            }
            if (!all && n == 0) {
                items_.pop_back();
                continue;
            }
            y += kHeader;
            if (!folded && n) y += (n + cols - 1) / cols * kCell + kMargin;
        }
        setMinimumHeight(sizeHint().height());
        if (editing_.group >= 0) positionEditor();
        update();
    }
    QRect rectFor(SwatchesPanel::Pick pick) const
    {
        for (const Item& it : items_)
            if (it.pick.group == pick.group && it.pick.index == pick.index) return it.rect;
        return {};
    }
    std::optional<SwatchesPanel::Pick> at(QPoint pos) const
    {
        for (const Item& it : items_)
            if (it.rect.contains(pos)) return it.pick;
        return std::nullopt;
    }
    QSize sizeHint() const override
    {
        return {200, items_.empty() ? 40 : items_.back().rect.bottom() + kMargin + kCell};
    }

    void cancelGesture()
    {
        pressed_ = {};
        if (!dragging_) return;
        dragging_ = false;
        scrollTimer_.stop();
        drop_.reset();
        unsetCursor();
        update();
    }
    void cancelRename() { finishRename(false); }

protected:
    bool eventFilter(QObject* object, QEvent* e) override
    {
        if (object == editor_ && e->type() == QEvent::FocusOut) finishRename(true);
        return QWidget::eventFilter(object, e);
    }
    void resizeEvent(QResizeEvent*) override { relayout(); }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        if (items_.empty() && !panel_->filter_.isEmpty()) {
            p.setPen(palette().color(QPalette::PlaceholderText));
            p.drawText(rect().adjusted(kMargin, kMargin, -kMargin, 0), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
                       SwatchesPanel::tr("Aucune nuance trouvée"));
        }
        const auto& groups = SwatchStore::instance().groups();
        const SwatchesPanel::Pick sel = panel_->selected();
        for (const Item& it : items_) {
            const int g = it.pick.group, i = it.pick.index;
            if (i < 0) {
                const bool picked = sel.group == g && sel.index < 0;
                if (picked) p.fillRect(it.rect, palette().color(QPalette::Highlight));
                const QIcon arrow = icons::get(panel_->collapsed(g) ? QStringLiteral("chevron-right") : QStringLiteral("chevron-down"));
                arrow.paint(&p, QRect(it.rect.left(), it.rect.top() + 3, 16, 16));
                icons::get(QStringLiteral("folder")).paint(&p, QRect(it.rect.left() + 18, it.rect.top() + 3, 16, 16));
                p.setPen(palette().color(picked ? QPalette::HighlightedText : QPalette::WindowText));
                p.drawText(it.rect.adjusted(40, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, fromStd(groups[static_cast<size_t>(g)].name));
                continue;
            }
            const img::SwatchEntry& e = groups[static_cast<size_t>(g)].entries[static_cast<size_t>(i)];
            p.fillRect(it.rect, SwatchStore::display(e));
            if (sel.group == g && sel.index == i) {
                p.setPen(Qt::white);
                p.drawRect(it.rect.adjusted(0, 0, -1, -1));
                p.setPen(Qt::black);
                p.drawRect(it.rect.adjusted(1, 1, -2, -2));
            }
        }
        if (drop_) {
            p.setPen(QPen(palette().color(QPalette::Highlight), 2));
            p.drawRect(drop_->marker);
        }
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton) return;
        cancelGesture();
        origin_ = e->position().toPoint();
        if (const auto pick = at(origin_)) {
            pressed_ = *pick;
            panel_->select(*pick);
            background_ = e->modifiers() & (Qt::AltModifier | Qt::ControlModifier | Qt::MetaModifier);
        }
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (pressed_.group < 0 || !(e->buttons() & Qt::LeftButton)) return;
        const auto pos = e->position().toPoint();
        if (!dragging_ && (pos - origin_).manhattanLength() < QApplication::startDragDistance()) return;
        if (!panel_->filter_.isEmpty() || background_) {
            cancelGesture();
            return;
        }
        dragging_ = true;
        pointer_ = mapTo(panel_->scroll_->viewport(), pos);
        if (!scrollTimer_.isActive()) scrollTimer_.start();
        updateDrop(pos);
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton || pressed_.group < 0) return;
        const auto pos = e->position().toPoint();
        const auto source = pressed_;
        const bool drag = dragging_;
        const auto target = drag ? dropAt(pos) : std::nullopt;
        cancelGesture();
        if (!drag) {
            if (!rectFor(source).contains(pos)) return;
            if (source.index < 0) panel_->setCollapsed(source.group, !panel_->collapsed(source.group));
            else panel_->use(source, background_);
            return;
        }
        if (!target) return;
        auto& store = SwatchStore::instance();
        SwatchesPanel::Pick moved;
        if (source.index < 0) {
            moved.group = store.moveGroup(source.group, target->before);
            if (moved.group < 0) return;
        } else {
            moved.group = target->group;
            moved.index = store.moveSwatch(source.group, source.index, moved.group, target->before);
            if (moved.index < 0) return;
            panel_->setCollapsed(moved.group, false);
        }
        panel_->select(moved);
        const auto center = rectFor(moved).center();
        panel_->scroll_->ensureVisible(center.x(), center.y(), kCell, kCell);
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton) return;
        if (const auto pick = at(e->position().toPoint())) startRename(*pick);
    }
    void keyPressEvent(QKeyEvent* e) override
    {
        if (pressed_.group >= 0) {
            if (e->key() == Qt::Key_Escape) cancelGesture();
            return;
        }
        if (e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) panel_->deleteSelected();
        else if (e->key() == Qt::Key_F2) startRename(panel_->selected());
        else QWidget::keyPressEvent(e);
    }
    bool event(QEvent* e) override
    {
        if (e->type() == QEvent::Hide || e->type() == QEvent::WindowDeactivate) cancelGesture();
        // Suppr avant Edition › Effacer, qui viderait la sélection de l'image
        if (const auto* k = e->type() == QEvent::ShortcutOverride ? static_cast<QKeyEvent*>(e) : nullptr;
            k && k->key() == Qt::Key_Delete && !(k->modifiers() & ~Qt::KeypadModifier) && panel_->selected().group >= 0) {
            e->accept();
            return true;
        }
        if (e->type() == QEvent::ToolTip) {
            if (dragging_) return true;
            auto* h = static_cast<QHelpEvent*>(e);
            const auto pick = at(h->pos());
            if (pick && pick->index >= 0) {
                const img::SwatchEntry& s = SwatchStore::instance().groups()[static_cast<size_t>(pick->group)].entries[static_cast<size_t>(pick->index)];
                QToolTip::showText(h->globalPos(), QStringLiteral("%1\n%2").arg(fromStd(s.name), SwatchStore::display(s).name().toUpper()), this);
            } else {
                QToolTip::hideText();
            }
            return true;
        }
        return QWidget::event(e);
    }

private:
    SwatchesPanel* panel_;
    std::vector<Item> items_;
    QLineEdit* editor_;
    SwatchesPanel::Pick editing_;

    struct Drop {
        int group, before;
        QRect marker;
    };
    SwatchesPanel::Pick pressed_;
    QPoint origin_, pointer_;
    bool dragging_ = false, background_ = false;
    QTimer scrollTimer_;
    std::optional<Drop> drop_;

    std::optional<Drop> dropAt(QPoint pos) const
    {
        if (!rect().contains(pos) || !panel_->scroll_->viewport()->rect().contains(mapTo(panel_->scroll_->viewport(), pos)))
            return std::nullopt;
        const auto& groups = SwatchStore::instance().groups();
        if (pressed_.index < 0) {
            // Le trait horizontal sépare deux dossiers entiers, même quand ils sont repliés.
            for (const auto& item : items_)
                if (item.pick.index < 0 && pos.y() <= item.rect.center().y())
                    return Drop{-1, item.pick.group, QRect(kMargin, item.rect.top() - 1, width() - 2 * kMargin, 1)};
            return Drop{-1, static_cast<int>(groups.size()), QRect(kMargin, items_.back().rect.bottom() + 1, width() - 2 * kMargin, 1)};
        }
        for (const auto& item : items_) {
            const QRect& r = item.rect;
            if (!r.contains(pos)) continue;
            const int group = item.pick.group;
            if (item.pick.index < 0)
                return Drop{group, static_cast<int>(groups[static_cast<size_t>(group)].entries.size()), r.adjusted(1, 1, -1, -1)};
            const bool after = pos.x() > r.center().x();
            return Drop{group, item.pick.index + int(after), QRect(after ? r.right() + 1 : r.left(), r.top(), 1, kCell)};
        }
        return std::nullopt;
    }
    void updateDrop(QPoint pos)
    {
        drop_ = dropAt(pos);
        setCursor(drop_ ? Qt::ClosedHandCursor : Qt::ForbiddenCursor);
        update();
    }

    void positionEditor()
    {
        const QRect r = rectFor(editing_);
        if (r.isEmpty()) {
            cancelRename();
            return;
        }
        const int w = std::min(190, width() - 2 * kMargin);
        const int x = std::min(r.left() + (editing_.index < 0 ? 40 : kCell + 2), width() - kMargin - w);
        const int h = editor_->sizeHint().height();
        editor_->setGeometry(x, std::max(0, r.center().y() - h / 2), w, h);
    }
    void startRename(SwatchesPanel::Pick pick)
    {
        if (rectFor(pick).isEmpty()) return;
        panel_->select(pick);
        editing_ = pick;
        const auto& g = SwatchStore::instance().groups()[static_cast<size_t>(pick.group)];
        const bool group = pick.index < 0;
        editor_->setAccessibleName(group ? SwatchesPanel::tr("Nom du groupe") : SwatchesPanel::tr("Nom de la nuance"));
        editor_->setText(fromStd(group ? g.name : g.entries[static_cast<size_t>(pick.index)].name));
        positionEditor();
        editor_->show();
        panel_->scroll_->ensureWidgetVisible(editor_, kMargin, kMargin);
        editor_->setFocus();
        editor_->selectAll();
    }
    void finishRename(bool save)
    {
        if (editing_.group < 0) return;
        const auto pick = editing_;
        editing_ = {};
        const QString name = editor_->text().trimmed();
        if (editor_->hasFocus()) setFocus();
        editor_->hide();
        if (!save || name.isEmpty()) return;
        auto& store = SwatchStore::instance();
        if (pick.index < 0) {
            const QString old = fromStd(store.groups()[static_cast<size_t>(pick.group)].name);
            store.renameGroup(pick.group, name);
            const QString current = fromStd(store.groups()[static_cast<size_t>(pick.group)].name);
            for (auto* folded : {&panel_->collapsed_, &panel_->filteredCollapsed_})
                if (folded->remove(old)) folded->insert(current);
            relayout();
        } else {
            store.rename(pick.group, pick.index, name);
        }
        // Le nom modifié peut ne plus répondre à la recherche.
        if (!rectFor(pick).isEmpty()) panel_->select(pick);
    }
};

// ---------------------------------------------------------------- panneau

namespace {
class MenuSwatches : public QWidget {
public:
    MenuSwatches(QMenu* menu, std::function<void(const QColor&)> choose) : menu_(menu), choose_(std::move(choose))
    {
        setObjectName(QStringLiteral("menuSwatches"));
        setMouseTracking(true);
        load();
        connect(menu, &QMenu::aboutToShow, this, &MenuSwatches::load);
    }
    QSize sizeHint() const override { return {kColumns * kCell + 13, (static_cast<int>(swatches_.size()) + kColumns - 1) / kColumns * kCell + 9}; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        for (int i = 0; i < static_cast<int>(swatches_.size()); ++i) {
            p.fillRect(cell(i), QColor(0x1e, 0x1e, 0x1e));
            p.fillRect(cell(i).adjusted(1, 1, 0, 0), swatches_[static_cast<size_t>(i)].second);
        }
        if (hover_ < 0) return;
        p.setPen(Qt::white);
        p.drawRect(cell(hover_));
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        hover_ = at(e->position().toPoint());
        setToolTip(hover_ < 0 ? QString() : swatches_[static_cast<size_t>(hover_)].first);
        update();
    }
    void leaveEvent(QEvent*) override
    {
        hover_ = -1;
        update();
    }
    void mousePressEvent(QMouseEvent* e) override { e->accept(); }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        const int i = e->button() == Qt::LeftButton ? at(e->position().toPoint()) : -1;
        if (i < 0) return;
        const QColor c = swatches_[static_cast<size_t>(i)].second;
        menu_->close();
        const auto choose = choose_; // le menu peut disparaître avec la pastille refaite
        choose(c);
    }

private:
    static constexpr int kColumns = 16, kCell = 14;
    void load()
    {
        swatches_.clear();
        hover_ = -1;
        for (const img::SwatchGroup& g : SwatchStore::instance().groups())
            for (const img::SwatchEntry& e : g.entries) swatches_.emplace_back(QString::fromStdString(e.name), SwatchStore::display(e));
        updateGeometry();
    }
    static QRect cell(int i) { return {6 + i % kColumns * kCell, 4 + i / kColumns * kCell, kCell, kCell}; }
    int at(QPoint p) const
    {
        for (int i = 0; i < static_cast<int>(swatches_.size()); ++i)
            if (cell(i).contains(p)) return i;
        return -1;
    }
    QMenu* menu_;
    std::function<void(const QColor&)> choose_;
    std::vector<std::pair<QString, QColor>> swatches_;
    int hover_ = -1;
};
} // namespace

void addSwatches(QMenu* menu, std::function<void(const QColor&)> choose)
{
    menu->addSeparator();
    auto* action = new QWidgetAction(menu);
    action->setDefaultWidget(new MenuSwatches(menu, std::move(choose)));
    menu->addAction(action);
}

SwatchesPanel::SwatchesPanel(ToolState* tools, QWidget* parent) : QWidget(parent), tools_(tools)
{
    setMinimumSize(220, 100);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    search_ = new QLineEdit;
    search_->setObjectName(QStringLiteral("swatchSearch"));
    search_->setPlaceholderText(tr("Rechercher des nuances"));
    search_->setToolTip(tr("Nom de nuance, groupe ou code RVB (#RRGGBB)"));
    search_->addAction(icons::get(QStringLiteral("search")), QLineEdit::LeadingPosition);
    search_->setClearButtonEnabled(true);
    auto* clear = new QShortcut(QKeySequence(Qt::Key_Escape), search_);
    clear->setContext(Qt::WidgetShortcut);
    connect(clear, &QShortcut::activated, search_, &QLineEdit::clear);
    auto* row = new QHBoxLayout;
    row->setContentsMargins(4, 4, 4, 2);
    row->addWidget(search_);
    v->addLayout(row);
    grid_ = new SwatchGrid(this);
    grid_->setObjectName(QStringLiteral("swatchGrid"));
    scroll_ = new QScrollArea;
    scroll_->setWidget(grid_);
    scroll_->setWidgetResizable(true);
    scroll_->setFrameShape(QFrame::NoFrame);
    v->addWidget(scroll_, 1);
    auto* foot = new QHBoxLayout;
    foot->setContentsMargins(6, 2, 6, 4);
    foot->addStretch();
    const auto button = [&](const char* icon, const QString& tip, const char* name) {
        auto* b = new QToolButton;
        b->setObjectName(QLatin1String(name));
        b->setIcon(icons::get(QLatin1String(icon)));
        b->setAutoRaise(true);
        b->setToolTip(tip);
        foot->addWidget(b);
        return b;
    };
    connect(button("folder-plus", tr("Créer un groupe"), "swatchNewGroup"), &QToolButton::clicked, this, &SwatchesPanel::newGroup);
    connect(button("square-plus", tr("Créer une nuance"), "swatchNew"), &QToolButton::clicked, this, &SwatchesPanel::newSwatch);
    delete_ = button("trash-2", tr("Supprimer"), "swatchDelete");
    connect(delete_, &QToolButton::clicked, this, &SwatchesPanel::deleteSelected);
    v->addLayout(foot);
    connect(search_, &QLineEdit::textChanged, this, [this](const QString& text) {
        filter_ = text.trimmed();
        filteredCollapsed_.clear();
        refresh();
        scroll_->verticalScrollBar()->setValue(0);
    });
    connect(&SwatchStore::instance(), &SwatchStore::changed, this, [this] {
        selected_ = {};
        refresh();
    });
    refresh();
}

void SwatchesPanel::refresh()
{
    grid_->cancelGesture();
    grid_->cancelRename();
    grid_->relayout();
    select(grid_->rectFor(selected_).isEmpty() ? Pick{} : selected_);
}

int SwatchesPanel::swatchCount() const
{
    return SwatchStore::instance().count();
}

QColor SwatchesPanel::swatch(int i) const
{
    for (const auto& g : SwatchStore::instance().groups()) {
        if (i < static_cast<int>(g.entries.size())) return SwatchStore::display(g.entries[static_cast<size_t>(i)]);
        i -= static_cast<int>(g.entries.size());
    }
    return {};
}

void SwatchesPanel::select(Pick p)
{
    selected_ = p;
    // Un groupe filtré peut contenir des nuances invisibles.
    delete_->setEnabled(p.group >= 0 && (p.index >= 0 || filter_.isEmpty()));
    grid_->update();
}

bool SwatchesPanel::collapsed(int group) const
{
    const auto& groups = SwatchStore::instance().groups();
    return group >= 0 && group < static_cast<int>(groups.size()) &&
           (filter_.isEmpty() ? collapsed_ : filteredCollapsed_).contains(fromStd(groups[static_cast<size_t>(group)].name));
}

void SwatchesPanel::setCollapsed(int group, bool on)
{
    const auto& groups = SwatchStore::instance().groups();
    if (group < 0 || group >= static_cast<int>(groups.size())) return;
    const QString name = fromStd(groups[static_cast<size_t>(group)].name);
    auto& folded = filter_.isEmpty() ? collapsed_ : filteredCollapsed_;
    if (on) folded.insert(name);
    else folded.remove(name);
    refresh();
}

void SwatchesPanel::use(Pick p, bool background)
{
    if (!tools_ || p.index < 0) return;
    const img::SwatchEntry& e = SwatchStore::instance().groups()[static_cast<size_t>(p.group)].entries[static_cast<size_t>(p.index)];
    if (!e.colorOf()) return;
    const QColor shown = SwatchStore::display(e);
    (background ? tools_->background : tools_->foreground) = shown;
    auto& pick = tools_->picks[background ? 1 : 0];
    pick.reset();
    using Model = img::SwatchColor::Model;
    if (const img::SwatchColor& c = *e.colorOf(); e.paint != img::SwatchPaint::Color) {} // une teinte n'est pas cette couleur
    else if (c.model == Model::Cmyk) pick = ToolState::PickedValues{shown, img::ColorMode::Cmyk, c.v};
    else if (c.model == Model::Lab) pick = ToolState::PickedValues{shown, img::ColorMode::Lab, {c.v[0] / 100, (c.v[1] + 128) / 255, (c.v[2] + 128) / 255}};
    emit changed();
    if (!background) emit foregroundPicked();
}

void SwatchesPanel::choose(Pick p)
{
    const auto& groups = SwatchStore::instance().groups();
    if (p.group < 0 || p.group >= static_cast<int>(groups.size()) || p.index < 0 || p.index >= static_cast<int>(groups[static_cast<size_t>(p.group)].entries.size())) return;
    select(p);
    use(p, false);
}

void SwatchesPanel::newSwatch()
{
    const QColor fg = tools_ ? tools_->foreground : QColor(Qt::black);
    const auto [g, i] = SwatchStore::instance().add(fg, SwatchStore::instance().nextName(), selected_.group);
    search_->clear();
    setCollapsed(g, false);
    select({g, i});
}

void SwatchesPanel::newGroup()
{
    search_->clear();
    select({SwatchStore::instance().newGroup(), -1});
}

void SwatchesPanel::deleteSelected()
{
    const Pick p = selected_;
    if (p.group < 0 || (p.index < 0 && !filter_.isEmpty())) return;
    selected_ = {};
    if (p.index < 0) SwatchStore::instance().removeGroup(p.group, false);
    else SwatchStore::instance().remove(p.group, p.index);
}

void SwatchesPanel::importOrReplace(bool replace)
{
    const QString path = QFileDialog::getOpenFileName(this, replace ? tr("Remplacer les nuances") : tr("Importer des nuances"), {},
                                                      tr("Nuances (*.acb *.aco *.act *.ase *.gpl)"));
    if (path.isEmpty()) return;
    QStringList notes;
    if (const QString error = SwatchStore::instance().importFile(path, replace, &notes); !error.isEmpty())
        emit message(tr("Les nuances n'ont pas pu être importées : %1").arg(error));
    else if (!notes.isEmpty())
        emit message(tr("Nuances importées avec des changements : %1").arg(notes.join(QLatin1Char(' '))));
}

void SwatchesPanel::exportAs(img::SwatchFormat format)
{
    const QString ext = QLatin1String(img::swatchExtension(format));
    const QString path = QFileDialog::getSaveFileName(this, tr("Exporter les nuances"), tr("Nuances") + QLatin1Char('.') + ext,
                                                      tr("Nuances (*.%1)").arg(ext));
    if (path.isEmpty()) return;
    QStringList notes;
    if (const QString error = SwatchStore::instance().exportFile(path, format, &notes); !error.isEmpty())
        emit message(tr("Les nuances n'ont pas pu être exportées : %1").arg(error));
    else if (!notes.isEmpty())
        emit message(tr("Nuances exportées avec des changements : %1").arg(notes.join(QLatin1Char(' '))));
}

void SwatchesPanel::fillMenu(QMenu& menu)
{
    const bool any = SwatchStore::instance().count() > 0;
    menu.addAction(tr("Nouvelle nuance…"), this, &SwatchesPanel::newSwatch);
    menu.addAction(tr("Nouveau groupe de nuances…"), this, &SwatchesPanel::newGroup);
    menu.addSeparator();
    menu.addAction(tr("Importer des nuances…"), this, [this] { importOrReplace(false); });
    menu.addAction(tr("Remplacer les nuances…"), this, [this] { importOrReplace(true); });
    menu.addAction(tr("Exporter les nuances…"), this, [this] { exportAs(img::SwatchFormat::Aco); })->setEnabled(any);
    menu.addAction(tr("Exporter les nuances au format ACT…"), this, [this] { exportAs(img::SwatchFormat::Act); })->setEnabled(any);
    menu.addAction(tr("Exporter les nuances pour l'échange…"), this, [this] { exportAs(img::SwatchFormat::Ase); })->setEnabled(any);
    menu.addSeparator();
    menu.addAction(tr("Réinitialiser les nuances"), this, [] { SwatchStore::instance().reset(); });
}
