// Zone des documents : les documents en onglets (la liste de référence, dans l'ordre des onglets), ou disposés comme
// par Fenêtre › Disposition de Photoshop : mosaïques (« 2 vignettes verticales », « Tout en mosaïque »…), dans des cadres
// à onglets séparés par des barres déplaçables, ou fenêtres flottantes au-dessus de la zone (« Fenêtre flottante »,
// « Cascade »). Chaque document reste un onglet de la liste de référence ; seule sa vue change de place.
#pragma once

#include <QLabel>
#include <QPointer>
#include <QTabBar>
#include <QWidget>

#include <functional>
#include <vector>

class QStackedWidget;
class QTabWidget;

class DocumentArea : public QWidget {
    Q_OBJECT
public:
    // Dispositions de Photoshop, dans l'ordre du menu
    enum class Layout { Tabs, TileAllVertically, TileAllHorizontally, TwoUpHorizontal, TwoUpVertical, ThreeUpHorizontal,
                        ThreeUpVertical, ThreeUpStacked, FourUp, SixUp, Tile };

    explicit DocumentArea(QWidget* parent = nullptr);
    QTabWidget* tabs() const { return tabs_; }
    void setLargeTabs(bool on); // Préférences › Espace de travail › Grands onglets

    void addDocument(QWidget* view, const QWidget* after = nullptr); // nouvel onglet (juste après « after »), placé selon la disposition, et document actif
    void removeDocument(int index);  // l'onglet et sa vue (supprimée plus tard)
    QWidget* documentAt(int index) const;
    int indexOf(const QWidget* view) const;
    int count() const;
    void setTitle(QWidget* view, const QString& title, const QString& toolTip);

    Layout layout() const { return layout_; }
    void arrange(Layout layout); // Tabs : Tout regrouper dans des onglets
    static int frames(Layout layout); // nombre de cadres d'une disposition à N vignettes (0 sinon)
    void floatDocument(QWidget* view); // Fenêtre flottante
    void floatAll();                    // Toutes les fenêtres flottantes
    void cascade();                     // Cascade : toutes flottantes, en escalier
    bool isFloating(const QWidget* view) const;
    QWidget* floatingFrame(const QWidget* view) const;
    int frameCount() const; // cadres de la mosaïque
    // Des onglets glissés d'un cadre à l'autre : la mosaïque ne correspond plus à une disposition du menu
    bool customized() const { return customTiles_ && frameCount() != frames(layout_); }
    // Glisser un onglet, ou une fenêtre flottante par sa barre de titre : la barre d'onglets au point de l'écran at (sans
    // barre visible, une bande de sa hauteur en haut de la zone), et la place où l'onglet se glisserait
    struct Slot {
        QTabWidget* bar = nullptr; // nul : aucune, le document flotte
        int index = 0;
    };
    Slot slotAt(QPoint global) const;
    void dropDocument(QWidget* view, QPoint global); // dans cette barre, sinon en fenêtre flottante sous le pointeur
    static QSize imageFrameSize(QSize image, QSize available); // taille d'une fenêtre flottante neuve
    std::function<QSize(const QWidget*)> imageSize; // taille du document d'une vue, en pixels

signals:
    void closeRequested(int index);
    void openRequested();
    void documentMoved(); // un document a changé de cadre, est devenu flottant ou a été ancré, à la souris

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    class Page;
    class FloatFrame;
    void dock(QWidget* view);   // la vue revient dans sa page d'onglet
    struct Group { // un cadre : ses documents dans l'ordre de ses onglets, et celui qu'il montre
        std::vector<QWidget*> docs;
        QWidget* shown = nullptr;
    };
    void buildTiles(const std::vector<Group>* preset = nullptr); // reconstruit la mosaïque (cadres donnés, ou depuis la barre d'onglets)
    std::vector<QTabWidget*> readingOrder() const; // cadres colonne par colonne, de haut en bas dans une colonne
    std::vector<Group> currentGroups() const;       // cadres actuels, puis fenêtres flottantes de l'arrière vers l'avant
public:
    // PhotoCraft #19780 : répartit des cadres existants dans une disposition à n cadres
    static std::vector<Group> regroup(std::vector<Group> groups, int n, QWidget* active);
private:
    void dropEmptyPanes(); // retire les cadres vides sans toucher aux autres
    void removeFrame(QWidget* view); // la fenêtre flottante d'une vue qui en est sortie
    void showBehindFloat(); // sous une fenêtre flottante active, les onglets montrent un document ancré, pas une page vide
    QPointer<QWidget> behind_; // le dernier document ancré qui a été actif
    void showDropMark(const Slot& slot);
    void endTabDrag();
    struct TabDrag { // onglet tenu ; torn : sorti de sa barre, une étiquette suit le pointeur
        QPointer<QTabBar> bar;
        QPointer<QWidget> view;
        QPoint press, inBar;
        bool torn = false;
    } drag_;
    bool tabDragEvent(QObject* watched, QEvent* event);
    QPointer<QLabel> ghost_;
    QPointer<QWidget> mark_; // trait à la place où l'onglet se glisserait
    void showCurrent();
    void activate(QWidget* view);
    void placeFloat(FloatFrame* f, int slot, bool cascade);
    std::vector<QWidget*> tiledDocuments() const; // le document actif d'abord

    QTabWidget* tabs_ = nullptr;
    QStackedWidget* stack_ = nullptr; // accueil, onglets, mosaïque
    QLabel* welcome_ = nullptr;
    QWidget* tiles_ = nullptr;
    std::vector<QTabWidget*> panes_;
    std::vector<QPointer<FloatFrame>> floats_;
    Layout layout_ = Layout::Tabs;
    bool rebuilding_ = false, largeTabs_ = false, customTiles_ = false;
};
