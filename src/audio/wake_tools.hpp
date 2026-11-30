#pragma once
// Outils hors ligne autour du détecteur « Kenny » : détecter dans un fichier,
// évaluer sur un jeu de test, calibrer le seuil. Tout fonctionne sur des
// fichiers WAV : résultats reproductibles, sans micro.

#include <iosfwd>
#include <string>

#include "audio/wake_word.hpp"

namespace av {

// Rejoue le fichier par blocs de 10 ms, comme le micro, et affiche les
// instants de détection. Code de sortie : 0 si « Kenny » détecté, 1 sinon.
int detectInFile(const std::string& wavPath, const std::string& modelsDir, WakeAlgorithm algorithm,
                 std::ostream& out);

// Pour chaque WAV du dossier (positif_* doit déclencher, negatif_* non) :
// meilleure distance DTW, décision, et temps de calcul. Si `writeThreshold`,
// enregistre le seuil proposé dans le fichier de seuil de l'algorithme.
int evaluateDirectory(const std::string& testDir, const std::string& modelsDir, WakeAlgorithm algorithm,
                      bool writeThreshold, std::ostream& out);

}  // namespace av
