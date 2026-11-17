# Assistant vocal d'exécution local

Projet de Kenny pour **Improving · Édition 01** (Agents Secrets).

- **Langage attribué :** C++
- **Échéance :** mardi 1er décembre 2026, 23 h 59 (heure de Lubumbashi)
- **Idée :** on dit « Kenny ? », l'assistant écoute la demande et l'exécute sur l'ordinateur,
  par exemple ouvrir Chrome et lancer une recherche.

## Exigences du challenge

1. Un problème substantiel, pas un simple tutoriel.
2. Une démo reproductible, avec les erreurs gérées et les limites connues.
3. Des décisions d'architecture expliquées.
4. Un dépôt versionné, des tests et un README pour lancer le projet.
5. Une défense technique devant le collectif.
6. Comprendre et pouvoir défendre chaque partie du code.

## État actuel

La chaîne **texte → intention → action** fonctionne et est testée. La chaîne
audio (micro, mot d'activation, reconnaissance vocale) est en cours : voir
[docs/PLAN.md](docs/PLAN.md). Les choix sont expliqués dans
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

![Architecture](docs/architecture.svg)

![Fonctionnement d'une demande](docs/fonctionnement.svg)

## Prérequis

macOS avec les outils en ligne de commande Xcode (`xcode-select --install`) :
`clang++` (C++17) et `make`. Aucune autre dépendance pour l'instant.

## Compiler et tester

```bash
make            # construit build/assistant
make test       # compile et lance les tests
make asan       # tests sous AddressSanitizer + UBSan
```

## Utiliser

```bash
# Simulation : affiche les commandes sans rien lancer
./build/assistant --simulation --texte "Kenny ? Ouvre Chrome et cherche la meilleure équipe du monde"

# Pour de vrai : ouvre Chrome et répond à voix haute
./build/assistant --texte "Kenny ? Ouvre Chrome et cherche la meilleure équipe du monde"

# Mode interactif : une phrase par ligne, Ctrl-D pour quitter
./build/assistant
```

Demandes comprises aujourd'hui :
- « cherche / recherche / trouve *X* » (Chrome par défaut, Safari s'il est nommé) ;
- « ouvre / lance / démarre *application* » parmi : Chrome, Safari, Terminal,
  calculatrice, musique, notes, Finder, calendrier.

Code de sortie : `0` si la demande a été comprise et exécutée, `1` sinon.

## Usage de l'IA

Le squelette initial (structure, cœur texte, tests) a été produit avec l'aide
de Claude, puis relu et expliqué. Chaque choix est justifié dans
`docs/ARCHITECTURE.md`. *(Section à compléter par Kenny au fil du projet.)*
