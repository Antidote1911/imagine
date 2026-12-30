// Commun aux essais de bout en bout de l'interface (hors écran), répartis dans test_01.cpp, test_02.cpp… : un seul fichier
// demandait plusieurs minutes et 8 Go au compilateur.
#pragma once

#include "contourlibrary.h"
#include "core/applyimage.h"
#include "core/psd/shc.h"
#include "aligndialogs.h"
#include "core/vibrancetables.h"
#include "glview.h"
#include "selectmaskdialog.h"
#include "contentawarefilldialog.h"
#include "matchfontdialog.h"
#include "variablesdialogs.h"
#include "wasmbuilder.h"
#include "theme.h"
#include "paintcursors.h"
#include "colordialogs.h"
#include "channeldialogs.h"
#include "colorrangedialog.h"
#include "core/camerasettings.h"
#include "core/dynamicmask.h"
#include "core/selectmodify.h"
#include "core/xmp.h"
#include "core/base64.h"
#include "core/psd/atn.h"
#include "core/pdfimport.h"
#include "core/lutexport.h"
#include "core/acv.h"
#include "core/adobepresets.h"
#include "core/alv.h"
#include "core/hdt.h"
#include "core/heiffile.h"
#include "core/jp2file.h"
#include "core/jxlfile.h"
#include "core/pdfwriter.h"
#include "pdfoptions.h"
#include "pdfsave.h"
#include "krafile.h"
#include "affinityfile.h"
#include "affinityfixture.h"
#include "orafile.h"
#include "core/zip.h"
#include "psdfiles.h"
#include "artboardexport.h"
#include "documentarea.h"
#include <QMimeData>
#include <QDropEvent>
#include "core/psd/psd.h"
#include "core/psd/psdfile.h"
#include "core/psd/psdmap.h"
#include "filterpane.h"
#include "core/filtergallery.h"
#include "core/parallel.h"
#include "core/plugin.h"
#include "core/silentpath.h"
#include <semaphore>
#include "recovery.h"
#include "diskwatch.h"
#include "scratchdisk.h"
#include "scratchtable.h"
#include "core/tilescratch.h"
#include "ffbuilder.h"
#include "../tools/gallerymetrics.h"
#include <QColorSpace>
#include <QProgressDialog>
#include <QtEndian>
#include <QGridLayout>
#include <QGroupBox>
#include <QStatusTipEvent>
#include <QTemporaryDir>
#include "core/psd/abr.h"
#include "core/psd/grd.h"
#include "blendcombo.h"
#include "layercompspanel.h"
#include "textstylespanel.h"
#include "actionspanel.h"
#include "batchdialog.h"
#include "typefields.h"
#include "typetaskbar.h"
#include "core/smartadjustment.h"
#include "core/renderart.h"
#include "core/smartobject.h"
#include "core/mockup.h"
#include "core/depthlink.h"
#include "core/displacelink.h"
#include "core/filterlayer.h"
#include "exportdialog.h"
#include "fileexport.h"
#include "imageio.h"
#include "dicom.h"
#include "dicomfixture.h"
#include "jpegreader.h"
#include "core/rastercodecs.h"
#include <QColorSpace>
#include "lensbatch.h"
#include "lensprofile.h"
#include "lensfun.h"
#include "lensdialog.h"
#include <numbers>
#include <ranges>
#include "printdialog.h"
#include "fileinfodialog.h"
#include "glyphalternates.h"
#include "findreplace.h"
#include "spellcheck.h"
#include "spellingdialog.h"
#include "searchpanel.h"
#include "historypanel.h"
#include "panelcommands.h"
#include "aboutdialog.h"
#include "homescreen.h"
#include "imageprocessor.h"
#include "core/imagefile.h"
#ifdef IMAGINE_TEST_QPA
#include <qpa/qwindowsysteminterface.h>
#include <qpa/qwindowsysteminterface_p.h>
#endif
#include "core/artboard.h"
#include "core/layercomps.h"
#include "core/frame.h"
#include "core/shapes.h"
#include "core/gif.h"
#include "newdocdialog.h"
#include "imagedialogs.h"
#include "canvaswidget.h"
#include "diagnostics.h"
#include <QProcess>
#include <QRandomGenerator>
#include <QStringDecoder>
#include <QProgressBar>
#include <zlib.h>
#include <cstdlib>
#include <csignal>
#ifdef Q_OS_LINUX
#include <sys/mman.h>
#include <sys/prctl.h>
#endif
#include "layerspanel.h"
#include "updater.h"
#include "mainwindow.h"
#include "memoryusage.h"
#include "filterdialogs.h"
#include "pluginpreview.h"
#include "brushsettingspanel.h"
#include "curveeditor.h"
#include "brushespanel.h"
#include "newbrushdialog.h"
#include "clonesourcepanel.h"
#include "toolcolor.h"
#include "toolsettings.h"
#include "scaledslider.h"
#include "valuescrub.h"
#include "toolpresets.h"
#include "modifierkeyspanel.h"
#include "channelspanel.h"
#include "shortcutsdialog.h"
#include "kys.h"
#include "stylepicker.h"
#include "swatchespanel.h"
#include "notespanel.h"
#include "timelinepanel.h"
#include "footage.h"
#include "core/livegradient.h"
#include "pathspanel.h"
#include "shapepicker.h"
#include <QPlainTextEdit>
#include "infopanel.h"
#include "layerstyledialog.h"
#include "navigatorpanel.h"
#include "histogrampanel.h"
#include "gradientpicker.h"
#include "colorwell.h"
#include "patternpicker.h"
#include "presetpanel.h"
#include "presetmanager.h"
#include "savewebdialog.h"
#include "scriptevents.h"
#include "mergehdr.h"
#include "wideangledialog.h"
#include "vanishingdialog.h"
#include "camerarawdialog.h"
#include "camerarawview.h"
#include "rawopen.h"
#include "psfixture.h"
#include "rawfixture.h"
#include "core/guides.h"
#include "core/fileformat.h"
#include "core/history.h"
#include <QTabBar>
#include <QSplitter>
#include <QToolButton>
#include <DockAreaTitleBar.h>
#include <DockAreaWidget.h>
#include <DockManager.h>
#include <DockContainerWidget.h>
#include <DockWidgetTab.h>
#include <FloatingDockContainer.h>
#include <AutoHideTab.h>
#include <DockWidget.h>
#include "titlebar.h"
#include "panelicons.h"
#include "launchkeys.h"
#include "preferences.h"
#include "saveformats.h"
#include "saveoptions.h"
#include "startfolder.h"

#include <QImageWriter>
#include "optionsbar.h"
#include "toolbox.h"
#include "toolflyout.h"

#include <QIcon>
#include <QAction>
#include <QApplication>
#include <QCompleter>
#include <QClipboard>
#include <QDesktopServices>
#include <QDialog>

#include <functional>
#include <QAbstractButton>
#include <QShortcut>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyleOptionComboBox>
#include <QStandardItemModel>
#include <QSvgRenderer>
#include <QRadioButton>
#include <QRegularExpression>
#include <QMessageBox>
#include <QDoubleSpinBox>
#include <QButtonGroup>
#include <QListView>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QScopedValueRollback>
#include <QSettings>
#include <QStandardPaths>
#include <QScopeGuard>
#include <QGridLayout>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QBuffer>
#include <QSaveFile>
#include <QTest>
#include "colorpicker.h"
#include "colormenu.h"
#include "documentarea.h"
#include "documentfonts.h"
#include "characterpanel.h"
#include "paragraphpanel.h"
#include "glyphspanel.h"
#include "opentype.h"
#include "measurementlogpanel.h"
#include "propertiespanel.h"
#include "adjustdialogs.h"
#include "livepreview.h"
#include "curvepresets.h"
#include "adjusticon.h"
#include "gradienteditor.h"
#include "imagepick.h"
#include "hyphenation.h"
#include "textrender.h"
#include "toolbardialog.h"
#include <QHeaderView>
#include <QTreeWidget>
#include "contactsheet.h"
#include "i18n.h"
#include "core/translate.h"
#include <QDialogButtonBox>
#include <QInputDialog>
#include "colorpanel.h"
#include <QContextMenuEvent>
#include <QScrollBar>
#include <QStyle>
#include <QWheelEvent>
#include <QNativeGestureEvent>
#include <QPointingDevice>
#include <QImageReader>
#include <QTimer>
#include <QWindow>
#include <QTranslator>
#include <QKeySequence>
#include <QLabel>
#include <QWheelEvent>
#include <QWidgetAction>
#include <QFileDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFileInfo>
#include <QTreeWidget>
#include <QFile>
#include <QDir>
#include <QInputMethodEvent>
#include <QLineEdit>
#include <QKeySequenceEdit>
#include <QScreen>
#include <QComboBox>
#include <QFontInfo>
#include <QCheckBox>
#include <QTableWidget>
#include <QToolButton>
#include <QFontComboBox>
#include <QAbstractItemView>
#include <QOpenGLWidget>
#include <QScrollArea>
#include <QPainter>
#include <QGlyphRun>
#include <QRawFont>
#include <QTextLayout>
#include <QFontDatabase>
#include <QToolTip>
#include <QTabWidget>
#include <QTextBrowser>
#include <QTcpServer>
#include <QTcpSocket>
#include <QNetworkInterface>
#include <QMessageAuthenticationCode>
#include <QPrinter>
#include "cli/args.h"
#include "cli/files.h"
#include "remote/appcontrol.h"
#include "remote/policy.h"
#include "pngreader.h"
#include "core/pngtext.h"
#include "documentio.h"
#include "psdfiles.h"
#include <QElapsedTimer>
#include <atomic>
#include <chrono>
#include <csignal>
#include <memory>
#include <thread>
#ifdef Q_OS_LINUX
#include <sys/resource.h>
#endif

// Avec OpenGL, grab() sur le parent laisse de côté la surimpression dessinée par la vue.
// L'anneau de la pointe, que le système dessine par-dessus la vue
[[maybe_unused]] static void paintPointer(QPainter& p, CanvasWidget* canvas)
{
    QPoint at;
    if (const QPixmap ring = canvas->brushPointer(&at); !ring.isNull()) p.drawPixmap(at, ring);
}

[[maybe_unused]] static QImage canvasView(CanvasWidget* canvas)
{
    auto* gl = canvas->findChild<QOpenGLWidget*>();
    QImage view = gl ? gl->grabFramebuffer() : canvas->grab().toImage();
    QPainter p(&view);
    paintPointer(p, canvas);
    p.end();
    return view;
}

[[maybe_unused]] static void dropFiles(MainWindow& w, QPoint pos, const QStringList& paths)
{
    QList<QUrl> urls;
    for (const auto& path : paths) urls << QUrl::fromLocalFile(path);
    QMimeData mime;
    mime.setUrls(urls);
    QDragEnterEvent enter(pos, Qt::CopyAction, &mime, Qt::LeftButton, {});
    QApplication::sendEvent(&w, &enter);
    QVERIFY(enter.isAccepted());
    QDropEvent event(pos, Qt::CopyAction, &mime, Qt::LeftButton, {});
    QApplication::sendEvent(&w, &event);
    QVERIFY(event.isAccepted());
}

// Le cadre, dans le document, de la boîte ouverte : celle d'un objet dynamique est comptée dans son contenu
// Source d'une Dispersion : le dernier document ouvert de la liste, avant les calques du document (qui portent une clé)
[[maybe_unused]] static int lastDocument(const QComboBox* source)
{
    int i = source->count() - 1;
    while (i >= 0 && !source->itemData(i, kRecordedKeyRole).toString().isEmpty()) --i;
    return i;
}

// Dispersion d'après un calque du document : une carte rouge (148) masquée et un objet dynamique rouge en (60, 20)
struct DisplaceScene {
    Session* s = nullptr;
    uint64_t map = 0, object = 0;
    int indexOf(uint64_t uid) const { return img::layerIndex(s->doc(), uid); }
    const img::Layer& layer() const { return s->doc().layer(indexOf(object)); }
    int x() const { return img::contentBounds(layer()).x; }
    const img::Displacement& set(size_t i = 0) const { return *layer().smart->filters.at(i).displacement; }
    void paint(uint8_t red) const
    {
        s->editLayers([&](img::Document& d) {
            d.layer(indexOf(map)).pixels.fillRect(d.bounds(), {red, 128, 0, 255});
            return true;
        }, QStringLiteral("Carte"));
    }
};
[[maybe_unused]] static DisplaceScene displaceScene(MainWindow& w, int width = 160, int height = 60, bool smart = true)
{
    DisplaceScene scene;
    scene.s = w.newDocument(width, height, false)->session();
    scene.s->editLayers([&](img::Document& d) {
        const int map = d.addLayer("Carte");
        d.layer(map).pixels.fillRect(d.bounds(), {148, 128, 0, 255});
        d.layer(map).visible = false;
        scene.map = d.layer(map).uid;
        const int object = d.addLayer("Objet");
        d.layer(object).pixels.fillRect({60, 20, 30, 20}, {255, 0, 0, 255});
        return true;
    }, QStringLiteral("Scène"));
    if (smart) w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
    scene.object = scene.s->doc().activeLayer()->uid;
    return scene;
}
// Un objet rouge en (100, 500), sur la carte visible qu'il suit : à gauche, elle décale l'image de 10 pixels ; à droite, elle est vide
struct LiveScene : DisplaceScene {
    CanvasWidget* canvas = nullptr;
    img::Document shown() const { return s->shownDocument(); }
    int shownX() const { return img::contentBounds(shown().layer(indexOf(object))).x; }
};
[[maybe_unused]] static void followLayer(Session* s, uint64_t target, img::DisplaceLink::Source source, uint64_t layer = 0)
{
    s->editLayers([&](img::Document& d) {
        const int i = img::layerIndex(d, target);
        img::SmartFilter f;
        f.command = "filter.distort.displace";
        f.name = "Dispersion";
        f.displacement = img::Displacement{nullptr, 50, 0, true, false, img::displaceLink(d, i, source, layer)};
        return img::editSmartFilters(d.layer(i), d.bounds(), [&](img::SmartObject& sm) { sm.filters.push_back(f); });
    }, QStringLiteral("Dispersion"));
    s->finishLate();
}
[[maybe_unused]] static LiveScene liveScene(MainWindow& w, int side, int bits = 8)
{
    LiveScene scene;
    scene.canvas = w.newDocument(side, side, false);
    Session* s = scene.s = scene.canvas->session();
    const double unit = side / 1100.0;
    s->editLayers([&](img::Document& d) {
        const int map = d.addLayer("Carte");
        d.layer(map).pixels.fillRect({0, 0, side / 2, side}, {148, 128, 0, 255});
        scene.map = d.layer(map).uid;
        const int object = d.addLayer("Objet");
        d.layer(object).pixels.fillRect({static_cast<int>(100 * unit), static_cast<int>(500 * unit), static_cast<int>(100 * unit), static_cast<int>(100 * unit)}, {255, 0, 0, 255});
        d.setActive(object);
        return (bits == 8 || img::convertDepth(d, bits == 16 ? img::SampleType::U16 : img::SampleType::F32, false, "Arrière-plan", "Calque")) && img::convertToSmartObject(d);
    }, QStringLiteral("Scène"));
    scene.object = s->doc().activeLayer()->uid;
    followLayer(s, scene.object, img::DisplaceLink::Source::Layer, scene.map);
    scene.canvas->fitToWindow(); // la même place dans la vue, quel que soit le zoom d'ouverture
    scene.canvas->zoomTo(1, QPointF());
    return scene;
}
// Les mêmes valeurs, à la précision du document
[[maybe_unused]] static bool sameValues(const img::Plane& a, const img::Plane& b)
{
    const auto holds = [](const img::Plane& from, const img::Plane& in) {
        for (const auto& [key, tile] : from.pixels.tiles()) {
            const int tx = img::tileKeyX(key), ty = img::tileKeyY(key);
            const img::Tile* other = in.pixels.tile(tx, ty);
            if (other == tile.get()) continue;
            if (!other) {
                if (std::ranges::any_of(tile->px, [](uint8_t v) { return v != 0; })) return false;
                continue;
            }
            if (tile->px != other->px || !tile->native != !other->native) return false;
            if (tile->native && tile->native->px != other->native->px) return false;
        }
        return true;
    };
    return a.x == b.x && a.y == b.y && holds(a, b) && holds(b, a);
}
// La prochaine boîte Dispersion : act la règle, et la ferme s'il le veut (sinon Annuler)
[[maybe_unused]] static void inDisplace(MainWindow& w, bool* opened, std::function<void(QDialog*, QComboBox*, QDoubleSpinBox*, QDoubleSpinBox*)> act)
{
    *opened = false;
    QTimer::singleShot(20, &w, [opened, act = std::move(act)] {
        auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        QVERIFY(dlg);
        const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
        auto* source = dlg->findChild<QComboBox*>(QStringLiteral("displaceSource"));
        const auto fields = dlg->findChildren<QDoubleSpinBox*>();
        QVERIFY(source && fields.size() >= 2);
        *opened = true;
        act(dlg, source, fields[0], fields[1]);
    });
}
[[maybe_unused]] static int choiceAt(const QComboBox* source, const QString& name)
{
    for (int i = 0; i < source->count(); ++i)
        if (source->itemText(i).trimmed() == name) return i;
    return -1;
}
[[maybe_unused]] static bool choiceEnabled(const QComboBox* source, int i) { return source->model()->flags(source->model()->index(i, 0)).testFlag(Qt::ItemIsEnabled); }
// Répond à un message de plus haut niveau, et garde son texte
[[maybe_unused]] static void expectBox(MainWindow& w, QString* said)
{
    auto* timer = new QTimer(&w);
    timer->callOnTimeout(&w, [timer, said] {
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (!box) return;
        timer->stop();
        timer->deleteLater();
        *said = box->text();
        box->accept();
    });
    timer->start(10);
}

[[maybe_unused]] static QRectF shownBox(const TransformState& t)
{
    return QPolygonF({t.map(t.box.topLeft()), t.map(t.box.topRight()), t.map(t.box.bottomRight()), t.map(t.box.bottomLeft())}).boundingRect();
}

// La vérification mémoire ralentit un programme lancé jusqu'à dix fois, et davantage sur une petite machine
#ifdef __SANITIZE_ADDRESS__
constexpr int kPatience = 6;
#else
constexpr int kPatience = 1;
#endif

// Les valeurs d'ouverture de la boîte sont retenues : Ctrl+Z pourra les rendre. Une boîte sans pas à elle répond tout de suite
inline bool stepsKept(const QDialog* dialog)
{
    const auto* steps = dialog->findChild<QObject*>(QStringLiteral("dialogSteps"));
    return !steps || QTest::qWaitFor([&] { return steps->property("ready").toBool(); }, 5000 * kPatience);
}

// Lance le vrai programme imagine-cli dans dir ; les messages sont en français, ou dans la langue donnée
struct CliRun {
    int code = -1;
    QString out, err;
    QJsonObject json() const { return QJsonDocument::fromJson(out.toUtf8()).object(); }
};
[[maybe_unused]] static CliRun imagineCli(const QString& dir, const QStringList& args, const char* lang = "fr")
{
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("IMAGINE_LANG"), QLatin1String(lang));
    p.setProcessEnvironment(env);
    p.setWorkingDirectory(dir);
    p.start(QStringLiteral(IMAGINE_CLI), args);
    CliRun r;
    if (!p.waitForFinished(120000 * kPatience)) {
        p.kill();
        p.waitForFinished();
        return r;
    }
    if (p.exitStatus() == QProcess::NormalExit) r.code = p.exitCode();
    r.out = QString::fromUtf8(p.readAllStandardOutput());
    r.err = QString::fromUtf8(p.readAllStandardError());
    return r;
}
[[maybe_unused]] static bool writeText(const QString& path, const QByteArray& bytes)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
}
[[maybe_unused]] static QByteArray readBytes(const QString& path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
// Une image dont chaque pixel a sa couleur
[[maybe_unused]] static QImage cliImage(int w = 6, int h = 4)
{
    QImage im(w, h, QImage::Format_RGB32);
    im.setDotsPerMeterX(2835); // 72 pixels par pouce
    im.setDotsPerMeterY(2835);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) im.setPixelColor(x, y, QColor((20 + x * 30) % 230, (40 + y * 40) % 230, (200 + x * 23) % 230));
    return im;
}

// Les mêmes pixels, quel que soit le format (operator== compare aussi l'espace de couleurs)
[[maybe_unused]] static bool samePixels(const QString& path, const QImage& expected)
{
    const QImage got = QImage(path).convertToFormat(QImage::Format_RGB32);
    if (got.size() != expected.size()) return false;
    for (int y = 0; y < got.height(); ++y)
        for (int x = 0; x < got.width(); ++x)
            if (got.pixel(x, y) != expected.pixel(x, y)) {
                qWarning("%s : pixel %d,%d %08x au lieu de %08x", qPrintable(path), x, y, got.pixel(x, y), expected.pixel(x, y));
                return false;
            }
    return true;
}

// Le pilotage externe : un programme gardé ouvert, une demande par ligne
[[maybe_unused]] static QJsonObject jsonObject(const QByteArray& line) { return QJsonDocument::fromJson(line).object(); }
[[maybe_unused]] static QByteArray requestLine(const char* method, const QJsonObject& params, int id = 1)
{
    return QJsonDocument(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("method"), QLatin1String(method)}, {QStringLiteral("params"), params}}).toJson(QJsonDocument::Compact) + '\n';
}
class Piloted {
public:
    Piloted(const QStringList& args, const QStringList& env = {}, const QString& program = QStringLiteral(IMAGINE_CLI))
    {
        QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
        e.insert(QStringLiteral("IMAGINE_LANG"), QStringLiteral("fr"));
        for (const QString& v : env) e.insert(v.section(QLatin1Char('='), 0, 0), v.section(QLatin1Char('='), 1));
        p.setProcessEnvironment(e);
        p.start(program, args);
    }
    ~Piloted()
    {
        p.closeWriteChannel();
        if (p.state() == QProcess::NotRunning || p.waitForFinished(5000)) return;
        p.kill();
        p.waitForFinished();
    }
    // La boucle d'évènements tourne : la fenêtre pilotée peut être celle de l'essai
    QByteArray line(bool errors = false)
    {
        QByteArray& kept = errors ? err : out;
        (void)QTest::qWaitFor([&] {
            kept += errors ? p.readAllStandardError() : p.readAllStandardOutput();
            return kept.contains('\n');
        }, 60000 * kPatience);
        const qsizetype end = kept.indexOf('\n') + 1;
        const QByteArray got = kept.left(end);
        kept.remove(0, end);
        return got;
    }
    QJsonObject send(const QByteArray& request)
    {
        p.write(request);
        return jsonObject(line());
    }
    QJsonObject ask(const char* method, const QJsonObject& params = {}) { return send(requestLine(method, params)); }
    QJsonObject result(const char* method, const QJsonObject& params = {})
    {
        const QJsonObject r = ask(method, params);
        if (!r.value(QLatin1String("ok")).toBool()) qWarning("%s : %s", method, qPrintable(r.value(QLatin1String("error")).toString()));
        return r.value(QLatin1String("result")).toObject();
    }
    QString code(const char* method, const QJsonObject& params = {}) { return ask(method, params).value(QLatin1String("errorCode")).toString(); }
    QProcess p;
    QByteArray out, err;
};
// Une connexion au port de contrôle ; vide : le port a fermé
struct ControlLink {
    explicit ControlLink(quint16 port)
    {
        s.connectToHost(QHostAddress(QHostAddress::LocalHost), port);
        (void)QTest::qWaitFor([&] { return s.state() == QAbstractSocket::ConnectedState; });
    }
    QByteArray line(int ms = 5000)
    {
        (void)QTest::qWaitFor([&] { return s.canReadLine() || s.state() == QAbstractSocket::UnconnectedState; }, ms);
        return s.readLine();
    }
    QJsonObject send(const QByteArray& bytes)
    {
        s.write(bytes);
        return jsonObject(line());
    }
    QJsonObject ask(const char* method, const QJsonObject& params = {}) { return send(requestLine(method, params)); }
    bool closed(int ms = 3000) { return QTest::qWaitFor([&] { return s.state() == QAbstractSocket::UnconnectedState; }, ms); }
    QTcpSocket s;
};
// Le refus d'un chemin, d'un jeton… : son code ; vide : accepté
[[maybe_unused]] static QString refusalCode(const std::function<void()>& work)
{
    const auto r = remote::attempt(work);
    return r ? QString::fromLatin1(r->code) : QString();
}

// Le document de la copie n de recoveryCutShort : quelques tuiles changent de l'une à l'autre
[[maybe_unused]] static img::Document copyProbe(int n)
{
    img::Document d(1500, 1000);
    d.addLayer(std::to_string(n));
    for (int k = 0; k < 24; ++k) {
        uint32_t v = static_cast<uint32_t>((n + k) / 6 * 24 + k + 1);
        std::vector<uint8_t>& px = d.layer(0).pixels.writable(k % 6, k / 6).px;
        for (size_t i = 0; i < px.size(); ++i) {
            v ^= v << 13, v ^= v >> 17, v ^= v << 5;
            px[i] = i % 4 == 3 ? 255 : static_cast<uint8_t>(v);
        }
    }
    return d;
}

// Le curseur du système reste où un essai précédent l'a mis : quand une boîte se ferme, Qt en tire un survol tardif de la vue.
// Seul le survol que l'essai envoie lui-même passe
class SystemPointerMute : public QObject {
public:
    explicit SystemPointerMute(QObject* view) { view->installEventFilter(this); }
    bool eventFilter(QObject*, QEvent* e) override
    {
        return !own && (e->type() == QEvent::MouseMove || e->type() == QEvent::Enter || e->type() == QEvent::Leave || e->type() == QEvent::HoverMove);
    }
    bool own = false;
};

// L'image de la vue, tuile par tuile, et de quoi survoler et cliquer sans passer par le curseur du système
struct ResultPreview {
    MainWindow& w;
    CanvasWidget* canvas;
    Session* s = canvas->session();
    std::shared_ptr<SystemPointerMute> mute = std::make_shared<SystemPointerMute>(canvas);
    using Picture = std::map<quint64, std::vector<uint8_t>>;
    Picture picture() const
    {
        Picture all;
        for (const CanvasWidget::TileQuad& q : canvas->frame(canvas->rect()).tiles) {
            const auto wide = static_cast<size_t>(q.source.width()) * 4;
            std::vector<uint8_t> px;
            for (int y = 0; y < static_cast<int>(q.source.height()); ++y) px.insert(px.end(), q.tile->at(0, y), q.tile->at(0, y) + wide);
            // Une tuile absente est transparente
            if (std::ranges::any_of(px, [](uint8_t v) { return v != 0; })) all.emplace(q.key, std::move(px));
        }
        return all;
    }
    QImage drawing() const
    {
        auto* gl = canvas->findChild<QOpenGLWidget*>();
        return gl ? gl->grabFramebuffer() : canvas->grab().toImage();
    }
    void send(QEvent::Type type, QPointF p, Qt::KeyboardModifiers mods = {}) const
    {
        const bool press = type == QEvent::MouseButtonPress;
        QMouseEvent e(type, p, canvas->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, press ? Qt::LeftButton : Qt::NoButton, mods);
        const QScopedValueRollback<bool> own(mute->own, true);
        QCoreApplication::sendEvent(canvas, &e);
    }
    void enter(QPointF p) const
    {
        QEnterEvent e(p, p, canvas->mapToGlobal(p));
        const QScopedValueRollback<bool> own(mute->own, true);
        QCoreApplication::sendEvent(canvas, &e);
    }
    void leave() const
    {
        QEvent e(QEvent::Leave);
        const QScopedValueRollback<bool> own(mute->own, true);
        QCoreApplication::sendEvent(canvas, &e);
    }
    QPointF view(QPointF doc) const { return canvas->viewRotation().map(canvas->fromDoc(doc)); }
    // Survole le point, attend l'aperçu, clique : l'aperçu était-il le résultat, au pixel près ? Rien n'a changé avant le clic
    QString check(QPointF doc, bool paints = true, Qt::KeyboardModifiers mods = {}) const
    {
        const QPointF at = view(doc);
        enter(at + QPointF(3, 2));
        send(QEvent::MouseMove, at + QPointF(3, 2), mods);
        send(QEvent::MouseMove, at, mods);
        const img::Document before = s->doc();
        const int states = s->history().index();
        const bool modified = s->isModified();
        const uint64_t changes = s->changes();
        if (!QTest::qWaitFor([&] { return canvas->brushResultShown(); }, 8000)) return QStringLiteral("pas d'aperçu");
        const Picture seen = picture();
        const QImage drawn = drawing();
        for (int i = 0; i < before.layerCount(); ++i)
            if (!before.layer(i).pixels.sameTiles(s->doc().layer(i).pixels) || (before.layer(i).mask && !before.layer(i).mask->pixels.sameTiles(s->doc().layer(i).mask->pixels)))
                return QStringLiteral("l'aperçu a changé le calque");
        if (s->history().index() != states || s->isModified() != modified || s->changes() != changes) return QStringLiteral("l'aperçu a touché au document");
        send(QEvent::MouseButtonPress, at, mods);
        const Picture pressed = picture();
        send(QEvent::MouseButtonRelease, at, mods);
        QCoreApplication::processEvents();
        if (!QTest::qWaitFor([&] { return !s->healing(); }, 20000)) return QStringLiteral("la réparation ne finit pas"); // un grand raccord se calcule dans un autre fil
        if (canvas->brushResultShown()) return QStringLiteral("aperçu gardé après le clic");
        const Picture clicked = picture();
        const QImage redrawn = drawing();
        const int layers = s->doc().layerCount();
        if (s->history().index() == states && paints) return QStringLiteral("le clic n'a rien fait");
        s->undo();
        QCoreApplication::processEvents();
        const Picture undone = picture();
        if ((clicked != undone) != paints) return paints ? QStringLiteral("le clic ne se voit pas") : QStringLiteral("le clic se voit");
        // Et la vue la dessine telle quelle, avec ou sans carte graphique ; l'incrustation du Tampon revient après le clic
        // Les pointillés avancent, la ligne de Maj s'en va, la barre des tâches change avec le calque
        const Tool tool = w.tools().tool;
        const bool overlay = tool == Tool::CloneStamp || tool == Tool::Healing || tool == Tool::BackgroundEraser || tool == Tool::AdjustmentBrush || (mods & Qt::ShiftModifier) || s->doc().hasSelection();
        if (seen == clicked) return overlay || drawn == redrawn ? QString() : QStringLiteral("la vue dessine autre chose");
        // Tenue, la Forme d'historique artistique fait partir d'autres traits : sur une machine lente, le clic dure assez pour cela
        if (tool == Tool::ArtHistoryBrush && seen == pressed) return {};
        int wrong = 0, most = 0, tiles = 0;
        for (const auto& [key, px] : clicked) {
            const auto it = seen.find(key);
            if (it == seen.end()) {
                ++tiles;
                continue;
            }
            for (size_t i = 0; i < px.size(); ++i)
                // Hors de RVB 8 bits, un calque de réglage de plus change déjà l'arrondi de quelques pixels, loin de la pointe
                if (px[i] != it->second[i] && !(layers != before.layerCount() && std::abs(px[i] - it->second[i]) == 1 && undone.contains(key) && undone.at(key)[i] == it->second[i]))
                    ++wrong, most = std::max(most, std::abs(px[i] - it->second[i]));
        }
        if (!wrong && !tiles) return {};
        return QStringLiteral("%1 valeurs diffèrent, de %2 au plus, %3 tuiles manquent, %4").arg(wrong).arg(most).arg(tiles).arg(seen == undone ? QStringLiteral("l'aperçu est vide") : QStringLiteral("l'aperçu montre autre chose"));
    }
};

// Un fond bigarré et un calque à moitié transparent, à la profondeur demandée
[[maybe_unused]] static CanvasWidget* resultPreviewDocument(MainWindow& w, int depth, QSize size = {700, 500})
{
    CanvasWidget* canvas = w.newDocument(size.width(), size.height(), false);
    Session* s = canvas->session();
    if (depth != 8) w.command(QStringLiteral("image.mode.bits%1").arg(depth))->trigger();
    s->addLayer();
    for (int i = 0; i < 2; ++i) {
        img::Layer& l = s->doc().layer(i);
        std::vector<uint8_t> px(static_cast<size_t>(size.width()) * size.height() * 4);
        uint32_t noise = 77;
        for (int y = 0; y < size.height(); ++y)
            for (int x = 0; x < size.width(); ++x) {
                noise = noise * 1664525 + 1013904223;
                const int a = i == 0 ? 255 : (x / 40 + y / 40) % 3 * 100;
                uint8_t* p = &px[(static_cast<size_t>(y) * size.width() + x) * 4];
                p[0] = static_cast<uint8_t>((noise >> 24) * a / 255), p[1] = static_cast<uint8_t>(x * 255 / size.width() * a / 255), p[2] = static_cast<uint8_t>(y * 255 / size.height() * a / 255),
                p[3] = static_cast<uint8_t>(a);
            }
        l.pixels.writeRect({0, 0, size.width(), size.height()}, px.data(), size.width() * 4);
    }
    s->notifyPixels(s->docRect());
    s->commit(QStringLiteral("Fond"));
    return canvas;
}

// Reçoit les adresses à la place du navigateur
class HelpPages : public QObject {
    Q_OBJECT
public:
    QList<QUrl> seen;
public slots:
    void open(const QUrl& url) { seen << url; }
};

// Base de chaque fichier d'essais : préparation, nettoyage et ce que plusieurs essais partagent
class UiTests : public QObject {
    Q_OBJECT
protected:
    // Ces essais exercent les écritures, les refus et les relectures dans un dossier temporaire.
    // Une mesure fixe évite de dépendre de la réserve de 5 % du volume hôte, vérifiée dans core_test.
    static void startTestScratch(MainWindow& w)
    {
        w.startScratch();
        const auto scratch = w.scratch()->shared();
        const std::lock_guard held(scratch->lock);
        scratch->store.space = [](const std::filesystem::path&) { return img::ScratchStore::Space{4ull << 30, 4ull << 30}; };
    }

    // 1000 × 800 à 100 %, outil Déplacement sans Sélection auto, et de quoi glisser dans le document
    struct MoveBench {
        MainWindow w;
        CanvasWidget* c = nullptr;
        Session* s = nullptr;
        bool open()
        {
            w.resize(1700, 1150);
            w.show();
            if (!QTest::qWaitForWindowExposed(&w)) return false;
            c = w.newDocument(1000, 800, true);
            if (!QTest::qWaitFor([&] { return c->width() > 1000 && c->height() > 800; })) return false;
            c->zoomTo(1., QRectF(c->rect()).center());
            s = c->session();
            w.setTool(Tool::Move);
            w.tools().move.autoSelect = false;
            return true;
        }
        int box(int x, int y, int width, int height)
        {
            QImage image(width, height, QImage::Format_RGBA8888_Premultiplied);
            image.fill(QColor(48, 101, 205));
            s->pasteImage(image, QPoint(x, y));
            return s->doc().active();
        }
        int rectangle(double x, double y, double width, double height, float stroke, bool filled = true, bool line = false)
        {
            img::Subpath sp;
            sp.closed = !line;
            const auto pts = line ? std::vector<img::PathPoint>{{x, y}, {x + width, y}}
                                  : std::vector<img::PathPoint>{{x, y}, {x + width, y}, {x + width, y + height}, {x, y + height}};
            for (const auto& p : pts) sp.knots.push_back({p, p, p});
            img::Path path;
            path.subpaths.push_back(sp);
            std::optional<img::ShapeStroke> st;
            if (stroke > 0) {
                st.emplace();
                st->width = stroke;
                st->align = img::StrokeAlign::Center;
            }
            const int i = s->newShapeLayer(path, {90, 90, 90, 255}, QStringLiteral("Rectangle"), st);
            if (!filled) s->doc().layer(i).fill.reset();
            return i;
        }
        void send(QEvent::Type type, QPointF at, Qt::KeyboardModifiers mods = {})
        {
            const QPointF p = c->fromDoc(at);
            QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
            QApplication::sendEvent(c, &e);
        }
        // Les traits et les distances du dernier mouvement, avant le relâchement
        std::vector<QLineF> drag(QPointF from, QPointF by, Qt::KeyboardModifiers mods = {}, CanvasWidget::SmartMeasure* measure = nullptr)
        {
            send(QEvent::MouseButtonPress, from, mods);
            send(QEvent::MouseMove, from + by / 2, mods);
            send(QEvent::MouseMove, from + by, mods);
            const auto lines = c->smartGuides();
            if (measure) *measure = c->smartMeasure();
            send(QEvent::MouseButtonRelease, from + by, mods);
            return lines;
        }
        // Survol sans bouton, avec Ctrl
        CanvasWidget::SmartMeasure hover(QPointF at, Qt::KeyboardModifiers mods = Qt::ControlModifier)
        {
            const QPointF p = c->fromDoc(at);
            QEnterEvent enter(p, p, c->mapToGlobal(p));
            QApplication::sendEvent(c, &enter);
            QMouseEvent move(QEvent::MouseMove, p, c->mapToGlobal(p), Qt::NoButton, Qt::NoButton, mods);
            QApplication::sendEvent(c, &move);
            return c->smartMeasure();
        }
    };

    // ---- Montage et calques vidéo (PhotoCraft timeline_ui, video_cmds)
    static bool writeFile(const QString& path, const QByteArray& data)
    {
        QFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
    }

    // Rouge, vert, bleu en 4 × 4 : un GIF à 40 ms par image, un TIFF de trois pages
    static QByteArray footageGif()
    {
        return QByteArray::fromBase64("R0lGODlhBAAEAIEAAP8AAAAAAAAAAAAAACH/C05FVFNDQVBFMi4wAwEAAAAh+QQEBAAAACwAAAAABAAEAAAICQABCBxIsCCAgAAh+QQEBAAAACwAAAAABAAEAIEA/wAAAAAAAAAAAAAICQABCBxIsCCAgAAh+QQEBAAAACwAAAAABAAEAIEAAP8AAAAAAAAAAAAICQABCBxIsCCAgAA7");
    }

    static QByteArray footageTiff()
    {
        return QByteArray::fromBase64(
            "SUkqAAgAAAAKAAABBAABAAAABAAAAAEBBAABAAAABAAAAAIBAwADAAAAhgAAAAMBAwABAAAAAQAAAAYBAwABAAAAAgAAABEBBAABAAAAjAAAABUBAwABAAAAAwAAABYBBAABAAAABAAAABcBBAABAAAAMAAAABwBAwABAAAAAQAAAMgAAAAIAAgACAD/AAD/"
            "AAD/AAD/AAD/AAD/AAD/AAD/AAD/AAD/AAD/AAD/AAD/AAD/AAD/AAD/AAAAAAAASUkqAAgAAAAKAAABBAABAAAABAAAAAEBBAABAAAABAAAAAIBAwADAAAARgEAAAMBAwABAAAAAQAAAAYBAwABAAAAAgAAABEBBAABAAAATAEAABUBAwABAAAAAwAAABYB"
            "BAABAAAABAAAABcBBAABAAAAMAAAABwBAwABAAAAAQAAAIgBAAAIAAgACAAA/wAA/wAA/wAA/wAA/wAA/wAA/wAA/wAA/wAA/wAA/wAA/wAA/wAA/wAA/wAA/wAAAAAASUkqAAgAAAAKAAABBAABAAAABAAAAAEBBAABAAAABAAAAAIBAwADAAAABgIAAAMB"
            "AwABAAAAAQAAAAYBAwABAAAAAgAAABEBBAABAAAADAIAABUBAwABAAAAAwAAABYBBAABAAAABAAAABcBBAABAAAAMAAAABwBAwABAAAAAQAAAAAAAAAIAAgACAAAAP8AAP8AAP8AAP8AAP8AAP8AAP8AAP8AAP8AAP8AAP8AAP8AAP8AAP8AAP8AAP8AAAAA");
    }

    // Répond à la boîte de message modale suivante ; son texte va dans said
    static void answerBox(QString* said, const QString& button = {}, bool skip = false)
    {
        QTimer::singleShot(0, qApp, [=] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box) return;
            if (said) *said = box->text();
            if (skip && box->checkBox()) box->checkBox()->setChecked(true);
            for (QAbstractButton* b : box->buttons())
                if (b->text().remove(QLatin1Char('&')) == button) return b->click();
            box->done(QMessageBox::Ok);
        });
    }

    // Remet des préférences relevées avant un essai. save() n'écrit que ce que sa copie croit changé (rien, pour une copie intacte) :
    // celle-ci ne croit rien enregistré, et écrit tout
    static void restorePreferences(Preferences was)
    {
        was.stored.clear();
        was.save();
    }

    static img::Rgba8 mergedAt(const img::Document& d, int x, int y)
    {
        uint8_t p[4];
        d.composite({x, y, 1, 1}, p, 4);
        return {p[0], p[1], p[2], p[3]};
    }

private slots:
    void initTestCase()
    {
        // Les libellés attendus, y compris les nombres, sont ceux de l'interface française.
        QLocale::setDefault(QLocale(QLocale::French, QLocale::France));
        QStandardPaths::setTestModeEnabled(true); // réglages à part de ceux de l'utilisateur
        MainWindow::keepToolSettings = false;     // chaque fenêtre part des réglages de Photoshop
        QSettings().clear();
        // Une machine lente ferait passer une touche d’outil brève pour une touche maintenue (200 ms par défaut)
        QSettings().setValue(QStringLiteral("prefs/springTimingMs"), 2000);
        QSettings().setValue(QStringLiteral("dialogs/editContentsSkip"), true); // le conseil d'Éditer le contenu, vu par son seul essai
        QSettings().setValue(QStringLiteral("dialogs/paragraphStyleDeleteSkip"), true); // de même, la question de Supprimer un style de paragraphe
        QSettings().setValue(QStringLiteral("dialogs/patternPreviewSkip"), true); // la note d'Aperçu du motif : test_472_divers.cpp
        MainWindow::saveWaitMs = 60000; // un essai relit le fichier dès la fin de la commande ; test_442_objetsb.cpp essaie l'attente
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
            QVERIFY2(QDir().mkpath(dir), qPrintable(dir));
    }

    // Chaque essai part de la disposition de départ : les fenêtres fermées l'une après l'autre élargissaient la colonne
    // des panneaux de quelques pixels à chaque fois, et la vue finissait trop étroite pour viewTiles() et geometry()
    // Un clic simulé avec Alt laisse Alt tenue dans l'état de Qt : l'essai suivant verrait par exemple Dernier filtre
    // rouvrir sa boîte.
    void cleanup()
    {
        // Un bouton laissé enfoncé suspend les panneaux au bord de l'écran dans les essais suivants
        if (const Qt::MouseButtons held = QApplication::mouseButtons(); held != Qt::NoButton) {
            QWidget dummy;
            for (Qt::MouseButton b : {Qt::LeftButton, Qt::RightButton, Qt::MiddleButton})
                if (held & b) QTest::mouseRelease(&dummy, b);
        }
        QSettings().remove(QStringLiteral("window"));
        QSettings().remove(QStringLiteral("view/off")); // de même, ce qu'il décoche dans Affichage
        QSettings().remove(QStringLiteral("view/newShow")); // la grille d'un essai passerait au suivant
        QSettings().remove(QStringLiteral("taskBar")); // la barre des tâches masquée par un essai le resterait
        if (QGuiApplication::keyboardModifiers() == Qt::NoModifier) return;
        QWindow window;
        window.create();
        QTest::keyRelease(&window, Qt::Key_Alt, Qt::NoModifier);
    }
};

// Inscrit une classe d'essais auprès du programme (main.cpp)
using UiTestMaker = std::unique_ptr<UiTests> (*)();
std::vector<std::pair<const QMetaObject*, UiTestMaker>>& uiTests();
template <class T> struct UiTestsIn {
    UiTestsIn() { uiTests().emplace_back(&T::staticMetaObject, [] { return std::unique_ptr<UiTests>(std::make_unique<T>()); }); }
};
