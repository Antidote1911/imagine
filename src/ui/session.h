// Un document ouvert : pixels, historique, fichier, et les opérations qui les modifient ensemble.
#pragma once

#include "core/document.h"
#include "core/fill.h"
#include "core/geometry.h"
#include "core/history.h"
#include "core/layermask.h"
#include "core/transform.h"

#include <QImage>
#include <QObject>
#include <QRect>
#include <QString>

#include <optional>

inline QRect toQRect(const img::Rect& r) { return {r.x, r.y, r.w, r.h}; }
inline img::Rect toRect(const QRect& r) { return {r.x(), r.y(), r.width(), r.height()}; }

class Session : public QObject {
    Q_OBJECT
public:
    Session(img::Document doc, const QString& firstStateLabel, QObject* parent = nullptr);

    // Document d'un seul calque rempli par l'image.
    static img::Document documentFromImage(const QImage& image);
    // Format natif .imagine (calques, positions, sélection). En cas d'échec, error dit pourquoi.
    static bool readNative(const QString& path, img::Document& doc, QString& error);
    bool writeNative(const QString& path, QString& error) const;

    img::Document& doc() { return doc_; }
    const img::History& history() const { return history_; }
    QRect docRect() const { return {0, 0, doc_.width(), doc_.height()}; }

    QString path() const { return path_; }
    QString title() const;
    void setUntitledName(const QString& name) { untitled_ = name; }
    bool isModified() const { return modified_; }
    void markSaved(const QString& path);

    // Image fusionnée de tout le document (RGBA prémultiplié).
    QImage render() const;

    // Les outils modifient les pixels eux-mêmes, signalent la zone, puis valident l'action.
    void notifyPixels(const QRect& r) { emit pixelsChanged(r); }
    void commit(const QString& label);

    void setHistoryLimit(int states); // Préférences › Performances › États d'historique
    void undo();
    void redo();
    void jumpTo(int index);

    void setActiveLayer(int i);
    // Ctrl + clic dans le panneau : ajoute le calque à la sélection ou l'en retire ; Maj + clic : sélectionne
    // tous les calques affichés entre le calque actif et celui-ci (rows : index des lignes du panneau).
    void toggleLayerSelected(int i);
    void selectLayerRange(int i, const std::vector<int>& rows);
    void addLayer();
    // Supprime les calques sélectionnés ; withContent faux : un groupe actif est seulement dissocié.
    void removeLayer(bool withContent = true);
    void duplicateLayer();
    void moveLayer(int delta); // +1 : vers le haut de la pile, d'un cran parmi ses frères
    void moveLayerUp() { moveLayer(+1); }
    void moveLayerDown() { moveLayer(-1); }
    void moveLayerToFront() { moveLayerToEdge(true); }
    void moveLayerToBack() { moveLayerToEdge(false); }
    void moveLayerToEdge(bool top);
    // Glisser dans le panneau : le bloc du calque i arrive à l'index at (compté sans lui), à la profondeur depth.
    void moveLayerBlock(int i, int at, int depth);
    void mergeDown(); // avec le calque du dessous ; un groupe, ou plusieurs calques sélectionnés, en un calque

    // Groupes
    QString nextGroupName() const { return tr("Groupe %1").arg(groupCounter_ + 1); }
    void newGroup(const QString& name, img::BlendMode mode = img::BlendMode::PassThrough, int opacity = 100);
    bool groupSelected(const QString& name, img::BlendMode mode = img::BlendMode::PassThrough, int opacity = 100);
    bool ungroupLayers(); // groupe actif : dissous ; calque dans un groupe : il en sort
    void setGroupExpanded(int i, bool on); // n'entre pas dans l'historique
    bool activeIsGroup() const { return !doc_.layers().empty() && doc_.layers()[static_cast<size_t>(doc_.active())].group; }
    void flatten();
    void setLayerVisible(int i, bool visible);
    void setLayerBlend(int i, img::BlendMode mode);
    void renameLayer(int i, const QString& name);
    // L'opacité se règle en direct ; commitLayerOpacity() valide l'action une fois le réglage fini.
    void setLayerOpacity(int i, int percent);
    void setLayerLocks(int i, uint8_t locks); // bits de img::Lock
    // Les outils de peinture peuvent-ils modifier la cible ? (pixels verrouillés : non, sauf sur le masque)
    bool targetLocked() const;
    void commitLayerOpacity();
    // Le déplacement se fait en direct (outil Déplacement) ; commit() valide l'action une fois fini.
    void moveActiveLayerBy(int dx, int dy);

    // Masque de fusion du calque actif (Calque › Masque de fusion). La cible est ce que les outils de peinture
    // modifient : les pixels du calque ou son masque (clic sur l'une ou l'autre vignette du panneau Calques).
    enum class MaskKind { RevealAll, HideAll, RevealSelection, HideSelection, FromTransparency };
    bool hasMask() const { return !doc_.layers().empty() && doc_.layers()[static_cast<size_t>(doc_.active())].mask.has_value(); }
    bool addMask(MaskKind kind);
    void deleteMask();
    void applyMask();
    void setMaskEnabled(bool on);
    void setMaskLinked(bool on);
    bool editingMask() const { return editingMask_ && hasMask(); }
    void setEditingMask(bool on);
    img::Plane* paintTarget(); // le masque ou les pixels du calque actif
    img::Rgba8 targetColor(img::Rgba8 straight) const { return editingMask() ? img::maskGray(straight) : straight; }
    // Ctrl + clic sur une vignette : la sélection devient la transparence du calque i, ou son masque.
    void selectFromLayer(int i, bool fromMask);

    // Sélection. combineSelection() applique une forme tracée par un outil, selon le mode de l'outil.
    void combineSelection(const img::Mask& shape, img::Mask::Op op, const QString& label);
    void selectAll();
    void deselect();
    void reselect();
    void invertSelection();
    bool canReselect() const { return !doc_.hasSelection() && !lastSelection_.empty(); }

    // Presse-papiers. copyImage() donne les pixels sélectionnés du calque actif (ou de l'image fusionnée),
    // recadrés sur la sélection, et leur position dans le document ; image vide s'il n'y a rien à copier.
    QImage copyImage(bool merged, QPoint* topLeft) const;
    // « Effacer » et « Couper ». Sur un masque, la sélection prend la couleur d'arrière-plan, comme dans Photoshop.
    bool clearSelected(const QString& label, img::Rgba8 background = {255, 255, 255, 255});
    // Colle l'image sur un nouveau calque, son coin haut gauche à topLeft ; la sélection est retirée.
    void pasteImage(const QImage& image, QPoint topLeft);

    // Remplissages du calque actif, limités à la sélection. false : rien n'a changé.
    bool fill(img::Rgba8 color, const img::FillOptions& options, const QString& label);
    bool bucketFill(QPoint at, img::Rgba8 color, int tolerance, bool contiguous, bool antialias, bool allLayers, const img::FillOptions& options);
    bool gradient(QPointF from, QPointF to, const img::GradientOptions& options);

    // Géométrie du document. Toutes émettent sizeChanged() si la taille change.
    // fill : couleur de ce qui s'ajoute au calque Arrière-plan quand la zone de travail grandit
    void crop(const QRect& r, bool deletePixels, const QString& label, img::Rgba8 fill = {255, 255, 255, 255});
    void resizeImage(int width, int height, img::Resample method);
    void turn(img::Turn turn);      // tout le document
    void turnLayer(img::Turn turn); // le calque actif, autour du centre de son contenu
    bool trim(img::TrimBasis basis, img::TrimSides sides); // false : il ne resterait rien
    void revealAll();
    void rotateImage(double degrees, img::Rgba8 fill = {255, 255, 255, 255}); // Image › Rotation de l'image › Paramétrée

    // Calque « Arrière-plan » (Calque › Nouveau)
    bool activeIsBackground() const { return !doc_.layers().empty() && doc_.layers()[static_cast<size_t>(doc_.active())].background; }
    void layerFromBackground(const QString& name, img::BlendMode mode = img::BlendMode::Normal, int opacity = 100);
    bool backgroundFromLayer(img::Rgba8 fill);

    // Transformation manuelle. beginTransform() retire du calque actif les pixels à transformer (ceux de la
    // sélection, sinon tout le calque) ; floatingImage() les donne pour l'aperçu, à floatingRect() dans le
    // document. endTransform(&m) les pose transformés et valide l'action ; endTransform(nullptr) les remet.
    bool beginTransform();
    bool isTransforming() const { return floating_.has_value(); }
    const QImage& floatingImage() const { return floating_->image; }
    QRect floatingRect() const { return floating_->rect; }
    const img::Layer& floatingLayer() const { return floating_->original; } // opacité et visibilité pour l'aperçu
    void endTransform(const img::Affine* m, img::Resample method);

signals:
    void sizeChanged(); // émis avant pixelsChanged : la vue refait sa pyramide
    void pixelsChanged(const QRect& r);
    void layersChanged(); // pile, calque actif ou propriétés d'un calque
    void selectionChanged();
    void historyChanged();
    void titleChanged();

private:
    void afterRestore(QSize before);
    void geometryChanged(QSize before, const QString& label);
    void setModified(bool m);
    void setSelection(img::Mask mask, const QString& label);
    bool painted(const img::Rect& changed, const QString& label);

    img::Document doc_;
    img::History history_;
    QString path_, untitled_;
    bool modified_ = false;
    int layerCounter_ = 0;
    int groupCounter_ = 0;
    bool editingMask_ = false;
    img::Mask lastSelection_; // pour « Resélectionner »

    struct Floating {
        int layer = 0;
        img::Layer original, source; // calque avant la transformation ; pixels transformés
        img::Mask selection;
        QImage image;
        QRect rect;
    };
    std::optional<Floating> floating_;
};
