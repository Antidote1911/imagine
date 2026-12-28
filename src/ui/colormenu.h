// Menu de l'application qui suit l'onglet Menus de « Raccourcis clavier et menus » : une commande masquée
// disparaît (« Afficher tous les éléments de menu » au bas du menu la fait revenir le temps de l'ouverture), une
// commande colorée a son fond teinté, comme dans Photoshop.
#pragma once

#include <QMenu>
#include <QPointer>
#include <QMenuBar>

// Ctrl + clic sur le titre montre le menu entier pour cette ouverture.
class ColorMenuBar : public QMenuBar {
protected:
    void mousePressEvent(QMouseEvent* event) override;
};

class ColorMenu : public QMenu {
    Q_OBJECT
public:
    explicit ColorMenu(const QString& title, QWidget* parent = nullptr);
    // Couleurs de Photoshop : 0 aucune, 1 rouge, 2 orange, 3 jaune, 4 vert, 5 bleu, 6 violet, 7 gris, puis les quatre
    // ajoutées depuis (PhotoCraft #14336) : 8 vert d'eau, 9 indigo, 10 magenta, 11 fuchsia. Ces nombres sont enregistrés.
    static QStringList colorNames();
    static QColor color(int index);
    static QColor swatch(int index); // sa pastille dans la liste
    static const QList<int>& colorOrder(); // l'ordre de la liste
    // Propriétés posées sur les actions par la fenêtre
    static constexpr const char* kHidden = "imagineHidden";
    static constexpr const char* kAbsent = "imagineAbsent"; // l'état du document retire la commande de son menu
    static constexpr const char* kColor = "imagineColor";
    static constexpr const char* kDash = "imagineDash"; // case cochée dont Extras cache le contenu
    static bool hideable(const QString& id); // Fermer, Enregistrer, Quitter… restent toujours dans leur menu
    static bool isSubmenu(const QString& id) { return id.contains(QLatin1String(" > ")); } // « Edit > Paste Special » (PhotoCraft #14338)
    static inline bool showColors = true; // Préférences › Interface › Afficher les couleurs des menus
    void revealAll(); // Afficher tous les éléments de menu
    void revealForOpening();
    void prepare(); // masque les commandes qui doivent l'être ; à rappeler si aboutToShow a rempli le menu
    QAction* showAllAction() const { return showAll_; }

protected:
    void initStyleOption(QStyleOptionMenuItem* option, const QAction* action) const override;
    void paintEvent(QPaintEvent* e) override;

private:
    QPointer<QAction> showAll_; // un menu rempli à chaque ouverture les perd
    QPointer<QAction> showAllSeparator_;
    bool revealed_ = false;
    // Une ligne masquée ne l'est que le temps de l'ouverture : invisible, l'action perdrait son raccourci
    static void putAway(QAction* action, bool away);
};
