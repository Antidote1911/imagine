#include "brushespanel.h"

#include "scaledslider.h"
#include "icons.h"
#include "toolstate.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QImage>
#include <QLabel>
#include <QPainter>
#include <QSettings>
#include <QPixmap>
#include <QSlider>
#include <QSpinBox>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <cmath>

// Vignette d'une forme : la pointe (réduite à la vignette), puis un court trait en S, gris clair sur transparent
QPixmap brushPresetThumbnail(const img::BrushSettings& preset, int w, int h)
{
    img::BrushSettings b = preset;
    b.seed = 7;
    b.opacity = 1;
    b.flow = std::max(b.flow, 0.3f);
    b.mode = img::BlendMode::Normal;
    b.buildUp = false;
    b.smoothing.amount = 0;
    img::Plane plane;
    // La pointe, à gauche
    img::BrushSettings tip = b;
    tip.size = std::min(b.size, static_cast<float>(h - 4));
    tip.shapeDynamics.enabled = tip.scattering.enabled = tip.transfer.enabled = tip.colorDynamics.enabled = false;
    {
        img::BrushStroke s(plane, tip, {220, 220, 220, 255}, false, {0, 0, h, h});
        s.begin(static_cast<float>(h) / 2, static_cast<float>(h) / 2, 1);
    }
    // Le trait, à droite : pression croissante puis décroissante
    b.size = std::min(b.size, static_cast<float>(h) * 0.6f);
    img::BrushStroke stroke(plane, b, {220, 220, 220, 255}, false, {h + 4, 0, w - h - 4, h});
    const int n = 40;
    const auto at = [&](int i) {
        const float t = static_cast<float>(i) / n;
        return std::pair{static_cast<float>(h + 10) + t * static_cast<float>(w - h - 20), static_cast<float>(h) / 2 + std::sin(t * 6.2832f) * static_cast<float>(h) / 5};
    };
    const auto pressure = [&](int i) { return std::sin(static_cast<float>(i) / n * 3.1416f) * 0.9f + 0.1f; };
    stroke.begin(at(0).first, at(0).second, pressure(0));
    for (int i = 1; i <= n; ++i) stroke.lineTo(at(i).first, at(i).second, pressure(i));
    QImage image(w, h, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < h; ++y) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const img::Rgba8 p = plane.pixels.pixel(x, y);
            line[x] = qRgba(p.r, p.g, p.b, p.a);
        }
    }
    return QPixmap::fromImage(image);
}

BrushesPanel::BrushesPanel(ToolState* tools, QWidget* parent) : QWidget(parent), tools_(tools)
{
    setObjectName(QStringLiteral("brushesPanel"));
    setMinimumSize(440, 480); // la liste montre les noms en entier
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(6, 6, 6, 6);
    // Taille, comme en haut du panneau de Photoshop
    auto* row = new QHBoxLayout;
    row->addWidget(new QLabel(tr("Taille :")));
    sizeSlider_ = new ScaledSlider(TrackScale::BrushSize);
    sizeSlider_->setRange(1, 5000);
    row->addWidget(sizeSlider_, 1);
    size_ = new QSpinBox;
    size_->setObjectName(QStringLiteral("brushesSize"));
    size_->setRange(1, 5000);
    size_->setSuffix(tr(" px"));
    size_->setKeyboardTracking(false);
    row->addWidget(size_);
    v->addLayout(row);
    connect(sizeSlider_, &QSlider::valueChanged, size_, &QSpinBox::setValue);
    connect(size_, &QSpinBox::valueChanged, sizeSlider_, &QSlider::setValue);
    connect(size_, &QSpinBox::valueChanged, this, [this](int value) {
        if (syncing_) return;
        tools_->activeBrush().size = static_cast<float>(value);
        emit changed();
    });

    list_ = new QTreeWidget;
    list_->setObjectName(QStringLiteral("brushesList"));
    list_->setHeaderHidden(true);
    list_->setIconSize(QSize(120, 30));
    list_->setRootIsDecorated(true);
    fillBrushPresetList(list_, 120, 30);
    connect(&BrushLibrary::instance(), &BrushLibrary::changed, list_, [this] {
        fillBrushPresetList(list_, 120, 30);
        refresh();
    });
    v->addWidget(list_, 1);
    connect(list_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
        const QVariant index = item->data(0, Qt::UserRole);
        if (!index.isValid()) return;
        if (const img::BrushPreset* p = BrushLibrary::instance().at(index.toInt())) apply(*p);
    });

    // Boutons du bas, dans l'ordre de Photoshop
    auto* bottom = new QHBoxLayout;
    const auto button = [&](const char* icon, const QString& tip, bool enabled) {
        auto* b = new QToolButton;
        b->setIcon(icons::get(QLatin1String(icon)));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setEnabled(enabled);
        bottom->addWidget(b);
        return b;
    };
    QToolButton* settings = button("settings", tr("Afficher ou masquer le panneau Paramètres de forme"), true);
    settings->setObjectName(QStringLiteral("brushesSettings"));
    connect(settings, &QToolButton::clicked, this, &BrushesPanel::brushSettingsRequested);
    bottom->addStretch(1);
    button("folder-plus", tr("Créer un groupe"), false);
    button("square-plus", tr("Créer une forme"), false);
    button("trash-2", tr("Supprimer la forme"), false);
    v->addLayout(bottom);
    refresh();
}

void BrushesPanel::refresh()
{
    syncing_ = true;
    size_->setValue(static_cast<int>(std::lround(tools_->activeBrush().size)));
    syncing_ = false;
    markBrushPreset(list_, tools_->hasBrush() ? tools_->brushPreset() : std::string());
}

void BrushesPanel::apply(const img::BrushPreset& preset)
{
    if (!tools_->hasBrush()) emit brushToolNeeded();
    tools_->pickBrushPreset(preset);
    refresh();
    emit changed();
}

bool BrushesPanel::choose(const QString& name)
{
    const BrushLibrary& lib = BrushLibrary::instance();
    for (int i = 0; i < lib.count(); ++i)
        if (QString::fromStdString(lib.at(i)->name) == name) {
            apply(*lib.at(i));
            return true;
        }
    return false;
}

// ------------------------------------------------------------------ bibliothèque

BrushLibrary& BrushLibrary::instance()
{
    static BrushLibrary lib;
    return lib;
}

namespace {

img::BrushPreset readUserBrush(const QVariantMap& m, bool* ok)
{
    img::BrushPreset p;
    const int w = m.value(QStringLiteral("w")).toInt(), h = m.value(QStringLiteral("h")).toInt();
    const QByteArray data = qUncompress(m.value(QStringLiteral("tip")).toByteArray());
    *ok = w > 0 && h > 0 && data.size() == static_cast<qsizetype>(w) * h;
    if (!*ok) return p;
    auto tip = std::make_shared<img::BrushTip>();
    tip->width = w;
    tip->height = h;
    tip->data.assign(data.begin(), data.end());
    p.name = m.value(QStringLiteral("name")).toString().toStdString();
    p.brush.tip = std::move(tip);
    p.brush.size = m.value(QStringLiteral("size"), std::max(w, h)).toFloat();
    p.brush.spacing = m.value(QStringLiteral("spacing"), 0.25).toFloat();
    p.brush.pressureSize = false;
    p.capturesSize = true;
    return p;
}

const img::BrushPreset* builtinBrush(const std::string& name)
{
    for (const img::BrushPreset& p : img::builtinBrushPresets())
        if (p.name == name) return &p;
    return nullptr;
}

} // namespace

BrushLibrary::BrushLibrary()
{
    QSettings settings;
    if (settings.contains(QStringLiteral("brushes/library"))) {
        // Liste retouchée par le Gestionnaire : formes intégrées par leur nom d'origine, formes de l'utilisateur entières
        for (const QVariant& v : settings.value(QStringLiteral("brushes/library")).toList()) {
            const QVariantMap m = v.toMap();
            const std::string origin = m.value(QStringLiteral("builtin")).toString().toStdString();
            if (!origin.empty()) {
                if (const img::BrushPreset* b = builtinBrush(origin)) {
                    Entry e{*b, origin};
                    e.preset.name = m.value(QStringLiteral("name"), QString::fromStdString(origin)).toString().toStdString();
                    all_.push_back(std::move(e));
                }
                continue;
            }
            bool ok = false;
            img::BrushPreset p = readUserBrush(m, &ok);
            if (ok) all_.push_back({std::move(p), {}});
        }
        return;
    }
    for (const img::BrushPreset& p : img::builtinBrushPresets()) all_.push_back({p, p.name});
    // Formes des séances précédentes : nom, taille, pas, largeur, hauteur, pointe compressée
    for (const QVariant& v : settings.value(QStringLiteral("brushes/custom")).toList()) {
        bool ok = false;
        img::BrushPreset p = readUserBrush(v.toMap(), &ok);
        if (ok) all_.push_back({std::move(p), {}});
    }
}

void BrushLibrary::save() const
{
    QVariantList out;
    for (const Entry& e : all_) {
        const img::BrushPreset& p = e.preset;
        QVariantMap m;
        m.insert(QStringLiteral("name"), QString::fromStdString(p.name));
        if (!e.builtin.empty()) {
            m.insert(QStringLiteral("builtin"), QString::fromStdString(e.builtin));
            out << m;
            continue;
        }
        if (!p.brush.tip) continue;
        m.insert(QStringLiteral("size"), p.brush.size);
        m.insert(QStringLiteral("spacing"), p.brush.spacing);
        m.insert(QStringLiteral("w"), p.brush.tip->width);
        m.insert(QStringLiteral("h"), p.brush.tip->height);
        m.insert(QStringLiteral("tip"), qCompress(QByteArray(reinterpret_cast<const char*>(p.brush.tip->data.data()), static_cast<qsizetype>(p.brush.tip->data.size()))));
        out << m;
    }
    QSettings settings;
    settings.setValue(QStringLiteral("brushes/library"), out);
    settings.remove(QStringLiteral("brushes/custom"));
}

void BrushLibrary::add(img::BrushPreset preset)
{
    preset.group.clear();
    all_.push_back({std::move(preset), {}});
    save();
    emit changed();
}

bool BrushLibrary::rename(int index, const QString& name)
{
    const QString text = name.trimmed();
    if (index < 0 || index >= count() || text.isEmpty()) return false;
    for (int i = 0; i < count(); ++i)
        if (i != index && QString::fromStdString(all_[static_cast<size_t>(i)].preset.name).compare(text, Qt::CaseInsensitive) == 0) return false;
    img::BrushPreset& p = all_[static_cast<size_t>(index)].preset;
    if (p.name == text.toStdString()) return true;
    p.name = text.toStdString();
    // Une forme intégrée renommée est une forme de l'utilisateur : elle garde sa place, sa pointe et son groupe
    save();
    emit changed();
    return true;
}

void BrushLibrary::remove(int index)
{
    if (index < 0 || index >= count()) return;
    all_.erase(all_.begin() + index);
    save();
    emit changed();
}

void BrushLibrary::move(int index, int to)
{
    if (index < 0 || index >= count() || to < 0 || to >= count() || to == index) return;
    Entry e = std::move(all_[static_cast<size_t>(index)]);
    all_.erase(all_.begin() + index);
    all_.insert(all_.begin() + to, std::move(e));
    save();
    emit changed();
}

void BrushLibrary::reset()
{
    all_.clear();
    for (const img::BrushPreset& p : img::builtinBrushPresets()) all_.push_back({p, p.name});
    QSettings().remove(QStringLiteral("brushes/library"));
    emit changed();
}

QString BrushLibrary::nextName(const QString& document) const
{
    if (!document.isEmpty()) {
        const auto taken = [this](const QString& name) {
            for (int i = 0; i < count(); ++i)
                if (QString::fromStdString(at(i)->name).compare(name, Qt::CaseInsensitive) == 0) return true;
            return false;
        };
        QString name = document;
        for (int n = 2; taken(name); ++n) name = QStringLiteral("%1 %2").arg(document).arg(n);
        return name;
    }
    for (int n = 1;; ++n) {
        const QString name = tr("Forme échantillon %1").arg(n);
        bool used = false;
        for (int i = 0; i < count(); ++i) used = used || QString::fromStdString(at(i)->name) == name;
        if (!used) return name;
    }
}

int BrushLibrary::count() const { return static_cast<int>(all_.size()); }

const img::BrushPreset* BrushLibrary::at(int index) const
{
    return index >= 0 && index < count() ? &all_[static_cast<size_t>(index)].preset : nullptr;
}

void markBrushPreset(QTreeWidget* list, const std::string& name)
{
    const QString text = QString::fromStdString(name);
    QTreeWidgetItem* found = nullptr;
    if (!text.isEmpty())
        for (QTreeWidgetItemIterator it(list); *it && !found; ++it)
            if ((*it)->data(0, Qt::UserRole).isValid() && (*it)->text(0) == text) found = *it;
    if (found == list->currentItem() && (found || list->selectedItems().isEmpty())) return;
    list->setCurrentItem(found);
    if (!found) list->clearSelection();
}

void fillBrushPresetList(QTreeWidget* list, int iconWidth, int iconHeight)
{
    list->clear();
    // Une suite de formes du même groupe fait un dossier ; les formes de l'utilisateur, sans groupe, restent hors des dossiers
    const BrushLibrary& lib = BrushLibrary::instance();
    QTreeWidgetItem* folder = nullptr;
    std::string current;
    for (int i = 0; i < lib.count(); ++i) {
        const img::BrushPreset& p = *lib.at(i);
        if (p.group.empty()) folder = nullptr;
        else if (!folder || p.group != current) {
            folder = new QTreeWidgetItem(list, {QString::fromStdString(p.group)});
            folder->setFlags(Qt::ItemIsEnabled);
            // Icône de dossier à gauche d'une case de la taille des vignettes
            QPixmap pad(iconWidth, iconHeight);
            pad.fill(Qt::transparent);
            QPainter painter(&pad);
            icons::get(QStringLiteral("folder")).paint(&painter, QRect(2, (iconHeight - 16) / 2, 16, 16));
            painter.end();
            folder->setIcon(0, QIcon(pad));
        }
        current = p.group;
        auto* item = folder ? new QTreeWidgetItem(folder, {QString::fromStdString(p.name)}) : new QTreeWidgetItem(list, {QString::fromStdString(p.name)});
        item->setIcon(0, QIcon(brushPresetThumbnail(p.brush, iconWidth, iconHeight)));
        item->setData(0, Qt::UserRole, i);
        item->setToolTip(0, item->text(0));
    }
    for (int i = 0; i < list->topLevelItemCount(); ++i)
        if (list->topLevelItem(i)->childCount() > 0) list->topLevelItem(i)->setExpanded(true);
}
