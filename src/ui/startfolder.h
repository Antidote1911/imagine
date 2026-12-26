// Dossier où s'ouvre une boîte de fichiers. Un partage réseau éteint peut mettre des dizaines de secondes à répondre : la question
// est posée à part, et un dossier qui tarde compte comme absent (PhotoCraft)
#pragma once

#include <QString>

#include <chrono>
#include <functional>

// ask, posée dans son propre fil, dit-elle oui avant limit ? Celle qui tarde finit seule, sa réponse est perdue
bool answersWithin(std::chrono::milliseconds limit, std::function<bool()> ask);
QString startFolder(const QString& dir); // dir, ou rien s'il n'existe pas ou ne répond pas
QString lastFolder();                    // le dernier dossier employé
QString startFile(const QString& dir, const QString& name); // name dans ce dossier, ou seul
