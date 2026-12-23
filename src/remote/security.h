// La sécurité du pilotage externe, celle de PhotoCraft (crates/automation/src/security.rs) : le jeton de 256 bits, son
// fichier, et la preuve à laquelle un client et le programme se reconnaissent sans jamais envoyer le jeton.
#pragma once

#include "core/json.h"

#include <QByteArray>
#include <QString>

namespace remote {

using img::json::Value;

// Ce que lit un programme : le code dit la raison sans dépendre de la langue du message
struct Refusal {
    const char* code;
    QString message;
};
inline constexpr const char* kUnknownCommand = "unknown_command";
inline constexpr const char* kDisabled = "command_disabled";
inline constexpr const char* kNoDocument = "no_document";
inline constexpr const char* kInvalid = "invalid_parameters";
inline constexpr const char* kPath = "path_not_authorized";
inline constexpr const char* kNotFound = "file_not_found";
inline constexpr const char* kBudget = "budget_exceeded";
inline constexpr const char* kInternal = "internal_error";

// Les bornes de PhotoCraft
inline constexpr qint64 kMaxRequest = 1 << 20;   // une ligne reçue, son retour compris
inline constexpr qint64 kMaxResponse = 8 << 20;  // une réponse, son retour compris
inline constexpr int kMaxConnections = 16;
inline constexpr size_t kMaxSteps = 256;         // étapes d'un lot
inline constexpr int kIdleMs = 30000;            // sans rien recevoir
inline constexpr int kAuthMs = 10000;            // pour s'identifier, quoi qu'il arrive entre-temps
inline constexpr qint64 kMaxPng = 5 << 20;
inline constexpr int kMaxPreviewSide = 2048;
inline constexpr qint64 kMaxPreviewSource = qint64{64} << 20; // pixels du document montré

QString newToken();                                // 64 chiffres hexadécimaux, du générateur du système
bool isToken(const QString& s);                    // 64 chiffres hexadécimaux, majuscules admises
bool sameSecret(QByteArray a, QByteArray b);       // en temps constant, sans distinguer les majuscules
// Le jeton gardé dans path. create : écrit un jeton neuf si le fichier manque, lisible de son seul propriétaire. Vide, avec
// error : le fichier n'est pas ordinaire, est lisible par d'autres, ou ne contient pas un jeton
QString tokenFile(const QString& path, bool create, QString& error);

enum class Side { Server, Client };
QByteArray proof(const QString& token, Side side, const QString& clientNonce, const QString& serverNonce);

// Le début d'une connexion : « auth.challenge {clientNonce} » puis « auth {proof} », ou « auth {token} » en une fois.
// Après un défi, seule la preuve est admise.
class Handshake {
public:
    enum class Step { Challenged, Accepted, Refused };
    Step answer(const QByteArray& line, const QString& token, Value& reply);

private:
    QString clientNonce_, serverNonce_;
};

} // namespace remote
