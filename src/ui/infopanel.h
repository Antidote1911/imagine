// Panneau Infos, comme celui de Photoshop : couleur sous le pointeur (RVB et CMJN), position, taille de la
// sélection ou du cadre de recadrage, taille du document et points de l'outil Échantillonnage de couleur.
#pragma once

#include "core/readout.h"

#include <QColor>
#include <QPointF>
#include <QWidget>

#include <array>

#include <optional>
#include <vector>

class QGridLayout;
class QLabel;
class QMenu;

class InfoPanel : public QWidget {
    Q_OBJECT
public:
    explicit InfoPanel(QWidget* parent = nullptr);

    struct Sample {
        std::optional<img::Readout> color; // vide : hors de l'image
        std::optional<QPointF> position;
        std::optional<std::pair<bool, double>> guide{}; // un repère que l'on tire (vertical, position) : seul son axe se lit (PhotoCraft #5728)
        std::optional<int> entry; // Couleurs indexées : l'entrée de la table des couleurs
        bool quickMask = false;    // mode Masque : la première lecture n'a que le masque, mask (de 0 à 1 ; vide : hors de l'image)
        std::optional<float> mask{};
    };
    // Pointeur : couleur lue et position dans le document (vides hors de l'image)
    void setPointer(const Sample& s);
    void setQuickMask(bool on); // mode Masque ouvert ou fermé, sans attendre le pointeur
    void showColorHint(bool visible);
    void setToolHint(const QString& text);
    void setStatusRows(bool sizes, bool profile, const QStringList& extra);
    void setAreaSize(std::optional<QSizeF> size); // L et H de la sélection ou du cadre, en pixels du document
    // Mesure de l'outil Règle (PhotoCraft #11991) : angle et distance (un rapporteur : angle et les deux distances),
    // et le point et la taille que X/Y et L/H montrent à la place du pointeur et de la sélection. Pixels du document
    struct Measure {
        double angle = 0;
        std::vector<double> lengths;      // une, ou deux pour un rapporteur
        std::optional<QPointF> point;     // début de la règle, ou bout du second bras d'un rapporteur ; rien : le pointeur garde X et Y
        std::optional<QSizeF> size;       // fin moins début (signée, y vers le bas) ; pas pour un rapporteur
    };
    void setMeasure(const std::optional<Measure>& m);
    // Unité des positions et des tailles (celle des règles), pour un document de cette taille et cette résolution
    void setUnit(int unit, QSizeF document, double dpi, QPointF zero = {}); // zero : le point zéro des règles, d'où partent X et Y
    // Taille du document aplati et avec ses calques, en octets ; vide sans document
    void setDocumentSizes(std::optional<std::pair<qint64, qint64>> sizes);
    // Mode d'affichage d'une lecture (menu de Photoshop) : couleurs réelles (celles du mode du document), d'épreuve (pas d'épreuve :
    // les réelles), niveaux de gris, RVB, Web (hexadécimal), TSL, CMJN, Lab, total d'encre, opacité
    enum Readout { Actual, Proof, Gray, Rgb, Web, Hsb, Cmyk, Lab, TotalInk, Opacity, ReadoutCount };
    // Un point d'échantillonnage a son mode, ceux d'au-dessus et TSI, et son échelle, rangés dans un entier (img::Document::
    // samplers ; PhotoCraft #11735)
    enum SamplerReadout { Hsl = ReadoutCount, SamplerReadoutCount };
    static const std::vector<int>& samplerReadouts(); // les modes, dans l'ordre des menus
    static bool samplerMenuBreak(int mode);           // un séparateur suit ce mode
    static std::vector<std::pair<QString, QString>> samplerReadout(const std::optional<img::Readout>& c, int choice);
    static QString readoutName(int mode);
    // Échelle des valeurs (bas du même menu de Photoshop) : 8 bits, 16 bits (0 à 32768), 32 bits (0 à 1)
    enum Depth { Bits8, Bits16, Bits32, DepthCount };
    static QString depthName(int depth);
    void setDepth(int depth); // gardée dans les réglages
    int depth() const { return depth_; }
    // Noms et valeurs d'une couleur dans un mode (« R : », « 255 »…) ; « ! » après les encres d'une couleur non
    // imprimable. Un document 32 bits montre sa lumière linéaire à l'échelle 32 bits.
    static std::vector<std::pair<QString, QString>> readout(const std::optional<img::Readout>& c, int mode, int depth = Bits8);
    static std::vector<std::pair<QString, QString>> readout(const QColor& c, int mode);
    // Profil et profondeur du document : « sRVB … (RVB/8 bits) » ; vide sans document
    void setDocumentColor(const img::DocumentColor* color);
    // Mode des deux lectures du haut (0, 1), comme le menu de leur pipette
    void setReadoutMode(int k, int mode);
    int readoutMode(int k) const { return modes_[k == 0 ? 0 : 1]; }
    // Points d'échantillonnage : couleur lue et mode de chacun
    void setSamplers(const std::vector<std::optional<img::Readout>>& colors, const std::vector<int>& modes = {});

signals:
    void rulerUnitsRequested(QPoint global);
    void samplerModeChanged(int index, int mode); // menu de « #n » : son mode et son échelle
    void samplerDeleteRequested(int index);

public:

    // Lecture des valeurs, pour les tests : « R : 255 », etc.
    QString text() const;

    // Encres d'une couleur RVB par le profil CMJN de travail, en pourcentages
    static std::array<int, 4> cmyk(const QColor& c);
    static QString megabytes(qint64 bytes);

private:
    QLabel* cell(QGridLayout* g, int row, int col, const QString& name);

    void fillReadouts();
    QString lengthText(double px, double extent) const;
    QString positionText(double px, bool across) const;

    int unit_ = 0;
    QPointF zero_;
    QSizeF document_{1, 1};
    double dpi_ = 72;
    QLabel *x_, *yPos_, *w_, *h_, *doc_, *color_, *status_, *colorHint_, *toolHint_;
    QWidget* hintRule_ = nullptr;
    QWidget* measure_ = nullptr;
    QLabel *angle_ = nullptr, *length1_ = nullptr, *length2_ = nullptr, *length2Name_ = nullptr, *length1Name_ = nullptr;
    std::optional<Measure> measured_;
    QGridLayout* readouts_[2] = {};
    int modes_[2] = {0, 6};
    int depth_ = Bits8;
    void addDepths(QMenu& menu);
    void openSamplerMenu(int index, int choice, QPoint global);
    std::optional<img::Readout> pointer_;
    std::optional<int> entry_;
    bool quickMask_ = false;
    std::optional<float> mask_;
    bool indexed_ = false; // une ligne « Idx » sous la première lecture
    QWidget* samplers_;
public:
    int samplerChoice_ = -1; // pour les tests : l'entrée du menu de « #n » à lancer (sans les séparateurs)
private:
    QGridLayout* samplerGrid_;
};
