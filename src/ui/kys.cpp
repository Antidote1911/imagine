#include "kys.h"

#include "shortcutsdialog.h"
#include "toolcatalog.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QKeySequence>
#include <QObject>
#include <QRegularExpression>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <QSet>

#include <algorithm>
#include <tuple>

namespace kys {
namespace {

// Comme craft-keymap, on choisit une seule convention pour tout le fichier. Sur Mac,
// Control et Command sont deux touches distinctes. Sous Windows Ctrl équivaut à Command.
bool macShortcut(const QString& text)
{
    const auto key = text.toLower();
    return key.contains(u'⌘') || key.contains(u'⌥') || key.contains("cmd") || key.contains("command") || key.contains("opt");
}

Qt::Key foreignKey(QString key, Qt::KeyboardModifiers& mods)
{
    key = key.simplified().remove(u' ').toLower();
    if (key.startsWith("numpad") && key.size() > 6) key.remove(0, 6);
    else if (key.startsWith("num") && key.size() > 3) key.remove(0, 3);
    if (key.size() == 1) {
        const QChar ch = key.front().toUpper();
        if ((ch >= u'A' && ch <= u'Z') || (ch >= u'0' && ch <= u'9') || QStringLiteral("-=+[]\\;'`,./:|?!{}").contains(ch))
            return Qt::Key(ch.unicode());
        // Caractères du clavier AZERTY français enregistrés à la place du nom de la touche.
        const auto at = QStringLiteral("&é\"(èçàù²*<>").indexOf(key.front());
        if (at >= 0) {
            if (key == QLatin1String(">")) mods |= Qt::ShiftModifier;
            return Qt::Key(QStringLiteral("1235790'`\\<<").at(at).unicode());
        }
    }
    if (key.startsWith(u'f')) {
        bool ok = false;
        const int number = key.mid(1).toInt(&ok);
        if (ok && number >= 1 && number <= 35 && key == "f" + QString::number(number)) return Qt::Key(Qt::Key_F1 + number - 1);
    }
    static const QHash<QString, Qt::Key> aliases{
        {"up", Qt::Key_Up}, {"arrowup", Qt::Key_Up}, {"uparrow", Qt::Key_Up}, {"↑", Qt::Key_Up},
        {"down", Qt::Key_Down}, {"arrowdown", Qt::Key_Down}, {"downarrow", Qt::Key_Down}, {"↓", Qt::Key_Down},
        {"left", Qt::Key_Left}, {"arrowleft", Qt::Key_Left}, {"leftarrow", Qt::Key_Left}, {"←", Qt::Key_Left},
        {"right", Qt::Key_Right}, {"arrowright", Qt::Key_Right}, {"rightarrow", Qt::Key_Right}, {"→", Qt::Key_Right},
        {"pgup", Qt::Key_PageUp}, {"pageup", Qt::Key_PageUp}, {"⇞", Qt::Key_PageUp},
        {"pgdn", Qt::Key_PageDown}, {"pagedown", Qt::Key_PageDown}, {"⇟", Qt::Key_PageDown},
        {"home", Qt::Key_Home}, {"↖", Qt::Key_Home}, {"end", Qt::Key_End}, {"↘", Qt::Key_End},
        {"escape", Qt::Key_Escape}, {"esc", Qt::Key_Escape}, {"⎋", Qt::Key_Escape}, {"menu", Qt::Key_Menu},
        {"enter", Qt::Key_Return}, {"return", Qt::Key_Return}, {"⌤", Qt::Key_Return}, {"↩", Qt::Key_Return}, {"⏎", Qt::Key_Return},
        {"insert", Qt::Key_Insert}, {"ins", Qt::Key_Insert}, {"help", Qt::Key_Insert}, {"tab", Qt::Key_Tab}, {"⇥", Qt::Key_Tab},
        {"del", Qt::Key_Delete}, {"delete", Qt::Key_Delete}, {"forwarddelete", Qt::Key_Delete}, {"⌦", Qt::Key_Delete},
        {"backspace", Qt::Key_Backspace}, {"⌫", Qt::Key_Backspace}, {"space", Qt::Key_Space}, {"spacebar", Qt::Key_Space},
        {"minus", Qt::Key_Minus}, {"−", Qt::Key_Minus}, {"equals", Qt::Key_Equal}, {"equal", Qt::Key_Equal}, {"plus", Qt::Key_Plus},
        {"openbracket", Qt::Key_BracketLeft}, {"closebracket", Qt::Key_BracketRight}, {"backslash", Qt::Key_Backslash},
        {"semicolon", Qt::Key_Semicolon}, {"quote", Qt::Key_Apostrophe}, {"apostrophe", Qt::Key_Apostrophe},
        {"backtick", Qt::Key_QuoteLeft}, {"grave", Qt::Key_QuoteLeft}, {"backquote", Qt::Key_QuoteLeft},
        {"comma", Qt::Key_Comma}, {"period", Qt::Key_Period}, {"slash", Qt::Key_Slash}, {"intlbackslash", Qt::Key_Less},
        {"colon", Qt::Key_Colon}, {"pipe", Qt::Key_Bar}, {"questionmark", Qt::Key_Question}, {"exclamationmark", Qt::Key_Exclam},
        {"opencurlybracket", Qt::Key_BraceLeft}, {"closecurlybracket", Qt::Key_BraceRight}
    };
    return aliases.value(key, Qt::Key_unknown);
}

QString portable(QString text, bool mac, bool tool)
{
    if (text.toUtf8().size() > 72) return {};
    text = text.toLower();
    Qt::KeyboardModifiers mods;
    while (!text.isEmpty()) {
        const bool glyph = QStringLiteral("⌘⌃⌥⇧").contains(text.front());
        qsizetype i = 1;
        if (!glyph) {
            while (i < text.size() && !QStringLiteral("+- ").contains(text.at(i))) ++i;
            if (i + 1 >= text.size()) break;
        }
        const auto word = text.left(i);
        if (word == "command" || word == "cmd" || word == QStringLiteral("⌘")) mods |= Qt::ControlModifier;
        else if (word == "control" || word == "ctrl" || word == QStringLiteral("⌃")) mods |= mac ? Qt::MetaModifier : Qt::ControlModifier;
        else if (word == "option" || word == "opt" || word == "alt" || word == QStringLiteral("⌥")) mods |= Qt::AltModifier;
        else if (word == "shift" || word == QStringLiteral("⇧")) mods |= Qt::ShiftModifier;
        else break;
        text = text.mid(glyph ? i : i + 1).trimmed();
        if (text.size() > 1 && (text.startsWith(u'+') || (!glyph && text.startsWith(u'-')))) text = text.mid(1).trimmed();
    }
    const auto key = foreignKey(text, mods);
    if (key == Qt::Key_unknown) return {};
    if (tool && mods == Qt::ShiftModifier && key >= Qt::Key_A && key <= Qt::Key_Z) mods = Qt::NoModifier;
    if (tool && mods != Qt::NoModifier) return {};
    return QKeySequence(QKeyCombination(mods, key)).toString(QKeySequence::PortableText);
}

QString setName(QString name)
{
    if (name.startsWith("$$$/")) name.remove(0, 4);
    const auto prefix = QStringLiteral("FileName/Presets/KeyboardCustomization/");
    if (name.startsWith(prefix)) name.remove(0, prefix.size());
    const qsizetype mid = name.size() / 2;
    if (name.size() % 2 && name.at(mid) == u'=' && name.left(mid) == name.mid(mid + 1)) return name.left(mid).trimmed();
    return name.mid(name.indexOf(u'=') + 1).trimmed();
}

} // namespace

Set read(const QByteArray& data)
{
    const auto fail = [](const QString& error) { return Set{{}, {}, error}; };
    if (data.size() > maxBytes) return fail(QObject::tr("Cet ensemble de raccourcis dépasse 4 Mio."));
    if (!data.isValidUtf8()) return fail(QObject::tr("Cet ensemble de raccourcis n'est pas en UTF-8."));
    QXmlStreamReader xml(QString::fromUtf8(data));
    Set set;
    bool mac = false, inRow = false, inKey = false;
    int depth = 0;
    Row row;
    QString text;
    const auto invalid = [&] { return fail(QObject::tr("Ensemble de raccourcis Photoshop incorrect à la ligne %1.").arg(xml.lineNumber())); };
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::DTD) return invalid();
        if (xml.isStartElement()) {
            if (++depth > 512) return invalid();
            const auto tag = xml.qualifiedName();
            const auto attrs = xml.attributes();
            if (depth == 1) {
                if (tag != QLatin1String("photoshop-keyboard-shortcuts")) return invalid();
                set.name = setName(attrs.value("filename").toString());
            } else if (depth == 2 && (tag == QLatin1String("command") || tag == QLatin1String("tool"))) {
                row = {};
                row.name = attrs.value("name").toString().trimmed();
                row.id = attrs.value("craft-id").toString().trimmed();
                if (row.id.isEmpty()) row.id = attrs.value("pc-id").toString().trimmed();
                row.tool = tag == QLatin1String("tool");
                row.line = int(xml.lineNumber());
                inRow = true;
                text.clear();
            } else if (depth == 3 && inRow && !row.tool && tag == QLatin1String("shortcut")) {
                inKey = true;
                text.clear();
            }
        } else if (xml.isCharacters() && ((depth == 2 && inRow && row.tool) || (depth == 3 && inKey))) {
            text += xml.text();
        } else if (xml.isEndElement()) {
            if ((depth == 3 && inKey) || (depth == 2 && inRow && row.tool)) {
                text = text.trimmed();
                if (!text.isEmpty()) {
                    if (!row.tool && macShortcut(text)) mac = true;
                    row.shortcuts.push_back({text, {}});
                }
                inKey = false;
            }
            if (depth == 2 && inRow) {
                if (!row.name.isEmpty()) set.rows.push_back(std::move(row));
                inRow = false;
            }
            --depth;
        }
    }
    if (xml.hasError()) return invalid();
    std::stable_partition(set.rows.begin(), set.rows.end(), [](const Row& row) { return !row.tool; });
    for (auto& r : set.rows)
        for (auto& key : r.shortcuts) key.keys = portable(key.text, mac, r.tool);
    return set;
}

Set readFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {{}, {}, file.errorString()};
    const auto data = file.read(maxBytes + 1);
    if (file.error() != QFileDevice::NoError) return {{}, {}, file.errorString()};
    auto set = read(data);
    if (set.name.isEmpty()) set.name = QFileInfo(path).completeBaseName();
    return set;
}

LiveSet liveSetIn(Layout layout, const QString& root)
{
    if (root.isEmpty()) return {};
    // apps/photocraft/src/photoshop_settings.rs. Sous Windows, chaque installation
    // possède son propre sous-dossier dans %APPDATA%/Adobe.
    const QDir base(QDir(root).filePath(layout == Layout::Mac ? QStringLiteral("Library/Preferences") : QStringLiteral("Adobe")));
    constexpr auto dirs = QDir::Dirs | QDir::NoDotAndDotDot;
    QStringList parents;
    if (layout == Layout::Mac) parents.append(base.absolutePath());
    else for (const auto& dir : base.entryInfoList({QStringLiteral("Adobe Photoshop *")}, dirs)) parents.append(dir.absoluteFilePath());
    struct Candidate {
        qulonglong version;
        qint64 modified;
        QString path;
    };
    std::vector<Candidate> files;
    const QRegularExpression digits(QStringLiteral("[0-9]+"));
    for (const auto& parent : parents) {
        for (const auto& dir : QDir(parent).entryInfoList({QStringLiteral("Adobe Photoshop * Settings")}, dirs)) {
            const QFileInfo file(QDir(dir.absoluteFilePath()).filePath(QStringLiteral("Keyboard Shortcuts.psp")));
            if (!file.isFile() || file.size() > maxBytes) continue;
            qulonglong version = 0;
            auto numbers = digits.globalMatch(dir.fileName());
            while (numbers.hasNext()) version = std::max(version, numbers.next().captured().toULongLong());
            files.push_back({version, file.lastModified().toMSecsSinceEpoch(), file.absoluteFilePath()});
        }
    }
    std::ranges::sort(files, [](const Candidate& a, const Candidate& b) {
        return std::tie(a.version, a.modified, a.path) > std::tie(b.version, b.modified, b.path);
    });
    for (const auto& candidate : files) {
        QFile file(candidate.path);
        if (!file.open(QIODevice::ReadOnly)) continue;
        const auto data = file.read(maxBytes + 1);
        if (file.error() != QFileDevice::NoError || data.size() > maxBytes || !data.isValidUtf8() || !data.contains("<photoshop-keyboard-shortcuts")) continue;
        auto set = read(data);
        if (set.name.isEmpty()) set.name = QFileInfo(candidate.path).fileName();
        return {candidate.path, std::move(set)};
    }
    return {};
}

LiveSet liveSet()
{
#ifdef Q_OS_MACOS
    return liveSetIn(Layout::Mac, qEnvironmentVariable("HOME"));
#elif defined(Q_OS_WIN)
    return liveSetIn(Layout::Windows, qEnvironmentVariable("APPDATA"));
#else
    return {};
#endif
}

namespace {

QString normalized(QString name)
{
    return name.remove(u'…').remove("...").remove(u'&').replace(u':', u' ').simplified().toLower();
}

bool allowed(const ShortcutEntry& e, const QString& keys)
{
    if (keys.isEmpty()) return false;
    if (e.inTools() && !e.toolCommand) {
        if (keys.size() == 1 && keys.front() >= u'A' && keys.front() <= u'Z') return fixedLetterCommand(keys.front().toLatin1()).isEmpty();
        return e.held && menuKeysAllowed(keys);
    }
    return menuKeysAllowed(keys) || e.defaultBindings().contains(keys);
}

// Un fichier Photoshop donne le libellé seul. À égalité, la touche par défaut, puis
// l'existence d'un raccourci par défaut et d'une ligne de menu départagent les homonymes.
struct Catalog {
    QHash<QString, const ShortcutEntry*> ids;
    QHash<QString, QList<const ShortcutEntry*>> commands, tools;

    explicit Catalog(const std::vector<ShortcutEntry>& entries)
    {
        for (const auto& e : entries) {
            if (ids.contains(e.id) || !e.scope.isEmpty()) continue; // un fichier Photoshop ne nomme pas les touches des espaces de travail
            ids.insert(e.id, &e);
            auto& names = e.tool >= 0 ? tools : commands;
            const auto add = [&](const QString& name) {
                auto& list = names[normalized(name)];
                if (!list.contains(&e)) list << &e;
            };
            add(e.label);
            for (const auto& name : e.importNames) add(name);
            if (e.tool >= 0 && size_t(e.tool) < std::size(catalogTools)) {
                const auto& tool = catalogTools[e.tool];
                ids.insert(QStringLiteral("tools.select.") + QLatin1String(tool.id), &e);
                add(QString::fromUtf8(tool.label));
                add(QString::fromUtf8(toolInfo(static_cast<Tool>(e.tool)).name));
            }
        }
    }

    const ShortcutEntry* match(const Row& row) const
    {
        if (const auto* exact = ids.value(row.id); exact && (exact->tool >= 0) == row.tool) return exact;
        const auto list = (row.tool ? tools : commands).value(normalized(row.name));
        if (list.size() == 1) return list.front();
        int best = -1;
        const ShortcutEntry* found = nullptr;
        for (const auto* e : list) {
            const auto defaults = e->defaultBindings();
            const bool carried = std::ranges::any_of(row.shortcuts, [&](const Shortcut& key) { return defaults.contains(key.keys); });
            const int score = 4 * carried + 2 * !defaults.isEmpty() + !e->shortcutOnly;
            if (score > best) {
                best = score;
                found = e;
            } else if (score == best) found = nullptr;
        }
        return found;
    }
};

} // namespace

void Plan::apply(std::vector<ShortcutEntry>& entries) const
{
    for (auto& e : entries)
        if (const auto found = changes.constFind(e.id); found != changes.cend()) e.setBindings(*found);
}

Plan plan(const Set& set, const std::vector<ShortcutEntry>& entries, const Targets& targets)
{
    Plan plan;
    if (!set.error.isEmpty()) return plan;
    const Catalog catalog(entries);
    struct Choice {
        QString keys;
        const Row* row;
    };
    QHash<QString, QList<Choice>> choices;
    // Bornes du rapport de craft-keymap. Un ensemble peut contenir des milliers de lignes.
    int cut = 0;
    const auto bounded = [&](const QString& text) {
        if (text.size() <= 1024) return text;
        const auto chars = text.toStdU32String();
        if (chars.size() <= 1024) return text;
        ++cut;
        return QString::fromUcs4(chars.data(), 1024);
    };
    for (size_t i = 0; i < set.rows.size(); ++i) {
        if (i == maxRows) {
            cut += int(set.rows.size() - i);
            break;
        }
        const auto& row = set.rows[i];
        const auto pick = targets.constFind(i);
        if (row.shortcuts.empty() || (pick != targets.cend() && pick->isEmpty())) continue;
        const auto* entry = pick == targets.cend() ? catalog.match(row) : catalog.ids.value(*pick);
        if (!entry || (entry->tool >= 0) != row.tool) {
            plan.notices.push_back({row.line, bounded(row.name), QObject::tr("Commande inconnue ou ambiguë")});
            continue;
        }
        plan.matched.insert(i, entry->id);
        const auto defaults = QKeySequence(entry->defaults).toString(QKeySequence::PortableText);
        for (size_t j = 0; j < row.shortcuts.size(); ++j) {
            if (j == 64) {
                cut += int(row.shortcuts.size() - j);
                break;
            }
            const auto& key = row.shortcuts[j];
            if (const auto reason = reservedShortcutWarning(key.keys); !reason.isEmpty()) {
                plan.notices.push_back({row.line, bounded(row.name), reason});
                continue;
            }
            if (!allowed(*entry, key.keys)) {
                plan.notices.push_back({row.line, bounded(row.name), QObject::tr("Touche non disponible (%1)").arg(bounded(key.text))});
                continue;
            }
            auto& chosen = choices[entry->id];
            if (std::ranges::any_of(chosen, [&](const Choice& c) { return c.keys == key.keys; })) continue;
            const bool main = key.keys == defaults;
            if (chosen.size() == maxShortcutAlternates + 1) {
                if (!main) {
                    plan.notices.push_back({row.line, bounded(row.name), QObject::tr("Raccourci supplémentaire ignoré (%1)").arg(key.text)});
                    continue;
                }
                const auto skipped = chosen.takeLast();
                plan.notices.push_back({skipped.row->line, bounded(skipped.row->name), QObject::tr("Raccourci supplémentaire ignoré (%1)").arg(skipped.keys)});
            }
            if (main) chosen.prepend({key.keys, &row});
            else chosen.append({key.keys, &row});
        }
    }
    // Une touche écartée pour faire place à la touche principale ne doit pas annuler
    // sa précédente attribution. Ne départager que les choix finalement retenus.
    struct Owner {
        const Row* row = nullptr;
        const ShortcutEntry* entry = nullptr;
    };
    QHash<QString, Owner> owners;
    for (auto it = choices.cbegin(); it != choices.cend(); ++it) {
        for (const auto& choice : it.value()) {
            auto& owner = owners[choice.keys];
            if (!owner.row || choice.row > owner.row) owner = {choice.row, catalog.ids.value(it.key())};
        }
    }
    // La dernière attribution l'emporte. Résoudre toutes les lignes avant de modifier les
    // raccourcis permet aussi l'échange de deux touches et le cycle des outils qui partagent une lettre.
    for (const auto& entry : entries) {
        if (catalog.ids.value(entry.id) != &entry) continue;
        const auto taken = [&](const QString& key) {
            const auto* owner = owners.value(key).entry;
            return owner && owner->id != entry.id && !(entry.tool >= 0 && owner->tool >= 0);
        };
        QStringList result;
        for (const auto& choice : choices.value(entry.id)) {
            if (taken(choice.keys))
                plan.notices.push_back({choice.row->line, bounded(choice.row->name), QObject::tr("Raccourci repris plus loin dans le fichier (%1)").arg(choice.keys)});
            else result << choice.keys;
        }
        // Une ligne vide ou illisible laisse en place toute touche qui n'a pas été réattribuée.
        if (result.isEmpty())
            for (const auto& key : entry.bindings())
                if (!taken(key)) result << key;
        if (result != entry.bindings()) plan.changes.insert(entry.id, result);
    }
    if (cut) plan.notices.push_back({0, {}, QObject::tr("Limite de lecture atteinte. Éléments abrégés ou omis (%1)").arg(cut)});
    return plan;
}

namespace {

// Les .kys de PhotoCraft emploient l'orthographe macOS, y compris sous Windows.
QString photoshopKey(const QString& keys, bool tool)
{
    const auto sequence = QKeySequence::fromString(keys, QKeySequence::PortableText);
    if (sequence.count() != 1) return {};
    const auto shortcut = sequence[0];
    const auto mods = shortcut.keyboardModifiers();
    QStringList parts;
    if (mods.testFlag(Qt::MetaModifier)) parts << QStringLiteral("Control");
    if (mods.testFlag(Qt::AltModifier)) parts << QStringLiteral("Opt");
    if (mods.testFlag(Qt::ShiftModifier)) parts << QStringLiteral("Shift");
    if (mods.testFlag(Qt::ControlModifier)) parts << QStringLiteral("Cmd");
    switch (shortcut.key()) {
    case Qt::Key_Return: parts << QStringLiteral("Enter"); break;
    case Qt::Key_PageUp: parts << QStringLiteral("PageUp"); break;
    case Qt::Key_PageDown: parts << QStringLiteral("PageDown"); break;
    case Qt::Key_Escape: parts << QStringLiteral("Escape"); break;
    case Qt::Key_Delete: parts << QStringLiteral("Delete"); break;
    case Qt::Key_Insert: parts << QStringLiteral("Insert"); break;
    case Qt::Key_Less: parts << QStringLiteral("IntlBackslash"); break;
    default: parts << QKeySequence(shortcut.key()).toString(QKeySequence::PortableText); break;
    }
    const auto text = parts.join(u'+');
    // Ne jamais exporter une combinaison qui serait relue comme une autre touche.
    return portable(text, true, tool) == sequence.toString(QKeySequence::PortableText) ? text : QString();
}

} // namespace

Export write(const QString& name, const std::vector<ShortcutEntry>& entries)
{
    Export result;
    QXmlStreamWriter xml(&result.data);
    xml.setAutoFormatting(true);
    xml.setAutoFormattingIndent(-1);
    xml.writeStartDocument();
    xml.writeStartElement(QStringLiteral("photoshop-keyboard-shortcuts"));
    xml.writeAttribute(QStringLiteral("version"), QStringLiteral("4"));
    xml.writeAttribute(QStringLiteral("filename"), QStringLiteral("$$$/FileName/Presets/KeyboardCustomization/%1=%1").arg(name.trimmed()));
    QSet<QString> seen;
    for (const bool tools : {false, true}) {
        for (const auto& entry : entries) {
            if ((entry.tool >= 0) != tools || !entry.scope.isEmpty() || entry.keys.isEmpty() || seen.contains(entry.id)) continue;
            seen.insert(entry.id);
            QStringList shortcuts;
            for (const auto& key : entry.bindings()) {
                const auto text = photoshopKey(key, tools);
                // Une ligne <tool> ne contient que la lettre principale (craft-keymap, import/kys.rs).
                if (text.isEmpty() || (tools && !shortcuts.isEmpty())) result.skipped << entry.label + QStringLiteral(" (") + key + u')';
                else shortcuts << text;
            }
            if (shortcuts.isEmpty()) continue;
            QString id = entry.id;
            QString label = entry.importNames.value(0, entry.label);
            if (tools && size_t(entry.tool) < std::size(catalogTools)) {
                const auto& tool = catalogTools[entry.tool];
                id = QStringLiteral("tools.select.") + QLatin1String(tool.id);
                label = QString::fromUtf8(tool.label);
            }
            xml.writeStartElement(tools ? QStringLiteral("tool") : QStringLiteral("command"));
            if (!tools) xml.writeAttribute(QStringLiteral("kind"), QStringLiteral("static"));
            xml.writeAttribute(QStringLiteral("name"), label.replace(u'…', QStringLiteral("...")));
            xml.writeAttribute(QStringLiteral("craft-id"), id);
            if (tools) xml.writeCharacters(shortcuts.front());
            else for (const auto& text : shortcuts) xml.writeTextElement(QStringLiteral("shortcut"), text);
            xml.writeEndElement();
        }
    }
    xml.writeEndElement();
    xml.writeEndDocument();
    if (xml.hasError()) result.data.clear();
    else result.data.prepend("\xef\xbb\xbf");
    return result;
}

} // namespace kys
