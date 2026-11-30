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
| Mot d'activation « Kenny » | MFCC + DTW écrits en C++, seuils adaptatifs au bruit | `src/dsp/`, `src/audio/wake_word.*` |
| Fin de la demande | Détection d'activité vocale par énergie (Endpointer) | `src/dsp/vad.*` |
| Micro | AVAudioEngine, conversion en 16 kHz mono | `src/audio/mac_voice.mm` |
| Transcription de la demande | Apple Speech (local si la dictée française est installée) | `src/audio/mac_voice.mm` |
| Compréhension | Règles + liste blanche, sans IA | `src/core/intent.*` |
| Exécution | `posix_spawnp` sans shell, chemins absolus | `src/core/planner.*`, `src/system/` |
| Interface graphique | Dear ImGui en C++, affichage Metal | `src/gui/`, `third_party/imgui` |

Les choix sont expliqués dans [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Prérequis

macOS 13 ou plus récent, avec les outils en ligne de commande Xcode
(`xcode-select --install`), qui fournissent `clang++` (C++17) et `make`.
La seule dépendance tierce, Dear ImGui (licence MIT, environ 2,8 Mo), est
incluse dans `third_party/imgui` (version et empreinte dans `VERSION.txt`) :
rien à télécharger pour compiler.

## Compiler, tester, mesurer

```bash
make            # construit build/assistant (terminal) et build/assistant-gui (fenêtre)
make test       # 40 tests (FFT, MFCC, DTW, VAD, détecteur, WAV, intentions, exécution…)
make asan       # les mêmes tests sous AddressSanitizer + UBSan
make bench      # benchmarks chiffrés du module de calcul
make demo       # génère l'audio de démo (voix macOS), calibre et évalue le détecteur
```

## Utiliser

### Interface graphique

```bash
./build/assistant-gui --modeles modeles          # ou : make gui
./build/assistant-gui --modeles modeles --micro  # démarre l'écoute à l'ouverture
```

- **À gauche, le micro :** démarrer ou arrêter l'écoute, l'état en couleur
  (veille, écoute, transcription, exécution), le niveau sonore en direct avec
  le bruit de fond estimé, et la **distance DTW** comparée au seuil. On y voit
  littéralement « Kenny » passer sous la ligne orange.
- **À droite :** une demande écrite, la case **Simulation** (cochée par
  défaut : rien n'est exécuté), et le journal en couleurs (étapes, commandes,
  succès, erreurs).
- « Parler sans « Kenny » » permet de dicter une demande sans le mot
  d'activation, par exemple si la salle est trop bruyante.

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
| FFT 512 points | 13 µs, contre 6 347 µs pour la DFT naïve, soit environ 490 fois plus rapide |
| MFCC d'une trame (25 ms de son) | 16 µs, soit 0,16 % du budget temps réel de 10 ms |
| DTW 60×70 trames | 46 µs en matrice complète, 18,5 µs avec la bande ±15 (×2,5) |
| Détecteur complet, 10 s d'audio | 76 ms, soit 0,76 % d'un cœur (131 fois plus rapide que le temps réel) |

Précision avec `make demo`. La voix « Thomas » de macOS joue Kenny, avec
6 modèles :

| Jeu de test | Résultat |
|---|---|
| Même voix, autres débits, mots proches (Kevin, Jenny, Henri, Kenya…) | **13 sur 13** corrects, seuil 1,50 (positif le plus loin 1,35, négatif le plus proche 1,66) |
| Autres voix | 2 sur 5 : **limite connue**, voir plus bas |

## Limites connues

- **Une seule voix.** La comparaison de gabarits reconnaît la personne qui a
  enregistré les modèles, pas « Kenny » dit par n'importe qui. C'est mesuré dans
  `demo/test-autres-voix`. Un modèle appris sur de nombreux locuteurs (réseau de
  neurones) lèverait cette limite, au prix de données d'entraînement.
- **Marge étroite face aux mots proches.** Dans la démo, « Jenny » arrive à 1,66,
  contre un seuil de 1,50. On peut l'élargir avec plus de modèles et en
  recalibrant avec ses propres négatifs.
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
  haute. L'affichage et les demandes écrites sont vérifiés (capture ci-dessus).

## Usage de l'IA

- **Claude (Anthropic)** a proposé l'architecture et écrit le squelette, le
  module de calcul (FFT, MFCC, DTW, VAD), le détecteur, les tests, le benchmark,
  le pilote micro, l'interface ImGui et la documentation. Chaque choix est justifié dans
  `docs/ARCHITECTURE.md`.
- **ChatGPT** a ajouté une première version du mode micro (Apple Speech), le
  lecteur WAV, les commandes sur les dossiers et une interface Qt. L'interface Qt
  a été retirée : elle n'avait jamais été compilée sur ce Mac.
- *(À compléter par Kenny : ce que tu as relu, modifié, compris, et comment tu
  as vérifié.)*
