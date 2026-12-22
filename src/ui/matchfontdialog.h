// Texte › Correspondance de police… : la fenêtre de PhotoCraft (ui-egui/dialogs/match_font_ui.rs, #17510). Une boîte
// posée sur l'image (au centre, 80 % × 75 % du document) se règle par ses coins, ses côtés et son intérieur ; la
// recherche (core/matchfont.h, sur un fil à part, annulée par une nouvelle boîte ou une nouvelle Option de texte) classe
// les polices installées d'après le texte qu'elle contient. Un clic sur une ligne montre sa police sur les calques de
// texte sélectionnés sans toucher au document ; OK la leur donne en un état « Définir le style de caractère » et en fait
// la police de l'outil Texte ; Annuler, Échap et la croix de la fenêtre retirent l'aperçu.
#pragma once

#include "core/matchfont.h"

#include <QDialog>
#include <QPointer>
#include <QRectF>
#include <QStringList>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

class CanvasWidget;
class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QStackedWidget;
class Session;

class MatchFontDialog;
MatchFontDialog* currentMatchFontDialog(); // pour les tests : la fenêtre ouverte (nullptr sinon)

class MatchFontDialog : public QDialog {
public:
    static QString tr(const char* text);
    enum class Script { Roman, Japanese }; // Option de texte
    struct Row {
        QString name, family, style; // name : « Famille Style »
        bool favorite = false;
    };
    // setDefaultFont : la police choisie devient celle de l'outil Texte
    MatchFontDialog(QWidget* parent, CanvasWidget* canvas, std::function<void(const QString& family, const QString& style)> setDefaultFont);
    ~MatchFontDialog() override;

    // Au centre, 80 % × 75 % du document
    static QRectF defaultBox(int width, int height);
    QRectF box() const;
    void setBox(QRectF box); // une nouvelle boîte (au moins 6 pixels de côté) : nouvelle recherche
    Script script() const { return script_; }
    void setScript(Script s); // gardée pour la session ; nouvelle recherche si une recherche a eu lieu
    bool favoritesOnly() const { return favoritesOnly_; }
    void setFavoritesOnly(bool on); // case Favorites seulement : gardée pour la session, comme l'Option de texte
    void search();            // bouton Correspondance de police
    void waitSearch();        // attend la fin de la recherche (tests)
    bool searching() const { return job_ != nullptr; }
    bool searched() const { return rows_.has_value(); }
    const std::vector<Row>& rows() const;
    int selected() const { return selected_; }
    void select(int index);          // montre la police sur les calques de texte sélectionnés
    void toggleFavorite(int index);  // l'étoile de la ligne
    bool previewing() const { return previewing_; }

    // Le classement des polices installées pour une couverture (le fil de la recherche)
    static std::vector<Row> rank(const img::matchfont::Coverage& cov, Script script, const std::atomic<bool>& cancel, bool& cancelled, bool favoritesOnly = false);

private:
    void done(int r) override;
    void buildUi();
    void startSearch();
    void finishSearch(std::shared_ptr<std::pair<bool, std::vector<Row>>> r);
    void stopSearch();
    void showRows();
    void dropPreview();
    std::vector<int> textLayers() const;
    void apply();

    QPointer<CanvasWidget> canvas_;
    QPointer<Session> session_;
    std::function<void(const QString&, const QString&)> setDefaultFont_;
    static Script lastScript_;
    static bool lastFavoritesOnly_;
    bool favoritesOnly_ = false;
    QCheckBox* favoritesBox_ = nullptr;
    Script script_ = Script::Roman;
    std::optional<std::vector<Row>> rows_;
    int selected_ = -1;
    bool previewing_ = false;
    struct Job {
        std::thread thread;
        std::atomic<bool> cancel{false};
    };
    std::unique_ptr<Job> job_;
    bool pending_ = false;

    QComboBox* scriptCombo_ = nullptr;
    QLabel* notFound_ = nullptr;
    QStackedWidget* pane_ = nullptr;
    QListWidget* list_ = nullptr;
    QLabel* searchingLabel_ = nullptr;
    QPushButton* ok_ = nullptr;
    bool syncing_ = false;
};
