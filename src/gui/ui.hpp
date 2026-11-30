#pragma once
// Interface graphique en C++ avec Dear ImGui (mode « immédiat ») : à chaque
// image, on redécrit toute la fenêtre à partir de l'état du contrôleur. Pas
// de widgets à synchroniser, pas de rappels : l'affichage est une fonction
// de l'état.

#include "gui/controller.hpp"

namespace av::gui {

void applyStyle();
void drawUi(Controller& controller);

}  // namespace av::gui
