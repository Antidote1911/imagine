// Calques de texte (outils Texte) : le texte et son style, sans le rendu. Le rendu des caractères se fait dans
// l'interface (Qt) ; ses pixels sont gardés dans le calque, qui se fusionne comme un calque de pixels. Comme dans
// Photoshop et PhotoCraft (crates/doc/src/text.rs), un calque de texte garde son texte modifiable : la
// transformation et les changements de géométrie modifient sa matrice, puis l'interface le redessine.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace img {

struct TextContent {
    enum class Align : uint8_t { Left, Center, Right };
    // Lissage de Photoshop : Sans, Nette, Plus nette, Forte, Lissée
    enum class AntiAlias : uint8_t { None, Sharp, Crisp, Strong, Smooth, WindowsLcd, Windows }; // ordre du menu Texte › Lissage

    std::string text;   // UTF-8 ; « \n » sépare les paragraphes
    std::string family; // famille de police ; vide : celle par défaut
    std::string style;  // style de la police (« Regular », « Bold »…), tel que l'affiche la liste des styles
    float size = 12;    // en points, soit des pixels à 72 ppp
    std::array<float, 3> color{0, 0, 0};
    Align align = Align::Left;
    AntiAlias antialias = AntiAlias::Sharp;
    bool vertical = false;
    // Texte de paragraphe : un cadre de boxW × boxH (espace du texte, origine en haut à gauche), les lignes y
    // reviennent à la ligne ; texte de point : l'origine est le début de la ligne de base de la première ligne
    bool box = false;
    double boxW = 0, boxH = 0;
    // Espace du texte → document : x' = m[0]·x + m[2]·y + m[4], y' = m[1]·x + m[3]·y + m[5]
    std::array<double, 6> m{1, 0, 0, 1, 0, 0};

    // Panneau Caractère, pour tout le calque
    enum class Kerning : uint8_t { Metrics, Optical, Zero }; // Métrique, Optique, 0
    float leading = 0;         // interlignage en points ; 0 : (Auto), 120 % du corps
    int tracking = 0;          // approche, en millièmes de cadratin
    Kerning kerning = Kerning::Metrics;
    float hscale = 100, vscale = 100; // échelles horizontale et verticale, en %
    float baselineShift = 0;   // décalage vertical de la ligne de base, en points (vers le haut)
    enum Style : uint8_t { FauxBold = 1, FauxItalic = 2, AllCaps = 4, SmallCaps = 8, Superscript = 16, Subscript = 32, Underline = 64,
                           Strikethrough = 128 };
    uint8_t styles = 0; // boutons du panneau Caractère (Faux gras… Barré)

    // Fonctions OpenType (menu Texte › OpenType et boutons du panneau Caractère). Ligatures standard actives par défaut,
    // comme dans Photoshop ; une fonction éteinte reste au choix de la police (sauf les ligatures standard, coupées).
    enum OpenType : uint32_t {
        Liga = 1, Calt = 2, Dlig = 4, Swsh = 8, Onum = 16, Salt = 32, Titl = 64, Ornm = 128, Ordn = 256, Frac = 512, Lnum = 1024, Pnum = 2048, Tnum = 4096,
    };
    uint32_t openType = Liga;
    uint32_t stylisticSets = 0; // bit n-1 : jeu stylistique n (ss01…ss20)
    bool hasFeature(OpenType f) const { return openType & f; }

    // Texte › Déformer le texte : style (numéro de WarpStyle de warp.h ; 0 : aucun), orientation, inflexion et
    // distorsions en pourcentages (-100 … 100). La déformation s'applique aux contours des caractères, sur la boîte
    // des lignes du texte (règle de PhotoCraft)
    uint8_t warpStyle = 0;
    bool warpVertical = false;
    float warpBend = 50, warpHDistort = 0, warpVDistort = 0;
    bool warped() const { return warpStyle >= 2 && warpStyle <= 16; }

    // Panneau Paragraphe, pour tout le calque. Justification (texte de paragraphe) : les lignes remplissent la largeur
    // du cadre, la dernière alignée à gauche, au centre, à droite, ou justifiée aussi (Tout justifier)
    enum class Justify : uint8_t { None, LastLeft, LastCenter, LastRight, All };
    Justify justify = Justify::None;
    float indentLeft = 0, indentRight = 0, indentFirst = 0; // retraits en points
    float spaceBefore = 0, spaceAfter = 0;                  // espace avant et après un paragraphe, en points
    bool hyphenate = false;                                 // Césure
    // Panneaux Styles de caractères et de paragraphes : le nom des styles du calque (vide : Aucun ; style de
    // paragraphe de base)
    std::string charStyle, paraStyle;
    bool has(Style s) const { return styles & s; }
    // Réglages de caractère (police, corps, couleur, lissage et ceux du panneau Caractère) repris de o
    void takeCharacter(const TextContent& o)
    {
        family = o.family;
        style = o.style;
        size = o.size;
        color = o.color;
        antialias = o.antialias;
        leading = o.leading;
        tracking = o.tracking;
        kerning = o.kerning;
        hscale = o.hscale;
        vscale = o.vscale;
        baselineShift = o.baselineShift;
        styles = o.styles;
        openType = o.openType;
        stylisticSets = o.stylisticSets;
    }
    // Réglages du panneau Paragraphe (alignement compris) repris de o
    void takeParagraph(const TextContent& o)
    {
        align = o.align;
        justify = o.justify;
        indentLeft = o.indentLeft;
        indentRight = o.indentRight;
        indentFirst = o.indentFirst;
        spaceBefore = o.spaceBefore;
        spaceAfter = o.spaceAfter;
        hyphenate = o.hyphenate;
    }

    bool operator==(const TextContent&) const = default;
    // Nom du calque d'après le texte (sa première ligne, raccourcie), comme dans Photoshop
    std::string layerName() const;
    // La transformation a ensuite celle de b (b appliquée après)
    void transform(const std::array<double, 6>& b);
    std::pair<double, double> map(double x, double y) const { return {m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5]}; }
    std::optional<std::pair<double, double>> unmap(double x, double y) const;
};

std::vector<uint8_t> encodeText(const TextContent& t);
std::optional<TextContent> decodeText(const uint8_t* data, size_t size);

} // namespace img
