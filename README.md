# Assistant vocal d'exécution local

Projet de Kenny pour **Improving · Édition 01** (Agents Secrets).

- **Langage attribué :** C++ (« Calcul & performance »)
- **Échéance :** mardi 1er décembre 2026, 23 h 59 (heure de Lubumbashi)
- **Idée :** on dit « Kenny ? », un bip répond, on dit sa demande, l'assistant
  l'exécute sur le Mac. Exemple : « Ouvre Chrome et cherche la meilleure équipe
  du monde » → Chrome s'ouvre sur la recherche et le Mac répond « Le F.C. Barcelone ».

![Interface](docs/interface.png)

![Architecture](docs/architecture.svg)

![Fonctionnement d'une demande](docs/fonctionnement.svg)

## Ce qui est fait

| Partie | Comment | Où |
|---|---|---|
| Mot d'activation « Kenny » | MFCC + **DTW en flux** écrits en C++, seuils adaptatifs au bruit | `src/dsp/`, `src/audio/wake_word.*` |
| Fin de la demande | Détection d'activité vocale par énergie (Endpointer) | `src/dsp/vad.*` |
| Micro | AVAudioEngine, conversion en 16 kHz mono | `src/audio/mac_voice.mm` |
| Transcription de la demande | Apple Speech (local si la dictée française est installée) | `src/audio/mac_voice.mm` |
| Compréhension | Règles + liste blanche, sans IA | `src/core/intent.*` |
| Exécution | `posix_spawnp` sans shell, chemins absolus | `src/core/planner.*`, `src/system/` |
| Interface graphique | Dear ImGui en C++, affichage Metal, **radiographie** du détecteur, rejeu de WAV | `src/gui/`, `third_party/imgui` |

Les choix sont expliqués dans [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## L'idée originale : un DTW « en flux » et sa radiographie

Pour trouver « Kenny » dans un flux sans fin, la méthode classique découpe des
fenêtres de longueur devinée et relance un DTW complet sur chacune, toutes les
50 ms (notre v1, conservée pour comparer). Chaque trame est alors recomparée
des dizaines de fois.

Ici, la matrice DTW est construite **une colonne par trame** de 10 ms : la
colonne t ne dépend que de la colonne t-1. On a donc O(T) mémoire et O(T)
calculs par trame. Le début est libre (le mot peut commencer n'importe quand),
la durée aussi (de ×0,5 à ×2), et chaque case retient où son chemin a commencé.
On sait ainsi, à chaque trame et sans retour arrière, quel segment ressemble le
plus à « Kenny ». C'est l'idée de l'algorithme SPRING (Sakurai et al., 2007),
adaptée ici avec une normalisation par la longueur du chemin.

Résultat : **×3,8 moins de calcul**, une décision toutes les 10 ms au lieu de
50 ms, et une meilleure séparation entre « Kenny » et les mots proches (voir les
mesures plus bas).

L'interface **montre** l'algorithme en direct :
- le spectrogramme Mel des 3 dernières secondes ;
- à chaque détection, la matrice des distances entre le modèle et ton « Kenny »,
  avec le chemin d'alignement trouvé ;
- une phrase qui l'interprète : « Tu as parlé plus vite que ce modèle (×0,80) ».

Le mode **rejeu** fait passer un WAV dans le détecteur au rythme réel : la démo
du mot d'activation devient reproductible devant le jury, même sans micro.

## Prérequis

macOS 13 ou plus récent, avec les outils en ligne de commande Xcode
(`xcode-select --install`), qui fournissent `clang++` (C++17) et `make`.
La seule dépendance tierce, Dear ImGui (licence MIT, environ 2,8 Mo), est
incluse dans `third_party/imgui` (version et empreinte dans `VERSION.txt`) :
rien à télécharger pour compiler.

## Compiler, tester, mesurer

```bash
make            # construit build/assistant (terminal) et build/assistant-gui (fenêtre)
make test       # 46 tests (FFT, MFCC, DTW, DTW en flux, VAD, détecteurs, WAV, intentions…)
make asan       # les mêmes tests sous AddressSanitizer + UBSan
make bench      # benchmarks chiffrés du module de calcul
make demo       # génère l'audio de démo (voix macOS), calibre et évalue les deux détecteurs
```

## Utiliser

### Interface graphique

```bash
./build/assistant-gui --modeles modeles          # ou : make gui
./build/assistant-gui --modeles modeles --micro  # démarre l'écoute à l'ouverture
# Démo sans micro : rejoue un « Kenny » enregistré (après make demo)
./build/assistant-gui --modeles demo/modeles --rejouer demo/test/positif_apres_mot.wav
```

La fenêtre a trois colonnes :

- **Écoute.**
  - Démarrer ou arrêter le micro, avec l'état en couleur (veille, écoute,
    transcription, exécution).
  - Le niveau sonore et le bruit de fond estimé.
  - Le rejeu d'un WAV.
  - Le **score DTW** comparé au seuil : on voit « Kenny » passer sous la ligne
    orange.
- **Radiographie.** Le spectrogramme Mel en direct, puis l'alignement DTW de la
  dernière détection : la matrice, le chemin et son interprétation.
- **Demande et journal.**
  - Une demande écrite.
  - La case **Simulation**, cochée par défaut : rien n'est exécuté.
  - Le journal en couleurs.

« Parler sans « Kenny » » permet de dicter une demande sans le mot d'activation,
par exemple si la salle est trop bruyante. `--algo fenetres` revient au
détecteur v1 pour comparer.

### Terminal, sans micro (reproductible)

```bash
# Simulation : affiche les commandes sans rien lancer
./build/assistant --simulation --texte "Kenny ? Ouvre Chrome et cherche la meilleure équipe du monde"

# Pour de vrai : ouvre Chrome et répond à voix haute
./build/assistant --texte "Kenny ? Ouvre Chrome et cherche la meilleure équipe du monde"

# Mode interactif, une phrase par ligne (Ctrl-D pour quitter)
./build/assistant --simulation

# Détecteur sur un fichier
./build/assistant --modeles demo/modeles --detecter demo/test/positif_apres_mot.wav
```

### Terminal, avec le micro

1. **Une fois :** pour une transcription 100 % locale, active Réglages Système ›
   Clavier › Dictée, en français, et laisse le téléchargement se terminer. Sans
   cela, la demande est transcrite par les serveurs d'Apple (l'assistant le
   signale) ; « Kenny » reste toujours détecté localement.
2. **Une fois :** enregistre ta voix, puis calibre le seuil :
   ```bash
   ./build/assistant --enregistrer modeles 6 kenny          # 6 fois « Kenny ? » après chaque bip
   ./build/assistant --enregistrer essais 4 positif         # 4 autres « Kenny ? »
   ./build/assistant --enregistrer essais 4 negatif         # 4 mots proches : Kevin, Jenny, Henri, Kenya
   ./build/assistant --modeles modeles --calibrer essais    # mesure et écrit modeles/seuil.txt
   ./build/assistant-gui --modeles modeles --rejouer essais/positif_01.wav   # le voir en direct
   ```
3. Lance l'assistant (`--simulation` pour ne rien exécuter) :
   ```bash
   ./build/assistant --micro --modeles modeles
   ```
   Dis « Kenny ? », attends le bip, puis ta demande. « Termine la session » pour quitter.
   `--verbeux` affiche le niveau sonore et la distance DTW chaque seconde.

Au premier lancement, macOS demande l'accès au micro et à la reconnaissance
vocale pour le Terminal : accepte. Sans dossier de modèles, l'assistant passe
en repli : chaque phrase doit alors commencer par « Kenny ».

### Demandes comprises

- « cherche / recherche / trouve *X* » (Chrome par défaut, Safari s'il est nommé) ;
- « ouvre / lance / démarre *application* » parmi : Chrome, Safari, Terminal,
  calculatrice, musique, notes, Finder, calendrier ;
- « ouvre Documents », « crée un dossier appelé *X* dedans », « ouvre-le ».

Code de sortie : `0` si la demande a été comprise et exécutée, `1` sinon,
`2` pour une erreur d'utilisation, `3` pour un problème de micro ou de droits.

## Résultats mesurés

Sur ce Mac (Intel Core i5 bicœur 3,1 GHz, 2017), avec `make bench` :

| Mesure | Résultat |
|---|---|
| FFT complexe 512 points | 11 µs, contre 7 400 µs pour la DFT naïve (×680) |
| FFT **réelle** 512 points | 8,6 µs, soit ×1,3 par rapport à la FFT complexe |
| MFCC d'une trame (25 ms de son) | 12,6 µs, soit 0,13 % du budget temps réel de 10 ms |
| DTW 60×70 trames | 64 µs en matrice complète, 22,5 µs avec la bande ±15 (×2,9) |
| Détecteur **v1**, fenêtres glissantes, 10 s d'audio | 88 ms (0,88 % d'un cœur), une décision toutes les 50 ms |
| Détecteur **v2**, DTW en flux, 10 s d'audio | **23 ms (0,23 % d'un cœur), une décision toutes les 10 ms, soit ×3,8** |

Les chiffres varient de 10 à 20 % d'une exécution à l'autre : ce sont des
médianes, et le rapport entre la v1 et la v2 reste stable.

Précision avec `make demo`. La voix « Thomas » de macOS joue Kenny, avec
6 modèles :

| Jeu de test | v1 (fenêtres) | v2 (en flux) |
|---|---|---|
| Même voix, autres débits, mots proches (Kevin, Jenny, Henri, Kenya…) | 13 sur 13 | 13 sur 13 |
| Écart entre le positif le plus loin et le négatif le plus proche | 1,35 / 1,66 (+23 %) | 1,80 / 2,43 (**+35 %**) |
| Autres voix | 2 sur 5 | 2 sur 5 : **limite connue**, voir plus bas |

## Limites connues

- **Une seule voix.** La comparaison de gabarits reconnaît la personne qui a
  enregistré les modèles, pas « Kenny » dit par n'importe qui. C'est mesuré dans
  `demo/test-autres-voix`. Un modèle appris sur de nombreux locuteurs (réseau de
  neurones) lèverait cette limite, au prix de données d'entraînement.
- **Marge face aux mots proches.** Dans la démo, « Jenny » est le négatif le plus
  proche (2,43 contre un seuil de 2,12 avec la v2). On peut élargir cette marge
  avec plus de modèles et en recalibrant avec ses propres négatifs.
- **La v2 compare des MFCC bruts, sans CMN.** Elle suppose que les modèles et
  l'écoute passent par le même micro, ce qui est le cas : on enregistre ses
  modèles avec `--enregistrer`. La v1 normalise chaque fenêtre, ce qui est plus
  robuste à un changement de micro mais 3,8 fois plus coûteux.
- **Évaluation acoustique réelle à faire avec Kenny.** La capture micro est
  vérifiée (enregistrement, conversion, rognage), mais les chiffres ci-dessus
  viennent de fichiers synthétiques. Il faut refaire `--calibrer` sur ses propres
  enregistrements.
- **Transcription de la demande par Apple Speech, et non whisper.cpp.** Elle
  n'est locale que si la dictée française est installée.
- La requête envoyée à Google perd ses accents (« equipe »). « Lance la
  calculatrice » échoue à cause de l'article. Seules les applications de la
  liste blanche s'ouvrent.
- Pendant une action, l'audio capté est ignoré : on ne peut pas interrompre
  l'assistant.
- Interface : le micro depuis la fenêtre n'a pas encore été essayé à voix
  haute. L'affichage, le rejeu, la radiographie et les demandes écrites sont
  vérifiés (capture ci-dessus).

## Usage de l'IA

- **Claude (Anthropic)** a proposé l'architecture et écrit le squelette, le
  module de calcul (FFT réelle, MFCC, DTW, DTW en flux, VAD), les deux
  détecteurs, les tests, le benchmark, le pilote micro, l'interface ImGui avec
  sa radiographie, et la documentation. Chaque choix est justifié dans
  `docs/ARCHITECTURE.md`.
- **ChatGPT** a ajouté une première version du mode micro (Apple Speech), le
  lecteur WAV, les commandes sur les dossiers et une interface Qt. L'interface Qt
  a été retirée : elle n'avait jamais été compilée sur ce Mac.
- *(À compléter par Kenny : ce que tu as relu, modifié, compris, et comment tu
  as vérifié.)*
