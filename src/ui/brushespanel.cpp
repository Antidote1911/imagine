#include "brushespanel.h"

#include "scaledslider.h"
#include "icons.h"
#include "presetnames.h"
#include "toolstate.h"
#include "toolsettings.h"
#include "core/psd/abr.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>
#include <QSaveFile>
#include <QSet>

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
    auto* options = new QToolButton;
    options->setObjectName(QStringLiteral("brushesMenu"));
    options->setAutoRaise(true);
    options->setToolTip(tr("Menu du panneau Formes"));
    options->setIcon(icons::get(QStringLiteral("ellipsis")));
    options->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(options);
    options->setMenu(menu);
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        fillMenu(*menu);
    });
    row->addWidget(options);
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
    list_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    fillBrushPresetList(list_, 120, 30);
    connect(&BrushLibrary::instance(), &BrushLibrary::presetsRemoved, this, [this](const QSet<QString>& names) {
        // Une nouvelle forme de même nom ne remplace pas celle qu'un autre outil avait choisie.
        std::erase_if(tools_->brushPresets, [&](const auto& entry) { return names.contains(QString::fromStdString(entry.second)); });
    });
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

void BrushesPanel::fillMenu(QMenu& menu) { fillLibraryMenu(menu, list_, this); }

void BrushesPanel::fillLibraryMenu(QMenu& menu, QTreeWidget* list, QWidget* parent)
{
    auto* load = menu.addAction(tr("Importer des formes…"), parent, [parent] { BrushLibrary::instance().askImport(parent); });
    load->setObjectName(QStringLiteral("brushesImport"));
    QList<int> indices;
    for (QTreeWidgetItemIterator it(list, QTreeWidgetItemIterator::Selected); *it; ++it) {
        const auto index = (*it)->data(0, Qt::UserRole);
        if (index.isValid()) indices.append(index.toInt());
    }
    auto* save = menu.addAction(tr("Exporter les formes sélectionnées…"), parent, [parent, indices] {
        BrushLibrary::instance().askExport(parent, indices);
    });
    save->setObjectName(QStringLiteral("brushesExport"));
    save->setEnabled(!indices.isEmpty());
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
    if (preset.foreground) emit foregroundChanged();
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

BrushLibrary::BrushLibrary() { readSettings(); }

void BrushLibrary::reload()
{
    all_.clear();
    readSettings();
    emit changed();
}

void BrushLibrary::readSettings()
{
    QSettings settings;
    if (settings.contains(QStringLiteral("brushes/library"))) {
        // Liste retouchée par le Gestionnaire : formes intégrées par leur nom d'origine, formes de l'utilisateur entières
        QHash<int, std::shared_ptr<const img::BrushTip>> tips;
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
            if (m.contains(QStringLiteral("brush"))) {
                img::BrushPreset p;
                p.name = m.value(QStringLiteral("name")).toString().toStdString();
                if (p.name.empty()) continue;
                p.group = m.value(QStringLiteral("group")).toString().toStdString();
                for (const QString& name : m.value(QStringLiteral("folder")).toStringList()) p.folder.push_back(name.toStdString());
                p.capturesSize = m.value(QStringLiteral("capturesSize"), true).toBool();
                p.capturesToolSettings = m.value(QStringLiteral("capturesTool")).toBool();
                const QColor foreground(m.value(QStringLiteral("foreground")).toString());
                if (foreground.isValid()) p.foreground = toRgba8(foreground);
                const auto brush = m.value(QStringLiteral("brush")).toMap();
                brushFromMap(brush, p.brush);
                p.brush.aliased = m.value(QStringLiteral("aliased")).toBool();
                if (m.contains(QStringLiteral("tipId"))) {
                    const int id = m.value(QStringLiteral("tipId")).toInt();
                    if (p.brush.tip) tips.insert(id, p.brush.tip);
                    else p.brush.tip = tips.value(id);
                    if (!p.brush.tip) continue;
                }
                all_.push_back({std::move(p), {}});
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
    QHash<const img::BrushTip*, int> tips;
    for (const Entry& e : all_) {
        const img::BrushPreset& p = e.preset;
        QVariantMap m;
        m.insert(QStringLiteral("name"), QString::fromStdString(p.name));
        if (!e.builtin.empty()) {
            m.insert(QStringLiteral("builtin"), QString::fromStdString(e.builtin));
            out << m;
            continue;
        }
        m.insert(QStringLiteral("group"), QString::fromStdString(p.group));
        QStringList folder;
        for (const auto& name : p.folder) folder.append(QString::fromStdString(name));
        m.insert(QStringLiteral("folder"), folder);
        m.insert(QStringLiteral("capturesSize"), p.capturesSize);
        m.insert(QStringLiteral("capturesTool"), p.capturesToolSettings);
        if (const auto& c = p.foreground)
            m.insert(QStringLiteral("foreground"), QColor(c->r, c->g, c->b, c->a).name(QColor::HexArgb));
        m.insert(QStringLiteral("aliased"), p.brush.aliased);
        img::BrushSettings brush = p.brush;
        if (const auto* tip = brush.tip.get()) {
            // Les formes d’une même bibliothèque partagent souvent une grande pointe. Seule la première en garde les octets.
            if (tips.contains(tip)) brush.tip.reset();
            else tips.insert(tip, static_cast<int>(tips.size()));
            m.insert(QStringLiteral("tipId"), tips.value(tip));
        }
        m.insert(QStringLiteral("brush"), brushToMap(brush));
        out << m;
    }
    QSettings settings;
    settings.setValue(QStringLiteral("brushes/library"), out);
    settings.remove(QStringLiteral("brushes/custom"));
}

PresetImport BrushLibrary::importAbr(const QString& path, QWidget* parent)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {{}, 0, file.errorString(), {}};
    const auto bytes = file.read(static_cast<qint64>(img::abr::kMaxFileBytes) + 1);
    if (file.error() != QFileDevice::NoError || !file.atEnd() || bytes.size() > static_cast<qsizetype>(img::abr::kMaxFileBytes))
        return {{}, 0, tr("Impossible de lire la bibliothèque de formes. La taille maximale est de 512 Mio."), {}};
    QString group = QFileInfo(path).completeBaseName().trimmed();
    if (group.isEmpty()) group = tr("Formes importées");
    img::abr::Report report;
    auto presets = img::abr::read({reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size())}, group.toStdString(), report);
    if (presets.empty()) return {{}, 0, tr("Ce fichier ne contient aucune forme lisible."), {}};

    QSet<QString> groups, names, removed;
    for (const Entry& e : all_) groups.insert(QString::fromStdString(e.preset.group));
    // Une ancienne bibliothèque peut encore contenir le nom complet.
    if (!groups.contains(group)) group = presetGroupName(PresetKind::Brushes, group);
    const auto replaceable = [original = group.toStdString()](const Entry& e) { return e.builtin.empty() && e.preset.group == original; };
    for (const Entry& e : all_)
        if (replaceable(e)) removed.insert(QString::fromStdString(e.preset.name));
    const auto target = choosePresetGroup(parent, PresetKind::Brushes, group, groups, int(removed.size()));
    if (target.name.isEmpty()) return {};
    if (target.replace) {
        if (target.name != group && groups.contains(target.name))
            return {{}, 0, tr("Le nom raccourci de ce groupe est déjà utilisé."), {}};
        std::erase_if(all_, replaceable);
        emit presetsRemoved(removed);
    }
    for (const Entry& e : all_) names.insert(QString::fromStdString(e.preset.name).toCaseFolded());
    // Le nom est aussi la clé par laquelle chaque outil retrouve sa forme.
    QHash<QString, int> suffixes;
    const auto unique = [&suffixes](QSet<QString>& used, const QString& base) {
        QString name = base;
        int& n = suffixes[base.toCaseFolded()];
        if (!n) n = 1;
        while (used.contains(name.toCaseFolded())) name = QStringLiteral("%1 %2").arg(base).arg(++n);
        used.insert(name.toCaseFolded());
        return name;
    };
    for (auto& p : presets) {
        p.group = target.name.toStdString();
        p.name = unique(names, QString::fromStdString(p.name)).toStdString();
        all_.push_back({std::move(p), {}});
    }
    save();
    emit changed();
    QStringList warnings;
    if (report.skipped) warnings << tr("%n forme(s) sans pointe lisible ignorée(s).", nullptr, static_cast<int>(report.skipped));
    if (report.reduced) warnings << tr("Les pointes sont ramenées à 8 bits et à 2 500 pixels de côté au maximum.");
    QStringList omitted;
    if (report.texture) omitted << tr("Texture");
    if (report.dual) omitted << tr("Forme double");
    if (report.pose) omitted << tr("Pose du pinceau");
    if (report.unsupportedTool) omitted << tr("Mode de fusion");
    if (!omitted.isEmpty()) warnings << tr("Réglages ignorés : %1.").arg(omitted.join(QStringLiteral(", ")));
    return {target.name, int(presets.size()), {}, warnings};
}

bool BrushLibrary::exportAbr(const QString& path, const QList<int>& indices, QString& message) const
{
    message.clear();
    std::vector<img::BrushPreset> presets;
    for (int index : indices) {
        const auto* preset = at(index);
        if (!preset) {
            message = tr("La forme sélectionnée n’est plus disponible.");
            return false;
        }
        auto& p = presets.emplace_back(*preset);
        if (!p.group.empty()) p.folder.insert(p.folder.begin(), p.group);
    }
    img::abr::Report report;
    const auto bytes = img::abr::write(presets, report);
    if (bytes.empty()) {
        message = tr("Impossible de convertir les formes sélectionnées au format ABR.");
        return false;
    }
    QSaveFile file(path);
    const auto size = static_cast<qint64>(bytes.size());
    if (!file.open(QIODevice::WriteOnly) || file.write(reinterpret_cast<const char*>(bytes.data()), size) != size || !file.commit()) {
        message = file.errorString();
        return false;
    }
    if (report.unsupportedTool) message = tr("Le fichier ABR ne conserve pas tous les réglages de l’outil.");
    return true;
}

bool BrushLibrary::askImport(QWidget* parent)
{
    const QString title = tr("Importer des formes");
    const auto path = QFileDialog::getOpenFileName(parent, title, QSettings().value(QStringLiteral("brushes/lastDir")).toString(),
                                                   tr("Formes Photoshop (*.abr *.ABR)"));
    if (path.isEmpty()) return false;
    const auto result = importAbr(path, parent);
    if (result.count) QSettings().setValue(QStringLiteral("brushes/lastDir"), QFileInfo(path).absolutePath());
    if (!result.error.isEmpty()) QMessageBox::warning(parent, title, result.error);
    else if (!result.notes.isEmpty()) QMessageBox::warning(parent, title, result.notes.join(QLatin1Char('\n')));
    return result.count > 0;
}

void BrushLibrary::askExport(QWidget* parent, const QList<int>& indices) const
{
    if (indices.isEmpty()) return;
    const QString title = tr("Exporter les formes sélectionnées");
    const auto start = QDir(QSettings().value(QStringLiteral("brushes/lastDir")).toString()).filePath(tr("Formes.abr"));
    QFileDialog dialog(parent, title, start, tr("Formes Photoshop (*.abr)"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix(QStringLiteral("abr")); // confirmation du remplacement sur le chemin complet
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty()) return;
    const QString path = dialog.selectedFiles().first();
    QString message;
    if (exportAbr(path, indices, message)) QSettings().setValue(QStringLiteral("brushes/lastDir"), QFileInfo(path).absolutePath());
    if (!message.isEmpty()) QMessageBox::warning(parent, title, message);
}

QIcon BrushLibrary::thumbnail(int index, int width, int height) const
{
    const auto* p = at(index);
    if (!p) return {};
    if (width != 120 || height != 30) return QIcon(brushPresetThumbnail(p->brush, width, height));
    // Le panneau et les sélecteurs de la barre d’options partagent la même vignette.
    auto& preview = all_[static_cast<size_t>(index)].preview;
    if (preview.isNull()) preview = QIcon(brushPresetThumbnail(p->brush, width, height));
    return preview;
}

void BrushLibrary::add(img::BrushPreset preset)
{
    preset.group.clear();
    all_.push_back({std::move(preset), {}});
    save();
    emit changed();
}

void BrushLibrary::addConverted(std::vector<img::BrushPreset> presets, const QString& group)
{
    if (presets.empty()) return;
    QSet<QString> groups, names;
    for (const Entry& e : all_) {
        groups.insert(QString::fromStdString(e.preset.group).toCaseFolded());
        names.insert(QString::fromStdString(e.preset.name).toCaseFolded());
    }
    const auto folder = group.isEmpty() ? std::string{} : uniquePresetName(groups, group).toStdString();
    for (auto& p : presets) {
        p.name = uniquePresetName(names, QString::fromStdString(p.name)).toStdString();
        p.group = folder;
        all_.push_back({std::move(p), {}});
    }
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
    // Deux bibliothèques peuvent contenir des formes de même nom.
    auto* current = list->currentItem();
    if (current && !text.isEmpty() && current->text(0) == text && current->data(0, Qt::UserRole).isValid()) return;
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
    const BrushLibrary& lib = BrushLibrary::instance();
    QPixmap pad(iconWidth, iconHeight);
    pad.fill(Qt::transparent);
    QPainter painter(&pad);
    icons::get(QStringLiteral("folder")).paint(&painter, QRect(2, (iconHeight - 16) / 2, 16, 16));
    painter.end();
    const QIcon icon(pad);
    // L’ordre des formes est celui de la bibliothèque. Une suite de chemins voisins partage ses dossiers parents.
    for (int i = 0; i < lib.count(); ++i) {
        const img::BrushPreset& p = *lib.at(i);
        auto* folder = list->invisibleRootItem();
        const auto enter = [&](const std::string& name) {
            const QString label = QString::fromStdString(name);
            auto* last = folder->childCount() ? folder->child(folder->childCount() - 1) : nullptr;
            if (last && !last->data(0, Qt::UserRole).isValid() && last->text(0) == label) folder = last;
            else {
                folder = new QTreeWidgetItem(folder, {label});
                folder->setFlags(Qt::ItemIsEnabled);
                folder->setIcon(0, icon);
                folder->setExpanded(true);
            }
        };
        if (!p.group.empty()) enter(p.group);
        for (const auto& name : p.folder) enter(name);
        auto* item = new QTreeWidgetItem(folder, {QString::fromStdString(p.name)});
        item->setIcon(0, lib.thumbnail(i, iconWidth, iconHeight));
        item->setData(0, Qt::UserRole, i);
        item->setToolTip(0, item->text(0));
    }
}
