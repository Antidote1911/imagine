#include "colordialogs.h"
#include "appfolders.h"

#include "filterdialogs.h"

#include "adjustdialogs.h"
#include "core/colormanage.h"
#include "core/geometry.h"
#include "core/paintnative.h"
#include "core/parallel.h"
#include "core/silentpath.h"
#include "core/smartobject.h"
#include "monitorprofile.h"
#include "patternpicker.h"
#include "session.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QSaveFile>
#include <QSettings>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <future>
#include <memory>

using img::ColorMode;
using img::IccSpace;
using img::RenderingIntent;

namespace colorui {
namespace {

struct Couleur { // contexte de traduction
    Q_DECLARE_TR_FUNCTIONS(Couleur)
};

QString backgroundName() { return Session::tr("Arrière-plan"); }

QComboBox* intentBox(RenderingIntent now)
{
    auto* box = new QComboBox;
    box->setObjectName(QStringLiteral("intent"));
    box->addItem(Couleur::tr("Perception"), static_cast<int>(RenderingIntent::Perceptual));
    box->addItem(Couleur::tr("Saturation"), static_cast<int>(RenderingIntent::Saturation));
    box->addItem(Couleur::tr("Colorimétrie relative"), static_cast<int>(RenderingIntent::RelativeColorimetric));
    box->addItem(Couleur::tr("Colorimétrie absolue"), static_cast<int>(RenderingIntent::AbsoluteColorimetric));
    box->setCurrentIndex(box->findData(static_cast<int>(now)));
    return box;
}
RenderingIntent intentOf(const QComboBox* box) { return static_cast<RenderingIntent>(box->currentData().toInt()); }

std::string specOf(const QComboBox* box) { return box->currentData().toString().toStdString(); }
void selectSpec(QComboBox* box, const std::string& spec)
{
    const QString s = QString::fromStdString(spec);
    if (box->findData(s) < 0) box->addItem(profileLabel(s), s); // un fichier choisi avant, hors des dossiers du système
    box->setCurrentIndex(box->findData(s));
}

QCheckBox* check(const QString& text, const char* name, bool on)
{
    auto* c = new QCheckBox(text);
    c->setObjectName(QLatin1String(name));
    c->setChecked(on);
    return c;
}

// Boîte dont chaque changement montre le document converti ; OK le garde en un état d'historique
class ModeDialog : public QDialog {
public:
    using Make = std::function<bool(img::Document&)>; // faux : rien à changer
    // Relève les réglages de la boîte et rend le calcul, qui ne lit plus qu'eux : il se fait dans un autre fil
    using Prepare = std::function<Session::WholeWork()>;
    ModeDialog(QWidget* parent, Session* s, const QString& title) : QDialog(parent), session_(s), original_(s->doc()), form(new QFormLayout)
    {
        setWindowTitle(title);
        auto* outer = new QVBoxLayout(this);
        outer->addLayout(form);
        preview_ = check(Couleur::tr("Aperçu"), "preview", true);
        buttons_ = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        auto* row = new QHBoxLayout;
        row->addWidget(preview_);
        row->addStretch();
        row->addWidget(buttons_);
        outer->addLayout(row);
        connect(buttons_, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
        timer_.setSingleShot(true);
        timer_.setInterval(120);
        connect(&timer_, &QTimer::timeout, this, [this] { show(); });
        connect(preview_, &QCheckBox::toggled, this, [this] { show(); });
    }
    // À appeler par tout réglage changé
    void changed() { timer_.start(); }
    QCheckBox* previewBox() const { return preview_; }
    QPushButton* ok() const { return buttons_->button(QDialogButtonBox::Ok); }
    const img::Document& original() const { return original_; }
    bool run(const QString& label, Make preview, Make apply)
    {
        make_ = std::move(preview);
        changed();
        const bool ok = exec() == QDialog::Accepted;
        timer_.stop();
        if (shown_) session_->previewDocument(original_);
        if (!ok) return false;
        img::Document doc = original_;
        if (apply ? !apply(doc) : !make_(doc)) return false;
        session_->replaceColors(std::move(doc), label);
        return true;
    }
    // De même, sans attendre le calcul sur un grand document. made : ce qu'a rendu celui des réglages montrés, sur eux ou non.
    // confirm : à OK, une question de plus ; vide, rien ne se fait
    bool run(const QString& label, Prepare prepare, std::function<void(bool)> made, const std::function<Session::WholeWork()>& confirm = {})
    {
        prepare_ = std::move(prepare);
        told_ = std::move(made);
        changed();
        const bool ok = exec() == QDialog::Accepted;
        const bool fresh = !timer_.isActive(); // les réglages d'OK sont ceux du dernier calcul
        timer_.stop();
        if (shown_) session_->previewDocument(original_);
        const std::shared_ptr<Job> job = std::exchange(job_, nullptr);
        if (job && (!ok || !fresh || confirm)) job->cancel = true;
        if (!ok) return false;
        Session::WholeWork work = confirm ? confirm() : prepare_();
        if (!work) return false;
        if (job && !job->cancel) // le calcul de l'aperçu, fini ou non
            work = [job, work = std::move(work)](img::Document& doc) {
                try {
                    while (job->ended.wait_for(std::chrono::milliseconds(10)) != std::future_status::ready) img::cancellationPoint();
                } catch (const img::Cancelled&) {
                    job->cancel = true;
                    throw;
                }
                if (!job->finished) return work(doc);
                doc = job->doc;
                return job->made;
            };
        session_->changeWhole(label, std::move(work), [s = session_, label](img::Document doc) { s->replaceColors(std::move(doc), label); });
        return true;
    }

private:
    struct Job {
        std::atomic<bool> cancel{false};
        img::Document doc;
        bool made = false, finished = false; // finished : ni abandonné ni à court de mémoire
        std::shared_future<void> ended;
    };
    void start(const Session::WholeWork& work, img::Document doc)
    {
        auto job = std::make_shared<Job>();
        job_ = job;
        job->doc = std::move(doc);
        auto ended = std::make_shared<std::promise<void>>();
        job->ended = ended->get_future().share();
        QThreadPool::globalInstance()->start(img::withColorSettings([job, ended, work, box = QPointer<ModeDialog>(this)] {
            try {
                const img::CancelScope scope(&job->cancel);
                job->made = work(job->doc);
                job->finished = true;
            } catch (const img::Cancelled&) {
            } catch (const std::bad_alloc&) {
            }
            ended->set_value();
            QMetaObject::invokeMethod(qApp, [job, box] {
                if (box && box->job_ == job && job->finished) box->give(job->doc, job->made);
            }, Qt::QueuedConnection);
        }));
    }
    void give(const img::Document& doc, bool made)
    {
        if (told_) told_(made);
        if (!preview_->isChecked() || (!made && !shown_)) return;
        session_->previewDocument(made ? doc : original_);
        shown_ = made;
    }
    void show()
    {
        if (prepare_ && preview_->isChecked()) { // il s'affiche quand il est prêt ; l'image d'avant reste jusque-là
            if (job_) std::exchange(job_, nullptr)->cancel = true;
            const Session::WholeWork work = prepare_();
            if (!work) return;
            img::Document doc = original_;
            if (session_->bigEnoughForLate() && session_->readyApart(doc)) return start(work, std::move(doc));
            const bool made = work(doc);
            give(doc, made);
            return;
        }
        if (!preview_->isChecked()) {
            if (shown_) session_->previewDocument(original_);
            shown_ = false;
            return;
        }
        img::Document doc = original_;
        const bool made = make_ && make_(doc);
        if (!made && !shown_) return;
        session_->previewDocument(made ? doc : original_);
        shown_ = made;
    }
    Session* session_;
    img::Document original_;
    Make make_;
    Prepare prepare_;
    std::function<void(bool)> told_;
    std::shared_ptr<Job> job_; // le calcul des derniers réglages, en cours ou fini
    QCheckBox* preview_;
    QDialogButtonBox* buttons_;
    QTimer timer_;
    bool shown_ = false;

public:
    QFormLayout* form;
};

template <class W, class Signal> void watch(ModeDialog& d, W* w, Signal signal)
{
    QObject::connect(w, signal, &d, [&d] { d.changed(); });
}

// Un document de plusieurs calques, ou dont le calque seul est un groupe : Aplatir y change quelque chose
bool layered(const img::Document& d) { return d.layerCount() > 1; }

} // namespace

// ---------------------------------------------------------------- noms

QString modeName(ColorMode m)
{
    switch (m) {
    case ColorMode::Bitmap: return Couleur::tr("Bitmap");
    case ColorMode::Grayscale: return Couleur::tr("Niveaux de gris");
    case ColorMode::Duotone: return Couleur::tr("Bichromie");
    case ColorMode::Indexed: return Couleur::tr("Couleurs indexées");
    case ColorMode::Rgb: return Couleur::tr("RVB");
    case ColorMode::Cmyk: return Couleur::tr("CMJN");
    case ColorMode::Lab: return Couleur::tr("Lab");
    case ColorMode::Multichannel: return Couleur::tr("Multicouche");
    }
    return {};
}

QString modeAndDepth(const img::DocumentColor& c)
{
    const ColorMode m = c.format.mode;
    if (m == ColorMode::Indexed) return Couleur::tr("Index");
    if (m == ColorMode::Bitmap) return Couleur::tr("Bitmap");
    return QStringLiteral("%1/%2").arg(m == ColorMode::Grayscale ? Couleur::tr("Gris") : modeName(m)).arg(img::sampleBytes(c.format.sample) * 8);
}

// ---------------------------------------------------------------- profils

namespace {
constexpr qint64 kMaxProfileBytes = 64 << 20;

QString ownProfiles() { return QDir(appfolders::writable(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("Profiles")); }

InstalledProfile described(const QString& path, const img::IccProfile& p)
{
    const QString text = QString::fromStdString(p.description()).trimmed();
    return {path, text.isEmpty() ? QFileInfo(path).completeBaseName() : text, p.space(), p.bytes().size() > 16 && std::equal(p.bytes().begin() + 12, p.bytes().begin() + 16, "prtr")};
}

bool usable(const img::IccProfilePtr& p) { return p && p->isOutputCapable() && (p->space() == IccSpace::Rgb || p->space() == IccSpace::Cmyk || p->space() == IccSpace::Gray); }

bool listedBefore(const InstalledProfile& a, const InstalledProfile& b)
{
    const int c = a.description.compare(b.description, Qt::CaseInsensitive);
    return c ? c < 0 : a.path < b.path;
}

std::vector<InstalledProfile>& profileList()
{
    static std::vector<InstalledProfile> list;
    static bool done = false;
    if (done) return list;
    done = true;
    constexpr int kMaxFiles = 2000;
    QStringList files;
#if defined(Q_OS_WIN)
    QStringList dirs{qEnvironmentVariable("SystemRoot", QStringLiteral("C:\\Windows")) + QStringLiteral("/System32/spool/drivers/color")};
#elif defined(Q_OS_MACOS)
    QStringList dirs{QStringLiteral("/System/Library/ColorSync/Profiles"), QStringLiteral("/Library/ColorSync/Profiles"), QDir::homePath() + QStringLiteral("/Library/ColorSync/Profiles")};
#else
    QStringList dirs{QStringLiteral("/usr/share/color/icc"), QStringLiteral("/usr/local/share/color/icc"), QDir::homePath() + QStringLiteral("/.local/share/icc"), QDir::homePath() + QStringLiteral("/.color/icc")};
#endif
    dirs.prepend(ownProfiles());
    for (const QString& dir : dirs) {
        QDirIterator it(dir, {QStringLiteral("*.icc"), QStringLiteral("*.icm"), QStringLiteral("*.ICC"), QStringLiteral("*.ICM")}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext() && files.size() < kMaxFiles) files << it.next();
    }
    files.removeDuplicates();
    for (const QString& path : files) {
        if (!QFileInfo(path).isFile() || QFileInfo(path).size() > kMaxProfileBytes) continue;
        const img::IccProfilePtr p = img::resolveProfile(path.toStdString());
        if (usable(p)) list.push_back(described(path, *p));
    }
    std::sort(list.begin(), list.end(), listedBefore);
    return list;
}
} // namespace

const std::vector<InstalledProfile>& installedProfiles() { return profileList(); }

std::optional<InstalledProfile> loadProfile(const QString& path, QString& error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return std::nullopt;
    }
    const QByteArray read = file.size() <= kMaxProfileBytes ? file.readAll() : QByteArray();
    const std::vector<uint8_t> bytes(read.begin(), read.end());
    const img::IccProfilePtr p = bytes.size() > 128 ? img::IccProfile::parse(bytes) : nullptr;
    static constexpr std::array<std::string_view, 4> kClasses{"scnr", "mntr", "prtr", "spac"};
    if (!usable(p) || std::ranges::find(kClasses, std::string_view(read.constData() + 12, 4)) == kClasses.end()) {
        error = Couleur::tr("« %1 » n'est pas un profil ICC RVB, CMJN ou de niveaux de gris utilisable.").arg(QFileInfo(path).fileName());
        return std::nullopt;
    }
    for (const std::string& id : img::IccProfile::builtinIds())
        if (const img::IccProfilePtr own = img::IccProfile::builtin(id); own->bytes() == bytes) return described(QString::fromStdString(id), *own);
    const auto same = [&](const QString& other) {
        QFile f(other);
        return f.size() == read.size() && f.open(QIODevice::ReadOnly) && f.readAll() == read;
    };
    std::vector<InstalledProfile>& list = profileList();
    for (const InstalledProfile& one : list)
        if (same(one.path)) return one;
    const QDir dir(ownProfiles());
    const QString stem = QFileInfo(path).completeBaseName();
    QString to = dir.filePath(stem + QStringLiteral(".icc"));
    for (int n = 2; QFileInfo::exists(to) && !same(to); ++n) to = dir.filePath(QStringLiteral("%1 %2.icc").arg(stem).arg(n));
    if (!QFileInfo::exists(to)) {
        QSaveFile out(to);
        if (!QDir().mkpath(dir.path()) || !out.open(QIODevice::WriteOnly) || out.write(read) != read.size() || !out.commit()) {
            error = out.errorString();
            return std::nullopt;
        }
    }
    const InstalledProfile made = described(to, *p);
    list.insert(std::ranges::upper_bound(list, made, listedBefore), made);
    return made;
}

namespace {
// Une liste de profils et son bouton « Charger… »
QWidget* withLoad(QComboBox* box, std::function<bool(const InstalledProfile&)> fits)
{
    auto* row = new QWidget;
    auto* line = new QHBoxLayout(row);
    line->setContentsMargins(0, 0, 0, 0);
    line->addWidget(box, 1);
    // Le nom du profil le plus long n'élargit pas la boîte au-delà de l'écran : la liste ouverte le montre en entier
    box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    box->setMinimumContentsLength(30);
    const auto whole = [box] { box->setToolTip(box->currentText()); };
    QObject::connect(box, &QComboBox::currentTextChanged, box, whole);
    whole();
    box->view()->ensurePolished();
    box->view()->setMinimumWidth(std::min(900, box->view()->sizeHintForColumn(0) + 30));
    auto* load = new QPushButton(Couleur::tr("Charger…"));
    load->setObjectName(box->objectName() + QStringLiteral("Load"));
    load->setAutoDefault(false);
    line->addWidget(load);
    QObject::connect(load, &QPushButton::clicked, box, [box, fits = std::move(fits)] {
        QSettings st;
        const QString key = QStringLiteral("color/profileDir");
        const QString path = QFileDialog::getOpenFileName(box->window(), Couleur::tr("Charger un profil"), st.value(key).toString(),
                                                          Couleur::tr("Profils ICC (*.icc *.icm *.ICC *.ICM);;Tous les fichiers (*)"));
        if (path.isEmpty()) return;
        st.setValue(key, QFileInfo(path).absolutePath());
        QString error;
        const auto made = loadProfile(path, error);
        if (made && fits(*made)) return selectSpec(box, made->path.toStdString());
        if (made) error = Couleur::tr("Le profil « %1 » n'est pas de l'espace de couleurs demandé ici.").arg(made->description);
        QMessageBox::warning(box->window(), Couleur::tr("Charger un profil"), error);
    });
    return row;
}
} // namespace

QString profileLabel(const QString& spec)
{
    const img::IccProfilePtr p = img::resolveProfile(spec.toStdString());
    const QString text = p ? QString::fromStdString(p->description()).trimmed() : QString();
    return text.isEmpty() ? spec : text;
}

void addProfiles(QComboBox* box, const std::vector<std::string>& ids, const std::function<bool(const InstalledProfile&)>& fits)
{
    for (const std::string& id : ids) {
        const QString q = QString::fromStdString(id);
        box->addItem(profileLabel(q), q);
    }
    if (!fits) return;
    bool apart = !ids.empty(); // un trait sépare les profils fournis de ceux de l'ordinateur (PhotoCraft #9851)
    for (const InstalledProfile& p : installedProfiles()) {
        if (!fits(p)) continue;
        if (std::exchange(apart, false)) box->insertSeparator(box->count());
        box->addItem(p.description, p.path);
    }
}

std::vector<std::string> builtinsOf(IccSpace space)
{
    std::vector<std::string> out;
    for (const std::string& id : img::IccProfile::builtinIds())
        if (img::IccProfile::builtin(id)->space() == space) out.push_back(id);
    return out;
}

namespace {
// Les profils de travail et de l'écran dont le fichier ne répond pas (un partage réseau éteint) : le profil de départ sert en
// attendant, et le réglage enregistré reste celui de l'utilisateur (PhotoCraft #33076)
struct Awaited {
    const char* key;
    std::string img::ColorSettings::*field;
    std::string spec{};
};
std::vector<Awaited>& awaited()
{
    static std::vector<Awaited> list;
    return list;
}

bool standsIn(const Awaited& a) { return img::colorSettings().*a.field == img::ColorSettings().*a.field; }
bool settledEarly = false; // par awaitWorking : la fenêtre reste à prévenir
}

void awaitWorking(img::ColorMode mode)
{
    const IccSpace space = img::spaceOf(mode);
    if (space == IccSpace::Lab) return;
    const auto field = space == IccSpace::Cmyk ? &img::ColorSettings::cmyk : space == IccSpace::Gray ? &img::ColorSettings::gray : &img::ColorSettings::rgb;
    const auto a = std::ranges::find(awaited(), field, &Awaited::field);
    if (a == awaited().end() || !standsIn(*a)) return;
    img::silentpath::waitFor(a->spec);
    if (!img::silentpath::answers(a->spec)) return;
    img::colorSettings().*field = a->spec;
    awaited().erase(a);
    settledEarly = true;
}

void awaitUntagged(const img::DocumentColor& c)
{
    if ((c.format.mode == ColorMode::Rgb || c.format.mode == ColorMode::Grayscale) && !img::embeddedProfile(c)) awaitWorking(c.format.mode);
}

bool settleSettings()
{
    bool changed = std::exchange(settledEarly, false);
    std::erase_if(awaited(), [&](const Awaited& a) {
        if (!standsIn(a)) return true; // choisi autrement entre-temps
        if (!img::silentpath::answers(a.spec)) return false;
        img::colorSettings().*a.field = a.spec;
        return changed = true;
    });
    return changed;
}

QStringList awaitedProfiles()
{
    QStringList out;
    for (const Awaited& a : awaited()) out << QString::fromStdString(a.spec);
    out.removeDuplicates();
    return out;
}

void loadSettings()
{
    const QSettings st;
    img::ColorSettings d, &s = img::colorSettings();
    const auto text = [&](const char* key, std::string& to, const std::string& fallback) { to = st.value(QLatin1String(key), QString::fromStdString(fallback)).toString().toStdString(); };
    text("color/workingRgb", s.rgb, d.rgb);
    text("color/workingCmyk", s.cmyk, d.cmyk);
    text("color/workingGray", s.gray, d.gray);
    text("color/monitor", s.monitor, d.monitor);
    s.spotDotGain = std::clamp(st.value(QStringLiteral("color/spotDotGain"), d.spotDotGain).toFloat(), 0.f, 49.f);
    const auto policy = [&](const char* key) { return static_cast<img::ColorPolicy>(std::clamp(st.value(QLatin1String(key), 0).toInt(), 0, 2)); };
    s.policyRgb = policy("color/policyRgb"), s.policyCmyk = policy("color/policyCmyk"), s.policyGray = policy("color/policyGray");
    s.askMismatch = st.value(QStringLiteral("color/askMismatch"), d.askMismatch).toBool();
    s.askPaste = st.value(QStringLiteral("color/askPaste"), d.askPaste).toBool();
    s.askMissing = st.value(QStringLiteral("color/askMissing"), d.askMissing).toBool();
    s.intent = static_cast<RenderingIntent>(std::clamp(st.value(QStringLiteral("color/intent"), static_cast<int>(d.intent)).toInt(), 0, 3));
    s.blackPoint = st.value(QStringLiteral("color/blackPoint"), d.blackPoint).toBool();
    s.dither = st.value(QStringLiteral("color/dither"), d.dither).toBool();
    const float gamma = st.value(QStringLiteral("color/textGamma"), d.textGamma).toFloat();
    s.textGamma = gamma >= 1 && gamma <= img::kMaxTextGamma ? gamma : d.textGamma; // hors de la plage : la valeur de départ
    s.textGammaOn = st.value(QStringLiteral("color/textGammaOn"), d.textGammaOn).toBool();
    s.desaturate = std::clamp(st.value(QStringLiteral("color/desaturate"), d.desaturate).toInt(), 0, 100);
    s.desaturateOn = st.value(QStringLiteral("color/desaturateOn"), d.desaturateOn).toBool();
    awaited().clear();
    for (Awaited a : {Awaited{"color/workingRgb", &img::ColorSettings::rgb}, {"color/workingCmyk", &img::ColorSettings::cmyk},
                      {"color/workingGray", &img::ColorSettings::gray}, {"color/monitor", &img::ColorSettings::monitor}}) {
        a.spec = s.*a.field;
        if (!QDir::isAbsolutePath(QString::fromStdString(a.spec)) || img::silentpath::answers(a.spec)) continue;
        s.*a.field = d.*a.field;
        awaited().push_back(std::move(a));
    }
}

void saveSettings()
{
    QSettings st;
    const img::ColorSettings& s = img::colorSettings();
    st.setValue(QStringLiteral("color/workingRgb"), QString::fromStdString(s.rgb));
    st.setValue(QStringLiteral("color/workingCmyk"), QString::fromStdString(s.cmyk));
    st.setValue(QStringLiteral("color/workingGray"), QString::fromStdString(s.gray));
    st.setValue(QStringLiteral("color/monitor"), QString::fromStdString(s.monitor));
    st.setValue(QStringLiteral("color/spotDotGain"), s.spotDotGain);
    st.setValue(QStringLiteral("color/policyRgb"), static_cast<int>(s.policyRgb));
    st.setValue(QStringLiteral("color/policyCmyk"), static_cast<int>(s.policyCmyk));
    st.setValue(QStringLiteral("color/policyGray"), static_cast<int>(s.policyGray));
    st.setValue(QStringLiteral("color/askMismatch"), s.askMismatch);
    st.setValue(QStringLiteral("color/askPaste"), s.askPaste);
    st.setValue(QStringLiteral("color/askMissing"), s.askMissing);
    st.setValue(QStringLiteral("color/intent"), static_cast<int>(s.intent));
    st.setValue(QStringLiteral("color/blackPoint"), s.blackPoint);
    st.setValue(QStringLiteral("color/dither"), s.dither);
    st.setValue(QStringLiteral("color/textGamma"), s.textGamma);
    st.setValue(QStringLiteral("color/textGammaOn"), s.textGammaOn);
    st.setValue(QStringLiteral("color/desaturate"), s.desaturate);
    st.setValue(QStringLiteral("color/desaturateOn"), s.desaturateOn);
    for (const Awaited& a : awaited())
        if (standsIn(a)) st.setValue(QLatin1String(a.key), QString::fromStdString(a.spec));
}

void toScreen(const img::DocumentColor& c, QImage& image)
{
    if (image.isNull()) return;
    if (const img::DisplayFilter f = img::displayFilter(c)) f(image.bits(), image.width(), image.height(), image.bytesPerLine());
}

// ---------------------------------------------------------------- Couleurs indexées

bool runIndexed(QWidget* parent, Session* s, const SwatchColors& colors)
{
    ModeDialog d(parent, s, Couleur::tr("Couleurs indexées"));
    auto* palette = new QComboBox;
    palette->setObjectName(QStringLiteral("palette"));
    const std::pair<const char*, img::PaletteKind> palettes[] = {{QT_TRANSLATE_NOOP("Couleur", "Exacte"), img::PaletteKind::Exact}, {QT_TRANSLATE_NOOP("Couleur", "Système (Mac OS)"), img::PaletteKind::SystemMac}, {QT_TRANSLATE_NOOP("Couleur", "Système (Windows)"), img::PaletteKind::SystemWindows},
        {QT_TRANSLATE_NOOP("Couleur", "Web"), img::PaletteKind::Web}, {QT_TRANSLATE_NOOP("Couleur", "Uniforme"), img::PaletteKind::Uniform}, {QT_TRANSLATE_NOOP("Couleur", "Locale (perceptive)"), img::PaletteKind::Perceptual}, {QT_TRANSLATE_NOOP("Couleur", "Locale (sélective)"), img::PaletteKind::Selective}, {QT_TRANSLATE_NOOP("Couleur", "Locale (adaptative)"), img::PaletteKind::Adaptive}};
    for (const auto& [n, k] : palettes) palette->addItem(Couleur::tr(n), static_cast<int>(k));
    palette->setProperty(kRankWithoutSeparators, true);
    palette->insertSeparator(5); // après Uniforme (PhotoCraft #29025) ; les autres listes gardent leur numéro d'entrée en donnée
    palette->setCurrentIndex(palette->findData(static_cast<int>(img::PaletteKind::Selective)));
    // Une liste dont les entrées portent leur numéro, avec un trait au-dessus de certaines
    const auto separate = [](QComboBox* box, std::initializer_list<int> above) {
        for (int i = 0; i < box->count(); ++i) box->setItemData(i, i);
        int added = 0;
        for (const int i : above) box->insertSeparator(i + added++);
        box->setProperty(kRankWithoutSeparators, true);
    };
    auto* count = new QSpinBox;
    count->setObjectName(QStringLiteral("colors"));
    count->setRange(2, 256);
    count->setValue(256);
    auto* forced = new QComboBox;
    forced->setObjectName(QStringLiteral("forced"));
    for (const char* n : {QT_TRANSLATE_NOOP("Couleur", "Aucune"), QT_TRANSLATE_NOOP("Couleur", "Noir et blanc"), QT_TRANSLATE_NOOP("Couleur", "Primaires"), QT_TRANSLATE_NOOP("Couleur", "Web")}) forced->addItem(Couleur::tr(n));
    separate(forced, {1});
    forced->setCurrentIndex(forced->findData(1));
    auto* transparency = check(Couleur::tr("Transparence"), "transparency", true);
    auto* matte = new QComboBox;
    matte->setObjectName(QStringLiteral("matte"));
    for (const char* n : {QT_TRANSLATE_NOOP("Couleur", "Aucun"), QT_TRANSLATE_NOOP("Couleur", "Couleur de premier plan"), QT_TRANSLATE_NOOP("Couleur", "Couleur d'arrière-plan"), QT_TRANSLATE_NOOP("Couleur", "Blanc"), QT_TRANSLATE_NOOP("Couleur", "Noir"), QT_TRANSLATE_NOOP("Couleur", "Gris 50 %"), QT_TRANSLATE_NOOP("Couleur", "Gris Netscape"), QT_TRANSLATE_NOOP("Couleur", "Personnalisé…")}) matte->addItem(Couleur::tr(n));
    separate(matte, {1, 7});
    auto* other = new ColorSwatch(Qt::white, [&] { d.changed(); });
    other->setLive();
    auto* dither = new QComboBox;
    dither->setObjectName(QStringLiteral("dither"));
    for (const char* n : {QT_TRANSLATE_NOOP("Couleur", "Aucun"), QT_TRANSLATE_NOOP("Couleur", "Diffusion"), QT_TRANSLATE_NOOP("Couleur", "Motif"), QT_TRANSLATE_NOOP("Couleur", "Bruit")}) dither->addItem(Couleur::tr(n));
    separate(dither, {1});
    dither->setCurrentIndex(dither->findData(1));
    auto* amount = new QSpinBox;
    amount->setObjectName(QStringLiteral("amount"));
    amount->setRange(0, 100);
    amount->setValue(75);
    amount->setSuffix(QStringLiteral(" %"));
    auto* matteRow = new QHBoxLayout;
    matteRow->addWidget(matte, 1);
    matteRow->addWidget(other);
    auto* refused = new QLabel;
    refused->setObjectName(QStringLiteral("refused"));
    refused->setWordWrap(true);
    d.form->addRow(Couleur::tr("Palette :"), palette);
    d.form->addRow(Couleur::tr("Couleurs :"), count);
    d.form->addRow(Couleur::tr("Forcer :"), forced);
    d.form->addRow(QString(), transparency);
    d.form->addRow(Couleur::tr("Cache :"), matteRow);
    d.form->addRow(Couleur::tr("Tramage :"), dither);
    d.form->addRow(Couleur::tr("Quantité :"), amount);
    d.form->addRow(refused);
    const auto enable = [&] {
        other->setVisible(matte->currentData().toInt() == 7);
        amount->setEnabled(dither->currentData().toInt() > 0);
        const auto k = static_cast<img::PaletteKind>(palette->currentData().toInt());
        const bool fixed = k == img::PaletteKind::Exact || k == img::PaletteKind::SystemMac || k == img::PaletteKind::SystemWindows || k == img::PaletteKind::Web;
        count->setEnabled(!fixed);
        forced->setEnabled(!fixed);
    };
    enable();
    for (QComboBox* b : {palette, forced, matte, dither}) {
        watch(d, b, &QComboBox::currentIndexChanged);
        QObject::connect(b, &QComboBox::currentIndexChanged, &d, enable);
    }
    for (QSpinBox* b : {count, amount}) watch(d, b, &QSpinBox::valueChanged);
    watch(d, transparency, &QCheckBox::toggled);
    const auto prepare = [&]() -> Session::WholeWork {
        img::IndexedOptions o;
        o.palette = static_cast<img::PaletteKind>(palette->currentData().toInt());
        o.colors = count->value();
        o.forced = static_cast<img::ForcedColors>(forced->currentData().toInt());
        o.transparency = transparency->isChecked();
        o.dither = static_cast<img::DitherKind>(dither->currentData().toInt());
        o.amount = static_cast<float>(amount->value()) / 100.f;
        const auto rgb = [](int r, int g, int b) { return std::array<float, 3>{static_cast<float>(r) / 255.f, static_cast<float>(g) / 255.f, static_cast<float>(b) / 255.f}; };
        switch (matte->currentData().toInt()) {
        case 1:
        case 2: {
            const img::Rgba8 c = matte->currentData().toInt() == 1 ? colors.foreground : colors.background;
            o.matte = rgb(c.r, c.g, c.b);
            if (const img::DocumentColor& own = s->doc().color; own.format.mode == img::ColorMode::Grayscale) { // le gris que l'outil y peindrait
                const float gray = img::PaintColor::fromSrgb(own, {(*o.matte)[0], (*o.matte)[1], (*o.matte)[2], 1.f}).native[0];
                o.matte = {gray, gray, gray};
                o.documentMatte = true;
            }
            break;
        }
        case 3: o.matte = rgb(255, 255, 255); break;
        case 4: o.matte = rgb(0, 0, 0); break;
        case 5: o.matte = rgb(128, 128, 128); break;
        case 6: o.matte = rgb(192, 192, 192); break;
        case 7: o.matte = rgb(other->color().red(), other->color().green(), other->color().blue()); break;
        default: break;
        }
        return [o, index = Couleur::tr("Index").toStdString(), background = backgroundName().toStdString()](img::Document& doc) { return img::convertToIndexed(doc, o, index, background); };
    };
    return d.run(Couleur::tr("Couleurs indexées"), prepare, [&](bool done) {
        refused->setText(done ? QString() : Couleur::tr("L'image a plus de 256 couleurs : la palette exacte ne suffit pas."));
        d.ok()->setEnabled(done || static_cast<img::PaletteKind>(palette->currentData().toInt()) != img::PaletteKind::Exact);
    });
}

// ---------------------------------------------------------------- Table des couleurs

std::optional<img::ColorTable> readTable(const QByteArray& b, const QString& suffix)
{
    img::ColorTable t;
    const auto at = [&](qsizetype i) { return static_cast<uint8_t>(b[i]); };
    const auto u16 = [&](qsizetype i) { return (at(i) << 8) | at(i + 1); };
    if (suffix == QLatin1String("act")) {
        if (b.size() != 768 && b.size() != 772) return std::nullopt;
        int n = 256;
        if (b.size() == 772) {
            const int c = u16(768);
            if (c == 0) return img::ColorTable{.colors = {{255, 255, 255}}}; // zéro couleur : une seule entrée, blanche (PhotoCraft #14374)
            if (c <= 256) n = c;
            if (const int k = u16(770); k < n) t.transparent = k;
        }
        for (int i = 0; i < n; ++i) t.colors.push_back({at(i * 3), at(i * 3 + 1), at(i * 3 + 2)});
        return t;
    }
    if (suffix == QLatin1String("aco")) { // nuancier version 1 : ses couleurs RVB seules (PhotoCraft #14372)
        if (b.size() < 4) return std::nullopt;
        const int n = u16(2);
        if (b.size() < 4 + n * 10) return std::nullopt;
        for (int i = 0; i < n && t.colors.size() < 256; ++i) {
            const qsizetype o = 4 + i * 10;
            const int v[3] = {u16(o + 2), u16(o + 4), u16(o + 6)};
            if (u16(o) == 0) t.colors.push_back({static_cast<uint8_t>(v[0] / 257), static_cast<uint8_t>(v[1] / 257), static_cast<uint8_t>(v[2] / 257)});
        }
        return t.colors.empty() ? std::nullopt : std::optional(t);
    }
    if (b.startsWith("RIFF")) { // palette de Windows
        const qsizetype data = b.indexOf("data");
        if (data < 0 || data + 12 > b.size()) return std::nullopt;
        const int n = at(data + 10) | (at(data + 11) << 8);
        for (int i = 0; i < n && i < 256 && data + 12 + i * 4 + 3 < b.size(); ++i) t.colors.push_back({at(data + 12 + i * 4), at(data + 13 + i * 4), at(data + 14 + i * 4)});
        return t.colors.empty() ? std::nullopt : std::optional(t);
    }
    if (b.startsWith("JASC-PAL")) {
        const QList<QByteArray> lines = b.split('\n');
        for (qsizetype i = 3; i < lines.size() && t.colors.size() < 256; ++i) {
            const QList<QByteArray> v = lines[i].simplified().split(' ');
            if (v.size() >= 3) t.colors.push_back({static_cast<uint8_t>(v[0].toUInt()), static_cast<uint8_t>(v[1].toUInt()), static_cast<uint8_t>(v[2].toUInt())});
        }
        return t.colors.empty() ? std::nullopt : std::optional(t);
    }
    return std::nullopt;
}

QByteArray writeAct(const img::ColorTable& t)
{
    QByteArray b(772, '\0');
    for (size_t i = 0; i < t.colors.size() && i < 256; ++i)
        for (size_t k = 0; k < 3; ++k) b[static_cast<qsizetype>(i * 3 + k)] = static_cast<char>(t.colors[i][k]);
    const auto n = static_cast<int>(std::min<size_t>(t.colors.size(), 256)), k = t.transparent >= 0 ? t.transparent : 0xFFFF;
    b[768] = static_cast<char>(n >> 8), b[769] = static_cast<char>(n & 255);
    b[770] = static_cast<char>(k >> 8), b[771] = static_cast<char>(k & 255);
    if (n == 256 && k == 0xFFFF) b.truncate(768); // table pleine et sans transparence : les couleurs seules, comme Photoshop (PhotoCraft #14375)
    return b;
}

namespace {
// Les entrées de la table, 16 par ligne ; un clic change une couleur
class TableGrid : public QWidget {
public:
    static constexpr int kCell = 18;
    TableGrid(img::ColorTable* table, std::function<void()> changed) : table_(table), changed_(std::move(changed))
    {
        setObjectName(QStringLiteral("tableGrid"));
        setFixedSize(16 * kCell + 1, 16 * kCell + 1);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor(36, 36, 36));
        for (int i = 0; i < static_cast<int>(table_->colors.size()); ++i) {
            const auto& c = table_->colors[static_cast<size_t>(i)];
            const QRect r(i % 16 * kCell + 1, i / 16 * kCell + 1, kCell - 1, kCell - 1);
            p.fillRect(r, QColor(c[0], c[1], c[2]));
            if (i == table_->transparent) { // entrée transparente
                p.setPen(Qt::black);
                p.drawLine(r.topLeft(), r.bottomRight());
                p.setPen(Qt::white);
                p.drawLine(r.topRight(), r.bottomLeft());
            }
        }
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        const int i = static_cast<int>(e->position().y()) / kCell * 16 + static_cast<int>(e->position().x()) / kCell;
        if (i < 0 || i >= static_cast<int>(table_->colors.size())) return;
        auto& c = table_->colors[static_cast<size_t>(i)];
        const auto show = [&](const QColor& now) { // PhotoCraft #9886
            c = {static_cast<uint8_t>(now.red()), static_cast<uint8_t>(now.green()), static_cast<uint8_t>(now.blue())};
            update();
            changed_();
        };
        if (const QColor now = ColorPickerDialog::getColor(QColor(c[0], c[1], c[2]), window(), QObject::tr("Sélecteur de couleurs"), show); now.isValid()) show(now);
    }

private:
    img::ColorTable* table_;
    std::function<void()> changed_;
};
} // namespace

bool runColorTable(QWidget* parent, Session* s)
{
    if (!s->doc().color.table) return false;
    ModeDialog d(parent, s, Couleur::tr("Table des couleurs"));
    const img::ColorTable start = *s->doc().color.table;
    img::ColorTable table = start;
    auto* preset = new QComboBox;
    preset->setObjectName(QStringLiteral("table"));
    for (const char* n : {QT_TRANSLATE_NOOP("Couleur", "Personnalisée"), QT_TRANSLATE_NOOP("Couleur", "Corps noir"), QT_TRANSLATE_NOOP("Couleur", "Niveaux de gris"), QT_TRANSLATE_NOOP("Couleur", "Spectre"), QT_TRANSLATE_NOOP("Couleur", "Système (Mac OS)"), QT_TRANSLATE_NOOP("Couleur", "Système (Windows)"), QT_TRANSLATE_NOOP("Couleur", "Web")}) preset->addItem(Couleur::tr(n));
    auto* grid = new TableGrid(&table, [&] {
        const QSignalBlocker quiet(preset);
        preset->setCurrentIndex(0);
        d.changed();
    });
    auto* load = new QPushButton(Couleur::tr("Charger…"));
    auto* save = new QPushButton(Couleur::tr("Enregistrer…"));
    auto* row = new QHBoxLayout;
    row->addWidget(load);
    row->addWidget(save);
    row->addStretch();
    d.form->addRow(Couleur::tr("Table :"), preset);
    d.form->addRow(grid);
    d.form->addRow(row);
    QObject::connect(preset, &QComboBox::currentIndexChanged, &d, [&](int i) {
        table = start;
        if (i > 0) table.colors = img::presetTable(static_cast<img::TablePreset>(i - 1));
        grid->update();
        d.changed();
    });
    QObject::connect(load, &QPushButton::clicked, &d, [&] {
        const QString path = QFileDialog::getOpenFileName(&d, Couleur::tr("Charger la table des couleurs"), QString(), Couleur::tr("Tables des couleurs (*.act *.aco *.pal)"));
        if (path.isEmpty()) return;
        QFile f(path);
        const auto t = f.open(QIODevice::ReadOnly) ? readTable(f.read(1 << 20), QFileInfo(path).suffix().toLower()) : std::nullopt;
        if (!t) {
            QMessageBox::warning(&d, Couleur::tr("Table des couleurs"), Couleur::tr("Ce fichier ne contient pas de table des couleurs lisible."));
            return;
        }
        table = *t;
        const QSignalBlocker quiet(preset);
        preset->setCurrentIndex(0);
        grid->update();
        d.changed();
    });
    QObject::connect(save, &QPushButton::clicked, &d, [&] {
        const QString path = QFileDialog::getSaveFileName(&d, Couleur::tr("Enregistrer la table des couleurs"), QStringLiteral("Table.act"), Couleur::tr("Table des couleurs (*.act)"));
        if (path.isEmpty()) return;
        QFile f(path);
        const QByteArray b = writeAct(table);
        if (!f.open(QIODevice::WriteOnly) || f.write(b) != b.size()) QMessageBox::warning(&d, Couleur::tr("Table des couleurs"), Couleur::tr("Impossible d'enregistrer la table des couleurs."));
    });
    const auto make = [&](img::Document& doc) { return img::setColorTable(doc, table); };
    return d.run(Couleur::tr("Table des couleurs"), make, make);
}

// ---------------------------------------------------------------- Bitmap

bool runBitmap(QWidget* parent, Session* s, const img::Pattern& current)
{
    ModeDialog d(parent, s, Couleur::tr("Bitmap"));
    // La méthode de la dernière boîte, même annulée, et la Sortie du dernier OK, en pixels par pouce (PhotoCraft #28997)
    const QSettings kept;
    const QString methodKey = QStringLiteral("dialogs/bitmapMethod"), outputKey = QStringLiteral("dialogs/bitmapOutput");
    const double ppi = s->doc().resolution;
    auto* output = new QDoubleSpinBox;
    output->setObjectName(QStringLiteral("resolution"));
    output->setDecimals(3);
    auto* unit = new QComboBox;
    unit->addItems({Couleur::tr("pixels/pouce"), Couleur::tr("pixels/cm")});
    const auto scale = [unit] { return unit->currentIndex() ? 2.54 : 1.0; };
    output->setRange(1, 30000);
    output->setValue(kept.value(outputKey, ppi).toDouble());
    auto* outRow = new QHBoxLayout;
    outRow->addWidget(output, 1);
    outRow->addWidget(unit);
    d.form->addRow(Couleur::tr("Entrée :"), new QLabel(Couleur::tr("%1 pixels/pouce").arg(QLocale().toString(ppi, 'g', 6))));
    d.form->addRow(Couleur::tr("Sortie :"), outRow);
    auto* method = new QComboBox;
    method->setObjectName(QStringLiteral("method"));
    for (const char* n : {QT_TRANSLATE_NOOP("Couleur", "Seuil 50 %"), QT_TRANSLATE_NOOP("Couleur", "Simulation par motif"), QT_TRANSLATE_NOOP("Couleur", "Simulation par diffusion"), QT_TRANSLATE_NOOP("Couleur", "Trame de demi-teintes"), QT_TRANSLATE_NOOP("Couleur", "Motif personnalisé")}) method->addItem(Couleur::tr(n));
    method->setCurrentIndex(std::clamp(kept.value(methodKey, 2).toInt(), 0, method->count() - 1));
    d.form->addRow(Couleur::tr("Utiliser :"), method);
    auto* screen = new QGroupBox(Couleur::tr("Trame de demi-teintes"));
    auto* sf = new QFormLayout(screen);
    auto* frequency = new QDoubleSpinBox;
    frequency->setObjectName(QStringLiteral("frequency"));
    frequency->setRange(1, 999);
    frequency->setDecimals(3);
    frequency->setValue(53);
    auto* frequencyUnit = new QComboBox;
    frequencyUnit->addItems({Couleur::tr("lignes/pouce"), Couleur::tr("lignes/cm")});
    auto* angle = new QDoubleSpinBox;
    angle->setObjectName(QStringLiteral("angle"));
    angle->setRange(-180, 180);
    angle->setValue(45);
    angle->setSuffix(QStringLiteral("°"));
    auto* shape = new QComboBox;
    shape->setObjectName(QStringLiteral("shape"));
    for (const char* n : {QT_TRANSLATE_NOOP("Couleur", "Arrondi"), QT_TRANSLATE_NOOP("Couleur", "Losange"), QT_TRANSLATE_NOOP("Couleur", "Ellipse"), QT_TRANSLATE_NOOP("Couleur", "Ligne"), QT_TRANSLATE_NOOP("Couleur", "Carré"), QT_TRANSLATE_NOOP("Couleur", "Croix")}) shape->addItem(Couleur::tr(n));
    auto* fRow = new QHBoxLayout;
    fRow->addWidget(frequency, 1);
    fRow->addWidget(frequencyUnit);
    sf->addRow(Couleur::tr("Fréquence :"), fRow);
    sf->addRow(Couleur::tr("Angle :"), angle);
    sf->addRow(Couleur::tr("Forme :"), shape);
    d.form->addRow(screen);
    auto* patterns = new PatternPicker;
    patterns->setFixedHeight(160);
    patterns->setObjectName(QStringLiteral("bitmapPatterns"));
    // Le motif courant au départ, même s'il a quitté la bibliothèque (PhotoCraft #29013)
    std::optional<img::Pattern> pattern;
    if (current.valid()) pattern = current;
    else if (const auto& g = PatternLibrary::instance().groups(); !g.empty() && !g.front().items.empty()) pattern = g.front().items.front();
    if (pattern) patterns->showPattern(*pattern);
    d.form->addRow(Couleur::tr("Motif personnalisé :"), patterns);
    const auto enable = [&] {
        screen->setVisible(method->currentIndex() == 3);
        patterns->setEnabled(method->currentIndex() == 4); // toujours là, comme dans Photoshop
        d.ok()->setEnabled(method->currentIndex() != 4 || pattern);
        d.adjustSize();
    };
    enable();
    QObject::connect(patterns, &PatternPicker::chosen, &d, [&](const img::Pattern& p) {
        pattern = p;
        enable();
        d.changed();
    });
    QObject::connect(unit, &QComboBox::currentIndexChanged, &d, [&](int i) {
        const QSignalBlocker quiet(output);
        const double v = output->value();
        output->setRange(i ? 1 / 2.54 : 1, i ? 30000 / 2.54 : 30000);
        output->setValue(i ? v / 2.54 : v * 2.54);
    });
    QObject::connect(frequencyUnit, &QComboBox::currentIndexChanged, &d, [&](int i) {
        const QSignalBlocker quiet(frequency);
        const double v = frequency->value();
        frequency->setRange(i ? 1 / 2.54 : 1, i ? 999 / 2.54 : 999);
        frequency->setValue(i ? v / 2.54 : v * 2.54);
    });
    QObject::connect(method, &QComboBox::currentIndexChanged, &d, enable);
    for (QComboBox* b : {method, shape}) watch(d, b, &QComboBox::currentIndexChanged);
    for (QDoubleSpinBox* b : {output, frequency, angle}) watch(d, b, &QDoubleSpinBox::valueChanged);
    const uint32_t seed = filterSeed(); // le même pour l'aperçu et OK, neuf à la conversion suivante (PhotoCraft #31666)
    // L'aperçu garde la taille du document : seul OK rééchantillonne
    const auto make = [&](img::Document& doc, bool resample) {
        const double out = std::abs(output->value() * scale() - ppi) < 1e-3 ? ppi : output->value() * scale();
        if (resample && out != ppi) {
            const auto side = [&](int v) { return std::max(1, static_cast<int>(std::lround(v * out / ppi))); };
            img::resizeDocument(doc, side(doc.width()), side(doc.height()), img::Resample::Nearest); // au plus proche (PhotoCraft #28980)
            doc.resolution = out;
        }
        img::BitmapScreen b;
        b.method = static_cast<img::BitmapMethod>(method->currentIndex());
        b.grain = true;
        b.seed = seed;
        b.cell = static_cast<float>(std::max((resample ? out : ppi) / (frequency->value() * (frequencyUnit->currentIndex() ? 2.54 : 1)), 2.0));
        b.angle = static_cast<float>(angle->value());
        b.shape = static_cast<img::HalftoneShape>(shape->currentIndex());
        if (b.method == img::BitmapMethod::CustomPattern) {
            if (!pattern) return false;
            std::vector<float> light;
            for (int y = 0; y < pattern->height; ++y)
                for (int x = 0; x < pattern->width; ++x) {
                    const uint8_t* p = &pattern->rgba[static_cast<size_t>(y * pattern->width + x) * 4]; // prémultiplié : posé sur du blanc
                    light.push_back(img::rgbToGray({static_cast<float>(p[0]) / 255.f, static_cast<float>(p[1]) / 255.f, static_cast<float>(p[2]) / 255.f}) + 1.f - static_cast<float>(p[3]) / 255.f);
                }
            b.thresholds = img::patternThresholds(light);
            b.pw = pattern->width, b.ph = pattern->height;
        }
        img::convertToBitmap(doc, b, backgroundName().toStdString());
        return true;
    };
    const bool done = d.run(Couleur::tr("Bitmap"), [&](img::Document& doc) { return make(doc, false); }, [&](img::Document& doc) { return make(doc, true); });
    if (!d.property("recordedValues").toBool()) { // l'étape d'une action n'est pas un choix fait au menu
        QSettings st;
        st.setValue(methodKey, method->currentIndex());
        if (d.result() == QDialog::Accepted) st.setValue(outputKey, output->value() * scale());
    }
    return done;
}

// ---------------------------------------------------------------- Bichromie

namespace {
// Courbe d'une encre, comme dans Photoshop : la densité imprimée à 0, 10 … 100 % ; une case vide suit ses voisines
bool askInkCurve(QWidget* parent, img::DuotoneInk& ink)
{
    QDialog d(parent);
    d.setWindowTitle(Couleur::tr("Courbe de bichromie"));
    auto* outer = new QVBoxLayout(&d);
    auto* grid = new QGridLayout;
    outer->addLayout(grid);
    std::vector<QSpinBox*> at;
    for (int i = 0; i <= 10; ++i) {
        auto* b = new QSpinBox;
        b->setRange(-1, 100);
        b->setSpecialValueText(QStringLiteral(" "));
        b->setValue(-1);
        for (const auto& p : ink.curve)
            if (std::abs(p[0] * 10 - static_cast<float>(i)) < 0.05f) b->setValue(static_cast<int>(std::lround(p[1] * 100)));
        if ((i == 0 || i == 10) && b->value() < 0) b->setValue(static_cast<int>(std::lround(ink.density(static_cast<float>(i) / 10.f) * 100)));
        if (i == 0 || i == 10) b->setMinimum(0), b->setSpecialValueText({});
        b->setObjectName(QStringLiteral("curve%1").arg(i * 10));
        grid->addWidget(new QLabel(QStringLiteral("%1 % :").arg(i * 10)), i % 6, i / 6 * 2);
        grid->addWidget(b, i % 6, i / 6 * 2 + 1);
        at.push_back(b);
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    outer->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return false;
    ink.curve.clear();
    for (int i = 0; i <= 10; ++i)
        if (const int v = at[static_cast<size_t>(i)]->value(); v >= 0) ink.curve.push_back({static_cast<float>(i) / 10.f, static_cast<float>(v) / 100.f});
    return true;
}
} // namespace

bool runDuotone(QWidget* parent, Session* s)
{
    ModeDialog d(parent, s, Couleur::tr("Options de bichromie"));
    std::vector<img::DuotoneInk> inks = img::defaultInks(4);
    const char* const names[] = {QT_TRANSLATE_NOOP("Couleur", "Noir"), QT_TRANSLATE_NOOP("Couleur", "Brun chaud"), QT_TRANSLATE_NOOP("Couleur", "Or"), QT_TRANSLATE_NOOP("Couleur", "Bleu ardoise")};
    for (size_t i = 0; i < 4; ++i) inks[i].name = Couleur::tr(names[i]).toStdString();
    int count = 2;
    if (const auto& now = s->doc().color.duotone; now && s->doc().color.format.mode == ColorMode::Duotone && !now->inks.empty()) { // ses encres
        count = static_cast<int>(std::min<size_t>(4, now->inks.size()));
        for (int i = 0; i < count; ++i) inks[static_cast<size_t>(i)] = now->inks[static_cast<size_t>(i)];
    }
    auto* type = new QComboBox;
    type->setObjectName(QStringLiteral("type"));
    for (const char* n : {QT_TRANSLATE_NOOP("Couleur", "Monochrome"), QT_TRANSLATE_NOOP("Couleur", "Deux tons"), QT_TRANSLATE_NOOP("Couleur", "Trois tons"), QT_TRANSLATE_NOOP("Couleur", "Quatre tons")}) type->addItem(Couleur::tr(n));
    type->setCurrentIndex(count - 1);
    d.form->addRow(Couleur::tr("Type :"), type);
    std::vector<std::vector<QWidget*>> rows;
    for (size_t i = 0; i < 4; ++i) {
        const QColor c = QColor::fromRgbF(inks[i].color[0], inks[i].color[1], inks[i].color[2]);
        auto* color = new ColorSwatch(c, {});
        auto* name = new QLineEdit(QString::fromStdString(inks[i].name));
        auto* curve = new QPushButton(Couleur::tr("Courbe…"));
        auto* label = new QLabel(Couleur::tr("Encre %1 :").arg(i + 1));
        auto* box = new QWidget;
        auto* row = new QHBoxLayout(box);
        row->setContentsMargins(0, 0, 0, 0);
        row->addWidget(curve);
        row->addWidget(color);
        row->addWidget(name, 1);
        d.form->addRow(label, box);
        rows.push_back({label, box});
        QObject::connect(color, &QPushButton::clicked, &d, [&, i, color] {
            const QColor n = color->color();
            inks[i].color = {static_cast<float>(n.redF()), static_cast<float>(n.greenF()), static_cast<float>(n.blueF())};
            d.changed();
        });
        QObject::connect(name, &QLineEdit::textEdited, &d, [&, i](const QString& t) { inks[i].name = t.toStdString(); });
        QObject::connect(curve, &QPushButton::clicked, &d, [&, i] {
            if (askInkCurve(&d, inks[i])) d.changed();
        });
    }
    const auto enable = [&] {
        for (size_t i = 0; i < 4; ++i)
            for (QWidget* w : rows[i]) w->setEnabled(static_cast<int>(i) <= type->currentIndex());
    };
    enable();
    QObject::connect(type, &QComboBox::currentIndexChanged, &d, enable);
    watch(d, type, &QComboBox::currentIndexChanged);
    const auto make = [&](img::Document& doc) { return img::setDuotone(doc, {inks.begin(), inks.begin() + type->currentIndex() + 1}); };
    // Changer les encres d'un document déjà en bichromie : l'étape prend le nom de la boîte (PhotoCraft #29021)
    return d.run(s->doc().color.format.mode == ColorMode::Duotone ? Couleur::tr("Options de bichromie") : Couleur::tr("Bichromie"), make, make);
}

// ---------------------------------------------------------------- Attribuer un profil, Convertir en profil

bool runAssignProfile(QWidget* parent, Session* s)
{
    if (layered(s->doc()) && !QSettings().value(QStringLiteral("color/skipAssignLayers")).toBool()) {
        QMessageBox box(QMessageBox::Warning, Couleur::tr("Imagine"), Couleur::tr("Donner un autre profil au document peut changer l'aspect de ses calques. Attribuer un profil quand même ?"),
                        QMessageBox::Ok | QMessageBox::Cancel, parent);
        auto* skip = new QCheckBox(Couleur::tr("Ne plus afficher"));
        box.setCheckBox(skip);
        if (box.exec() != QMessageBox::Ok) return false;
        if (skip->isChecked()) QSettings().setValue(QStringLiteral("color/skipAssignLayers"), true);
    }
    ModeDialog d(parent, s, Couleur::tr("Attribuer un profil"));
    const img::DocumentColor& c = s->doc().color;
    const IccSpace space = img::spaceOf(c.format.mode);
    const bool deep = c.format.sample == img::SampleType::F32;
    auto* none = new QRadioButton(Couleur::tr("Ne pas gérer les couleurs de ce document"));
    none->setObjectName(QStringLiteral("none"));
    none->setEnabled(!deep); // sur 32 bits, les valeurs n'ont de sens que dans un profil
    img::IccProfilePtr working = img::workingProfile(c.format.mode);
    auto* workspace = new QRadioButton(Couleur::tr("Espace de travail : %1").arg(QString::fromStdString(working->description())));
    workspace->setObjectName(QStringLiteral("working"));
    auto* named = new QRadioButton(Couleur::tr("Profil :"));
    named->setObjectName(QStringLiteral("named"));
    auto* profile = new QComboBox;
    profile->setObjectName(QStringLiteral("profile"));
    addProfiles(profile, builtinsOf(space), [space](const InstalledProfile& p) { return p.space == space; });
    const img::IccProfilePtr own = img::embeddedProfile(c);
    if (own && profile->findText(QString::fromStdString(own->description())) < 0) profile->insertItem(0, QString::fromStdString(own->description()), QString());
    if (own) profile->setCurrentIndex(std::max(0, profile->findText(QString::fromStdString(own->description()))));
    (own ? (own == working ? workspace : named) : deep ? workspace : none)->setChecked(true);
    auto* row = new QHBoxLayout;
    row->addWidget(named);
    row->addWidget(profile, 1);
    d.form->addRow(none);
    d.form->addRow(workspace);
    d.form->addRow(row);
    profile->setEnabled(named->isChecked());
    QObject::connect(named, &QRadioButton::toggled, profile, &QWidget::setEnabled);
    for (QRadioButton* b : {none, workspace, named}) watch(d, b, &QRadioButton::toggled);
    watch(d, profile, &QComboBox::currentIndexChanged);
    const auto make = [&](img::Document& doc) {
        if (none->isChecked()) return doc.color.profile && img::assignProfile(doc, nullptr);
        const std::string spec = specOf(profile);
        const img::IccProfilePtr p = workspace->isChecked() ? working : spec.empty() ? own : img::resolveProfile(spec);
        return p && p != doc.color.profile && img::assignProfile(doc, p);
    };
    return d.run(Couleur::tr("Attribuer un profil"), make, [&](img::Document& doc) {
        if (workspace->isChecked()) {
            awaitWorking(doc.color.format.mode);
            working = img::workingProfile(doc.color.format.mode);
        }
        return make(doc);
    });
}

bool runConvertProfile(QWidget* parent, Session* s)
{
    ModeDialog d(parent, s, Couleur::tr("Convertir en profil"));
    const img::Document& start = d.original();
    const img::ColorSettings& set = img::colorSettings();
    auto* profile = new QComboBox;
    profile->setObjectName(QStringLiteral("profile"));
    const std::pair<const char*, const std::string*> working[] = {{QT_TRANSLATE_NOOP("Couleur", "RVB de travail : %1"), &set.rgb}, {QT_TRANSLATE_NOOP("Couleur", "CMJN de travail : %1"), &set.cmyk}, {QT_TRANSLATE_NOOP("Couleur", "Gris de travail : %1"), &set.gray}};
    for (const auto& [text, spec] : working) profile->addItem(Couleur::tr(text).arg(profileLabel(QString::fromStdString(*spec))), QString::fromStdString(*spec));
    profile->insertSeparator(profile->count());
    addProfiles(profile, img::IccProfile::builtinIds(), [](const InstalledProfile&) { return true; });
    const IccSpace space = img::spaceOf(start.color.format.mode);
    profile->setCurrentIndex(space == IccSpace::Cmyk ? 1 : space == IccSpace::Gray ? 2 : 0);
    auto* intent = intentBox(set.intent);
    auto* bpc = check(Couleur::tr("Utiliser la compensation du point noir"), "blackPoint", set.blackPoint);
    const bool eight = start.color.format.sample == img::SampleType::U8 && start.color.format.mode != ColorMode::Indexed;
    auto* dither = check(Couleur::tr("Utiliser la simulation"), "dither", eight && set.dither);
    dither->setEnabled(eight);
    auto* flatten = check(Couleur::tr("Aplatir l'image pour conserver l'aspect"), "flatten", false);
    flatten->setEnabled(layered(start));
    d.form->addRow(Couleur::tr("Espace source :"), new QLabel(QString::fromStdString(img::documentProfile(start.color)->description())));
    d.form->addRow(Couleur::tr("Espace de destination :"), profile);
    d.form->addRow(Couleur::tr("Mode :"), intent);
    d.form->addRow(QString(), bpc);
    d.form->addRow(QString(), dither);
    d.form->addRow(QString(), flatten);
    for (QComboBox* b : {profile, intent}) watch(d, b, &QComboBox::currentIndexChanged);
    for (QCheckBox* b : {bpc, dither, flatten}) watch(d, b, &QCheckBox::toggled);
    const auto convert = [&](bool flat, bool discard, bool freeze) -> Session::WholeWork {
        return [p = img::resolveProfile(specOf(profile)), name = backgroundName().toStdString(), flat, discard, freeze,
                o = img::ConvertOptions{intentOf(intent), bpc->isChecked(), dither->isChecked()}](img::Document& doc) {
            if (!p) return false;
            if (flat) img::flattenNative(doc, name);
            if (discard) img::discardColorAdjustments(doc);
            const bool frozen = !flat && freeze && img::rasterizeSmartObjects(doc);
            // Le document est déjà dans ce profil, aux mêmes couleurs : rien à convertir. Aplati ou pixellisé, il prend quand même
            // le profil demandé (PhotoCraft #14261)
            if (const img::IccProfilePtr own = img::embeddedProfile(doc.color); own && doc.color.format.mode != ColorMode::Indexed && img::sameColors(own, p)) {
                if (!flat && !discard && !frozen) return false;
                doc.color.setProfile(p);
                return true;
            }
            return img::convertToProfile(doc, p, o);
        };
    };
    const auto preview = [&] { return convert(flatten->isChecked(), false, false); };
    const auto apply = [&]() -> Session::WholeWork {
        const img::Document& doc = start;
        bool flat = flatten->isChecked(), discard = false;
        awaitUntagged(doc.color);
        // Les trois premières lignes sont les profils de travail, lus maintenant
        if (const int row = profile->currentIndex(); row >= 0 && row < 3) {
            constexpr ColorMode modes[] = {ColorMode::Rgb, ColorMode::Cmyk, ColorMode::Grayscale};
            awaitWorking(modes[row]);
            profile->setItemData(row, QString::fromStdString(*working[row].second));
        }
        const img::IccProfilePtr p = img::resolveProfile(specOf(profile));
        // Un profil CMJN demande une couche de plus qu'un RVB (PhotoCraft #29077)
        if (p && p->space() == IccSpace::Cmyk && doc.color.format.mode != ColorMode::Cmyk && !s->admitMode(ColorMode::Cmyk)) return {};
        if (p && p->space() == IccSpace::Gray && !flat && doc.color.format == img::PixelFormat{} && img::hasColorAdjustments(doc)) {
            QMessageBox box(QMessageBox::Warning, Couleur::tr("Imagine"), Couleur::tr("Le changement de mode va supprimer un calque de réglage. Changer de mode quand même ?"), QMessageBox::Ok | QMessageBox::Cancel, parent);
            const QAbstractButton* all = box.addButton(Couleur::tr("Aplatir"), QMessageBox::ActionRole);
            const int answer = box.exec();
            if (box.clickedButton() == all) flat = true;
            else if (answer == QMessageBox::Ok) discard = true;
            else return {};
        }
        // Sans aplatir, un objet dynamique visible au premier niveau fait demander s'il faut le pixelliser (PhotoCraft #14265)
        bool freeze = false, smart = false;
        for (int i = 0; i < doc.layerCount(); ++i) smart = smart || (doc.layer(i).smart && doc.layer(i).visible && doc.parentOf(i) < 0);
        if (p && !flat && smart) {
            QMessageBox box(QMessageBox::Warning, Couleur::tr("Convertir en profil"),
                            p->space() != img::spaceOf(doc.color.format.mode)
                                ? Couleur::tr("Le passage à un autre mode de couleur peut changer l'aspect des objets dynamiques. Les pixelliser d'abord ?")
                                : Couleur::tr("La conversion vers un autre profil peut changer l'aspect des objets dynamiques. Les pixelliser d'abord ?"),
                            QMessageBox::Cancel, parent);
            box.setObjectName(QStringLiteral("convertSmartPrompt"));
            QPushButton* yes = box.addButton(Couleur::tr("Pixelliser"), QMessageBox::AcceptRole);
            QPushButton* no = box.addButton(Couleur::tr("Ne pas pixelliser"), QMessageBox::DestructiveRole);
            yes->setObjectName(QStringLiteral("rasterize"));
            no->setObjectName(QStringLiteral("dontRasterize"));
            box.setDefaultButton(yes);
            box.exec();
            if (box.clickedButton() != yes && box.clickedButton() != no) return {};
            freeze = box.clickedButton() == yes;
        }
        return convert(flat, discard, freeze);
    };
    const auto mark = [s, from = start.color](bool on) { s->setConverting(on ? std::optional(from) : std::nullopt); };
    QObject::connect(d.previewBox(), &QCheckBox::toggled, s, mark);
    QObject::connect(&d, &QDialog::finished, s, [mark] { mark(false); });
    mark(d.previewBox()->isChecked());
    return d.run(Couleur::tr("Convertir en profil"), preview, {}, apply);
}

// ---------------------------------------------------------------- Couleurs…

std::optional<img::ColorSettings> askColorSettings(QWidget* parent)
{
    QDialog d(parent);
    d.setWindowTitle(Couleur::tr("Couleurs"));
    auto* outer = new QVBoxLayout(&d);
    img::ColorSettings now = img::colorSettings();
    auto* preset = new QComboBox;
    preset->setObjectName(QStringLiteral("preset"));
    preset->addItem(Couleur::tr("Personnalisé"), QStringLiteral("Custom"));
    // Quatre groupes, les jeux nommés sous un intitulé qui ne se choisit pas (PhotoCraft #14229)
    preset->insertSeparator(preset->count());
    preset->addItem(Couleur::tr("Autre"));
    if (auto* rows = qobject_cast<QStandardItemModel*>(preset->model())) rows->item(preset->count() - 1)->setEnabled(false);
    const std::pair<const char*, const char*> french[] = {
        {"North America General Purpose 2", QT_TRANSLATE_NOOP("Couleur", "Amérique du Nord - Usage général 2")}, {"North America Prepress 2", QT_TRANSLATE_NOOP("Couleur", "Amérique du Nord - Prépresse 2")}, {"North America Web/Internet", QT_TRANSLATE_NOOP("Couleur", "Amérique du Nord - Web/Internet")},
        {"North America Newspaper", QT_TRANSLATE_NOOP("Couleur", "Amérique du Nord - Journaux")}, {"Europe General Purpose 3", QT_TRANSLATE_NOOP("Couleur", "Europe - Usage général 3")}, {"Europe Prepress 3", QT_TRANSLATE_NOOP("Couleur", "Europe - Prépresse 3")}, {"Europe Web/Internet 2", QT_TRANSLATE_NOOP("Couleur", "Europe - Web/Internet 2")},
        {"Japan General Purpose 2", QT_TRANSLATE_NOOP("Couleur", "Japon - Usage général 2")}, {"Japan Prepress 2", QT_TRANSLATE_NOOP("Couleur", "Japon - Prépresse 2")}, {"Japan Web/Internet", QT_TRANSLATE_NOOP("Couleur", "Japon - Web/Internet")}, {"Monitor Color", QT_TRANSLATE_NOOP("Couleur", "Couleurs du moniteur")},
        {"Japan Color for Newspaper", QT_TRANSLATE_NOOP("Couleur", "Japon - Couleurs pour journaux")}, {"Japan Magazine Advertisement Color", QT_TRANSLATE_NOOP("Couleur", "Japon - Couleurs pour publicité de magazine")}};
    for (const std::string& n : img::colorPresets()) {
        if (n == "Europe General Purpose 3" || n == "Japan Color for Newspaper") preset->insertSeparator(preset->count());
        QString text = QString::fromStdString(n);
        for (const auto& [en, fr] : french)
            if (n == en) text = Couleur::tr(fr);
        preset->addItem(text, QString::fromStdString(n));
    }
    auto* top = new QFormLayout;
    top->addRow(Couleur::tr("Réglages :"), preset);
    outer->addLayout(top);
    auto* columns = new QHBoxLayout;
    outer->addLayout(columns);
    auto* left = new QVBoxLayout;
    auto* right = new QVBoxLayout;
    columns->addLayout(left);
    columns->addLayout(right);
    const auto group = [](QVBoxLayout* to, const QString& title) {
        auto* g = new QGroupBox(title);
        auto* f = new QFormLayout(g);
        to->addWidget(g);
        return f;
    };
    const auto profiles = [](const char* name, const std::vector<std::string>& ids, IccSpace space) {
        auto* b = new QComboBox;
        b->setObjectName(QLatin1String(name));
        addProfiles(b, ids, [space](const InstalledProfile& p) { return p.space == space; });
        return b;
    };
    QFormLayout* f = group(left, Couleur::tr("Espaces de travail"));
    QComboBox* rgb = profiles("workingRgb", {"srgb", "display-p3", "adobe-rgb-compat", "prophoto-compat", "linear-srgb", "rec2020"}, IccSpace::Rgb);
    QComboBox* cmyk = profiles("workingCmyk", {"coated-cmyk", "coated-fogra39"}, IccSpace::Cmyk);
    QComboBox* gray = profiles("workingGray", {"dot-gain-20-compat", "sgray", "gray-gamma-2.2"}, IccSpace::Gray);
    auto* spot = new QDoubleSpinBox;
    spot->setObjectName(QStringLiteral("spotDotGain"));
    spot->setRange(0, 49);
    spot->setDecimals(0);
    spot->setSuffix(QStringLiteral(" %"));
    const auto inSpace = [](IccSpace space) { return [space](const InstalledProfile& p) { return p.space == space; }; };
    f->addRow(Couleur::tr("RVB :"), withLoad(rgb, inSpace(IccSpace::Rgb)));
    f->addRow(Couleur::tr("CMJN :"), withLoad(cmyk, inSpace(IccSpace::Cmyk)));
    f->addRow(Couleur::tr("Gris :"), withLoad(gray, inSpace(IccSpace::Gray)));
    f->addRow(Couleur::tr("Ton direct (engraissement) :"), spot);
    f = group(right, Couleur::tr("Règles de gestion des couleurs"));
    const auto policies = [](const char* name, const char* convert) {
        auto* b = new QComboBox;
        b->setObjectName(QLatin1String(name));
        b->addItem(Couleur::tr("Désactivé"), static_cast<int>(img::ColorPolicy::Off));
        b->addItem(Couleur::tr("Conserver les profils incorporés"), static_cast<int>(img::ColorPolicy::Preserve));
        b->addItem(Couleur::tr(convert), static_cast<int>(img::ColorPolicy::Convert));
        return b;
    };
    QComboBox* pRgb = policies("policyRgb", QT_TRANSLATE_NOOP("Couleur", "Convertir en RVB de travail"));
    QComboBox* pCmyk = policies("policyCmyk", QT_TRANSLATE_NOOP("Couleur", "Convertir en CMJN de travail"));
    QComboBox* pGray = policies("policyGray", QT_TRANSLATE_NOOP("Couleur", "Convertir en gris de travail"));
    f->addRow(Couleur::tr("RVB :"), pRgb);
    f->addRow(Couleur::tr("CMJN :"), pCmyk);
    f->addRow(Couleur::tr("Gris :"), pGray);
    QCheckBox* mismatch = check(Couleur::tr("Demander à l'ouverture"), "askMismatch", true);
    QCheckBox* paste = check(Couleur::tr("Demander lors du collage"), "askPaste", true);
    QCheckBox* missing = check(Couleur::tr("Demander à l'ouverture"), "askMissing", false);
    f->addRow(Couleur::tr("Non-concordances des profils :"), mismatch);
    f->addRow(QString(), paste);
    f->addRow(Couleur::tr("Profils manquants :"), missing);
    f = group(left, Couleur::tr("Options de conversion"));
    QComboBox* intent = intentBox(now.intent);
    QCheckBox* bpc = check(Couleur::tr("Utiliser la compensation du point noir"), "blackPoint", true);
    QCheckBox* dither = check(Couleur::tr("Utiliser la simulation (images 8 bits/couche)"), "dither", true);
    f->addRow(Couleur::tr("Mode :"), intent);
    f->addRow(bpc);
    f->addRow(dither);
    f = group(right, Couleur::tr("Commandes avancées"));
    QComboBox* monitor = profiles("monitor", {}, IccSpace::Rgb);
    monitor->clear();
    monitor->addItem(Couleur::tr("Automatique"), QStringLiteral("auto"));
    addProfiles(monitor, {"srgb", "display-p3", "adobe-rgb-compat", "prophoto-compat", "rec2020"}, [](const InstalledProfile& p) { return p.space == IccSpace::Rgb; });
    QCheckBox* gammaOn = check(Couleur::tr("Fondre le texte avec un gamma :"), "textGammaOn", true);
    auto* gamma = new QDoubleSpinBox;
    gamma->setObjectName(QStringLiteral("textGamma"));
    gamma->setRange(1, img::kMaxTextGamma);
    gamma->setDecimals(2);
    gamma->setSingleStep(0.01);
    QCheckBox* fadeOn = check(Couleur::tr("Désaturer les couleurs du moniteur de :"), "desaturateOn", false);
    auto* fade = new QSpinBox;
    fade->setObjectName(QStringLiteral("desaturate"));
    fade->setRange(0, 100);
    fade->setSuffix(QStringLiteral(" %"));
    f->addRow(fadeOn, fade);
    f->addRow(gammaOn, gamma);
    f->addRow(Couleur::tr("Profil du moniteur :"), withLoad(monitor, inSpace(IccSpace::Rgb)));
    // Ce que vaut « Automatique » (PhotoCraft #569)
    auto* screen = new QLabel(Couleur::tr("Profil de l'écran : %1").arg(img::screenProfile() ? monitorprofile::name() : QStringLiteral("sRGB")));
    screen->setObjectName(QStringLiteral("screenProfile"));
    f->addRow(QString(), screen);
    bool quiet = false;
    const auto show = [&] {
        quiet = true;
        // Les trois règles désactivées : ni collage ni profil manquant à demander, les cases gardent leur valeur (PhotoCraft #14245)
        const bool managed = now.policyRgb != img::ColorPolicy::Off || now.policyCmyk != img::ColorPolicy::Off || now.policyGray != img::ColorPolicy::Off;
        paste->setEnabled(managed), missing->setEnabled(managed);
        selectSpec(rgb, now.rgb), selectSpec(cmyk, now.cmyk), selectSpec(gray, now.gray), selectSpec(monitor, now.monitor);
        spot->setValue(now.spotDotGain);
        pRgb->setCurrentIndex(pRgb->findData(static_cast<int>(now.policyRgb)));
        pCmyk->setCurrentIndex(pCmyk->findData(static_cast<int>(now.policyCmyk)));
        pGray->setCurrentIndex(pGray->findData(static_cast<int>(now.policyGray)));
        mismatch->setChecked(now.askMismatch), paste->setChecked(now.askPaste), missing->setChecked(now.askMissing);
        intent->setCurrentIndex(intent->findData(static_cast<int>(now.intent)));
        bpc->setChecked(now.blackPoint), dither->setChecked(now.dither);
        gammaOn->setChecked(now.textGammaOn), gamma->setValue(now.textGamma);
        fadeOn->setChecked(now.desaturateOn), fade->setValue(now.desaturate);
        preset->setCurrentIndex(preset->findData(QString::fromStdString(img::colorPresetOf(now))));
        quiet = false;
    };
    const auto read = [&] {
        if (quiet) return;
        now.rgb = specOf(rgb), now.cmyk = specOf(cmyk), now.gray = specOf(gray), now.monitor = specOf(monitor);
        now.spotDotGain = static_cast<float>(spot->value());
        now.policyRgb = static_cast<img::ColorPolicy>(pRgb->currentData().toInt());
        now.policyCmyk = static_cast<img::ColorPolicy>(pCmyk->currentData().toInt());
        now.policyGray = static_cast<img::ColorPolicy>(pGray->currentData().toInt());
        now.askMismatch = mismatch->isChecked(), now.askPaste = paste->isChecked(), now.askMissing = missing->isChecked();
        now.intent = intentOf(intent);
        now.blackPoint = bpc->isChecked(), now.dither = dither->isChecked();
        now.textGammaOn = gammaOn->isChecked(), now.textGamma = static_cast<float>(gamma->value());
        now.desaturateOn = fadeOn->isChecked(), now.desaturate = fade->value();
        show();
    };
    show();
    QObject::connect(preset, &QComboBox::currentIndexChanged, &d, [&] {
        if (quiet) return;
        now = img::colorPreset(now, preset->currentData().toString().toStdString());
        show();
    });
    for (QComboBox* b : {rgb, cmyk, gray, pRgb, pCmyk, pGray, intent, monitor}) QObject::connect(b, &QComboBox::currentIndexChanged, &d, read);
    for (QCheckBox* b : {mismatch, paste, missing, bpc, dither, gammaOn, fadeOn}) QObject::connect(b, &QCheckBox::toggled, &d, read);
    QObject::connect(spot, &QDoubleSpinBox::valueChanged, &d, read);
    // Le champ reste modifiable, case décochée ; une valeur saisie coche la case
    QObject::connect(gamma, &QDoubleSpinBox::valueChanged, &d, [&, gammaOn] {
        if (quiet) return;
        {
            const QSignalBlocker block(gammaOn);
            gammaOn->setChecked(true);
        }
        read();
    });
    QObject::connect(fade, &QSpinBox::valueChanged, &d, [&, fadeOn] {
        if (quiet) return;
        {
            const QSignalBlocker block(fadeOn);
            fadeOn->setChecked(true);
        }
        read();
    });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QPushButton* reset = buttons->addButton(Couleur::tr("Réinitialiser"), QDialogButtonBox::ResetRole);
    QObject::connect(reset, &QPushButton::clicked, &d, [&] {
        now = {};
        show();
    });
    outer->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    fade->setFocus(); // le champ actif à l'ouverture (PhotoCraft #14244)
    fade->selectAll();
    if (d.exec() != QDialog::Accepted) return std::nullopt;
    return now;
}

// ---------------------------------------------------------------- épreuve, aperçu 32 bits, mode conditionnel

std::optional<img::ProofSetup> askProofSetup(QWidget* parent, const img::ProofSetup& now)
{
    QDialog d(parent);
    d.setWindowTitle(Couleur::tr("Personnaliser le format d'épreuve"));
    auto* f = new QFormLayout(&d);
    auto* profile = new QComboBox;
    profile->setObjectName(QStringLiteral("profile"));
    const QString cmyk = QString::fromStdString(img::colorSettings().cmyk);
    profile->addItem(Couleur::tr("CMJN de travail : %1").arg(profileLabel(cmyk)), QString());
    profile->insertSeparator(1);
    addProfiles(profile, img::IccProfile::builtinIds(), [](const InstalledProfile&) { return true; });
    if (!now.profile.empty()) selectSpec(profile, now.profile);
    QComboBox* intent = intentBox(now.intent);
    QCheckBox* bpc = check(Couleur::tr("Compensation du point noir"), "blackPoint", now.blackPoint);
    QCheckBox* paper = check(Couleur::tr("Simuler la couleur du papier"), "paper", now.paper);
    // Sans objet en colorimétrie absolue : grisée et décochée, son choix revient avec un autre mode de rendu (PhotoCraft #27942)
    auto follow = [intent, bpc, wanted = now.blackPoint]() mutable {
        const bool absolute = intentOf(intent) == RenderingIntent::AbsoluteColorimetric;
        if (absolute && bpc->isEnabled()) wanted = bpc->isChecked();
        if (absolute == bpc->isEnabled()) {
            bpc->setEnabled(!absolute);
            bpc->setChecked(!absolute && wanted);
        }
    };
    follow();
    QObject::connect(intent, &QComboBox::currentIndexChanged, &d, follow);
    f->addRow(Couleur::tr("Périphérique à simuler :"), withLoad(profile, [](const InstalledProfile&) { return true; }));
    f->addRow(Couleur::tr("Mode de rendu :"), intent);
    f->addRow(QString(), bpc);
    f->addRow(QString(), paper);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    f->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return std::nullopt;
    return img::ProofSetup{img::ProofKind::Custom, specOf(profile), intentOf(intent), bpc->isChecked(), paper->isChecked()};
}

std::optional<img::HdrPreview> askHdrPreview(QWidget* parent, const img::HdrPreview& now)
{
    QDialog d(parent);
    d.setWindowTitle(Couleur::tr("Options d'aperçu 32 bits"));
    auto* f = new QFormLayout(&d);
    auto* method = new QComboBox;
    method->setObjectName(QStringLiteral("method"));
    method->addItems({Couleur::tr("Exposition et gamma"), Couleur::tr("Compression des hautes lumières")});
    method->setCurrentIndex(now.highlights ? 1 : 0);
    auto* exposure = new QDoubleSpinBox;
    exposure->setObjectName(QStringLiteral("exposure"));
    exposure->setRange(-20, 20);
    exposure->setSingleStep(0.1);
    exposure->setValue(now.exposure);
    auto* gamma = new QDoubleSpinBox;
    gamma->setObjectName(QStringLiteral("gamma"));
    gamma->setRange(0.1, 9.99);
    gamma->setSingleStep(0.05);
    gamma->setValue(now.gamma);
    f->addRow(Couleur::tr("Méthode :"), method);
    f->addRow(Couleur::tr("Exposition :"), exposure);
    f->addRow(Couleur::tr("Gamma :"), gamma);
    const auto enable = [&] {
        for (QWidget* w : {exposure, gamma}) w->setEnabled(method->currentIndex() == 0);
    };
    enable();
    QObject::connect(method, &QComboBox::currentIndexChanged, &d, enable);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    f->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return std::nullopt;
    return img::HdrPreview{method->currentIndex() == 1, static_cast<float>(exposure->value()), static_cast<float>(gamma->value())};
}

namespace {
constexpr ColorMode kSourceModes[] = {ColorMode::Bitmap, ColorMode::Grayscale, ColorMode::Duotone, ColorMode::Indexed, ColorMode::Rgb, ColorMode::Cmyk, ColorMode::Lab, ColorMode::Multichannel};
constexpr ColorMode kTargetModes[] = {ColorMode::Grayscale, ColorMode::Rgb, ColorMode::Cmyk, ColorMode::Lab};
const auto kConditionalFrom = QStringLiteral("dialogs/conditionalModeFrom"), kConditionalTo = QStringLiteral("dialogs/conditionalModeTo");
} // namespace

// Les sources et la cible du dernier passage qui a converti un document ; sans lui, RVB vers Niveaux de gris, quel que soit le mode
// du document (PhotoCraft #13680)
ConditionalMode keptConditionalMode()
{
    const QSettings st;
    ConditionalMode m{{ColorMode::Rgb}, ColorMode::Grayscale};
    bool known = false;
    const int mask = st.value(kConditionalFrom).toInt(&known), to = st.value(kConditionalTo, -1).toInt();
    const auto target = std::ranges::find(kTargetModes, to, [](ColorMode c) { return static_cast<int>(c); });
    if (!known || target == std::end(kTargetModes)) return m;
    m = {{}, *target};
    for (size_t i = 0; i < std::size(kSourceModes); ++i)
        if (mask >> i & 1) m.sources.push_back(kSourceModes[i]);
    return m;
}

void keepConditionalMode(const ConditionalMode& m)
{
    int mask = 0;
    for (size_t i = 0; i < std::size(kSourceModes); ++i)
        if (std::ranges::find(m.sources, kSourceModes[i]) != m.sources.end()) mask |= 1 << i;
    QSettings st;
    st.setValue(kConditionalFrom, mask);
    st.setValue(kConditionalTo, static_cast<int>(m.target));
}

std::optional<ConditionalMode> askConditionalMode(QWidget* parent)
{
    const ConditionalMode kept = keptConditionalMode();
    QDialog d(parent);
    d.setWindowTitle(Couleur::tr("Changement de mode conditionnel"));
    auto* outer = new QVBoxLayout(&d);
    auto* source = new QGroupBox(Couleur::tr("Mode source"));
    auto* grid = new QGridLayout(source);
    std::vector<QCheckBox*> boxes;
    for (int i = 0; i < 8; ++i) {
        QCheckBox* c = check(modeName(kSourceModes[i]), "", std::ranges::find(kept.sources, kSourceModes[i]) != kept.sources.end());
        c->setObjectName(QStringLiteral("source%1").arg(i));
        grid->addWidget(c, i % 4, i / 4);
        boxes.push_back(c);
    }
    auto* all = new QPushButton(Couleur::tr("Tout"));
    auto* none = new QPushButton(Couleur::tr("Aucun"));
    grid->addWidget(all, 0, 2);
    grid->addWidget(none, 1, 2);
    const auto set = [&boxes](bool on) {
        for (QCheckBox* c : boxes) c->setChecked(on);
    };
    QObject::connect(all, &QPushButton::clicked, &d, [set] { set(true); });
    QObject::connect(none, &QPushButton::clicked, &d, [set] { set(false); });
    outer->addWidget(source);
    auto* target = new QGroupBox(Couleur::tr("Mode cible"));
    auto* f = new QFormLayout(target);
    auto* to = new QComboBox;
    to->setObjectName(QStringLiteral("target"));
    for (const ColorMode m : kTargetModes) to->addItem(modeName(m), static_cast<int>(m));
    to->setCurrentIndex(to->findData(static_cast<int>(kept.target)));
    f->addRow(Couleur::tr("Mode :"), to);
    outer->addWidget(target);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    outer->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return std::nullopt;
    ConditionalMode m;
    for (size_t i = 0; i < 8; ++i)
        if (boxes[i]->isChecked()) m.sources.push_back(kSourceModes[i]);
    m.target = static_cast<ColorMode>(to->currentData().toInt());
    return m;
}

// ---------------------------------------------------------------- à l'ouverture

// Une conversion sans question part du profil de travail lui-même, jamais de celui qui le remplace
static void awaitPolicy(const img::Document& doc)
{
    const img::ColorSettings& set = img::colorSettings();
    const IccSpace space = img::spaceOf(doc.color.format.mode);
    if (const auto policy = space == IccSpace::Cmyk ? set.policyCmyk : space == IccSpace::Gray ? set.policyGray : set.policyRgb;
        policy == img::ColorPolicy::Convert && img::embeddedProfile(doc.color))
        awaitWorking(doc.color.format.mode);
}

void openQuietly(img::Document& doc)
{
    awaitPolicy(doc);
    img::applyOpenPolicy(doc);
}

bool askOpenProfile(QWidget* parent, const QString& name, img::Document& doc, bool* modified)
{
    const IccSpace space = img::spaceOf(doc.color.format.mode);
    awaitPolicy(doc);
    const auto q = img::openQuestion(doc.color);
    if (!q) {
        img::applyOpenPolicy(doc);
        return true;
    }
    QDialog d(parent);
    d.setWindowTitle(q->missing ? Couleur::tr("Profil manquant") : Couleur::tr("Non-concordance du profil incorporé"));
    auto* outer = new QVBoxLayout(&d);
    const QString working = QString::fromStdString(q->working), embedded = QString::fromStdString(q->embedded);
    auto* text = new QLabel(q->missing ? Couleur::tr("Le document « %1 » ne contient aucun profil colorimétrique incorporé.\nEspace de travail : %2").arg(name, working)
                                       : Couleur::tr("Le document « %1 » a un profil colorimétrique incorporé qui ne correspond pas à l'espace de travail.\nIncorporé : %2\nEspace de travail : %3").arg(name, embedded, working));
    text->setTextFormat(Qt::PlainText);
    text->setWordWrap(true);
    outer->addWidget(text);
    std::vector<std::pair<QRadioButton*, img::OpenAction>> choices;
    const auto add = [&](const QString& label, img::OpenAction a) {
        auto* b = new QRadioButton(label);
        b->setObjectName(QStringLiteral("open%1").arg(static_cast<int>(a)));
        b->setChecked(a == q->suggested);
        outer->addWidget(b);
        choices.emplace_back(b, a);
    };
    if (q->missing) {
        add(Couleur::tr("Laisser tel quel (sans gestion des couleurs)"), img::OpenAction::Preserve);
        add(Couleur::tr("Attribuer l'espace de travail"), img::OpenAction::AssignWorking);
    } else {
        add(Couleur::tr("Utiliser le profil incorporé (%1)").arg(embedded), img::OpenAction::Preserve);
        add(Couleur::tr("Convertir vers l'espace de travail (%1)").arg(working), img::OpenAction::Convert);
        add(Couleur::tr("Ignorer le profil incorporé (sans gestion des couleurs)"), img::OpenAction::Discard);
    }
    // Le choix devient la règle de ce mode dans Couleurs…, qui ne demande plus à l'ouverture (PhotoCraft #5208)
    auto* remember = new QCheckBox(Couleur::tr("Mémoriser ce choix pour les prochaines images"));
    remember->setObjectName(QStringLiteral("openRemember"));
    remember->setToolTip(Couleur::tr("Pour que la question revienne : Édition › Couleurs…, Non-concordances des profils, Demander à l'ouverture."));
    remember->setVisible(!q->missing);
    outer->addWidget(remember);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    outer->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return false;
    for (const auto& [b, a] : choices)
        if (b->isChecked()) {
            if (a == img::OpenAction::Convert || a == img::OpenAction::AssignWorking) awaitWorking(doc.color.format.mode);
            img::resolveOpen(doc, a);
            if (remember->isChecked()) {
                img::ColorSettings& now = img::colorSettings();
                (space == IccSpace::Cmyk ? now.policyCmyk : space == IccSpace::Gray ? now.policyGray : now.policyRgb) =
                    a == img::OpenAction::Convert ? img::ColorPolicy::Convert : a == img::OpenAction::Discard ? img::ColorPolicy::Off : img::ColorPolicy::Preserve;
                now.askMismatch = false;
                saveSettings();
            }
            if (modified) *modified = a == img::OpenAction::AssignWorking || (a == img::OpenAction::Convert && q->suggested == img::OpenAction::Preserve);
        }
    return true;
}

// ---------------------------------------------------------------- au collage

std::optional<PasteColors> askPasteProfile(QWidget* parent, const img::DocumentColor& from, const img::DocumentColor& to)
{
    const img::ColorSettings& set = img::colorSettings();
    const IccSpace space = img::spaceOf(to.format.mode);
    const auto policy = space == IccSpace::Cmyk ? set.policyCmyk : space == IccSpace::Gray ? set.policyGray : set.policyRgb;
    const img::IccProfilePtr source = img::embeddedProfile(from), target = img::embeddedProfile(to);
    if (!set.askPaste || policy == img::ColorPolicy::Off || from.format.mode != to.format.mode || space == IccSpace::Lab || !source || !target ||
        img::sameColors(source, target)) return PasteColors::Usual;
    QDialog d(parent);
    d.setObjectName(QStringLiteral("pasteProfileDialog"));
    d.setWindowTitle(Couleur::tr("Non-concordance des profils au collage"));
    auto* outer = new QVBoxLayout(&d);
    auto* text = new QLabel(Couleur::tr("Le profil colorimétrique du contenu à coller ne correspond pas à celui du document.\nSource : %1\nDestination : %2")
                                .arg(QString::fromStdString(source->description()), QString::fromStdString(target->description())));
    text->setTextFormat(Qt::PlainText);
    text->setWordWrap(true);
    outer->addWidget(text);
    auto* convert = new QRadioButton(Couleur::tr("Convertir (conserver l'apparence des couleurs)"));
    convert->setObjectName(QStringLiteral("pasteConvert"));
    convert->setChecked(true);
    auto* keep = new QRadioButton(Couleur::tr("Ne pas convertir (conserver les valeurs des couleurs)"));
    keep->setObjectName(QStringLiteral("pasteKeep"));
    outer->addWidget(convert);
    outer->addWidget(keep);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    outer->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return std::nullopt;
    return keep->isChecked() ? PasteColors::Keep : PasteColors::Convert;
}

} // namespace colorui
