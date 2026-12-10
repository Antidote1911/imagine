// Fenêtre principale, organisée comme celle de Photoshop : menus, barre d'options, barre d'outils,
// documents en onglets et panneaux de l'espace de travail « Les indispensables ».
#pragma once

#include "preferences.h"
#include "toolstate.h"

#include <QHash>
#include <QSet>
#include <QMainWindow>

#include <functional>

namespace ads {
class CDockManager;
class CDockWidget;
} // namespace ads

class CanvasWidget;
class ColorPanel;
class HistoryPanel;
class LayersPanel;
class OptionsBar;
class QAction;
class QMenu;
class QLabel;
class QStackedWidget;
class QTabWidget;
class Session;
class ToolBox;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    CanvasWidget* newDocument(int width, int height, bool whiteBackground);
    bool openFile(const QString& path);
    CanvasWidget* currentCanvas() const;
    Session* currentSession() const;
    ToolState& tools() { return tools_; }
    void setTool(Tool tool);
    // Action d'une commande du catalogue des menus (« file.new »…), nullptr si elle n'existe pas.
    QAction* command(const QString& id) const { return commands_.value(id); }

protected:
    void closeEvent(QCloseEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;

private:
    struct Handler {
        std::function<void()> run;
        bool needsDocument = true;
    };
    void createDocks();
    void createBars();
    void createMenus();
    QHash<QString, Handler> handlers();
    CanvasWidget* addCanvas(Session* session);
    void currentChanged();
    void updateActions();
    void updateTabTitle(CanvasWidget* canvas);
    void updateStatus();
    void colorsChanged(); // la couleur de premier plan ou d'arrière-plan a changé
    void brushChanged();  // les réglages de l'outil ont changé

    void newDialog();
    void openDialog();
    bool save(CanvasWidget* canvas);
    bool saveAs(CanvasWidget* canvas);
    bool writeFile(CanvasWidget* canvas, const QString& path);
    bool closeTab(int index); // false si l'utilisateur annule
    bool closeAll();
    void resizeBrush(double factor);

    // Presse-papiers et remplissages (menu Edition)
    void copy(bool merged);
    void cut();
    void paste(bool inPlace);
    void fillDialog();
    // Menu Image
    Session* idleSession() const; // session courante, sauf pendant un tracé
    void imageSizeDialog();
    void canvasSizeDialog();
    void trimDialog();
    void cropToSelection();
    void rotateDialog();
    // Transformation manuelle
    void startTransform(int mode); // CanvasWidget::TransformMode
    void addMask(int kind); // Session::MaskKind
    void settleTransforms(CanvasWidget* except = nullptr); // valide les transformations en cours
    void transformStateChanged();
    void fillWith(const QColor& color);
    bool canPaint(Session* s);
    // Fichiers récents (Fichier › Ouvrir les fichiers récents)
    void addRecent(const QString& path);
    void fillRecentMenu();
    // Préférences et raccourcis clavier
    void openPreferences(int page);
    void applyPreferences();
    void editShortcuts();
    void setCommandKeys(const QString& id, const QString& keys);
    void deleteLayers(); // un groupe seul : demande s'il part avec son contenu // le calque actif est visible, sinon message

    ToolState tools_;
    ads::CDockManager* dm_ = nullptr;
    QHash<QString, ads::CDockWidget*> docks_;
    QStackedWidget* center_ = nullptr;
    QTabWidget* tabs_ = nullptr;
    ToolBox* toolBox_ = nullptr;
    OptionsBar* optionsBar_ = nullptr;
    ColorPanel* colorPanel_ = nullptr;
    LayersPanel* layersPanel_ = nullptr;
    HistoryPanel* historyPanel_ = nullptr;
    QLabel *propertiesLabel_ = nullptr, *zoomLabel_ = nullptr, *infoLabel_ = nullptr;
    QHash<QString, QAction*> commands_;
    QHash<QString, QString> defaultKeys_; // raccourcis de Photoshop, par commande
    QHash<QString, QString> labels_;      // libellé de chaque commande
    QSet<QString> done_;                  // commandes faites (les autres sont grisées)
    QMenu* recentMenu_ = nullptr;
    QObject* tooltipFilter_ = nullptr;    // retire les info-bulles (préférence)
    Preferences prefs_;
    QList<QAction*> documentActions_; // actives seulement quand un document est ouvert
    int untitledCounter_ = 0;
    // Derniers réglages de la boîte Remplir
    int fillContents_ = 0, fillOpacity_ = 100;
    img::BlendMode fillMode_ = img::BlendMode::Normal;
    bool fillPreserve_ = false;
    QColor fillCustom_ = Qt::gray;
};
