// Curseurs des outils de peinture et état de Verr. maj. Le dessin suit celui de PhotoCraft (bibliothèque craft-libs,
// pointer_art.rs, aspect « monochrome ») : noir ou blanc selon l'image pour l'anneau, noir sur halo blanc pour la croix
// précise et l'icône de l'outil. Les longueurs sont en points d'écran.
#pragma once

#include <QCursor>
#include <QObject>
#include <QPainterPath>
#include <QPixmap>

#include <optional>

class QPainter;

// Verr. maj échange les curseurs précis et les autres. Qt ne donne pas son état : Windows le lit, ailleurs il vient des
// touches reçues (l'état d'avant chaque touche, inversé par Verr. maj elle-même). Une bascule faite pendant qu'une autre
// application a le clavier n'est donc vue qu'à la touche suivante.
class CapsLock : public QObject {
    Q_OBJECT
public:
    static CapsLock& instance();
    bool on() const;
    void force(std::optional<bool> state); // pour les tests ; nullopt : retour à l'état lu
signals:
    void changed();
protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
private:
    CapsLock();
    bool read() const;
    bool seen_ = false, last_ = false;
    std::optional<bool> forced_;
};

namespace paintcursors {

// Écarts et longueurs de PhotoCraft
inline constexpr double kCentreArm = 3;     // bras de la croix au centre d'une pointe
inline constexpr double kSmallTip = 3;      // une pointe plus étroite reçoit quatre bras autour d'elle
inline constexpr double kSmallRoundTip = 5; // de même en Pointe normale pour une pointe ronde, sans angle ni aplatissement
inline constexpr double kSmallTipGap = 5;   // vide entre la petite pointe et ses bras
inline constexpr double kSmallTipArm = 5;   // longueur de ces bras
inline constexpr double kSmallTipDot = 0.5; // rayon du plus petit point montré
inline constexpr int kIconSide = 24;        // côté de l'icône du curseur Standard, le point actif en son centre

// Anneau : halo de halo points de large, à peine visible (un quart d'opacité), sous une ligne du tiers de sa largeur,
// noire (dark) ou blanche
void paintRing(QPainter& p, const QPainterPath& outline, double halo, bool dark);
// Croix au centre d'une pointe, de la couleur de l'anneau
void paintCentre(QPainter& p, QPointF at, bool dark);
// Quatre bras autour d'une pointe trop petite pour se voir, dont le point le plus éloigné est à extent du pointeur
void paintSmallTipArms(QPainter& p, QPointF at, double extent, bool dark);
// Croix précise : un point sur le pixel visé et quatre bras qui s'arrêtent avant lui
void paintPrecise(QPainter& p, QPointF at);
// Icône d'un outil, noire sur halo blanc, centrée
void paintToolIcon(QPainter& p, const QString& icon, QPointF at, qreal ratio);

// Les mêmes en curseurs du système
QCursor precise(qreal ratio);
QCursor toolIcon(const QString& icon, qreal ratio);
// Cible de prélèvement (Alt du Tampon de duplication et des Correcteurs) : petit cercle et croix au centre
QCursor sampleTarget(qreal ratio);

// Croix ouverte de « Précis » pour les outils sans pointe (PhotoCraft, crosshair) : quatre bras de 2 à 9 points, rien sur
// le pixel visé
void paintCross(QPainter& p, QPointF at);
QCursor cross(qreal ratio);

// Curseurs « Standard » des outils sans pointe (PhotoCraft, pointer_art.rs). Chacun est gardé : le redonner au système à
// chaque mouvement de la souris ne le refait pas
// Petit signe en bas à droite : ce qu'un appui ferait (PhotoCraft, CursorBadge). Star : le × et le + superposés, sous Précis ;
// Close : fermer le tracé ; Continue : le reprendre ; Arrow : déplacer la pièce ; Scissors : couper les pixels ; Copy : les copier
enum class Mark { None, Add, Subtract, Intersect, Star, Close, Continue, Arrow, Scissors, Copy };
QCursor crossWithIcon(const QString& icon, qreal ratio); // petite croix, l'icône en bas à droite
QCursor crossWithMark(Mark mark, qreal ratio);           // croix ouverte et signe
QCursor arrowWithIcon(const QString& icon, qreal ratio, Mark mark = Mark::None); // flèche, la pointe sur le point actif, et l'icône
QCursor arrowWithMark(Mark mark, qreal ratio);           // flèche pleine et signe
QCursor iconAt(const QString& icon, QPointF tip, qreal ratio, Mark mark = Mark::None); // l'icône, son point tip (boîte de 24)
                                                                                       // sur le point actif
QCursor arrow(bool hollow, qreal ratio, Mark mark = Mark::None); // flèche pleine ou creuse des outils de tracé
QCursor objectSelection(qreal ratio);    // croix et petit rectangle pointillé
QCursor verticalType(bool boxed, qreal ratio); // barre en I couchée, dans un cadre pointillé ou seule
QCursor newText(qreal ratio);            // barre en I debout sur sa ligne de base, dans un cadre pointillé
QCursor noteSheet(qreal ratio);          // feuille au coin plié
QCursor fourDots(qreal ratio);           // Lasso magnétique, Précis, largeur 1
QCursor circle(double radius, qreal ratio); // Lasso magnétique, Précis : sa largeur, avec la croix au centre

// Petite image des préférences : un trait d'exemple et le curseur choisi à son bout (PhotoCraft, cursor_preview_image)
QPixmap preview(bool painting, int cursor, bool centre, int weight, qreal ratio);

} // namespace paintcursors
