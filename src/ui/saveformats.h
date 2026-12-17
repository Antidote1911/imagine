#pragma once
// Edition › Personnaliser les formats de fichier de la boîte Enregistrer (PhotoCraft #18241) : les formats que
// proposent Enregistrer sous et Enregistrer une copie, dans l'ordre choisi ; les autres sont désactivés.
// Photoshop et le format de document volumineux ne peuvent pas l'être.
#include <QString>
#include <QStringList>

class QWidget;

namespace saveformats {

struct Orders {
    QStringList enabled, disabled; // identifiants : la première extension de chaque type
    bool operator==(const Orders&) const = default;
};

QStringList ids();                      // tous les formats, dans l'ordre par défaut
QString filter(const QString& id);      // « PNG (*.png) »
QString name(const QString& id);        // « PNG »
bool required(const QString& id);       // psd et psb
Orders defaults();
Orders normalized(Orders orders);       // chaque format une fois, inconnus retirés, nouveaux ajoutés aux activés
Orders load();
void save(const Orders& orders);
// Les types de la boîte Enregistrer : les formats activés, dans leur ordre. suffix : l'extension proposée ; si son
// format est désactivé, elle devient psd (même nom, règle de PhotoCraft). selected : le type de départ.
QStringList dialogFilters(QString& suffix, QString* selected);
bool ask(QWidget* parent); // la boîte ; vrai si Terminé

} // namespace saveformats
