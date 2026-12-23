# ADS (Qt Advanced Docking System) fix applied after the download (PATCH_COMMAND).
#
# Under X11, ADS creates the floating window of a detached panel as a child of the dock
# manager then calls winId() on it. With Qt 6.12, this makes the manager and its
# areas native; when a page's layout is then restored, these native windows are left
# orphaned: pieces of other pages drawn on top, frozen page, and the warning
# "QWidgetWindow(…) must be a top level window" at each context menu.
# ADS already creates these windows without a parent under Wayland: we do the same everywhere (the manager
# deletes them itself and keeps them on top under X11).
set(file "${CMAKE_CURRENT_SOURCE_DIR}/src/FloatingDockContainer.cpp")
file(READ "${file}" text)
set(before "tFloatingWidgetBase(internal::isWayland() ? nullptr : static_cast<QWidget*>(DockManager)),")
set(after "tFloatingWidgetBase(nullptr), // Imagine : sans parent partout (cmake/patch-qtads.cmake)")
string(FIND "${text}" "${after}" done)
if(done EQUAL -1)
    string(FIND "${text}" "${before}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "patch-qtads : ligne attendue introuvable dans ${file} (version d'ADS changée ?)")
    endif()
    string(REPLACE "${before}" "${after}" text "${text}")
    file(WRITE "${file}" "${text}")
    message(STATUS "patch-qtads : fenêtres flottantes sans parent")
endif()


# Deuxième correctif : panneau replié sur un bord (« auto hide ») sans surbrillance du panneau actif.
#
# CAutoHideSideBar::insertDockWidget() appelle dockFocusController() sans vérifier qu'il existe ; or il
# n'est créé que si l'option FocusHighlighting est active, ce qui n'est pas notre cas. L'appel sur un
# pointeur nul passe inaperçu en compilation optimisée et plante sous AddressSanitizer.
set(file "${CMAKE_CURRENT_SOURCE_DIR}/src/AutoHideSideBar.cpp")
file(READ "${file}" text)
set(before "DockWidget->dockManager()->dockFocusController()->clearDockWidgetFocus(DockWidget);")
set(after "if (auto* Focus = DockWidget->dockManager()->dockFocusController()) Focus->clearDockWidgetFocus(DockWidget); // Imagine (cmake/patch-qtads.cmake)")
string(FIND "${text}" "${after}" done)
if(done EQUAL -1)
    string(FIND "${text}" "${before}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "patch-qtads : ligne attendue introuvable dans ${file} (version d'ADS changée ?)")
    endif()
    string(REPLACE "${before}" "${after}" text "${text}")
    file(WRITE "${file}" "${text}")
    message(STATUS "patch-qtads : contrôleur de focus absent toléré")
endif()


# Troisième correctif : destruction du gestionnaire de panneaux (comportement indéfini relevé par UBSan).
#
# CDockManager dérive de CDockContainerWidget, et son pointeur DockManager pointe sur lui-même. Quand le
# gestionnaire est détruit, ~CDockContainerWidget() appelle d->DockManager->removeDockContainer(this) sur un objet
# qui n'est déjà plus un CDockManager (« member call … which does not point to an object of type 'CDockManager' »).
# Le gestionnaire ne s'est jamais inscrit dans sa propre liste (voir le constructeur) : on retient à la construction
# que le conteneur est le gestionnaire, et on saute l'appel pour lui (sans lire le pointeur, la conversion étant
# elle-même le défaut).
set(file "${CMAKE_CURRENT_SOURCE_DIR}/src/DockContainerWidget.cpp")
file(READ "${file}" text)
set(marker "IsDockManager = false; // Imagine")
string(FIND "${text}" "${marker}" done)
if(done EQUAL -1)
    string(REPLACE "\r\n" "\n" text "${text}") # le fichier d'ADS est en fins de ligne CRLF
    function(patch_replace before after)
        string(FIND "${text}" "${before}" found)
        if(found EQUAL -1)
            message(FATAL_ERROR "patch-qtads : ligne attendue introuvable dans ${file} (version d'ADS changée ?)")
        endif()
        string(REPLACE "${before}" "${after}" text "${text}")
        set(text "${text}" PARENT_SCOPE)
    endfunction()
    patch_replace("\tQPointer<CDockManager> DockManager;\n"
                  "\tQPointer<CDockManager> DockManager;\n\tbool ${marker} (cmake/patch-qtads.cmake)\n")
    patch_replace("\td->DockManager = DockManager;\n"
                  "\td->DockManager = DockManager;\n\td->IsDockManager = DockManager == this;\n")
    patch_replace("CDockContainerWidget::~CDockContainerWidget()\n{\n\tif (d->DockManager)\n"
                  "CDockContainerWidget::~CDockContainerWidget()\n{\n\tif (!d->IsDockManager && d->DockManager)\n")
    file(WRITE "${file}" "${text}")
    message(STATUS "patch-qtads : destruction du gestionnaire sans comportement indéfini")
endif()

# Quatrième correctif : une disposition restaurée peut supprimer des fenêtres flottantes
# avant le premier affichage de l'éditeur. Avec l'accueil, les deleteLater() ont alors
# le temps de s'exécuter. Ne pas garder ces fenêtres dans les listes que showEvent() parcourt.
set(file "${CMAKE_CURRENT_SOURCE_DIR}/src/DockManager.cpp")
file(READ "${file}" text)
set(before "int removed = d->FloatingWidgets.removeAll(FloatingWidget);")
set(after "d->UninitializedFloatingWidgets.removeAll(FloatingWidget); // Imagine (cmake/patch-qtads.cmake)\n\td->HiddenFloatingWidgets.removeAll(FloatingWidget);\n\t${before}")
string(FIND "${text}" "${after}" done)
if(done EQUAL -1)
    string(FIND "${text}" "${before}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "patch-qtads : ligne attendue introuvable dans ${file} (version d'ADS changée ?)")
    endif()
    string(REPLACE "${before}" "${after}" text "${text}")
    file(WRITE "${file}" "${text}")
    message(STATUS "patch-qtads : oublier les fenêtres supprimées avant l'affichage du gestionnaire")
endif()

# Cinquième correctif : barre de titre qui se redessine sans fin quand les onglets tiennent sans le bouton « liste des
# onglets » mais pas avec lui.
#
# markTabsMenuOutdated() met en file un setVisible() avec la valeur calculée à l'appel. Chaque étiquette qui change
# d'élision en ajoute un : celui calculé pendant que le bouton était caché (« rien d'élidé, cacher ») s'exécute après
# que le bouton a été remontré, le recache, les étiquettes s'allongent, et le cycle reprend à chaque tour de boucle
# (processeur à 100 %, fenêtre redessinée en continu). La décision est prise une seule fois, plus tard, d'après
# l'état du moment.
set(file "${CMAKE_CURRENT_SOURCE_DIR}/src/DockAreaTitleBar.cpp")
file(READ "${file}" text)
set(marker "imagineTabsMenuCheck")
string(FIND "${text}" "${marker}" done)
if(done EQUAL -1)
    string(REPLACE "\r\n" "\n" text "${text}")
    set(before "\t\tQMetaObject::invokeMethod(d->TabsMenuButton, \"setVisible\", Qt::QueuedConnection, Q_ARG(bool, TabsMenuButtonVisible));\n")
    set(after "\t\tQ_UNUSED(TabsMenuButtonVisible); // Imagine (cmake/patch-qtads.cmake)
\t\tif (!property(\"${marker}\").toBool())
\t\t{
\t\t\tsetProperty(\"${marker}\", true);
\t\t\tQTimer::singleShot(0, this, [this]()
\t\t\t{
\t\t\t\tsetProperty(\"${marker}\", false);
\t\t\t\tif (d->TabsMenuButton.isNull())
\t\t\t\t{
\t\t\t\t\treturn;
\t\t\t\t}
\t\t\t\tbool Visible = false;
\t\t\t\tif (CDockManager::testConfigFlag(CDockManager::DisableTabTextEliding))
\t\t\t\t{
\t\t\t\t\tVisible = d->TabBar->areTabsOverflowing();
\t\t\t\t}
\t\t\t\telse if (d->TabBar->count() > 1)
\t\t\t\t{
\t\t\t\t\tfor (int i = 0; i < d->TabBar->count() && !Visible; ++i)
\t\t\t\t\t{
\t\t\t\t\t\tVisible = d->TabBar->isTabOpen(i) && d->TabBar->tab(i)->isTitleElided();
\t\t\t\t\t}
\t\t\t\t}
\t\t\t\tif (d->TabsMenuButton->isVisibleTo(this) != Visible)
\t\t\t\t{
\t\t\t\t\td->TabsMenuButton->setVisible(Visible);
\t\t\t\t}
\t\t\t});
\t\t}
")
    string(FIND "${text}" "${before}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "patch-qtads : ligne attendue introuvable dans ${file} (version d'ADS changée ?)")
    endif()
    string(REPLACE "${before}" "${after}" text "${text}")
    string(REPLACE "#include <QPointer>\n" "#include <QPointer>\n#include <QTimer>\n" text "${text}")
    file(WRITE "${file}" "${text}")
    message(STATUS "patch-qtads : bouton de liste des onglets décidé d'après l'état du moment")
endif()
