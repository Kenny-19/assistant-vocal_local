# Plan et état au lundi 30 novembre 2026

Échéance : mardi 1er décembre 2026, 23 h 59 (heure de Lubumbashi).

## Fait

| Étape | État |
|---|---|
| Squelette : texte → intention → exécution sans shell | ✓ |
| Lecture et écriture WAV | ✓ |
| FFT, MFCC, DTW, VAD adaptative, avec tests | ✓ |
| Détecteur « Kenny » en flux, calibrage, évaluation | ✓ 13 sur 13 en mono-locuteur (démo) |
| Benchmarks (`make bench`) | ✓ 0,23 % d'un cœur (v2 en flux, ×3,8 sur la v1) |
| Micro (AVAudioEngine, 16 kHz), enregistrement des modèles | ✓ capture vérifiée |
| Boucle « Kenny ? » → bip → demande → action | ✓ code écrit ; à essayer à voix haute |
| Commandes sur les dossiers (Documents, créer, « ouvre-le ») | ✓ |
| whisper.cpp | ✗ remplacé par Apple Speech (voir ARCHITECTURE D3) |

## Reste à faire (mardi 1er décembre), par Kenny

1. **Matin :** activer la dictée française (Réglages › Clavier › Dictée), monter
   le son, puis :
   - enregistrer 6 modèles, 4 positifs et 4 négatifs ;
   - lancer `--calibrer` ;
   - noter les chiffres dans le README (section « Résultats mesurés »).
2. **Midi :** répéter la démo dans la salle de présentation, dans la fenêtre
   (`./build/assistant-gui --modeles modeles --micro`). En cas de bruit,
   réenregistrer les modèles sur place. Garder le **rejeu** comme démo de
   secours (`--rejouer essais/positif_01.wav`).
3. **Après-midi :** relire chaque fichier et compléter la section « Usage de
   l'IA ». Préparer les réponses aux questions probables (ci-dessous).
4. **Avant 23 h 59 :** `make clean && make test && make demo`, dernier commit,
   push.

## Questions probables en défense

- Pourquoi la FFT est-elle en O(N log N) ? Que fait la permutation bit-reversal ?
- Pourquoi l'échelle Mel ? Pourquoi écarter c0 ? Que corrige la CMN ?
- Écrire la récurrence du DTW. Que gagne la bande, et que risque-t-on avec une
  bande trop étroite ?
- DTW en flux : pourquoi O(T) par trame ? Comment connaît-on le début du mot
  sans retour arrière ? Pourquoi choisir le prédécesseur par coût **moyen** ?
- Pourquoi la FFT réelle n'est-elle « que » ×1,3 et pas ×2 ?
- Que montre la radiographie ? Lis un chemin d'alignement à voix haute.
- Comment le seuil est-il choisi ? Que se passe-t-il avec une autre voix ?
- Pourquoi `posix_spawnp` et pas `system()` ? Pourquoi des chemins absolus ?
- Pourquoi le thread audio ne fait-il aucun calcul ?
- Pourquoi Apple Speech et pas whisper.cpp ? Qu'est-ce qui reste local ?
