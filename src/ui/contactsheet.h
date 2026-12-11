// Fichier › Automatisation › Planche contact II : les vignettes d'un dossier ou de fichiers rangées sur une ou
// plusieurs pages, avec le nom du fichier en légende (calques de texte). Mise en page reprise de PhotoCraft
// (marges de 1,4 % du petit côté, case par colonne et rangée, légende de 1,5 fois la taille de police).
#pragma once

#include <QDialog>
#include <QString>
#include <QStringList>

#include <functional>
#include <vector>

namespace img {
class Document;
}

struct ContactSheetSettings {
    int source = 1;               // 0 : documents ouverts, 1 : dossier, 2 : fichiers
    QString folder;
    QStringList files;
    bool subfolders = true, groupByFolder = false;
    int units = 0;                // 0 : pouces, 1 : cm, 2 : mm, 3 : pixels
    double width = 8, height = 10, resolution = 300;
    bool flatten = true;
    bool acrossFirst = true, autoSpacing = true;
    int columns = 5, rows = 6;
    double vertical = 0.014, horizontal = 0.014; // dans l'unité choisie, sans espacement automatique
    bool rotate = false;
    bool caption = true;
    QString font;
    double fontSize = 12;         // points
    static ContactSheetSettings load();
    void save() const;
    double toPixels(double v) const;
};

// Mise en page d'une page : taille, espacements et case de chaque vignette (sans la légende)
struct ContactSheetLayout {
    int width = 0, height = 0;
    double hs = 0, vs = 0, cellW = 0, cellH = 0, boxH = 0, captionH = 0;
    int perPage = 1;
    // Coin haut gauche de la case k de la page (d'abord horizontalement ou verticalement)
    std::pair<double, double> cell(int k) const;
    bool acrossFirst = true;
    int columns = 1, rows = 1;
};
ContactSheetLayout contactSheetLayout(const ContactSheetSettings& s);

struct ContactSheetSource {
    QString stem, dir;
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

private:
    ContactSheetSettings settings_;
};
