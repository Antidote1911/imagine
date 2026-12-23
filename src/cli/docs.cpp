// imagine-cli-docs DOSSIER : écrit les complétions d'imagine-cli (bash, zsh, fish, elvish, PowerShell) et ses pages de manuel,
// tirées de sa ligne de commande (args.cpp), en anglais. Les paquets de Linux les installent (PhotoCraft, exemple
// man-and-completions). Mêmes noms de fichiers que photocraft-cli.
#include "args.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QTranslator>

#include <cstdio>
#include <cstring>

namespace {

using cli::Command;
using cli::Option;

QString str(const char* s) { return QString::fromUtf8(s); }
QString about(const char* source)
{
    QString s = cli::text(source);
    return s.replace(QLatin1Char('\n'), QLatin1Char(' '));
}
// La première phrase : une complétion tient en une ligne
QString brief(const char* source)
{
    static const QRegularExpression end(QStringLiteral("[.;](?= )"));
    const QString s = about(source);
    const auto m = end.match(s);
    QString out = m.hasMatch() ? s.left(m.capturedStart()) : s;
    if (out.endsWith(QLatin1Char('.'))) out.chop(1);
    return out;
}
QString quoted(QString s, const char* quote) { return s.replace(QLatin1Char('\''), QLatin1String(quote)); }

// Ce que prend une option : un choix, un fichier, un dossier, ou un texte libre
QStringList choices(const Option& o) { return o.value && std::strchr(o.value, '|') ? str(o.value).split(QLatin1Char('|')) : QStringList(); }
bool isDir(const Option& o) { return o.value && !qstrcmp(o.value, "DIR"); }
bool isFile(const Option& o) { return o.value && !qstrcmp(o.value, "FILE"); }
bool isPath(const cli::Positional& p) { return qstrcmp(p.name, "ID|GROUP") != 0; }

const std::pair<const char*, const char*> kCommon[] = {{"help", QT_TRANSLATE_NOOP("cli", "Montre l'aide")}, {"version", QT_TRANSLATE_NOOP("cli", "Montre la version")}};
QString shortOf(const char* name) { return qstrcmp(name, "help") ? QStringLiteral("-V") : QStringLiteral("-h"); }
constexpr const char* kHelpAbout = QT_TRANSLATE_NOOP("cli", "Montre cette aide ou celle d'une sous-commande");

QStringList names()
{
    QStringList all;
    for (const Command& c : cli::commands()) all << str(c.name);
    return all;
}

QString bash()
{
    QString s = QStringLiteral(R"(_imagine-cli() {
    local cur prev command opts i
    COMPREPLY=()
    cur="${COMP_WORDS[COMP_CWORD]}"
    prev="${COMP_WORDS[COMP_CWORD-1]}"
    command=""
    if [[ ${COMP_CWORD} -gt 1 ]]; then
        command="${COMP_WORDS[1]}"
    fi
    case "${command}" in
        "")
            COMPREPLY=( $(compgen -W "%1 help -h --help -V --version" -- "${cur}") )
            return 0
            ;;
        help)
            if [[ ${COMP_CWORD} -eq 2 ]]; then
                COMPREPLY=( $(compgen -W "%1" -- "${cur}") )
            fi
            return 0
            ;;
)").arg(names().join(QLatin1Char(' ')));
    for (const Command& c : cli::commands()) {
        QStringList options{QStringLiteral("-h"), QStringLiteral("--help"), QStringLiteral("-V"), QStringLiteral("--version")};
        QString values, files, dirs, plain;
        const auto add = [](QString& to, const Option& o) { to += (to.isEmpty() ? QString() : QStringLiteral("|")) + QStringLiteral("--") + str(o.name); };
        for (const Option& o : c.options) {
            options << QStringLiteral("--") + str(o.name);
            if (!o.value) continue;
            if (const QStringList all = choices(o); !all.isEmpty())
                values += QStringLiteral("                --%1)\n                    COMPREPLY=( $(compgen -W \"%2\" -- \"${cur}\") )\n                    return 0\n                    ;;\n").arg(str(o.name), all.join(QLatin1Char(' ')));
            else add(isDir(o) ? dirs : isFile(o) ? files : plain, o);
        }
        const auto branch = [](const QString& names, const char* body) {
            return names.isEmpty() ? QString() : QStringLiteral("                %1)\n                    %2\n                    return 0\n                    ;;\n").arg(names, QLatin1String(body));
        };
        s += QStringLiteral("        %1)\n            opts=\"%2\"\n            case \"${prev}\" in\n").arg(str(c.name), options.join(QLatin1Char(' ')));
        s += values + branch(files, "COMPREPLY=( $(compgen -f -- \"${cur}\") )") + branch(dirs, "COMPREPLY=( $(compgen -d -- \"${cur}\") )") + branch(plain, "COMPREPLY=()");
        s += QStringLiteral("            esac\n            if [[ ${cur} == -* ]]; then\n                COMPREPLY=( $(compgen -W \"${opts}\" -- \"${cur}\") )\n");
        if (!c.positionals.empty() && isPath(c.positionals.front())) s += QStringLiteral("            else\n                COMPREPLY=( $(compgen -f -- \"${cur}\") )\n");
        s += QStringLiteral("            fi\n            return 0\n            ;;\n");
    }
    return s + QStringLiteral("    esac\n}\n\ncomplete -F _imagine-cli -o filenames -o bashdefault -o default imagine-cli\n");
}

QString zshText(QString s)
{
    s.replace(QLatin1Char('\\'), QLatin1String("\\\\"));
    for (const char c : {'[', ']', ':'}) s.replace(QLatin1Char(c), QLatin1Char('\\') + QString(QLatin1Char(c)));
    return quoted(s, "'\\''");
}

QString zsh()
{
    const auto list = [](bool withHelp) {
        QString s;
        for (const Command& c : cli::commands()) s += QStringLiteral("        '%1:%2'\n").arg(str(c.name), zshText(brief(c.about)));
        if (withHelp) s += QStringLiteral("        'help:%1'\n").arg(zshText(brief(kHelpAbout)));
        return s;
    };
    QString common;
    for (const auto& [name, help] : kCommon) common += QStringLiteral(" \\\n        '(- *)%1[%3]' '(- *)--%2[%3]'").arg(shortOf(name), str(name), zshText(brief(help)));
    QString s = QStringLiteral("#compdef imagine-cli\n\n_imagine-cli_commands() {\n    local -a commands\n    commands=(\n%1    )\n    _describe -t commands 'imagine-cli command' commands\n}\n\n").arg(list(true));
    s += QStringLiteral("_imagine-cli() {\n    local context state state_descr line\n    local -A opt_args\n    _arguments -S%1 \\\n        '1: :_imagine-cli_commands' '*:: :->arguments' && return 0\n    [[ $state == arguments ]] || return 1\n    case $line[1] in\n").arg(common);
    for (const Command& c : cli::commands()) {
        s += QStringLiteral("    %1)\n        _arguments -S%2").arg(str(c.name), common);
        for (const Option& o : c.options) {
            const QStringList all = choices(o);
            const QString action = !all.isEmpty() ? QStringLiteral("(%1)").arg(all.join(QLatin1Char(' '))) : isDir(o) ? QStringLiteral("_files -/") : isFile(o) ? QStringLiteral("_files") : QStringLiteral(" ");
            s += QStringLiteral(" \\\n        '%1--%2%3[%4]%5'").arg(QLatin1String(o.repeats ? "*" : ""), str(o.name), QLatin1String(o.value ? "=" : ""), zshText(brief(o.help)),
                                                                     o.value ? QStringLiteral(":%1:%2").arg(zshText(str(o.value)), action) : QString());
        }
        int at = 0;
        for (const auto& p : c.positionals)
            s += QStringLiteral(" \\\n        '%1:%2:%3'").arg(p.multiple ? QStringLiteral("*") : QString::number(++at) + (p.required ? QString() : QStringLiteral(":")), zshText(str(p.name)), QLatin1String(isPath(p) ? "_files" : " "));
        s += QStringLiteral("\n        ;;\n");
    }
    return s + QStringLiteral("    help)\n        _imagine-cli_commands\n        ;;\n    esac\n}\n\nif [ \"$funcstack[1]\" = \"_imagine-cli\" ]; then\n    _imagine-cli \"$@\"\nelse\n    compdef _imagine-cli imagine-cli\nfi\n");
}

QString fish()
{
    const auto text = [](const char* source) { return quoted(brief(source).replace(QLatin1Char('\\'), QLatin1String("\\\\")), "\\'"); };
    QString s;
    for (const auto& [name, help] : kCommon) s += QStringLiteral("complete -c imagine-cli -s %1 -l %2 -d '%3'\n").arg(shortOf(name).mid(1), str(name), text(help));
    for (const Command& c : cli::commands()) s += QStringLiteral("complete -c imagine-cli -n \"__fish_use_subcommand\" -f -a \"%1\" -d '%2'\n").arg(str(c.name), text(c.about));
    s += QStringLiteral("complete -c imagine-cli -n \"__fish_use_subcommand\" -f -a \"help\" -d '%1'\n").arg(text(kHelpAbout));
    for (const Command& c : cli::commands())
        for (const Option& o : c.options) {
            const QStringList all = choices(o);
            const QString value = !o.value ? QString() : !all.isEmpty() ? QStringLiteral(" -r -f -a \"%1\"").arg(all.join(QLatin1Char(' '))) : isDir(o) ? QStringLiteral(" -r -f -a \"(__fish_complete_directories)\"") : isFile(o) ? QStringLiteral(" -r -F") : QStringLiteral(" -r -f");
            s += QStringLiteral("complete -c imagine-cli -n \"__fish_seen_subcommand_from %1\" -l %2 -d '%3'%4\n").arg(str(c.name), str(o.name), text(o.help), value);
        }
    return s + QStringLiteral("complete -c imagine-cli -n \"__fish_seen_subcommand_from help\" -f -a \"%1\"\n").arg(names().join(QLatin1Char(' ')));
}

// Elvish et PowerShell : une liste de propositions par sous-commande ; line(nom, aide, est une option)
template <typename Line> QString cases(const char* open, const char* close, const Line& line)
{
    QString common;
    for (const auto& [name, help] : kCommon) common += line(shortOf(name), brief(help), true) + line(QStringLiteral("--") + str(name), brief(help), true);
    QString root = common;
    for (const Command& c : cli::commands()) root += line(str(c.name), brief(c.about), false);
    root += line(QStringLiteral("help"), brief(kHelpAbout), false);
    QString s = QString::fromLatin1(open).arg(QStringLiteral("imagine-cli")) + root + QLatin1String(close);
    for (const Command& c : cli::commands()) {
        s += QString::fromLatin1(open).arg(QStringLiteral("imagine-cli;") + str(c.name));
        for (const Option& o : c.options) s += line(QStringLiteral("--") + str(o.name), brief(o.help), true);
        s += common + QLatin1String(close);
    }
    s += QString::fromLatin1(open).arg(QStringLiteral("imagine-cli;help"));
    for (const Command& c : cli::commands()) s += line(str(c.name), brief(c.about), false);
    return s + QLatin1String(close);
}

QString elvish()
{
    return QStringLiteral(R"(
use builtin;
use str;

set edit:completion:arg-completer[imagine-cli] = {|@words|
    fn spaces {|n|
        builtin:repeat $n ' ' | str:join ''
    }
    fn cand {|text desc|
        edit:complex-candidate $text &display=$text' '(spaces (- 14 (wcswidth $text)))$desc
    }
    var command = 'imagine-cli'
    for word $words[1..-1] {
        if (str:has-prefix $word '-') {
            break
        }
        set command = $command';'$word
        break
    }
    var completions = [)") +
           cases("\n        &'%1'= {", "\n        }", [](const QString& name, const QString& help, bool) { return QStringLiteral("\n            cand %1 '%2'").arg(name, quoted(help, "''")); }) +
           QStringLiteral("\n    ]\n    $completions[$command]\n}\n");
}

QString powershell()
{
    return QStringLiteral(R"(
using namespace System.Management.Automation
using namespace System.Management.Automation.Language

Register-ArgumentCompleter -Native -CommandName 'imagine-cli' -ScriptBlock {
    param($wordToComplete, $commandAst, $cursorPosition)

    $command = 'imagine-cli'
    $elements = $commandAst.CommandElements
    if ($elements.Count -gt 1) {
        $first = $elements[1]
        if ($first -is [StringConstantExpressionAst] -and
            $first.StringConstantType -eq [StringConstantType]::BareWord -and
            -not $first.Value.StartsWith('-') -and
            $first.Value -ne $wordToComplete) {
            $command = 'imagine-cli;' + $first.Value
        }
    }

    $completions = @(switch ($command) {)") +
           cases("\n        '%1' {", "\n            break\n        }", [](const QString& name, const QString& help, bool option) {
               const QString said = quoted(help, "''").replace(QChar(0x2019), QStringLiteral("'\u2019"));
               return QStringLiteral("\n            [CompletionResult]::new('%1', '%1', [CompletionResultType]::%2, '%3')").arg(name, QLatin1String(option ? "ParameterName" : "ParameterValue"), said);
           }) +
           QStringLiteral(R"(
    })

    $completions.Where{ $_.CompletionText -like "$wordToComplete*" } |
        Sort-Object -Property ListItemText
}
)");
}

QString roff(QString s)
{
    s.replace(QLatin1Char('\\'), QLatin1String("\\e")).replace(QLatin1Char('-'), QLatin1String("\\-"));
    if (s.startsWith(QLatin1Char('.')) || s.startsWith(QLatin1Char('\''))) s.prepend(QLatin1String("\\&"));
    QString out; // hors de l'ASCII, le nom Unicode que tous les lecteurs de pages comprennent
    for (const QChar c : s) out += c.unicode() < 128 ? QString(c) : QStringLiteral("\\[u%1]").arg(QString::number(c.unicode(), 16).toUpper().rightJustified(4, QLatin1Char('0')));
    return out;
}

QString page(const Command* c)
{
    const QString name = c ? QStringLiteral("imagine-cli-") + str(c->name) : QStringLiteral("imagine-cli"), version = QCoreApplication::applicationVersion();
    const QString what = about(c ? c->about : QT_TRANSLATE_NOOP("cli", "imagine-cli : Imagine en ligne de commande, sans fenêtre"));
    QString s = QStringLiteral(".TH %1 1 \"\" \"imagine-cli %2\" \"Imagine\"\n.SH NAME\n%3 \\- %4\n.SH SYNOPSIS\n%5\n.SH DESCRIPTION\n%6\n")
                    .arg(name, version, roff(name), roff(c ? what : what.section(QStringLiteral(": "), 1)), roff(cli::usageOf(c)), roff(what));
    if (c && c->details) s += QStringLiteral(".PP\n%1\n").arg(roff(about(c->details)));
    if (c && !c->positionals.empty()) {
        s += QStringLiteral(".SH ARGUMENTS\n");
        for (const auto& p : c->positionals) s += QStringLiteral(".TP\n%1\n%2\n").arg(roff(QString(QLatin1String(p.required ? "<%1>" : "[%1]")).arg(str(p.name)) + QLatin1String(p.multiple ? "..." : "")), roff(about(p.help)));
    }
    s += QStringLiteral(".SH OPTIONS\n");
    if (c)
        for (const Option& o : c->options) s += QStringLiteral(".TP\n\\fB%1\\fR%2\n%3\n").arg(roff(QStringLiteral("--") + str(o.name)), o.value ? QStringLiteral(" \\fI<%1>\\fR").arg(roff(str(o.value))) : QString(), roff(about(o.help)));
    for (const auto& [option, help] : kCommon) s += QStringLiteral(".TP\n\\fB%1\\fR, \\fB\\-\\-%2\\fR\n%3\n").arg(roff(shortOf(option)), str(option), roff(about(help)));
    if (!c) {
        s += QStringLiteral(".SH SUBCOMMANDS\n");
        for (const Command& each : cli::commands()) s += QStringLiteral(".TP\n%1(1)\n%2\n").arg(roff(name + QLatin1Char('-') + str(each.name)), roff(about(each.about)));
        s += QStringLiteral(".TP\nimagine\\-cli help\n%1\n").arg(roff(about(kHelpAbout)));
    }
    return s + QStringLiteral(".SH VERSION\nv%1\n").arg(roff(version));
}

} // namespace

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationVersion(QStringLiteral(IMAGINE_VERSION));
    QTranslator english;
    if (argc != 2 || !english.load(QStringLiteral(":/i18n/imagine_en.qm")) || !QCoreApplication::installTranslator(&english)) {
        std::fputs("usage: imagine-cli-docs <out-dir>\n", stderr);
        return 2;
    }
    const QDir dir(QFile::decodeName(argv[1]));
    std::vector<std::pair<QString, QString>> files{{QStringLiteral("imagine-cli.bash"), bash()}, {QStringLiteral("_imagine-cli"), zsh()}, {QStringLiteral("imagine-cli.fish"), fish()},
                                                   {QStringLiteral("imagine-cli.elv"), elvish()}, {QStringLiteral("_imagine-cli.ps1"), powershell()}, {QStringLiteral("imagine-cli.1"), page(nullptr)}};
    for (const Command& c : cli::commands()) files.emplace_back(QStringLiteral("imagine-cli-%1.1").arg(str(c.name)), page(&c));
    for (const auto& [name, content] : files) {
        QFile f(dir.filePath(name));
        const QByteArray bytes = content.toUtf8();
        if (!dir.mkpath(QStringLiteral(".")) || !f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.flush()) {
            std::fprintf(stderr, "error: %s: %s\n", qPrintable(f.fileName()), qPrintable(f.errorString()));
            return 1;
        }
    }
    return 0;
}
