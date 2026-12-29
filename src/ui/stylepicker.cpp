#include "stylepicker.h"

#include "deletekey.h"
#include "icons.h"
#include "patternpicker.h"
#include "presetpanel.h"

#include "core/psd/asl.h"
#include "presetguard.h"

#include <QCoreApplication>
#include <QActionGroup>
#include <QApplication>
#include <QComboBox>
#include <QCheckBox>
#include <QDialog>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QSignalBlocker>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>

#include <algorithm>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <set>

namespace {

QString mineName() { return QObject::tr("Mes styles"); }

constexpr const char* kFolderMime = "application/x-imagine-style-folder";

// Les dossiers s'y glissent d'une place à l'autre ; un style ne se glisse pas
class StyleTree : public QTreeWidget {
protected:
    QStringList mimeTypes() const override { return {QLatin1String(kFolderMime)}; }
    QMimeData* mimeData(const QList<QTreeWidgetItem*>& items) const override
    {
        auto* item = items.isEmpty() ? nullptr : items.front();
        return !item || item->parent() || item->data(0, Qt::UserRole).isValid() ? nullptr : presetFolderMime(kFolderMime, indexOfTopLevelItem(item));
    }
    bool dropMimeData(QTreeWidgetItem* parent, int index, const QMimeData* data, Qt::DropAction) override
    {
        const int at = StyleLibrary::instance().moveGroup(presetFolderFrom(kFolderMime, data), presetFolderPlace(this, parent, index));
        if (at < 0) return false;
        setCurrentItem(topLevelItem(at));
        return true;
    }
};

std::vector<img::StyleGroup> builtins()
{
    auto groups = img::builtinStyles();
    for (size_t g = 0; g < groups.size(); ++g) groups[g].builtin = static_cast<int>(g);
    return groups;
}

} // namespace

StyleLibrary& StyleLibrary::instance()
{
    static StyleLibrary library;
    return library;
}

namespace {

// Groupes de l'utilisateur gardés dans des réglages
std::vector<img::StyleGroup> readUserStyles(const QSettings& settings, bool* lost = nullptr)
{
    std::vector<img::StyleGroup> groups;
    const auto decode = [lost](const QString& line) {
        const QByteArray bytes = QByteArray::fromBase64(line.toLatin1());
        auto preset = img::decodeStylePreset(reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size()));
        if (!preset && lost) *lost = true;
        return preset;
    };
    if (settings.contains(QStringLiteral("styles/groups"))) {
        // Groupes de l'utilisateur : nom et styles
        for (const QVariant& v : settings.value(QStringLiteral("styles/groups")).toList()) {
            const QVariantMap m = v.toMap();
            img::StyleGroup g{m.value(QStringLiteral("name")).toString().toStdString(), {}};
            for (const QString& line : m.value(QStringLiteral("items")).toStringList())
                if (auto p = decode(line)) g.items.push_back(std::move(*p));
            groups.push_back(std::move(g));
        }
        return groups;
    }
    // Styles créés avant les groupes de l'utilisateur : « Mes styles »
    img::StyleGroup mine{mineName().toStdString(), {}};
    for (const QString& line : settings.value(QStringLiteral("styles/custom")).toStringList())
        if (auto p = decode(line)) mine.items.push_back(std::move(*p));
    if (!mine.items.empty()) groups.push_back(std::move(mine));
    return groups;
}

} // namespace

void StyleLibrary::reload()
{
    auto factory = builtins();
    groups_.clear();
    const QSettings settings;
    bool lost = false;
    auto own = readUserStyles(settings, &lost);
    // L'ordre choisi : le rang de chaque groupe livré, −1 pour le groupe suivant de l'utilisateur. Sans lui, les groupes livrés
    // d'abord ; un groupe livré qui y manque vient après
    size_t next = 0;
    for (const QVariant& v : settings.value(QStringLiteral("styles/order")).toList()) {
        const int rank = v.toInt();
        if (rank < 0) {
            if (next < own.size() && !own[next].name.empty()) groups_.push_back(std::move(own[next++]));
        } else if (rank < static_cast<int>(factory.size()) && factory[static_cast<size_t>(rank)].builtin >= 0) {
            groups_.push_back(std::move(factory[static_cast<size_t>(rank)]));
            factory[static_cast<size_t>(rank)].builtin = -1;
        }
    }
    for (img::StyleGroup& g : factory)
        if (g.builtin >= 0) groups_.push_back(std::move(g));
    for (; next < own.size(); ++next) insertGroup(std::move(own[next]));
    if (lost)
        presetguard::keep(settings.contains(QStringLiteral("styles/groups")) ? QStringLiteral("styles/groups") : QStringLiteral("styles/custom"),
                          QCoreApplication::translate("PresetGuard", "Styles"));
    emit changed();
}

size_t StyleLibrary::namedGroups() const { return groups_.size() - (!groups_.empty() && groups_.back().builtin < 0 && groups_.back().name.empty()); }

size_t StyleLibrary::insertGroup(img::StyleGroup group)
{
    const size_t at = namedGroups();
    if (group.name.empty() && at < groups_.size()) std::ranges::move(group.items, std::back_inserter(groups_.back().items));
    else groups_.insert(groups_.begin() + static_cast<std::ptrdiff_t>(at), std::move(group));
    return at;
}

int StyleLibrary::migrateFrom(QSettings& other)
{
    int added = 0;
    for (img::StyleGroup& g : readUserStyles(other)) {
        if (g.name.empty()) { // les styles hors des groupes : ceux dont le nom manque
            std::erase_if(g.items, [this](const img::StylePreset& p) {
                return std::ranges::any_of(groups_, [&](const img::StyleGroup& e) { return std::ranges::any_of(e.items, [&](const img::StylePreset& q) { return q.name == p.name; }); });
            });
            if (g.items.empty()) continue;
        } else if (std::any_of(groups_.begin(), groups_.end(), [&](const img::StyleGroup& e) { return e.name == g.name; })) continue;
        insertGroup(std::move(g));
        ++added;
    }
    if (added) changedLibrary();
    return added;
}

bool StyleLibrary::isUser(int group) const
{
    return group >= 0 && group < static_cast<int>(groups_.size()) && groups_[static_cast<size_t>(group)].builtin < 0;
}

int StyleLibrary::moveGroup(int group, int before)
{
    const int count = static_cast<int>(namedGroups());
    before = std::min(before, count); // les styles hors des groupes restent à la fin
    const int at = before > group ? before - 1 : before;
    if (group < 0 || group >= count || before < 0 || at == group) return -1;
    auto folder = std::move(groups_[static_cast<size_t>(group)]);
    groups_.erase(groups_.begin() + group);
    groups_.insert(groups_.begin() + at, std::move(folder));
    changedLibrary();
    return at;
}

void StyleLibrary::changedLibrary()
{
    save();
    emit changed();
}

void StyleLibrary::add(img::StylePreset preset)
{
    if (namedGroups() == groups_.size()) groups_.emplace_back();
    groups_.back().items.push_back(std::move(preset));
    changedLibrary();
}

bool StyleLibrary::remove(int group, int index)
{
    if (!isUser(group)) return false;
    auto& items = groups_[static_cast<size_t>(group)].items;
    if (index < 0 || index >= static_cast<int>(items.size())) return false;
    items.erase(items.begin() + index);
    if (const std::string& name = groups_[static_cast<size_t>(group)].name; items.empty() && (name.empty() || name == mineName().toStdString())) groups_.erase(groups_.begin() + group);
    changedLibrary();
    return true;
}

bool StyleLibrary::rename(int group, int index, const QString& name)
{
    if (!isUser(group) || index < -1) return false;
    auto& g = groups_[size_t(group)];
    if (index >= int(g.items.size())) return false;
    auto& current = index < 0 ? g.name : g.items[size_t(index)].name;
    const std::string base = name.trimmed().toStdString();
    if (base.empty() || current == base) return false;
    // Comme à l'importation des fichiers ASL, numéroter les homonymes.
    std::set<std::string> taken;
    for (const auto& entry : groups_) {
        if (index < 0) {
            if (&entry != &g) taken.insert(entry.name);
        } else {
            for (const auto& item : entry.items)
                if (&item.name != &current) taken.insert(item.name);
        }
    }
    std::string unique = base;
    for (int k = 2; taken.contains(unique); ++k) unique = base + " " + std::to_string(k);
    if (current == unique) return false;
    current = std::move(unique);
    changedLibrary();
    return true;
}

int StyleLibrary::newGroup()
{
    const auto taken = [this](const QString& n) {
        return std::any_of(groups_.begin(), groups_.end(), [&](const img::StyleGroup& g) { return g.name == n.toStdString(); });
    };
    const QString base = tr("Groupe");
    QString name = base;
    for (int k = 1; taken(name); ++k) name = base + QLatin1Char(' ') + QString::number(k);
    const size_t at = insertGroup({name.toStdString(), {}});
    changedLibrary();
    return static_cast<int>(at);
}

QString StyleLibrary::importFile(const QString& path, QStringList* notes)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return tr("Impossible de lire le fichier.");
    const QByteArray data = f.readAll();
    img::psd::AslRead r = img::psd::readAsl(img::psd::View(reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(data.size())),
                                            QFileInfo(path).completeBaseName().trimmed().toStdString());
    if (!r.error.empty()) return QString::fromStdString(r.error);
    if (notes) {
        notes->clear();
        for (const auto& w : r.warnings) notes->append(QString::fromStdString(w));
    }
    // Les motifs du fichier entrent dans la bibliothèque des motifs (ceux qui n'y sont pas déjà)
    for (img::psd::NamedPattern& p : r.patterns)
        if (!PatternLibrary::instance().find(p.pattern.name)) PatternLibrary::instance().add(std::move(p.pattern));
    // Un groupe du même nom reste tel quel ; celui du fichier va à la fin, numéroté « nom 2 » (PhotoCraft #30935)
    std::string name = r.group.name;
    for (int k = 2; std::ranges::any_of(groups_, [&](const img::StyleGroup& g) { return g.name == name; }); ++k) name = r.group.name + " " + std::to_string(k);
    img::StyleGroup group{name, {}};
    std::set<std::string> taken;
    for (const auto& g : groups_)
        for (const auto& st : g.items) taken.insert(st.name);
    for (img::StylePreset& st : r.group.items) {
        std::string unique = st.name;
        for (int k = 2; taken.count(unique); ++k) unique = st.name + " " + std::to_string(k);
        taken.insert(unique);
        st.name = unique;
        group.items.push_back(std::move(st));
    }
    insertGroup(std::move(group));
    changedLibrary();
    return {};
}

QString StyleLibrary::exportFile(const QString& path, const std::vector<img::StylePreset>& styles, QStringList* notes)
{
    if (styles.empty()) return tr("Aucun style à enregistrer.");
    const img::psd::AslWrite w = img::psd::writeAsl(styles);
    if (!w.error.empty()) return QString::fromStdString(w.error);
    if (notes) {
        notes->clear();
        for (const auto& n : w.warnings) notes->append(QString::fromStdString(n));
    }
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return tr("Impossible d'écrire le fichier.");
    f.write(reinterpret_cast<const char*>(w.bytes.data()), static_cast<qint64>(w.bytes.size()));
    return {};
}

void StyleLibrary::resetForTests()
{
    groups_ = builtins();
    changedLibrary();
}

void StyleLibrary::save() const
{
    if (!presetguard::mayWrite(QStringLiteral("styles/groups")) || !presetguard::mayWrite(QStringLiteral("styles/custom"))) return;
    QVariantList list;
    QVariantList order;
    bool moved = false, own = false;
    int last = -1;
    for (size_t g = 0; g < groups_.size(); ++g) {
        const int rank = groups_[g].builtin;
        if (rank >= 0 || !groups_[g].name.empty()) order << rank;
        if (rank >= 0) {
            moved = moved || own || rank < last;
            last = rank;
            continue;
        }
        own = true;
        QStringList lines;
        for (const img::StylePreset& p : groups_[g].items) {
            const std::vector<uint8_t> bytes = img::encodeStylePreset(p);
            lines << QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size())).toBase64());
        }
        list << QVariantMap{{QStringLiteral("name"), QString::fromStdString(groups_[g].name)}, {QStringLiteral("items"), lines}};
    }
    QSettings settings;
    settings.setValue(QStringLiteral("styles/groups"), list);
    settings.remove(QStringLiteral("styles/custom"));
    if (moved) settings.setValue(QStringLiteral("styles/order"), order);
    else settings.remove(QStringLiteral("styles/order"));
}

QString StyleLibrary::nextName() const
{
    for (int n = 1;; ++n) {
        const std::string name = tr("Style %1").arg(n).toStdString();
        bool used = false;
        for (const auto& g : groups_)
            for (const auto& s : g.items) used = used || s.name == name;
        if (!used) return QString::fromStdString(name);
    }
}

QIcon styleIcon(const img::StylePreset& preset, int size)
{
    // Un carré arrondi gris clair avec le style, sur blanc (vignette de PhotoCraft)
    const int S = size;
    std::vector<uint8_t> content(static_cast<size_t>(S) * S * 4, 0), out(static_cast<size_t>(S) * S * 4, 255);
    const float m = std::round(S * 0.2f), x0 = m, x1 = S - m, r = S * 0.12f;
    for (int y = 0; y < S; ++y)
        for (int x = 0; x < S; ++x) {
            const float cx = x + 0.5f, cy = y + 0.5f;
            const float qx = std::abs(cx - (x0 + x1) / 2) - ((x1 - x0) / 2 - r), qy = std::abs(cy - (x0 + x1) / 2) - ((x1 - x0) / 2 - r);
            const float d = std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - r;
            const float a = std::clamp(0.5f - d, 0.f, 1.f);
            uint8_t* p = content.data() + (static_cast<size_t>(y) * S + x) * 4;
            p[3] = static_cast<uint8_t>(std::lround(a * 255));
            p[0] = p[1] = p[2] = static_cast<uint8_t>(std::lround(a * 219));
        }
    // Un style sans effet, options de fusion ou non : une tuile blanche barrée de rouge, du bas à gauche au haut à droite (PhotoCraft)
    if (preset.style.items.empty()) {
        const float half = std::max(S * 0.03f, 0.75f);
        for (int y = 0; y < S; ++y)
            for (int x = 0; x < S; ++x) {
                const float cx = x + 0.5f, cy = y + 0.5f;
                const float qx = std::abs(cx - (x0 + x1) / 2) - ((x1 - x0) / 2 - r), qy = std::abs(cy - (x0 + x1) / 2) - ((x1 - x0) / 2 - r);
                const float d = std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - r;
                const float a = std::clamp(0.5f - d, 0.f, 1.f), edge = std::clamp(1.5f + d, 0.f, 1.f);
                const float line = std::clamp(half + 0.5f - std::abs(cx + cy - (x0 + x1)) / 1.41421356f, 0.f, 1.f);
                uint8_t* p = out.data() + (static_cast<size_t>(y) * S + x) * 4;
                for (int c = 0; c < 3; ++c) {
                    const float v = 1 - 0.4f * edge, red = c == 0 ? 0.85f : 0.1f;
                    p[c] = static_cast<uint8_t>(std::lround(std::clamp((v + (red - v) * line) * a + 1 - a, 0.f, 1.f) * 255));
                }
            }
        const QImage none(out.data(), S, S, S * 4, QImage::Format_RGBA8888_Premultiplied);
        return QIcon(QPixmap::fromImage(none.copy()));
    }
    img::LayerStyle st = preset.style;
    const uint8_t fill = preset.fill.value_or(255);
    if (st.active())
        img::compositeWithEffects(st, img::GlobalLight{}, preset.blend.value_or(img::BlendMode::Normal), 255, fill, content.data(), {0, 0, S, S},
                                  {static_cast<int>(x0), static_cast<int>(x0), static_cast<int>(x1 - x0), static_cast<int>(x1 - x0)}, {0, 0, S, S}, out.data(),
                                  S * 4, {0, 0, S, S});
    else
        for (size_t i = 0; i < static_cast<size_t>(S) * S; ++i) {
            const int a = content[i * 4 + 3];
            for (int c = 0; c < 3; ++c) out[i * 4 + c] = static_cast<uint8_t>(content[i * 4 + c] + 255 * (255 - a) / 255);
        }
    const QImage im(out.data(), S, S, S * 4, QImage::Format_RGBA8888_Premultiplied);
    return QIcon(QPixmap::fromImage(im.copy()));
}

std::optional<NewStyle> askNewStyle(QWidget* parent, const QString& name, const img::StylePreset& preview)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("Nouveau style"));
    auto* root = new QHBoxLayout(&dlg);
    auto* form = new QGridLayout;
    auto* field = new QLineEdit(name);
    field->setObjectName(QStringLiteral("styleName"));
    field->selectAll();
    form->addWidget(new QLabel(QObject::tr("Nom :")), 0, 0);
    form->addWidget(field, 0, 1);
    auto* effects = new QCheckBox(QObject::tr("Inclure les effets de calque"));
    effects->setChecked(true);
    auto* blending = new QCheckBox(QObject::tr("Inclure les options de fusion de calque"));
    blending->setChecked(true);
    blending->setObjectName(QStringLiteral("includeBlending"));
    auto* library = new QCheckBox(QObject::tr("Ajouter à la bibliothèque active"));
    library->setEnabled(false); // pas de bibliothèques
    form->addWidget(effects, 1, 1);
    form->addWidget(blending, 2, 1);
    form->addWidget(library, 3, 1);
    form->setRowStretch(4, 1);
    root->addLayout(form, 1);
    auto* right = new QVBoxLayout;
    auto* ok = new QPushButton(QObject::tr("OK"));
    ok->setDefault(true);
    auto* cancel = new QPushButton(QObject::tr("Annuler"));
    auto* swatch = new QLabel;
    swatch->setPixmap(styleIcon(preview, 64).pixmap(64, 64));
    right->addWidget(ok);
    right->addWidget(cancel);
    right->addWidget(swatch, 0, Qt::AlignHCenter);
    right->addStretch();
    root->addLayout(right);
    QObject::connect(ok, &QPushButton::clicked, &dlg, &QDialog::accept);
    QObject::connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    QObject::connect(field, &QLineEdit::textChanged, ok, [ok](const QString& t) { ok->setEnabled(!t.trimmed().isEmpty()); });
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return NewStyle{field->text().trimmed(), effects->isChecked(), blending->isChecked()};
}

StylePicker::StylePicker(QWidget* parent, bool panel) : QWidget(parent)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(2);
    tree_ = new StyleTree;
    tree_->setDragEnabled(true);
    tree_->setDragDropMode(QAbstractItemView::DragDrop);
    tree_->setDefaultDropAction(Qt::CopyAction);
    tree_->setHeaderHidden(true);
    tree_->setIconSize(QSize(32, 32));
    tree_->setIndentation(14);
    root->addWidget(tree_, 1);
    groupFilter_ = new QComboBox;
    groupFilter_->setObjectName(QStringLiteral("styleGridGroup"));
    groupFilter_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    groupFilter_->setAccessibleName(tr("Groupe de styles"));
    root->addWidget(groupFilter_);
    grid_ = new QListWidget;
    grid_->setObjectName(QStringLiteral("styleGrid"));
    grid_->setViewMode(QListView::IconMode);
    grid_->setMovement(QListView::Static);
    grid_->setResizeMode(QListView::Adjust);
    grid_->setIconSize({42, 42});
    grid_->setGridSize({52, 52});
    grid_->setUniformItemSizes(true);
    grid_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    grid_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    root->addWidget(grid_, 1);
    grid_->hide();
    groupFilter_->hide();
    auto* foot = new QHBoxLayout;
    foot->setContentsMargins(6, 0, 6, 4);
    foot->addStretch();
    const auto button = [&](const char* icon, const QString& tip, const char* name) {
        auto* b = new QToolButton;
        b->setIcon(icons::get(QLatin1String(icon)));
        b->setIconSize({16, 16});
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setObjectName(QLatin1String(name));
        foot->addWidget(b);
        return b;
    };
    clear_ = button("ban", tr("Effacer le style"), "clearStyle");
    QToolButton* group = button("folder", tr("Créer un groupe"), "styleGroup");
    connect(group, &QToolButton::clicked, this, [] { StyleLibrary::instance().newGroup(); });
    add_ = button("square-plus", tr("Créer un style"), "newStyle");
    remove_ = button("trash-2", tr("Supprimer le style"), "deleteStyle");
    root->addLayout(foot);
    rebuild();
    connect(&StyleLibrary::instance(), &StyleLibrary::changed, this, &StylePicker::rebuild);
    auto* rename = new QAction(tr("Renommer…"), tree_);
    rename->setObjectName(QStringLiteral("styleRename"));
    rename->setShortcut(Qt::Key_F2);
    rename->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    rename->setEnabled(false);
    tree_->addAction(rename);
    grid_->addAction(rename);
    groupFilter_->addAction(rename);
    grid_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(grid_, &QListWidget::customContextMenuRequested, this, [this, rename](QPoint pos) {
        auto* item = grid_->itemAt(pos);
        if (!item) return;
        grid_->setCurrentItem(item);
        if (!rename->isEnabled()) return;
        QMenu menu(this);
        menu.addAction(rename);
        menu.exec(grid_->viewport()->mapToGlobal(pos));
    });
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(tree_, &QTreeWidget::customContextMenuRequested, this, [this, rename](QPoint pos) {
        auto* item = tree_->itemAt(pos);
        if (!item) return;
        tree_->setCurrentItem(item);
        if (!rename->isEnabled()) return;
        QMenu menu(this);
        menu.addAction(rename);
        menu.exec(tree_->viewport()->mapToGlobal(pos));
    });
    connect(rename, &QAction::triggered, this, [this] {
        auto* item = groupFilter_->hasFocus() ? tree_->topLevelItem(groupFilter_->currentIndex() - 1) : tree_->currentItem();
        if (!item) return;
        auto* parent = item->parent();
        const QVariant at = item->data(0, Qt::UserRole); // un style, dans un groupe ou hors d'eux
        const int group = at.isValid() ? at.toPoint().x() : tree_->indexOfTopLevelItem(item);
        const int index = at.isValid() ? at.toPoint().y() : -1;
        if (!StyleLibrary::instance().isUser(group)) return;
        const bool expanded = (parent ? parent : item)->isExpanded();
        bool ok = false;
        const QString name = QInputDialog::getText(this, tr("Renommer…"), tr("Nom :"), QLineEdit::Normal, item->text(0), &ok);
        if (!ok || !StyleLibrary::instance().rename(group, index, name)) return;
        // Le signal changed a reconstruit les lignes.
        auto* row = rowOf(group, index);
        if (!row) return;
        if (auto* folder = index < 0 ? row : row->parent()) folder->setExpanded(expanded);
        tree_->setCurrentItem(row);
        if (!grid_->isHidden()) {
            if (index < 0) groupFilter_->setCurrentIndex(group + 1);
            else rebuildGrid();
        }
    });
    connect(tree_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
        const QVariant v = item->data(0, Qt::UserRole);
        if (v.isValid()) choose(v.toPoint().x(), v.toPoint().y(), QApplication::keyboardModifiers() & Qt::ShiftModifier);
    });
    connect(tree_, &QTreeWidget::currentItemChanged, this, [this, rename](QTreeWidgetItem* item) {
        const QVariant v = item ? item->data(0, Qt::UserRole) : QVariant();
        remove_->setEnabled(v.isValid() && StyleLibrary::instance().isUser(v.toPoint().x()));
        rename->setEnabled(item && StyleLibrary::instance().isUser(v.isValid() ? v.toPoint().x() : tree_->indexOfTopLevelItem(item)));
    });
    connect(clear_, &QToolButton::clicked, this, &StylePicker::clearRequested);
    connect(add_, &QToolButton::clicked, this, &StylePicker::newRequested);
    connect(remove_, &QToolButton::clicked, this, [this] {
        const QTreeWidgetItem* item = tree_->currentItem();
        const QVariant v = item ? item->data(0, Qt::UserRole) : QVariant();
        if (v.isValid()) StyleLibrary::instance().remove(v.toPoint().x(), v.toPoint().y());
    });
    remove_->setEnabled(false);
    // Suppr et Retour arrière : comme la corbeille, un style livré reste
    for (QWidget* list : {static_cast<QWidget*>(tree_), static_cast<QWidget*>(grid_)})
        new DeleteKey(list, [this](bool press) {
            if (press) remove_->click();
            return press || tree_->currentItem();
        });
    // La liste reste la référence pour la sélection, la suppression et l'export.
    connect(groupFilter_, &QComboBox::currentIndexChanged, this, [this](int index) {
        tree_->setCurrentItem(index > 0 ? tree_->topLevelItem(index - 1) : nullptr);
        rebuildGrid();
    });
    connect(grid_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const QPoint at = item->data(Qt::UserRole).toPoint();
        if (auto* row = rowOf(at.x(), at.y())) tree_->setCurrentItem(row);
    });
    connect(grid_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        const QPoint at = item->data(Qt::UserRole).toPoint();
        choose(at.x(), at.y(), QApplication::keyboardModifiers() & Qt::ShiftModifier);
    });
    if (panel) showGrid(QSettings().value(QStringLiteral("styles/gridView"), false).toBool());
}

void StylePicker::showGrid(bool enabled)
{
    tree_->setVisible(!enabled);
    groupFilter_->setVisible(enabled);
    grid_->setVisible(enabled);
    if (enabled) {
        if (auto* item = tree_->currentItem(); item && (item->parent() ? groupFilter_->currentIndex() > 0 : item->isSelected())) {
            const QSignalBlocker block(groupFilter_);
            const bool outside = !item->parent() && item->data(0, Qt::UserRole).isValid(); // hors des groupes : dans tous les styles seulement
            groupFilter_->setCurrentIndex(outside ? 0 : tree_->indexOfTopLevelItem(item->parent() ? item->parent() : item) + 1);
        }
        rebuildGrid();
    } else if (auto* item = tree_->currentItem()) {
        if (item->parent()) item->parent()->setExpanded(true);
        tree_->scrollToItem(item);
    }
}

void StylePicker::rebuildGrid()
{
    const QSignalBlocker block(grid_);
    grid_->clear();
    const auto* selected = tree_->currentItem();
    const int filter = groupFilter_->currentIndex() - 1;
    const auto& groups = StyleLibrary::instance().groups();
    for (int group = 0; group < static_cast<int>(groups.size()); ++group) {
        if (filter >= 0 && filter != group) continue;
        for (int i = 0; i < static_cast<int>(groups[size_t(group)].items.size()); ++i) {
            auto* entry = rowOf(group, i);
            // Garder les vignettes jusqu'à la prochaine modification de la bibliothèque.
            if (!entry->data(0, Qt::UserRole + 1).isValid())
                entry->setData(0, Qt::UserRole + 1, styleIcon(groups[size_t(group)].items[size_t(i)], 42));
            auto* item = new QListWidgetItem(entry->data(0, Qt::UserRole + 1).value<QIcon>(), QString(), grid_);
            item->setData(Qt::UserRole, entry->data(0, Qt::UserRole));
            item->setData(Qt::AccessibleTextRole, entry->text(0));
            item->setToolTip(entry->parent() ? entry->parent()->text(0) + QStringLiteral(" › ") + entry->text(0) : entry->text(0));
            if (entry == selected) grid_->setCurrentItem(item);
        }
    }
    if (grid_->currentItem()) grid_->scrollToItem(grid_->currentItem());
}

QTreeWidgetItem* StylePicker::rowOf(int group, int index) const
{
    // Les styles hors des groupes suivent les groupes, au même niveau qu'eux
    const int named = static_cast<int>(StyleLibrary::instance().namedGroups());
    if (group >= named) return index < 0 ? nullptr : tree_->topLevelItem(named + index);
    auto* row = tree_->topLevelItem(group);
    return row && index >= 0 ? row->child(index) : row;
}

std::optional<img::StylePreset> StylePicker::selectedStyle() const
{
    const QTreeWidgetItem* item = tree_->currentItem();
    const QVariant v = item ? item->data(0, Qt::UserRole) : QVariant();
    if (!v.isValid()) return std::nullopt;
    const auto& groups = StyleLibrary::instance().groups();
    const QPoint at = v.toPoint();
    if (at.x() < 0 || at.x() >= static_cast<int>(groups.size())) return std::nullopt;
    const auto& items = groups[static_cast<size_t>(at.x())].items;
    if (at.y() < 0 || at.y() >= static_cast<int>(items.size())) return std::nullopt;
    return items[static_cast<size_t>(at.y())];
}

void StylePicker::fillMenu(QMenu& menu)
{
    // Vue en grille, Vue en liste (radio), séparateur, Nouveau groupe…, Charger…, Enregistrer…
    QAction* grid = menu.addAction(tr("Vue en grille"));
    grid->setObjectName(QStringLiteral("stylesGridView"));
    grid->setCheckable(true);
    grid->setChecked(!grid_->isHidden());
    QAction* list = menu.addAction(tr("Vue en liste"));
    list->setObjectName(QStringLiteral("stylesListView"));
    list->setCheckable(true);
    list->setChecked(grid_->isHidden());
    auto* views = new QActionGroup(&menu);
    views->addAction(grid);
    views->addAction(list);
    connect(views, &QActionGroup::triggered, this, [this, grid](QAction* selected) {
        const bool enabled = selected == grid;
        QSettings().setValue(QStringLiteral("styles/gridView"), enabled);
        showGrid(enabled);
    });
    menu.addSeparator();
    QAction* group = menu.addAction(tr("Nouveau groupe…"));
    group->setObjectName(QStringLiteral("stylesNewGroup"));
    connect(group, &QAction::triggered, this, [] { StyleLibrary::instance().newGroup(); });
    QAction* load = menu.addAction(tr("Charger…"));
    load->setObjectName(QStringLiteral("stylesLoad"));
    connect(load, &QAction::triggered, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Charger des styles"), {}, tr("Bibliothèque de styles (*.asl)"));
        if (path.isEmpty()) return;
        QStringList notes;
        if (const QString error = StyleLibrary::instance().importFile(path, &notes); !error.isEmpty())
            emit message(tr("%1 n'est pas une bibliothèque de styles (.asl) : %2").arg(QFileInfo(path).fileName(), error));
        else if (!notes.isEmpty())
            emit message(tr("Styles chargés avec des changements : %1").arg(notes.join(QLatin1Char(' '))));
    });
    // Enregistrer… : le style choisi, sinon tous les styles
    bool any = false;
    for (const auto& g : StyleLibrary::instance().groups()) any = any || !g.items.empty();
    QAction* save = menu.addAction(tr("Enregistrer…"));
    save->setObjectName(QStringLiteral("stylesSave"));
    save->setEnabled(any);
    connect(save, &QAction::triggered, this, [this] {
        std::vector<img::StylePreset> styles;
        QString stem = tr("Styles");
        if (const auto sel = selectedStyle()) {
            styles.push_back(*sel);
            stem = QString::fromStdString(sel->name);
            stem.remove(QRegularExpression(QStringLiteral("[/\\\\:*?\"<>|]")));
            if (stem.trimmed().isEmpty()) stem = tr("Styles");
        } else {
            for (const auto& g : StyleLibrary::instance().groups()) styles.insert(styles.end(), g.items.begin(), g.items.end());
        }
        const QString path = QFileDialog::getSaveFileName(this, tr("Enregistrer les styles"), stem.trimmed() + QStringLiteral(".asl"),
                                                          tr("Bibliothèque de styles (*.asl)"));
        if (path.isEmpty()) return;
        QStringList notes;
        if (const QString error = StyleLibrary::exportFile(path, styles, &notes); !error.isEmpty())
            emit message(tr("Les styles n'ont pas pu être enregistrés : %1").arg(error));
        else
            emit message(tr("%n style(s) enregistré(s) dans %1", nullptr, static_cast<int>(styles.size())).arg(QFileInfo(path).fileName()) +
                         (notes.isEmpty() ? QString() : QStringLiteral(" ") + notes.join(QLatin1Char(' '))));
    });
}

void StylePicker::setStyleable(bool on)
{
    clear_->setEnabled(on);
    add_->setEnabled(on);
}

bool StylePicker::styleable() const { return clear_->isEnabled(); }

void StylePicker::rebuild()
{
    QSet<QString> open;
    for (int g = 0; g < tree_->topLevelItemCount(); ++g)
        if (tree_->topLevelItem(g)->isExpanded()) open.insert(tree_->topLevelItem(g)->text(0));
    const bool first = tree_->topLevelItemCount() == 0;
    const QSignalBlocker block(groupFilter_);
    const QString name = groupFilter_->currentIndex() > 0 ? groupFilter_->currentText() : QString();
    groupFilter_->clear();
    groupFilter_->addItem(tr("Tous les styles"));
    tree_->clear();
    const auto& groups = StyleLibrary::instance().groups();
    const size_t named = StyleLibrary::instance().namedGroups();
    for (size_t g = 0; g < groups.size(); ++g) {
        auto* group = g < named ? new QTreeWidgetItem(tree_, {QString::fromStdString(groups[g].name)}) : nullptr;
        if (group) groupFilter_->addItem(group->text(0));
        if (group && !name.isEmpty() && group->text(0) == name) groupFilter_->setCurrentIndex(int(g) + 1);
        if (group) group->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled);
        for (size_t i = 0; i < groups[g].items.size(); ++i) {
            const img::StylePreset& s = groups[g].items[i];
            const QStringList label{QString::fromStdString(s.name)};
            auto* item = group ? new QTreeWidgetItem(group, label) : new QTreeWidgetItem(tree_, label);
            item->setIcon(0, styleIcon(s, 32));
            item->setData(0, Qt::UserRole, QPoint(static_cast<int>(g), static_cast<int>(i)));
        }
        if (group) group->setExpanded(first ? g == 0 : open.contains(group->text(0)) || g + 1 == named);
    }
    if (!grid_->isHidden()) rebuildGrid();
}

void StylePicker::choose(int group, int index, bool add)
{
    const auto& groups = StyleLibrary::instance().groups();
    if (group < 0 || group >= static_cast<int>(groups.size())) return;
    const auto& items = groups[static_cast<size_t>(group)].items;
    if (index < 0 || index >= static_cast<int>(items.size())) return;
    emit chosen(items[static_cast<size_t>(index)], add);
}
