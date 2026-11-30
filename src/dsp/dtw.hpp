#pragma once
// DTW (Dynamic Time Warping) : distance entre deux suites de trames qui ne
// vont pas à la même vitesse. « Keeenny » et « Kenny » doivent être proches.
//
// Programmation dynamique : D[i][j] = d(a_i, b_j) + min(D[i-1][j],
// D[i][j-1], D[i-1][j-1]), avec d la distance euclidienne entre trames.
// Le résultat est divisé par (n + m) pour comparer des longueurs différentes.
//
// Coût : O(n·m) en temps. Deux optimisations, mesurées par make bench :
//  - mémoire O(m) : on ne garde que deux lignes de la matrice ;
//  - bande de Sakoe-Chiba : on ne calcule que les cases à moins de `band`
//    de la diagonale, soit O(n·band). Cela interdit aussi les alignements
//    absurdes (toute la parole collée sur une seule trame).

#include <cstddef>

#include "dsp/mfcc.hpp"

namespace av::dsp {

// `band` = 0 : matrice complète. Renvoie +inf si aucun chemin n'existe.
float dtwDistance(const FeatureMatrix& a, const FeatureMatrix& b, std::size_t band = 0);

}  // namespace av::dsp
