// Panneau Infos, comme celui de Photoshop : couleur sous le pointeur (RVB et CMJN), position, taille de la
// sélection, taille du document, et les points de l'outil Échantillonnage de couleur.
#pragma once

#include <QColor>
#include <QPointF>
#include <QWidget>

#include <array>

#include <optional>
#include <vector>

class QGridLayout;
class QLabel;

class InfoPanel : public QWidget {
    Q_OBJECT
public:
    explicit InfoPanel(QWidget* parent = nullptr);

    struct Sample {
        std::optional<QColor> color; // vide : hors de l'image
        std::optional<QPointF> position;
    };
    // Pointeur : couleur lue et position dans le document (vides hors de l'image)
    void setPointer(const Sample& s);
    void setSelectionSize(std::optional<QSizeF> size);
    // Taille du document aplati et avec ses calques, en octets ; vide sans document
    void setDocumentSizes(std::optional<std::pair<qint64, qint64>> sizes);
    // Mode d'affichage d'une lecture (menu de Photoshop) : couleurs réelles (RVB ici), d'épreuve (pas d'épreuve :
    // les réelles), niveaux de gris, RVB, Web (hexadécimal), TSL, CMJN, Lab, total d'encre, opacité
    enum Readout { Actual, Proof, Gray, Rgb, Web, Hsb, Cmyk, Lab, TotalInk, Opacity, ReadoutCount };
    static QString readoutName(int mode);
    // Noms et valeurs d'une couleur dans un mode (« R : », « 255 »…)
    static std::vector<std::pair<QString, QString>> readout(const std::optional<QColor>& c, int mode);
    // Mode des deux lectures du haut (0, 1), comme le menu de leur pipette
    void setReadoutMode(int k, int mode);
    int readoutMode(int k) const { return modes_[k == 0 ? 0 : 1]; }
    // Points d'échantillonnage : couleur lue et mode de chacun
    void setSamplers(const std::vector<std::optional<QColor>>& colors, const std::vector<int>& modes = {});

signals:
    void samplerModeChanged(int index, int mode); // menu du clic droit sur « #n »
    void samplerDeleteRequested(int index);

public:

    // Lecture des valeurs, pour les tests : « R : 255 », etc.
    QString text() const;

    // Conversion RVB vers CMJN du panneau, en pourcentages
    static std::array<int, 4> cmyk(const QColor& c);
    static QString megabytes(qint64 bytes);

private:
    QLabel* cell(QGridLayout* g, int row, int col, const QString& name);

    void fillReadouts();

    QLabel *x_, *yPos_, *w_, *h_, *doc_;
    QGridLayout* readouts_[2] = {};
    int modes_[2] = {0, 6};
    std::optional<QColor> pointer_;
    QWidget* samplers_;
public:
    int samplerChoice_ = -1; // pour les tests : l'entrée du menu de « #n » à lancer (sans les séparateurs)
private:
    QGridLayout* samplerGrid_;
};
