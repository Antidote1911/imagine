// Nom du groupe à l'import d'une bibliothèque de formes ou de dégradés (#10640).
#pragma once

#include <QSet>
#include <QStringList>

class QWidget;

struct PresetImport {
    // Une annulation laisse le nom et l'erreur vides.
    QString group;
    int count = 0;
    QString error;
    QStringList notes;
};

enum class PresetKind { Brushes, Gradients };
QString presetGroupName(PresetKind kind, const QString& base, int number = 1);

struct PresetGroupTarget {
    QString name;
    bool replace = false;
};

// Sans fenêtre, l'import conserve les groupes existants et choisit un nom libre.
PresetGroupTarget choosePresetGroup(QWidget* parent, PresetKind kind, const QString& base, const QSet<QString>& used, int replaceable);
