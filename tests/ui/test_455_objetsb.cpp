#include "common.h"

#include "filebands.h"

// Un fichier changé par une autre application pendant son écriture, l'enregistrement à la fermeture, PDF et OpenRaster à part,
// l'avancement (PhotoCraft #2017, #3389)
class UiTest455ObjetsB : public UiTests {
    Q_OBJECT

    // Répond aux boîtes : le fichier à choisir, Oui pour le remplacer, button sinon ; said : ce qu'elles disaient
    struct Answers {
        QTimer timer;
        QString pick, said;
        QMessageBox::StandardButton button;
        int asked = 0, waits = 0;
        bool stopWaiting = false, replace = true;
        std::function<void()> changed; // la question d'un fichier changé est ouverte
        explicit Answers(QString path = {}, QMessageBox::StandardButton b = QMessageBox::Ok) : pick(std::move(path)), button(b)
        {
            timer.callOnTimeout(&timer, [this] { QTimer::singleShot(0, &timer, [this] { answer(); }); });
            timer.start(5);
        }
        void answer()
        {
            QWidget* box = QApplication::activeModalWidget();
            if (!box || box == seen_) return;
            seen_ = box;
            if (auto* f = qobject_cast<QFileDialog*>(box)) {
                if (pick.isEmpty()) return f->reject();
                for (const QString& filter : f->nameFilters())
                    if (filter.contains(QStringLiteral("*.") + QFileInfo(pick).suffix())) f->selectNameFilter(filter);
                f->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))->setText(pick);
                static_cast<QDialog*>(f)->accept();
            } else if (auto* m = qobject_cast<QMessageBox*>(box)) {
                if (m->button(QMessageBox::Yes)) return m->button(QMessageBox::Yes)->click();
                ++asked;
                said += m->text();
                if (m->objectName() == QLatin1String("changedOnDisk")) {
                    if (changed) changed();
                    for (auto* one : m->buttons())
                        if ((one != m->button(QMessageBox::Cancel)) == replace) return one->click();
                }
                if (auto* b = m->button(button)) b->click();
                else m->done(QMessageBox::Ok);
            } else if (box->objectName() == QLatin1String("saveBeforeClosing")) {
                ++waits;
                if (stopWaiting) {
                    button = QMessageBox::Cancel; // la question qui revient
                    static_cast<QDialog*>(box)->reject();
                }
            } else if (auto* d = qobject_cast<QDialog*>(box)) d->accept(); // options du format
        }

    private:
        QPointer<QWidget> seen_;
    };

    // Un document assez grand pour s'écrire à part ; layered : un second calque
    static CanvasWidget* document(MainWindow& w, bool layered)
    {
        CanvasWidget* c = w.newDocument(1000, 800, true);
        Session* s = c->session();
        const auto fill = [&](img::Layer& l, const QRect& r) {
            uint32_t v = 12345;
            for (int y = r.top(); y <= r.bottom(); ++y)
                for (int x = r.left(); x <= r.right(); ++x) {
                    v = v * 1664525 + 1013904223;
                    l.pixels.fillRect({x, y, 1, 1}, {uint8_t(v >> 24), uint8_t(x), uint8_t(y), 255});
                }
        };
        fill(*s->doc().activeLayer(), {0, 0, 1000, 800});
        s->commit(QStringLiteral("Bruit"));
        if (layered) {
            s->newLayer(QStringLiteral("Second"), 0, img::BlendMode::Normal, 100, false, std::nullopt);
            fill(*s->doc().activeLayer(), {200, 100, 300, 300});
            s->commit(QStringLiteral("Calque"));
        }
        return c;
    }
    static void edit(Session* s, img::Rgba8 color = {250, 10, 20, 255}, int x = 40)
    {
        s->doc().activeLayer()->pixels.fillRect({x, 50, 120, 90}, color);
        s->commit(QStringLiteral("Retouche"));
    }
    static QImage image(const img::Document& d)
    {
        QImage im(d.width(), d.height(), QImage::Format_RGBA8888);
        im.fill(0);
        d.composite(d.bounds(), im.bits(), size_t(im.bytesPerLine()));
        return im;
    }
    // Relu dans une autre fenêtre, sous un autre nom
    static QImage reread(const QString& path, int* layers = nullptr)
    {
        QTemporaryDir dir;
        const QString copy = dir.filePath(QStringLiteral("relu.") + QFileInfo(path).suffix());
        if (!QFile::copy(path, copy)) return {};
        const auto own = std::exchange(documentio::beforeOverwrite, nullptr); // celle de la fenêtre essayée
        const auto back = qScopeGuard([&] { documentio::beforeOverwrite = own; });
        MainWindow w;
        if (!w.openFile(copy)) return {};
        if (layers) *layers = w.currentCanvas()->session()->doc().layerCount();
        return image(w.currentCanvas()->session()->doc());
    }
    static void save(MainWindow& w) { w.command(QStringLiteral("file.save"))->trigger(); }

    static bool put(const QString& path, const QByteArray& bytes)
    {
        QSaveFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() && f.commit();
    }

    bool native_ = false;

private slots:
    void init()
    {
        MainWindow::saveWaitMs = 0; // toute écriture assez grande se finit plus tard
        native_ = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    }
    void cleanup()
    {
        MainWindow::saveWaitMs = 60000;
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native_);
        filebands::beforeReplacing = {};
    }

    // Une autre application écrit le fichier pendant notre écriture : la question du départ, au moment de le remplacer. Tant qu'elle
    // attend, et après Annuler, la version de l'autre est entière ; Remplacer met la nôtre
    void asksWhenTheFileChangesMeanwhile_data()
    {
        QTest::addColumn<QString>("suffix");
        QTest::addColumn<bool>("late");
        for (const char* x : {"imagine", "psd", "tif", "png", "ora", "pdf"})
            for (bool late : {true, false}) QTest::newRow(qPrintable(QStringLiteral("%1 %2").arg(QLatin1String(x), late ? QStringLiteral("à part") : QStringLiteral("sur place")))) << QString::fromLatin1(x) << late;
    }
    void asksWhenTheFileChangesMeanwhile()
    {
        QFETCH(QString, suffix);
        QFETCH(bool, late);
        MainWindow::saveWaitMs = late ? 0 : 60000;
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.") + suffix);
        const bool flat = suffix == QLatin1String("png"), pdf = suffix == QLatin1String("pdf"), own = !pdf;
        MainWindow w;
        w.show();
        CanvasWidget* c = document(w, !flat);
        Session* s = c->session();
        QVERIFY(w.writeFile(c, path, pdf));
        edit(s);
        int changes = 0, times = 1;
        QByteArray theirs;
        filebands::beforeReplacing = [&](const QString& p) {
            if (p != path || changes >= times) return;
            theirs = QByteArray("une autre application ") + QByteArray::number(++changes);
            put(path, theirs);
        };
        const auto write = [&] {
            if (own) save(w);
            else w.command(QStringLiteral("file.saveACopy"))->trigger();
            QCOMPARE(w.savingLate(s), late);
            QTRY_VERIFY(!w.savingLate());
            QTRY_VERIFY(!QApplication::activeModalWidget());
        };
        Answers answers(path);
        // La question se pose, l'ancien fichier en place
        QByteArray during;
        answers.changed = [&] { if (during.isEmpty()) during = readBytes(path); };
        answers.replace = false;
        write();
        QCOMPARE(answers.asked, 1);
        QVERIFY2(answers.said.contains(own ? QStringLiteral("depuis que ce document") : QStringLiteral("pendant l'enregistrement")), qPrintable(answers.said));
        QCOMPARE(changes, 1);
        QCOMPARE(during, theirs);
        QCOMPARE(readBytes(path), theirs);
        QVERIFY(s->isModified());
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).size(), 1); // le nouveau est jeté
        // Remplacer : au départ, puisque le fichier a déjà changé, puis de nouveau pour la version arrivée pendant l'écriture
        answers.replace = true;
        answers.asked = 0;
        changes = 0;
        write();
        QCOMPARE(answers.asked, own ? 2 : 1);
        QVERIFY(readBytes(path) != theirs && readBytes(path).size() > 1000);
        QVERIFY(!s->changedOnDisk());
        if (own && suffix != QLatin1String("ora")) {
            QVERIFY(!s->isModified());
            QCOMPARE(reread(path), image(s->doc()));
        }
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).size(), 1);
        // Rien n'a changé : aucune question
        times = 0;
        answers.asked = 0;
        edit(s, {10, 240, 30, 255}, 300);
        write();
        QCOMPARE(answers.asked, 0);
    }

    // Un fichier apparu sous le nom demandé, un fichier disparu ; un lot refuse sans rien demander
    void newMissingAndUnattendedFiles()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.psd"));
        MainWindow w;
        w.show();
        CanvasWidget* c = document(w, true);
        Session* s = c->session();
        filebands::beforeReplacing = [&](const QString& p) { if (p == path) put(p, "nouveau"); };
        Answers answers(path);
        answers.replace = false;
        w.command(QStringLiteral("file.saveAs"))->trigger();
        QTRY_VERIFY(!w.savingLate());
        QCOMPARE(answers.asked, 1);
        QVERIFY(s->path().isEmpty() && s->isModified());
        QCOMPARE(readBytes(path), QByteArray("nouveau"));
        // failure donné : un traitement sans personne devant
        QString why;
        filebands::beforeReplacing = [&](const QString& p) { if (p == path) put(p, "encore autre chose"); };
        QVERIFY(!w.writeFile(c, path, false, &why));
        QVERIFY2(why.contains(QStringLiteral("Sa version est gardée")), qPrintable(why));
        QCOMPARE(answers.asked, 1);
        QCOMPARE(readBytes(path), QByteArray("encore autre chose"));
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).size(), 1);
        // Disparu : rien à perdre
        filebands::beforeReplacing = [&](const QString& p) { if (p == path) QFile::remove(p); };
        QVERIFY(w.writeFile(c, path, false, &why));
        QVERIFY(!s->isModified());
        QCOMPARE(reread(path), image(s->doc()));
        QCOMPARE(answers.asked, 1);
    }

    // Enregistrer à la question de fermeture : l'écriture se fait à part, la fenêtre vit, et Annuler garde le document et l'ancien
    // fichier
    void closingSaveKeepsTheWindowAlive_data()
    {
        QTest::addColumn<QByteArray>("how");
        for (const char* how : {"onglet", "file.close", "file.closeAll", "quitter"}) QTest::newRow(how) << QByteArray(how);
    }
    void closingSaveKeepsTheWindowAlive()
    {
        QFETCH(QByteArray, how);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.psd"));
        MainWindow w;
        w.show();
        CanvasWidget* c = document(w, true);
        const QPointer<Session> s = c->session();
        QVERIFY(w.writeFile(c, path));
        const QByteArray before = readBytes(path);
        edit(s);
        const QImage last = image(s->doc());
        const auto close = [&] {
            if (how == "onglet") emit w.documentArea()->tabs()->tabCloseRequested(0);
            else if (how == "quitter") w.close();
            else w.command(QString::fromLatin1(how))->trigger();
        };
        int beats = 0; // la boucle d'événements tourne pendant l'écriture
        QTimer beat;
        connect(&beat, &QTimer::timeout, &w, [&] { beats += w.savingLate(s) ? 1 : 0; });
        beat.start(1);
        filebands::beforeReplacing = [](const QString&) { QThread::msleep(400); };
        Answers answers({}, QMessageBox::Save);
        answers.stopWaiting = true;
        // Annulée, la question revient ; Annuler y garde le document ouvert
        close();
        QVERIFY(s && s->isModified() && !w.savingLate());
        QCOMPARE(answers.asked, 2);
        QCOMPARE(answers.waits, 1);
        QCOMPARE(readBytes(path), before);
        answers.stopWaiting = false;
        answers.button = QMessageBox::Save;
        beats = 0;
        close();
        QTRY_VERIFY(!s);
        QCOMPARE(answers.asked, 3);
        QCOMPARE(answers.waits, 2);
        QVERIFY2(beats > 10, qPrintable(QString::number(beats)));
        filebands::beforeReplacing = {};
        QCOMPARE(reread(path), last);
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).size(), 1);
    }

    // PDF et OpenRaster s'écrivent à part : le fichier est, à l'octet près, celui de l'écriture sur place, textes compris
    void pdfAndOpenRasterAreWrittenApart_data()
    {
        QTest::addColumn<QString>("suffix");
        for (const char* x : {"pdf", "ora"}) QTest::newRow(x) << QString::fromLatin1(x);
    }
    void pdfAndOpenRasterAreWrittenApart()
    {
        QFETCH(QString, suffix);
        QTemporaryDir dir;
        const QString late = dir.filePath(QStringLiteral("tard.") + suffix), here = dir.filePath(QStringLiteral("sur place.") + suffix);
        MainWindow w;
        w.show();
        CanvasWidget* c = document(w, true);
        Session* s = c->session();
        img::TextContent t;
        t.text = "Bonjour";
        t.size = 60;
        t.m[4] = 80, t.m[5] = 300;
        s->newTextLayer(t);
        s->commit(QStringLiteral("Texte"));
        QVERIFY(s->doc().layerCount() == 3);
        MainWindow::saveWaitMs = 60000;
        QVERIFY(w.writeFile(c, here, true));
        MainWindow::saveWaitMs = 0;
        Answers answers(late);
        w.command(QStringLiteral("file.saveACopy"))->trigger();
        QVERIFY(w.savingLate(s) && !QFileInfo::exists(late));
        edit(s, {10, 240, 30, 255}, 300);
        QTRY_VERIFY(!w.savingLate());
        QCOMPARE(answers.asked, 0);
        QCOMPARE(readBytes(late).size(), readBytes(here).size());
        QCOMPARE(readBytes(late), readBytes(here));
        // Annulé, rien ne reste
        answers.pick = dir.filePath(QStringLiteral("annule.") + suffix);
        w.command(QStringLiteral("file.saveACopy"))->trigger();
        QVERIFY(w.savingLate(s));
        w.cancelLateSave();
        QTRY_VERIFY(!w.savingLate());
        QVERIFY(!QFileInfo::exists(answers.pick));
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).size(), 2);
    }

    // L'avancement dans la barre d'état : un pourcentage qui ne recule pas
    void savingTellsItsProgress_data()
    {
        QTest::addColumn<QString>("suffix");
        for (const char* x : {"imagine", "psd", "tif", "png", "ora"}) QTest::newRow(x) << QString::fromLatin1(x);
    }
    void savingTellsItsProgress()
    {
        QFETCH(QString, suffix);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.") + suffix);
        MainWindow w;
        w.show();
        CanvasWidget* c = document(w, suffix != QLatin1String("png"));
        Session* s = c->session();
        QVERIFY(w.writeFile(c, path));
        edit(s);
        Answers answers;
        filebands::beforeReplacing = [](const QString&) { QThread::msleep(500); }; // le temps de voir la barre
        save(w);
        QVERIFY(w.savingLate(s));
        auto* shown = w.findChild<QWidget*>(QStringLiteral("saveProgress"));
        auto* percent = shown->findChild<QLabel*>(QStringLiteral("savePercent"));
        auto* bar = shown->findChild<QProgressBar*>();
        QVERIFY(percent && bar);
        int last = 0;
        while (w.savingLate(s)) {
            QTest::qWait(5);
            const int now = percent->text().isEmpty() ? 0 : percent->text().chopped(2).toInt();
            QVERIFY2(now >= last && now <= 99, qPrintable(percent->text()));
            if (now) QCOMPARE(bar->value(), now);
            last = std::max(last, now);
        }
        QVERIFY2(last >= 50, qPrintable(QString::number(last)));
        QVERIFY(!shown->isVisible());
        // La suivante repart de zéro
        edit(s, {10, 240, 30, 255}, 300);
        save(w);
        QVERIFY(w.savingLate(s) && percent->text().isEmpty());
        QTRY_VERIFY(!w.savingLate());
    }
};

static const UiTestsIn<UiTest455ObjetsB> registered;
#include "test_455_objetsb.moc"
