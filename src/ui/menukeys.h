#pragma once

#include <QHash>
#include <QObject>

class QAction;
class QMenu;
class QMenuBar;
class QWidget;

// Les menus au clavier, comme ceux de Photoshop (PhotoCraft #4988) : Alt et une lettre ouvrent le menu qui la porte, F10 ou un
// appui bref sur Alt donnent le clavier à la barre, et dans un menu ouvert la lettre d'une ligne la lance ou ouvre son sous-menu.
// Les lettres se tirent des libellés affichés ; elles se soulignent tant qu'Alt est tenu ou que le clavier mène les menus.
class MenuKeys final : public QObject {
    Q_OBJECT
public:
    explicit MenuKeys(QMenuBar* bar);
    // Une lettre par ligne visible, sans répétition : celle que « & » marque, la préférée du titre, sinon la première libre,
    // les débuts de mots d'abord. Une ligne qui n'en a plus de libre reste sans lettre
    static QHash<const QAction*, QChar> letters(const QList<QAction*>& rows);
    static MenuKeys* of(const QWidget* menu); // celui qui mène ce menu ou cette barre, nul hors de la barre
    static QString marked(const QString& label, QChar letter); // « &Fichier »
    bool underlines() const;

protected:
    bool eventFilter(QObject* object, QEvent* event) override;

private:
    bool open(QAction* title);
    bool run(QMenu* menu, QChar letter);
    void hold(bool alt);
    QMenuBar* bar_;
    bool alt_ = false, led_ = false; // Alt tenu ; menus ouverts au clavier
};
