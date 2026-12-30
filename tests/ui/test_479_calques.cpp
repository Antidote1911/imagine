#include "common.h"

#include "../../src/core/parallel.h"
#include "../../src/ui/clipsvg.h"
#include "../../src/ui/imageio.h"
#include "../../src/ui/lensbatch.h"
#include "../../src/ui/orafile.h"
#include "mainwindow_p.h"

#include <QProgressDialog>

// Un SVG qui n'en finit pas de se dessiner rend la main, et les chemins qui lisent un SVG le refusent tous, lot 479
class UiTest479Calques : public UiTests {
    Q_OBJECT

    static QByteArray svg(const QByteArray& inside) { return "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\"40\" height=\"20\">" + inside + "</svg>"; }
    static QByteArray plain() { return svg("<rect width=\"40\" height=\"20\" fill=\"#ff0000\"/>"); }
    // Quelques éléments seulement, mais des masques de 64 millions de pixels sur une page de 40 × 20 : une demi-seconde chacun
    static QByteArray slow(int masks = 20)
    {
        return svg("<defs><mask id=\"m\" maskUnits=\"userSpaceOnUse\" width=\"8000\" height=\"8000\"><rect width=\"8000\" height=\"8000\" fill=\"white\"/></mask></defs>" +
                   QByteArray("<rect width=\"8000\" height=\"8000\" fill=\"red\" mask=\"url(#m)\"/>").repeated(masks));
    }
    // Refusé par la garde (lot 474) ; sans elle, dix secondes dans Qt
    static QByteArray trap()
    {
        QByteArray s = "<defs><g id=\"a0\"><rect width=\"2\" height=\"2\"/></g>";
        for (int i = 1; i <= 7; ++i) s += "<g id=\"a" + QByteArray::number(i) + "\">" + QByteArray("<use xlink:href=\"#a" + QByteArray::number(i - 1) + "\"/>").repeated(10) + "</g>";
        return svg(s + "</defs><use xlink:href=\"#a7\"/>");
    }
    static QString told() { return QStringLiteral("se répète trop de fois"); }
    static bool settled(int left = 0)
    {
        QElapsedTimer clock;
        clock.start();
        while (imageio::svgLeft() > left && clock.elapsed() < 120'000 * kPatience) QThread::msleep(20);
        return imageio::svgLeft() <= left;
    }

private slots:
    void init()
    {
        QSettings().clear();
        QVERIFY(settled());
    }
    void cleanup()
    {
        imageio::svgSeconds = 300;
        QVERIFY(settled()); // rien ne doit se dessiner encore quand le programme d'essai se termine
        QSettings().clear();
    }

    // L'arrêt d'un calcul et le délai rendent la main tout de suite, alors que Qt dessine encore
    void svgGivesBack()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("lent.svg"));
        QVERIFY(writeText(path, slow()));
        QVERIFY(imageio::svgTrap(slow()).isEmpty());
        img::Document doc(1, 1);
        QString error;
        {
            std::atomic<bool> stop{false};
            std::thread later([&] {
                QThread::msleep(200);
                stop = true;
            });
            const auto joined = qScopeGuard([&] { later.join(); });
            const img::CancelScope scope(&stop);
            QElapsedTimer clock;
            clock.start();
            bool cancelled = false;
            try {
                imageio::read(path, {}, doc, error);
            } catch (const img::Cancelled&) {
                cancelled = true;
            }
            QVERIFY(cancelled);
            QVERIFY2(clock.elapsed() < 2000 * kPatience, qPrintable(QString::number(clock.elapsed())));
            QCOMPARE(imageio::svgLeft(), 1);
        }
        imageio::svgSeconds = 1;
        QVERIFY(!imageio::read(path, {}, doc, error));
        QVERIFY2(error.contains(QStringLiteral("trop de temps")), qPrintable(error));
        QString why;
        QVERIFY(clipsvg::pixels(slow(), &why).isNull() && why == error);
        QVERIFY(!clipsvg::shape(slow(), &why)); // ses masques n'ont pas de tracé, que la lecture finisse ou non
        QVERIFY(imageio::svgLeft() >= 2);
    }

    // Quatre dessins laissés au plus ; ensuite, tout se lit de nouveau
    void svgLeftAreBounded()
    {
        imageio::svgSeconds = 1;
        QString error;
        for (int i = 0; i < 4; ++i) QVERIFY(imageio::svgImage(slow(12), error).isNull());
        if (imageio::svgLeft() == 4) { // sinon, l'un d'eux a déjà fini
            QVERIFY(imageio::svgImage(plain(), error).isNull());
            QVERIFY2(error.contains(QStringLiteral("se terminent encore")), qPrintable(error));
        }
        QVERIFY(settled());
        QCOMPARE(imageio::svgImage(plain(), error).pixelColor(3, 3), QColor(Qt::red));
    }

    // Un dessin ordinaire a les pixels, la taille et la densité que Qt lui donne
    void svgAsBefore()
    {
        const QByteArray art = svg("<defs><linearGradient id=\"g\"><stop offset=\"0\" stop-color=\"#0af\"/><stop offset=\"1\" stop-color=\"#f30\" stop-opacity=\".4\"/></linearGradient>"
                                   "<mask id=\"m\"><circle cx=\"20\" cy=\"10\" r=\"9\" fill=\"white\"/></mask></defs>"
                                   "<ellipse cx=\"20\" cy=\"10\" rx=\"15\" ry=\"7\" fill=\"url(#g)\" stroke=\"#123\" mask=\"url(#m)\"/><text x=\"2\" y=\"15\" font-size=\"9\">Été</text>");
        for (const QSize size : {QSize(), QSize(133, 57)}) {
            QBuffer buffer;
            buffer.setData(art);
            QVERIFY(buffer.open(QIODevice::ReadOnly));
            QImageReader reader(&buffer);
            if (!size.isEmpty()) reader.setScaledSize(size);
            const QImage wanted = reader.read();
            QString error;
            const QImage got = imageio::svgImage(art, error, [size](QSize) { return size; });
            QVERIFY(!wanted.isNull() && got == wanted && got.dotsPerMeterX() == wanted.dotsPerMeterX() && error.isEmpty());
        }
        QCOMPARE(imageio::svgLeft(), 0);
    }

    // Dans la fenêtre, une boîte propose d'arrêter ; les octets d'un calque OpenRaster passent par là aussi
    void svgCancelledInWindow()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("lent.svg"));
        QVERIFY(writeText(path, slow(30)));
        MainWindow w;
        w.show();
        int stopped = 0;
        QTimer timer;
        timer.callOnTimeout(&w, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) return box->accept();
            for (QWidget* top : QApplication::topLevelWidgets())
                if (auto* box = qobject_cast<QProgressDialog*>(top); box && box->isVisible() && !box->wasCanceled()) box->cancel(), ++stopped;
        });
        timer.start(20);
        QElapsedTimer clock;
        clock.start();
        w.openFile(path);
        QVERIFY2(clock.elapsed() < 4000 * kPatience, qPrintable(QString::number(clock.elapsed())));
        QCOMPARE(stopped, 1);
        QCOMPARE(w.findChild<DocumentArea*>()->count(), 0);
        w.newDocument(60, 40, true);
        clock.restart();
        w.placeFile(false, path);
        QVERIFY2(clock.elapsed() < 4000 * kPatience, qPrintable(QString::number(clock.elapsed())));
        QCOMPARE(stopped, 2);
        QCOMPARE(w.currentSession()->doc().layerCount(), 1);
        QVERIFY(imageio::svgLeft() > 0);
        QVERIFY(writeText(path, plain()));
        w.placeFile(false, path);
        QCOMPARE(w.currentSession()->doc().layerCount(), 2);
        w.dropDocuments();
    }

    // Processeur d'images et Correction de l'objectif par lots : le piège est refusé, le dessin d'à côté se fait
    void svgTrapsInBatches()
    {
        QTemporaryDir in, out;
        QVERIFY(writeText(in.filePath(QStringLiteral("a.svg")), trap()) && writeText(in.filePath(QStringLiteral("b.svg")), plain()));
        MainWindow w;
        ImageProcessorSettings st;
        st.useOpen = false;
        st.inputDir = in.path();
        st.sameLocation = false;
        st.outputDir = out.path();
        QStringList written, errors;
        processImages(st, w.processorSources(st), written, errors);
        QVERIFY2(errors.size() == 1 && errors.front().contains(told()) && errors.front().contains(QStringLiteral("a.svg")), qPrintable(errors.join(u'\n')));
        QVERIFY(written.size() == 1 && qRed(QImage(out.filePath(QStringLiteral("JPEG/b.jpg"))).pixel(20, 10)) > 240);

        QTemporaryDir lens;
        LensBatchSettings batch;
        batch.input = in.path();
        batch.output = lens.path();
        written.clear(), errors.clear();
        runLensBatch(batch, written, errors);
        QVERIFY2(errors.size() == 1 && errors.front().contains(told()) && errors.front().contains(QStringLiteral("a.svg")), qPrintable(errors.join(u'\n')));
        QCOMPARE(written.size(), 1);
    }

    // Charger une texture de la Galerie de filtres
    void svgTrapsAsTexture()
    {
        QTemporaryDir dir;
        const QString bad = dir.filePath(QStringLiteral("a.svg")), good = dir.filePath(QStringLiteral("b.svg"));
        QVERIFY(writeText(bad, trap()) && writeText(good, plain()));
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([previous] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        w.newDocument(60, 40, true);
        bool ran = false;
        QString said;
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { dialog->reject(); });
            auto* box = dialog->findChild<QComboBox*>("galleryFilter");
            QVERIFY(box);
            box->setCurrentText(QStringLiteral("Placage de texture"));
            emit box->activated(box->currentIndex());
            auto* choice = dialog->findChild<QComboBox*>("gallery_texture");
            auto* button = dialog->findChild<QPushButton*>("galleryLoadTexture");
            QVERIFY(choice && button);
            for (const QString& file : {bad, good}) {
                QTimer timer;
                timer.callOnTimeout(dialog, [&] {
                    QWidget* top = QApplication::activeModalWidget();
                    if (auto* message = qobject_cast<QMessageBox*>(top)) said += message->text(), message->accept();
                    else if (auto* picker = qobject_cast<QFileDialog*>(top)) {
                        picker->findChild<QLineEdit*>("fileNameEdit")->setText(file);
                        QMetaObject::invokeMethod(picker, "accept");
                    }
                });
                timer.start(30);
                button->click();
                QCOMPARE(choice->count(), file == bad ? 4 : 5);
            }
            ran = true;
        });
        w.command(QStringLiteral("filter.filterGallery"))->trigger();
        QVERIFY(ran);
        QVERIFY2(said.contains(told()), qPrintable(said));
        w.dropDocuments();
    }

    // Le fichier d'un objet lié devient un piège : la commande le dit, la mise à jour automatique garde l'ancien contenu
    void svgTrapsInLinks()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("lien.svg"));
        QVERIFY(writeText(path, plain()));
        MainWindow w;
        w.show();
        Session* s = w.newDocument(60, 40, true)->session();
        w.placeFile(true, path);
        w.currentCanvas()->commitTransform();
        QCOMPARE(s->doc().layerCount(), 2);
        const auto contents = [&] { return s->doc().activeLayer()->smart->contents; };
        const auto before = contents();
        QVERIFY(before && !s->doc().activeLayer()->smart->linkedPath.empty());
        QString said;
        QTimer timer;
        timer.callOnTimeout(&w, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) said += box->text(), box->accept();
        });
        timer.start(20);
        QVERIFY(writeText(path, trap()));
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::ReadWrite) && f.setFileTime(QDateTime::currentDateTime().addSecs(5), QFileDevice::FileModificationTime));
        }
        QElapsedTimer clock;
        clock.start();
        QTest::qWait(5000); // l'application regarde ses liens toutes les deux secondes
        QVERIFY(clock.elapsed() < 8000 * kPatience);
        QVERIFY(contents() == before);
        said.clear();
        w.updateLinkedContent(false);
        QVERIFY2(said.contains(told()), qPrintable(said));
        QVERIFY(contents() == before);
        QVERIFY(writeText(path, svg("<rect width=\"40\" height=\"20\" fill=\"#0000ff\"/>")));
        w.updateLinkedContent(false);
        QVERIFY(contents() != before);
        QCOMPARE(imageio::filePreview(*contents()).pixelColor(3, 3), QColor(Qt::blue));
        w.dropDocuments();
    }

    // Fenêtre › Disposition : une fenêtre flottante est une fenêtre du système (PhotoCraft, document_windows)
    void floatingWindowsLeaveTheMain()
    {
        MainWindow w;
        w.resize(900, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        DocumentArea* area = w.documentArea();
        CanvasWidget *a = w.newDocument(300, 200, true), *b = w.newDocument(200, 200, true);
        const auto run = [&](const char* id) {
            w.command(QLatin1String(id))->trigger();
            QApplication::processEvents();
        };
        run("window.arrange.floatInWindow");
        QWidget* frame = area->floatingFrame(b);
        QVERIFY(frame && frame->isWindow() && frame->isVisible() && frame->windowType() == Qt::Tool);
        QVERIFY(frame->windowTitle().contains(area->tabs()->tabText(area->indexOf(b)))); // #24803
        QCOMPARE(a->window(), &w);
        // Tirée hors de la fenêtre principale, sa barre de titre reste sur l'écran
        const auto drag = [&](QPoint to) {
            const QPoint grip(30, 8);
            QWidget* on = frame->childAt(grip);
            const auto send = [&](QEvent::Type type, QPoint at) {
                QMouseEvent e(type, on->mapFromGlobal(at), at, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                              type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
                QCoreApplication::sendEvent(on, &e);
            };
            const QPoint from = frame->mapToGlobal(grip);
            send(QEvent::MouseButtonPress, from);
            for (int i = 1; i <= 5; ++i) send(QEvent::MouseMove, from + (to - from) * i / 5);
            send(QEvent::MouseButtonRelease, to);
            QApplication::processEvents();
        };
        const QRect screen = w.screen()->availableGeometry();
        w.move(screen.left() + screen.width() / 2 - w.width(), screen.top()); // il reste une moitié d'écran à sa droite
        QApplication::processEvents();
        const QPoint outside(w.geometry().right() - 40, screen.top() + 300);
        drag(outside);
        QVERIFY(!w.geometry().contains(frame->geometry()));
        QCOMPARE(frame->mapToGlobal(QPoint(30, 8)), outside);
        drag(screen.bottomRight() + QPoint(4000, 4000));
        QVERIFY(screen.contains(frame->mapToGlobal(QPoint(10, 10))));
        QVERIFY(area->isFloating(b));
        // Ses touches sont celles de la fenêtre principale
        frame->move(screen.center());
        w.setTool(Tool::Move);
        b->setFocus();
        QTest::keyClick(b, Qt::Key_B);
        QCOMPARE(w.tools().tool, Tool::Brush);
        // Un fichier déposé dessus s'y place
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("rouge.png"));
        QImage red(20, 20, QImage::Format_RGB32);
        red.fill(Qt::red);
        QVERIFY(red.save(path));
        area->tabs()->setCurrentIndex(area->indexOf(a));
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(path)});
        const QPoint at = b->mapTo(frame, b->rect().center());
        QDragEnterEvent enter(at, Qt::CopyAction, &mime, Qt::LeftButton, {});
        QApplication::sendEvent(frame, &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(QPointF(at), Qt::CopyAction, &mime, Qt::LeftButton, {});
        QApplication::sendEvent(frame, &drop);
        QTRY_COMPARE(w.currentCanvas(), b);
        QTRY_VERIFY(b->isTransforming());
        QTest::keyClick(b, Qt::Key_Escape);
        // Activée par le système, son document devient l'actif
        area->tabs()->setCurrentIndex(area->indexOf(a));
        QCOMPARE(w.currentCanvas(), a);
        w.activateWindow();
        QTRY_VERIFY(w.isActiveWindow());
        QTest::qWait(600); // plus rien ne vient d'Imagine
        frame->activateWindow();
        QTRY_COMPARE(w.currentCanvas(), b);
        // La fenêtre principale cachée cache les autres, et les remontre
        const QRect place = frame->geometry();
        w.hide();
        QVERIFY(!frame->isVisible());
        w.show();
        QTRY_VERIFY(frame->isVisible());
        QCOMPARE(frame->geometry(), place);
        // Ancrée, il n'en reste rien
        run("window.arrange.consolidateAllToTabs");
        QCOMPARE(b->window(), &w);
        QCOMPARE(area->floatingCount(), 0);
    }

    // Rendu à la barre d'onglets, le document flottant se montre : celui d'à côté ne reste pas devant lui
    void dockedDocumentIsShown()
    {
        MainWindow w;
        w.resize(900, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        DocumentArea* area = w.documentArea();
        CanvasWidget *a = w.newDocument(300, 200, true), *b = w.newDocument(200, 200, true);
        w.command(QStringLiteral("window.arrange.floatInWindow"))->trigger();
        QApplication::processEvents();
        QWidget* frame = area->floatingFrame(b);
        QVERIFY(frame && a->isVisible());
        const QPoint grip(30, 8);
        QWidget* on = frame->childAt(grip);
        const QPoint from = frame->mapToGlobal(grip), to = area->tabs()->tabBar()->mapToGlobal(area->tabs()->tabBar()->tabRect(area->indexOf(a)).center());
        const auto send = [&](QEvent::Type type, QPoint at) {
            QMouseEvent e(type, on->mapFromGlobal(at), at, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(on, &e);
        };
        send(QEvent::MouseButtonPress, from);
        for (int i = 1; i <= 5; ++i) send(QEvent::MouseMove, from + (to - from) * i / 5);
        send(QEvent::MouseButtonRelease, to);
        QApplication::processEvents();
        QCOMPARE(area->floatingCount(), 0);
        QCOMPARE(w.currentCanvas(), b);
        QVERIFY(b->isVisible());
        QVERIFY(!a->isVisible());
    }
};

static const UiTestsIn<UiTest479Calques> registered;
#include "test_479_calques.moc"
