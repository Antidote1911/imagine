// Affichage › Mode d'affichage, Tab, et panneaux masqués qui reparaissent au bord de la fenêtre ou de l'écran (règles et
// délais de PhotoCraft : craft ui-shell, shell/reveal.rs).
//
// Panneaux masqués, la page des documents quitte sa zone d'ADS et devient une enfant de la fenêtre, sous les barres et
// les panneaux, à une place qui ne dépend pas d'eux : quand ils reparaissent, ils couvrent l'image, qui ne bouge pas.
// Les panneaux d'ADS ne sont jamais fermés pour cela : leur disposition reste celle qu'on enregistre.
#include "mainwindow.h"

#include "canvaswidget.h"
#include "documentarea.h"
#include "homescreen.h"
#include "optionsbar.h"
#include "panelicons.h"
#include "titlebar.h"
#include "toolbox.h"

#include <DockAreaWidget.h>
#include <DockContainerWidget.h>
#include <DockManager.h>
#include <DockWidget.h>
#include <FloatingDockContainer.h>

#include <QApplication>
#include <QCheckBox>
#include <QCursor>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTabBar>
#include <QTimer>
#include <QVBoxLayout>

namespace {
constexpr int kEdgeStrip = 10;                 // largeur du bord où le pointeur fait reparaître les panneaux
constexpr qint64 kShowDelay = 650;             // ms
constexpr qint64 kFullScreenRightDelay = 700;  // bord droit en plein écran
constexpr qint64 kHideDelay = 850;
} // namespace

bool MainWindow::barsShown() const { return screenMode_ == 2 ? fullBars_ : panelsHidden_ == 0 || panelsHidden_ == 2; }
bool MainWindow::docksShown() const { return screenMode_ == 2 ? fullDocks_ : panelsHidden_ == 0 || panelsHidden_ == 3; }

// Tab et Maj + Tab. En plein écran, les panneaux se posent sur l'image : Tab montre tout ou cache tout, Maj + Tab ne
// change que les panneaux (PhotoCraft)
void MainWindow::togglePanels(bool all)
{
    if (screenMode_ == 2) {
        if (all) fullBars_ = fullDocks_ = !fullBars_;
        else fullDocks_ = !fullDocks_;
    } else {
        panelsHidden_ = panelsHidden_ != 0 ? 0 : all ? 1 : 2; // une deuxième pression montre tout
    }
    edgeShown_[0] = edgeShown_[1] = false;
    updateChrome();
    if (CanvasWidget* c = currentCanvas()) c->setFocus(); // les panneaux rendus ne prennent pas le clavier
}

// Une commande demande un panneau pendant qu'ils sont masqués : les panneaux reviennent, sans les barres
void MainWindow::bringDocksBack()
{
    if (docksShown() || edgeShown_[0] || edgeShown_[1]) return;
    if (screenMode_ == 2) fullDocks_ = true;
    else panelsHidden_ = panelsHidden_ == 1 ? 3 : 0;
    updateChrome();
}

void MainWindow::setScreenMode(int mode)
{
    mode = std::clamp(mode, 0, 2);
    if (mode == screenMode_) return;
    setHomeVisible(false);
    if (screenMode_ == 0) wasMaximized_ = isMaximized();
    // Changer de mode rend ce que Tab masquait
    panelsHidden_ = 0;
    fullBars_ = fullDocks_ = edgeShown_[0] = edgeShown_[1] = false;
    screenMode_ = mode;
    updateChrome();
    // Hors du mode standard, les onglets des documents disparaissent (Ctrl+Tab passe de l'un à l'autre)
    tabs_->tabBar()->setVisible(mode == 0);
    area_->setFullScreen(mode != 0);
    if (mode == 0) {
        if (wasMaximized_) showMaximized();
        else showNormal();
    } else {
        showFullScreen();
    }
    applyPasteboards();
    commands_[QStringLiteral("view.screenMode.standard")]->setChecked(mode == 0);
    commands_[QStringLiteral("view.screenMode.fullScreenWithMenuBar")]->setChecked(mode == 1);
    commands_[QStringLiteral("view.screenMode.fullScreen")]->setChecked(mode == 2);
    toolBox_->setScreenMode(mode);
}

// Le menu et le bouton de la barre d'outils passent par ici : le plein écran s'annonce (la touche F y va tout droit)
void MainWindow::chooseScreenMode(int mode)
{
    if (mode != 0 && !currentCanvas()) return; // PhotoCraft #9349
    if (mode == 2 && screenMode_ != 2 && !confirmFullScreen()) return;
    setScreenMode(mode);
}

bool MainWindow::confirmFullScreen()
{
    const QString key = QStringLiteral("dialogs/fullScreenSkip");
    if (!currentCanvas() || QSettings().value(key).toBool()) return true;
    QMessageBox box(QMessageBox::Information, tr("Message"),
                    tr("Appuyez sur Tab pour afficher ou masquer les panneaux. Placez le pointeur au bord de l'écran pour faire "
                       "apparaître un panneau masqué.") +
                        QStringLiteral("\n\n") + tr("Appuyez sur F ou Échap pour revenir au mode d'affichage standard."),
                    QMessageBox::Ok | QMessageBox::Cancel, this);
    box.setObjectName(QStringLiteral("fullScreenNotice"));
    box.button(QMessageBox::Ok)->setText(tr("Plein écran"));
    box.button(QMessageBox::Cancel)->setText(tr("Annuler"));
    box.setDefaultButton(QMessageBox::Ok);
    auto* skip = new QCheckBox(tr("Ne plus afficher"));
    box.setCheckBox(skip);
    // Après « Réinitialiser toutes les boîtes d'avertissement », la case est cochée la première fois (PhotoCraft #32420)
    const QString restored = QStringLiteral("dialogs/fullScreenRestored");
    skip->setChecked(QSettings().value(restored).toBool());
    const int answer = box.exec();
    QSettings().remove(restored);
    if (answer != QMessageBox::Ok) return false;
    if (skip->isChecked()) QSettings().setValue(key, true);
    return true;
}

// Montre ou cache les barres et les panneaux d'après le mode d'affichage, Tab et le bord sous le pointeur
void MainWindow::updateChrome()
{
    const bool full = screenMode_ == 2, altered = full || panelsHidden_ != 0;
    if (!chromeAltered_) { // ce que l'utilisateur montrait avant
        optionsWanted_ = !optionsBar_->isHidden();
        toolsWanted_ = !toolBox_->isHidden();
    }
    chromeAltered_ = altered;
    const bool docks = docksShown(), lift = full || !docks;
    titleBar_->setVisible(!full || fullBars_);
    optionsBar_->setVisible(barsShown() && optionsWanted_);
    toolBox_->setVisible((barsShown() || edgeShown_[0]) && toolsWanted_);
    statusBar_->setVisible(screenMode_ == 0 && pages_->currentWidget() != static_cast<QWidget*>(home_)); // ni avec les menus (PhotoCraft #31565)
    if (zoomField_) placeStatusBars();
    if (lift != (documents_->parentWidget() == this)) {
        if (lift) {
            documentsHost_->layout()->removeWidget(documents_);
            documents_->setParent(this);
        } else {
            documentsHost_->layout()->addWidget(documents_);
        }
        documents_->show();
    }
    const bool shown = !lift || docks || (edgeShown_[0] && hasColumns(true)) || (edgeShown_[1] && hasColumns(false));
    if (!shown) closeFlyouts();
    pages_->setVisible(shown);
    // Fenêtres flottantes de panneaux : elles suivent les panneaux, sans être fermées
    if (!docks) {
        for (ads::CFloatingDockContainer* f : dm_->floatingWidgets())
            if (f && f->isVisible()) {
                hiddenFloats_ << f;
                f->hide();
            }
    } else {
        for (const auto& f : std::exchange(hiddenFloats_, {}))
            if (f && !f->dockContainer()->openedDockWidgets().isEmpty()) f->show();
    }
    if (lift) documents_->lower(); // sous les barres et les panneaux
    layout()->activate();
    placeDocuments();
    placeOptions();
    edgeSince_[0] = edgeSince_[1] = -1;
    if (altered && !(barsShown() && docks) && prefs_.autoShowHiddenPanels) edgeTimer_->start();
    else edgeTimer_->stop();
}

// La page des documents sous les panneaux masqués : tout l'écran en plein écran ; sinon sous les barres qui restent, en
// laissant libre le bord qui fait reparaître les panneaux
void MainWindow::placeDocuments()
{
    if (!documents_ || documents_->parentWidget() != this) {
        pages_->clearMask();
        return;
    }
    QRect r = rect();
    if (screenMode_ != 2) {
        r.setTop(titleBar_->geometry().bottom() + 1);
        if (barsShown()) {
            if (optionsBar_->isVisible() && !optionsFloating_) r.setTop(optionsBar_->geometry().bottom() + 1);
            if (toolBox_->isVisible()) r.setLeft(toolBox_->geometry().right() + 1);
        }
        if (prefs_.autoShowHiddenPanels) {
            if (revealsEdge(0)) r.setLeft(r.left() + kEdgeStrip);
            if (revealsEdge(1)) r.setRight(r.right() - kEdgeStrip);
        }
    }
    documents_->setGeometry(r);
    // Des panneaux d'ADS, seules les colonnes montrées se voient et prennent la souris ; au milieu, l'image
    if (pages_->isHidden()) return;
    const QRect hole = dockHole();
    QRegion columns;
    if (docksShown()) {
        columns = QRegion(pages_->rect()) - hole;
    } else {
        if (edgeShown_[0]) columns += QRect(0, 0, hole.left(), pages_->height());
        if (edgeShown_[1]) columns += QRect(hole.right() + 1, 0, pages_->width() - hole.right() - 1, pages_->height());
    }
    pages_->setMask(columns.isEmpty() ? QRegion(-1, -1, 1, 1) : columns); // une région vide enlèverait le masque
}

// La zone des documents dans pages_. Suivie : sa place change à la mise en page des panneaux
QRect MainWindow::dockHole()
{
    ads::CDockAreaWidget* area = dm_->centralWidget()->dockAreaWidget();
    if (!area) return pages_->rect();
    if (!holeWatch_) {
        struct Watch : QObject {
            using QObject::QObject;
            bool eventFilter(QObject*, QEvent* e) override
            {
                if (e->type() == QEvent::Resize || e->type() == QEvent::Move) static_cast<MainWindow*>(parent())->placeDocuments();
                return false;
            }
        };
        holeWatch_ = new Watch(this);
        pages_->installEventFilter(holeWatch_);
    }
    for (QWidget* w = area; w && w != pages_; w = w->parentWidget()) w->installEventFilter(holeWatch_); // déjà là : remis, sans doublon
    return QRect(area->mapTo(pages_, QPoint(0, 0)), area->size());
}

// Le bord fait-il reparaître quelque chose ? 0 : à gauche, les outils et les colonnes de ce côté ; 1 : à droite
bool MainWindow::revealsEdge(int side) const
{
    if (documents_->parentWidget() != this) return false;
    // En plein écran après Maj + Tab, le bord gauche ne rappelle les outils que s'ils y sont seuls (PhotoCraft #28305).
    if (side == 0 && !barsShown() && toolsWanted_) return screenMode_ != 2 || !docksShown() || !hasColumns(true);
    return !docksShown() && hasColumns(side == 0);
}

// Le pointeur est en global à l'instant now (ms). Il fait reparaître un côté en restant au bord ; le côté montré se
// cache après l'avoir quitté. Un bouton enfoncé, un menu ou une boîte ouverte suspendent tout
void MainWindow::trackEdges(QPoint global, qint64 now)
{
    if (!prefs_.autoShowHiddenPanels) return;
    if (QApplication::mouseButtons() != Qt::NoButton || QApplication::activePopupWidget() || QApplication::activeModalWidget() || !QApplication::activeWindow()) {
        edgeSince_[0] = edgeSince_[1] = -1;
        return;
    }
    const QPoint at = mapFromGlobal(global);
    const QRect strips = screenMode_ == 2 ? rect() : documents_->geometry().adjusted(-kEdgeStrip, 0, kEdgeStrip, 0).intersected(rect());
    const QRect zone[2] = {QRect(strips.left(), strips.top(), kEdgeStrip, strips.height()),
                           QRect(strips.right() + 1 - kEdgeStrip, strips.top(), kEdgeStrip, strips.height())};
    bool change = false;
    for (int side = 0; side < 2; ++side) {
        bool on = zone[side].contains(at) && revealsEdge(side);
        if (edgeShown_[side]) {
            // Sur les panneaux montrés, ou sur le volet d'une de leurs icônes : ils restent
            if (side == 0 && toolBox_->isVisible() && toolBox_->geometry().contains(at)) on = true;
            if (pages_->isVisible() && pages_->geometry().contains(at)) {
                const int x = at.x() - pages_->x();
                const QRect hole = dockHole();
                if (hasColumns(side == 0) && (side == 0 ? x < hole.left() : x > hole.right())) on = true;
            }
            for (const IconStrip& s : strips_)
                if (const QWidget* f = s.icons->flyout(); f && s.icons->window() == this && f->geometry().contains(f->isWindow() ? mapToGlobal(at) : at)) on = true;
        }
        if (on == edgeShown_[side]) {
            edgeSince_[side] = -1;
            continue;
        }
        if (edgeSince_[side] < 0) edgeSince_[side] = now;
        const qint64 delay = !on ? kHideDelay : side == 1 && screenMode_ == 2 ? kFullScreenRightDelay : kShowDelay;
        if (now - edgeSince_[side] < delay) continue;
        edgeShown_[side] = on;
        edgeSince_[side] = -1;
        change = true;
    }
    if (!change) return;
    const QWidget* focus = QApplication::focusWidget();
    updateChrome();
    if (focus && !focus->isVisible())
        if (CanvasWidget* c = currentCanvas()) c->setFocus();
}

void MainWindow::resizeEvent(QResizeEvent* e)
{
    QMainWindow::resizeEvent(e);
    placeDocuments();
    placeOptions();
}
