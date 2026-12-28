// Dossier où s'ouvre une boîte de fichiers. Un partage réseau éteint peut mettre des dizaines de secondes à répondre : la question
// est posée à part, et un dossier qui tarde compte comme absent (PhotoCraft)
#pragma once

#include <QString>

#include <chrono>
#include <functional>

class QWidget;

// ask, posée dans son propre fil, dit-elle oui avant limit ? Celle qui tarde finit seule, sa réponse est perdue
bool answersWithin(std::chrono::milliseconds limit, std::function<bool()> ask);
QString startFolder(const QString& dir); // dir, ou rien s'il n'existe pas ou ne répond pas
QString lastFolder();                    // le dernier dossier employé
// Où commence une exportation : le dossier de la dernière réussie, sinon celui du document (saved, son dernier enregistrement, ou
// celui de son fichier path), sinon le dernier employé. Un échec ne déplace rien (PhotoCraft #1826, #10192)
QString exportFolder(const QString& saved, const QString& path);
void rememberExportFolder(const QString& dir);
QString startFile(const QString& dir, const QString& name); // name dans ce dossier, ou seul
// La boîte Enregistrer a demandé pour le nom qu'elle rend ; une extension ajoutée ensuite peut en désigner un autre, déjà pris
// (PhotoCraft #5039)
bool mayReplace(QWidget* parent, const QString& answered, const QString& written);
