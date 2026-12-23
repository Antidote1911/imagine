// Les sous-commandes d'imagine-cli ; Error : l'échec, dit en « error: … »
#pragma once

#include "args.h"

namespace cli {

void convert(const Args& args);
void info(const Args& args);
void runCommands(const Args& args);
void batch(const Args& args);
void droplet(const Args& args);
void listCommands(const Args& args);

} // namespace cli
