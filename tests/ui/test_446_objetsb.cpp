#include "common.h"

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

// Pendant qu'un enregistrement s'écrit à part : une copie, la surveillance du disque, un script qui ferme le document
// (PhotoCraft #2017, #3389)
class UiTest446ObjetsB : public UiTests {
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
        ScriptEvents{}.save();
    }

    // Enregistrer une copie : le document garde son nom, son fichier et ses modifications ; la copie a l'état demandé
    void savesACopyApart_data()
    {
        QTest::addColumn<QString>("suffix");
        for (const char* x : {"imagine", "psd", "tif"}) QTest::newRow(x) << QString::fromLatin1(x);
    }
    void savesACopyApart()
    {
        QFETCH(QString, suffix);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.psd")), copy = dir.filePath(QStringLiteral("copie.") + suffix);
        MainWindow w;
        w.show();
        CanvasWidget* c = document(w, true);
        Session* s = c->session();
        QVERIFY(w.writeFile(c, path));
        const QByteArray own = readBytes(path);
        edit(s);
        const QImage frozen = image(s->doc());
        const int state = s->history().index();
        Answers answers(copy);
        w.command(QStringLiteral("file.saveACopy"))->trigger();
        QVERIFY(w.savingLate(s) && !QFileInfo::exists(copy));
        edit(s, {10, 240, 30, 255}, 300);
        const QImage last = image(s->doc());
        QTRY_VERIFY(!w.savingLate());
        QCOMPARE(answers.asked, 0);
        QCOMPARE(s->path(), path);
        QVERIFY(s->isModified() && !s->changedOnDisk());
        QCOMPARE(s->history().index(), state + 1);
        QCOMPARE(image(s->doc()), last);
        QCOMPARE(readBytes(path), own);
        int layers = 0;
        QCOMPARE(reread(copy, &layers), frozen);
        QCOMPARE(layers, 2);
        QVERIFY(QSettings().value(QStringLiteral("files/recent")).toStringList().contains(copy));
        // Annulée, elle ne laisse rien, et le document reste comme il était
        answers.pick = dir.filePath(QStringLiteral("autre.") + suffix);
        w.command(QStringLiteral("file.saveACopy"))->trigger();
        QVERIFY(w.savingLate(s));
        w.cancelLateSave();
        QTRY_VERIFY(!w.savingLate());
        QVERIFY(!QFileInfo::exists(answers.pick) && s->isModified());
        QCOMPARE(s->path(), path);
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files).size(), 2);
        // Le document s'enregistre ensuite à sa place
        save(w);
        QTRY_VERIFY(!w.savingLate());
        QVERIFY(!s->isModified());
        QCOMPARE(reread(path), last);
        QCOMPARE(reread(copy), frozen);
    }

    // Une copie qui échoue le dit, sans toucher au document ni à son fichier
    void failedCopyLeavesTheDocument()
    {
#ifndef Q_OS_UNIX
        QSKIP("Droits d'Unix.");
#else
        if (geteuid() == 0) QSKIP("L'administrateur écrit partout.");
        QTemporaryDir dir, locked;
        const QString path = dir.filePath(QStringLiteral("image.psd"));
        MainWindow w;
        w.show();
        CanvasWidget* c = document(w, true);
        Session* s = c->session();
        QVERIFY(w.writeFile(c, path));
        const QByteArray own = readBytes(path);
        edit(s);
        const auto unlock = qScopeGuard([&] { QFile::setPermissions(locked.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner); });
        Answers answers(locked.filePath(QStringLiteral("copie.psd")));
        QFile::setPermissions(locked.path(), QFile::ReadOwner | QFile::ExeOwner);
        w.command(QStringLiteral("file.saveACopy"))->trigger();
        QTRY_COMPARE(answers.asked, 1);
        QTRY_VERIFY(!QApplication::activeModalWidget());
        QVERIFY(!w.savingLate());
        QVERIFY2(answers.said.contains(QStringLiteral("copie.psd")), qPrintable(answers.said));
        QCOMPARE(s->path(), path);
        QVERIFY(s->isModified());
        QCOMPARE(readBytes(path), own);
        QVERIFY(!QFileInfo::exists(answers.pick));
#endif
    }

    // Une copie posée sur le fichier du document : il n'est pas pris pour changé par une autre application
    void copyOverTheOwnFileIsOurs()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.psd"));
        MainWindow w;
        w.show();
        CanvasWidget* c = document(w, true);
        Session* s = c->session();
        QVERIFY(w.writeFile(c, path));
        edit(s);
        const QImage frozen = image(s->doc());
        Answers answers(path);
        w.command(QStringLiteral("file.saveACopy"))->trigger();
        QVERIFY(w.savingLate(s));
        edit(s, {10, 240, 30, 255}, 300);
        QTRY_VERIFY(!w.savingLate());
        QVERIFY(!s->changedOnDisk() && !s->fileReplaced());
        QCOMPARE(reread(path), frozen);
        save(w);
        QTRY_VERIFY(!w.savingLate());
        QCOMPARE(answers.asked, 0);
        QVERIFY(!s->isModified());
    }

    // La surveillance du disque ne prend pas l'écriture d'Imagine pour celle d'une autre application, et voit celle qui la suit
    void diskWatchKnowsOurWriting_data()
    {
        QTest::addColumn<QString>("suffix");
        for (const char* x : {"imagine", "psd"}) QTest::newRow(x) << QString::fromLatin1(x);
    }
    void diskWatchKnowsOurWriting()
    {
        QFETCH(QString, suffix);
        const Preferences before = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(before); });
        Preferences prefs = before;
        prefs.autoUpdateDocuments = true;
        prefs.save();
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.") + suffix);
        MainWindow w;
        w.show();
        auto* watch = w.findChild<DiskWatch*>();
        QVERIFY(watch);
        watch->setInterval(5);
        CanvasWidget* c = document(w, true);
        Session* s = c->session();
        QVERIFY(w.writeFile(c, path));
        const QByteArray first = readBytes(path);
        const QImage firstImage = image(s->doc());
        Answers answers({}, QMessageBox::Cancel);
        for (int i = 0; i < 3; ++i) {
            edit(s, {uint8_t(20 + 60 * i), 10, 20, 255});
            const QByteArray old = readBytes(path); // avant l'enregistrement, qui peut finir pendant la retouche
            save(w);
            QVERIFY(w.savingLate(s));
            edit(s, {10, uint8_t(240 - i), 30, 255}, 300);
            const QImage mine = image(s->doc());
            const int state = s->history().index();
            // Un bouton tenu : le fichier est remplacé, mais le document ne le sait pas encore
            QTest::mousePress(c, Qt::RightButton, {}, c->rect().center());
            QTRY_VERIFY(readBytes(path) != old);
            QTest::qWait(150);
            QVERIFY(w.savingLate(s));
            QTest::mouseRelease(c, Qt::RightButton, {}, c->rect().center());
            while (QWidget* menu = QApplication::activePopupWidget()) menu->close();
            QTRY_VERIFY(!w.savingLate());
            QTest::qWait(200);
            QCOMPARE(answers.asked, 0);
            QCOMPARE(s->history().index(), state);
            QCOMPARE(image(s->doc()), mine);
            QVERIFY(s->isModified() && !s->changedOnDisk());
        }
        // Une autre application écrit entre notre fichier et la fin de l'enregistrement : sa version est vue
        const QByteArray old = readBytes(path);
        save(w);
        QVERIFY(w.savingLate(s));
        QTest::mousePress(c, Qt::RightButton, {}, c->rect().center());
        QTRY_VERIFY(readBytes(path) != old);
        QTest::qWait(150);
        QVERIFY(w.savingLate(s));
        QVERIFY(put(path, first));
        QTest::mouseRelease(c, Qt::RightButton, {}, c->rect().center());
        while (QWidget* menu = QApplication::activePopupWidget()) menu->close();
        QTRY_VERIFY(!w.savingLate());
        QTRY_COMPARE(image(s->doc()), firstImage); // non modifié : relu
        QCOMPARE(readBytes(path), first);
        QCOMPARE(answers.asked, 0);
        QVERIFY(!s->isModified());
    }

    // Un script d'enregistrement ferme le document : ni la fin de l'écriture ni la commande qui l'attendait ne touche à un autre
    void scriptClosesTheDocument_data()
    {
        QTest::addColumn<QByteArray>("how");
        for (const char* how : {"attendre", "file.save", "file.saveACopy", "file.saveAs", "file.close", "file.closeOthers", "file.revert", "onglet", "file.closeAll", "quitter", "autre"})
            QTest::newRow(how) << QByteArray(how);
    }
    void scriptClosesTheDocument()
    {
        QFETCH(QByteArray, how);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.psd")), script = dir.filePath(QStringLiteral("fermer.txt"));
        QVERIFY(put(script, "file.close\n"));
        MainWindow w;
        w.show();
        CanvasWidget* beside = document(w, false); // un autre document, enregistré, à côté
        const QPointer<Session> other = beside->session();
        QVERIFY(w.writeFile(beside, dir.filePath(QStringLiteral("autre.png"))) && !other->isModified());
        const QByteArray theirs = readBytes(other->path());
        CanvasWidget* c = document(w, true);
        const QPointer<Session> s = c->session();
        QVERIFY(w.writeFile(c, path));
        edit(s);
        const QImage frozen = image(s->doc());
        ScriptEvents ev;
        ev.enabled = true;
        ev.bindings = {ScriptBinding{QStringLiteral("saveDocument"), script, {}, {}, QStringLiteral("fermer.txt")}};
        ev.save();
        Answers answers;
        save(w);
        QVERIFY(w.savingLate(s));
        const bool all = how == "file.closeAll" || how == "quitter" || how == "autre" || how == "file.closeOthers"; // autre : le script ferme aussi le sien
        if (how == "onglet") emit w.documentArea()->tabs()->tabCloseRequested(w.documentArea()->indexOf(c));
        else if (how == "quitter") QVERIFY(w.close());
        else if (how == "autre") QVERIFY(w.writeFile(beside, other->path()));
        else if (how != "attendre") w.command(QString::fromLatin1(how))->trigger();
        QTRY_VERIFY(!w.savingLate());
        QTRY_VERIFY(!s);
        QCOMPARE(answers.asked, 0);
        QTRY_COMPARE(w.documentArea()->count(), all ? 0 : 1);
        if (!all) {
            QCOMPARE(w.currentSession(), other.data());
            QVERIFY(!other->isModified());
        }
        ScriptEvents{}.save();
        QCOMPARE(reread(path), frozen);
        if (how != "autre") QCOMPARE(readBytes(dir.filePath(QStringLiteral("autre.png"))), theirs);
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files).size(), 3);
    }
    // Un .imagine qui garde son historique s'écrit à part lui aussi, avec l'historique d'alors, même si des étapes s'ajoutent ou
    // s'annulent pendant l'écriture
    void storedHistoryIsWrittenApart()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.imagine"));
        MainWindow w;
        w.show();
        CanvasWidget* c = document(w, true);
        Session* s = c->session();
        s->setHistoryStored(true);
        QVERIFY(w.writeFile(c, path) && !w.savingLate() && !s->isModified());
        edit(s);
        const int states = s->history().count(), at = s->history().index();
        const QImage frozen = image(s->doc());
        s->undo();
        const QImage previous = image(s->doc());
        s->redo();
        QCOMPARE(image(s->doc()), frozen);
        Answers answers;
        save(w);
        QVERIFY(w.savingLate(s) && s->isModified());
        s->undo();
        s->undo();
        s->redo();
        s->redo();
        edit(s, {10, 240, 30, 255}, 300);
        edit(s, {10, 40, 230, 255}, 500);
        QTRY_VERIFY(!w.savingLate());
        QVERIFY(s->isModified() && !s->changedOnDisk());
        QCOMPARE(s->history().count(), states + 2);
        const auto stored = [&](int count, const QImage& now, const QImage& before) {
            const QString copy = dir.filePath(QStringLiteral("relu.imagine"));
            QFile::remove(copy);
            if (!QFile::copy(path, copy)) return false;
            const auto own = std::exchange(documentio::beforeOverwrite, nullptr);
            const auto back = qScopeGuard([&] { documentio::beforeOverwrite = own; });
            MainWindow other;
            other.show();
            if (!other.openFile(copy)) return false;
            Session* read = other.currentSession();
            if (!QTest::qWaitFor([&] { return !read->loadingHistory(); }, 30000)) return false;
            if (!read->historyStored() || read->history().count() != count || image(read->doc()) != now) return false;
            read->undo();
            return image(read->doc()) == before;
        };
        QVERIFY(stored(states, frozen, previous));
        // Annulée, l'ancien fichier reste avec son historique
        save(w);
        QVERIFY(w.savingLate(s));
        w.cancelLateSave();
        QTRY_VERIFY(!w.savingLate());
        QVERIFY(s->isModified());
        QVERIFY(stored(states, frozen, previous));
        // Enregistré de nouveau : le fichier a les étapes ajoutées, sans celle faite pendant l'écriture
        save(w);
        QVERIFY(w.savingLate(s));
        const QImage last = image(s->doc());
        edit(s, {90, 40, 230, 255}, 700);
        QTRY_VERIFY(!w.savingLate());
        QVERIFY(s->isModified());
        s->undo();
        QCOMPARE(image(s->doc()), last);
        QCOMPARE(s->history().index(), at + 2);
        s->undo();
        QVERIFY(stored(states + 2, last, image(s->doc())));
        QCOMPARE(answers.asked, 0);
    }
};

static const UiTestsIn<UiTest446ObjetsB> registered;
#include "test_446_objetsb.moc"
