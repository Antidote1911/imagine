// Réglage d'une valeur par glissement, comme PhotoCraft : appuyer sur un champ numérique (ou sur son libellé, ou sur son
// unité) et glisser vers la droite ou la gauche change la valeur d'un pas par pixel ; Maj : dix fois plus vite, Alt : dix
// fois moins ; Échap rend la valeur de départ. Un simple clic met le champ en édition, où glisser choisit du texte ; dans la
// barre d'options, seuls le libellé et l'unité règlent la valeur (PhotoCraft #16814).
// Une liste modifiable (corps du texte) se règle de même si elle donne sa plage : makeScrubbable.
// Un seul filtre d'événements sert tous les champs de l'application.
#pragma once

#include <QObject>
#include <QPointF>
#include <QPointer>

class QComboBox;
class QLabel;
class QWidget;

class ValueScrub : public QObject {
    Q_OBJECT
public:
    static ValueScrub* current(); // nul en dehors d’un glissement
    static void install(); // une fois pour l'application (sans effet ensuite)
    // Le champ que règle un libellé ou une unité (nul : aucun)
    static QWidget* fieldOf(const QLabel* label);
    static void makeScrubbable(QComboBox* combo, double min, double max);
    static double stepOf(const QWidget* field);
    bool eventFilter(QObject* object, QEvent* event) override;

signals:
    void finished(); // après le relâchement ou Échap

private:
    explicit ValueScrub(QObject* parent) : QObject(parent) {}
    void start();
    void move(QPointF global, Qt::KeyboardModifiers mods);
    void finish(bool cancel);

    QPointer<QWidget> field_; // champ sous le bouton enfoncé
    QPointer<QWidget> source_;         // widget qui a reçu l'appui
    QPointer<QWidget> focusBefore_;
    QPointer<QWidget> editing_; // champ en édition (cliqué ou tapé)
    QPointF press_, last_;
    double origin_ = 0, value_ = 0;
    bool active_ = false;
};
