// Panneau Compositions de calques, comme celui de Photoshop (règles de PhotoCraft, core/layercomps.h) : en tête
// « Dernier état du document », puis les compositions ; la case de gauche applique, un double clic ouvre les
// options ; à droite, trois marques disent ce qu'elle applique et se changent d'un clic, ou d'un glisser sur plusieurs
// lignes ; en bas Mettre à jour la visibilité, la position, l'apparence, Appliquer la précédente, la suivante,
// Mettre à jour la composition, Créer une composition, Supprimer. Le menu contextuel reprend le menu du panneau.
#pragma once

#include <optional>
#include <utility>
#include <QWidget>
#include <cstdint>

class QListWidget;
class QListWidgetItem;
class QToolButton;
class Session;
namespace img {
struct LayerComp;
}

class LayerCompsPanel : public QWidget {
    Q_OBJECT
public:
    explicit LayerCompsPanel(QWidget* parent = nullptr);
    void setSession(Session* session); // nullptr : aucun document

    QListWidget* list() const { return list_; }
    uint32_t selectedComp() const; // 0 : aucune (ou le dernier état du document)

    // Les commandes du panneau et de son menu
    void newComp();                 // ouvre la boîte « Nouvelle composition de calques »
    void applyComp(uint32_t id);    // 0 : rétablir le dernier état du document
    void step(int delta);
    void update(int what);          // 0 tout, 1 visibilité, 2 position, 3 apparence
    void deleteSelected();
    void duplicateSelected();
    void editOptions(uint32_t id);  // ouvre « Options de composition de calques »
    void rename(uint32_t id, const QString& name);
    void setOption(uint32_t id, int option, bool on); // 0 visibilité, 1 position, 2 apparence
    void clearWarning(uint32_t id); // 0 : tous les avertissements

    // La boîte des options (nouvelle composition ou options) ; faux si annulée
    static bool askOptions(QWidget* parent, const QString& title, img::LayerComp& comp);

private:
    void recordApplied(uint32_t id);
    void refresh();
    void showMenu(const QPoint& pos);

    Session* session_ = nullptr;
    QListWidget* list_ = nullptr;
    QToolButton *updateVisibility_ = nullptr, *updatePosition_ = nullptr, *updateAppearance_ = nullptr;
    QToolButton *previous_ = nullptr, *next_ = nullptr, *update_ = nullptr, *new_ = nullptr, *delete_ = nullptr;
    bool refreshing_ = false;
    std::optional<std::pair<const void*, uint32_t>> cleared_; // document et composition appliquée quand la choisie a été supprimée
};
