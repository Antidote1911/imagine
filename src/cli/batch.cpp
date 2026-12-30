// imagine-cli batch et droplet : les règles de photocraft-cli (batch.rs, actions.rs, batch_naming.rs), les actions jouées
// par le panneau Actions du programme
#include "tasks.h"

#include "actionspanel.h"
#include "batchdialog.h"
#include "canvaswidget.h"
#include "core/psd/atn.h"
#include "filebands.h"
#include "files.h"
#include "player.h"
#include "session.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSaveFile>

namespace cli {

namespace {

using img::json::Value;

QString str(const std::string& s) { return QString::fromStdString(s); }

// Les actions à jouer : des ensembles du panneau et la place de celle qui a été choisie
struct Actions {
    std::vector<img::ActionSet> sets;
    int set = 0, action = 0;
    QStringList warnings;
};

QString quoted(const std::vector<img::Action>& actions)
{
    QStringList names;
    for (const img::Action& a : actions) names << QStringLiteral("`%1`").arg(str(a.name));
    return names.join(QStringLiteral(", "));
}

// L'action nommée, ou la seule
void pick(Actions& out, const Args& args)
{
    std::vector<img::Action> all;
    for (const img::ActionSet& s : out.sets) all.insert(all.end(), s.actions.begin(), s.actions.end());
    if (all.empty()) throw Error{text(QT_TRANSLATE_NOOP("cli", "%1 : l'ensemble n'a pas d'action")).arg(args.value("actions"))};
    if (!args.has("action")) {
        if (all.size() > 1)
            throw Error{text(QT_TRANSLATE_NOOP("cli", "l'ensemble a %1 actions : choisissez-en une avec --action <nom> (%2)")).arg(all.size()).arg(quoted(all))};
        for (size_t s = 0; s < out.sets.size(); ++s)
            if (!out.sets[s].actions.empty()) out.set = static_cast<int>(s);
        return;
    }
    const std::string name = args.value("action").toStdString();
    for (size_t s = 0; s < out.sets.size(); ++s)
        for (size_t a = 0; a < out.sets[s].actions.size(); ++a)
            if (out.sets[s].actions[a].name == name) {
                out.set = static_cast<int>(s);
                out.action = static_cast<int>(a);
                return;
            }
    throw Error{text(QT_TRANSLATE_NOOP("cli", "aucune action nommée `%1` dans l'ensemble (il a %2)")).arg(args.value("action"), quoted(all))};
}

img::ActionStep readStep(const Value& v)
{
    const auto bad = [] { return Error{text(QT_TRANSLATE_NOOP("cli", "chaque étape est un identifiant, [id, réglages] ou {\"command\": id, \"params\": réglages}"))}; };
    const auto made = [](const std::string& id, const Value& params) {
        try {
            return laterStepFor(str(id), params);
        } catch (const Error& e) {
            throw Error{QStringLiteral("`%1`: %2").arg(str(id), e.message)};
        }
    };
    if (v.isString()) return made(v.toString(), Value());
    if (v.isArray()) {
        if (v.items().empty() || v.items().size() > 2 || !v.items()[0].isString()) throw bad();
        return made(v.items()[0].toString(), v.items().size() > 1 ? v.items()[1] : Value());
    }
    const Value* id = v.find("command");
    if (!id) id = v.find("id");
    if (!id || !id->isString()) throw bad();
    const Value* values = v.find("values");
    if (!values) values = v.find("params");
    img::ActionStep step = made(id->toString(), values ? *values : Value());
    if (const Value* on = v.find("enabled"); on && on->isBool()) step.enabled = on->toBool();
    return step;
}

std::vector<img::ActionStep> readSteps(const Value& list)
{
    if (!list.isArray()) throw Error{text(QT_TRANSLATE_NOOP("cli", "les étapes doivent être une liste"))};
    std::vector<img::ActionStep> out;
    for (const Value& v : list.items()) out.push_back(readStep(v));
    return out;
}

Actions loadActions(const Args& args)
{
    Actions out;
    const QString path = args.value("actions");
    QFile f(path);
    if (QFileInfo(path).isDir() || !f.open(QIODevice::ReadOnly))
        throw Error{QStringLiteral("%1: %2").arg(QDir::toNativeSeparators(path), QFileInfo(path).isDir() ? text(QT_TRANSLATE_NOOP("cli", "c'est un dossier")) : f.errorString())};
    QByteArray bytes = f.readAll();
    const bool atn = path.endsWith(QLatin1String(".atn"), Qt::CaseInsensitive) || (bytes.size() >= 4 && bytes.startsWith(QByteArray(3, '\0')) && (bytes[3] == 12 || bytes[3] == 16));
    if (atn) {
        img::atn::Report report;
        out.sets = img::atn::read(std::span(reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size())), report);
        if (out.sets.empty()) throw Error{QStringLiteral("%1: %2").arg(QDir::toNativeSeparators(path), str(report.error))};
        pick(out, args);
        const std::string& name = out.sets[static_cast<size_t>(out.set)].actions[static_cast<size_t>(out.action)].name;
        for (const auto& k : report.kept)
            if (k.action == name) out.warnings << text(QT_TRANSLATE_NOOP("cli", "`%1` : l'étape de Photoshop « %2 » n'a pas encore d'équivalent dans Imagine")).arg(str(k.action), str(k.step));
        return out;
    }
    if (bytes.startsWith("\xEF\xBB\xBF")) bytes.remove(0, 3);
    std::string why;
    const std::string source = bytes.toStdString();
    const std::optional<Value> root = img::json::parse(source, &why);
    if (!root) throw Error{QStringLiteral("actions JSON: ") + str(why)};
    if (root->find("imagineActions")) { // l'ensemble qu'enregistre le panneau Actions
        auto sets = img::actionsFromJson(source);
        if (!sets) throw Error{text(QT_TRANSLATE_NOOP("cli", "%1 : l'ensemble d'actions est illisible")).arg(path)};
        out.sets = std::move(*sets);
        pick(out, args);
        return out;
    }
    const auto single = [&](img::Action action) {
        if (args.has("action")) throw Error{text(QT_TRANSLATE_NOOP("cli", "--action choisit une action d'un ensemble, mais ce fichier n'a que les étapes d'une action"))};
        if (action.name.empty()) action.name = "batch";
        out.sets = {{"imagine-cli", {std::move(action)}}};
        return out;
    };
    if (root->find("imagineDroplet")) {
        QString error;
        auto sets = img::actionsFromJson(root->find("actions") ? root->find("actions")->dump() : std::string());
        if (!sets || sets->empty() || sets->front().actions.empty()) throw Error{text(QT_TRANSLATE_NOOP("cli", "%1 : l'action du droplet est illisible")).arg(path)};
        single(sets->front().actions.front());
        out.sets.insert(out.sets.end(), sets->begin() + 1, sets->end()); // les actions qu'elle appelle
        return out;
    }
    const Value* list = root->find("actions");
    if (!list) list = &*root;
    const bool isSet = list->isArray() && !list->items().empty() && std::ranges::all_of(list->items(), [](const Value& v) { return v.find("name") && v.find("name")->isString(); });
    if (isSet) {
        img::ActionSet set{"imagine-cli", {}};
        for (const Value& v : list->items()) {
            img::Action a;
            a.name = v.find("name")->toString();
            if (const Value* steps = v.find("steps")) a.steps = readSteps(*steps);
            if (const Value* off = v.find("disabled"); off && off->isArray())
                for (const Value& i : off->items())
                    if (i.isNumber() && i.toNumber() >= 0 && i.toNumber() < double(a.steps.size())) a.steps[static_cast<size_t>(i.toNumber())].enabled = false;
            set.actions.push_back(std::move(a));
        }
        out.sets = {std::move(set)};
        pick(out, args);
        return out;
    }
    if (list->isObject()) {
        const Value* steps = list->find("steps");
        if (!steps)
            if (const Value* a = list->find("action")) steps = a->isObject() && a->find("steps") ? a->find("steps") : a;
        if (!steps) throw Error{text(QT_TRANSLATE_NOOP("cli", "%1 : ni « actions » ni « steps »")).arg(path)};
        list = steps;
    }
    return single({.name = {}, .steps = readSteps(*list)});
}

// Les images du dossier ; tree : ses fichiers, puis ceux de chaque sous-dossier dans l'ordre des noms
void collect(const QString& dir, const QString& skip, bool tree, int depth, QSet<QString>& seen, QStringList& out)
{
    const QString real = QFileInfo(dir).canonicalFilePath();
    if (depth > 32 || seen.contains(real)) return;
    seen.insert(real);
    out += imagesIn(dir);
    if (out.size() > 100000) throw Error{text(QT_TRANSLATE_NOOP("cli", "plus de 100 000 images dans « %1 »")).arg(dir)};
    if (!tree) return;
    QStringList names = QDir(dir).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden, QDir::NoSort);
    std::ranges::sort(names, [](const QString& a, const QString& b) { return a.toUtf8() < b.toUtf8(); });
    for (const QString& n : names) {
        const QString sub = dir.endsWith(QLatin1Char('/')) ? dir + n : dir + QLatin1Char('/') + n;
        if (!skip.isEmpty() && QFileInfo(sub).canonicalFilePath() == skip) continue;
        collect(sub, skip, tree, depth + 1, seen, out);
    }
}

// Le format du fichier, ou PSD pour ceux qu'Imagine ne sait que lire ; une image sans extension devient un PNG
QString sameFormat(const QString& path)
{
    const QString name = QFileInfo(path).fileName();
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0) return QStringLiteral("png");
    const QString ext = name.mid(dot + 1).toLower();
    static const QSet<QString> readOnly{QStringLiteral("psdt"), QStringLiteral("pcx"), QStringLiteral("xpm"), QStringLiteral("cin"), QStringLiteral("heic"), QStringLiteral("heif")};
    return canWrite(ext) && !readOnly.contains(ext) ? ext : QStringLiteral("psd");
}

// --naming (batch_naming.rs) : le nom entier vient du modèle ; les accolades d'un nom de fichier restent telles quelles
QString letters(quint64 n, bool upper)
{
    QString out;
    for (; n > 0; n /= 26) {
        --n;
        out.prepend(QChar(ushort((upper ? 'A' : 'a') + n % 26)));
    }
    return out;
}

QString expand(const QString& pattern, const QString& stem, const QString& ext, quint32 serial, const QDate& today)
{
    QString out;
    qsizetype at = 0;
    while (at < pattern.size()) {
        const QChar c = pattern[at];
        if (c == QLatin1Char('}')) throw Error{text(QT_TRANSLATE_NOOP("cli", "--naming: accolade fermante sans ouvrante"))};
        if (c != QLatin1Char('{')) {
            out += c;
            ++at;
            continue;
        }
        const qsizetype end = pattern.indexOf(QLatin1Char('}'), at);
        if (end < 0) throw Error{text(QT_TRANSLATE_NOOP("cli", "--naming: élément sans accolade fermante"))};
        const QString token = pattern.mid(at + 1, end - at - 1);
        at = end + 1;
        static const QHash<QString, QString> dates{{QStringLiteral("date"), QStringLiteral("yyyy-MM-dd")},      {QStringLiteral("date:mmddyy"), QStringLiteral("MMddyy")},
                                                   {QStringLiteral("date:mmdd"), QStringLiteral("MMdd")},         {QStringLiteral("date:yyyymmdd"), QStringLiteral("yyyyMMdd")},
                                                   {QStringLiteral("date:yymmdd"), QStringLiteral("yyMMdd")},     {QStringLiteral("date:yyddmm"), QStringLiteral("yyddMM")},
                                                   {QStringLiteral("date:ddmmyy"), QStringLiteral("ddMMyy")}};
        static const QRegularExpression serials(QStringLiteral("^serial:\\+?0*([1-4])$"));
        if (token == QLatin1String("name")) out += stem;
        else if (token == QLatin1String("NAME")) out += stem.toUpper();
        else if (token == QLatin1String("Name")) out += stem.left(1).toUpper() + stem.mid(1).toLower();
        else if (token == QLatin1String("serial")) out += QStringLiteral("%1").arg(serial, 3, 10, QLatin1Char('0'));
        else if (const auto m = serials.match(token); m.hasMatch()) out += QStringLiteral("%1").arg(serial, m.captured(1).toInt(), 10, QLatin1Char('0'));
        else if (token == QLatin1String("letter") || token == QLatin1String("LETTER")) out += letters(serial, token == QLatin1String("LETTER"));
        else if (dates.contains(token)) out += today.toString(dates.value(token));
        else if (token == QLatin1String("ext") || token == QLatin1String("EXT")) {
            // Le point ne s'ajoute qu'à l'extension finale, s'il n'est pas déjà dans le modèle
            if (at == pattern.size() && !out.endsWith(QLatin1Char('.'))) out += QLatin1Char('.');
            out += token == QLatin1String("EXT") ? ext.toUpper() : ext;
        } else throw Error{text(QT_TRANSLATE_NOOP("cli", "--naming: élément inconnu {%1}")).arg(token)};
    }
    return out;
}

QStringList planNames(const Args& args, const QStringList& inputs, const QString& format)
{
    const QString pattern = args.value("naming");
    const QDir dir(args.value("out"));
    const auto place = [&](const QString& name) {
        const QString d = args.value("out");
        return d.endsWith(QLatin1Char('/')) ? d + name : d + QLatin1Char('/') + name;
    };
    QStringList out;
    // Le fichier que remplacerait chaque sortie : une source, la sienne comprise quand un modèle est donné
    QHash<QString, qsizetype> sources;
    for (qsizetype i = 0; i < inputs.size(); ++i) sources.insert(destination(inputs[i]), i);
    if (pattern.toUtf8().size() > 255) throw Error{text(QT_TRANSLATE_NOOP("cli", "--naming: le modèle ne doit pas dépasser 255 octets"))};
    if (!pattern.isEmpty()) expand(pattern, QStringLiteral("x"), QStringLiteral("png"), 1, QDate(2000, 1, 1)); // ses erreurs, même sans image
    const quint64 start = args.has("start-serial") ? args.value("start-serial").toULongLong() : 1;
    const bool counts = pattern.contains(QLatin1String("{serial")) || pattern.contains(QLatin1String("{letter}")) || pattern.contains(QLatin1String("{LETTER}"));
    const QDate today = QDateTime::currentDateTimeUtc().date();
    for (qsizetype i = 0; i < inputs.size(); ++i) {
        const QString ext = format.isEmpty() ? sameFormat(inputs[i]) : format;
        const QString stem = QFileInfo(inputs[i]).completeBaseName().isEmpty() ? QFileInfo(inputs[i]).fileName() : QFileInfo(inputs[i]).completeBaseName();
        if (pattern.isEmpty()) {
            const QString path = place(stem + QLatin1Char('.') + ext);
            if (const auto it = sources.constFind(destination(path)); it != sources.cend() && *it != i)
                throw Error{text(QT_TRANSLATE_NOOP("cli", "--naming: le résultat remplacerait un autre fichier source : %1 ; choisissez un autre dossier ou un autre modèle")).arg(QDir::toNativeSeparators(path))};
            out << path;
            continue;
        }
        const quint64 serial = counts ? start + quint64(i) : start;
        if (serial > 4294967295ULL) throw Error{text(QT_TRANSLATE_NOOP("cli", "--naming: le premier numéro et le nombre d'images dépassent 4294967295"))};
        const QString name = expand(pattern, stem, ext.toLower(), quint32(serial), today);
        if (name.isEmpty() || name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' ')))
            throw Error{text(QT_TRANSLATE_NOOP("cli", "--naming: le nom ne doit être ni vide, ni terminé par un point ou une espace"))};
        const bool control = std::ranges::any_of(name, [](QChar c) { return c.category() == QChar::Other_Control; });
        if (name.toUtf8().size() > 255 || control || name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\')))
            throw Error{text(QT_TRANSLATE_NOOP("cli", "--naming: le nom doit tenir en 255 octets, sans séparateur de dossiers ni caractère de contrôle"))};
        static const QRegularExpression reserved(QStringLiteral("[<>:\"|?*]"));
        if (name.contains(reserved)) throw Error{text(QT_TRANSLATE_NOOP("cli", "--naming: le nom contient un caractère que tous les systèmes n'acceptent pas (< > : \" | ? *)"))};
        const QString path = place(name);
        if (sources.contains(destination(path)))
            throw Error{text(QT_TRANSLATE_NOOP("cli", "--naming: le résultat remplacerait un fichier source : %1 ; choisissez un autre dossier ou un autre modèle")).arg(QDir::toNativeSeparators(path))};
        out << path;
    }
    return out;
}

// Rend l'avis du dossier non mis sur disque, ou rien
QString writeErrorLog(const QString& path, const std::vector<std::pair<QString, QString>>& failures)
{
    QString s = QStringLiteral("Start Batch\r\n\r\n");
    for (const auto& [file, why] : failures) s += QStringLiteral("File: \"%1\"\r\nError: %2\r\n\r\n").arg(file, why);
    s += QStringLiteral("End Batch\r\n");
    QByteArray bytes("\xFE\xFF", 2); // UTF-16 gros-boutiste, comme Photoshop
    for (const QChar c : s) {
        bytes += char(c.unicode() >> 8);
        bytes += char(c.unicode() & 0xFF);
    }
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) throw Error{QStringLiteral("%1: %2").arg(QDir::toNativeSeparators(path), f.errorString())};
    return filebands::folderNotice(path);
}

} // namespace

void batch(const Args& args)
{
    Actions actions = loadActions(args);
    for (img::ActionSet& s : actions.sets)
        for (img::Action& a : s.actions) std::erase_if(a.steps, [](const img::ActionStep& step) { return shellStep(step.command); });
    Warnings warnings;
    warnings.say(actions.warnings);

    const QString in = args.value("in"), out = args.value("out");
    if (!args.has("in-place") && QFileInfo(in).isDir() && sameFile(in, out))
        throw Error{text(QT_TRANSLATE_NOOP("cli", "--out %1 est le dossier --in, les résultats remplaceraient donc les originaux : choisissez un autre dossier --out, ou ajoutez --in-place pour les remplacer")).arg(QDir::toNativeSeparators(out))};
    if (!QFileInfo(in).isDir() || !QFileInfo(in).isReadable()) throw Error{text(QT_TRANSLATE_NOOP("cli", "%1 : ce dossier ne peut pas être lu")).arg(QDir::toNativeSeparators(in))};
    QStringList inputs;
    QSet<QString> seen;
    collect(in, QFileInfo(out).canonicalFilePath(), args.has("recursive"), 0, seen, inputs);
    QString format = args.value("format");
    if (format.startsWith(QLatin1Char('.'))) format.remove(0, 1);
    const QStringList targets = planNames(args, inputs, format);

    if (args.has("error-log")) {
        const QString log = args.value("error-log");
        if (sameDestination(log, args.value("actions"))) throw Error{text(QT_TRANSLATE_NOOP("cli", "--error-log ne doit pas remplacer le fichier de --actions"))};
        const auto taken = [&](const QString& p) { return sameDestination(log, p); };
        if (std::ranges::any_of(inputs, taken) || std::ranges::any_of(targets, taken)) throw Error{text(QT_TRANSLATE_NOOP("cli", "--error-log ne doit remplacer ni un fichier source ni un résultat"))};
    }
    // Deux sources vers le même fichier : le dernier résultat reste, dit avant de commencer
    QHash<QString, QList<qsizetype>> names;
    for (qsizetype i = 0; i < targets.size(); ++i) {
        QList<qsizetype>& earlier = names[QFileInfo(targets[i]).fileName().toLower()];
        for (auto it = earlier.crbegin(); it != earlier.crend(); ++it)
            if (sameDestination(targets[*it], targets[i])) {
                complain(QStringLiteral("warning: ") + text(QT_TRANSLATE_NOOP("cli", "%1 et %2 s'enregistrent tous deux dans %3 : le second résultat remplace le premier ; ajoutez --naming \"{name}_{serial}.{ext}\" pour garder les deux"))
                                                           .arg(inputs[*it], inputs[i], targets[i]));
                break;
            }
        earlier << i;
    }
    if (!QDir().mkpath(out)) throw Error{text(QT_TRANSLATE_NOOP("cli", "%1 : le dossier n'a pas pu être créé")).arg(QDir::toNativeSeparators(out))};

    Player player;
    QString unknown; // une commande que cette version n'a pas fait échouer chaque fichier
    for (const img::ActionStep& s : actions.sets[static_cast<size_t>(actions.set)].actions[static_cast<size_t>(actions.action)].steps)
        if (unknown.isEmpty() && s.enabled && !player.knows(str(s.command))) unknown = str(s.command);
    player.window().actionsPanel()->setSets(actions.sets);
    int ok = 0;
    std::vector<std::pair<QString, QString>> failures;
    for (qsizetype i = 0; i < inputs.size(); ++i) {
        const QString& input = inputs[i];
        const QString& target = targets[i];
        QStringList imported;
        try {
            if (!unknown.isEmpty()) throw Error{QStringLiteral("`%1`: %2").arg(unknown, text(QT_TRANSLATE_NOOP("cli", "commande inconnue")))};
            const Stamp read = Session::fileStampOf(input);
            img::Document doc = open(input, imported);
            imported += missingFontWarnings(doc);
            imported.removeDuplicates();
            for (const QString& w : imported) complain(QStringLiteral("warning: %1: %2").arg(input, w));
            player.window().addDocument(std::move(doc), input)->session()->setFileStamp(read);
            const Outcome o = player.playAction(actions.set, actions.action);
            if (!o.ok) throw Error{o.step.isEmpty() ? o.why : QStringLiteral("`%1`: %2").arg(o.step, o.why)};
            const img::Document* result = player.document();
            if (!result) throw Error{text(QT_TRANSLATE_NOOP("cli", "aucun document à enregistrer"))};
            QString folder;
            QStringList notes = o.warnings + save(*result, target, format.isEmpty() ? sameFormat(input) : format, args, &folder, player.known(target));
            print(QStringLiteral("ok    %1 -> %2").arg(input, target));
            notes.removeDuplicates();
            for (const QString& w : notes)
                if (!imported.contains(w)) complain(QStringLiteral("warning: ") + w);
            warnings.say({folder}); // une fois, si nombreux que soient les fichiers
            ++ok;
        } catch (const Error& e) {
            QString why = e.message;
            if (const QString own = QDir::toNativeSeparators(input) + QStringLiteral(": "); why.startsWith(own)) why.remove(0, own.size()); // déjà nommé
            complain(QStringLiteral("FAIL  %1: %2").arg(input, why));
            failures.emplace_back(input, why);
        }
        player.window().dropDocuments();
        if (!failures.empty() && args.has("stop-on-error")) break;
    }
    const qsizetype failed = qsizetype(failures.size()), skipped = inputs.size() - ok - failed;
    if (skipped > 0) {
        complain(QStringLiteral("--stop-on-error: %1 remaining input(s) skipped").arg(skipped));
        print(QStringLiteral("%1 succeeded, %2 failed, %3 skipped").arg(ok).arg(failed).arg(skipped));
    } else {
        print(QStringLiteral("%1 succeeded, %2 failed").arg(ok).arg(failed));
    }
    if (args.has("error-log")) warnings.say({writeErrorLog(args.value("error-log"), failures)}); // après le bilan, qu'un échec d'écriture ne cache pas
    if (failed > 0) throw Error{text(QT_TRANSLATE_NOOP("cli", "%1 fichier(s) en échec")).arg(failed)};
}

void droplet(const Args& args)
{
    const QString file = args.positionals.front();
    QString error;
    std::optional<BatchSettings> st;
    // Un droplet sans dossier de destination se lit quand --out, ou le dossier par défaut, le remplace
    st = readDroplet(file, error, true);
    if (!st) throw Error{QStringLiteral("%1: %2").arg(QDir::toNativeSeparators(file), error)};
    st->files = args.positionals.mid(1);
    for (const QString& f : st->files)
        if (!QFileInfo::exists(f)) throw Error{text(QT_TRANSLATE_NOOP("cli", "%1 : ce fichier n'existe pas")).arg(QDir::toNativeSeparators(f))};
    using Destination = BatchSettings::Destination;
    if (st->destination == Destination::None) throw Error{text(QT_TRANSLATE_NOOP("cli", "ce droplet laisse ses documents ouverts : il ne se joue pas sans fenêtre"))};
    if (st->destination == Destination::SaveAndClose && args.has("out")) throw Error{text(QT_TRANSLATE_NOOP("cli", "ce droplet enregistre et ferme chaque fichier : il ne prend pas --out"))};
    if (args.has("out")) st->outputDir = args.value("out");
    else if (st->destination == Destination::Folder && st->outputDir.isEmpty())
        st->outputDir = QDir(QFileInfo(st->files.front()).absolutePath()).filePath(QStringLiteral("droplet-output"));

    Player player;
    BatchReport report;
    QStringList errors;
    const Outcome o = player.guarded([&] { player.window().runBatch(*st, &errors, false, &report); });
    for (const QString& f : report.done) print(QStringLiteral("ok    ") + f);
    for (const QString& w : o.warnings) complain(QStringLiteral("warning: ") + w);
    for (const auto& [f, why] : report.failed) complain(QStringLiteral("FAIL  %1: %2").arg(f, why));
    if (report.failed.empty() && !errors.isEmpty()) throw Error{errors.join(QLatin1Char('\n'))}; // refusé avant d'écrire
    if (report.failed.empty() && report.done.isEmpty()) throw Error{text(QT_TRANSLATE_NOOP("cli", "aucune image à traiter"))};
    if (!report.logged) {
        const QString why = text(QT_TRANSLATE_NOOP("cli", "le fichier d'erreurs « %1 » n'a pas pu être écrit")).arg(QDir::toNativeSeparators(st->logFile));
        if (report.failed.empty()) throw Error{why};
        complain(QStringLiteral("error: ") + why);
    }
    if (!report.failed.empty()) throw Error{text(QT_TRANSLATE_NOOP("cli", "%1 fichier(s) en échec")).arg(report.failed.size())};
}

} // namespace cli
