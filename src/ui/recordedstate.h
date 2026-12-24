// Boîte dont les réglages ne tiennent pas tous dans ses champs (maillage, contraintes, couleurs) : elle les garde en un seul
// texte, que le panneau Actions et les filtres dynamiques relèvent à la validation et reposent à l'ouverture.
#pragma once

#include <string>
#include <vector>

class RecordedState {
public:
    virtual ~RecordedState() = default;
    virtual std::string recordedState() const = 0;
    // values : l'état (« l:… »), suivi des réglages gardés hors de la boîte (« x:… ») ; faux : ce ne sont pas les siens
    virtual bool restoreState(const std::vector<std::string>& values) = 0;
};
