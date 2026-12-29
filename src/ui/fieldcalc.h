#pragma once

#include <QObject>

class QWidget;

// Un calcul se tape dans tout champ numérique (« 1920/2 », « 50+10 ») : Entrée, Tab, une flèche ou un clic ailleurs y met le
// résultat (PhotoCraft #2252, #28392). La virgule et le point se lisent nombre par nombre (PhotoCraft #10729)
class FieldCalc : public QObject {
public:
    static void install();                // une fois par application
    static bool settle(QWidget* field);   // le calcul tapé devient sa valeur ; faux si le champ n'en a pas

protected:
    bool eventFilter(QObject* object, QEvent* event) override;

private:
    using QObject::QObject;
};
