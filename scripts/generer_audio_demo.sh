#!/bin/sh
# Génère un jeu d'audio reproductible avec les voix françaises de macOS
# (commande `say`, aucun téléchargement).
#
# La détection par gabarits apprend UNE voix (celle de Kenny en vrai). Ici,
# la voix « Thomas » joue le rôle de Kenny :
#   demo/modeles/            6 « Kenny » de référence (Thomas, débits et intonations variés)
#   demo/test/               même locuteur : positifs (autres débits, dans une phrase)
#                            et négatifs (mots proches, phrases sans « Kenny »)
#   demo/test-autres-voix/   « Kenny » dit par d'AUTRES voix : limite connue,
#                            le détecteur n'est pas censé les reconnaître.
set -eu
cd "$(dirname "$0")/.."
FMT="--file-format=WAVE --data-format=LEI16@16000"
VOIX="Thomas"
rm -rf demo/modeles demo/test demo/test-autres-voix
mkdir -p demo/modeles demo/test demo/test-autres-voix

modele() {  # $1 = fichier, $2 = débit (mots/min), $3 = texte
    say $FMT -o "demo/modeles/$1.wav" -v "$VOIX" -r "$2" "$3"
}
modele kenny_1 150 "Kenny ?"
modele kenny_2 175 "Kenny ?"
modele kenny_3 200 "Kenny ?"
modele kenny_4 225 "Kenny ?"
modele kenny_5 165 "Kenny !"
modele kenny_6 210 "Kenny."

essai() {  # $1 = dossier, $2 = fichier, $3 = voix, $4 = débit, $5 = texte
    say $FMT -o "demo/$1/$2.wav" -v "$3" -r "$4" "[[slnc 800]] $5 [[slnc 800]]"
}
# Même locuteur, débits absents des modèles.
essai test positif_lent        "$VOIX" 130 "Kenny ?"
essai test positif_rapide      "$VOIX" 250 "Kenny ?"
essai test positif_moyen       "$VOIX" 188 "Kenny ?"
essai test positif_exclamation "$VOIX" 140 "Kenny !"
essai test positif_apres_mot   "$VOIX" 180 "Bon. [[slnc 500]] Kenny ?"
essai test negatif_kevin       "$VOIX" 180 "Kevin ?"
essai test negatif_jenny       "$VOIX" 180 "Jenny ?"
essai test negatif_kenya       "$VOIX" 180 "Le Kenya"
essai test negatif_henri       "$VOIX" 180 "Henri ?"
essai test negatif_bonjour     "$VOIX" 180 "Bonjour tout le monde"
essai test negatif_chrome      "$VOIX" 180 "Ouvre Chrome et cherche la météo"
essai test negatif_merci       "$VOIX" 180 "Merci beaucoup"
essai test negatif_quenelle    "$VOIX" 180 "Une quenelle"
# Autres voix : pour mesurer la limite « un seul locuteur ».
essai test-autres-voix positif_amelie  "Amélie"                    180 "Kenny ?"
essai test-autres-voix positif_rocko   "Rocko (French (France))"   180 "Kenny ?"
essai test-autres-voix positif_jacques "Jacques"                   180 "Kenny ?"
essai test-autres-voix negatif_kevin   "Jacques"                   180 "Kevin ?"
essai test-autres-voix negatif_jenny   "Amélie"                    180 "Jenny ?"
echo "Audio de démo généré dans demo/ : $(ls demo/modeles | wc -l | tr -d ' ') modèles, $(ls demo/test | wc -l | tr -d ' ') essais, $(ls demo/test-autres-voix | wc -l | tr -d ' ') essais autres voix."
