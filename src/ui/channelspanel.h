// Panneau « Couches », disposé comme celui de Photoshop : RVB, Rouge, Vert, Bleu (Ctrl+2 à Ctrl+5), la couche
// provisoire « <calque> Masque » quand le calque actif a un masque de fusion (en italique ; son œil met le masque en
// surimpression, un clic le cible, un double-clic sur sa vignette ouvre ses options d'affichage : règles de
// PhotoCraft), puis les couches alpha (Ctrl+6…). Chaque ligne : l'œil, la vignette, le nom et le raccourci.
//
// Clic : la couche devient la cible et la seule montrée ; Maj + clic l'ajoute ; clic sur l'œil : montrée ou
// cachée ; Ctrl + clic : sélection d'après la couche ; double-clic sur le nom d'une couche alpha : la renommer ;
// double-clic sur sa vignette : Options de couche. Boutons du bas : Récupérer la couche comme sélection,
// Mémoriser la sélection comme couche, Créer une couche (Alt : la boîte Nouvelle couche), Supprimer la couche actuelle.
// Une couche alpha se glisse pour changer l'ordre ; toute couche, sur un bouton du bas : Supprimer, Créer (une copie),
// Récupérer (PhotoCraft channels_panel).
#pragma once

#include "session.h"

#include <QPointer>
#include <QWidget>

#include <memory>
#include <vector>

namespace img { enum class ChannelKeys; }

class QListWidget;
class QListWidgetItem;
class QToolButton;
class EscapeWatch;
class ChannelsPanel : public QWidget {
    Q_OBJECT
public:
    explicit ChannelsPanel(QWidget* parent = nullptr);
    ~ChannelsPanel() override;
    void setSession(Session* session);
    void setShortcutLayout(img::ChannelKeys layout);
    void click(int row, Qt::KeyboardModifiers mods); // pour les tests ; ligne 0 : la composite

    void fillPanelMenu(QMenu& menu); // lignes du menu du panneau

    void refresh() { scheduleRebuild(); } // la préférence « Afficher les couches en couleur » a changé

signals:
    void deletePressed(); // Suppr ou Retour arrière sur la ligne du mode Masque : comme dans l'image
    void newSpotRequested();
    void duplicateRequested(int channel, const QString& name); // Dupliquer la couche… : Session::channelCopy, sous le nom de sa ligne
    void newChannelRequested(); // Nouvelle couche… : sa boîte d'options
    void saveSelectionRequested(); // Alt + Mémoriser la sélection : la boîte Nouvelle couche
    void mergeSpotRequested(int channel);
    void splitRequested(); // Diviser les couches
    void mergeRequested(); // Fusionner les couches…
    void optionsRequested(int channel); // couche alpha : boîte Options de couche
    void maskOptionsRequested();        // ligne du masque : Options d'affichage du masque de fusion
    void deleteMaskRequested();         // ligne du masque : Supprimer la couche (comme supprimer le masque)
public:
    int contextChoice_ = -1; // pour les tests : l'entrée du menu du clic droit à lancer sans l'ouvrir

protected:
    void showEvent(QShowEvent* e) override;
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    void fillMenu(QMenu& menu, int row);
    void rebuild();
    void setEye(int row, bool on);
    void scheduleRebuild();
    void updateThumbnails();
    // −1 composite, 0.. les couleurs, kMask la ligne d'un masque de fusion, img::alphaBase + k la couche alpha k
    static constexpr int kMask = Session::kMaskChannel;
    int targetRow() const; // la ligne ciblée, si elle est seule : celle du menu du panneau
    int channelOfRow(int row) const { return row >= 0 && row < static_cast<int>(rows_.size()) ? rows_[static_cast<size_t>(row)] : -2; }
    int maskOfRow(int row) const { return channelOfRow(row) == kMask ? row - firstMask_ : -1; } // rang du masque composé de la ligne
    bool aimMask(int k); // choisit ce masque et le vise ; faux : il n'existe plus
    int alphaOf(int channel) const; // numéro de la couche alpha ; −1 : ce n'en est pas une
    std::vector<int> rows_;
    bool maskRow_ = false;
    int firstMask_ = 0; // ligne du premier masque du calque actif ; les autres la suivent
    img::ChannelKeys layout_{};

    QPointer<Session> session_;
    QListWidget* list_;
    QToolButton *load_, *save_, *add_, *remove_;
    bool building_ = false;
    // Glisser d'une ligne : une couche alpha change de place ; une couleur et le masque ne vont que sur les boutons
    Qt::KeyboardModifiers addMods_; // touches du dernier clic sur un bouton du bas
    void reveal(); // la couche qui vient de devenir active entre dans la vue
    struct Shown {
        const Session* session = nullptr;
        int active = -2;
        std::string name; // de la couche alpha active
        std::vector<std::string> channels;
    };
    Shown shown_;
    int dragRow_ = -1;
    int eyeRow_ = -1;      // œil sous le geste en cours, -1 sans geste
    bool eyeOn_ = false;   // état que le glisser donne aux yeux survolés
    // Échap pendant ce geste rend les yeux d'avant ; plus rien ne change jusqu'au relâchement
    std::vector<bool> eyes() const; // par ligne, sans celle du masque
    void restoreEyes();
    std::vector<bool> eyesBefore_;
    int maskViewBefore_ = 0;
    bool eyesDropped_ = false;
    std::unique_ptr<EscapeWatch> eyeEscape_;
    int orderSerial_ = 0; // change à chaque déplacement : un clic encore en attente vise une ligne qui a bougé
    QPoint dragFrom_;
    bool dragging_ = false;
    QWidget* dropLine_ = nullptr; // trait de l'emplacement visé
    void dropAt(QPoint viewportPos);
    bool pending_ = false;
};
