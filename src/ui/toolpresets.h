// Outils prédéfinis, comme dans Photoshop : un outil et ses options sous un nom (Fenêtre › Outils prédéfinis, et le
// sélecteur d'outils prédéfinis en tête de la barre d'options). « Inclure la couleur » garde aussi la couleur de premier
// plan. Les outils prédéfinis sont gardés d'une séance à l'autre.
#pragma once

#include "toolstate.h"

#include <QColor>
#include <QPoint>
#include <QObject>
#include <QVariantMap>
#include <QWidget>

#include <optional>
#include <vector>

class QKeyEvent;

class QCheckBox;
class QListWidget;
class QMenu;
class QToolButton;

struct ToolPreset {
    QString name;
    Tool tool = Tool::Brush;
    QVariantMap options;           // d'après captureToolOptions()
    std::optional<QColor> color;   // « Inclure la couleur »
    QByteArray sourceOptions{};    // options du fichier PhotoCraft, y compris celles qu'Imagine ne règle pas
    quint64 id = 0;                // donné par la bibliothèque pour la séance : deux outils prédéfinis peuvent porter le même nom
    bool same(const ToolPreset& o) const { return name == o.name && tool == o.tool && options == o.options && color == o.color && sourceOptions == o.sourceOptions; }
};

// Options d'un outil (forme et réglages de sa barre d'options que garde Imagine)
QVariantMap captureToolOptions(const ToolState& tools, Tool tool);
// Réglages de départ d'un outil (« Réinitialiser l'outil »), ou de tous ; les couleurs, le motif choisi et l'outil
// actif restent (règles de PhotoCraft, tool_reset.rs)
void resetTool(ToolState& tools, Tool tool);
void resetAllTools(ToolState& tools);
// Rend un avis à montrer, vide si tout a été appliqué
QString applyToolOptions(ToolState& tools, Tool tool, const QVariantMap& options);
// L'outil a une couleur de peinture (« Inclure la couleur » est proposé)
bool toolPaintsColor(Tool tool);

class QSettings;

class ToolPresetLibrary : public QObject {
    Q_OBJECT
public:
    static ToolPresetLibrary& instance();
    void reload(); // relit ce qui est enregistré
    const std::vector<ToolPreset>& presets() const { return presets_; }
    const ToolPreset* find(quint64 id) const;
    void add(ToolPreset preset);
    void remove(int index);
    void rename(int index, const QString& name);
    bool canConvert(int index) const;
    // Sans numéro, convertir tous les outils compatibles en un groupe de formes.
    int convertToBrushes(const img::BrushSettings& base, std::optional<int> index, bool remove = false);
    enum class Mode { Append, Replace };
    enum class Set { Defaults, PrintSize, TypeSize };
    bool saveSet(const QString& path, QString& error) const;
    // skipped : les outils prédéfinis laissés de côté, faits pour un outil inconnu
    bool loadSet(const QString& path, Mode mode, QString& error, QStringList* skipped = nullptr);
    bool resetSet(Mode mode, QString& error, Set set = Set::Defaults);
    static QString setName(Set set);
    // Les jeux enregistrés : ceux du dossier, d'où qu'ils viennent, et ceux qui ont été enregistrés ailleurs et existent encore
    static QStringList savedSets();
    static QString setsFolder();
    // Un outil prédéfini livré avec Imagine, sous n'importe quel nom : ses options et son outil
    static bool isBundled(const ToolPreset& preset);
    static constexpr int MaxPresets = 1000;
    // « Trier par outil » : la liste suit l'ordre des outils de Photoshop, puis les noms ; un ajout ou un nouveau nom y prend
    // sa place. Décochée, l'ordre actuel reste (PhotoCraft 12f7c21dbc)
    bool sortByTool() const { return sorted_; }
    void setSortByTool(bool on);
    // « Lasso 1 » ; un outil à forme y ajoute sa pointe et sa taille, « Pinceau Rond dur 37 1 » (PhotoCraft #25427)
    QString nextName(const ToolState& tools, Tool tool) const;
    // Migrer les paramètres prédéfinis : les outils prédéfinis des réglages donnés dont le nom manque ici ; rend leur nombre
    int migrateFrom(QSettings& other);

signals:
    void changed();

private:
    ToolPresetLibrary() { reload(); }
    static std::vector<ToolPreset> defaults();
    static std::vector<ToolPreset> bundled(Set set);
    bool installSet(std::vector<ToolPreset> next, Mode mode, QString& error);
    void sort();
    bool sorted_ = false;
    quint64 lastId_ = 0;
    void save() const;
    std::vector<ToolPreset> presets_;
};

// Liste des outils prédéfinis, partagée par le panneau et le sélecteur de la barre d'options : « Outil actif
// seulement » ne montre que ceux de l'outil choisi ; un clic choisit l'outil prédéfini
class ToolPresetList : public QWidget {
    Q_OBJECT
public:
    // compact : sélecteur de la barre d'options (bouton Créer à droite de la case)
    ToolPresetList(ToolState* tools, bool compact, QWidget* parent = nullptr);
    void refresh();
    void mark(); // surligne l'outil prédéfini choisi (ToolState::toolPreset), ou rien
    QListWidget* list() const { return list_; }
    QCheckBox* currentOnly() const { return currentOnly_; }
    void fillMenu(QMenu& menu); // le menu du panneau

signals:
    void chosen(int index);    // numéro dans ToolPresetLibrary
    void resized();            // sélecteur agrandi ou réduit par son coin
    void resetRequested(bool all); // « Réinitialiser l'outil », « Réinitialiser tous les outils »
    void createRequested();    // « Créer un outil prédéfini »
    void menuUsed();           // une commande du menu du sélecteur
    void closeRequested();     // le sélecteur se ferme : double-clic, Entrée, Echap
    void toolLetter(char key, bool shift); // une lettre tapée dans le sélecteur, qui se ferme aussi
    void managerRequested();   // « Gestionnaire des paramètres prédéfinis… »

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    bool pickerKey(QKeyEvent* event);
    void rowMenu(QPoint at);
    void askConvertAll();
    bool askSaveSet();
    void chooseAgain(const QString& name);
    void askLoadSet(bool replace);
    void refuse(const QString& title, const QString& path, bool saved, const QString& error);
    void tellSkipped(const QString& title, const QStringList& names);
    void askResetSet(ToolPresetLibrary::Set set, const QString& path = {});
    bool confirmReplacement();
    ToolState* tools_;
    QString viewKey_; // réglage : texte seulement, petite ou grande liste
    QListWidget* list_ = nullptr;
    QCheckBox* currentOnly_ = nullptr;
    QToolButton* delete_ = nullptr;
    quint64 marked_ = 0;
    std::optional<QPoint> emptyPress_; // clic commencé sous les lignes du sélecteur
};
