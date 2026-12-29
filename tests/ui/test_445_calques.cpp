#include "common.h"

#include "../../src/core/colormode.h"
#include "../../src/core/effects.h"
#include "../../src/core/fileformat.h"
#include "../../src/core/layermask.h"
#include "../../src/core/psd/psd.h"
#include "../../src/core/zip.h"
#include "../../src/ui/imageio.h"
#include "../../src/ui/krafile.h"
#include "../../src/ui/opentype.h"
#include "../../src/ui/psdfiles.h"

#include <zlib.h>

// Effets d'un groupe, transformations calculées à part, noms des polices et fichiers imbriqués, lot 445
class UiTest445Calques : public UiTests {
    Q_OBJECT

    static img::Effect plainEffect(img::FxKind kind, float size)
    {
        img::Effect e = img::defaultEffect(kind);
        e.enabled = true;
        e.size = size;
        return e;
    }

    static std::shared_ptr<const img::LayerStyle> style(img::Effect e)
    {
        img::LayerStyle s;
        s.items = {std::move(e)};
        return std::make_shared<const img::LayerStyle>(std::move(s));
    }

    static std::vector<uint8_t> flat(const img::Document& d)
    {
        std::vector<uint8_t> all(static_cast<size_t>(d.width()) * static_cast<size_t>(d.height()) * 4);
        d.composite(d.bounds(), all.data(), static_cast<std::ptrdiff_t>(d.width()) * 4);
        return all;
    }

    static QByteArray gzip(const QByteArray& data)
    {
        z_stream z{};
        deflateInit2(&z, 6, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY);
        QByteArray out(static_cast<qsizetype>(deflateBound(&z, static_cast<uLong>(data.size()))) + 32, Qt::Uninitialized);
        z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.constData()));
        z.avail_in = static_cast<uInt>(data.size());
        z.next_out = reinterpret_cast<Bytef*>(out.data());
        z.avail_out = static_cast<uInt>(out.size());
        deflate(&z, Z_FINISH);
        out.resize(static_cast<qsizetype>(z.total_out));
        deflateEnd(&z);
        return out;
    }

    static void save(const QString& path, const QByteArray& data)
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // L'ombre d'un groupe suit ses calques avec leurs effets : le contour extérieur d'un calque porte la sienne (PhotoCraft #3274)
    void groupEffectsFollowTheirChildrens445()
    {
        for (const bool deep : {false, true})
            for (const bool nested : {false, true}) {
                img::Document d(600, 200);
                d.addLayer("Carré");
                d.layer(0).pixels.fillRect({60, 60, 40, 40}, {200, 40, 40, 255});
                img::Effect stroke = plainEffect(img::FxKind::Stroke, 20);
                stroke.position = img::StrokePosition::Outside;
                d.layer(0).style = style(stroke);
                d.groupLayers(0, 0, "Groupe");
                if (nested) d.groupLayers(1, 1, "Dehors");
                img::Effect shadow = plainEffect(img::FxKind::DropShadow, 0);
                shadow.distance = 300;
                shadow.angle = 180;
                shadow.globalLight = false;
                d.layer(d.layerCount() - 1).style = style(shadow);
                if (deep) QVERIFY(img::convertDepth(d, img::SampleType::U16, false, "Fond", "Fusion"));
                const std::vector<uint8_t> all = flat(d);
                const auto alpha = [&](int x, int y) { return int(all[static_cast<size_t>(y * 600 + x) * 4 + 3]); };
                QCOMPARE(alpha(45, 80), 255); // le contour
                QVERIFY(alpha(380, 80) > 0);  // l'ombre du carré
                QCOMPARE(alpha(345, 80), alpha(380, 80)); // et celle de son contour
                QCOMPARE(alpha(415, 80), alpha(380, 80));
                QCOMPARE(alpha(335, 80), 0);
                QCOMPARE(alpha(425, 80), 0);
                QVERIFY(d.hasContent({410, 70, 5, 5}));
                for (int y = 0; y < 200; y += 50)
                    for (int x = 0; x < 600; x += 50) {
                        std::vector<uint8_t> part(50 * 50 * 4);
                        d.composite({x, y, 50, 50}, part.data(), 200);
                        for (int r = 0; r < 50; ++r)
                            QVERIFY(!std::memcmp(part.data() + r * 200, all.data() + static_cast<size_t>((y + r) * 600 + x) * 4, 200));
                    }
            }
    }

    // Une sélection, un masque, une copie, un fichier importé et l'échelle basée sur le contenu : à part aussi, même résultat, et
    // Annuler rouvre la boîte (PhotoCraft #1015)
    void otherLargeTransformsRunApart445_data()
    {
        QTest::addColumn<QByteArray>("kind");
        QTest::addColumn<QByteArray>("how");
        for (const char* kind : {"selection", "masque", "masque partie", "copie", "copie zone", "importe"})
            for (const char* how : {"rotation", "perspective", "grille"}) QTest::newRow(QByteArray(kind) + ' ' + how) << QByteArray(kind) << QByteArray(how);
        QTest::newRow("contenu echelle") << QByteArray("contenu") << QByteArray("echelle");
        QTest::newRow("contenu fond") << QByteArray("contenu fond") << QByteArray("echelle");
    }
    void otherLargeTransformsRunApart445()
    {
        QFETCH(QByteArray, kind);
        QFETCH(QByteArray, how);
        const auto clean = qScopeGuard([wait = Session::wholeWaitMs] { Session::wholeWaitMs = wait; });
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.png"));
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(900, 700, kind == "contenu fond");
        QVERIFY(c);
        Session* s = c->session();
        s->editLayers([&](img::Document& d) {
            for (int y = 100; y < 600; y += 20)
                for (int x = 100; x < 600; x += 20) d.layer(0).pixels.fillRect({x, y, 20, 20}, {uint8_t(x / 4), uint8_t(y / 3), uint8_t(x * y % 251), 255});
            if (kind.startsWith("masque")) {
                d.layer(0).mask = img::maskFromSelection(img::Mask::ellipse(900, 700, 150, 100, 700, 550, true), true);
                d.layer(0).mask->linked = false;
            }
            return true;
        }, QStringLiteral("Motif"));
        if (kind == "selection" || kind == "masque partie" || kind == "copie zone")
            s->combineSelection(img::Mask::ellipse(900, 700, 200, 150, 560, 520, true), img::Mask::Op::Replace, QStringLiteral("Ellipse"));
        if (kind.startsWith("contenu")) s->combineSelection(img::Mask::rect(900, 700, {100, 100, 500, 500}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        if (kind.startsWith("masque")) s->setEditingMask(true);
        if (kind == "importe") {
            QImage image(400, 300, QImage::Format_RGB32);
            for (int y = 0; y < 300; ++y)
                for (int x = 0; x < 400; ++x) image.setPixel(x, y, qRgb(x / 2, y / 2, x * y % 251));
            QVERIFY(image.save(path));
        }
        TransformState& t = w.tools().transform;
        const auto open = [&] {
            const auto mode = how == "grille" ? CanvasWidget::TransformMode::Warp : how == "perspective" ? CanvasWidget::TransformMode::Perspective : CanvasWidget::TransformMode::Free;
            if (kind == "selection") {
                if (!c->beginTransform(mode, true)) return false;
            } else if (kind.startsWith("copie")) {
                if (!s->stageCopy() || !c->beginTransform(mode)) return false;
            } else if (kind == "importe") {
                w.placeFile(false, path);
                if (!c->isTransforming() || (how != "rotation" && !c->beginTransform(mode))) return false;
            } else if (kind.startsWith("contenu")) {
                w.command(QStringLiteral("edit.contentAwareScale"))->trigger();
                if (!t.contentAware) return false;
                t.casAmount = 90;
                t.casSkin = true;
            } else if (!c->beginTransform(mode)) return false;
            if (how == "rotation") t.angle = 17;
            else if (how == "echelle") t.scaleX = 0.9;
            else if (how == "perspective") t.makeQuad(), (*t.quad)[0] += QPointF(60, 0), (*t.quad)[1] -= QPointF(60, 0);
            else t.warp->style = img::WarpStyle::Arc, t.warp->bend = 25, emit c->transformChanged();
            return true;
        };
        // Un calque copié ou importé a son propre identifiant : ce qu'il montre, son nom et sa place, pas le fichier
        const auto state = [&] {
            QByteArray out;
            const img::Document& d = s->doc();
            for (const img::Layer& l : d.layers()) {
                // « Calque N » : le compteur avance à chaque essai
                out += (kind == "copie zone" ? QByteArray() : QByteArray::fromStdString(l.name)) + ' ' + QByteArray::number(l.x) + ' ' + QByteArray::number(l.y) + ' ';
                img::Document one(900, 700);
                one.addLayer("un");
                one.layer(0).pixels = l.pixels, one.layer(0).x = l.x, one.layer(0).y = l.y, one.layer(0).mask = l.mask;
                const std::vector<uint8_t> px = flat(one);
                out.append(reinterpret_cast<const char*>(px.data()), static_cast<qsizetype>(px.size()));
            }
            std::vector<uint8_t> row(900);
            for (int y = 0; y < 700 && d.hasSelection(); ++y) d.selection().readRow(y, 0, 900, row.data()), out.append(reinterpret_cast<const char*>(row.data()), 900);
            out += s->editingMask() ? 'm' : 'c';
            return out;
        };
        const QByteArray start = state();
        const int before = s->history().index();
        Session::wholeWaitMs = 60000;
        QVERIFY(open());
        QVERIFY(c->applyTransform());
        QVERIFY(!s->isLate() && !c->isTransforming() && !s->placing());
        QCOMPARE(s->history().index(), before + 1);
        const QByteArray wanted = state();
        const std::string label = s->history().label(before + 1);
        QVERIFY(wanted != start);
        s->undo();
        if (kind.startsWith("masque")) s->setEditingMask(true);
        QVERIFY(state() == start);

        Session::wholeWaitMs = 0;
        QVERIFY(open());
        const TransformState asked = t;
        QVERIFY(c->applyTransform());
        auto* progress = w.findChild<QProgressDialog*>(QStringLiteral("wholeProgress"));
        QVERIFY(s->isLate() && progress);
        progress->findChild<QPushButton*>()->click();
        QTRY_VERIFY(!s->isLate() && c->isTransforming());
        QCOMPARE(s->history().index(), before);
        QVERIFY(t.quad == asked.quad && t.angle == asked.angle && t.scaleX == asked.scaleX && t.warp.has_value() == asked.warp.has_value());
        QVERIFY(t.contentAware == asked.contentAware && t.casAmount == asked.casAmount && t.casSkin == asked.casSkin);
        QCOMPARE(s->transformingOutline(), kind == "selection");
        QCOMPARE(s->placing(), kind.startsWith("copie") || kind == "importe");
        QVERIFY(c->applyTransform());
        QVERIFY(s->isLate());
        QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
        QCoreApplication::processEvents();
        QVERIFY(!c->isTransforming() && !s->placing());
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(s->history().label(before + 1), label);
        QVERIFY(state() == wanted);
        s->undo();
        if (kind.startsWith("masque")) s->setEditingMask(true);
        QVERIFY(state() == start);

        // La boîte rouverte s'abandonne comme la première : ni copie ni calque importé ne restent
        QVERIFY(open());
        QVERIFY(c->applyTransform());
        s->cancelLate();
        QTRY_VERIFY(!s->isLate() && c->isTransforming());
        c->cancelTransform();
        QVERIFY(!s->placing());
        QCOMPARE(s->history().index(), before);
        QVERIFY(state() == start);
        s->setUnsaved(false);
    }

    // Une Déformation emporte le masque filtrant comme le masque lié du calque
    void warpCarriesTheFilterMask445()
    {
        const auto clean = qScopeGuard([wait = Session::wholeWaitMs] { Session::wholeWaitMs = wait; });
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(900, 700, false);
        Session* s = c->session();
        s->doc().activeLayer()->pixels.fillRect({100, 100, 500, 400}, {200, 40, 40, 255});
        s->commit(QStringLiteral("Remplir"));
        QVERIFY(w.convertToSmartObject());
        s->combineSelection(img::Mask::rect(900, 700, {100, 100, 200, 400}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        w.command(QStringLiteral("image.adjustments.invert"))->trigger();
        QVERIFY(s->doc().hasSelection());
        s->editLayers([](img::Document& d) {
            d.layer(0).mask = img::maskFromSelection(d.selection(), true);
            return true;
        }, QStringLiteral("Masque"));
        s->deselect();
        const auto values = [](const img::LayerMask& m) {
            std::vector<uint8_t> out(900 * 700);
            for (int y = 0; y < 700; ++y) img::readMaskRow(m, 0, y, 900, out.data() + y * 900);
            return out;
        };
        const auto before = values(img::placedFilterMask(s->doc().layer(0)));
        QVERIFY(before == values(*s->doc().layer(0).mask));
        for (const int wait : {60000, 0}) {
            Session::wholeWaitMs = wait;
            w.command(QStringLiteral("edit.transform.warp"))->trigger();
            QVERIFY(c->isTransforming() && w.tools().transform.warp);
            w.tools().transform.warp->style = img::WarpStyle::Arc;
            w.tools().transform.warp->bend = 40;
            emit c->transformChanged();
            QVERIFY(c->applyTransform());
            QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
            const auto after = values(img::placedFilterMask(s->doc().layer(0)));
            QVERIFY(after != before);
            QVERIFY(after == values(*s->doc().layer(0).mask));
            s->undo();
            QVERIFY(values(img::placedFilterMask(s->doc().layer(0))) == before);
        }
        s->setUnsaved(false);
    }

    // Plusieurs fichiers importés : le suivant attend la fin du calcul du premier
    void nextPlacedFileWaitsForTheCalculation445()
    {
        const auto clean = qScopeGuard([wait = Session::wholeWaitMs] { Session::wholeWaitMs = wait; });
        QTemporaryDir dir;
        QStringList paths;
        for (const char* name : {"un.png", "deux.png"}) {
            QImage image(300, 200, QImage::Format_RGB32);
            image.fill(Qt::darkGreen);
            paths << dir.filePath(QLatin1String(name));
            QVERIFY(image.save(paths.back()));
        }
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(900, 700, true);
        Session* s = c->session();
        w.placeFiles(paths);
        QTRY_VERIFY(c->isTransforming());
        w.tools().transform.angle = 20;
        Session::wholeWaitMs = 0;
        QVERIFY(c->applyTransform());
        QVERIFY(s->isLate());
        QTRY_VERIFY(!s->isLate() && c->isTransforming());
        QCOMPARE(s->doc().layerCount(), 3);
        QCOMPARE(s->doc().layer(1).name, std::string("un"));
        QCOMPARE(s->doc().layer(2).name, std::string("deux"));
        QVERIFY(c->commitTransform());
        QCOMPARE(s->history().index(), 2);
        s->setUnsaved(false);
    }

    // Un texte porte dans un PSD le nom PostScript de sa police installée, et le retrouve (PhotoCraft #3556, #1406)
    void psdTextsNameTheInstalledFont445()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("a.psd"));
        QString error;
        int tried = 0, invented = 0;
        for (const QString& family : QFontDatabase::families(QFontDatabase::Latin)) {
            if (tried >= 40) break;
            const QStringList styles = QFontDatabase::styles(family);
            if (styles.isEmpty()) continue;
            const std::string name = installedPostScriptName(family.toStdString(), styles.front().toStdString());
            if (name.empty()) continue;
            const auto parsed = img::fontOfPostScript(name);
            // Celles qu'un nom composé ne dirait pas
            if (parsed == std::pair(family.toStdString(), styles.front().toStdString())) continue;
            ++tried;
            img::Document d(200, 100);
            img::TextContent t;
            t.text = "Titre";
            t.size = 20;
            t.family = family.toStdString(), t.style = styles.front().toStdString();
            d.addLayer("Titre");
            d.layer(0).text = std::make_shared<const img::TextContent>(t);
            QVERIFY(psdfiles::write(path, d, error));
            QFile f(path);
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QByteArray bytes = f.readAll();
            img::Document raw(1, 1), opened(1, 1);
            std::string why;
            QVERIFY(img::readPsd({reinterpret_cast<const uint8_t*>(bytes.constData()), size_t(bytes.size())}, raw, why));
            QCOMPARE(std::pair(raw.layer(0).text->family, raw.layer(0).text->style), parsed);
            QVERIFY(psdfiles::read(path, opened, error));
            const img::TextContent& back = *opened.layer(0).text;
            QVERIFY2(QFontDatabase::families().contains(QString::fromStdString(back.family)), (family.toStdString() + " " + t.style + " " + name + " : " + back.family + " " + back.style).c_str());
            // « FiraCodeNF-Med » et « -Reg » se lisent pareil : l'une des deux
            QCOMPARE(img::fontOfPostScript(installedPostScriptName(back.family, back.style)), parsed);
            QVERIFY2(missingTextFonts(back) == missingTextFonts(t), (family.toStdString() + " " + t.style + " " + name + " : " + back.family + " " + back.style).c_str());
            invented += parsed.first != family.toStdString();
        }
        if (!tried) QSKIP("toutes les polices portent le nom de leur famille");
        qDebug() << tried << "polices essayées, dont" << invented << "au nom de famille mal deviné";
        QVERIFY(installedPostScriptName("Introuvable", "Bold").empty());
        // Une police absente reste absente, et la chercher ne se sent pas à l'ouverture
        img::Document d(200, 100), opened(1, 1);
        img::TextContent t;
        t.text = "Titre";
        t.family = "Introuvable", t.style = "Bold";
        d.addLayer("Titre");
        d.layer(0).text = std::make_shared<const img::TextContent>(t);
        QVERIFY(psdfiles::write(path, d, error));
        QElapsedTimer clock;
        clock.start();
        QVERIFY(psdfiles::read(path, opened, error));
        qDebug() << "ouverture sans la police" << clock.elapsed() << "ms," << QFontDatabase::families().size() << "familles";
        QCOMPARE(opened.layer(0).text->family, std::string("Introuvable"));
    }

    // Un SVG dont une image ne se lit pas : dit à l'ouverture, refusé comme nouveau contenu d'un objet dynamique (PhotoCraft #16550)
    void incompleteSvgDoesNotReplaceContents445()
    {
        QTemporaryDir dir;
        QImage dot(2, 2, QImage::Format_RGB32);
        dot.fill(Qt::green);
        QByteArray png;
        QBuffer buffer(&png);
        QVERIFY(buffer.open(QIODevice::WriteOnly) && dot.save(&buffer, "PNG"));
        const auto svg = [](const QByteArray& data) {
            return "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\"20\" height=\"20\"><rect width=\"10\" height=\"10\" fill=\"red\"/>"
                   "<image width=\"5\" height=\"5\" xlink:href=\"data:image/png;base64," + data + "\"/></svg>";
        };
        const QByteArray good = svg(png.toBase64()), bad = svg("iVBORw0KGgo=");
        save(dir.filePath("bon.svg"), good);
        save(dir.filePath("bon.svgz"), gzip(good));
        save(dir.filePath("casse.svg"), bad);
        save(dir.filePath("casse.svgz"), gzip(bad));
        MainWindow w;
        w.show();
        Session* s = w.newDocument(40, 40, false)->session();
        s->doc().activeLayer()->pixels.fillRect({5, 5, 20, 20}, {0, 0, 200, 255});
        s->commit(QStringLiteral("Carré"));
        QVERIFY(w.convertToSmartObject());
        const auto contents = s->doc().activeLayer()->smart->contents;
        const int steps = s->history().index();
        for (const char* name : {"casse.svg", "casse.svgz"}) {
            QString said;
            answerBox(&said);
            QVERIFY(!w.replaceSmartContents(dir.filePath(QLatin1String(name))));
            QVERIFY2(said.contains(QStringLiteral("image de ce SVG")), qPrintable(said));
            QVERIFY(s->doc().activeLayer()->smart->contents == contents);
            QCOMPARE(s->history().index(), steps);
            img::Document opened(1, 1);
            QString error;
            QStringList notes;
            QVERIFY(imageio::read(dir.filePath(QLatin1String(name)), {}, opened, error, nullptr, &notes));
            QVERIFY(notes.size() == 1 && notes.front().contains(QStringLiteral("SVG")));
        }
        for (const char* name : {"bon.svg", "bon.svgz"}) {
            img::Document opened(1, 1);
            QString error;
            QStringList notes;
            QVERIFY(imageio::read(dir.filePath(QLatin1String(name)), {}, opened, error, nullptr, &notes));
            QVERIFY(notes.isEmpty());
            QVERIFY(w.replaceSmartContents(dir.filePath(QLatin1String(name))));
            QVERIFY(s->doc().activeLayer()->smart->contents != contents);
        }
        s->setUnsaved(false);
    }

    // Des milliers de groupes emboîtés dans un fichier Krita : une erreur, pas un débordement de la pile (PhotoCraft #9419)
    void deeplyNestedKritaFile445()
    {
        std::string xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><DOC><IMAGE name=\"a\" width=\"8\" height=\"8\" colorspacename=\"RGBA\"><layers>";
        constexpr int kLevels = 8000;
        for (int i = 0; i < kLevels; ++i) xml += "<layer nodetype=\"grouplayer\" name=\"g\"><layers>";
        for (int i = 0; i < kLevels; ++i) xml += "</layers></layer>";
        xml += "</layers></IMAGE></DOC>";
        const std::string mime = "application/x-krita";
        img::ZipWriter z;
        z.add("mimetype", {mime.begin(), mime.end()}, true);
        z.add("maindoc.xml", {xml.begin(), xml.end()}, false);
        const std::vector<uint8_t> file = z.finish();
        img::Document doc(1, 1);
        QString error;
        QStringList warnings;
        bool read = true;
        // Un fil de travail a une pile plus courte que le principal
        const std::unique_ptr<QThread> thread(QThread::create([&] { read = krafile::decode(QByteArray(reinterpret_cast<const char*>(file.data()), qsizetype(file.size())), doc, error, &warnings); }));
        thread->setStackSize(1 << 20);
        thread->start();
        QVERIFY(thread->wait(60000));
        QVERIFY(!read);
        QVERIFY2(error.contains(QStringLiteral("imbriqués")), qPrintable(error));
    }
};

static const UiTestsIn<UiTest445Calques> registered;
#include "test_445_calques.moc"
