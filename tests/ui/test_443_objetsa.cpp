#include "common.h"

#include "core/colormanage.h"
#include "core/psd/psd.h"
#include "historypanel.h"
#include "i18n.h"
#include "imageio.h"
#include "monitorprofile.h"
#include "saveformats.h"
#include "spellingdialog.h"
#ifdef IMAGINE_COLORD
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusServer>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#endif

#include <thread>

#ifdef IMAGINE_COLORD
// Ce que répond colord : deux moniteurs, dont un sans fichier de profil
class FakeColord : public QDBusVirtualObject {
    Q_OBJECT
public:
    QString file, second;
    QString introspect(const QString&) const override { return {}; }
    bool handleMessage(const QDBusMessage& m, const QDBusConnection& bus) override
    {
        const QString path = m.path();
        QVariant answer;
        if (m.member() == QLatin1String("GetDevicesByKind")) {
            if (m.arguments().value(0).toString() == QLatin1String("display"))
                answer = QVariant::fromValue(QList<QDBusObjectPath>{QDBusObjectPath("/d/one"), QDBusObjectPath("/d/two"), QDBusObjectPath("/d/three")});
        } else if (m.member() == QLatin1String("GetProfileForQualifiers")) {
            answer = QVariant::fromValue(QDBusObjectPath(path == QLatin1String("/d/one") ? "/p/one" : "/p/two"));
        } else if (m.member() == QLatin1String("Get") && m.arguments().value(1).toString() == QLatin1String("Metadata")) {
            const QMap<QString, QString> about{{QStringLiteral("XRANDR_name"), path == QLatin1String("/d/two") ? QStringLiteral("HDMI-1") : QStringLiteral("DP-1")}};
            answer = QVariant::fromValue(QDBusVariant(QVariant::fromValue(about)));
        } else if (m.member() == QLatin1String("Get")) {
            answer = QVariant::fromValue(QDBusVariant(path == QLatin1String("/p/one") ? file : second));
        }
        return bus.send(answer.isValid() ? m.createReply(answer) : m.createErrorReply(QDBusError::UnknownMethod, QString()));
    }
};
#endif

// Restes des numéros de texte et cases ouvertes de l'affichage comparés à PhotoCraft
class UiTest443ObjetsA : public UiTests {
    Q_OBJECT
    static CanvasWidget* open(MainWindow& w, int width = 600, int height = 400)
    {
        w.resize(1800, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true, Qt::white, 72);
        if (!QTest::qWaitFor([&] { return c->width() > 100; })) return nullptr;
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        c->setFocus();
        return c;
    }

private slots:
    // Tamponner les calques visibles pose le résultat au-dessus du groupe ouvert actif ; un groupe verrouillé ne prend pas
    // non plus ce qui se retouche aussitôt (PhotoCraft #4329)
    void stampAboveGroup443()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const auto group = [&](uint8_t locks) {
            while (s->history().index() > 0) s->undo();
            s->addLayer();
            s->groupSelected(QStringLiteral("Groupe"));
            const int g = s->doc().active();
            s->doc().layer(g).expanded = true;
            s->doc().layer(g).locks = locks;
            s->doc().refreshGroupLocks();
            return s->doc().layer(g).uid;
        };
        const auto above = [&](uint64_t uid) { // le calque actif est juste au-dessus du groupe, pas dedans
            const int at = s->doc().active();
            return at > 0 && s->doc().layer(at - 1).uid == uid && s->doc().depth(at) == 0;
        };
        const uint64_t plain = group(0);
        img::Document stamped = s->doc();
        QVERIFY(stamped.stampVisible("Tampon"));
        QCOMPARE(stamped.layer(stamped.active()).name, std::string("Tampon"));
        QCOMPARE(stamped.depth(stamped.active()), 0);
        QCOMPARE(stamped.layer(stamped.active() - 1).uid, plain);
        // Coller : dans un groupe ouvert libre, au-dessus de lui s'il est verrouillé
        QImage image(20, 20, QImage::Format_RGBA8888_Premultiplied);
        image.fill(Qt::red);
        s->pasteImage(image, Session::PastePlacement{});
        QCOMPARE(s->doc().depth(s->doc().active()), 1);
        for (const uint8_t lock : {img::LockAll, img::LockPixels, img::LockTransparency, img::LockPosition}) {
            const uint64_t locked = group(lock);
            s->pasteImage(image, Session::PastePlacement{});
            QVERIFY(above(locked));
        }
        // Nouveau calque y entre toujours : il est verrouillé par lui
        const uint64_t locked = group(img::LockAll);
        s->addLayer();
        QVERIFY(!above(locked));
        QCOMPARE(s->doc().depth(s->doc().active()), 1);
        QVERIFY(s->doc().activeLayer()->groupLocks & img::LockAll);
    }

    // Un PSD en Couleurs indexées ou Bitmap dit ce qu'aplatir fait perdre, même avec un seul calque (PhotoCraft #4816)
    void flatPsdWarns443()
    {
        img::Document d(8, 8);
        d.layer(d.addLayer("Fond")).pixels.fillRect({0, 0, 8, 8}, {255, 255, 255, 255});
        d.color.format.mode = img::ColorMode::Bitmap;
        const auto warned = [](const img::Document& doc) {
            std::string error;
            std::vector<std::string> notes;
            if (img::writePsd(doc, error, &notes).empty()) return -1;
            return int(std::ranges::count_if(notes, [](const std::string& n) { return n.find("image est aplatie") != std::string::npos; }));
        };
        QCOMPARE(warned(d), 0);
        const std::pair<const char*, std::function<void(img::Layer&)>> cases[] = {
            {"masqué", [](img::Layer& l) { l.visible = false; }},
            {"opacité", [](img::Layer& l) { l.opacity = 128; }},
            {"fond", [](img::Layer& l) { l.fillOpacity = 128; }},
            {"mode", [](img::Layer& l) { l.blend = img::BlendMode::Multiply; }},
            {"masque", [](img::Layer& l) { l.mask = img::LayerMask(255); }},
            {"texte", [](img::Layer& l) { l.text = std::make_shared<const img::TextContent>(); }},
        };
        for (const auto& [name, change] : cases) {
            img::Document one = d;
            change(one.layer(0));
            QVERIFY2(warned(one) == 1, name);
        }
        d.addLayer("Deux");
        QCOMPARE(warned(d), 1);
    }

    // La boîte Ouvrir a un type par format, après « Images » (PhotoCraft #6337)
    void openFilters443()
    {
        const QStringList few = saveformats::openFilters({QStringLiteral("*.psb"), QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"), QStringLiteral("*.abr"), QStringLiteral("*.ABR")});
        QCOMPARE(few, (QStringList{QStringLiteral("Format de document volumineux (*.psb)"), QStringLiteral("JPEG (*.jpg *.jpeg)"), QStringLiteral("Pinceaux (*.abr *.ABR)")}));
        MainWindow w;
        QVERIFY(open(w));
        QStringList filters;
        QTimer::singleShot(0, &w, [&] {
            QTRY_VERIFY(w.findChild<QFileDialog*>());
            auto* dialog = w.findChild<QFileDialog*>();
            filters = dialog->nameFilters();
            dialog->reject();
        });
        w.command(QStringLiteral("file.open"))->trigger();
        QVERIFY(filters.size() > 30);
        QVERIFY(filters.first().contains(QStringLiteral("*.png")) && filters.last().contains(QStringLiteral("(*)")));
        QVERIFY(filters.contains(QStringLiteral("Photoshop (*.psd *.psdt)")) && filters.contains(QStringLiteral("PNG (*.png)")));
        // Chaque extension de la première ligne est dans un des types
        QStringList known;
        for (const QString& f : filters.mid(1)) known << f.mid(f.lastIndexOf(QLatin1Char('(')) + 1).chopped(1).split(QLatin1Char(' '));
        QStringList left;
        for (const QString& p : filters.first().mid(filters.first().lastIndexOf(QLatin1Char('(')) + 1).chopped(1).split(QLatin1Char(' ')))
            if (!known.contains(p)) left << p;
        QVERIFY2(left.isEmpty(), qPrintable(left.join(QLatin1Char(' '))));
    }

    // XPM2, sans les guillemets du C ; « ! » et l'espace peuvent être des clés de la palette (PhotoCraft #4264)
    void xpm2_443()
    {
        QTemporaryDir dir;
        const auto pixels = [&](const QByteArray& text) {
            const QString path = dir.filePath(QStringLiteral("a.xpm"));
            QFile f(path);
            if (!f.open(QIODevice::WriteOnly) || f.write(text) != text.size()) return QList<QRgb>();
            f.close();
            img::Document d(1, 1);
            QString error;
            if (!imageio::read(path, {}, d, error)) return QList<QRgb>();
            QList<QRgb> out;
            for (int y = 0; y < d.height(); ++y)
                for (int x = 0; x < d.width(); ++x) {
                    const img::Rgba8 p = d.layer(0).pixels.pixel(x - d.layer(0).x, y - d.layer(0).y);
                    out << qRgba(p.r, p.g, p.b, p.a);
                }
            return out;
        };
        const QList<QRgb> expected{qRgba(255, 0, 0, 255), qRgba(0, 0, 0, 0), qRgba(0, 0, 255, 255), qRgba(255, 0, 0, 255)};
        QCOMPARE(pixels("! XPM2\n! une remarque\n\n2 2 3 1\n! c #FF0000\n  c None\nb c #0000FF\n! \nb!\n"), expected);
        QCOMPARE(pixels("! XPM2\r\n2 2 3 1\r\n! c #FF0000\r\n  c None\r\nb c #0000FF\r\n! \r\nb!\r\n"), expected);
        // Un guillemet et une barre oblique inverse sont des clés comme les autres, même par deux
        QCOMPARE(pixels("! XPM2\n2 2 3 1\n\" c #FF0000\n  c None\n\\ c #0000FF\n\" \n\\\"\n"), expected);
        QCOMPARE(pixels("! XPM2\n2 2 3 2\n\"\\ c #FF0000\n   c None\n\\\" c #0000FF\n\"\\  \n\\\"\"\\\n"), expected);
        // Une image tronquée est refusée
        QCOMPARE(pixels("! XPM2\n2 2 3 1\n\" c #FF0000\n"), QList<QRgb>());
    }

    // Enregistrer sous propose ICO, jusqu'à 256 pixels de côté (PhotoCraft #4357)
    void saveIco443()
    {
        QVERIFY(saveformats::ids().contains(QStringLiteral("ico")));
        img::Document d(20, 10);
        d.layer(d.addLayer("Calque 1")).pixels.fillRect({0, 0, 10, 10}, {200, 100, 50, 255});
        QVERIFY(saveformats::keeping(d, saveformats::ids()).contains(QStringLiteral("ico")));
        QString error;
        const QByteArray bytes = imageio::write(d, QStringLiteral("ico"), {}, error);
        const QImage back = QImage::fromData(bytes, "ico");
        QCOMPARE(back.size(), QSize(20, 10));
        QCOMPARE(back.pixelColor(2, 2), QColor(200, 100, 50));
        QCOMPARE(back.pixelColor(15, 2).alpha(), 0);
        img::Document wide(257, 10);
        wide.addLayer("Calque 1");
        QVERIFY(!saveformats::keeping(wide, saveformats::ids()).contains(QStringLiteral("ico")));
        QVERIFY(imageio::write(wide, QStringLiteral("ico"), {}, error).isEmpty());
        QVERIFY(error.contains(QStringLiteral("256")));
    }

    // Un autre type choisi change l'extension proposée, même si la boîte du système garde le nom ; une extension tapée reste
    // (PhotoCraft #4328, #4394, #6121)
    void pickedSaveType443()
    {
        const QString psd = QStringLiteral("Photoshop (*.psd)"), jpg = QStringLiteral("JPEG (*.jpg *.jpeg)");
        const auto named = [&](const char* path, const QString& picked) { return saveformats::withPickedType(QLatin1String(path), QStringLiteral("psd"), psd, picked); };
        QCOMPARE(named("/a/b.psd", jpg), QStringLiteral("/a/b.jpg"));
        QCOMPARE(named("/a/B.PSD", jpg), QStringLiteral("/a/B.JPG"));
        QCOMPARE(named("/a/b", jpg), QStringLiteral("/a/b.jpg"));
        QCOMPARE(named("/a/b.jpeg", jpg), QStringLiteral("/a/b.jpeg"));
        QCOMPARE(named("/a/b.png", jpg), QStringLiteral("/a/b.png"));
        QCOMPARE(named("/a/b.psd", psd), QStringLiteral("/a/b.psd"));
        QCOMPARE(named("/a.b/c.psd", jpg), QStringLiteral("/a.b/c.jpg"));
    }

    // Orthographe ouvre la saisie du calque sur le mot, sans étape d'historique ; Ignorer et Remplacer gardent leur effet
    // (PhotoCraft #14188)
    void spellingOpensEdit443()
    {
        const QStringList savedWords = SpellingDialog::userWords();
        const auto restore = qScopeGuard([&] { SpellingDialog::setUserWords(savedWords); });
        SpellingDialog::setUserWords({});
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        img::TextContent t;
        t.text = "the brwon fox and recieve it";
        t.language = "en-US";
        t.size = 24;
        t.m = {1, 0, 0, 1, 40, 100};
        const int layer = s->newTextLayer(t, false);
        s->commit(QStringLiteral("Texte"));
        const auto state = [&] { return std::pair(s->history().count(), s->history().index()); };
        const auto before = state();
        const auto timer = [&] { // « Vérification terminée »
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        };
        {
            SpellingDialog dlg(&w, s, c);
            QVERIFY(dlg.start());
            QVERIFY(c->isEditingText());
            QCOMPARE(c->editedText().mid(c->textSelection().first, 5), QStringLiteral("brwon"));
            QCOMPARE(c->textSelection().second - c->textSelection().first, 5);
            dlg.findChild<QPushButton*>(QStringLiteral("spellingIgnore"))->click();
            QVERIFY(c->isEditingText());
            QCOMPARE(c->editedText().mid(c->textSelection().first, 7), QStringLiteral("recieve"));
            dlg.finish();
            QVERIFY(!c->isEditingText());
            QCOMPARE(state(), before);
            QCOMPARE(QString::fromStdString(s->doc().layer(layer).text->text), QString::fromStdString(t.text));
        }
        SpellingDialog dlg(&w, s, c);
        QVERIFY(dlg.start());
        dlg.changeToField()->setText(QStringLiteral("brown"));
        dlg.findChild<QPushButton*>(QStringLiteral("spellingChange"))->click();
        QCOMPARE(state().first, before.first + 1);
        QVERIFY(c->isEditingText());
        QCOMPARE(c->editedText(), QStringLiteral("the brown fox and recieve it"));
        dlg.changeToField()->setText(QStringLiteral("receive"));
        QTimer::singleShot(200, &dlg, timer);
        dlg.findChild<QPushButton*>(QStringLiteral("spellingChange"))->click(); // le dernier mot : fin de la vérification
        QVERIFY(!c->isEditingText());
        QCOMPARE(state().first, before.first + 1); // une seule étape pour toute la vérification
        QCOMPARE(s->doc().layer(layer).text->text, std::string("the brown fox and receive it"));
        // Avec l'outil Masque de texte, la saisie serait une sélection : le mot est seulement surligné
        w.setTool(Tool::HorizontalTypeMask);
        t.text = "brwon";
        s->newTextLayer(t, false);
        s->commit(QStringLiteral("Texte"));
        SpellingDialog masked(&w, s, c);
        QVERIFY(masked.start());
        QVERIFY(!c->isEditingText());
        masked.finish();
        QVERIFY(!s->doc().hasSelection());
    }

    // Une langue tirée de l'anglais garde les icônes des étapes : le nom anglais se retrouve dans son catalogue
    void historyIcons443()
    {
        const auto restore = qScopeGuard([saved = i18n::language()] { i18n::setLanguage(saved); });
        QVERIFY(i18n::englishOf(QStringLiteral("Neue Ebene")).isEmpty());
        const auto icon = [](const QString& label) {
            Session s(img::Document(4, 4), label);
            HistoryPanel panel;
            panel.setSession(&s);
            auto* list = panel.findChild<QListWidget*>(QStringLiteral("historyList"));
            return list->item(list->count() - 1)->icon().pixmap(32, 16).toImage();
        };
        const QImage layers = icon(QStringLiteral("Nouveau calque")), other = icon(QStringLiteral("Neue Ebene"));
        QVERIFY(layers != other); // en français, un nom inconnu
        i18n::setLanguage(QStringLiteral("de"));
        QCOMPARE(i18n::englishOf(QStringLiteral("Neue Ebene")), QStringLiteral("New Layer"));
        QCOMPARE(icon(QStringLiteral("Neue Ebene")), layers);
        QVERIFY(i18n::englishOf(QStringLiteral("pas au catalogue")).isEmpty());
    }

    // Préférences › Performances › Dessin à faible latence, sans effet par défaut (PhotoCraft #1343)
    void lowLatency443()
    {
        const auto restore = qScopeGuard([] { QSettings().remove(QStringLiteral("prefs/lowLatency")); });
        QSettings().remove(QStringLiteral("prefs/lowLatency"));
        QVERIFY(!Preferences::load().lowLatency);
        MainWindow w;
        QVERIFY(open(w));
        QTimer::singleShot(0, &w, [] {
            QWidget* dlg = nullptr;
            QTRY_VERIFY((dlg = QApplication::activeModalWidget()));
            auto* box = dlg->findChild<QCheckBox*>(QStringLiteral("prefsLowLatency"));
            QVERIFY(box && !box->isChecked());
            box->click();
            dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        w.command(QStringLiteral("edit.preferences.performance"))->trigger();
        QVERIFY(Preferences::load().lowLatency);
    }

    // Préférences › Interface › Échelle de l'interface, de 75 à 300 % (PhotoCraft #611, #2678)
    void uiScale443()
    {
        const auto restore = qScopeGuard([scale = qgetenv("QT_SCALE_FACTOR"), dpi = qgetenv("QT_ENABLE_HIGHDPI_SCALING"), had = qEnvironmentVariableIsSet("QT_SCALE_FACTOR"),
                                          hadDpi = qEnvironmentVariableIsSet("QT_ENABLE_HIGHDPI_SCALING")] {
            had ? qputenv("QT_SCALE_FACTOR", scale) : qunsetenv("QT_SCALE_FACTOR");
            hadDpi ? qputenv("QT_ENABLE_HIGHDPI_SCALING", dpi) : qunsetenv("QT_ENABLE_HIGHDPI_SCALING");
            QSettings().remove(QStringLiteral("prefs/uiScale"));
        });
        qunsetenv("QT_SCALE_FACTOR");
        for (const int none : {0, 33, -100}) Preferences::applyUiScale(none);
        QVERIFY(!qEnvironmentVariableIsSet("QT_SCALE_FACTOR"));
        Preferences::applyUiScale(125);
        QCOMPARE(qgetenv("QT_SCALE_FACTOR"), QByteArray("1.25"));
        QCOMPARE(qgetenv("QT_ENABLE_HIGHDPI_SCALING"), QByteArray("0"));
        Preferences::applyUiScale(200); // celle du lancement l'emporte
        QCOMPARE(qgetenv("QT_SCALE_FACTOR"), QByteArray("1.25"));
        // Choisie dans la boîte, elle est retenue
        MainWindow w;
        QVERIFY(open(w));
        QTimer::singleShot(0, &w, [] {
            QWidget* dlg = nullptr;
            QTRY_VERIFY((dlg = QApplication::activeModalWidget()));
            auto* box = dlg->findChild<QComboBox*>(QStringLiteral("prefsUiScale"));
            QVERIFY(box);
            QCOMPARE(box->count(), 17);
            QCOMPARE(box->currentIndex(), 0);
            box->setCurrentIndex(box->findData(150));
            dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        w.command(QStringLiteral("edit.preferences.interface"))->trigger();
        QCOMPARE(QSettings().value(QStringLiteral("prefs/uiScale")).toInt(), 150);
        QCOMPARE(Preferences::load().uiScale, 150);
    }

    // Couleurs… › Profil du moniteur › Automatique : le profil que le bureau donne à l'écran (PhotoCraft #569)
    void screenProfile443()
    {
        const auto restore = qScopeGuard([] { img::setScreenProfile({}); });
        const auto p3 = img::IccProfile::builtin("display-p3");
        QVERIFY(!img::displayFilter({}));
        QVERIFY(!img::setScreenProfile(img::IccProfile::builtin("lab-d50"))); // pas un profil d'écran
        QVERIFY(img::setScreenProfile(p3) && !img::setScreenProfile(p3));
        QCOMPARE(monitorprofile::name(), QString::fromStdString(p3->description()));
        const auto shown = img::displayFilter({});
        QVERIFY(shown);
        uint8_t px[4] = {255, 0, 0, 255};
        shown(px, 1, 1, 4);
        QVERIFY(px[0] < 250 && px[1] > 20); // le rouge sRVB dans un écran P3
        // Un profil choisi à la main l'emporte
        const auto settings = qScopeGuard([saved = img::colorSettings()] { img::colorSettings() = saved; });
        img::colorSettings().monitor = "srgb";
        QVERIFY(!img::displayFilter({}));
        img::colorSettings().monitor = "auto";
        QVERIFY(img::setScreenProfile({}));
        QVERIFY(!img::displayFilter({}));
#ifdef IMAGINE_COLORD
        // Un colord simulé, par une liaison directe
        QTemporaryDir dir;
        const auto file = [&](const char* name, const img::IccProfilePtr& p) {
            QFile f(dir.filePath(QLatin1String(name)));
            if (f.open(QIODevice::WriteOnly)) f.write(reinterpret_cast<const char*>(p->bytes().data()), qsizetype(p->bytes().size()));
            return f.fileName();
        };
        qDBusRegisterMetaType<QMap<QString, QString>>();
        qDBusRegisterMetaType<QList<QDBusObjectPath>>();
        FakeColord fake;
        fake.file = file("p3.icc", p3);
        QDBusServer server;
        if (!server.isConnected()) QSKIP("pas de D-Bus");
        QObject::connect(&server, &QDBusServer::newConnection, &server, [&](QDBusConnection bus) { bus.registerVirtualObject(QStringLiteral("/"), &fake, QDBusConnection::SubPath); });
        const auto ask = [&](const QString& output) {
            img::IccProfilePtr found;
            std::atomic_bool done = false;
            std::thread client([&] {
                {
                    const QDBusConnection bus = QDBusConnection::connectToPeer(server.address(), QStringLiteral("colord443"));
                    found = monitorprofile::fromColord(bus, {}, output);
                }
                QDBusConnection::disconnectFromPeer(QStringLiteral("colord443"));
                done = true;
            });
            const bool over = QTest::qWaitFor([&] { return done.load(); }, 20000);
            client.join();
            return over ? found : img::IccProfilePtr{};
        };
        const auto one = ask(QStringLiteral("DP-1"));
        QVERIFY(one);
        QCOMPARE(one->bytes(), p3->bytes());
        QVERIFY(!ask(QStringLiteral("HDMI-1")) && !ask(QStringLiteral("DP-9")));
        // Deux moniteurs du même nom, aux profils différents : aucun
        fake.second = file("srgb.icc", img::IccProfile::builtin("srgb"));
        QVERIFY(!ask(QStringLiteral("DP-1")) && ask(QStringLiteral("HDMI-1")));
#endif
    }
};

static const UiTestsIn<UiTest443ObjetsA> registered;

#include "test_443_objetsa.moc"
