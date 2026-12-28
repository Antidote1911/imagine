// Barre d'outils verticale, dans l'ordre et avec les groupes de Photoshop. Un bouton par groupe : un clic
// prend l'outil courant du groupe, un appui long (ou un clic droit) ouvre le menu des outils du groupe.
// Les outils qui ne sont pas encore faits sont grisés. Edition › Barre d'outils… la personnalise : groupes
// réordonnés, outils mis de côté sous le bouton « … » (Outils supplémentaires).
#pragma once

#include "toolstate.h"

#include <QPointer>
#include <QToolBar>
#include <QToolButton>

#include <vector>

class ColorWell;
class ToolFlyout;
class QTimer;
class QButtonGroup;

// Disposition de la barre : les groupes de haut en bas, puis les outils supplémentaires
struct ToolbarLayout {
    std::vector<std::vector<Tool>> groups;
    std::vector<Tool> extras;
    bool extrasKeysOff = false; // « Désactiver les raccourcis des outils supplémentaires masqués » (PhotoCraft #12594)
    // « Afficher : », les boutons du bas de la barre (PhotoCraft #28257)
    struct Shown {
        bool more = true, colors = true, quickMask = true, screenMode = true;
        bool operator==(const Shown&) const = default;
    } shown;
    static ToolbarLayout defaults();
    static ToolbarLayout load(); // la disposition enregistrée (les outils absents reviennent à leur place)
    void save() const;
    bool operator==(const ToolbarLayout&) const = default;
};

class ToolBox : public QToolBar {
    Q_OBJECT
public:
    explicit ToolBox(ToolState* tools, QWidget* parent = nullptr);

    void setCurrent(Tool tool);
    // Les outils employés, le dernier devant : gardés d'un lancement à l'autre (PhotoCraft #3569)
    const std::vector<Tool>& recentTools() const { return recent_; }
    void setRecentTools(const std::vector<Tool>& recent);
    void lend(std::optional<Tool> shown); // montre un autre outil le temps d'une boîte, sans le retenir ; vide : remontre l'outil en main
    void showDefaults(); // Réinitialiser tous les outils : chaque case remontre le premier outil de son groupe (PhotoCraft #18193)
    // Raccourci clavier : prend le dernier outil employé parmi ceux de cette lettre ; avec cycle = true (Maj + lettre),
    // ou s'il est déjà actif quand Maj n'est pas exigée (préférence), passe au suivant. Quand les raccourcis des outils
    // supplémentaires sont désactivés, seuls les outils de la barre sont pris ; la lettre dont le dernier outil employé
    // est masqué ne fait rien.
    void selectByKey(char key, bool cycle);
    bool shiftKeyForSwitch = true; // Préférences › « Utiliser Maj pour changer d'outil »
    ColorWell* colorWell() const { return well_; }
    QToolButton* quickMaskButton() const { return quickMask_; } // Mode Masque (Q)
    void setToolbarLayout(const ToolbarLayout& layout);
    const ToolbarLayout& toolbarLayout() const { return layout_; }
    void setShown(ToolbarLayout::Shown shown); // sans rien enregistrer
    int groupCount() const { return static_cast<int>(groups_.size()); }
    // Info-bulles enrichies (PhotoCraft #17389) : la carte de l'outil (nom, lettre, ce qu'il fait) au lieu du libellé
    static inline bool richTooltips = true;
    // Préférences › « Afficher les groupes d’outils au survol dans la barre d’outils » (PhotoCraft #28430)
    void setGroupsOnHover(bool on);
    void setScreenMode(int mode); // coché dans le volet du bouton (0 à 2)
    ToolFlyout* flyout() const { return flyout_; }
    static QString toolTip(Tool tool); // la carte ou « Outil Pinceau (B) »
    void refreshTips();
    static constexpr int kCardDelay = 1200; // ms d'immobilité avant la carte, plus long que pour un libellé (PhotoCraft #28434)
    QToolButton* extrasButton() const { return extras_; }
    // Bouton du groupe ou « … » pour un outil supplémentaire. front indique si l'outil est visible sur le bouton.
    QToolButton* buttonOf(Tool tool, bool& front) const;

signals:
    void toolSelected(Tool tool); // au clavier
    void toolClicked(Tool tool);  // à la souris
    void customizeRequested(); // « Modifier la barre d'outils… » du bouton « … »
    void quickMaskDoubleClicked();
    void screenModeClicked(bool back);
    void screenModeChosen(int mode); // dans le volet du bouton
    void toolDoubleClicked(Tool tool); // double-clic sur un outil (Zoom : 100 %, Main : taille écran, Rotation de l'affichage : 0°)

public:
    void showOneColumn(); // Réinitialiser un espace de travail intégré

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Group {
        std::vector<Tool> tools;
        Tool current;
        QToolButton* button;
        QWidget* divider = nullptr;
    };
    void takeExtra(); // le dernier outil supplémentaire employé, sinon le premier
    void showGroupTool(Group& g, Tool tool);
    std::optional<Tool> lentOver_; // l'outil que montrait la case prise par lend
    void rebuild();
    void arrange();

    ToolState* tools_;
    ToolbarLayout layout_;
    std::vector<Group> groups_;
    std::vector<Tool> recent_; // les outils employés, le dernier devant
    QWidget* groupsBox_ = nullptr;
    QButtonGroup* groupButtons_ = nullptr;
    QToolButton* columnsButton_ = nullptr;
    int preferredColumns_ = 1;
    QToolButton* screenMode_ = nullptr;
    QWidget* footerDivider_ = nullptr;
    QToolButton* extras_ = nullptr;
    ColorWell* well_;
    QToolButton* quickMask_ = nullptr;
    ToolFlyout* flyout_;
    bool groupsOnHover_ = true, altClick_ = false;
    QTimer* cardTimer_ = nullptr;
    QPointer<QToolButton> cardButton_;
};
