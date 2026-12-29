#include "common.h"

#ifdef Q_OS_UNIX
#include <csignal>
#include <sys/resource.h>
#include <unistd.h>
#endif

// Enregistrer sans figer la fenêtre (PhotoCraft #2017, #3389) : le fichier s'écrit à part, d'une copie du document
class UiTest442ObjetsB : public UiTests {
    Q_OBJECT

    // Répond aux boîtes : le fichier à choisir, Oui pour le remplacer, button sinon ; said : ce qu'elles disaient
    struct Answers {
        QTimer timer;
        QString pick, said;
        QMessageBox::StandardButton button;
        int asked = 0;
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
                if (auto* b = m->button(button)) b->click();
                else m->done(QMessageBox::Ok);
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
        Session::setHistoryOption(Session::HistoryOption::SnapshotOnSave, false);
    }

    // Une retouche faite pendant l'écriture n'entre pas dans le fichier, et le document reste modifié ; enregistré de nouveau, il ne
    // l'est plus. Le fichier est, pixel pour pixel, celui qu'aurait écrit l'enregistrement sur place
    void editsWhileSaving_data()
    {
        QTest::addColumn<QString>("suffix");
        QTest::addColumn<bool>("layered");
        for (const char* x : {"imagine", "psd", "psb", "tif", "ora"}) QTest::newRow(x) << QString::fromLatin1(x) << true;
        for (const char* x : {"png", "bmp"}) QTest::newRow(x) << QString::fromLatin1(x) << false;
    }
    void editsWhileSaving()
    {
        QFETCH(QString, suffix);
        QFETCH(bool, layered);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.") + suffix), here = dir.filePath(QStringLiteral("sur place.") + suffix);
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        CanvasWidget* c = document(w, layered);
        Session* s = c->session();
        Answers answers;
        QVERIFY(w.writeFile(c, path) && !w.savingLate() && !s->isModified()); // sans commande : fini au retour
        edit(s);
        const QImage frozen = image(s->doc());
        QVERIFY(w.writeFile(c, here, true));
        save(w);
        QVERIFY(w.savingLate(s) && s->isModified());
        QVERIFY(w.documentArea()->tabs()->tabText(0).contains(QStringLiteral("Enregistrement…")));
        const auto* progress = w.findChild<QWidget*>(QStringLiteral("saveProgress"));
        QVERIFY(progress && progress->isVisible());
        const int states = s->history().index();
        edit(s, {10, 240, 30, 255}, 300);
        QTRY_VERIFY(!w.savingLate());
        QVERIFY(!progress->isVisible() && !w.documentArea()->tabs()->tabText(0).contains(QStringLiteral("Enregistrement…")));
        QVERIFY(s->isModified() && !s->changedOnDisk());
        QCOMPARE(s->path(), path);
        QCOMPARE(s->history().index(), states + 1);
        int layers = 0;
        QCOMPARE(reread(path, &layers), frozen);
        QCOMPARE(layers, layered ? 2 : 1);
        QCOMPARE(reread(here), frozen);
        save(w);
        QTRY_VERIFY(!w.savingLate());
        QVERIFY(!s->isModified());
        QCOMPARE(reread(path), image(s->doc()));
        s->undo();
        QVERIFY(s->isModified());
        QCOMPARE(answers.asked, 0);
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files).size(), 2); // aucun fichier temporaire
    }

    // Un échec, dossier en lecture seule ou disque plein, dit pourquoi et laisse l'ancien fichier entier et le document modifié
    void failedLateSaveKeepsTheOldFile_data()
    {
        QTest::addColumn<QString>("suffix");
        QTest::addColumn<bool>("full");
        for (const char* x : {"imagine", "psd", "tif", "png", "ora"})
            for (bool full : {false, true}) QTest::newRow(qPrintable(QStringLiteral("%1 %2").arg(QLatin1String(x), full ? QStringLiteral("disque plein") : QStringLiteral("lecture seule")))) << QString::fromLatin1(x) << full;
    }
    void failedLateSaveKeepsTheOldFile()
    {
#ifndef Q_OS_UNIX
        QSKIP("Droits et limites d'Unix.");
#else
        QFETCH(QString, suffix);
        QFETCH(bool, full);
        if (!full && geteuid() == 0) QSKIP("L'administrateur écrit partout.");
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.") + suffix);
        MainWindow w;
        w.show();
        CanvasWidget* c = document(w, suffix != QLatin1String("png"));
        Session* s = c->session();
        Answers answers;
        QVERIFY(w.writeFile(c, path));
        const QByteArray before = readBytes(path);
        edit(s);
        rlimit limit{};
        getrlimit(RLIMIT_FSIZE, &limit);
        const auto old = std::signal(SIGXFSZ, SIG_IGN);
        const auto restore = qScopeGuard([&] {
            setrlimit(RLIMIT_FSIZE, &limit);
            std::signal(SIGXFSZ, old);
            QFile::setPermissions(dir.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        });
        if (full) {
            rlimit small = limit;
            small.rlim_cur = 200'000;
            setrlimit(RLIMIT_FSIZE, &small);
        } else QFile::setPermissions(dir.path(), QFile::ReadOwner | QFile::ExeOwner);
        save(w);
        QVERIFY(w.savingLate(s));
        QTRY_COMPARE(answers.asked, 1);
        QTRY_VERIFY(!QApplication::activeModalWidget());
        QVERIFY(!w.savingLate());
        QVERIFY2(answers.said.contains(QFileInfo(path).fileName()), qPrintable(answers.said));
        QVERIFY(s->isModified());
        QCOMPARE(readBytes(path), before);
        // Attendu par une fermeture, l'échec garde le document ouvert
        save(w);
        QVERIFY(w.savingLate(s));
        answers.button = QMessageBox::Cancel;
        QVERIFY(!w.close());
        QCOMPARE(answers.asked, 3); // l'échec, puis Enregistrer avant de fermer ?
        QCOMPARE(w.documentArea()->count(), 1);
        setrlimit(RLIMIT_FSIZE, &limit);
        QFile::setPermissions(dir.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QCOMPARE(readBytes(path), before);
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files).size(), 1);
        save(w);
        QTRY_VERIFY(!w.savingLate());
        QVERIFY(!s->isModified());
        QCOMPARE(reread(path), image(s->doc()));
#endif
    }

    // Annuler, dans la barre d'état, garde l'ancien fichier et laisse le document modifié
    void cancelledLateSaveKeepsTheOldFile_data()
    {
        QTest::addColumn<QString>("suffix");
        for (const char* x : {"imagine", "psd", "tif", "png", "ora"}) QTest::newRow(x) << QString::fromLatin1(x);
    }
    void cancelledLateSaveKeepsTheOldFile()
    {
        QFETCH(QString, suffix);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.") + suffix);
        MainWindow w;
        w.show();
        CanvasWidget* c = document(w, suffix != QLatin1String("png"));
        Session* s = c->session();
        Answers answers;
        QVERIFY(w.writeFile(c, path));
        const QByteArray before = readBytes(path);
        edit(s);
        save(w);
        QVERIFY(w.savingLate(s));
        auto* cancel = w.findChild<QWidget*>(QStringLiteral("saveProgress"))->findChild<QToolButton*>();
        QVERIFY(cancel->isVisible());
        cancel->click();
        QVERIFY(!cancel->isEnabled());
        QTRY_VERIFY(!w.savingLate());
        QVERIFY(s->isModified());
        QCOMPARE(w.statusBar()->currentMessage(), QStringLiteral("Enregistrement annulé."));
        QCOMPARE(readBytes(path), before);
        QCOMPARE(answers.asked, 0);
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files).size(), 1);
        save(w);
        QTRY_VERIFY(!w.savingLate());
        QVERIFY(!s->isModified());
    }

    // Fermer l'onglet, tout fermer ou quitter pendant l'écriture attend sa fin, sans rien demander ; après une retouche, la question
    // habituelle, et Enregistrer écrit le tout
    void closingWaitsForTheFile_data()
    {
        QTest::addColumn<QByteArray>("how");
        QTest::addColumn<bool>("edited");
        for (const char* how : {"onglet", "commande", "tout", "quitter", "detruire"})
            for (bool edited : {false, true})
                if (!edited || how != QByteArray("detruire")) QTest::newRow(QByteArray(how) + (edited ? " retouche" : "")) << QByteArray(how) << edited;
    }
    void closingWaitsForTheFile()
    {
        QFETCH(QByteArray, how);
        QFETCH(bool, edited);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.psd"));
        auto w = std::make_unique<MainWindow>();
        w->show();
        CanvasWidget* c = document(*w, true);
        const QPointer<Session> s = c->session();
        QVERIFY(w->writeFile(c, path));
        edit(s);
        Answers answers({}, QMessageBox::Save);
        save(*w);
        QVERIFY(w->savingLate(s));
        if (edited) edit(s, {10, 240, 30, 255}, 300);
        const QImage last = image(s->doc());
        if (how == "onglet") emit w->documentArea()->tabs()->tabCloseRequested(0);
        else if (how == "commande") w->command(QStringLiteral("file.close"))->trigger();
        else if (how == "tout") w->command(QStringLiteral("file.closeAll"))->trigger();
        else if (how == "quitter") QVERIFY(w->close());
        else w.reset();
        QCOMPARE(answers.asked, edited ? 1 : 0);
        if (w) QVERIFY(!w->savingLate());
        QTRY_VERIFY(!s);
        QCOMPARE(reread(path), last);
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files).size(), 1);
    }

    // Deux enregistrements de suite, puis un autre document sur le même fichier : chacun attend le précédent, le dernier reste
    void savesFollowOneAnother()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.psd"));
        MainWindow w;
        w.show();
        CanvasWidget* c = document(w, true);
        Session* s = c->session();
        QVERIFY(w.writeFile(c, path));
        edit(s);
        save(w);
        QVERIFY(w.savingLate(s));
        edit(s, {10, 240, 30, 255}, 300);
        const QImage second = image(s->doc());
        save(w);
        QVERIFY(w.savingLate(s)); // le second
        QTRY_VERIFY(!w.savingLate());
        QVERIFY(!s->isModified());
        QCOMPARE(reread(path), second);
        // Rien de neuf : Enregistrer pendant l'écriture n'écrit pas deux fois
        edit(s, {10, 40, 230, 255}, 500);
        save(w);
        QVERIFY(w.savingLate(s));
        save(w);
        QVERIFY(!w.savingLate() && !s->isModified());
        // Un autre document, sous le même nom
        edit(s, {90, 40, 230, 255}, 700);
        save(w);
        QVERIFY(w.savingLate(s));
        CanvasWidget* other = document(w, false);
        const QImage theirs = image(other->session()->doc());
        Answers answers(path);
        w.command(QStringLiteral("file.saveAs"))->trigger();
        QTRY_VERIFY(!w.savingLate());
        QCOMPARE(other->session()->path(), path);
        QVERIFY(s->fileReplaced() && !other->session()->fileReplaced());
        QCOMPARE(reread(path), theirs);
        // Une exportation vers le fichier qui s'écrit : elle passe après
        edit(other->session());
        save(w);
        QVERIFY(w.savingLate());
        QVERIFY(documentio::keptOriginal(nullptr, path).isEmpty());
        QVERIFY(!w.savingLate());
    }

    // Enregistrer sous : le document prend son nom et sa place dans les fichiers récents avec le fichier, et l'instantané
    // d'enregistrement garde l'état écrit ; l'image fusionnée du PSD, la qualité d'un WebP et d'un JPEG comme sur place
    void saveAsTakesTheNameWithTheFile()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("nouveau.psd"));
        MainWindow w;
        w.show();
        CanvasWidget* c = document(w, true);
        Session* s = c->session();
        Session::setHistoryOption(Session::HistoryOption::SnapshotOnSave, true);
        const int snapshots = s->history().snapshotCount();
        const QImage frozen = image(s->doc());
        Answers answers(path);
        w.command(QStringLiteral("file.saveAs"))->trigger();
        QVERIFY(w.savingLate(s) && s->path().isEmpty() && !QFileInfo::exists(path));
        edit(s);
        QTRY_VERIFY(!w.savingLate());
        QCOMPARE(s->path(), path);
        QVERIFY(s->isModified() && s->doc().psdMerged == std::optional(true));
        QVERIFY(QSettings().value(QStringLiteral("files/recent")).toStringList().contains(path));
        QCOMPARE(s->history().snapshotCount(), snapshots + 1);
        QCOMPARE(image(*s->history().copyDocument(s->doc(), snapshots, true)), frozen);
        // Un échec ne donne pas de nom
        MainWindow::saveWaitMs = 0;
        CanvasWidget* other = document(w, true);
        answers.pick = dir.filePath(QStringLiteral("autre.psd"));
        w.command(QStringLiteral("file.saveAs"))->trigger();
        QVERIFY(w.savingLate());
        w.cancelLateSave();
        QTRY_VERIFY(!w.savingLate());
        QVERIFY(other->session()->path().isEmpty() && other->session()->isModified() && !QFileInfo::exists(answers.pick));
    }

    void flatFormatsKeepTheirQuality_data()
    {
        QTest::addColumn<QString>("suffix");
        for (const char* x : {"jpg", "webp", "png"}) QTest::newRow(x) << QString::fromLatin1(x);
    }
    void flatFormatsKeepTheirQuality()
    {
        QFETCH(QString, suffix);
        QTemporaryDir dir;
        const QString late = dir.filePath(QStringLiteral("tard.") + suffix), now = dir.filePath(QStringLiteral("tout de suite.") + suffix);
        QImage im(900, 700, QImage::Format_RGB32);
        for (int y = 0; y < im.height(); ++y)
            for (int x = 0; x < im.width(); ++x) im.setPixel(x, y, qRgb(x & 255, (x * y) & 255, y & 255));
        QVERIFY(im.save(late, nullptr, 62) && QFile::copy(late, now));
        MainWindow w;
        w.show();
        Answers answers;
        for (const QString& path : {now, late}) {
            MainWindow::saveWaitMs = path == now ? 60000 : 0;
            QVERIFY(w.openFile(path));
            Session* s = w.currentCanvas()->session();
            edit(s);
            save(w);
            QCOMPARE(w.savingLate(s), path == late);
            QTRY_VERIFY(!w.savingLate());
            QVERIFY(!s->isModified());
        }
        QCOMPARE(readBytes(late), readBytes(now));
    }

    // Une action, enregistrée ou jouée, Tout enregistrer et un appel direct ont écrit leur fichier au retour
    void actionsWriteAtOnce()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.psd"));
        MainWindow w;
        w.show();
        CanvasWidget* c = document(w, true);
        Session* s = c->session();
        QVERIFY(w.writeFile(c, path) && !s->isModified());
        auto* panel = w.findChild<ActionsPanel*>();
        edit(s);
        QVERIFY(panel->playSteps({img::ActionStep{"file.save"}}));
        QVERIFY(!w.savingLate() && !s->isModified());
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Enregistrer"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        edit(s, {10, 240, 30, 255}, 300);
        save(w);
        QVERIFY(!w.savingLate() && !s->isModified());
        panel->stop();
        edit(s, {10, 40, 230, 255}, 500);
        w.command(QStringLiteral("file.saveAll"))->trigger();
        QVERIFY(!w.savingLate() && !s->isModified());
        QCOMPARE(reread(path), image(s->doc()));
        // Une étape d'action attend l'enregistrement que l'utilisateur vient de demander
        edit(s, {90, 40, 230, 255}, 700);
        save(w);
        QVERIFY(w.savingLate(s));
        QVERIFY(panel->playSteps({img::ActionStep{"file.save"}}));
        QVERIFY(!w.savingLate() && !s->isModified());
        QCOMPARE(reread(path), image(s->doc()));
    }

    // La copie de secours s'en va avec l'enregistrement, sauf si une retouche l'a suivi
    void recoveryCopyFollowsTheSave_data()
    {
        QTest::addColumn<bool>("edited");
        QTest::newRow("enregistré") << false;
        QTest::newRow("retouché pendant l'écriture") << true;
    }
    void recoveryCopyFollowsTheSave()
    {
        QFETCH(bool, edited);
        QTemporaryDir dir;
        const QString place = dir.filePath(QStringLiteral("Recovery"));
        const auto copies = [&] { return QDir(place).entryList({QStringLiteral("*.imagine")}, QDir::Files).size(); };
        MainWindow w;
        w.show();
        w.startRecovery(place);
        CanvasWidget* c = document(w, true);
        Session* s = c->session();
        QVERIFY(w.writeFile(c, dir.filePath(QStringLiteral("image.psd"))));
        edit(s);
        w.recovery()->saveNow();
        QTRY_VERIFY(!w.recovery()->working());
        QCOMPARE(copies(), 1);
        save(w);
        QVERIFY(w.savingLate(s));
        QCOMPARE(copies(), 1); // tant que le fichier n'est pas écrit
        if (edited) edit(s, {10, 240, 30, 255}, 300);
        QTRY_VERIFY(!w.savingLate());
        QTRY_VERIFY(!w.recovery()->working());
        QCOMPARE(copies(), edited ? 1 : 0);
    }

    // Un geste en cours attend sa fin : le résultat n'arrive pas sous la main de l'utilisateur
    void aGestureHoldsTheResult()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = document(w, true);
        Session* s = c->session();
        QVERIFY(w.writeFile(c, dir.filePath(QStringLiteral("image.imagine"))));
        edit(s);
        c->fitToWindow();
        w.setTool(Tool::Brush);
        save(w);
        QVERIFY(w.savingLate(s));
        const QPoint at = c->rect().center();
        QTest::mousePress(c, Qt::LeftButton, {}, at);
        QTest::qWait(600);
        QVERIFY(w.savingLate(s));
        QTest::mouseMove(c, at + QPoint(30, 10));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at + QPoint(30, 10));
        QTRY_VERIFY(!w.savingLate());
        QVERIFY(s->isModified()); // le trait
    }
};

static const UiTestsIn<UiTest442ObjetsB> registered;
#include "test_442_objetsb.moc"
