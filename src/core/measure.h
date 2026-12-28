// Image › Analyse (portage de PhotoCraft, crates/engine-core/src/cmd/analysis_cmds.rs) : échelle de mesure et
// mesures d'une sélection. La sélection (couverture d'au moins 127 sur 255) est découpée en éléments 4-connexes ;
// surface : nombre de pixels ; périmètre : longueur du contour extérieur des carrés marchants sur la grille des
// centres des pixels, sans les bords des trous (exact le long des bords droits et aux coins d'un rectangle, √2 par
// pas en diagonale) ; circularité 4π·surface/périmètre² ; valeurs de gris : l'image fusionnée convertie dans le gris
// de travail (blanc là où elle est transparente). Le blanc vaut 255, 32768 ou 1 selon la profondeur. La densité
// intégrée vaut la surface multipliée par la moyenne. Un histogramme par couche, sur fond blanc.
#pragma once

#include "color.h"
#include "types.h"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace img {

class Document;

// Image › Analyse › Définir l'échelle de mesure : pixelLength pixels valent logicalLength unités
struct MeasurementScale {
    double pixelLength = 1, logicalLength = 1;
    std::string units = "pixels";
    double factor() const { return pixelLength > 0 ? logicalLength / pixelLength : 1.0; } // unités par pixel
    bool isDefault() const { return *this == MeasurementScale{}; }
    std::string describe() const; // « 1 pixels = 1,0000 pixels », colonne Échelle du journal
    bool operator==(const MeasurementScale&) const = default;
};

struct Feature {
    double area = 0, perimeter = 0;
    Rect bounds{};
    double grayMin = 0, grayMax = 0, grayMean = 0;
    std::optional<double> grayMedian; // aucune dans un document RVB ou Niveaux de gris de 32 bits, comme dans Photoshop (PhotoCraft #30397)
    std::vector<std::vector<uint64_t>> histograms; // 256 niveaux par couche (RVB, CMJN, Lab) ou un seul pour le gris
    double circularity() const;
};

// Mesures de la sélection du document (tout le document sans sélection) : le résumé, puis chaque élément.
// Rien si la sélection est vide.
struct SelectionMeasure {
    Feature summary;
    std::vector<Feature> features;
};
std::optional<SelectionMeasure> measureSelection(const Document& doc, bool gray);

// Éléments d'un masque w × h (vrai : sélectionné) mesurés sur gray (valeurs natives, ou vide) ; (ox, oy) décale les cadres.
// levels : niveaux de chaque couche (0 à 255), pour un histogramme par couche ; sans lui, celui du gris
std::vector<Feature> measureFeatures(const std::vector<bool>& mask, const std::vector<float>& gray, int w, int h, int ox, int oy,
                                     const std::vector<std::vector<uint8_t>>& levels = {}, PixelFormat format = {});

// ---------------------------------------------------------------- journal des mesures

// Points de données, dans l'ordre des colonnes du journal de Photoshop (clés de PhotoCraft)
enum class DataPoint : uint8_t {
    Label, DateTime, Document, Source, Scale, ScaleUnits, ScaleFactor, Count, Area, Perimeter, Circularity, Height, Width, GrayMin,
    GrayMax, GrayMean, GrayMedian, IntegratedDensity, Histogram, Length, Angle,
};
constexpr int kDataPointCount = 21;
const char* dataPointKey(DataPoint p);        // « area »… (clé de PhotoCraft)
std::string dataPointName(DataPoint p);       // titre de colonne de Photoshop, traduit

enum class MeasureSource : uint8_t { Selection, Ruler, Count };
// Points de données que propose une source : les communs, puis ceux de la source
std::vector<DataPoint> availableDataPoints(MeasureSource s);

// Ligne de la règle, en pixels du document ; protractor : la seconde branche du rapporteur
struct RulerPoint {
    double x = 0, y = 0;
};
struct RulerLine {
    RulerPoint start, end;
    std::optional<RulerPoint> protractor;
};
// Angle de la règle comme dans la barre d'options : depuis l'horizontale, sens antihoraire (-180 … 180) ; avec le
// rapporteur, l'angle entre les deux branches (0 … 180)
double rulerAngle(const RulerLine& r);

using MeasureValue = std::variant<double, std::string, std::vector<std::vector<uint64_t>>>;
struct LogRow {
    uint64_t id = 0;
    std::map<DataPoint, MeasureValue> values;
};

// Journal des mesures : partagé par tous les documents, comme dans Photoshop (hors de l'historique)
struct MeasurementLog {
    std::vector<LogRow> rows;
    uint64_t nextRow = 0;
    int nextMeasurement = 0; // compteurs propres à chaque source : « Mesure N », « Règle N », « Comptage N » (PhotoCraft #16648)
    int nextRuler = 0;
    int nextCount = 0;
    std::array<bool, kDataPointCount> dataPoints = [] {
        std::array<bool, kDataPointCount> a{};
        a.fill(true);
        return a;
    }();
    bool enabled(DataPoint p) const { return dataPoints[static_cast<size_t>(p)]; }

    // Image › Analyse › Enregistrer les mesures. source vide : la sélection s'il y en a une, sinon la règle, sinon le
    // comptage ; rien d'autre ne se mesure tout seul. source Sélection sans sélection : tout le document. Renvoie un message d'erreur (rien n'est enregistré) ou une chaîne vide.
    std::string record(const Document& doc, const std::string& documentName, const std::string& dateTime,
                       const std::optional<RulerLine>& ruler, std::optional<MeasureSource> source = {});
    // Une colonne par point de données choisi, même vide, et celles qu'a une ligne, dans l'ordre de Photoshop ; aucune sans ligne
    // (PhotoCraft #30793)
    std::vector<DataPoint> columns() const;
    void remove(const std::vector<uint64_t>& ids);
    // Les lignes choisies (toutes si ids est vide), avec titres et protection contre les formules de tableur.
    std::string csv(const std::vector<uint64_t>& ids = {}) const;
    std::string tsv(const std::vector<uint64_t>& ids = {}) const;
};

std::string formatMeasure(const MeasureValue& v); // nombre à 4 décimales au plus (point décimal), texte, histogramme

// Image › Analyse › Placer le marqueur d'échelle : longueur « ronde » (1, 2 ou 5 × 10ⁿ) proche du cinquième de la
// largeur, en unités logiques
double niceScaleLength(const Document& doc);
// Rectangle de la barre (en bas à gauche, avec une marge) ; fontPx : taille du texte en pixels. Rien si la barre
// ne tient pas (moins d'un pixel, plus large que l'image, image de moins de 8 pixels de haut)
std::optional<Rect> scaleBarRect(const Document& doc, double length, double fontPx, bool showText, bool textTop);
// Ligne de base du texte, au-dessus ou au-dessous de la barre ; elle reste sur l'image quand la place manque
double scaleTextBaseline(const Document& doc, const Rect& bar, double fontPx, bool textTop);

} // namespace img
