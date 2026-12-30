// Plusieurs photos RAW ouvertes ensemble (PhotoCraft #21760 à #21763) : la fenêtre Camera Raw avec leur film fixe, les
// réglages copiés, collés ou synchronisés par groupes, les notes et les étiquettes, et l'enregistrement des images en série.
#pragma once

#include "core/actions.h"
#include "core/xmp.h"
#include "rawopen.h"

#include <QDialog>
#include <QImage>
#include <QThreadPool>

#include <functional>
#include <memory>
#include <vector>

class CameraRawDialog;
class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QVBoxLayout;

namespace rawio
{
// Les morceaux des réglages : les six curseurs de Lumière, puis les groupes
enum Piece : unsigned {
    Exposure = 1, Contrast = 2, Highlights = 4, Shadows = 8, Whites = 16, Blacks = 32, Light = 63,
    Balance = 64, Vibrance = 128, Presence = 256, Vignette = 512, Grain = 1024, Curve = 2048, Detail = 4096, Mixer = 8192, Grading = 16384, Calibration = 32768,
    AllPieces = 65535
};
// onto avec les morceaux de from ; le reste ne change pas
img::CameraRaw withPieces(const img::CameraRaw& from, const img::CameraRaw& onto, unsigned pieces);
// Les groupes entiers où settings n'a pas les valeurs de defaults
unsigned modifiedPieces(const img::CameraRaw& settings, const img::CameraRaw& defaults);
// onto avec ce qu'une retouche a changé entre before et after, réglage par réglage
img::CameraRaw withEdit(const img::CameraRaw& before, const img::CameraRaw& after, const img::CameraRaw& onto);

// Netteté de sortie d'une image enregistrée, à sa taille et dans son espace finaux, en plus de celle de la photo : medium 1 pour
// l'écran, 2 pour le papier mat, 3 pour le papier brillant ; level de 0 à 2 (PhotoCraft #28746, forces mesurées)
void sharpenOutput(img::Document& doc, int medium, int level, double ppi);

struct SaveImages {
    enum class Fit { Box, Dimensions, LongSide, ShortSide, Megapixels, Percent };
    bool newFolder = false; // sinon le dossier de chaque photo
    QString folder;
    std::vector<img::BatchNamePart> parts{{img::BatchName::DocName, {}}}; // quatre au plus
    int begin = 1;
    bool upperExtension = false;
    QString format = QStringLiteral("jpg");
    int quality = 8; // JPEG, de 0 à 12
    bool limit = false;
    int limitK = 500;
    img::KeptMetadata metadata = img::KeptMetadata::All; // JPEG
    bool noPlace = false;                               // JPEG : sans les informations de lieu
    QString space = QStringLiteral("srgb");
    int depth = 8;
    img::RenderingIntent intent = img::RenderingIntent::Perceptual;
    bool resize = false;
    Fit fit = Fit::Box;
    int width = 2000, height = 2000, side = 2000;
    double megapixels = 12, percent = 100;
    bool dontEnlarge = true;
    int resolution = 300;
    int sharpen = 0, amount = 1; // comme Defaults : écran, papier mat, papier brillant

    QString preset; // vide : personnalisé, « jpeg » : Enregistrer au format JPEG, sinon « : » et le nom d'un paramètre prédéfini
    bool operator==(const SaveImages&) const = default;

    // group : les derniers réglages, ou un paramètre prédéfini
    static SaveImages load(const QString& group = QStringLiteral("cameraRaw/saveImages"));
    void save(const QString& group = QStringLiteral("cameraRaw/saveImages")) const;
    // Les paramètres prédéfinis de l'utilisateur, par nom
    static QStringList presets();
    static void removePreset(const QString& name);
    static QString presetGroup(const QString& name);
    SaveImages withPreset(const QString& preset) const;
    QSize fitted(QSize size) const;
    // Le nom du fichier de rang index ; date : AAAA:MM:JJ…, celle de la prise de vue
    QString name(const QString& source, const QString& date, int index) const;
    bool numbers() const; // un élément compte les fichiers
};
struct SaveReport {
    QStringList files, errors, warnings;
    bool stopped = false;
};
struct Photo {
    QString path;
    Recipe recipe;
};
// Écrit chaque photo développée, sans jamais remplacer un fichier : un nom pris reçoit _1, _2…
// progress : rang du fichier qui commence ; faux arrête
SaveReport saveImages(const QList<Photo>& photos, const SaveImages& options, const std::function<bool(int)>& progress = {});

inline constexpr const char* kLabels[] = {"Select", "Second", "Approved", "Review", "To Do"}; // xmp:Label
int labelOf(const QString& name); // par le nom ou la couleur ; −1 : aucune

// Les réglages de la dernière photo ouverte
std::optional<img::CameraRaw> previousSettings();
void rememberSettings(const img::CameraRaw& settings);
} // namespace rawio

// Synchroniser et Copier les paramètres : les groupes à prendre
class RawGroupsDialog : public QDialog
{
    Q_OBJECT
  public:
    RawGroupsDialog(QWidget* parent, bool copy, const img::CameraRaw& shown, const img::CameraRaw& defaults);
    unsigned pieces() const;

  private:
    void choose(unsigned pieces);
    void update();
    struct Row {
        QCheckBox* box;
        unsigned pieces;
    };
    std::vector<Row> rows_, light_;
    QComboBox* subset_ = nullptr;
    unsigned modified_ = 0;
};

// Options d'enregistrement
class RawSaveDialog : public QDialog
{
    Q_OBJECT
  public:
    RawSaveDialog(QWidget* parent, const rawio::SaveImages& start, const QString& first, const QString& date, int count);
    rawio::SaveImages options() const;

  private:
    void update();
    void apply(const rawio::SaveImages& options);
    void listPresets();
    void savePreset();
    rawio::SaveImages last_; // les réglages au dernier paramètre prédéfini choisi : tout autre changement les rend personnalisés
    bool applying_ = false;
    QString first_, date_, folder_;
    class QLineEdit* folderEdit_ = nullptr;
    QComboBox *destination_ = nullptr, *case_ = nullptr, *format_ = nullptr, *space_ = nullptr, *depth_ = nullptr, *intent_ = nullptr, *fit_ = nullptr, *sharpen_ = nullptr, *amount_ = nullptr, *metadata_ = nullptr, *presets_ = nullptr;
    std::vector<QComboBox*> parts_;
    class QSpinBox *begin_ = nullptr, *quality_ = nullptr, *limitK_ = nullptr, *width_ = nullptr, *height_ = nullptr, *side_ = nullptr, *resolution_ = nullptr;
    class QDoubleSpinBox *megapixels_ = nullptr, *percent_ = nullptr;
    QCheckBox *noPlace_ = nullptr, *limit_ = nullptr, *resize_ = nullptr, *dontEnlarge_ = nullptr;
    QLabel* example_ = nullptr;
    QWidget* jpeg_ = nullptr;
    QPushButton *choose_ = nullptr, *ok_ = nullptr, *forget_ = nullptr;
};

namespace rawio
{
// Le filtre de la vue des photos (PhotoCraft RawFilter) : une photo paraît si elle passe tout ce qui est réglé
struct Filter {
    enum Compare { AtLeast, Exactly, AtMost };
    Compare compare = AtLeast;
    int stars = 0;       // 0 : sans objet
    QList<int> labels;   // −1 : sans étiquette ; vide : toutes
    bool rejected = false, trash = false;
    QString date, type, camera, lens; // vide : tous
};
enum class Sort { Added, Date, Name, Type, Pixels, Aspect, Rating, Label, Aperture, Focal, Shutter, Iso };
} // namespace rawio

class RawSeriesDialog : public QDialog
{
    Q_OBJECT
  public:
    RawSeriesDialog(QWidget* parent, const QStringList& paths);
    ~RawSeriesDialog() override;

    struct Shot {
        QString path;
        bool started = false;       // ses réglages de départ sont connus
        rawio::Recipe now, opened;  // actuels, et ceux de l'ouverture
        img::CameraRaw defaults;    // ceux de Rétablir les valeurs par défaut, sans le fichier .xmp associé
        int rating = 0, readRating = 0, label = -1, readLabel = -1;
        bool rejected = false, trash = false;
        QString date, camera, lens;
        double aperture = 0, focal = 0, shutter = 0, iso = 0; // 0 : le fichier ne le dit pas
        QSize size;
        std::shared_ptr<const img::Document> small; // l'image sans réglage, réduite, pour le film fixe
        double scale = 1;                           // de l'image à la réduite
        img::RawCurve curve;                        // celle du décodage de small
        QImage picture;
        bool dirty = false, unreadable = false;
    };
    const std::vector<Shot>& shots() const { return shots_; }
    int shown() const { return shown_; }
    QStringList unreadable() const; // les fichiers dont les données du capteur ne sont pas lisibles
    CameraRawDialog* editor() const { return editor_; }
    using QDialog::show;
    bool show(int shot); // faux : illisible, la photo montrée reste
    QList<int> selected() const; // dans l'ordre du film ; la photo montrée en est toujours
    void select(const QList<int>& shots);
    void synchronize(unsigned pieces); // les autres photos choisies prennent ces groupes de la photo montrée
    void copy(unsigned pieces);
    void paste();
    void resetToOpen();
    void resetToDefault();
    void applyPrevious();
    void rate(int stars);
    void setLabel(int label);
    void setRejected(bool on);
    void setTrash(bool on);
    void sortBy(rawio::Sort key, bool reverse);
    bool sortable(rawio::Sort key) const; // une photo au moins a la donnée
    void filterBy(const rawio::Filter& filter);
    void setGrid(bool on); // la grille des photos à la place de l'image
    void saveSelected();
    void finish(); // Terminé : les réglages et les notes vont dans les fichiers .xmp, les photos marquées à la corbeille

    QList<rawio::Photo> photos; // celles à ouvrir, après Ouvrir
    QStringList notes;

  private:
    bool start(int shot);
    void later(int shot);
    void put(int shot, const img::CameraRaw& settings, const img::RawCrop* crop = nullptr);
    void reset(bool toDefault);
    void mark(const std::function<void(Shot&)>& change);
    void edited();
    void draw(int shot);
    void refresh(int shot);
    void arrange();
    void open();
    void menu(QPoint at);
    QList<int> filmOrder() const;
    int thumb() const; // le côté des vignettes
    void layFilm();
    QWidget* filterBar();
    void listValues(); // les tris et les filtres que les données lues permettent
    std::vector<Shot> shots_;
    rawio::Defaults defaults_;
    int shown_ = -1;
    img::CameraRaw last_; // les réglages montrés, tels que la dernière retouche les a laissés
    bool switching_ = false;
    rawio::Sort sort_ = rawio::Sort::Added;
    bool reverse_ = false, grid_ = false;
    double gridZoom_ = 1.2; // 1 : la grande vignette du film
    rawio::Filter filter_;
    std::unique_ptr<class Session> session_;
    CameraRawDialog* editor_ = nullptr;
    QVBoxLayout* place_ = nullptr;
    QListWidget* film_ = nullptr;
    QComboBox *sorts_ = nullptr, *dates_ = nullptr, *types_ = nullptr, *cameras_ = nullptr, *lenses_ = nullptr;
    QPushButton* gridButton_ = nullptr;
    class QSlider* gridSize_ = nullptr;
    class QTimer* drawing_ = nullptr;
    QThreadPool pool_;
};

namespace rawio
{
// Les photos à ouvrir et leurs réglages ; rien : annulé. previews : celles dont seul le JPEG de l'appareil peut s'ouvrir
std::optional<QList<Photo>> openSeries(QWidget* parent, const QStringList& paths, QStringList* notes = nullptr, QStringList* previews = nullptr);
} // namespace rawio
