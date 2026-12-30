// Calque › Calques vidéo, Pixellisation › Vidéo, Fichier › Exportation › Rendu vidéo… et Importation › Images vidéo dans
// des calques… : les commandes de la fenêtre principale (le modèle est dans core/video.h, la lecture dans footage.h)
#include "mainwindow.h"
#include "actionrecorder.h"

#include "adjustdialogs.h"
#include "canvaswidget.h"
#include "core/gif.h"
#include "core/quantize.h"
#include "documentio.h"
#include "filebands.h"
#include "footage.h"
#include "imageio.h"
#include "session.h"
#include "startfolder.h"
#include "timelinepanel.h"
#include "webpformat.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QProgressDialog>
#include <QPushButton>
#include <QScopeGuard>
#include <QSettings>
#include <QSpinBox>
#include <QStatusBar>

#include <algorithm>
#include <cmath>
#include <optional>

namespace {
QString lastDir() { return lastFolder(); }
void keepDir(const QString& path) { QSettings().setValue(QStringLiteral("files/lastDir"), QFileInfo(path).absolutePath()); }
} // namespace

bool MainWindow::loadFootage(Session* s, const QString& path, const QString& title, img::Footage& out)
{
    const auto host = s->doc().color.format.plainRgb8() ? nullptr : std::make_shared<const img::DocumentColor>(s->doc().color);
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString error;
    readStopped_ = false;
    const bool ok = footage::load(path, host, [this](const QString& file, img::Document& doc, QString* why) { return readDocument(file, doc, {}, why); }, out, error);
    QApplication::restoreOverrideCursor();
    if (!ok && !readStopped_) QMessageBox::warning(this, title, error);
    return ok;
}

// Un métrage incomplet le dit après coup (PhotoCraft footage_warnings)
void MainWindow::footageWarnings(const img::Footage& footage, const QString& title)
{
    if (footage.warnings.empty()) return;
    QStringList lines;
    for (const std::string& w : footage.warnings) lines << QString::fromStdString(w);
    QMessageBox::warning(this, title, lines.join(QLatin1Char('\n')));
}

bool MainWindow::videoFramesToLayers(const QString& given)
{
    Session* s = idleSession();
    if (!s) return false;
    const QString title = tr("Images vidéo dans des calques");
    QString path = given;
    if (path.isEmpty()) path = QFileDialog::getExistingDirectory(this, title, lastDir());
    img::Footage footage;
    if (path.isEmpty() || !loadFootage(s, path, title, footage) || !s->insertFrameLayers(footage.frames)) return false;
    footageWarnings(footage, title);
    return true;
}

bool MainWindow::editVideo(const QString& label, const std::function<std::string(img::Document&)>& change)
{
    Session* s = idleSession();
    if (!s) return false;
    const QString why = s->editVideo(label, change);
    if (!why.isEmpty()) QMessageBox::warning(this, label, why);
    return why.isEmpty();
}

void MainWindow::videoCommand(const QString& label, img::VideoCommand command)
{
    editVideo(label, [command](img::Document& d) { return img::videoCommand(d, command); });
}

void MainWindow::rasterizeVideo()
{
    if (Session* s = idleSession(); s && s->doc().activeLayer() && img::isVideo(*s->doc().activeLayer()))
        editVideo(tr("Pixelliser la vidéo"), [](img::Document& d) {
            img::rasterizeVideo(d);
            return std::string();
        });
}

bool MainWindow::newVideoLayerFromFile(const QString& given)
{
    Session* s = idleSession();
    if (!s) return false;
    QString path = given;
    if (path.isEmpty()) path = QFileDialog::getOpenFileName(this, tr("Nouveau calque vidéo d'après un fichier"), lastDir());
    if (path.isEmpty()) return false;
    keepDir(path);
    const QString title = tr("Nouveau calque vidéo d'après un fichier");
    const QString absolute = QFileInfo(path).absoluteFilePath(), stem = QFileInfo(absolute).completeBaseName();
    if (!QFileInfo(absolute).isFile()) { // un dossier serait lu comme une suite, un tube attendrait (PhotoCraft bb6f324cc8)
        QMessageBox::warning(this, title, tr("« %1 » n'a pas pu être lu comme métrage.").arg(QFileInfo(absolute).fileName()));
        return false;
    }
    img::Footage footage;
    if (!loadFootage(s, absolute, title, footage)) return false;
    if (footage.still && std::none_of(stem.begin(), stem.end(), [](QChar c) { return c >= u'0' && c <= u'9'; })) { // PhotoCraft #30185
        QMessageBox::warning(this, title, tr("« %1 » est une image fixe qui ne fait pas partie d'une suite numérotée.").arg(QFileInfo(absolute).fileName()));
        return false;
    }
    if (!editVideo(tr("Ajouter un calque vidéo"), [&](img::Document& d) { return img::addVideoLayer(d, footage, absolute.toStdString(), (stem.isEmpty() ? tr("Vidéo") : stem).toStdString()); }))
        return false; // le panneau Montage garde sa visibilité (PhotoCraft 7d8ea2ad34)
    recorder::instead({{.kind = recorder::Kind::VideoFile, .v = {0}, .text = absolute.toStdString()}});
    footageWarnings(footage, title);
    return true;
}

bool MainWindow::replaceFootage(const QString& given)
{
    Session* s = idleSession();
    if (!s) return false;
    const QString title = tr("Remplacer le métrage");
    QString path = given;
    if (path.isEmpty()) path = QFileDialog::getOpenFileName(this, title, lastDir());
    if (path.isEmpty()) return false;
    keepDir(path);
    const QString absolute = QFileInfo(path).absoluteFilePath();
    img::Footage footage;
    if (!loadFootage(s, absolute, title, footage)) return false;
    if (!editVideo(title, [&](img::Document& d) { return img::replaceFootage(d, footage, absolute.toStdString()); })) return false;
    recorder::instead({{.kind = recorder::Kind::VideoFile, .v = {1}, .text = absolute.toStdString()}});
    if (s->doc().timeline) showPanel(QStringLiteral("timeline"));
    footageWarnings(footage, title);
    return true;
}

bool MainWindow::reloadVideoFrame()
{
    Session* s = idleSession();
    const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
    if (!l || !img::isVideo(*l)) return false;
    const QString title = tr("Recharger l'image");
    if (img::beforeClip(s->doc(), *l)) { // avant de lire le fichier
        emit s->refused(QString::fromStdString(img::beforeClipRefusal()));
        return false;
    }
    img::Footage footage;
    if (!l->video->path.empty()) { // sinon la commande dit elle-même qu'il n'y a rien à relire
        const QString stored = QString::fromStdString(l->video->path), file = footage::resolve(stored, s->path());
        if (file.isEmpty()) {
            QMessageBox::warning(this, title, tr("Le métrage « %1 » n'est pas ouvert : son chemin n'est pas celui d'un fichier de cet ordinateur.").arg(stored));
            return false;
        }
        if (!loadFootage(s, file, title, footage)) return false;
    }
    if (!editVideo(title, [&](img::Document& d) { return img::reloadFrame(d, footage); })) return false;
    footageWarnings(footage, title);
    return true;
}

// La boîte de la cadence ; rien si elle est annulée
static std::optional<double> askRate(QWidget* parent, const QString& name, const QString& title, float now)
{
    QDialog dlg(parent);
    dlg.setObjectName(name);
    dlg.setWindowTitle(title);
    auto* form = new QFormLayout(&dlg);
    auto* fps = new QDoubleSpinBox;
    fps->setObjectName(QStringLiteral("footageFps"));
    fps->setDecimals(2);
    fps->setRange(0.01, 1000);
    fps->setValue(static_cast<double>(now));
    form->addRow(MainWindow::tr("Cadence (images par seconde) :"), fps);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Cancel)->setText(MainWindow::tr("Annuler"));
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);
    fps->selectAll();
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return fps->value();
}

void MainWindow::interpretFootageDialog()
{
    Session* s = idleSession();
    const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
    if (!l || !img::isVideo(*l)) return;
    const QString title = tr("Interpréter le métrage");
    if (const auto rate = askRate(this, QStringLiteral("interpretFootage"), title, l->video->fps))
        editVideo(title, [rate = *rate](img::Document& d) { return img::interpretFootage(d, rate); });
}

// Cadence du montage, annulable : la durée en secondes reste, sauf avec un calque vidéo (PhotoCraft, timeline.setProps, qui
// n'a pas de boîte)
void MainWindow::timelineRateDialog()
{
    Session* s = idleSession();
    if (!s || !s->doc().timeline) return;
    const float now = s->doc().timeline->fps;
    const QString title = tr("Cadence du montage");
    const auto rate = askRate(this, QStringLiteral("timelineRate"), title, now);
    if (!rate || std::abs(*rate - static_cast<double>(now)) < 0.005) return;
    editVideo(title, [rate = *rate](img::Document& d) {
        img::setTimelineProps(d, {.fps = rate});
        return std::string();
    });
}

namespace {
using VideoRender = MainWindow::VideoRender;

// Les réglages du rendu ; rien si la boîte est annulée. Le menu de PhotoCraft ne demande que le dossier : ses autres réglages ne
// se donnent qu'à la commande
std::optional<VideoRender> askRender(QWidget* parent, const img::Document& doc)
{
    const int frames = doc.timeline ? std::max(1, doc.timeline->duration) : 1;
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("renderVideo"));
    dlg.setWindowTitle(MainWindow::tr("Rendu vidéo"));
    auto* form = new QFormLayout(&dlg);
    auto* format = new QComboBox;
    format->setObjectName(QStringLiteral("renderFormat"));
    format->addItems({MainWindow::tr("Suite d'images PNG"), MainWindow::tr("GIF animé"), MainWindow::tr("WebP animé, sans perte")});
    form->addRow(MainWindow::tr("Format :"), format);
    auto* alpha = new QComboBox;
    alpha->setObjectName(QStringLiteral("renderAlpha"));
    alpha->addItems({MainWindow::tr("Aucune"), MainWindow::tr("Directe - Sans cache"), MainWindow::tr("Prémultipliée avec du noir"), MainWindow::tr("Prémultipliée avec du blanc"),
                     MainWindow::tr("Prémultipliée avec une couleur")});
    auto* matte = new ColorSwatch(Qt::black, {});
    matte->setObjectName(QStringLiteral("renderMatte"));
    matte->setAccessibleName(MainWindow::tr("Couleur du cache"));
    auto* row = new QHBoxLayout;
    row->addWidget(alpha, 1);
    row->addWidget(matte);
    form->addRow(MainWindow::tr("Couche alpha :"), row);
    auto* range = new QComboBox;
    range->setObjectName(QStringLiteral("renderRange"));
    range->addItems({MainWindow::tr("Toutes les images"), MainWindow::tr("Zone de travail"), MainWindow::tr("De l'image")});
    auto* first = new QSpinBox;
    auto* last = new QSpinBox;
    first->setObjectName(QStringLiteral("renderFirst"));
    last->setObjectName(QStringLiteral("renderLast"));
    for (QSpinBox* b : {first, last}) b->setRange(0, frames - 1);
    last->setValue(frames - 1);
    row = new QHBoxLayout;
    row->addWidget(range, 1);
    row->addWidget(first);
    row->addWidget(new QLabel(MainWindow::tr("à")));
    row->addWidget(last);
    form->addRow(MainWindow::tr("Plage :"), row);
    range->setEnabled(doc.timeline.has_value());
    // Une plage à l'envers n'existe pas
    QObject::connect(first, &QSpinBox::valueChanged, last, [last](int v) { last->setMinimum(v); });
    const auto show = [=] {
        const auto kind = static_cast<VideoRender::Format>(format->currentIndex());
        alpha->setEnabled(kind != VideoRender::Format::Gif);
        matte->setEnabled(kind == VideoRender::Format::Png && alpha->currentIndex() == static_cast<int>(VideoRender::Alpha::Color));
        first->setEnabled(range->currentIndex() == 2);
        last->setEnabled(range->currentIndex() == 2);
    };
    for (const QComboBox* b : {format, alpha, range}) QObject::connect(b, &QComboBox::currentIndexChanged, &dlg, show);
    show();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(MainWindow::tr("Rendu"));
    buttons->button(QDialogButtonBox::Cancel)->setText(MainWindow::tr("Annuler"));
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    VideoRender out;
    out.format = static_cast<VideoRender::Format>(format->currentIndex());
    out.alpha = static_cast<VideoRender::Alpha>(alpha->currentIndex());
    out.matte = matte->color();
    if (range->currentIndex() == 1) {
        img::Timeline t = *doc.timeline;
        t.clamp(); // celle d'un fichier peut dépasser la durée
        out.first = t.workStart;
        out.last = t.workEnd - 1;
    } else if (range->currentIndex() == 2) {
        out.first = first->value();
        out.last = last->value();
    }
    return out;
}

// Une image d'un GIF animé, comme Enregistrer pour le web : transparente sous 50 % d'opacité, pleine ailleurs, la palette venant des
// pixels visibles (PhotoCraft #3061)
bool addGifFrame(img::GifAnimation& gif, const QImage& image, int delay)
{
    std::vector<img::RgbaF> px = imageio::rgbaFloats(image), visible;
    visible.reserve(px.size());
    for (const img::RgbaF& p : px)
        if (p[3] >= 0.5f) visible.push_back({p[0], p[1], p[2], 1});
    const bool holes = visible.size() < px.size();
    std::vector<img::Rgb8> palette = img::buildPalette(visible.empty() ? px : visible, img::PaletteKind::Adaptive, holes ? 255 : 256, img::ForcedColors::None);
    if (palette.empty()) return false;
    int clear = -1;
    if (holes) {
        palette.resize(std::min<size_t>(palette.size(), 255));
        clear = static_cast<int>(palette.size());
        palette.push_back(palette.front());
    }
    const std::vector<uint8_t> indices = img::quantize(px, image.width(), palette, img::DitherKind::None, 1, clear);
    std::vector<img::Rgba8> table;
    for (const img::Rgb8& c : palette) table.push_back({c[0], c[1], c[2], 255});
    return gif.add(indices, table, clear, delay);
}
} // namespace

int MainWindow::renderVideo(const QString& dir) { return renderVideo(dir, {}); }

// Rendu vidéo… : une image du montage par fichier PNG, numérotées depuis 0 quelle que soit la première, ou un seul fichier animé
// qui recommence sans fin. Le document ne change pas
int MainWindow::renderVideo(const QString& given, VideoRender how)
{
    using Format = VideoRender::Format;
    using Alpha = VideoRender::Alpha;
    const QPointer<Session> s = idleSession();
    if (!s) return 0;
    const QString title = tr("Rendu vidéo");
    QString stem = QFileInfo(s->title()).completeBaseName().trimmed();
    if (stem.count(QLatin1Char('.')) == stem.size()) stem = QStringLiteral("video");
    stem.replace(QLatin1Char('/'), QLatin1Char('_'));
    QString dir = given;
    if (dir.isEmpty()) {
        const auto asked = askRender(this, s->doc());
        if (!asked) return 0;
        how = *asked;
    }
    const QString suffix = how.format == Format::Gif ? QStringLiteral("gif") : QStringLiteral("webp"); // du fichier animé
    QString file = QDir(dir).filePath(stem + QLatin1Char('.') + suffix);
    if (dir.isEmpty() && how.format == Format::Png) {
        dir = QFileDialog::getExistingDirectory(this, title, lastDir());
        if (dir.isEmpty()) return 0;
    } else if (dir.isEmpty()) {
        QFileDialog picker(this, title, QDir(lastDir()).filePath(QFileInfo(file).fileName()), how.format == Format::Gif ? tr("GIF animé (*.gif)") : tr("WebP animé (*.webp)"));
        picker.setAcceptMode(QFileDialog::AcceptSave);
        picker.setDefaultSuffix(suffix); // la question du remplacement porte sur le nom entier
        if (picker.exec() != QDialog::Accepted || picker.selectedFiles().isEmpty()) return 0;
        file = picker.selectedFiles().first();
        dir = QFileInfo(file).absolutePath();
        keepDir(file);
    }
    if (!s || idleSession() != s) return 0;
    if (!QDir().mkpath(dir)) {
        QMessageBox::warning(this, title, tr("Impossible de créer le dossier « %1 ».").arg(QDir::toNativeSeparators(dir)));
        return 0;
    }
    img::Document doc = s->doc();
    img::storeVideo(doc);
    const int all = doc.timeline ? std::max(1, doc.timeline->duration) : 1;
    const int first = std::clamp(how.first, 0, all - 1), frames = std::clamp(how.last, first, all - 1) - first + 1;
    const bool single = how.format != Format::Png;
    if (single) {
        const qint64 side = how.format == Format::Gif ? 65535 : imageio::WebpAnimation::kMaxSide, pixels = qint64(doc.width()) * doc.height();
        QString why;
        if (std::max(doc.width(), doc.height()) > side) why = tr("Ce format est limité à %1 pixels de côté.").arg(side);
        else if (pixels > (qint64{64} << 20) || (pixels + 768) * frames > (qint64{2} << 30)) why = tr("%1 images de %2 × %3 pixels sont trop pour un fichier animé : réduisez la plage ou l'image.").arg(frames).arg(doc.width()).arg(doc.height());
        else why = documentio::keptOriginal(s, file);
        if (!why.isEmpty()) {
            QMessageBox::warning(this, title, why);
            return 0;
        }
    }
    const float rate = doc.timeline && std::isfinite(doc.timeline->fps) && doc.timeline->fps > 0 ? doc.timeline->fps : 30.f;
    const auto at = [&](int i) { return static_cast<int>(std::min(std::round(i * 1000.0 / rate), 2e9)); };
    std::optional<img::GifAnimation> gif;
    std::optional<imageio::WebpAnimation> webp;
    if (how.format == Format::Gif) gif.emplace(doc.width(), doc.height());
    if (how.format == Format::Webp) webp.emplace(QSize(doc.width(), doc.height()));
    imageio::WriteOptions options;
    if (how.alpha == Alpha::None) options.pngMatte = img::Rgba8{0, 0, 0, 255};
    else if (how.alpha == Alpha::Black) options.pngClear = img::Rgba8{0, 0, 0, 255};
    else if (how.alpha == Alpha::Color) options.pngClear = img::Rgba8{uint8_t(how.matte.red()), uint8_t(how.matte.green()), uint8_t(how.matte.blue()), 255};
    else options.pngClear = img::Rgba8{255, 255, 255, 255};
    QProgressDialog progress(this);
    progress.setObjectName(QStringLiteral("renderVideoProgress"));
    progress.setWindowTitle(title);
    progress.setCancelButtonText(tr("Annuler"));
    progress.setRange(0, frames);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(500);
    const auto failed = [&](const QString& why) {
        progress.setValue(frames);
        QMessageBox::warning(this, title, why);
    };
    int written = 0;
    for (; written < frames; ++written) {
        // Annuler arrête entre deux images : celles déjà écrites restent, un fichier animé n'est pas écrit
        progress.setLabelText(tr("Rendu de l'image %1 sur %2").arg(written + 1).arg(frames));
        progress.setValue(written);
        QApplication::processEvents();
        if (progress.wasCanceled()) {
            statusBar()->showMessage(tr("Rendu vidéo annulé : %1 images écrites").arg(single ? 0 : written), 8000);
            return single ? 0 : written;
        }
        if (doc.timeline) doc.timeline->current = first + written;
        img::syncVideo(doc);
        QString error;
        if (single) {
            QImage image = imageio::filePreview(doc, std::max(doc.width(), doc.height()));
            if (webp && how.alpha == Alpha::None) { // posée sur du noir, comme une suite PNG
                QImage plain(image.size(), QImage::Format_RGB32);
                plain.fill(Qt::black);
                QPainter(&plain).drawImage(0, 0, image);
                image = std::move(plain);
            }
            if (image.isNull() || !(gif ? addGifFrame(*gif, image, static_cast<int>(std::lround(std::clamp(100.0 / rate, 1.0, 65535.0)))) : webp->add(image, at(written)))) {
                failed(tr("Image %1 : %2").arg(written + 1).arg(tr("Image trop grande.")));
                return 0;
            }
            continue;
        }
        const QByteArray bytes = documentio::encodeImage(doc, QStringLiteral("png"), options, doc, error);
        const QString path = QDir(dir).filePath(stem + QStringLiteral("_%1.png").arg(written, 4, 10, QLatin1Char('0')));
        if (const QString kept = documentio::keptOriginal(s, path); !kept.isEmpty()) error = kept;
        if (!error.isEmpty() || bytes.isEmpty() || !documentio::writeBytes(path, bytes, error)) {
            failed(tr("Image %1 : %2").arg(written + 1).arg(error));
            return written;
        }
        filebands::exportNoticed(error);
    }
    if (single) {
        QByteArray bytes;
        if (gif) {
            const std::vector<uint8_t> data = gif->finish();
            bytes = QByteArray(reinterpret_cast<const char*>(data.data()), static_cast<qsizetype>(data.size()));
        } else bytes = webp->finish(at(frames));
        QString error;
        if (bytes.isEmpty() || !documentio::writeBytes(file, bytes, error)) {
            failed(bytes.isEmpty() ? tr("Le fichier animé n'a pas pu être encodé.") : error);
            return 0;
        }
        filebands::exportNoticed(error);
    }
    progress.setValue(frames);
    statusBar()->showMessage(tr("%1 images écrites dans « %2 »").arg(written).arg(QDir::toNativeSeparators(single ? file : dir)), 8000);
    return written;
}

// Un calque vidéo ne se transforme pas : il devient d'abord un objet dynamique, après confirmation (PhotoCraft
// video_transform_prompt). Faux : la transformation ne commence pas
bool MainWindow::convertVideoForTransform()
{
    CanvasWidget* c = currentCanvas();
    Session* s = c ? c->session() : nullptr;
    const img::Layer* l = s ? s->doc().activeLayer() : nullptr;
    if (!l || !img::isVideo(*l) || c->isTransforming() || s->editingMask() || s->alphaTarget() >= 0 || s->maskTransformTarget() || !s->transformMembers().empty()) return true;
    if (l->allLocks() & (img::LockPosition | img::LockAll | img::LockPixels)) return true; // le refus habituel dira pourquoi
    const QString key = QStringLiteral("dialogs/videoTransformSkip");
    if (!QSettings().value(key).toBool()) {
        QMessageBox box(QMessageBox::Warning, tr("Transformation manuelle"), tr("Transformer un calque vidéo demande de le convertir en objet dynamique."), QMessageBox::NoButton, this);
        box.setObjectName(QStringLiteral("videoTransformBox"));
        auto* convert = box.addButton(tr("Convertir"), QMessageBox::AcceptRole);
        box.addButton(tr("Annuler"), QMessageBox::RejectRole);
        box.setDefaultButton(convert);
        auto* skip = new QCheckBox(tr("Ne plus afficher"));
        box.setCheckBox(skip);
        box.exec();
        if (box.clickedButton() != convert) return false;
        if (skip->isChecked()) QSettings().setValue(key, true);
    }
    convertToSmartObject();
    l = s->doc().activeLayer();
    return l && l->smart;
}
