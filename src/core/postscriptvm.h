// L'interpréteur PostScript de l'ouverture des EPS (core/postscript.h) : en-tête privé, partagé par les fichiers
// core/postscript*.cpp. Porté de l'interpréteur de PhotoCraft (craft-libs, crates/ps/src/read).
//
// Aucun opérateur n'ouvre de fichier du disque : les « fichiers » du langage sont le programme lui-même, ses chaînes et les
// filtres posés dessus. Chaque opérateur compte son travail et sa mémoire ; les programmes sans fin s'arrêtent aux limites.
//
// Les objets composés (chaînes, tableaux, dictionnaires, noms) appartiennent à l'interpréteur, qui les rend tous à la fin :
// un programme peut mettre un tableau dans lui-même sans fuite, et la limite de mémoire porte sur tout ce qu'il crée.
#pragma once

#include "postscript.h"
#include "postscriptfax.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace img::ps {

// ---------- Erreurs ----------

// Une erreur du langage (typecheck…), stop, quit, ou un problème qui arrête tout
struct Error {
    enum class Kind : uint8_t { Ps, Stop, Quit, Fatal };
    Kind kind = Kind::Ps;
    const char* name = "";
    std::string message;
};
[[noreturn]] void raise(const char* name);
[[noreturn]] void fatal(std::string message);

// Conversions qui saturent (celles de C++ sont indéfinies hors des bornes)
int64_t toInt(double v);
int64_t addSat(int64_t a, int64_t b);
std::string lossy(std::string_view bytes); // pour un message : les octets non ASCII deviennent « ? »

inline bool isWs(int c) { return c == 0 || c == '\t' || c == '\n' || c == 0x0c || c == '\r' || c == ' '; }
int hexVal(int c); // -1 sinon

// ---------- Objets ----------

struct Str {
    std::string v;
};
struct Arr;
struct Dict;
using Name = const std::string*; // nom unique : comparé par adresse

using OpId = uint16_t;

struct Obj {
    enum class T : uint8_t { Null, Bool, Int, Real, Name, Str, Array, Dict, Mark, Op, File, Save, FontId, GState };
    T t = T::Null;
    bool x = false;          // exécutable (nom, chaîne, tableau)
    uint32_t off = 0, len = 0; // fenêtre sur la chaîne ou le tableau
    union {
        int64_t i = 0; // aussi : booléen, opérateur, fichier, sauvegarde, police, état graphique
        double r;
        Name n;
        Str* s;
        Arr* a;
        Dict* d;
    };

    bool isNum() const { return t == T::Int || t == T::Real; }
    double num() const { return t == T::Int ? static_cast<double>(i) : r; }
    std::optional<double> number() const { return isNum() ? std::optional(num()) : std::nullopt; }
    bool isName() const { return t == T::Name; }
    bool isStr() const { return t == T::Str; }
    bool isArr() const { return t == T::Array; }
    bool isDict() const { return t == T::Dict; }
    bool isProc() const { return t == T::Array && x; }
    bool isExec() const { return t == T::Op || ((t == T::Name || t == T::Str || t == T::Array) && x); }
    size_t id() const { return static_cast<size_t>(i); }

    // Chaîne : les octets visibles
    std::string_view bytes() const;
    bool setByte(size_t at, uint8_t v) const;
    // Copie dans la chaîne à partir de at ; faux si cela dépasse
    bool putBytes(size_t at, std::string_view src) const;
    // Tableau
    Obj at(size_t k) const; // Null hors du tableau
    bool set(size_t k, const Obj& v) const;
    // Fenêtre (chaîne ou tableau) : start + count <= len
    std::optional<Obj> interval(size_t start, size_t count) const;
    // Octets d'un nom ou d'une chaîne
    std::string_view text() const { return t == T::Name ? std::string_view(*n) : bytes(); }

    static Obj null() { return {}; }
    static Obj boolean(bool b) { return of(T::Bool, b ? 1 : 0); }
    static Obj integer(int64_t v) { return of(T::Int, v); }
    static Obj real(double v) { Obj o; o.t = T::Real; o.r = v; return o; }
    static Obj of(T t, int64_t v) { Obj o; o.t = t; o.i = v; return o; }
    static Obj name(Name n, bool exec) { Obj o; o.t = T::Name; o.x = exec; o.n = n; return o; }
    static Obj dict(Dict* d) { Obj o; o.t = T::Dict; o.d = d; return o; }
};

struct Arr {
    std::vector<Obj> v;
};

std::string_view typeName(const Obj& o);
bool sameValue(const Obj& a, const Obj& b); // l'opérateur eq

// Une clé de dictionnaire : noms (les chaînes deviennent des noms), entiers (les réels entiers aussi), le reste par identité
struct Key {
    uint8_t kind = 0;
    uint64_t v = 0;
    bool operator==(const Key&) const = default;
    bool operator<(const Key& o) const { return kind != o.kind ? kind < o.kind : v < o.v; }
};
struct KeyHash {
    size_t operator()(const Key& k) const { return std::hash<uint64_t>()(k.v * 0x9E3779B97F4A7C15ull ^ (k.v >> 7) ^ k.kind); }
};

// Les entrées gardent leur ordre d'arrivée : forall donne toujours le même résultat
struct Dict {
    struct Entry {
        Key k;
        Obj key, value;
        bool live = true;
    };
    std::vector<Entry> entries;
    std::unordered_map<Key, uint32_t, KeyHash> index; // au-delà de quelques entrées
    size_t count = 0;
    size_t cap = 0;

    const Obj* find(const Key& k) const;
    // Rend l'entrée précédente
    std::optional<Entry> put(const Key& k, const Obj& key, const Obj& value);
    std::optional<Entry> remove(const Key& k);
    size_t size() const { return count; }

private:
    int slot(const Key& k) const;
};

// ---------- Fichiers et filtres ----------

struct FilterParams {
    bool earlyChange = true;
    int64_t predictor = 1, colors = 1, bpc = 8, columns = 1;
    size_t eodCount = 0;
    std::string eodString;
    FaxParams fax;
};

struct Decoder; // un filtre (postscriptsource.cpp)

struct Source {
    enum class Kind : uint8_t { Bytes, Shared, Eexec, Filter };
    Kind kind = Kind::Bytes;
    bool closed = false;
    int last = -1;
    size_t pos = 0;
    std::shared_ptr<const std::string> data; // Bytes ; pour un filtre DCT : ses données, une fois prises
    const Str* str = nullptr;                // Shared
    uint32_t off = 0, len = 0;
    size_t up = 0;                           // Eexec et Filter : le fichier du dessous
    std::vector<uint8_t> back;               // octets rendus, relus d'abord (le dernier rendu en premier)
    std::shared_ptr<Decoder> dec;

    static Source ofBytes(std::string data);
    static Source ofString(const Obj& s);
    static Source ofEexec(size_t up);
};

class Sources {
    size_t inflaters_ = 0; // décompressions en cours, et octets décodés d'avance, dans tous les filtres
    size_t buffered_ = 0;
    std::optional<size_t> unfinished_; // le dernier filtre laissé en route par settle

public:
    std::vector<Source> list; // détruite avant ces compteurs
    uint64_t read_ = 0;             // octets lus, à tous les niveaux : du travail
    uint64_t maxRead = UINT64_MAX;  // au-delà, tout fichier est à sa fin
    bool exhausted = false;
    std::function<void()> tick;     // appelé de temps en temps (annulation)

    size_t add(Source s);
    int read(size_t id) { return read(id, 0); } // -1 à la fin
    int peek(size_t id);
    void unread(size_t id);
    void unreadMany(size_t id, std::string_view bytes);
    // Un fichier qui décode ; lève une erreur fatale quand maxOwned ne suffit pas. owned reçoit la mémoire qu'il garde
    Source filter(size_t up, std::string_view name, const FilterParams& p, size_t maxOwned, size_t& owned);
    std::shared_ptr<const std::string> dct(size_t id); // les données JPEG d'un filtre DCTDecode ; nullptr sinon
    bool isFilter(size_t id) const { return id < list.size() && list[id].kind == Source::Kind::Filter; }
    bool isSubFile(size_t id) const;
    // Passe la marque de fin d'un filtre dont toutes les données ont été lues, et celle des filtres du dessous : le programme
    // reprend après elles. Des données restantes attendent la prochaine lecture, ou l'exécution du fichier du dessous
    void settle(size_t id);
    // Le programme reprend dans src : ce qu'un filtre posé dessus n'a pas encore lu de ses données n'en fait pas partie
    void resume(size_t src);
    void close(size_t id);
    void reset(size_t id);
    std::optional<size_t> position(size_t id) const;
    bool setPosition(size_t id, size_t pos);
    int64_t available(size_t id) const;

private:
    int read(size_t id, int depth);
    int readInner(size_t id, int depth);
    int readEexec(size_t id, int depth);
    int readFilter(size_t id, int depth);
    bool fill(size_t id, int depth);
};

// ---------- État graphique ----------

struct Pt {
    double x = 0, y = 0;
};

// [a b c d e f] : (x, y) → (a·x + c·y + e, b·x + d·y + f)
struct M {
    std::array<double, 6> v{1, 0, 0, 1, 0, 0};
    M then(const M& o) const; // celle-ci d'abord, puis o (concat de PostScript : m · CTM)
    Pt apply(double x, double y) const { return {v[0] * x + v[2] * y + v[4], v[1] * x + v[3] * y + v[5]}; }
    Pt apply(Pt p) const { return apply(p.x, p.y); }
    Pt delta(double x, double y) const { return {v[0] * x + v[2] * y, v[1] * x + v[3] * y}; }
    std::optional<M> inv() const;
    bool finite() const;
};

struct Seg {
    enum class K : uint8_t { Move, Line, Curve, Close };
    K k = K::Close;
    std::array<double, 6> p{};
    static Seg move(Pt a) { return {K::Move, {a.x, a.y}}; }
    static Seg line(Pt a) { return {K::Line, {a.x, a.y}}; }
    static Seg curve(Pt a, Pt b, Pt c) { return {K::Curve, {a.x, a.y, b.x, b.y, c.x, c.y}}; }
    static Seg close() { return {}; }
    Seg map(const M& m) const;
    Pt end() const { return k == K::Curve ? Pt{p[4], p[5]} : Pt{p[0], p[1]}; }
};
using SegPath = std::vector<Seg>;

inline constexpr size_t kMaxPath = 1u << 20;
inline constexpr double kMaxArcTurns = 1024;
// L'angle balayé par arc ou arcn, sans boucler sur les tours ; second : raccourci
std::pair<double, bool> arcSweep(double a0, double a1, bool negative);
// Courbes d'un arc de cercle ; faux s'il en faut plus de maxSegments
bool arcCurves(double cx, double cy, double r, double a0, double a1, size_t maxSegments, Pt& start, std::vector<std::array<double, 6>>& curves);
std::optional<std::array<double, 4>> pathBox(const SegPath& p);
bool dashesOk(const SegPath& path, const std::vector<double>& dash);
SegPath flattened(const SegPath& p, double tol);
// Le contour d'un trait (strokepath), dans l'espace où son épaisseur est mesurée
SegPath strokedOutline(const SegPath& p, double width, int64_t cap, int64_t join, double miter, const std::vector<double>& dash, double phase, double tol);

struct Space;
using SpacePtr = std::shared_ptr<const Space>;
// L'espace de couleur du PDF déjà écrit pour un ton direct, partagé par ses copies
struct WrittenSpace {
    bool done = false;
    std::optional<size_t> object;
};
struct Space {
    enum class K : uint8_t { Gray, Rgb, Cmyk, Tint, Indexed, Lab, Pattern };
    K k = K::Gray;
    // Tint : Separation ou DeviceN
    std::vector<std::string> names;
    SpacePtr base; // l'espace de rechange, ou celui d'Indexed
    Obj tint;
    std::shared_ptr<WrittenSpace> written;
    uint64_t id = 0; // jamais repris
    // Indexed
    size_t hival = 0;
    std::string lookup;

    size_t comps() const;
    std::vector<double> initial() const;
    static SpacePtr gray();
    static SpacePtr rgb();
    static SpacePtr cmyk();
    static SpacePtr simple(K k);
};

struct DevColor {
    int n = 1; // 1 gris, 3 RVB, 4 CMJN
    std::array<double, 4> v{};
    bool operator==(const DevColor&) const = default;
};

struct Clip;
using ClipPtr = std::shared_ptr<const Clip>;
struct Clip {
    SegPath path;
    bool eo = false;
    ClipPtr parent;
    size_t depth = 1;
};
std::vector<ClipPtr> clipChain(ClipPtr c); // du premier au dernier

struct GState {
    M ctm;
    SegPath path;              // dans l'espace du périphérique
    std::optional<Pt> cur;     // le point courant, dans le même espace
    std::optional<Pt> start;   // le début du sous-tracé
    SpacePtr space = Space::gray();
    std::vector<double> color{0.0};
    Dict* pattern = nullptr;
    double lineWidth = 1;
    int64_t cap = 0, join = 0;
    double miter = 10;
    std::vector<double> dash;
    double dashPhase = 0;
    double flat = 1;
    Dict* font = nullptr;
    ClipPtr clip;
    bool overprint = false, strokeAdjust = false;
    std::vector<ClipPtr> clipSaves;
    SpacePtr patternBase;      // sous un motif sans couleur
    bool colorLocked = false;  // dans le PaintProc d'un motif sans couleur
    bool nullDev = false;      // rien ne se peint
    std::optional<Pt> charWidth;
};

// ---------- Machine ----------

struct Frame {
    enum class K : uint8_t { Proc, File, For, Repeat, Loop, ForallArr, ForallStr, ForallDict, Stopped, Barrier };
    K k = K::Barrier;
    bool integer = false;
    Obj arr;  // Proc, ForallArr, ForallStr
    Obj proc;
    size_t i = 0; // indice, ou fichier
    int64_t n = 0;
    double cur = 0, inc = 0, limit = 0;
    std::shared_ptr<std::vector<std::pair<Obj, Obj>>> items;
    bool isLoop() const { return k >= K::For && k <= K::ForallDict; }
};

inline constexpr size_t kSegBytes = sizeof(Seg);
inline constexpr size_t kGStateBytes = 512;
inline constexpr size_t kOutSegBytes = 24;  // octets du PDF par segment écrit, à peu près
inline constexpr size_t kSourceBytes = sizeof(Source);
inline constexpr uint64_t kBytesPerStep = 16;
inline constexpr size_t kMaxOperands = 100000;

class Out;         // le PDF écrit (postscriptpdf.h)
struct FontCaches; // polices, CMap et glyphes déjà lus (postscriptfont.cpp)

class Interp {
public:
    Interp(std::string program, Pt origin, const PsLimits& limits, PsProgress progress);
    ~Interp();
    // Exécute le programme ; le message de l'erreur qui l'a arrêté, vide sinon
    std::string run();

    std::vector<Obj> o;
    std::vector<Dict*> d;
    std::vector<Frame> e;
    Sources srcs;
    GState gs;
    std::vector<GState> gstack;
    std::vector<size_t> saves;        // profondeur de gstack à chaque save
    std::vector<size_t> journalMarks;
    struct Change {
        Dict* dict;
        Key k;
        std::optional<Dict::Entry> old;
    };
    std::vector<Change> journal;      // entrées changées sous un save
    std::vector<GState> gstates;
    Dict *systemdict, *globaldict, *userdict, *errordict, *dollarError, *statusdict, *fontdir, *resources;
    std::unique_ptr<Out> out;
    PsLimits limits;
    uint64_t steps = 0;
    size_t memory = 0;
    size_t nextFid = 1;
    uint64_t nextSpaceId = 1;
    size_t mainSource = 0;
    std::vector<std::string> warnings;
    std::map<std::tuple<Key, std::vector<uint64_t>, uint64_t, bool>, size_t> cells; // motifs déjà écrits
    std::unique_ptr<FontCaches> fonts;
    ReplacementFont replacement; // pour les polices absentes du fichier
    bool charpath = false; // les glyphes s'ajoutent au tracé
    bool cancelled = false;

    // Objets
    Name intern(std::string_view s);
    Obj lit(std::string_view s) { return Obj::name(intern(s), false); }
    Obj exec(std::string_view s) { return Obj::name(intern(s), true); }
    Obj str(std::string s);
    Obj arr(std::vector<Obj> v, bool proc = false);
    Obj matrix(const M& m);
    Dict* dict(size_t cap);
    Key key(const Obj& o);
    Obj get(const Dict* d, std::string_view name);                 // Null si elle manque
    const Obj* find(const Dict* d, std::string_view name);
    void put(Dict* d, std::string_view name, const Obj& v);        // sans journal
    void dictPut(Dict* d, const Obj& key, const Obj& v);           // défait par restore
    void dictRemove(Dict* d, const Key& k);
    void warn(const std::string& w); // une seule fois

    // Pile des opérandes
    void push(const Obj& v)
    {
        if (o.size() >= kMaxOperands) raise("stackoverflow");
        o.push_back(v);
    }
    void pushNum(double v) { push(Obj::real(v)); }
    void pushInt(int64_t v) { push(Obj::integer(v)); }
    void pushBool(bool v) { push(Obj::boolean(v)); }
    Obj pop()
    {
        if (o.empty()) raise("stackunderflow");
        const Obj v = o.back();
        o.pop_back();
        return v;
    }
    Obj& top(size_t n = 0)
    {
        if (o.size() < n + 1) raise("stackunderflow");
        return o[o.size() - 1 - n];
    }
    void need(size_t n) const { if (o.size() < n) raise("stackunderflow"); }
    bool room(size_t n) const { return n <= kMaxOperands && o.size() + n <= kMaxOperands; }
    double popNum();
    int64_t popInt();
    size_t popSize();
    bool popBool();
    Dict* popDict();
    Obj popArr();
    Obj popStr();
    std::string popName(); // un nom, ou une chaîne lue comme un nom
    M popMatrix();

    // Travail et mémoire
    void charge(uint64_t units);
    void chargeBytes(size_t n) { charge(n / kBytesPerStep + 1); }
    void alloc(size_t n);
    void chargePath(size_t n);
    void chargeGState();
    size_t addSource(Source s);
    bool fileIsLive(size_t id) const;
    void discardSubFile(size_t id);

    // Exécution
    const Obj* lookup(const Key& k) const;
    void begin(Dict* d);
    Dict* currentDict();
    void pushFrame(Frame f);
    void execValue(const Obj& v);
    void call(const Obj& proc); // jusqu'à la fin, pour un opérateur qui a besoin du résultat
    void gsave();
    void grestore();

    // Lecture d'un objet dans un fichier (l'opérateur token) ; rien à la fin
    std::optional<Obj> scan(size_t src);

    void callOp(OpId op);
    void runBody(const std::function<void()>& body); // gsave, body, grestore même après une erreur

private:
    void step();
    void execDirect(const Obj& v);
    std::optional<Obj> scanToken(size_t src, int& brace, bool& immediate);
    void runTo(size_t floor);
    void poll();

    std::deque<std::string> names_;
    std::unordered_map<std::string_view, Name> nameIndex_;
    std::deque<Str> strs_;
    std::deque<Arr> arrs_;
    std::deque<Dict> dicts_;
    std::array<Name, 24> recent_{}; // les derniers noms exécutés, pour le message d'erreur
    size_t recentCount_ = 0;
    uint64_t readCharged_ = 0, writtenCharged_ = 0, sincePoll_ = 0;
    size_t depth_ = 0, nameDepth_ = 0;
    double lastPoll_ = 0;
    PsProgress progress_;
};

// Les opérateurs, par leur numéro (postscriptops.cpp)
struct Op {
    const char* name;
    void (*fn)(Interp&);
};
const std::vector<Op>& operators();
void install(Interp& ip);
// Ceux de chaque fichier
void basicOps(std::vector<Op>& t);
void miscOps(std::vector<Op>& t);
void gfxOps(std::vector<Op>& t);
void imageOps(std::vector<Op>& t);
void shadingOps(std::vector<Op>& t);
void fontOps(std::vector<Op>& t);

std::string textOf(const Obj& o); // cvs, ==
std::optional<Obj> parseNumber(std::string_view t); // entier, 16#FF ou réel
M matrixOf(const Obj& a);

} // namespace img::ps
