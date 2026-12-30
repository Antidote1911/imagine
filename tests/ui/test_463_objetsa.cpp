#include "common.h"

#include "recovery.h"

#include <QDeadlineTimer>
#include <QThread>

class UiTest463ObjetsA : public UiTests {
    Q_OBJECT
    static void noise(img::Document& d)
    {
        QByteArray px(qsizetype(d.width()) * d.height() * 4, Qt::Uninitialized);
        quint32 v = 1;
        for (qsizetype i = 0; i < px.size(); ++i) px[i] = i % 4 == 3 ? char(255) : char((v = v * 1664525 + 1013904223) >> 24);
        d.layer(0).pixels.writeRect(d.bounds(), reinterpret_cast<const uint8_t*>(px.constData()), qsizetype(d.width()) * 4);
    }
    static void edit(Session* s, img::Rgba8 color)
    {
        s->doc().activeLayer()->pixels.fillRect({40, 50, 120, 90}, color);
        s->commit(QStringLiteral("Retouche"));
    }
    static void quiet(MainWindow& w)
    {
        w.recovery()->saveNow();
        QTRY_VERIFY(!w.recovery()->working());
    }
    static void copyFolder(const QString& from, const QString& to)
    {
        QVERIFY(QDir().mkpath(to));
        for (const QFileInfo& f : QDir(from).entryInfoList({QStringLiteral("*.imagine")}, QDir::Files)) QVERIFY(QFile::copy(f.filePath(), to + QLatin1Char('/') + f.fileName()));
    }

private slots:
    // Arrêt brutal entre la fin d'un enregistrement à part et la suppression de la copie de secours : au retour, la copie est plus
    // ancienne que le fichier. L'enregistrer demande d'abord, et annuler garde le fichier
    void olderCopyAsksBeforeReplacing463_data()
    {
        QTest::addColumn<bool>("unknown");
        QTest::newRow("version connue") << false;
        QTest::newRow("version inconnue") << true; // le fichier d'origine n'a pas pu être daté
    }
    void olderCopyAsksBeforeReplacing463()
    {
        QFETCH(bool, unknown);
        QTemporaryDir dir;
        const QString place = dir.filePath(QStringLiteral("Recovery")), crash = dir.filePath(QStringLiteral("arrêt")), path = dir.filePath(QStringLiteral("image.imagine"));
        const auto wait = qScopeGuard([] { MainWindow::saveWaitMs = 60000; });
        {
            MainWindow w;
            w.show();
            w.startRecovery(place);
            CanvasWidget* c = w.newDocument(900, 700, true);
            Session* s = c->session();
            QVERIFY(w.writeFile(c, path));
            if (unknown) s->setFileStamp(std::nullopt);
            edit(s, {250, 10, 20, 255});
            quiet(w);
            copyFolder(place, crash); // ce que le disque garde si le programme meurt ici
            edit(s, {10, 240, 30, 255});
            MainWindow::saveWaitMs = 0;
            w.command(QStringLiteral("file.save"))->trigger();
            QVERIFY(w.savingLate(s));
            QTRY_VERIFY(!w.savingLate() && !s->isModified());
            QTRY_VERIFY(!w.recovery()->working());
            w.dropDocuments();
        }
        const QByteArray newer = readBytes(path);
        MainWindow w;
        w.show();
        w.startRecovery(crash);
        QTRY_VERIFY(!w.recovery()->working());
        Session* s = w.currentSession();
        QVERIFY(s && s->path() == path && s->isModified());
        QCOMPARE(s->doc().layer(0).pixels.pixel(60, 60), (img::Rgba8{250, 10, 20, 255}));
        QVERIFY(s->changedOnDisk());
        int asked = 0;
        const auto answer = [&](bool replace) {
            QTimer::singleShot(100, &w, [&, replace] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                asked += box->objectName() == QLatin1String("changedOnDisk");
                replace ? box->defaultButton()->click() : box->reject();
            });
            w.command(QStringLiteral("file.save"))->trigger();
            QTRY_VERIFY(!w.savingLate());
        };
        answer(false);
        QCOMPARE(asked, 1);
        QCOMPARE(readBytes(path), newer);
        QVERIFY(s->isModified());
        answer(true);
        QCOMPARE(asked, 2);
        QVERIFY(!s->isModified() && readBytes(path) != newer);
    }

    // Retouché pendant l'écriture, puis copié avant sa fin : la copie apprend la version que l'enregistrement vient de poser, et le
    // retour ne la prend pas pour celle d'une autre application
    void copyLearnsTheSavedVersion463()
    {
        QTemporaryDir dir;
        const QString place = dir.filePath(QStringLiteral("Recovery")), crash = dir.filePath(QStringLiteral("arrêt")), path = dir.filePath(QStringLiteral("image.imagine"));
        const auto wait = qScopeGuard([] { MainWindow::saveWaitMs = 60000; });
        {
            MainWindow w;
            w.show();
            w.startRecovery(place);
            CanvasWidget* c = w.newDocument(900, 700, true);
            Session* s = c->session();
            QVERIFY(w.writeFile(c, path));
            edit(s, {250, 10, 20, 255});
            MainWindow::saveWaitMs = 0;
            w.command(QStringLiteral("file.save"))->trigger();
            QVERIFY(w.savingLate(s));
            edit(s, {10, 240, 30, 255});
            w.recovery()->saveNow();
            QTRY_VERIFY(!w.savingLate() && !w.recovery()->working());
            QVERIFY(s->isModified());
            quiet(w); // l'intervalle suivant, sans autre retouche
            copyFolder(place, crash);
            w.dropDocuments();
        }
        MainWindow w;
        w.show();
        w.startRecovery(crash);
        QTRY_VERIFY(!w.recovery()->working());
        Session* s = w.currentSession();
        QVERIFY(s && s->path() == path && s->isModified() && !s->changedOnDisk());
        QCOMPARE(s->doc().layer(0).pixels.pixel(60, 60), (img::Rgba8{10, 240, 30, 255}));
    }

    // Une application tuée à différents moments d'un enregistrement à part : le fichier est l'ancien ou le nouveau, entier. Relancer
    // n'y touche pas, et la copie d'avant demande avant de remplacer le nouveau
    void killedWhileSaving463()
    {
        const auto file = [](const QString& root) { return root + QStringLiteral("/images/grande.imagine"); };
        const auto store = [](const QString& root) { return root + QStringLiteral("/Recovery"); };
        if (const QString root = qEnvironmentVariable("IMAGINE_KILLED_SAVE"); !root.isEmpty()) { // l'application à tuer
            MainWindow w;
            w.show();
            w.startRecovery(store(root));
            QVERIFY(w.openFile(file(root)));
            edit(w.currentSession(), {250, 10, 20, 255});
            quiet(w);
            MainWindow::saveWaitMs = 0;
            std::puts("SAVE");
            std::fflush(stdout);
            w.command(QStringLiteral("file.save"))->trigger();
            QTest::qWait(60000 * kPatience);
            return;
        }
        QTemporaryDir dir;
        QByteArray original;
        int before = 0, after = 0;
        for (const int delay : {-1, 5, 50, 150, 400, 0}) { // -1 : dès que le fichier d'à côté paraît ; 0 : dès que le nouveau est en place
            const QString root = dir.filePath(QString::number(delay)), path = file(root), images = QFileInfo(path).path();
            QVERIFY(QDir().mkpath(images) && QDir().mkpath(store(root)));
            if (original.isEmpty()) {
                img::Document d(3000, 2000);
                d.addLayer("Fond");
                noise(d);
                Session s(std::move(d), QStringLiteral("grande"));
                QString error;
                QVERIFY2(s.writeNative(path, error), qPrintable(error));
                original = readBytes(path);
            } else {
                QFile f(path);
                QVERIFY(f.open(QIODevice::WriteOnly) && f.write(original) == original.size());
            }
            Piloted app({QStringLiteral("killedWhileSaving463")}, {QStringLiteral("IMAGINE_KILLED_SAVE=") + root}, QCoreApplication::applicationFilePath());
            const QDateTime stamp = QFileInfo(path).lastModified();
            QByteArray line;
            for (int i = 0; i < 200 && !line.startsWith("SAVE"); ++i) line = app.line();
            QVERIFY(line.startsWith("SAVE"));
            const auto writes = [&] { return QDir(images).entryList(QDir::Files | QDir::Hidden).size() > 1 || QFileInfo(path).lastModified() != stamp; };
            for (QDeadlineTimer limit(60000 * kPatience); delay < 0 && !writes() && !limit.hasExpired();) QThread::usleep(200); // sans pause : l'écriture est courte
            if (delay > 0) QTest::qWait(delay);
            else if (delay == 0) QVERIFY(QTest::qWaitFor([&] { return QFileInfo(path).lastModified() != stamp; }, 60000 * kPatience));
            app.p.kill();
            QVERIFY(app.p.waitForFinished(20000 * kPatience));
            const QByteArray left = readBytes(path);
            (left == original ? before : after) += 1;
            img::Document d;
            QString error;
            QVERIFY2(Session::readNative(path, d, error), qPrintable(error));
            QCOMPARE(d.layer(0).pixels.pixel(60, 60) == (img::Rgba8{250, 10, 20, 255}), left != original);
            MainWindow w;
            w.show();
            w.startRecovery(store(root));
            QTRY_VERIFY(!w.recovery()->working());
            if (Session* s = w.currentSession()) { // tué avant que la copie ne soit retirée
                QCOMPARE(s->path(), path);
                QCOMPARE(s->changedOnDisk(), left != original);
            } else {
                QVERIFY(left != original);
            }
            QCOMPARE(readBytes(path), left);
            w.dropDocuments();
        }
        QVERIFY2(before > 0 && after > 0, qPrintable(QStringLiteral("%1 avant, %2 après").arg(before).arg(after)));
    }
};

static const UiTestsIn<UiTest463ObjetsA> registered;
#include "test_463_objetsa.moc"
