#include "searchdialog.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QTabBar>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>
#include <tuple>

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
        const QString all = title + QLatin1Char(' ') + searchKey(entries[size_t(i)].where) + QLatin1Char(' ') + searchKey(entries[size_t(i)].english);
        if (!std::all_of(words.begin(), words.end(), [&](const QString& w) { return all.contains(w); })) continue;
        const int rank = (entries[size_t(i)].enabled ? 0 : 6) + 2 * (title.startsWith(whole) ? 0 : title.contains(whole) ? 1 : 2) + entries[size_t(i)].preset;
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

void rememberCommand(QStringList& recents, const QString& id)
{
    if (id.isEmpty()) return;
    recents.removeAll(id);
    recents.prepend(id);
    if (recents.size() > 20) recents.resize(20);
}

std::vector<int> firstEntries(const std::vector<SearchEntry>& entries, const QStringList& recents)
{
    std::vector<int> out;
    for (const QString& id : recents) {
        const auto it = std::find_if(entries.begin(), entries.end(), [&](const SearchEntry& e) { return e.id == id; });
        if (it != entries.end()) out.push_back(int(it - entries.begin()));
        if (out.size() == 8) break;
    }
    if (out.empty())
        for (int i = 0; i < int(std::min<size_t>(entries.size(), 12)); ++i) out.push_back(i);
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

SearchDialog::SearchDialog(QWidget* parent, std::vector<SearchEntry> entries, QStringList recents)
    : QDialog(parent), entries_(std::move(entries)), recents_(std::move(recents))
{
    setWindowTitle(tr("Rechercher"));
    auto* main = new QVBoxLayout(this);
    field_ = new QLineEdit;
    field_->setObjectName(QStringLiteral("searchField"));
    field_->setPlaceholderText(tr("Rechercher dans Imagine"));
    field_->setClearButtonEnabled(true);
    main->addWidget(field_);
    auto* tabs = new QTabBar;
    tabs->addTab(tr("Tout"));
    tabs->addTab(tr("Imagine"));
    tabs->addTab(tr("Apprentissage"));
    tabs->addTab(tr("Stock"));
    tabs->setTabEnabled(2, false);
    tabs->setTabEnabled(3, false);
    main->addWidget(tabs);
    list_ = new QListWidget;
    list_->setObjectName(QStringLiteral("searchResults"));
    main->addWidget(list_, 1);
    resize(560, 460);
    connect(field_, &QLineEdit::textChanged, this, &SearchDialog::refresh);
    connect(field_, &QLineEdit::textChanged, this, &SearchDialog::queryChanged);
    connect(field_, &QLineEdit::returnPressed, this, &SearchDialog::runCurrent);
    connect(list_, &QListWidget::itemActivated, this, [this] { runCurrent(); });
    connect(list_, &QListWidget::itemClicked, this, [this] { runCurrent(); });
    // Flèches haut et bas dans le champ : parcourent la liste, et Échap
    struct Arrows : QObject {
        QListWidget* list;
        explicit Arrows(QListWidget* l) : QObject(l), list(l) {}
        bool eventFilter(QObject* watched, QEvent* e) override
        {
            if (e->type() != QEvent::KeyPress) return false;
            const int key = static_cast<QKeyEvent*>(e)->key();
            // Échap vide d'abord la recherche ; dans un champ vide, elle ferme la boîte (PhotoCraft)
            if (auto* field = static_cast<QLineEdit*>(watched); key == Qt::Key_Escape && !field->text().isEmpty()) {
                field->clear();
                return true;
            }
            if (key != Qt::Key_Down && key != Qt::Key_Up) return false;
            const int row = std::clamp(list->currentRow() + (key == Qt::Key_Down ? 1 : -1), 0, std::max(0, list->count() - 1));
            list->setCurrentRow(row);
            return true;
        }
    };
    field_->installEventFilter(new Arrows(list_));
    refresh();
}

void SearchDialog::setQuery(const QString& text)
{
    field_->setText(text);
    field_->selectAll(); // taper remplace la recherche gardée
}


int SearchDialog::resultCount() const { return list_->count(); }

void SearchDialog::refresh()
{
    list_->clear();
    shown_ = searchKey(field_->text()).trimmed().isEmpty() ? firstEntries(entries_, recents_) : suggestions(entries_, field_->text());
    for (int i : shown_) {
        const SearchEntry& e = entries_[size_t(i)];
        QString text = e.title;
        text.remove(QChar(0x2026));
        const QString line = e.shortcut.isEmpty() ? QStringLiteral("%1    —  %2").arg(text, e.where) : QStringLiteral("%1    —  %2    %3").arg(text, e.where, e.shortcut);
        auto* item = e.thumbnail ? new PresetRow(line, e.thumbnail) : new QListWidgetItem(e.icon, line);
        if (!e.enabled) item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
        list_->addItem(item);
    }
    for (int r = 0; r < list_->count(); ++r)
        if (list_->item(r)->flags() & Qt::ItemIsEnabled) {
            list_->setCurrentRow(r);
            break;
        }
}

bool SearchDialog::runCurrent()
{
    const int row = list_->currentRow();
    if (row < 0 || row >= int(shown_.size())) return false;
    const SearchEntry& e = entries_[size_t(shown_[size_t(row)])];
    if (!e.enabled || !e.run || ran_) return false;
    ran_ = true;
    const auto run = e.run;
    emit picked(e.id);
    accept();
    run(); // après la fermeture : la commande peut ouvrir sa propre boîte
    return true;
}
