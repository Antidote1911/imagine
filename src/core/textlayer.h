// Calques de texte (outils Texte) : le texte et son style, sans le rendu. Le rendu des caractères se fait dans
// l'interface (Qt) ; ses pixels sont gardés dans le calque, qui se fusionne comme un calque de pixels. Comme dans
// Photoshop et PhotoCraft (crates/doc/src/text.rs), un calque de texte garde son texte modifiable : la
// transformation et les changements de géométrie modifient sa matrice, puis l'interface le redessine.
#pragma once

#include "path.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace img {

// Points par pixel du document : le modèle garde les longueurs du texte en pixels, l'interface les montre et les lit en points
// (comme PhotoCraft et Photoshop, 24 pt font 100 px à 300 ppp)
inline double pointsPerPixel(double resolution) { return resolution > 0 ? 72 / std::max(1., resolution) : 1; }

// Coordonnée d'un axe de police variable (« wght », « wdth », « opsz »…) choisie pour des caractères
struct FontVariation {
    std::string axis;
    float value = 0;
    bool operator==(const FontVariation&) const = default;
};

// Glyphe choisi à la place de celui d'un caractère : la fonction OpenType qui le donne (« aalt », « salt », « ss01 » à « ss20 ») et son
// rang parmi ceux de cette fonction, depuis 1
struct GlyphAlternate {
    std::string tag;
    int value = 1;
    bool operator==(const GlyphAlternate&) const = default;
};

// Style de caractère : les réglages du panneau Caractère, pour une plage du texte
struct CharStyle {
    std::string family; // famille de police ; vide : celle par défaut
    std::string style;  // style de la police (« Regular », « Bold »…), tel que l'affiche la liste des styles
    float size = 12;    // en points, soit des pixels à 72 ppp
    std::array<float, 3> color{0, 0, 0};
    // Encres (0 à 1) de cette couleur, telles que le PSD ou une conversion en CMJN les donne : un document CMJN peint
    // celles-là (PhotoCraft garde la couleur dans son modèle). Elles ne valent que pour rgb : une autre couleur les efface
    struct Inks {
        std::array<float, 3> rgb;
        std::array<float, 4> cmyk;
        bool operator==(const Inks&) const = default;
    };
    std::optional<Inks> inks;
    const std::array<float, 4>* exactInks() const { return inks && inks->rgb == color ? &inks->cmyk : nullptr; }
    void setInks(const std::array<float, 4>& cmyk) { inks = Inks{color, cmyk}; }
    enum class Kerning : uint8_t { Metrics, Optical, Zero }; // Métrique, Optique, 0 (ou la valeur kern)
    float leading = 0;         // interlignage en points ; 0 : (Auto), 120 % du corps
    int tracking = 0;          // approche, en millièmes de cadratin
    float tsume = 0;           // part (0 à 1) du blanc de chaque côté d'un caractère qui lui est retirée (PhotoCraft #32330)
    double tsumeShare() const { return tsume > 0 ? std::min(tsume, 1.f) : 0; }
    Kerning kerning = Kerning::Metrics;
    int kern = 0;              // crénage manuel avant le caractère suivant, en millièmes de cadratin
    float hscale = 100, vscale = 100; // échelles horizontale et verticale, en %
    float baselineShift = 0;   // décalage vertical de la ligne de base, en points (vers le haut)
    enum Style : uint8_t { FauxBold = 1, FauxItalic = 2, AllCaps = 4, SmallCaps = 8, Superscript = 16, Subscript = 32, Underline = 64,
                           Strikethrough = 128 };
    uint8_t styles = 0; // boutons du panneau Caractère (Faux gras… Barré)

    // Fonctions OpenType (menu Texte › OpenType et boutons du panneau Caractère). Ligatures standard et variantes contextuelles
    // actives par défaut ; une fonction éteinte reste au choix de la police (sauf ces deux-là, coupées).
    enum OpenType : uint32_t {
        Liga = 1, Calt = 2, Dlig = 4, Swsh = 8, Onum = 16, Salt = 32, Titl = 64, Ornm = 128, Ordn = 256, Frac = 512, Lnum = 1024, Pnum = 2048, Tnum = 4096,
        // Pas une fonction OpenType : en texte vertical, les caractères romains tournés le long de la colonne (menu du
        // panneau Caractère, Alignement vertical standard des caractères romains ; PhotoCraft #16375). Rangé ici pour
        // suivre les mêmes chemins (plages, styles, presse-papiers) ; une version antérieure l'ignore.
        RotateRoman = 8192,
        Jalt = 16384, // Variantes de justification (PhotoCraft #18313)
        // Texte en japonais seulement (PhotoCraft #18310, #18312) : Kana (hkna), Italiques romains (ital) et une des trois
        // formes japonaises (jp78, expt, trad)
        Hkna = 1u << 15, Ital = 1u << 16, Jp78 = 1u << 17, Expt = 1u << 18, Trad = 1u << 19,
        JapaneseForms = Jp78 | Expt | Trad,
    };
    // Les variantes contextuelles sont allumées au départ, comme les ligatures standard : la mise en forme les applique d'elle-même, et
    // seul leur arrêt s'enregistre (PhotoCraft #32338)
    uint32_t openType = Liga | Calt;
    uint32_t stylisticSets = 0; // bit n-1 : jeu stylistique n (ss01…ss20)
    // Variante posée depuis le panneau Glyphes ou les variantes de la sélection. Elle remplace Variantes stylistiques et les jeux
    // stylistiques pour ces caractères ; en changer un la retire, et le texte tapé à sa suite ne la reprend pas
    std::optional<GlyphAlternate> alternate;
    std::string charStyle;      // style du panneau Styles de caractères (vide : Aucun)
    std::string language;       // langue (étiquette BCP 47 : « fr », « en-US », « ja »…) ; vide : non choisie
    // Chiffres (panneau Caractère, PhotoCraft #10996, #6685) : ceux avec lesquels 0 à 9 sont dessinés ; le texte garde les
    // chiffres tapés. Contextuels : ceux de l'écriture indienne de la dernière lettre d'avant dans le paragraphe
    enum class Digits : uint8_t { AsTyped, Western, Contextual, Devanagari, Bengali, Gurmukhi, Gujarati, Odia, Tamil, Telugu, Kannada, Malayalam,
                                  ArabicIndic, Persian };
    Digits digits = Digits::AsTyped;
    // Axes choisis d'une police variable, par étiquettes croissantes ; un axe absent garde la valeur du style de police
    std::vector<FontVariation> variations;
    std::optional<float> axis(std::string_view tag) const;
    void setAxis(std::string_view tag, std::optional<float> value); // sans valeur : retiré

    bool has(Style s) const { return styles & s; }
    bool hasFeature(OpenType f) const { return openType & f; }
    // Tel que les panneaux le montrent : corps et interligne à l'échelle du calque (TextContent::shownScale), longueurs en points
    CharStyle shown(double scale, double points) const;
    bool japanese() const; // langue japonaise (« ja », « ja-JP »…)
    bool operator==(const CharStyle&) const = default;
};

// Des réglages de caractère à poser sur une plage : seuls les champs choisis changent, les autres gardent leur valeur
// propre à chaque caractère
struct CharPatch {
    enum Field : uint32_t { Family = 1, FontStyle = 2, Size = 4, Color = 8, Leading = 16, Tracking = 32, Kern = 64, HScale = 128, VScale = 256, Shift = 512, Sheet = 1024, Language = 2048,
                           Digits = 4096, Alternate = 8192, Tsume = 16384 };
    uint32_t fields = 0;
    uint8_t styles = 0;         // bits de CharStyle::styles à prendre dans value
    uint32_t openType = 0, stylisticSets = 0;
    std::vector<std::string> axes{}; // axes de CharStyle::variations à prendre dans value (absent de value : retiré)
    bool everyAxis = false;        // tous, à la place de ceux du caractère
    CharStyle value{};
    bool empty() const { return !fields && !styles && !openType && !stylisticSets && axes.empty() && !everyAxis; }
    void addAxis(std::string_view tag);
    // value donne les tailles montrées (CharStyle::shown)
    void apply(CharStyle& to, double scale = 1, double points = 1) const;
    // Tous les réglages de value
    static CharPatch all(const CharStyle& value);
    // Ce qui diffère de before à after
    static CharPatch between(const CharStyle& before, const CharStyle& after);
    void add(const CharPatch& o);
    void remove(const CharPatch& o); // les champs de o n'en font plus partie ; leur valeur revient à celle d'un style neuf
    bool operator==(const CharPatch&) const = default;
};

// Un style de caractère différent à partir de l'octet start du texte
struct CharRun {
    size_t start = 0;
    CharStyle style;
    bool operator==(const CharRun&) const = default;
};

// Réglages du panneau Paragraphe, pour un paragraphe
struct ParaStyle {
    enum class Align : uint8_t { Left, Center, Right };
    Align align = Align::Left;
    // Justification (texte de paragraphe) : les lignes remplissent la largeur du cadre, la dernière alignée à gauche, au
    // centre, à droite, ou justifiée aussi (Tout justifier)
    enum class Justify : uint8_t { None, LastLeft, LastCenter, LastRight, All };
    Justify justify = Justify::None;
    float indentLeft = 0, indentRight = 0, indentFirst = 0; // retraits, dans l'espace du texte
    float spaceBefore = 0, spaceAfter = 0;                  // espace avant et après un paragraphe, de même
    bool hyphenate = false;                                 // Césure
    // Ce que la césure a le droit de couper (PhotoCraft #29151), avec les réglages de départ de Photoshop
    struct Hyphenation {
        int wordSize = 6;                  // un mot se coupe s'il a plus de lettres
        int afterFirst = 2, beforeLast = 2; // lettres gardées au début et à la fin du mot
        int limit = 0;                     // lignes de suite finies par un trait d'union ; 0 : sans limite
        float zone = 36;                   // place laissée en fin de ligne, dans l'espace du texte, sous laquelle le mot descend entier ; pas en justifié
        bool capitalized = true;           // les mots à majuscule aussi
        static constexpr int kMost = 1000; // lu dans un fichier
        bool operator==(const Hyphenation&) const = default;
    };
    Hyphenation hyphenation;
    enum class Direction : uint8_t { Auto, Ltr, Rtl };      // sens ; Auto : celui de la première lettre
    Direction direction = Direction::Auto;
    // Interlignage automatique (boîte Justification) : pourcentage du corps, de 0 à 500 (PhotoCraft #29165)
    static constexpr float kAutoLeading = 120, kMaxAutoLeading = 500;
    float autoLeading = kAutoLeading;
    // Interlignage d'un caractère de ce paragraphe : le sien, ou l'automatique
    double leadingOf(const CharStyle& c) const { return c.leading > 0 ? c.leading : autoLeading / 100.0 * c.size; }
    // Départ d'un pas d'interlignage (Alt + flèches) : un automatique nul repart de 120 %
    double leadingStepBase(const CharStyle& c) const { return c.leading > 0 ? c.leading : (autoLeading > 0 ? autoLeading : kAutoLeading) / 100.0 * c.size; }
    // Espacements de la boîte Justification (PhotoCraft #29156), en fractions : le moins, l'idéal, le plus. Mots : de l'espace de
    // la police ; lettres : de cette espace aussi, ajoutée après chaque caractère ; glyphes : de leur largeur. Les lignes prennent
    // l'idéal ; une ligne justifiée se serre jusqu'au moins pour un mot de plus et s'étire jusqu'au plus : les mots, les lettres, puis
    // la largeur des glyphes (PhotoCraft #29162)
    struct Spacing {
        struct Range {
            float least = 0, ideal = 0, most = 0;
            bool operator==(const Range&) const = default;
        };
        Range word{0.8f, 1, 1.33f}, letter{}, glyph{1, 1, 1};
        static constexpr std::array<float, 2> kWord{0, 10}, kLetter{-1, 5}, kGlyph{0.5f, 2}; // bornes
        // L'idéal, dans ses bornes quoi que dise un fichier
        float wordShare() const { return std::clamp(word.ideal, kWord[0], kWord[1]); }
        float letterShare() const { return std::clamp(letter.ideal, kLetter[0], kLetter[1]); }
        float glyphScale() const { return std::clamp(glyph.ideal, kGlyph[0], kGlyph[1]); }
        bool plain() const { return wordShare() == 1 && letterShare() == 0 && glyphScale() == 1; } // ne change rien aux lignes
        bool operator==(const Spacing&) const = default;
    };
    Spacing spacing;
    // Ponctuation marginale romaine : dans un cadre, le signe qui commence ou finit une ligne sort de son bord (PhotoCraft #31472)
    bool hangingPunctuation = false;
    std::string paraStyle; // style du panneau Styles de paragraphes (vide : celui de base)
    // Alignement de la dernière ligne d'un paragraphe
    Align lastAlign() const { return justify == Justify::None ? align : justify == Justify::LastCenter ? Align::Center : justify == Justify::LastRight ? Align::Right : Align::Left; }
    ParaStyle scaled(double k) const; // retraits et espaces ; la zone de césure se compte en pixels, quelle que soit la résolution
    bool operator==(const ParaStyle&) const = default;
};

// Des réglages à poser sur des paragraphes : seuls les champs choisis changent
struct ParaPatch {
    enum Field : uint32_t { Alignment = 1, IndentLeft = 2, IndentRight = 4, IndentFirst = 8, SpaceBefore = 16, SpaceAfter = 32, Hyphenate = 64, Direction = 128, Sheet = 256, AutoLeading = 512, Spacings = 2048, Hanging = 4096,
        // Chaque limite de la césure a le sien (PhotoCraft #29152) ; un fichier antérieur n'en a qu'un pour toutes
        HyphenWordSize = 8192, HyphenAfterFirst = 16384, HyphenBeforeLast = 32768, HyphenLimit = 65536, HyphenZone = 131072, HyphenCapitalized = 262144,
        HyphenLimits = HyphenWordSize | HyphenAfterFirst | HyphenBeforeLast | HyphenLimit | HyphenZone | HyphenCapitalized, OldHyphenLimits = 1024 };
    static constexpr uint32_t kSettings = (2u * HyphenCapitalized - 1) & ~uint32_t{Sheet | OldHyphenLimits}; // tous, sauf le nom du style
    static uint32_t stored(uint32_t fields) { return (fields & HyphenLimits) == HyphenLimits ? fields | OldHyphenLimits : fields; } // dans un fichier
    static uint32_t read(uint32_t fields) { return (fields & OldHyphenLimits ? fields | HyphenLimits : fields) & kSettings; }
    uint32_t fields = 0;
    ParaStyle value;
    void apply(ParaStyle& to, double points = 1) const; // points : ceux d'un pixel, value donnant les longueurs en points
    static ParaPatch between(const ParaStyle& before, const ParaStyle& after); // ce qui diffère
    static ParaPatch all(const ParaStyle& value); // tous, sauf le nom du style
    void add(const ParaPatch& o);
    void remove(uint32_t gone); // de même
    bool operator==(const ParaPatch&) const = default;
};

// Texte sur un tracé ou dans une forme fermée (textpath.h). Le tracé est dans l'espace du texte : la matrice du calque
// le transforme avec ses caractères
struct TextShape {
    bool area = false;        // dans la forme ; sinon sur le tracé (son premier sous-tracé)
    Path path;
    double start = 0;         // sur un tracé : départ, en longueur depuis son premier point
    std::optional<double> end; // fin de la place du texte ; sans elle, le texte s'aligne autour du départ
    bool flip = false;        // de l'autre côté : le tracé est parcouru à rebours
    // Sur un tracé fermé, les lignes après la première suivent la moitié opposée au départ, à rebours et à l'endroit
    // (PhotoCraft lower_half, #19136). Sans effet sur un tracé ouvert, un texte vertical ou une seule ligne
    bool lowerHalf = false;
    bool operator==(const TextShape&) const = default;
};

// Texte dynamique (PhotoCraft #16203) : réglages tels que le PSD les garde, en fractions (1 = 100 %). Seule la disposition
// Bloc est composée ici (textblock.h) ; Cercle, Arche et Arc gardent les pixels de leur fichier jusqu'à une modification,
// puis se dessinent comme un texte ordinaire
struct DynamicText {
    enum class Layout : uint8_t { Block, Circle, Arch, Bow };
    enum class Position : uint8_t { Above, Centered, Below }; // du texte contre son cercle
    Layout layout = Layout::Block;
    double wordSpacing = 1, lineSpacing = 0.25; // Bloc
    Position position = Position::Above;
    bool reverse = false; // sens inverse des aiguilles d'une montre
    static constexpr double kMaxWord = 3, kMaxLine = 2;
    static DynamicText of(Layout layout) { return {.layout = layout, .position = layout == Layout::Bow ? Position::Below : Position::Above}; }
    // Avec les seuls réglages de sa disposition, dans leurs bornes
    DynamicText normalized() const;
    bool operator==(const DynamicText&) const = default;
};

// Les styles hérités sont ceux du premier caractère et du premier paragraphe ; runs et paras donnent ceux qui suivent
struct TextContent : CharStyle, ParaStyle {
    // Lissage de Photoshop : Sans, Nette, Plus nette, Forte, Lissée
    enum class AntiAlias : uint8_t { None, Sharp, Crisp, Strong, Smooth, WindowsLcd, Windows }; // ordre du menu Texte › Lissage

    std::string text; // UTF-8 ; « \n » sépare les paragraphes
    std::vector<CharRun> runs; // par débuts croissants, chacun dans le texte ; vide : un seul style
    // La puce ou le numéro appartient au paragraphe, jamais à la chaîne ni aux plages de caractères.
    enum class List : uint8_t { None, Star, Dash, Decimal, LowerAlpha, Bullet }; // Bullet : le bouton « Liste à puces »
    static bool bulleted(List l) { return l == List::Star || l == List::Dash || l == List::Bullet; }
    std::vector<List> lists; // par paragraphe, sans les None finaux
    size_t paragraphAt(size_t byte) const;
    List listAt(size_t paragraph) const { return paragraph < lists.size() ? lists[paragraph] : List::None; }
    void setList(size_t paragraph, List type);
    std::vector<std::string> listMarkers() const;
    // Réglages du deuxième paragraphe et des suivants ; vide : ceux du premier partout
    std::vector<ParaStyle> paras;
    const ParaStyle& paraAt(size_t paragraph) const { return paragraph == 0 || paras.empty() ? firstPara() : paras[std::min(paragraph, paras.size()) - 1]; }
    std::vector<ParaStyle> paraStyles() const; // un par paragraphe
    void setParaStyles(std::vector<ParaStyle> all);
    ParaStyle& firstPara() { return *this; }
    const ParaStyle& firstPara() const { return *this; }
    // Premier et dernier paragraphe touchés par [from, to[ ; une plage vide : celui du point d'insertion
    std::pair<size_t, size_t> paragraphsIn(size_t from, size_t to) const;
    // fn sur le style de chacun ; sans bornes, tous
    void restyleParagraphs(size_t from, size_t to, const std::function<void(ParaStyle&)>& fn);
    void restyleParagraphs(const std::function<void(ParaStyle&)>& fn) { restyleParagraphs(0, text.size(), fn); }
    uint32_t mixedParagraphs(size_t from, size_t to) const; // champs de ParaPatch qui ne sont pas les mêmes partout
    AntiAlias antialias = AntiAlias::Sharp;
    bool vertical = false;
    // Écart des arrêts de tabulation, dans l'espace du texte : un demi-pouce, comme dans Photoshop (PhotoCraft #1881). Il suit la
    // résolution du document et n'est pas un réglage : il ne distingue pas deux textes
    struct TabStop {
        static constexpr float kBefore = 80; // celui des fichiers qui ne le disent pas
        float every = 36;
        static TabStop at(double resolution) { return {resolution > 0 ? static_cast<float>(resolution / 2) : 36.f}; }
        bool operator==(const TabStop&) const { return true; }
    } tabs;
    bool fractionalWidths = true; // sinon, avances arrondies au pixel du document (EngineData du PSD)
    // Texte de paragraphe : un cadre de boxW × boxH (espace du texte, origine en haut à gauche), les lignes y
    // reviennent à la ligne ; texte de point : l'origine est le début de la ligne de base de la première ligne
    bool box = false;
    double boxW = 0, boxH = 0;
    // Dans une forme : box est vrai, et la forme tient dans le cadre
    std::optional<TextShape> shape;
    bool onPath() const { return shape && !shape->area; }
    bool inArea() const { return shape && shape->area; }
    std::optional<DynamicText> dynamic;
    // La disposition Bloc compose ce texte : dans un cadre ou une forme, sans être démesuré
    bool drawsBlock() const;
    // Espace du texte → document : x' = m[0]·x + m[2]·y + m[4], y' = m[1]·x + m[3]·y + m[5]
    std::array<double, 6> m{1, 0, 0, 1, 0, 0};

    // Texte › Déformer le texte : style (numéro de WarpStyle de warp.h ; 0 : aucun), orientation, inflexion et
    // distorsions en pourcentages (-100 … 100). La déformation s'applique aux contours des caractères, sur la boîte
    // des lignes du texte (règle de PhotoCraft). Un Cylindre (17) n'a pas d'inflexion : ses sept valeurs (CylinderValues), dans
    // l'espace du texte (PhotoCraft #28577) ; un PSD peut donner un cylindre sans elles, qui ne se dessine pas
    uint8_t warpStyle = 0;
    bool warpVertical = false;
    float warpBend = 50, warpHDistort = 0, warpVDistort = 0;
    static constexpr uint8_t kCylinder = 17;
    std::optional<std::array<double, 7>> cylinder;
    bool warped() const { return warpStyle >= 2 && warpStyle <= kCylinder; }
    bool cylindrical() const { return warpStyle == kCylinder; }
    bool drawsCylinder() const; // ses valeurs disent un cylindre qui se dessine ; ni l'orientation ni les distorsions ne le changent

    // Plages de même style : [start, fin de la plage suivante ou du texte[ ; au moins une
    std::vector<CharRun> charRuns() const;
    void setCharRuns(std::vector<CharRun> all); // all commence à 0 ; les voisines identiques se rejoignent
    // Style du caractère qui contient l'octet at ; du dernier, au-delà
    const CharStyle& styleAt(size_t at) const;
    CharStyle& firstStyle() { return *this; }
    const CharStyle& firstStyle() const { return *this; }
    // fn sur le style de chaque plage qui touche [from, to[ (un texte vide : son style) ; sans bornes, tout le texte
    void restyle(size_t from, size_t to, const std::function<void(CharStyle&)>& fn);
    void restyle(const std::function<void(CharStyle&)>& fn) { restyle(0, text.size(), fn); }
    // Remplace [from, to[ : le nouveau texte prend le style du premier caractère remplacé, sinon de celui d'avant, sans sa variante
    void replaceText(size_t from, size_t to, std::string_view with);
    // Le même texte, ses variantes ramenées à Variantes stylistiques et aux jeux stylistiques, seuls réglages d'un PSD ; lost : l'une
    // d'elles n'y a pas d'équivalent
    TextContent withoutAlternates(bool& lost) const;
    // Réglages qui ne sont pas les mêmes partout dans [from, to[
    CharPatch mixed(size_t from, size_t to) const;

    // Réglages de caractère (police, corps, couleur, lissage et ceux du panneau Caractère) repris de o : un seul style, pour tout
    // le texte ; les styles de caractères gardent leur nom
    void takeCharacter(const TextContent& o);
    // Réglages du panneau Paragraphe (alignement compris) repris du premier paragraphe de o, pour tous ; chacun garde le nom de son style
    void takeParagraph(const TextContent& o);
    // Réinitialiser le paragraphe : les réglages de départ aux paragraphes touchés, listes comprises. L'interlignage
    // automatique et le nom du style restent (PhotoCraft #31471)
    void resetParagraphs(size_t from, size_t to);

    bool operator==(const TextContent&) const = default;
    // Nom du calque d'après le texte (PhotoCraft) : toutes ses lignes bout à bout, sans leurs espaces de début et de
    // fin, 63 caractères au plus ; « Calque de texte » sans texte
    std::string layerName() const;
    // Ce nom vient du texte (aussi par la règle d'avant, la première ligne) : il le suit quand le texte change
    bool namedByText(const std::string& name) const;
    // Échelle de la matrice, dont les panneaux multiplient corps et interlignage : le texte agrandi par la
    // transformation montre la taille qu'on lui voit
    double shownScale() const;
    // Réglages de caractère tels que les panneaux les montrent, et leur retour dans ce texte
    void showCharacterOf(const TextContent& layer);
    void takeShownCharacter(const TextContent& shown);
    void scaleLengths(double k); // des points aux pixels, et retour
    // La transformation a ensuite celle de b (b appliquée après)
    void transform(const std::array<double, 6>& b);
    std::pair<double, double> map(double x, double y) const { return {m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5]}; }
    std::optional<std::pair<double, double>> unmap(double x, double y) const;
};

std::vector<uint8_t> encodeText(const TextContent& t);
std::optional<TextContent> decodeText(const uint8_t* data, size_t size);

} // namespace img
