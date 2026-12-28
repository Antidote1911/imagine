#include "common.h"

#include "actionspanel.h"
#include "core/psd/psd.h"
#include "core/smartobject.h"
#include "core/video.h"
#include "imageio.h"
#include "rawopen.h"
#include "rawseries.h"
#include "saveformats.h"

#include <QDesktopServices>

// Enregistrement des calques vidéo, aperçu d'un RAW illisible, touches des actions, En savoir plus : onzième passage
class UiTest418Fichiers : public UiTests {
    Q_OBJECT

    static bool put(const QString& path, const QByteArray& bytes)
    {
        QFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
    }
    static QByteArray bytes(const QString& path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    static void set(QByteArray& b, qsizetype at, unsigned v, int n)
    {
        for (int i = 0; i < n; ++i) b[at + i] = char(v >> (8 * i));
    }
    // Un DNG dont l'appareil a mis un JPEG, rouge en haut, bleu en bas, dans le second répertoire
    static QByteArray photo(unsigned compression, unsigned orientation)
    {
        const auto dng = bayerDng();
        QByteArray b(reinterpret_cast<const char*>(dng.data()), qsizetype(dng.size()));
        set(b, 10 + 12 * 4 + 8, compression, 2);
        set(b, 10 + 12 * 9 + 8, orientation, 2);
        const QByteArray jpeg = picture();
        const qsizetype next = 10 + 12 * quint8(b[8]), at = b.size();
        set(b, next, unsigned(at), 4);
        const std::vector<std::array<unsigned, 4>> tags{{254, 4, 1, 1}, {256, 4, 1, 64}, {257, 4, 1, 48}, {258, 3, 1, 8}, {259, 3, 1, 7}, {262, 3, 1, 6},
                                                        {273, 4, 1, unsigned(at + 2 + 9 * 12 + 4)}, {277, 3, 1, 3}, {279, 4, 1, unsigned(jpeg.size())}};
        b.append(QByteArray(qsizetype(2 + tags.size() * 12 + 4), 0));
        set(b, at, unsigned(tags.size()), 2);
        for (size_t i = 0; i < tags.size(); ++i) {
            const qsizetype e = at + 2 + qsizetype(i) * 12;
            set(b, e, tags[i][0], 2), set(b, e + 2, tags[i][1], 2), set(b, e + 4, tags[i][2], 4), set(b, e + 8, tags[i][3], 4);
        }
        return b + jpeg;
    }
    static QByteArray picture()
    {
        QImage im(64, 48, QImage::Format_RGB32);
        im.fill(Qt::red);
        for (int y = 24; y < 48; ++y)
            for (int x = 0; x < 64; ++x) im.setPixel(x, y, qRgb(0, 0, 255));
        QByteArray out;
        QBuffer buffer(&out);
        im.save(&buffer, "JPEG", 95);
        return out;
    }

    QList<QUrl> pages_;

public slots:
    void note(const QUrl& url) { pages_ << url; }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // Un PSD, un PSB ou un TIFF à calques n'a que l'image affichée d'un calque vidéo : l'enregistrement est une copie, et
    // Enregistrer propose le format d'Imagine sans toucher au fichier (PhotoCraft #30080)
    void saveVideoLayers()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.show();
        CanvasWidget* canvas = w.newDocument(24, 16, true);
        Session* s = canvas->session();
        const QString psd = dir.filePath(QStringLiteral("film.psd"));
        QVERIFY(w.writeFile(canvas, psd));
        QCOMPARE(s->path(), psd);
        const QByteArray kept = bytes(psd);
        w.command(QStringLiteral("layer.videoLayers.newBlankVideoLayer"))->trigger();
        QVERIFY(img::holdsVideo(s->doc()) && s->isModified());
        const auto frames = QStringLiteral("images des calques vidéo");
        QString proposed;
        const auto save = [&] {
            proposed.clear();
            QTimer::singleShot(0, &w, [&] {
                auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                QVERIFY(picker);
                if (auto* edit = picker->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))) proposed = edit->text();
                picker->reject();
            });
            w.command(QStringLiteral("file.save"))->trigger();
        };
        save();
        QVERIFY2(proposed.endsWith(QStringLiteral("film.imagine")), qPrintable(proposed));
        QVERIFY2(w.statusBar()->currentMessage().contains(frames), qPrintable(w.statusBar()->currentMessage()));
        QCOMPARE(bytes(psd), kept);
        QVERIFY(s->isModified());
        for (const char* name : {"copie.psd", "copie.psb", "copie.tif"}) {
            QVERIFY2(w.writeFile(canvas, dir.filePath(QLatin1String(name))), name);
            QVERIFY2(s->path() == psd && s->isModified(), name);
        }
        // Dans un objet dynamique aussi
        s->doc().activeLayer()->pixels.fillRect({2, 2, 8, 8}, {0, 90, 200, 255});
        s->commit(QStringLiteral("Remplir"));
        QVERIFY(img::convertToSmartObject(s->doc()));
        s->commit(QStringLiteral("Convertir en objet dynamique"));
        QVERIFY(!img::holdsVideo(s->doc()) && img::contentsHoldVideo(s->doc()));
        save();
        QVERIFY2(proposed.endsWith(QStringLiteral("film.imagine")), qPrintable(proposed));
        QCOMPARE(bytes(psd), kept);
        // Le format d'Imagine garde tout
        const QString native = dir.filePath(QStringLiteral("film.imagine"));
        QVERIFY(w.writeFile(canvas, native));
        QVERIFY(s->path() == native && !s->isModified());
    }

    // Les données du capteur dans un format inconnu : le JPEG de l'appareil s'ouvre, à l'endroit, avec une note ; un DNG abîmé
    // reste une erreur (PhotoCraft, import_raw_with)
    void rawPreviewInstead()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("inconnu.dng"));
        QVERIFY(put(path, photo(50000, 6)));
        rawio::Defaults d = rawio::Defaults::load();
        d.sharpen = 3, d.autoTone = true; // un aperçu n'est pas développé
        d.save();
        img::Document doc;
        QString error;
        QStringList notes;
        QVERIFY2(imageio::read(path, {}, doc, error, nullptr, &notes), qPrintable(error));
        QVERIFY(doc.width() == 48 && doc.height() == 64 && doc.color.format.sample == img::SampleType::U8);
        QCOMPARE(notes.size(), 1);
        QVERIFY2(notes[0].contains(QStringLiteral("JPEG")) && notes[0].contains(QStringLiteral("48 × 64")), qPrintable(notes[0]));
        // Tourné d'un quart vers la droite : le haut de la photo est à droite
        const img::Rgba8 right = doc.layer(0).pixels.pixel(44, 30), left = doc.layer(0).pixels.pixel(4, 30);
        QVERIFY2(right.r > 240 && right.b < 20 && left.b > 240 && left.r < 20, "couleurs");

        // Au menu, sans la boîte Camera Raw
        MainWindow w;
        QVERIFY(w.openFile(path));
        QCOMPARE(w.currentSession()->doc().width(), 48);
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("capteur")));
        // Plusieurs à la fois : la fenêtre des photos n'aurait rien à montrer
        const QString second = dir.filePath(QStringLiteral("inconnu2.dng"));
        QVERIFY(put(second, photo(50000, 1)));
        QCOMPARE(w.openFiles({path, second}).size(), 2);
        QCOMPARE(w.currentSession()->doc().width(), 64);

        // Un RAF que rien ne sait lire dit dans son en-tête où est son JPEG
        QByteArray raf(160, 0);
        raf.replace(0, 16, "FUJIFILMCCD-RAW ");
        const QByteArray jpeg = picture();
        raf[87] = char(160);
        for (int i = 0; i < 4; ++i) raf[88 + i] = char(jpeg.size() >> (24 - 8 * i));
        const QString fuji = dir.filePath(QStringLiteral("photo.raf"));
        QVERIFY(put(fuji, raf + jpeg));
        QVERIFY2(imageio::read(fuji, {}, doc, error, nullptr, &notes), qPrintable(error));
        QCOMPARE(doc.width(), 64);

        // Abîmé : ses données commencent après la fin du fichier
        QByteArray broken = photo(1, 1);
        set(broken, 10 + 12 * 8 + 8, unsigned(broken.size()) + 4096, 4);
        QVERIFY(put(path, broken));
        QVERIFY(!imageio::read(path, {}, doc, error) && !error.isEmpty());
    }

    // Options d'action : la touche déjà prise par une commande de menu ou une autre action est dite
    void actionKeyTaken()
    {
        MainWindow w;
        ActionsPanel* panel = w.actionsPanel();
        panel->setSets({{"Essai", {{.name = "Première", .functionKey = 9, .shift = true}, {.name = "Seconde"}}}});
        panel->select({0, 1, -1});
        QKeySequence taken;
        QString command;
        for (const QAction* a : w.findChildren<QAction*>())
            for (const QKeySequence& k : a->shortcuts())
                if (taken.isEmpty() && k.count() == 1 && k[0].keyboardModifiers() == Qt::NoModifier && k[0].key() >= Qt::Key_F2 && k[0].key() <= Qt::Key_F12) taken = k, command = a->text().remove('&').remove(QStringLiteral("…"));
        QVERIFY(!taken.isEmpty());
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { dlg->accept(); });
            auto* key = dlg->findChild<QComboBox*>(QStringLiteral("actionKey"));
            auto* shift = dlg->findChild<QCheckBox*>(QStringLiteral("actionShift"));
            auto* note = dlg->findChild<QLabel*>(QStringLiteral("actionKeyTaken"));
            QVERIFY(key && shift && note && note->isHidden());
            key->setCurrentIndex(key->findData(int(taken[0].key()) - Qt::Key_F1 + 1));
            QVERIFY2(!note->isHidden() && note->text().contains(command), qPrintable(note->text()));
            key->setCurrentIndex(key->findData(9));
            shift->setChecked(true);
            QVERIFY2(note->text().contains(QStringLiteral("Première")), qPrintable(note->text()));
            QCoreApplication::processEvents();
            QVERIFY2(note->height() >= note->heightForWidth(note->width()), "texte coupé");
            const QString captures = qEnvironmentVariable("IMAGINE_CAPTURES");
            if (!captures.isEmpty()) dlg->grab().save(captures + QStringLiteral("/action-touche.png"));
        });
        QVERIFY(panel->actionOptions());
        QCOMPARE(panel->sets()[0].actions[1].functionKey, 9);
        // La première garde sa touche sans se gêner elle-même
        panel->select({0, 0, -1});
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QComboBox*>(QStringLiteral("actionKey"))->setCurrentIndex(0);
            QVERIFY(dlg->findChild<QLabel*>(QStringLiteral("actionKeyTaken"))->isHidden());
            dlg->reject();
        });
        QVERIFY(!panel->actionOptions());
    }

    // L'alerte du Dégradé classique sur un objet dynamique a En savoir plus (PhotoCraft #12584)
    void gradientLearnMore()
    {
        QDesktopServices::setUrlHandler(QStringLiteral("https"), this, "note");
        const auto clean = qScopeGuard([] { QDesktopServices::unsetUrlHandler(QStringLiteral("https")); });
        MainWindow w;
        w.show();
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({2, 2, 30, 20}, {200, 0, 0, 255});
        QVERIFY(img::convertToSmartObject(s->doc()));
        s->commit(QStringLiteral("Convertir en objet dynamique"));
        emit canvas->refused(QStringLiteral("Sans aide"));
        auto* plain = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        QVERIFY(plain && plain->buttons().size() == 1);
        plain->reject();
        w.setTool(Tool::Gradient);
        w.tools().gradient.classic = true;
        QTest::mousePress(canvas, Qt::LeftButton, {}, canvas->rect().center());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->rect().center());
        QMessageBox* box = nullptr;
        for (auto* one : w.findChildren<QMessageBox*>())
            if (one->isVisible()) box = one;
        QVERIFY(box && box->text().contains(QStringLiteral("objet dynamique")));
        QCOMPARE(box->buttons().size(), 2);
        for (QAbstractButton* b : box->buttons())
            if (box->buttonRole(b) == QMessageBox::HelpRole) b->click();
        QCOMPARE(pages_.size(), 1);
        QVERIFY2(pages_[0].path().contains(QStringLiteral("/docs/features")), qPrintable(pages_[0].toString()));
        QVERIFY(s->doc().layer(0).smart);
    }
};

static const UiTestsIn<UiTest418Fichiers> registered;
#include "test_418_fichiers.moc"
