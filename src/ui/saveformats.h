#pragma once
// Edition › Personnaliser les formats de fichier de la boîte Enregistrer (PhotoCraft #18241) : les formats que
// proposent Enregistrer sous et Enregistrer une copie, dans l'ordre choisi ; les autres sont désactivés.
// Photoshop et le format de document volumineux ne peuvent pas l'être.
#include <QString>
#include <QStringList>

class QWidget;

namespace img {
struct Document;
struct PixelFormat;
}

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
// whole : seulement ceux qui gardent tout ce document (Enregistrer sous) ; les autres restent à Enregistrer une copie
// copy : ceux qu'offre Enregistrer une copie d'un document de ce mode et de cette profondeur
QStringList dialogFilters(QString& suffix, QString* selected, const img::Document* whole = nullptr, const img::PixelFormat* copy = nullptr);
// Enregistrer une copie écrit-il cette extension dans ce mode et cette profondeur ? RVB 8 et 32 bits et CMJN 8 bits ont leur liste,
// les autres prennent tout (PhotoCraft #14170)
bool copyTakes(const img::PixelFormat& format, const QString& suffix);
// Les formats, parmi ceux demandés, qui gardent tout le document : calques, couches alpha, transparence, profondeur et mode
// (PhotoCraft save_as_keeps, #26060)
QStringList keeping(const img::Document& doc, const QStringList& ids);
// Les types de la boîte Ouvrir, un par format, parmi les motifs que l'on sait lire (PhotoCraft #6337)
QStringList openFilters(const QStringList& patterns);
// Le nom rendu par la boîte Enregistrer, avec l'extension du type choisi s'il n'en a pas, ou s'il garde celle qui était proposée
// alors qu'un autre type a été choisi : la boîte de GTK n'y touche pas (PhotoCraft #4328, #4394, #6121)
QString withPickedType(const QString& path, const QString& proposed, const QString& offered, const QString& picked);
bool ask(QWidget* parent); // la boîte ; vrai si Terminé

} // namespace saveformats
