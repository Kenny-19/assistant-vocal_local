#pragma once
// DTW EN FLUX (« subsequence DTW » incrémental, idée de l'algorithme SPRING,
// Sakurai, Faloutsos et Yamamuro, ICDE 2007).
//
// Problème : trouver le gabarit Q (T trames) N'IMPORTE OÙ dans un flux infini,
// sans savoir quand le mot commence ni combien de temps il dure.
//
// Approche naïve (notre v1, « fenêtres glissantes ») : toutes les 50 ms,
// couper les dernières trames en 3 fenêtres de longueurs devinées et lancer
// 3 DTW complets par gabarit. Chaque trame est recomparée des dizaines de fois.
//
// Ici : la matrice DTW est construite COLONNE PAR COLONNE, une colonne par
// trame du flux. La colonne t ne dépend que de la colonne t-1 : on garde
// donc O(T) mémoire et on fait O(T) calculs par trame. Le début est libre
// (chaque trame peut ouvrir un nouvel alignement sur Q[0]) et la fin est lue
// à la dernière ligne : à chaque trame, on connaît la meilleure façon
// d'aligner TOUT le gabarit sur un segment qui se termine maintenant.
//
// Poids « symétriques » : pas diagonal = 2·d, pas horizontal ou vertical = d.
// Le score est le coût divisé par la somme des poids (= T + L - 1, L = durée
// du segment) : c'est une distance moyenne par trame, comparable entre
// gabarits et entre durées. Chaque case garde aussi l'indice de début de son
// chemin, ce qui donne le segment détecté sans retour arrière.

#include <cstddef>
#include <vector>

#include "dsp/mfcc.hpp"

namespace av::dsp {

class StreamingDtw {
public:
    explicit StreamingDtw(FeatureMatrix pattern);

    // Ajoute une trame du flux ; renvoie le score du meilleur alignement du
    // gabarit entier qui se termine sur cette trame (+inf si aucun).
    float push(const float* frame);

    // Indice (compteur de trames depuis reset) où commence cet alignement.
    std::size_t matchStart() const { return start_[rows() - 1]; }
    std::size_t frameCount() const { return t_; }
    std::size_t rows() const { return pattern_.frames(); }
    const FeatureMatrix& pattern() const { return pattern_; }
    void reset();

private:
    FeatureMatrix pattern_;
    std::vector<float> cost_, prevCost_;      // coût cumulé pondéré
    std::vector<float> weight_, prevWeight_;  // somme des poids du chemin
    std::vector<std::size_t> start_, prevStart_;
    std::size_t t_ = 0;
};

}  // namespace av::dsp
