# Architecture et décisions

Schémas : [architecture](architecture.svg) (les modules) et
[fonctionnement](fonctionnement.svg) (une demande, étape par étape, et les erreurs).

## Vue d'ensemble

```
 micro ─► Microphone ─► DtwWakeWordDetector ─► bip ─► Endpointer ─► Apple Speech
          (AVAudioEngine,  (MFCC + DTW,                (fin de phrase)  (transcription)
           16 kHz mono)     seuil adaptatif)                                  │ texte
                                                                              ▼
          normalize → parseIntent → planActions → CommandRunner (posix_spawnp)
```

| Dossier | Rôle | Langage |
|---|---|---|
| `src/dsp/fft.*` | FFT radix 2 itérative, tables précalculées | C++ |
| `src/dsp/mfcc.*` | MFCC : pré-accentuation, Hamming, Mel, log, DCT ; `FeatureMatrix` à plat | C++ |
| `src/dsp/dtw.*` | DTW, mémoire O(m), bande de Sakoe-Chiba | C++ |
| `src/dsp/vad.*` | Niveau en dB, bruit de fond adaptatif, rognage, `Endpointer` | C++ |
| `src/audio/wake_word.*` | Détecteur en flux, gabarits, seuil, validation croisée | C++ |
| `src/audio/wake_tools.*` | Détecter / évaluer / calibrer sur des WAV | C++ |
| `src/audio/wav_file_source.*` | Lecture et écriture WAV PCM 16 bits | C++ |
| `src/audio/voice_gate.hpp` | Repli sans modèles : le premier mot transcrit doit être « Kenny » | C++ |
| `src/audio/mac_voice.mm` | Micro, autorisations, Apple Speech | Objective-C++ (seule partie liée au système) |
| `src/core/*` | Texte → intention → plan ; contexte des dossiers | C++ |
| `src/system/*` | Exécution réelle ou simulée | C++ |
| `src/gui/controller.*` | État de l'interface, exécution en arrière-plan | C++ |
| `src/gui/ui.*` | Dessin de la fenêtre (Dear ImGui) | C++ |
| `src/gui/app_macos.mm` | Fenêtre et Metal (amorçage, ~100 lignes) | Objective-C++ |
| `tests/`, `bench/` | 40 tests (framework maison), benchmarks | C++ |

## Décisions (format : décision, pourquoi, alternatives écartées, conséquence)

### D1. Le cœur est en texte et testable sans micro
- **Pourquoi :** comprendre et exécuter se teste en millisecondes, de façon
  déterministe. L'audio ne fait que produire une chaîne de caractères.
- **Conséquence :** `--texte`, le mode interactif et `--simulation` donnent une
  démo reproductible, et une solution de repli si le micro fait défaut.

### D2. « Kenny » détecté par MFCC + DTW, écrit à la main
- **Pourquoi :** c'est le problème « calcul & performance » du projet. Il faut
  écrire une FFT, un banc de filtres Mel, une DCT et une programmation dynamique,
  le tout en temps réel. Quelques enregistrements suffisent, sans apprentissage
  ni téléchargement.
- **Optimisations mesurées (`make bench`) :**
  - FFT au lieu d'une DFT naïve : environ 490 fois plus rapide ;
  - tables précalculées (fenêtre, filtres, DCT, permutation) ;
  - MFCC incrémentaux : chaque trame n'est calculée qu'une fois ;
  - DTW en mémoire O(m) avec bande ±25 % (×2,5) ;
  - aucune évaluation pendant le silence.

  Résultat : 0,76 % d'un cœur.
- **Écarté :** Porcupine (propriétaire, clé d'API) ; transcrire en continu et
  chercher « Kenny » dans le texte (coûteux en CPU, latence, et dépendant du
  réseau sans la dictée locale).
- **Conséquence :** le détecteur reconnaît **une voix** (limite mesurée, voir le
  README). Le seuil se calibre sur des données (`--calibrer`) : il est placé au
  milieu de la marge entre le positif le plus loin et le négatif le plus proche.

### D3. Transcription de la demande : Apple Speech plutôt que whisper.cpp
- **Pourquoi (révisé le 30 novembre) :** whisper.cpp demandait cmake, ses
  sources et un modèle de 60 à 150 Mo à télécharger, puis à intégrer en un jour.
  Apple Speech est déjà sur le Mac et reconnaît bien le français.
- **Conséquence :** la transcription n'est locale que si la dictée française est
  installée. Sinon, elle passe par les serveurs d'Apple : l'assistant le dit à
  l'écran, et `--local-uniquement` permet de le refuser. « Kenny » est détecté
  localement dans tous les cas.

### D4. Compréhension par règles, pas par IA
- **Pourquoi :** c'est prévisible, explicable ligne par ligne et testable. La
  liste blanche d'applications et d'actions borne ce que l'assistant peut faire.
- **Conséquence :** les formulations comprises sont limitées. Ajouter une
  demande revient à ajouter une règle et son test.

### D5. Exécution sans shell : argv, `posix_spawnp`, chemins absolus
- **Pourquoi :** la transcription est une entrée non fiable. Avec `system()`,
  « cherche x; rm -rf ~ » deviendrait une commande. Ici, la requête est encodée
  dans l'URL et reste un seul argument (test `plan_injection_reste_un_argument`).
  Les chemins absolus (`/usr/bin/open`, `/usr/bin/say`, `/bin/mkdir`) évitent
  qu'un programme du même nom placé dans le PATH soit lancé à la place.
- **Conséquence :** le planificateur est une fonction pure et l'exécuteur une
  interface. En test, on injecte `DryRunRunner` ou un exécuteur qui échoue.

### D6. Erreurs : jamais silencieuses
- Demande non comprise : l'explication est dite à voix haute, rapport `✗`.
- Commande en échec : arrêt du plan, code de sortie non nul.
- Silence après « Kenny » : retour en veille (`Endpointer` : délai de 5 s).
- Pas de micro, accès refusé, dictée absente : message qui dit quoi régler
  (code 3).
- WAV invalide, dossier absent, argument manquant : `Erreur : …` (code 2),
  jamais de plantage.

### D7. Seuils adaptatifs au bruit de fond
- **Constat :** avec des seuils fixes (« parole » au-dessus de -42 dBFS), les
  enregistrements faits dans une pièce bruyante (-55 à -30 dB) étaient faux :
  durées de 0,2 à 4 s pour un mot de 0,6 s.
- **Décision :** `NoiseFloor` estime le bruit de fond. L'estimation descend vite
  quand le niveau baisse et monte lentement (environ 2 s) quand il augmente.
  Est considéré comme parole ce qui dépasse ce bruit d'une marge (10 dB pour la
  fin de phrase, 8 dB pour le détecteur), avec un plancher absolu.
- **Test :** `vad_bruit_de_fond_fort_nest_pas_de_la_parole`.

### D8. Le thread audio ne calcule pas
- Le rappel du micro (thread temps réel) ne fait que convertir en 16 kHz et
  copier, sous verrou. Le calcul (MFCC, DTW) se fait sur le thread principal,
  qui vide ce tampon toutes les 20 ms. Un calcul lent ne peut donc jamais faire
  perdre d'audio.

### D9. Outillage minimal ; interface Qt retirée
- **make, C++17, tests maison :** tout est déjà sur le Mac, rien à télécharger.
  `make asan` passe les tests sous AddressSanitizer et UBSan.
- **Interface Qt (ajoutée par ChatGPT) retirée :** Qt n'est pas installé, elle
  n'avait jamais été compilée. Rien de non vérifié dans la démo.

### D10. Interface graphique : Dear ImGui
- **Pourquoi :** toute l'interface s'écrit en C++. ImGui est léger (environ
  2,8 Mo, licence MIT), avec un backend Metal natif. Il fonctionne en mode
  « immédiat » : à chaque image, la fenêtre est redécrite à partir de l'état du
  contrôleur. Il n'y a donc ni widgets à synchroniser ni rappels.
- **Écarté :**
  - Qt : plusieurs Go à installer, pas présent sur le Mac ;
  - Cocoa : fenêtres écrites en Objective-C++, pas en C++ ;
  - une page web : l'interface serait en HTML.
- **Conséquences :**
  - Une seule source téléchargée (validée par Kenny) : v1.91.5, incluse dans le
    dépôt sans modification, empreinte SHA-256 notée dans `VERSION.txt`.
  - La session vocale est devenue une **machine à états non bloquante**
    (`VoiceSession::poll()`), partagée par le terminal et la fenêtre. Les
    autorisations et la transcription arrivent par rappels, et rien n'attend.
  - Les actions (`open`, `say`, `mkdir`) tournent dans un thread de travail
    (`std::async`), pour que la fenêtre ne gèle jamais. Une seule tâche à la
    fois : l'Assistant n'est jamais utilisé par deux threads.
  - L'amorçage macOS (fenêtre, Metal) tient en environ 100 lignes
    d'Objective-C++. Le contrôleur et le dessin sont en C++.

### D11. Évaluation reproductible
- `make demo` génère l'audio de test avec les voix de macOS (`say`), donc sans
  téléchargement et avec un résultat identique à chaque fois. Les fichiers
  `positif_*` doivent déclencher et les `negatif_*` non. Les négatifs sont des
  mots proches (Kevin, Jenny, Henri, Kenya…).
- Les chiffres sont honnêtes : le jeu « autres voix » échoue, et c'est affiché.
