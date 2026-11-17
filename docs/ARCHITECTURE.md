# Architecture et décisions

## Vue d'ensemble

Schémas : [architecture](architecture.svg) (les modules) et
[fonctionnement](fonctionnement.svg) (une demande, étape par étape, et les erreurs).

```
            ┌──────────────── chaîne audio (à faire) ────────────────┐
 micro ──►  AudioSource ──► WakeWordDetector ──► VAD ──► SpeechRecognizer
            (CoreAudio)     (MFCC + DTW maison)  (énergie) (whisper.cpp)
            └──────────────────────────────┬───────────────────────────┘
                                           │ texte (UTF-8)
            ┌──────────── cœur (fait, testé) ▼─────────────────────────┐
            │ normalize → parseIntent → planActions → CommandRunner    │
            │  (texte)     (règles)      (argv purs)   (posix_spawnp)  │
            └──────────────────────────────────────────────────────────┘
```

| Dossier | Rôle | État |
|---|---|---|
| `src/core/text.*` | Normalisation (minuscules, accents, ponctuation), encodage d'URL | fait |
| `src/core/intent.*` | Phrase → `Intent` (OpenApp, WebSearch, Unknown) | fait |
| `src/core/answers.*` | Réponses locales (« meilleure équipe » → F.C. Barcelone) | fait |
| `src/core/planner.*` | `Intent` → liste de `Command` (argv), fonction pure | fait |
| `src/core/assistant.*` | Orchestrateur : analyse, plan, exécution, rapport | fait |
| `src/system/command_runner.*` | Exécution réelle (`SpawnRunner`) ou simulée (`DryRunRunner`) | fait |
| `src/audio/interfaces.hpp` | Contrats `AudioSource`, `WakeWordDetector`, `SpeechRecognizer` | interfaces seules |
| `tests/` | Mini-framework maison + tests unitaires et bout en bout | 21 tests |

## Décisions (format : décision, pourquoi, alternatives écartées, conséquence)

### D1. Le cœur est en texte et testable sans micro
- **Pourquoi :** la partie « comprendre et exécuter » se teste alors en
  millisecondes, de façon déterministe. L'audio ne fait que produire une chaîne.
- **Écarté :** tout coder autour du micro dès le départ (tests impossibles en CI,
  démo non reproductible).
- **Conséquence :** `assistant --texte "…"` et le mode interactif marchent dès
  maintenant ; la démo a une solution de repli si le micro fait défaut.

### D2. Mot d'activation par MFCC + DTW, écrit à la main en C++
- **Pourquoi :** c'est le vrai problème « calcul & performance » du projet :
  FFT, banc de filtres Mel, DCT, programmation dynamique, le tout en temps réel
  sur un i5 bicœur de 2017. Fonctionne avec quelques enregistrements de Kenny,
  sans apprentissage ni téléchargement.
- **Écarté :** Porcupine (propriétaire, clé d'API) ; faire tourner Whisper en
  continu et chercher « Kenny » dans le texte (trop de CPU, latence).
- **Conséquence :** dépend de la voix et du micro ; il faudra mesurer faux
  positifs / faux négatifs et choisir un seuil. Limite connue à documenter.

### D3. Reconnaissance de la demande par whisper.cpp, local
- **Pourquoi :** bibliothèque C/C++, modèles multilingues bons en français,
  100 % hors ligne. Cohérent avec le langage attribué.
- **Écarté :** Apple Speech (Objective-C++, permissions difficiles pour un
  binaire en ligne de commande) ; API en ligne (pas local).
- **Conséquence :** téléchargements à valider (sources épinglées sur une
  version, modèle `base` ~150 Mo ou quantifié ~60 Mo, et cmake). Latence à
  mesurer : `tiny` contre `base`.

### D4. Analyse d'intention par règles, pas par IA
- **Pourquoi :** prévisible, explicable ligne par ligne, testable. Une liste
  blanche d'applications et d'actions borne ce que l'assistant peut faire.
- **Écarté :** un LLM local (lourd, imprévisible, difficile à défendre).
- **Conséquence :** formulations limitées (« lance la calculatrice » échoue à
  cause de l'article). Limite connue, extensible en ajoutant des règles.

### D5. Exécution sans shell : argv + `posix_spawnp`
- **Pourquoi :** la transcription est une entrée non fiable. Avec `system()`,
  une demande « cherche x; rm -rf ~ » deviendrait une commande. Ici la requête
  est encodée dans l'URL et reste un seul argument (test
  `plan_injection_reste_un_argument`).
- **Conséquence :** le planificateur est une fonction pure, l'exécuteur une
  interface : en test on injecte `DryRunRunner` ou un exécuteur qui échoue.

### D6. Erreurs : jamais silencieuses
- Demande non comprise → explication dite à voix haute (`say`) et rapport `✗`.
- Commande en échec → arrêt du plan (on n'enchaîne pas sur un état incertain),
  code de sortie non nul.

### D7. Outillage minimal : make, C++17, framework de test maison
- **make :** déjà présent, aucun téléchargement. Dépendances d'en-têtes
  automatiques (`-MMD -MP`). cmake viendra seulement pour whisper.cpp.
- **C++17 :** entièrement pris en charge par Apple clang 14 (`string_view`,
  `optional`, liaisons structurées). C++20 n'apporterait que `std::span` ici.
- **Tests maison (~40 lignes) :** zéro dépendance et explicable en défense ;
  doctest/Catch2 restent possibles plus tard.
- **`make asan` :** relance les tests sous AddressSanitizer et UBSan.

## Limites connues (à compléter)
- Les accents sont retirés de la requête envoyée à Google (« equipe »).
- Seules les applications de la liste blanche s'ouvrent.
- La chaîne audio n'existe pas encore : mode texte uniquement.
