// Barre de titre dessinée par Imagine, comme celle de PhotoCraft : icône de l'application, menus, titre du
// document au centre, boutons Réduire, Agrandir et Fermer. La fenêtre n'a pas de cadre du système : la barre la
// déplace, et ses bords la redimensionnent (FrameEdges).
#pragma once

#include <QAbstractButton>
#include <QObject>
#include <QWidget>

class QLabel;
class QMenuBar;

// Bouton de fenêtre, au glyphe fin dessiné à la main (comme PhotoCraft) ; Fermer rougit au survol.
class CaptionButton : public QAbstractButton {
    Q_OBJECT
public:
    enum Kind { Minimize, Maximize, Close };
    CaptionButton(Kind kind, QWidget* parent = nullptr);
    void setRestore(bool restore);
    QSize sizeHint() const override { return {46, 34}; }

protected:
    void paintEvent(QPaintEvent*) override;
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }

private:
    Kind kind_;
    bool restore_ = false;
};

class TitleBar : public QWidget {
    Q_OBJECT
public:
    TitleBar(QWidget* window, QMenuBar* menus, bool system = false); // system : la fenêtre a le cadre du système, la barre ne garde que les menus
    QMenuBar* menus() const { return menus_; }
    QString title() const;
    // Agrandie ou non : le bouton du milieu dessine « Agrandir » ou « Restaurer »
    void windowStateChanged();

protected:
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void placeTitle();
    void toggleMaximized();

    QWidget* window_;
    QMenuBar* menus_;
    const bool system_;
    QLabel* title_;
    CaptionButton* minimize_;
    CaptionButton* maximize_;
};

// Redimensionnement d'une fenêtre sans cadre par ses bords : curseur adapté sur les 5 derniers pixels, et
// redimensionnement confié au gestionnaire de fenêtres (QWindow::startSystemResize).
class FrameEdges : public QObject {
public:
    explicit FrameEdges(QWidget* window);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    Qt::Edges edgesAt(QPointF pos) const;
    void setCursorFor(Qt::Edges edges);

    QWidget* window_;
    bool overridden_ = false;
};
