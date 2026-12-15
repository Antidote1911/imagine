# <img src="resources/app/imagine-48.png" width="40" height="40" alt="Icône d'Imagine" align="top"> Imagine

[![Release](https://img.shields.io/github/v/release/Antidote1911/imagine?label=release)](https://github.com/Antidote1911/imagine/releases/latest)
[![Build](https://img.shields.io/github/actions/workflow/status/Antidote1911/imagine/release.yml?label=build)](https://github.com/Antidote1911/imagine/actions/workflows/release.yml)
[![Downloads](https://img.shields.io/github/downloads/Antidote1911/imagine/total)](https://github.com/Antidote1911/imagine/releases)
[![Licence](https://img.shields.io/badge/licence-MIT%20%2F%20Apache--2.0-blue)](#licences)
![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)
![Qt 6](https://img.shields.io/badge/Qt-6-41CD52?logo=qt)
![Plateformes](https://img.shields.io/badge/plateformes-Linux%20%7C%20Windows-lightgrey)

[English version](README.md)

Éditeur d'images à calques, en C++ 20 et Qt 6. Les panneaux sont ancrables et détachables
(Qt Advanced Docking System). L'objectif est d'aligner les fonctions de PhotoCraft, avec une interface
réactive ; l'avancement est suivi dans [todo.md](todo.md).

La ressemblance avec Photoshop est une priorité : les panneaux, les options et les outils sont organisés
comme dans Photoshop. L'interface existe en français et en anglais, avec le vocabulaire de la version
correspondante de Photoshop.

![Imagine avec une image ouverte](docs/screenshot-fr.png)

## Téléchargement

Les versions prêtes à l'emploi sont sur la page [Releases](https://github.com/Antidote1911/imagine/releases) :

- **Linux** : `Imagine-<version>-linux-x86_64.AppImage` — le rendre exécutable (`chmod +x`) puis le lancer.
- **Windows** : `Imagine-<version>-windows-x64-setup.exe` — l'installateur (pour l'utilisateur, sans droits
  d'administrateur ; raccourcis dans le menu Démarrer et sur le bureau, désinstallation depuis Applications installées),
  ou `Imagine-<version>-windows-x64.zip` — le décompresser où l'on veut et lancer `imagine.exe`. Sous Windows,
  Imagine cherche une nouvelle version sur GitHub une fois par jour (Aide › Rechercher les mises à jour…) :
  « Installer » la télécharge, vérifie son empreinte SHA-256, l'installe et redémarre Imagine.

Au premier lancement, la langue suit celle du système (le français si le système est en français, sinon
l'anglais) ; elle se change dans Edition › Préférences › Interface › Langue de l'interface (au prochain
lancement).

## État (version 0.8)

- Interface disposée comme Photoshop : barre d'options, barre d'outils (les 71 outils de Photoshop, tous faits), menus complets
  en français (commandes non faites grisées), panneaux de l'espace de travail « Les indispensables » avec la
  colonne des panneaux réduits en icônes (une icône ou un onglet tiré hors de la colonne devient un panneau
  ordinaire) ; aspect de PhotoCraft : barre de titre d'Imagine portant les menus,
  champs plats, ombre portée sous l'image
- Documents en onglets, calques avec opacité, visibilité et les 27 modes de fusion de Photoshop ; chaque calque a sa position
  et garde ce qui sort du document (outil Déplacement)
- Calque « Arrière-plan » verrouillé comme dans Photoshop (opaque, toujours en bas ; il devient un calque par
  un clic sur son cadenas ou un double-clic)
- Groupes de calques (passe-transmission ou isolés, avec masque), ouverts ou fermés dans le panneau Calques ;
  verrous (pixels transparents, pixels de l'image, position, tout) ; plusieurs calques sélectionnés à la fois
  (Ctrl + clic, Maj + clic) pour les associer, les fusionner, les supprimer ou les déplacer
- Sélections : rectangle, ellipse, rangée, colonne, lasso, lasso polygonal, baguette magique ; ajouter,
  soustraire, intersection ; contour progressif ; tout sélectionner, désélectionner, resélectionner, intervertir ;
  Sélection › Modifier (cadre, lisser, dilater, contracter, contour progressif), étendre, généraliser ; le
  pinceau et la gomme respectent la sélection
- Crayon (bord net, effacement automatique) ; gomme en mode pinceau, crayon ou pavé
- Aérographe (accumulation pointeur immobile)
- Symétrie de peinture (verticale, horizontale, double axe, diagonale, radiale, mandala)
- Lissage du trait (pourcentage, Mode Corde tendue, Rattrapage du trait, Rattrapage à la fin du trait, Ajuster pour le zoom)
- Panneau Formes avec les formes prédéfinies générales ; Edition › Définir une forme prédéfinie fait une pointe de la sélection
- Panneau Paramètres de forme (F5) : angle, arrondi et retournements de la pointe, Dynamique de forme, Diffusion, Dynamique de la couleur et Transfert, avec un aperçu du trait
- Outils de retouche (règles de PhotoCraft, mesurées sur Photoshop) : Goutte d'eau, Netteté (Protéger les
  détails), Doigt (peinture au doigt), Densité − et + (plage, exposition, Protéger les tons), Eponge
  (désaturer ou saturer, Vibrance), Remplacement de couleur et Gomme d'arrière-plan (échantillonnage, limites, tolérance) ; Alt
  échange Densité − et +, Goutte d'eau et Netteté
- Gomme magique (tolérance, pixels contigus, tous les calques, opacité ; l'arrière-plan devient « Calque 0 »)
- Tampon de duplication (Alt + clic pose la source ; Aligné ; échantillon : calque actif, calque actif et
  inférieurs, tous les calques) et panneau Source de duplication : cinq sources, même dans un autre document,
  décalage, échelle, angle, symétries et incrustation de la source
- Forme d'historique et « Effacer de l'historique » de la gomme, depuis le document tel qu'il a été ouvert
- Correcteur : Alt + clic pose la source (commune avec le Tampon de duplication) ; la texture dupliquée prend
  la couleur et l'éclairage autour du trait (fusion de Poisson, reprise de PhotoCraft) ; mode Remplacer,
  Aligné, Echantillon
- Contenu pris en compte (correspondance de pièces à plusieurs échelles, sur le modèle de PhotoCraft) :
  Edition › Remplir › Contenu pris en compte, Correcteur localisé (son type par défaut) et outil Pièce
- Déplacement basé sur le contenu : glisser une sélection ; sa place d'origine est remplie d'après son
  entourage (Déplacer) ou gardée (Etendre)
- Pinceau mélangeur (`B`) : une peinture humide qui ramasse et mêle les couleurs du calque
- Plan de travail (`V`) : tracer des plans de travail (ou les poser d'un clic, aux tailles prédéfinies) qui
  découpent leurs calques et peignent leur fond ; le canevas s'agrandit pour les contenir ; glisser un plan le déplace
  avec son contenu ; Calque › Nouveau › Plan de travail…, d'après un groupe ou d'après des calques
- Outil Image (`K`) : tracer un cadre (rectangle, ellipse, triangle, polygone, forme personnalisée, avec contour) ;
  tracé sur un calque, il en fait son image découpée par la forme ; glisser dans un cadre déplace son image ;
  Calque › Nouveau › Cadre d'après des calques… et Convertir en cadre
- Pinceau de réglage (`B`) : peindre un réglage (Niveaux, Courbes, Exposition…) là où on le veut ; le trait crée
  le calque de réglage et peint son masque (Ajouter, Soustraire), « Choisir un objet » le pose sur un objet d'un clic,
  Incrustation montre les zones peintes
- Pinceau de sélection (`L`) : un trait de forme peint la sélection (Alt soustrait)
- Forme d'historique artistique (`Y`) : des touches orientées peignent l'état d'historique source, en huit styles
- Lasso magnétique (`L`) : le contour se colle aux bords de l'image en suivant le pointeur
- Outil Annotation (`I`) et panneau Annotations : notes avec auteur et couleur, gardées dans le document
- Outil Comptage (`I`) : repères numérotés par groupes, gardés dans le document et l'historique
- Outil Sélection rapide (`W`) : la sélection s'étend jusqu'aux bords de l'image depuis un trait de forme
- Motifs : panneau Motifs, Edition › Utiliser comme motif, Remplir et Pot de peinture avec un motif, outil
  Tampon de motif (`S`), source « Motif » du Correcteur, calque de remplissage Motif
- Panneau Dégradés et sélecteur de dégradé : dégradés prédéfinis en groupes, arrêts de couleur et d'opacité
- Panneau Réglages : un clic ajoute un calque de réglage
- Panneau Histogramme : couches, source, statistiques, niveau sous le pointeur
- Panneau Navigation : vignette et cadre de la vue, champ et curseur du zoom
- Panneau Propriétés : document (taille et orientation de la zone de travail, règles, grilles, repères), calque
  (Transformer L/H/X/Y, Aligner et répartir, Actions rapides), masque de fusion et masque vectoriel (Densité, Contour progressif, Affiner, boutons du masque)
- Affichage du masque de fusion : Alt + clic sur sa vignette le montre seul, `\` en surimpression rouge ; « Options du
  masque de fusion… » règle la couleur et l'opacité de la surimpression
- Panneau Informations (F8) : couleur sous le pointeur, position, taille de la sélection et du document ; outil
  Échantillonnage de couleur (dix points au plus, gardés avec le document) ; chaque lecture et chaque point a son
  mode (couleurs réelles, niveaux de gris, RVB, Web, TSL, CMJN, Lab, total d'encre, opacité)
- Supprimer : peindre sur un objet (ou l'entourer) le remplace par son entourage
- Correcteur localisé : le trait est rempli d'après son entourage (contenu pris en compte, création de texture
  ou correspondance de l'approximation) et fondu dans l'image
- Pièce : sélection au lasso, puis glisser la sélection pour la réparer avec un autre endroit (Source) ou
  la dupliquer là (Destination), fondue dans l'image
- Œil rouge : un clic sur une pupille rouge, ou un rectangle tracé autour de l'œil (taille de la pupille, quantité d'obscurcissement)
- Règle : ligne de mesure et rapporteur (Alt), gardés avec le document, valeurs dans la barre d'options (en pixels ou dans les unités de
  l'échelle de mesure), « Redresser le calque » (Alt : sans recadrer)
- Image › Analyse (règles de PhotoCraft) : Définir l'échelle de mesure, Sélectionner des points de données,
  Enregistrer les mesures (sélection : surface, périmètre, circularité, valeurs de gris par élément 8-connexe ;
  règle : longueur et angle ; comptage), panneau Journal des mesures avec export CSV, Placer le marqueur d'échelle
- Image › Réglages avec aperçu en direct : Luminosité/Contraste, Niveaux, Courbes, Exposition, Vibrance, Teinte/Saturation,
  Balance des couleurs, Noir et blanc, Filtre photo, Mélangeur de couches, Courbe de transfert de dégradé,
  Correction sélective, Tons foncés/Tons clairs, Correspondance de couleurs (.cube), Virage HDR,
  Correspondance de la couleur, Remplacement de couleur, Négatif, Isohélie,
  Seuil, Désaturation, Egaliser (formules mesurées sur Photoshop, reprises de PhotoCraft) ; pipettes de point noir, gris et
  blanc de Niveaux et Courbes, qui prélèvent sur l'image, depuis la boîte comme depuis le panneau Propriétés ;
  Auto et Options de correction automatique des couleurs (algorithme, tons moyens neutres, couleurs cibles et
  écrêtage) ; Auto de Noir et blanc ; Remplacement de couleur avec ajout et soustraction d'échantillons et
  couleurs localisées ; Courbes au crayon (dessin, Maj pour un segment droit, Lisser, retour aux points) ;
  Tab et Maj + Tab masquent les panneaux ; contour des calques de forme (couleur, épaisseur, trait plein, tirets ou points, intérieur, centre ou
  extérieur, extrémités et angles) ; éditeur de dégradé (paramètres prédéfinis, lissage, arrêts de couleur et d'opacité,
  milieux) et méthodes Perceptive, Linéaire, Classique et Lisse, pour l'outil Dégradé, la Courbe de transfert de
  dégradé, les calques de remplissage Dégradé et l'incrustation de dégradé
- Menu Filtre avec aperçu en direct (règles de PhotoCraft) : Moyenne, Flou, Plus flou, flous par moyenne,
  gaussien, directionnel, radial, de surface, optimisé, de forme et de l'objectif ; Galerie d'effets de flou (profondeur de
  champ, diaphragme, inclinaison-décalage, tracé, rotation) ; Ajout de bruit, Flou intérieur, Antipoussière,
  Médiane, Réduction du bruit ; Renforcement, Plus net, Contours plus nets, Accentuation, Netteté optimisée ; Tourbillon,
  Contraction, Sphérisation, Ondulation, Onde, Coordonnées polaires, Dispersion, Cisaillement, Zigzag ; Facettes,
  Fragmentation, Mosaïque, Demi-teintes couleur, Cristallisation, Mezzo-tinto, Pointillisme ; Nuages, Nuages
  par différence, Fibres, Halo, Eclairage ; Diffusion, Estampage, Tracé des contours, Solarisation, Carrelage, Courbes de niveau,
  Soufflerie, Peinture à l'huile, Extrusion ; Passe-haut, Minimum, Maximum, Translation, Personnalisé, TSL/TSI ; Désentrelacement, Couleurs
  NTSC ; Dernier filtre (Ctrl+Alt+F)
- Galerie de filtres : les 47 filtres de la galerie de Photoshop (Artistiques, Contours, Distorsion, Esquisse,
  Esthétiques, Textures) empilés en calques d'effet (œil, nouveau, supprimer, glisser pour changer l'ordre), avec
  vignettes et aperçu zoomable ; aussi en filtre dynamique
- Calques de réglage : les 16 de Photoshop (Calque › Nouveau calque de réglage et bouton du panneau Calques),
  avec masque, opacité et mode de fusion ; réglés en direct dans le panneau Propriétés (écrêter au calque, état
  précédent maintenu, valeurs par défaut, visibilité, supprimer) ; enregistrés dans `.imagine`
- Calques de remplissage : Couleur unie et Dégradé (cinq styles, angle, échelle, aligner sur le calque) ;
  Calque › Pixellisation
- Masques d'écrêtage (Ctrl+Alt+G, Alt + clic sur la ligne entre deux calques, « Utiliser le calque précédent pour créer un masque d'écrêtage » ; un calque de réglage peut servir de base) ; opacité de fond
- Fusion avancée : couches, masquage (aucun, faible, fort), fusion conditionnelle avec curseurs scindés, et les cinq options de groupe (effets intérieurs, calques écrêtés, forme définie par la transparence, masques qui masquent les effets)
- Modes de peinture comme dans Photoshop : tous les modes de fusion pour le pinceau, le pot de peinture, le
  dégradé et Remplir, avec « Derrière » et « Effacer »
- Couper, copier, coller (presse-papiers du système), coller en place, coller dedans et dehors, effacer ; remplir, pot de peinture, dégradé
- Masques de fusion : tout faire apparaître ou masquer, d'après la sélection ou la transparence, appliquer,
  supprimer, activer, lier ; ils se peignent au pinceau, à la gomme, au pot de peinture, au dégradé et par Remplir
- Transformation manuelle (échelle, rotation, inclinaison, déplacement) d'un calque ou de la sélection, avec
  répétition ; rotation paramétrée de l'image
- Tracés : Plume, Plume libre et Plume de courbure (`P`), ajout, suppression et conversion de point d'ancrage, sélection de tracé et sélection directe (`A`) ; panneau Tracés (tracé de travail, tracés enregistrés, fond, contour, sélection avec Ctrl + Entrée, tracé de travail d'après la sélection) ; les tracés suivent le recadrage, la taille de l'image et les rotations
- Styles de calque : ombre portée, ombre interne, lueurs externe et interne, biseautage et estampage, satin, incrustations couleur, en dégradé et de motif, contour ; boîte Style de calque avec aperçu en direct, éclairage global, copier/coller/effacer le style, mise à l'échelle des effets, masquer tous les effets, pixelliser le style, créer des calques d'après les effets ; « fx » et liste des effets dans le panneau Calques ; panneau Styles (styles prédéfinis, Nouveau style)
- Panneau Couches : RVB, Rouge, Vert, Bleu et couches alpha (`Ctrl+2` à `Ctrl+9`), une couche seule ou en surimpression colorée, peinture dans une couche, Mémoriser et Récupérer la sélection, Options de couche
- Outils de sélection : glisser à l'intérieur de la sélection ou les flèches déplacent son contour ; la barre d'espace pendant le tracé déplace la forme ; Alt au relâchement du lasso passe aux segments droits
- Calque › Masquer les calques, Lier les calques (les calques liés se déplacent ensemble), Sélectionner les calques liés
- Edition › Purger (Annuler, Presse-papiers, Historiques, Tout)
- Edition › Transformation › Torsion et Perspective (Ctrl sur un coin pour le tirer librement)
- Fichier › Scripts › Processeur d'images (JPEG dans un sous-dossier « JPEG », ajustement facultatif, copyright)
- Fichier › Scripts › Chargement des fichiers dans une pile (un calque par fichier, le premier en haut)
- Fichier › Assemblage (un dossier avec le document et son dossier Links)
- Edition › Rechercher (Ctrl+F : commandes de menu et outils, accents et casse ignorés)
- Edition › Rechercher et remplacer du texte (tous les calques ou ceux choisis, vers l'avant ou l'arrière, casse, mot entier, accents)
- Sélecteur de couleurs de Photoshop (carré et bande pour T, S, L, L, a, b, R, V, B ; champs TSL, Lab, RVB, CMJN et hexadécimal ; Couleurs Web uniquement)
- Panneaux Styles de caractères et Styles de paragraphes : créer, appliquer, remplacements (« + »), effacer le
  remplacement, redéfinir, options, supprimer ; les styles sont gardés dans le document
- Texte › Remplacer et résoudre les polices manquantes, enregistrer et charger les styles de texte par défaut
- Texte › Déformer le texte : les quinze styles, horizontal ou vertical, inflexion et distorsions, avec aperçu
- Texte › OpenType : ligatures, variantes, lettres ornées, ordinaux, fractions, chiffres, jeux stylistiques
- Affichage › Afficher › Repères commentés pendant le déplacement d'un calque
- Affichage › Format des pixels : préréglages de Photoshop et facteur personnalisé, avec correction
- Panneau Glyphes : les caractères de la police par catégorie, glyphes récents, double-clic pour insérer
- Panneau Paragraphe : les sept alignements (justifications comprises), retraits, espace avant et après
- Panneau Caractère : interlignage, approche, crénage, échelles, décalage de la ligne de base, faux gras et italique, capitales, exposant, indice, souligné, barré
- Texte › Taille de l'aperçu de la police : un exemple de chaque police dans la liste des polices
- Filtre du panneau Calques (type, nom, effet, mode, attribut, couleur, sélectionné) ; Sélection › Rechercher les calques, Isoler les calques
- Fenêtre › Disposition : documents en mosaïque (2 à 6 vignettes, tout en mosaïque), en cascade ou flottants
- Edition › Menus : commandes de menu masquées ou colorées
- Edition › Barre d'outils : groupes réordonnés, outils mis de côté dans les outils supplémentaires (bouton « … »)
- Fichier › Exportation › Tables de correspondance des couleurs (.CUBE, d'après les calques de réglage)
- Fichier › Exportation › Tracés vers Illustrator (.ai)
- Fichier › Scripts › Statistiques (médiane, moyenne, maximum… d'une pile d'images)
- Fichier › Automatisation › Planche contact II (dossier, fichiers ou documents ouverts ; légendes en calques de texte ; aplatissement au choix)
- Fichier › Ouvrir sous (le format choisi dans la boîte, quelle que soit l'extension) et Fichier › Automatisation › Adapter l'image
- Fenêtre › Disposition : faire correspondre le zoom, la position, la rotation ou tout entre les documents ouverts
- Affichage › Symétrie axe horizontal : la vue d'un document en miroir, sans changer ses pixels
- Espaces de travail : Les indispensables, Photographie, Peinture, Pixel art, Graphisme et Web, Animation ; chacun garde ses modifications jusqu'à Réinitialiser ; nouveau, supprimer, verrouiller
- Barre d'état : champ de zoom modifiable et menu des informations du document (tailles, dimensions, outil actif, nombre de calques…)
- Menus du clic droit : panneau Calques (calque, groupe, plusieurs calques, vignette, masque, masque vectoriel, effets), image (selon l'outil), onglet du document
- Double-clic sur la vignette d'un calque de texte, ou sur un texte avec l'outil Déplacement, pour le modifier ; barres de défilement du document
- Calque › Copier CSS (classe, fond, opacité, position, taille et z-index comme les écrit Photoshop)
- Fichier › Exportation › Préférences d'exportation (format, qualité, emplacement dans un dossier `nom-assets`, métadonnées de l'exportation rapide)
- Fichier › Informations (Élémentaire : titre, auteur, description, mots-clés, copyright ; gardées en XMP dans les PNG)
- Fichier › Imprimer et Imprimer une copie (position, mise à l'échelle du support, repères de coupe et de montage, étiquettes, émulsion vers le bas, négatif ; imprimante ou PDF)
- Fichier › Exportation › Exporter sous et Calque › Exporter sous (PNG, JPG, GIF ; taille de l'image et de la zone de travail, Tout mettre à l'échelle avec suffixes)
- Edition › Echelle basée sur le contenu (coutures, avec Quantité, couche alpha ou tons chair à protéger)
- Edition › Déformation de la marionnette : des épingles sur un maillage posé sur les pixels opaques du calque,
  déformé le plus rigidement possible (Rigide, Normal, Distorsion), avec Densité, Extension, Afficher le maillage,
  profondeur des épingles et rotation fixe (Alt + glisser) ; Alt + clic supprime une épingle, Ctrl+Z revient sur
  les épingles, Entrée applique ; Affichage › Afficher › Filet montre ou masque le maillage, et Affichage › Afficher ›
  Modifier les épingles masque les épingles de la Galerie d'effets de flou
- Edition › Déformation de perspective : en mode Disposition, tracer des plans qui suivent la perspective de l'image
  (un coin lâché près du coin d'un autre plan s'y aimante et les lie) ; en mode Déformation, glisser les coins et
  l'image suit ; redressement automatique des arêtes presque verticales et presque horizontales, Maj + clic pour
  redresser une arête
- Fichier › Automatisation › Rogner et redresser les photos (chaque photo d'un scan s'ouvre droite dans son document)
- Edition › Transformation › Déformation : grille de Bézier fractionnable, grilles 3 × 3 à 5 × 5 et les quinze styles
- Affichage › Mode d'affichage : standard, plein écran avec barre de menus, plein écran (`F`, `Maj+F`)
- Calque › Combiner les formes (réunir, soustraire, intersection, exclusion, fusionner les composants)
- Filtre › Rendu › Flamme, Cadre photo et Arbre (rendus de PhotoCraft)
- Fichier › Automatisation › Correction de l'objectif : corrige un dossier d'images, le profil générique choisi d'après la focale EXIF (règles de PhotoCraft)
- Filtre › Correction de l'objectif (`Ctrl+Maj+R`) : outils Suppression de la déformation, Redressement, Déplacement de la grille ; déformation, aberration chromatique, vignetage, perspective, angle, échelle, mise à l'échelle auto, modes de contour, profils d'objectif génériques (modèle de PhotoCraft)
- Filtre › Fluidité (`Ctrl+Maj+X`) : déformation avant, reconstruction, lissage, tourbillon, contraction, dilatation, décalage à gauche, masques de blocage et de libération, options du masque, maillage visible, enregistré et rechargé, arrière-plan (calculs de PhotoCraft)
- Fichier › Scripts › Aplatir tous les effets de calque
- Sélection › Transformer la sélection
- Sélection › Plage de couleurs (couleurs échantillonnées en Lab, familles de teintes, tons, tons chair ; groupes de couleurs localisés)
- Affichage › Taille réelle, Taille d'impression, Ajuster le ou les calques à l'écran ; Afficher › Grille de pixels, Contours de la sélection, Contours du calque
- Calque › Supprimer › Calques masqués
- Image › Appliquer une image et Opérations (nouvelle couche, nouveau document ou sélection)
- Fichier › Exportation › Calques vers fichiers (BMP, JPEG, TIFF, PNG-24 ; calques visibles uniquement, rognage)
- Fichier › Exportation › Plans de travail vers fichiers (BMP, JPEG, PDF, TIFF, PNG-24) et vers PDF (un document à
  plusieurs pages ou un par plan, codage ZIP ou JPEG) : zones de chevauchement, arrière-plan, nom du plan dans une
  bordure ; Affichage › Ajuster le plan de travail à l'écran, Afficher › Repères de plan de travail, Effacer les
  repères du plan de travail sélectionné
- Objets dynamiques incorporés ou liés : Calque › Objets dynamiques (convertir, Nouvel objet dynamique par Copier,
  Modifier le contenu dans son propre onglet, Remplacer et Exporter le contenu, Rééditer le lien, Mettre à jour le
  contenu modifié, Incorporer, Convertir en objet lié, Convertir en calques, Réinitialiser la transformation, Mode
  d'empilement), Fichier › Ouvrir en tant qu'objet dynamique, Importer et incorporer, Importer et lier ;
  transformations sans perte (toujours recalculées depuis le contenu), contenu partagé par les copies, fichier lié
  modifié mis à jour au retour dans Imagine ; badge et filtre Objet dynamique du panneau Calques ; Statistiques,
  Chargement des fichiers dans une pile, les cadres et l'Assemblage s'en servent
- Filtres dynamiques : une commande du menu Filtre appliquée à un objet dynamique devient un filtre dynamique, refait
  à chaque rendu ; lignes du panneau Calques (masque filtrant, chaque filtre avec son œil, double-clic pour le
  modifier ou modifier ses options de fusion), Calque › Filtre dynamique (désactiver, masque filtrant, Options de
  fusion, effacer), Filtre › Dernier filtre ; enregistrés avec leurs réglages
- Panneau Compositions de calques : visibilité, position et apparence des calques retenues et rétablies, dernier état
  du document, mise à jour par propriété, avertissement des calques supprimés ; Fichier › Exportation › Compositions
  de calques vers fichiers
- Panneau Actions : enregistrement des commandes de menu et des réglages de leurs boîtes, lecture (accélérée, pas à
  pas, avec pause), étapes et commandes de boîte de dialogue activables, points d'arrêt, Insérer une commande de
  menu, touches de fonction, mode Bouton, ensembles enregistrés et chargés ; Fichier › Automatisation › Traitement par
  lots (dossier ou fichiers ouverts, enregistrer et fermer ou dossier, dénomination des fichiers, journal des erreurs)
- Calque › Disposition › Inverser ; Calque › Exportation rapide au format PNG (le calque seul, rogné)
- Image › Dupliquer ; Calque › Renommer le calque ; Calque › Cache (Supprimer la frange, Retirer le cache noir, Retirer le cache blanc)
- Edition › Contour (intérieur, centre ou extérieur, mode et opacité)
- Edition › Atténuer (opacité et mode du dernier filtre, réglage, remplissage ou trait)
- Mode Masque (`Q`, bouton de la barre d'outils) : la sélection se peint en surimpression rouge
- Ton, Contraste et Couleur automatiques ; Fusionner les calques visibles ; Sélection › Tous les calques
- Taille de l'image avec résolution, unités physiques et case Rééchantillonnage
- Boîte Nouveau document disposée comme celle de Photoshop (catégories et préréglages, tailles récentes et presse-papiers, unités, orientation, résolution, contenu de l'arrière-plan)
- Boîte Nouveau calque (masque d'écrêtage, couleur, mode, opacité, remplissage neutre) ; couleurs des calques (clic droit sur l'œil)
- Outil Déplacement avec une sélection : il déplace les pixels sélectionnés (Alt les duplique, les flèches les décalent) ; sans sélection, Alt + glisser duplique le calque et Maj + clic en sélection automatique ajoute un calque à la sélection
- Règles (`Ctrl+R`), repères (tirés des règles, Nouveau repère, Nouvelle disposition de repères, Nouveaux repères d'après la forme, verrouiller, effacer, modifier les repères sélectionnés), grille (`Ctrl+'`), Extras (`Ctrl+H`) et magnétisme (`Ctrl+Maj+;`) sur les repères, la grille, les calques, les tranches et les limites du document
- Outil Déplacement : sélection automatique (calque ou groupe, Ctrl pour un clic), options de transformation, boutons d'alignement et de répartition ; Calque › Alignement et Calque › Répartition
- Tranches (`C`) : outils Tranche et Sélection de tranche (tracer, choisir, déplacer, redimensionner, ordre, promouvoir, diviser, aligner et répartir, Options de tranche), tranches d'après un calque, Affichage › Verrouiller les tranches et Effacer les tranches ; les tranches sont enregistrées dans les fichiers `.imagine`
- Sélection d'objet (`W`) : un rectangle ou un lasso autour de l'objet, ou un clic dessus (outil de recherche d'objets) ; Sélection › Sujet et les boutons « Sélectionner le sujet » trouvent l'objet le plus saillant (méthode de PhotoCraft : GrabCut et saillance) ; Calque › Masquer tous les objets en fait le masque de fusion du calque
- Fenêtre › Disposition › Nouvelle fenêtre : une deuxième vue du même document (zoom, défilement et rotation propres)
- Affichage › Aperçu du motif (le document répété tout autour, les déplacements bouclent aux bords de la zone de travail, règle de PhotoCraft) et Aperçu pixel art (pixels nets à tous les zooms)
- Affichage › Format d'épreuve et Couleurs d'épreuve (`Ctrl+Y`) : plaques CMJN, RVB Macintosh hérité, daltonisme (protanopie, deutéranopie), par fenêtre (règles de PhotoCraft)
- Sélection › Convertir en forme : le contour de la sélection devient un calque de forme rempli de la couleur de premier plan (règle de PhotoCraft)
- Sélection › Ciel : le ciel bleu, couvert ou de coucher de soleil, aussi vu entre les branches (méthode de PhotoCraft)
- Sélection › Zone de mise au point… : les parties nettes de l'image, avec Plage de mise au point, Bruit d'image, Adoucir le contour et les six sorties de Photoshop (méthode de PhotoCraft)
- Texte : outils Texte horizontal et vertical et les deux Masques de texte (`T`) : un clic pose un texte de point, un glisser un cadre de paragraphe ; police, style, taille, lissage, alignement et couleur dans la barre d'options et dans la barre des tâches contextuelle qui flotte sous le texte saisi (police, corps, couleur, alignement, texte déformé ; déplacée par sa poignée, position épinglée ou réinitialisée, Fenêtre › Barre des tâches contextuelle) ; Ctrl + Entrée valide, Échap annule ; les calques de texte restent modifiables après une taille d'image ou une transformation ; menu Texte : lissage, orientation, Créer un tracé de travail, Convertir en forme, conversion point/paragraphe, Pixelliser le calque de texte
- Formes : Rectangle, Ellipse, Triangle, Polygone (et étoiles), Étoile, Trait (avec pointes de flèche) et Forme personnalisée (34 formes prédéfinies reprises de PhotoCraft, panneau Formes, Edition › Créer une forme personnalisée) (`U`), en mode Forme (calques de forme), Tracé ou Pixels ; Maj pour les carrés, cercles et traits à 45°, Alt pour partir du centre, un clic ouvre « Créer un rectangle » ; les calques de forme se modifient avec les outils de tracé et la transformation manuelle
- Masques vectoriels : Calque › Masque vectoriel (Tout faire apparaître, Tout masquer, Tracé sélectionné, Supprimer, Activer, Lier) et Calque › Pixellisation › Forme, Fond et Masque vectoriel
- Outil Correction de perspective par recadrage (`C`) : un cadre tracé ou quatre coins cliqués, chaque coin se déplace, Entrée redresse le quadrilatère
- Outil Recadrage, taille de l'image, taille de la zone de travail, rogner, tout faire apparaître, rotation et
  symétrie de l'image ou d'un calque
- Pinceau et gomme (taille, dureté, opacité, flux), pression du stylet sur la taille et l'opacité, pipette, main, zoom
- Outil Zoom : paliers de Photoshop au clic, zoom dynamique (glisser à gauche ou à droite), rectangle de zoom (sans zoom
  dynamique, ou avec Maj), zoom continu bouton maintenu, Zoom toutes fenêtres, Redimensionner les fenêtres (documents
  flottants), Plein écran ; Main : Défilement de toutes les fenêtres (ou Maj) ; double-clic sur l'outil Zoom : 100 %,
  sur la Main : taille écran
- Historique (50 états par défaut)
- Fichiers récents, préférences (info-bulles, zoom à la molette, zoom animé, le zoom redimensionne les fenêtres,
  zoomer sur le point cliqué, longueur de la liste des fichiers récents,
  états d'historique, processeur graphique), raccourcis clavier modifiables (Edition › Raccourcis clavier…)
- Réglages des outils gardés d'un lancement à l'autre : outil actif, couleurs, formes (avec pointe et dynamiques)
- Panneau et sélecteur Outils prédéfinis : un outil et ses options (et sa couleur au besoin) sous un nom
- Panneau Touches de modification : Maj, Ctrl et Alt gardés enfoncés pour le tactile et le stylet sur l'image
- Affichage par la carte graphique (OpenGL), image fusionnée calculée par tuiles sur plusieurs cœurs et à
  plusieurs échelles : zoom et défilement fluides sur les grandes images
- Modules externes WebAssembly (filtres), avec l'interface de PhotoCraft (ABI v1 : le même `.wasm` marche dans les
  deux), exécutés dans un bac à sable (interpréteur WAMR : aucun import, budgets d'instructions, de mémoire et de
  temps) : Filtre › Modules externes, Modules externes › Gérer les modules
  externes… (installer, activer, désinstaller), boîte
  construite d'après le manifeste avec aperçu navigable et séparateur avant/après, Edition › Préférences › Modules externes › Dossier de
  modules externes supplémentaires. Voir [docs/plugins.fr.md](docs/plugins.fr.md)
- Filtres Filter Factory : les formules des filtres `.8bf` produits par Filter Factory d'Adobe (jamais leur code) et
  des fichiers de réglages `.afs`, interprétées comme Filter Factory 3.0.4 ; un sous-menu de Filtre par catégorie,
  comme dans Photoshop. Voir [docs/plugins.fr.md](docs/plugins.fr.md#filtres-filter-factory)
- Le module [Retouche beauté](examples/plugins/beauty-retouch-c) corrige le teint, les rougeurs et les brillances sur une copie du calque : lissage fin, moyen et large, masque de peau réglable et affichable.
- Les menus plus hauts que l'écran défilent (flèches en haut et en bas) au lieu de dépasser en bas
- Format à calques `.imagine` (calques, positions, masques, sélection)
- Ouverture des formats lus par Qt ; enregistrement en PNG, JPEG, WebP, TIFF, BMP (image aplatie)

## Construction

Il faut CMake 3.24, des compilateurs C et C++ 20, zlib et Qt 6.5 ou plus récent. Qt Advanced Docking System et
WebAssembly Micro Runtime (WAMR) sont téléchargés à la configuration.

```sh
./build.sh            # produit build/imagine
./build.sh --test     # compile puis lance les tests
./build.sh --sanitize --test   # avec AddressSanitizer et UndefinedBehaviorSanitizer
./build/imagine photo.jpg
```

Pour installer sur le système (programme, entrée de menu, icône, type de fichier `.imagine`, données
AppStream) :

```sh
cmake -S . -B build -DCMAKE_INSTALL_PREFIX=/usr && cmake --build build
sudo cmake --install build
```

Sous Arch Linux, `packaging/arch/PKGBUILD` construit le paquet `imagine-git` depuis ce dépôt
(`cd packaging/arch && makepkg -si`).

Traductions : les sources sont écrites en français ; `translations/imagine_en.ts` contient la version
anglaise (Qt Linguist). Après un changement des textes de l'interface, lancer
`lupdate -source-language fr_FR -locations none -no-obsolete src -ts translations/imagine_en.ts` puis remplir les nouvelles entrées. `IMAGINE_LANG=en` ou
`IMAGINE_LANG=fr` impose une langue sans toucher aux préférences.

Sans carte graphique utilisable, l'affichage passe seul en mode logiciel ; la case « Utiliser le processeur graphique » des préférences (Performances) ou `IMAGINE_SOFTWARE=1` le force.

## Organisation

| Dossier | Contenu |
|---|---|
| `src/core` | cœur sans Qt : tuiles de pixels, calques, modes de fusion, sélection, pinceau, remplissages, géométrie et transformations, historique, pyramide d'affichage, format `.imagine` |
| `src/ui` | interface Qt : fenêtre, vue du document (OpenGL ou logiciel), panneaux |
| `tests` | `core_test` (cœur) et `ui_test` (interface, hors écran) |

## Raccourcis

Ce sont ceux de Photoshop.

| Touche | Action |
|---|---|
| V, M, L, W | déplacement, rectangle ou ellipse de sélection, lasso, baguette magique (Maj + lettre : outil suivant du groupe) |
| B, E, G, I, H, Z | pinceau ou crayon, gomme, dégradé ou pot de peinture, pipette, main, zoom |
| O | densité −, densité + ou éponge |
| S, Y | tampon de duplication, forme d'historique |
| Ctrl+X, Ctrl+C, Ctrl+Maj+C, Ctrl+V, Ctrl+Maj+V, Suppr | couper, copier, copier avec fusion, coller, coller en place, effacer |
| F5 | panneau Paramètres de forme |
| Maj+F5 ; Alt ou Ctrl + Retour arrière | remplir ; remplir avec la couleur de premier plan ou d'arrière-plan |
| C ; Entrée ou double-clic, Échap (recadrage) | outil Recadrage ; valider, annuler |
| Ctrl+Alt+I, Ctrl+Alt+C | taille de l'image, taille de la zone de travail |
| Ctrl+L, Ctrl+M, Ctrl+U, Ctrl+B, Ctrl+Alt+Maj+B | niveaux, courbes, teinte/saturation, balance des couleurs, noir et blanc |
| Ctrl+I, Ctrl+Maj+U | négatif, désaturation |
| Clic, Maj + clic, Ctrl + clic sur une vignette (panneau Calques) | cibler le calque ou son masque, désactiver le masque, récupérer la sélection |
| Ctrl + clic, Maj + clic sur une ligne (panneau Calques) | ajouter un calque à la sélection, sélectionner une plage |
| Ctrl+G, Ctrl+Maj+G, Ctrl+E | associer les calques, dissocier, fusionner (avec le calque inférieur, le groupe ou les calques sélectionnés) |
| Ctrl+/ | verrouiller les calques |
| Ctrl+K, Ctrl+Alt+Maj+K | préférences, raccourcis clavier |
| Tab, Maj+Tab | masquer ou montrer les panneaux, les outils et la barre d'options ; les panneaux seuls |
| Ctrl+Alt+P, Ctrl+Alt+S, F12 | fermer les autres documents, enregistrer une copie, version précédente |
| Ctrl+Alt+Z | basculer vers le dernier état de l'historique |
| R ; Maj (glisser), Échap | rotation de l'affichage ; par pas de 15°, retour à l'affichage droit |
| Ctrl+T, Ctrl+Maj+T | transformation manuelle, répéter la dernière transformation |
| Maj, Alt, Ctrl (transformation) | inverser les proportions ou pas de 15°, depuis le centre, inclinaison sur un côté |
| Entrée ou double-clic, Échap, flèches (transformation) | valider, annuler, déplacer de 1 px (10 avec Maj) |
| Maj, Alt, Maj + Alt à l'appui (sélection) | ajouter, soustraire, intersection |
| Maj, Alt pendant le tracé (sélection) | carré ou cercle, à partir du centre |
| Entrée, Échap, Retour arrière (lasso polygonal) | fermer, abandonner, retirer le dernier point |
| Flèches (déplacement) | 1 px ; avec Maj : 10 px |
| Ctrl+A, Ctrl+D, Ctrl+Maj+D, Ctrl+Maj+I, Maj+F6 | tout sélectionner, désélectionner, resélectionner, intervertir, contour progressif |
| Espace ou bouton du milieu | déplacer la vue |
| Ctrl + Espace, Alt + Espace (clic ou glisser) | zoom avant, zoom arrière, quel que soit l'outil |
| Molette | défilement ; avec Ctrl : horizontal ; avec Alt : zoom |
| Alt + clic (pinceau) | prélever une couleur |
| [ et ] | taille du pinceau |
| X, D | permuter les couleurs, noir et blanc |
| Ctrl+Z, Ctrl+Maj+Z | annuler, rétablir |

## Menus

L'arborescence des menus est dans `tools/photoshop_menus.tsv`, ses libellés français dans
`tools/menus_fr.tsv`. Après une modification : `python3 tools/gen_menus.py`.

## Licences

Imagine est sous licence MIT ou Apache 2.0, au choix (`LICENSE-MIT`, `LICENSE-APACHE`), comme PhotoCraft.
Les éléments tiers sont listés dans `NOTICE`.

Qt Advanced Docking System est sous LGPL 2.1 ; Qt sous LGPL 3 ; zlib sous licence zlib ; WAMR sous Apache 2.0
avec l'exception LLVM (`licenses/LICENSE-wamr.txt`) ; les icônes Lucide sous licence ISC
(`licenses/LICENSE-lucide.txt`). L'arborescence des menus vient du catalogue de PhotoCraft (MIT ou Apache 2.0).
