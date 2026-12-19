// Ensembles de raccourcis Photoshop (.kys et Keyboard Shortcuts.psp).
#pragma once

#include <QHash>
#include <QStringList>
#include <vector>

struct ShortcutEntry;
class QWidget;

namespace kys {

struct Shortcut {
    QString text; // tel qu'écrit dans le fichier
    QString keys; // texte portable de Qt, vide si la combinaison n'est pas reconnue
};

struct Row {
    QString name;
    QString id;
    bool tool = false;
    int line = 0;
    std::vector<Shortcut> shortcuts;
};

struct Set {
    QString name;
    std::vector<Row> rows;
    QString error;
};

constexpr int maxBytes = 4 << 20;
constexpr size_t maxRows = 20000;
Set read(const QByteArray& data);
Set readFile(const QString& path);

struct LiveSet {
    QString path;
    Set set;
};

// Ensemble en usage dans Photoshop, dans les réglages de la version la plus récente.
enum class Layout { Mac, Windows };
LiveSet liveSetIn(Layout layout, const QString& root);
LiveSet liveSet();

struct Notice {
    int line;
    QString name;
    QString message;
};

struct Plan {
    QHash<QString, QStringList> changes; // une valeur vide libère la touche de cette commande
    QHash<size_t, QString> matched; // indice de la ligne du fichier et identifiant d'Imagine
    std::vector<Notice> notices;
    void apply(std::vector<ShortcutEntry>& entries) const;
};

// Les lignes absentes de targets gardent leur correspondance automatique. Une cible vide exclut la ligne.
using Targets = QHash<size_t, QString>;
Plan plan(const Set& set, const std::vector<ShortcutEntry>& entries, const Targets& targets = {});
QHash<size_t, QStringList> suggestions(const Set& set, const std::vector<ShortcutEntry>& entries, const Plan& initial);

bool reviewShortcuts(QWidget* parent, const Set& set, std::vector<ShortcutEntry>& entries);

// Exporter les touches du brouillon, y compris les raccourcis par défaut toujours en usage.
struct Export {
    QByteArray data;
    QStringList skipped;
};
Export write(const QString& name, const std::vector<ShortcutEntry>& entries);

} // namespace kys
