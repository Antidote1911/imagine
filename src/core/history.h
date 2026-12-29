// Historique d'annulation : chaque état garde la taille du document, la pile de calques et la sélection (tuiles partagées, donc
// peu coûteux).
#pragma once

#include "document.h"
#include "storedhistory.h"
#include "tilescratch.h"

#include <atomic>
#include <chrono>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace img {

class History {
public:
    // Nombre d'états gardés (Préférences › Performances › États d'historique ; 50 dans Photoshop)
    static inline int defaultLimit = 50;
    int limit() const { return limit_; }
    void setLimit(int n); // les états les plus anciens au-delà de la limite sont abandonnés

    // Vide l'historique et pose l'état initial.
    // snapshotName : nom de l'instantané d'ouverture (le libellé de l'état s'il est vide), pris si autoFirstSnapshot
    void reset(const Document& doc, std::string label, std::string snapshotName = {});
    // Options du panneau communes aux documents ouverts, comme le premier instantané.
    static inline bool nonLinear = false;
    static inline bool visibilityUndoable = true;
    // En mode non linéaire, la nouvelle étape suit les états rétablissables sans les effacer.
    enum class Change { Other, PixelEdit, Visibility, Fade };
    void push(const Document& doc, std::string label, Change change = Change::Other);
    Change change(int i) const { return i >= 0 && i < count() ? states_[static_cast<size_t>(i)].change : Change::Other; }
    bool onlySelectionChanged(const Document& doc) const; // depuis l'état courant (sameButSelection)
    int origin(int i) const; // état d'où la retouche est partie (Atténuer), ou −1 s'il a disparu
    // Remplace l'état courant par le document (même libellé) : une retouche qui fait partie de la même action
    void amend(const Document& doc);
    // Les calques refaits après leur état (cartes de Dispersion liées), les mêmes dans before et dans made : l'état courant prend
    // ceux qu'il a encore tels qu'avant
    void updateLayers(const Document& before, const Document& made);
    // Les triangles du panneau modifient la vue de l’état courant, sans effacer les états rétablissables.
    void updateGroupView(const Document& doc);
    // Choisir des calques ne fait pas d'étape : l'état courant prend ce choix, qu'annuler l'étape suivante rend (PhotoCraft #1356)
    void updateTarget(const Document& doc);
    // Montage : la tête de lecture et les réglages ne font pas d'étape (PhotoCraft) ; l'état courant prend le document,
    // les états rétablissables restent.
    void updateTimeline(const Document& doc);
    // Le mode d'affichage d'un échantillonnage de couleur ne crée pas d'étape et reste quand on annule : les états voisins de
    // même taille qui ont ce point le prennent.
    void updateSamplerModes(const Document& doc);
    // La règle posée, déplacée ou retirée ne crée pas d'étape : tous les états du même repère la prennent
    void updateRuler(const Document& doc);
    // Charger les styles de texte par défaut ne crée pas d'étape : chaque état où Annuler, Rétablir ou la fin d'une saisie
    // peuvent mener reçoit les styles, sauf ceux dont il a déjà le nom (PhotoCraft #27923). Les instantanés n'en changent pas
    void addTextStyles(const TextStyles& styles);
    // La liste des styles change sans étape : l'état courant prend celle-ci, ses textes suivent un nom changé ou disparu
    // sans changer d'aspect, et Rétablir reste possible (PhotoCraft #27593)
    void setTextStyles(const TextStyles& styles);

    // Historique enregistré avec le document (fileformat.h), au choix pour chaque document. Tant qu'il l'est, une retouche faite
    // après un retour en arrière ne perd pas la suite : elle en fait une branche, qui part de l'état d'où la retouche est partie.
    // La liste des états est toujours le chemin de la branche courante, du plus ancien état à son bout ; les autres branches ne
    // gardent que ce qui leur est propre. Sans l'option, rien de tout cela n'existe
    bool isStored() const { return stored_; }
    void setStored(bool on) { stored_ = on; } // les branches déjà faites restent
    int branchCount() const { return static_cast<int>(branches_.size()); } // sans la courante
    uint64_t branchId(int i) const { return branches_[static_cast<size_t>(i)].id; } // 1, 2… : le N de « Branche N »
    const std::string& branchName(int i) const { return branches_[static_cast<size_t>(i)].name; } // vide : « Branche N »
    int branchSize(int i) const { return static_cast<int>(branches_[static_cast<size_t>(i)].states.size()); }
    const std::string& branchLabel(int i, int k) const { return branches_[static_cast<size_t>(i)].states[static_cast<size_t>(k)].label; }
    std::optional<std::string> branchStart(int i) const; // le libellé de l'état d'où elle part ; rien si cet état a disparu
    bool branchHasSource(int i) const;                   // l'état source de la Forme d'historique y est
    uint64_t currentBranchId() const { return branch_; }
    const std::string& currentBranchName() const { return branchName_; }
    bool renameBranch(uint64_t id, std::string name); // la courante aussi
    // Le document va au bout de cette branche, ou là où il l'avait quittée ; ce qui était propre à la courante en devient une autre
    bool switchBranch(int i, Document& doc);
    bool deleteBranch(int i);
    int stateTotal() const; // toutes branches comprises : ce que compte la limite
    // Ce que garde le fichier : les états effacés du panneau n'y vont pas, l'état retiré par Ctrl+Z redevient rétablissable
    StoredHistory store() const;
    // L'historique relu prend la place de celui d'un document qui vient de s'ouvrir, resté sur son premier état. Faux si ce
    // n'est plus le cas ou si h ne se tient pas : rien ne change
    bool adopt(StoredHistory h);
    // Ne garde que l'état courant : ni branches, ni instantanés d'avant. Définitif
    void purgeStored(const Document& doc);

    bool canUndo() const { return index_ > 0 || isCleared(); }
    bool isCleared() const { return cleared_.has_value(); }
    // L'état gardé comme source (#12844) est listé après les autres mais n'est pas un état où avancer
    bool canRedo() const { return index_ + 1 < count() - (keptSource_ ? 1 : 0); }
    bool undo(Document& doc);
    bool redo(Document& doc) { return canRedo() && jumpTo(index_ + 1, doc); }
    bool jumpTo(int index, Document& doc);
    // Anciens raccourcis d'annulation. Un pas déplace le curseur, Ctrl+Z bascule
    // entre les extrémités d'une série de pas ou retire/rétablit la dernière action.
    enum class LegacyToggle { Nothing, UndoClear, Hold, Restore, Revert, Resume, Redo };
    LegacyToggle legacyToggle() const;
    bool toggleLegacy(Document& doc);
    bool stepLegacy(Document& doc, bool back);
    std::string heldLabel() const { return held_ ? held_->label : std::string{}; }
    bool hasStoredStates() const { return count() > 1 || cleared_ || held_ || !branches_.empty(); }
    // Edition › Purger (règles de PhotoCraft) : purgeUndo() oublie l'état d'avant le courant et les états
    // rétablissables (la dernière action ne s'annule plus) ; purgeAll() ne garde que l'état courant.
    // Les instantanés restent. Une purge est définitive. Effacer l'historique depuis le panneau
    // garde la liste et sa source jusqu'à la prochaine modification pour pouvoir les restituer.
    bool purgeUndo();
    bool purgeAll(bool panel = false);
    // En mode linéaire, Supprimer emporte aussi les états suivants. Le premier reste toujours.
    bool canDrop(int index) const { return index > 0 && index < count() && (nonLinear || index <= index_); }
    bool dropFrom(int index, Document& doc);
    // Rend au document l'état courant (abandonne ce qui n'a pas été gardé)
    void revert(Document& doc) const;

    // Pas en arrière faits jusqu'ici (Annuler, un clic sur un état plus ancien, un état courant supprimé), refaits ou non
    uint64_t stepsBack() const { return stepsBack_; }

    int index() const { return index_; }
    int count() const { return static_cast<int>(states_.size()); }
    const std::string& label(int i) const { return states_[static_cast<size_t>(i)].label; }

    // Panneau Historique, colonne de gauche (règles de PhotoCraft, history_source_cmds.rs) : la source de la Forme
    // d'historique, de la Forme d'historique artistique, de « Effacer de l'historique » et de Remplir › Historique. Une
    // seule par document : par défaut l'instantané d'ouverture (le document tel qu'ouvert, #12845), qui survit aux
    // états ; sans lui (Options d'historique › « Créer automatiquement le premier instantané » décoché), l'état le plus
    // ancien. Un état choisi est retenu par son identifiant : il reste la source quand les plus anciens partent, et ne
    // part pas lui-même avec eux. Une nouvelle étape qui abandonne les états rétablissables garde celui qui est la source
    // (#12844) : il reste en dernier, grisé, et Rétablir ne va pas sur lui. Supprimé (état ou instantané), il n'y a plus
    // de source jusqu'au choix d'une autre, et la forme refuse de peindre.
    bool setSourceState(int index);       // faux si l'état n'existe pas
    bool setSourceSnapshot(int snapshot); // faux si l'instantané n'existe pas
    int sourceStateIndex() const;         // l'état source, ou -1 (source instantané, ou aucune)
    int sourceSnapshotIndex() const;      // l'instantané source, ou -1
    bool hasSource() const { return source() != nullptr; }
    // L'état gardé seulement parce qu'il est la source (#12844) : le panneau l'écrit en italique
    bool isKeptSource(int index) const { return keptSource_ && index >= 0 && index < count() && states_[static_cast<size_t>(index)].id == *keptSource_; }
    // Le calque d'identifiant uid dans la source, ou nullptr ; la couche alpha k ; la taille et le format de la source
    // (0 et le format par défaut sans source)
    const Layer* sourceLayer(uint64_t uid) const;
    // Le calque d'une source qui n'en a qu'un (sinon nullptr) : il peint un calque qu'elle n'a pas (PhotoCraft #12620)
    const Layer* sourceOnlyLayer() const
    {
        const State* s = source();
        return s && s->layers.size() == 1 ? &s->layers.front() : nullptr;
    }
    // Le mode Masque est indépendant du nombre de couches ordinaires dans les deux états.
    const AlphaChannel* sourceChannel(int k, bool quickMask = false) const;
    int sourceWidth() const { return source() ? source()->width : 0; }
    int sourceHeight() const { return source() ? source()->height : 0; }
    const DocumentColor* sourceColor() const { return source() ? &source()->color : nullptr; }
    const Layer* sourceBackground() const
    {
        const State* s = source();
        return s && !s->layers.empty() && s->layers.front().background ? &s->layers.front() : nullptr;
    }
    PixelFormat sourceFormat() const { return source() ? source()->color.format : PixelFormat{}; }

    const Layer* currentLayer(uint64_t uid) const; // le calque dans l'état courant de l'historique
    const Layer* layerAt(int index, uint64_t uid) const; // le calque dans l'état index
    const std::vector<Layer>* layersAt(int index) const;
    const std::vector<AlphaChannel>* channelsAt(int index) const;
    int widthAt(int index) const { return states_[static_cast<size_t>(index)].width; }
    int heightAt(int index) const { return states_[static_cast<size_t>(index)].height; }
    uint64_t stateId(int index) const { return states_[static_cast<size_t>(index)].id; } // ne change pas quand les autres partent

    uint64_t currentId() const { return index_ < 0 ? 0 : stateId(index_); } // un état de plus se voit ici, même l'historique plein, où le rang ne bouge plus

    // Instantanés du panneau Historique (history_cmds.rs de PhotoCraft) : copies nommées du document, gardées pour la
    // session, hors des états (Edition › Purger les garde). Le premier est l'instantané d'ouverture, nommé d'après le
    // document. Identifiants jamais réutilisés : 0 pour celui d'ouverture, puis 1, 2…
    static inline bool autoFirstSnapshot = true; // Options d'historique › Créer automatiquement le premier instantané
    enum class SnapshotFrom { Document, MergedLayers, ActiveLayer }; // boîte Nouvel instantané › De :
    int snapshotCount() const { return static_cast<int>(snapshots_.size()); }
    const std::string& snapshotName(int i) const { return snapshots_[static_cast<size_t>(i)].name; }
    uint64_t snapshotId(int i) const { return snapshots_[static_cast<size_t>(i)].id; }
    bool isOpenSnapshot(int i) const { return openSnapshot_ && i >= 0 && i < snapshotCount() && snapshots_[static_cast<size_t>(i)].id == *openSnapshot_; }
    uint64_t nextSnapshotNumber() const { return nextSnapshot_; } // le N de « Instantané N »
    // Nouvel instantané ; replaceExisting : ceux du même nom partent d'abord. mergedName : nom du calque des calques
    // fusionnés. Rend son rang dans la liste, -1 sans calque actif (De : Calque actif)
    int newSnapshot(const Document& doc, std::string name, SnapshotFrom from = SnapshotFrom::Document, bool replaceExisting = false,
                    const std::string& mergedName = "Calques fusionnés");
    bool renameSnapshot(int i, std::string name);
    bool deleteSnapshot(int i); // le document et ses états ne changent pas
    // Le document devient l'instantané i (l'appelant en fait un nouvel état, nommé d'après lui) ; la taille du document
    // suit
    bool restoreSnapshot(int i, Document& doc) const;
    // Nouveau document d'après un état (même rétablissable) ou un instantané, sans déplacer l'historique.
    std::optional<Document> copyDocument(const Document& current, int i, bool snapshot = false) const;
    // Photomerge : l'instantané d'ouverture montre les calques avant leur fusion
    void setSnapshot(const Document& doc);
    void setOpenSnapshotName(std::string name);

    // Fichier d'échange (tilescratch.h). Une tuile est froide quand seuls d'autres états que le courant, ou des instantanés, la
    // tiennent : personne d'autre ne peut la lire, ni un document, ni une copie de secours, ni un calcul. Elle part en deux temps :
    // coldTiles en retient pour qu'un autre fil les écrive (retenue, une tuile ne peut plus être modifiée sur place), puis putAway
    // vérifie qu'elles le sont encore et retire leurs pixels. Tout ce qui rend un état relit d'abord ses tuiles.
    //
    // D'abord les pixels et masques des calques, tuile par tuile à la même place dans chaque état. Puis tout le reste, d'après un
    // compte complet : sélections, contenus et masques filtrants des objets dynamiques, tuiles posées à plusieurs endroits.
    struct ColdTile {
        std::shared_ptr<Tile> tile;
        std::shared_ptr<MaskTile> mask = {}; // d'une sélection ; tile est alors nul
        uint64_t layer = 0; // identifiant du calque, ou rang de la couche alpha
        int part = 0;       // 0 pixels, 1 masque de fusion, 2 couche alpha, 3 trouvée par le compte complet
        uint64_t key = 0;
        long refs = 0; // part 3 : les références de nos états
        const void* id() const { return tile ? static_cast<const void*>(tile.get()) : mask.get(); }
        std::shared_ptr<const SpilledTile> write(ScratchStore& to) const { return tile ? to.put(*tile) : to.put(*mask); }
    };
    // Ajoute à out bytes octets de tuiles froides, les états les plus éloignés du courant d'abord, sans dépasser le temps donné.
    // Reprend où l'appel d'avant s'est arrêté ; vrai une fois tout parcouru
    bool coldTiles(size_t bytes, std::chrono::microseconds most, std::vector<ColdTile>& out);
    void restartColdTiles()
    {
        scan_ = {};
        census_.reset();
    }
    // Images gardées de contenus que seuls d'anciens états tiennent : à libérer (hors du fil de l'interface) avant le prochain appel
    std::vector<std::shared_ptr<const void>> takeUnused() { return std::exchange(unused_, {}); }
    // Une tuile relue et inchangée a toujours sa place dans le fichier : rien à écrire (nullptr sinon)
    std::shared_ptr<const SpilledTile> keptPlace(const ColdTile& t) const;
    // Rend les octets retirés ; une tuile sans place, ou qui sert de nouveau, garde ses pixels
    size_t putAway(std::span<const ColdTile> tiles, std::span<const std::shared_ptr<const SpilledTile>> places, LoosePixels& out);
    // Relit ce qu'il faut avant de lire les pixels d'un état ou de la source (sourceLayer, sourceChannel, layersAt… n'en font
    // rien). Faux : le disque ne les rend pas ; ce qui a été relu le reste, et un autre essai est permis
    bool loadState(int index) const { return index >= 0 && index < count() && load(states_[static_cast<size_t>(index)]); }
    bool load(const Plane& plane) const;
    // Vrai, une fois, après un retour refusé parce que le disque n'a pas rendu l'état
    bool takeUnreadable() { return std::exchange(unreadable_, false); }

private:
    void updateView(const Document& doc, bool groups);
    template <class F> void eachState(F&& f);
    // Change dès qu'un état naît, disparaît, est copié ou remplacé : un compte fait avant ne vaut plus. Rien d'autre ne change les
    // tuiles d'un état
    struct Stamp {
        static inline std::atomic<uint64_t> now = 0;
        Stamp() { ++now; }
        Stamp(const Stamp&) { ++now; }
        Stamp& operator=(const Stamp&)
        {
            ++now;
            return *this;
        }
        ~Stamp() { ++now; }
    };
    struct State {
        std::string label;
        uint64_t id = 0;
        std::vector<Layer> layers;
        int active = 0;
        Mask selection;
        int width = 0, height = 0;
        std::vector<CountGroup> counts;
        int activeCount = 0;
        std::vector<Note> notes;
        std::vector<std::array<int, 3>> samplers;
        std::vector<NamedPath> paths;
        int activePath = -1;
        uint64_t symmetryLayer = 0;
        std::vector<Slice> slices;
        std::vector<Guide> guides;
        GlobalLight light;
        std::vector<AlphaChannel> channels;
        double resolution = 72.0;
        Document::PixelAspect pixelAspect;
        MeasurementScale scale;
        LayerComps comps;
        TextStyles textStyles;
        DocumentColor color;
        Variables variables;
        std::optional<Timeline> timeline;
        std::optional<std::array<double, 9>> fromOpened = {};
        Document::OpenedSize openedSize = {};
        std::optional<Document::RulerLine> ruler = {};
        uint64_t rulerFrame = 0;
        Document::FileInfo info = {};
        std::string xmp = {};
        Change change = Change::Other; // nature de l’action, indépendante du libellé traduit
        std::optional<uint64_t> origin = {};
        std::vector<uint64_t> visibility = {}; // yeux modifiés par une étape enregistrée depuis la ligne précédente
        Stamp stamp = {};
    };
    struct Snapshot {
        uint64_t id = 0;
        std::string name;
        State state;
    };
    struct Branch {
        uint64_t id = 0;
        std::string name;
        std::optional<uint64_t> fork = {}; // l'état d'où elle part, dans la liste ou une autre branche ; rien : il a disparu
        std::optional<uint64_t> at = {};   // l'état où elle a été quittée ; rien : son bout
        std::vector<State> states = {};    // jamais vide
    };
    struct Cleared {
        std::vector<State> states;
        int index;
        std::optional<uint64_t> sourceState, sourceSnapshot, keptSource;
        std::vector<Branch> branches = {};
        uint64_t branch = 1;
        std::string branchName = {};
    };
    static const TileBuffer* bufferOf(const State& s, uint64_t layer, int part);
    std::vector<const State*> otherStates() const; // tous sauf le courant, le plus éloigné d'abord
    bool load(const State& s) const;
    struct AwayTiles;
    bool fetch(const AwayTiles& away) const;
    static State capture(const Document& doc);
    static void apply(const State& s, Document& doc);
    void discardLater();
    void park(std::vector<State> tail, bool rename); // en fait une branche partie de l'état courant
    void reattach(uint64_t gone, std::optional<uint64_t> to); // les branches parties d'un état retiré
    void carryVisibility(int from, int to);
    const Branch* branchOf(uint64_t state) const;
    void trimBranches();
    bool moveTo(int index, Document& doc); // faux si l'état est illisible : rien ne change
    void mergeVisibility(int first, int last, State& target) const;
    void trim();
    void endLegacy();
    int rowOf(std::optional<uint64_t> id) const;
    void dropKeptSource(); // l'état gardé seulement comme source quitte la liste
    const State* source() const;

    std::vector<State> states_;
    int index_ = -1;
    uint64_t stepsBack_ = 0;
    int limit_ = defaultLimit;
    uint64_t nextId_ = 0;
    std::vector<Snapshot> snapshots_;
    uint64_t nextSnapshot_ = 1;
    std::optional<uint64_t> openSnapshot_;
    std::optional<uint64_t> sourceState_;    // état choisi dans la colonne source (par son identifiant)
    std::optional<uint64_t> sourceSnapshot_; // instantané choisi
    std::optional<uint64_t> keptSource_;     // état rétablissable gardé parce qu'il est la source (#12844)
    std::optional<Cleared> cleared_;
    bool stored_ = false;
    std::vector<Branch> branches_;
    uint64_t branch_ = 1, nextBranch_ = 2;
    std::string branchName_;
    std::optional<State> held_; // état retiré de la liste par Ctrl+Z
    std::optional<uint64_t> stepAnchor_, stepReturn_; // identifiants des extrémités de la série de pas

    struct Scan {
        size_t state = 0, buffer = 0, tile = 0;
        bool layersDone = false;
    } scan_;
    struct Kept {
        std::shared_ptr<const void> tile; // retenue : une modification la recopie, la place dans le fichier reste donc juste
        std::shared_ptr<const SpilledTile> place;
    };
    // Le compte complet : combien de fois les autres états tiennent chaque tuile. Un objet dynamique, ou son contenu, ne compte que
    // si personne d'autre ne le tient : qui le tient lirait ses tuiles sans qu'elles le montrent
    struct Census {
        uint64_t stamp = 0;
        int index = 0;
        struct Holder {
            const std::shared_ptr<const SmartObject>* smart = nullptr;
            const std::shared_ptr<const Document>* contents = nullptr;
            long refs = 0;
            bool open = false; // tenu ailleurs
            std::vector<size_t> inside = {};
            long uses() const { return smart ? smart->use_count() : contents->use_count(); }
        };
        std::vector<Holder> holders;
        struct Item {
            const TileBuffer* buffer = nullptr;
            const Mask* mask = nullptr;
            size_t holder = SIZE_MAX;
        };
        std::vector<Item> items; // l'état le plus proche du courant d'abord
        size_t item = 0, slot = 0;
        TileBuffer::Map::const_iterator at{};
        bool within = false;
        struct Count {
            const std::shared_ptr<Tile>* tile = nullptr;
            const std::shared_ptr<MaskTile>* mask = nullptr;
            long refs = 0;
        };
        std::vector<Count> counts;
        std::unordered_map<const void*, size_t> row;
        bool holds() const; // les objets fermés le sont encore
    };
    std::optional<Census> census_;
    std::vector<std::shared_ptr<const void>> unused_;
    void beginCensus();
    bool stands(const Census& c) const { return c.stamp == Stamp::now && c.index == index_ && c.holds(); }
    bool sharedTiles(size_t bytes, size_t& got, std::chrono::steady_clock::time_point end, std::vector<ColdTile>& out);
    void forgetKept(); // celles que plus aucun état ne tient
    mutable std::unordered_map<const void*, Kept> kept_;
    mutable bool spilled_ = false; // des tuiles sont parties un jour
    mutable bool unreadable_ = false;
};

// Où deux états d'un même document diffèrent, quand seules des tuiles de calques ou de masques de fusion ont changé (un trait
// de pinceau) : rien n'est lu, les tuiles communes sont partagées. nullopt : autre chose a changé, l'image entière est à refaire
std::optional<Rect> paintedArea(const Document& a, const Document& b);
// Seule la sélection diffère : une telle étape ne rend pas modifié un document enregistré (PhotoCraft #6865). Dans le doute, faux
bool sameButSelection(const Document& a, const Document& b);

} // namespace img
