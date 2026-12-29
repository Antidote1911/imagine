#include "searchpanel.h"

#include "icons.h"

#include <QAccessible>
#include <QCheckBox>
#include <QDockWidget>
#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>
#include <tuple>
#include <utility>

QString searchKey(const QString& text)
{
    QString out;
    for (QChar c : text.normalized(QString::NormalizationForm_D))
        if (!c.isMark() && c != QChar(0x2026) && c != QLatin1Char('&')) out += c.toLower();
    return out;
}

std::vector<int> searchMatches(const std::vector<SearchEntry>& entries, const QString& query)
{
    const QStringList words = searchKey(query).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (words.isEmpty()) return {};
    const QString whole = searchKey(query).trimmed();
    std::vector<std::tuple<int, int, int>> ranked; // (rang, longueur du titre, index)
    for (int i = 0; i < int(entries.size()); ++i) {
        const QString title = searchKey(entries[size_t(i)].title);
        const QString english = searchKey(entries[size_t(i)].english);
        const QString all = title + QLatin1Char(' ') + searchKey(entries[size_t(i)].where) + QLatin1Char(' ') + english;
        if (!std::all_of(words.begin(), words.end(), [&](const QString& w) { return all.contains(w); })) continue;
        const bool exact = title.trimmed() == whole || english.trimmed() == whole; // le nom même passe devant (PhotoCraft #2160)
        const int rank = (entries[size_t(i)].enabled ? 0 : 7) + (exact ? 0 : 1 + 2 * (title.startsWith(whole) ? 0 : title.contains(whole) ? 1 : 2)) + entries[size_t(i)].preset;
        ranked.emplace_back(rank, int(title.size()), i); // à rang égal, le titre le plus court est le plus proche
    }
    std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) {
        return std::get<0>(a) != std::get<0>(b) ? std::get<0>(a) < std::get<0>(b) : std::get<1>(a) < std::get<1>(b);
    });
    std::vector<int> out;
    for (const auto& r : ranked) out.push_back(std::get<2>(r));
    return out;
}

std::vector<int> suggestions(const std::vector<SearchEntry>& entries, const QString& query)
{
    std::vector<int> out = searchMatches(entries, query);
    int commands = 0;
    std::erase_if(out, [&](int i) { return !entries[size_t(i)].preset && ++commands > 4; });
    return out;
}

namespace {
// Une ligne dont la vignette n'est dessinée qu'à l'affichage : une lettre peut trouver des centaines de paramètres
class PresetRow : public QListWidgetItem {
public:
    PresetRow(const QString& text, std::function<QIcon()> thumbnail) : QListWidgetItem(text), thumbnail_(std::move(thumbnail)) {}
    QVariant data(int role) const override
    {
        if (role != Qt::DecorationRole) return QListWidgetItem::data(role);
        if (!icon_) icon_ = thumbnail_();
        return *icon_;
    }

private:
    std::function<QIcon()> thumbnail_;
    mutable std::optional<QIcon> icon_;
};
} // namespace

static const QString kQuickSelect = QStringLiteral("prefs/searchQuickSelect"), kLocationMarks = QStringLiteral("prefs/searchLocationMarks");

bool SearchPanel::quickSelect() { return QSettings().value(kQuickSelect, false).toBool(); }
bool SearchPanel::locationMarks() { return QSettings().value(kLocationMarks, true).toBool(); }

SearchPanel::SearchPanel(std::function<std::vector<SearchEntry>()> source, QWidget* parent) : QWidget(parent), source_(std::move(source))
{
    setObjectName(QStringLiteral("searchPanel"));
    setAccessibleName(tr("Rechercher"));
    setMaximumWidth(kWidth);
    const auto button = [this](const char* name, const char* icon, const QString& tip) {
        auto* b = new QToolButton;
        b->setObjectName(QLatin1String(name));
        b->setIcon(icons::get(QLatin1String(icon)));
        b->setAutoRaise(true);
        b->setToolTip(tip);
        b->setAccessibleName(tip);
        return b;
    };
    const auto strong = [](QLabel* label, qreal scale) {
        QFont f = label->font();
        f.setBold(true);
        f.setPointSizeF(f.pointSizeF() * scale);
        label->setFont(f);
        return label;
    };
    auto* main = new QVBoxLayout(this);
    main->setContentsMargins(12, 10, 12, 8);
    auto* head = new QHBoxLayout;
    head->addWidget(title_ = strong(new QLabel(tr("Rechercher")), 1.2), 1);
    auto* close = button("searchClose", "x", tr("Fermer la recherche"));
    connect(close, &QToolButton::clicked, this, &SearchPanel::closeRequested);
    head->addWidget(close);
    main->addLayout(head);
    main->addWidget(pages_ = new QStackedWidget, 1);

    auto* search = new QWidget;
    auto* body = new QVBoxLayout(search);
    body->setContentsMargins(0, 0, 0, 0);
    auto* top = new QHBoxLayout;
    back_ = button("searchBack", "chevron-left", tr("Retour"));
    connect(back_, &QToolButton::clicked, this, [this] { setAll(false); });
    top->addWidget(back_);
    heading_ = strong(new QLabel, 1);
    heading_->setObjectName(QStringLiteral("searchHeading"));
    heading_->setTextFormat(Qt::PlainText);
    heading_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    heading_->setWordWrap(true);
    top->addWidget(heading_, 1);
    body->addLayout(top);
    field_ = new QLineEdit;
    field_->setObjectName(QStringLiteral("searchField"));
    field_->setAccessibleName(tr("Rechercher des commandes"));
    field_->setPlaceholderText(tr("Rechercher dans Imagine"));
    field_->setClearButtonEnabled(true);
    field_->installEventFilter(this);
    body->addWidget(field_);
    list_ = new QListWidget;
    list_->setObjectName(QStringLiteral("searchResults"));
    list_->setAccessibleName(tr("Résultats de la recherche"));
    list_->setFocusPolicy(Qt::NoFocus); // le clavier reste au champ
    list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list_->setFrameShape(QFrame::NoFrame);
    list_->setMouseTracking(true);
    body->addWidget(list_, 1);
    body->addStretch(0);
    pages_->addWidget(search);

    // Les réglages : chacun est enregistré aussitôt
    auto* preferences = new QWidget;
    auto* page = new QVBoxLayout(preferences);
    page->setContentsMargins(0, 0, 0, 0);
    const auto toggle = [&](const char* name, const QString& key, bool on, const QString& label, const QString& help) {
        auto* box = new QCheckBox(label);
        box->setObjectName(QLatin1String(name));
        box->setChecked(on);
        box->setAccessibleDescription(help);
        page->addWidget(box);
        auto* text = new QLabel(help);
        text->setWordWrap(true);
        text->setForegroundRole(QPalette::PlaceholderText);
        page->addWidget(text);
        page->addSpacing(8);
        connect(box, &QCheckBox::toggled, this, [key](bool set) { QSettings().setValue(key, set); });
    };
    toggle("searchLocationMarks", kLocationMarks, locationMarks(), tr("Repères d'emplacement"),
           tr("Placez le pointeur sur un outil ou une fonction pour voir où il se trouve dans l'application."));
    toggle("searchQuickSelect", kQuickSelect, quickSelect(), tr("Sélection rapide"),
           tr("Entrée choisit le premier outil ou la première fonction pendant la saisie dans le champ de recherche. Désactivée, Entrée montre tous les résultats."));
    auto* doneRow = new QHBoxLayout;
    auto* done = new QPushButton(tr("Terminé"));
    done->setObjectName(QStringLiteral("searchPreferencesDone"));
    connect(done, &QPushButton::clicked, this, [this] {
        setPreferences(false);
        settings_->setFocus();
    });
    doneRow->addStretch();
    doneRow->addWidget(done);
    page->addLayout(doneRow);
    page->addStretch();
    // Dans une fenêtre étroite les explications occupent davantage de lignes.
    auto* scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setWidget(preferences);
    pages_->addWidget(scroll);

    auto* foot = new QHBoxLayout;
    foot->addStretch();
    settings_ = button("searchSettings", "settings", tr("Paramètres de recherche"));
    connect(settings_, &QToolButton::clicked, this, [this] { setPreferences(true); });
    foot->addWidget(settings_);
    main->addLayout(foot);

    connect(field_, &QLineEdit::textChanged, this, [this] {
        hidden_ = false;
        setAll(false);
    });
    connect(list_, &QListWidget::itemClicked, this, [this] { runCurrent(); });
    connect(list_, &QListWidget::itemEntered, this, [this](QListWidgetItem* item) {
        const int row = list_->row(item), i = row < int(shown_.size()) ? shown_[size_t(row)] : -1;
        if (i >= 0) emit pointed(entries_[size_t(i)]);
    });
    refresh();
}

void SearchPanel::setQuery(const QString& text) { field_->setText(text); }
QString SearchPanel::query() const { return field_->text(); }
void SearchPanel::setRecents(const QStringList& ids)
{
    recents_ = ids;
    if (isVisible() && field_->text().trimmed().isEmpty()) refresh();
}

int SearchPanel::resultCount() const { return list_->isHidden() ? 0 : int(std::ranges::count_if(shown_, [](int i) { return i >= 0; })); }

// Comme dans PhotoCraft, au plus la moitié de la fenêtre. Une largeur fixe empêcherait de rétrécir le document.
void SearchPanel::fitDock()
{
    auto* dock = qobject_cast<QDockWidget*>(parentWidget());
    auto* host = qobject_cast<QMainWindow*>(window());
    if (!dock || !host || host->dockWidgetArea(dock) == Qt::NoDockWidgetArea) return;
    const int wanted = std::min(kWidth, host->width() / 2);
    setMaximumWidth(wanted);
    if (dock->width() != wanted) host->resizeDocks({dock}, {wanted}, Qt::Horizontal);
}

void SearchPanel::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    if (window() != this) {
        window()->installEventFilter(this);
        fitDock();
    }
    if (field_->text().trimmed().isEmpty()) { // les menus ont pu changer
        hidden_ = false;
        refresh();
    }
}

void SearchPanel::hideEvent(QHideEvent* event)
{
    if (window() != this) window()->removeEventFilter(this);
    QWidget::hideEvent(event);
}

// Le clavier reste au champ même quand les flèches changent la commande choisie.
void SearchPanel::describeResults(bool moved)
{
    QString count, current;
    if (!list_->isHidden()) {
        const int n = resultCount();
        count = n == 0 ? tr("Aucun résultat") : n == 1 ? tr("1 résultat") : tr("%1 résultats").arg(n);
        if (const auto* item = list_->currentItem()) {
            current = item->data(Qt::AccessibleTextRole).toString();
            if (current.isEmpty()) current = item->text();
            const QString detail = item->data(Qt::AccessibleDescriptionRole).toString();
            if (!detail.isEmpty()) current += QStringLiteral(", ") + detail;
        }
    }
    const QString message = moved ? current : count != list_->accessibleDescription() ? count : QString();
    list_->setAccessibleDescription(count);
    field_->setAccessibleDescription(current.isEmpty() ? count : count + QLatin1Char('\n') + current);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0) && QT_CONFIG(accessibility)
    if (!message.isEmpty() && field_->hasFocus() && QAccessible::isActive()) {
        QAccessibleAnnouncementEvent notice(field_, message);
        QAccessible::updateAccessibility(&notice);
    }
#else
    Q_UNUSED(message)
#endif
}

void SearchPanel::setPreferences(bool shown)
{
    pages_->setCurrentIndex(shown ? 1 : 0);
    title_->setText(shown ? tr("Préférences") : tr("Rechercher"));
    if (!shown) refresh(); // la Sélection rapide change la place de « voir tous les résultats »
}

void SearchPanel::setAll(bool all)
{
    all_ = all;
    refresh();
}

bool SearchPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Resize && watched == window()) fitDock();
    if (watched != field_ || event->type() != QEvent::KeyPress) return QWidget::eventFilter(watched, event);
    switch (static_cast<QKeyEvent*>(event)->key()) {
    case Qt::Key_Escape: // cache les résultats, puis vide le champ, et ne ferme jamais le volet (PhotoCraft #26539)
        if (list_->isHidden()) field_->clear();
        else {
            hidden_ = true;
            list_->hide();
            describeResults();
        }
        return true;
    case Qt::Key_Down: case Qt::Key_Up: {
        if (std::exchange(hidden_, false)) {
            refresh();
            return true;
        }
        const int step = static_cast<QKeyEvent*>(event)->key() == Qt::Key_Down ? 1 : -1;
        for (int r = list_->currentRow() + step; r >= 0 && r < list_->count(); r += step)
            if (list_->item(r)->flags() & Qt::ItemIsEnabled) {
                list_->setCurrentRow(r);
                describeResults(true);
                break;
            }
        return true;
    }
    case Qt::Key_Return: case Qt::Key_Enter:
        if (std::exchange(hidden_, false)) refresh();
        else runCurrent();
        return true;
    default: return false;
    }
}

void SearchPanel::refresh()
{
    list_->clear();
    const QString asked = field_->text().trimmed();
    // Rien de tapé : les dernières commandes, ou rien, et les menus ne sont pas lus
    const bool empty = searchKey(asked).trimmed().isEmpty();
    if (empty) all_ = false;
    entries_ = empty && (recents_.isEmpty() || !isVisible()) ? std::vector<SearchEntry>() : source_();
    if (empty) {
        shown_.clear();
        for (const QString& id : recents_)
            if (const auto e = std::ranges::find(entries_, id, &SearchEntry::id); e != entries_.end()) shown_.push_back(int(e - entries_.begin()));
    } else shown_ = all_ ? searchMatches(entries_, asked) : suggestions(entries_, asked);
    if (!empty && !all_) {
        // La première ligne est celle d'Entrée : tous les résultats, ou la meilleure réponse avec la Sélection rapide (#26540)
        const auto commands = std::ranges::find_if(shown_, [&](int i) { return entries_[size_t(i)].preset; });
        shown_.insert(!quickSelect() ? shown_.begin() : commands == shown_.begin() ? shown_.end() : commands, -1);
    }
    back_->setVisible(all_);
    heading_->setText(all_ ? tr("Résultats pour « %1 »").arg(asked) : !shown_.empty() && empty ? tr("Commandes récentes") : tr("Trouver des outils, de l'aide et plus encore"));
    for (int i : shown_) {
        if (i < 0) {
            list_->addItem(new QListWidgetItem(icons::get(QStringLiteral("search")), tr("%1 : voir tous les résultats").arg(asked)));
            continue;
        }
        const SearchEntry& e = entries_[size_t(i)];
        QString text = e.title;
        text.remove(QChar(0x2026));
        const QString line = e.shortcut.isEmpty() ? QStringLiteral("%1    —  %2").arg(text, e.where) : QStringLiteral("%1    —  %2    %3").arg(text, e.where, e.shortcut);
        auto* item = e.thumbnail ? new PresetRow(line, e.thumbnail) : new QListWidgetItem(e.icon, line);
        item->setData(Qt::AccessibleTextRole, text);
        item->setData(Qt::AccessibleDescriptionRole, e.shortcut.isEmpty() ? e.where : QStringLiteral("%1, %2").arg(e.where, e.shortcut));
        if (!locationMarks() || e.preset) item->setToolTip(line); // sinon le repère d'emplacement dit la même chose
        if (!e.enabled) item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
        list_->addItem(item);
    }
    for (int r = 0; r < list_->count(); ++r)
        if (list_->item(r)->flags() & Qt::ItemIsEnabled) {
            list_->setCurrentRow(r);
            break;
        }
    list_->setVisible((!empty || !shown_.empty()) && !hidden_);
    describeResults();
}

bool SearchPanel::runCurrent()
{
    const int row = list_->currentRow();
    if (list_->isHidden() || row < 0 || row >= int(shown_.size())) return false;
    if (shown_[size_t(row)] < 0) {
        setAll(true);
        return true;
    }
    // Relue : une forme ou un motif a pu changer de place, et une commande se griser, depuis la recherche
    const size_t at = size_t(shown_[size_t(row)]);
    const QString id = entries_[at].id;
    entries_ = source_();
    const auto same = [&](const SearchEntry& e) { return e.id == id; };
    const auto entry = at < entries_.size() && same(entries_[at]) ? entries_.begin() + std::ptrdiff_t(at) : std::ranges::find_if(entries_, same);
    if (entry == entries_.end() || !entry->enabled || !entry->run) {
        refresh();
        return false;
    }
    const auto run = entry->run;
    emit closeRequested();
    emit picked(id);
    run(); // après la fermeture : la commande peut ouvrir sa propre boîte
    return true;
}
