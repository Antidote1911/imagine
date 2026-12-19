// Panneau Propriétés, comme dans Photoshop (règles de PhotoCraft, panels/properties.rs) : sous un en-tête (icône et
// genre de la cible), les sections de ce qui est choisi.
//   Document (aucun calque, ou l'arrière-plan) : Zone de travail (L, H, X, Y, orientation, résolution, mode,
//     profondeur, remplissage), Règles et grilles, Repères.
//   Calque : Transformer (L, H liés, X, Y ; la référence est le coin haut gauche du contenu), Aspect d'un calque
//     de forme (fond, contour : couleur, épaisseur, type, alignement, extrémités, angles), Aligner et répartir,
//     Actions rapides du genre de calque.
//   Calque de réglage ou de remplissage : son réglage (le bouton ouvre ses commandes).
//   Masque de fusion choisi : Densité, Contour progressif, Affiner, puis les boutons du masque.
#pragma once

#include <QPointer>
#include <QWidget>
#include <functional>
#include <optional>

#include "core/adjust.h"
#include "core/geometry.h"

class QAction;
class QDoubleSpinBox;
class AdjustDialog;
class QLabel;
class QToolButton;
class QVBoxLayout;
class Session;

class PropertiesPanel : public QWidget {
    Q_OBJECT
public:
    using CommandLookup = std::function<QAction*(const QString&)>;
    explicit PropertiesPanel(CommandLookup commands, QWidget* parent = nullptr);
    void setSession(Session* s); // et rafraîchit
    void refresh();
    void transformStateChanged(); // champs lus seulement pendant une transformation
    void setTransformBox(const std::optional<QRectF>& box); // cadre montré à la place des limites, champs grisés
    // Construit dans host les commandes du calque de réglage index (la boîte du réglage, sans OK ni Annuler)
    using AdjustmentEditor = std::function<void(QWidget* host, int index)>;
    void setAdjustmentEditor(AdjustmentEditor e) { adjustmentEditor_ = std::move(e); }
    AdjustDialog* adjustmentEditor() const; // pour les tests

    // Pour les tests
    QString kind() const; // texte de l'en-tête : « Calque de pixels », « Document »…
    QDoubleSpinBox* field(const QString& name) const; // « width », « height », « x », « y », « canvasWidth »…

signals:
    void editAdjustmentRequested(int layer);
    void smartInterpolationRequested(img::Resample method);
    void canvasSizeRequested(const QRect& r); // nouvelle zone de travail dans l'ancienne (centrée, comme PhotoCraft)

private:
    void rebuild();
public:
    // Densité (%) et Contour progressif (px) d'un masque, curseur et champ (aussi dans la barre des tâches du masque) ;
    // set(densité, contour, valider), commit : le curseur lâché fait l'état d'historique
    static void maskSliders(QObject* context, QVBoxLayout* sec, const QString& prefix, float density, float feather, bool enabled,
                            const std::function<void(float, float, bool)>& set, const std::function<void()>& commit);
private:
    void documentBody(QVBoxLayout* v);
    void artboardBody(QVBoxLayout* v);
    void layerBody(QVBoxLayout* v);
    void maskBody(QVBoxLayout* v);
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
    QPointer<Session> session_;
    QWidget* body_ = nullptr;
    QLabel* kind_ = nullptr;
    QLabel* icon_ = nullptr;
    bool linked_ = true; // L et H liés
    bool rebuilding_ = false;
    bool transformBox_ = false;
    AdjustmentEditor adjustmentEditor_;
    QPointer<AdjustDialog> editor_;      // commandes du calque de réglage montré
    QPointer<Session> editorSession_;
    uint64_t editorUid_ = 0;
    std::optional<std::pair<uint64_t, img::Adjustment>> start_; // réglage du calque quand le panneau l'a montré
    QPointer<QToolButton> clipButton_, previousButton_, resetButton_, eyeButton_;
    std::optional<img::Adjustment> held_; // « état précédent » maintenu : le réglage à rendre
};
