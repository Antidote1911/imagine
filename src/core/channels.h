// Couches alpha (panneau Couches) : des images en niveaux de gris gardées avec le document, comme dans
// Photoshop. Blanc : sélectionné ; noir : non sélectionné. « Mémoriser la sélection » en crée une ; « Récupérer la
// sélection » la relit. Affichage : une couche seule en gris, ou en surimpression colorée sur l'image.
#pragma once

#include "layermask.h"
#include "nativepixels.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace img {

class Document;

// Une couche se reconnaît d'un état de l'historique à l'autre à ce numéro : son œil et la cible la suivent quand les rangs
// changent (PhotoCraft #27562). 0 : pas encore numérotée. Deux couches de même contenu restent égales.
struct ChannelId {
    uint64_t value = 0;
    bool operator==(const ChannelId&) const { return true; }
};

struct AlphaChannel {
    std::string name;
    LayerMask plane{0};                 // gris ; hors de ses tuiles : noir (non sélectionné)
    std::array<float, 3> color{1, 0, 0}; // couleur de la surimpression (Options de couche)
    float opacity = 0.5f;
    bool selectedAreas = false;         // « La couleur indique : Zones sélectionnées » (sinon zones masquées)
    bool visible = false;               // œil du panneau Couches
    bool quickMask = false;             // couche « Masque » du mode Masque (Sélection › Mode Masque, Q)
    bool spot = false;                  // ton direct : une encre (color), opacity est sa Densité (0 : transparente)
    bool fromNothing = false;           // mode Masque entré sans sélection : resté blanc, il n'en redonne pas
    ChannelId id = {};
    bool operator==(const AlphaChannel&) const = default;
};

// Un numéro neuf aux couches qui n'en ont pas, ou qui ont celui d'une couche placée avant elles (une copie)
void numberChannels(std::vector<AlphaChannel>& channels);
// Rang de la couche `id` ; −1 : absente
int channelPlace(const std::vector<AlphaChannel>& channels, ChannelId id);
// L'œil n'est pas dans l'historique : chaque couche garde celui qu'elle avait dans `shown`, une autre a le sien
void keepEyes(std::vector<AlphaChannel>& channels, const std::vector<AlphaChannel>& shown);

// Couleurs à l'écran des encres d'impression (cyan, magenta, jaune, noir) que prend une image passée en Multicouche (PhotoCraft)
inline constexpr std::array<std::array<float, 3>, 4> kProcessInks{{{0.f, 0.682f, 0.937f}, {0.925f, 0.f, 0.549f}, {1.f, 0.949f, 0.f}, {0.137f, 0.122f, 0.125f}}};

// Lignes de couleur du panneau Couches sous la couche composite : 3 (RVB, Lab), 4 (CMJN) ou aucune (gris, bitmap,
// bichromie et couleurs indexées n'ont que la composite ; Multicouche n'a que ses encres)
int panelColors(const Document& doc);
bool hasComposite(const Document& doc); // faux en Multicouche
// Couches d'un document, au plus : couleurs, couches alpha, tons directs et mode Masque ; la transparence ne compte pas
// (PhotoCraft #29077)
inline constexpr int kMaxDocumentChannels = 56;
int usedChannels(const Document& doc);
// Celles que demande le document dans un autre mode : les encres d'un Multicouche deviennent les couleurs du nouveau mode, et
// le mode Masque finit en Multicouche et en couleurs indexées
int channelsNeeded(const Document& doc, ColorMode mode);
// Numéros des couches dans Session et le panneau : −1 composite, 0.. couleurs, puis alphaBase + k la couche alpha k
int alphaBase(const Document& doc);
// Toutes les couches de couleur sont-elles montrées ? aucune ?
bool allColorsShown(const Document& doc);
int colorsShown(const Document& doc);
// Valeurs des couches de couleur de l'image, posée sur du blanc, 0 à 1 (panelColors par pixel) : ce que montrent le
// panneau et l'affichage d'une couche. Une encre se lit en ton (1 : pas d'encre). En 32 bits, valeurs encodées en sRVB.
void channelTones(const Document& doc, Rect r, float* out);
// Une couche de couleur (−1 : la composite d'une image en niveaux de gris) en couche alpha : les mêmes valeurs, à la
// profondeur du document
LayerMask channelFromColor(const Document& doc, int channel);

// Affichage du document selon les couches montrées (œil du panneau Couches) : toutes les couches de couleur,
// l'image ; une seule, ses valeurs en gris ; deux, l'image sans la troisième. Les couches alpha visibles sont
// posées en surimpression ; seules (aucune couche de couleur), la première se montre en gris. Sert à
// l'affichage seulement : l'enregistrement et l'export prennent l'image.
// Document::maskView montre en plus le masque de fusion du calque actif, seul ou en surimpression.
void compositeView(const Document& doc, Rect r, uint8_t* out, std::ptrdiff_t stride);
// Préférence « Afficher les couches en couleur » (PhotoCraft #2385) : une couche seule se montre dans sa teinte, au panneau Couches comme
// sur l'image ; la Luminosité d'un document Lab et le noir restent en gris
void setChannelsInColor(bool on);
bool channelsInColor();
// La couleur d'une couche dont le ton est v ; en gris sans la préférence
std::array<uint8_t, 3> channelTint(ColorMode mode, int channel, uint8_t v);
bool viewIsPlain(const Document& doc); // l'affichage est l'image même
// Le gris montré à la place de l'image, opaque : le masque de fusion seul, sinon, toutes les couleurs cachées, la première couche
// visible, le masque temporaire ou le masque en surimpression. Faux si l'image se voit (PhotoCraft #2555)
bool shownGray(const Document& doc, Rect r, uint8_t* out, std::ptrdiff_t stride);
int loneChannel(const Document& doc); // la seule couche d'un document Multicouche, masque temporaire à part ; -1 sinon

// Les encres du document imprimées sur out (opaque après) : toutes les couches d'un document Multicouche, une couche
// alpha y comptant pour de l'encre noire là où elle n'est pas sélectionnée ; ailleurs, les tons directs montrés.
// visibleOnly : seulement les couches dont l'œil est allumé. Règle de PhotoCraft, avec l'engraissement des tons
// directs de Couleurs… (core/colormanage.h)
void printInks(const Document& doc, Rect r, uint8_t* out, std::ptrdiff_t stride, bool visibleOnly);
// Les mêmes encres, toutes, sur under : RVBA de 0 à 1, sans l'arrondi à 8 bits
void printInksExact(const Document& doc, Rect r, const uint8_t* under, std::ptrdiff_t stride, float* out);
// Encre imprimée pour une valeur v (0 à 1) avec un engraissement de percent à 50 %
float dotGain(float v, float percent);

// Peinture dans certaines couches de couleur seulement (panneau Couches : Rouge, Vert ou Bleu ciblés) : les
// couches non ciblées (bits 1 rouge, 2 vert, 4 bleu ; CMJN : 1, 2, 4, 8) et la transparence reprennent leurs valeurs d'avant.
// Renvoie la zone changée (vide si rien).
Rect keepChannels(Layer& now, const Layer& before, uint8_t targets);
// La même chose sur les valeurs exactes d'un document qui n'est pas en RVB 8 bits (après settle)
Rect keepChannels(Layer& now, const Layer& before, uint8_t targets, const DocumentColor& color);

// Sélection d'après une couche alpha, et couche d'après une sélection
// Une couche alpha garde le gris qu'elle montre. En « Zones sélectionnées », le noir y est sélectionné (PhotoCraft #17641) ; le mode Masque
// garde toujours la force de la sélection, un ton direct son encre.
bool blackSelects(const AlphaChannel& c);
Mask selectionFromChannel(const AlphaChannel& c, int width, int height);
void storeSelection(AlphaChannel& c, Mask selection); // l'inverse de selectionFromChannel
LayerMask channelFromSelection(const Mask& selection);
// Ctrl + clic sur une couche de couleur : sélection d'après ses valeurs dans l'image (sur blanc là où elle est
// transparente, une encre en ton) ; channel −1 (composite) : la luminosité (0,3 R + 0,59 V + 0,11 B)
Mask selectionFromColorChannel(const Document& doc, int channel);

// ---------------------------------------------------------------- menu du panneau Couches (PhotoCraft spot.rs)
// Image › Mode › Niveaux de gris avec une seule couche ciblée (PhotoCraft #29064) : elle devient toute l'image, sans
// conversion, avec le profil gris de travail ; calques et autres couches partent. color : une couche de couleur, sinon la
// couche alpha alpha (un ton direct se lit en ton). Faux depuis un mode sans couleurs à perdre ou sans cette couche
bool extractChannel(Document& doc, int color, int alpha, const std::string& background);
// Diviser les couches : un document en niveaux de gris par couche de couleur puis par couche alpha, de même
// profondeur et résolution. Rien si l'image a plus d'un calque ou un groupe (canSplit).
bool canSplit(const Document& doc);
std::vector<Document> splitChannels(const Document& doc, const std::string& background);
// Dupliquer la couche vers un nouveau document : la couche seule, en niveaux de gris, à la taille, la profondeur et la
// résolution de like (PhotoCraft, gray_document). tones : plane vient de channelFromColor, dont les valeurs sont encodées en
// 32 bits ; le document les reprend en lumière linéaire
Document channelDocument(const Document& like, const LayerMask& plane, const std::string& background, bool tones = false);
// Fusionner les couches : des documents gris de même taille deviennent les couches d'un document mode (RVB, CMJN ou
// Lab) ; ceux en trop, des couches « alpha n ». Vide s'ils ne conviennent pas.
// Ce qu'elle accepte (PhotoCraft #32099) : des niveaux de gris à plat, sur le seul arrière-plan, de la taille et de la profondeur de like
bool canMergeChannels(const Document& doc, const Document& like);
std::optional<Document> mergeChannels(const std::vector<const Document*>& sources, ColorMode mode, const std::string& background, const std::string& alpha);
// Fusionner la couche de ton direct : l'image aplatie avec l'encre de la couche k imprimée dessus
bool mergeSpotChannel(Document& doc, int k, const std::string& background);

} // namespace img
