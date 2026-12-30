// Zone des documents : les documents en onglets (la liste de référence, dans l'ordre des onglets), ou disposés comme
// par Fenêtre › Disposition de Photoshop : mosaïques (« 2 vignettes verticales », « Tout en mosaïque »…), dans des cadres
// à onglets séparés par des barres déplaçables, ou fenêtres flottantes, devant la fenêtre principale (« Fenêtre flottante »,
// « Cascade »), chacune avec un document ou plusieurs, en onglets. Chaque document reste un onglet de la liste de référence ; seule sa vue change de place.
#pragma once

#include <QElapsedTimer>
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
    // « Activer l'ancrage des fenêtres de document flottantes » : une fenêtre glissée sur une barre d'onglets s'y ancre ;
    // Ctrl pendant le glisser fait l'inverse (PhotoCraft #26018)
    void setDocking(bool on) { docking_ = on; }

    // Nouvel onglet, actif : juste après « after », sinon à la suite, dans le cadre ou la fenêtre flottante du document actif ;
    // floating : dans sa propre fenêtre flottante
    void addDocument(QWidget* view, const QWidget* after = nullptr, bool floating = false);
    // Pendant un parcours (Tout enregistrer, Traitement par lots), un document rendu actif ne compte pas comme utilisé. À la
    // fin, le document de départ redevient actif ou, s'il est fermé, le dernier utilisé (PhotoCraft #27768).
    class Visit {
    public:
        explicit Visit(DocumentArea* area);
        ~Visit();
        Visit(const Visit&) = delete;
        Visit& operator=(const Visit&) = delete;

    private:
        QPointer<DocumentArea> area_;
        QPointer<QWidget> from_;
    };
    void removeDocument(int index);  // l'onglet et sa vue (supprimée plus tard)
    QWidget* documentAt(int index) const;
    // Le document que la barre d'onglets montre, même quand une fenêtre flottante est active ; nul avec plusieurs cadres
    QWidget* frontTab() const;
    int indexOf(const QWidget* view) const;
    int count() const;
    void setTitle(QWidget* view, const QString& title); // l'infobulle de l'onglet, que sa largeur coupe, est ce titre en entier (PhotoCraft #27795)

    Layout layout() const { return layout_; }
    void arrange(Layout layout); // Tabs : Tout regrouper dans des onglets
    static int frames(Layout layout); // nombre de cadres d'une disposition à N vignettes (0 sinon)
    void floatDocument(QWidget* view); // Fenêtre flottante
    void floatAll();                    // Toutes les fenêtres flottantes
    bool gatherInto(QWidget* view, QWidget* shown); // tous les documents dans la fenêtre flottante de view ; faux s'il est ancré
    void cascade();                     // Cascade : les fenêtres flottantes en escalier, à leur taille
    int floatingCount() const;          // documents en fenêtre flottante
    bool isFloating(const QWidget* view) const;
    QWidget* floatingFrame(const QWidget* view) const; // nulle tant que le plein écran range les fenêtres
    // Sa place, vue de cette zone, qu'elle soit une fenêtre du système ou non
    QRect placeOf(const QWidget* frame) const;
    void setPlace(QWidget* frame, const QRect& place);
    QWidget* floatingAt(QPoint global) const; // ce qu'une fenêtre flottante du système montre en ce point de l'écran ; nul hors d'elles
    // Hors du mode d'affichage standard : quand tous les documents flottent, l'actif prend toute la zone, sans sa fenêtre, et
    // les autres se cachent ; ensuite chaque fenêtre revient à sa place et à sa taille (PhotoCraft #16846)
    void setFullScreen(bool on);
    int frameCount() const; // cadres de la mosaïque
    // Les cadres de la mosaïque : le pied de chacun, vide, où la fenêtre met une barre d'état (PhotoCraft #28304), et sa vue
    struct Foot {
        QWidget* foot = nullptr;
        QWidget* view = nullptr;
    };
    std::vector<Foot> feet() const;
    // Des onglets glissés d'un cadre à l'autre : la mosaïque ne correspond plus à une disposition du menu
    bool customized() const { return customTiles_ && frameCount() != frames(layout_); }
    // Glisser un onglet, ou une fenêtre flottante par sa barre de titre : la barre d'onglets au point de l'écran at (sans
    // barre visible, une bande de sa hauteur en haut de la zone), et la place où l'onglet se glisserait
    struct Slot {
        QTabWidget* bar = nullptr; // nul : aucune, le document flotte
        int index = 0;
    };
    // La barre de titre d'une fenêtre flottante compte aussi : à la fin de ses onglets. except : la fenêtre déplacée
    Slot slotAt(QPoint global, const QWidget* except = nullptr) const;
    QWidget* viewOfTab(const QTabBar* bar, int index) const; // vue d'un onglet de la zone, de quelque barre que ce soit
    void dropDocument(QWidget* view, QPoint global); // dans cette barre, sinon en fenêtre flottante sous le pointeur
    void placeDocuments(const Slot& slot, const std::vector<QWidget*>& views); // à cette place ; le dernier devient actif
    void showDropMark(const Slot& slot); // un trait à cette place ; aucun sans barre
    static QSize imageFrameSize(QSizeF image, QSize available); // place de l'image dans une fenêtre flottante neuve
    static QPoint cascadeAt(QPoint previous, QSize size, const QRect& area, QPoint step); // après la fenêtre en previous
    struct ViewSize {
        QSizeF image; // le document à 100 %
        double zoom = 1;
        QSize chrome; // barres de défilement, règles et marge autour de l'image
    };
    std::function<ViewSize(const QWidget*)> viewSize;
    std::function<const void*(const QWidget*)> documentOf; // le même pour les vues d'un même document
    std::function<QString(const QWidget*)> nameOf;         // le nom du document, sans zoom ni calque

signals:
    void closeRequested(int index);
    void openRequested();
    void tabMenuRequested(QWidget* view, QPoint global); // clic droit sur l'onglet d'une fenêtre flottante ou d'un cadre
    void titleMenuRequested(QWidget* view, QPoint global); // clic droit sur la barre de titre d'une fenêtre flottante
    void floatingPressed(QWidget* view); // un appui dans cette vue rend active sa fenêtre flottante
    void panesAboutToGo(); // des cadres vont être supprimés avec le contenu de leur pied
    void panesChanged();    // les cadres ont changé
    void documentMoved(); // un document a changé de cadre, est devenu flottant ou a été ancré, à la souris

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    class Page;
    class FloatFrame;
    void offerMenu(QTabWidget* pane);
    void addOverflow(QTabWidget* tabs); // le bouton de débordement de cette barre d'onglets
    void dock(QWidget* view);   // la vue revient dans sa page d'onglet
    struct Group { // un cadre : ses documents dans l'ordre de ses onglets, et celui qu'il montre
        std::vector<QWidget*> docs;
        QWidget* shown = nullptr;
    };
    // Reconstruit la mosaïque : cadres donnés (colonne par colonne, ou rangée par rangée), ou depuis la barre d'onglets
    void buildTiles(const std::vector<Group>* preset = nullptr, bool byRows = false);
    std::vector<QTabWidget*> readingOrder() const; // cadres colonne par colonne, de haut en bas dans une colonne
    // Cadres actuels puis fenêtres flottantes : dans l'ordre où ils se lisent (fenêtres de l'arrière vers l'avant), ou
    // dans celui où ils sont rangés
    std::vector<Group> currentGroups(bool stored = false) const;
public:
    // PhotoCraft #19780 : répartit des cadres existants dans une disposition à n cadres
    static std::vector<Group> regroup(std::vector<Group> groups, int n, QWidget* active);
private:
    void dropEmptyPanes(); // retire les cadres vides sans toucher aux autres
    FloatFrame* frameOf(const QWidget* view) const;
    FloatFrame* newFrame(QWidget* view); // la vue dans une nouvelle fenêtre flottante, encore à placer et à montrer
    void showFrame(FloatFrame* f, const QRect& place);
    FloatFrame* frameUnder(QPoint global, const QWidget* except) const; // la plus haute
    void top(FloatFrame* f);
    bool holdsKeyboard() const; // la fenêtre active est la principale ou l'une d'elles
    void detach(QWidget* view); // la vue sort de son cadre ou de sa fenêtre flottante, fermée si elle est vide
    void insertAt(Slot slot, const std::vector<QWidget*>& views); // ces documents dans la barre slot, à partir de sa place
    void dropFrame(FloatFrame* f, const Slot& slot);
    Slot dockSlot(QPoint global, const FloatFrame* moved, bool reversed) const; // où cette fenêtre glissée se joindrait
    void settle(QWidget* view); // après un dépôt : cette vue active
    QRect documentsRect() const; // la zone sous la barre d'onglets ; toute la zone si rien n'y est ancré
    QSize floatSize(const FloatFrame* f) const; // le document au zoom de sa vue, avec l'habillage de sa fenêtre
    QRect nextPlace(QSize size) const;          // la place suivante de l'escalier
    void cascadeFrames(const std::function<QSize(FloatFrame*)>& size);
    bool tileFloating();
    void putAwayFrames();              // selon fullScreen_ et les documents flottants
    void noteUsed(QWidget* view);
    QWidget* lastUsed(const QWidget* except = nullptr) const; // le document ouvert utilisé le plus récemment
    QList<QPointer<QWidget>> used_;                           // du plus ancien au plus récent
    int visits_ = 0;
    void revealFrames();
    void restoreFrames();              // toutes, avant de les disposer autrement
    void showLastTab();
    void showBehindFloat(); // sous une fenêtre flottante active, les onglets montrent un document ancré, pas une page vide
    QPointer<QWidget> behind_; // le dernier document ancré qui a été actif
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
    std::vector<QWidget*> tiledDocuments() const; // le document actif d'abord

    QTabWidget* tabs_ = nullptr;
    QStackedWidget* stack_ = nullptr; // accueil, onglets, mosaïque
    QLabel* welcome_ = nullptr;
    QWidget* tiles_ = nullptr;
    std::vector<QTabWidget*> panes_;
    std::vector<QPointer<FloatFrame>> floats_;
    QElapsedTimer moved_; // depuis que le document actif ou les fenêtres ont changé
    std::vector<FloatFrame*> stacked_; // les mêmes, de l'arrière vers l'avant
    Layout layout_ = Layout::Tabs;
    bool rebuilding_ = false, largeTabs_ = false, customTiles_ = false, docking_ = true;
    bool fullScreen_ = false, putAway_ = false;
};
