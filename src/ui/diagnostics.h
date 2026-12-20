// Diagnostic facultatif. Enregistrer des identifiants internes et des états techniques, jamais
// le texte des commandes, le contenu des documents, leurs noms, des chemins ou les frappes.
#pragma once

#include <QJsonObject>
#include <QStringList>

class Session;
class QWidget;
struct ToolState;
namespace img { struct Adjustment; }

namespace diagnostics {
bool enabled();
bool start(const QString& directory = {});
void graphicsReady();
void stop();
void record(const char* step, const Session* session = nullptr, ToolState* tools = nullptr, const QJsonObject& details = {});
QJsonObject adjustment(const img::Adjustment& adjustment);
QString fileType(const QString& path);
void input(const char* step, const Session* session, ToolState* tools, Qt::MouseButton button,
           Qt::KeyboardModifiers mods, bool eraser, double zoom, bool tablet);

// Les sessions encore ouvertes, y compris dans un autre processus, sont ignorées.
QStringList recover(const QString& directory = {});
QStringList reports(const QString& directory = {});
QJsonObject current();
void showReports(QWidget* parent, const QString& recovered = {});
} // namespace diagnostics
