// Fichier › Automatisation › Planche contact II : les vignettes d'un dossier ou de fichiers rangées sur une ou
// plusieurs pages, avec le nom du fichier en légende (calques de texte). Mise en page reprise de PhotoCraft
// (cases sans marge extérieure, sur des points entiers quand c'est possible ; légende de 1,1 fois la taille de police).
#pragma once

#include <QDialog>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace img {
class Document;
}

struct ContactSheetSettings {
    int source = 1;               // 0 : documents ouverts, 1 : dossier, 2 : fichiers
    QString folder;
    QStringList files;
    bool subfolders = true, groupByFolder = false;
    // Valeurs par défaut de PhotoCraft (#13685) : 8 × 10 pouces à 300 ppp, montrés en cm et en pixels/cm, aplatie
    int units = 1;                // 0 : pouces, 1 : cm, 2 : mm (fichiers seulement), 3 : pixels
    double width = 20.32, height = 25.4, resolution = 300; // résolution en pixels/pouce
    bool resolutionPerCm = true;  // résolution montrée en pixels/cm
    int mode = 1;                 // 0 : niveaux de gris, 1 : RVB, 2 : CMJN, 3 : Lab
    int depth = 8;                // 8 ou 16 bits par couche
    bool flatten = true;
    bool acrossFirst = true, autoSpacing = true;
    int columns = 5, rows = 6;
    double vertical = 0.03556, horizontal = 0.03556; // dans l'unité choisie, sans espacement automatique
    bool rotate = false;
    bool caption = true;
    QString font, fontStyle;      // style vide : Regular, sinon le premier de la police
    double fontSize = 12;         // points, de 4 à 72
    static ContactSheetSettings load();
    void save() const;
    double toPixels(double v) const;
    // Les mêmes dimensions dans une autre unité ; les pixels sont entiers
    ContactSheetSettings inUnits(int to) const;
    // Bornes de la largeur et de la hauteur : 100 à 29 000 pixels, 0,333 à 96,667 pouces (PhotoCraft 307b3691f7)
    static std::pair<double, double> sizeRange(int units);
    // Le fichier de réglages de Charger… et Enregistrer… (XML de Photoshop) ; fromXml garde la valeur actuelle de ce qui manque
    QString toXml() const;
    static std::optional<ContactSheetSettings> fromXml(const QString& xml, const ContactSheetSettings& current);
};

// Mise en page d'une page : taille, cases, retrait hs × vs de chaque côté d'une case, et cadre boxW × boxH de la
// vignette, au-dessus de la légende
struct ContactSheetLayout {
    int width = 0, height = 0;
    double hs = 0, vs = 0, cellW = 0, cellH = 0, boxW = 0, boxH = 0, captionH = 0;
    int perPage = 1;
    // Coin haut gauche du cadre de la case k de la page (d'abord horizontalement ou verticalement)
    std::pair<double, double> cell(int k) const;
    bool acrossFirst = true;
    int columns = 1, rows = 1;
};
ContactSheetLayout contactSheetLayout(const ContactSheetSettings& s);

struct ContactSheetSource {
    QString name, stem, dir; // nom du fichier (légende), le même sans extension (calque), dossier
    std::function<bool(img::Document&)> load;
};
// Les pages, une par groupe de cases (un dossier commence une page avec « Grouper les images par dossier ») ;
// errors reçoit les fichiers illisibles
std::vector<img::Document> makeContactSheets(const std::vector<ContactSheetSource>& sources, const ContactSheetSettings& s, QStringList* errors = nullptr);

class ContactSheetDialog : public QDialog {
    Q_OBJECT
public:
    ContactSheetDialog(const ContactSheetSettings& settings, bool hasOpenDocuments, QWidget* parent);
    ContactSheetSettings settings() const { return settings_; }
    void show(const ContactSheetSettings& s); // montre ces réglages
    using QDialog::show;

private:
    std::function<void()> gather_, fill_; // champs vers settings_, et l'inverse
    ContactSheetSettings settings_;
};
