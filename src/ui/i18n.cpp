#include "i18n.h"

#include "core/translate.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QLibraryInfo>
#include <QLocale>
#include <QSettings>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <utility>

namespace i18n {

namespace {

QString current = QStringLiteral("fr");

// Les textes de Qt Advanced Docking System sont en anglais : ce traducteur fournit leur version française
// (comme dans DollyDbg). La boîte de fichiers de Qt (sans boîte du système) a aussi des libellés que son catalogue français
// ne traduit pas, leur raccourci ayant changé.
class AdsFrench : public QTranslator {
public:
    using QTranslator::QTranslator;
    QString translate(const char* context, const char* sourceText, const char*, int) const override
    {
        if (!context || !sourceText) return {};
        if (std::strcmp(context, "QFileDialog") == 0 || std::strcmp(context, "QAbstractFileIconProvider") == 0) {
            static const QHash<QByteArray, QString> files{
                {"&Look in:", QStringLiteral("&Voir dans :")},
                {"Files of &type:", QStringLiteral("Fichiers de &type :")},
                {"Drive", QStringLiteral("Lecteur")},
                {"Folder", QStringLiteral("Dossier")},
                {"Unknown", QStringLiteral("Inconnu")},
            };
            return files.value(QByteArray(sourceText));
        }
        if (std::strncmp(context, "ads::", 5) != 0 && std::strcmp(context, "QObject") != 0) return {};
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

using Catalog = QHash<QByteArray, QByteArray>; // texte anglais, traduction (UTF-8) ; un pluriel : ses formes, séparées par « | »

const QByteArray kPlural = "@plural\t"; // devant le texte anglais, pour qu'il ne se confonde pas avec un texte simple

QByteArray unescape(QByteArrayView text)
{
    QByteArray out;
    out.reserve(text.size());
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text[i] != '\\' || i + 1 == text.size()) {
            out += text[i];
            continue;
        }
        const char c = text[++i];
        out += c == 'n' ? '\n' : c == 't' ? '\t' : c;
    }
    return out;
}

const QString kCatalogs = QStringLiteral(":/languages");

// Lu à la première demande, gardé jusqu'à la fin ; des calculs en arrière-plan traduisent aussi leurs messages
const Catalog& catalog(const QString& code)
{
    static std::mutex lock;
    static std::map<QString, Catalog> read; // ses éléments ne bougent pas quand il grandit
    const std::scoped_lock guard(lock);
    if (const auto it = read.find(code); it != read.end()) return it->second;
    Catalog rows;
    QFile f(kCatalogs + QLatin1Char('/') + code + QStringLiteral(".tsv"));
    if (f.open(QIODevice::ReadOnly)) {
        const QByteArray all = f.readAll();
        for (qsizetype from = 0; from < all.size();) {
            qsizetype end = all.indexOf('\n', from);
            if (end < 0) end = all.size();
            const QByteArrayView line = QByteArrayView(all).sliced(from, end - from);
            if (line.startsWith(kPlural)) {
                const QByteArrayView rest = line.sliced(kPlural.size());
                if (const qsizetype tab = rest.indexOf('\t'); tab > 0)
                    for (const QByteArray& form : unescape(rest.first(tab)).split('|')) rows.insert(kPlural + form, unescape(rest.sliced(tab + 1)));
            } else if (const qsizetype tab = line.indexOf('\t'); tab > 0) rows.insert(unescape(line.first(tab)), unescape(line.sliced(tab + 1)));
            from = end + 1;
        }
    }
    return read.emplace(code, std::move(rows)).first->second;
}

// Un nom de langue sans ses accents, pour le classement
QString sortKey(const QString& name)
{
    QString out;
    for (const QChar c : name.normalized(QString::NormalizationForm_D).toLower())
        if (!c.isMark()) out += c;
    return out;
}

bool offered(const QString& code) { return std::ranges::any_of(languages(), [&](const Language& l) { return l.code == code; }); }

} // namespace

QString language() { return current; }

bool english() { return current != QLatin1String("fr"); }

QString withAccessKey(const QString& label, char french, char english)
{
    QString shown = QString(label).replace(QLatin1Char('&'), QLatin1String("&&"));
    const char letter = current == QLatin1String("fr") ? french : current == QLatin1String("en") ? english : '\0';
    if (const qsizetype at = letter ? shown.indexOf(QLatin1Char(letter), 0, Qt::CaseInsensitive) : -1; at >= 0) shown.insert(at, QLatin1Char('&'));
    return shown;
}

void setLanguage(const QString& code) { current = offered(code) ? code : QStringLiteral("fr"); }

const std::vector<Language>& languages()
{
    static const std::vector<Language> all = [] {
        std::vector<Language> l{{QStringLiteral("en"), QStringLiteral("English")}, {QStringLiteral("fr"), QStringLiteral("Français")}};
        for (const QString& file : QDir(kCatalogs).entryList({QStringLiteral("*.tsv")}, QDir::Files)) {
            QFile f(kCatalogs + QLatin1Char('/') + file);
            if (!f.open(QIODevice::ReadOnly)) continue;
            const QByteArray first = f.readLine().trimmed(); // « @name », tabulation, nom
            if (first.startsWith("@name\t")) l.push_back({file.chopped(4), QString::fromUtf8(first.sliced(6))});
        }
        std::ranges::sort(l.begin() + 1, l.end(), {}, [](const Language& x) { return sortKey(x.name); });
        return l;
    }();
    return all;
}

QString fromTag(const QString& tag)
{
    const QString base = tag.section(QLatin1Char('.'), 0, 0).section(QLatin1Char('@'), 0, 0).replace(QLatin1Char('_'), QLatin1Char('-')).toLower();
    const QStringList parts = base.split(QLatin1Char('-'), Qt::SkipEmptyParts);
    if (parts.isEmpty()) return {};
    const QString& primary = parts.first();
    if (primary == QLatin1String("c") || primary == QLatin1String("posix")) return QStringLiteral("en");
    // Du plus précis au plus général
    for (qsizetype n = parts.size(); n > 1; --n)
        if (const QString code = parts.first(n).join(QLatin1Char('-')); offered(code)) return code;
    // Une seule écriture ou une seule région proposée : elle vaut mieux que l'anglais (règles de PhotoCraft)
    if (primary == QLatin1String("zh")) {
        const bool script = parts.contains(QStringLiteral("hans")) || parts.contains(QStringLiteral("hant"));
        const bool traditional = script ? parts.contains(QStringLiteral("hant"))
                                        : parts.contains(QStringLiteral("tw")) || parts.contains(QStringLiteral("hk")) || parts.contains(QStringLiteral("mo"));
        return traditional ? QStringLiteral("zh-hant") : QStringLiteral("zh-hans");
    }
    static const QHash<QString, QString> only{{QStringLiteral("pt"), QStringLiteral("pt-br")}, {QStringLiteral("sr"), QStringLiteral("sr-latn")},
                                              {QStringLiteral("no"), QStringLiteral("nb")},    {QStringLiteral("nn"), QStringLiteral("nb")},
                                              {QStringLiteral("iw"), QStringLiteral("he")}};
    const QString code = only.value(primary, primary);
    return offered(code) ? code : QString();
}

QLocale locale(const QString& code)
{
    // La région choisie écrit ses nombres en chiffres latins (l'arabe d'Égypte a les siens)
    static const QHash<QString, QString> names{{QStringLiteral("en"), QStringLiteral("en_US")},      {QStringLiteral("fr"), QStringLiteral("fr_FR")},
                                               {QStringLiteral("ar"), QStringLiteral("ar_AE")},      {QStringLiteral("zh-hans"), QStringLiteral("zh_CN")},
                                               {QStringLiteral("zh-hant"), QStringLiteral("zh_TW")}, {QStringLiteral("pt-br"), QStringLiteral("pt_BR")},
                                               {QStringLiteral("sr-latn"), QStringLiteral("sr_Latn_RS")}};
    return QLocale(names.value(code, code));
}

const char* fromEnglish(const char* text)
{
    if (current == QLatin1String("fr") || current == QLatin1String("en")) return text;
    const Catalog& rows = catalog(current);
    const auto it = rows.constFind(QByteArray::fromRawData(text, qsizetype(std::strlen(text))));
    return it == rows.constEnd() ? text : it->constData();
}

int pluralForm(const QString& code, int n)
{
    n = std::abs(n);
    const int ten = n % 10, hundred = n % 100;
    const auto few = [&] { return ten >= 2 && ten <= 4 && (hundred < 12 || hundred > 14); };
    const auto in = [&](std::initializer_list<const char*> codes) { return std::ranges::any_of(codes, [&](const char* c) { return code == QLatin1String(c); }); };
    if (in({"ja", "zh-hans", "zh-hant", "id", "ko", "vi", "th"})) return 0;
    if (in({"pt-br", "hi", "gu", "kn", "fr"})) return n > 1;
    if (in({"ru", "uk", "sr-latn", "bs"})) return ten == 1 && hundred != 11 ? 0 : few() ? 1 : 2;
    if (in({"cs"})) return n == 1 ? 0 : n >= 2 && n <= 4 ? 1 : 2;
    if (in({"pl"})) return n == 1 ? 0 : few() ? 1 : 2;
    if (in({"he"})) return n == 1 ? 0 : n == 2 ? 1 : 2;
    if (in({"ro"})) return n == 1 ? 0 : n == 0 || (hundred >= 1 && hundred <= 19) ? 1 : 2;
    if (in({"ar"})) return n <= 2 ? n : hundred >= 3 && hundred <= 10 ? 3 : hundred >= 11 ? 4 : 5;
    return n != 1;
}

QString englishOf(const QString& shown)
{
    if (current == QLatin1String("fr") || current == QLatin1String("en")) return {};
    static QString code;
    static Catalog back; // l'interface seule la demande, d'un seul fil
    if (std::exchange(code, current) != current) {
        back.clear();
        for (const auto& [text, translated] : catalog(current).asKeyValueRange())
            if (!text.startsWith(kPlural)) back.insert(translated, text);
    }
    return QString::fromUtf8(back.value(shown.toUtf8()));
}

CatalogTranslator::CatalogTranslator(const QString& code, QObject* parent) : QTranslator(parent), code_(code)
{
    Q_UNUSED(english_.load(QStringLiteral(":/i18n/imagine_en.qm")));
}

QString CatalogTranslator::translate(const char* context, const char* sourceText, const char* disambiguation, int n) const
{
    if (!context || !sourceText) return {};
    QString english = english_.translate(context, sourceText, disambiguation, n);
    // Les textes de Qt Advanced Docking System sont déjà en anglais ; ceux de Qt vont à son propre traducteur
    if (english.isEmpty() && std::strncmp(context, "ads::", 5) == 0) english = QString::fromUtf8(sourceText);
    if (english.isEmpty()) return {};
    const Catalog& rows = catalog(code_);
    if (n >= 0)
        if (const auto it = rows.constFind(kPlural + english.toUtf8()); it != rows.constEnd()) {
            const QList<QByteArray> forms = it->split('|');
            return QString::fromUtf8(forms[std::min<qsizetype>(pluralForm(code_, n), forms.size() - 1)]);
        }
    const auto it = rows.constFind(english.toUtf8());
    return it == rows.constEnd() ? english : QString::fromUtf8(*it);
}

QString systemLanguage()
{
    for (const QString& name : QLocale::system().uiLanguages())
        if (const QString code = fromTag(name); !code.isEmpty()) return code;
    return QStringLiteral("en");
}

QString savedLanguage()
{
    // IMAGINE_LANG=fr, en, de… : pour les essais et les captures, sans toucher aux préférences
    const QString forced = qEnvironmentVariable("IMAGINE_LANG");
    if (offered(forced)) return forced;
    const QString saved = QSettings().value(QStringLiteral("prefs/language")).toString();
    return offered(saved) ? saved : systemLanguage();
}

void install(QApplication& app)
{
    setLanguage(savedLanguage());
    // Textes du cœur (messages, noms des préréglages) : traduits par Qt, contexte « core »
    img::setTranslator([](const char* context, const char* text) { return QCoreApplication::translate(context, text).toStdString(); });
    QLocale::setDefault(locale(current));
    if (current == QLatin1String("en")) {
        // Textes d'Imagine (ressource :/i18n, produite à partir de translations/imagine_en.ts)
        auto* imagine = new QTranslator(&app);
        if (imagine->load(QStringLiteral(":/i18n/imagine_en.qm"))) QApplication::installTranslator(imagine);
        return;
    }
    // Arabe, hébreu, ourdou : la fenêtre se lit de droite à gauche
    app.setLayoutDirection(QLocale().textDirection());
    // Textes de Qt (boîtes standard, menus contextuels des champs) : fichiers installés avec Qt, ou copiés à
    // côté du programme sous Windows
    // (qtbase_fr.qm sous Linux ; qt_fr.qm, qui le contient, dans le dossier préparé par windeployqt)
    auto* qt = new QTranslator(&app);
    const QString dirs[] = {QLibraryInfo::path(QLibraryInfo::TranslationsPath), QApplication::applicationDirPath() + QStringLiteral("/translations")};
    bool loaded = false;
    for (const QString& dir : dirs)
        for (const QString& name : {QStringLiteral("qtbase"), QStringLiteral("qt")})
            if (!loaded) loaded = qt->load(QLocale(), name, QStringLiteral("_"), dir);
    if (loaded) QApplication::installTranslator(qt);
    if (current == QLatin1String("fr")) QApplication::installTranslator(new AdsFrench(&app));
    else QApplication::installTranslator(new CatalogTranslator(current, &app));
}

} // namespace i18n
