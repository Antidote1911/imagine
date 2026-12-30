// Filtres, modules externes et calques de réglage.
#include "mainwindow.h"
#include "appfolders.h"
#include "mainwindow_p.h"
#include "mainwindowmenus_p.h"

#include "actionrecorder.h"
#include "actionspanel.h"
#include "adjustdialogs.h"
#include "adjusticon.h"
#include "blendcombo.h"
#include "canvaswidget.h"
#include "colordialogs.h"
#include "colormenu.h"
#include "core/blendnative.h"
#include "core/filtergallery.h"
#include "core/psd/atn.h"
#include "core/silentpath.h"
#include "core/smartadjustment.h"
#include "core/smartobject.h"
#include "developlayer.h"
#include "filtergallery.h"
#include "icons.h"
#include "imagedialogs.h"
#include "opacityfield.h"
#include "optionsbar.h"
#include "patternpicker.h"
#include "propertiespanel.h"
#include "session.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QObject>
#include <QPointF>
#include <QPolygonF>
#include <QPushButton>
#include <QRectF>
#include <QScopedValueRollback>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalBlocker>
#include <QSize>
#include <QSlider>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStatusBar>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>
#include <QWidgetAction>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace mainwindow;

// ---------------------------------------------------------------- menu Image

void MainWindow::adjustNow(img::Adjustment::Kind kind, const QString& label)
{
    Session* s = idleSession();
    if (s && s->canAdjust()) s->adjust(img::Adjustment{.kind = kind}, label);
}

// Alt pendant le choix dans le menu (seul : le raccourci de Noir et blanc le contient), ou avec le raccourci
bool MainWindow::wantsLastAdjustment() const { return lastAdjustment_ || QApplication::keyboardModifiers() == Qt::AltModifier; }

void MainWindow::adjustDialog(bool (*run)(QWidget*, Session*))
{
    Session* s = idleSession();
    const AdjustDialog::AtLast last(wantsLastAdjustment());
    if (s && s->canAdjust() && !s->filterMaskKept()) run(this, s);
}

void MainWindow::renderArt(bool (*run)(QWidget*, Session*))
{
    Session* s = idleSession();
    if (!s) return;
    const img::Layer* l = s->doc().activeLayer();
    if (l && l->hasPixels() && !l->shape && !l->text && (l->pixelsLocked() || s->editingMask())) {
        QMessageBox::warning(this, tr("Imagine"), s->editingMask() ? tr("Le rendu ne s'applique pas à un masque.") : tr("Impossible : le calque est verrouillé."));
        return;
    }
    if (l && l->hasPixels() && s->refusedBeforeClip()) return;
    run(this, s);
}

void MainWindow::refuseOpenMerge()
{
    QMessageBox::warning(this, tr("Imagine"), tr("Impossible de fusionner les composants de forme : fermez ou supprimez d'abord les sous-tracés ouverts."));
}

void MainWindow::combineShapes(int op)
{
    Session* s = idleSession();
    if (!s || !s->canCombineShapes(op < 0)) return;
    static const char* labels[] = {"Réunir les formes", "Soustraire la forme du premier plan", "Réunir les formes au niveau du chevauchement",
                                   "Soustraire les formes au niveau du chevauchement"};
    const bool merge = op < 0;
    const QString label = merge ? tr("Fusionner les composants de forme") : tr(labels[op]);
    bool open = false;
    if (s->combineShapes(merge ? std::nullopt : std::optional(static_cast<img::PathOp>(op)), label, &open) || !merge) return;
    if (open) refuseOpenMerge();
    else
        QMessageBox::warning(this, tr("Imagine"), tr("Impossible de fusionner les composants de forme : un calque de forme est verrouillé."));
}

// command est l'un d'eux, ou Dernier filtre qui répète l'un d'eux
bool MainWindow::filtersInks(const QString& command) const
{
    const bool again = command == QLatin1String("filter.lastFilter") && lastFilter_ && lastFilter_->name == lastFilterName_;
    const QString& id = again ? lastFilterCommand_ : command;
    return std::ranges::any_of(kInkFilters, [&](const char* k) { return id == QLatin1String(k); });
}

bool MainWindow::displaceWith(const QString& mapPath)
{
    Session* s = idleSession();
    if (!s || !s->canAdjust()) return false;
    const auto load = [&](const QString& path, img::Document& doc) {
        if (path.isEmpty()) return false;
        QString error;
        if (QFileInfo(path).size() > (512LL << 20))
            error = tr("La carte de déplacement dépasse 512 Mo.");
        else if (readDocument(path, doc, {}, &error)) {
            // Le filtre refuse un fichier qui n'est pas en 8 bits ; un filtre dynamique qu'on modifie le garde (PhotoCraft #29512)
            if (doc.color.format.sample == img::SampleType::U8 || s->editedDisplacement()) return true;
            error = tr("La carte de déplacement doit être en 8 bits par couche.");
        } else if (readStopped_) return false;
        QMessageBox::warning(this, tr("Imagine"), tr("Impossible de lire la carte de déplacement « %1 ».").arg(QFileInfo(path).fileName())
                                                   + QLatin1Char('\n') + error);
        return false;
    };
    img::Document supplied;
    std::vector<DisplaceSource> sources;
    if (const auto wanted = std::exchange(displaceMap_, {}); wanted && actionsPanel_->playing()) { // une étape arrêtée avant n'en laisse pas
        // Sans document : un calque de celui-ci, ou ce qui se trouve sous le calque actif
        if (!wanted->find("path") && !wanted->find("document")) {
            DisplaceLayer only;
            if (const auto* which = wanted->find("layer")) {
                only.source = img::DisplaceLink::Source::Layer;
                const img::Document& doc = s->doc();
                for (int i = doc.layerCount() - 1; i >= 0 && !only.layer; --i)
                    if (which->isString() ? doc.layer(i).name == which->toString() : which->isNumber() && static_cast<double>(doc.layer(i).uid) == which->toNumber()) only.layer = doc.layer(i).uid;
                if (!only.layer) {
                    QMessageBox::warning(this, tr("Imagine"), tr("Le calque de la carte de déplacement est introuvable."));
                    return false;
                }
            }
            auto done = runDisplaceLayer(this, s, only);
            if (!done) return false;
            lastFilter_ = std::move(done);
            updateActions();
            return true;
        }
        const img::Document* map = nullptr;
        QString name;
        if (const auto* path = wanted->find("path")) {
            name = QString::fromStdString(path->toString());
            if (!load(name, supplied)) return false;
            map = &supplied;
        } else if (const auto* which = wanted->find("document")) {
            name = which->isString() ? QString::fromStdString(which->toString()) : QString();
            for (int i = 0; i < tabs_->count() && !map; ++i)
                if (auto* c = canvasAt(i); c && (which->isNumber() ? i == which->toNumber() : c->session()->title() == name || c->session()->path() == name)) map = &c->session()->doc();
        }
        if (!map) {
            QMessageBox::warning(this, tr("Imagine"), tr("Le document de la carte de déplacement est introuvable."));
            return false;
        }
        img::Document alone;
        if (const auto* id = wanted->find("layer"))
            for (int i = 0; i < map->layerCount(); ++i)
                if (map->layer(i).uid == id->toNumber()) {
                    alone = img::layerAlone(*map, i);
                    map = &alone;
                    break;
                }
        return displaceFrom(s, {{name, map}}, {});
    }
    if (mapPath.isEmpty()) sources.push_back({tr("Choisir un fichier après OK…")});
    else {
        if (!load(mapPath, supplied)) return false;
        sources.push_back({QFileInfo(mapPath).fileName(), &supplied});
    }
    for (int i = 0; i < tabs_->count(); ++i)
        if (auto* c = canvasAt(i)) {
            Session* src = c->session();
            if (std::none_of(sources.begin(), sources.end(), [&](const auto& entry) { return entry.doc == &src->doc(); }))
                sources.push_back({src->title(), &src->doc()});
        }
    return displaceFrom(s, sources, [&](img::Document& doc) {
        const QString path = QFileDialog::getOpenFileName(this, tr("Choisir une carte de déplacement"), QString(),
                                                         tr("Images (*.png *.jpg *.jpeg *.bmp *.tif *.tiff *.webp *.psd *.psb)"));
        return load(path, doc);
    });
}

bool MainWindow::displaceFrom(Session* s, const std::vector<DisplaceSource>& sources, const std::function<bool(img::Document&)>& choose)
{
    auto done = runDisplace(this, s, sources, choose, initialDisplacement_);
    if (!done) return false;
    lastFilter_ = std::move(done);
    updateActions();
    return true;
}

bool MainWindow::blendIntoSceneAllowed() const
{
    // Règle de PhotoCraft (relevée sur Photoshop) : un seul calque ciblé, de pixels ou objet dynamique, visible, non
    // vide, pas l'arrière-plan, qui ne couvre pas toute la zone de travail ; RVB, CMJN ou Lab en 8 ou 16 bits
    const Session* s = currentSession();
    if (!s) return false;
    const img::Document& d = s->doc();
    const img::ColorMode mode = d.color.format.mode;
    if (mode != img::ColorMode::Rgb && mode != img::ColorMode::Cmyk && mode != img::ColorMode::Lab) return false;
    if (d.color.format.sample == img::SampleType::F32 || d.selectedLayers().size() > 1) return false;
    const img::Layer* l = d.activeLayer();
    if (!l || l->background || !l->visible || l->group || l->adjustment || l->filterLayer || l->fill || l->text || l->shape) return false;
    const img::Rect b = l->smart ? l->bounds() : img::contentBounds(*l);
    const img::Rect c = d.bounds();
    if (b.empty()) return false;
    return !(b.x <= c.x && b.y <= c.y && b.right() >= c.right() && b.bottom() >= c.bottom());
}

void MainWindow::filterDialog(const std::function<std::optional<LastFilter>(QWidget*, Session*)>& run)
{
    Session* s = idleSession();
    if (!s || !s->canAdjust() || s->filterMaskKept()) return;
    if (auto done = run(this, s)) {
        lastFilter_ = std::move(done);
        updateActions();
    }
}

void MainWindow::quickFilter(const QString& name, FilterFn fn,
                             std::shared_ptr<std::optional<img::plugin::Error>> pluginError, bool layerCopy, int overlap)
{
    applyQuickFilter(LastFilter{name, std::move(fn), std::move(pluginError), layerCopy, overlap});
}

void MainWindow::applyQuickFilter(LastFilter filter)
{
    Session* s = idleSession();
    if (!s || !s->canAdjust(filter.layerCopy)) return;
    if (filter.renew) filter.fn = filter.renew(s);
    const uint64_t before = s->history().currentId();
    // Filtre dynamique sans boîte : ses réglages hors champs (graine, couleurs) gardés avec lui
    if (s->smartFilterPending() && !repeatingSmart_) s->setSmartFilterValues(smartFilterExtras());
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const auto apply = filter.pluginError ? makePluginFilter(s, filter.fn, filter.pluginError, filter.layerCopy, filter.overlap) : makeFilter(s, filter.fn);
    const bool ok = s->applyFilterNow(filter.wholeLayer ? onWholeLayer(s, apply) : apply, filter.name, filter.layerCopy, filter.fn.displacement);
    if (filter.pluginError) s->finishLate(); // son échec se dit tout de suite
    QApplication::restoreOverrideCursor();
    if (filter.pluginError && pluginFailed(s, before, filter.pluginError)) return;
    if (ok) {
        lastFilter_ = std::move(filter);
        updateActions();
    }
}

bool MainWindow::pluginFailed(Session* s, uint64_t stateBefore, const std::shared_ptr<std::optional<img::plugin::Error>>& error)
{
    if (!error || !error->has_value()) return false;
    const img::plugin::Error e = **error;
    error->reset();
    // Le filtre n'a rien changé (makePluginFilter) ; un état ajouté malgré tout est retiré
    if (s->history().currentId() != stateBefore) s->deleteHistoryFrom(s->history().index());
    QMessageBox::warning(this, tr("Modules externes"), QString::fromStdString(e.text()));
    return true;
}

QString MainWindow::pluginsFolder()
{
    return appfolders::writable(QStandardPaths::AppDataLocation) + QStringLiteral("/plugins");
}

void MainWindow::loadPlugins(bool force)
{
    QStringList folders{pluginsFolder()};
    if (prefs_.extraPluginsOn && !prefs_.extraPluginsFolder.isEmpty()) folders << prefs_.extraPluginsFolder;
    const QString key = folders.join(QLatin1Char('\n'));
    if (!force && key == pluginFolders_) return;
    pluginFolders_ = key;
    img::plugin::registry::clear();
    disabledPlugins_.clear();
    // Un module retiré ou remplacé ne sert plus aux fichiers ouverts ensuite
    smartFilterCache_.removeIf([](const auto& it) { return it.key().startsWith(QLatin1String(kPluginFilter)); });
    QStringList failures, silent = colorui::awaitedProfiles();
    pluginsAwaited_ = false;
    for (const QString& dir : folders) {
        // Un dossier supplémentaire sur un partage réseau éteint ne retient pas la fenêtre : ses modules viennent quand il répond
        // (PhotoCraft #33076)
        if (dir != folders.front() && !img::silentpath::answers(dir.toStdString())) {
            pluginsAwaited_ = true;
            silent << dir;
            continue;
        }
        if (!QFileInfo(dir).isDir()) continue;
        const img::plugin::registry::FolderReport r = img::plugin::registry::loadFolder(dir.toStdString());
        for (const auto& [file, error] : r.failed) failures << QStringLiteral("%1 : %2").arg(QFileInfo(QString::fromStdString(file)).fileName(), QString::fromStdString(error));
    }
    // Les modules désactivés dans « Gérer les modules externes » sont lus, puis retirés des menus
    for (const QString& id : QSettings().value(QStringLiteral("plugins/disabled")).toStringList())
        if (auto p = img::plugin::registry::get(id.toStdString())) {
            disabledPlugins_.push_back(p);
            img::plugin::registry::remove(id.toStdString());
        }
    if (!failures.isEmpty()) statusBar()->showMessage(tr("Modules externes non chargés : %1").arg(failures.join(QStringLiteral(" ; "))), 15000);
    else if (!silent.isEmpty()) statusBar()->showMessage(tr("Sans réponse, chargé dès que possible : %1").arg(silent.join(QStringLiteral(" ; "))), 15000);
    fillPluginMenu();
    // Les filtres dynamiques qui attendaient leur module
    if (area_)
        for (CanvasWidget* c : findChildren<CanvasWidget*>()) resolveSmartFilters(c->session());
}

void MainWindow::updateGalleryMenus()
{
    const bool shown = !galleryMenuItems_.isEmpty() && galleryMenuItems_.first()->isVisible();
    if (!filterMenu_ || shown == prefs_.galleryMenus) return;
    if (galleryMenuItems_.isEmpty()) {
        // Distorsion et Esthétiques ont déjà un sous-menu. Les quatre
        // autres dossiers prennent place avant le groupe indiqué.
        const char* const anchors[] = {"filter.blur.average", "filter.distort.displace", "filter.distort.displace",
                                       "filter.stylize.emboss", "filter.stylize.emboss", "filter.video.deInterlace"};
        auto* gallery = command(QStringLiteral("filter.filterGallery"));
        const auto& filters = img::gallery::filters();
        for (int group = 0; group < 6; ++group) {
            auto* anchor = command(QLatin1String(anchors[group]));
            auto* menu = anchor ? qobject_cast<QMenu*>(anchor->parent()) : nullptr;
            if (!menu) continue;
            if (group == 2 || group == 4) {
                galleryMenuItems_ << menu->addSeparator();
            } else {
                auto* before = menu->menuAction();
                menu = new ColorMenu(galleryCategoryName(group), filterMenu_);
                filterMenu_->insertMenu(before, menu);
                galleryMenuItems_ << menu->menuAction();
            }
            for (size_t i = 0; i < filters.size(); ++i) {
                if (filters[i].category != group) continue;
                const int index = static_cast<int>(i);
                auto* item = menu->addAction(galleryFilterName(index) + QStringLiteral("…"));
                item->setObjectName(QStringLiteral("filter.gallery.") + QString::fromStdString(filters[i].key));
                galleryMenuItems_ << item;
                item->setProperty("galleryEffect", true);
                item->setEnabled(galleryEffects_);
                connect(item, &QAction::triggered, this, [this, gallery, index] {
                    // Même commande pour le contrôle du calque, les actions,
                    // les objets dynamiques et la répétition du dernier filtre.
                    const QScopedValueRollback<int> restore(initialGalleryFilter_, index);
                    // Un effet seul reste possible là où la galerie est refusée
                    const bool refused = !gallery->isEnabled();
                    if (refused) gallery->setEnabled(true);
                    gallery->trigger();
                    if (refused) updateActions();
                });
            }
        }
    }
    for (auto* item : galleryMenuItems_) item->setVisible(prefs_.galleryMenus);
    // Un module Filter Factory peut partager le nom d'un groupe de la galerie.
    pluginRevision_ = UINT64_MAX;
    fillPluginMenu();
}

void MainWindow::fillPluginMenu()
{
    if (!filterMenu_) return;
    if (!pluginMenu_) {
        // En bas du menu Filtre, comme les modules externes de Photoshop (un sous-menu par éditeur) : le sous-menu
        // « Modules externes », avec l'installation d'un module
        filterMenu_->addSeparator();
        pluginMenu_ = filterMenu_->addMenu(tr("Modules externes"));
        pluginMenu_->setObjectName(QStringLiteral("pluginMenu"));
        pluginMenu_->setToolTipsVisible(true);
        // L'installation est dans Modules externes › Gérer les modules externes…, comme dans Photoshop
        pluginNone_ = pluginMenu_->addAction(tr("Aucun module externe installé"));
        pluginNone_->setObjectName(QStringLiteral("pluginNone"));
        pluginNone_->setEnabled(false);
    }
    if (pluginRevision_ == img::plugin::registry::revision()) return;
    pluginRevision_ = img::plugin::registry::revision();
    for (QAction* a : pluginActions_) {
        pluginMenu_->removeAction(a);
        a->deleteLater();
    }
    pluginActions_.clear();
    for (QObject* o : ffMenuItems_) {
        if (auto* menu = qobject_cast<QMenu*>(o)) filterMenu_->removeAction(menu->menuAction());
        else if (auto* a = qobject_cast<QAction*>(o); a && qobject_cast<QMenu*>(a->parent())) // séparateur dans un sous-menu
            static_cast<QMenu*>(a->parent())->removeAction(a);
        o->deleteLater();
    }
    ffMenuItems_.clear();
    auto plugins = img::plugin::registry::list();
    std::sort(plugins.begin(), plugins.end(), [](const auto& a, const auto& b) {
        return QString::fromStdString(a->manifest().name).localeAwareCompare(QString::fromStdString(b->manifest().name)) < 0;
    });
    Session* s = currentSession();
    QAction* before = pluginNone_;
    // Filtres Filter Factory : un sous-menu par catégorie en bas du menu Filtre, comme dans Photoshop (ajoutés à un
    // sous-menu de même nom quand il existe)
    std::map<QString, QMenu*, decltype([](const QString& a, const QString& b) { return a.localeAwareCompare(b) < 0; })> categories;
    const auto categoryMenu = [&](const QString& name) -> QMenu* {
        if (auto it = categories.find(name); it != categories.end()) return it->second;
        QMenu* menu = nullptr;
        for (QAction* a : filterMenu_->actions())
            if (a->isVisible() && a->menu() && a->menu() != pluginMenu_ && !ffMenuItems_.contains(a->menu()) && a->text().remove(QLatin1Char('&')) == name) {
                menu = a->menu();
                ffMenuItems_ << menu->addSeparator();
                break;
            }
        if (!menu) {
            menu = new QMenu(name, filterMenu_);
            menu->setObjectName(QStringLiteral("ffCategory:") + name);
            menu->setToolTipsVisible(true);
            ffMenuItems_ << menu;
        }
        categories[name] = menu;
        return menu;
    };
    bool anyWasm = false;
    for (const auto& p : plugins) {
        QMenu* menu = p->filterFactory() ? categoryMenu(QString::fromStdString(p->category())) : pluginMenu_;
        anyWasm |= !p->filterFactory();
        auto* a = new QAction(pluginMenuName(*p), menu);
        a->setObjectName(QStringLiteral("plugin:") + QString::fromStdString(p->id()));
        QString tip = QString::fromStdString(p->manifest().description);
        if (!p->manifest().author.empty() && !tip.contains(QString::fromStdString(p->manifest().author)))
            tip += (tip.isEmpty() ? QString() : QStringLiteral("\n")) + QString::fromStdString(p->manifest().author);
        a->setToolTip(tip);
        a->setProperty("layerCopy", p->manifest().layerCopy);
        a->setEnabled(s && (s->canAdjust(p->manifest().layerCopy) || (!p->manifest().layerCopy && s->takesSmartFilter())));
        const QString id = QString::fromStdString(p->id());
        connect(a, &QAction::triggered, this, [this, id] { runPlugin(id); });
        if (menu == pluginMenu_) menu->insertAction(before, a);
        else menu->addAction(a);
        pluginActions_ << a;
    }
    pluginNone_->setVisible(!anyWasm);
    // Les nouveaux sous-menus, dans l'ordre alphabétique, avant « Modules externes »
    for (const auto& [name, menu] : categories)
        if (ffMenuItems_.contains(menu)) filterMenu_->insertMenu(pluginMenu_->menuAction(), menu);
}

bool MainWindow::installPlugins(const QStringList& files)
{
    // Chaque fichier est vérifié (chargé) avant d'être copié dans le dossier des modules externes d'Imagine
    QDir().mkpath(pluginsFolder());
    QStringList installed, errors;
    for (const QString& file : files) {
        img::plugin::Error e;
        auto p = img::plugin::registry::loadFile(file.toStdString(), img::plugin::Limits{}, &e);
        if (!p) {
            errors << QStringLiteral("%1 : %2").arg(QFileInfo(file).fileName(), QString::fromStdString(e.text()));
            continue;
        }
        // Un module de même identifiant déjà dans le dossier est remplacé
        if (auto old = img::plugin::registry::get(p->id());
            old && QFileInfo(QString::fromStdString(old->source())).absolutePath() == QFileInfo(pluginsFolder()).absoluteFilePath())
            QFile::remove(QString::fromStdString(old->source()));
        const QString target = pluginsFolder() + QLatin1Char('/') + QFileInfo(file).fileName();
        if (QFileInfo(file).absoluteFilePath() != QFileInfo(target).absoluteFilePath()) {
            QFile::remove(target);
            if (!QFile::copy(file, target)) {
                errors << tr("%1 : copie impossible dans %2").arg(QFileInfo(file).fileName(), pluginsFolder());
                continue;
            }
        }
        installed << QString::fromStdString(p->manifest().name);
    }
    loadPlugins(true);
    if (!errors.isEmpty()) QMessageBox::warning(this, tr("Modules externes"), errors.join(QLatin1Char('\n')));
    if (!installed.isEmpty()) statusBar()->showMessage(tr("Module externe installé : %1").arg(installed.join(QStringLiteral(", "))), 8000);
    return errors.isEmpty();
}

std::vector<std::pair<std::shared_ptr<img::plugin::Plugin>, bool>> MainWindow::pluginList() const
{
    std::vector<std::pair<std::shared_ptr<img::plugin::Plugin>, bool>> out;
    for (auto& p : img::plugin::registry::list()) out.emplace_back(p, true);
    for (const auto& p : disabledPlugins_) out.emplace_back(p, false);
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        return QString::fromStdString(a.first->manifest().name).localeAwareCompare(QString::fromStdString(b.first->manifest().name)) < 0;
    });
    return out;
}

void MainWindow::setPluginEnabled(const QString& id, bool on)
{
    QStringList disabled = QSettings().value(QStringLiteral("plugins/disabled")).toStringList();
    disabled.removeAll(id);
    if (!on) disabled << id;
    if (disabled.isEmpty()) QSettings().remove(QStringLiteral("plugins/disabled"));
    else QSettings().setValue(QStringLiteral("plugins/disabled"), disabled);
    loadPlugins(true);
}

bool MainWindow::uninstallPlugin(const QString& id)
{
    for (const auto& [p, on] : pluginList()) {
        if (QString::fromStdString(p->id()) != id) continue;
        const QFileInfo file(QString::fromStdString(p->source()));
        // Seulement depuis le dossier des modules externes d'Imagine : un dossier supplémentaire appartient à l'utilisateur
        if (file.absolutePath() != QFileInfo(pluginsFolder()).absoluteFilePath() || !QFile::remove(file.absoluteFilePath())) return false;
        QStringList disabled = QSettings().value(QStringLiteral("plugins/disabled")).toStringList();
        if (disabled.removeAll(id)) QSettings().setValue(QStringLiteral("plugins/disabled"), disabled);
        loadPlugins(true);
        statusBar()->showMessage(tr("Module externe désinstallé : %1").arg(QString::fromStdString(p->manifest().name)), 8000);
        return true;
    }
    return false;
}

void MainWindow::managePluginsDialog()
{
    // Modules externes › Gérer les modules externes… : la liste des modules installés, chacun activé ou non, avec
    // l'installation et la désinstallation (dans Photoshop, la fenêtre des modules de Creative Cloud)
    loadPlugins();
    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("managePluginsDialog"));
    dlg.setWindowTitle(tr("Gérer les modules externes"));
    dlg.resize(720, 400);
    auto* v = new QVBoxLayout(&dlg);
    auto* tree = new QTreeWidget;
    tree->setObjectName(QStringLiteral("pluginList"));
    tree->setRootIsDecorated(false);
    tree->setHeaderLabels({tr("Nom"), tr("Type"), tr("Version"), tr("Auteur"), tr("Fichier")});
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    v->addWidget(tree, 1);
    auto* empty = new QLabel(tr("Aucun module externe installé. Les filtres WebAssembly (.wasm) et Filter Factory (.8bf, "
                                ".afs, .pff, .txt) s'installent avec « Installer… »."));
    empty->setWordWrap(true);
    v->addWidget(empty);
    auto* buttons = new QHBoxLayout;
    auto* install = new QPushButton(tr("Installer…"));
    install->setObjectName(QStringLiteral("pluginInstall"));
    auto* uninstall = new QPushButton(tr("Désinstaller"));
    uninstall->setObjectName(QStringLiteral("pluginUninstall"));
    auto* folder = new QPushButton(tr("Afficher le dossier"));
    folder->setObjectName(QStringLiteral("pluginFolder"));
    auto* close = new QPushButton(tr("Fermer"));
    buttons->addWidget(install);
    buttons->addWidget(uninstall);
    buttons->addWidget(folder);
    buttons->addStretch();
    buttons->addWidget(close);
    v->addLayout(buttons);
    const QString own = QFileInfo(pluginsFolder()).absoluteFilePath();
    const auto removable = [own](QTreeWidgetItem* item) { return item && QFileInfo(item->data(4, Qt::UserRole).toString()).absolutePath() == own; };
    const auto fill = [this, tree, empty, uninstall, removable] {
        const QSignalBlocker block(tree);
        const QString current = tree->currentItem() ? tree->currentItem()->data(0, Qt::UserRole).toString() : QString();
        tree->clear();
        for (const auto& [p, on] : pluginList()) {
            const img::plugin::Manifest& m = p->manifest();
            const QString source = QString::fromStdString(p->source());
            auto* item = new QTreeWidgetItem(tree, {QString::fromStdString(m.name), p->filterFactory() ? tr("Filter Factory") : tr("WebAssembly"),
                                                    QString::fromStdString(m.version), QString::fromStdString(m.author), QFileInfo(source).fileName()});
            item->setData(0, Qt::UserRole, QString::fromStdString(p->id()));
            item->setData(4, Qt::UserRole, source);
            item->setToolTip(4, QDir::toNativeSeparators(source));
            item->setCheckState(0, on ? Qt::Checked : Qt::Unchecked); // activé
            if (item->data(0, Qt::UserRole).toString() == current) tree->setCurrentItem(item);
        }
        empty->setVisible(tree->topLevelItemCount() == 0);
        uninstall->setEnabled(removable(tree->currentItem()));
    };
    fill();
    connect(tree, &QTreeWidget::currentItemChanged, &dlg, [uninstall, removable](QTreeWidgetItem* item) {
        uninstall->setEnabled(removable(item));
        uninstall->setToolTip(item && !removable(item) ? tr("Ce module vient d'un dossier supplémentaire (Préférences › Modules externes) : "
                                                            "retirez-le de ce dossier")
                                                       : QString());
    });
    connect(tree, &QTreeWidget::itemChanged, &dlg, [this, &dlg, fill](QTreeWidgetItem* item, int column) {
        if (column != 0) return;
        setPluginEnabled(item->data(0, Qt::UserRole).toString(), item->checkState(0) == Qt::Checked);
        QTimer::singleShot(0, &dlg, fill); // pas pendant le signal de l'élément, que fill() détruit
    });
    connect(install, &QPushButton::clicked, &dlg, [this, &dlg, fill] {
        const QStringList files = QFileDialog::getOpenFileNames(&dlg, tr("Installer un module externe"), QString(),
                                                                tr("Modules WebAssembly et filtres Filter Factory (*.wasm *.8bf *.afs *.pff *.txt)"));
        if (files.isEmpty()) return;
        installPlugins(files);
        fill();
    });
    connect(uninstall, &QPushButton::clicked, &dlg, [this, &dlg, tree, fill] {
        QTreeWidgetItem* item = tree->currentItem();
        if (!item) return;
        if (QMessageBox::question(&dlg, tr("Désinstaller"), tr("Désinstaller « %1 » ? Son fichier est supprimé du dossier des modules externes.").arg(item->text(0))) !=
            QMessageBox::Yes)
            return;
        if (!uninstallPlugin(item->data(0, Qt::UserRole).toString()))
            QMessageBox::warning(&dlg, tr("Modules externes"), tr("%1 ne peut pas être supprimé").arg(item->data(4, Qt::UserRole).toString()));
        fill();
    });
    connect(folder, &QPushButton::clicked, &dlg, [] {
        QDir().mkpath(pluginsFolder());
        QDesktopServices::openUrl(QUrl::fromLocalFile(pluginsFolder()));
    });
    connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);
    dlg.exec();
}

void MainWindow::runPlugin(const QString& id)
{
    auto plugin = img::plugin::registry::get(id.toStdString());
    if (!plugin) {
        QMessageBox::warning(this, tr("Modules externes"),
                             QString::fromStdString(img::plugin::Error{img::plugin::Error::Kind::NotFound, id.toStdString()}.text()));
        return;
    }
    Session* s = idleSession();
    if (s && s->takesSmartFilter() && !plugin->manifest().layerCopy) {
        runSmartPlugin(id);
        return;
    }
    if (!s || !s->canAdjust(plugin->manifest().layerCopy)) return;
    const auto values = [&](const img::json::Value& params) { return std::vector<std::string>{pluginFilterValue(*plugin, params)}; };
    if (plugin->manifest().params.empty()) { // sans réglage : appliqué tout de suite
        const uint64_t was = s->history().currentId();
        const QSize canvas(s->doc().width(), s->doc().height());
        auto error = std::make_shared<std::optional<img::plugin::Error>>();
        quickFilter(pluginMenuName(*plugin), pluginFilterFn(plugin, img::json::Value::object(), canvas, error), error, plugin->manifest().layerCopy,
                    plugin->manifest().overlap);
        if (s->history().currentId() != was && lastFilter_ && !plugin->manifest().layerCopy) rememberPlugin(*lastFilter_, values(img::json::Value::object()));
        return;
    }
    const uint64_t before = s->history().currentId();
    auto done = runPluginFilter(this, s, plugin);
    if (!done || pluginFailed(s, before, done->pluginError)) return;
    if (plugin->manifest().layerCopy) lastFilter_ = std::move(done);
    else rememberPlugin(std::move(*done), values(pluginRememberedParams(*plugin)));
    updateActions();
}

void MainWindow::renderClouds(bool difference)
{
    if (Session* own = currentSession(); own && own->refusedBeforeClip()) return;
    // Entre la couleur de premier plan et celle d'arrière-plan ; un nouveau motif à chaque fois
    const uint32_t seed = filterSeed();
    const Session* s = currentSession();
    const bool light = s && img::linearLight(s->doc().color.format);
    const std::array<float, 3> fg = toolRgb(tools_.foreground, light), bg = toolRgb(tools_.background, light);
    // Le motif suit le document (ou l'objet dynamique) ; la différence change aussi le calque qui en dépasse
    FilterFn fn;
    fn.reach = difference ? img::FilterReach::Layer : img::FilterReach::Canvas;
    fn.atBounds = [=](const img::FilterArea& area, const img::Mask&) {
        return [=, frame = img::Rect(area)](img::FloatImage& px, int w, int h, int x0, int y0) {
            img::clouds(px, w, h, seed, difference, fg.data(), bg.data(), frame.translated(-x0, -y0));
        };
    };
    const bool inks = !difference && s && s->doc().color.format.mode == img::ColorMode::Cmyk;
    fn.exactAtBounds = [=](const img::FilterArea& area, const img::Mask&) {
        // En CMJN, les encres des deux couleurs se mêlent d'une même part : chacune reste entre ses deux valeurs (PhotoCraft #30231)
        if (inks)
            return img::FilterExact{img::FilterSamples::Together,
                                    [=, frame = img::Rect(area)](img::FloatImage& px, img::FloatImage& black, const img::DocumentColor& c, int w, int h, int x0, int y0) {
                                        const auto front = img::filterColor(c, fg), back = img::filterColor(c, bg);
                                        const float k1[3] = {front[3], front[3], front[3]}, k2[3] = {back[3], back[3], back[3]};
                                        img::clouds(px, w, h, seed, false, front.data(), back.data(), frame.translated(-x0, -y0));
                                        if (!black.empty()) img::clouds(black, w, h, seed, false, k1, k2, frame.translated(-x0, -y0));
                                    }, {}};
        return img::FilterExact{img::FilterSamples::Rgb,
                                [=, frame = img::Rect(area)](img::FloatImage& px, img::FloatImage&, const img::DocumentColor& c, int w, int h, int x0, int y0) {
                                    img::clouds(px, w, h, seed, difference, img::documentRgb(&c, fg).data(), img::documentRgb(&c, bg).data(),
                                                frame.translated(-x0, -y0));
                                }, {}};
    };
    quickFilter(difference ? tr("Nuages par différence") : tr("Nuages"), std::move(fn));
}

// Les trois réglages ne changent que si le Pinceau mélangeur est choisi, comme leurs touches dans Photoshop
// (PhotoCraft #13056)
bool MainWindow::mixerSwitchRefused(const QString& id) const
{
    return tools_.tool != Tool::MixerBrush && (id == QLatin1String("brush.mixer.autoLoad") || id == QLatin1String("brush.mixer.autoClean") ||
                                               id == QLatin1String("brush.mixer.sampleAllLayers"));
}

void MainWindow::toggleMixer(bool& setting)
{
    if (tools_.tool != Tool::MixerBrush) {
        actionsPanel_->dropCommand();
        statusBar()->showMessage(tr("Choisissez le Pinceau mélangeur pour changer ses réglages."), 5000);
        return;
    }
    setting = !setting;
    optionsBar_->refresh();
    brushChanged();
}

void MainWindow::repeatFilter()
{
    if (!lastFilter_) return;
    if (actionsPanel_ && lastFilter_->name == lastFilterName_ && !lastFilterStep_.command.empty()) actionsPanel_->replaceCommand(lastFilterStep_);
    if (Session* s = idleSession(); s && s->takesSmartFilter()) {
        repeatSmartFilter();
        return;
    }
    // Un texte devient des pixels sans question, dans l'étape du filtre ; il revient si le filtre n'aboutit pas (PhotoCraft #30213)
    Session* const s = idleSession();
    if (s && filterTakesText(QStringLiteral("filter.lastFilter"))) {
        const uint64_t before = s->history().stateId(s->history().index());
        if (!s->rasterizePart(Session::RasterizePart::Text, false)) return;
        applyQuickFilter(*lastFilter_);
        if (s->history().stateId(s->history().index()) == before) s->revert();
        return;
    }
    applyQuickFilter(*lastFilter_);
}

namespace mainwindow {

const AdjustmentLayerKind kAdjustmentLayers[] = {
    {img::Adjustment::Kind::Light, QT_TRANSLATE_NOOP("MainWindow", "Lumière"), runLight, "light"},
    {img::Adjustment::Kind::BrightnessContrast, QT_TRANSLATE_NOOP("MainWindow", "Luminosité/Contraste"), runBrightnessContrast, "brightnessContrast"},
    {img::Adjustment::Kind::Levels, QT_TRANSLATE_NOOP("MainWindow", "Niveaux"), runLevels, "levels"},
    {img::Adjustment::Kind::Curves, QT_TRANSLATE_NOOP("MainWindow", "Courbes"), runCurves, "curves"},
    {img::Adjustment::Kind::Exposure, QT_TRANSLATE_NOOP("MainWindow", "Exposition"), runExposure, "exposure"},
    {img::Adjustment::Kind::ClarityDehaze, QT_TRANSLATE_NOOP("MainWindow", "Clarté et correction du voile"), runClarityDehaze, "clarityDehaze"},
    {img::Adjustment::Kind::Grain, QT_TRANSLATE_NOOP("MainWindow", "Grain"), runGrain, "grain"},
    {img::Adjustment::Kind::CameraRaw, QT_TRANSLATE_NOOP("MainWindow", "Développement RAW"), nullptr, "rawDevelop"},
    {img::Adjustment::Kind::Vibrance, QT_TRANSLATE_NOOP("MainWindow", "Couleur et vibrance"), runVibrance, "vibrance"},
    {img::Adjustment::Kind::HueSaturation, QT_TRANSLATE_NOOP("MainWindow", "Teinte/Saturation"), runHueSaturation, "hueSaturation"},
    {img::Adjustment::Kind::ColorBalance, QT_TRANSLATE_NOOP("MainWindow", "Balance des couleurs"), runColorBalance, "colorBalance"},
    {img::Adjustment::Kind::BlackWhite, QT_TRANSLATE_NOOP("MainWindow", "Noir et blanc"), runBlackWhite, "blackWhite"},
    {img::Adjustment::Kind::PhotoFilter, QT_TRANSLATE_NOOP("MainWindow", "Filtre photo"), runPhotoFilter, "photoFilter"},
    {img::Adjustment::Kind::ChannelMixer, QT_TRANSLATE_NOOP("MainWindow", "Mélangeur de couches"), runChannelMixer, "channelMixer"},
    {img::Adjustment::Kind::ColorLookup, QT_TRANSLATE_NOOP("MainWindow", "Correspondance de couleurs"), runColorLookup, "colorLookup"},
    {img::Adjustment::Kind::Invert, QT_TRANSLATE_NOOP("MainWindow", "Négatif"), nullptr, "invert"},
    {img::Adjustment::Kind::Posterize, QT_TRANSLATE_NOOP("MainWindow", "Isohélie"), runPosterize, "posterize"},
    {img::Adjustment::Kind::Threshold, QT_TRANSLATE_NOOP("MainWindow", "Seuil"), runThreshold, "threshold"},
    {img::Adjustment::Kind::GradientMap, QT_TRANSLATE_NOOP("MainWindow", "Courbe de transfert de dégradé"), nullptr, "gradientMap"},
    {img::Adjustment::Kind::SelectiveColor, QT_TRANSLATE_NOOP("MainWindow", "Correction sélective"), runSelectiveColor, "selectiveColor"},
};

// Premier nom libre « base n » parmi les calques du document
QString nextLayerName(const img::Document& doc, const QString& base)
{
    int n = 1;
    for (const img::Layer& l : doc.layers()) {
        const QString name = QString::fromStdString(l.name);
        bool ok = false;
        if (name.startsWith(base + QLatin1Char(' '))) {
            const int v = name.mid(base.size() + 1).toInt(&ok);
            if (ok) n = std::max(n, v + 1);
        }
    }
    return QStringLiteral("%1 %2").arg(base).arg(n);
}

const AdjustmentLayerKind* adjustmentLayerKind(img::Adjustment::Kind kind)
{
    for (const AdjustmentLayerKind& k : kAdjustmentLayers)
        if (k.kind == kind) return &k;
    return nullptr;
}

} // namespace mainwindow

void MainWindow::updateProperties()
{
    if (!propertiesPanel_) return;
    const CanvasWidget* c = currentCanvas();
    propertiesPanel_->setSession(currentSession(), c && tools_.tool == Tool::PathSelection ? c->selectedComponents() : std::vector<int>());
    syncDynamicText();
    updatePropertiesTransform();
}

// Le cadre, en pixels entiers, d'un calque de pixels ou d'un objet dynamique dont les pixels bounds suivent la boîte : gauche,
// droite et bas au plus proche, haut au pixel qui le contient (mesures de PhotoCraft, #17888). Une déformation garde celui de la
// boîte d'où elle est partie.
static std::optional<QRectF> followedBox(const TransformState& t, const img::Rect& bounds)
{
    const auto map = t.docProjection();
    if (!map) return std::nullopt;
    const auto corners = [&](const QRectF& r) -> std::optional<QRectF> {
        double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY, side = 0;
        for (const QPointF p : {r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()}) {
            const double w = map->m[6] * p.x() + map->m[7] * p.y() + map->m[8];
            if (w * side < 0 || w == 0) return std::nullopt; // un coin derrière l'horizon de la perspective
            side = w;
            const auto [x, y] = map->apply(p.x(), p.y());
            x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
        }
        const QPointF from(std::round(x0), std::floor(y0 + 0.001)), to(std::round(x1), std::round(y1));
        return std::isfinite(x0 + y0 + x1 + y1) ? std::optional(QRectF(from, to)) : std::nullopt;
    };
    // Un masque ne laisse voir qu'une partie du calque dans la boîte : les valeurs restent celles de tous ses pixels
    const auto whole = corners(QRectF(bounds.x, bounds.y, bounds.w, bounds.h));
    return whole ? whole : corners(t.placed ? t.placed->frame : t.box);
}

// Plusieurs calques ou un groupe dans une boîte modifiée : le cadre, en pixels entiers, des calques tels que la boîte les
// place, sans les coins de la boîte qui ne portent aucun calque. Leurs cadres sont projetés, rien n'est rééchantillonné.
// Un coin derrière l'horizon d'une boîte retournée, ou une projection qui ne tient pas : le cadre de la boîte elle-même
// (PhotoCraft #19064).
static std::optional<QRectF> membersBox(const TransformState& t, const std::vector<QRectF>& frames)
{
    const auto around = [](const std::vector<QPointF>& points) -> std::optional<QRectF> {
        double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
        for (const QPointF& p : points) {
            if (!std::isfinite(p.x()) || !std::isfinite(p.y())) return std::nullopt;
            x0 = std::min(x0, p.x()), x1 = std::max(x1, p.x()), y0 = std::min(y0, p.y()), y1 = std::max(y1, p.y());
        }
        if (points.empty()) return std::nullopt;
        return QRectF(QPointF(std::round(x0), std::round(y0)), QPointF(std::round(x1), std::round(y1)));
    };
    const auto content = [&]() -> std::optional<QRectF> {
        const auto map = t.boxProjection();
        if (!map || frames.empty()) return std::nullopt;
        const auto w = [&](const QPointF& p) { return map->m[6] * p.x() + map->m[7] * p.y() + map->m[8]; };
        const double side = w(t.box.center()) < 0 ? -1 : 1;
        std::vector<QPointF> moved;
        for (const QRectF& f : frames)
            for (const QPointF p : {f.topLeft(), f.topRight(), f.bottomRight(), f.bottomLeft()}) {
                if (w(p) * side <= 0) return std::nullopt;
                const auto [x, y] = map->apply(p.x(), p.y());
                moved.emplace_back(x, y);
            }
        return around(moved);
    };
    if (const auto box = content()) return box;
    return around({t.map(t.box.topLeft()), t.map(t.box.topRight()), t.map(t.box.bottomRight()), t.map(t.box.bottomLeft())});
}

// Transformation d'un texte seul, de plusieurs calques ou d'un groupe : montrer le cadre modifié, champs grisés. Un calque
// de pixels ou un objet dynamique seul suit la boîte même pendant le glissement, plusieurs calques et un groupe aussi.
void MainWindow::updatePropertiesTransform()
{
    const CanvasWidget* c = currentCanvas();
    const TransformState& t = tools_.transform;
    std::optional<QRectF> box;
    bool several = false;
    if (c && c->isTransforming() && !t.warp && !t.puppet && !t.perspective && !t.contentAware && !t.isIdentity()) {
        const Session* s = c->session();
        // Un groupe se déplace entier : une sélection de pixels ne limite que les calques choisis eux-mêmes (PhotoCraft #19064)
        const std::vector<int> blocks = s->doc().selectedBlocks();
        const bool groups = s->transformingMany() && std::ranges::all_of(blocks, [&](int b) { return s->doc().layer(b).group; });
        if (s->loneTextFrame()) {
            if (QGuiApplication::mouseButtons() != Qt::NoButton) return; // pendant le glissement, les valeurs d'avant
            box = QPolygonF({t.map(t.box.topLeft()), t.map(t.box.topRight()), t.map(t.box.bottomRight()), t.map(t.box.bottomLeft())}).boundingRect();
        } else if (groups || s->doc().selectedLayers().size() > 1) {
            box = membersBox(t, s->transformingMany() ? PropertiesPanel::memberFrames(*s) : std::vector<QRectF>());
            several = box.has_value();
        }
    }
    if (!box && c && c->isTransforming() && !t.puppet && !t.perspective && !t.contentAware)
        if (const auto whole = c->session()->wholeTransformBounds()) box = followedBox(t, *whole);
    // Le corps des textes suit la boîte tant qu'elle reste un parallélogramme (PhotoCraft #26497)
    std::optional<std::array<double, 4>> linear;
    if (several && t.box.width() > 0 && t.box.height() > 0) {
        const QPointF a = t.map(t.box.topLeft()), b = t.map(t.box.topRight()), o = t.map(t.box.bottomRight()), d = t.map(t.box.bottomLeft());
        const QPointF gap = a + o - b - d;
        const double w = t.box.width(), h = t.box.height();
        if (std::max(std::abs(gap.x()), std::abs(gap.y())) <= 1e-4 * std::max(w, h)) linear = {(b.x() - a.x()) / w, (b.y() - a.y()) / w, (d.x() - a.x()) / h, (d.y() - a.y()) / h};
    }
    if (tools_.textBox != linear) {
        tools_.textBox = linear;
        syncTextOptions();
    }
    propertiesPanel_->setTransformBox(box);
    propertiesPanel_->transformStateChanged();
}

// Panneau Réglages : « Ajouter un réglage », puis les boutons des calques de réglage en trois rangées, dans l'ordre de
// Photoshop ; un clic crée le calque de réglage au-dessus du calque actif
QWidget* MainWindow::adjustmentsPanel()
{
    using K = img::Adjustment::Kind;
    struct Button {
        K kind;
        const char* tip;
    };
    const std::vector<std::vector<Button>> rows = {
        {{K::BrightnessContrast, QT_TR_NOOP("Luminosité/Contraste")},
         {K::Levels, QT_TR_NOOP("Niveaux")},
         {K::Curves, QT_TR_NOOP("Courbes")},
         {K::Exposure, QT_TR_NOOP("Exposition")},
         {K::ClarityDehaze, QT_TR_NOOP("Clarté et correction du voile")},
         {K::Grain, QT_TR_NOOP("Grain")}},
        {{K::Vibrance, QT_TR_NOOP("Vibrance")},
         {K::HueSaturation, QT_TR_NOOP("Teinte/Saturation")},
         {K::ColorBalance, QT_TR_NOOP("Balance des couleurs")},
         {K::BlackWhite, QT_TR_NOOP("Noir et blanc")},
         {K::PhotoFilter, QT_TR_NOOP("Filtre photo")},
         {K::ChannelMixer, QT_TR_NOOP("Mélangeur de couches")},
         {K::ColorLookup, QT_TR_NOOP("Correspondance de la couleur")}},
        {{K::Invert, QT_TR_NOOP("Négatif")},
         {K::Posterize, QT_TR_NOOP("Isohélie")},
         {K::Threshold, QT_TR_NOOP("Seuil")},
         {K::GradientMap, QT_TR_NOOP("Courbe de transfert de dégradé")},
         {K::SelectiveColor, QT_TR_NOOP("Correction sélective")}},
    };
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(10, 8, 10, 8);
    v->addWidget(new QLabel(tr("Ajouter un réglage")));
    for (const auto& row : rows) {
        auto* h = new QHBoxLayout;
        h->setSpacing(2);
        for (const Button& b : row) {
            auto* button = new QToolButton;
            button->setIcon(icons::get(adjustmentIcon(b.kind)));
            button->setIconSize(QSize(18, 18));
            button->setAutoRaise(true);
            button->setToolTip(tr("Créer un calque de réglage %1").arg(tr(b.tip)));
            button->setProperty("adjustmentTip", button->toolTip());
            button->setObjectName(QStringLiteral("adjust-%1").arg(static_cast<int>(b.kind)));
            const K kind = b.kind;
            button->setProperty("adjustmentKind", int(kind));
            connect(button, &QToolButton::clicked, this, [this, kind] { newAdjustmentLayer(kind, false); });
            adjustmentButtons_.push_back(button);
            h->addWidget(button);
        }
        h->addStretch();
        v->addLayout(h);
    }
    v->addStretch();
    return w;
}

// Pourquoi un calque de réglage n'est pas permis dans ce document, vide s'il l'est (règles de PhotoCraft)
QString mainwindow::adjustmentLayerRefusal(const img::PixelFormat& f, img::Adjustment::Kind kind)
{
    using K = img::Adjustment::Kind;
    using enum img::ColorMode;
    const auto in = [&f](std::initializer_list<img::ColorMode> modes) { return std::find(modes.begin(), modes.end(), f.mode) != modes.end(); };
    const bool rgb32 = f.mode == Rgb && f.sample == img::SampleType::F32;
    const bool gray32 = f.mode == Grayscale && f.sample == img::SampleType::F32; // #28271
    bool refused = false;
    switch (kind) {
    case K::Light:
    case K::BrightnessContrast:
    case K::Levels:
    case K::Curves: refused = in({Bitmap, Indexed, Multichannel}); break;                        // #25580, #28272
    case K::HueSaturation: refused = (f.mode == Grayscale && !gray32) || in({Indexed, Bitmap, Multichannel}); break; // #25661
    case K::PhotoFilter:
    case K::ColorBalance: refused = in({Grayscale, Indexed, Bitmap, Multichannel}); break;       // #25598
    case K::Vibrance: refused = rgb32 || in({Grayscale, Cmyk, Lab, Indexed, Bitmap, Multichannel}); break; // #26728
    case K::ChannelMixer: refused = in({Grayscale, Lab, Indexed, Bitmap, Multichannel}); break;  // #25590, #28272
    case K::BlackWhite: refused = in({Cmyk, Grayscale, Lab, Indexed, Bitmap, Multichannel}); break; // #25553
    case K::Exposure: refused = in({Cmyk, Lab, Bitmap, Indexed, Multichannel}); break;           // #25639, #28272
    case K::Threshold:                                                                           // #26656
    case K::Invert: refused = rgb32 || gray32 || in({Bitmap, Indexed, Multichannel}); break;
    case K::ClarityDehaze:
    case K::Grain: refused = in({Bitmap, Indexed, Multichannel}); break;
    case K::CameraRaw: refused = f.mode != Rgb && f.mode != Grayscale; break; // #1755, comme le filtre
    case K::GradientMap: refused = rgb32 || gray32 || in({Bitmap, Indexed, Multichannel}); break;          // #25658
    case K::Posterize: refused = gray32; break;
    case K::ColorLookup: refused = in({Grayscale, Indexed, Multichannel, Bitmap}); break;        // #25615
    case K::SelectiveColor: refused = in({Lab, Grayscale, Indexed, Bitmap, Multichannel}); break; // #31870
    default: break;
    }
    return refused ? MainWindow::tr("Ce réglage n’est pas disponible dans ce mode colorimétrique.") : QString();
}

// Les boutons du panneau Réglages : grisés, avec la raison, quand le mode refuse le réglage, et pendant une transformation
// ou un recadrage en attente (PhotoCraft #26481, #27419)
void MainWindow::updateAdjustmentButtons()
{
    const CanvasWidget* c = currentCanvas();
    optionsBar_->setFrameBusy(c && (c->isTransforming() || c->isEditingText() || c->cropDrawn()));
    const QString busy = !c ? tr("Aucun document n’est ouvert.")
                         : c->isTransforming() || c->contentMoveBoxUp() ? tr("Validez ou annulez d'abord la transformation en cours.")
                         : c->cropPending() ? tr("Validez ou annulez d'abord le recadrage en cours.")
                         : c->removeWaiting() > 0 ? tr("Appliquez ou réinitialisez d'abord les traits de l'outil Retirer.")
                                            : QString();
    for (QToolButton* b : adjustmentButtons_) {
        const auto kind = static_cast<img::Adjustment::Kind>(b->property("adjustmentKind").toInt());
        const QString why = busy.isEmpty() ? adjustmentLayerRefusal(c->session()->doc().color.format, kind) : busy;
        b->setEnabled(why.isEmpty());
        const QString tip = b->property("adjustmentTip").toString();
        b->setToolTip(why.isEmpty() ? tip : tip + QLatin1Char('\n') + why);
    }
}

// Couleur unie, Dégradé et Motif : ni Bitmap ni couleurs indexées, mais Multicouche (PhotoCraft #26631, #27115, #25811)
bool mainwindow::fillLayerAllowed(const Session* s)
{
    return s && s->doc().color.format.mode != img::ColorMode::Bitmap && s->doc().color.format.mode != img::ColorMode::Indexed;
}

void MainWindow::addBrushAdjustment(int entry)
{
    Session* s = idleSession();
    if (!s || !currentCanvas()) return;
    const bool selected = s->doc().hasSelection();
    if (!currentCanvas()->addAdjustmentBrushLayer(entry)) return;
    // Dans une action : la commande du menu, puis son masque inversé en noir si aucune sélection ne le remplit
    const img::Adjustment& made = *s->doc().activeLayer()->adjustment;
    if (const AdjustmentLayerKind* k = adjustmentLayerKind(made.kind)) {
        recorder::command((std::string("layer.newAdjustmentLayer.") + k->command).c_str(), {img::smartAdjustmentValue(made)});
        if (!selected) recorder::command("image.adjustments.invert");
    }
}

void MainWindow::newAdjustmentLayer(img::Adjustment::Kind kind, bool ask)
{
    Session* s = idleSession();
    if (s) kind = heldAdjustment(kind, s->doc().color.format);
    const AdjustmentLayerKind* k = adjustmentLayerKind(kind);
    if (!s || !k) return;
    if (const QString why = adjustmentLayerRefusal(s->doc().color.format, kind); !why.isEmpty()) {
        statusBar()->showMessage(why, 4000);
        return;
    }
    // Nom de Photoshop : le réglage suivi du premier numéro libre (« Niveaux 1 »)
    const QString base = tr(k->name);
    QString name = nextLayerName(s->doc(), base);
    img::BlendMode mode = img::BlendMode::Normal;
    int opacity = 100, color = 0;
    bool clip = false;
    if (ask) {
        const auto choice = askNewLayer(this, name, 1, s->doc().color.format);
        if (!choice) return;
        name = choice->name;
        mode = choice->mode;
        opacity = choice->opacity;
        color = choice->color;
        clip = choice->clip;
    }
    img::Adjustment adj{.kind = kind};
    if (kind == img::Adjustment::Kind::Levels || kind == img::Adjustment::Kind::Curves || kind == img::Adjustment::Kind::ChannelMixer) {
        const auto mode = s->doc().color.format.mode;
        if (mode == img::ColorMode::Cmyk) adj.toneSpace = img::Adjustment::ToneSpace::Cmyk;
        if (mode == img::ColorMode::Lab) adj.toneSpace = img::Adjustment::ToneSpace::Lab;
    }
    if (kind == img::Adjustment::Kind::PhotoFilter) adj.preserveLuminosity = photoFilterKeepsLuminosity.value_or(adj.preserveLuminosity);
    if (kind == img::Adjustment::Kind::ColorBalance) adj.preserveLuminosity = colorBalanceKeepsLuminosity.value_or(adj.preserveLuminosity);
    // En RVB 8 bits, du premier plan vers l'arrière-plan avec le lissage de Photoshop ; ailleurs, du noir au blanc
    if (kind == img::Adjustment::Kind::GradientMap && s->doc().color.format == img::PixelFormat{} && !s->grayTarget())
        img::setGradientMapColors(adj, rgbFloats(tools_.pairColors(ToolState::ColorPair::Pixels)[0]), rgbFloats(tools_.pairColors(ToolState::ColorPair::Pixels)[1]));
    const int created = s->newAdjustmentLayer(adj, name, tr(k->name), mode, opacity, true, true);
    s->amendLayerColor(color);
    if (clip) s->amendClipping(created);
    if (kind == img::Adjustment::Kind::CameraRaw) {
        // Sa fenêtre s'ouvre aussitôt ; l'étape enregistrée a ses réglages, et ne la rouvre pas
        editAdjustmentLayer(created, false);
        editDevelopLayer(created, false);
        const int at = s->doc().activeOrNone();
        if (at < 0 || !s->doc().layer(at).adjustment) return;
        std::vector<std::string> values{img::smartAdjustmentValue(*s->doc().layer(at).adjustment)};
        if (ask) {
            values.push_back(img::atn::value(img::atn::LayerOptions{.mode = static_cast<int>(mode), .opacity = opacity, .clip = clip, .color = color}));
            values.push_back("l:" + name.toStdString());
        }
        recorder::insteadCommand((std::string("layer.newAdjustmentLayer.") + k->command).c_str(), std::move(values));
        return;
    }
    // Par un bouton : la commande du menu, avec ses réglages, sans nom (numéroté à la lecture)
    recorder::command((std::string("layer.newAdjustmentLayer.") + k->command).c_str(), {img::smartAdjustmentValue(adj)});
    editAdjustmentLayer(created);
}


// Un calque Dégradé aux pixels verrouillés refuse un préréglage et le dit. Entièrement verrouillé, il laisse changer l'outil seul
bool MainWindow::gradientFillLocked()
{
    const Session* s = currentSession();
    const img::Layer* l = s && !s->previewing() ? s->doc().activeLayer() : nullptr;
    if (!l || !l->fill || l->fill->kind != img::FillContent::Kind::Gradient || l->shape) return false;
    const auto locks = s->doc().layer(s->doc().active()).allLocks();
    if ((locks & img::LockAll) || !(locks & img::LockPixels)) return false;
    QMessageBox::information(this, tr("Imagine"), tr("Impossible : les pixels du calque « %1 » sont verrouillés.").arg(QString::fromStdString(l->name)));
    return true;
}

bool MainWindow::gradientPresetClicked(const img::GradientPreset& preset)
{
    // Sur un calque de pixels ou un groupe : un calque Dégradé écrêté au-dessus ; sur un calque Dégradé : son dégradé.
    // Arrière-plan, calque entièrement verrouillé et autres genres de calque : rien d'autre que l'outil (PhotoCraft #17722)
    Session* s = currentSession();
    if (!s || s->previewing() || !s->doc().activeLayer()) return false;
    const int i = s->doc().active();
    const img::Layer l = s->doc().layer(i);
    if (l.background || (l.allLocks() & img::LockAll)) return false;
    const auto rgb = [light = img::linearLight(s->doc().color.format)](const QColor& c) { return toolRgb(c, light); };
    if (l.fill && l.fill->kind == img::FillContent::Kind::Gradient && !l.shape) {
        img::FillContent f = *l.fill;
        img::setFillGradient(f, preset, rgb(tools_.foreground), rgb(tools_.background));
        f.method = img::GradientMethod::Classic;
        s->setLayerFill(i, f);
        s->commit(tr("Modifier le dégradé prédéfini"));
        return true;
    }
    if (!l.group && !(l.hasPixels() && !l.text && !l.shape && !l.smart && !l.fill && !l.adjustment)) return false;
    img::FillContent f;
    img::setFillGradient(f, preset, rgb(tools_.foreground), rgb(tools_.background));
    f.dither = true;
    f.align = false;
    if (l.group) s->doc().layer(i).expanded = false; // au-dessus du groupe, pas dedans
    const int at = s->newFillLayer(f, nextLayerName(s->doc(), tr("Dégradé")), tr("Dégradé"), img::BlendMode::Normal, 100, false);
    if (l.group) s->doc().layer(i).expanded = l.expanded;
    if (at < 0) return false;
    s->doc().layer(at).clipped = true;
    emit s->layersChanged();
    emit s->pixelsChanged(s->docRect());
    s->commit(tr("Nouveau calque %1").arg(tr("Dégradé")));
    return true;
}

void MainWindow::newFillLayer(img::FillContent::Kind kind, bool ask)
{
    Session* s = idleSession();
    if (!fillLayerAllowed(s)) return;
    // Noms de Photoshop : « Couleur unie 1 », « Dégradé 1 », « Motif 1 »
    const QString base = kind == img::FillContent::Kind::Solid ? tr("Couleur unie") : kind == img::FillContent::Kind::Gradient ? tr("Dégradé") : tr("Motif");
    QString name = nextLayerName(s->doc(), base);
    img::BlendMode mode = img::BlendMode::Normal;
    int opacity = 100, color = 0;
    bool clip = false;
    // Un motif prend le calque de pixels vide actif au lieu d'en ajouter un. La boîte montre les propriétés de ce calque : ce qu'on
    // n'y change pas reste (PhotoCraft, reused_layer et pattern_opening)
    const int empty = kind == img::FillContent::Kind::Pattern ? s->doc().emptyPixelLayer() : -1;
    std::optional<uint8_t> kept; // son opacité exacte, que la boîte arrondit
    if (empty >= 0) {
        const img::Layer& l = s->doc().layer(empty);
        if (!s->defaultLayerName(l.name)) name = QString::fromStdString(l.name);
        mode = l.blend;
        opacity = qRound(l.opacity / 2.55);
        color = l.color;
        kept = l.opacity;
    }
    const GroupChoice proposed{.name = name, .mode = mode, .opacity = opacity, .color = color};
    if (ask) {
        const auto choice = askNewLayer(this, name, 1, s->doc().color.format, empty >= 0 ? &proposed : nullptr);
        if (!choice) return;
        name = choice->name;
        mode = choice->mode;
        opacity = choice->opacity;
        color = choice->color;
        clip = choice->clip;
    }
    const auto rgb = [light = img::linearLight(s->doc().color.format)](const QColor& c) { return toolRgb(c, light); };
    // Comme Photoshop : la couleur de premier plan ; le dégradé du premier plan à la transparence, à 90° (PhotoCraft #8708)
    img::FillContent fill{.kind = kind, .color = rgb(tools_.foreground)};
    if (kind == img::FillContent::Kind::Gradient) {
        fill.stops = {{0.0f, rgb(tools_.foreground)}, {1.0f, rgb(tools_.foreground)}};
        fill.opacity = {{0.0f, 1.0f}, {1.0f, 0.0f}};
        // Lisse, comme l'outil et le panneau Dégradés (PhotoCraft #27124) ; ses arrêts serrés couperaient une couleur au-delà du blanc
        if (std::ranges::all_of(fill.stops.front().second, [](float v) { return v >= 0 && v <= 1; })) fill.method = img::GradientMethod::Smooth;
    }
    if (kind == img::FillContent::Kind::Pattern) {
        // Le premier motif de la bibliothèque, quel que soit le choix du panneau Motifs (PhotoCraft #25813)
        const auto& groups = PatternLibrary::instance().groups();
        const auto group = std::find_if(groups.begin(), groups.end(), [](const img::PatternGroup& g) { return !g.items.empty(); });
        setFillPattern(fill, group == groups.end() ? tools_.pattern : group->items.front());
    }
    const int at = s->newFillLayer(fill, name, base, mode, opacity, false, true, empty >= 0);
    if (at >= 0) s->doc().layer(at).color = static_cast<uint8_t>(color);
    if (at >= 0 && kept && opacity == proposed.opacity) s->doc().layer(at).opacity = *kept;
    if (at >= 0 && clip) s->doc().setClipped(at, true);
    // Un motif part de l'origine du document, même dans le cadre d'une sélection (PhotoCraft #19912)
    if (at >= 0)
        if (const auto anchor = img::patternAnchor(s->doc().layer(at), s->doc().bounds())) {
            img::FillContent f = *s->doc().layer(at).fill;
            f.patternX = static_cast<float>(-(*anchor)[0]);
            f.patternY = static_cast<float>(-(*anchor)[1]);
            s->doc().layer(at).fill = std::make_shared<const img::FillContent>(std::move(f));
        }
    const QString label = tr("Nouveau calque %1").arg(base);
    const bool ok = kind == img::FillContent::Kind::Solid      ? runSolidColorFill(this, s, at, label)
                    : kind == img::FillContent::Kind::Gradient ? runGradientFill(this, s, at, label)
                                                               : runPatternFill(this, s, at, label);
    if (!ok) {
        s->revert(); // Annuler : pas de calque, comme dans Photoshop
        return;
    }
    showProperties(); // comme un calque de réglage (PhotoCraft #4028)
    if (s->hasMask()) s->setEditingMask(true); // un dégradé aussi : les outils et les filtres visent son masque (PhotoCraft #3369)
    // Une étape avec le contenu choisi dans la boîte, par le menu ou par le bouton du panneau Calques (PhotoCraft)
    if (at < s->doc().layerCount() && s->doc().layer(at).fill) {
        img::FillContent done = *s->doc().layer(at).fill;
        if (const auto anchor = img::patternAnchor(s->doc().layer(at), s->doc().bounds())) {
            done.patternX += static_cast<float>((*anchor)[0]);
            done.patternY += static_cast<float>((*anchor)[1]);
        }
        // D'un motif, l'étape ne garde que ce qui a changé dans la boîte : elle rejoue le nom et le calque vide de son moment
        // (PhotoCraft, pattern_properties)
        const bool pattern = kind == img::FillContent::Kind::Pattern, named = ask && (!pattern || name != proposed.name);
        const img::atn::LayerOptions options{!pattern || mode != proposed.mode ? static_cast<int>(mode) : 0, !pattern || opacity != proposed.opacity ? opacity : 100, clip,
                                             !pattern || color != proposed.color ? color : 0};
        recorder::instead({img::atn::newFillOp(named ? name.toStdString() : std::string(), done, options,
                                               PatternLibrary::instance().find(done.patternName) != nullptr)});
    }
}

void MainWindow::fadeDialog()
{
    Session* s = idleSession();
    if (!s) return;
    const std::optional<QString> what = s->fadeable();
    if (!what) return;
    // La boîte de Photoshop : Opacité et Mode ; à droite OK, Annuler et Aperçu, de haut en bas (PhotoCraft #13815)
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Atténuer"));
    auto* across = new QHBoxLayout(&dlg);
    auto* form = new QFormLayout;
    across->addLayout(form, 1);
    auto* opacityRow = new QHBoxLayout;
    auto* slider = new QSlider(Qt::Horizontal);
    // La boîte repart de la dernière atténuation validée (PhotoCraft)
    static int lastOpacity = 100;
    static img::BlendMode lastMode = img::BlendMode::Normal;
    slider->setRange(0, 100);
    slider->setValue(lastOpacity);
    auto* opacity = new OpacityField(lastOpacity, true);
    opacity->setObjectName(QStringLiteral("fadeOpacity"));
    opacityRow->addWidget(slider, 1);
    opacityRow->addWidget(opacity);
    connect(slider, &QSlider::valueChanged, opacity, &QSpinBox::setValue);
    connect(opacity, &QSpinBox::valueChanged, slider, &QSlider::setValue);
    auto* mode = new QComboBox;
    mode->setObjectName(QStringLiteral("fadeMode"));
    fillBlendModes(mode);
    selectBlendMode(mode, lastMode);
    greyBlendModes(mode, img::greyedModes(s->doc().color.format));
    auto* preview = new QCheckBox(tr("Aperçu"));
    preview->setChecked(true);
    form->addRow(tr("Opacité :"), opacityRow);
    form->addRow(tr("Mode :"), mode);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, Qt::Vertical);
    auto* column = new QVBoxLayout;
    column->addWidget(buttons);
    column->addWidget(preview);
    column->addStretch(1);
    across->addLayout(column);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    const auto update = [&] {
        if (preview->isChecked()) s->fadePreview(opacity->value(), blendModeOf(mode));
        else s->fadePreview(100, img::BlendMode::Normal); // le résultat de l'opération, sans atténuation
    };
    const int openingOpacity = opacity->value();
    const auto openingMode = blendModeOf(mode);
    bool restoreOpening = false;
    const auto edited = [&] {
        restoreOpening = opacity->value() != openingOpacity;
        update();
    };
    connect(opacity, &QSpinBox::valueChanged, &dlg, edited);
    connect(mode, &QComboBox::currentIndexChanged, &dlg, edited);
    auto* cancel = buttons->button(QDialogButtonBox::Cancel);
    cancel->setText(tr("Annuler"));
    bindResetButton(&dlg, cancel, [&] {
        // L'opacité modifiée rappelle les valeurs d'ouverture, le seul mode modifié revient
        // à 100 % Normal. La remise à zéro elle-même ne change pas cette règle (#13812, #15104).
        const QSignalBlocker blockOpacity(opacity), blockMode(mode);
        opacity->setValue(restoreOpening ? openingOpacity : 100);
        slider->setValue(opacity->value());
        selectBlendMode(mode, restoreOpening ? openingMode : img::BlendMode::Normal);
        update();
    });
    connect(preview, &QCheckBox::toggled, &dlg, update);
    if (lastOpacity != 100 || lastMode != img::BlendMode::Normal) update();
    if (dlg.exec() == QDialog::Accepted) {
        lastOpacity = opacity->value();
        lastMode = blendModeOf(mode);
        s->fadePreview(lastOpacity, lastMode);
        s->endFade(true);
    } else {
        s->endFade(false);
    }
}

void MainWindow::newLayerDialog()
{
    Session* s = idleSession();
    if (!s) return;
    if (const QString why = s->layerModeRefusal(); !why.isEmpty()) {
        statusBar()->showMessage(why, 8000);
        return;
    }
    using Op = img::atn::Op;
    std::optional<GroupChoice> given;
    if (const auto o = img::atn::op(actionsPanel_->takeSettings()); o && o->kind == Op::Kind::NewLayer) {
        given = GroupChoice{QString::fromStdString(o->text), static_cast<img::BlendMode>(static_cast<int>(o->v[0])), qRound(o->v[1]), std::clamp(static_cast<int>(o->v[4]), 0, 7), o->v[2] != 0, {}};
        if (o->v[3] != 0) given->neutral = img::Rgba8{};
    }
    const QString proposed = s->nextLayerName();
    const auto l = askNewLayer(this, proposed, 2, s->doc().color.format, given ? &*given : nullptr);
    if (!l) return;
    // Le nom proposé n'est pas enregistré : l'étape prend celui du document où elle se joue, comme dans Photoshop
    const std::string name = l->name == proposed ? std::string() : l->name.toStdString();
    std::vector<std::string> settings{img::atn::value(Op{.kind = Op::Kind::NewLayer, .v = {double(l->mode), double(l->opacity), double(l->clip), double(l->neutral.has_value()), double(l->color)}, .text = name})};
    if (!name.empty()) settings.push_back("l:" + name);
    actionsPanel_->recordSettings(std::move(settings));
    s->newLayer(l->name, l->color, l->mode, l->opacity, l->clip, l->neutral);
}

void MainWindow::editAdjustmentLayer(int index, bool dialog)
{
    Session* s = idleSession();
    if (!s || index < 0 || index >= s->doc().layerCount()) return;
    const img::Layer& layer = s->doc().layer(index);
    if (layer.filterLayer) {
        if (layer.filterLayer->configurable() && !(layer.allLocks() & img::LockAll))
            runFilterLayer(this, s, layer.filterLayer->kind, QString::fromStdString(layer.name), index);
        return;
    }
    if (const auto& fill = s->doc().layer(index).fill) {
        // Verrouillé : le message vient avant la boîte, pas à sa validation (PhotoCraft)
        // Une couleur unie n'a pas de pixels que « Verrouiller les pixels » garderait (PhotoCraft #27159)
        bool locked = fill->kind == img::FillContent::Kind::Solid ? bool(s->doc().layer(index).locks & img::LockAll) : s->doc().layer(index).pixelsLocked();
        for (int p = s->doc().parentOf(index); p >= 0; p = s->doc().parentOf(p)) locked = locked || (s->doc().layer(p).locks & img::LockAll);
        if (locked && fill->kind != img::FillContent::Kind::Gradient) {
            QMessageBox::information(this, tr("Imagine"),
                                     tr("Impossible : les pixels du calque « %1 » sont verrouillés.").arg(QString::fromStdString(s->doc().layer(index).name)));
            return;
        }
        const img::FillContent was = *fill;
        const auto anchor = [&] { return img::patternAnchor(s->doc().layer(index), s->doc().bounds()).value_or(std::array<int, 2>{0, 0}); };
        if (fill->kind != img::FillContent::Kind::Gradient) {
            const std::array<int, 2> from = anchor();
            // PhotoCraft #26632 pour la couleur
            const QString label = fill->kind == img::FillContent::Kind::Solid ? tr("Modifier le calque de remplissage de couleur") : tr("Modifier le calque de remplissage");
            const bool done = fill->kind == img::FillContent::Kind::Solid ? runSolidColorFill(this, s, index, label) : runPatternFill(this, s, index, label);
            if (!done || index >= s->doc().layerCount() || !s->doc().layer(index).fill) return;
            const auto op = img::atn::editFillOp(was, from, *s->doc().layer(index).fill, anchor());
            if (!op) return;
            std::vector<recorder::Op> ops{*op};
            if (index != s->doc().activeOrNone()) ops.insert(ops.begin(), recorder::layer(s->doc(), index));
            recorder::instead(ops);
        } else {
            if (!runGradientFill(this, s, index, tr("Modifier le calque de remplissage")) || index >= s->doc().layerCount() || !s->doc().layer(index).fill) return;
            const recorder::Op op = recorder::gradientOp(was, *s->doc().layer(index).fill, img::fillFrame(s->doc().layer(index), s->doc().bounds()), 0, true);
            std::vector<recorder::Op> ops{op};
            if (index != s->doc().activeOrNone()) ops.insert(ops.begin(), recorder::layer(s->doc(), index));
            if (op.v[0] != 0) recorder::instead(ops);
        }
        return;
    }
    if (!s->doc().layer(index).adjustment) return;
    const img::Adjustment current = *s->doc().layer(index).adjustment;
    const AdjustmentLayerKind* k = adjustmentLayerKind(current.kind);
    if (!k) return;
    // Comme Photoshop : les réglages sont dans le panneau Propriétés, montré au premier plan
    if (s->doc().activeOrNone() != index) s->setActiveLayer(index);
    showProperties();
    if (dialog && current.kind == img::Adjustment::Kind::CameraRaw) editDevelopLayer(index); // ses réglages n'ont pas la place d'un panneau
}

void MainWindow::buildAdjustmentEditor(QWidget* host, int index)
{
    Session* s = currentSession();
    if (!s || index < 0 || index >= s->doc().layerCount() || !s->doc().layer(index).adjustment) return;
    const img::Adjustment current = *s->doc().layer(index).adjustment;
    const AdjustmentLayerKind* k = adjustmentLayerKind(current.kind);
    if (!k) return;
    const AdjustDialog::Embed embed(host, index, current);
    const auto colors = tools_.pairColors(ToolState::ColorPair::Pixels); // le masque du réglage est la cible, avec d'autres couleurs
    if (current.kind == img::Adjustment::Kind::GradientMap) runGradientMap(host, s, colors[0], colors[1]);
    else if (current.kind == img::Adjustment::Kind::CameraRaw) {
        const QString why = adjustmentLayerRefusal(s->doc().color.format, current.kind);
        runDevelopLayer(host, s, why, [this, uid = s->doc().layer(index).uid] {
            if (Session* now = idleSession())
                if (const int at = now->doc().indexOfUid(uid); at >= 0) editDevelopLayer(at);
        });
    } else if (k->run) k->run(host, s);
}

// Les réglages d'un calque Développement RAW : la fenêtre du filtre, sur ce qui est sous le calque
bool MainWindow::editDevelopLayer(int index, bool record)
{
    // Options de contenu de calque… : rien à rejouer si rien ne change
    auto unchanged = qScopeGuard([record] {
        if (record && !recorder::on()) recorder::drop();
    });
    Session* s = idleSession();
    if (!s || index < 0 || index >= s->doc().layerCount()) return false;
    const img::Layer& layer = s->doc().layer(index);
    if (!layer.adjustment || layer.adjustment->kind != img::Adjustment::Kind::CameraRaw || (layer.allLocks() & img::LockAll)) return false;
    if (const QString why = adjustmentLayerRefusal(s->doc().color.format, layer.adjustment->kind); !why.isEmpty()) {
        statusBar()->showMessage(why, 4000);
        return false;
    }
    const uint64_t uid = layer.uid;
    img::Document below(1, 1);
    bool cancelled = false;
    QString error;
    if (!awaitAside(tr("Préparation de l'image…"), [&below, doc = img::Document(s->doc()), index] { below = belowAdjustment(doc, index); }, cancelled, error)) {
        if (!cancelled) QMessageBox::warning(this, tr("Développement RAW"), error);
        return false;
    }
    const std::optional<img::CameraRaw> made = askDevelopLayer(this, std::move(below), *layer.adjustment);
    const int at = s->doc().indexOfUid(uid);
    if (!made || at < 0 || !s->doc().layer(at).adjustment) return false;
    img::Adjustment next = *s->doc().layer(at).adjustment;
    if (next.kind != img::Adjustment::Kind::CameraRaw || (next.develop ? *next.develop : img::CameraRaw()) == *made) return false;
    next.develop = std::make_shared<const img::CameraRaw>(*made);
    s->setLayerAdjustment(at, next);
    s->commit(tr("Modifier le calque %1").arg(QString::fromStdString(s->doc().layer(at).name)));
    unchanged.dismiss();
    if (record && recorder::on()) AdjustDialog::recordAdjustment(s->doc(), at);
    else if (record) recorder::instead({{.kind = recorder::Kind::SetAdjustment, .text = img::smartAdjustmentValue(*s->doc().layer(at).adjustment)}});
    return true;
}

QMenu* MainWindow::adjustmentLayerMenu()
{
    auto* menu = new QMenu(this);
    menu->setToolTipsVisible(true); // une entrée grisée dit pourquoi (PhotoCraft #26481)
    const auto grey = [](QAction* a, const QString& why) {
        a->setEnabled(why.isEmpty());
        a->setToolTip(why);
    };
    QAction* solid = menu->addAction(tr("Couleur unie…"), this, [this] { newFillLayer(img::FillContent::Kind::Solid, false); });
    QAction* gradient = menu->addAction(tr("Dégradé…"), this, [this] { newFillLayer(img::FillContent::Kind::Gradient, false); });
    QAction* pattern = menu->addAction(tr("Motif…"), this, [this] { newFillLayer(img::FillContent::Kind::Pattern, false); });
    connect(menu, &QMenu::aboutToShow, solid, [this, solid, gradient, pattern, grey] {
        const Session* s = currentSession();
        for (QAction* a : {solid, gradient, pattern}) grey(a, !s || fillLayerAllowed(s) ? QString() : s->layerModeRefusal());
    });
    // Mêmes groupes que le menu de Photoshop
    const int breaks[] = {8, 15};
    int i = 0;
    // Trait plus clair entre remplissages et réglages (PhotoCraft #18699)
    auto* rule = new QWidgetAction(menu);
    auto* line = new QFrame;
    line->setObjectName(QStringLiteral("strongSeparator"));
    line->setFixedHeight(9);
    line->setStyleSheet(QStringLiteral("#strongSeparator { background: #808080; margin: 4px 0; }"));
    rule->setDefaultWidget(line);
    rule->setSeparator(true);
    menu->addAction(rule);
    for (const AdjustmentLayerKind& k : kAdjustmentLayers) {
        if (i == breaks[0] || i == breaks[1]) menu->addSeparator();
        const img::Adjustment::Kind kind = k.kind;
        QAction* a = menu->addAction(tr(k.name) + QStringLiteral("…"), this, [this, kind] { newAdjustmentLayer(kind, false); });
        // Grisé dans les modes qui refusent ce calque (PhotoCraft #25580)
        connect(menu, &QMenu::aboutToShow, a, [this, a, kind, grey] {
            const Session* s = currentSession();
            grey(a, s ? adjustmentLayerRefusal(s->doc().color.format, kind) : QString());
        });
        ++i;
    }
    return menu;
}
