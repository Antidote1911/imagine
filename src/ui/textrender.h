// Mise en page et rendu des calques de texte (Qt). Le cœur garde le texte et son style (core/textlayer.h) ; ici on
// place les caractères, on dessine leurs pixels dans le calque et on situe le point d'insertion pour la saisie.
// Les positions des caractères sont des indices dans le QString du texte (UTF-16).
#pragma once

#include "core/layer.h"
#include "core/layercss.h"
#include "core/layersvg.h"
#include "core/mask.h"
#include "core/path.h"
#include "core/textpath.h"
#include "core/warp.h"
#include "opentype.h"

#include <QFont>
#include <QPainterPath>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QTextLayout>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

// Famille de la police système, telle qu'elle est installée : sans thème de bureau, Qt nomme « Sans Serif », un alias
// qu'aucune famille ne porte (une police par défaut qui serait elle-même « manquante »)
struct TextLayoutInfo;
// Crénage montré entre le caractère start et le suivant, en millièmes de cadratin : celui choisi, sinon celui de la police
int pairKerning(const TextLayoutInfo& info, const QString& s, int start);
QString defaultFontFamily();
// Le nom d'une police que cet ordinateur n'a pas : sa famille, ou la famille et le style quand la famille est installée sans
// ce style, ni un autre de même graisse et de même inclinaison (PhotoCraft #10142) ; vide : elle est là
QString missingTextFont(const img::CharStyle& style);
// Style de la famille que Ctrl + Maj + B (bold) ou I donne à style ; vide : la famille n'en a pas, ou la graisse ne change pas
std::string toggledFontStyle(const QStringList& styles, const std::string& style, bool bold);
// Première ligne de base d'un cadre pour une police sans « d », de corps size et de hauteur de capitale cap (0 : non déclarée)
double firstLineWithoutD(double size, double cap);
QStringList missingTextFonts(const img::TextContent& text); // sans doublons, dans l'ordre du texte
void replaceTextFamily(img::CharStyle& style, const std::string& family);
// Face variable de même chasse et inclinaison pour les curseurs du panneau Caractère.
QFont textAxisFont(const QString& family, const QString& style);
QFont textFont(const img::CharStyle& s, img::TextContent::AntiAlias antialias, bool vertical);
// La police du style a-t-elle la fonction OpenType tag (« hkna », « jp78 »…) dans ses tables GSUB ou GPOS ?
bool fontHasFeature(const img::CharStyle& s, const char* tag);
// Chiffres (panneau Caractère) : ch dessiné avec le style d, après les lettres dont context garde le bloc indien (0 : aucun) ;
// tout le texte d'une mise en page tel qu'il est dessiné ; la première lettre est-elle d'une écriture de droite à gauche ?
QChar styledDigit(QChar ch, img::CharStyle::Digits d, int context = 0);
QString drawnDigits(const TextLayoutInfo& info);
// Le texte dessiné tel qu'il s'exporte : « l·l » comme il est tapé
QString exportedText(QString drawn);
bool startsRightToLeft(QStringView text);

// Mise en page dans l'espace du texte (avant la matrice du calque)
struct TextLayoutInfo {
    // Une ligne (ou une colonne, en texte vertical) : ses caractères [start, end[, la position de chaque point
    // d'insertion (abscisse en horizontal, ordonnée en vertical), la ligne de base (ordonnée) ou l'axe de la colonne
    // (abscisse), la hauteur au-dessus et au-dessous
    struct Line {
        int start = 0, end = 0;
        std::vector<double> carets;
        double base = 0, ascent = 0, descent = 0;
        double hangLeft = 0, hangRight = 0; // ce que la ponctuation marginale sort du cadre, d'un côté et de l'autre
        double widen = 1;                   // largeur des glyphes d'une ligne justifiée, de part et d'autre de l'idéal
        double origin = 0; // début de la ligne (abscisse) ou de la colonne (ordonnée)
        QTextLayout* layout = nullptr; // horizontal : la mise en page Qt du paragraphe
        int qtLine = 0;
        // Le marqueur est composé séparément, sans indices dans le texte éditable.
        std::shared_ptr<TextLayoutInfo> marker;
        QPointF markerAt;
        // Le trait d'union d'un mot coupé en fin de ligne (Césure), composé de même : il n'est pas dans le texte
        std::shared_ptr<TextLayoutInfo> hyphen;
        QPointF hyphenAt;
        // Ce qui est dessiné en plus du texte : le marqueur et le trait d'union
        void forEachExtra(const std::function<void(TextLayoutInfo&, QPointF)>& fn) const
        {
            if (marker) fn(*marker, markerAt);
            if (hyphen) fn(*hyphen, hyphenAt);
        }
    };
    std::vector<Line> lines;
    // Décalages des glyphes après la composition Qt, par indice UTF-16. Vide avec les largeurs fractionnelles.
    std::vector<double> glyphOffsets;
    // Les dessins que la langue du caractère remplace : son indice UTF-16 et le glyphe de Qt, puis ceux de la langue
    std::map<std::pair<int, uint32_t>, std::vector<LocalGlyph>> localForms;
    QRectF bounds; // encre approchée de tout le texte
    bool vertical = false;
    std::vector<std::unique_ptr<QTextLayout>> layouts;
    std::vector<int> layoutStarts; // place de chacun dans le texte
    bool fitted = false;           // disposition Bloc : chaque ligne a ses propres corps
    QString text;
    QFont font; // celle du premier caractère
    // Plages de même style, dans l'ordre ; shift : leur décalage vertical quand il n'est pas celui de tout le texte
    struct Span {
        int start = 0, end = 0;
        img::CharStyle style;
        QFont font;
        double shift = 0;
        // Vertical : ce que les espacements du paragraphe ajoutent après chaque caractère, et après une espace en plus. En
        // lignes, la police les porte
        double letter = 0, word = 0;
    };
    std::vector<Span> spans;
    const Span& spanAt(int index) const;
    // Décalage commun à [from, to[ (0 s'il change) ; plage vide : celui du caractère d'avant
    double shiftOver(int from, int to) const;
    // Vertical : la case de chaque caractère, et sa place dans le texte (un emoji compte plusieurs unités UTF-16)
    struct Glyph {
        QRectF cell;
        int start = 0, length = 1;
        bool turned = false; // caractère romain tourné le long de la colonne (CharStyle::RotateRoman)
        double shift = 0;    // écart du dessin à sa case, le long de la colonne (Tsume)
    };
    std::vector<Glyph> glyphs;
    std::vector<Glyph> shownGlyphs() const; // ceux des colonnes affichées
    // Texte de paragraphe : lignes (ou colonnes) qui tiennent dans le cadre ; les suivantes ne sont pas dessinées,
    // comme dans Photoshop
    int shownLines = 0;
    double needed = 0; // la hauteur du cadre (largeur en vertical) qui les garderait toutes
    // Texte sur un tracé : tout ce qui précède reste à plat. onPath le pose sur le tracé ; at : la place à plat de cette
    // mise en page (le marqueur d'une liste). bounds : l'encre posée.
    std::shared_ptr<const img::PathFrame> onPath;
    QPointF at;
    // Un point à plat, sur le tracé s'il y en a un. base, ici et plus bas : la ligne de base de sa ligne (Line::base), qui dit
    // sur quelle moitié d'un tracé fermé elle se trouve
    QPointF placed(QPointF flat, double base) const;
    // Transformation d'un glyphe centré en along (abscisse, ou ordonnée en vertical) ; rien s'il est hors du tracé
    std::optional<QTransform> glyphPlace(double along, double base) const;
    QPolygonF placed(const QRectF& flat, double base) const; // une bande, courbée avec le tracé et coupée à ce qu'il montre
    double textEnd() const;                     // bout de la plus longue ligne
};

// Fin du caractère de l'utilisateur (emoji composé, lettre et ses accents) qui commence en i ; début de celui qui finit en i
int nextCharacter(const QString& s, int i);
int previousCharacter(const QString& s, int i);
std::optional<img::Warp> textWarp(const img::TextContent& t, const TextLayoutInfo& info);
// Où une déformation de texte dessine un point : au-dessus et au-dessous de la boîte, un Cylindre continue la droite qui va d'un
// bord à l'autre ; au-delà des côtés, il reste sur les silhouettes (PhotoCraft #28577)
QPointF bentPoint(const img::Warp& w, QPointF p);
// La boîte que courbe la déformation du texte, dans son espace et dans le document, au pixel : les valeurs d'un Cylindre passent de
// l'une à l'autre (PhotoCraft #28577). Rien sur un tracé ni sans ligne
struct TypeWarpBox {
    QRectF text;
    QRect doc;
    bool mirrorX = false, mirrorY = false; // le calque retourne son texte
    std::array<double, 7> toDocument(const std::array<double, 7>& values) const { return carried(values, text, doc); }
    std::array<double, 7> toText(const std::array<double, 7>& values) const { return carried(values, doc, text); }

private:
    std::array<double, 7> carried(const std::array<double, 7>& v, const QRectF& from, const QRectF& to) const;
};
std::optional<TypeWarpBox> typeWarpBox(const img::TextContent& t);
std::unique_ptr<TextLayoutInfo> layoutText(const img::TextContent& t);
// Le temps de vivre, donne à renderTextLayer() la mise en page de t, déjà faite dans ce fil : la même n'est pas refaite. t et info
// doivent lui survivre
class KnownTextLayout {
public:
    KnownTextLayout(const img::TextContent& t, const TextLayoutInfo& info);
    ~KnownTextLayout();
    KnownTextLayout(const KnownTextLayout&) = delete;
    KnownTextLayout& operator=(const KnownTextLayout&) = delete;
    static const TextLayoutInfo* of(const img::TextContent& t);

private:
    const img::TextContent& text_;
    const TextLayoutInfo& info_;
    const KnownTextLayout* before_;
};
// Texte dynamique, disposition Bloc : la place que prennent les lignes en travers (hauteur, ou largeur en vertical) avec les
// intervalles de dynamic, quand elles gardent leurs mots et remplissent le cadre ; rien pour un texte ordinaire
std::optional<double> blockExtent(const img::TextContent& t, const img::DynamicText& dynamic);
// Texte › Convertir en texte dynamique › Bloc (un texte de point reçoit un cadre) ; ses intervalles, le cadre suivant le bloc
img::TextContent toDynamicBlock(const img::TextContent& t);
img::TextContent withDynamicSpacing(const img::TextContent& t, const img::DynamicText& next);
// Les lignes affichées du texte et le début de leur ligne de base dans le document (Copier le SVG)
std::vector<img::SvgTextLine> textLines(const img::TextContent& t);
// Point d'insertion avant le caractère index : son segment (haut et bas en horizontal, gauche et droite en vertical)
QLineF caretLine(const TextLayoutInfo& info, int index);
// Indice le plus proche d'un point de l'espace du texte
int hitText(const TextLayoutInfo& info, QPointF p);
// Rectangles de la plage [from, to[ (surbrillance de la sélection)
std::vector<QRectF> textRangeRects(const TextLayoutInfo& info, int from, int to);
// Les mêmes, posés sur le tracé s'il y en a un, ou courbés par la déformation du texte (textWarp)
std::vector<QPolygonF> textRangeShapes(const TextLayoutInfo& info, int from, int to, const std::optional<img::Warp>& warp = {});
// Dessin du texte (espace du texte) avec painter, dans sa couleur ou dans color
void paintText(QPainter& painter, const img::TextContent& t, const TextLayoutInfo& info, const QColor* color = nullptr);
// Les pixels du calque d'après son texte ; faux, et rien de dessiné, s'il lui en faut plus de most
bool renderTextLayer(img::Layer& layer, qint64 most = 400'000'000);
// Contours des caractères visibles dans l'espace du texte (sans la déformation), soulignés et barrés compris, chacun
// dans la couleur de son style (PDF)
struct TextGlyph {
    QPainterPath path;
    std::array<float, 3> color;
    std::optional<std::array<float, 4>> inks = std::nullopt; // ses encres exactes (CMJN)
};
std::vector<TextGlyph> textGlyphs(const TextLayoutInfo& info);
// Contours des caractères, puis des soulignés et barrés, dans le document (Créer un tracé de travail, Convertir en
// forme). Dans chaque caractère, le premier contour s'ajoute et les suivants s'excluent : les creux (o, a, e) restent vides
img::Path textOutline(const img::TextContent& t);
// Un caractère visible ne tient pas sur le tracé
bool pathHidesText(const TextLayoutInfo& info);
// Conversions de Photoshop : texte de point en texte de paragraphe (le cadre entoure le texte) et inversement
// (les retours à la ligne automatiques deviennent des retours forcés)
img::TextContent toParagraphText(const img::TextContent& t);
img::TextContent toPointText(const img::TextContent& t);
// Le cadre cache une partie du texte (Convertir en texte de point la supprime)
bool hidesText(const img::TextContent& t);
// Texte de paragraphe que son cadre coupe (PhotoCraft cut_text, #28290) : les caractères des lignes gardées, ceux de tout le
// texte, et la hauteur de cadre qu'il faudrait (la largeur en vertical), en pixels entiers de l'espace du texte
struct CutText {
    int drawn = 0, characters = 0, needed = 0;
    bool vertical = false;
};
// Rien pour un texte qui tient, sans cadre, ou dont seuls dépassent des caractères qui ne dessinent rien
std::optional<CutText> cutText(const img::TextContent& t);
// Cadre que la transformation entoure, dans le document : le cadre d'un texte de paragraphe ; pour un texte de point
// seul (alone) d'une ligne, sa boîte d'avance et de ligne. Rien : l'encre, comme un calque de pixels (PhotoCraft)
std::optional<QRectF> textFrame(const img::TextContent& t, bool alone);
// Un texte de point horizontal et droit, pour le magnétisme : le cadre de ses lettres sans marge et le début de sa première
// ligne de base, dans le document (PhotoCraft point_type_guides, #19858). Rien pour les autres
struct TypeGuides {
    QRectF glyphs;
    QPointF origin;
};
std::optional<TypeGuides> typeGuides(const img::TextContent& t);
// Les mesures d'un texte de point pour Copier CSS, dans son espace ; rien sans encre
std::optional<img::CssInk> textCssInk(const img::TextContent& t);
// Masque du texte (outils Masque de texte), à la taille du document. outside, room donnés : si des lettres dépassent de
// l'image, le masque entier borné à room, son coin à origin dans le document ; sinon vide (PhotoCraft #12074)
img::Mask textMask(const img::TextContent& t, int width, int height, img::Mask* outside = nullptr, QPoint* origin = nullptr, QRect room = {});
