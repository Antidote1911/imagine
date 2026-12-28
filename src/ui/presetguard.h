// Les préréglages illisibles (réglages abîmés, ou écrits par une version plus récente d'Imagine) : avant que la bibliothèque ne
// soit enregistrée par-dessus, leur contenu brut est copié dans un dossier à part et l'utilisateur est prévenu (PhotoCraft #3346)
#pragma once

#include <QString>
#include <QStringList>

#include <functional>

class QWidget;

namespace presetguard {

QString folder(); // les copies

// Copie la valeur brute de la clé des réglages ; what : le nom de la bibliothèque dans le message. json : la valeur est un texte
// JSON, gardé tel quel. Le même contenu n'est copié et annoncé qu'une fois. false : pas de copie, la clé ne s'écrit plus
bool keep(const QString& key, const QString& what, bool json = false);
bool keepFile(const QString& path, const QString& what); // de même pour une bibliothèque dans son propre fichier
bool mayWrite(const QString& keyOrPath);

// Les messages attendent celui qui les montre ; sans personne, ils ne sont que dans le journal
void setNotify(std::function<void(const QString&)> notify);
void showWith(QWidget* parent); // dans une seule boîte, qui laisse travailler

} // namespace presetguard
