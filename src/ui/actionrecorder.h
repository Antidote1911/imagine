// Gestes des panneaux et des outils relevés par le panneau Actions, comme le journal de PhotoCraft (engine-core,
// cmd/actions_*). Une étape dit ce que fait le geste avec les évènements natifs d'un .atn (img::atn::Op, joués par
// MainWindow::playPhotoshopOp) ou la commande de menu équivalente. Les calques, les couches et les tracés sont nommés, pour
// que l'étape se rejoue sur un autre document. Sans enregistrement, pendant une lecture ou une commande de menu, rien
// n'est relevé.
#pragma once

#include "core/psd/atn.h"

#include <QStringList>

#include <optional>
#include <string>
#include <utility>
#include <vector>

class ActionsPanel;
class Session;
namespace img {
class Document;
struct Artboard;
struct FillContent;
struct Layer;
}

namespace recorder {

using Op = img::atn::Op;
using Kind = img::atn::Op::Kind;

// L'étape peut se fondre dans la dernière quand c'est la même : un champ réglé par à-coups garde sa dernière valeur, les
// déplacements aux flèches et ceux d'une même pièce flottante s'ajoutent (PhotoCraft). Start : une nouvelle étape, que les
// suivantes peuvent compléter
enum class Merge { None, Replace, Add, Start };

void attach(ActionsPanel* panel); // celui qui enregistre ; nullptr : plus aucun
bool on();
bool strokes(); // et « Permettre l'enregistrement d'outil »
void add(const std::vector<Op>& ops, Merge merge = Merge::None);
void add(const Op& op, Merge merge = Merge::None);
void command(const char* id, std::vector<std::string> values = {}, bool dialog = false);
// Comme add ; et la commande de menu en cours s'enregistre comme cette étape, au lieu d'elle et des champs de sa boîte
void instead(const std::vector<Op>& ops);
// La commande de menu en cours ne s'enregistre pas : le geste qui la termine le fera
void drop();
// Le temps de sa portée, les étapes attendent ; drop les oublie : ce qu'elles disent n'a pas eu lieu
class Held {
public:
    Held();
    ~Held();
    void drop() { steps_.clear(); }
    Held(const Held&) = delete;
    Held& operator=(const Held&) = delete;

private:
    friend void send(const img::ActionStep& step, Merge merge);
    std::vector<std::pair<img::ActionStep, Merge>> steps_;
};
// De même, comme la commande id avec ces réglages : une boîte dont des champs ne valent que pour ce document
void insteadCommand(const char* id, std::vector<std::string> values, bool dialog = false); // dialog : l'étape rouvre sa boîte
// Le fond du plan de travail actif, ou de tous les plans choisis, et son étape s'il change (PhotoCraft layer.artboard.set)
void boardBackground(Session& s, const img::Artboard& next, bool chosen);
// Dupliquer le calque actif sous le nom name dans le plan de travail board (son identifiant) de doc
std::optional<Op> boardCopyOp(const img::Document& doc, uint64_t board, const std::string& name);
// La couche c (Session::channelCopy) de s vient d'être dupliquée : to : Op::ChannelTo, document : le nom de l'ouvert
void duplicatedChannel(const Session& s, int c, const std::string& name, bool invert, int to, const std::string& document = {});
// Le calque Dégradé actif, modifié sur l'image ou par ses panneaux, dans son cadre : parts (Op::GradientParts), ou ce qui a
// changé de before à after ; dialog : par sa boîte, où un style changé ne garde pas les deux bouts
Op gradientOp(const img::FillContent& before, const img::FillContent& after, img::Rect frame, int parts = 0, bool dialog = false);
void gradient(const img::FillContent& before, const img::FillContent& after, img::Rect frame, int parts = 0);
// Le choix d'un tracé (rang dans le document, −1 aucun, −2 celui du calque) : par son nom, le tracé de travail et celui du
// calque à part
Op pathChoice(const img::Document& doc, int index);
// Le tracé index du document, tel qu'une retouche l'a laissé ; la commande de menu en cours s'enregistre comme cette étape.
// draws : la Plume le dessine, il sera choisi
void path(const img::Document& doc, const QString& label, int index, int chosen, bool draws = false);
// Ce qui a changé dans l'aspect d'un calque : style, opacité, fond, mode et options de fusion avancées
std::vector<Op> look(const img::Layer& before, const img::Layer& after);

// Un calque par son nom et son rang parmi ceux du même nom, du haut
int ordinal(const img::Document& doc, int layer);
Op layer(const img::Document& doc, int layer, int how = 0); // Op::SelectLayer ; how : 1 ajouté, 3 retiré
// Les calques choisis passent d'une sélection à l'autre
struct Picked {
    std::vector<int> layers;
    int active = -1;
    bool operator==(const Picked&) const = default;
};
Picked picked(const img::Document& doc);
void selection(const img::Document& doc, const Picked& before);

void dynamicMask(const Session& s); // les réglages du masque dynamique choisi viennent de changer
// Un masque composé du calque actif a changé (Op::MaskEdit) ; mask : son rang, −1 : le masque choisi
void maskEdit(Op::MaskPart part, double value, int mask = -1, const std::string& name = {});

QString label(const Op& op); // nom de l'étape
QStringList details(const Op& op);

} // namespace recorder
