#include "args.h"

#include "core/json.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>

namespace cli {

QString text(const char* source) { return QCoreApplication::translate("cli", source); }

namespace {

QString oneOf(const QString& v, std::initializer_list<const char*> choices, const char* why)
{
    for (const char* c : choices)
        if (v == QLatin1String(c)) return {};
    return text(why);
}
QString checkQuality(const QString& v)
{
    bool ok = false;
    const int q = v.toInt(&ok);
    if (!ok) return text(QT_TRANSLATE_NOOP("cli", "un nombre entier est attendu"));
    return q >= 1 && q <= 100 ? QString() : text(QT_TRANSLATE_NOOP("cli", "%1 n'est pas entre 1 et 100")).arg(q);
}
QString checkSerial(const QString& v)
{
    bool ok = false;
    const qulonglong n = v.toULongLong(&ok);
    if (!ok) return text(QT_TRANSLATE_NOOP("cli", "un nombre entier est attendu"));
    return n >= 1 && n <= 4294967295ULL ? QString() : text(QT_TRANSLATE_NOOP("cli", "%1 n'est pas entre 1 et 4294967295")).arg(n);
}
QString checkDpi(const QString& v)
{
    bool ok = false;
    const double d = v.toDouble(&ok);
    return ok && std::isfinite(d) && d > 0 ? QString() : text(QT_TRANSLATE_NOOP("cli", "un nombre positif est attendu"));
}
QString checkJson(const QString& v)
{
    std::string why;
    return img::json::parse(v.toStdString(), &why) ? QString() : QString::fromStdString(why);
}
QString checkPort(const QString& v)
{
    bool ok = false;
    const uint n = v.toUInt(&ok);
    return ok && n >= 1 && n <= 65535 && v[0].isDigit() ? QString() : text(QT_TRANSLATE_NOOP("cli", "un port de 1 à 65535 est attendu"));
}
QString checkTiff(const QString& v) { return oneOf(v, {"none", "lzw", "zip"}, QT_TRANSLATE_NOOP("cli", "none, lzw ou zip est attendu")); }
QString checkOnOff(const QString& v) { return oneOf(v, {"on", "off"}, QT_TRANSLATE_NOOP("cli", "on ou off est attendu")); }
QString checkTga(const QString& v) { return oneOf(v, {"24", "32"}, QT_TRANSLATE_NOOP("cli", "24 ou 32 est attendu")); }
QString checkDpx(const QString& v) { return oneOf(v, {"8", "10", "12", "16"}, QT_TRANSLATE_NOOP("cli", "8, 10, 12 ou 16 est attendu")); }
QString checkDds(const QString& v) { return oneOf(v, {"none", "bc1", "bc2", "bc3"}, QT_TRANSLATE_NOOP("cli", "none, bc1, bc2 ou bc3 est attendu")); }
QString checkJpeg(const QString& v)
{
    return oneOf(v, {"baseline", "optimized", "progressive"}, QT_TRANSLATE_NOOP("cli", "baseline, optimized ou progressive est attendu"));
}
QString checkPdf(const QString& v) { return oneOf(v, {"none", "x1a2001", "x3-2002", "x4-2008"}, QT_TRANSLATE_NOOP("cli", "none, x1a2001, x3-2002 ou x4-2008 est attendu")); }
QString checkBleed(const QString& v)
{
    bool ok = false;
    const double mm = v.toDouble(&ok);
    return ok && mm >= 0 && mm <= 50 ? QString() : text(QT_TRANSLATE_NOOP("cli", "un nombre de 0 à 50 est attendu"));
}
QString checkMetadata(const QString& v) { return oneOf(v, {"all", "none", "scrub"}, QT_TRANSLATE_NOOP("cli", "all, none ou scrub est attendu")); }

// Comment une image s'écrit : convert, run et batch
const std::vector<Option>& exportOptions()
{
    static const std::vector<Option> all{
        {"format", "EXT", QT_TRANSLATE_NOOP("cli", "Format du fichier produit, à la place de celui de son extension (png, jpg, tif, webp…)")},
        {"quality", "1-100", QT_TRANSLATE_NOOP("cli", "Qualité JPEG ou WebP, de 1 à 100 (JPEG : 90). Un WebP écrit avec une qualité perd des détails, sans elle il est sans perte"), checkQuality, false, true},
        {"tiff-layers", nullptr, QT_TRANSLATE_NOOP("cli", "Garde les calques dans un TIFF (données de calques de Photoshop) ; sans elle, le TIFF est aplati")},
        {"tiff-compression", "none|lzw|zip", QT_TRANSLATE_NOOP("cli", "Compression du TIFF : none (par défaut), lzw ou zip"), checkTiff},
        {"tiff-transparency", "on|off", QT_TRANSLATE_NOOP("cli", "Enregistrer la transparence d'un TIFF : on la garde (avant les couches alpha ou de ton direct), off pose l'image sur du blanc. Sans elle : gardée, sauf si le document a des couches alpha ou de ton direct"), checkOnOff},
        {"tiff-pyramid", nullptr, QT_TRANSLATE_NOOP("cli", "Écrit aussi la pyramide d'images d'un TIFF : des copies réduites de moitié en moitié")},
        {"tga-bits", "24|32", QT_TRANSLATE_NOOP("cli", "Bits par pixel d'un TGA : 32 écrit la couche alpha (sinon la transparence), 24 n'en écrit pas. Sans elle : 32 avec une couche alpha ou de la transparence, 24 sinon"), checkTga},
        {"dpx-bits", "8|10|12|16", QT_TRANSLATE_NOOP("cli", "Bits par valeur d'un DPX. Sans elle : 8 pour un document de 8 bits, 16 sinon"), checkDpx},
        {"dds-compression", "none|bc1|bc2|bc3", QT_TRANSLATE_NOOP("cli", "Compression d'une texture DDS : none (par défaut), bc1 (DXT1), bc2 (DXT3) ou bc3 (DXT5)"), checkDds},
        {"dds-mipmaps", nullptr, QT_TRANSLATE_NOOP("cli", "Écrit aussi toutes les mipmaps d'une texture DDS")},
        {"jpeg-format", "baseline|optimized|progressive", QT_TRANSLATE_NOOP("cli", "Balayages d'un JPEG, comme dans Options JPEG : baseline (par défaut), optimized ou progressive"), checkJpeg},
        {"no-maximize-compatibility", nullptr, QT_TRANSLATE_NOOP("cli", "Un PSD ou PSB à calques garde l'image blanche de Photoshop à la place de l'image fusionnée (Maximiser la compatibilité désactivé) : fichier plus petit, mais les programmes qui ne lisent que l'image fusionnée la voient blanche")},
        {"pdf-standard", "none|x1a2001|x3-2002|x4-2008", QT_TRANSLATE_NOOP("cli", "Écrit un PDF pour l'imprimeur : PDF/X-1a, PDF/X-3 ou PDF/X-4, comme la boîte Enregistrer au format PDF. none (par défaut) écrit un PDF ordinaire"), checkPdf},
        {"pdf-output-profile", "PROFILE", QT_TRANSLATE_NOOP("cli", "Le profil CMJN de l'imprimeur, pour --pdf-standard : document, working-cmyk, un profil intégré ou un fichier ICC. Sans elle : celui d'un document CMJN, sinon l'espace de travail CMJN")},
        {"pdf-bleed-mm", "0-50", QT_TRANSLATE_NOOP("cli", "Le fond perdu déjà dans le document, de chaque côté, en millimètres, pour --pdf-standard"), checkBleed},
        {"pdf-keep-colors", nullptr, QT_TRANSLATE_NOOP("cli", "En PDF/X-3 et PDF/X-4, les couleurs gardent le profil du document, que l'imprimeur convertit")},
        {"metadata", "all|none|scrub", QT_TRANSLATE_NOOP("cli", "Métadonnées d'un export aplati : all (par défaut) les garde ; none retire l'XMP et les textes ; scrub retire aussi l'EXIF et demande un format aplati"), checkMetadata},
    };
    return all;
}

std::vector<Option> withExport(std::vector<Option> own)
{
    own.insert(own.end(), exportOptions().begin(), exportOptions().end());
    return own;
}

const Command* find(const QString& name)
{
    for (const Command& c : commands())
        if (name == QLatin1String(c.name)) return &c;
    return nullptr;
}

QString placeholder(const Positional& p)
{
    const QString name = QLatin1String(p.required ? "<%1>" : "[%1]");
    return name.arg(QLatin1String(p.name)) + QLatin1String(p.multiple ? "..." : "");
}

QString usage(const Command* c)
{
    if (!c) return QStringLiteral("imagine-cli <COMMAND>");
    QString s = QStringLiteral("imagine-cli %1").arg(QLatin1String(c->name));
    QStringList required;
    for (const Option& o : c->options)
        if (qstrcmp(c->name, "batch") == 0 && (!qstrcmp(o.name, "actions") || !qstrcmp(o.name, "in") || !qstrcmp(o.name, "out")))
            required << QStringLiteral("--%1 <%2>").arg(QLatin1String(o.name), QLatin1String(o.value));
    s += QStringLiteral(" [OPTIONS]");
    if (!required.isEmpty()) s += QLatin1Char(' ') + required.join(QLatin1Char(' '));
    for (const Positional& p : c->positionals) s += QLatin1Char(' ') + placeholder(p);
    return s;
}

// Coupe un texte à 100 colonnes, chaque ligne en retrait
QString wrapped(const QString& s, const QString& indent)
{
    QString out, line;
    for (const QString& word : s.split(QLatin1Char(' '))) {
        if (!line.isEmpty() && indent.size() + line.size() + 1 + word.size() > 100) {
            out += indent + line + QLatin1Char('\n');
            line.clear();
        }
        line += (line.isEmpty() ? QString() : QStringLiteral(" ")) + word;
    }
    return out + indent + line + QLatin1Char('\n');
}

QString help(const Command* c)
{
    const QString indent(10, QLatin1Char(' '));
    QString s;
    if (!c) {
        s += text(QT_TRANSLATE_NOOP("cli", "imagine-cli : Imagine en ligne de commande, sans fenêtre")) + QStringLiteral("\n\nUsage: %1\n\nCommands:\n").arg(usage(nullptr));
        for (const Command& each : commands()) s += QStringLiteral("  %1  %2\n").arg(QLatin1String(each.name), -8).arg(text(each.about));
        s += QStringLiteral("  %1  %2\n").arg(QStringLiteral("help"), -8).arg(text(QT_TRANSLATE_NOOP("cli", "Montre cette aide ou celle d'une sous-commande")));
    } else {
        s += text(c->about) + QLatin1Char('\n');
        if (c->details) s += QLatin1Char('\n') + wrapped(text(c->details), {});
        s += QStringLiteral("\nUsage: %1\n").arg(usage(c));
        if (!c->positionals.empty()) s += QStringLiteral("\nArguments:\n");
        for (const Positional& p : c->positionals) s += QStringLiteral("  %1\n").arg(placeholder(p)) + wrapped(text(p.help), indent);
    }
    s += QStringLiteral("\nOptions:\n");
    if (c)
        for (const Option& o : c->options)
            s += QStringLiteral("      --%1%2\n").arg(QLatin1String(o.name), o.value ? QStringLiteral(" <%1>").arg(QLatin1String(o.value)) : QString()) + wrapped(text(o.help), indent);
    s += QStringLiteral("  -h, --help\n") + wrapped(text(QT_TRANSLATE_NOOP("cli", "Montre l'aide")), indent);
    s += QStringLiteral("  -V, --version\n") + wrapped(text(QT_TRANSLATE_NOOP("cli", "Montre la version")), indent);
    return s;
}

QString version() { return QStringLiteral("imagine-cli %1\n").arg(QCoreApplication::applicationVersion()); }

} // namespace

bool readsItsImages(const QString& id) { return id == QLatin1String("file.automate.photomerge") || id == QLatin1String("file.automate.mergeToHdrPro"); }

const std::vector<Command>& commands()
{
    static const std::vector<Command> all{
        {"convert", QT_TRANSLATE_NOOP("cli", "Convertit d'un format à un autre (.imagine, .psd, .png, .jpg, .tif, .webp, .exr…)"),
         QT_TRANSLATE_NOOP("cli", "Un fichier <OUT> qui est le fichier <IN> est refusé, car le résultat remplacerait l'original ; --in-place le permet."),
         {{"IN", QT_TRANSLATE_NOOP("cli", "Le fichier à lire")},
          {"OUT", QT_TRANSLATE_NOOP("cli", "Le fichier à écrire ; son extension choisit le format, sauf avec --format")}},
         withExport({
             {"in-place", nullptr, QT_TRANSLATE_NOOP("cli", "Permet un fichier <OUT> qui est le fichier <IN> : l'original est remplacé")},
             {"pdf-dpi", "DPI", QT_TRANSLATE_NOOP("cli", "Résolution de lecture d'un PDF, en points par pouce (300 par défaut)"), checkDpi},
             {"pdf-pages", "PAGES", QT_TRANSLATE_NOOP("cli", "Pages d'un PDF à lire, à partir de 1 : « 3 » ou « 2-7 » (toutes par défaut)")},
         })},
        {"info", QT_TRANSLATE_NOOP("cli", "Écrit la description du document en JSON (taille, mode, profondeur, arbre des calques)"), nullptr,
         {{"FILE", QT_TRANSLATE_NOOP("cli", "Le fichier à lire")}},
         {{"compact", nullptr, QT_TRANSLATE_NOOP("cli", "Une seule ligne de JSON, sans mise en forme")},
          {"detail", nullptr, QT_TRANSLATE_NOOP("cli", "Donne aussi les passages de texte et de paragraphe, le lissage et tous les réglages des effets de calque")}}},
        {"run", QT_TRANSLATE_NOOP("cli", "Ouvre un fichier (ou crée un document), exécute des commandes dans l'ordre, enregistre le résultat"),
         QT_TRANSLATE_NOOP("cli", "Écrit le résultat JSON de chaque commande. Donnez <FILE> ou --new, et au moins un --cmd ou --out. Un --out qui est un fichier source est refusé sans --in-place. Les réglages d'une commande se donnent par leur nom, comme {\"radius\": 2}, ou par la liste des champs de sa boîte de dialogue, comme les actions les gardent : « imagine-cli commands ID » les montre. Avec --control, les commandes viennent d'un fichier JSONL et vont dans l'Imagine ouvert avec « imagine --control PORT » : une ligne par commande, {\"command\": ID, \"params\": {…}, \"saveAs\": nom}, où « $nom/champ » reprend un résultat gardé."),
         {{"FILE", QT_TRANSLATE_NOOP("cli", "Le document à ouvrir ; avec --control, le fichier de commandes JSONL"), false}},
         withExport({
             {"new", "JSON", QT_TRANSLATE_NOOP("cli", "Part d'un nouveau document avec ces paramètres JSON au lieu d'ouvrir un fichier"), checkJson},
             {"cmd", "ID", QT_TRANSLATE_NOOP("cli", "Une commande à exécuter ; répétez l'option pour plusieurs, exécutées dans l'ordre"), nullptr, true},
             {"params", "JSON", QT_TRANSLATE_NOOP("cli", "Les réglages JSON du --cmd qui précède, une fois par commande : par leur nom ({\"radius\": 2}), ou la liste des valeurs de sa boîte"), checkJson, true},
             {"out", "FILE", QT_TRANSLATE_NOOP("cli", "Enregistre le résultat dans ce fichier")},
             {"in-place", nullptr, QT_TRANSLATE_NOOP("cli", "Permet à --out de remplacer un fichier source")},
             {"allow-loss", nullptr, QT_TRANSLATE_NOOP("cli", "Permet à --cmd file.saveAs un type qui ne garde pas tout le document. file.saveACopy et --out l'acceptent toujours, avec un avertissement")},
             {"control", "PORT", QT_TRANSLATE_NOOP("cli", "Joue le fichier de commandes <FILE> dans l'Imagine qui écoute sur ce port de 127.0.0.1 ; demande son jeton"), checkPort},
             {"control-token-file", "PATH", QT_TRANSLATE_NOOP("cli", "Le fichier du jeton, avec --control (sinon la variable IMAGINE_CONTROL_TOKEN_FILE, ou IMAGINE_CONTROL_TOKEN pour le jeton lui-même)")},
             {"token-file", "PATH", QT_TRANSLATE_NOOP("cli", "Autre nom de --control-token-file")},
         })},
        {"batch", QT_TRANSLATE_NOOP("cli", "Applique une liste d'actions à toutes les images d'un dossier"),
         QT_TRANSLATE_NOOP("cli", "Le fichier d'actions est un ensemble du panneau Actions (.json), un fichier d'actions de Photoshop (.atn), un droplet, ou une liste d'étapes JSON : [id, réglages], {\"command\": id, \"params\": réglages} ou un identifiant seul ; les réglages sont ceux de run. --action choisit l'action d'un ensemble qui en a plusieurs ; ses étapes peuvent en jouer d'autres."),
         {},
         withExport({
             {"actions", "FILE", QT_TRANSLATE_NOOP("cli", "La liste d'actions : un ensemble .json, un droplet ou un fichier d'actions de Photoshop (.atn)")},
             {"action", "NAME", QT_TRANSLATE_NOOP("cli", "L'action de l'ensemble à jouer")},
             {"in", "DIR", QT_TRANSLATE_NOOP("cli", "Le dossier des images à traiter")},
             {"out", "DIR", QT_TRANSLATE_NOOP("cli", "Le dossier où écrire les résultats, nommés <nom>.<ext>")},
             {"in-place", nullptr, QT_TRANSLATE_NOOP("cli", "Permet un dossier --out qui est le dossier --in : les originaux sont remplacés")},
             {"recursive", nullptr, QT_TRANSLATE_NOOP("cli", "Prend aussi les images des sous-dossiers ; tous les résultats vont dans --out, et un fichier du même nom remplace alors le précédent")},
             {"naming", "TEMPLATE", QT_TRANSLATE_NOOP("cli", "Nomme chaque résultat avec les éléments du traitement par lots : {name}, {serial}, {date}, {ext}…")},
             {"start-serial", "1-4294967295", QT_TRANSLATE_NOOP("cli", "Premier numéro de série de --naming"), checkSerial},
             {"stop-on-error", nullptr, QT_TRANSLATE_NOOP("cli", "S'arrête au premier fichier en échec")},
             {"error-log", "FILE", QT_TRANSLATE_NOOP("cli", "Écrit les fichiers en échec et leurs raisons dans ce fichier texte")},
         })},
        {"droplet", QT_TRANSLATE_NOOP("cli", "Exécute un droplet (Fichier › Automatisation › Créer un droplet) sur des images et des dossiers"), nullptr,
         {{"FILE.imaginedroplet", QT_TRANSLATE_NOOP("cli", "Le droplet à exécuter")},
          {"FILE-OR-DIR", QT_TRANSLATE_NOOP("cli", "Les images et dossiers à traiter"), true, true}},
         {{"out", "DIR", QT_TRANSLATE_NOOP("cli", "Remplace le dossier de destination. À omettre pour un droplet Enregistrer et fermer.")}}},
        {"commands", QT_TRANSLATE_NOOP("cli", "Résume les commandes par groupe, liste un groupe, ou montre les réglages de commandes"), nullptr,
         {{"ID|GROUP", QT_TRANSLATE_NOOP("cli", "Identifiants de commandes à décrire, ou groupes (la partie avant le premier point) à lister"), false, true}},
         {{"all", nullptr, QT_TRANSLATE_NOOP("cli", "Toutes les commandes, avec leur nom et leur menu")},
          {"json", nullptr, QT_TRANSLATE_NOOP("cli", "Écrit du JSON : toutes les commandes, ou celles demandées")},
          {"filter", "TEXT", QT_TRANSLATE_NOOP("cli", "Seulement les commandes qui contiennent ce texte"), nullptr, false, true}}},
        {"serve", QT_TRANSLATE_NOOP("cli", "Garde une session ouverte et sert des demandes JSON, une par ligne, sur l'entrée standard ou un port de cette machine"),
         QT_TRANSLATE_NOOP("cli", "Une demande : {\"id\": 1, \"method\": \"doc.open\", \"params\": {\"path\": \"photo.png\"}} ; la méthode « methods » les liste. Aucun fichier n'est lu ni écrit sans les dossiers --automation-read-root et --automation-write-root. Le port n'écoute que 127.0.0.1 et chaque connexion prouve qu'elle connaît le jeton."),
         {},
         {{"port", "PORT", QT_TRANSLATE_NOOP("cli", "Écoute 127.0.0.1:PORT au lieu de l'entrée standard ; 0 choisit un port libre (sinon la variable IMAGINE_CONTROL_PORT)")},
          {"control-token", "64-HEX", QT_TRANSLATE_NOOP("cli", "Le jeton du port, 64 chiffres hexadécimaux ; il se voit dans la liste des processus. Sans jeton, un neuf est écrit sur la sortie d'erreur")},
          {"control-token-file", "PATH", QT_TRANSLATE_NOOP("cli", "Le fichier du jeton, lisible de son seul propriétaire ; créé s'il manque")},
          {"automation-read-root", "DIR", QT_TRANSLATE_NOOP("cli", "Un dossier où les fichiers peuvent être lus ; répétez l'option pour en chercher plusieurs, dans l'ordre"), nullptr, true},
          {"automation-write-root", "DIR", QT_TRANSLATE_NOOP("cli", "Le dossier où les fichiers peuvent être écrits ; il ne donne pas le droit de lire")}}},
        {"mcp", QT_TRANSLATE_NOOP("cli", "Serveur MCP sur l'entrée et la sortie standard, pour qu'un assistant modifie des images"),
         QT_TRANSLATE_NOOP("cli", "Sans --bridge, les deux dossiers sont exigés et les documents restent dans ce programme. Avec --bridge, les commandes vont à la fenêtre ouverte par « imagine --control PORT »."),
         {},
         {{"headless", nullptr, QT_TRANSLATE_NOOP("cli", "Sans fenêtre (par défaut)")},
          {"bridge", "PORT", QT_TRANSLATE_NOOP("cli", "Pilote la fenêtre qui écoute sur ce port de 127.0.0.1 ; demande son jeton")},
          {"control-token", "64-HEX", QT_TRANSLATE_NOOP("cli", "Le jeton de la fenêtre, avec --bridge")},
          {"control-token-file", "PATH", QT_TRANSLATE_NOOP("cli", "Le fichier du jeton de la fenêtre, avec --bridge")},
          {"automation-read-root", "DIR", QT_TRANSLATE_NOOP("cli", "Un dossier où les fichiers peuvent être lus ; répétez l'option pour en chercher plusieurs, dans l'ordre"), nullptr, true},
          {"automation-write-root", "DIR", QT_TRANSLATE_NOOP("cli", "Le dossier où les fichiers peuvent être écrits ; il ne donne pas le droit de lire")}}},
    };
    return all;
}

QString usageOf(const Command* c) { return usage(c); }

QString usageError(const Command* command, const QString& message)
{
    return QStringLiteral("error: %1\n\nUsage: %2\n\n%3\n").arg(message, usage(command), text(QT_TRANSLATE_NOOP("cli", "Pour plus d'informations, essayez « --help ».")));
}

int parse(const QStringList& line, Args& args, QString& out, QString& err)
{
    const auto show = [&](const QString& s) { out = s; return 0; };
    const auto isHelp = [](const QString& a) { return a == QLatin1String("--help") || a == QLatin1String("-h"); };
    const auto isVersion = [](const QString& a) { return a == QLatin1String("--version") || a == QLatin1String("-V"); };
    if (line.isEmpty()) {
        err = help(nullptr);
        return 2;
    }
    const QString first = line.front();
    // --help l'emporte même après une erreur sur la ligne
    const Command* c = find(first);
    for (const QString& a : line) {
        if (a == QLatin1String("--")) break;
        if (isHelp(a)) return show(help(c));
    }
    if (first == QLatin1String("help")) {
        if (line.size() == 1) return show(help(nullptr));
        if (const Command* of = find(line[1])) return show(help(of));
        err = usageError(nullptr, text(QT_TRANSLATE_NOOP("cli", "sous-commande inconnue « %1 »")).arg(line[1]));
        return 2;
    }
    if (isVersion(first)) return show(version());
    const auto refuse = [&](const QString& message) {
        err = usageError(c, message);
        return 2;
    };
    if (!c)
        return refuse(first.startsWith(QLatin1Char('-')) ? text(QT_TRANSLATE_NOOP("cli", "argument inattendu « %1 »")).arg(first)
                                                         : text(QT_TRANSLATE_NOOP("cli", "sous-commande inconnue « %1 »")).arg(first));
    args.command = c;
    bool plain = false; // après « -- », tout est un fichier
    const size_t places = c->positionals.size();
    const bool many = places && c->positionals.back().multiple;
    for (qsizetype i = 1; i < line.size(); ++i) {
        const QString& a = line[i];
        if (!plain && a == QLatin1String("--")) {
            plain = true;
            continue;
        }
        if (plain || !a.startsWith(QLatin1Char('-')) || a == QLatin1String("-")) {
            if (!many && args.positionals.size() >= qsizetype(places)) return refuse(text(QT_TRANSLATE_NOOP("cli", "argument inattendu « %1 »")).arg(a));
            args.positionals << a;
            continue;
        }
        if (isVersion(a)) return show(version());
        const qsizetype eq = a.indexOf(QLatin1Char('='));
        const QString flag = eq < 0 ? a : a.left(eq);
        const Option* o = nullptr;
        for (const Option& each : c->options)
            if (flag == QStringLiteral("--") + QLatin1String(each.name)) o = &each;
        if (!o) return refuse(text(QT_TRANSLATE_NOOP("cli", "argument inattendu « %1 »")).arg(flag));
        const QString name = QLatin1String(o->name);
        const QString shown = o->value ? QStringLiteral("%1 <%2>").arg(flag, QLatin1String(o->value)) : flag;
        if (!o->repeats && args.values.contains(name)) return refuse(text(QT_TRANSLATE_NOOP("cli", "l'argument « %1 » ne peut pas être donné plusieurs fois")).arg(shown));
        if (!o->value) {
            if (eq >= 0) return refuse(text(QT_TRANSLATE_NOOP("cli", "valeur inattendue « %1 » pour « %2 » : cette option n'en prend pas")).arg(a.mid(eq + 1), flag));
            args.values.insert(name, {});
            continue;
        }
        QString value;
        if (eq >= 0) value = a.mid(eq + 1);
        else {
            const QString next = i + 1 < line.size() ? line[i + 1] : QString();
            bool number = false;
            if (o->negative) next.toDouble(&number);
            if (i + 1 >= line.size() || (next.startsWith(QLatin1Char('-')) && next != QLatin1String("-") && !number))
                return refuse(text(QT_TRANSLATE_NOOP("cli", "une valeur est requise pour « %1 », et aucune n'est donnée")).arg(shown));
            value = next;
            ++i;
        }
        if (o->check)
            if (const QString why = o->check(value); !why.isEmpty())
                return refuse(text(QT_TRANSLATE_NOOP("cli", "valeur refusée « %1 » pour « %2 » : %3")).arg(value, shown, why));
        if (o->repeats) args.steps.append({name, value});
        else args.values.insert(name, value);
    }
    // Ce qui manque, puis les options qui s'excluent
    QStringList missing;
    for (size_t i = size_t(args.positionals.size()); i < places; ++i)
        if (c->positionals[i].required) missing << placeholder(c->positionals[i]);
    const bool batch = first == QLatin1String("batch"), run = first == QLatin1String("run");
    if (batch)
        for (const char* needed : {"actions", "in", "out"})
            if (!args.has(needed)) missing << QStringLiteral("--%1 <%2>").arg(QLatin1String(needed), QLatin1String(qstrcmp(needed, "actions") ? "DIR" : "FILE"));
    const bool script = run && args.has("control");
    if (script && args.positionals.isEmpty()) missing << QStringLiteral("<FILE>");
    if (run && !script && args.steps.isEmpty() && !args.has("out")) missing << QStringLiteral("<--cmd <ID>|--out <FILE>>");
    if (!missing.isEmpty()) return refuse(text(QT_TRANSLATE_NOOP("cli", "ces arguments requis manquent : %1")).arg(missing.join(QLatin1String(", "))));
    // Les réglages d'un PDF/X n'ont de sens qu'avec sa norme
    const QString standard = args.value("pdf-standard");
    if (standard.isEmpty() || standard == QLatin1String("none")) {
        for (const char* needs : {"pdf-output-profile", "pdf-bleed-mm", "pdf-keep-colors"})
            if (args.has(needs)) return refuse(text(QT_TRANSLATE_NOOP("cli", "--%1 demande --pdf-standard x1a2001, x3-2002 ou x4-2008")).arg(QLatin1String(needs)));
    } else if (standard == QLatin1String("x1a2001") && args.has("pdf-keep-colors")) {
        return refuse(text(QT_TRANSLATE_NOOP("cli", "un PDF/X-1a convertit toutes les couleurs : --pdf-keep-colors demande x3-2002 ou x4-2008")));
    }
    const auto excludes = [&](const char* option, const char* shown) {
        return refuse(text(QT_TRANSLATE_NOOP("cli", "l'argument « %1 » ne peut pas être employé avec « %2 »")).arg(QLatin1String(option), QLatin1String(shown)));
    };
    // Un fichier de commandes : tout se passe dans l'autre programme, aucune option d'ici n'y a d'effet
    if (run && args.has("control-token-file") && args.has("token-file")) return excludes("--token-file <PATH>", "--control-token-file <PATH>");
    if (script) {
        for (const Option& o : c->options) {
            const QString name = QLatin1String(o.name);
            const bool given = args.values.contains(name) || std::ranges::any_of(args.steps, [&](const auto& s) { return s.first == name; });
            if (given && name != QLatin1String("control") && !name.endsWith(QLatin1String("token-file"))) return excludes(qPrintable(QStringLiteral("--") + name), "--control <PORT>");
        }
        return -1;
    }
    for (const char* needs : {"control-token-file", "token-file"})
        if (run && args.has(needs)) return refuse(text(QT_TRANSLATE_NOOP("cli", "--%1 demande --control")).arg(QLatin1String(needs)));
    if (run && args.has("new") && !args.positionals.isEmpty()) return excludes("--new <JSON>", "[FILE]");
    if (first == QLatin1String("commands") && !args.positionals.isEmpty()) {
        if (args.has("filter")) return excludes("--filter <TEXT>", "[ID|GROUP]...");
        if (args.has("all")) return excludes("--all", "[ID|GROUP]...");
    }
    if (run) {
        for (qsizetype i = 0; i < args.steps.size(); ++i) {
            if (args.steps[i].first != QLatin1String("params")) continue;
            if (i == 0) return refuse(text(QT_TRANSLATE_NOOP("cli", "--params doit suivre un --cmd")));
            if (args.steps[i - 1].first == QLatin1String("params")) return refuse(text(QT_TRANSLATE_NOOP("cli", "--params ne s'emploie qu'une fois par --cmd")));
        }
        if (args.positionals.isEmpty() && !args.has("new") && (args.steps.isEmpty() || !readsItsImages(args.steps.front().second)))
            return refuse(text(QT_TRANSLATE_NOOP("cli", "donnez <FILE> ou --new, ou commencez par Photomerge ou Fusion HDR Pro avec leurs images")));
    }
    return -1;
}

} // namespace cli
