// Programme ui_test : joue les essais demandés, ou tous, classe après classe
#include "common.h"

std::vector<std::pair<const QMetaObject*, UiTestMaker>>& uiTests()
{
    static std::vector<std::pair<const QMetaObject*, UiTestMaker>> all;
    return all;
}

static bool hasTest(const QMetaObject* tests, const QByteArray& name)
{
    const int i = tests->indexOfMethod(name + "()");
    return i >= QObject::staticMetaObject.methodCount() && tests->method(i).access() == QMetaMethod::Private;
}

// QtTest ne joue qu'une classe à la fois. « nom » ou « nom:cas » va à la classe qui le contient ; les options vont à toutes
static int runTests(int argc, char** argv)
{
    auto all = uiTests();
    std::ranges::sort(all, {}, [](const auto& t) { return QByteArray(t.first->className()); });
    std::vector<QByteArray> options, names;
    int only = -1;
    for (int i = 1; i < argc; ++i) {
        const QByteArray a(argv[i]);
        if (a == "--class" && i + 1 < argc) only = QByteArray(argv[++i]).toInt();
        else if (a.startsWith('-') || (i > 1 && QByteArrayList{"-o", "-maxwarnings", "-eventdelay", "-keydelay", "-mousedelay", "-iterations", "-median", "-minimumvalue",
                                                               "-minimumtotal", "-perfcounter", "-repeat"}.contains(argv[i - 1])))
            options.push_back(a);
        else
            names.push_back(a);
    }
    const auto has = [&](const char* option) { return std::ranges::find(options, QByteArray(option)) != options.end(); };
    if (has("-functions")) {
        for (const auto& [tests, make] : all)
            for (int i = QObject::staticMetaObject.methodCount(); i < tests->methodCount(); ++i) {
                const QByteArray name = tests->method(i).name();
                if (tests->method(i).access() != QMetaMethod::Private || name.endsWith("_data") || name == "initTestCase" || name == "init" || name == "cleanup") continue;
                std::printf("%s()\n", name.constData());
            }
        return 0;
    }
    if (has("-datatags") && only < 0) { // QtTest termine le programme après la liste d'une classe
        std::fflush(stdout);
        int failed = 0;
        for (size_t i = 0; i < all.size(); ++i)
            failed += QProcess::execute(QCoreApplication::applicationFilePath(), {QStringLiteral("--class"), QString::number(i), QStringLiteral("-datatags")}) != 0;
        return failed;
    }
    for (const auto& name : names)
        if (std::ranges::none_of(all, [&](const auto& t) { return hasTest(t.first, name.split(':')[0]); })) {
            std::printf("Essai inconnu : %s\n", name.constData());
            return 1;
        }
    int failed = 0;
    for (size_t i = 0; i < all.size(); ++i) {
        if (only >= 0 && size_t(only) != i) continue;
        std::vector<QByteArray> chosen{argv[0]};
        chosen.insert(chosen.end(), options.begin(), options.end());
        const size_t before = chosen.size();
        for (const auto& name : names)
            if (hasTest(all[i].first, name.split(':')[0])) chosen.push_back(name);
        if (!names.empty() && chosen.size() == before) continue;
        std::vector<char*> args;
        for (auto& a : chosen) args.push_back(a.data());
        const auto tests = all[i].second();
        failed += QTest::qExec(tests.get(), int(args.size()), args.data());
    }
    return failed;
}

int main(int argc, char** argv)
{
    if (!qgetenv("QT_QPA_PLATFORM").startsWith("offscreen:")) qputenv("QT_QPA_PLATFORM", "offscreen"); // un essai peut décrire ses écrans
    // Hors écran, garder aussi les polices, les boutons et les boîtes de Qt, quel que soit le thème du bureau.
    qunsetenv("QT_QPA_PLATFORMTHEME");
    QApplication app(argc, argv);
    QApplication::setApplicationVersion(QStringLiteral(IMAGINE_VERSION));
    if (argc == 4 && QByteArray(argv[1]) == "--diagnostic-probe") {
        QStandardPaths::setTestModeEnabled(true);
        const auto path = QString::fromLocal8Bit(argv[2]);
        if (!diagnostics::recover(path).isEmpty() || !diagnostics::start(path)) return 3;
        diagnostics::graphicsReady();
        img::Document doc(80, 60);
        doc.addLayer("CONFIDENTIEL");
        doc.addGroup("CONFIDENTIEL");
        Session session(std::move(doc), QStringLiteral("CONFIDENTIEL"));
        session.markSaved(QDir(path).filePath("CONFIDENTIEL.png"));
        ToolState tools;
        tools.tool = Tool::CloneStamp;
        diagnostics::input("pointer.press", &session, &tools, Qt::LeftButton, Qt::AltModifier, false, 1, false);
#ifdef Q_OS_LINUX
        if (QByteArray(argv[3]) == "signal" || QByteArray(argv[3]) == "read") {
            if (prctl(PR_SET_DUMPABLE, 0) != 0) return 4;
            if (QByteArray(argv[3]) == "read") {
                void* page = mmap(nullptr, 4096, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
                if (page == MAP_FAILED) return 5;
                return *static_cast<volatile unsigned char*>(page);
            }
            std::raise(SIGABRT);
        }
#endif
        std::_Exit(42);
    }
    if (argc == 4 && QByteArray(argv[1]) == "--copy-probe") { // des copies sans fin, jusqu'à être tué (recoveryCutShort)
        RecoveryStore store(QString::fromLocal8Bit(argv[2]));
        const auto left = store.claim();
        const QString key = left.empty() ? store.newKey() : left[0].key;
        QString error;
        for (int n = QByteArray(argv[3]).toInt() + 1;; ++n) {
            RecoveryStore::Info info;
            info.name = QString::number(n);
            if (!store.write(key, copyProbe(n), info, error)) return 3;
            std::printf("%d\n", n);
            std::fflush(stdout);
        }
    }
    theme::apply(app);
    // Un essai lit le document dès sa commande faite, même sur une machine lente ; ceux du calcul en retard règlent leur attente
    Session::wholeWaitMs = 60000 * kPatience;
    return runTests(argc, argv);
}
