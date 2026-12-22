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
    // Couleurs de Photoshop : 0 aucune, 1 rouge, 2 orange, 3 jaune, 4 vert, 5 bleu, 6 violet, 7 gris
    static QStringList colorNames();
    static QColor color(int index);
    // Propriétés posées sur les actions par la fenêtre
    static constexpr const char* kHidden = "imagineHidden";
    static constexpr const char* kColor = "imagineColor";
    void revealAll(); // Afficher tous les éléments de menu
    void revealForOpening();
    void prepare(); // masque les commandes qui doivent l'être ; à rappeler si aboutToShow a rempli le menu
    QAction* showAllAction() const { return showAll_; }

protected:
    void paintEvent(QPaintEvent* e) override;

private:
    QPointer<QAction> showAll_; // un menu rempli à chaque ouverture les perd
    QPointer<QAction> showAllSeparator_;
    bool revealed_ = false;
};
