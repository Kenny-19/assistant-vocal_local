# Plan de travail jusqu'au mardi 1er décembre 2026, 23 h 59 (Lubumbashi)

Principe : à la fin de chaque étape, quelque chose de démontrable et testé.
Si le temps manque, on coupe par le bas du tableau, jamais la démo.

| Dates | Étape | Livrable | À comprendre pour la défense |
|---|---|---|---|
| mar. 17 nov. | **Squelette** (fait) | Chaîne texte → action, 21 tests, `make asan` | Injection de dépendance, argv vs shell |
| mer. 18 – jeu. 19 nov. | **Audio** | Lecteur WAV maison, capture micro CoreAudio (AudioQueue), `--enregistrer`, détection de parole par énergie (VAD) | Échantillonnage 16 kHz, PCM, tampons circulaires, rappel temps réel |
| ven. 20 – lun. 23 nov. | **Mot d'activation** | FFT radix-2, MFCC (Hamming, 26 filtres Mel, DCT, 13 coeff.), DTW avec bande Sakoe-Chiba ; 8 gabarits « Kenny » ; seuil calibré | Complexité O(N log N) de la FFT, O(N·M) du DTW et gain de la bande |
| | *Benchmarks* | Temps par trame vs budget temps réel (10 ms), DTW plein vs bande, taux de faux positifs / négatifs | Méthodologie de mesure (répétitions, médiane) |
| mar. 24 – jeu. 26 nov. | **whisper.cpp** | ⚠️ téléchargements à valider ; `WhisperRecognizer`, choix `tiny` / `base` par la latence mesurée | Pourquoi un modèle local, quantification |
| ven. 27 – sam. 28 nov. | **Boucle complète** | micro → réveil → bip → écoute → exécution ; erreurs : micro refusé, modèle absent, silence, Chrome absent | Machine à états de l'assistant |
| dim. 29 nov. | **Démo reproductible** | WAV de démo + script ; mode `--simulation` ; limites connues | |
| lun. 30 nov. | **Documentation et répétition** | README final, schémas, usage de l'IA, répétition de la défense | Tout |
| mar. 1er déc. | **Marge et rendu** | Gel du code, dernier `make test`, rendu avant 23 h 59 | |

## Téléchargements prévus (rien n'est fait sans accord)
1. **cmake** : `python3 -m pip install --user cmake` (~30-50 Mo) ou image officielle de cmake.org.
2. **whisper.cpp** : sources épinglées sur une version publiée (quelques Mo).
3. **Modèle** : `ggml-base` (~150 Mo) ou version quantifiée (~60 Mo) ; `tiny` (~75 Mo) en repli.

Disque libre constaté : ~12 Go, suffisant.

## Ce que Kenny écrit lui-même (suggestion)
Pour pouvoir tout défendre : le DTW et le calcul des MFCC sont les meilleurs
candidats à écrire soi-même, guidé et relu ; ce sont les parties les plus
probablement questionnées.
