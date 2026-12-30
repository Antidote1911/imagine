// Vue d'un document : affichage zoomé, navigation, et saisie des outils (souris et tablette).
//
// L'image fusionnée vient d'une pyramide de tuiles à plusieurs échelles (core/pyramid.h) : seules les tuiles
// visibles sont calculées, au niveau le plus proche du zoom, et seule la zone modifiée est recalculée.
// L'affichage se fait par la carte graphique (GlView) quand elle est utilisable, sinon par QPainter.
// Le contour de la sélection est dessiné par-dessus, en pointillés animés.
#pragma once

#include "core/colormanage.h"
#include "core/livegradient.h"
#include "core/liveshape.h"
#include "core/textpath.h"
#include "core/pyramid.h"
#include "core/transform.h"
#include "flickpan.h"
#include "screenzoom.h"
#include "session.h"
#include "spellcheck.h"
#include "textrender.h"
#include "toolstate.h"
#include "viewextras.h"
#include "core/brushcursor.h"
#include "core/arthistory.h"
#include "core/magnetic.h"
#include "core/outlinedraft.h"
#include "core/selectbrush.h"
#include "core/mixer.h"

#include <array>
#include <QImage>
#include <QPainterPath>
#include <QPointer>
#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

#include <algorithm>
#include <atomic>
#include <memory>
#include <thread>
#include <functional>
#include <optional>
#include <set>
#include <unordered_map>
#include <vector>

class GlView;
class QMessageBox;
struct TextLayoutInfo;

class ColorHud;
namespace img::atn {
struct Op;
}

// L'encre du nom d'un plan de travail sur une table de montage de cette couleur
QColor boardNameInk(const QColor& ground, bool chosen);

struct PaintPlan;
class LazySource;
namespace brushpreview {
struct Result;
struct Target;
}

class CanvasWidget : public QWidget {
    Q_OBJECT
public:
    std::function<bool()> refuseHiddenPick; // le filtre du panneau Calques masque le calque pris : vrai si rien ne reste sélectionné
    static QRect ratioRectInside(QPointF start, QPointF cur, double rw, double rh, QRect image);
    static QRect fixedRectInside(QRect r, QRect image);
    bool eyedropperHeld() const { return drag_ == Drag::Pick && tools_->tool == Tool::Eyedropper; }
    // Un glisser a quitté la vue, ou passe sur celle d'un autre document qui la couvre (PhotoCraft #27174)
    bool hoverOutside() const { return pickOther_ || !QRectF(rect()).contains(hoverAt_); }
    struct SamplingRing { // l'anneau d'échantillonnage : la couleur prélevée au-dessus de celle qu'elle remplace
        QPointF at; // dans la vue
        QColor color, before;
    };
    std::optional<SamplingRing> samplingRing() const;
    // Ombre portée sous l'image, en pixels de l'écran, mesurée sur PhotoCraft : flou gaussien de 9,5 px, décalée
    // de 9 px vers le bas, 55 % d'opacité au plus ; elle s'arrête à 3 sigmas
    static constexpr double kShadowSigma = 9.5, kShadowOffset = 9, kShadowStrength = 0.55, kShadowReach = 3 * kShadowSigma;
    // Opacité de l'ombre au pixel de vue (x, y) pour une image affichée dans document (repli logiciel, tests)
    static double shadowAlpha(const QRectF& document, double x, double y);
    CanvasWidget(Session* session, ToolState* tools, QWidget* parent = nullptr);
    ~CanvasWidget() override;
    // Pendant un glisser, un pas de défilement vers le pointeur au bord de la vue ; faux si rien n'a bougé
    bool edgeScroll(double seconds);
    QSizeF insideBars() const; // la vue sans les barres de défilement montrées
    // Outil Déplacement : limites du calque qu'un clic prendrait, ou de celui survolé dans le panneau Calques
    QRect hoverOutline() const { return hoverOutline_; }
    void setPanelHover(int layer);
    bool stepHoverLayer(bool up); // « [ » et « ] » : le calque suivant sous le pointeur, qu'un clic prendra

    Session* session() const { return session_; }
    uint64_t serial() const { return serial_; } // ordre d'ouverture des vues
    double zoom() const { return zoom_; } // points de Qt par pixel de l'image, pour les mesures à l'écran
    double shownZoom() const { return screenzoom::shown(zoom_, *this); } // le pourcentage montré ; 1 : un pixel de l'image par pixel de l'écran
    // Rotation de l'affichage (degrés, sens horaire), autour du centre de la vue. Les positions de la vue utilisées
    // ailleurs (toDoc, fromDoc) sont celles d'avant la rotation.
    double viewAngle() const { return viewAngle_; }
    void setViewAngle(double degrees);
    QTransform viewRotation() const; // rotation de l'affichage et correction du format des pixels
    // Affichage › Format des pixels : largeur d'un pixel ; étiré à l'écran si la correction est active
    void setPixelAspect(double ratio, bool correction);
    double pixelAspect() const { return pixelAspect_; }
    double viewStretch() const { return aspectCorrection_ ? pixelAspect_ : 1.0; }
    bool viewTransformed() const { return viewStretch() != 1.0 || !scrollAxesAligned(); }
    // Affichage › Symétrie axe horizontal : la vue en miroir (gauche-droite), les pixels ne changent pas
    bool viewFlipped() const { return viewFlipped_; }
    void setViewFlipped(bool on);
    // Affichage › Format d'épreuve (par fenêtre, comme Photoshop) et Couleurs d'épreuve (Ctrl+Y)
    img::ProofKind proofKind() const { return viewColor_.setup.kind; }
    bool proofColors() const { return viewColor_.proof; }
    void setProof(img::ProofKind kind, bool on);
    // Épreuve, couleurs non imprimables et aperçu 32 bits de cette vue
    const img::ViewColor& viewColor() const { return viewColor_; }
    void setViewColor(const img::ViewColor& v);
    // Affichage › Aperçu du motif : le document répété tout autour, et les déplacements qui bouclent
    bool patternPreview() const { return patternPreview_; }
    void setPatternPreview(bool on);
    // Affichage › Aperçu pixel art : pixels nets à tous les zooms (pas d'interpolation à l'affichage)
    bool pixelArtPreview() const { return pixelArt_; }
    void setPixelArtPreview(bool on);
    void setSelectionPreview(const QImage& overlay);
    QPointF unrotate(QPointF widgetPos) const;
    // Partie du document visible dans la vue (quatre coins, en pixels du document) ; panneau Navigation
    QPolygonF visibleDocArea() const;
    void centerOn(QPointF docPoint);
    void scrollBy(QPointF docDelta); // d'autant de pixels du document, selon ses axes
    void zoomToRect(const QRectF& box, bool fill = false); // fill : la vue remplie, au lieu de tout montrer // zone du document sans marge, ou un cran de plus pour un point
    void channelsTintChanged() { refreshDisplay(true); update(); }
    void overscrollChanged() { updateScrollBars(); emit viewChanged(); } // décoché, une image entière revient au centre
    void keepInEdges(); // une image plus grande que la vue la couvre, une plus petite y reste entière
    bool strokePath(const img::Path& path, Tool tool, bool simulatePressure);
    bool playTape(const std::string& text); // le trait d'un Op::PaintStroke
    bool playGradient(const img::atn::Op& op); // un Op::GradientEdit
    static QString formatRefusal(Tool tool, img::PixelFormat f); // pourquoi l'outil refuse ce mode ; vide : il marche
    static QString toolRefusal(Tool tool, const QString& why);
    static QString strokePathRefusal(Tool tool, img::PixelFormat f);
    // Ce que le panneau Informations montre d'un dégradé en cours de tracé (PhotoCraft #17535) : la ligne d'un Dégradé
    // classique ; le point d'appui d'un nouveau calque Dégradé
    std::optional<QLineF> gradientLine() const
    {
        if (drag_ != Drag::Gradient || !gradientStarted_ || gradientLive_) return {};
        return QLineF(pressDoc_, gradientEnd());
    }
    std::optional<QPointF> gradientPress() const
    {
        if (drag_ != Drag::Gradient || !gradientStarted_ || !gradientLive_ || (gradientRedraw_ >= 0 && !gradientNewLine_)) return {};
        return pressDoc_;
    }
    bool gradientGesture() const { return drag_ == Drag::LiveGradient || (drag_ == Drag::Gradient && gradientLive_); }
    bool refusedEmptyArea(QPoint offset); // Pièce et Déplacement basé sur le contenu, avec leur alerte
    bool isStroking() const { return stroke_.has_value() || retouch_.has_value() || art_.has_value() || mixer_.has_value(); }

    // L'aperçu du prochain clic est montré et à jour, et combien ont été calculés
    bool brushResultShown() const;
    int brushResultRuns() const;

    void zoomBy(double factor);
    void takeStackSize(); // d'un onglet caché
    void zoomTo(double zoom, QPointF anchor); // anchor : point de la vue qui reste fixe
    void zoomToShown(double shown, QPointF anchor) { zoomTo(screenzoom::scale(shown, *this), anchor); } // un pourcentage choisi
    std::optional<img::Guide> draggedGuide() const; // le repère que l'on tire, à sa place du moment
    // Paliers de zoom de Photoshop (clic de l'outil Zoom, Zoom avant et arrière, panneau Navigation) et bornes, en zoom montré
    static double nextZoomStop(double zoom, bool in);
    double minZoom() const; // le plus petit zoom de ce document
    static double maxZoom(); // le plus grand, pour tous
    QPointF wheelAnchor(QPointF pos) const; // l'ancre d'un zoom à la molette ou au pincement
    bool zoomFull() const; // au plus grand zoom
    bool zoomLeast() const; // au plus petit
    bool fullPixels() const { return shownZoom() > 1 - 1e-8; } // un pixel de l'image couvre au moins un pixel de l'écran : montré tel quel
    bool actualSize() const { return std::abs(shownZoom() - 1) < 1e-8; } // à 100 %
    void zoomStep(bool in, QPointF anchor);
    void zoomStep(bool in); // autour du pointeur s'il survole la vue, sinon du centre
    void zoomActual();
    // Un palier choisi (Zoom avant, Zoom arrière, 100 %, clic de l'outil Zoom) : le zoom est tout de suite le nouveau, l'image
    // montrée y va en 185 ms, sauf sans « Zoom animé » (PhotoCraft #18683)
    void gliding(const std::function<void()>& step);
    double paintedZoom() const; // celui de l'image montrée à cet instant
    class Painted;
    // Une boîte qui se règle sur l'image (Galerie d'effets de flou) cache le cadre et les poignées du calque
    void hideObjectControls(bool on)
    {
        objectControlsHidden_ = on;
        update();
    }
    QRect viewRect() const; // la vue sans ses règles
    QRectF openArea() const; // la vue sans ses règles ni ses barres de défilement
    std::optional<QColor> shownAt(QPointF pos); // la couleur dessinée à ce point de la vue
    void fitToWindow(bool enlarge = false);
    void openOnZoomStop() { openStop_ = true; } // à l'ouverture, au lieu du zoom exact qui montre toute l'image
    QSize displayedDocumentSize() const; // dimensions de l’image tournée au zoom courant
    bool hasUnfinishedEdit() const; // une modification que changer de document terminerait (PhotoCraft #27772)
    void setScreenMode(int mode); // 0 standard, 1 plein écran avec menus, 2 plein écran
    // Un trait, ou un glissé de pixels, de calque ou de pièce, est en cours
    bool movesPixels() const { return drag_ == Drag::Paint || drag_ == Drag::MoveLayer || drag_ == Drag::MoveSelected || drag_ == Drag::Patch || drag_ == Drag::ContentMoveBox || drag_ == Drag::BackgroundMove || isStroking(); }
    bool gesturing() const { return drag_ != Drag::None; }
    bool pointerBusy() const { return drag_ != Drag::None || isStroking(); }
    // Le calque de forme dont Ajout de point d'ancrage a caché le tracé, 0 sans lui ; un outil pris un instant le rend caché
    uint64_t awayShape() const;
    void putShapeAway(uint64_t layer);
    bool awaitsFit() const { return fitPending_; } // pas encore montrée : elle s'ouvrira ajustée
    void ignoreActivatingClick() { activatingPress_ = true; } // l'appui en cours active la fenêtre flottante : son clic ne zoome pas (PhotoCraft #27193)
    double placedZoom() const { return fitPending_ ? screenzoom::scale(1, *this) : zoom_; } // 100 % tant que la vue n'a pas eu sa place
    QSize chromeSize() const; // ce que la vue ajoute autour de l'image entière : barres de défilement, règles, marge
    void openAtActualSize(); // une vue qui s'ouvre à 100 % (Nouvelle fenêtre), pas ajustée à l'écran
    void fillScreen(); // « Plein écran » de l'outil Zoom ou Main : l'image couvre toute la vue
    void panBy(QPointF screenDelta); // défilement, en pixels de l'écran (« Défilement de toutes les fenêtres »)
    std::optional<QRectF> shownTransformBox() const;
    QRect fittedArea() const;
    void fitOnScreen(); // la commande Ajuster à l'écran, avec la boîte de transformation
    void fitLayersToWindow(); // Affichage › Ajuster le ou les calques à l'écran : les calques sélectionnés
    void fitArtboardToWindow(); // Affichage › Ajuster le plan de travail à l'écran
    struct Reach {
        double lo, hi;
    };
    struct GuidePlace {
        QColor color;
        bool dashed;
        std::optional<Reach> span; // la longueur du plan de travail ; rien : toute la vue
    };
    std::optional<GuidePlace> guidePlace(const img::Guide& g) const; // comment un repère se dessine ; rien s'il est masqué
    void fitRectToWindow(const img::Rect& box, bool enlarge, double margin); // le rectangle du document au centre, au plus grand zoom qui le montre
    void toolChanged();
    void refreshObjectFinder();
    // Outil Recadrage : cadre en cours (tout le document tant qu'il n'a pas été modifié)
    // Cadre de recadrage : celui qu'on a tracé, sinon la sélection ou tout le document, aux proportions choisies
    img::CropFrame cropFrame() const;
    bool cropDeletes() const; // « Supprimer les pixels recadrés », ou un mode qui l'impose
    QRect cropRect() const;
    bool cropPending() const { return tools_->tool == Tool::Crop && cropEdited_; }
    // Un cadre dessiné ou modifié, pas seulement mis aux proportions ou à la taille choisies dans la barre (PhotoCraft #31225)
    bool cropDrawn() const { return cropPending() && !(cropSteps_[cropStep_] && cropSteps_[cropStep_]->fitted); }
    // Cadre abandonné ou appliqué : caché jusqu'au prochain appui, réglage ou changement de taille (PhotoCraft #27080)
    bool cropHidden() const;
    bool cropTrims() const; // valider le cadre de départ supprimerait des pixels hors du document
    bool cropFromSelection() const; // le cadre intact d'une sélection
    bool cropTurns() const;
    int cropEnds() const { return cropEnds_; } // recadrages appliqués ou abandonnés (contexte de la barre des tâches)
    void refitCrop();          // les proportions ou L x H x Résolution ont changé
    void takeCropSelection();  // rend le cadre de la sélection modifiable en un pas
    bool stepCrop(int delta);  // Annuler (-1) et Rétablir (1) portent sur le cadre en cours
    bool canStepCrop(int delta) const;
    void swapCrop();           // touche X et bouton : largeur et hauteur permutées
    void resetCrop();
    // Correction de perspective : quadrilatère en cours, et taille qu'il prendra
    const std::optional<img::Quad>& perspectiveQuad() const { return pquad_; }
    bool perspectiveCropPending() const { return pquad_ || !pclicks_.empty(); } // un cadre, ou des coins déjà posés
    void dropDrafts(); // un autre document devient actif : ce que cette vue avait commencé sans le valider s'en va
    bool hasDraft() const { return polygon_ || draft_.isOpen() || pquad_ || !pclicks_.empty(); }
    // Outils de tracé (tests) : sous-tracé en cours de tracé, points choisis
    int penSubpath() const { return penSub_; }
    std::optional<QSizeF> penDraftSize() const; // la forme en cours d'une plume en mode Forme ; rien sans elle
    const std::set<std::pair<int, int>>& pathSelection() const { return pathSel_; }
    // Fin du tracé en cours (Entrée, Échap, changement d'outil)
    void endPath();
    std::optional<bool> pointRowAt(QPointF docPos) const; // ligne de point du menu : vrai Supprimer, faux Ajouter, vide aucune
    void editPointAt(QPointF docPos);                     // ce que fait cette ligne
    // Sélection directe : un point montré sous le pointeur, dans le seul sous-tracé dont des points sont choisis. Le menu
    // ne porte alors que sur lui (PhotoCraft #13210) ; −1 sinon
    int pointMenuSubpath(QPointF docPos) const;
    int shapeLayerAt(QPointF docPos, bool outline = true, bool everyLayer = false) const;
    std::vector<int> offeredShapes() const;
    // Outil Rectangle : le clic droit ouvre le menu des formes à cet endroit (PhotoCraft #27746)
    bool rectangleMenuAt(QPointF docPos) const;
    std::vector<int> selectedComponents() const;      // composants du tracé dont un point est choisi
    // Édition › Couper : les points choisis quittent leur tracé avec leurs segments, après `copy` ; ceux qui restent des
    // sous-tracés coupés sont choisis. Faux, avec un message, si la coupe est refusée
    bool cutPathParts(const std::function<void()>& copy);
    void selectComponents(int first, int count);      // count composants à partir de first (collage)
    // Alignement et Disposition des tracés sur les composants choisis (voir OptionsBar::pathAlignRequested)
    bool alignSelectedSubpaths(int group, int index);
    bool penStartsShapeLayer();
    bool arrangeSelectedSubpaths(int how);
    // Supprime les points ou sous-tracés choisis (Suppr)
    bool deleteSelectedPathParts();
    bool deletableTargetPath() const; // Suppr retire le tracé visé
    bool deletePathByKey(bool press); // Suppr ou Retour arrière pour l'outil de tracé ou de forme ; sans press : la prend-il ?
    // Édition › Effacer supprime le tracé de travail choisi dans le panneau Tracés, sans sélection (PhotoCraft #29600)
    bool clearsWorkPath() const;
    // Suppr avec un outil de forme en mode Tracé : la forme qu'il vient de dessiner s'en va, puis le reste du tracé de travail
    // (PhotoCraft #33236). Faux si la touche garde son effet sur le calque.
    bool deleteDrawnPath(bool press = true);
    // Opération des sous-tracés choisis (barre d'options des outils de tracé)
    void setSelectedSubpathsOp(img::PathOp op);
    // Une forme validée selon le mode de l'outil : calque de forme, tracé ou pixels (glisser ou boîte de dialogue)
    void commitShape(const img::Path& shape, std::optional<img::LiveShape> live = std::nullopt); // live : la forme dynamique des outils de forme
    QSize perspectiveSize() const;
    // Étape d'action dont la boîte est activée : son cadre et son centre optique, jusqu'à la validation ou
    // l'abandon (PhotoCraft #18090)
    struct PerspectivePlayback {
        std::optional<img::Quad::value_type> center;
        bool cropped = false;
    };
    void playPerspectiveCrop(const img::Quad& quad, const PerspectivePlayback& with);
    const std::optional<PerspectivePlayback>& perspectivePlayback() const { return pplay_; }
    void endPerspectivePlayback() { pplay_.reset(); }
    std::optional<QSizeF> perspectiveInfoSize() const; // pendant un glisser, celle d'avant ; rien pour un quadrilatère inapplicable
    // Outils Texte : saisie en cours, dans un calque de texte ou pour un masque de texte
    bool isEditingText() const { return text_.has_value(); }
    bool putPathAway();
    // « Ajouter un nouveau réglage » de la barre du Pinceau de réglage : le calque de cette entrée, encore sans rien de peint ; faux s'il est refusé
    bool addAdjustmentBrushLayer(int entry);
    bool isTypingMask() const { return text_ && text_->mask; } // sans calque dans le document
    void takeTextEdit(); // reprend la saisie commencée dans une autre vue du même document
    QString infoHint() const; // aide de l'outil actif dans le panneau Informations
    QRectF textEditRect() const;  // étendue du texte en cours de saisie, dans la vue (vide sans saisie)
    QRectF textLayerRect(int layer) const; // de même, un calque de texte qui n'est pas en saisie
    bool editingTextMask() const { return text_ && text_->mask; }
    std::pair<const void*, int> textEditContext() const; // le calque de texte saisi : un changement replace la barre des tâches
    void newParagraph(const QRectF& box) { newText(box); }
    void pasteText(const QString& s) { insertText(s); } // Texte › Coller le texte Lorem Ipsum
    void pastePlainText();             // Coller sans mise en forme
    bool canPasteTextAttributes() const;
    void pasteTextAttributes();        // Coller les attributs de texte
    void turnText(bool vertical);      // le texte en cours de saisie
    bool isTypingNewLayer() const { return text_ && text_->isNew && !text_->mask; }
    void toggleTextMarks();            // Extras pendant la saisie : la surbrillance et la ligne sous le texte
    void showAlternatesForSelection(); // Afficher les variantes pour la sélection
    bool selectionInOneLine() const;
    // Dernier caractère non blanc de la sélection, dont les variantes se montrent, et son style ; vide : pas de sélection
    std::pair<QString, img::CharStyle> selectedGlyph() const;
    // Panneau Glyphes : ch à la place de la sélection, avec change ; déjà sélectionné, il reste et prend change
    void insertGlyph(const QString& ch, const std::function<img::CharPatch(const img::CharStyle&)>& change);
    QString editedText() const { return text_ ? text_->s : QString(); }
    // Le texte en cours de saisie et sa sélection (en octets), pour les commandes OpenType
    const img::TextContent* editedContent() const { return text_ ? &text_->t : nullptr; }
    std::pair<size_t, size_t> editedRange() const { return textBytes(); }
    std::pair<int, int> textSelection() const { return text_ ? std::pair{text_->anchor, text_->caret} : std::pair{0, 0}; }
    // L'occurrence trouvée par Rechercher et remplacer, surlignée dans son calque comme un texte sélectionné
    struct TextMatch {
        uint64_t layer = 0;
        int start = 0, end = 0;
    };
    // et amenée dans la vue si elle n'y est pas entière
    void showTextMatch(std::optional<TextMatch> match);
    void revealTextSelection(); // la sélection du texte en cours, amenée de même
    const std::optional<TextMatch>& textMatch() const { return textMatch_; }
    // Sélectionne [anchor, caret[ du texte en cours (Édition › Orthographe montre le mot ainsi)
    void setTextSelection(int anchor, int caret)
    {
        if (!text_) return;
        text_->anchor = std::clamp(anchor, 0, static_cast<int>(text_->s.size()));
        text_->caret = std::clamp(caret, 0, static_cast<int>(text_->s.size()));
        emit textCaretMoved();
        update();
    }
    // La saisie vient d'être ouverte par une recherche, pour montrer cette occurrence (PhotoCraft select_find_match)
    void showMatchInEdit(int start, int end)
    {
        if (text_) text_->shown = true;
        setTextSelection(start, end);
    }
    bool showsMatchInEdit() const { return text_ && text_->shown; }
    CanvasWidget* textView() const; // la vue de ce document où l'on tape, s'il y en a une
    // byUser : validé sur place ; sinon un autre outil, calque ou document y met fin, et un texte resté tel quel ne fait
    // pas d'étape (PhotoCraft #12050)
    void commitText(bool byUser = true); // Ctrl + Entrée, bouton ✓, changement d'outil
    bool typeMaskTool() const; // la saisie serait un masque de texte
    // Annuler et Rétablir pendant la saisie : un pas du texte en cours ; sans pas, Annuler abandonne la saisie
    void textUndo();
    void caretAfterStep(const QString& before);
    void textRedo();
    bool canRedoText() const { return text_ && !text_->redo.empty(); }
    QString textPasteUndo() const { return text_ ? text_->pasteUndo : QString(); }
    int textCaret() const { return text_ ? text_->caret : -1; }
    void setTextCaret(int index) { textCaretTo(index, false); }
    void cancelText();  // Échap, bouton d'annulation
    bool dropEmptiedText(); // un calque dont la saisie a effacé tout le texte le retrouve ; faux : rien à rendre
    // Les réglages choisis dans la barre ou un panneau : aux caractères sélectionnés du texte en cours, sinon aux calques de texte choisis
    void applyTextOptions(const QString& label = {});
    void refreshSpelling();
    void correctWord(int from, int to, const QString& replacement);
    std::optional<spell::Misspelling> spellingAt(QPointF docPos) const;
    void previewTextFamily(const QString& family); // famille vide : rétablir les pixels du document
    void previewTextColor(const QColor& color);    // de même, le sélecteur de couleurs ouvert ; invalide : rétablir
    void previewParagraphs(const img::ParaPatch& change); // les paragraphes de la saisie avec ces réglages ; vide : fin de l'aperçu
    void showTextOptions(); // met dans ToolState les réglages du point d'insertion, de la sélection, du calque ou de l'outil
    bool presetForNewText() const; // l'outil prédéfini Texte choisi passe avant le calque de texte actif (ToolState::chosenType)
    void holdTextPreset();
    bool textTarget() const; // un texte reçoit les réglages : saisie en cours, ou calque de texte actif
    float newTextSize() const; // corps d'un nouveau texte : celui choisi dans ce document, sinon d'après le zoom
    bool canFormatText() const { return text_ && !text_->mask; }
    void editText(const std::function<void(img::TextContent&, size_t from, size_t to)>& change); // un pas sur la sélection (octets)
    void applyTextStyle(bool paragraph, const std::string& name, bool clear); // panneaux Styles, pendant la saisie
    void resetParagraphs(); // les paragraphes du point d'insertion ou de la sélection, sinon les calques de texte choisis
    void clearTextStyleOverrides(bool paragraph);
    bool hasTextSelection() const { return text_ && text_->caret != text_->anchor; }
    img::TextContent selectedText() const; // les caractères sélectionnés et leurs styles ; sans sélection, celui d'avant le point d'insertion
    void toggleTextStyle(uint8_t bit);
    void pendTextStyle(uint8_t bit);
    void pendReset(const img::CharPatch& change); // change attend la prochaine frappe, sauf s'il redonne le style hérité
    std::string realStyleFor(bool bold) const; // Faux gras… (CharStyle::Style) : à la sélection, sinon à tout le texte
    void copyText(bool cut);
    void pasteStyledText(); // avec ses styles s'il vient d'un texte d'imagine
    void deleteSelectedText();
    void selectAllText();
    void commitCrop();
    // Outil Règle : ligne de mesure (et rapporteur, tracé avec Alt depuis l'origine), en coordonnées du document
    struct Ruler {
        QPointF start, end;
        std::optional<QPointF> protractor;
    };
    const std::optional<Ruler>& ruler() const { return ruler_; }
    void clearRuler();
    void storeRuler(); // la ligne vers le document (enregistrée avec lui)
    void readRuler();  // la règle du document, après un changement qui ne vient pas de cette vue
    // « Redresser le calque » ; keepSize (Alt) : sans recadrer le document
    bool straightenLayer(bool keepSize);
    void cancelCrop();
    // Un cadre en cours de glisser revient où le glisser l'a pris : Échap, ou un autre outil choisi bouton tenu
    bool cancelFrameGesture();
    void cancelToolGesture(); // à appeler avant de changer d'outil
    bool cancelHandleGesture(); // Échap pendant le glisser d'une tranche, d'un repère, d'un point ou d'un segment de tracé
    bool cancelMoveGesture(); // Échap pendant un déplacement ou une sélection à la souris
    // Reprend le calque de texte i en saisie (l'outil Texte doit être actif) ; docPos : le point d'insertion sous ce
    // point, sinon tout le texte est sélectionné (double-clic sur la vignette, comme dans Photoshop)
    bool editTextLayer(int i, std::optional<QPointF> docPos = std::nullopt);
    int textLayerUnder(QPointF docPos) const { return textLayerAt(docPos); }
    // Transformation manuelle (Ctrl+T) et ses variantes d'Edition › Transformation. Les valeurs sont dans
    // ToolState::transform ; Entrée ou double-clic dans la boîte valident, Échap annule.
    enum class TransformMode { Free, Scale, Rotate, Skew, Distort, Perspective, Warp };
    std::optional<std::array<QPointF, 4>> moveControlsBox() const; // ses quatre coins, tournés avec un objet dynamique seul
    std::optional<QRectF> moveControlsRect() const; // cadre des Options de transf. de l'outil Déplacement, à l'écran
    // Mode Masque visible : le cadre de ce qu'il sélectionne, montré à côté (PhotoCraft 8d6ded454f), sans poignées actives
    std::optional<QRectF> quickMaskControlsRect() const;
    std::vector<img::Document::EffectFrame> effectFrames_; // au dernier changement de pixels
    mutable std::optional<std::optional<img::Rect>> quickMaskBounds_; // calculé une fois par changement de pixels
    // Avis de la boîte qui vient de s'ouvrir : gardé pour le relâchement si un appui l'a ouverte
    bool holdFilterNotice(int notice)
    {
        heldNotice_ = pressOpens_ ? notice : 0;
        return pressOpens_;
    }
    bool beginTransform(TransformMode mode = TransformMode::Free, bool outline = false, bool path = false, std::optional<QRectF> placement = {}, bool keepFilters = false); // false : rien à transformer ; outline : le contour de la sélection seul
    // Transformation libre du tracé (PhotoCraft free_transform_path) : avec la Sélection de tracé ou la Sélection
    // directe, le tracé de travail ou enregistré choisi et montré se transforme seul, à la place du calque.
    // beginTransform(mode, false, true) le transforme quel que soit l'outil (menu du clic droit des plumes).
    bool pathTransformTarget() const;
    // La forme qu'un outil de forme vient d'ajouter au tracé de travail qui en avait déjà une ; vide après toute autre modification (PhotoCraft #33967)
    std::vector<int> drawnShapeSubpaths() const;
    bool panelPathTarget() const; // Édition › Transformation prend le tracé choisi dans le panneau, quel que soit l'outil (PhotoCraft #29673)
    // Le tracé transformé tel que la boîte le montre (aperçu ; celui de la validation)
    img::Path pathTransformPreview() const;
    // Transformation manuelle des points (#13209, #16902) : les points choisis par la Sélection directe, dans un ou
    // plusieurs sous-tracés, sur un tracé, une forme ou un masque vectoriel ; vide : tout le tracé
    std::vector<std::pair<int, int>> pathTransformKnots() const;
    // Le cadre de ce que la boîte transformerait (x0, y0, x1, y1), sans l'élargir à un pixel
    std::optional<std::array<double, 4>> pathTransformFrame() const;
    // Édition › Transformation des points › Rotation et Symétrie : les points choisis seuls, autour du centre de leur
    // cadre. Faux si aucun point n'est choisi : le préréglage vaut alors pour le tracé ou le calque.
    bool turnPathPoints(img::Turn turn);
    // Édition › Transformation › Rotation et Symétrie, le tracé de travail choisi dans le panneau : lui seul, quel que soit
    // l'outil, autour du centre de son cadre (PhotoCraft #29734). Faux s'il n'est pas visé
    bool turnWorkPath(img::Turn turn);
    // La question des formes dynamiques est ouverte : les commandes qui changent le document attendent la réponse
    // Ctrl + clic droit liste les calques sous le pointeur, avec tous les outils ; la Main choisie n'y zoome pas (PhotoCraft #307,
    // #20622). Ni pendant une transformation ou une saisie, ni avec Espace, dont c'est le zoom
    bool magneticDrawing() const { return magnetic_ != nullptr; } // un contour du Lasso magnétique est en cours
    bool menuPicksLayers() const { return (menuModifiers & Qt::ControlModifier) && !spaceDown_ && !isTransforming() && !isEditingText(); }
    static bool liveShapeQuestionOpen() { return liveQuestions_ > 0; }
    bool isTransforming() const { return session_->isTransforming(); }
    std::vector<img::Rect> layerEdges() const; // Affichage › Afficher › Contours du calque : les cadres montrés
    // L'interpolation que la transformation en cours montre et applique : le choix de la barre d'options, ou Bilinéaire
    // quand le document le grise (RVB 32 bits)
    img::Resample transformMethod() const;
    img::Resample previewMethod() const;
    // Navigation garde les deux parties fixes de la pile entre les mouvements de la boîte.
    QImage navigatorThumbnail(int maxSide, QImage& below, QImage& above);
    // Traits de l'outil Retirer en attente : les appliquer, les abandonner, ou reprendre le dernier (Annuler)
    // Déplacement basé sur le contenu › Transformer en cas de dépôt (canvascontentmove.cpp, PhotoCraft cam_transform) :
    // après le dépôt, une boîte sur la pièce (déplacer, mettre à l'échelle, faire pivoter) ; Entrée, ✓ ou un
    // double-clic dans la boîte calculent le déplacement transformé, Échap ou ⊘ abandonnent tout le déplacement. Le
    // document ne change qu'à la validation ; un aperçu se calcule quand la boîte reste immobile.
    bool contentMoveBoxUp() const { return camBox_.has_value(); }
    // Annuler (-1) et Rétablir (1) portent sur la boîte tant qu'elle est là, jamais sur le document (PhotoCraft #33337)
    bool canStepContentMove(int by) const { return camBox_ && !(by < 0 ? camBox_->undo : camBox_->redo).empty(); }
    void stepContentMove(int by);
    bool beginContentMoveBox(QPoint offset); // false : rien à encadrer
    void commitContentMoveBox();
    void cancelContentMoveBox();
    // Le décalage, l'échelle et la rotation que donne la boîte (ceux que la validation envoie) ; rien sans boîte
    std::optional<std::pair<QPoint, ContentMoveTransform>> contentMovePlacement() const;
    TransformState* contentMoveBox() { return camBox_ ? &camBox_->t : nullptr; }
    void turnContentMoveBox(img::Turn turn); // les boutons de la barre des tâches
    int contentMoveBoxSerial() const { return camBoxes_; } // une autre à chaque dépôt
    bool contentMovePreviewShown() const { return camShown_; }
    void contentMoveBoxEdited(); // la boîte a changé : l'aperçu attend qu'elle se repose
    int removeWaiting() const { return static_cast<int>(removeWaiting_.size()); }
    bool removeLive(); // des traits attendent encore ; abandonnés si l'outil, le calque ou la cible a changé
    bool commitRemove();
    bool cancelRemove();
    bool undoRemove();
    bool holdEnter = false; // un clic dans Propriétés › Transformation garde Entrée au panneau (PhotoCraft #18645)
    // Faux : la boîte reste ouverte, ou Non à la question des formes dynamiques. again : l'étape de Transformer à nouveau
    bool commitTransform(const QString& again = {});
    // L'utilisateur applique la boîte (Entrée, double-clic, barre d'options, barre des tâches, clic qui valide) : comme
    // commitTransform(), mais une boîte dont les coins ne forment plus un parallélogramme sur une forme dynamique pose
    // d'abord la question ; Non annule la transformation. Ce qui valide la boîte en route vers autre chose (outil,
    // calque, document, enregistrement) passe par commitTransform() et ne demande rien (PhotoCraft #25350).
    bool applyTransform();
    void cancelTransform();
    int transformHandleAt(QPointF pos) const { const int part = transformPartAt(pos); return part < 8 ? part : -1; } // tests
    // Edition › Transformation › Répéter : la dernière transformation validée, sur les pixels actuels.
    // samePoint : autour du même point de l'image, sans chercher celui de la nouvelle boîte
    bool repeatTransform(const TransformState& last, bool samePoint = false);
    bool repeatTurn(); // la dernière rotation ou symétrie de calques qui vaut pour ce document, plus récente qu'une boîte
    bool beginContentAwareScale(); // Edition › Echelle basée sur le contenu
    // Déformation : passer d'un mode à l'autre (bouton de la barre d'options), changer la grille ou le style
    void toggleWarp();
    bool canStepWarp(int by) const;
    bool stepWarp(int by);
    void stepFromBar(const QObject* bar) { stepBar_ = bar; } // le temps d'un clic dans la barre des tâches
    void resetWarp(); // bouton Réinitialiser : la grille plane ; une déformation enregistrée est alors retirée à la validation
    void setWarpGrid(int columns, int rows = 0); // sans question ; rows 0 : comme columns
    void warpChanged();      // la barre d'options a changé le style ou ses valeurs
    // Edition › Transformation › Fractionner… : arme le fractionnement (placé au clic suivant) ; Supprimer le
    // fractionnement retire celui du dernier point cliqué, sinon celui du milieu
    void warpSplit(img::WarpSplit how);
    std::optional<size_t> pickedSplitPoint() const; // la seule ancre choisie de la grille, si une ligne y passe
    bool pickedWarpCrossing() const;                // la seule ancre choisie est au croisement de deux lignes, hors du bord
    bool convertWarpAnchor(); // cette ancre passe de lisse à angle, ou l'inverse
    std::vector<size_t> warpSelectedAnchors() const { return warpSelection(); } // ancres choisies de la grille
    // Edition › Déformation de la marionnette (canvaspuppet.cpp) : false si le calque actif ne s'y prête pas ou
    // n'a aucun pixel assez opaque. Les épingles et les options sont dans ToolState::transform.puppet.
    // replace : le filtre dynamique de l'objet actif à rouvrir (−1 : une nouvelle déformation)
    bool beginPuppetWarp(int replace = -1);
    bool isPuppetWarping() const;
    void puppetOptionsChanged();              // mode, densité, extension ou maillage changés dans la barre d'options
    void puppetRemoveAll();                   // Supprimer toutes les épingles
    void puppetRemoveSelected();              // Suppr
    void puppetDepth(int delta);              // profondeur des épingles choisies
    void puppetSetRotation(std::optional<double> degrees); // rotation des épingles choisies (rien : automatique)
    bool puppetUndo();                        // Ctrl+Z pendant la déformation : l'état des épingles d'avant
    bool puppetRedo();
    int puppetPinAt(QPointF pos) const;
    std::optional<std::array<double, 2>> puppetRestPoint(QPointF doc) const;
    void puppetSelect(std::vector<int> selected);
    void puppetSelectAll();
    void puppetAddPin(QPointF doc);
    void puppetSetPins(std::vector<img::PuppetPin> pins, std::vector<int> selected); // un pas annulable
    const img::PuppetMesh& puppetMesh() const { return puppetMesh_; }
    // Edition › Déformation de perspective (canvasperspective.cpp) : plans et mode dans ToolState::transform.perspective
    bool beginPerspectiveWarp(int replace = -1);
    bool isPerspectiveWarping() const;
    void perspectiveSetMode(bool warping);    // Disposition (false) ou Déformation (true)
    void perspectiveStraighten(img::Straighten how);
    void perspectiveRemoveSelected();         // Suppr en mode Disposition
    bool perspectiveUndo();
    bool perspectiveRedo();
    void perspectiveSetPlanes(std::vector<img::PerspectivePlane> planes, int selected); // un pas annulable

    // Redessiner : la vue OpenGL, quand elle existe, est redessinée en entier
    void update();
    void update(const QRect& r);

    // Ce qu'il faut dessiner pour une zone de la vue : rectangle du document et tuiles visibles.
    struct TileQuad {
        std::shared_ptr<const img::Tile> tile; // une répétition du motif peut entre-temps évincer la tuile
        uint64_t key;     // identifie la tuile (niveau et position) pour le cache de textures
        uint64_t version; // change quand la tuile est recalculée
        QRectF source;    // partie utile de la tuile, en pixels de la tuile
        QRectF target;    // où la dessiner, en pixels de la vue
        // Voisines (3 × 3, la tuile au centre) : la carte graphique lit leur bord pour ne pas marquer les jonctions.
        // known distingue une voisine transparente (tuile nulle) d'une voisine absente ou pas encore calculée
        std::array<std::shared_ptr<const img::Tile>, 9> around{};
        std::array<bool, 9> known{};
        uint64_t edges = 0; // change quand l'une des voisines change
    };
    struct Frame {
        QRectF document; // rectangle du document dans la vue
        std::vector<TileQuad> tiles;
        bool smooth = false; // interpolation (sinon pixels nets : 100 % et forts grossissements)
        bool sharp = false;  // pixels agrandis dans une vue tournée : nets, au seul bord adouci par la carte graphique
    };
    Frame frame(const QRect& exposed);
    void setSampling(Frame& f, double exact) const; // exact : pixels de l'écran par pixel des tuiles
    // Une autre image montrée aux couleurs de cette vue (aperçu d'une boîte de filtre, case Aperçu tenue)
    struct OtherPicture {
        img::Document document;
        img::Pyramid tiles;
    };
    std::unique_ptr<OtherPicture> otherPicture(img::Document document);
    // L'image du document (ou other), damier compris, à un autre cadrage que celui de la vue ; origin et scale en pixels
    // logiques du peintre. Les tuiles composées servent aux deux.
    void paintPictureAt(QPainter& p, QPointF origin, double scale, const QRect& shown, OtherPicture* other = nullptr);
    // Fond autour de l'image : gris, ou noir en mode plein écran (comme Photoshop)
    bool hasArtboardPasteboard() const;
    QColor pasteboard() const { return pasteboard_; }
    bool spaceHeld() const { return spaceDown_; }
    void dropSpace() { if (spaceDown_) holdSpace(nullptr); } // relâchée pendant un menu, qui avait le clavier
    // Glisser de l'outil Déplacement qu'un autre document peut prendre (PhotoCraft layer_transfer.rs) : des calques, les
    // pixels sélectionnés, ou l'arrière-plan seul calque de son document
    struct LayerDrag {
        QPointF grab;            // le point du document appuyé
        bool pixels = false;     // les pixels sélectionnés, et non des calques entiers
        uint64_t background = 0; // l'identifiant de l'arrière-plan
        bool offers = false;     // revenu dans son document, il propose sa conversion ; sinon il dit qu'il est verrouillé
    };
    std::optional<QRectF> videoControlsFrame() const;
    std::optional<LayerDrag> layerDrag() const;
    std::optional<QSizeF> layerMarqueeSize() const; // le cadre qui choisit des calques, le temps de son tracé
    void abandonLayerDrag(); // rien n'a bougé, aucune étape
    // Demandé à chaque mouvement et au relâchement d'un tel glisser ; vrai : un autre document l'a pris, et il est abandonné ici
    std::function<bool(QPoint global, bool released, Qt::KeyboardModifiers mods)> layerDragOut;
    // Bordure de l'image : ombre portée, ligne noire d'un pixel d'écran juste autour (PhotoCraft #25949), ou rien
    enum class Border { Shadow, Line, None };
    void setBorder(Border b)
    {
        if (border_ == b) return;
        border_ = b;
        refreshChecker();
    }
    bool showsShadow() const { return border_ == Border::Shadow && !hasArtboardPasteboard(); }
    void setPasteboard(const QColor& c)
    {
        pasteboard_ = c;
        update();
        if (gl_) refreshGl();
    }
    void paintOverlay(QPainter& p, const QRect& exposed, const Frame& picture);
    void paintOverlay(QPainter& p, const QRect& exposed) { paintOverlay(p, exposed, frame(exposed)); }
    bool usesGpu() const { return gl_ != nullptr; }

    QPointF toDoc(QPointF widgetPos) const { return (widgetPos - offset_) / zoom_; }
private:
    QColor pasteboard_{0x19, 0x19, 0x19};
    void refreshGl();
    std::optional<QRectF> editBox_;
    std::function<void(QRectF)> editBoxChanged_;
    int editPart_ = 0;
    QPointF editStart_;
    QRectF editFrom_;
    void paintEditBox(QPainter& p);
public:
    // Image de l'anneau quand c'est le curseur du système, et sa place dans la vue ; vide sinon
    QPixmap brushPointer(QPoint* topLeft = nullptr) const;
    // Ce que montre le pointeur d'un outil de peinture, d'après Préférences › Curseurs, Verr. maj et le trait en cours
    img::BrushPointer brushPointerKind() const;
    bool brushRingTooWide(bool full); // l'anneau cède la place à la croix précise
    // Dégradé dynamique (canvasgradient.cpp, PhotoCraft gradient_ui) : en mode Dégradé, un tracé pose un calque de
    // remplissage Dégradé ; le calque Dégradé choisi montre sa ligne (début, fin, arrêts de couleur, milieux), qui se
    // retouche sur l'image, et un tracé ailleurs le redessine
    bool liveGradientMode() const;   // l'outil Dégradé trace en mode Dégradé ici
    bool liveGradientForced() const; // un calque Dégradé choisi : retouché quel que soit le mode (#12008)
    bool gradientMaskControls() const; // un masque de fusion ciblé (hors calque Dégradé) : Mode et Opacité restent
    int liveGradientLayer() const;   // le calque Dégradé dont la ligne est montrée, ou -1
    using LiveGradientStop = Session::GradientStop;
    bool gradientOpacityStops() const { return tools_->gradientOpacityStops; }
    std::function<void(const QColor&)> stopColorTrial(int layer, int stop) const;
    void setGradientOpacityStops(bool on);
    LiveGradientStop liveGradientSelection() const;
    void setLiveGradientSelection(LiveGradientStop stop);
    // Points d'écran (widget, sans rotation de la vue) des parties de la ligne, pour les tests : début, fin (pour
    // l'angulaire, à 50 points au-delà du cercle), arrêt de couleur i, milieu i
    QPointF liveGradientPoint(int part, int index = -1) const; // part : 0 début, 1 fin, 2 arrêt, 3 milieu, 4 rapport
    void refreshChecker(); // couleurs ou taille du damier changées
    QPointF fromDoc(QPointF docPos) const { return docPos * zoom_ + offset_; }
    // Boîte posée sur l'image par une fenêtre ouverte (Texte › Correspondance de police) : voile autour, cadre et huit
    // poignées. Tant qu'elle est là, les appuis sur la zone de travail sont pour elle (un coin, un côté, l'intérieur) ;
    // changed est appelé à chaque relâchement qui l'a modifiée. Sans boîte : nullopt.
    void setEditBox(std::optional<QRectF> box, std::function<void(QRectF)> changed = {});
    const std::optional<QRectF>& editBox() const { return editBox_; }
    static constexpr double kEditBoxMinSide = 6;  // pixels du document : un côté tiré au-delà de l'autre s'arrête là
    static constexpr double kEditBoxReach = 6;    // points d'écran autour d'une poignée
    // La partie de la boîte sous un point du document : 0 aucune, 1 intérieur, 2 gauche, 3 droite, 4 haut, 5 bas, 6 haut
    // gauche, 7 haut droit, 8 bas gauche, 9 bas droit
    static int editBoxPart(QRectF box, QPointF at, double reach);
    static QRectF editBoxDragged(QRectF from, int part, QPointF by);

protected:
    void inputMethodEvent(QInputMethodEvent* e) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

public:
    Qt::KeyboardModifiers menuModifiers = Qt::NoModifier; // les touches du clic droit, pendant contextMenuRequested
    // Affichage › Comparer avec l'original (canvascompare.cpp)
    bool comparing() const { return compare_.has_value(); }
    bool canCompare() const; // ni plan de travail, ni retouche ouverte
    bool startCompare();
    void endCompare();
    enum class CompareView { LeftRight, TopBottom, Single }; // l'original à gauche, en haut, ou seul (PhotoCraft #28253)
    static CompareView compareView(); // retenue d'une fois sur l'autre
    CompareView compareShown() const { return compare_ ? compare_->view : compareSplits() ? compareView() : CompareView::Single; }
    // Mode ou nombre de bits changé depuis l'ouverture, ou Couleurs indexées et Bitmap : l'original seul (PhotoCraft #28254)
    bool compareConverted() const;
    bool compareSplits() const;
    void setCompareView(CompareView view);
    double comparePosition() const { return compare_ ? compare_->at : -1; } // part de la largeur de la vue, ou de sa hauteur
    void setComparePosition(double share);
    bool compareLineAt(QPointF widgetPos) const;

signals:
    void shiftAddsChanged(bool on); // Maj tenue : le prochain rectangle de sélection s'ajoute
    void compareEndRequested(); // Échap ou Entrée
    void pictureChanged(); // showReady a donné une autre image sans que le document change
    void rolloverChanged(int layer); // calque dont la vue montre le contour au survol (−1 : aucun)
    void penEndChanged(bool eraser); // le stylet a été retourné : bout gomme, ou pointe
    void textEditChanged(); // saisie de texte commencée, finie, ou réglages du texte en cours changés
    void shapeDialogRequested(QPointF docPos); // clic sans glisser avec un outil de forme : « Créer un rectangle »…
    void deletePressed(); // Suppr ou Retour arrière sans sélection, que rien d'autre ne prend : le calque (PhotoCraft)
    void noteCreated(); // l'outil Annotation a posé une note : la fenêtre ouvre le panneau Annotations
    void cloneSourceChanged(); // point source posé ou décalage changé : le panneau Source de duplication se met à jour
    void deleteNoteRequested(int index); // Suppr ou Retour arrière sur la note choisie (outil Annotation)
    void sliceOptionsRequested(); // double-clic sur une tranche : Options de tranche
    void convertBackgroundRequested(); // l'arrière-plan a été tiré avec l'outil Déplacement
    void wandFoundNothing();       // la baguette magique n'a rien laissé de sélectionné
    void marqueeFoundNothing();    // un geste de sélection par un rectangle, une ellipse ou une ligne ne laisse rien
    void lassoFoundNothing();      // un geste du Lasso ne laisse rien
    void lineFoundNothing();       // le Lasso polygonal s'est fini sur une ligne
    void pathSelectionChanged();   // points ou composants de tracé choisis
    void standardScreenRequested(); // Échap sans rien en cours, en plein écran
    void filterNoticeRequested(int notice); // l'avis des filtres dynamiques, une fois le bouton relâché
    void freeTransformRequested(); // poignée des Options de transf. de l'outil Déplacement
    void paragraphSizeRequested(QRectF box); // Alt + glisser d'un cadre de texte : sa taille dans une boîte
    void editMissingFontsRequested(int layer, QPointF docPos, const QStringList& missing); // clic de l’outil Texte
    void editTextRequested(int layer, QPointF docPos); // double-clic sur un texte avec l'outil Déplacement
    void contextMenuRequested(QPointF docPos, QPoint globalPos); // clic droit dans la vue ; ses touches : menuModifiers
    void guideSelectionChanged();
    void rulerPreferencesRequested(); // double-clic sur une règle
    void guidePlaced(const img::Guide& guide, bool fromRuler); // posé depuis une règle, ou déplacé
    void zoomChanged(double zoom);
    void zoomToolUsed(); // l'outil Zoom (ou Ctrl + Espace) a changé le zoom de cette seule vue : « Redimensionner les fenêtres »
    // « Zoom toutes fenêtres », ou Maj à l'appui avec Ctrl ou Alt et la Main (PhotoCraft #27191, #28538) : les autres vues suivent
    void zoomScaled(double factor);                  // un palier
    void zoomScrubbed(double factor, bool first);    // zoom dynamique, depuis le zoom d'avant le geste ; first : il commence
    void zoomFramed(const QRectF& part, bool fill);  // le rectangle tracé, dans le document
    void panned(QPointF docDelta); // en pixels du document : défilement par la Main avec « Défilement de toutes les fenêtres » ou Maj
    void viewAngleChanged(double degrees);
    void activeLayerRevealed(bool openGroups); // calque pris dans l'image : le panneau Calques montre sa ligne, même s'il était déjà actif
    void canvasPressed();
    void canvasReleased();
    void viewChanged(); // zoom, défilement, rotation ou taille de la vue
    void viewColorChanged(); // épreuve et Couleurs non imprimables de la vue
    void textCaretMoved();    // le point d'insertion ou la sélection du texte a bougé, ou les réglages montrés
    void textLayoutChanged(); // le texte en cours de saisie a changé de forme (la barre des tâches le suit)
    void hoverChanged(std::optional<QPointF> docPos); // position du pointeur dans le document (vide : hors de la vue)
    void infoHintChanged();
    void colorPicked(const QColor& color, bool background);
    void message(const QString& text);
    void samplerPlaced(); // un nouveau point d'échantillonnage posé sur l'image
    void objectLayerHint(bool show);
    void brushResized(); // taille, dureté ou opacité changées en glissant sur l'image
    void brushRasterizationRequested(); // la cible doit devenir des pixels, ou un masque peint, avant d'être peinte
    void refused(const QString& text, bool help = false); // help : avec En savoir plus (#12584) ; l'outil ne peut pas peindre : alerte avec OK (PhotoCraft, brush_refusal)
    void transformChanged(); // début, fin ou nouvelles valeurs de la transformation manuelle
    void transformCancelled(); // la transformation manuelle est annulée (Echap)
    void gradientGestureChanged();
    void gestureChanged(); // un geste du pointeur commence ou finit
    void gradientPickerRequested(QPoint globalPos);
    void pasteboardColorPicked(const QColor& color); // Maj + clic du Pot de peinture à côté de l'image
    void toolOpacityRequested(); // Entrée avec le Pinceau ou le Pinceau de sélection : le champ Opacité de la barre
    void showCountsRequested();
    void layerMarqueeChanged(); // le cadre qui choisit des calques commence, change de taille ou s'en va
    void cropMoved(); // le cadre change pendant un glisser ou un réglage du cadre de départ
    void rulerChanged();
    void penDraftChanged(); // le tracé à main levée en cours a changé
    void removeWaitingChanged(int strokes);
    void contentMoveBoxChanged(bool up); // boîte de Transformer en cas de dépôt posée ou retirée
    void rulerMenuRequested(QPoint globalPos);
    void shapeChosen(const img::ShapePreset& shape); // forme prédéfinie déposée hors du document : l'outil la prend
    void moveToolRequested(); // clic sur la partie vide d’un plan de travail
    void artboardToolRequested(); // outil Déplacement : appui sur l'étiquette du nom d'un plan de travail
    void toolOptionsChanged(); // un réglage d'outil a changé sans passer par la barre d'options
    void toolModeKey(int step, img::BlendMode mode); // touche de mode d'un outil de peinture (OptionsBar::pickBlendMode)
    void layerOpacityTyped(int percent, bool fill); // un chiffre tapé avec un outil sans opacité
    void toolColorsChanged();  // couleurs de premier plan et d'arrière-plan posées par un outil (Pinceau de réglage)

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void tabletEvent(QTabletEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void keyReleaseEvent(QKeyEvent*) override;
    void enterEvent(QEnterEvent*) override;
    // Dégradé glissé depuis le panneau Dégradés et déposé sur l'image (canvasgradient.cpp) ; les autres dépôts vont à la fenêtre
    void dragEnterEvent(QDragEnterEvent*) override;
    void dragMoveEvent(QDragMoveEvent*) override;
    bool shapeForTool(QPointF pos) const;
    void dropEvent(QDropEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    enum class Drag { None, RedEye, Pan, Zoom, Paint, Pick, Marquee, Lasso, MoveLayer, MoveSelected, MoveOutline, Gradient, Crop, Perspective, PathEdit, Freeform, Transform, Ruler, Patch, Rotate, Sampler, Quick, Count, Note, SelectBrush, Shape, TextBox, TextSelect, ObjectSelect, Slice, Guide, AdjustObject, FrameEdit, BoardMove, Artboard, TextFrame, Puppet, PerspectiveWarp, BrushResize, ColorHud, PathMarquee, LayerMarquee, BackgroundMove, EditBox, LiveGradient, ContentMoveBox, ShapeBox, TextPath, MoveControl, PathClick, Bucket, RulerZero };
    // Règles, repères, grille et magnétisme (canvasguides.cpp)
    enum SnapKind { SnapGuides = 1, SnapGrid = 2, SnapLayers = 4, SnapSlices = 8, SnapBounds = 16, SnapSelection = 32, SnapAll = 63,
                    SnapCenter = 64 }; // SnapCenter : le centre du document, sans ses bords (SnapBounds les prend tous)
    int guideDrag_ = -1;      // repère glissé ; -1 : nouveau repère tiré d'une règle
    bool guideVertical_ = false, guideFlip_ = false, guideMoved_ = false, guideTurn_ = false; // guideTurn_ : pris avec Alt
    QPointF guideAt_;
    double guideFrom_ = 0; // où était le repère glissé : Échap l'y remet
    std::vector<int> selectedGuides_;
    std::optional<QRectF> selectionTarget() const; // la sélection en cours, si elle attire le geste (PhotoCraft #6290, #28094)
    QPointF perspectiveStart(QPointF press, Qt::KeyboardModifiers mods) const; // où commence un cadre de recadrage de perspective
    bool snapHeld() const { return mods_ & Qt::ControlModifier; } // Ctrl tenu pendant un glisser suspend le magnétisme (PhotoCraft, SnapSuspend)
    bool snapSkips(int layer) const; // calques écartés des cibles pendant le geste
    std::vector<QPointF> boardPoints() const; // la place de départ, redite dans les autres plans de travail (PhotoCraft #28347)
    void appendStartGuides(QPointF delta, size_t others); // les traits sur la place de départ du calque glissé (PhotoCraft #28344)
    void appendBoardGuides(const QRectF& moved);
    size_t boundsGuides_ = 0; // combien des derniers repères commentés sont ceux de la zone de travail
    std::vector<int> movedLayers() const; // ceux que le geste déplace, le contenu des groupes et les calques liés compris
    std::vector<img::Rect> sliceTargets() const; // les tranches qui attirent l'outil actif (PhotoCraft #27954, #27955)
    int snapSkipLayer_ = -1;  // calque déplacé : pas d'aimantation à lui-même
    img::Rect moveBounds_;    // contenu des calques déplacés, à l'appui, tel qu'il s'aimante
    img::Rect moveShown_;     // le même tel qu'il se montre, contour des formes compris : les distances d'une copie (Alt)
    // Cadres d'une forme, gardés tant qu'elle ne change pas
    struct ShapeFrames {
        bool valid = false;
        img::VectorMask mask;
        std::optional<img::ShapeStroke> stroke;
        bool aligned = false, filled = false;
        img::SampleType sample{};
        img::Rect canvas, shown, snaps;
    };
    mutable std::unordered_map<uint64_t, ShapeFrames> shapeFrames_;
    // Cadres des pixels d'un calque, depuis sa place, le temps d'un geste : chaque mouvement les demande plusieurs fois
    struct PixelFrame {
        img::TileBuffer pixels;
        img::Rect frame;
    };
    mutable std::unordered_map<uint64_t, PixelFrame> pixelFrames_;
    img::Rect snapBounds(const img::Layer& l, bool shown = false) const;
    img::Rect movedBounds(bool shown) const;
    // Les lettres d'un texte de point, mesurées une fois par texte ; nul pour un autre calque (PhotoCraft #19858)
    struct TypeFrame {
        std::shared_ptr<const img::TextContent> text;
        std::optional<TypeGuides> guides;
    };
    mutable std::unordered_map<uint64_t, TypeFrame> typeFrames_;
    mutable struct {
        uint64_t layer = 0;
        std::shared_ptr<const img::TextContent> text;
        QRectF rect;
    } textRect_; // cadre du dernier calque de texte mesuré, en pixels du document
    const TypeGuides* typeGuidesOf(const img::Layer& l) const;
    std::optional<TypeGuides> moveType_; // le texte de point que le glisser déplace seul, à l'appui
    // Où un calque aimante : at, et l'étendue lo à hi de son repère commenté
    struct SnapStop {
        double at, lo, hi;
    };
    std::vector<SnapStop> snapStops(const img::Layer& l, bool vertical) const;
    bool fillsCanvas(const img::Layer& l, const QRectF& r) const; // magnétisme activé, et r couvre tout le canevas
    bool snapsTo(int layer) const; // ce calque, ou ce plan de travail, est une cible
    std::optional<QRectF> snapObject(const img::Layer& l) const; // son cadre, pour les intervalles égaux
    QPointF snapMovedType(QPointF delta) const;
    mutable std::vector<QLineF> typeLines_; // les repères commentés du texte déplacé
    std::vector<QRectF> alignedBoards_;     // plans de travail alignés sur celui qui se déplace, et lui (PhotoCraft #25459)
    // Les places de départ des calques d'un groupe, ou de plusieurs calques, qu'on glisse à 100 % (PhotoCraft #28346)
    void captureStartFrames();
    void appendStartLines(const QRectF& start, const QRectF& moved, size_t others, bool notBottomOnTop);
    std::vector<QRectF> startFrames_;
    bool startPulls_ = false;               // elles attirent : seulement des groupes
    std::vector<QRectF> movedBoards_;       // ceux que le glisser emporte, à l'appui
    void alignBoards(QPointF delta);
    // Pinceau de réglage : le calque à peindre (celui de réglage actif du même réglage, ou un nouveau), ses couleurs ;
    // faux si le réglage n'est pas fait. finishAdjustObject : « Choisir un objet » au relâchement
    bool adjustmentBrushPrepare();
    // Outil Image : le cadre tracé, autour du calque actif s'il a une image sous la forme ; cadres vides en pointillés
    void commitFrame(const img::Path& outline);
    void paintFramePlaceholders(QPainter& p);
    static void paintShadow(QPainter& p, const QRectF& document, const QRect& exposed);
    void paintArtboardPasteboard(QPainter& painter, const QRect& exposed);
    void paintArtboards(QPainter& p);
    struct BoardDrag {
        uint64_t uid = 0;
        int part = -1; // 0..7 poignées, 8..11 boutons « + », depuis le haut dans le sens horaire
        QRect from, preview;
        bool copy = false;
    } boardDrag_;
    int activeArtboard() const;
    int artboardPartAt(QPointF pos) const;
    int artboardLabelAt(QPointF pos) const;
    void artboardCursor(QPointF pos);
    void artboardPress(QPointF pos, Qt::KeyboardModifiers mods);
    void artboardDrag(QPointF pos, Qt::KeyboardModifiers mods);
    void artboardRelease();
    void addArtboardBeside(int board, int side, bool copy);
    bool artboardKey(QKeyEvent* e, QPoint delta);
    int boardMove_ = -1;
    QPoint boardMoved_;
    bool boardCopy_ = false; // glissé par son nom avec Alt : une copie au relâchement
    bool boardLocked_ = false; // verrouillé : rien ne bouge, une alerte le dit au relâchement (PhotoCraft #33171)
    struct FrameDrag {
        enum Kind { Outline, Image, Transform } kind = Outline;
        int layer = -1, part = -1;
        QRectF from, preview;
        QPoint delta;
        std::unique_ptr<img::Document> shown;
    } frameDrag_;
    mutable std::optional<QRectF> frameContentBox_;
    static QPointF boxHandle(const QRectF& box, int i);
    static QPointF handleDirection(int part); // vers où tire la poignée `part` d'une boîte, depuis le coin haut gauche, sens horaire
    Qt::CursorShape resizeShape(QPointF direction) const; // direction dans le document
    // Cadre et pastilles de rayon des formes choisies (canvasshapebox.cpp)
    struct ShapeBox {
        size_t first = 0; // premier sous-tracé encadré ; 0 : tout le tracé
        std::vector<int> layers;
        int path = -1;                      // l'ellipse du tracé de travail, au lieu de calques : l'indice du tracé
        QRectF bounds;                      // des tracés, en pixels du document
        std::optional<img::LiveShape> line; // trait dynamique seul avec l'outil Trait
    };
    struct CornerWidget {
        int layer = -1, corner = 0;
        QPointF at, step; // à l'écran ; déplacement par unité de rayon, en pixels du document
        double radius = 0;
    };
    struct ShapeBoxDrag {
        struct Shape {
            int layer;
            img::LiveShape was, now;
        };
        int part = -1;
        bool moved = false;
        QPointF press, screen;
        ShapeBox box;
        img::Affine map;
        std::optional<img::LiveShape> line; // le trait dont une extrémité ou un côté est tiré ; vide : inchangé
        bool turned = false;                // passé de l'autre côté de lui-même
        CornerWidget grabbed;
        std::vector<Shape> shapes;
        double radius = 0;
    } shapeDrag_;
    // Le composant qu'un outil de forme vient d'ajouter à une forme : ses sous-tracés, les derniers du tracé (PhotoCraft #34018)
    struct AddedComponent {
        uint64_t layer = 0;
        size_t first = 0, end = 0;
    } addedComponent_;
    uint64_t placedCustomShape_ = 0; // calque que l'outil Forme personnalisée vient de placer : le seul encadré avec lui
    bool shapeCornersShown() const;
    bool shapePaintsChannel() const;
    bool clickInActiveShape(QPointF docPos) const;
    std::optional<ShapeBox> shapeBox() const;
    std::optional<ShapeBox> workEllipse() const;
    static int lineEndPart(const std::array<double, 2>& end, const std::array<double, 2>& other);
    std::vector<CornerWidget> cornerWidgets(bool all = false) const; // `all` : aussi sur les calques qu'un outil de forme recouvre
    bool shapeDrawsOver(int layer) const; // calque masqué ou tout verrouillé : l'outil de forme y trace une nouvelle forme
    int shapeBoxPartAt(QPointF pos) const;
    bool shapeBoxPress(QPointF pos, Qt::KeyboardModifiers mods);
    void shapeBoxDrag(QPointF pos, Qt::KeyboardModifiers mods);
    void shapeBoxRelease();
    void shapeBoxCancel();
    std::optional<QCursor> shapeBoxCursor(QPointF pos) const;
    void paintShapeBox(QPainter& p);
    // Texte sur un tracé (canvastextpath.cpp). Ce que ferait un clic de l'outil Texte : sur ce tracé, ou dans cette forme
    struct TextPathTarget {
        bool area = false;
        img::Path path;
        double start = 0;
    };
    std::optional<TextPathTarget> textPathTarget(QPointF doc) const;
    QCursor typeCursor(QPointF pos) const;
    // Repères du calque de texte actif ; le tracé dans son propre sens, dans l'espace du texte
    struct TextPathMarks {
        int layer;
        img::PathFrame track;
        img::TextPathRange range;
        QTransform toDoc, fromDoc;
        bool locked;
        double arc(double s, bool flip) const; // une longueur d'une place, dans le sens du tracé, et inversement
    };
    std::optional<TextPathMarks> textPathMarks() const;
    std::pair<QPointF, QPointF> textPathPoint(const TextPathMarks& k, double s, bool flip) const;
    std::optional<img::TextPathGrab> textPathGrabAt(const TextPathMarks& k, QPointF pos, bool* either = nullptr) const;
    double textPathAcross(const TextPathMarks& k, double arc, QPointF pos) const; // écart au tracé à l'écran, avec son côté
    struct TextPathDrag {
        TextPathMarks marks; // à l'appui
        img::TextPathGrab grab;
        bool either; // repères confondus : le premier mouvement choisit
        double previous, by;
        bool side, flipped, moved;
        QPointF press;
    };
    std::optional<TextPathDrag> textPathDrag_;
    std::optional<std::pair<uint64_t, img::TextPathGrab>> textPathHeld_; // calque (uid) et repère pris en dernier : les flèches le déplacent, Tab passe au suivant
    static QPoint arrowDelta(const QKeyEvent* e); // une flèche : 1, ou 10 avec Maj
    static bool componentArrow(const QKeyEvent* e);
    std::optional<TextPathMarks> heldTextPath() const;
    bool textPathNudge(const QKeyEvent* e, bool apply);
    bool textPathStep(const QKeyEvent* e, bool apply); // Tab, Maj + Tab, Échap
    bool textPathPress(QPointF pos, Qt::KeyboardModifiers mods);
    void textPathMove(QPointF pos);
    void textPathRelease();
    void textPathCancel();
    void paintTextPath(QPainter& p);
    QRectF frameBox(int frame) const;
    int framePartAt(QPointF pos) const;
    void frameCursor(QPointF pos);
    void framePress(QPointF pos, Qt::KeyboardModifiers mods);
    void frameDrag(QPointF pos, Qt::KeyboardModifiers mods);
    void frameRelease();
    void cancelFrameDrag();
    bool frameDoubleClick(QPointF pos);
    bool frameKey(QKeyEvent* e, QPoint delta);
    bool frameTransform_ = false; // la transformation de l'image se valide au relâchement
    void finishAdjustObject();
    // Touches de chiffre : le premier d'une paire, s'il est assez récent
    struct FirstDigit {
        int digit;
        bool second;
        qint64 at;
    };
    std::optional<FirstDigit> firstDigit_;
    bool digitKey(const QKeyEvent* e);
    bool takesBlendKey(const QKeyEvent& e) const; // une touche de mode de fusion
    bool blendKey(const QKeyEvent* e);
    void layerBlendKey(int step, std::optional<img::BlendMode> letter, bool single);
    QString adjustmentLabel_; // état d'historique du trait : « Nouveau calque de réglage » ou « Pinceau de réglage »
    RulerTicks shownTicks(bool top) const;
    int rulerAt(QPointF pos) const; // 0 : aucune, 1 : en haut, 2 : à gauche, 3 : le coin
    int guideAt(QPointF pos) const;
    bool grabsGuides(Qt::KeyboardModifiers mods) const;
    bool guidePress(QPointF pos, Qt::KeyboardModifiers mods);
    void guideMove(QPointF pos, Qt::KeyboardModifiers mods);
    void guideRelease(QPointF pos);
    QPointF rulerZeroAt(QPointF pos, Qt::KeyboardModifiers mods) const; // où le point zéro des règles tombe, tiré depuis leur coin
    double onRulerTick(double v, bool vertical) const;
    bool guideVerticalNow() const;
    double guidePosition(QPointF docPos, Qt::KeyboardModifiers mods) const;
    std::optional<double> snapValue(double v, bool vertical, int kinds, const std::vector<Reach>& along = {}) const;
    QPointF snapMove(QPointF delta) const;
    int drawnSnapKinds() const; // ce qui aimante un point, ou le cadre que l'on dessine, avec l'outil en main
    // Déplacement by d'un cadre tracé, corrigé pour qu'un bord ou le centre se pose sur la cible la plus proche de chaque axe
    QPointF snapBox(const QRectF& box, QPointF by, int kinds) const;
    QPointF snapTransformMove(QPointF by, Qt::KeyboardModifiers mods) const;
    // Une poignée d'échelle tirée depuis fixed : le point où elle se pose ; path : sa droite, quand elle n'en sort pas
    QPointF snapTransformHandle(QPointF at, QPointF fixed, QPointF path, bool edge) const;
    bool transformSnaps(Qt::KeyboardModifiers mods) const;
    // Barre d'espace pendant un tracé : le pointeur, le cadre et ses deux coins à la prise
    struct SpaceMove {
        QPointF pointer, start, end;
        QRectF box;
    };
    std::optional<SpaceMove> spaceMove_;
    bool moveDrawn(QPointF to, QPointF& start, QPointF& end, const std::function<QRectF()>& box);
    int wheelRest_ = 0; // la part d'un cran de molette pas encore comptée (Maj)
    bool pageKey(const QKeyEvent* e); // Page haut, Page bas, Origine et Fin sur l'image
    bool useEqualGaps() const;
    bool showEqualGaps() const;
    void appendLayerTargets(std::vector<QRectF>& targets, bool movingLayer) const;
    // Repères commentés : alignement des bords et du centre avec les calques visibles et le document
    void updateSmartGuides(QPointF delta);
    void showAlignmentGuides(QRectF bounds, bool movingLayer, std::vector<QRectF> targets = {}, bool point = false);
    void pathAlignmentGuides(const img::Path& path, bool editing);
    void transformAlignmentGuides(Qt::KeyboardModifiers mods, QPointF grabbed); // les lignes où se pose la boîte, ou sa poignée
    bool transformOnPixels() const; // une forme ou un tracé, que la préférence garde sur les pixels entiers
    void setDraggedTransform(TransformState t); // la boîte que donne un glisser, sur la grille de pixels au besoin
    void paintSmartGuides(QPainter& p);
public:
    static void drawSmartGuide(QPainter& p, QPointF a, QPointF b, QColor color, bool centred); // centred : carte graphique
private:
    std::vector<QLineF> smartGuides_; // en pixels du document
    std::vector<QLineF> smartGaps_;   // les intervalles égaux sur chaque axe
    void paintGrid(QPainter& p, const QRect& exposed);
    void paintPixelGrid(QPainter& p, const QRect& exposed);
    const Frame* gridPicture_ = nullptr; // l'image sous la grille de pixels, le temps d'un dessin
public:
    // Ce que montrent les repères commentés autour des distances : leurs traits, le cadre commun des calques choisis et
    // celui de ce qui est mesuré (vides : rien)
    struct SmartMeasure {
        std::vector<QLineF> lines;
        std::vector<QLineF> dots; // prolongements en pointillé
        QRectF selected;
        std::vector<QRectF> outlines;
        bool toCanvas = false;
    };
    SmartMeasure smartMeasure() const;
    std::vector<QLineF> smartDistances() const { return smartMeasure().lines; }
    // L'étiquette d'une distance, dans l'unité des règles, écrite comme la région du système (PhotoCraft #28935)
    QString smartLabel(QLineF gap) const { return rulerLength(gap.length(), gap.dy() != 0, 0); }
    const std::vector<QLineF>& smartGaps() const { return smartGaps_; }
    const std::vector<QLineF>& smartGuides() const { return smartGuides_; } // pour les tests
    const std::vector<QRectF>& alignedBoards() const { return alignedBoards_; }
private:
    void paintLayerEdges(QPainter& p);
    void paintTileBounds(QPainter& p);
    void paintGuides(QPainter& p);
    void paintRulers(QPainter& p);
public:
    // Affichage › Règles, Afficher › Repères / Grille, Verrouiller les repères, Magnétisme et ses cibles, et les
    // préférences de couleur et de style
    void setCurrentView(bool on) // vue du document actif
    {
        if (std::exchange(currentView_, on) != on) update();
    }
    bool currentView_ = true;
    void setExtras(const ViewExtras& e)
    {
        const bool cursors = e.prefs.otherCursors != extras_.prefs.otherCursors;
        const bool rulers = e.rulers != extras_.rulers;
        extras_ = e;
        if (rulers) { // la vue se rétrécit d'autant et garde son centre
            followSize();
            emit viewChanged();
        }
        session_->setGuideColor(e.prefs.guideColor);
        // Un repère qui ne se dessine plus ne reste pas choisi (PhotoCraft #26787)
        const auto& guides = session_->doc().guides;
        if (std::erase_if(selectedGuides_, [&](int i) { return !e.guides || size_t(i) >= guides.size() || !guidePlace(guides[size_t(i)]); })) emit guideSelectionChanged();
        if (cursors) updateCursorShape(); // les curseurs de peinture, eux, suivent à chaque image
        update();
    }
    const ViewExtras& extras() const { return extras_; }
    QPointF snapPoint(QPointF docPos) const; // point aimanté, en pixels du document
    const std::vector<int>& selectedGuides() const { return selectedGuides_; }
    void clearSelectedGuides()
    {
        selectedGuides_.clear();
        emit guideSelectionChanged();
        update();
    }
private:
    ViewExtras extras_;
    // Tranches (canvasslices.cpp)
    enum class SliceDrag { None, Create, Move, Resize };
    SliceDrag sliceDrag_ = SliceDrag::None;
    QPointF sliceStart_, sliceEnd_, slicePress_; // slicePress_ : l'appui, avant l'aimantation
    QPoint sliceLast_;
    QRect sliceOrig_;
    std::vector<img::Slice> sliceBefore_; // toutes, à l'appui : Échap les remet
    int sliceHandle_ = -1;
    bool sliceMoved_ = false;
    Qt::KeyboardModifiers sliceMods_;
    bool showSlices_ = false; // Affichage › Afficher › Tranches
    bool sliceToolActive() const;
    bool sliceSelectMode(Qt::KeyboardModifiers mods) const;
    QRectF sliceScreenRect(const QRect& r) const;
    int sliceHandleAt(QPointF pos) const;
    std::optional<img::ResolvedSlice> sliceUnder(QPointF docPos) const; // que l'outil peut choisir
    bool sliceClicked() const; // l'outil Tranche a cliqué, sans tracer
    bool slicePress(QPointF pos, Qt::KeyboardModifiers mods);
    void sliceMove(QPointF pos);
    void sliceRelease();
    bool sliceKey(QKeyEvent* e);
    bool sliceDoubleClick(QPointF pos);
    QRect sliceDragRect() const;
    void paintSlices(QPainter& p);
    // Outil Déplacement et flèches : les pixels sélectionnés (ou qui flottent) se déplacent ; un appui, dans la sélection seulement
    bool moveTakesPixels() const;
    // Outil Déplacement : le plan de travail dont l'étiquette du nom prend l'appui en pos, ou -1
    int moveLabelBoard(QPointF pos) const;
    bool moveOverEmptyBoard(QPointF pos) const; // zone vide d'un plan de travail, où la sélection automatique ne prend rien
    bool moveOverLabel() const;
    bool moveShowsHead(Qt::KeyboardModifiers held) const; // la pointe de flèche pleine, avec Ctrl
    bool moveShowsArrow() const;                // la flèche simple de l'outil Déplacement, au dernier point survolé
    // Outil Déplacement, « Options de transf. » : cadre du calque actif et ses poignées
    static constexpr int kMoveControlTurn = 9; // la bande de rotation, autour de la boîte
    int moveControlAt(QPointF pos) const;
    bool onMoveControlsLine(QPointF pos) const;
    QPointF transformGrab_; // de l'appui à la poignée prise par sa bande, dans le document
    int moveControl_ = -1; // la poignée appuyée, avant le premier mouvement
    void paintMoveControls(QPainter& p);
    bool objectControlsHidden_ = false;
    void updateHoverOutline();
    int cycledLayer(QPoint at) const;
public:
    void setShowSlices(bool on)
    {
        showSlices_ = on;
        update();
    }
    // Maj tenue avec un outil de peinture : la ligne que tracera le clic, de la fin du dernier trait au pointeur (écran)
    std::optional<QLineF> linePreview() const;
    QString resizeText() const; // valeurs montrées pendant Alt + glisser droit
private:
    bool shiftHeld_ = false;
    bool altHeld_ = false;
    std::optional<QPointF> exactOffset_; // pendant une peinture : offset_ avant de poser l'image sur un pixel entier (Painted)
    // Gestes du bouton droit avec Alt (canvasgestures.cpp) : taille de la forme, sélecteur de couleurs sur l'image
    enum class ResizeLevel { Hardness, Opacity, Tolerance, None };
    ResizeLevel resizeLevelFor(const img::BrushSettings& b) const;
    ResizeLevel resizeLevel_ = ResizeLevel::Hardness;
    std::optional<img::BrushResize> resize_;
    std::pair<float, float> resizeStart_; // diamètre, dureté ou opacité exactes du départ
    QPointF resizeAnchor_, hudAt_, hudPos_;
    bool resizeCtrl_ = false;             // commencé par Ctrl + Alt + glisser gauche
    bool rightTaken_ = false;             // l'appui droit a servi : pas de menu
    QPointer<ColorHud> hud_;
    bool gesturePress(QPointF pos, Qt::MouseButton button, Qt::KeyboardModifiers mods);
    void resizeBrush(QPointF pos, Qt::KeyboardModifiers mods);
    void pickHud(QPointF pos);
    void gestureRelease();
    void paintBrushResize(QPainter& p);
    void holdShift(bool held);
    void holdAlt(bool held); // Maj + Alt règle ou prélève : la ligne de Maj se cache
    // Refus d'un outil, nommé : « Impossible d'utiliser l'outil …, car … »
    enum class Refusal { Hidden, Locked, Group, SourceGroup, TargetGroup, Content, NoLayer, Dynamic, Several };
    void refuse(Tool tool, Refusal why);
    bool awaitsPixels() const;
    bool asksPixels(const img::Layer& layer, bool eraserTip);
    bool pixelsForDrop(QPoint offset);
    bool ownPalette() const;
    // Sélection d'objet : glisser en cours (document), points du lasso, mode de sélection au départ
    QPointF objStart_, objEnd_;
    std::vector<QPointF> objPoints_;
    img::Mask::Op objOp_ = img::Mask::Op::Replace;
    void finishObjectSelect();
    void objectNotFoundAlert();
    // Saisie de texte (canvastext.cpp) : s est le texte en cours, caret et anchor les bornes de la sélection
    struct TextEdit {
        int layer = -1;       // calque de texte modifié ; -1 pour un masque de texte
        bool isNew = false;   // calque créé par ce clic : supprimé si le texte reste vide
        bool stepped = false; // modifié depuis son ouverture
        bool shown = false;   // ouverte par une recherche : validée telle quelle, elle ne fait jamais d'étape
        bool had = false;     // il y avait du texte à son ouverture
        bool mask = false;    // Masque de texte : la sélection prendra la forme du texte
        img::TextContent t;
        QString s;
        int caret = 0, anchor = 0;
        img::Mask::Op op = img::Mask::Op::Replace; // masque : touches tenues à l'appui qui l'a commencé
        QList<spell::Misspelling> errors;
        QSet<QString> warnedLanguages; // une notification par langue et par saisie
        QString firstName; // calque neuf : « Calque N », jusqu'à la première validation
        // États précédents et annulés (Ctrl + Z, Ctrl + Maj + Z), réglages compris
        struct State {
            img::TextContent t;
        };
        std::vector<State> undo, redo;
        QString pasteUndo; // nom temporaire dans Édition, sans renommer le calque dans l'historique
        QElapsedTimer deleting; // dernier Ctrl + Retour arrière d'une suite, qu'Annuler rend d'un coup
        // Police, corps… choisis au point d'insertion, sans sélection : pour les seuls caractères tapés là
        std::optional<img::CharPatch> pending;
        int pendingAt = 0;
        // Extras pendant la saisie : la sélection sans surbrillance et le texte de ce moment, dont la ligne se cache
        struct HiddenMarks {
            std::optional<std::pair<int, int>> selection;
            QString text;
        };
        std::optional<HiddenMarks> marks;
        // Ce qu'une méthode de saisie compose (japonais, chinois, touches mortes), déjà dans le texte
        struct Composing {
            int at;
            QString text;
            std::optional<img::CharPatch> pending; // style choisi au point d'insertion, rendu si la composition est abandonnée
        };
        std::optional<Composing> composing;
        std::optional<QPointF> pivot; // centre de rotation déplacé, dans l'espace du texte
    };
    static constexpr int kTextPivot = 30; // sa partie du cadre
    QPointF textPivot() const;
    bool textDragIsClick() const; // le glisser de l'outil Texte ne trace pas de cadre
    void syncTextMarks();
    const uint64_t serial_ = [] { static uint64_t last = 0; return ++last; }();
    double textPoints() const; // points d'un pixel du document (img::pointsPerPixel)
    std::optional<float> textSize_; // corps choisi dans ce document, en points
    std::optional<TextEdit> text_;
    std::shared_ptr<TextLayoutInfo> textLayout_;
    // Aperçu de police : la vue seule voit cette copie du document, dont les tuiles non modifiées restent partagées.
    struct FamilyPreview {
        QString requested;
        std::optional<img::ParaPatch> paragraphs; // à la place d'une police
        QColor color;                             // de même, valide
        uint64_t revision = 0;
        bool rendering = false;
        std::unique_ptr<img::Document> shown;
        std::shared_ptr<TextLayoutInfo> layout;
        QRect damage;
    } familyPreview_;
    // Transformation manuelle d'un texte agrandi : ses lettres, redessinées à l'échelle de la boîte après chaque geste
    struct SharpType {
        std::shared_ptr<const img::TextContent> of;
        QRect rect;
        int scale = 1; // celle demandée
        QImage image;
    } sharpType_;
    QImage movingImage(const QTransform& world); // l'image flottante, plus fine s'il le faut ; couvre floatingRect()
    void renderFamilyPreview();
    void clearFamilyPreview();
    QTimer caretTimer_;
    bool caretOn_ = true;
    QPointF textStart_, textEnd_; // glisser d'un cadre de texte (document)
    Qt::KeyboardModifiers textMods_, textLive_; // à l'appui ; en ce moment
    QTimer alternatesTimer_;                          // Variantes de glyphes : une seconde après le glisser qui sélectionne un caractère
    QPointer<class GlyphAlternatesFlyout> alternates_;
    void showGlyphAlternates(int at, bool picks); // du caractère at ; picks : un clic pose la variante
    void closeGlyphAlternates();
    bool textSnapX_ = false, textSnapY_ = false; // coin du cadre aimanté sur cet axe
    bool textAfterCommit_ = false, textMoved_ = false; // Maj + clic qui a validé un texte : un glisser ne fait alors rien
    bool textPress(QPointF pos, Qt::KeyboardModifiers mods);
    void textMove(QPointF pos, Qt::KeyboardModifiers mods);
    // Cadre du texte en cours : déplacé d'un appui un peu hors du texte, ou transformé avec Ctrl (échelle, rotation), sans finir la saisie
    struct TextFrameDrag {
        int part = 8; // 0…7 : poignées depuis le coin haut gauche, sens horaire ; 8 : déplacer ; 9 : tourner ; 10…17 : textBoxHandleAt
        std::array<double, 6> start{};
        QSizeF box; // celui du texte de paragraphe à l'appui
        QPointF press;
        bool moved = false;
    } textFrame_;
    QRectF textFrameRect() const; // espace du texte
    static QRectF textFrame(const img::TextContent& t, const TextLayoutInfo& info);
    int textFramePartAt(QPointF pos) const; // −1 : hors du cadre et de sa zone de rotation
    bool textFramePress(QPointF pos, bool whole);
    void textFrameMove(QPointF pos, Qt::KeyboardModifiers mods);
    // Texte de paragraphe : ses poignées changent le cadre, et les lignes se recomposent. Un cadre trop petit pour son texte a un
    // « + » dans son coin bas droit, plus grand (PhotoCraft #8311)
    int textBoxHandleAt(QPointF pos) const; // 0…7, comme part ; −1 : aucune
    bool textBoxOverflows() const;
    void textBoxResize(QPointF pos, Qt::KeyboardModifiers mods);
    void paintTextBoxHandles(QPainter& p, const QTransform& m) const;
    bool textMoveKeyHeld() const; // Ctrl avec un outil Texte : outil Déplacement, ou cadre du texte en cours
    void newText(const QRectF& box); // au relâchement ; box vide : un texte de point au point d'appui
    void textRelease();
    QRectF textBoxRect() const; // le cadre tracé, tel quel
    bool textKey(QKeyEvent* e);
    bool textOverride(QKeyEvent* e) const;
    void startText(img::TextContent t, int layer, bool isNew, int caret);
    void textEdited(); // après une modification du texte : mise en page et calque
    void pushTextUndo(); // avant une modification
    void nameTextPaste(const QString& label);
    void insertText(const QString& s, bool typed = false, const std::function<img::CharPatch(const img::CharStyle&)>& change = {});
    std::pair<int, int> selectedGlyphRange() const;
    void insertText(const img::TextContent& styled);
    void detectList();
    void replaceText(int from, int to, const QString& with); // text_->s et ses styles
    void setPendingStyle(const img::CharPatch& p);
    const img::CharPatch* pendingStyle() const { return text_ && text_->pending && text_->caret == text_->anchor && text_->caret == text_->pendingAt ? &*text_->pending : nullptr; }
    std::pair<size_t, size_t> textBytes() const; // la sélection, en octets
    const img::Layer* newTextModel() const; // calque de texte dont un clic reprend la police, le style et le corps
    void stepTextSize(int by);
    bool textStyleKey(QKeyEvent* e);
    void textCaretTo(int index, bool extend);
    int textIndexAt(QPointF widgetPos) const;
    bool inWarpedText(QPointF widgetPos) const;
    QLineF drawnCaret() const;
    int textLayerAt(QPointF docPos) const;
    double textDistance(const img::TextContent& t, const img::Layer* l, QPointF docPos) const;
    QTransform textToWidget() const;
    void paintTextEdit(QPainter& p, const QRect& exposed, const Frame& picture);
    void paintSpelling(QPainter& p, const TextLayoutInfo& layout) const;
    void selectTextWord(QPointF widgetPos);
    int textClick(QPointF widgetPos, bool doubled); // le rang de ce clic dans une suite de clics au même endroit, 1 à 5
    void selectTextRun(QPointF widgetPos, int clicks);
    struct TextClicks {
        QElapsedTimer since;
        quint64 stamp = 0;
        QPointF at;
        int count = 0;
    } textClicks_;
    // Outils de forme : départ et fin du glisser (document), touches pendant le glisser
    QPointF shapeStart_, shapeEnd_;
    Qt::KeyboardModifiers shapeMods_;
    std::optional<std::pair<img::Path, size_t>> drawnWork_; // tracé de travail laissé par un outil de forme, et le premier sous-tracé ajouté
    std::optional<img::PathOp> shapePressOp_; // Maj, Alt, Maj + Alt au début du glisser : Combiner, Soustraire, Intersection
    img::Path draggedShape(std::optional<img::LiveShape>* live = nullptr) const; // la forme du glisser en cours (Maj : carré, cercle, 45° ; Alt : depuis le centre)
    std::unique_ptr<img::SelectionBrushStroke> selectBrushStroke_;
    void addSelectionDab(QPointF p, bool endpoint = false);
    void paintSelectionTint(QPainter& p, const QRect& exposed);
    bool shapeAltPicks(QPointF pos, Qt::KeyboardModifiers mods) const;
    bool pickFill_ = false;        // Alt avec un outil de forme : la couleur prélevée va aussi au Fond de l'outil
    void pickStart(QPointF pos);
    CanvasWidget* viewUnder(QPointF at) const; // une autre vue, au-dessus de celle-ci au point at de la vue
    void paintSamplingRing(QPainter& p) const;
    bool pickOther_ = false;       // la Pipette, glissée, est au-dessus d'une autre vue
    bool pickingShown_ = false;    // la fenêtre se dessine pour la Pipette, sans l'anneau
    std::array<QColor, 2> pickBefore_; // premier et arrière-plan d'avant l'appui
    QColor picked_;                // la dernière couleur prélevée par ce geste
    QPointF pickAt_;               // dans la vue
    bool pickBackground_ = false;  // Pipette : la couleur prélevée va à l'arrière-plan
    bool gradientStarted_ = false; // Dégradé : le pointeur s'est éloigné de l'appui
    // Dégradé dynamique : le tracé en cours (gradientLive_), le calque qu'il redessine (gradientRedraw_) ou celui qu'il
    // crée (gradientMade_, sans état d'historique jusqu'au relâchement), la première ligne retenue (Échap la garde pour
    // un nouveau calque, #17522), le pointeur précédent (la barre d'espace déplace la ligne)
    bool gradientLive_ = false, gradientNewLine_ = false;
    int gradientRedraw_ = -1, gradientMade_ = -1;
    std::shared_ptr<const img::FillContent> gradientBase_;
    std::optional<std::pair<QPointF, QPointF>> gradientFirst_;
    QPointF gradientPointer_;
    enum class LivePart { None, Line, Start, End, Radius, Ratio, Stop, Midpoint, Add, Sample };
    struct LiveHit {
        LivePart part = LivePart::None;
        int index = -1;
    };
    struct LiveDrag {
        LiveHit hit;
        int layer = -1;
        img::FillContent base;
        img::Rect frame{};
        QPointF origin;       // appui, en points d'écran
        bool moved = false;   // le pointeur s'est éloigné de l'appui
        bool torn = false;    // l'arrêt tiré est arraché de la ligne
        std::optional<float> midpointTurn; // angulaire : la position du milieu déroulée d'un passage à l'autre
        std::optional<img::FillContent> edited; // le dernier dégradé montré
    };
    LiveDrag liveDrag_;
    uint64_t liveRatioLayer_ = 0;
    LiveHit liveFocus_;   // la dernière partie appuyée : les touches agissent sur elle
    LiveHit liveHit(QPointF pos) const;
    bool livePress(QPointF pos, Qt::KeyboardModifiers mods);
    void liveMove(QPointF pos, Qt::KeyboardModifiers mods);
    void liveRelease();
    bool liveDoubleClick(QPointF pos);
    bool liveKey(QKeyEvent* e);
    bool gradientPickerKey(const QKeyEvent* e) const;
    void paintLiveGradient(QPainter& p);
    void gradientDrawMove(QPointF pos, Qt::KeyboardModifiers mods);
    void gradientDrawRelease();
    void gradientDrawCancel(bool escape);
    bool gradientDrawRight();
    void liveGradientPreview(QPointF from, QPointF to);
    void liveGradientCommit(int layer, const img::FillContent& f, const QString& label, bool always = false, int parts = 0, const img::FillContent* before = nullptr);
    QCursor liveCursor(QPointF pos) const;
    std::optional<QPointF> selectBrushEnd_; // fin du trait précédent (Maj + clic : trait droit depuis elle)
    std::optional<std::pair<int, int>> countAt(QPointF pos) const; // repère de comptage sous le pointeur (groupe, rang)
    void paintCounts(QPainter& p);
    int noteAt(QPointF pos) const; // annotation sous le pointeur, -1 sinon
public:
    int samplerAt(QPointF pos) const; // échantillon sous le pointeur (vue), -1 sinon
    int noteAtDoc(QPointF docPos) const { return noteAt(fromDoc(docPos)); }
private:
    void paintNotes(QPainter& p);
    int noteDrag_ = -1;
    QPointF noteGrab_;
    bool noteMoved_ = false;
    bool showNotes_ = true;
    bool showTargetPath_ = true; // Affichage › Afficher › Tracé cible
    bool showCounts_ = true;
public:
    void setShowTargetPath(bool on)
    {
        showTargetPath_ = on;
        update();
    }
    void setShowNotes(bool on)
    {
        showNotes_ = on;
        update();
    }
    void setShowCounts(bool on)
    {
        showCounts_ = on;
        update();
    }
private:
    std::pair<int, int> countDrag_{-1, -1}; // {-1, -1} : un repère neuf, posé au relâchement
    img::Mask::Op quickOp_ = img::Mask::Op::Replace;
    bool paintCursorBlocked() const;
    bool bucketsPasteboard(QPointF pos, Qt::KeyboardModifiers mods) const;
    std::pair<bool, bool> pixelLocks() const; // Tout verrouiller, Verrouiller les pixels : sur le calque actif ou un groupe autour
    bool lockBlocks(Tool tool) const;
    bool gradientLocked() const;
    bool ctrlNudges() const;
    bool quickMovesOutline(QPointF docPos, Qt::KeyboardModifiers mods) const;
    bool quickShowsMove() const;
    void syncQuickCursor();
    bool quickMove_ = false; // le curseur montré est celui du déplacement du contour
    bool showsBrush() const; // contour de la forme sous le pointeur
    void paintSamplers(QPainter& p);
    int samplerDrag_ = -1;
    bool samplerNew_ = false; // le glisser pose un nouveau point
    QPointF samplerPress_; // début du glisser d'un échantillon
    QPoint samplerAnchor_; // Maj : la rangée ou la colonne gardée
    struct ObjectFinder;
    ObjectFinder* finder_ = nullptr;
    void syncObjectFinder(bool pixelsChanged = false);
    void paintObjectFinder(QPainter& painter);
    std::shared_ptr<const img::QuickRegion> cachedObject(QPointF point) const;
    static void paintPicture(QPainter& p, const Frame& picture, const QRect& exposed);
    Border border_ = Border::Shadow;
    void paintBorderLine(QPainter& p, const QRectF& document) const;
    double rulerScreen(double v, bool top) const; // place à l'écran, le long d'une règle, d'une coordonnée du document
    double rulerDoc(double screen, bool top) const;
    void paintOverlayUnrotated(QPainter& p, const QRect& exposed, const Frame& picture);
    void paintCloneOverlay(QPainter& p); // incrustation de la source du Tampon de duplication et du Correcteur
    QImage selectionPreview_; // aperçu temporaire de Plage de couleurs et Zone de mise au point
    bool cloneOverlayHeld() const; // Tampon, Alt+Maj tenues : l'incrustation se montre le temps de l'appui (PhotoCraft #27608)
    QImage cloneOverlay_;
    QString cloneOverlayKey_;
    QPointer<Session> cloneOverlaySource_;
    QMetaObject::Connection cloneOverlayChanges_;
    QRect cloneOverlayDirty_; // zone à relire dans le document source depuis le dernier affichage

    void pointerPress(QPointF pos, double pressure, Qt::MouseButton button, Qt::KeyboardModifiers mods, bool eraserTip);
    QPointF edgeDepth(QPointF screen) const; // distance dans la bande du bord, ou au-delà
    bool scrollsAtEdge() const;
    bool scrollInside(QPointF step);
    void pointerMove(QPointF pos, double pressure, Qt::KeyboardModifiers mods);
    void pointerRelease();
    void selectionBrushModifier(int key, bool down);

    // Sélection
    img::Mask feathered(const img::Mask& shape) const;
    img::Mask::Op opFor(Qt::KeyboardModifiers mods) const;
    QRect marqueeRect() const; // rectangle tracé, en pixels du document
    // Rectangle de a à cur selon le style (Maj : carré, Alt : à partir du centre), coins sur les bords des pixels
    static QRect styledRect(QPointF a, QPointF cur, bool square, bool center, const RectStyle& style);
    void finishMarquee();
    bool canStartOutline();
    void paintOutline(const std::vector<img::PointF>& points);
    void outlineMarquee(const QRect& rect);
    void finishLasso();
    static img::DraftKeys draftKeysOf(Qt::KeyboardModifiers mods);
    void draftPress(QPointF pos, Qt::KeyboardModifiers mods);
    void draftStep(img::OutlineDraft::Step step);
    void draftKeys(Qt::KeyboardModifiers mods); // Maj ou Alt pressés ou relâchés pendant le contour
    void finishLine();
    void recordPolygon(const std::vector<QPointF>& points) const;
    void closePolygon(bool straight = false);
    void cancelPolygon();
    void onSelectionChanged();
    void updateSelectionArea(); // redessine la zone du contour
    void paintSelection(QPainter& p, const QRect& exposed);
    QString selectionLabel() const;
    void nudgeLayer(int dx, int dy, bool duplicate = false, bool copied = false); // copied : le calque vient d'être dupliqué
    bool nudgeComponents(QPoint delta);
    int nudgePause() const { return tools_->bundleNudges ? tools_->nudgeBundlePauseMs : 0; }
    void pourBucket(); // le Pot de peinture remplit au point d'appui
    img::GradientOptions gradientOptions() const; // du dégradé classique
    QPointF gradientEnd() const; // fin du tracé du dégradé, contrainte à 45° avec Maj
    bool event(QEvent*) override;

    // Recadrage
    enum CropPart { CropNone = -1, CropMove = 8, CropNew = 9, CropTurn = 10, CropLine = 11 }; // 0 à 7 : poignées, du coin haut gauche dans le sens horaire
    int cropPartAt(QPointF pos) const;
    void dragCrop(QPointF docPos, Qt::KeyboardModifiers mods);
    void endCropDrag();
    void setCrop(std::optional<img::CropFrame> frame, QPointF shift = {}, bool fitted = false); // un pas de plus dans l'historique du cadre
    bool cropKey(QKeyEvent* e);
    // Coins 0 à 3 puis intérieur, poignées des quatre côtés et extérieur du quadrilatère.
    enum PerspectivePart { PerspectiveMove = 4, PerspectiveEdge = 5, PerspectiveTurn = 9 };
    int perspectivePartAt(QPointF pos) const;
    QSize sizeOfPerspective(const img::Quad& quad) const;
    img::Quad::value_type perspectiveCenter() const; // le centre optique : celui du document, ou celui de l'étape qui se joue
    void perspectiveCursor(QPointF pos);
    void dragPerspective(QPointF docPos, Qt::KeyboardModifiers mods);
    bool perspectiveKey(QKeyEvent* e);
    void paintPerspective(QPainter& p);
    void paintCrop(QPainter& p);
    void paintCropOutside(QPainter& p, const QPolygonF& frame);
    void onSizeChanged();

    // Transformation : 0 à 7 poignées (même ordre que le recadrage), puis intérieur et extérieur de la boîte
    // WarpPoint + indice du point de contrôle ; WarpCylinder + poignée du cylindre (img::CylinderHandle, 0 à 4) ;
    // WarpMarquee : rectangle de choix des ancres (Maj + glisser hors des points)
    enum TransformPart { TransformMove = 8, TransformRotate = 9, TransformPivot = 10, WarpCylinder = 90, WarpMarquee = 98, WarpBend = 99, WarpPoint = 100 };
    int transformPartAt(QPointF pos, Qt::KeyboardModifiers mods = {}) const;
    bool pivotShownAt(QPointF pos) const;
    void transformPress(QPointF pos, Qt::KeyboardModifiers mods);
    void dragPivot(QPointF mouse);
    void dragTransform(QPointF docPos, Qt::KeyboardModifiers mods);
    void paintTransformSelection(QPainter& p, const img::Warp* warp = nullptr);
    void paintTransform(QPainter& p);
    struct {
        std::unique_ptr<img::Document> shown;
        img::Homography matrix;
        img::Resample method = img::Resample::Bicubic;
        std::optional<img::Warp> warp;
        QString contentAware; // Echelle basée sur le contenu : ses réglages et sa boîte
        std::vector<img::Document::EffectFrame> frames; // les effets de shown
    } maskedPreview_;
    void clearTransformPreview();
    bool previewsInPlace() const; // la transformation ouverte se montre dans la pile recomposée
    QRect contentAwareTarget() const;
    const QImage& contentAwareImage(QSize size); // l'aperçu calculé sur une copie réduite
    const img::Document& displayDocument();

public:
    // L'image fusionnée du document, calculée dans un autre fil (aperçu d'un calque de filtre) : elle est montrée dans les zones
    // covered jusqu'au prochain changement du document. fresh : elle diffère de ce qui est à l'écran. Faux si la vue ne compose
    // pas elle-même l'image du document (écrêtage, exposition 32 bits)
    bool composesPlainly() const;
    void showReady(std::shared_ptr<const img::TileBuffer> pixels, std::vector<img::Rect> covered, bool fresh);
    img::Rect seen() const; // la partie du document visible dans la vue
    // Les tuiles à taille réelle qu'il faut composer pour montrer r à ce zoom, dans un document bounds
    static img::Rect composedFor(const img::Rect& r, double zoom, const img::Rect& bounds);
    inline static int64_t wideArea = 6 << 20; // un changement qui oblige à recomposer plus de pixels se montre d'un autre fil
    // L'image est-elle encore celle d'avant le dernier changement, la nouvelle se composant dans un autre fil ?
    bool pictureLate() const { return apart_ || !late_.isEmpty() || drafted_; }
    // Lire une couleur du document recalculerait toute son image dans ce fil : le panneau Informations attend celle qui se compose
    bool readingWaits() const { return pictureLate() && session_->doc().readsWholeImage(); }
    void finishPicture(); // sans attendre ce fil : la prochaine lecture de l'image la compose sur place

private:
    int warpPartAt(QPointF pos) const;
    bool openTypeWarp(); // Déformation d'un calque de texte (TransformState::typeWarp)
    void dragWarp(QPointF mouse);
    void paintTransformImage(QPainter& p, const QTransform& view, QSize target);
    void paintWarpImage(QPainter& p, const QTransform& view, const img::Warp& w);
    void paintWarpGrid(QPainter& p, const img::Warp& w);
    void openWarpSteps();
    void rememberWarpStep();
    bool openStoredWarp(); // la déformation enregistrée d'un objet dynamique, à la place d'une nouvelle grille
    void showStoredWarp();
    std::vector<std::pair<TransformMode, TransformState>> warpSteps_;
    size_t warpStep_ = 0;
    const QObject* stepBar_ = nullptr; // la barre des tâches dont un bouton agit en ce moment
    bool stepBarRun_ = false;          // le dernier pas vient d'elle
    const QObject* stepRun_ = nullptr; // ce qui a fait le dernier pas : un champ, un glissement de valeur, ou les flèches (this)
    bool stepNudge_ = false;
    QElapsedTimer nudgeClock_;
    QImage warpPreview_; // aperçu de la déformation, à warpPreviewRect_ (document)
    QRectF warpPreviewRect_;
    std::optional<img::Warp> warpPreviewOf_;
    double warpPreviewScale_ = 0;
    QImage casPreview_; // aperçu de l'échelle basée sur le contenu
    QString casPreviewKey_;
    QSize casSize_;
    QTimer casRest_;                             // la boîte ne bouge plus : l'aperçu se recalcule plus fin
    std::shared_ptr<std::atomic<bool>> casStop_; // l'arrêt de ce calcul
    void refineContentAware();
    void clearContentAware();
    std::pair<double, double> warpGrab_{0.5, 0.5}; // point de la grille saisi (coordonnées normalisées)
    // Ancres choisies de la grille (Maj + clic, rectangle avec Maj) : elles bougent ensemble (PhotoCraft) ; valables
    // pour les bornes de carreaux où elles ont été choisies
    std::vector<size_t> warpSelected_;
    std::pair<std::vector<double>, std::vector<double>> warpSelectedKnots_;
    std::optional<QRectF> warpMarquee_; // rectangle en cours (écran)
    bool freeWarp_ = false;             // la grille vient du bouton de la barre, sur une boîte intacte (PhotoCraft #17579)
    bool warpToggle_ = false;           // Maj + clic sur une ancre : elle entre ou sort du choix au relâchement
    std::vector<size_t> warpSelection() const;
    void setWarpSelection(std::vector<size_t> anchors);
    void releaseWarp();
    // Déformation de la marionnette : maillage (et sa densité, son extension), résolution préparée pour les
    // épingles posées, sommets déformés, ordre de dessin, aperçu ; glissement en cours
    img::PuppetMesh puppetMesh_;
    std::optional<std::pair<int, double>> puppetMeshKey_;
    std::optional<img::PuppetSolver> puppetSolver_;
    std::vector<std::array<double, 2>> puppetSolverSrc_;
    std::vector<bool> puppetSolverFixed_;
    std::vector<std::array<double, 2>> puppetDeformed_;
    std::vector<int> puppetOrder_;
    QImage puppetPreview_;
    QRectF puppetPreviewRect_;
    double puppetPreviewScale_ = 0;
    std::vector<img::PuppetPin> puppetDragStart_;
    QPointF puppetDragFrom_;
    std::vector<int> puppetSelectionBefore_;
    int puppetRotating_ = -1;
    bool puppetPinsHidden_ = false;
    double puppetRotateFrom_ = 0;
    void puppetSolve();
    void puppetRefresh();
    int puppetTurnTarget(QPointF pos) const;
    std::optional<double> puppetTurnAt(const std::array<double, 2>& rest) const;
    void puppetCancelDrag();
    void puppetKey(QKeyEvent* e, QPoint delta);
    void puppetInsert();
    QPointF nudgeInView(QPoint delta) const;
    void puppetNudge(QPoint delta);
    void puppetEdited(const std::vector<img::PuppetPin>& before);
    bool puppetPress(QPointF pos, Qt::KeyboardModifiers mods);
    void puppetMove(QPointF pos, Qt::KeyboardModifiers mods);
    void puppetRelease();
    void paintPuppet(QPainter& p, const QTransform& view);
    QCursor puppetCursor(QPointF pos) const;
    QImage perspectivePreview_;
    QRectF perspectivePreviewRect_;
    double perspectivePreviewScale_ = 0;
    std::vector<img::PerspectivePlane> perspectiveDragStart_;
    QPointF perspectiveFrom_;
    std::pair<int, int> perspectiveFocusBefore_{-1, -1};
    int perspectiveHandle_ = -1; // 0 à 3 pour les coins, 4 à 7 pour le milieu des arêtes
    bool perspectiveNew_ = false;
    std::pair<int, int> perspectiveHandleAt(QPointF pos) const;
    void perspectiveNextCorner(int direction);
    void perspectiveNudge(QPoint delta);
    void perspectiveCancelDrag();
    int perspectivePlaneAt(QPointF doc) const;
    bool perspectivePress(QPointF pos, Qt::KeyboardModifiers mods);
    void perspectiveMove(QPointF pos, Qt::KeyboardModifiers mods);
    void perspectiveRelease();
    void paintPerspective(QPainter& p, const QTransform& view);
    std::optional<img::P2> warpClick_;              // dernier clic sur la grille (document)
    QCursor transformCursor(int part, Qt::KeyboardModifiers mods) const;
    bool nearTransform(QPointF pos) const;
    bool transformDistanceDecides() const;
    bool clickAppliesTransform(QPointF docPos) const;
    void pick(QPointF pos);
    std::optional<QColor> sampledIn(const CanvasWidget& view, QPoint d) const; // la couche, le masque visé ou la couleur du document de view au pixel d
    std::optional<QColor> pickShown();
    void onPixelsChanged(const QRect& r);
    void updateCursorShape();
    std::optional<QCursor> otherCursor(bool precise, Qt::KeyboardModifiers held) const;
    bool otherCursorFollows() const;
    bool marksSelection() const; // le curseur de l'outil porte le signe de l'opération sur la sélection
    int selectionMark() const;   // paintcursors::Mark
    void updateBrushOutline(QPointF pos);
    QRect brushCursorRect(QPointF pos) const;
    // Anneau de la pointe : curseur du système, ou peint dans la vue s'il est trop grand
    struct RingKey {
        QPainterPath outline;
        QTransform view;
        double diameter = 0, ratio = 0;
        double extent = 0;   // du pointeur au point le plus éloigné du contour
        double halo = 3;     // largeur du trait (Préférences › Curseurs › Contour de la pointe)
        bool dark = false;
        bool small = false;  // pointe trop petite pour se voir : quatre bras autour d'elle
        bool centre = false; // croix au centre
        int mark = 0; // 1 : moins, 2 : plus
        int kind = -1; // img::BrushPointer, ou kSampleTarget
        int tool = -1; // l'outil dont le curseur Standard montre l'icône
        bool operator==(const RingKey&) const = default;
    };
    static constexpr double kMaxRingCursor = 256; // pixels d'écran : limite des curseurs de nombreuses cartes graphiques
    static constexpr int kSampleTarget = 100;
    // Contour de la pointe normale ou pleine taille (full), pour un trait de halo points de large ; extent et small comme
    // dans RingKey
    QPainterPath brushCursorOutline(double& diameter, bool full, double halo, double& extent, bool& small);
    void updateBrushTone(QPointF pos);
    int brushCursorMark() const;
    bool brushTipCentre() const;
    bool sampleTargetCursor() const;
    void paintBrushRing(QPainter& painter, const RingKey& ring, QPointF at) const;
    void syncBrushPointer(QPointF pos);
    // Les pixels que remplirait un clic du Crayon ou de la Gomme en mode Crayon (PhotoCraft #27044), peints dans la vue : ils
    // avancent par pixels du document. En unités du document ; vide quand ils ne se distinguent pas de l'anneau
    QPainterPath pencilFootprint(QPointF pos);
    void setFootprint(QPainterPath path);
    QRect footprintRect() const;
    void paintFootprint(QPainter& p) const;
    QPainterPath footprint_;
    struct PencilShape {
        std::weak_ptr<const img::BrushTip> tip;
        float size = 0, hardness = 0, angle = 0, roundness = 1;
        bool flipX = false, flipY = false, sampled = false;
        std::shared_ptr<const img::DocumentColor> color;
        QPainterPath outline;
    };
    std::optional<PencilShape> pencilShape_; // les derniers pixels cherchés
    RingKey ringKey_;
    bool brushPointer_ = false; // le pointeur est celui de la pointe
    bool ringPainted_ = false;
    // Position signalée aux panneaux, espacée
    static constexpr qint64 kHoverMs = 30;
    void reportHover(QPointF pos);
    QTimer hoverTimer_;
    QElapsedTimer hoverClock_;
    QPointF hoverAt_;
    quint64 clickStamp_ = 0;  // heure du dernier appui de la souris
    quint64 eventStamp_ = 0;  // heure de l'évènement en cours, en millisecondes
    std::optional<qint64> stampOffset_; // de cette heure à celle du trait (strokeClock_), en millisecondes
    qint64 moveTime();
    bool darkBrushCursor_ = false;
    std::weak_ptr<const img::BrushTip> outlineTip_;
    QPainterPath tipOutline_; // en unités du rayon, avant rotation et retournements
    bool outlineFull_ = false; // tipOutline_ est celui de la Pointe pleine taille

    Session* session_;
    ToolState* tools_;
    // Un document à calque de filtre, ou à réglage qui lit les pixels voisins, se recompose en entier à chaque changement : hors
    // d'un geste, dans un autre fil. La vue garde l'image d'avant jusque-là. De même un changement étendu d'une grande image
    // (wideLate_), le tracé d'un dégradé compris. Un déplacement, et un trait sous un réglage qui lit toute l'image, se montrent
    // par des ébauches (image réduite), près de ce qu'ils changent ; l'image exacte suit le geste
    struct Apart {
        std::thread thread;
        std::atomic<bool> cancel{false};
        QRect changed; // ce que l'image d'avant ne montre pas
        bool draft = false, settles = false; // settles : l'image exacte, après des ébauches
        std::vector<img::Rect> covered;
        std::shared_ptr<const img::TileBuffer> pixels;
    };
    std::vector<std::unique_ptr<Apart>> stopping_; // abandonnés, qui s'arrêtent
    std::unique_ptr<Apart> apart_;
    QRect late_; // changé depuis le départ de ce fil
    bool wideLate_ = false, apartReady_ = false;
    bool changesWide(const img::Rect& r) const;
    bool drafted_ = false; // la vue montre une ébauche, ou une image d'avant le geste : tout reste à recomposer
    bool readyExact_ = false; // l'image prête de la pyramide vient d'ici, non d'un aperçu
    bool composesApart() const;
    bool draftsGesture() const;
    void stopApart(); // le fil s'arrête ; ce qu'il devait montrer retourne à late_
    void composeApart();
    void apartDone(const Apart* job);
    // Les calques que change un geste sur un autre, en direct (livelinks.h)
    void askLive(LiveViews& views);
    void showLiveLinks(const std::vector<img::Rect>& areas, const LiveViews& views);
    void redrawLive();
    bool liveWide_ = false;
    img::Rect liveUnshown_; // arrivé entre deux mouvements : dessiné avec le prochain, ou par ce minuteur si le geste s'arrête
    QTimer liveTimer_;
    std::vector<img::Rect> sinceLive_; // changé depuis la copie du document que lit ce calcul
    // Un trait en retard laisse l'événement de dessin derrière la file des positions : l'image est alors redessinée d'ici
    void showLateStroke();
    qint64 strokeShownNs_ = 0, strokeFrameNs_ = 0; // la dernière image du trait (strokeClock_), et ce qu'a pris un tel dessin
    bool strokeUnshown_ = false;
    img::Pyramid pyramid_; // image fusionnée du document, en tuiles et à plusieurs échelles
    GlView* gl_ = nullptr; // affichage par la carte graphique, nullptr : affichage logiciel
    // Barres de défilement de la fenêtre du document, comme dans Photoshop : toujours là, grisées quand l'image tient
    // dans la vue. Leur valeur est le bord gauche (haut) de la vue, en pixels d'écran depuis le bord de l'image.
    class QScrollBar* hbar_ = nullptr;
    class QScrollBar* vbar_ = nullptr;
    bool gestureTold_ = false; // au dernier gestureChanged
    QWidget* corner_ = nullptr; // le carré entre les deux barres
    bool syncingBars_ = false;
    bool scrollAxesAligned() const {
        return viewAngle_ == 0 && !viewFlipped_ &&
               !(cropPending() && !tools_->crop.classic && (crop_.angle != 0 || !cropShift_.isNull()));
    }
    void updateScrollBars();
public:
    QScrollBar* horizontalScrollBar() const { return hbar_; }
    QScrollBar* verticalScrollBar() const { return vbar_; }
private:
    double zoom_ = 1;
    double viewAngle_ = 0;
    double heldTipAngle_ = 0; // tipViewAngle() à l'appui du trait en cours
    double tipViewAngle() const;
    double pixelAspect_ = 1;
    bool aspectCorrection_ = true;
    bool viewFlipped_ = false;
    void refreshDisplay(bool force = false);
    void setTilesFilter(img::Pyramid& tiles) const; // les couleurs de la vue
    img::ClippingPreview clippingPreview_ = img::ClippingPreview::None;
    img::ViewColor viewColor_, shownView_; // shown… : ce que l'affichage applique
    img::DocumentColor shownColor_;
    img::ColorSettings shownSettings_;
    bool filtered_ = false;
    img::DisplayFilter filter_;
    QImage displayed(const QImage& image);
    QImage displayed_;
    qint64 displayedKey_ = 0;
    struct Compare {
        double at = 0.5;
        CompareView view = CompareView::LeftRight;
        QImage before;
        bool clear = false; // elle a des pixels transparents
        bool focus = false; // la ligne a été saisie : les touches la déplacent
        img::ViewColor viewColor; // la vue où before a été dessinée
        std::array<bool, 4> colors{};
        std::vector<bool> alphas;
    };
    std::optional<Compare> compare_;
    bool compareDrag_ = false;
    void paintCompare(QPainter& p);
    void refreshCompared();
    bool compareKey(const QKeyEvent& e);
    double compareCentre(CompareView view) const; // la ligne au milieu de l'image
    bool patternPreview_ = false;
    bool pixelArt_ = false;
    const img::Document& alone(const img::Document& doc, std::optional<img::Document>& copy);
    std::vector<uint64_t> besideHidden_; // ce que masque « Afficher le calque actif seul » dans les tuiles
    double rotateStartAngle_ = 0; // outil Rotation de l'affichage : angle et point de départ (à l'écran)
    QPointF rotateStart_;
    std::optional<QPointF> lockedPull_; // appui de Conversion de point sur une forme verrouillée : le glisser alerte
    std::optional<QPoint> centredAt_; // le milieu de la vue où l'image est juste
    void followSize();
    QPointF offset_; // position du coin haut gauche du document dans la vue
    std::pair<double, QPointF> fittedView(const img::Rect& box, bool enlarge, double margin) const; // zoom et décalage qui montrent le rectangle entier
    // Vue d'ensemble de l'outil Main : la vue d'avant, et le centre (à l'écran) de la partie qu'elle montrera au relâchement
    struct BirdsEye {
        double zoom;
        QPointF press, origin, center;
    };
    std::optional<BirdsEye> birdsEye_;
    bool beginBirdsEye(QPointF pos);
    void endBirdsEye(bool restore);
    // Outil Zoom : clic (un palier), zoom dynamique (glisser à gauche ou à droite), rectangle (sans zoom dynamique
    // ou avec Maj), zoom continu tant que le bouton reste enfoncé (« Zoom animé »)
    enum class ZoomGesture { Click, Scrub, Marquee, Hold };
    ZoomGesture zoomGesture_ = ZoomGesture::Click;
    bool zoomOutGesture_ = false, zoomScrubbing_ = false;
    QPointF zoomPress_;         // point appuyé, dans la vue
    double zoomScrubX_ = 0, zoomScrubBase_ = 1; // départ du zoom dynamique : abscisse à l'écran et zoom
    QPointF zoomStartDoc_, zoomEndDoc_; // rectangle de zoom, dans le document
    QElapsedTimer zoomClock_;
    QTimer zoomHoldTimer_;
    struct Glide {
        double from, to;
        QPointF fromOffset, toOffset;
        QElapsedTimer clock;
    };
    std::optional<Glide> glide_;
    QTimer glideTimer_;
    std::pair<double, QPointF> glideNow() const;
    void endGlide();
    // L'élan de la Main : lancé au relâchement, arrêté par un appui, une touche ou tout autre changement de la vue
    FlickPan flick_;
    QTimer flickTimer_;
    QElapsedTimer flickClock_;
    QPointF flickRest_, flickOffset_; // la part de pixel pas encore parcourue, et la vue que l'élan a laissée
    double flickZoom_ = 0;
    double flickNow() const { return static_cast<double>(flickClock_.nsecsElapsed()) * 1e-9; }
    void flickStep();
    void endFlick();
    QRect hoverOutline_;
    int panelHover_ = -1;
    int rollover_ = -1; // calque survolé dans la vue (outil Déplacement), signalé au panneau Calques
    struct HoverCycle {
        QPoint at;
        uint64_t uid; // 0 : parvenu au calque actif, rien n'est montré
    };
    std::optional<HoverCycle> hoverCycle_;
    QTimer edgeTimer_; // défilement tant que le pointeur reste au bord pendant un glisser
    QElapsedTimer edgeClock_;
    double pressure_ = 1;
    void zoomPressAt(QPointF pos, Qt::KeyboardModifiers mods, bool out);
    void zoomMove(QPointF pos);
    void zoomRelease();
    void emitZoomUsed(double before);
    bool zoomAll_ = false;          // les autres vues suivent ce geste : l'appui en décide
    bool activatingPress_ = false;
    void zoomToolAt(double zoom, QPointF anchor); // zoom de l'outil, qui prévient la fenêtre
    double boundedZoom(double zoom) const; // dans les bornes du document
    QPointF onScreenPixel(QPointF p) const; // le pixel de l'écran le plus proche
    void followDensity(); // la vue passe sur un écran d'une autre densité
    double density_ = 0;
    bool fitPending_ = true;
    bool openStop_ = false;
    bool openActual_ = false;
    // L'ajustement de l'ouverture : refait si la fenêtre change encore de taille avant tout geste (canvasopenfit)
    struct OpenFit {
        QSize window;
        double zoom;
        QPointF centre; // du document, au milieu de la vue
    };
    std::optional<OpenFit> openFit_;
    QPointer<QObject> openFitWatch_;
    void openFit();
    QPointF viewCentre() const { return centredAt_ ? (QPointF(*centredAt_) - offset_) / zoom_ : QPointF(); }

    Drag drag_ = Drag::None;
    QPointF lastPos_;
    bool spaceDown_ = false, hover_ = false;
    static void holdSpace(CanvasWidget* view); // nullptr : la barre d'espace est relâchée
    Qt::KeyboardModifiers hintMods_;
    QString zoomPressHint_;
    bool strokeErases_ = false, strokeFromHistory_ = false;
    bool eraseHeld_ = false; // la touche qui efface, tenue
    bool eraseKey(const QKeyEvent& e) const;
    void holdErase(bool held);
    void spotSourceAlert();
    std::optional<img::BrushStroke> stroke_;
    // Le même trait sur une autre couche : l'alpha ciblée avec les couleurs, ou chaque autre encre d'un document Multicouche
    struct JointStroke {
        int channel;
        img::BrushStroke stroke;
        std::optional<img::TileBuffer> underTail; // sans la fin provisoire
    };
    std::vector<JointStroke> jointStrokes_;
    // Toutes les encres ciblées, avec un outil qui ne montre que la première : au relâchement, le trait se rejoue sur les autres
    bool inkReplay_ = false;
    std::optional<img::MixerState> inkLoad_; // la charge du Pinceau mélangeur à l'appui : chaque encre part de la même
    void replayOnInks();
    QString inkRefusal(Tool tool, Qt::KeyboardModifiers mods, bool eraserTip) const;
    QString replacementRefusal(const img::Layer& layer) const; // Remplacement de couleur : sa cible n'a pas de couleurs à remplacer
    // Un pas du trait, et le même sur cette couche
    template <class F>
    img::Rect eachStroke(F&& step)
    {
        img::Rect changed = step(*stroke_);
        for (JointStroke& j : jointStrokes_) changed = changed.united(step(j.stroke));
        return changed;
    }
    // Fin provisoire du trait lissé : le lissage et l'arrondi gardent le dernier morceau en attente ; il est peint sur une
    // copie du trait, montré, et retiré avant la suite (PhotoCraft, LiveStroke::push)
    void showTail();
    void dropTail();
    std::optional<img::TileBuffer> underTail_; // les pixels sans elle
    img::Rect tail_;
    QElapsedTimer tailClock_;
    QTimer tailTimer_; // la fin remise à plus tard : le pointeur peut s'être arrêté juste après la précédente
    std::shared_ptr<const img::IndexedSource> indexedSource_; // Forme d'historique en Couleurs indexées : les entrées à garder
    // Lissage du trait (barre d'options) : le pinceau suit le pointeur avec retard ; le minuteur fait rattraper le
    // pinceau quand le pointeur s'arrête
    std::optional<img::StrokeSmoother> smoother_;
    // Symétrie d'après un tracé : l'axe du trait en cours, et le lissage de sa copie, dont les points sont déjà reflétés
    std::optional<img::Symmetry> mirrorAxis_;
    std::optional<img::StrokeSmoother> mirrorSmoother_;
    img::SmoothPoint smoothStart_;
    QElapsedTimer strokeClock_;
    QTimer smoothTimer_;
    QTimer airTimer_; // aérographe : des tampons tombent tant que le bouton est enfoncé
    qint64 moveNs_ = 0; // dernier déplacement du pointeur pendant le trait (strokeClock_)
    bool pen_ = false;  // l'événement en cours vient d'un stylet
    img::PenPose ringPose_; // la dernière pose lue, survol compris, pour l'anneau du pointeur ; une vraie souris l'efface
    img::PenPose pose_; // et sa pose (une souris n'en a pas, ni un stylet quand sa pression ne sert pas)
    // Souris et stylet mêlés : le geste appartient à celui qui l'a commencé
    bool penDown_ = false;
    // Appui du stylet encore sur place : relâché là, il peint son seul tampon à la plus forte pression atteinte, la première
    // mesure d'un contact étant souvent bien plus légère que l'appui (PhotoCraft #1798)
    struct PenTap {
        QPointF at;
        double pressure = 1, peak = 1;
        Qt::KeyboardModifiers mods;
        bool eraser = false;
        img::PenPose pose;
        img::TileBuffer before;
        std::optional<img::MixerState> load; // Pinceau mélangeur : sa charge d'avant l'appui
        std::map<int, img::TileBuffer> joint; // les autres couches que le trait peint
        QElapsedTimer clock; // depuis l'appui
        std::vector<std::pair<qint64, double>> recent; // dernières pressions, avec leur heure en ms
        void read(double p); // garde les 100 dernières ms et la pression en cours quand elles commencent
        double settled() const; // sans la chute de la pointe qui se lève : la plus forte des 100 dernières ms
    };
    std::optional<PenTap> penTap_;
    void repaintTap(const PenTap& tap);
    void penStrokeEnd(QPointF pos, Qt::KeyboardModifiers mods);
    // Dernier appui du stylet : Qt ne fait pas de double-clic d'un évènement de tablette accepté
    struct PenClick {
        ulong time = 0;
        QPointF at;
    };
    std::optional<PenClick> penClick_;
    double penPressure(double measured) const;
    bool penCanFlip() const;
    void penFlip(bool eraser);
    bool doubleClick(QPointF pos, Qt::MouseButton button, Qt::KeyboardModifiers mods); // faux : un appui ordinaire
    void releaseAt(QPointF pos, Qt::MouseButton button, Qt::MouseButtons buttons, Qt::KeyboardModifiers mods);
    // Visible dès le premier tampon, interactive une fois le trait terminé.
    QPointer<QMessageBox> symmetryAlert_;
    void showSymmetryAlert();
    img::SmoothingSettings strokeSmoothing() const;
    bool strokeTimed() const;
    bool pacedStroke() const;
    img::PenPose pacedPose(const img::SmoothPoint& q) const; // la pose d'un point lissé, avec son temps si le trait le suit
    // Maj avec un outil de peinture (règles de PhotoCraft) : Maj + clic trace une ligne droite, sans lissage, depuis la
    // fin du trait d'avant ; Maj pendant le trait le garde sur un axe, choisi après quelques pixels d'écran
    struct StrokePoint {
        QPointF at;
        double pressure = 1;
        float tiltX = 0, tiltY = 0; // l'inclinaison du stylet, 0 pour une souris
        std::optional<double> tapEnd = std::nullopt; // la pression où un appui sur place a fini : la Gomme en repart (PhotoCraft #28526)
    };
    // « Effacement automatique » du Crayon : une suite de Maj + clics garde la couleur du premier trait, tant que la cible,
    // les couleurs et les échantillons ne changent pas (PhotoCraft, PencilAutoEraseChain)
    struct AutoEraseChain {
        uint64_t layer = 0;
        bool gray = false, background = false;
        QColor fore, back;
        size_t samplers = 0;
        int turns = 0; // ToolState::autoEraseTurns
    };
    std::optional<AutoEraseChain> autoEraseChain_;
    bool connecting_ = false; // Maj + clic : le trait part de la fin du précédent
    // Panneau Actions (actionrecorder.h)
    void dropSelection();
    void recordMove(QPoint by, int flags) const;
    void recordPiece(QPoint by, bool copy, bool resumed) const;
    void recordNudge(QPoint by, int flags) const;
    void recordTransform(const img::Homography& h, img::Resample method) const;
    void recordPathTransform(const std::optional<img::Homography>& h, const std::optional<img::Warp>& warp) const;
    void recordText(int layer, bool isNew) const;
    struct TapePoint {
        QPointF at;
        float pressure = 1;
        img::PenPose pose{};
        double ms = 0, held = 0; // depuis l'appui : son arrivée, puis la dernière attente sur place d'un aérographe
    };
    void holdAirbrush(double ms); // le trait s'accumule sur place jusqu'à cette heure
    double strokeMs() const { return playedMs_.value_or(static_cast<double>(strokeClock_.nsecsElapsed()) / 1e6); }
    std::optional<double> playedMs_; // l'heure d'un trait rejoué, au lieu de l'horloge
    quint64 newStrokeSeed(); // la graine des variations du trait qui part ; un trait rejoué garde la sienne
    quint64 strokeSeed_ = 0;
    std::optional<quint64> playedSeed_;
    void startTape(QPointF at, double pressure, Qt::KeyboardModifiers mods, bool eraserTip);
    void recordTape();
    std::optional<std::vector<TapePoint>> tape_; // le trait en cours, si l'action l'enregistre
    bool tapeAlt_ = false, tapeKept_ = false, tapeTip_ = false; // tapeKept_ : pour l'action, pas seulement pour les autres encres
    std::optional<StrokePoint> strokeEnd_; // fin du dernier trait peint
    uint64_t strokeStepsBack_ = 0; // History::stepsBack au départ de ce trait
    quint64 strokeBreaks_ = 0;     // ToolState::lineBreaks au départ de ce trait
    uint64_t strokeLayers_ = 0;    // un calque de rang plus grand est né après ce trait
    // Tout ce qu'un trait change, d'avant l'appui : Échap le rend
    struct StrokeUndo {
        Session::StrokeMark mark;
        std::optional<StrokePoint> end;
        uint64_t stepsBack = 0;
        quint64 breaks = 0;
        std::optional<AutoEraseChain> chain;
        std::optional<img::MixerState> load;
        decltype(CloneSlot::offset) cloneOffset;
        decltype(HealSettings::offset) healOffset;
    };
    std::optional<StrokeUndo> strokeUndo_;
    void cancelStroke();
    void settleSymmetryAlert();
    // Fins des traits du Pinceau, par état de l'historique : annuler ou rétablir remet la bonne (PhotoCraft #31941)
    struct BrushEnd {
        uint64_t state;
        Tool tool;
        StrokePoint at;
    };
    std::vector<BrushEnd> brushEnds_; // celles du Pinceau et de la Forme d'historique, par état
    void noteBrushEnd();
    std::optional<StrokePoint> lineStart() const; // d'où part la ligne du Maj + clic
    bool brushesNewLayer() const; // le Pinceau peint un nouveau calque au-dessus du calque actif, au lieu de demander à le pixelliser
    bool strokeContinues() const;
    bool lineStroke_ = false;
    struct StrokeAxis {
        QPointF origin;
        std::optional<QPointF> dir;
        QPointF painted{}; // Crayon : le point peint où Maj a commencé, sur son repère
    };
    std::optional<StrokeAxis> strokeAxis_;
    QPointF strokePlaced_; // dernier point peint, sur le repère qui l'a attiré
    QPointF pencilGuides(QPointF d) const;
    QPointF strokeLast_; // dernier point du pointeur, contraint
    QPointF constrainStroke(QPointF p, bool shift);
    void paintMirror(const std::vector<img::SmoothPoint>& points);
    void paintThrough(const img::SmoothPoint& p); // passe par le lissage
    void beginPaint(img::Layer* layer, QPointF docPos, double pressure, Qt::KeyboardModifiers mods, bool eraserTip);
    // Ce qu'un appui peindra, selon l'outil (brushpreview.h) : pour beginPaint, et sans un message ni une trace (quiet) pour l'aperçu
    // du prochain clic. Rien : l'appui serait refusé
    Tool retouchTool(Qt::KeyboardModifiers mods) const; // Alt compris
    PaintPlan retouchPlan(const img::Layer& layer, Qt::KeyboardModifiers mods) const;
    std::optional<PaintPlan> clonePlan(const img::Layer& layer, const img::Plane& destination, QPointF docPos, bool quiet, QPointF* offset = nullptr);
    struct HistoryInk {
        img::Plane snap;
        img::PixelSource source;
        std::shared_ptr<const img::IndexedSource> indexed;
    };
    bool takesHistory(Qt::KeyboardModifiers mods, bool eraserTip) const;
    img::ArtHistorySettings artSettings() const; // Forme d'historique artistique ; la graine est celle du prochain trait
    std::optional<HistoryInk> historyInk(const img::Layer& layer, bool art, bool erases, bool quiet);
    PaintPlan strokePlan(const img::Layer& layer, const img::Plane& destination, QPointF docPos, bool eraserTip, const img::PixelSource& history, quint64 seed, bool quiet, double pressure = 1);
    std::function<img::PixelSource(const img::Rect*)> patternInk(const img::Pattern& pattern, const img::PatternPlacement& place, const std::shared_ptr<const img::DocumentColor>& exact, bool mask,
                                                                 bool quiet, QString* key, std::function<void(img::BrushStroke&)>* dabs = nullptr);
    // Aperçu du prochain clic sous la pointe (canvasbrushpreview.cpp). Le document est peint et composé à part, dans un autre fil :
    // le pointeur n'attend jamais
    struct BrushPreview;
    std::shared_ptr<BrushPreview> brushPreview_; // fait à la première demande
    BrushPreview& brushPreview();
    bool brushPreviewWanted() const;
    void syncBrushPreview(bool moved); // le pointeur, l'image ou un réglage a pu changer
    void followBrushPreview(QEvent* e);
    void holdBrushPreview();           // un appui : plus d'aperçu jusqu'au prochain mouvement
    void hideBrushPreview();
    void startBrushPreview();
    void brushPreviewDone(const std::shared_ptr<const brushpreview::Result>& result, double ms);
    void updateShown(const img::Rect& r); // la zone r du document est à redessiner
    std::optional<PaintPlan> previewPlan(const img::Document& doc, QPointF at, brushpreview::Target& target);
    std::optional<PaintPlan> previewAdjustment(const img::Document& doc, brushpreview::Target& target); // Pinceau de réglage
    bool lineWaits() const; // Maj : le clic tracerait une ligne depuis la fin du trait précédent
    int takePreviewGrain(); // la graine du calque Grain que l'aperçu montrait, ou 0
    std::shared_ptr<const brushpreview::Result> shownBrushPreview(int level) const;
    quint64 previewSeed(bool take); // la graine du prochain trait ; take : il part
    std::shared_ptr<const img::Pattern> previewPattern(const img::Pattern& pattern);
    std::shared_ptr<LazySource> previewSource(const QString& key, std::function<img::PixelSource()> make);
    img::Rect paintStep(float x, float y, float p, const img::PenPose& pose = {});
    void showPaintChange(img::Rect changed);
    void previewHealing();
    bool healsApart() const;                 // la réparation peut se faire dans un autre fil
    bool healChains(const QEvent* e) const;  // cet appui commence un trait qui peut suivre ceux qui se réparent encore
    img::Rect applyHealing(img::Plane& target, img::Rect clip, int previewCells);
    void finishPaint(bool commit);
    void paintSegment(float x, float y, float p, const img::PenPose& pose); // prolonge le trait jusqu'à (x, y)
    std::optional<img::ArtHistoryStroke> art_; // Forme d'historique artistique
    std::optional<img::ArtHold> artHold_;      // ses traits qui partent tant que le bouton est enfoncé
    QTimer artTimer_;
    void artHold(img::ArtPoint at);
    std::optional<img::MixerStroke> mixer_;    // Pinceau mélangeur
    // Au-delà de cette taille de forme, le trait attend le relâchement (PhotoCraft, mixer_live.rs)
    static constexpr float kMixerPreviewSize = 1024;
    bool mixerWaits_ = false;
    std::vector<std::function<img::Rect(img::MixerStroke&)>> mixerLate_;
    img::Rect mixerStep(std::function<img::Rect(img::MixerStroke&)> step);
    std::optional<img::Plane> mixerSample_;    // image fusionnée (« Échantillonner tous les calques »)
    std::optional<img::RetouchStroke> retouch_; // outils de retouche
    QString strokeLabel_;                        // état d'historique du trait
    std::optional<QPointF> cloneOffset_;
    std::optional<Ruler> ruler_;
    // Correcteur en cours : calque d'avant le trait, couverture du trait, source figée
    struct Heal {
        img::Plane before, mask;
        img::PixelSource source; // Correcteur : la source ; Correcteur localisé : l'image lue
        // La même, lue dans ce calque-là : celui d'après les traits qui se réparent encore ; nulle quand elle dépend de l'image
        std::function<img::PixelSource(const img::Plane&)> sourceOf{};
        std::optional<img::BrushStroke> coverage;
        bool spot = false;
        bool remove = false; // outil Retirer : le trait peint mask, montré en incrustation
        bool singlePoint = true; // Correcteur localisé : un seul clic peut prolonger un carreau périodique
        img::Rect pending{}, previewed{}; // partie récente du masque, puis pixels à rafraîchir au relâchement
        QPointF low{1e9, 1e9}, high{-1e9, -1e9}; // l'étendue des points du trait
    };
    QTimer healPreview_;
    std::optional<Heal> heal_;
    // Outil Retirer, « Supprimer après chaque trait » décoché : les traits attendent Entrée, pour le calque où ils ont
    // été peints
    std::vector<img::RemoveArea> removeWaiting_;
    // Boîte de Transformer en cas de dépôt : la pièce déposée (zone de la sélection décalée de offset) et sa
    // transformation ; l'aperçu se calcule dans un fil à part (camWorker_), une fois la boîte reposée (camSettle_)
    struct CamBox {
        QPoint offset;
        TransformState t;
        std::vector<TransformState> undo{}, redo{}; // les pas de la boîte, qu'Annuler et Rétablir reprennent
    };
    std::optional<CamBox> camBox_;
    int camBoxes_ = 0;
    TransformState camStart_;
    int camPart_ = 8;
    struct CamWorker;
    std::shared_ptr<CamWorker> camWorker_;
    QTimer camSettle_;
    uint64_t camSerial_ = 0;
    bool camPending_ = false, camShown_ = false;
    int contentMovePartAt(QPointF pos) const;
    void contentMovePress(QPointF pos, Qt::KeyboardModifiers mods);
    void keepContentMoveStep();
    void contentMoveDrag(QPointF mouse, Qt::KeyboardModifiers mods);
    void startContentMovePreview();
    void contentMovePreviewDone(uint64_t serial, std::shared_ptr<img::Plane> result, img::Rect changed);
    void hideContentMovePreview();
    void paintContentMoveBox(QPainter& p);
    QCursor contentMoveCursor(QPointF pos) const;
    uint64_t removeLayer_ = 0;
    const img::Plane* removePlane_ = nullptr; // la cible peinte : calque ou masque
    void removeFinish(bool alt);
    void paintRemove(QPainter& p);
    void removeChanged();
    void endPatchDrag();
    QImage contentMoveDrag_;
    QPoint contentMoveOrigin_;
    QPoint patchOffset_; // outil Pièce : décalage de la sélection glissée, en pixels du document
    bool patchPreviewPending_ = false; // un aperçu de la Pièce attend son tour (les mouvements se regroupent)
    enum class RulerPart { Start, End, Protractor, Whole } rulerPart_ = RulerPart::End;
    std::optional<Ruler> rulerBefore_; // la règle avant l'appui : un clic et Échap la rendent
    std::optional<RulerPart> rulerPartAt(QPointF pos) const;
    bool rulerKey(QKeyEvent* e);
    void paintRuler(QPainter& p);         // Tampon de duplication : croix sur le point source pendant le trait

    // Tracé d'une sélection en cours
    QPointF pressDoc_, currentDoc_;      // début et position actuelle du tracé, en coordonnées du document
    Qt::KeyboardModifiers pressMods_, mods_;
    img::Mask::Op dragOp_ = img::Mask::Op::Replace;
    std::vector<QPointF> path_;          // points du lasso ou du lasso polygonal (document)
    img::OutlineDraft draft_;            // contour en cours du Lasso, du Lasso polygonal ou du Remplissage de contour
    bool draftRetracted_ = false;        // le clic droit vient de retirer un sommet : pas de menu
    int screenMode_ = 0;
    bool polygon_ = false;               // lasso polygonal, lasso magnétique ou plume magnétique entre deux clics
    Tool polygonTool_ = Tool::PolygonLasso;
    std::optional<OutlineFillSettings::Shape> outlineGesture_;
    std::unique_ptr<img::MagneticOutline> magnetic_;
    void magneticClick(QPointF pos, Qt::KeyboardModifiers mods, double pressure);
    void magneticRelease(QPointF pos, Qt::KeyboardModifiers mods);
    bool nearMagneticStart(QPointF pos) const;
    bool nearPolygonStart(QPointF pos) const; // un clic y ferme le Lasso polygonal
    img::MagneticSettings magneticSettings(double pressure = -1) const;
public:
    // Tests : contour du lasso magnétique en cours (posé puis vivant)
    std::vector<QPointF> magneticOutline() const;
    size_t magneticAnchors() const { return magnetic_ ? magnetic_->anchors().size() : 0; }
private:
    img::Mask outlineStart_; // sélection au début du déplacement de son contour
    bool lineMarquee() const; // rangée ou colonne d'un pixel
    bool lineSelected(const QRect& line) const;
    bool outlineDragged_ = false; // le contour a bougé depuis l'appui
    bool outlineTool() const;
    std::vector<img::Layer> moveBefore_; // les calques à l'appui de l'outil Déplacement, pour abandonner le geste
    int moveActive_ = -1;
    uint64_t loneBackground_ = 0;  // l'arrière-plan appuyé, seul calque de son document
    enum class LockedDrag { None, Refused, Shown }; // dit au premier mouvement, ou montré jusqu'au relâchement
    LockedDrag lockedDrag_ = LockedDrag::None;      // le calque appuyé ne se déplace pas
    QString lockedWhy_;
    void lockedAlert();
    bool backgroundAlert_ = false; // le tirer dit qu'il est verrouillé, au lieu de proposer sa conversion
    bool dragLeaves(QPointF global, bool released, Qt::KeyboardModifiers mods);
    bool moveCopies_ = false;       // Alt à l'appui du déplacement en cours
    bool moveCarries_ = false;      // des calques entiers, et la sélection avec eux
    img::Mask moveOutline_;         // la sélection à l'appui
    bool moveDuplicated_ = false;   // ce déplacement a déjà copié les calques
    bool overOutline(QPointF docPos, Qt::KeyboardModifiers mods) const; // l'appui y déplacerait le contour
    bool duplicatePending_ = false; // Alt à l'appui : le calque est dupliqué au premier mouvement
    bool movePicked_ = false;       // la Sélection automatique a changé le calque actif à l'appui
public:
    // Valeurs montrées près du pointeur pendant un geste, une ligne par paire nom et valeur (canvasreadout.cpp)
    using ReadoutRows = std::vector<std::pair<QString, QString>>;
    ReadoutRows readoutRows() const;

private:
    void followReadout(QEvent* e); // après chaque évènement du pointeur ou du clavier
    QString rulerLength(double px, bool vertical, int moreDecimals) const; // dans l'unité des règles
    QPointer<QWidget> readout_;
    QPointF readoutPress_, readoutPos_;
    bool readoutMoved_ = false; // le pointeur a quitté le point d'appui
    QPointF pathShift_;         // chemin du glisser de la Sélection de tracé
    QPoint moved_;                       // déplacement déjà appliqué au calque (outil Déplacement)

    int cropEnds_ = 0;
    QSize cropHiddenAt_; // la taille du document quand le cadre a été caché
    img::CropFrame crop_, cropStart_;    // cadre de recadrage (document) et son état au début du glissement
    bool cropStartEdited_ = false;
    QPointF cropPress_, cropTo_;         // appui et pointeur (document) ; ligne de redressement
    // Le décalage d'aperçu (pixels du document avant rotation de la vue) ne modifie ni le document ni son défilement.
    QPointF cropShift_, cropStartShift_;
    QTransform cropPressInverse_; // la vue à l'appui reste la référence pendant que l'image bouge
    // Pixels conservés au-delà du canevas par un recadrage précédent, calculés à la demande.
    struct CropOutside {
        img::Document document;
        img::Pyramid tiles;
        QPoint origin;
    };
    std::unique_ptr<CropOutside> cropOutside_;
    struct CropStep {
        img::CropFrame frame;
        QPointF shift;
        bool fitted = false; // seulement mis aux proportions ou à la taille choisies, sans avoir été dessiné
    };
    mutable uint64_t cropTrimsAt_ = 0; // cropTrims, retenu pour cette révision du document
    mutable bool cropTrims_ = false;
    std::vector<std::optional<CropStep>> cropSteps_{std::nullopt}; // vide : cadre de départ
    size_t cropStep_ = 0;
    bool cropEdited_ = false;
    std::optional<PerspectivePlayback> pplay_;
    // Correction de perspective : quadrilatère (haut gauche, haut droit, bas droit, bas gauche, dans le document),
    // coins posés un par un au clic, partie saisie et état au début du glissement
    // Outils de tracé : sous-tracé que la Plume trace (-1 : aucun), points choisis (sous-tracé, point), partie saisie
    // (0 : ancrage, 1 : tangente d'entrée, 2 : de sortie, 3 : sous-tracé entier, 4 : segment), tracé au début du
    // glissement, nom de l'étape d'historique, trace de la Plume libre
    struct PathGrab {
        int sub = -1, knot = -1, part = -1;
        double t = 0;
    };
    // La ligne de point du menu et ce qu'elle vise : un point à supprimer, ou un segment à couper en t
    struct PointRow {
        PathGrab at;
        bool remove = false;
    };
    std::optional<PointRow> pointRow(QPointF docPos) const;
    bool lastMaskKnot(const img::Path& p); // vrai, avec un message
    std::optional<int> directMenuSubpath() const;
    int penSub_ = -1;
    bool penPicked_ = false; // Plume en cours de tracé : ses points choisis le sont par un Ctrl + clic, pas le bout par défaut
    uint64_t penBase_ = 0;    // état d'historique d'avant le dessin en cours : y revenir l'abandonne
    // Tracés finis par la Plume ou la Plume de courbure : outil, tracé, sous-tracé, points repris, états d'avant et du dernier point
    struct PenEnd {
        Tool tool;
        int target, sub;
        size_t kept;
        uint64_t base, last;
        bool closed;
    };
    std::vector<PenEnd> penEnds_;
    uint64_t penBack_ = 0;    // tracé rendu par Annuler : l'état où Rétablir le finit
    void penAgain();
    size_t penKept_ = 0;      // premiers points du sous-tracé en cours, repris d'un tracé ouvert
    bool penLeftSel_ = false; // le point choisi est resté d'un tracé que la plume vient de finir
    img::Knot penFirst_;      // premier point, avant l'appui qui ferme le tracé
    int freeformAt_ = -1;    // état d'historique du dernier trait de Plume libre dans le tracé de travail
    bool shiftAdds_ = false;
    void showShiftAdds(bool on);
    int anchorsHidden_ = -1; // tracé dont Échap a caché les points
    int anchorsHiddenAt_ = -1; // l'état d'historique où ils le sont (tracé de travail) ; -1 : tous
    bool anchorsAway() const;
    // Calque de forme dont Échap, avec Ajout de point d'ancrage, a caché le tracé : ni montré ni modifié jusqu'à un autre outil,
    // calque ou tracé, ou un de ses points pris avec Ctrl (PhotoCraft #33102) ; 0 : aucun
    uint64_t shapeAway_ = 0;
    Tool shapeAwayTool_ = Tool::AddAnchorPoint; // l'outil qui l'a caché, et pour la Sélection de tracé l'étape où elle l'a fait
    int shapeAwayAt_ = -1;
    bool shapePutAway() const;
    uint64_t drawnShape_ = 0; // calque de forme dont un outil de tracé a montré les points
    void trackDrawnShape();
    bool shapeUndrawn() const;
    Tool anchorsHiddenTool_{}; // l'outil de ce premier Échap : un autre repart de son propre premier Échap (PhotoCraft 5484840798)
    bool pathEndKey(class QKeyEvent* e);
    PathGrab componentAt(QPointF pos) const;
    PathGrab componentAt(const img::Path& p, bool layer, QPointF pos) const; // layer : le tracé d'un calque, qui remplit ses contours ouverts
    // Ctrl, seul ou avec Alt, prête la Sélection de tracé aux outils de forme le temps d'un geste (PhotoCraft #25464)
    bool lendsPathSelection(Qt::KeyboardModifiers mods) const;
    bool selectingComponents() const { return pathLent_ || tools_->tool == Tool::PathSelection; }
    void lentPathCancel();
    bool controlsOpen_ = false; // la boîte s'ouvre depuis les Options de transf., sur le cadre qu'elles montrent
    bool pressOpens_ = false;   // la boîte s'ouvre sous le bouton tenu : son avis attend le relâchement
    int heldNotice_ = 0;        // cet avis (Session::FilterNotice)
    bool pathLent_ = false; // l'appui en cours est celui de la Sélection de tracé prêtée
    bool idleEscape();
    std::optional<QString> transformHint() const; // aide de la boîte de transformation ouverte ; rien : celle de l'outil
    bool transformDragged_ = false; // le glisser en cours sur la boîte a bougé
    std::optional<QCursor> standInCursor(bool precise, Qt::KeyboardModifiers held) const;
    bool moveStandIn(Qt::KeyboardModifiers mods) const; // Ctrl tenu : l'outil Déplacement, le temps du geste
    void movePress(QPointF pos, Qt::KeyboardModifiers mods, bool standIn);
    bool layerMarqueeAdd_ = false, layerMarqueeStandIn_ = false;
    std::vector<int> layerMarqueeFrom_; // les calques choisis à l'appui, et l'actif (-1 : aucun)
    int layerMarqueeActive_ = -1;
    void pickMarqueeLayers();           // ceux que le cadre touche à présent (PhotoCraft #28543)
    void endLayerMarquee();
    QPointF layerMarqueePress_;         // le vrai point d'appui : la barre d'espace déplace le cadre, pas lui
    double layerMarqueeZoom_ = 0;       // celui de l'appui
    QRectF layerMarqueeRect() const;
    bool layerMarqueeLeft_ = false;     // le pointeur a quitté ce point : ce n'est plus un clic
    bool layerMarqueeClears_ = false; // parti d'un calque verrouillé : sans calque touché, plus aucun calque n'est sélectionné
    std::set<std::pair<int, int>> pathMarqueeBase_; // points déjà choisis quand le rectangle commence
    int pathMarqueeTarget_ = -1; // le tracé de ces points
    bool pathMissed_ = false;    // l'appui de la Sélection directe n'a touché aucun tracé modifiable
    std::set<std::pair<int, int>> pathSel_;
    int pathSelOf_ = -1; // le tracé que les outils modifiaient au dernier changement
    // Segment choisi par un clic de la Sélection directe (sous-tracé, point de départ) : Suppr le retire seul
    std::optional<std::pair<int, int>> pathSegment_;
    std::set<std::pair<int, int>> selectedSegment() const; // ses deux points tant qu'ils sont seuls choisis, sinon rien
public:
    // La symétrie de peinture en vigueur sur ce document, sauf pour Contour du tracé
    std::optional<img::Symmetry> activeSymmetry() const;
    bool beginSymmetryTransform(); // « Transformer la symétrie » : la boîte de Transformation manuelle autour des axes
private:
    PathGrab pathGrab_;
    img::Path pathStart_;
    static inline int liveQuestions_ = 0;
    std::set<std::pair<int, int>> transformedPoints_; // points choisis avant la boîte : repris si elle est annulée
    bool pathLiveAsk_ = false; // glisser de la Sélection directe sur une forme dynamique : la question au lâcher
    // Avant une retouche qui fait d'une forme dynamique un tracé normal (PhotoCraft live_shape_prompt) : vrai si le
    // tracé n'est pas une forme dynamique, si « Ne plus afficher » a été coché ou si la réponse est Oui
    bool liveShapeEditAllowed(const QString& title);
    bool liveShapeToPathAllowed(const QString& title); // la question elle-même, sauf « Ne plus afficher »
    bool transformDistortsLiveShape() const; // la boîte ouverte ferait d'une forme dynamique un tracé normal
    bool editingLiveShape() const;
    void dropLiveShape();
    QString pathLabel_;
    decltype(pathSel_) pathBefore_; // les points choisis avant l'appui
    bool pathOnSelected_ = false; // Sélection de tracé : l'appui est tombé sur un composant déjà choisi
    img::PathPoint pathIn_;    // sa tangente d'entrée avant l'appui
    bool pathOutOnly_ = false; // Conversion de point, Alt à l'appui sur un sommet : la tangente d'entrée reste
    bool pathAdded_ = false; // Ajout de point d'ancrage : le point vient d'être posé
    bool pathNewKnot_ = false, pathMoved_ = false, pathDuplicate_ = false, pathCopied_ = false, pathStill_ = false;
    bool pathConverted_ = false; // Conversion de point : le point vient d'être rendu à son sommet
    bool pathRetract_ = false, pathClosing_ = false, pathPulled_ = false; // Plume : tangente du dernier point reprise, fermeture
    std::vector<img::PathPoint> freeform_;
    std::vector<size_t> freeformStraights_; // indices des points atteints par un segment droit
    int freeformTarget_ = -1, freeformLayer_ = -1;
    bool freeformShape_ = false;
    void finishFreeform();
    void cancelFreeform();
    void retractFreeform();
    PathGrab pathHit(QPointF pos, bool handles) const;
    PathGrab pathHit(const img::Path& p, QPointF pos, bool handles) const;
    img::Path* currentPath() const;
    void aimPath(QPointF pos, Tool tool, bool direct, Qt::KeyboardModifiers mods);
    void aimMarquee(const QRectF& box);
    std::vector<int> convertedShapes() const; // les autres calques de forme choisis dont la Conversion de point prend le tracé, du haut vers le bas
    bool pathLocked() const;
    bool pathRefused(); // pathLocked, dit dans la barre d'état
    // L'autre tracé que l'outil montre et peut modifier, derrière currentPath() : le tracé de travail non choisi, ou le tracé
    // choisi pendant que l'outil modifie celui de travail
    const img::Path* otherPath(Qt::KeyboardModifiers mods) const;
    void pathPress(QPointF pos, QPointF docPos, Qt::KeyboardModifiers mods);
    void pathDrag(QPointF docPos, Qt::KeyboardModifiers mods);
    QPointF pathSelectionDelta(QPointF delta, Qt::KeyboardModifiers mods) const;
    QPointF alignedPathDelta(QPointF delta, bool locked) const;
    void pathRelease();
    void letTypePathGo(); // la Sélection de tracé lâche le tracé d'un texte
    void clickOtherShape(QPointF pos);
    PathGrab freeformEndAt(QPointF pos, Qt::KeyboardModifiers mods) const;
    bool penClosesAt(QPointF pos) const; // un appui de la Plume y ferme le sous-tracé en cours
    PathGrab penEndAt(QPointF pos, Qt::KeyboardModifiers mods) const; // l'extrémité ouverte qu'un appui de la Plume reprendrait
    const img::Path* penResumable() const;
    void penStart(int sub, size_t kept); // la Plume dessine le sous-tracé sub
    void penEnd(bool chosen = true);     // elle a fini : le tracé qu'elle dessinait devient le tracé choisi
    void penResume(img::Subpath& s, PathGrab g);
    std::vector<PathGrab> penHandles() const; // tangentes montrées du tracé en cours
    PathGrab penHandleAt(QPointF pos, Qt::KeyboardModifiers mods) const; // la tangente du tracé en cours qu'Alt saisirait
    void commitFreeform(img::Subpath path);
    void finishMagneticPen(bool closed, bool straight);
    void paintPaths(QPainter& p);
    static void updateCurvature(img::Subpath& s, size_t kept = 0);
    std::optional<img::Quad> pquad_;
    std::vector<QPointF> pclicks_;
    img::Quad pquadStart_{};
    int pquadPart_ = -1, pquadPicked_ = PerspectiveMove;
    int cropPart_ = CropNone;

    TransformState transformStart_;      // valeurs au début du glissement
    int transformPart_ = TransformMove;
    bool moveResumes_ = false; // le glisser reprend les pixels qui flottent
    std::optional<TextMatch> textMatch_;
    void revealText(const img::TextContent& t, const TextLayoutInfo& layout, int from, int to);
    QPointF pivotGrab_; // du point de référence à l'appui qui l'a saisi, en pixels du document
    TransformMode transformMode_ = TransformMode::Free;

    // Contour de la sélection
    std::vector<img::Edge> ants_;
    QRect transformedAnts_;              // contour projeté, en pixels de la vue avant rotation
    QRect antsBounds_;                   // en pixels du document
    QTimer antsTimer_;
    int antsPhase_ = 0;
};

// Le temps d'un dessin, le zoom et la place de l'image tels qu'ils se montrent pendant un palier de zoom
class CanvasWidget::Painted {
public:
    explicit Painted(CanvasWidget& view);
    ~Painted();
    Painted(const Painted&) = delete;
    Painted& operator=(const Painted&) = delete;

private:
    CanvasWidget& view_;
    double zoom_;
    QPointF offset_;
    std::optional<QPointF> exact_;
};
