#include "common.h"

#include "../../src/core/zip.h"
#include "../../src/ui/clipsvg.h"
#include "../../src/ui/homescreen.h"
#include "../../src/ui/imageio.h"
#include "../../src/ui/krafile.h"
#include "../../src/ui/orafile.h"
#include "../../src/ui/psdfiles.h"
#include "mainwindow_p.h"

#include <zlib.h>

// Un SVG piégé, de quelques lignes, se répète des millions de fois : refusé partout où Qt le lirait, lot 474
class UiTest474Calques : public UiTests {
    Q_OBJECT

    static QByteArray svg(const QByteArray& inside)
    {
        return "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\"40\" height=\"20\">" + inside + "</svg>";
    }
    // Des groupes qui montrent dix fois le précédent ; shown : combien de fois se montre le dernier
    static QByteArray uses(int levels, int shown = 1)
    {
        QByteArray s = "<defs><g id=\"a0\"><rect width=\"2\" height=\"2\" fill=\"#ff0000\"/></g>";
        for (int i = 1; i <= levels; ++i) s += "<g id=\"a" + QByteArray::number(i) + "\">" + QByteArray("<use xlink:href=\"#a" + QByteArray::number(i - 1) + "\"/>").repeated(10) + "</g>";
        return svg(s + "</defs>" + QByteArray("<use xlink:href=\"#a" + QByteArray::number(levels) + "\"/>").repeated(shown));
    }
    static QByteArray image(const QByteArray& data, const QByteArray& type = "image/svg+xml")
    {
        return svg("<image width=\"40\" height=\"20\" xlink:href=\"data:" + type + ";base64," + data.toBase64() + "\"/>");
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
    // Sept niveaux : 10 secondes environ dans Qt. L'essai échoue sans la garde, au lieu de ne pas finir
    static QByteArray trap() { return uses(7); }
    static QByteArray plain() { return svg("<rect width=\"40\" height=\"20\" fill=\"#ff0000\"/>"); }
    static QString told() { return QStringLiteral("se répète trop de fois"); }
    static QByteArray packed(const std::vector<std::pair<const char*, QByteArray>>& files)
    {
        img::ZipWriter z;
        for (const auto& [name, data] : files) z.add(name, {data.begin(), data.end()}, true);
        const std::vector<uint8_t> all = z.finish();
        return QByteArray(reinterpret_cast<const char*>(all.data()), qsizetype(all.size()));
    }

private slots:
    void init() { QSettings().clear(); }
    void cleanup()
    {
        QSettings().clear();
        QApplication::clipboard()->clear();
    }

    // Les formes du piège : renvois, motifs, masques, repères, feuille de style, SVG mis dans une image, compressé, autre encodage
    void svgTraps()
    {
        const auto chain = [](const char* tag, const char* size, const QByteArray& use, const QByteArray& css = {}) {
            QByteArray s = "<defs>";
            if (!css.isEmpty()) {
                s += "<style>";
                for (int i = 0; i < 12; ++i) s += QByteArray(css).replace('@', QByteArray::number(i));
                s += "</style>";
            }
            for (int i = 0; i < 12; ++i)
                s += "<" + QByteArray(tag) + " id=\"p" + QByteArray::number(i) + "\" " + size + ">" +
                     QByteArray("<path d=\"M0 0h1h1h1h1h1h1h1h1h1z\" " + (i ? QByteArray(use).replace('@', QByteArray::number(i - 1)) : QByteArray()) + "/>").repeated(10) + "</" + tag + ">";
            return svg(s + "</defs><path d=\"M0 0h40v20h-40z\" " + QByteArray(use).replace('@', "11") + "/>");
        };
        const char *tile = "patternUnits=\"userSpaceOnUse\" width=\"4\" height=\"4\"", *whole = "maskUnits=\"userSpaceOnUse\" width=\"40\" height=\"20\"";
        QByteArray twice = uses(12);
        twice.replace("</defs>", "<g id=\"a12\"/></defs>"); // Qt garde le premier du même nom
        const std::vector<std::pair<const char*, QByteArray>> traps{
            {"use", uses(12)},
            {"href", QByteArray(uses(12)).replace("xlink:href", "href")},
            {"doublon", twice},
            {"motif", chain("pattern", tile, "fill=\"url(#p@)\"")},
            {"style", chain("pattern", tile, "style=\"stroke:none; fill : url('#p@')\"")},
            {"échappement", chain("pattern", tile, "style=\"fill:url(\\23p@)\"")},
            {"masque", chain("mask", whole, "mask=\"url(#p@)\"")},
            {"repère", chain("marker", "markerWidth=\"4\" markerHeight=\"4\"", "marker-mid=\"url(#p@)\"")},
            {"classe", chain("pattern", tile, "class=\"x c@\"", "g .c@, .autre { fill: url(#p@) }")},
            {"image", image(uses(12))},
            {"image d'image", image(image(uses(12)))},
            {"image compressée", image(gzip(uses(12)))},
            {"image mal nommée", image(uses(12), "image/png")},
            {"svgz", gzip(uses(12))},
            {"utf-16", "\xFF\xFE" + QByteArray(reinterpret_cast<const char*>(QString::fromUtf8(uses(12)).utf16()), uses(12).size() * 2)},
        };
        QTemporaryDir dir;
        for (const auto& [name, bytes] : traps) {
            QVERIFY2(bytes.size() < 40'000, name);
            QElapsedTimer clock;
            clock.start();
            const QString why = imageio::svgTrap(bytes);
            QVERIFY2(clock.elapsed() < 5000 * kPatience, name);
            QVERIFY2(why.contains(told()), name);
            const QString path = dir.filePath(QStringLiteral("piège.svg"));
            QVERIFY(writeText(path, bytes));
            img::Document doc(1, 1);
            QString error;
            QVERIFY2(!imageio::read(path, {}, doc, error) && error == why, name);
        }
    }

    // Ce qui passe : juste sous la limite, et les dessins ordinaires, aussi grands soient-ils
    void ordinarySvgs()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("dessin.svg"));
        const auto opens = [&](const QByteArray& bytes) {
            img::Document doc(1, 1);
            QString error;
            if (!writeText(path, bytes) || !imageio::read(path, {}, doc, error)) return error.isEmpty() ? QStringLiteral("?") : error;
            return doc.width() == 40 && imageio::filePreview(doc).pixelColor(1, 1) == QColor(255, 0, 0) ? QString() : QStringLiteral("dessin faux");
        };
        // 700 000 éléments passent, un peu plus d'un million non
        QCOMPARE(opens(uses(5)), QString());
        QVERIFY(imageio::svgTrap(uses(5, 2)).contains(told()));
        QCOMPARE(opens(image(plain())), QString());
        QCOMPARE(opens(gzip(plain())), QString());

        const QByteArray pattern = "<defs><pattern id=\"p\" patternUnits=\"userSpaceOnUse\" width=\"4\" height=\"4\">" + QByteArray("<rect width=\"4\" height=\"4\" fill=\"red\"/>").repeated(12) +
                                   "</pattern><marker id=\"m\" markerWidth=\"4\" markerHeight=\"4\"><circle r=\"1\"/></marker><linearGradient id=\"l\">" +
                                   QByteArray("<stop offset=\"0\"/>").repeated(30) + "</linearGradient></defs>";
        QByteArray far = "M0 0";
        for (int i = 0; i < 60'000; ++i) far += "l.5 .25";
        const std::vector<std::pair<const char*, QByteArray>> big{
            {"carte à motifs", pattern + QByteArray("<rect width=\"9\" height=\"9\" fill=\"url(#p)\" stroke=\"url(#l)\"/>").repeated(60'000)},
            {"symboles", "<defs><g id=\"arbre\">" + QByteArray("<path d=\"M0 0h1v1z\"/>").repeated(40) + "</g></defs>" + QByteArray("<use xlink:href=\"#arbre\" x=\"5\"/>").repeated(20'000)},
            {"trajet à points", pattern + "<path d=\"" + far + "\" marker-mid=\"url(#m)\"/>"},
            {"flèche d'Inkscape", pattern + QByteArray("<path d=\"" + far.first(40'000) + "\" style=\"marker-end:url(#m);fill:url(#l)\"/>").repeated(50)},
            {"image répétée", "<defs><image id=\"i\" xlink:href=\"data:image/png;base64," + QByteArray(3'000'000, 'A') + "\"/></defs>" + QByteArray("<use xlink:href=\"#i\"/>").repeated(500)},
        };
        for (const auto& [name, inside] : big) QVERIFY2(imageio::svgTrap(svg(inside)).isEmpty(), name);
        for (const char* other : {"", "<", "\x89PNG\r\n", "\x1f\x8b", "GIF89a", "<html><body>", "   "}) QVERIFY2(imageio::svgTrap(other).isEmpty(), other);

        // Une bombe compressée : 64 Mio une fois décompressée, au plus
        const QByteArray open = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"20\">", close = "<rect width=\"40\" height=\"20\" fill=\"#ff0000\"/></svg>";
        const auto padded = [&](qsizetype size) { return gzip(open + QByteArray(size - open.size() - close.size(), ' ') + close); };
        const QByteArray most = padded(64 << 20), more = padded((66 << 20));
        QVERIFY(more.size() < 200'000);
        QCOMPARE(opens(most), QString());
        QVERIFY(opens(more).contains(QStringLiteral("64 Mio")));
        QCOMPARE(imageio::plainSvg(gzip(plain())), plain());
    }

    // Ouvrir, Importer et incorporer ou lié, glisser-déposer, pile, Remplacer le contenu, presse-papiers
    void svgTrapsInWindow()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("piège.svg")), good = dir.filePath(QStringLiteral("bon.svg"));
        QVERIFY(writeText(path, trap()) && writeText(good, plain()));
        MainWindow w;
        w.show();
        QString said;
        const auto refused = [&](const char* what, const std::function<void()>& run) {
            said.clear();
            auto* timer = new QTimer(&w);
            timer->callOnTimeout(&w, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                said += box->text() + box->informativeText() + box->detailedText();
                box->accept();
            });
            timer->start(10);
            run();
            delete timer;
            if (!said.contains(told())) qWarning("%s : %s", what, qPrintable(said));
            return said.contains(told());
        };
        QVERIFY(refused("Ouvrir", [&] { w.openFile(path); }));
        QCOMPARE(w.findChild<DocumentArea*>()->count(), 0);
        QVERIFY(refused("Déposer", [&] {
            QMimeData data;
            data.setUrls({QUrl::fromLocalFile(path)});
            QDragEnterEvent enter(w.rect().center(), Qt::CopyAction, &data, Qt::LeftButton, {});
            QApplication::sendEvent(&w, &enter);
            QDropEvent drop(QPointF(w.rect().center()), Qt::CopyAction, &data, Qt::LeftButton, {});
            QApplication::sendEvent(&w, &drop);
            QTest::qWait(50);
        }));
        QCOMPARE(w.findChild<DocumentArea*>()->count(), 0);

        Session* s = w.newDocument(100, 80, true)->session();
        for (const bool linked : {false, true}) QVERIFY(refused(linked ? "Importer et lier" : "Importer et incorporer", [&] { w.placeFile(linked, path); }));
        QCOMPARE(s->doc().layerCount(), 1);
        QVERIFY(w.convertToSmartObject());
        const auto contents = s->doc().activeLayer()->smart->contents;
        QVERIFY(refused("Remplacer le contenu", [&] { QVERIFY(!w.replaceSmartContents(path)); }));
        QVERIFY(s->doc().activeLayer()->smart->contents == contents);

        // Le presse-papiers : un dessin, un fichier copié, ou un SVG offert comme image
        const auto put = [&](const std::function<void(QMimeData*)>& fill) {
            auto* data = new QMimeData;
            fill(data);
            QApplication::clipboard()->setMimeData(data);
        };
        put([&](QMimeData* d) { d->setData(QStringLiteral("image/svg+xml"), trap()); });
        QVERIFY(clipsvg::copied(QApplication::clipboard()->mimeData()).svg.isEmpty());
        QImage red(8, 8, QImage::Format_RGB32);
        red.fill(Qt::red);
        for (const bool trapped : {false, true}) {
            put([&](QMimeData* d) {
                d->setData(QStringLiteral("image/svg"), trapped ? trap() : plain());
                d->setImageData(red);
            });
            QCOMPARE(mainwindow::copiedImage().isNull(), trapped);
        }
        QVERIFY(refused("Pile", [&] { w.loadFilesIntoStack({good, path}, false); }));
        w.dropDocuments();
    }

    // Un SVG à la place du contenu d'un PSD, d'un calque OpenRaster ou de l'image d'un document Krita
    void svgTrapsInDocuments()
    {
        QTemporaryDir dir;
        QString error;
        for (const bool trapped : {false, true}) {
            const QByteArray inside = trapped ? trap() : plain();
            img::Document doc(1, 1);
            QStringList notes;

            const QByteArray stack = "<?xml version=\"1.0\"?><image w=\"40\" h=\"20\"><stack><layer name=\"a\" src=\"data/a.png\"/></stack></image>";
            const bool ora = orafile::decode(packed({{"mimetype", "image/openraster"}, {"stack.xml", stack}, {"data/a.png", inside}}), doc, error, &notes);
            QVERIFY2(ora != trapped, qPrintable(error));
            if (trapped) QVERIFY2(error.contains(told()) && error.contains(QStringLiteral("a.png")), qPrintable(error));

            const QByteArray main = "<DOC><IMAGE name=\"c\" width=\"40\" height=\"20\" colorspacename=\"CMYKA\"><layers/></IMAGE></DOC>";
            const bool kra = krafile::decode(packed({{"mimetype", "application/x-krita"}, {"maindoc.xml", main}, {"mergedimage.png", inside}}), doc, error, &notes);
            QVERIFY2(kra != trapped, qPrintable(error));

            // Le contenu d'un objet dynamique est remplacé dans le fichier par le SVG, à la même longueur
            img::Document bits(80, 80);
            bits.addLayer("Bruit");
            for (int y = 0; y < 80; ++y)
                for (int x = 0; x < 80; ++x) bits.layer(0).pixels.fillRect({x, y, 1, 1}, {uint8_t(x * 37 + y * 11), uint8_t(x * y), uint8_t(x ^ (y * 5)), 255});
            img::Document host(80, 80);
            QVERIFY(host.insertLayers({img::smartLayerFromDocument(bits, "Objet", "contenu.psb", {}, {}, {}, &host.color)}));
            const QString path = dir.filePath(QStringLiteral("objet.psd"));
            QVERIFY2(psdfiles::write(path, host, error, nullptr, true), qPrintable(error));
            QByteArray psd = readBytes(path);
            const qsizetype at = psd.indexOf("8BPS", 4);
            QVERIFY(at > 0);
            qsizetype size = 0;
            for (qsizetype back = 8; back < 40 && size == 0; ++back) {
                quint64 n = 0;
                for (int k = 0; k < 8; ++k) n = n << 8 | uint8_t(psd[at - back + k]);
                if (n > 1000 && n <= quint64(psd.size() - at)) size = qsizetype(n);
            }
            QVERIFY2(size > inside.size(), qPrintable(QStringLiteral("%1 octets").arg(size)));
            psd.replace(at, size, inside.leftJustified(size, ' '));
            QVERIFY(writeText(path, psd));
            img::Document back(1, 1);
            QVERIFY2(psdfiles::read(path, back, error, &notes), qPrintable(error));
            const img::Layer& l = back.layer(back.layerCount() - 1);
            const bool read = l.smart && l.smart->contents && l.smart->contents->width() == 40;
            QCOMPARE(read, !trapped);
        }
    }

    // La vignette d'un fichier récent
    void svgTrapsInHome()
    {
        QTemporaryDir dir;
        HomeScreen home;
        auto* model = home.findChild<QListView*>(QStringLiteral("homeGrid"))->model();
        for (const bool trapped : {false, true})
            for (const bool small : {false, true}) {
                const QString path = dir.filePath(QStringLiteral("%1%2.svg%3").arg(trapped).arg(small).arg(small ? "z" : ""));
                const QByteArray bytes = trapped ? trap() : plain();
                QVERIFY(writeText(path, small ? gzip(bytes) : bytes));
                home.setRecent({path}, {}, {});
                QTRY_VERIFY_WITH_TIMEOUT(model->index(0, 3).data().toString() != QStringLiteral("—"), 60000);
                QCOMPARE(model->index(0, 0).data(Qt::DecorationRole).value<QPixmap>().isNull(), trapped);
            }
    }

    // imagine-cli et le pilotage externe : le refus dit pourquoi, les autres fichiers du lot se font
    void svgTrapsInCli()
    {
        QTemporaryDir dir;
        const auto at = [&](const char* n) { return dir.filePath(QString::fromUtf8(n)); };
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("lot")) && QDir(dir.path()).mkdir(QStringLiteral("w")));
        QVERIFY(writeText(at("lot/a.svg"), trap()) && writeText(at("lot/b.svg"), plain()));
        CliRun r = imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("lot/a.svg"), QStringLiteral("a.png")});
        QVERIFY2(r.code != 0 && r.err.contains(told()), qPrintable(r.err));
        QVERIFY(!QFileInfo::exists(at("a.png")));
        r = imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("lot/b.svg"), QStringLiteral("b.png")});
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QVERIFY(writeText(at("act.json"), "[[\"image.adjustments.invert\",{}]]"));
        r = imagineCli(dir.path(), {QStringLiteral("batch"), QStringLiteral("--actions=act.json"), QStringLiteral("--in=lot"), QStringLiteral("--out=o")});
        QVERIFY2(r.code == 1 && (r.out + r.err).contains(told()), qPrintable(r.out + r.err));
        QVERIFY(QFileInfo::exists(at("o/b.psd")) && !QFileInfo::exists(at("o/a.psd")));

        Piloted s({QStringLiteral("serve"), QStringLiteral("--automation-read-root"), at("lot"), QStringLiteral("--automation-write-root"), at("w")});
        const QString path = QStringLiteral("path");
        s.result("doc.open", {{path, QStringLiteral("b.svg")}});
        for (const char* how : {"doc.open", "doc.place"}) {
            const QJsonObject no = s.ask(how, {{path, QStringLiteral("a.svg")}});
            QVERIFY2(!no.value(QLatin1String("ok")).toBool() && no.value(QLatin1String("error")).toString().contains(told()), qPrintable(no.value(QLatin1String("error")).toString()));
        }
    }

    // Ouvrir en tant qu'objet dynamique prend plusieurs fichiers : un document chacun, dans l'ordre choisi, même si l'un ne se lit pas
    void openSeveralAsSmartObjects()
    {
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([previous] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
        QTemporaryDir dir;
        QImage image(12, 8, QImage::Format_RGB32);
        image.fill(Qt::green);
        QVERIFY(image.save(dir.filePath(QStringLiteral("b.png"))) && image.save(dir.filePath(QStringLiteral("a.png"))) && writeText(dir.filePath(QStringLiteral("c.png")), "rien"));
        QSettings().setValue(QStringLiteral("files/lastDir"), dir.path());
        MainWindow w;
        w.show();
        int refused = 0;
        bool several = false;
        QTimer timer;
        timer.callOnTimeout(&w, [&] {
            QWidget* top = QApplication::activeModalWidget();
            if (auto* dlg = qobject_cast<QFileDialog*>(top)) {
                several = dlg->fileMode() == QFileDialog::ExistingFiles;
                dlg->findChild<QLineEdit*>()->setText(QStringLiteral("\"b.png\" \"c.png\" \"a.png\""));
                dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Open)->click();
                if (dlg->isVisible()) dlg->reject();
            } else if (auto* box = qobject_cast<QMessageBox*>(top)) {
                refused += box->text().contains(QStringLiteral("c.png"));
                box->accept();
            }
        });
        timer.start(20);
        w.command(QStringLiteral("file.openAsSmartObject"))->trigger();
        timer.stop();
        QVERIFY(several);
        QCOMPARE(refused, 1);
        auto* area = w.findChild<DocumentArea*>();
        QCOMPARE(area->count(), 2);
        QStringList titles;
        for (int i = 0; i < area->count(); ++i) {
            const Session* s = qobject_cast<CanvasWidget*>(area->documentAt(i))->session();
            titles << s->title();
            QVERIFY(s->doc().layerCount() == 1 && s->doc().layer(0).smart);
        }
        QCOMPARE(titles, (QStringList{QStringLiteral("b-1"), QStringLiteral("a-1")}));
        w.dropDocuments();
    }
};

static const UiTestsIn<UiTest474Calques> registered;
#include "test_474_calques.moc"
