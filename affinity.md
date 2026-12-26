# Idées d'Affinity à intégrer

Demandé le 25 décembre 2026 : tout intégrer peu à peu, **sauf la retouche 360°**, écartée. Complète [`todo.md`](todo.md), qui
suit PhotoCraft.

## Règles communes

- PhotoCraft n'a pas d'équivalent connu : ici, Imagine s'en écarte exprès. Vérifier son dépôt avant chaque chantier.
- Un document qui ne se sert pas de ces fonctions garde le même rendu, le même fichier `.imagine` et le même PSD.
- Seul le fichier `.imagine` garde ces fonctions modifiables. Un PSD reçoit le résultat, et l'enregistrement le signale.
- Un document qui s'en sert exige une version d'Imagine qui les connaît, comme les calques de filtre.
- Chaque point a son essai, en 8, 16 et 32 bits quand il touche aux pixels, et sa ligne dans `docs/features.md` et
  `docs/features.fr.md`.

## Déjà là

- [x] Séparation de fréquences en un clic (0.41.0).
- [x] Filtres en calques avec masque, opacité et mode de fusion : 39 filtres, Calque › Nouveau calque de filtre.

## 1. Aperçu réel du pinceau

Le résultat du prochain clic se voit sous le pointeur, avant de cliquer.

- [x] Pinceau, Crayon et Gomme : pointe, couleur, opacité, mode de fusion, sélection et verrous compris.
- [x] Tampons de duplication et de motif, Correcteur, Densité, Éponge, Goutte d'eau, Netteté, Remplacement de couleur, Forme d'historique.
- [x] Sur un masque, une couche alpha et en mode Masque.
- [x] Réglage pour le couper (Préférences › Curseurs) ; rien dans l'historique ni dans le document ; pointeur aussi fluide sur 24 Mpx, une
  grande pointe attendant une pause.
- [x] Correcteur localisé (jusqu'à 600 px), Pinceau mélangeur, Forme d'historique artistique, Gomme d'arrière-plan, Pinceau de réglage, masque
  filtrant d'un objet dynamique, ligne avec Maj.
- [x] Suppression : écartée, son résultat n'existe qu'au relâchement.

## 2. Dispersion depuis un calque

La carte vient aujourd'hui d'un autre document, puis reste incorporée au filtre dynamique.

- [x] Choisir comme carte un calque ou un groupe du document, ou ce qui se trouve sous le calque.
- [x] Filtre dynamique : garder le lien avec ce calque et recalculer quand il change ; carte figée si le calque disparaît.
- [x] Dispersion en calque de filtre, avec le dessous ou un calque comme carte.
- [x] Suivre la source pendant le geste, pas seulement au relâchement : déplacement, peinture, Transformation manuelle, opacité.
- [x] De même pour le dégradé classique, la Pièce, Marionnette, Perspective, l'échelle basée sur le contenu et le glisser dans la pile.
- [ ] Encore au relâchement : Correcteur localisé, Supprimer, Pièce d'après le contenu. Marionnette et Perspective d'un calque de 9 Mpx, et le calque
  de filtre Dispersion sur 24 Mpx, se mettent à jour environ une fois par seconde.

## 3. Masques composés

Jusqu'à 64 masques de fusion par calque, et un masque vectoriel.

- [x] Plusieurs masques par calque : ajouter, soustraire, croiser, exclure ; chacun s'active, s'inverse et se réordonne.
- [x] Affichage et gestes dans le panneau Calques et le panneau Propriétés ; peinture et aperçu du pinceau sur le masque choisi.
- [x] Groupes, calques de réglage, de filtre et de remplissage ; enregistrement `.imagine` ; résultat fusionné en PSD.
- [x] Actions : le choix du masque, l'opération, l'inversion, l'ordre, le nom, l'œil et le chaînon. Densité et contour progressif : pas encore.
- [x] Importation Affinity : tous les masques de pixels d'un calque, jusqu'à 64.
- [x] Panneau Couches : une ligne par masque, qui le choisit et le vise ; `imagine-cli info` : `masks`, pour un calque à plusieurs masques,
  à masque inversé ou dynamique (série 279).

## 4. Masques dynamiques

Des masques recalculés quand l'image change, à combiner avec les précédents.

- [x] Trois sortes : luminosité avec une courbe, plage de teintes, bande de fréquences ; combinables avec les masques peints.
- [x] Source : ce calque (ou ce groupe) ou les calques en dessous ; dépendance circulaire refusée.
- [x] Recalcul de la seule zone changée, au relâchement ; aperçu en direct des réglages ; conversion en masque peint.
- [x] Fichier `.imagine` (version 5 si utilisé), PSD et TIFF avec les valeurs calculées et un avertissement.
- [x] Suivre la source pendant le trait, le déplacement, la transformation ou un curseur, comme la Dispersion.
- [x] Pipette de teinte et histogramme sous la courbe (série 279).
- [x] Bande de fréquences environ deux fois plus rapide sur un grand document (série 279).
- [x] Réglages d'un masque dynamique enregistrés dans les actions.

## 5. Plages de fusion par courbes

« Fusionner si » n'a que des curseurs, sans effet en CMJN et en Lab.

- [x] Une courbe pour ce calque et une pour le dessous, par couche et pour l'ensemble.
- [x] Effet réel en CMJN et en Lab pour ces courbes ; les curseurs gardent les règles de Photoshop.
- [x] PSD : curseurs les plus proches quand la courbe s'y ramène, sinon un masque, avec un avertissement.

Fait, série 268 (`src/core/blendcurves.h` pour les règles, fichier `.imagine` version 6). Reste : comparer avec Affinity et ouvrir les PSD dans Photoshop.

## 6. Calques liés par propriété

Les calques liés se déplacent ensemble, sans rien partager d'autre.

- [x] Choisir ce qui reste synchronisé : pixels, transformation, opacité, mode, réglages, filtres, style, masques (série 269).
- [x] Voir les liens dans le panneau Calques ; délier une propriété ou tout le calque.
- [x] Une étape d'historique pour l'ensemble ; copie vers un autre document.
- [x] Montrer sur les autres calques un trait, une transformation ou un curseur en cours, pas seulement au relâchement.
- [x] Partager le masque filtrant (fichier `.imagine` version 11) et les filtres réglés à une place du document, entre objets de même échelle et rotation.
- [x] Montrer sur les autres objets le masque filtrant pendant qu'on le peint (série 285).

## 7. Plus de filtres en calques

- [x] Neuf filtres de plus, série 270 : Cristallisation, Facettes, Fragmentation, Mezzo-tinto, Diffusion, Courbes de niveau, Soufflerie, TSL/TSI
  et Couleurs NTSC. Recalcul de 24 Mpx : 0,1 à 0,9 s, sauf une très grande cellule de Cristallisation (11 s à 300 pixels).
  Un document qui s'en sert s'écrit en version 8.
- [ ] Dépendent du cadre entier ou de toute l'image : déformations, Flou radial, Moyenne, Galerie de flou, Rendu.
- [x] Sept filtres de plus, série 281 : Flou optimisé, Personnalisé, Demi-teintes couleur, Pointillisme, Réduction du bruit, Peinture à l'huile et Flou de
  l'objectif. Recalcul de 24 Mpx : 0,2 à 4,8 s selon le filtre et le rayon. Un document qui s'en sert s'écrit en version 10.
- [x] Flou de l'objectif : carte de profondeur prise dans une couche alpha ou un masque du document, suivie à chaque étape (série 285, fichier
  `.imagine` version 12).
- [ ] Montrer cette carte pendant le trait qui la peint, et non au relâchement ; tourner avec l'image une carte dont la source a disparu.

## 8. Historique dans le fichier

En dernier : il peut beaucoup alourdir les documents.

- [x] Enregistrer l'historique avec le document, au choix et désactivé au départ, avec une limite de taille (500 Mo) ; tuiles
      partagées écrites une fois (série 271).
- [x] Reprendre Annuler, les instantanés et la source après réouverture ; un historique abîmé ou trop grand n'empêche jamais
      d'ouvrir le document. Avertissement à l'activation, purge du fichier, rien dans les autres formats (série 271).
- [x] Branches : garder la suite, passer de l'une à l'autre, renommer, supprimer (série 271).
- [x] Relire un très gros historique vers le disque de travail quand la mémoire ne suffit pas ; il n'est laissé de côté que si le disque
      refuse aussi (série 285).
