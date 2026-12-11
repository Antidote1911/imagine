#include "i18n.h"

#include "core/translate.h"

#include <QApplication>
#include <QHash>
#include <QLibraryInfo>
#include <QLocale>
#include <QSettings>
#include <QTranslator>

#include <cstring>

namespace i18n {

namespace {

QString current = QStringLiteral("fr");

// Les textes de Qt Advanced Docking System sont en anglais : ce traducteur fournit leur version française
// (comme dans DollyDbg).
class AdsFrench : public QTranslator {
public:
    using QTranslator::QTranslator;
    QString translate(const char* context, const char* sourceText, const char*, int) const override
    {
        if (!context || !sourceText || (std::strncmp(context, "ads::", 5) != 0 && std::strcmp(context, "QObject") != 0)) return {};
        static const QHash<QByteArray, QString> fr{
            {"Bottom", QStringLiteral("Bas")},
            {"Close", QStringLiteral("Fermer")},
            {"Close Active Tab", QStringLiteral("Fermer l'onglet actif")},
            {"Close Group", QStringLiteral("Fermer le groupe")},
            {"Close Other Groups", QStringLiteral("Fermer les autres groupes")},
            {"Close Others", QStringLiteral("Fermer les autres")},
            {"Close Tab", QStringLiteral("Fermer l'onglet")},
            {"Detach", QStringLiteral("Détacher")},
            {"Detach Group", QStringLiteral("Détacher le groupe")},
            {"Left", QStringLiteral("Gauche")},
            {"List All Tabs", QStringLiteral("Liste des onglets")},
            {"Minimize", QStringLiteral("Réduire")},
            {"Pin", QStringLiteral("Épingler")},
            {"Pin Active Tab (Press Ctrl to Pin Group)", QStringLiteral("Épingler l'onglet actif (Ctrl : tout le groupe)")},
            {"Pin Group", QStringLiteral("Épingler le groupe")},
            {"Pin Group To...", QStringLiteral("Épingler le groupe sur…")},
            {"Pin To...", QStringLiteral("Épingler sur…")},
            {"Right", QStringLiteral("Droite")},
            {"Show View", QStringLiteral("Afficher le panneau")},
            {"Top", QStringLiteral("Haut")},
            {"Unpin (Dock)", QStringLiteral("Détacher de la bordure (ancrer)")},
        };
        return fr.value(QByteArray(sourceText));
    }
    bool isEmpty() const override { return false; }
};

} // namespace

QString language() { return current; }

bool english() { return current == QLatin1String("en"); }

void setLanguage(const QString& code) { current = code == QLatin1String("en") ? QStringLiteral("en") : QStringLiteral("fr"); }

QString systemLanguage()
{
    for (const QString& name : QLocale::system().uiLanguages())
        if (name.startsWith(QLatin1String("fr"))) return QStringLiteral("fr");
    return QStringLiteral("en");
}

QString savedLanguage()
{
    // IMAGINE_LANG=fr ou en : pour les essais et les captures, sans toucher aux préférences
    const QString forced = qEnvironmentVariable("IMAGINE_LANG");
    if (forced == QLatin1String("fr") || forced == QLatin1String("en")) return forced;
    const QString saved = QSettings().value(QStringLiteral("prefs/language")).toString();
    return saved == QLatin1String("fr") || saved == QLatin1String("en") ? saved : systemLanguage();
}

void install(QApplication& app)
{
    setLanguage(savedLanguage());
    // Textes du cœur (messages, noms des préréglages) : traduits par Qt, contexte « core »
    img::setTranslator([](const char* context, const char* text) { return QCoreApplication::translate(context, text).toStdString(); });
    if (english()) {
        // Textes d'Imagine (ressource :/i18n, produite à partir de translations/imagine_en.ts)
        auto* imagine = new QTranslator(&app);
        if (imagine->load(QStringLiteral(":/i18n/imagine_en.qm"))) QApplication::installTranslator(imagine);
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        return;
    }
    QLocale::setDefault(QLocale(QLocale::French, QLocale::France));
    // Textes de Qt (boîtes standard, menus contextuels des champs) : fichiers installés avec Qt, ou copiés à
    // côté du programme sous Windows
    // (qtbase_fr.qm sous Linux ; qt_fr.qm, qui le contient, dans le dossier préparé par windeployqt)
    auto* qt = new QTranslator(&app);
    const QString dirs[] = {QLibraryInfo::path(QLibraryInfo::TranslationsPath), QApplication::applicationDirPath() + QStringLiteral("/translations")};
    bool loaded = false;
    for (const QString& dir : dirs)
        for (const QString& name : {QStringLiteral("qtbase"), QStringLiteral("qt")})
            if (!loaded) loaded = qt->load(QLocale(QLocale::French), name, QStringLiteral("_"), dir);
    if (loaded) QApplication::installTranslator(qt);
    QApplication::installTranslator(new AdsFrench(&app));
}

} // namespace i18n
