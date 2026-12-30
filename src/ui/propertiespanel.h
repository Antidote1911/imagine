// Propriétés suit la cible du document (PhotoCraft, panels/properties.rs). Les sections repliables
// partagent les commandes des menus, les éditeurs de réglages et les panneaux Caractère et Paragraphe.
// Le cadre de transformation couvre la sélection. Les options de texte, de forme et de masque
// concernent le calque actif. Le document propose la zone de travail, les unités et les repères.
#pragma once

#include <QPointer>
#include <QWidget>
#include <QSet>
#include <functional>
#include <memory>
#include <array>
#include <optional>
#include <vector>

#include "core/adjust.h"
#include "core/geometry.h"
#include "core/textlayer.h"

class QAction;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class AdjustDialog;
class QLabel;
class QScrollArea;
class QToolButton;
class QVBoxLayout;
class Session;
class CharacterPanel;
class ParagraphPanel;
struct ToolState;

class PropertiesPanel : public QWidget {
    Q_OBJECT
public:
    using CommandLookup = std::function<QAction*(const QString&)>;
    explicit PropertiesPanel(CommandLookup commands, ToolState* tools, QWidget* parent = nullptr);
    void refreshText(bool editing);
    void setDynamicText(const img::TextContent* t, bool enabled); // section Texte dynamique ; nul sans texte
    img::Resample interpolation = img::Resample::BicubicAutomatic; // Préférences › Général › Interpolation de l'image, pour L et H
    void setRulerUnit(int unit);
    void setSession(Session* s, std::vector<int> components = {}); // et rafraîchit
    void refresh();
    // Clic sur une vignette du calque : le masque d'un calque de réglage a sa page, son réglage la sienne
    void showLayerMask(int layer, bool mask);
    bool overTransformFields(const QWidget* w, QPoint global) const; // un clic reçu par w tombe sur L, H, X ou Y
    bool holdsTransformFields(const QWidget* w) const; // w contient ces champs, ou en est un
    void transformStateChanged(); // champs lus seulement pendant une transformation
    void setAlignState(bool align, bool boards); // boutons d'alignement, et Aligner sur, grisé avec des plans de travail
    void setTransformBox(const std::optional<QRectF>& box); // cadre montré à la place des limites, champs grisés
    // Les cadres, tels que la section Transformer les compte, des calques qu'une transformation de plusieurs calques ou
    // d'un groupe emporte (vide pour un calque seul)
    static std::vector<QRectF> memberFrames(const Session& session);
    // Construit dans host les commandes du calque de réglage index (la boîte du réglage, sans OK ni Annuler)
    using AdjustmentEditor = std::function<void(QWidget* host, int index)>;
    void setAdjustmentEditor(AdjustmentEditor e) { adjustmentEditor_ = std::move(e); }
    bool adjustmentShown() const; // d'un calque de réglage : ses commandes, pas un masque
    bool hasAdjustmentMenu() const; // le panneau montre un réglage ayant ses propres commandes de menu
    static bool autoSelectParameter(); // Sélection automatique du paramètre, au menu du panneau
    static void setAutoSelectParameter(bool on);
    static bool levelsClipping(); // Afficher l'écrêtage des points noir et blanc, au même menu
    static void setLevelsClipping(bool on);
    void fillLevelsMenu(class QMenu& menu); // lignes d'un calque Niveaux
    bool atDefaults() const; // le réglage montré est celui que Réinitialiser donne
    void resetAdjustment(); // valeurs par défaut du réglage ; Vibrance passe d'abord par ses valeurs d'ouverture
    void resetToDefaults();
    void restoreAdjustment(); // le réglage qu'avait le calque actif quand le panneau l'a montré, en un seul état d'historique
    AdjustDialog* adjustmentEditor() const; // pour les tests

    // Pour les tests
    QString kind() const; // texte de l'en-tête : « Calque de pixels », « Document »…
    QDoubleSpinBox* field(const QString& name) const; // « width », « height », « x », « y », « canvasWidth »…

signals:
    void alignRequested(int edge);
    void alignToChanged();
    void textChanged();
    void dynamicTextSwitched(bool on);
    void dynamicSpacingChanged(bool words, double value); // fraction : 1 = 100 %
    void familyHovered(const QString& family);
    void textColorTried(const QColor& color); // sélecteur de couleurs du texte ouvert ; invalide : l'essai finit
    void orientationRequested();
    void rulerUnitRequested(int unit);
    void mergeShapesRequested();
    void message(const QString& text);
    void editAdjustmentRequested(int layer);
    void smartInterpolationRequested(img::Resample method);
    void canvasSizeRequested(const QRect& r); // nouvelle zone de travail dans l'ancienne (centrée, comme PhotoCraft)

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void rebuild();
    void updateTransformFields(const QRectF& box);
public:
    // Densité (%) et Contour progressif (px) d'un masque, curseur et champ (aussi dans la barre des tâches du masque) ;
    // set(densité, contour, valider), commit : le curseur lâché fait l'état d'historique
    static void maskSliders(QObject* context, QVBoxLayout* sec, const QString& prefix, float density, float feather, bool enabled,
                            const std::function<void(float, float, bool)>& set, const std::function<void()>& commit, bool tips = true);
private:
    void documentBody(QVBoxLayout* v);
    void artboardBody(QVBoxLayout* v);
    void layerBody(QVBoxLayout* v);
    void transformSection(QVBoxLayout* v, const QRectF& box);
    void transformComponents(int field, double value);
    void textSections(QVBoxLayout* v);
    void alignmentSection(QVBoxLayout* v);
    void updateHeader();
    void maskBody(QVBoxLayout* v);
    void maskList(QVBoxLayout* sec);
    void dynamicMaskFields(QVBoxLayout* sec); // les réglages du masque choisi, s'il est dynamique
    void refineRow(QVBoxLayout* sec, bool vector);
    void vectorMaskSection(QVBoxLayout* v);
    void frameSection(QVBoxLayout* v, int frame);    // Cadre : taille, position, image, ajustements
    void shapeAppearance(QVBoxLayout* v, int index); // Aspect d'un calque de forme : fond, contour
    void liveShapeSection(QVBoxLayout* v, int index); // Forme d'un calque de forme dynamique : L, H, rayons
    void gradientSection(QVBoxLayout* v, int index);  // Dégradé d'un calque Dégradé : arrêts, style, angle, échelle (PhotoCraft)
    QVBoxLayout* section(QVBoxLayout* v, const QString& title);
    void commandButton(class QLayout* l, const char* id, const char* icon = nullptr, const QString& label = {});
    void applyTransform(double w, double h, bool widthTyped);
    void adjustmentBody(QVBoxLayout* v, int index);
    void updateAdjustmentRow();

    CommandLookup commands_;
    QList<QPointer<QToolButton>> alignButtons_;
    QPointer<QComboBox> alignTo_;
    std::pair<bool, bool> alignState_{false, false};
    ToolState* tools_;
    std::optional<img::DynamicText> dynamic_; // montré par la section Texte dynamique
    bool dynamicEnabled_ = false;
    void showDynamicText();
    QCheckBox* dynamicFit_ = nullptr;
    QWidget* dynamicSpacing_ = nullptr;
    QDoubleSpinBox* dynamicFields_[2] = {}; // mots, lignes
    CharacterPanel* character_ = nullptr;
    ParagraphPanel* paragraph_ = nullptr;
    bool textEditing_ = false;
    std::shared_ptr<ToolState> layerText_; // réglages du calque pendant la saisie d’un masque de texte
    int unit_ = 0;
    // Unités choisies au clic droit sur L, H, X et Y : chacune ne change que son champ, sur tous les calques, jusqu'au
    // prochain changement de l'unité des règles (PhotoCraft #25388)
    std::array<std::optional<int>, 4> fieldUnits_;
    int fieldUnit(int which) const { return fieldUnits_[static_cast<size_t>(which)].value_or(unit_); }
    const img::Layer* shownLayer() const; // calque dont la page est montrée
    void onShownLayer(const std::function<void()>& edit);
    std::optional<uint64_t> maskPage_; // calque de réglage dont la page Masques est demandée
    img::Adjustment defaultsOf(const img::Adjustment& now) const;
    static bool pagedAdjustment(const img::Adjustment& a); // réglage montré en deux onglets, lui et son masque
    std::optional<std::pair<uint64_t, int>> invertTab_; // onglet du Négatif ou de l'Isohélie : 0 Réglage, 1 Masque
    std::optional<uint64_t> arrowDefaults_; // trait dont les pointes servent de modèle à l’outil
    QSet<QString> collapsed_;
    QPointer<Session> session_;
    std::vector<int> components_;
    struct Target {
        QPointer<Session> session;
        std::optional<uint64_t> layer;
        bool mask;
        bool vectorMask; // le masque vectoriel visé seul
        bool multiple;
        bool combine;           // Combiner les formes est proposé
        std::optional<int> page; // calque montré au lieu du calque actif ; -1 : aucune propriété
        int path;
        std::vector<int> components;
        img::ColorMode mode; // ce que permet un réglage en dépend
        bool operator==(const Target&) const = default;
    };
    Target target_{};
    QMetaObject::Connection afterScrub_;
    QScrollArea* scroll_ = nullptr;
    QWidget* body_ = nullptr;
    QLabel* name_ = nullptr;
    QLabel* kind_ = nullptr;
    class QHBoxLayout* head_ = nullptr;
    class QTabBar* headTabs_ = nullptr; // Négatif : Réglage et Masque, à côté du titre
    QLabel* icon_ = nullptr;
    bool canvasLinked_ = false;
    bool linked_ = true; // L et H liés
    bool rebuilding_ = false;
    bool transformBox_ = false;
    std::function<bool()> refreshLayer_;
    AdjustmentEditor adjustmentEditor_;
    QPointer<AdjustDialog> editor_;      // commandes du calque de réglage montré
    QPointer<Session> editorSession_;
    uint64_t editorUid_ = 0;
    std::optional<std::pair<uint64_t, img::Adjustment>> start_; // réglage du calque quand le panneau l'a montré
    // Seuil rétabli : le bouton d'état précédent reste grisé jusqu'au changement suivant (PhotoCraft #26662)
    std::optional<img::Adjustment> resetTo_;
    const img::Adjustment* openedVibrance() const; // où revient d'abord Réinitialiser, sinon nullptr : les valeurs par défaut
    QPointer<QToolButton> clipButton_, previousButton_, resetButton_, eyeButton_;
    std::optional<img::Adjustment> held_; // « état précédent » maintenu : le réglage à rendre
};
