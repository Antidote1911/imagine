// « imagine-cli serve » : le pilotage externe sans écran (serve.cpp)
#pragma once

#include "access.h"
#include "args.h"

namespace remote {

// Rendent le code de sortie ; 2 : une erreur d'usage, déjà écrite
int serve(const cli::Args& args);
Access access(const cli::Args& args); // les options de la ligne, sinon les variables IMAGINE_CONTROL_TOKEN…

} // namespace remote
