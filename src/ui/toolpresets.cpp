#include "toolpresets.h"

#include "icons.h"
#include "toolsettings.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QListWidget>
#include <QSettings>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace {

// Outils dont la forme fait partie des options
bool hasBrush(Tool t)
{
    switch (t) {
    case Tool::Brush: case Tool::Pencil: case Tool::Eraser: case Tool::CloneStamp: case Tool::Healing: case Tool::SpotHealing:
    case Tool::Remove: case Tool::HistoryBrush: case Tool::ArtHistoryBrush: case Tool::MixerBrush: case Tool::PatternStamp:
    case Tool::QuickSelection: case Tool::SelectionBrush: case Tool::Blur: case Tool::Sharpen: case Tool::Smudge: case Tool::Dodge:
    case Tool::Burn: case Tool::Sponge: case Tool::ColorReplacement: case Tool::BackgroundEraser: case Tool::AdjustmentBrush:
        return true;
    default:
        return false;
    }
}

img::BrushSettings& brushOf(ToolState& s, Tool t)
{
    const Tool keep = s.tool;
    s.tool = t;
    img::BrushSettings& b = s.activeBrush();
    s.tool = keep;
    return b;
}

} // namespace

bool toolPaintsColor(Tool t)
{
    return t == Tool::Brush || t == Tool::Pencil || t == Tool::MixerBrush || t == Tool::ColorReplacement || t == Tool::PaintBucket ||
           t == Tool::Gradient || ToolState::shapeTool(t) || t == Tool::Type || t == Tool::VerticalType;
}

QVariantMap captureToolOptions(const ToolState& tools, Tool tool)
{
    ToolState& s = const_cast<ToolState&>(tools); // brushOf ne fait que lire
    QVariantMap m;
    if (hasBrush(tool)) m.insert(QStringLiteral("brush"), brushToMap(brushOf(s, tool)));
    switch (tool) {
    case Tool::Eraser:
        m.insert(QStringLiteral("eraserMode"), static_cast<int>(tools.eraserMode));
        m.insert(QStringLiteral("eraseToHistory"), tools.eraseToHistory);
        break;
    case Tool::Pencil: m.insert(QStringLiteral("autoErase"), tools.autoErase); break;
    case Tool::CloneStamp:
        m.insert(QStringLiteral("aligned"), tools.clone.aligned);
        m.insert(QStringLiteral("sample"), static_cast<int>(tools.clone.sample));
        break;
    case Tool::PaintBucket:
        m.insert(QStringLiteral("tolerance"), tools.bucket.tolerance);
        m.insert(QStringLiteral("contiguous"), tools.bucket.contiguous);
        m.insert(QStringLiteral("antialias"), tools.bucket.antialias);
        m.insert(QStringLiteral("allLayers"), tools.bucket.allLayers);
        m.insert(QStringLiteral("opacity"), tools.bucket.opacity);
        m.insert(QStringLiteral("mode"), static_cast<int>(tools.bucket.mode));
        break;
    case Tool::MagicWand:
        m.insert(QStringLiteral("tolerance"), tools.wand.tolerance);
        m.insert(QStringLiteral("contiguous"), tools.wand.contiguous);
        m.insert(QStringLiteral("antialias"), tools.wand.antialias);
        m.insert(QStringLiteral("allLayers"), tools.wand.allLayers);
        m.insert(QStringLiteral("sampleSize"), tools.wand.sampleSize);
        break;
    case Tool::Crop: m.insert(QStringLiteral("cropDelete"), tools.cropDelete); break;
    default: break;
    }
    return m;
}

void applyToolOptions(ToolState& tools, Tool tool, const QVariantMap& m)
{
    if (hasBrush(tool) && m.contains(QStringLiteral("brush"))) brushFromMap(m.value(QStringLiteral("brush")).toMap(), brushOf(tools, tool));
    const auto flag = [&](const char* key, bool& v) {
        if (m.contains(QLatin1String(key))) v = m.value(QLatin1String(key)).toBool();
    };
    const auto number = [&](const char* key, int& v, int lo, int hi) {
        if (m.contains(QLatin1String(key))) v = std::clamp(m.value(QLatin1String(key)).toInt(), lo, hi);
    };
    switch (tool) {
    case Tool::Eraser: {
        int mode = static_cast<int>(tools.eraserMode);
        number("eraserMode", mode, 0, 2);
        tools.eraserMode = static_cast<EraserMode>(mode);
        flag("eraseToHistory", tools.eraseToHistory);
        break;
    }
    case Tool::Pencil: flag("autoErase", tools.autoErase); break;
    case Tool::CloneStamp: {
        flag("aligned", tools.clone.aligned);
        int sample = static_cast<int>(tools.clone.sample);
        number("sample", sample, 0, 2);
        tools.clone.sample = static_cast<CloneSample>(sample);
        break;
    }
    case Tool::PaintBucket: {
        number("tolerance", tools.bucket.tolerance, 0, 255);
        flag("contiguous", tools.bucket.contiguous);
        flag("antialias", tools.bucket.antialias);
        flag("allLayers", tools.bucket.allLayers);
        number("opacity", tools.bucket.opacity, 1, 100);
        int mode = static_cast<int>(tools.bucket.mode);
        number("mode", mode, 0, static_cast<int>(img::BlendMode::Clear));
        tools.bucket.mode = static_cast<img::BlendMode>(mode);
        break;
    }
    case Tool::MagicWand:
        number("tolerance", tools.wand.tolerance, 0, 255);
        flag("contiguous", tools.wand.contiguous);
        flag("antialias", tools.wand.antialias);
        flag("allLayers", tools.wand.allLayers);
        number("sampleSize", tools.wand.sampleSize, 1, 101);
        break;
    case Tool::Crop: flag("cropDelete", tools.cropDelete); break;
    default: break;
    }
}

// ------------------------------------------------------------------ bibliothèque

ToolPresetLibrary& ToolPresetLibrary::instance()
{
    static ToolPresetLibrary lib;
    return lib;
}

ToolPresetLibrary::ToolPresetLibrary()
{
    const QVariantList saved = QSettings().value(QStringLiteral("toolPresets/list")).toList();
    for (const QVariant& v : saved) {
        const QVariantMap m = v.toMap();
        const int tool = m.value(QStringLiteral("tool"), -1).toInt();
        const QString name = m.value(QStringLiteral("name")).toString().trimmed();
        if (tool < 0 || tool > static_cast<int>(Tool::Zoom) || name.isEmpty()) continue;
        ToolPreset p{name, static_cast<Tool>(tool), m.value(QStringLiteral("options")).toMap(), std::nullopt};
        if (const QColor c(m.value(QStringLiteral("color")).toString()); c.isValid()) p.color = c;
        presets_.push_back(std::move(p));
    }
}

void ToolPresetLibrary::save() const
{
    QVariantList out;
    for (const ToolPreset& p : presets_) {
        QVariantMap m{{QStringLiteral("name"), p.name}, {QStringLiteral("tool"), static_cast<int>(p.tool)}, {QStringLiteral("options"), p.options}};
        if (p.color) m.insert(QStringLiteral("color"), p.color->name(QColor::HexArgb));
        out << m;
    }
    QSettings().setValue(QStringLiteral("toolPresets/list"), out);
}

void ToolPresetLibrary::add(ToolPreset preset)
{
    presets_.push_back(std::move(preset));
    save();
    emit changed();
}

void ToolPresetLibrary::remove(int index)
{
    if (index < 0 || index >= static_cast<int>(presets_.size())) return;
    presets_.erase(presets_.begin() + index);
    save();
    emit changed();
}

void ToolPresetLibrary::rename(int index, const QString& name)
{
    if (index < 0 || index >= static_cast<int>(presets_.size()) || name.trimmed().isEmpty()) return;
    presets_[static_cast<size_t>(index)].name = name.trimmed();
    save();
    emit changed();
}

QString ToolPresetLibrary::nextName(Tool tool) const
{
    const QString base = toolName(tool);
    for (int n = 1;; ++n) {
        const QString name = QStringLiteral("%1 %2").arg(base).arg(n);
        if (std::none_of(presets_.begin(), presets_.end(), [&](const ToolPreset& p) { return p.name == name; })) return name;
    }
}

// ------------------------------------------------------------------ liste

ToolPresetList::ToolPresetList(ToolState* tools, bool compact, QWidget* parent) : QWidget(parent), tools_(tools)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(compact ? 6 : 4, compact ? 6 : 4, compact ? 6 : 4, compact ? 6 : 4);
    v->setSpacing(4);
    list_ = new QListWidget;
    list_->setObjectName(QStringLiteral("toolPresetList"));
    list_->setIconSize(QSize(20, 20));
    list_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed); // renommer, comme Photoshop
    currentOnly_ = new QCheckBox(tr("Outil actif seulement"));
    currentOnly_->setObjectName(QStringLiteral("toolPresetCurrentOnly"));
    auto* create = new QToolButton;
    create->setIcon(icons::get(QStringLiteral("square-plus")));
    create->setToolTip(tr("Créer un outil prédéfini"));
    create->setObjectName(QStringLiteral("toolPresetCreate"));
    create->setAutoRaise(true);
    delete_ = new QToolButton(this); // parent ici : le mode compact ne le place dans aucune mise en page
    delete_->setIcon(icons::get(QStringLiteral("trash-2")));
    delete_->setToolTip(tr("Supprimer l'outil prédéfini"));
    delete_->setObjectName(QStringLiteral("toolPresetDelete"));
    delete_->setAutoRaise(true);
    if (compact) {
        // Sélecteur de la barre d'options : la liste, puis la case
        auto* top = new QHBoxLayout;
        top->addStretch();
        top->addWidget(create);
        v->addLayout(top);
        v->addWidget(list_, 1);
        v->addWidget(currentOnly_);
        delete_->hide();
    } else {
        // Panneau : la liste, puis la case et les boutons en bas
        v->addWidget(list_, 1);
        auto* bottom = new QHBoxLayout;
        bottom->addWidget(currentOnly_);
        bottom->addStretch();
        bottom->addWidget(create);
        bottom->addWidget(delete_);
        v->addLayout(bottom);
    }
    connect(currentOnly_, &QCheckBox::toggled, this, &ToolPresetList::refresh);
    connect(create, &QToolButton::clicked, this, &ToolPresetList::createRequested);
    connect(delete_, &QToolButton::clicked, this, [this] {
        if (QListWidgetItem* item = list_->currentItem()) ToolPresetLibrary::instance().remove(item->data(Qt::UserRole).toInt());
    });
    connect(list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) { emit chosen(item->data(Qt::UserRole).toInt()); });
    connect(list_, &QListWidget::itemChanged, this, [](QListWidgetItem* item) {
        const int index = item->data(Qt::UserRole).toInt();
        const auto& presets = ToolPresetLibrary::instance().presets();
        if (index >= 0 && index < static_cast<int>(presets.size()) && presets[static_cast<size_t>(index)].name != item->text())
            ToolPresetLibrary::instance().rename(index, item->text());
    });
    connect(&ToolPresetLibrary::instance(), &ToolPresetLibrary::changed, this, &ToolPresetList::refresh);
    refresh();
}

void ToolPresetList::refresh()
{
    const QSignalBlocker block(list_);
    list_->clear();
    const auto& presets = ToolPresetLibrary::instance().presets();
    for (size_t i = 0; i < presets.size(); ++i) {
        const ToolPreset& p = presets[i];
        if (currentOnly_->isChecked() && p.tool != tools_->tool) continue;
        auto* item = new QListWidgetItem(icons::get(QLatin1String(toolInfo(p.tool).icon)), p.name, list_);
        item->setData(Qt::UserRole, static_cast<int>(i));
        item->setFlags(item->flags() | Qt::ItemIsEditable);
    }
    delete_->setEnabled(list_->count() > 0);
}
