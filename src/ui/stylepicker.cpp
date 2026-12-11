#include "stylepicker.h"

#include "icons.h"

#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

QString mineName() { return QObject::tr("Mes styles"); }

} // namespace

StyleLibrary& StyleLibrary::instance()
{
    static StyleLibrary library;
    return library;
}

StyleLibrary::StyleLibrary() : groups_(img::builtinStyles())
{
    // Styles créés lors des séances précédentes
    const QStringList saved = QSettings().value(QStringLiteral("styles/custom")).toStringList();
    img::StyleGroup mine{mineName().toStdString(), {}};
    for (const QString& line : saved) {
        const QByteArray bytes = QByteArray::fromBase64(line.toLatin1());
        if (auto p = img::decodeStylePreset(reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size())))
            mine.items.push_back(std::move(*p));
    }
    if (!mine.items.empty()) groups_.push_back(std::move(mine));
}

bool StyleLibrary::isUser(int group) const
{
    return group >= 0 && group < static_cast<int>(groups_.size()) && groups_[static_cast<size_t>(group)].name == mineName().toStdString();
}

void StyleLibrary::add(img::StylePreset preset)
{
    const std::string mine = mineName().toStdString();
    if (groups_.empty() || groups_.back().name != mine) groups_.push_back({mine, {}});
    groups_.back().items.push_back(std::move(preset));
    save();
    emit changed();
}

bool StyleLibrary::remove(int group, int index)
{
    if (!isUser(group)) return false;
    auto& items = groups_[static_cast<size_t>(group)].items;
    if (index < 0 || index >= static_cast<int>(items.size())) return false;
    items.erase(items.begin() + index);
    if (items.empty()) groups_.erase(groups_.begin() + group);
    save();
    emit changed();
    return true;
}

void StyleLibrary::save() const
{
    QStringList lines;
    if (!groups_.empty() && groups_.back().name == mineName().toStdString())
        for (const img::StylePreset& p : groups_.back().items) {
            const std::vector<uint8_t> bytes = img::encodeStylePreset(p);
            lines << QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size())).toBase64());
        }
    QSettings().setValue(QStringLiteral("styles/custom"), lines);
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

StylePicker::StylePicker(QWidget* parent) : QWidget(parent)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(2);
    tree_ = new QTreeWidget;
    tree_->setHeaderHidden(true);
    tree_->setIconSize(QSize(32, 32));
    tree_->setIndentation(14);
    root->addWidget(tree_, 1);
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
    group->setEnabled(false); // les groupes de l'utilisateur ne sont pas faits
    add_ = button("square-plus", tr("Créer un style"), "newStyle");
    remove_ = button("trash-2", tr("Supprimer le style"), "deleteStyle");
    root->addLayout(foot);
    rebuild();
    connect(&StyleLibrary::instance(), &StyleLibrary::changed, this, &StylePicker::rebuild);
    connect(tree_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
        const QVariant v = item->data(0, Qt::UserRole);
        if (v.isValid()) choose(v.toPoint().x(), v.toPoint().y(), QApplication::keyboardModifiers() & Qt::ShiftModifier);
    });
    connect(tree_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
        const QVariant v = item ? item->data(0, Qt::UserRole) : QVariant();
        remove_->setEnabled(v.isValid() && StyleLibrary::instance().isUser(v.toPoint().x()));
    });
    connect(clear_, &QToolButton::clicked, this, &StylePicker::clearRequested);
    connect(add_, &QToolButton::clicked, this, &StylePicker::newRequested);
    connect(remove_, &QToolButton::clicked, this, [this] {
        const QTreeWidgetItem* item = tree_->currentItem();
        const QVariant v = item ? item->data(0, Qt::UserRole) : QVariant();
        if (v.isValid()) StyleLibrary::instance().remove(v.toPoint().x(), v.toPoint().y());
    });
    remove_->setEnabled(false);
}

void StylePicker::setStyleable(bool on)
{
    clear_->setEnabled(on);
    add_->setEnabled(on);
}

void StylePicker::rebuild()
{
    QSet<QString> open;
    for (int g = 0; g < tree_->topLevelItemCount(); ++g)
        if (tree_->topLevelItem(g)->isExpanded()) open.insert(tree_->topLevelItem(g)->text(0));
    const bool first = tree_->topLevelItemCount() == 0;
    tree_->clear();
    const auto& groups = StyleLibrary::instance().groups();
    for (size_t g = 0; g < groups.size(); ++g) {
        auto* group = new QTreeWidgetItem(tree_, {QString::fromStdString(groups[g].name)});
        group->setFlags(Qt::ItemIsEnabled);
        for (size_t i = 0; i < groups[g].items.size(); ++i) {
            const img::StylePreset& s = groups[g].items[i];
            auto* item = new QTreeWidgetItem(group, {QString::fromStdString(s.name)});
            item->setIcon(0, styleIcon(s, 32));
            item->setData(0, Qt::UserRole, QPoint(static_cast<int>(g), static_cast<int>(i)));
        }
        group->setExpanded(first ? g == 0 : open.contains(group->text(0)) || g + 1 == groups.size());
    }
}

void StylePicker::choose(int group, int index, bool add)
{
    const auto& groups = StyleLibrary::instance().groups();
    if (group < 0 || group >= static_cast<int>(groups.size())) return;
    const auto& items = groups[static_cast<size_t>(group)].items;
    if (index < 0 || index >= static_cast<int>(items.size())) return;
    emit chosen(items[static_cast<size_t>(index)], add);
}
