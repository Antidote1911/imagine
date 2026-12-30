// Boîtes de dialogue d'Image › Réglages, avec aperçu en direct sur le calque (comme Photoshop : réglages à
// gauche ; OK, Annuler et la case Aperçu à droite).
#pragma once

#include "livepreview.h"
#include "session.h"

#include <QColor>
#include "colorpicker.h"
#include <QDialog>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "core/adjust.h"

class QBoxLayout;
class QCheckBox;
class QGridLayout;
class QTimer;
class QToolButton;
struct ToolState;
class QVBoxLayout;
class Session;

// Relie le bouton Annuler au rejet de la boîte, ou à Réinitialiser tant qu'Alt est enfoncée.
void bindResetButton(QDialog* dialog, QPushButton* cancel, std::function<void()> reset);

// État partagé par les fonctions d'une boîte de réglage : il vit autant que la boîte (les copies le partagent),
// pour qu'une boîte montrée dans le panneau Propriétés survive à la fonction qui l'a construite
template <class T>
class Shared {
public:
    Shared(T value = T{}) : p_(std::make_shared<T>(std::move(value))) {}
    operator T&() const { return *p_; }
    const Shared& operator=(T value) const
    {
        *p_ = std::move(value);
        return *this;
    }
    T& get() const { return *p_; }
    T operator->() const { return *p_; } // T est un pointeur

private:
    std::shared_ptr<T> p_;
};

// Base des boîtes de réglage : chaque changement relance l'aperçu (si « Aperçu » est cochée) ; OK garde le
// résultat en un état d'historique, Annuler rend les pixels d'avant.
// Échantillon de couleur cliquable (ouvre le sélecteur de couleurs)
class ColorSwatch : public QPushButton {
public:
    ColorSwatch(const QColor& c, std::function<void()> changed) : color_(c), changed_(std::move(changed))
    {
        setFixedSize(40, 22);
        connect(this, &QPushButton::clicked, this, [this] {
            const QColor c = ColorPickerDialog::getColor(color_, window(), QObject::tr("Sélecteur de couleurs"), trial_ ? trial_() : [this](const QColor& shown) {
                live_ ? setColor(shown) : setColorQuietly(shown);
            }, light_);
            if (c.isValid()) setColor(c);
        });
    }
    QColor color() const { return color_; }
    void onChange(std::function<void()> changed) { changed_ = std::move(changed); }
    // La couleur du sélecteur ouvert s'essaie aussi dans l'image, et non dans la seule pastille ; pour un changed qui n'a
    // pas d'autre effet que l'aperçu : il est rappelé avec la couleur d'avant (PhotoCraft #9886)
    void setLive() { live_ = true; }
    void setTrial(std::function<ColorPickerDialog::Live()> trial) { trial_ = std::move(trial); } // ou par ses propres soins
    void setLight(ColorPickerDialog::Light light) { light_ = light; } // document 32 bits : R, V et B en virgule flottante
    void setColorQuietly(const QColor& c) // sans prévenir
    {
        color_ = c;
        update();
    }
    void setColor(const QColor& c)
    {
        color_ = c;
        update();
        if (changed_) changed_();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect().adjusted(1, 1, -1, -1), color_);
        p.setPen(isEnabled() ? QColor(160, 160, 160) : QColor(80, 80, 80));
        p.drawRect(rect().adjusted(0, 0, -1, -1));
    }

private:
    QColor color_;
    ColorPickerDialog::Light light_ = ColorPickerDialog::Light::No;
    bool live_ = false;
    std::function<ColorPickerDialog::Live()> trial_;
    std::function<void()> changed_;
};


// Une couleur Qt en flottants, 0 à 1
inline std::array<float, 3> rgbFloats(const QColor& c)
{
    const auto v = [](float x) { return std::clamp(x, 0.f, 1.f); }; // une couleur d'outil peut dépasser le blanc
    return {v(static_cast<float>(c.redF())), v(static_cast<float>(c.greenF())), v(static_cast<float>(c.blueF()))};
}

enum class TrackScale; // scaledslider.h

// Champ entier : avec la propriété « rangeAlert », un nombre hors plage tapé donne le plus proche, et une alerte de ce titre le dit.
// « emptyAlert » : un champ vidé garde sa valeur et le dit aussi ; ni Entrée ni refusesEmpty() ne valident alors la boîte
class WholeFilterField : public QSpinBox {
public:
    bool refusesEmpty(); // OK sur le champ vidé : l'alerte, et la valeur d'avant
    void showValue(bool shown); // un réglage sans objet : le champ est vide et garde sa valeur

protected:
    QValidator::State validate(QString& text, int& pos) const override;
    void fixup(QString& text) const override;
    void keyPressEvent(QKeyEvent* event) override;
    QString textFromValue(int value) const override { return blank_ ? QString() : QSpinBox::textFromValue(value); }

private:
    bool blank_ = false;
    QString unit_; // le suffixe d'un champ vidé
    std::optional<qlonglong> outside(QString text) const;
    bool emptied(QString text) const;
};

class AdjustDialog : public QDialog {
    Q_OBJECT
public:
    AdjustDialog(QWidget* parent, Session* session, const QString& title);
    // Boîte sur le tas : modale, elle est détruite par son Owner ; montrée dans le panneau Propriétés (portée
    // Embed), elle appartient au panneau
    static AdjustDialog& create(QWidget* parent, Session* session, const QString& title) { return *new AdjustDialog(parent, session, title); }
    class Owner {
    public:
        explicit Owner(AdjustDialog& d) : d_(d) {}
        ~Owner()
        {
            if (!d_.embedded()) delete &d_;
        }
        Owner(const Owner&) = delete;
        Owner& operator=(const Owner&) = delete;

    private:
        AdjustDialog& d_;
    };
    QGridLayout* form() const { return form_; }
    QBoxLayout* buttons() const { return buttons_; }
    void setAdjustment(std::function<img::Adjustment()> build);
    void setReset(std::function<void()> reset); // Alt + Annuler, dans la boîte modale seulement
    void setFilter(std::function<Session::Filter()> build) { build_ = std::move(build); }
    // Construction moins coûteuse pendant les réglages. OK repasse par le filtre définitif.
    void setPreviewFilter(std::function<Session::Filter()> build) { previewBuild_ = std::move(build); }
    // Ce que l'aperçu calcule pendant un geste, dans un fil à part ; sans lui, il ne calcule que le filtre entier
    void setLiveFilter(std::function<LiveFilter()> build) { liveBuild_ = std::move(build); }
    // Aperçu dans la boîte, à gauche des réglages, au lieu de l'aperçu sur le document ; refresh est appelé à chaque
    // changement avec l'état de la case Aperçu. run() ne touche alors pas au document.
    void setOwnPreview(QWidget* view, std::function<void(bool shown)> refresh);
    // OK ne ferme la boîte qu'une fois l'aperçu complet montré : ce qu'il a calculé n'est pas à refaire (avec setOwnPreview ;
    // sans lui, c'est toujours ainsi)
    void setFinishesPreview() { finishes_ = true; }
    void setPreviewAvailable(bool available);
    // Pour un aperçu fourni : celui du filtre donné par setFilter et setLiveFilter, et l'image sans lui
    void previewNow();
    void hidePreview();
    LivePreview& live(); // le calcul de l'aperçu sur l'image, dans un fil à part
    // Boîte de filtre (PhotoCraft #3769) : l'aperçu dans la boîte en plus de celui sur l'image, sous les réglages (à leur
    // gauche avec beside, ou si l'écran est trop bas), et les boutons au pied. Un clic sur l'image y centre l'aperçu, si
    // la boîte n'en fait rien d'autre. before : l'image sans le filtre, si la session ne la connaît pas
    void showPane(std::function<img::Document()> before = {}, bool beside = false);
    void centerPane(QPointF doc); // sans effet sans aperçu dans la boîte
    static QCursor locatorCursor(); // petit carré
    // Champ numérique avec son curseur dessous, sur deux lignes de la grille ; rend le champ
    enum class Readout { Standard, Signed, Integer, Hundredths };
    class QDoubleSpinBox* addSlider(const QString& label, double min, double max, double value, int decimals = 0,
                                    Readout format = Readout::Standard, std::optional<TrackScale> track = {}); // track : sinon selon la plage
    // Un angle en degrés entiers, avec le cadran de Photoshop au lieu du curseur, sur une ligne (PhotoCraft #3152)
    class QDoubleSpinBox* addAngle(const QString& label, double min, double max, double value);
    static class QDoubleSpinBox* numberField(); // le même champ, sans curseur ni place dans la grille
    // Ligne suivante de la grille : un libellé et sa commande, ou une commande sur toute la largeur
    void addRow(const QString& label, QWidget* field);
    void addRow(QWidget* wide);
    void nameKey(QWidget* field); // Alt + la première lettre du nom de la ligne va au champ
    void addBeside(QWidget* field, int rows); // à droite des dernières lignes
    int rowCount() const { return rows_; } // la prochaine ligne
    void enableRows(int from, int to, bool on);
    void keepSteps(); // Ctrl+Z et Maj+Ctrl+Z défont et refont les réglages de la boîte : ses champs, et setRestore() pour le reste
    // Ce que applyDialog ne repose pas : l'état gardé hors des champs
    void setRestore(std::function<void(const img::Adjustment&)> restore) { restore_ = std::move(restore); }
    void showAdjustment(const img::Adjustment& a) const
    {
        if (restore_) restore_(a);
    }
    void toggleWithAltP(); // Alt+P bascule l'aperçu et l'annonce (Niveaux, Exposition ; PhotoCraft #25745)
    void showRows(int from, int to, bool on); // montre ou cache les lignes from à to − 1
    void changed();
    // Ouvre la boîte ; à OK, le réglage est gardé sous ce nom d'historique
    bool run(const QString& label, bool layerCopy = false);
    // Réglages de départ : ceux du calque de réglage modifié, sinon ceux de Photoshop
    img::Adjustment start(img::Adjustment::Kind kind) const;
    bool reopens(img::Adjustment::Kind kind) const; // start() rend les réglages du dernier OK
    bool atLastSettings() const;                    // ouverte avec Alt : les boîtes sans start() reprennent leur dernier OK
    bool editingLayer() const { return layer_ >= 0; }
    // Ouverture depuis le menu : ni calque, ni filtre dynamique, ni action enregistrée. Elle seule garde des choix.
    bool ordinary() const { return !editingLayer() && !fromState() && !property("recordedValues").toBool(); }
    QCheckBox* previewBox() const { return preview_; }
    // La boîte part de réglages donnés (calque de réglage ou filtre dynamique modifiés), pas des derniers retenus
    bool fromState() const { return initial_.has_value(); }
    int editedLayer() const { return layer_; }

    // Le temps de sa portée, une boîte ouverte du menu part des réglages de son dernier OK (PhotoCraft #8900)
    class AtLast {
    public:
        explicit AtLast(bool on);
        ~AtLast();
    };
    // Le temps de sa portée, la boîte ouverte modifie le réglage du calque index (Propriétés d'un calque de
    // réglage) au lieu des pixels du calque actif
    class LayerEdit {
    public:
        LayerEdit(int index, const img::Adjustment& current);
        ~LayerEdit();
    };
    // Le temps de sa portée, la boîte construite est montrée dans host (panneau Propriétés) : pas d'OK ni
    // d'Annuler, chaque changement s'applique au calque de réglage ; une pause (bouton de la souris relâché)
    // l'inscrit dans l'historique. run() rend la main tout de suite, la boîte reste dans host.
    class Embed {
    public:
        Embed(QWidget* host, int index, const img::Adjustment& current);
        ~Embed();
    };
    // Le temps de sa portée, la boîte construite part de ces réglages (filtre dynamique modifié sur un objet dynamique)
    class SmartEdit {
    public:
        explicit SmartEdit(const img::Adjustment& current);
        ~SmartEdit();
    };
    // Le réglage que montre la boîte (vide pour une boîte sans réglage, comme Ombres/Tons clairs)
    std::optional<img::Adjustment> adjustment() const
    {
        if (adjustment_) return adjustment_();
        return std::nullopt;
    }
    bool embedded() const { return embedded_; }
    void done(int r) override; // dans le panneau, Entrée et Échap ne ferment pas la boîte
    static void recordAdjustment(const img::Document& doc, int layer); // étape du panneau Actions
    // La retouche qui vient aura son propre état d'historique (un préréglage, Auto)
    void startStep();
    // Le temps d'une boîte ouverte par celle-ci (l'éditeur de dégradé), rien n'entre dans l'historique
    void holdSteps();
    void releaseSteps(bool apart); // apart : ce qu'elle a changé prend son propre état
    bool joinsStep() const; // la prochaine modification du calque rejoindrait celle-ci dans l'historique
    void flush(); // inscrit dans l'historique le réglage appliqué, s'il ne l'est pas encore
    // Le réglage que la boîte a mis sur le calque (encodé), pour savoir si le calque l'a toujours
    const std::vector<uint8_t>& applied() const { return applied_; }
    uint64_t layerUid() const { return uid_; }
    void setAdjustmentValue(const img::Adjustment& a); // Rétablir les valeurs par défaut : le calque, puis l'historique
    // Pipettes : la couleur (0..1) de l'image avant le réglage, au pixel p du document
    std::optional<std::array<float, 3>> sampleImage(QPoint p) const;
    std::optional<std::array<float, 3>> sampleRows(QPoint p) const; // dans les lignes de Niveaux en CMJN et en Lab
    // Les trois pipettes de Niveaux et de Courbes (noir, gris, blanc) ; picked reçoit le prélèvement
    // Rows : les valeurs du document CMJN ou Lab, sans point gris en Lab (Niveaux, PhotoCraft #25748)
    enum class Pickers : uint8_t { None, Image, Rows };
    // Pipette « Balance des blancs » de Vibrance
    QToolButton* whiteBalancePicker(std::function<void(const std::array<float, 3>&)> picked);
    // Bouton « Cliquer et faire glisser dans l'image » de Courbes, Teinte/Saturation et Noir et blanc : pressed dit si le glisser peut
    // suivre, dragged reçoit son chemin en pixels de l'écran
    QToolButton* imageTool(const QString& tip, std::function<bool(QPoint)> pressed, std::function<void(QPoint, Qt::KeyboardModifiers)> dragged);
    QWidget* pointPickers(Pickers pickers, std::function<void(img::PointPicker, const std::array<float, 3>&)> picked);

private:
    void refresh();
    void keepPlace(QString name);
    void fitScreen();
    bool event(QEvent* e) override;
    QPushButton* cancel_ = nullptr;
    int layerIndex() const; // le calque modifié, retrouvé par son identifiant
    int layer_ = -1;
    uint64_t uid_ = 0;
    bool embedded_ = false;
    std::vector<uint8_t> applied_, committed_;
    bool held_ = false;
    std::optional<uint64_t> step_; // l'état d'historique de la dernière retouche : la suivante s'y ajoute
    QString label_;
    QTimer* commitTimer_ = nullptr;
    std::optional<img::Adjustment> initial_;
    std::function<img::Adjustment()> adjustment_;
    Session* session_;
    QPointer<Session> guard_;
    QGridLayout* form_;
    QBoxLayout* buttons_;
    QCheckBox* preview_;
    class FilterPane* pane_ = nullptr;
    std::function<Session::Filter()> build_, previewBuild_;
    std::function<LiveFilter()> liveBuild_;
    LivePreview* live_ = nullptr;
    std::function<void(bool)> ownPreview_;
    std::function<void(const img::Adjustment&)> restore_;
    std::function<void()> steps_; // keepSteps() : un réglage vient de changer
    bool pending_ = false, finishes_ = false, closing_ = false;
    int rows_ = 0;
};

bool runBrightnessContrast(QWidget* parent, Session* session);
bool runPosterize(QWidget* parent, Session* session);
bool runThreshold(QWidget* parent, Session* session);
bool runExposure(QWidget* parent, Session* session);
bool runHueSaturation(QWidget* parent, Session* session);
bool runLevels(QWidget* parent, Session* session);
bool runCurves(QWidget* parent, Session* session);
bool runVibrance(QWidget* parent, Session* session);
bool runClarityDehaze(QWidget* parent, Session* session);
bool runLight(QWidget* parent, Session* session);
bool runGrain(QWidget* parent, Session* session);
bool runColorBalance(QWidget* parent, Session* session);
bool runBlackWhite(QWidget* parent, Session* session);
bool runPhotoFilter(QWidget* parent, Session* session);
bool runChannelMixer(QWidget* parent, Session* session);
bool runGradientMap(QWidget* parent, Session* session, const class QColor& from, const QColor& to);
bool runSelectiveColor(QWidget* parent, Session* session);
bool runShadowsHighlights(QWidget* parent, Session* session);
bool runColorLookup(QWidget* parent, Session* session);
bool runHdrToning(QWidget* parent, Session* session);
// « Conserver la luminosité » choisi sur un calque Filtre photo : les suivants de la session le reprennent (PhotoCraft #25847)
inline std::optional<bool> photoFilterKeepsLuminosity;
// Celui de Balance des couleurs : coché dans Propriétés ou confirmé par OK, il sert à la boîte et aux calques suivants de la
// session ; une boîte annulée ne le change pas (PhotoCraft, color_balance_preserve_luminosity)
inline std::optional<bool> colorBalanceKeepsLuminosity;
// sampled reçoit la couleur prise par la pipette simple
bool runReplaceColor(QWidget* parent, Session* session, const QColor& initial, const std::function<void(QColor)>& sampled = {});
bool runMatchColor(QWidget* parent, Session* session, const std::vector<std::pair<QString, Session*>>& documents);
// Calques de remplissage : la boîte modifie en direct le remplissage du calque index ; OK garde l'état (label),
// Annuler rend le remplissage d'avant. Rend true à OK.
bool runSolidColorFill(QWidget* parent, Session* session, int index, const QString& label);
bool runGradientFill(QWidget* parent, Session* session, int index, const QString& label);
bool runPatternFill(QWidget* parent, Session* session, int index, const QString& label);
void setFillPattern(img::FillContent& f, const img::Pattern& p);
// Contour des formes, depuis les propriétés ou les barres d'outils.
void editShapeStrokePaint(QWidget* parent, Session* session, int index, const ToolState& tools, img::FillContent::Kind kind);
void showShapeStrokePaint(QToolButton* button, const img::FillContent& paint);
void showNoPaint(QToolButton* button); // « Aucune couleur » : la case barrée
void editShapeFillGradient(QWidget* parent, Session* session, int index, const ToolState& tools);
// Le dégradé du fond ou du contour de la forme suivante, sans calque ; rien si la boîte est annulée
std::optional<img::FillContent> editToolGradient(QWidget* parent, const img::FillContent* current, const ToolState& tools, bool stroke);
// Essai d'une couleur de fond ou de contour (outline : le contour qui la prend) sur un calque de forme, sans étape
// d'historique ; une couleur invalide rend le calque comme il était (PhotoCraft #9886)
std::function<void(const QColor&)> shapeColorTrial(Session* session, int index, bool stroke, img::ShapeStroke outline = {});
// Le fond d'un calque de forme, sur un bouton : Aucune couleur, Couleur…, Dégradé… (ce que propose PhotoCraft)
void setupShapeFillMenu(QToolButton* button, QWidget* parent, Session* session, int index, const ToolState* tools, const QString& prefix);
void setupShapeStrokeMenu(QToolButton* button, QWidget* parent, Session* session, int index, const ToolState* tools, const QString& prefix);
// Egaliser avec une sélection : « la zone sélectionnée uniquement » (false) ou « toute l'image en fonction de
// la zone sélectionnée » (true)
std::optional<bool> askEqualize(QWidget* parent);
