// Texte dynamique, disposition Bloc (PhotoCraft #16203) : le choix des lignes et leurs échelles, sans polices. L'interface
// mesure les mots et compose les lignes (ui/textrender.cpp). « Le long » des lignes : x ; en travers : y. Un texte vertical
// se calcule de même, ses colonnes couchées.
#pragma once

#include "textlayer.h"

#include <vector>

namespace img::block {

constexpr double kMinSize = 0.1, kMaxSize = 1296; // corps, en points
constexpr size_t kMaxText = 32 * 1024, kMaxLines = 1024;

// Ce qu'une ligne prend en travers : du haut des lettres à la ligne de base ; de là au début de l'intervalle suivant (0 à
// l'horizontale, la demi-colonne à la verticale) ; au bas de l'encre ; la hauteur dont l'interligne est une part
struct Extent {
    double top = 0, below = 0, bottom = 0, height = 0;
    Extent max(const Extent& o) const;
    Extent scaled(double s) const { return {top * s, below * s, bottom * s, height * s}; }
};

struct Frame {
    double x = 0, y = 0, width = 0, height = 0;
};

struct Word {
    int start = 0;
    double lead = 0, width = 0; // espaces d'avant, et le mot
    Extent extent;
    double size = kMinSize; // plus grand corps
};

// Texte entre deux fins de paragraphe ou retours forcés
struct Segment {
    int start = 0, end = 0;
    std::vector<Word> words;
    size_t paragraph = 0;
    bool first = false; // commence son paragraphe
    Extent empty;       // l'étendue de sa ligne sans mot
};

// Les mots [first, end[ d'un segment, sur une ligne
struct Row {
    size_t segment = 0, first = 0, end = 0;
    bool operator==(const Row&) const = default;
};

struct Paragraph {
    ParaStyle style;
    bool rtl = false;
};

struct Text {
    DynamicText dynamic;
    bool vertical = false;
    std::vector<Segment> segments;
    std::vector<Paragraph> paragraphs;

    const Paragraph& paragraph(const Row& r) const { return paragraphs[segments[r.segment].paragraph]; }
    bool startsParagraph(const Row& r) const { return segments[r.segment].first && r.first == 0; }
    std::pair<int, int> range(const Row& r) const; // les espaces de la coupure restent au bout de la ligne
    double width(const Row& r, double spacing) const;
    Extent extent(const Row& r) const;
    // Début et largeur permise de la ligne : le cadre moins les retraits
    std::pair<double, double> span(const Row& r, const Frame& frame) const;
    double size(const Row& r) const; // plus grand corps de la ligne
    // Échelle à laquelle une ligne large de natural remplit sa place ; 1 sans mot
    double scale(const Row& r, double natural, const Frame& frame) const;
    // Lignes de base sous le haut du cadre, et bas du bloc ; spacing : échelle de l'espace entre paragraphes
    std::pair<std::vector<double>, double> stack(const std::vector<Row>& rows, const std::vector<Extent>& extents, double spacing) const;
    // Échelle commune pour que le bloc tienne dans le cadre, 1 au plus
    double shrink(const std::vector<Row>& rows, const std::vector<Extent>& extents, const Frame& frame) const;
    // Parmi les coupures essayées, le bloc le plus haut que le cadre contient
    std::vector<Row> chooseRows(const Frame& frame) const;

private:
    std::vector<Row> breaks(double width) const;
};

} // namespace img::block
