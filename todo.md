# Imagine — feuille de route

**La photographie est prioritaire.** Le montage, la vidéo et l’animation image par image viendront
en dernier, une fois les fonctions photo terminées. Les commandes correspondantes restent dans le catalogue.

Imagine porte PhotoCraft 0.24.6 en C++ 20 et Qt 6. PhotoCraft reste la référence pour les outils, les
réglages, les calculs et l’organisation de l’interface. Voir le [guide de contribution](CONTRIBUTING.md)
et les [notes de portage jusqu’à la version 0.22.0](todo-archive.md).

- Avancement : menus 714/722, outils 72/72.
- Les sections 0 et 1 détaillent les écarts de l’interface et du moteur. Les sections 2 et 3
  conservent le catalogue complet, avec `[x]` pour les fonctions disponibles et `[ ]` pour celles à faire.
- Les sections 4 à 7 couvrent les formats, les autres chantiers et les écarts avec PhotoCraft.
  La section 8 regroupe les travaux reportés.

## 0. La base

### Point de reprise du 27 décembre 2026

La [version stable 0.46.0](https://github.com/Antidote1911/imagine/releases/tag/v0.46.0)
correspond à `120e1a9b` et inclut les travaux jusqu’à la série 311.
La [CI GitHub](https://github.com/Antidote1911/imagine/actions/runs/52101371945)
a construit, testé et publié les paquets Linux et Windows. Sous Wayland, les aperçus d’Éclairage
et de Flamme restent visibles après déplacement des boîtes dans l’AppImage publiée.
Le [banc Photoshop](#essais-photoshop-avec-lutris-et-wine)
donne les commandes, les résultats attendus et les limites des comparaisons.

### Mémoire pendant les essais : à respecter

Le 22 décembre 2026 à 11 h 32, les 32 parties de `ui_test` en version `--sanitize`, lancées ensemble,
ont rempli les 62 Go de mémoire et le swap. Le système a tué les essais et la session de travail avec.

- [x] Vérification mémoire : `essais-san.py` lance un processus par essai, 14 à la fois, un seul passage à la fois, dans un
      groupe systemd limité à 32 Go et sans swap. Passage complet du 23 décembre 2026 : 887 essais en 13 minutes, aucun
      défaut, aucun essai tué. Groupés dans un même processus, ils prenaient 6 à 8 Go et une heure.
- [x] La version `--sanitize` est compilée en `-O1`, sauf le fichier d'essais.
- Toujours passer par `essais.sh` (essais ordinaires) ou `essais-san.py` pour les essais en parallèle.
- Un essai tué peut l'être par cette limite : chercher `Memory cgroup out of memory` dans `journalctl -k` avant de
  conclure à un défaut d’Imagine.

### Après la version 0.49.1

- [x] Nouveau plan de travail : unités et bornes de 4 à 32 000 px (#25783) ; verrous du calque d'index pour toute palette à entrée
      transparente (#29076) ; image fixe sans numéro refusée comme calque vidéo (#30185), série 458 (`test_492_calques.cpp`).
- [x] Copier et coller des calques entiers quand le masque est ciblé (#22344) ; onglets du Négatif en icônes dans le titre
      (#25754), série 458.
- [x] Panneaux flottants, série 458 : taille de leur contenu, onglet actif visible ; double-clic qui se perdait dans Couches et
      Historique.
- [ ] Déposer un fichier du bureau sous Wayland, et depuis un vrai gestionnaire de fichiers : à essayer.
- [ ] Boîte « Paramètres d'impression Photoshop » : le titre ne vient pas de PhotoCraft et sa source n'est pas notée ; à vérifier
      dans Photoshop.
- [x] Styles de caractère (#28052), série 458 : crénage, casse, position et alignement romain (`styleBasicFormats491`).
- [x] Frappe dans un long texte, série 458 : la mise en page de la saisie sert aussi au calque, et les vagues de l'orthographe se
      tracent par seize (`typedLayoutSharedWithLayer491`, `manyMisspelledWords491`).
- [x] Tabulations avec Approche ou Tsume, série 458 : elles s'arrêtent à la bonne place (`tabStopsWithSpacing491`). Un ancien
      texte de ce genre change d'aspect quand il se redessine.
- [ ] Annuler et Valider de la barre de Texte suivent les options qui défilent : les garder toujours visibles au bout à droite.
- [x] Contracter part du vrai contour, même hors de l'image (#26970) ; aides du panneau Informations pendant l'Échelle basée sur
      le contenu (#30956) ; Échap rend la boîte de transformation à sa place d'avant le glisser. Série 457
      (`test_493_objetsb.cpp`).
- [x] Contours des formes, série 457 : tiret d'une pièce au point de départ d'un tracé fermé, biseau et limite d'onglet sans effet
      le long d'une courbe, bords d'une forme percée traités séparément. L'écart avec Photoshop reste à mesurer : ses rendus de
      référence (séries 40 et 133) ne sont plus sur la machine.
- [ ] Première empreinte orientée selon la direction (#35266) : reste à faire pour les retouches sans lissage, le Remplacement de
      couleur et la Gomme d'arrière-plan.
- [x] Première empreinte d'un trait orientée selon sa direction (#35266) : Pinceau, Crayon, Gomme, Tampon et Pinceau mélangeur,
      série 457.
- [x] Canevas vu sur un écran X11 virtuel avec OpenGL, série 457 (`test_487_peinture.cpp`) : image posée sur un pixel entier de
      l'écran, agrandissements fractionnaires sans colonne perdue, pixels nets en vue tournée, voile du masque de texte en pixels
      de l'écran, ligne de Maj cachée avec Alt, largeur des champs en %, aperçus lissés sous 200 %, cercle du pinceau de Fluidité
      et de Sélectionner et masquer.
- [ ] Calque Développement RAW : fluidité de l'ébauche pendant un déplacement, à voir avec une vraie carte graphique (aspect vu
      avec OpenGL logiciel, série 456).
- [ ] Fenêtre réduite à 500 px de haut : les rangées du haut du panneau Calques se chevauchent.
- [x] Règles jamais dessinées avec OpenGL : corrigé, version 0.49.1.
- [x] Corrections DNG lues dans le fichier même : LibRaw ne les donne que depuis la 0.22 ; version 0.49.1.
- [x] Sélections, tracés, tranches, repères et vues essayés sur un écran X11 virtuel, série 456 (`test_490_objetsb.cpp`) : Échap
      pendant un glisser, Alt sans sélection (#1106), rangée visible dès l'appui, trait égal dans Sélectionner et masquer.
- [x] Déplacement entier de calques sans rééchantillonnage : dix calques de 5000 × 3000 en 72 à 98 ms au lieu de 1043 à 1274,
      série 456.
- [ ] Volet d'une icône sous Wayland : il peut passer sous une image flottante, Wayland ne laissant pas placer une fenêtre.
- [ ] Fenêtres flottantes sous KDE (X11) : vérifier qu'elles restent quand une autre application est devant.
- [x] Déposer un fichier du bureau dans une fenêtre ou sur un panneau flottants, série 458 : essayé sous X11
      (`fileDroppedOnAFloatingPanel`).
- [x] Fenêtres, panneaux et boîtes essayés sur un écran X11 virtuel, série 455 (`test_486_calques.cpp`) : ordre et menu des
      fenêtres flottantes, volet d'une icône au-dessus des images flottantes, boîtes bornées à l'écran avec défilement, premier
      lancement sur un petit écran, panneau Couleur étroit.
- [x] Réinitialiser l'espace de travail rend les barres d'options et d'outils masquées (#10071), série 455.
- [ ] Tsume : un seul paragraphe de 30 000 caractères demande encore 512 à 650 ms par touche ; il faudrait resserrer mot par mot
      ou ligne par ligne.
- [ ] Tsume dans les actions (`mojiZume`) : l'unité, le pourcentage, est à vérifier sur une vraie action de Photoshop.
- [x] Barres d'options dans une fenêtre étroite (#26019), série 458 : celles de tous les outils défilent, essai
      `narrowOptionsBars491`.
- [x] Texte et transformations essayés sur un écran X11 virtuel, série 455 (`test_488_objetsa.cpp`) : grille des glyphes vide avec
      certaines polices, double-clic sur un style de texte, liste et champ des polices, « & » dans les onglets, flèche de la barre
      d'état, menu d'un texte en transformation, touche Ctrl pendant la saisie.
- [x] PNG RVB 16 bits à couleur transparente ouvert rayé (défaut de Qt), série 455 (`pngDeepColorKey488`).
- [x] Tsume : seul le paragraphe modifié est recalculé ; lu et écrit dans les actions, série 455.
- [ ] Copie de secours d'un calque placé à plus de 268 millions de pixels : elle s'écrit et ne se relit pas ; voir si l'on peut
      aller si loin.
- [x] Tracés et styles de texte, série 455 (`test_485_fichiers.cpp`) : la Sélection directe plie un segment courbe (#13214) ; les
      tangentes de la Conversion de point s'aimantent aux repères et à la grille (#33382) ; Maj + clic et Alt + clic dans les
      panneaux de styles (#31493).
- [x] TIFF à calques en ordre Intel écrit au fur et à mesure, mêmes octets, environ un quart de mémoire en moins, série 455.
- [x] Attente de l'historique sous un menu ouvert : dite dans la barre d'état, série 455.
- [x] Nouveautés de PhotoCraft dd22a727e3..dfff885dea, sélections et vues, série 455 (`test_484_objetsb.cpp`) : Définir une
      sélection garde
      le contour progressif et le lissage (#29272) ; une ellipse, une rangée ou une colonne avertit quand rien n'est sélectionné à
      plus
      de 50 % (#33069).
### Version 0.49.1

- [x] Construction des paquets avec Qt 6.8, LibRaw 0.21 et les en-têtes de Windows : la 0.49.0, étiquetée, n'a jamais été publiée
      faute de se construire sur GitHub. Avant une étiquette, lancer `release.yml` à la main sur une branche.
- [x] Corrections d'objectif des DNG lues dans le fichier même (`dngOpcodeLists`), LibRaw ne les donnant que depuis la 0.22.
- [x] Règles jamais dessinées avec OpenGL : corrigé, vu sur un écran X11 virtuel.
- Contrôle avant publication : celui de la 0.49.0, puis 145 essais (règles, vues, tranches, RAW) sous AddressSanitizer et UBSan,
  sans erreur.

### Version 0.49.0

- [x] Second lancement pendant une ouverture longue : plantage possible, jamais dans une version publiée, vu par la vérification mémoire,
      corrigé (`slowOpenFromLaunch`).
- [x] Cylindre sur un texte (#28577) et Tsume (#32330), série 454 (`test_483_objetsa.cpp`) : panneau Caractère, styles, actions,
      PSD et
      `.imagine`. Transformer la sélection se déforme au-dessus d'un calque lié à l'arrière-plan (#28320).
- [ ] Tsume et Cylindre sur un texte : à comparer avec un vrai PSD de Photoshop. À 100 %, des signes japonais peuvent se
      chevaucher avec
      le crénage Métriques (règle mesurée par PhotoCraft).
- [x] Nouveautés de PhotoCraft dd22a727e3..dfff885dea, calques, série 454 (`test_482_calques.cpp`) : question avant de fusionner
      un
      ton direct (#27563), Calques masqués et calques écrêtés (#30492), flèches de l'outil Tranche dans une vue tournée (#26605).
- [x] Nouveautés de PhotoCraft dd22a727e3..dfff885dea, peinture et filtres, série 454 (`test_481_peinture.cpp`) : bruit du Flou de
      l'objectif (#30685), Minimum refusé sur un calque vide (#30898), couleurs infinies dans Lueur diffuse (#28679), limites du
      Seuil du
      Flou de surface (#32142), Alt + Q dans Contraction, Maj + clic du Pinceau à travers l'arrière-plan, grille des pointes
      (#28355),
      couleur et mode des outils prédéfinis du Pinceau de réglage.
- [x] Fenêtre flottante : l'image disparaissait avec l'affichage OpenGL, dont les programmes ne se refont pas dans un nouveau
      contexte.
      Vu sous X11 (Xvfb et openbox), pas couvert par un essai : l'écran des essais n'a pas d'OpenGL, série 453.
- [x] Document flottant rendu à la barre d'onglets : un autre document restait affiché à sa place, série 453
      (`dockedDocumentIsShown`).
- [ ] F12 sur un document sans modification dont le fichier a disparu : Imagine ne dit rien, PhotoCraft nomme le fichier. À
      décider.
- [ ] JPEG 2000 en tuiles : à ouvrir dans un autre logiciel ; avec perte, un léger raccord entre tuiles est possible.
- [x] JPEG 2000 et TIFF à couches séparées : écrits par morceaux quand la mémoire manque (100 Mpx : 306 et 97 Mio), série 453.
- [x] Extrusion en pyramides : clartés et pointe mesurées (#29799), série 453.
- [x] Enregistrer les images RAW : netteté de sortie après la réduction (#28746) ; réglages d'une photo nommée `.nom` (#28701),
      série 453.
- [x] Filtre long : son résultat va au calque, au masque ou à la couche de la commande, même si la cible change entre-temps, avec
      les réglages de couleur de ce moment, série 453 (`lateFilterKeepsItsTarget476`).
- [x] Dégradés, motifs et fonds de couleur en 8 bits : répartis sur tous les cœurs, mêmes octets (dégradé de 319 à 926 ms,
      maintenant 47 à 113), série 453.
- [x] TIFF, PNG et PSD : l'image n'est plus composée deux fois à l'enregistrement (100 Mpx : TIFF de 1,7 à 1,2 s, PSD de 5,3 à 4,0
      s), mêmes octets, série 452.
- [x] Krita : la mémoire libre fixe la limite de lecture d'un `.kra`, plus 1 Gio ; ses messages sont traduits, série 453
      (`test_480_fichiers.cpp`).
- [x] Copie de secours de plus de 1000 groupes emboîtés : elle se relit, série 455 (`test_485_fichiers.cpp`).
- [ ] Langue du panneau Caractère : une forme de lettre plus large ou plus étroite de plus d'un vingtième de cadratin garde le
      dessin de Qt.
- [x] Langue du panneau Caractère : texte vertical, « fi » séparé en turc et en azéri, « l·l » catalan resserré ; la largeur du
      texte peut donc changer, série 452 (`test_477_objetsa.cpp`).
- [x] Déplacer un calque dans un grand document : les cadres des autres calques ne sont plus recalculés à chaque mouvement (12 000
      × 9 000, 19 calques : de 208 à 3 ms à 100 %), série 452.
- [x] Importer des ensembles de données : deux lignes du même nom donnent deux noms distincts, série 452.
- [ ] Valider le déplacement d'un groupe de dix grands calques attend environ 400 ms, dont 300 ms avant d'afficher la progression
      (`wholeWaitMs`).
- [x] OpenRaster : un calque peint puis déplacé était coupé à son ancien cadre dans le `.ora`, sans message (0.47.0 et 0.48.0
      touchées),
      série 451 (`openRasterKeepsMovedLayers`).
- [x] PSD, PSB et OpenRaster : enregistrement sur tous les cœurs, mêmes octets, série 450. 100 Mpx et 20 calques : PSD et PSB de
      10 s à 5,6 s.
- [x] Images abîmées : environ 185 000 variantes de 74 fichiers lues sans plantage ; une image de plus de 300 000 pixels de côté
      est refusée avant le décodage, série 450.
- [x] JPEG XL avec perte : distance divisée par deux, plus fidèle que l'ancien mode pour un fichier 2,6 fois plus léger, série
      450.
- [x] OpenRaster : la mémoire libre fixe la limite de lecture, plus 1 Gio (134 Mpx) ; ce qui ne se rouvrirait pas est refusé avant
      l'écriture et l'ancien fichier reste, série 452 (`test_478_fichiers.cpp`).
- [x] Même règle pour `.imagine` (plus de 1000 groupes emboîtés, calque trop loin), PSD, PSB et TIFF (plus de 100 groupes
      emboîtés), BMP, GIF, XBM et XPM, série 452.
- [x] Ouvrir, Version précédente, les lots, Photomerge, HDR, les piles et les liens lisent les fichiers dans un autre fil, avec
      Annuler, série 452.
- [x] Historique joint à un `.imagine` et photos RAW : lus dans un autre fil, avec Annuler, série 453. Si un menu est ouvert quand
      un geste attend l'historique, l'attente reste sans boîte.
- [x] Préréglages et actions abîmés : environ 960 000 lectures de fichiers abîmés, aucun défaut, série 452.
- [x] Frappe dans un long texte en gros corps sur 12 000 × 9 000 : 1,5 s par touche, puis environ 0,1 s, série 450. Un texte
      tourné peut différer de l'ancien dessin de 4 sur 255 au plus, sur quelques pixels de bord.
- [x] `parallelFor` garde ses fils d'une boucle à l'autre (`parallel.cpp`), série 450.
- [x] Échelle basée sur le contenu : l'aperçu s'affine dans un autre fil quand la boîte s'arrête ; PhotoCraft en reste à 256
      pixels. Série 450.
- [x] Langue du panneau Caractère : elle choisit la forme des lettres quand la police en a, série 450.
- [ ] Transformation manuelle appliquée sans demander au changement d'outil : Photoshop demande, PhotoCraft applique ; à revoir.
- [x] Filtres, réglages et dégradés sur un grand document : calcul et image composés hors du fil de la fenêtre, série 449
      (`test_473_peinture.cpp`). 6000 × 4000, 8 bits : Flou de l'objectif 5,1 s de blocage, puis 0,4 ; dégradé 310 ms par geste,
      puis 20.
- [ ] Restent près de 0,1 s sur 6000 × 4000, machine chargée : Gomme magique (80 à 107 ms), premier relâchement d'un dégradé (78 à
      115 ms). Le Doigt à 1000 px est à 27 ms en moyenne, 80 au pire, série 453.
- [x] XMP des RW2, ORF, RAF et CR3 lu à l'ouverture (#7791), série 449 (`testRawContainersExif462`). Sur de vrais fichiers, seul
      un CR3 en contenait un.
- [x] Boîtes de réglage : un réglage fait dès l'ouverture ne pouvait pas s'annuler, il passait pour la valeur de départ, série 453
      (`firstSettingIsUndone476`).
- [x] Vague PhotoCraft du 30 décembre, suite, série 449 : Bourrasque en traînées unies de 10 à 50 pixels (#32457), repères d'après
      plusieurs formes ou un groupe (#30852), Aller à la première image (#32234), information de la barre d'état propre à chaque
      document (#27867), Supprimer grisé quand aucun calque ne resterait (#30492), verrou des tranches gardé par une copie
      (#30832), mode dans l'info-bulle des motifs, première valeur d'une variable répétée.
- [x] Ouvrir en tant qu'objet dynamique accepte plusieurs fichiers : un document par fichier, dans l'ordre choisi (#28779), série
      451 (`openSeveralAsSmartObjects`).
- [x] Info-bulle d'un motif : donne toujours le mode, RVB compris, série 452.
- [x] Pinceau maintenu en place avec une courbe d'angle : l'arc en attente se trace déjà au point suivant ou au relâchement
      (`testHeldBrushKeepsItsArc476`).
- [x] Photos RAW : Ombres, Hautes lumières, Clarté, Texture et Voile agissent en lumière de la scène, avant la courbe de
      l'appareil (#3815), série 448. Comparé à PhotoCraft sur une image fabriquée, un CR3 et un RAF : 0,17 niveau d'écart au plus
      (`testRawToneCurve468`).
- [ ] RAW, réglages de ton à ±100 : halo gris au ras des toits avec Clarté −100, plage grise dans un ciel brûlé avec Hautes
      lumières −100. PhotoCraft fait de même ; jamais comparé à Camera Raw.
- [x] Nouveautés PhotoCraft du 30 décembre, jusqu'à 0af470162c, série 448 (`test_472_divers.cpp`, `testZoomSketchAndOwnInks`) :
      Zoom radial des deux côtés (#30121), ton des filtres Esquisse (#28778), carte étirée de Dispersion (#27274), couleurs non
      imprimables d'un document CMJN (#30836), Tracé des contours et Solarisation sur un calque vide (#30265), couche de ton
      direct qui prend la sélection (#32125), Ctrl + clic sur Créer une couche, note d'Aperçu du motif, Sélectionner et masquer en
      Bitmap et Couleurs indexées, forme déposée hors du document, flèches de Taille du texte de paragraphe (#29457), Alt + lettre
      dans Tourbillon et Ondulation.
- [x] Coller un dessin vectoriel venu d'une autre application : objet dynamique, pixels, tracé ou calque de forme (#11158), série
      449.
- [ ] Coller un dessin vectoriel : l'objet dynamique contient des pixels, un calque de forme ne prend qu'une forme. Un vrai dessin
      copié d'Inkscape, d'Illustrator ou d'un navigateur reste à essayer.
- [x] Étapes Réduction du bruit et centre du Flou radial dans les actions `.atn` (#31790, #30156), série 450 (`testDenoiseEvent`,
      `testRadialBlurEvent`). Non essayé avec un fichier d'un vrai Photoshop.
- [x] SVG piégé (renvois, motifs, masques ou marqueurs qui se répètent, svgz trop gros) : refusé avec un message partout où Qt
      lirait un SVG, série 451 (`svgguard.cpp`, `test_474_calques.cpp`).
- [x] SVG trop long à dessiner : dessiné dans un fil à part, qu'Annuler ou un délai de 300 s laisse finir seul (quatre au plus),
      série 453 (`svgguard.cpp`, `test_479_calques.cpp`).
- [ ] Verrouiller les calques : l'Arrière-plan est toujours laissé tel quel ; PhotoCraft le verrouille encore quand une action est
      rejouée ou qu'un groupe est choisi (#30758).
- [x] Lot calques de la série 448 (`test_464_calques.cpp`) : roue dentée de l'Ellipse, à part de celle du Rectangle (#13233) ;
      barre d'espace dans Conversion de point (#33082) ; Créer un tracé prend la sélection dans la même étape (#31561) ; alertes
      du Flou optimisé, Effilé du Flou de tracé, facteur des Proportions des pixels (#31997, #31527, #27906) ; menu d'un calque
      Niveaux (#25709) ; Réinitialiser garde le CMJN ou le Lab de Niveaux, Courbes et Mélangeur de couches ; échelle des glyphes,
      défilement du panneau, police des récents (#30332, #30342).
- [x] Objet dynamique sans pixel au masque filtrant peint : le masque se garde dans un PSD, série 449
      (`testPsdEmptySmartFilterMask`).
- [x] EXIF des RAW RW2, ORF, RAF et CR3 gardé (#7791) ; liste d'une case d'outils après 0,15 s (#4788) ; icône de l'outil Dégradé
      ; sélecteur de couleur : code court complété, nombre hors plage ramené avec une alerte, 360° lu 0, point cliqué gardé en
      Couleurs Web (#16739 à #16744, #19724 à #19727), série 448.
- [x] Quitter demandé par le système pendant Tout enregistrer, une action ou un lot : la fenêtre reste ouverte jusqu'à la fin de
      l'écriture, série 447 (`savesHoldTheWindow`). Un AVIF ou un JPEG XL annulé pendant l'encodage garde l'ancien fichier
      (`abandonedAvifKeepsTheFile`).
- [x] Paramètres de forme, Pas décoché : une touche toutes les 8 ms du geste, selon sa vitesse (#23527, #9916), pour le Pinceau,
      le Crayon, la Gomme et le Doigt, série 447 (`spacingFollowsTime`). Pas essayé au stylet.
- [x] Transformation dont le résultat dépasserait la mémoire de l'ordinateur : refusée avec sa taille, le document ne change pas
      (#6493, #7807), série 447 (`hugeTransformRefused`).
- [x] Déformation de plusieurs calques à la fois : un résultat trop grand pour la mémoire est refusé et la boîte reste ouverte,
      série 450 (`test_467_objetsa.cpp`).
- [x] Traitement par lots : la première photo RAW demande ses réglages, les suivantes les prennent ; « Supprimer les boîtes de
      dialogue d'options d'ouverture » les ouvre sans rien demander, série 447 (`batchAsksRawSettingsOnce`). Écart voulu :
      PhotoCraft n'ouvre jamais la boîte.
- [x] Récupération : une copie de secours plus ancienne que le fichier demande avant de le remplacer, série 447
      (`test_463_objetsa.cpp`).
- [x] Nouveautés de PhotoCraft jusqu'à `6dd95d75ff`, règles de calcul, série 447 : Cadre d'un rectangle aux coins coupés à 45°
      dehors (#26936), Bords humides à un flux, une opacité ou un arrondi plus bas (#27547), teinte de TSL/TSI sur 256 pas en 8
      bits (#30236), masque filtrant qui suit toute la pile de filtres.
- Déjà conformes : relief de Patchwork éclairé du haut (#28853, mesures d'Imagine gardées), flou gaussien d'un masque blanc,
      masque filtrant blanc du premier filtre, pixels exacts sous un masque blanc. Objet lié sans son
      fichier : un `.imagine` garde son contenu ; d'un PSD, il s'ouvre en pixels, sans masque filtrant à modifier.
- [x] Nouveautés de PhotoCraft jusqu'à `d948cdacd7`, série 445 : Soufflerie sur toutes les encres (#32467), Désentrelacement
      refusé sur
      un calque vide (#28016). Carrelage en nombres entiers (#32174) : déjà conforme.
- [x] Importation des formes `.csh` (#5493), série 445. À essayer avec un fichier de Photoshop.
- [x] Mode portable (#228), série 444.
- [ ] Mode portable : jamais essayé sous Windows. À décider : livrer `portable.txt` dans l'archive Windows, comme PhotoCraft ; les
      réglages paraîtraient remis à zéro chez ceux qui l'utilisent déjà.
- [ ] Liens sur un vrai partage de réseau muet : à essayer.
- [x] Peinture, série 444 (`test_451_peinture.cpp`) : corrections des DNG (#18717), curseurs des échantillons (#11748, #17570,
      #22807), gomme sur une partie des couches (#20010, #17705), calque neutre en CMJN 8 bits (#17368), Flou optimisé (#7921).
- [x] Hautes lumières écrêtées d'un RAW Bayer reconstruites (#16532), série 446 (`testRawHighlights456`). Vu sur trois vraies photos.
- [x] Hautes lumières RAW : capteurs X-Trans reconstruits, série 448. La méthode MHC ne reconstruit pas, comme dans PhotoCraft.
- [ ] Hautes lumières X-Trans : essayées sur une mosaïque fabriquée seulement, faute de vraie photo.
- [x] Outil Suppression et validation du Remplissage d'après le contenu : un calcul long finit à part, avec Annuler, série 448
      (`test_462_peinture.cpp`).
- [x] `.acv`, `.alv`, `.ahu`, `.blw` ou `.hdt` trop gros : le message donne la taille du fichier et la limite (#22061), série 447.
- [ ] Corrections d'un DNG : à essayer avec le fichier d'un vrai appareil.
- [x] `.imagine` avec son historique écrit à part ; une commande Fichier s'arrête si un script d'enregistrement a fermé son
      document, série 443 (`test_446_objetsb.cpp`, `testWritingStoredHistoryWhileEditing`).
- [x] Fichier changé par une autre application pendant notre écriture : la question est posée avant de le remplacer, série 446
      (`test_455_objetsb.cpp`).
- [x] Transformer pendant la lecture ou l'enregistrement d'une action se calcule à part, série 445 (`test_454_calques.cpp`).
- [x] Filtres dynamiques : étapes intermédiaires gardées, jusqu'à 768 Mo (#21753), série 445.
- [x] Calques, série 443 : effets d'un groupe d'après ceux de ses calques (#3274), SVG à l'image manquante refusé (#16550), noms
      de police des PSD (#3556, #1406), groupes Krita limités à 64 niveaux (#9419).
- [ ] Noms de police des PSD : à ouvrir dans Photoshop.
- [x] Fichiers, série 443 : préférences de deux fenêtres (#475), taille d'image refusée faute de mémoire (#1544), Ctrl+Inser et
      Maj+Inser (#531), droplets par raccourci `.lnk` et lisibles du seul propriétaire (#13718, #8870).
- [ ] Droplet `.lnk` jamais ouvert sur un vrai Windows.
- [x] Liens relus hors du fil principal, après un enregistrement et par la surveillance, série 444 (`test_453_fichiers.cpp`).
- [x] Interpolation, mode d'empilement et réinitialisation d'un objet dynamique, objets PSD gardés en cache et contenu modifié
      dessinés à part (`test_457_fichiers.cpp`) ; remplissages d'après le contenu aussi (#22244), série 446.
- [x] Liste des polices : l'exemple ne touche plus la dernière ligne (« Bitstream Vera Sans », Très grande), série 443. Vu par la
      vérification sur une autre machine ; l'essai parcourt toutes les polices installées.
- [x] Appliquer une image sur un calque verrouillé (#14476), info-bulles de Préférences › Outils (#19008), série 443.
- [x] Menu du bouton fx du panneau Calques : il ne contenait qu'un filet, construit avant les commandes. Corrigé, série 442 ; à
      citer dans les notes de version.
- [x] Peinture et boîtes, série 442 (`test_448_peinture.cpp`) : couleur en direct (#8725), prélèvement par tout sélecteur
      (#21906), place des boîtes de réglage (#1822), clic droit sur fx et Nouveau calque de réglage (#1680).
- [x] Prélèvement par tout sélecteur (#21906) : la fenêtre de prise laisse la boîte cliquable, vue sur un écran X11 ; avec un vrai
      compositeur, sa transparence n'a pas été vue. Série 456.
- [x] Boîtes de réglage plus hautes que l'écran : elles défilent (#1822), série 444.
- [x] Développement RAW en calque de réglage (#1755), série 449. RVB et niveaux de gris ; tous les réglages agissent, alors que
      PhotoCraft en ignore neuf. Un document qui a ce calque passe en version 13 du format.
- [ ] Calque Développement RAW : aspect du PSD dans Photoshop et rendu après conversion en Lab non vérifiés. Peindre ou déplacer
      dessous sur 6000 × 4000 : la fenêtre se figeait de 0,5 à 4,6 s, 95 ms au pire depuis la série 454 ; la vue montre une
      ébauche
      pendant le geste, l'image exacte après (`test_475_objetsb.cpp`). À voir avec une carte graphique.
- [ ] Tout nouveau réglage écrit par `crEncode` devra monter la version du format quand il n'est pas neutre : `crDecode` refuse
      une clé inconnue.
- [x] Recherche, profils et presse-papiers, série 442 (`test_447_objetsa.cpp`) : l'occurrence est choisie dans la saisie de son
      calque (#14667), « Mémoriser ce choix » du profil incorporé (#5208), Exporter le presse-papiers (#1986), une unité par champ
      dans Créer une forme (#7922), fenêtre qui suit 100 % et 200 % (#18194), guillemet dans un XPM2.
- [ ] PDF des plans de travail : pages en RVB, comme PhotoCraft. Des pages CMJN ou grises seraient un choix propre à Imagine. À
      décider.
- [ ] Exporter le presse-papiers : à essayer avec un autre logiciel ouvert.
- [x] Calculs de fond : ils gardent les réglages de couleur de leur départ, série 441 (`testWritingACopyWhileEditing`, à jouer
      aussi sous ThreadSanitizer). Tout nouveau fil passe par `img::withColorSettings`.
- [x] Peinture et boîtes, série 441 (`test_441_peinture.cpp`) : alertes des Yeux rouges (#12574), cadran d'angle (#3152), balise
      EXIF sRVB (#204), Ctrl+Z dans les boîtes de filtre et de réglage simple (#4697), pipette précise des boîtes (#9836), alerte
      d'alignement (#16708), mode Bitmap (#10484, #17702), opacités tapées de suite (#20305), moyenne de la Pipette au zoom de la
      vue (#11751).
- [x] Balise EXIF et règles de couleur pour Ouvrir en tant qu'objet dynamique (#204), série 443.
- [x] Ctrl+Z dans Courbes, Niveaux, Teinte/Saturation et les autres boîtes de réglage (#4697), série 442
      (`test_448_peinture.cpp`). L'état gardé hors des champs revient par `AdjustDialog::setRestore`.
- [x] Ctrl+Z dans la boîte Correspondance des couleurs, et depuis un champ dans les sept espaces de travail, série 444.
- [x] Texte, fichiers et calques, série 441 (`test_443_objetsa.cpp`) : place d'un nouveau calque près d'un groupe ouvert ou
      verrouillé (#4329), avertissement d'un PSD indexé ou Bitmap aplati (#4816), types de la boîte Ouvrir (#6337, #14055), XPM2
      (#4264), ICO (#4357, #4405), extension selon le type choisi (#4328, #4394, #6121), saisie ouverte par l'orthographe
      (#14188).
- [x] Enregistrer sans figer la fenêtre (#2017, #3389), série 441 (`test_442_objetsb.cpp`) : copie figée du document, ancien
      fichier remplacé d'un coup à la fin, Annuler dans la barre d'état. `tests/ui/common.h` met `MainWindow::saveWaitMs` à 60 s :
      un essai qui veut voir l'écriture à part doit le remettre à 0.
- [x] Tout enregistrer, actions et lots : écrits à part sous une boîte qui laisse vivre la fenêtre, série 447
      (`test_460_objetsb.cpp`). Ligne de commande et enregistrement direct du pilotage : sur place, ils n'ont pas de fenêtre à
      garder vivante.
- [x] Enregistrement à part : pourcentage, boîte à la fermeture, PDF et OpenRaster écrits à part, série 446.
- [x] Préférence « Enregistrer en arrière-plan » ; pourcentage et Annuler pour WebP et PDF, série 447. Écarts voulus : le document
      peut être retouché pendant l'écriture ; décochée, elle ne coupe pas la récupération.
- [x] JPEG XL : l'avancement suit le calcul, série 448 (`jxlTellsItsProgress`).
- [ ] AVIF : pas de pourcentage, sa bibliothèque ne dit pas où en est l'encodage.
- [x] `imagine-cli` ne remplace pas un fichier changé par une autre application depuis sa lecture, série 447.
- [x] Calques, série 440 (`test_437_calques.cpp`) : objets dynamiques dessinés avec les variantes du bicubique, masques compris,
      méthode gardée dans le PSD (#28339) ; texte ou objet de PSD pixellisé enregistré en pixels (#4034) ; dégradé redessiné quand
      son masque est transformé (#6808) ; Gomme en Bitmap (#17703) ; réglage inconnu signalé (#6541) ; pas de nouveau filtre sous
      le verrou des pixels (#5655) ; texte de PSD sans pixels dessiné à l'ouverture (#1406).
- [ ] Tout faire apparaître garde la sélection, déplacée avec l'image ; PhotoCraft l'efface avec un masque flou ou un
      agrandissement vers le haut (#30426, écart voulu).
- [x] Texte de PSD sans pixels : la ligne de commande le dessine (#1406, essai `commandLineDrawsBarePsdText`).
- [x] Fichiers et boîtes, série 440 (`test_440_fichiers.cpp`, `core_test`) : pas des champs (#11825), touches des espaces de
      travail (#25170), double-clic des curseurs de Paramètres de forme (#3099), Fond nul (#10985), inverse qui déborde (#8651),
      limite de taille nommée (#19829).
- [x] Importer lit et met à l'échelle le fichier dans un autre fil, avec Annuler (#10147), série 441 (`test_444_fichiers.cpp`).
      JPEG 2000, JPEG XL et HEIF vont au bout du décodage avant de s'arrêter.
- [x] Remplacer le contenu, Rééditer le lien, Mettre à jour et la comparaison avec un autre document ouvert passent dans un
      autre fil, avec Annuler (#32920), série 443.
- [x] Galerie de filtres : elle avait déjà ses Ctrl+Z, Maj+Ctrl+Z et Ctrl+Y (#18553).
- [x] Enregistrement : l'échec de la mise sur disque du dossier est signalé (#5420, #9440), série 443.
- [x] Exportations : l'échec de la mise sur disque du dossier est signalé (#5420), série 444.
- [x] Ligne de commande et pilotage : ils rendent aussi cet avis, série 446.
- [x] Remplissage d'après le contenu : aperçu en pixels exacts au-delà de 4096 px (#6530), série 444.
- [x] Fondu sous Verrouiller la transparence avec la Forme d'historique (#19483), série 442 (`testDissolveHistoryLock`).
- [x] Texte, série 439 (`test_439_objetsa.cpp`) : mot surligné par l'orthographe (#14188), glyphes récents (#30333), pointeur au
      bouton tenu sur un tracé (#6230), nom de police PSD après MT (#608), petites capitales de la police (#1644). Un texte
      existant en petites capitales change d'aspect quand il est redessiné, si sa police a les siennes.
- [x] Textes d'information d'un PNG gardés à l'enregistrement, lus jusqu'à 16 Mio (#1684), série 441 (`test_444_fichiers.cpp`).
- [x] OpenEXR : images profondes ouvertes, échantillons fondus selon la profondeur ; une partie à plat du même fichier passe
      devant (écart voulu), série 439 (`testDeepExr`).
- [x] Bouton du panneau Annotations accordé au volet (#26223) ; fenêtre rattachée à son lanceur sous X11 (`StartupWMClass`), série
      439.
- [x] Peinture, panneaux et réglages, série 438 (`test_433_peinture.cpp`, `testMergedTilesMatchTheView`) : menus de la barre de
      titre d'une fenêtre flottante, du vide des rangées d'onglets et des groupes d'icônes (#27778, #27813, #27814, #27822,
      #27828) ; rangées du bas redimensionnées ensemble (#28300) ; Aplatir, Fusionner et Tampon sur tous les cœurs, 0,2 à 0,4 s à
      100 Mpx (#32770) ; Conserver la luminosité retenu ; Remplir sur Contenu pris en compte (#14642, #17461) ; rails colorés de
      Teinte/Saturation (#1863, #6539) ; filtre dynamique réglé sur ce qu'il reçoit (#9301) ; dossiers de dégradés et de motifs
      déplacés (#3658) ; pointe sur le bouton de forme (#8936) ; cases de Paramètres de forme (#4463, #5224) ; #3304, #14016,
      #24831.
- [x] Un calcul dont le premier nombre dépasse la limite du champ (« 1920/2 » dans un champ limité à 1000), série 438
      (`test_440_fichiers.cpp`).
- [x] Panneau flottant réduit en icônes (#27828), série 443.
- [ ] Panneau flottant réduit en icônes : à voir sous Wayland (X11 vu, série 455).
- [x] Dossiers du panneau Styles réordonnables, ordre retenu (#3658), série 443 (`test_450_objetsa.cpp`).
- [x] Atténuer : pas de 0,1 % avec Ctrl + flèche (#15106), sans objet : PhotoCraft avance aussi au pour cent.
- [x] Peinture : les 445 anciens numéros PhotoCraft restants sont comparés (lots 456, 459 et 462). Vitrail garde sa formule,
      mesurée sur Photoshop ; PhotoCraft (#28857) en diffère.
- [x] Fichiers et boîtes, série 438 (`test_433_fichiers.cpp`) : couleur de l'entrée transparente d'une image indexée (#29063) ;
      image fusionnée d'un PSD gardée à l'enregistrement (#28449) ; « Appliquer à tous » à chaque question de Tout fermer (#29990)
      ; ligne choisie des Ensembles de données ; lettres d'accès (#30180, #28268) ; calculs dans les champs (#2252, #10729,
      #28392) ; double-clic d'un curseur (#3099) ; Annuler depuis un champ de Fluidité (#4134) ; Aplatir un seul calque (#1238) ;
      menus au clavier (#4988, #8679). Déjà conformes : #33325, #29141.
- [x] Couleurs indexées : 29 conversions relevées de nouveau dans PhotoCraft 0af470162c avec l'entrée transparente (#29063),
      identiques à l'octet, série 449 (`testColorModes`).
- [x] Fusionner les calques visibles et Aplatir l'image grisés sur un Arrière-plan seul (#1238), série 443 ; une étape d'action
      réussit encore.
- [x] Dessin à faible latence (#1343), profil de l'écran par colord sous X11 (#2963, #569), échelle de l'interface (#611, #2678),
      série 441 (`test_443_objetsa.cpp`). #2022 : les avis de la barre d'état s'effacent déjà seuls.
- [ ] Profil de l'écran : jamais essayé avec un vrai colord ; un seul profil pour toutes les fenêtres ; rien sous Windows
      (PhotoCraft le fait). Échelle et faible latence à voir sur un écran.
- [x] Vérification mémoire de la série 436 (AddressSanitizer) : 3 149 essais, aucun échec.
- [x] Texte, série 437 (`test_434_objetsa.cpp`) : boîte Justification avec aperçu, valeur optimale entraînée par ses bornes et
      refus sur un calque verrouillé (#29164) ; alertes et infobulles du panneau Paragraphe (#31463, #31467) ; Taille de l'aperçu
      de la police › Aucune (#32324) ; champs vides de Déformer le texte sur Aucun (#32425). Écart voulu : un ordre invalide grise
      OK au lieu de borner la saisie.
- [x] Formes, tranches et recadrage, série 437 (`test_435_objetsb.cpp`) : poignées de côté d'un trait et masque lié qui suit le
      cadre d'une forme (#33981) ; tranche tracée aimantée aux autres, choisie d'un clic (#26602) ; « 400 px » dans les
      proportions du Recadrage (#32966) ; hauteur des lignes de la liste des polices (#32325) ; formes créées à la fin du
      sélecteur (#14296) ; icône de tracé dans Propriétés (#10787). Déjà conforme : #7833.
- [x] Poignées de côté d'un trait, icône des calques de forme (série 437) : vues sur un écran X11, série 455.
- [x] Calques et outils, série 436 (`test_434_calques.cpp`) : liste d'un groupe d'outils ouverte en quittant le bouton (#2301) ;
      boutons sous les panneaux de préréglages (#10656) ; masque affiché avec son contour progressif (#5342) ; Baguette magique
      sur un masque ou une couche montrés (#2555) ; masque filtrant emporté par Taille de l'image, la rotation et le recadrage en
      perspective (#3195) ; filtres d'objectif grisés sur un masque (#10457) ; Auto de Noir et blanc sous le filtre dynamique
      (#9301) ; alertes et refus de Pièce, Correcteur et Mode d'empilement (#12387, #12111, #770).
- [x] Masque de texte : la partie hors de l'image reste dans la sélection (#12074), série 439 (`typeMaskOutside439`).
- [x] Masque filtrant : Transformation manuelle et Déformation l'emportent, séries 437 et 443 (`test_445_calques.cpp`).
- [x] Panneau Motifs : groupes créés, renommés, supprimés, gardés vides (#10656), série 443. Le fichier devient `IMPT2` avec un
      groupe vide ou de l'utilisateur, `IMPT1` sinon.
- [x] TIFF en calques : bloc `LMsk` écrit et relu (#9095), série 440. À vérifier dans Photoshop.
- [x] Fichiers et préférences, série 435 (`test_431_reglages.cpp`) : curseurs de couleur dynamiques (#2531), barre de titre du
      système (#1271, #1316), nom du fichier dans la barre de titre (#5037), dossier d'Enregistrer pour le web (#1866), couches
      d'un TIFF au-delà de 53 (#7415), nom exact d'abord dans Rechercher (#2160).
- [x] Historique plein : Dernier filtre, module externe en erreur et étape Placer comparent l'identifiant de l'état et non son
      rang, série 435.
- [ ] Barre de titre du système : à voir sous Wayland et Windows (X11 vu, série 455).
- [x] Rendu vidéo en GIF ou WebP animé, couche alpha et plage d'images (#3061, #14163), série 446.
- [x] Anciens numéros PhotoCraft du domaine fichiers et boîtes : les 250 derniers ont un verdict, série 444. Écarts assumés :
      texte
      HTML d'une tranche écrit tel quel (#2269), préréglage qui est un lien symbolique suivi (#11145), `ui.inspect` (#1003).
- [x] Peinture, série 434 (`test_431_peinture.cpp`) : Tampon des calques visibles, Estampiller vers le bas et Estampiller les
      calques (#217, #6999) ; « Afficher les couches en couleur » (#2385) ; tuiles 32 bits deux fois plus rapides.
- [ ] Ctrl + Alt + E sur un groupe seul : à vérifier dans Photoshop. Il va dans le calque du dessous, comme dans PhotoCraft.
- [x] Anciens numéros PhotoCraft du domaine peinture, filtres, réglages et couleur : tous ont un verdict, séries 447 et 448. «
      Conforme » veut dire que le code a été lu, pas que les deux programmes ont été comparés à l'exécution.
- [x] Objets et sélections, série 435 : Pixelliser agit sur tous les calques choisis (#2244) ; tracés animés dans Sélectionner et
      masquer (#10506) ; bord lissé des ellipses (#11391) ; contour des formes au Recadrage en perspective (#11855) ; zone vide
      avec Déplacement basé sur le contenu (#12387).
- [x] Sélection d'objet : même calcul que PhotoCraft (#6975, #13538, #15472), mesuré sur les mêmes images ; le clic mesure
      maintenant les couleurs avec son blanc D65. Série 437, essai `testObjectClickWhitePoint`.
- [x] Texte, actions et tracés, série 434 (`test_432_objetsa.cpp`) : Texte déformé, champ vide (#32429) ; état de Ctrl + Entrée
      (#22326) ; bascules OpenType enregistrées avec leur valeur ; huit poignées du cadre d'un texte de paragraphe et « + » de
      débordement (#8311) ; Yeux rouges refusé en CMJN, gris et indexé (#12575) ; polices variables d'un PSD (#11527) ; Supprimer
      de Charger les calques (#14004). Échantillon pris en vue agrandie (#33272) et tracé gardé à l'enregistrement : déjà
      conformes, essais ajoutés.
- [x] Taille du texte en points selon la résolution du document : 24 pt font 100 px à 300 ppp, comme Photoshop et PhotoCraft
      (corps, interligne, décalage vertical, retraits, espaces ; `imagine-cli info` aussi). Les fichiers gardent des pixels ; la
      zone de césure reste en pixels, comme PhotoCraft. Hors de 72 ppp, un outil Texte prédéfini et les longueurs d'une étape
      d'action enregistrés avant sont lus en points. Série 437, `test_434_objetsa.cpp`.
- [x] Barre des tâches du Pinceau de réglage : Réglage et taille (#17621), série 445.
- [x] Calques et réglages, série 434 (`test_432_calques.cpp`, `test_432_reglages.cpp`, `test_432_pilotage.cpp`) : fondu de
      Teinte/Saturation (#9252), tracé de Courbes agrandi (#8984), curseurs de Balance des couleurs (#1256), Répartir l'espacement
      dans Propriétés (#2349), cadre d'un calque glissé (#484), yeux des effets en retrait (#4627), Supprimer et remplir sur un
      calque vide (#4133), sélection cachée sous le contour qui la remplace (#11024), Rétablir en Multicouche.
- [x] Icônes propres à chaque outil d'un groupe (gommes, historique, masques de texte, Yeux rouges, Remplissage de contour), série
      436. Restent partagées, comme dans PhotoCraft : Correcteur localisé et Pinceau correcteur.
- [x] Échap pendant un glisser avec Déplacement, ou pendant le tracé d'un rectangle ou d'une ellipse de sélection, abandonne le
      geste. Série 436.
- [x] Anciens numéros PhotoCraft du domaine calques survolés (70), comparés en série 443 ; #3979 et #2059 lus vite.
- [x] Masques, série 433 (`test_432_objetsb.cpp`) : le bouton de masque du panneau Calques ajoute un masque vectoriel à un calque
      déjà masqué (#2075), celui du panneau Tracés emploie le tracé choisi.
- [x] Molette et boîtes, série 433 : défiler un panneau ne change plus un réglage (#11353), ni le style de déformation (#15011) ;
      Style de calque valide la transformation (#4821) ; alerte d'Alignement automatique (#14200) ; angle de la Règle avec Alt
      (#12037) ; vignette du nom de forme (#16186) ; Déplacement au premier lancement (#5355).
- [x] Déformer un grand calque : calculé à part, avec progression et Échap (#1015).
- [x] Rotation, Perspective, Échelle, Inclinaison et Torsion d'un grand calque de pixels : calculées à part, avec progression et
      Échap. Série 437.
- [x] Grandes transformations de plusieurs calques, d'un texte ou d'un objet dynamique, Marionnette et Déformation de perspective
      calculées à part, série 439 (`test_438_objetsb.cpp`).
- [x] Échelle basée sur le contenu, masque seul, sélection, copie et fichier importé transformés à part, série 443. Tracés et
      formes restent sur place (moins de 30 ms sur 8000 × 6000).
- [x] Palier de zoom animé (#18683), raison d'une commande grisée au raccourci (#7107), chiffres arabes, hindi et farsi et romain
      vertical (#32323, #32326) ; pipette du sélecteur (#1232) : sans objet.
- [x] Déformation ou transformation ouverte à la fermeture d'une fenêtre : le filtre des touches ne lit plus une vue en cours de
      destruction (défaut de la 430, vu par la vérification mémoire, `puppetOnBackground`).
- [ ] Jouer dans Photoshop un `.atn` écrit par Imagine avec « set textStyle » et « set paragraphStyle » : leur forme n'a pas été
      vérifiée.
- [ ] Styles nommés dans `Txt2` : relever la forme de `/0 /5` dans un PSD de Photoshop qui en contient.
- [x] Texte copié vers un document d'une autre résolution (#10500) : comparé, le texte et son style restent d'accord ; rien à
      porter.
- [x] Calques et couches, série 432 (`test_431_calques.cpp`) : Suppr et Retour arrière dans la liste des calques (#1534) ; la
      ligne de filtre dynamique choisie s'efface seule (#4751) ; couche alpha gardée en quittant Multicouche (#7002) ;
      Remplacement de couleur nomme la cible refusée (#17782, #17783).
- [ ] Traitement par lots dont la sortie est le dossier source : les originaux sont remplacés sans question, sauf les photos RAW,
      comme dans PhotoCraft. Poser une question unique avant le lot ? À décider.
- [x] XMP d'origine mal formé, non gardé : un message le dit aussi en TIFF, PSD et PDF Photoshop.
- [x] Suppr et Retour arrière dans les panneaux : la ligne choisie part dans Couches, Tracés, Styles, Actions et styles de texte.
      Écart voulu : dans Tracés avec un autre outil, Pinceaux, Outils prédéfinis et Compositions, le calque reste, alors que
      PhotoCraft le supprime (#17650, #31171).
- [x] Pertes de données, série 432 (`test_431_pertes.cpp`) : une exportation vers un dossier ou un lot de Correction de l'objectif
      ne remplace plus le fichier d'un autre document ouvert ; un clic du panneau Calques suivi d'un changement d'onglet n'agit
      plus sur l'autre document ; des métadonnées XMP d'origine non gardées, trop longues pour un JPEG ou mal formées, sont
      signalées.
- [x] Transformation, série 431 (`test_431_objetsb.cpp`) : une poignée de côté garde les proportions, Maj étire (#1873, #4174) ;
      une boîte déformée se met à l'échelle dans son repère (#11096) ; coins de Torsion et de Perspective arrêtés avant le repli
      (#1323, #10085) ; aperçus coupés au canevas (#2027).
- [x] Vue, série 431 : molette de 10 % par cran, page avec Maj (#293, #12029) ; règles sur une vue tournée ou en miroir (#1835) ;
      grille de pixels selon la clarté (#1491, #2990) ; Annuler pendant un recadrage reste sur le cadre (#7730).
- [x] Sélection, texte et tracés, série 431 : Maj au plus petit côté (#16790), proportions fixes dans le tracé (#18142) ; Couper,
      Copier et Tout sélectionner pendant la saisie (#1448, #2893) ; texte composé souligné (#101, #1381) ; tolérance de Convertir
      en forme (#214) ; Ctrl + clic combiné sur une vignette de tracé (#3449) ; jeux de données (#2742).
- [x] Convertir en forme : la tolérance s'enregistre avec l'étape ; une ancienne étape garde 2 px. `tolerance` et
      `simplifyTolerance` en ligne de commande (#214).
- [x] Fichiers déposés sur les onglets : ouverts à la place visée, montrée par un trait (#739).
- [x] Écran à 125 ou 200 % : image nette quand un pixel tombe sur un pixel (#8321). Vue OpenGL et vrai écran dense non essayés.
- [x] Écran à 125 ou 200 % : 100 % montre un pixel de l'image par pixel de l'écran (#1978, #2121, #5089), dans l'image et les
      boîtes ; `src/ui/screenzoom.h`, série 435 (`test_433_objetsb.cpp`). Vrai écran dense et vue OpenGL non essayés.
- [ ] Préférence de taille de police de l'interface (#616). À décider.
- [ ] Message quand le bureau garde Alt + clic pour lui (#3137). Demande un vrai bureau.
- [x] Actions Photoshop, série 431 (`test_429_fichiers.cpp`, #10603) : Importer, Dispersion avec sa carte et les quatre étapes de
      fichier des objets dynamiques prennent un chemin local complet ; Attribuer un profil, courbes de dégradé, plans de travail
      d'après des groupes, fond de plan, compositions de calques et Réduire tous les groupes sont lus, joués et réécrits.
- [x] Exporter le contenu et Convertir en objet lié refusent une photo RAW ou un fichier PostScript, quel que soit son nom. Une
      étape d'action refuse aussi le fichier d'un document ouvert et ceux dont viennent ses objets liés et ses métrages.
- [x] Étapes d'action Photoshop jouées : conditionnelle (33 conditions ; `actions.conditional` en ligne de commande), Enregistrer
      pour le web, orthographe, relevé de mesures, fond d'un plan de travail. Série 435, essais de `test_431_fichiers.cpp`.
- [x] Dispersion en Juxtaposer ou Boucler jouée depuis un `.atn`, série 446.
- [ ] Une branche conditionnelle désignée autrement que par un nom reste gardée sans être jouée. Images d'animation d'après les
      calques (#34810) : importée, décochée.
- [ ] Enregistrer pour le web ne s'écrit en `.atn` que si les clés de Photoshop disent tout : ni WebP, ni taille, tranches ou
      tramage choisis.
- [x] Changer le fond d'un plan de travail dans Propriétés s'enregistre dans une action, série 435.
- [x] Tracés, formes et panneaux, série 430 (`test_430_objetsb.cpp`) : Alt + glisser d'un segment copie le sous-tracé (#13211,
      #13216) ; rotation avec Maj par pas de 15° depuis l'angle du départ (#11099) ; L et H au centième et avec une unité pour
      toute forme (#22745, #28395, #28400) ; échantillonnages de couleur gardés sur leur pixel quand un plan de travail agrandit
      le canevas (#9302) ; calques nommés d'après leur forme personnalisée (#13459) ; Réinitialiser les caractères garde la langue
      (#17954, #12053) ; masque vectoriel déposé sur la corbeille (#3119, #19602, #19603).
- [x] Marionnette et Déformation de perspective : l'en-tête du panneau Calques et l'Historique restent utilisables. Boîte de
      Déplacement basé sur le contenu : une action dans Calques, Historique, Couches ou Tracés l'abandonne.
- [x] Propriétés d'une forme dynamique : L et H au centième, comme dans Transformer ; PhotoCraft n'a que ces derniers. Série 436.
- Décompte du 29 décembre 2026, domaine des objets (formes, tracés, transformations) : 3 038 numéros PhotoCraft comparés, sauf
  quatre : #31272, #26223 (Annotations), #616 et #3137. C'est un ordre de grandeur, d'après les titres des commits.
- [x] Texte et navigation, série 430 (`test_429_objetsa.cpp`) : une liste posée hors saisie s'enregistre dans une action (#26175)
      ; barre d'espace tenue, le clic droit ouvre le menu de la Main, ou du Zoom avec Ctrl ou Alt (#11271, #20622) ; le curseur de
      l'outil Texte annonce un nouveau texte (#12060). Plume Courbure et changement de document : déjà conforme (#33419).
- [x] Réglages de texte faits hors saisie enregistrés dans les actions, série 432 (`actionRecordsTextOptions430`).
- [x] Défilement au-delà des bords décoché (#10488, #1718) : PhotoCraft a changé de règle (#16776, #17789), Imagine suit déjà la
      nouvelle.
- [ ] Défilement au-delà des bords est décoché au départ, coché dans PhotoCraft : à décider. Photoshop 25.4 laisserait une petite
      image où le zoom l'a mise ; Imagine et PhotoCraft la centrent.
- [x] Dupliquer vers un nouveau document ne copie que les styles de texte utilisés (#10500, `newDocumentTakesUsedStyles430`).
- [x] Transformation, cadres et tracés, série 430 (`test_429_objetsb.cpp`) : pendant une transformation, seule une partie de
      l'en-tête du panneau Calques est grisée, l'opacité et le fond se règlent, l'Historique reste clair (#17889, #20038) ;
      Contours du calque pour chaque calque choisi (#2413) ; alerte d'une saisie illisible dans les champs des formes (#28395) ;
      Nouveaux repères d'après la forme dans le menu des tracés (#13289, #27723) ; un cadre tracé prend l'image la plus haute sous
      lui (#13860) ; L et H pendant le tracé d'une plume (#12907) ; Maj + clic ôte un calque choisi non actif (#11102).
- [x] Écarts voulus avec PhotoCraft : sans image sous le cadre, un calque de texte, de forme ou de remplissage actif y entre
      encore (#13860) ; la Baguette magique sur un groupe, sans Échantillonner tous les calques, sélectionne d'après l'image
      fusionnée au lieu de refuser (#11784) ; un appui termine le rendu en retard au lieu de refuser le trait (#17591).
- [x] Peinture, dégradés et barre d'options, série 430 (`test_428_peinture.cpp`, `core_test`) : symétries Ondulation, Cercle,
      Spirale et Lignes parallèles ; dégradé de bruit, lu et écrit en `.grd` ; encres choisies gardées par tout dégradé Classique
      ; Correcteur raccordé par-delà le bord en Aperçu du motif (#8883) ; réglages retenus par type de bruit dans la Galerie de
      flou ; Journal de l'historique dans les métadonnées. Essais ajoutés pour #5783 et #22204, déjà conformes.
- [ ] Dégradé de bruit : le tirage est celui d'Imagine, les couleurs diffèrent de Photoshop pour les mêmes réglages. Un calque et
      un PSD ne gardent que les arrêts calculés, pas les réglages.
- [x] Style de calque, série 430 (`test_429_calques.cpp`) : un nombre hors plage prend le plus proche et une opacité vidée garde
      sa valeur, avec une alerte (#14842, #14854). Essais ajoutés : effet d'un filtre non pris en charge gardé dans l'aperçu d'une
      transformation (#15448), appui au loin (#23555), dépôt d'effets sur un calque verrouillé (#26024), Copier le SVG (#18300),
      sauts dans l'historique entre deux modes de couleur et en Multicouche.
- Contrôle avant publication de la 0.49.0 : 2755 essais ui et 608 essais de `core_test`. AddressSanitizer et UBSan : 3557 essais, un
  plantage trouvé et corrigé, puis 116 essais choisis autour de la correction, sans erreur. ThreadSanitizer : 28 essais du cœur choisis
  pour la dernière série, sans conflit.

### Version 0.48.0

- [x] Une photo RAW n'est plus remplacée, quel que soit son suffixe (`test_430_relecture.cpp`) : Enregistrer, fermeture, actions, lots,
      droplets, `imagine-cli` et contenu d'un objet lié.
- [x] Photos RAW, suite : une étape Enregistrer sous échoue avec un message au lieu d'ouvrir sa boîte ; un RAW ouvert par Ouvrir sous
      reste protégé après une récupération automatique ; la correction de l'objectif par lots laisse un RAW du même nom.
- [x] Exportations vers un dossier : un garde commun (`documentio::keptOriginal`) laisse une photo RAW, le fichier du document, un fichier
      lié ou un métrage ; Enregistrer sous refuse un RAW même après un oui à la question de remplacement.
- [x] Pilotage externe : un nom de profil ne lit plus un fichier du dossier courant ; les styles de texte par défaut et les options de
      langue sont refusés. `test_431_pilotage.cpp` joue les commandes permises et vérifie qu'aucun fichier extérieur n'est ouvert.
- [x] Changer de document pendant un geste : le glisser sur les yeux des calques ou des couches et sur les marques des compositions
      s'arrête ; une opacité ou un fond tapés restent dans leur document.
- [x] Pilotage : les étapes d'action qui portent un chemin (Traitement par lots, calque vidéo d'après un fichier, remplacer le
      métrage) sont fermées aussi quand elles arrivent sous la commande générique `actions.photoshopStep` (`remotePolicy`). Tout
      nouveau genre d'étape à chemin s'ajoute à `stepRefusal`.
- [x] Calques et couches, série 429 (`test_428_calques.cpp`) : l'effet d'un filtre dynamique non pris en charge reste quand la
      déformation enregistrée change ou disparaît, et ce filtre se copie quand il est masqué (#15448) ; aperçu de transformation
      d'un groupe d'écrêtage avec ses modes et ses réglages (#27073) ; annuler la suppression ou le déplacement d'une couche rend
      la cible et les yeux (#19853) ; Sélection automatique : Groupe, puis Calque (#11380). Mesure de #26781 : l'aperçu d'un
      déplacement, image entière visible (6000 × 4000), passe d'environ 160 à 23 ms.
- [x] Fichiers et actions, série 429 (`test_427_fichiers.cpp`, `core_test`) : Plans de travail vers fichiers prend aussi les
      calques hors des plans qui changent le plan (#22400), et les ressources d'image d'un plan le plan seul ; une nouvelle table
      des couleurs rend les pixels que cachait l'entrée transparente (#3080) ; étapes `.atn` de plus : Rogner, Supprimer la
      frange, Mettre les effets à l'échelle, verrous, liens, composition, modes d'empilement, vidéo, Diviser les couches,
      Fusionner la couche de ton direct, Recouvrement avec une fraction (#10609).
- [x] Calques, vue et tracés, série 429 (`test_428_objetsb.cpp`) : Calque › Disposition grisée aux bouts du document et avec
      l'Arrière-plan (#30465) ; Ctrl + clic sur l'icône d'un groupe (#16785) et d'un plan de travail (#20363) ; Rotation de la vue
      par pas de 15° et Réinitialiser la vue (#4911) ; Alt + glisser d'un point d'ancrage copie son sous-tracé (#33085, #33470) ;
      ligne de l'Échelle de mesure en direct (#17414) ; clic de Sélection d'objet muet, l'aide au survol suffit (#6549).
- [x] Écart voulu avec PhotoCraft #19767 : le Recadrage et le Corps lisent le point et la virgule dans toutes les régions, car le
      pavé numérique donne souvent un point en français ; PhotoCraft garde le nombre devant l'autre marque et alerte. Les champs
      montrent la marque de la région.
- [x] Texte et transformation, série 429 (`test_426_objetsa.cpp`) : flèches et touches de page dans la barre d'options (#16807,
      #16811) ; recherche de police par famille et style (#17345) ; menu du placement vers le haut (#27208) ; paragraphe compté
      par sa boîte dans un cadre commun ; Supprimer le fractionnement au seul croisement choisi (#12942) ; Transformer à nouveau
      et texte modifiable (#19416) ; boutons de liste du panneau Paragraphe (#26175) ; raccourci d'une commande sous un menu
      ouvert (#9065). Déjà conforme : décalage vertical sans texte sélectionné (#17902). Sans objet : police de la langue de
      l'interface (#15305).
- [x] Une étape d'action garde la liste à puces ou numérotée d'un paragraphe (`recordedListText439`).
- [ ] Étape d'action Transformation manuelle relative, avec plusieurs calques et une sélection : centre à mesurer dans Photoshop
      (PhotoCraft : contenu coupé par la sélection ; Imagine : calques entiers).
- [x] Calques, série 428 (`test_427_calques.cpp`) : un filtre dynamique non pris en charge garde son effet quand on transforme ou
      déforme l'objet ; son masque filtrant ne se peint plus (#15448) ; Fusion automatique annulée en entier si le remplissage
      échoue (#21279) ; pipette du Sélecteur de couleurs selon l'option Échantillon (#16746) ; filtre des calques, effets activés,
      Incrustation et couleur unie découpée (#10880, #10878) ; l'aperçu de transformation ne recompose que ce qui bouge (#26781),
      gain de temps non mesuré.
- [x] Peinture, série 428 (`test_425_peinture.cpp`) : pixels transparents verrouillés, la couleur entière sur un pixel à demi
      transparent (#5783) ; couleur Lab choisie, au Crayon (#28551) ; modes grisés du Tampon de motif et du dégradé classique
      (#12879, #18634) ; Effacement automatique (#20512) ; Retirer avec Ctrl + Alt (#25462) ; bouton d'outil maintenu (#4453) ;
      arrêt de dégradé tiré des deux côtés (#10823) ; Gomme d'arrière-plan et encres choisies (#12352) ; Pipette sur le masque
      d'une autre fenêtre (#19484) ; sélecteur en Multicouche (#25359).
- [x] Recadrage, mesures et champs, série 428 (`test_427_objetsb.cpp`) : Annuler, Valider et Réinitialiser du recadrage seulement
      s'ils servent ; clic droit dans le panneau Calques pendant un recadrage (#17660) ; largeurs des colonnes du Journal des
      mesures (#30817) ; fraction abandonnée en glissant un libellé avec Alt (#19750) ; alerte de Sélection d'objet sans résultat
      (#12861) ; Pipette au-delà des barres de défilement (#17713) ; bulle de l'opacité de Nouveau calque (#19643) ; alerte hors
      limites de toutes les boîtes Créer une forme (#13230) ; molette sur le style de police cliqué (#19748). #6561 : déjà
      conforme à l'état final de PhotoCraft.
- [x] Pendant une transformation, le panneau Calques reste utilisable (#1400, #5667, #11101), série 445.
- [x] Série 427 : Zigzag déplace les pixels d'un nombre de pixels mesuré, dans l'ellipse du cadre, avec une formule par style ;
  Replis à 0 ne change rien et l'aperçu se calcule en taille réelle (PhotoCraft #32472).
- [x] Série 427 : dans Lueur diffuse, la couleur cachée des pixels transparents ne luit plus sur leurs voisins (PhotoCraft #28660).
  Les tons restent ceux réglés sur nos 79 rendus de référence, pas ceux de PhotoCraft (#28598).
- [x] Calques et sélections, série 427 (`test_426_calques.cpp`) : Sélection d'objet et Sélection rapide sur un groupe ou un calque
      uni (#12863, #12933) ; mode Masque en Multicouche, annuler, rétablir et Ctrl+2 gardent la bonne cible (#20747, #20748,
      #19850) ; refus de ce qui perdrait l'effet d'un filtre dynamique non pris en charge (#15448) ; aperçu de transformation dans
      le mode de fusion du calque (#11588) ; case d'un cadre et marque de son contenu (#20356) ; avertissement d'OpenRaster pour
      un masque vectoriel désactivé (#22849).
- [x] Panneaux, calques et vue, série 427 (`test_426_objetsb.cpp`) : calque vide actif changé en calque de remplissage Motif, avec
      ses réglages (dfbeea1a71) ; Tampon des calques visibles hors d'un calque masqué, verrouillé ou écrêté ; icône de panneau
      fermée d'une séance à l'autre ; geste abandonné quand l'outil change bouton tenu (#9223) ; Ctrl suspend le magnétisme
      (#9277) ; note de la correction du format des pixels (#27928) ; clic entre deux plans de travail (#25460) ; noms « Décalage
      » et « Dupliquer » de l'historique (#11383). #3733 et #1912 : déjà conformes.
- [x] « Réduire » dans les menus des panneaux : le groupe ne garde que ses onglets, ses voisins prennent la place
      (`panelGroupIsReduced`).
- [ ] Double-clic sur un onglet de panneau : Photoshop réduit le groupe, Imagine détache le panneau. À décider.
- [x] WebP : la qualité d'un fichier écrit par libwebp aux réglages courants se relit à un point près, sans dérive d'un
      enregistrement à l'autre. Série 437, essai `webpKeepsItsEncoding`. Un autre codeur ne donne qu'une estimation.
- [x] Fichiers et actions, série 426 (`test_425_fichiers.cpp`) : format ICO d'Exporter sous, 256 pixels au plus (#4744) ;
      chrominance entière des JPEG exportés dès le cran 5 ou au-delà de 50 %, tables du cran 6 relevées dans Photoshop (#13722,
      #4823) ; WebP enregistré comme il est venu, sans perte pour un autre document (#4032) ; nom d'une action modifié sur place
      (#2769) ; réglages d'Image › Réglages enregistrés en entier dans une étape ; étapes `.atn` Flou de forme, Remplacement de
      couleur et Correspondance de couleurs jouées et réécrites ; rails colorés (#9550) et pointes de l'histogramme (#7419) de
      Camera Raw.
- [x] Calques, série 426 (`test_425_calques.cpp`) : Échap pendant le glisser sur les yeux du panneau Couches, sans état
      d'historique laissé, ici comme dans Calques et Compositions ; contour en dégradé d'un groupe pris dans un plan de travail
      (#26256) ; verrous des pixels et de la transparence (#4892) ; clic sur l'aperçu du recadrage (#21144) ; Rechercher les
      calques et la sélection (#13157) ; Tab entre Opacité et Fond (#19889, #19890) ; nom du plan actif en gras (#25454) ;
      document « Sans titre N » (#14608).
- [ ] Calques : info-bulle sur la vignette d'un calque de texte (#27148), dont le libellé dans Photoshop n'est pas connu ; la
      marque du contour gardé par #26256 n'est pas écrite dans un PSD, sans effet sur l'image tant que le document du contenu
      n'est pas agrandi.
- [x] Texte et transformation, série 426 (`test_424_objetsa.cpp`) : cadre des calques entiers pour plusieurs calques ou des
      calques liés, aussi avec les contrôles de l'outil Déplacement (#25373) ; clics à la suite dans la barre des tâches réunis en
      un pas (#19622) ; clic droit loin de la boîte (#16729) ; noms du menu pour un tracé (#16730, #12913) ; ouverture au palier
      de zoom (#17927) ; premier style d'une autre famille (#17344) ; bouton des panneaux de texte (#12054) ; « Remplacer par »
      sans suggestion (#14181) ; unité tapée en Taille fixe (#18146) ; Rangée et Colonne d'un pixel (#18177).
- [ ] Mesurer dans Photoshop le cadre de plusieurs calques dont l'un a un masque lié : PhotoCraft le coupe par ce masque (#25373),
      Imagine non, comme pour un calque seul (#28490).
- [x] Polices similaires sous la liste des familles (#17347, `similarFamilies430`), sans modèle appris : l'ordre peut différer de
      PhotoCraft.
- [x] Panneaux et vue, série 426 (`test_425_objetsb.cpp`) : flèches des poignées selon l'affichage tourné ou en miroir (#5188) ;
      menu court des onglets de panneau et des icônes de panneaux réduits (#11405, #28301) ; Ctrl+D pour « Ne pas enregistrer »
      (#533) ; « Ajouter un plan de travail » fini avec l'outil (#11386) ; cadre de recadrage à la proportion de l'outil prédéfini
      (#7143) ; Échap quitte le plein écran depuis le Recadrage (#7315) ; calque pris dans l'image montré dans le panneau Calques
      (7c4ea9af34, 669adaa925) ; Alt + clic droit selon « Développer le groupe de calques au clic » (843480624e) ; infobulles de
      la page Document (dd790daef5).
- [x] Un second lancement donne ses fichiers à la fenêtre ouverte (#3708, #1540), série 446.
- [ ] Fenêtre unique : essayée sous Linux avec plusieurs vrais lancements, sans écran. Reste un vrai bureau, un Flatpak et Windows.
- [ ] Pas porté : Alt + clic pris par le bureau (#1658, #1659). Le nom dans l'onglet quand l'Arrière-plan est actif (#17711) reste
      à mesurer dans Photoshop : PhotoCraft le dit non mesuré.
- [x] Peinture (`test_424_peinture.cpp`) : encres choisies peintes telles quelles par le Pinceau, le Crayon, le Pot de peinture,
      Contour et le dégradé classique de deux couleurs (#4344, #4351, #13060, #28532) ; Tampon et Correcteur d'un bord à l'autre
      en Aperçu du motif (#8883, #4997) ; Fond du tracé avec les valeurs CMJN ou Lab exactes (#29204, #29250) ; `.act` sans
      couleur (#14374).
- [x] Correcteur en Aperçu du motif : l'aperçu pendant le trait se raccorde par-delà le bord (`healingPreviewCrossesTheEdge`). Le
      Correcteur localisé s'arrête au bord, comme dans Photoshop (mesure de PhotoCraft).
- [ ] Encres choisies : les dégradés Perceptif, Linéaire et Lisse passent par l'écran, où ces méthodes sont définies ; PhotoCraft
      ne garde les encres qu'en Classique (#28532). À mesurer dans Photoshop, avec le mélange tramé, à plusieurs arrêts ou
      transparent.
- [x] Fichiers et boîtes (`test_424_fichiers.cpp`, `testScanCropSizes`) : Rogner et désincliner garde la photo entière et laisse
      l'ombre du couvercle (#29943) ; Camera Raw développé d'abord à la taille de l'écran (#33211) ; alertes au nom d'Estampage et
      de Dispersion (#29756) ; étapes `.atn` jouées et réécrites : Tons foncés/Tons clairs, Peinture à l'huile, Correspondance de
      la couleur sans source, Recouvrement, Zone de mise au point, Sélectionner le ciel, Supprimer l'arrière-plan (#5830, #10609,
      #10610, #25767) ; échantillons de couleur qui suivent la rotation paramétrée (#7372).
- [x] Étapes `.atn` : Flou de forme avec une forme nommée et Correspondance de couleurs avec un profil se jouent, série 445
      (`test_452_objetsa.cpp`). À vérifier avec de vrais fichiers de Photoshop.
- [ ] Étape `.atn` encore gardée sans être jouée : Remplacement de couleur d'une couleur choisie seule.
- [x] Panneaux et vue (`test_424_objetsb.cpp`) : Navigation garde son image pendant un trait (#1631) ; compte sans cache de
      l'Histogramme gardé d'un calque à l'autre (#125) ; Suppr et Renommer dans l'Historique ; molette avec Maj, Alt ou Ctrl et
      geste qui sort d'un champ de la barre d'options (#19749, #5473) ; ajustement d'ouverture refait si la fenêtre change encore
      (#24491) ; clic du milieu sur un onglet (#2570) ; dernier onglet d'Enregistrer pour le Web (#9174) ; message de Sélection
      d'objet sur un endroit vide (#6549).
- [x] Barre d'options et Fusionner si : les morceaux de cran d'une souris à défilement fin s'additionnent jusqu'au cran entier,
      série 447 (`test_465_objetsb.cpp`). PhotoCraft les perd (#19749). Pas essayé avec une vraie souris.
- [x] Nouveautés de PhotoCraft, série 425 (`test_422_nouveautes.cpp`) : Renforcement, Plus net et Contours plus nets arrêtés sur
      un calque vide (#30252) ; un saut dans l'historique laisse la cible
      et les yeux à leurs couches (#28048) ; trois polices et des tailles fixes au marqueur d'échelle (#25869). Fragment en diagonale, Pixelliser › Tous les
      calques grisé (#30595) et Remplacement des pixels réservé aux calques de pixels (#34895) : déjà conformes.
- [x] Ctrl+Maj+/ ouvre la boîte Verrouiller les calques (#28590). Là où `/` se tape avec Maj (AZERTY, allemand), la place de la
      touche fait garder à Ctrl+/ sa bascule ; pas essayé avec un vrai clavier.
- [x] Saut dans l'historique : la cible et les yeux restent à leurs couches, la composite remplace une cible partie (mesuré par
      PhotoCraft, b9b657074e, qui abandonne sa première règle).
- [x] Jeux de données : table des valeurs triable par variable, valeur et calque (6a3b7af51b), déjà conforme.
- [x] Autres branches fusionnées jusqu'à `5e297bf107` : lues, déjà conformes (miroir par vue #8461, titre au format local #27811, Version
      précédente grisée #29981, Pixelliser tous les calques grisé #30595).
- [x] Nouveautés de PhotoCraft lues jusqu'à `eb02e04349`, série 424 (`test_422_nouveautes.cpp`) : Extrusion arrêtée sur un calque
      vide (#29825) ; alerte de plage au nom de Flou de forme (#31917) ; journal de l'historique sur « Sessions seulement » au
      départ (#25939). Flèche d'écrêtage vers le bas (#23071) : déjà conforme. #16488 et #34773 : vitesse seulement, propres à son
      rendu.
- [x] Peinture, série 424 (`test_423_peinture.cpp`) : Crayon sur le calque d'index (#28573) ; Pièce en Destination sur du vide ;
      avertissement de pression sans stylet (#27466) ; « Effacer de l'historique » selon la taille de la source (#17691) ; dégradé
      en cours de tracé dans Informations (#17535), Maj à 45° ; aperçu du Dégradé classique (#18644) ; modes du Pot de peinture au
      clic droit (#12530) ; place commune des sélecteurs de couleurs (#19689) ; aide du Pinceau de sélection (#25439) ; couleur de
      la barre des tâches du texte.
- [x] Panneaux, série 424 (`test_423_objetsb.cpp`) : Navigation, molette, cadre, clavier et vignette (#2724) ; Historique, place
      de la liste et icônes (#5909) ; Histogramme, source de la vue compacte et compte pendant les retouches ; Couches, composite
      et couleurs comme sélection, glisser sur les yeux, tons directs en italique ; gris du mode Masque (#17487).
- [x] Historique : icônes des étapes dans toutes les langues, série 441 (`historyIcons443`). Un nom qui porte une valeur garde
      l'icône générale.
- [ ] Sélecteurs de couleurs : place commune sans effet probable sous Wayland, non essayé.
- [x] Calques, série 423 (`test_420_calques.cpp`) : ligne entre deux calques, zone et pointeur (#1642, #7824) ; vignettes au
      profil de l'écran (#20355) ; séparateur décimal des champs d'un masque (#31690) ; aperçu d'un style sans effet ; glisser sur
      les yeux en un seul état ; « Dupliquer le calque » pour plusieurs calques (#14611) ; plan de travail replié (#9147) ; phase
      d'un motif lié en PSD (#19990 : un PSD déjà écrit par Imagine avec un masque qui cache tout ailleurs peut se rouvrir avec
      son motif décalé) ; effets d'une forme inversée au bord (#9048).
- [x] Nouveautés de PhotoCraft lues jusqu'à `2002837732`, série 423 (`test_422_nouveautes.cpp`) : question avant de supprimer un
      style de paragraphe (#31491) ; alerte quand la zone à déplacer est vide (#27188). Boîte Nouveau calque d'un remplissage de
      motif : déjà conforme.
- [x] Boîtes de réglage et de filtre, série 423 (`test_423_fichiers.cpp`) : valeurs d'usine par Alt + Réinitialiser ; alerte de
      plage dans toutes les boîtes de filtre ; Isohélie, Seuil et Utiliser l'ancienne version ouverts aux valeurs neutres ; signe
      de Couleur et Ton moyen (#26567) ; ordre des méthodes de Tons HDR (#14725) ; pas de 0,01 de la rotation arbitraire (#14462)
      ; retour à la liste de Fusion HDR Pro (#22453).
- [x] Texte, tracés, cadres et sélections, série 423 (`test_422_objetsa.cpp`) : clic dans la sélection qui la supprime (#11782,
      #12853, #18116) ; repères en tirets (#18989) ; cadre vide aimanté par ses bords (#15155) ; portée de l'outil Ajout de point
      d'ancrage (#12732) ; ordre des tracés vers Illustrator (#13776) ; commandes de texte sur tous les textes choisis (#32349),
      conversion grisée pendant la saisie (#18339), Maj + clic du texte (#17916) ; conseil de la Pipette (#17729).
- [x] Peinture, série 423 (`test_420_peinture.cpp`) : couleur montrée en direct sur le texte, la forme et l'arrêt de dégradé
      (#9886) ; noir qui garde sa teinte dans le sélecteur (#19690) ; « ? » des couleurs de texte différentes et du masque de
      texte (#19548, #12081) ; curseurs d'Onde ; alertes de plage de six filtres (#31639) ; Déplacement basé sur le contenu refusé
      en Couleurs indexées (#12181), étape à son nom (#12184).
- [x] Fichiers et boîtes (`test_421_fichiers.cpp`) : Récents et orientation de Nouveau document (#14038, #4668) ; animation dont
      seule la première image est lue, JPEG coupé (#523, #518) ; EXR ouverts en ACEScg (#4908) ; préréglages d'Exporter sous
      (#5344) ; profil des plans exportés (#19312) ; lignes glissées du panneau Actions (#12373) ; Appliquer la composition de
      calques dans une action (#7181), propre à Imagine dans un `.atn` ; Tracés vers Illustrator (#13776).
- [ ] Les `.mnu` de Photoshop ne se lisent pas : celui d'Imagine est son propre XML (#9643, #15918, #15978). Un vrai WebP animé et
      un JPEG coupé venus d'un autre logiciel : à essayer.
- [x] OpenEXR : un fichier qui déclare d'autres primaires que celles d'ACEScg s'ouvre en sRVB linéaire (#4908), série 423,
      `test_423_fichiers.cpp`.
- [x] OpenEXR : des primaires déclarées (Rec. 2020, P3, ACES…) donnent leur profil linéaire au document, pixels intacts ; propre à
      Imagine, PhotoCraft les prend pour du sRVB linéaire. Série 436, essai `exrDeclaredPrimaries`.
- [x] Nouveautés de PhotoCraft du 29 décembre 2026 (`test_422_nouveautes.cpp`, `core_test`) : courbes de Densité − sans Protéger
      les tons en RVB 8 bits, à deux niveaux des mesures (#12679) ; flammes multiples qui suivent les virages (#30290) ; Maj +
      clic du Pinceau sur un calque neuf (#32202) ; calque de texte vidé (#33088) ; taille nulle ignorée par l'Échelle basée sur
      le contenu (#30923) ; Soustraire du Pinceau de réglage (#31618, #31172) ; menu du panneau Glyphes (#30300).
- [x] Texte et transformation (`test_420_objetsa.cpp`) : clic dans la forme active (#13340, #13231) ; clics droits des sélections
      (#11689, #19567, #12358) ; Bitmap recadré droit (#14509, #17678), sans cadre d'image, ni en Couleurs indexées (#13886) ;
      touches pendant le Recadrage de perspective (#11807) ; Échap pendant un cadre (#13866) ; centre d'une très petite boîte
      (#11247) ; quarts de tour (#19623) ; noms d'étape (#12736, #12492).
- [ ] « Modifier le point d'ancrage » et « Faire glisser l'angle » : libellés à vérifier dans Photoshop en français.
- [x] Affichage (`test_420_objetsb.cpp`) : Comparer avec l'original sur les états d'un historique rouvert ; © devant le titre d'un
      document protégé (#13821), calque avant la couche (#6660, #19009), Aperçu pendant Convertir en profil ; Lasso magnétique sur
      un calque sans pixels à lui (#11686) ; étape Dupliquer le calque (#14611) ; bulles de l'outil Zoom (#12068) ; Faire
      correspondre l'emplacement avec un onglet caché (#20532).
- [x] Fichiers et boîtes (`test_420_fichiers.cpp`) : désaturation du moniteur (#14244) et menu des réglages de Couleurs (#14229) ;
      sources d'Appliquer une image et d'Opérations (#14484) ; chemins hors Unicode (#6601) ; couleur dans Disposition de repères
      ; tranches Web vérifiées avant l'écriture (#12213).
- [x] Teinte/Saturation en Lab 32 bits (#9186) et remplissage de Photomerge (#14096) : comparés, déjà conformes.
- [x] Nouveautés de PhotoCraft lues, déjà conformes : fond d'un plan de travail noir dans le sélecteur (#31360), Plume sur le nouveau
      tracé (#31557), panneau Notes qui suit un clic et le document (#31271). Noms d'ensembles à exporter (#34840) : sans objet, la
      boîte les exporte tous. Densité − et Densité + gardent chacun leurs réglages (#33244).
- [x] Peinture (`test_418_peinture.cpp`) : tons directs et encres dans l'espace de gris (#28467) ; Crayon en Produit, CMJN et Lab
      (#32735) ; Pinceau de réglage sur un calque masqué (#31672) ; outil prédéfini disparu (#32217) ; flamme Bougie (#30297) ;
      Gomme magique en 32 bits (#18065, #20165) ; Remplir en Couleurs indexées et en Bitmap (#17472, #17476) ; barre d'options
      flottante (#19792, #31319, #32017).
- [x] Barre d'options flottante : vue sur un écran X11, fond rendu opaque, série 455.
- [x] Dégradés sur un ton direct : comparés, PhotoCraft garde lui aussi les poids du RVB.
- [x] Calques (`test_418_calques.cpp`) : filtres non recalculés nommés (#19463) ; composants d'une forme parmi d'autres calques
      (#18450) ; écrêtage de plusieurs calques et ligne entre deux calques (#1248, #1642) ; masque désactivé appliqué (#30521) ;
      place de la liste par document (#5522) ; nouveau calque au-dessus du plus haut (#19635) ; transformation d'une copie (#352,
      #11243) ; pastille de couleur neutre (#17371).
- [x] Calques (`test_424_calques.cpp`) : filtres dynamiques glissés sur un calque ordinaire, qui devient un objet dynamique
      (#12991) ; Échap pendant un glisser sur les yeux ; marques des compositions de calques, d'un clic ou d'un glisser ; menu du
      calque sur la vignette des cadres, plans de travail et calques masqués, verrouillés ou écrêtés (#16777, #23461) ; mode
      Masque dans Récupérer la sélection (d0631c75e2) ; Définir une forme ou un motif depuis l'icône d'un réglage (#18822) ; cadre
      d'après un calque vide (#19479) ; conversion d'un calque en Fondu ; cadre d'un calque gardé quand un PSD est réenregistré
      (#10809). #20019, #10553, #7321, #17842, #9477, #7261 : déjà conformes.
- [x] PSD : déformation personnalisée ou en cylindre posée en perspective, lue et écrite dans le cadre de ses points de contrôle
      (#16445). Un PSD écrit par Imagine jusqu'à la série 424 avec une telle déformation peut se rouvrir à une autre taille ou
      place.
- [ ] PSD : #10809 et #16445 pas essayés avec un fichier de Photoshop.
- [x] Texte et transformation (`test_418_objetsa.cpp`) : Déformation cochée sur un objet dynamique déformé (#9798) ; boîte d'un
      texte masqué (#20036) ; symétries d'une boîte déformée (#20787) ; Colonnes dans le Recadrage (#16812) ; style de paragraphe
      de base gardé dans un PSD (#31482), pas relu dans Photoshop ; césure et espacements de départ gardés dans le `.imagine` ; un
      texte agrandi donne les mêmes pixels à chaque dessin.
- [x] Texte vertical agrandi : contours pris d'une police neuve, espaces et liants invisibles de fin de colonne (#12326), série
      422, essais `verticalTypeDrawsTheSame420`, `verticalJoinersHang420`.
- [x] #27048 : signes plus, moins et croix des pointeurs de sélection : même place, même taille et mêmes formes que craft-libs,
      lus dans
      le code ; pas comparés en image.
- [x] Nouveautés de PhotoCraft (7af3df0aa5) : Fragmentation moyenne les quatre copies en diagonale ; flèches de l'outil Tranche
      (#26605), essai `sliceToolArrows` ; Tous les calques proposé pour un objet dynamique, essai `rasterizeAllNeedsSomething` ;
      teinte gardée près du noir dans le vecteurscope ; image de remplacement refusée sur un remplissage ou une forme (#34895).
- [x] Nouveautés de PhotoCraft lues : taille d'aperçu d'après les filtres dynamiques visibles (#34674) déjà conforme ; #34810 sans
      objet, Imagine ne passe pas par ces courbes. Tous les calques reste grisé quand seuls des styles sont à pixelliser : la
      commande n'y fait rien dans PhotoCraft.
- [x] Affichage (`test_419_objetsb.cpp`) : barre des tâches hors des règles et des barres de défilement (#16231), place épinglée
      gardée (#19762) ; pointeur de la Tranche (#26608), division refusée au-delà de 10 000 morceaux (#1020) ; zoom tapé, avec
      rapports et alerte ; Règle (#12033, #11989) ; noms d'historique du comptage (#11763) ; menu des onglets flottants (#20773) ;
      préférence Défilement au-delà des bords.
- [ ] Défilement au-delà des bords : désactivé par défaut, activé dans PhotoCraft. Une image entière au centre se pose maintenant
      sur un pixel entier : activé, 3 essais de vue sur 140 échouent au lieu de 12. `aspectScrollBounds` et `imageScrollBounds`
      vérifient le comportement désactivé ; `newWindowForDocument` attend le centre de la zone sans les barres de défilement, à
      trancher avant de changer le défaut. Libellé français à vérifier dans Photoshop.
- [x] #3389 : l'enregistrement en cours se lit dans l'onglet, série 441 (sans pourcentage).
- [x] #1285 : écart gardé, Tab passe par toutes les commandes d'une boîte. #26256 : sans effet visible ici. #7038 et #7135 : déjà
      conformes. #17487 : porté.
- [x] Fichiers (`test_419_fichiers.cpp`) : Ouvrir sous › Photoshop Raw (#14051) ; Alignement automatique dans un `.atn` (#14201),
      pas essayé sur un fichier de Photoshop ; Calques vers fichiers (#13966, #13967, #13968, #15201) ; droplet qui passe les
      fichiers non-images (#13717) ; Exportation rapide en JPEG progressif (#13825) ; sélection retirée quand la zone de travail
      change de taille (#14539) ; attributs étendus gardés sous Linux et macOS (#6603, #7073) ; OpenEXR à une couche (#16149) et
      TIFF YCbCr (#10319) en RVB ; Alt+1 à Alt+8 et 30 000 ppp dans Taille de l'image (#14789, #9260) ; formats de papier (#3893).
- [ ] Fichiers, reste : les attributs étendus sous Windows (#7073).
- [x] Filtres : l'alerte de plage couvre aussi les champs entiers sans curseur et les tons de Netteté optimisée ; les niveaux sont
      encadrés dans la boîte Niveaux (#25727), série 425.
- [x] Affichage et sélection (`test_418_objetsb.cpp`) : une vue redimensionnée garde son centre, tous les pieds de fenêtre ont la
      même hauteur (#28304) ; document caché resté visible après « 2 vues », corrigé ; croix de la Tranche sous Tout verrouiller
      (#26608) ; menus Repères et Magnétisme grisés sans document (#31241) ; alerte de la grille de déformation personnalisée
      (#12502) ; barre des tâches du calque détouré (#19674).
- [x] Fichiers (`test_418_fichiers.cpp`) : un document avec des calques vidéo n'écrase plus son PSD, PSB ou TIFF (#30080) ; aperçu
      de l'appareil à la place d'un RAW illisible, essayé sur des fichiers fabriqués seulement ; touche de fonction d'une action
      déjà prise.
- [x] Calques (`test_417_calques.cpp`) : champ Opacité de Nouveau calque (#19641, #19642, #19644 à #19646) ; vignette d'un cadre (#20794) ; cadre d'après des calques (#21724) ; nom abrégé au milieu (#19638) ;
      ligne d'un plan de travail (#19671) ; Entrée et Échap (#19861) ; masque lâché (#20875) ; question des menus Supprimer
      (#30494) ; valeurs de départ des lueurs et du satin (#14917, #14944) ; échelle des effets à 100 % (#14991) ; étapes de style
      refusées sur l'Arrière-plan.
- [x] Calque verrouillé tiré avec Déplacement : repères pendant le geste, message au relâchement (#19855), série 420, essai
      `lockedLayerDrag`.
- [x] Peinture (`test_417_peinture.cpp`) : « Dégradés hérités » (#17550) ; roue dentée des sélecteurs de dégradé (#18646, #14911)
      ; pastilles de Teinte/Saturation (#14753) ; Gomme magique en CMJN et Lab 8 bits (#18066, #18067, #19760, #23972) ; pointe du
      Crayon en 32 bits (#17560) ; Doigt sous 100 % limité aux cas mesurés (#12956) ; nom de forme limité à 240 unités (#18231) ;
      Atténuer d'un `.atn` hors bornes (#13816) ; changer d'outil oublie la fin du trait (#17669).
- [x] Fichiers (`test_417_fichiers.cpp`) : Rendu de l'appareil photo dans les Paramètres RAW par défaut (#17780), essayé sur un
      DNG fabriqué, pas sur une vraie photo ; réglages des boîtes dans le journal détaillé de l'historique.
- [x] Texte vertical : son icône (#12062). Retour forcé des textes PSD, lu et réécrit (#644).
- [x] « Dégradés hérités » ajouté deux fois garde le même nom, aussi après un redémarrage (#17550), série 425.
- Contrôle avant publication de la 0.48.0 : 2405 essais ui et les 14 parties de `core_test`. AddressSanitizer et UBSan : 2925 essais avant
  les derniers correctifs, puis 372 essais choisis autour d'eux, sans erreur. ThreadSanitizer : 543 des 549 essais du cœur sans conflit ;
  les six autres s'arrêtent sans en signaler (PDF, PostScript, `longjmp` de libjpeg et libtiff, mémoire mesurée).

### Version 0.47.0

- [x] Compilation plus rapide : essais d'interface répartis en douze fichiers (`tests/ui`, base commune `common.h`, lancement dans `main.cpp`), essais du cœur sans
      optimisation. `ui_test` nomme et joue les essais comme avant. Un nouvel essai va dans le fichier du sujet le plus proche.
- [x] Les méthodes de `MainWindow` sont réparties par sujet dans treize fichiers `src/ui/mainwindow*.cpp`.
      Le plus long à compiler a pris 18 s, contre 116 s pour le fichier unique lors de la reprise du 27 décembre.
      Ces durées concernent les fichiers pris séparément, sur la même machine.
- [x] Peinture et filtres, série 312. Densité − et + en tons moyens sur une couche, en mode Masque et en gris 16 bits
      (#33247, #33508), refus à plusieurs calques comme la Forme d’historique (#33526, #33975), pression de la Gomme
      avec Maj (#28526), modes du Crayon (#28572). Onde par script (#32483), amplitude d’Ondulation océanique (#31706),
      réinitialisation du Flou de forme, Correction de l’objectif selon le mode et la profondeur, y compris par lots.
      Masque de réglage et Galerie d’effets de flou (#30210), Supprimer les franges à 1 px et Marionnette avec sélection (#31167).
- [x] Sélections, tracés et objets, série 312. Lasso sans pixel sélectionné à plus de 50 % (#34064), contours progressifs
      qui débordent du document (#29268), Plume en couleurs indexées (#33443), Sélection directe (#33483, #33499),
      taille des courbes (#33438), Plume libre (#33952), Maj et Alt des formes en mode Tracé (#33423).
      Conversion des réglages et groupes écrêtés (#30215), Coller en place entre documents (#29679), Cadre (#33938, #33951),
      objets dynamiques incorporés vides (#30024), Couleurs NTSC sans descripteur dans un PSD.
- [x] Texte, série 313. Nouveau style de caractère (#27573), marques, menu et historique des styles de paragraphe
      (#31484, #31500, #31558). Collage d’attributs et libellé d’Annuler (#28245, #28249), OpenType à plusieurs calques
      (#32340, #32344), lissage, taille du texte de paragraphe par Alt + glisser, glyphes sans caractère (#30302),
      texte déformé (#32426, #32433) et orientation du masque de texte (#34015).
- [x] Calques et interface, série 313. Intervalles égaux sans magnétisme à 100 % (#28342), répartition de calques liés
      (#30479), masque vectoriel de l’arrière-plan, nom de la commande Supprimer, création des calques vidéo et ordre du menu.
      Confirmation avant suppression d’un motif, menu d’Isohélie, Échap pendant l’échelle basée sur le contenu.
      Préférences au lancement (#29434), grands onglets, format des pixels dans le titre, pastilles Lab, aide de la Main,
      grilles des pointes, ordre des formats d’Enregistrer pour le Web et Maj + Tab en plein écran.
- [x] Contrôles du 27 décembre 2026 sous Linux, après découpage et séries 312 et 313. Les 507 essais du cœur et les
      1 265 essais d’interface (1 421 cas avec les variantes) passent, sans échec ni cas ignoré. Les essais hors écran
      isolent le thème de bureau. Les essais du disque de travail utilisent des fichiers temporaires et une mesure
      d’espace libre fixe. Les essais du cœur vérifient séparément la réserve et le manque de place.
- [x] Sélections et filtres, série 314. Le filtre dynamique Arbre garde la sélection de départ. Récupérer la sélection
      traite les couches et les vignettes de la même façon, y compris au rejeu d’une action. Ctrl + clic distingue
      un réglage ou un remplissage de son masque et une forme de son cadre (`loadSelectionAdjustmentAndFill`).
      Le rang du masque cliqué dans un masque composé est conservé dans une étape propre à Imagine (`loadSelectionComposedMaskAction`).
      Les huit filtres Multicouche préparent l’aperçu en arrière-plan et affichent les encres ensemble.
- [x] Actions et texte, série 314. Les actions enregistrent et rejouent « Sélectionner et masquer » et le texte peint
      en Bitmap ou en Couleurs indexées. Seuls les pixels sélectionnés à 50 % ou plus sont peints. Les espaces seuls
      ne créent pas de calque vide. Polices fixes et variables d’une même famille (graisse, chasse et inclinaison),
      césure en colonnes et noms Noto CJK dans les PSD.
- [x] Affichage et raccourcis, série 314. Marques individuelles du menu Afficher, ombres des plans de travail et choix
      du mode de fusion en transformation manuelle, y compris sur les calques liés par cette propriété.
      Sous Wayland, avec un compositeur virtuel et un canevas OpenGL actif, les contrôles de la Pipette, du texte,
      des plans de travail, du damier, des bordures, des onglets et du plein écran passent. Douze contrôles complémentaires
      passent sous X11 avec Xvfb, Openbox et OpenGL logiciel, dont les panneaux, la recherche et le retour du clavier au texte.
- [x] Contrôles de la série 314 sous Linux, le 27 décembre 2026. Les 507 essais du cœur et les 1 282 essais
      d’interface (1 441 cas avec les variantes) passent, sans échec ni cas ignoré. La reconstruction des deux
      polices d’essai donne des fichiers identiques. Les traductions et les dix pages de documentation se compilent.
- [x] Calculs des filtres, série 315, d’après les mesures de PhotoCraft (`ddaf9d7ebd` à `d91b3ffe44`) :
      - Sphérisation centrée sur le pixel du milieu (#32042), motif fixe d’Ondulation (#31797), Onde sinusoïdale (#32438) ;
      - Passe-haut en Lab 16 bits, milieu à 128/255 en a et b (#30324) ; Nuages en CMJN, encres mêlées (#30231) ;
      - Courbes de niveau selon le mode et la profondeur (#32261, #32262, #32264, #32266) ;
      - Soufflerie : traînées de Vent et Bourrasque (#32455), Décalage par lignes de la sélection (#32458) ;
      - Réduction du bruit : artefacts JPEG et netteté (#31741), couleur atténuée (#31786) ;
      - Halo : débordement entre 200 et 300 % (#30723) ; Flou de tracé : traînée égale et Atténuation (#31518, #31519) ;
      - Correction de l’objectif : sens de la perspective horizontale (#30698) ; Plage de couleurs : groupes localisés (#26955).
      Essais `testDistortionsMeasured`, `testWindMeasured`, `testTraceContourMeasured`, `testPathStreakMeasured`,
      `testLensFlareFlood`, `testReduceNoiseMeasured`, `testLensHorizontalPerspective` et `measuredFilterBoxes`.
- [x] Refus selon le document, série 316. Nuages par différence en Lab, sauf sur un masque ou une couche alpha (#30233) ;
      calques Négatif, Isohélie, Seuil et Courbe de transfert de dégradé en gris 32 bits (#28271) ; Goutte d’eau avec
      plusieurs calques choisis (#33407) ; Réduction du bruit en RVB 32 bits (#31762) ; Couleurs NTSC et TSL/TSI sur une
      seule couche, la première sur une couche alpha, la seconde sur un masque (#30256, #30244).
- [x] Calques et couches, série 316. Suppr supprime un groupe sans question (#30498) ; un calque tout verrouillé ne se
      supprime pas (#30489) ; Inverser reste dans un même groupe (#30466) ; Supprimer tous les calques vides garde le
      calque du dessus (#30025) ; Pixelliser › Forme grisée avec un texte (#30596) ; « Alpha N » tapé (#31819) ; noms de
      forme limités à 240 caractères (#31963). Essais `layerAndChannelRules`, `commandsRefusedByTheMode`,
      `filtersKeepDepth` et `testScripts`.
- [x] Peinture et sélection, série 317. Échap garde la sélection avec le Lasso et la Densité (#34073, #33502) et le trait de
      souris du Correcteur (#33996) ; touches de commande pendant un contour de Lasso (#34063) ; chiffres et exposition de
      la Densité (#33525) ; Différence en 16 bits (#34331) ; Egaliser retient son dernier choix et montre « … » avec une
      sélection (#30381, #30382). Essais `escapeDropsStroke`, `commandKeysDuringStroke` et `testBrushSpecialModes`.
- [x] Masques et presse-papiers, série 318. Sous-menu Masque de fusion grisé sans calque, avec plusieurs ou tout verrouillé
      (#30512), libellés courts (#30526) ; alerte de Copier et Couper sur une zone vide (#29664) ; un calque de réglage prend
      la cible à une couche alpha (#28270) ; grain neuf à chaque conversion en Bitmap (#31666). Le menu Calque grise
      Isohélie en Niveaux de gris 32 bits (#28271, oubli de la série 316). Essais `maskMenuAndClipboardRules`, `adjustmentLayerModes`.
- [x] Menus, boîtes et outils, série 319. Baguette magique refusée en Bitmap (#27202) ; Disposition et Masque de fusion sans
      un séparateur (#30469, #30531) ; Aplatir l'image garde les tranches des calques affichés (#30833) ; Contour du
      sous-tracé (#29331) ; Fusionner les couches dans l'ordre d'ouverture (#32095) ; point noir de l'épreuve sans objet en
      colorimétrie absolue (#27942) ; Entrée avec la Plume de courbure (#33412) ; clic glissé du Cadre (#33942) ; le panneau
      Motifs règle toujours le Tampon de motif (#31574). Essais `menuSliceAndWandRules`, `curvatureEnterAndFrameSlip`.
- [x] Formes et points, série 320. Une forme tracée avec le mode Masque ou une couche alpha pour cible la peint, sans calque
      (#33437) ; Transformation manuelle des points avec Suppression de point (#33464) ; clic droit de l'Ellipse sur un
      groupe, un objet dynamique ou un texte (#34022) ; Renommer le calque montre le panneau Calques (#28438). Essai
      `shapeIntoChannelAndRename`.
- [x] Texte et plans de travail, série 321. Un corps choisi (#34075) et des attributs collés (#28247) au point d'insertion vont
      à la frappe suivante ; un texte tout verrouillé grise Orientation (#32350) et répond par une alerte à Lissage et à
      OpenType (#32315, #32345) ; une taille va à tous les plans de travail choisis (#33254). Essai `typingStyleAndLockedText`.
- [x] Filtres, tracés et verrous, série 322 :
      - Autre : un voisin transparent n'assombrit plus le bord (#27887) ; Cristallisation : couleur du pixel du bord (#27669) ;
        Désentrelacement refusé en CMJN et en Couleurs indexées (#28024) ;
      - Couleurs indexées : Primaires et Web imposées rangées du blanc au noir (#29055) ;
      - Remplir le tracé refusé avec plusieurs calques, sans surface ou hors du document (#29258, #29259) ; Contour du tracé
        refusé avec les outils qui ne vont pas en 32 bits ou en Bitmap (#29339) ;
      - Répartir grisé par une position verrouillée (#30481), celle d'un plan de travail ne tenant que lui (#18157) ; Supprimer
        les calques masqués grisé par Tout verrouiller (#30491) ;
      - Échap garde le trait de Densité − (#33505) et la sélection avec la Goutte d'eau (#33404) ;
      - Petites capitales, Exposant et Indice au clavier (#28587) ; Masquer la vidéo modifiée (#30676).
      Essais `pathRefusalsAndTextShortcuts`, `escapeDropsStroke` et `core_test`.
- [x] Filtres et contenus d'objets dynamiques, série 323 :
      - Coordonnées polaires dans l'ellipse de l'image (#31638) ; Correction de l'objectif : une frange positive réduit la couche,
        et l'échelle automatique compte les trois couches (#30700) ; Contour lumineux ignore la couleur sous la transparence
        (#28832) ; Correcteur localisé en Similarité des couleurs sans la teinte d'un autre fond (#12585) ;
      - Rotation de l'image sans effet pendant une transformation (#30410) ;
      - un contenu enregistré dans son propre fichier y est écrit aussi (#27790) ; Point de fuite garde le Tampon et la grille,
        même annulé (#28919).
      Essais `turnsWaitAndContentsKeepTheirFile` et `core_test`.
- [x] Recadrage, série 324 : une proportion garde la largeur d'un cadre dessiné (#32932) ; le cadre d'une sélection garde sa
      forme tant qu'aucune proportion n'est choisie, et cache les pointillés comme un recadrage en attente (#27222). Essais
      `cropSelectionPreset`, `optionsBarDuringEdits` et `core_test`.
- [x] Tracés et texte, série 325 : « Sélection : Calques actifs / Tous les calques » fonctionne pour la Sélection de tracé et la
      Sélection directe (#13272, #33164) ; Coller les attributs de texte dans Edition › Collage spécial (#29697) ; Réinitialiser
      les caractères sans calque de texte vise le prochain texte (#32336). Essais `typingStyleAndLockedText` et ceux des tracés.
- [x] Cadres, pinceau et plans de travail, série 326 : « Lisser les indentations en étoile » pour un cadre polygonal (#33935), dont
      la proportion d'étoile se compte sur l'apothème (#13876) ; une
      pointe plate ou échantillonnée du Pinceau et de la Gomme garde son angle à l'écran dans une vue tournée, curseur
      compris (#28481) ; Format des pixels coche l'entrée dont le libellé montre le facteur (#32409) ; un calque d'un pixel
      copié reste sur un plan de travail d'un pixel (#34352). Essai `brushTipInRotatedView`.
- [x] Fichier › Enregistrer grisé tant que rien n'est à enregistrer, série 327 (#29977, #26071) : document neuf ou inchangé. Il reste
      possible quand une autre application a modifié ou supprimé le fichier, et une étape d'action enregistre toujours.
      Écart : une transformation, une saisie ou un recadrage ouverts comptent comme un changement même sans rien modifier.
      Essai `saveAsksWhenChangedOnDisk`.
- [x] Styles de texte et points d'ancrage, série 328 : Ctrl ou Maj + clic choisit plusieurs styles de caractères ou de paragraphe,
      que Supprimer (ou la touche Suppr) retire en une étape (#31492) ; Charger les styles de paragraphe… depuis un PSD ou un PSB
      (#31490) ; Suppression de point d'ancrage : le premier clic sur la forme active ne fait que montrer ses points, et un clic
      dans le vide les cache (#33484, #12769). Déjà conformes : purge du presse-papiers (#29695), rayon de Médiane d'une action
      (#30816). Après une suppression sur un tracé enregistré, le point suivant est choisi (#12769, série 402).
      Essais `characterStylesLoad` et `removedAnchorLeavesSegment`.
- [x] Formes, série 329 : après l'ajout d'un composant à un calque de forme, le cadre de redimensionnement de l'outil de forme
      n'entoure que lui, jusqu'au choix d'un autre calque (#34018). Essai `shapeBoxAndCorners`.
- [x] Calques de motif, série 330 : à ±90°, non liés, à 100 % et sans décalage, le motif tourne autour de son premier pixel et
      suit la parité de ses côtés, mesurée par PhotoCraft (#25836, #26332) ; les formes et les effets gardent la rotation
      ordinaire. « Charger les styles de paragraphe… » s'enregistre aussi dans un script. Essais `testPatternQuarterTurn` et
      `panelCommandRows`.
- [x] Texte, série 331 : espacement des mots, des lettres et des glyphes par paragraphe (#29156), réglé dans la boîte Justification
      du panneau Paragraphe, gardé par `.imagine`, PSD (EngineData et Txt2) et `imagine-cli`. Essais `paragraphSpacings` et
      `testPsdFixtures`.
- [x] Charger les styles de texte par défaut, série 332 : pour les noms que le document a déjà, une question par sorte de style,
      Remplacer, Ignorer ou Annuler (#28285). Une action qui joue garde ceux du document. Essai `defaultTypeStyles`.
- [x] Menu OpenType, série 334 : avec plusieurs calques choisis un par un, ses lignes suivent le premier choisi (#32342). Essai
      `openTypeByLanguage`. Déjà conforme : réglages de paragraphe au point d'insertion (#31457).
- [x] Plume libre, série 335 : en mode Forme, un trait parti d'un bout de la forme ouverte la prolonge (#33954). Essai
      `freeformContinuesShape`.
- [x] Ponctuation marginale romaine, série 336 (#31472, avec ses quatre relectures) : `ParaStyle::hangingPunctuation`, fichiers
      `.imagine` et PSD (« Hanging »), lignes et colonnes d'un cadre, césure, justification, menu du panneau Paragraphe (PhotoCraft
      n'a que la commande). Essais `hangingPunctuation` et `testPsdFixtures`.
- [x] Boîte de Transformer en cas de dépôt, série 337 : Annuler et Rétablir en reprennent les pas au lieu de l'abandonner, et ne
      touchent jamais au document (#33337). Essai `contentMoveTransform`.
- [x] Copier sans sélection, série 338 : les calques sélectionnés se copient entiers et Coller les recrée, avec leur nom, leur opacité,
      leur masque et leurs styles (#29629, #2478, #2670), « Dupliquer le calque » pour un calque de pixels ou de texte (#29650). Coller
      dedans et dehors les refusent (#29692). Collé dans son document sans sélection, un calque ou des pixels vont au milieu de la zone
      de travail quand elle est entière à l'écran (#29661) ; d'un plan de travail à un autre, à la même place (#8788). Essai
      `copyWholeLayers`.
- [x] Copier sans sélection avec un masque ou une couche ciblés : le masque ou la couche entiers, valeur de départ comprise (#2928),
      série 361, essai `copyWholeMask`. Pour un masque de fusion, seulement s'il est montré (#22344, série 458).
- [x] Série 362 : outil Comptage sans groupe, où la couleur et les tailles créent le premier en une étape (#33358, essai `countFirstGroup`) ;
      un outil de forme trace par-dessus les poignées d'une forme masquée ou tout verrouillée (#33963, `shapeBoxAndCorners`) ; Correcteur
      refusé avec plusieurs calques, Alt + clic excepté (#33978) ; Taille du texte de paragraphe, de 0 à 300000 px, dont chaque saisie
      refusée alerte sans fermer la boîte (#29450, `paragraphSizeAlerts`).
- [x] Série 363 : Options de style de caractère dans une boîte à trois pages, qui modifie une copie : Aperçu, OK en une étape,
      Annuler, Alt pour Réinitialiser (#28050, #28051, essai `textStylesPanels`). Un nouveau style n'ouvre plus ses options.
      Écart gardé : pas d'aperçu pendant une saisie de texte, dont le calque appartient à l'éditeur ; OK l'applique.
- [x] Série 364 : Flamme, Cadre photo et Arbre grisés sur un groupe (#30208, `renderArt`) ; Déformation de la marionnette sur un texte, qui
      demande d'abord à le pixelliser (#29675, `puppetWarp`) ; entrées OpenType d'un texte sans langue comparées à tout ce que la police
      sait faire (#32343, `openTypeByLanguage`).
- [x] Série 365 : Forme d'historique, dont un trait à Maj + clic après Annuler part du dernier trait qui reste (#33985, `lineAfterUndo`).
- [x] Série 366 : sur un ton direct ou une encre de Multicouche, le noir est l'encre pleine pour le Pinceau, le Pot de peinture, Remplir,
      Contour et les formes (#28466, `spotPaintTone`).
- [x] Série 367 : dans « Les indispensables », Glyphes s'ouvre depuis sa propre icône, sous les autres ; ailleurs, en fenêtre flottante
      (#30298, `glyphsIcon`).
- [x] Options de style de caractère : la page OpenType règle dix fonctions, série 439 (`styleOpenType439`). À voir sur un écran.
- [ ] Ponctuation marginale : un `.imagine` d'avant la série 336, tiré d'un PSD qui l'utilisait, ne la retrouve pas. PhotoCraft sait
      que le réglage manque ; ici rien ne le distingue d'un réglage ôté par l'utilisateur.
- [x] Espacement des mots sur chaque espace d'une suite, série 422, essai `wordSpacingEachSpace420`.
- [x] Un PNG incorporé reste un PNG après modification de son contenu, tant qu'un PNG en garde tout ; sinon le contenu prend
      l'extension d'Imagine (#27006), série 326. Essai `turnsWaitAndContentsKeepTheirFile`.
- [x] Variantes contextuelles allumées par défaut, leur arrêt étant enregistré dans `.imagine`, PSD et ATN (#32338), série 333. Essais
      `testPsdFixtures` et `contextualAlternates`.
- [x] Couche alpha ou mode Masque ciblé, série 339 : la barre d'options des formes montre Pixels, les poignées et le prélèvement
      par Alt du calque de forme s'effacent (#33437). Essai `shapeIntoChannelAndRename`.
- [x] Ellipse en mode Tracé, série 340 : la dernière ellipse du tracé de travail a un cadre à huit poignées, « Transformer le tracé »
      (#34025). Essai `workEllipseBox`.
- [x] Affichage › Comparer avec l'original, série 341 : l'image ouverte à gauche d'une ligne, la courante à droite (#28252). La
      géométrie suit par une homographie gardée dans chaque état (`Document::fromOpened`). Essais `compareWithOriginal` et
      `compareFollowsCanvas`.
- [x] Affichage › Afficher le calque actif seul, série 342 : l'image ne montre que lui, ses groupes et la base de son écrêtage, sans
      étape ni changement du document (#9705). Essai `showActiveLayerOnly`.
- [x] Lasso, série 342 : un geste qui ne laisse rien de sélectionné le dit (#34060). Essai `lassoFoundNothing`.
- [x] Petits écarts, série 343 : 16 et 32 bits/couche grisés en Couleurs indexées, 32 bits en CMJN et en Lab (#25415) ; un rectangle
      ajouté avec Maj ou Alt s'appelle « Outil Rectangle » dans l'historique (#25591) ; Nouveau calque de remplissage › Dégradé prend la
      méthode Lisse (#27124) ; un nom de composition de calques s'arrête à 64 caractères (#30505) ; après un choix dans
      Protéger, Entrée valide l'échelle basée sur le contenu (#30932). Essais `depthsByMode`, `gradientsPanelActsOnTheLayer` et
      `shapeTools`. Déjà conformes : #27071, #27162, #29993, #30295, #30375, #30657, #30729, #31485, #33252, #33992. Sans objet
      dans Imagine : #26778 et #28159 (boîtes modales), #29368 (pas de fichier .raw sans en-tête).
- [x] Série 344 : Coller les attributs de texte prend aussi l'alignement, les retraits, les espaces et la césure du paragraphe
      (#28246), essai `pastedParagraphAttributes` ; Antipoussière agit en entier sous un contour progressif (#29533), essais
      `testMaskHardened` et `dustUnderSoftSelection` ; un nouveau style de paragraphe naît vide hors de la saisie (#31487), essai
      `textStylesPanels` ; Dernier filtre pixellise un texte sans question, dans son étape (#30213), essai `filterOnTextLayer` ;
      courbes de Densité − en RVB 32 bits (#33513). Déjà conformes : #26966, #27603, #29528, #31168, #31390, #33277.
- [x] Série 345 : un clic droit sur une case de la barre d'outils choisit aussi son outil (#28433), essai `rightClickPicksTheTool` ; Isohélie a ses onglets Réglage et
      Masque dans Propriétés (#25888), essai `propertiesAdjustmentMask` ; le rectangle de zoom fait défiler la vue au bord (#28540),
      essai `edgeScrolling` ; « Réorganiser les couches » dans l'historique (#27566) ; « Rayon du contour progressif » (#27217) ; ordre
      du menu Calques vidéo (#30679). Déjà conformes : #26983, #27488, #28250, #28269, #28356, #29108, #30033, #30374, #30468,
      #30513, #30518, #30529, #30659, #30741, #30766, #31179, #31673, #31775, #32010, #32102, #32895.
- [x] Série 346 : « Ne plus afficher » sur la question de Purger (#29699), essai `purge` ; couleurs du damier et des couleurs non imprimables
      (#25991, #25992), essai `checkerboardPreference` ; un nouveau Biseautage part de 7 px et 50 % (#25679), les styles fournis gardant
      leur relief ; Vert émeraude profond (#25858) ; « Conserver la luminosité » du Filtre photo survit à Réinitialiser et passe aux
      calques suivants (#25847, #25850, #25857), essai `photoFilterMenu` ; marqueur d'échelle : boutons radio, noms, sélection retirée,
      grisé en Bitmap et Couleurs indexées (#25872, #25873, #25880, #25883) ; triangles des cases de la barre d'outils seulement sans
      l'ouverture au survol (#28431), essai `toolGroupsOnHoverPreference` ; un nouveau groupe prend le numéro après le plus haut
      « Groupe N » (#25801), essai `nextGroupNumber` (Associer les calques aussi, là où PhotoCraft prend le premier libre sans l'avoir
      mesuré). Déjà conformes : #25535, #25717, #26630, #27019,
      #27118, #27919, #27933, #28002, #29513, #29743, #29999, #30692, #31237, #33281, #33536. Galerie de filtres (#28812, #28837, #28842,
      #28843, #28845, #28855, #28859, #28874) : Imagine garde ses réglages, relevés sur Photoshop.
- [x] Série 347 : fichiers récents numérotés depuis 0 (#25912) ; ordre et petits damiers des couleurs de la grille (#25986), essai
      `checkerboardPreference` ; unités de texte Pixels, Points, Millimètres (#26004), essai `typeUnitPreferences` ; l'arrière-plan
      nommé dans l'onglet seulement parmi d'autres calques (#27816), essai `tabTitleBackground` ; étape « Modifier le calque de
      remplissage de couleur » (#26632) ; Remplacement de couleur : la pipette simple change le premier plan (#26050), la case montre
      le milieu des couleurs ajoutées (#26056), Résultat règle la luminosité par simple différence (#26051), Tolérance et Couleurs
      localisées retenues (#26053), essais `testReplaceColorSamples` et de la pipette ; nouveau plan de travail au-dessus du calque
      actif (#25786) ; espaces ôtés autour du nom d'un groupe (#25802) ; champ Nom de Style de calque (#14852),
      essai `layerStyleName`. Déjà conformes : #25453, #25460, #25628, #25719, #26047, #26066, #26688, #32201, #33188,
      #28974, #29985. Sans objet : #25909 (pas de choix de casse pour l'extension).
- [x] Série 348 : Alt + glisser de l'outil Texte trace le cadre depuis son centre, en carré avec Maj, et la boîte de taille en garde le coin
      (#29444), essais `typeMoveWhileTyping` et `typeEditCommands` ; le Correcteur oublie sa ligne après Annuler (#33993), essai `lineAfterUndo` ;
      Isohélie refusée en 32 bits, sur un calque de pixels masqué ou vide (#25893) ; le bouton Mode d'affichage montre le mode en cours
      (#32060). Déjà conformes : #26943, #27066, #27201, #28319, #28497, #28512, #29005, #29510, #30579, #30742, #31282. Sans objet : #25940
      (rien ne s'écrit dans les métadonnées). Vibrance dans Propriétés garde deux lignes (#28977) : les libellés français ne tiennent pas
      sur une seule.
- [x] Série 349 : l'Adoucissement des outils de sélection prend les dixièmes de pixel, et glisser sur son libellé avance d'un pixel par
      point (#27212), essais `selectModify` et `defaultToolPresets` ; Nouveau groupe grise ses modes sans effet en Lab 8 bits et RVB 32 bits
      (#25804) ; un rectangle, une ellipse de sélection et une forme que l'on trace ne s'aimantent plus au centre du document, ni une
      sélection à ses bords et aux calques (#32904, #16862), essai `shapeDrawSnap` ; le Remplacement de couleur refuse plusieurs calques de
      pixels choisis (#33324). Déjà conformes : #14858, #14860, #25812, #25813, #27091, #27209, #27711, #27726, #27766 (le sélecteur
      s'ouvre dès l'appui), #27926, #29007, #29977, #31574.
- [x] Série 350 : Densité − en gris 8 bits et sur un masque de fusion suit ses courbes mesurées à toute gamme et toute exposition
      (#33510) ; Densité + refuse plusieurs calques choisis (#33250) ; Transformation manuelle bilinéaire en niveaux de gris 32 bits
      (#28958) ; Calque › Masque vectoriel grisé sur une forme et sur un fond de couleur unie masqué (#30656) ; Nouvel espace de travail
      propose le premier nom libre (#29128). Déjà conformes : #30511, #32929, #33085, #34074 (la sélection ne sort pas du canevas).
- [x] Série 351 : les outils de forme partent d'un contour noir de 1 px, et les trois plumes gardent le leur, éteint au départ
      (#31020). Des réglages déjà enregistrés gardent leur contour ; Réinitialiser l'outil donne le nouveau.
- [x] Série 352 : une couche alpha devenue ton direct, ou l'inverse, garde le gris qu'elle montre (#23040), essai `spotChannelOptions` ; le bouton
      du masque de la barre des tâches montre un masque barré tant que le masque agit (#29092) ; la question de la réinitialisation à la
      fermeture (#26475). Déjà conformes (lecture du code) : #27042, #27132, #29323, #31464.
- [x] Série 353 : les retouches successives d'un calque de réglage ne font qu'un état d'historique (#25854, #25613), un préréglage ou Auto (Courbes)
      gardant le sien, essai `adjustmentLayers` ; Rapprocher et Eloigner avancent d'une rangée, entrent dans un groupe ouvert et en sortent au
      bout, seuls ou à plusieurs, et un filtre passe tout un groupe d'écrêtage (#27087), essais `testArrangeSeveral` et `testClipGroupRules` ;
      une répartition sans déplacement, ou avec un calque vide, fait une étape (#30488), essai `testAlign`.
- [x] Série 354 : Nouveau, Dupliquer et Renommer un style de paragraphe ne font plus d'étape, et Annuler ne rend pas un style utilisé qu'on a
      supprimé (#31560) ; un nom de style de caractère vide ou déjà pris est refusé avec un message (#28056), essai `paragraphStyleStates` ;
      « Tout verrouiller » grise Convertir en objet dynamique, Rééditer le lien au fichier et Remplacer le contenu, aussi sur une copie du même
      contenu (#26177), essai `layerMenuStates`.
- [x] Série 355 : une couche alpha en « Zones sélectionnées » garde le gris qu'elle montre, noir où c'est sélectionné ; mémoriser et récupérer la
      sélection l'inversent, comme le passage de zones masquées à zones sélectionnées (#17641), essais `testChannels` et `channelsReorderAndNew` ;
      quitter le mode Masque remontre la seule couche d'une image multicouche (#28415). Déjà conforme : #26360.
      Un fichier .imagine d'avant la 0.45 qui a une telle couche la récupère inversée : la case Inverser de Récupérer la sélection la rend.
- [x] Série 356 : peindre sur un texte, une forme, un remplissage ou un objet dynamique demande de pixelliser avec tous les outils qui
      peignent, le Pot de peinture, la Gomme magique et Yeux rouges ; avant, seul le Pinceau posait la question et la Gomme changeait les
      pixels d'un texte resté modifiable. L'étape s'appelle « Pixelliser le calque » (#12888, #17562, #27756). Le Dégradé classique
      refuse un texte et un objet dynamique (#12016), Retirer ignore un texte (#12553). Essai `paintToolsAskToRasterize`.
      Transformation libre du tracé et Transformation du tracé prennent le tracé choisi dans le panneau Tracés avec tout outil ; l'échelle
      basée sur le contenu et la Déformation de la marionnette sont alors grisées (#29673), essai `panelPathFreeTransform`.
- [x] Série 357 : Personnaliser la barre d'outils a la rangée « Afficher » (bouton « … », couleurs, mode Masque, mode d'affichage), que la
      barre suit tout de suite, et ses drapeaux dans les fichiers .tbr (#28257), essai `toolbarShowRow` ; Maj garde un segment tiré sur l'axe ou
      la diagonale (#33465), et Suppression de point d'ancrage tire un segment droit (#12767), essai `shiftDragsSegmentOnAxis`. Déjà conformes : #28365, #26519. Le cinquième bouton, Ajouter ou générer des images, n'existe pas ici.
- [x] Série 358 : espace de travail Outils de base, avec une barre d'outils à lui ; celle des autres espaces attend et revient (#27197), essai
      `coreToolsWorkspace`. Écart : l'icône Compositions de calques reste à côté d'Historique et d'Actions. Nom français déduit de l'anglais.
      Courbes de niveau : un niveau hors plage donne le plus proche et une alerte au nom du filtre le dit (#32272) ; Entrée sur une liste ou une
      case de Remplir valide la boîte, déjà conforme (#27857) ; essai `fillEnterAndContourRange`.
- [x] Série 359 : avec « Calques actifs », un clic de Sélection de tracé sur la forme d'un autre calque désélectionne le tracé du calque actif :
      contour, boîte et pastilles cachés, lignes de tracé du menu grisées (#27735), essai `otherShapeClickDeselectsPath`.
      Largeurs fractionnaires cochée dès qu'un calque de texte choisi l'a (#29630), essai `fractionalWidthsOfSelectedTexts`.
      Déjà conformes : le corps dans une boîte sur plusieurs textes (#25390), les champs d'une boîte déformée (#28330).
- [x] Série 360 : élan de l'outil Main : la vue lâchée en mouvement continue et ralentit, sauf quand toutes les fenêtres défilent (#32944, #32982, #32983) ;
      préférence « Activer le panoramique par balayage » (nom français non vérifié), essai `handFlickGlides`.
      PSD : un style de paragraphe garde sa police, son corps, sa couleur et ses autres formats de caractères (#31481) ; une fonction OpenType
      coupée dans un texte ne revient plus par son style ; essai `testPsdParagraphStyleCharacters`. Le style de paragraphe de base n'est
      toujours pas dans le fichier.
- [x] Série 368 : les menus de fond et de contour (Cadre, formes, Propriétés, barre des tâches) montrent les nuances du Nuancier (#33937, essais
      `frameToolLocksAndStroke` et `shapeFillPaint`). Les couleurs récentes de PhotoCraft n'y sont pas : Imagine n'en garde pas la liste.
- [x] Maj pendant le glisser d'un point d'ancrage avec la Sélection directe : retenu sur 45° (PhotoCraft #5475)
- [x] Dégradé classique sur un objet dynamique : bouton En savoir plus dans l'alerte (PhotoCraft #12584).
- [x] Maximiser la compatibilité PSD : la question a « Ne plus afficher » (#25904), série 445. Écart voulu : le départ reste
      Toujours, PhotoCraft part de Demander.
- [ ] Couleur choisie en Lab hors du sRVB : le Crayon et Remplir la posent telle quelle dans un document Lab 8 ou 16 bits
      (#28551) ; le Pinceau pose encore la plus proche en sRVB, comme PhotoCraft.
- [x] Afficher le calque actif seul : le Navigateur ne montre que lui, pendant une transformation aussi, série 368 (`showActiveLayerOnly`).
- [x] Comparer avec l'original : Zoom, Main et Fermer la comparaison remplacent la barre d'options, série 369 (`compareWithOriginal`).
- [x] Comparer avec l'original : les styles et les textes de l'original sont refaits à la nouvelle taille (#28255).
- [x] Comparer avec l'original : les états d'un historique enregistré gardent leur géométrie (bloc `FROM`), série 422, essai
      `compareInStoredHistory`. Un fichier d'avant n'en a pas.
- Contrôle avant publication de la 0.47.0 : 1821 essais ui et 542 essais du cœur ; 2504 essais (interface et cœur) sous AddressSanitizer et UBSan : un
  seul défaut, dans deux essais qui relisaient un PSD libéré, corrigé ; cinq délais dépassés, réussis une fois rejoués. ThreadSanitizer : 535 des
  542 essais du cœur sans conflit ; les sept autres touchent à ce que l'outil ne suit pas (PDFium, `longjmp` de libjpeg, `mremap`, mémoire mesurée).

### Version 0.46.0

- [x] Nouveautés de PhotoCraft jusqu'à be38fb56c6, série 287 :
      - outil Déplacement avec une sélection : dehors, il choisit et déplace les calques entiers et la sélection (#27053) ;
      - Calque par Copier d'une forme entière (#27743), copie numérotée qui continue le compte (#32914) ;
      - saisie d'un texte : clavier rendu après un clic (#33033), commandes sur le calque grisées (#32918) ;
      - outil Plan de travail : plan verrouillé (#33171), calques au clic droit (#33167, #9951) ;
      - Pipette : liste « Échantillon » (#32943, #32953) ; Retirer refusé en Couleurs indexées (#32973) ;
      - rangée, colonne et rectangle qui ne laissent rien (#33061) ; Bitmap au plus proche (#28980) ;
      - Effacer le style de calque et ses options de fusion (#30517) ; étoiles de Rechercher une police (#29862) ;
      - documents faits par une commande non enregistrés (#29212) ; noms d'historique (#30570, #31859, #26923, #29021).
- [ ] Clavier rendu au texte après un clic ou une boîte sous Windows. Vérifié sous Wayland et X11 avec `typingTakesKeysBack` (séries 287 et 314).
- [x] Nouveautés de PhotoCraft jusqu'à eea83cb681, pixels et peinture, série 288 :
      - Maj + clic après Annuler : une seule touche (#33044, #33103, #33271) ; inclinaison du stylet (#28524) ; Échap garde le trait (#33021) ;
      - Baguette magique : la couleur sans l'opacité (#33312) ; Correcteur près du bord (#33232) ; Retirer sous la seule pointe (#9987) ;
      - Déplacement basé sur le contenu et transparence (#33098) ; Densité + (#12659, #12676) ; Trouver les contours (#33286) ;
      - Tons foncés/Tons clairs à grand Rayon (#26557) ; Correspondance de la couleur (#25763) ; Étendue du Contour d'un biseau (#25685) ;
      - Camera Raw hors plage refusé (#27257) ; chiffres de la Forme d'historique artistique (#31978) ; boîte Bitmap (#28997) ;
      - Motif en Bitmap et Couleurs indexées (#25811) ; formes prédéfinies (#28237, #28239, #27447).
- [x] Écarts avec PhotoCraft, série 291 :
      - Baguette magique et Pot de peinture : région entière et 8 voisins adoucis sur 216 niveaux (#11776), bord doux d'un effacement
        repris par le Pot (#11354). Essai `testWandFringe` ;
      - Échap abandonne le trait en cours, sans étape d'historique, sauf au Pinceau et à la Gomme sans accumulation et au Crayon à la souris, et à la
        Forme d'historique artistique. Essais `escapeDropsStroke`, `escapeKeepsPendingHealing` ;
      - jeux d'outils prédéfinis de PhotoCraft : un outil inconnu est sauté et nommé. Essai `toolPresetFiles` ;
      - Pinceau mélangeur calculé en flottants, sélection appliquée une fois au trait. Essai `testMixerSelectionOnce` ;
      - menus courts du calque d'index transparent et des arrière-plans Bitmap et Multicouche (#20029, #18165). Essai `bareLayerMenus`.
- [x] Nouveautés de PhotoCraft jusqu'à b729d1577c, pixels, filtres, peinture et sélection, série 309 :
      - valeurs mesurées : Passe-haut (#30321), Couleurs NTSC (#30254), Flou optimisé (#31992), Extrusion (#29794), Onde (#32439, #32443), Nuages (#30230),
        Maximum et Minimum (#30886), Flou de rotation (#32081), Etalement (#28520), Ondulation océanique (#31706), Teinte/Saturation en 8 bits ;
      - Correspondance de la couleur, Intensité et Neutraliser (#25759, #25762) ; Couleurs indexées depuis un gris (#30433) et son cache ;
      - Correction de l'objectif (#30697, #30704, #30705) ; Translation (#31290, #31292) ; Solarisation en Lab (#30264) ; Point de fuite grisé (#32371) ;
        curseurs de huit filtres ; Mezzo-tinto (#30877) ; valeurs de script hors plage (#30889, #27337, #27718, #32145) ;
      - Densité −, Protéger les tons (#12680) ; Correcteur, modes de fusion (#33968) ; Crayon (#28558, #33047, #33053) ; Échap garde le trait (#33987, #33096) ;
        Intensité par outil (#33405) ; Forme d'historique artistique (#31194) ; Pipette (#32942, #28261) ;
      - Lisser (#32005) ; Mémoriser et Récupérer la sélection (#31815, #31820) ; Arbre (#32287) ; Flamme (#33463) ; contour progressif et Taille de l'image (#33667) ;
        réglages automatiques refusés (#30439) ; Rogner et redresser à plusieurs calques (#29953).
- [x] Arbre sur un objet dynamique garde le cadre de la sélection à la création (#32287, série 314). Essai `smartTreeSelection`.
- [x] Sans sélection de départ, Soustraire et Intersection chargent toute la couche (#19599, série 314). Essais `loadSelectionWithoutSelection` et `loadSelectionThumbnails`.
- [x] Nouveautés de PhotoCraft de `a12052bcfc` à `b729d1577c`, interface, série 310 :
      - calques masqués supprimés sans perdre le choix (#30500), style refusé sur un calque verrouillé (#32107), nouvelle forme au-dessus
        des calques choisis (#33468), états du menu Calque (#30597, #30546, #31773, #30550, #31333), ombres tournées avec l'image (#30409) ;
      - points d'ancrage et sous-tracés (#33081, #33386, #33463, #33124, #33970, #33961, #33236), Échap de la Plume libre (#33955),
        Transformer à nouveau après une rotation (#29730), barre des tâches de la pièce déposée (#33101) ;
      - dernière ligne de Tout justifier avec tabulations, couches de ton direct (#31188, #32123), importation refusée en Bitmap et en
        Couleurs indexées (#30967), Couleurs NTSC mesurées et lues des PSD (#30258), espaceurs Web (#28224) ;
      - couleur et bordure par mode d'affichage (#25948), paramètres prédéfinis de Nouvelle disposition de repères, Alt + clic sur un
        repère (#29718), mesures et Ajuster grisés sans cible (#30790, #32389).
- [x] Extras décoché dans Affichage › Afficher. Chaque marque suit son élément, y compris pendant l’Aperçu du motif (#18536, #31972, série 314). Essai `guidesAndSnap`.
- [x] Bordure « Ombre portée » des plans de travail, y compris en vue tournée. Essai `artboardDropShadow` avec Qt et OpenGL (série 314).
- [x] Pot hors du RVB 8 et 16 bits : l'alpha compte dans la tolérance, et l'écart de couleur est celui d'une seule couche (#17733, #17739), série 311. Essai `testWandFringe`.
- [x] Remplir, « Couleur… » : les valeurs Lab ou CMJN choisies dans la boîte s'écrivent telles quelles (#25356), série 306. Essai `fillWritesThePickedValues`.
- [x] Zoom de 0,1 % à 12 800 %, avec les paliers de Photoshop (craft-libs, `canvas/zoom.rs`) : le petit côté du document garde deux pixels à l'écran, série 306.
- [x] Couleurs Lab ou CMJN choisies : leurs valeurs exactes reviennent à la session suivante, série 311. Essai `pickedInksComeBack`.
- [x] Point de fuite, Nouveau calque : une image collée seule se voit sous les calques du dessus, comme OK la compose, série 311. Essai `vanishingPoint`.
- [x] Calque d'index transparent : verrous d'un arrière-plan, jamais masqué (#20026) ; ligne « Index » en italique (#16763), série 305.
- [ ] À vérifier avec un vrai stylet : Échap pendant un trait (série 291).
- [ ] À vérifier sur un écran : ligne Maj + clic avec un vrai stylet (série 288).
- [x] Nouveautés de PhotoCraft jusqu'à eea83cb681, série 289 :
      - calque masqué : Couper, Effacer, Remplir, Contour et filtres grisés (#10476, #27088) ;
      - Dupliquer le calque libère les calques écrêtés au-dessus (#32898) ; Fusionner les calques visibles avec un seul (#30583) ;
      - nouvelle couche aux derniers réglages validés (#27561) ;
      - Pipette hors de l'image (#28261, #32951), sur un masque ou une couche (#32957, #32967) ;
      - tracés : point supprimé (#33144), points transformés (#33087), Rotation et Symétrie (#29734), Alt + clic du panneau (#29278) ;
      - coin libre d'une forme (#33299) ; barre d'options du Dégradé (#32948) ; axes d'une police quittée (#27104, en partie) ;
      - contour d'une sélection sans les extras (#21684) ; Tout sélectionner (#31841, #10258) ; nuancier en bichromie (#28507) ;
      - dossier de départ sur un partage réseau éteint ; action « Calque par Copier » avec un nom, une opacité ou un mode.
- [x] Graisse, chasse, inclinaison et italique des familles mêlant polices fixes et variables (#27104, série 314).
      Essai `mixedFontAxes` dans les deux ordres d’installation, avec deux polices minimales fournies.
- [x] Pipette hors de l’image, avec OpenGL sous Wayland. Essai `eyedropperOutside` (séries 289 et 314).
- [x] Restes, série 290 : commandes Image lentes en tâche de fond (#30071) ; colonne Calques à 208 pixels, en-tête empilé, 30 pixels de documents au moins (#28299) ;
      défonce, « Transparence crée la forme » désactivée et filtres masqués limités à leur zone, au bit près. Essais `wholeDocumentApart`, `applyImageApart`,
      `testKnockoutsAndFiltersCostTheirArea`, `docksLeaveAStrip`.
- [x] Exposition et Contraste de Lumière, filtres à somme glissante, Flou de surface et courbes de fusion limités à la zone que
      montrent les masques, série 445.
- [x] Autre (noyau), Dispersion et Flou de l'objectif limités à la zone que montrent les masques, série 447 (3 à 4 fois plus
      rapides avec un petit masque). Lumière mesure toute l'image par définition : seule sa dernière étape est limitée.
- [x] Courbes de fusion limitées à la zone montrée, aussi sur un fond à demi transparent et en Lab, série 448 (3 à 4 fois plus
      rapides).
- [x] Filtre dynamique avec courbes de fusion : ne coûte que la surface du calque ; un pixel que le calque n'a pas touché reste au
      bit près, série 453.
- [x] Couches alpha, tons directs et mode Masque suivent Taille de l'image, recadrages, rotations et symétries, comme dans PhotoCraft (série 292) ; essais
      `testChannelsFollowImage`, `channelsFollowImage`.
- [x] En 8 bits, la forme d'un groupe en défonce suit les masques du groupe, comme en 16 et 32 bits (série 292) ; essai `testMaskedGroupKnockout`.
- [x] En-tête des Calques empilé, boîte de progression des commandes Image (série 290) : vus sur un écran X11, série 455.
- [x] Nouveautés de PhotoCraft jusqu'à 7fe3c25242, pixels et couches, série 293 :
      - changement de mode : réglages perdus, question en CMJN, Lab et 32 bits, choix gardé dans l'action (#28453, #28454) ;
      - Flou optimisé sans toucher à l'alpha (#31988) ; PBM en mode Bitmap (#31000) ; montage de 5 s (#32228) ;
      - dernière encre d'un Multicouche gardée (#28412) ; Pixelliser le style et Aplatir tous les effets (#30587, #30004) ;
      - Crayon en Produit sur plusieurs couches (#28564) ; gris du mode Masque et des couches alpha (#28220, #28221) ;
      - Gomme et Échap (#33097) ; Retirer sous un masque choisi (#32972) ; Dégradé classique verrouillé (#32954) ;
      - Densité sur tons directs et encres (#33245) ; Remplacement de couleur (#26054) ; Maximum en script (#30774) ;
      - fichiers d'image et calque vide (#29972) ; Options d'aperçu 32 bits dans les actions (#27409).
- [x] Paires de couleurs par cible (#2166, #17490, #28469), demandées le 26 décembre 2026, série 297 : une pour l'image et ses
      couches de couleur, une pour un masque, une couche alpha, un ton direct ou une encre, une pour le mode Masque. X, D, la
      Pipette et les panneaux agissent sur celle qui se voit ; la Courbe de transfert et Arrière-plan d'après un calque gardent
      celle de l'image.
- [x] Nouveautés de PhotoCraft jusqu'à 49e8d8b9f3, pixels et calques, série 295 :
      - Densité : passages cumulés, sélection partielle, Maj + clic, chiffres (#12681, #12664, #33522, #33261) ;
      - pointes rondes fines (#28482, #31954) ; Remplacement de couleur (#33306) ; Gomme d'arrière-plan (#33262, #33251) ;
      - effacement automatique du Crayon (#32220) ; peinture dans un groupe masqué (#33248, #33523) ; Pinceau de réglage (#31615) ;
      - Forme d'historique artistique (#32243) ; Échap (#33270, #33408, #28387, #33338) ; Retirer en attente (#33029) ;
      - filtres (#30223, #30327, #31758, #27284, #30251) ; calques de réglage selon le mode (#25658, #25615, #26555) ;
      - vidéo (#30672, #30673, #31250) ; noms des couches alpha (#31187) ; calques liés (#30580) ; ordre et groupes (#27025) ;
      - étapes nommées (#30866, #31665) ; Pixelliser le style (#30589) ; formes et motifs (#28241, #28352, #31613).
- [x] Nouveautés de PhotoCraft jusqu'à 49e8d8b9f3, tracés, texte et interface, série 296 :
      - tracés : Conversion de point (#33113, #33381), forme verrouillée (#33485), Suppr et sous-tracé (#33084), Plume (#27734,
        #27211), tracé de travail à peu de points (#29302), unités du Trait (#28400) ;
      - texte : touches d'effacement (#28593, #28596), attributs (#28244), Extras (#28589), points traditionnels (#26009),
        Transformation grisée (#29669) ;
      - Transformation manuelle : coins libres, point de référence (#28333, #28334), objet dynamique (#28340) ;
      - Déplacement : cadre (#28544, #28547), places de départ d'un groupe (#28346) ; plan de travail (#33160) ; correcteur sous
        verrou (#33323) ;
      - volet de recherche ancré (#26535, #26539, #26540, #26534, #26538, #26896), Tab dans le nom d'un calque (#28444),
        Réinitialiser les filtres photo (#25851).
- [x] Restes du todo, série 301 :
      - toutes les encres d'un Multicouche ciblées ensemble, avec leur paire de couleurs (#28469, #19850, #17479, #17684) ; Flou par moyenne et sept autres
        filtres sur toutes les encres (#27246) ;
      - Rechercher les couleurs claires et foncées (#28043) ;
      - Tout fermer et Quitter redemandent après Annuler dans Enregistrer sous (#29996) ; nom du style dans l'action (#32111), écrite
        comme l'évènement de Photoshop dans un `.atn` ; coller avec toutes les encres d'un Multicouche ciblées fait un calque ;
      - Informations en mode Masque (#17797) ; préréglage gardé d'un plan de travail (#31352) ; Utilisation de la mémoire (#25957) ;
      - Sélectionner et masquer lu dans un `.atn` (#31892) ; conversions en attente d'un profil de travail muet.
- [x] Multicouche, aperçu des huit filtres en arrière-plan. Essais `liveInkPreview` et `liveInkFilterDialogs` (série 314).
- [ ] Multicouche, calques posés sur les encres, comme PhotoCraft, au lieu des encres imprimées sur
      les calques (le rendu des `.imagine` existants est en jeu) ; Remplir, Gomme et filtres sur un calque choisi.
- [x] Enregistrement de Sélectionner et masquer dans les actions au format de Photoshop. Les gestes de l’espace de travail
      et le ciblage explicite d’un masque restent des étapes propres à Imagine. Essais `testActionsAtn` et `recordSelectAndMask` (série 314).
- [ ] Appliquer le style dans un `.atn` : vérifier l'évènement `ASty` avec un fichier de Photoshop, et trouver la clé de « ajouter aux effets ».
      Les onze jeux livrés avec Photoshop 28.1.0 ont été lus en série 314. Aucune des 1 673 étapes ne permet de vérifier cet évènement.
- [x] Maximum et Minimum en Équerrage agissent déjà sur un pixel à 0,2 px. Contrôlé avec la boîte et Dernier filtre dans `filters` (#30889, série 314).
- [x] Nouveautés de PhotoCraft jusqu'à a12052bcfc, objets dynamiques, outils prédéfinis et interface, série 307 :
      - Convertir en objet dynamique : formes hors du canevas entières (#22093), dégradés, motifs et calques de filtre en place
        (`7b0cb97390`), essai `testSmartConvertBeyondCanvas`
      - Fichiers déposés : sur le plan de travail actif, en son centre (#22485), essai `dropOnArtboard`
      - Outils prédéfinis : jeux ajoutés sans numéro, doublons distingués (#28405, #25271)
      - Échap garde la sélection avec le Crayon et les rectangles de sélection (#33022, #33060) ; Rotation de l'image la retire (#30408)
      - Plume de courbure : aperçu de la courbe, Réinitialiser l'outil (#33411) ; Réinitialiser le paragraphe (#31471), essai
        `paragraphReset`
      - Zoom avant grisé au maximum (#32393) ; Calque par Couper grisé avec plusieurs calques (#30560) ; ordre du menu OpenType
        (`148417d863`)
      - Déjà là ou sans objet : événements de script (#26761), icône de l'outil Cadre (#33939), Maj + Ctrl + Suppr (#32807), liens
        relatifs (#12239, #32581)
- [x] Courbe en tirets de la Plume de courbure : vue sur un écran X11, série 455.
- [x] Nouveautés de PhotoCraft jusqu'à a12052bcfc, pixels, peinture, filtres et styles, série 306 :
      - Exposition, Vibrance et Filtre photo en niveaux de gris, profil Gray Gamma 2.2 (#14633) ; Remplir en Lab ou CMJN, couleur choisie exacte (#25356) ;
      - Pinceau mélangeur, la charge suit le chemin parcouru (#13158) ;
      - Lueur externe, contour gaussien par pixel (#15302), Précis et Étendue élevée (#26288) ;
      - Style de calque : Copier, Créer des calques et Éclairage global grisés avec plusieurs calques (#30520) ;
      - Baguette magique, tolérance et teinte (#33313), tolérance mesurée sur les couches Lab et CMJN 8 bits (#11785) ;
      - Lasso magnétique, bords pâles (#33367) ; Diffusion, Obscurcir et Éclaircir par couche (#29464) ; Point de fuite et sélection (#32370) ;
      - rayon arrondi dans Flou gaussien et Accentuation (#30276, #32361) ; angle du Flou directionnel (#31150).
- [x] Nouveautés de PhotoCraft jusqu'à 751970f764, pixels et peinture, série 304 :
      - Peinture à l'huile, bords et traits fins nets (#31303) ; Flou de tracé sans tracé (#31526) ;
      - Pinceau mélangeur, neuf mélanges mesurés (#33481) ; Projection du pinceau (#28480) ; Gomme d'arrière-plan, Détecter les contours (#33559) ;
      - Journal des mesures : médianes, exportation et journal conservé (#30395, #30397) ;
      - Flamme, ordre des types (#30287) ; Réinitialiser dans quinze boîtes de filtre (#30274) ;
      - Goutte d'eau : touches de chiffres (#33384) et de mode de fusion (#33380) ;
      - Rogner et redresser les photos, la première devant (#29950) ; réglages RAW signalés (#28641, #28623).
- [x] Nouveautés de PhotoCraft jusqu'à 751970f764, couches, texte, tracés et interface, série 305 :
      - Mode Masque : œil et couche alpha ciblée (#28367) ; Etendre avec un groupe actif (#31857) ;
      - Plan de travail : un appui dans un plan passe à l'outil Déplacement (#33046) ;
      - clic droit sans sélection : menu du calque (#10835, #12935, #12866) ; pas de menu sous les motifs (#31575) ;
      - Pipette : Alt lu à l'appui (#32940) ; Conversion de point avec Alt (#12740) ; Entrée avec Suppression de point (#33466) ;
        Croissant de lune d'un seul contour (#33431) ;
      - Texte › Lissage sur les calques choisis (#32316, #32318) ; format des pixels tenu par facteur (#27908) ; règle de gauche (#26874) ;
      - Accueil : vignettes gardées (#33476) ; montage refusé en Couleurs indexées et Bitmap (#32230) ; noms contenant %1 ou %2 (#30093) ;
      - sans objet dans Imagine : menu des calques (384c477533), bords du texte (#32319), notifications, Convertir en image dans les
        actions (#29647), limite de pixels des PNG.
- [x] Touches de mode de fusion (Maj + « + », Maj + Alt + lettre) pour tous les outils à mode et les calques, série 305.
- [x] Les touches de mode de fusion restent actives pendant une transformation manuelle. Essai `blendModeKeysDuringTransform` (série 314).
- [x] L'anneau du pointeur suit la Projection du pinceau et l'angle piloté par le stylet, dès le survol, série 305. À voir avec un vrai stylet.
- [x] Nouveautés de PhotoCraft jusqu'à 86d9f84f55, série 303 :
      - montage : cadence et durée en secondes (#32231), calque vidéo au-dessus d'un groupe actif (#31253) ;
      - Remplacement de couleur, aperçu du document entier (#6281) ; Échantillonnage de couleur, mode et échelle par point (#11735) ;
      - épreuve d'une seule encre en gris neutre (#32402) ; Contraction et Extrusion par niveaux ;
      - texte : limites de césure par paragraphe et PSD (#29151), bascules OpenType (#32340) ;
      - Importer grisé en Bitmap et Couleurs indexées (#30968), double-clic sur une règle (#26002), Afficher › Aucun, Pinceau mélangeur dans Informations ;
      - Historique : « Mise à jour à partir du fichier » (#29390) ; fichiers d'image de même nom (#29971).
- [x] Photoshop 28.1.0 ouvre comme texte modifiable un PSD neuf d’Imagine qui interdit la césure des mots à majuscule
      (bloc Txt2, #29151, série 314). Les trois PSD réenregistrés gardent le texte et les réglages des trois paragraphes
      (interdite, permise, interdite). Sous Wine, l’export PNG échoue à la première ouverture. Après réouverture du premier
      PSD réenregistré, Photoshop produit le PNG attendu, identique au rendu initial. Comparaison des images fusionnées
      de 500 × 340 pixels sur les trois retours. Les deux sur fond transparent sont identiques. Sur fond blanc, 5 194 pixels
      de bord diffèrent de 40 niveaux au plus. Le gamma de texte d’Imagine à 1,45 et la fusion sans correction de gamma
      du retour Photoshop reproduisent exactement les deux images à partir des mêmes lettres.
- [x] Cadence d'un montage : un clic sur « 30 i/s » dans le panneau Montage, annulable, série 305.
- [x] Limites de césure : menu du panneau Paragraphe › Césure…, série 305. PhotoCraft n'a pas cette boîte. Essai `hyphenationDialog`.
- [x] Césure de « INTERNATIONAL » expliquée avec les deux polices Inter. À 14 px, « Extraordinary INTER- » mesure
      139,984 px avec les avances arrondies de Qt et 140,075 px avec les métriques natives. Le cadre de 140 px
      admet donc « INTER- » dans Imagine et « IN- » dans PhotoCraft. Mesure du rendu Qt conservée. Essai `capitalHyphenThreshold` (série 314).
- [x] Nouveautés de PhotoCraft jusqu'à 9b152c3e2a, série 302 :
      - tracés : Couper des points et composants (#33233), Échap avec Ajout de point d'ancrage (#33102), poignées de l'outil Trait
        (#33235), Contour du tracé sans source (#29338) ; Déplacement basé sur le contenu et Pièce sur un texte (#33348) ;
      - Coller dedans et dehors dans l'image (#29682) ; noms d'historique du masque vectoriel (#31389, #31396) ; césure du texte vertical (#29154) ;
      - filtres sur un calque vide (#32197), ordre de Divers (#30328), réglages de départ de la marionnette (#31126) ;
      - pointeur du Pinceau sous 5 px (#28576) ; barre d'options pendant une modification (#31225) ; barre d'outils à deux colonnes (#32153) ;
      - Histogramme (#30367), Journal des mesures (#30802), profil à l'ouverture et document modifié (#30907) ;
      - déjà là, essais ajoutés : Plume de courbure et enregistrement (#33131), Correcteur au bord (#33229).
- [x] Ajout de point d'ancrage : un autre outil pris un instant, touche maintenue, rend caché le tracé caché par Échap (#33102), série 311. Essai `addAnchorEscapeShape`.
- [x] Césure en colonnes d’un texte japonais mêlé de latin, avant et après relecture du PSD. Essai `japaneseColumnHyphenPsd` (séries 302 et 314).
- [x] Nouveautés de PhotoCraft jusqu'à 3689aef5ae, série 300 :
      - Niveaux de gris : dégradés (#32934), passage depuis une bichromie (#29017) ;
      - Flou optimisé : contours d'un pixel (#31986, #31987) ; Densité + et Protéger les tons (#12663) ;
      - Retirer sur un nouveau calque (#32979) ; sélecteur de couleurs HUD : bandes, roues et teinte gardée (#25923) ;
      - tons directs : titre du sélecteur (#32133), numéro du nom (#32124) ; GIF opaque sur l'Arrière-plan (#30999) ;
      - sélections : nom de l'état (#29288), documents de Sélectionner et masquer (#31891), masque vectoriel sans tracé (#31394) ;
      - Sélection directe sur la forme d'un autre calque (#33489) ; lettres d'outil et Déplacement basé sur le contenu (#33347) ;
      - calques : Tout faire apparaître (#30442), Calque par Copier (#30551, #30556), Remplacer le métrage (#31792) ;
      - Fichiers d'image : « ? » dans un nom (#29970), taille propre dans les variantes (#29966).
- [x] Nouveautés de PhotoCraft jusqu'à 43707e2b7f, tracés, texte et interface, série 299 :
      - Verrouiller les calques (#30761), Masquer les calques (#30569), Aperçu du motif et plans de travail (#32399) ;
      - Comptage : pose au relâchement, Échap (#33322), numéros de la couleur du groupe (#33359) ;
      - suite de Ctrl+Retour arrière en une étape (#28597) ; Plume libre, les deux bouts d'un tracé (#33227) ;
      - Dupliquer le calque dans une action retrouve son document par son nom (#32900) ;
      - barre des tâches du Pinceau de réglage : Taille et « Ajouter un nouveau réglage » (#31781).
- [x] Nouveautés de PhotoCraft jusqu'à 43707e2b7f, pixels, filtres et sélection, série 298 :
      - Remplacement de couleur (#33307, #33309, #33310) ; Tampon (#33264) ; Pinceau sur les encres (#28471) ;
      - Déplacement basé sur le contenu (#33336, #33331) ; Lasso (#33243) ; sélection d'un tracé (#29296) ;
      - commandes selon le mode (#31849, #30194) ; Moyenne (#30048) ; Peinture à l'huile (#31305) ; Flou de champ (#29872) ;
      - Galerie (#30060) ; Demi-teintes couleur (#27322) ; Fibres (#29844) ; Flou radial d'un PSD (#30154) ;
      - Rogner et désincliner (#29947) ; Informations (#28223) ; partage réseau mort (#33076).
- [x] Volet de recherche, série 314. Vérification hors écran, sous Wayland et sous X11 du contenu accessible, de la navigation
      au clavier, de la largeur dans une fenêtre étroite et du repère sur « … » pour un outil supplémentaire.
      Essais `searchAccessibility`, `searchNarrowWindow` et `searchExtraToolPlace`.
- [ ] Vérifier à l’écoute les annonces de la recherche avec un lecteur d’écran réel.
- [x] Nouveautés de PhotoCraft jusqu'à 7fe3c25242, tracés, texte et interface, série 294 :
      - Sélection de tracé : Aligner les bords, engrenage, Contraindre (#13279) ; forme personnalisée en plusieurs parties (#13469) ;
      - texte : lissage du dernier calque actif (#28616), peint en Couleurs indexées et Bitmap (#12041, #17918, #28617), nom (#32910) ;
      - Recadrage selon la Résolution (#27137) ; Comptage (#11762, #33353, #33357) ; Source de duplication (#27601) ;
      - repères commentés entre plans de travail (#28347) ; titre de l'onglet (#28512) ; chemin recopié dans la recherche des menus
        (#27030) ; Rattacher au fichier (#31763).
- [x] Texte peint en Couleurs indexées et Bitmap enregistré et rejoué dans les actions. Essai `recordPaintedType` (série 314).
- [x] Traits de la place de départ dans les autres plans de travail (série 294) : vus sur un écran X11, série 455.

- Contrôle avant publication de la 0.46.0 : 1244 essais ui et `core_test` ; 1869 essais (interface et cœur) sous AddressSanitizer et UBSan, aucun défaut,
  22 minutes ; 116 sous ThreadSanitizer, aucun conflit. AppImage d'essai ouverte dans un compositeur sans écran, paquet Windows seulement construit.

### Version 0.45.0

- [x] Nouveautés de PhotoCraft de `8514f6e448` à `3d27be07e0`, interface, série 256 :
      - transformations bicubiques filtrées par axe, aperçu à sa place dans la pile, points d'angle de la déformation gardés dans le
        fichier Imagine ; Rogner : remplissage synthétisé sans arrière-plan ;
      - styles de caractères chargés d'un PSD, interlignage automatique de 0 à 500 % (#29165) ; unité par champ L, H, X, Y ;
      - menus Calques simplifiés, cadres de documents gardés, barre d'options par espace de travail, bordure du canevas (#25949) ;
      - calques, pixels sélectionnés et arrière-plan glissés vers un autre document, dans ses couleurs (#27054).
      Essais `testWarp`, `testBitmapFill`, `simplifiedLayerMenus`, `characterStylesLoad`, `paragraphAutoLeading`,
      `moveToolDragsToAnotherDocument`, `receivedLayersTakeTheColors`, `canvasBorderLine`.
- [x] Nouveautés de PhotoCraft de `8514f6e448` à `3d27be07e0`, pixels, série 257 :
      - calques Luminosité/Contraste anciens, Dispersion, Personnalisé, Désentrelacement, Océan (#25569, #27275, #27884, #27976, #28766) ;
      - Forme d'historique artistique, Crayon et Remplir en valeurs exactes, dégradé sur un ton direct (#31200, #28460, #28550,
        #28555, #28556, #27163) ;
      - 56 couches au plus, collage dans la couche ciblée, Multicouche, Couleurs indexées, Bitmap (#29077, #1035, #29072, #28413,
        #28414, #29061, #29062, #28984, #29262) ;
      - damier en lumière linéaire, pastilles en gris (#25999, #27758, #27767).
      Essais `channelLimit`, `pasteIntoChannel`, `multichannelTargets`, `pencilStoredLevels`, `spotGradientTone`, `checkerLinearLight`.
- Rendus changés par ces deux séries pour un document existant : calques Luminosité/Contraste anciens (pivot 127) ; filtres dynamiques
  recalculés en Dispersion « Boucler », Désentrelacement, Océan et Personnalisé tout à zéro ; transformations bicubiques recalculées à échelles
  inégales ; texte de PSD dont l'interlignage automatique n'est pas de 120 %.
- Contrôle des séries 256 et 257 : 985 essais d'interface et `core_test` sans échec ; 54 essais liés sous AddressSanitizer et UBSan et 28 sous
  ThreadSanitizer, aucun défaut.
- [x] Gujarati, kannada, malayalam et odia (PhotoCraft `25d9a58c06`), catalogues à jour de craft-i18n (`3cce58e1cf`) : hindi presque complet, 37 langues en
  plus du français et de l'anglais, série 258. Essai `catalogLanguages`. Non relus par des personnes qui les parlent.
- [x] Copier, Couper, Coller et Effacer avec une ou plusieurs couches de couleur ciblées (PhotoCraft #2307, #2698, #2720, #29072, #29304), série 259 :
  copie en gris, collage de la luminosité dans la couche, autres couches et transparence intactes, pixels collés sélectionnés ; une copie en gris de
  16 ou 32 bits garde sa finesse dans un masque. Essai `copyOneColorChannel` (RVB et CMJN, 8, 16 et 32 bits). Écart : une copie en gris collée dans
  plusieurs encres CMJN y entre en ton ; PhotoCraft y pose le gris tel quel, donc inversé.
- [x] « Tout verrouiller » garde aussi les masques (PhotoCraft `mask_lock_all.rs`), série 260 : peindre, remplir, coller, supprimer, réinitialiser et ajouter
  un masque sont refusés, comme Coller dedans et dehors dans un groupe tout verrouillé ; le verrou des pixels empêche d'appliquer le masque.
  Ajouter un masque le donne à tous les calques choisis qui n'en ont pas, en une étape. Essai `maskLockAll`.
- Contrôle des séries 259 et 260 : 987 essais d'interface et `core_test` sans échec ; 41 puis 60 essais liés sous AddressSanitizer et UBSan, aucun défaut.
- [x] Aperçu réel du pinceau (chantier 1 d'[`affinity.md`](affinity.md), absent de PhotoCraft), série 261 : le résultat du prochain clic se voit sous la
  pointe, identique au clic au pixel près en 8, 16 et 32 bits. Essais `brushResultPreview`, `brushResultPreviewRetouch`,
  `brushResultPreviewModes`, `brushResultPreviewLeaves`. Mesuré sur 6000 × 4000 en 8, 16 et 32 bits : trait inchangé, survol au plus 0,011 ms de plus en
  médiane. Au stylet, l'aperçu suppose la pression entière. À essayer sur une vraie carte graphique et avec un vrai stylet ; sous Xvfb en
  OpenGL, `brushResultPreviewLeaves` échoue à l'étape de la touche X, sans doute faute de gestionnaire de fenêtres.
- Contrôle de la série 261 : 991 essais d'interface et `core_test` sans échec ; 153 essais liés sous AddressSanitizer et UBSan et 17 sous
  ThreadSanitizer, aucun défaut.
- [x] Dispersion d'après un calque du document (chantier 2 d'[`affinity.md`](affinity.md), absent de PhotoCraft), série 262 : un calque, un groupe ou ce
  qui se trouve dessous sert de carte, en 8, 16 et 32 bits ; un objet dynamique garde le lien et se recalcule. Dispersion en calque de filtre.
  `.imagine` version 3 seulement pour les documents qui s'en servent ; carte figée en PSD et TIFF, avec un avertissement. Essais
  `testDisplaceLinks`, `testFilterLayers` et `displace*`. Les autres documents gardent leurs fichiers : 90 comparés à ceux d'avant, 45 identiques à
  l'octet près, 45 qui ne diffèrent que par l'heure écrite dans l'XMP. Pas mesuré sur 24 Mpx ; PSD à carte figée pas ouvert dans Photoshop.
- Contrôle de la série 262 : 997 essais d'interface et `core_test` sans échec ; 47 essais liés sous AddressSanitizer et UBSan et 3 du cœur sous
  ThreadSanitizer, aucun défaut. Le recalcul différé de l'interface n'est pas passé sous ThreadSanitizer.
- [x] Masques composés (chantier 3 d'[`affinity.md`](affinity.md), absent de PhotoCraft), série 265 : jusqu'à 64 masques de fusion par calque,
  groupe, calque de réglage, de filtre ou de remplissage, à ajouter, soustraire, croiser ou exclure. `LayerMask::more` porte les suivants ; tout le
  rendu passe par `readEffectiveMaskRow`. Fichier `.imagine` version 4 (blocs `LMCB`, `LMSX`, `LMNX`) seulement si un calque s'en sert ; un PSD reçoit
  un seul masque au même résultat, avec un avertissement. Essais `testComposedMask*` et `composedMask*`. Sans masque de plus, 48 fichiers comparés
  à ceux d'avant : identiques à l'octet. Pas essayé dans Photoshop, ni à la souris sur un vrai écran.
- Contrôle de la série 265 : 1002 essais d'interface et `core_test` sans échec ; 180 essais liés sous AddressSanitizer et UBSan et 7 du cœur sous
  ThreadSanitizer, aucun défaut. `composedMaskStroke`, qui laissait le lissage du pinceau, échouait parfois : corrigé et rejoué 20 fois, dont 6 sous
  AddressSanitizer.
- [x] Plans de travail en PDF : version du PDF selon le profil et contrôle des balises ICC (#13653), série 286.
- [x] Un calque lâché sur un cadre en devient l'image, comme dans PhotoCraft (`layer.frame.setContent`), depuis le panneau Calques ou sur l'image
  après un détour par un autre onglet. Avant, le panneau l'ajoutait à côté de l'image du cadre, qui en contenait alors deux. Des pixels lâchés sur un
  cadre déjà rempli ne changent rien ; un objet dynamique remplace l'image ; plusieurs calques à la fois sont refusés (série 264).
  `Session::fillFrame`, essais `frameFilledFromLayersPanel` et `moveToolDragsToAnotherDocument`.
- [x] L'interlignage automatique passe dans les actions `.atn` (clé `autoLeadingPercentage`, écrite hors de 120 % ; série 264). La clé vient des
  descripteurs de texte de Photoshop, PhotoCraft ne l'écrit pas ; pas essayé dans Photoshop.
- Contrôle de la série 264 : 998 essais d'interface et `core_test` sans échec ; 56 essais liés sous AddressSanitizer et UBSan et 4 du cœur sous
  ThreadSanitizer, aucun défaut.
- [x] Dispersion liée suivie pendant le geste (chantier 2 d'[`affinity.md`](affinity.md)), série 263 : l'effet se met à jour pendant qu'on déplace,
  peint ou transforme le calque source. Calcul dans un autre fil, sur une copie, montré par les vues seules (`src/core/livelink.h`,
  `src/ui/livelinks.cpp`) : ni le document ni l'historique ne le reçoivent, et le relâchement fait le calcul exact. Sur 24 Mpx en 8 bits, un
  déplacement passe de 29,3 à 31,1 ms (médiane), un trait de 11,1 à 11,5 ms. Essais `testLiveLinks`, `liveDisplaceLinks`, `liveDisplaceCases`.
  Affichage OpenGL et vraie souris pas essayés.
- [x] Masques dynamiques (chantier 4 d'[`affinity.md`](affinity.md), absent de PhotoCraft), série 266 : luminosité avec courbe, plage de teintes,
  bande de fréquences, d'après le calque ou ce qui est dessous (`src/core/dynamicmask.h`). Seule la zone changée est refaite, à chaque état ; réglages
  en direct dans Propriétés, conversion en masque peint. 24 Mpx : environ 0,1 s en entier (bande : 0,35 à 0,95 s), 2 à 6 ms après un trait (bande : 17 à
  155 ms). `.imagine` version 5 seulement si utilisé ; PSD et TIFF avec les valeurs calculées et un avertissement. Essais `testDynamicMask*`,
  `dynamicMask*`. Sans tel masque, 51 fichiers comparés à ceux d'avant : identiques à l'octet.
- [x] Actions et importation Affinity, série 267 : choix, opération, inversion, ordre, nom, œil et chaînon d'un masque composé, réglages d'un masque
  dynamique et cadre rempli par glisser s'enregistrent et se rejouent (étapes propres à Imagine, gardées dans un `.atn`). Un fichier Affinity garde
  tous ses masques de pixels, croisés, jusqu'à 64. Essais `ownGestureSteps`, `testAffinityPixels`.
- [x] Plages de fusion par courbes (chantier 5 d'[`affinity.md`](affinity.md), absent de PhotoCraft), série 268 : dans Style de calque ›
      Options de fusion, une courbe selon ce calque et une selon le calque sous-jacent, pour l'ensemble et chaque couche, en plus de
      Fusionner si. Elles agissent en RVB, gris, CMJN et Lab, en 8, 16 et 32 bits. Fichier Imagine version 6 ; PSD : curseurs si la courbe s'y
      ramène, sinon masque, avec un avertissement.
- [x] En RVB 8 bits, les curseurs Fusionner si d'un calque écrêté « un à un » n'agissent pas, à la différence du 16 et du 32 bits.
- [x] Calques liés par propriété (chantier 6 d'[`affinity.md`](affinity.md), absent de PhotoCraft), série 269 : pixels, transformation, opacité et
  fond, mode, réglages, filtres dynamiques, style et masques, au choix (`src/core/propertylink.h`). La copie se fait à l'enregistrement de l'état :
  une étape pour l'ensemble, tuiles partagées. Verrous respectés et signalés ; le lien suit les calques copiés ensemble. 24 Mpx : rien de mesurable
  sans lien, environ 0,4 ms de plus par état avec 2 à 10 calques liés. `.imagine` version 7 seulement si utilisé ; PSD et TIFF avec un avertissement.
  Essais `testPropertyLink*`, `propertyLink*`, `ownGestureSteps`. Sans ce lien, 114 fichiers comparés à ceux d'avant : identiques à l'octet.
- [x] Calques liés et masques dynamiques en direct, série 272 : pendant un trait, un déplacement, une transformation ou un curseur, les autres calques et les
  masques montrent déjà le résultat (`src/core/livelink.h`, `src/ui/livelinks.cpp`). Affichage seul ; document et historique changent au relâchement, avec le
  même résultat. 24 Mpx, trait avec 8 calques liés : 2 à 4 % de plus par mouvement, première mise à jour après 0,05 à 0,13 s. Déplacer une source de
  24 Mpx : le masque suit 1 à 4 fois par seconde. Essais `testLiveShares`, `liveSharedLayers`, `propertyLinkFilters`. Reste : outils qui ne calculent
  qu'au relâchement ; affichage OpenGL non vérifié.
- [x] Historique enregistré dans le `.imagine`, au choix, avec limite de taille, purge et branches (propre à Imagine), série 271
      (`affinity.md`, 8). Format version 9 seulement quand un historique est présent. Contrôle : 1011 essais ui et `core_test`, 49 essais ASan/UBSan, 4 essais TSan, aucun défaut.
- [x] Tranche d'après un calque liée après réouverture, Fusionner si « un à un » en RVB 8 bits, série 285.
- [x] Neuf calques de filtre de plus, série 270 (`affinity.md`, 7) : Cristallisation, Facettes, Fragmentation, Mezzo-tinto, Diffusion, Courbes de
  niveau, Soufflerie, TSL/TSI, Couleurs NTSC ; Cristallisation : points gardés dans une table, résultat identique au bit près. Essais
  `testFilterLayers`, `testReducedPile`, `filterLayerMenu`.
- Contrôle des séries 263, 266 et 267, réunies : 1007 essais d'interface et `core_test` sans échec ; 165 essais liés sous AddressSanitizer et UBSan
  et 13 du cœur sous ThreadSanitizer, aucun défaut. `dynamicMaskStroke`, qui laissait le lissage du pinceau, échouait : corrigé et rejoué 36 fois,
  dont 18 sous AddressSanitizer. Le calcul en direct de l'interface n'est pas passé sous ThreadSanitizer.
- Contrôle des séries 269 et 270 : 1009 essais d'interface et `core_test` sans échec ; 29 essais liés sous AddressSanitizer et UBSan, 6 du cœur
  sous ThreadSanitizer, aucun défaut. Série 268, réunie ensuite : 1010 essais d'interface et `core_test` ; 29 et 11 essais, aucun défaut.
- [x] PhotoCraft, moteur et filtres (`a12f180f62` à `286535521e`, premier lot), série 273 : bruit, Antipoussière, Diffusion, désentrelacement, noyau
  personnalisé, Cristallisation, Extrusion, Flou, demi-teintes en Lab, Grain, palettes et Couleurs indexées (menus dans l'ordre de Photoshop),
  Recouvrement (ordre des encres, Multicouche issu du CMJN, 8 bits), Tons foncés/Tons clairs (`.shh`, forme étendue retenue), Améliorer la
  luminosité et le contraste, couleurs localisées, pipettes de Niveaux en CMJN et Lab, Niveaux enregistré par Auto dans un PSD ou un `.atn`,
  Taille de l'image toujours sur Automatique, titre de la page web, ordre de Tout fermer, calque vide refusé (Flou uniforme, Réduction du bruit),
  filtres coupés sur une image en Couleurs indexées, Purger hors des actions. L'ouverture de Transformer la
  sélection et de Déformation de la marionnette s'enregistrait à tort comme une étape (virgule oubliée dans la liste des commandes) : corrigé. Contrôle : 1012 essais ui et `core_test`, 36 essais ASan/UBSan, 5 essais TSan, aucun défaut.
- [x] Changements de PhotoCraft de `a12f180f62` à `286535521e`, calques, série 274 :
      - sélections mesurées : Contour (#26935), Plage de couleurs par tons (#26931), Sélectionner le sujet (#31679), Décontaminer les
        couleurs avec un masque (#27187), Zone de mise au point sur le calque actif (#27012), Édition › Contour (#26654) ;
      - Disposition de plusieurs calques (#30463), Fusionner le masque d'écrêtage (#18936), Calque par Copier et Couper (#30544),
        Coller le style à la taille imprimée (#30534), Rogner (#26687), Aplatir demande (#30584) ;
      - Niveaux de gris garde la couche active (#29064), Tons et Contraste automatiques sur un masque ou une couche (#30420),
        rétablir vise la nouvelle couche ou le masque (#29057, #29235, #31478), Ctrl+Alt+3 à 9 (#27554), touche ` (#29289) ;
      - filtre des calques : un calque caché ne reste pas choisi (#27780) ; commandes, verrous et modes grisés ; noms d'historique ;
      - panneau Infos, tailles du document et titre d'onglet (#18003, #27842, #28561) ; Vibrance dans un PSD (#28978).
- [x] Reste du lot 86, série 285 : couche seule en Multicouche (#28410, #28416), cible jointe (#28560), Plume avec Ctrl+Maj, vignettes
      au rapport des pixels (#27931). Sources de Calculs : déjà là.
- [x] Calque Lumière (#6543) : déjà là, `Adjustment::Kind::Light`, avec les courbes mesurées de craft-libs. Ligne périmée retirée des restes, série 311.
- [x] Panneaux Calques et Couches, boutons grisés, panneau Infos (série 274) : vus sur un écran X11, série 455.
- [x] Changements de PhotoCraft de `a12f180f62` à `286535521e`, peinture, série 275 :
      - annuler garde les calques choisis juste avant l'étape (#1356) ; avec plusieurs calques choisis, le Pinceau et la Gomme
        refusent, avec un message (#31937) ; les touches de commande sont ignorées pendant un trait (#31184) ;
      - Forme d'historique artistique avec la pointe choisie, touches de chiffre pour l'opacité, le flux et le lissage, inclinaison du
        stylet, flux des formes pâles, Fond du tracé avec l'historique, outils prédéfinis, dossiers du panneau Formes ;
      - un clic choisit le calque à travers masques de groupe et écrêtage (#27052).
      Contrôle : 1031 essais ui et `core_test` ; 161 essais liés sous ASan/UBSan et 6 sous TSan, aucun défaut.
- [x] Reste de la série 275, série 285 : contour des pixels exacts sous le Crayon (#27044) ; Correcteur, Correcteur localisé et Pièce en
      arrière-plan ; couleur d'un outil prédéfini Texte (#31825, #31404) ; Gestionnaire ouvert sur les outils (#26023) ; jeu refusé nommé
      (#28406) ; champs vidés (#28397) ; Suppr en mode Masque sans calque ; unités dans Source de duplication (#27599). Extraire une
      couche (#29064) : déjà là. Date des notes d'un PDF : écartée, PhotoCraft ne la montre pas.
- [ ] À voir avec un vrai stylet : inclinaison et pression (série 275).
- [x] Changements de PhotoCraft de `a12f180f62` à `286535521e`, géométrie, série 276 :
      - transformation : pixels entiers (#28955), bords nets à toute profondeur (#28926), calques liés verrouillés (#28317), X et Y
        depuis l'origine de la règle (#28379), valeurs près du pointeur (#28336) ;
      - recadrage d'après le contenu, clavier rendu au canevas (#27078), Informations du recadrage de perspective (#27203) ;
      - tranches : ordre, combinaison, division (#26575, #26582, #28142, #28147) ;
      - tracés : pression simulée (#29320), plumes avec Ctrl+Alt (#25463), sélection par composants (#29267) ;
      - repères par plan de travail (#26787, #27081), place de départ (#28344), poignées de Déplacement (#28324) ;
      - texte : vrais gras et italique (#28584), styles (#27586, #27590, #31495), première ligne sans « d » (#27108) ;
      - Dupliquer vers un plan de travail (#27138), annotations d'un PDF (#11796), tracé de détourage non ASCII (#29188).
- [x] Poignées de Déplacement, repères de plan, plumes avec Ctrl+Alt (série 276) : vus sur un écran X11, série 455.
- [x] Changements de PhotoCraft de `a12f180f62` à `286535521e`, interface, série 277 :
      - documents : barre d'état par volet (#28304), ancrage des fenêtres flottantes (#26018), titre au survol (#27795) ;
      - plein écran avec barre de menus (#31565, #31531), avertissement du plein écran (#32420) ;
      - Zoomer toutes les fenêtres (#27191 à #27193, #28536 à #28539) ;
      - Pipette : anneau, autre fenêtre de document, Alt (#27098, #27171, #28260, #28262) ;
      - Calculs : calques sans pixels, Source 2 (#14520) ;
      - Préférences : recherche, groupes, interpolation (#25898, #26014, #25919) ; carte d'outil après 1,2 s (#28434) ;
      - Gestionnaire de paramètres prédéfinis : Outils (#26023) ; Rechercher (#26536).
- [x] Anneau de la Pipette et prélèvement dans une fenêtre flottante, vérifiés sous Wayland avec OpenGL. Essai `eyedropperRing` (séries 277 et 314).
- [x] Plein écran avec barre de menus vérifié sous Wayland dans `screenModes` (séries 277 et 314).
- [x] Même liste, second lot, série 278 :
      - fermeture (#27768, #27772), bruit hors bornes (#27299), Dernier filtre et Camera Raw (#27219), dégradé en CMJN (#28529, #28532) ;
      - Taille de l'image avec réduction du bruit (#14792), rechargement d'un fichier modifié ailleurs (#21594, #25927) ;
      - Enregistrer sous : les seuls types qui gardent tout le document (#26060) ; ancienne boîte Nouveau document (#25926, #26007) ;
      - GIF avec perte (#26483), Étendre dans les actions (#26985), évènements de script en double (#26526, #26530) ;
      - Vibrance, Température et Teinte par la méthode mesurée, ancienne méthode et pipette de balance des blancs ;
      - césure dans la langue du paragraphe (#8942, #27105), première ligne d'une police sans « d » (#27108) ; le français
        s'ajoute aux langues de PhotoCraft ;
      - PDF/X-1a, PDF/X-3 et PDF/X-4, avec profil de sortie, rogne et fond perdu ;
      - Bitmap avec le motif courant (#29013), Ctrl+Alt au lancement (#25984), Plume avec Ctrl (#24011), Lab sans profil (#27848),
        noyau décimal (#27929), menu du vide de la barre d'onglets (#27776), espaces de travail de l'utilisateur en tête (#29132).
- [ ] Ctrl+Alt au lancement : X11 et Windows seulement (série 278).
- [ ] À vérifier : un PDF/X chez un imprimeur ou dans un contrôle en amont (série 278).
- [x] Masques (idées d'Affinity, `affinity.md` §3 et §4), série 279 :
      - panneau Couches : une ligne par masque de fusion du calque actif ; `imagine-cli info` décrit les masques multiples,
        inversés ou dynamiques ;
      - masque dynamique : pipette de teinte, qui lit l'image du masque (ce calque ou ceux du dessous) à la taille
        d'échantillonnage de la Pipette, et histogramme de la luminosité lue sous la courbe (au plus un million de pixels) ;
      - bande de fréquences environ deux fois plus rapide sur 24 Mpx : transposition du flou répartie sur les cœurs.
      Essais `testDynamicMasks`, `dynamicMaskPanels`, `channelRowPerMask`, `cliInfo`.
- [x] Changements de PhotoCraft de `286535521e` à `a32853ca32`, calques, série 280 :
      - grille de Déformation d'un objet dynamique tourné, relue d'un PSD : droite et régulière, jusqu'à 5 × 5 (#10325, #27072) ;
      - Options de transf. : le canevas encadre un calque vidéo vide, ses pixels suivent sans conversion (#27189) ;
      - rectangle des calques : la barre d'espace le déplace (#28545), L et H au panneau Informations (#28548) ;
      - Suppr sur un point de tracé : il part avec ses deux segments (#12703, #33039) ;
      - une tranche par calque sélectionné, en une étape (#30563) ;
      - une forme ignore la sélection (#32891) ; ellipse de sélection, Ellipse et Trait s'aimantent aux tranches (#32890) ;
      - Basculer vers le dernier état grisé après Annuler et Rétablir (#29663) ;
      - clic sur le nom d'un plan de travail masqué (#28376), barre du masque d'un groupe (#28518) ;
      - Faire correspondre la rotation garde la place de chaque image (#28288) ;
      - En savoir plus dans la question de pixellisation (#28508).
- [x] Déformation d'un fichier de PhotoCraft faite sur une autre boîte que celle des pixels : boîte non retrouvée.
- [x] Restes des séries 276 à 278, série 282 :
      - Exporter sous : plans de travail à cocher, un fichier pour chacun (#18695) ;
      - Compositions de calques vers fichiers : options de chaque type (#13949, #13948, #13953) ;
      - liste des onglets qui débordent (#27808), taille d'un panneau ancré (#28298), type Contours et fichiers .shc (#26023) ;
      - `imagine-cli` : PDF/X, et `file.saveAs` refuse une perte sans `--allow-loss` ;
      - une forme dessinée ne s'aimante ni aux calques ni aux bords (#16864, #19816) ;
      - groupes d'outils au survol (#28430), raisons du panneau Réglages (#27419), carte graphique nommée (#25956) ;
      - Camera Raw : la couleur et le détail repartent de l'image d'après les tons (#32312).
- [x] Écartés (série 282) : choix du moteur et de la carte graphique (OpenGL seul), profil de l'écran pour la Pipette (elle lit les documents),
  film de Camera Raw (#31103), Température et Teinte en 32 bits et hors RVB (PhotoCraft non plus).
- [x] Changements de PhotoCraft de `a32853ca32` à `3f0f2be1e4`, série 284 :
      - tracés : Suppr et glisser avec Ajout et Suppression de point (#33040, #33082) ;
      - texte : Alt+Retour arrière et Alt+Suppr (#28594), alignement au clavier (#28586) ;
      - Remplacement de couleur et Gomme d'arrière-plan (#33074), rectangles d'une ligne (#33023), Soustraire sans sélection (#33059) ;
      - un calque qui remplit le canevas n'attire plus (#32908), nom de l'Arrière-plan dupliqué (#32915) ;
      - Dégradé : noms des étapes (#32949), clic droit (#32952) ; Galerie de filtres grisée selon le mode (#30204), sauf un effet seul, au menu ou dans une action ;
      - avertissement de gamme en lumière linéaire (#26000), styles de caractères (#27571, #27572) ;
      - onglets raccourcis (#27806), volet du Mode d'affichage (#32154), coin des sélecteurs (#31320) ;
      - flèche Bas dans le volet des outils (#28430), panneau Réglages pendant une transformation (#26481), table des disques (#25980).
- [x] Texte, vitesse, PDF et restes de PhotoCraft, série 286 :
      - texte : césure dans les ligatures et de droite à gauche, ligature sur deux couleurs, tabulation d'une ligne justifiée (#27105) ;
      - vitesse : styles non alignés, « Fusionner si » et réglages masqués ne coûtent que leur zone, au bit près ;
      - plans de travail en PDF : version selon le profil, profil inutilisable laissé de côté (#13653) ;
      - déformation d'un fichier de PhotoCraft faite sur une autre boîte ;
      - `.abr` d'une forme pâle, annotations gardées dans un PDF, pages web en CRLF sous Windows (#28226) ;
      - menu des colonnes de panneaux (#27840), PSD trop grand pour être rouvert (#11697).
- [ ] À vérifier : PDF 2.0 et annotations dans Acrobat, page web sous Windows, `.abr` pâle dans Photoshop, déformation d'un fichier d'un PhotoCraft récent (0.24.6 essayé, série 290).
- [x] Table des disques avec trois volumes simulés sous X11 (`scratchDrives`, série 314). Volet du Mode d’affichage,
      onglets raccourcis et navigation au clavier vérifiés sous Wayland et X11 dans des bureaux virtuels.
- [ ] Vérifier la table des disques sous Windows (série 284).
- [x] Styles de caractères, contrôle du PSD dans Photoshop 28.1.0 sous Wine (séries 284 et 314). Sans bloc `Txt2`,
      les trois styles « Bleu souligné », « Titre » et « Graisse », leurs attributs et la plage de texte qui porte le
      premier style reviennent intacts. Le PNG de Photoshop est identique à l’image fusionnée du PSD.
- [ ] Préserver les styles de caractères nommés dans Photoshop quand Imagine génère un bloc `Txt2`. Sur la même
      mire avec la césure des majuscules interdite dans deux paragraphes, deux retours perdent les trois noms et
      l’association à la plage malgré des images fusionnées identiques. Les styles sont dans `TySh`, mais
      `finishText` ne crée pas leur liste dans les ressources `/0 /5` du nouveau `Txt2`. Vérifier aussi l’export
      PNG dans Photoshop après l’ouverture de ce document (erreur d’E/S sous Wine).
- [x] Sous X11, ouverture des groupes d’outils au survol, liste des onglets et ancrage des panneaux (séries 282 et 314).
      Essais `toolGroupsOnHover`, `tabOverflowList`, `panelTabsSettle` et `newDockSize`. Survol aussi vérifié sous Wayland.
- [ ] Vérifier sous Windows le survol des groupes d’outils, le volet du Mode d’affichage, ses touches et les onglets raccourcis.
- [x] Import des deux bibliothèques `.shc` de Photoshop 28.1.0 (séries 282 et 314). Les 30 et 12 contours, soit 249 points,
      se relisent après enregistrement. La version propre à la courbe suit le nom. Les anciennes bibliothèques d’Imagine
      restent lisibles. Essai `testShc` avec plusieurs entrées, des noms localisés et des fichiers tronqués.
- [x] Contour de style à points lisses et à angles mêlés : chaque point garde son réglage dans le rendu, les PSD, les `.shc` et les
  `.imagine` (en fin de bloc, une version d'avant montre des segments droits), série 371. Essai `testContourCorners`.
- [x] Idées d'Affinity, série 283 (`affinity.md`, 1, 2 et 6) : aperçu du clic pour six outils ou cibles de plus et pour la ligne avec Maj ; calques liés, cartes
  et masques dynamiques suivent aussi dégradé classique, Marionnette, Perspective, échelle basée sur le contenu et glisser dans la pile ; filtres placés et masque
  filtrant partagés entre objets liés. Essais `brushResultPreviewMore`, `brushResultPreviewFilterMask`, `liveUnseenGestures`, `liveUnseenFollowers`,
  `testPropertyLinkPlacedFilters`, `testPropertyLinkMaps`, `propertyLinkPlacedFilters`. À voir sur un écran, avec OpenGL.
- [ ] À vérifier : un PSD de Photoshop avec une déformation sur un objet dynamique tourné (série 280).
- [x] PhotoCraft, peinture (`286535521e` à `a32853ca32`), série 281 : bruit de la Courbe de transfert de dégradé dosé par la pente en 8 bits, Noir et blanc
  refusé hors RVB, Dilater en octogone, Crayon net avec une Forme double, modes de fusion du Pinceau et du Crayon en RVB 32 bits, gris du mode Masque en
  Multicouche, Source de duplication liée, noms entiers de Diviser les couches, touches de style au point d'insertion, corps au centième, signe décimal
  d'Opacité et de Flux, « Choisir un objet » éteint sans calque.
- [x] Sept calques de filtre de plus, série 281 (`affinity.md`, 7) : Flou optimisé, Personnalisé, Demi-teintes couleur, Pointillisme, Réduction du bruit,
  Peinture à l'huile, Flou de l'objectif. Version 10 du fichier pour un document qui s'en sert. Essais `testFilterLayers`, `testReducedPile`,
  `filterLayerMenu`.
- [x] Flou de l'objectif en calque : carte de profondeur prise dans un masque ou une couche alpha.
- [x] Damier, bordure du canevas et calques glissés d’un onglet à l’autre sous Wayland avec OpenGL. Essais
      `checkerboardPreference`, `checkerLinearLight`, `canvasBorderLine` et `moveToolDragsToAnotherDocument` (séries 256, 257 et 314).
- Idées d'Affinity à intégrer : voir [`affinity.md`](affinity.md).

- Contrôle avant publication de la 0.45.0 : 1101 essais ui et `core_test` ; 1568 essais (interface et cœur) sous AddressSanitizer et UBSan, aucun défaut,
  19 minutes ; 72 sous ThreadSanitizer, aucun conflit (`testPsdLarge` y mesure la mémoire de l'outil). Sous Windows, `std::clock` compte le temps écoulé :
  un essai de vitesse y demande une marge large.

### Version 0.44.0

- [x] Variantes OpenType du panneau Glyphes, TIFF Intel, tons directs des plans de travail en PDF. Vérifications en série 249.
- [x] Marionnette, perspective et modules externes en filtres dynamiques ; variantes de glyphes d'un PSD ; tons directs imprimés en PDF. Vérifications en série 250.
- [x] Galerie d'effets de flou (formes de flou, effets de mouvement, types de bruit), préréglages et ambiance d'Eclairage, objet déformé vers calques, Retirer avec descripteurs de texture. Vérifications en série 251.
- [x] EPS et `.ai` enregistrés sans PDF, en lecture (craft-libs `49a8278`, PhotoCraft `8514f6e448`), série 253. Interpréteur PostScript
  intégré (`src/core/postscript*`), sans accès au disque, borné en travail et en mémoire ; PDFium dessine le résultat. Essais
  `testPostScript*` et `epsFiles`. Comparé à Ghostscript sur neuf vrais fichiers, dont cinq d'Illustrator (3.2, 5.5 et CC) : même dessin.
  Écarts gardés : couleurs CIE et ICC sans leur étalonnage ;
  `infill`, `ustrokepath` et masques entrelacés non lus. Pas essayé : un vrai EPS à en-tête DOS, un EPS de Photoshop.
- [x] EPS : une police du système remplace celle que le fichier nomme sans la contenir, avec un avertissement (PhotoCraft n'en dessine
      pas le texte), série 254. Essais `testPostScriptReplacement`, `epsFiles` ; comparé à Ghostscript pour les polices courantes et Symbol.
- [x] EPS, les 201 signes de ZapfDingbats sont recherchés par caractère Unicode si la police manque.
      Essai `testPostScriptReplacement`, noms et codes comparés à Ghostscript et groff (série 314).
- [x] Fichiers Affinity `.af`, `.afphoto`, `.afdesign`, `.afpub` en lecture (craft-libs `49a8278`, PhotoCraft `8514f6e448`), série 252. Essais
      `testZstd`, `testAffinityContainer`, `testAffinityLayers`, `testAffinityPixels`, `testAffinityDamaged`, `affinityFiles`. 43 vrais
      fichiers publics (18 d'Affinity 3.1, 25 plus anciens) s'ouvrent, comparés à l'œil aux exports ou aperçus d'Affinity.
- [x] Affinity : effets de calque (en styles), Niveaux, Courbes, TSL, Luminosité et contraste, Noir et blanc, Inverser, Recolorer, Correction sélective
      (en calques de réglage), flou gaussien et bruit (en calques de filtre), opacité du fond, dégradés de transparence (en masques), série 305.
      PhotoCraft les laisse de côté. Relevé sur des exports d'Affinity 3.1 (affinity-samples, CC0) : écart moyen de moins de 4 niveaux sur
      les réglages. Essai `testAffinityEffects`.
- [x] Affinity : plusieurs fonds et contours sur un objet, dans leur ordre (un groupe, un calque de forme par fond), fonds d'image (en Motif), tirets sans
      motif écrit et tirets équilibrés sur les coins, série 305. Écart moyen de moins de 1,1 niveau sur l'exemple `10-multiple-fills`. Essais
      `testAffinityLayers`, `testAffinityPixels`. Supposés sans exemple : contour masqué (`DrwO` 3), fond d'image non répété (importé répété) ; les tirets
      équilibrés ne tombent sur tous les coins que si les côtés sont égaux.
- [x] Affinity : modes Négation, Réflexion et Lueur (les mêmes que ceux de Paint.NET), Moyenne (en Normal à moitié d'opacité), Effacer (en masquage faible
      sans opacité de fond), série 305. Écart moyen de moins de 0,8 niveau sur l'exemple `13-blend-modes`. Essai `testAffinityLayers`. Effacer sur un
      groupe ou un effet reste en Normal.
- [x] Affinity : document ouvert dans son mode et sa profondeur (RVB 8, 16, 32 bits, gris, CMJN, Lab), et non plus toujours en RVB 8 bits, série 305 ; il
      reste en RVB 8 bits, avec un avertissement, si ce mode devait lui faire perdre un calque de réglage. Sur les exemples `12-*`, écart moyen d'environ
      1 niveau en RVB, 32 bits et gris, 4 à 10 en CMJN et Lab. Essai `testAffinityLayers`. Gris 16 bits supposé sans exemple.
- [x] Affinity, texte : mise en forme de chaque paragraphe (alignement, retraits, espaces, interlignage), retours forcés, souligné, barré, capitales, échelle
      horizontale, fonctions OpenType, texte sur un tracé et dans une forme, série 308. Exemple `11-text` comparé à l'œil. Essai `testAffinityLayers`.
- [x] Affinity : contenu des pages maîtresses (un groupe par page, avec ce qui y est modifié), numéros de page, texte centré ou en bas de son cadre, série 308.
      Exemple `04-master-page` identique à l'œil à l'export d'Affinity. Essai `testAffinityLayers`. Supposés sans exemple : copie sans contenu, texte en bas du cadre,
      planche de plusieurs pages ; numérotation par sections ignorée.
- [x] Affinity, tableaux : un cadre de texte par case, cases fusionnées à gauche, marges, place en hauteur, filets, série 308. D'après craft-libs, sans fichier
      d'exemple. Essai `testAffinityLayers`.
- [x] Affinity : contour de tout un texte (en Contour de calque) et profil CMJN incorporé, qui donne ses couleurs et reste celui du document, série 308. Sans fichier
      d'exemple. Essai `testAffinityLayers`.
- [x] Affinity, dégradés d'un document CMJN ou Lab mélangés dans l'espace du document, série 447 (`testAffinityLayers`).
- [ ] Affinity CMJN sans profil incorporé : Imagine prend ses encres par défaut ; une exportation d'Affinity ressemble plutôt à US
      Web Coated SWOP. Un seul fichier le montre.
- [ ] Affinity, reste des effets : côté d'un contour centré ou intérieur, dégradé placé d'une incrustation, bruit uniforme et réglages dans un autre espace que
      le RVB supposés sans exemple ; effet 3D importé en biseau ; autres réglages (Vibrance, Exposition, Dégradé…) sans fichier d'exemple.
- [ ] Affinity : essayer de vrais `.afphoto` et `.afpub`, seuls des `.af` et `.afdesign` l'ont été. Laissés de côté avec un avertissement :
      fonds des cases de tableau, colonnes de texte, champs (nom du fichier), calques de pixels
      gris, Lab ou 32 bits. Profil RVB ou gris du document non lu (celui de l'espace de travail le remplace). Comparer avec craft-libs `1e872cb47a` (épinglée par PhotoCraft, non lisible ici).
- [x] Composition lente des documents à centaines de calques de forme, série 255 : chaque calque n'est dessiné que là où il peut changer l'image.
      0,14 s au lieu de 20,6 pour exporter un dessin Affinity de 4961 × 3508. Essai `testSmallLayersCostTheirArea`.
- [x] Même gain pour les calques à styles non alignés, réglages spatiaux et « Fusionner si » : série 286.
- Contrôle avant publication : 1380 essais (interface et cœur) sous AddressSanitizer et UBSan, aucun défaut, 16 minutes ; 18 sous ThreadSanitizer, aucun conflit
  (`testBeautyRetouch` ne se lit pas avec cet outil : module WebAssembly). 574 fichiers convertis à l'identique avant et après la série 255.

### Version 0.43.0

- [x] Récupération, grands fichiers et disque de travail. Vérifications en séries 227 à 236 et 241 à 243.
- [x] Impression, PDF, recherche et texte déformé. Vérifications en séries 244 à 246.
- [x] Nouveautés de PhotoCraft jusqu'à `8514f6e448`. Vérifications en séries 237 à 239 et 247.
- [x] Filtres dynamiques et Galerie d'effets de flou. Vérifications en série 248.
- Contrôle avant publication : 1349 essais (interface et cœur) sous AddressSanitizer et UBSan, aucun défaut, 17 minutes ; 32 sous ThreadSanitizer, aucun conflit.

### Version 0.42.0

- [x] Aperçus en direct des filtres et des calques de filtre. Vérifications en séries 221, 224 et 226.
- [x] Grands pinceaux, retouches et effets de calque. Vérifications en séries 222, 223 et 226.
- [x] Tablettes, contrôle des PSD, tracés. Vérifications en séries 223 et 225.
- Contrôle avant publication : 906 essais sous AddressSanitizer et UBSan, aucun défaut, 21 minutes.

### Version 0.41.0

- [x] Séparation de fréquences. Vérifications en série 218.
- [x] Filtre Camera Raw : courbe du profil. Vérifications en série 217.
- [x] Masques vectoriels, magnétisme à la sélection, réglages nommés, tracé de travail. Vérifications en séries 216 et 219.
- Contrôle avant publication : 895 essais sous AddressSanitizer et UBSan, aucun défaut, 11 minutes.

### Version 0.40.0

- [x] Boîtes posées sur l’image sous Wayland et XWayland, pilotage externe. Vérifications en série 215.
- [x] Réglages nommés d’`imagine-cli`, complétions et pages de manuel. Vérifications en série 214.
- [x] Changements de PhotoCraft jusqu’à `27daf5bb78`. Vérifications en séries 211 à 213.
- [x] Changements de PhotoCraft jusqu’à `5df5fdb37c`. Vérifications en série 210.

### Version 0.39.0

- [x] Peinture, calques et transformations de PhotoCraft jusqu’à `e843793ed8`. Vérifications en série 189.

### Version 0.38.0

- [x] Colonnes réduites en icônes, barre d’état et panneaux au bord de l’écran. Vérifications en série 188.
- [x] Point de référence, pixels flottants et recherche de texte. Vérifications en série 187.
- [x] Masques et couches alpha trois à quatre fois plus légers en mémoire. Vérifications en série 186.
- [x] Auto de Niveaux par encre, PNG-8 indexé et commandes du Pinceau mélangeur. Vérifications en série 185.
- [x] Peinture et outils de PhotoCraft jusqu’à `f304dd26bf`. Vérifications en série 184.
- [x] Formes, texte, menus et ouverture de fichiers de PhotoCraft jusqu’à `f304dd26bf`. Vérifications en série 183.
- [x] Enregistrement des gestes des panneaux et des outils dans les actions. Vérifications en série 182.
- [x] Aperçu dans les boîtes de filtre et Flou de tracé à plusieurs tracés. Vérifications en série 181.

### Version 0.37.0

La comparaison des changements de PhotoCraft de `1406730458` à `e6f1498314`, du 20 au 22 décembre,
est terminée. Les écarts qui restent sont en section 7.

- [x] Réglages, lueurs, fusion HDR et calques de réglage selon le mode de l’image,
      d’après les mesures récentes de PhotoCraft. Vérifications en série 162.

- [x] Tranches, plans de travail, Rogner, cadre de transformation, variables et
      Supprimer et remplir la sélection. Vérifications en série 163.

- [x] Règles, Aperçu Pixel Art, boîtes de réglage, piles d’images, déplacement de
      l’arrière-plan indexé et BMP à 0 plan. Vérifications en série 164.

- [x] Paramètres de forme selon l’outil, cadres polygonaux, protections du
      Traitement par lots et Sélection rapide. Vérifications en série 165.

- [x] Assemblage des liens imbriqués, noms des importations dans l’historique,
      Créer un polygone et repères d’impression. Vérifications en série 166.

- [x] Coller sur l’accueil, pipette pendant Contour, réglages de la correction par lots
      et réinitialisation du dégradé. Vérifications en série 167.

- [x] Formes réglées sur l’image, points de tracé transformés, sources de symétrie,
      magnétisme des formes et zone hors plans de travail. Vérifications en série 168.

- [x] Propriétés à plusieurs calques, réglages du texte retenus, polices variables,
      Préférences et Rechercher. Vérifications en série 169.

- [x] Données GPS, impression, planche contact, ensembles de données, collage SVG
      et actions Photoshop `.atn`. Vérifications en série 170.

- [x] Grain, plages de Teinte/Saturation, passage de 32 à 16 ou 8 bits et derniers réglages
      des effets de calque. Vérifications en série 171.

- [x] Styles mis à l’échelle avec l’image, effets retenus, lueurs en dégradé et couleurs
      au-delà du blanc en 32 bits. Vérifications en série 172.

- [x] Formes composées, symétrie enregistrée, actions Photoshop et menus des panneaux.
      Vérifications en séries 173, 174 et 177.

- [x] Moteur de peinture, panneau Formes et Pinceau mélangeur. Vérifications en séries 175 et 180.

- [x] Texte sur un tracé et réglages par paragraphe. Vérifications en série 176.

- [x] Couleurs 32 bits, réglages par encre, Fluidité et Galerie de filtres en plein écran.
      Vérifications en séries 178 et 179.

### Version 0.36.0

- [x] Navigation. La vignette suit les pixels pendant la transformation manuelle
      et la déformation. Vérifications en série 161.

- [x] Pyramide d’affichage. Chaque vue limite son cache à 128 Mio de pixels
      et conserve la zone visible. Vérifications en série 160.

- [x] Pinceau mélangeur. L’alerte de symétrie apparaît dès le premier tampon
      et laisse le trait se terminer. Vérifications en série 159.

- [x] Pot de peinture. Recherche par tuiles sur le calque actif ou l’image
      fusionnée, sans copie intégrale. Vérifications en série 158.

- [x] Panneau Formes. Double-clic sur le nom d’une forme, d’un groupe ou
      d’un sous-dossier pour le renommer. Vérifications en série 157.

- [x] Le pointeur suit la silhouette des pointes échantillonnées, leurs
      retournements, leur angle et leur arrondi. Vérifications en série 156.

- [x] Le contour du pointeur de peinture prend sa couleur d’après les couches
      affichées et la garde pendant le trait. Vérifications en série 155.

- [x] Dépôt d’un dégradé. À Fond nul, les effets visibles d’un calque de
      pixels en mode Normal restent des cibles. Vérifications en série 154.

- [x] Le contour intérieur d’un groupe suit le bord de l’image quand un
      remplissage la couvre, même dans un sous-groupe. Vérifications en série 153.

- [x] Masques de texte. Le voile tient compte du damier, du zoom et des options
      du mode Masque. Vérifications en série 152.

- [x] Coller. Dans le document source, les pixels peints sont centrés sur la
      sélection même avec une marge transparente. Vérifications en série 151.

- [x] Taille de l’image. Aperçu par calque dans la profondeur du document,
      sans vignette intermédiaire. Vérifications en série 150.

- [x] Appliquer une image. Rappel des choix de source et de masque après
      fermeture ou réorganisation des documents. Vérifications en série 149.

- [x] Opérations. Aperçu sur le canevas, comparaison avec Alt+P et rappel des
      réglages validés pour chaque document. Vérifications en série 148.

### Version 0.35.0

- [x] Opérations. Les résultats en couche ou en document gardent la profondeur
      du document actif. La sélection peut servir de masque dans Opérations
      et Appliquer une image. Vérifications en série 147.

- [x] Rogner et redresser les photos. Chaque photo conserve le mode, la profondeur,
      le profil et la résolution du scan. Vérifications en série 146.

- [x] Bibliothèques de couleurs. Le sélecteur propose la nuance la plus
      proche et permet la recherche par nom ou numéro d’encre. Vérifications en série 145.

- [x] Livres de couleurs Adobe (.acb). Import de 12 livres et contrôle
      de 5 158 couleurs. Vérifications en série 144.

- [x] Nuancier. Glisser-déposer des nuances et des groupes.
      Vérifications en série 143.

- [x] Nuancier. Renommer sur place avec F2 ou un double-clic.
      Vérifications en série 142.

- [x] Nuancier. Recherche par nom, groupe ou code RVB. Vérifications en série 141.

- [x] Forme d’historique artistique. Obscurcir, Éclaircir et les deux
      styles bouclés longs. Vérifications en série 140.

- [x] Plume libre. Alt ajoute des segments droits pendant un tracé à
      main levée. Vérifications en série 139.

- [x] Plume libre. Prolongement d’un tracé ouvert et fermeture au
      relâchement de la souris ou du stylet. Vérifications en série 138.

- [x] Plume libre. Ancrages et poignées comparés sur 347 gestes avec
      PhotoCraft. Vérifications en série 137.

- [x] Plume de courbure. Ajustement des extrémités, déplacement d’un point
      existant et conversion par double-clic. Vérifications en série 136.

- [x] Plume libre. Le mode Magnétique suit les bords de l’image, pour un
      tracé ou une forme. Vérifications en série 135.

- [x] Transformation manuelle et Déformation. Le contour de la sélection
      reste visible quand la forme se déplace. Vérifications en série 134.

- [x] Aligner les bords. Rendu sur la grille des pixels avec conservation du
      tracé d’origine. Vérifications en série 133.
- [x] Tracés. Options de panneau pour masquer les vignettes ou choisir leur
      taille. Vérifications en série 132.
- [x] Sélection directe. Flèches du clavier pour déplacer les points
      d’ancrage et leurs tangentes. Vérifications en série 131.
- [x] Panneau Formes. Nouveaux groupes, déplacement entre groupes et
      classement par glisser-déposer. Vérifications en série 130.
- [x] Panneau Formes. Renommer et supprimer une forme ou un groupe.
      Vérifications en série 129.
- [x] Panneau Formes. Dépôt d’une forme personnalisée au pointeur sur un
      nouveau calque. Vérifications en série 128.

### Version 0.34.0

- [x] Outil Trait. Création au clic avec longueur, angle, épaisseur et
      placement depuis le centre. Vérifications en série 127.
- [x] Propriétés. Saisie de l’angle du trait autour de son centre.
      Vérifications en série 126.
- [x] Contour des formes. Tirets et espaces personnalisés, décalage et aperçu.
      Vérifications en série 125.
- [x] Exporter sous. WebP avec ou sans perte pour le document et les calques
      choisis, avec aperçu du fichier relu. Vérifications en série 124.
- [x] Exportation rapide du document. WebP et OpenEXR, JPEG progressif et
      choix du format par l’extension. Vérifications en série 123.
- [x] Exporter sous et Exportation rapide. Palette sélective et tramage du GIF
      et du PNG-8. Vérifications en série 122.
- [x] Exportation rapide du document en SVG. Vérifications en série 121.
- [x] Fichier et Calque › Exporter sous. SVG autonome avec tracés et images
      intégrées. Vérifications en série 120.
- [x] Journal des mesures. Conservation facultative des lignes entre deux
      lancements d’Imagine. Vérifications en série 119.
- [x] Espaces de travail. Capture facultative des raccourcis, des menus et
      de la barre d’outils. Vérifications en série 118.
- [x] Repères commentés. Distances au canevas et aux autres calques avec
      Ctrl et Déplacement. Vérifications en série 117.
- [x] Repères commentés. Magnétisme et affichage des intervalles égaux
      entre calques en ligne ou en colonne. Vérifications en série 116.
- [x] Repères commentés. Composants d’un tracé et points d’ancrage.
      Vérifications en série 115.
- [x] Repères commentés. Formes, sélections rectangulaires et elliptiques,
      déplacement du contour ou des pixels. Vérifications en série 114.
- [x] Source de duplication. L’incrustation suit les retouches, y compris
      pendant un trait. Vérifications en série 113.
- [x] Correcteur. Aperçu du raccord de lumière et de couleur pendant le trait.
      Vérifications en série 112.
- [x] Défilement. Les barres et les limites de la vue tiennent compte de la
      largeur affichée des pixels. Vérifications en série 111.
- [x] Format des pixels. Historique, vues partagées et enregistrement dans les
      fichiers Imagine, PSD et PSB. Vérifications en série 110.

- [x] Dernier filtre. Alt + clic rouvre Dispersion avec sa carte et ses réglages
      après fermeture de la source. Vérifications en série 109.

- [x] Noir et blanc. Douze préréglages et échange de fichiers Photoshop `.blw`.
      Vérifications en série 108.

### Version 0.33.0

- [x] Teinte/Saturation. Échange des fichiers Photoshop `.ahu` avec les six
      plages de teinte et les deux états de Redéfinir. Vérifications en série 107.

- [x] Correction sélective. Échange des fichiers Photoshop `.asv` et
      enregistrement de toutes les gammes dans les actions. Vérifications en série 106.

- [x] Exposition. Échanger les préréglages Photoshop `.eap`. Vérifications en série 105.

- [x] Mélangeur de couches. Six préréglages noir et blanc et échange de
      mélanges Photoshop `.cha`. Vérifications en série 104.

- [x] Courbes. Charger et enregistrer les tables au crayon de Photoshop
      (`.amp`) et échantillonner une courbe par points. Vérifications en série 103.

- [x] Courbes. Échanger les courbes par points au format Photoshop `.acv`.
      Vérifications en série 102.

- [x] Niveaux. Huit préréglages et échange de fichiers Photoshop `.alv`.
      Vérifications en série 101.

- [x] Corrections automatiques. Utiliser les couleurs cibles et les écrêtages
      enregistrés pour Ton, Contraste et Couleur automatiques. Vérifications en série 100.

- [x] Dernier filtre. Alt + clic rouvre les réglages mémorisés quand le nom
      du filtre se termine par « … ». Vérifications en série 99.

- [x] Demi-teintes couleur. Régler la trame de chaque encre CMJN séparément
      et identifier les couches actives. Vérifications en série 98.

- [x] Netteté optimisée. Choisir le flou à corriger et orienter la correction
      directionnelle avec le cadran. Vérifications en série 97.

- [x] Netteté optimisée. Régler séparément l’estompage des tons foncés et des
      tons clairs. Vérifications en série 96.

- [x] Flou radial. Conserver le centre dans les actions et les filtres
      dynamiques PSD et PSB. Vérifications en série 95.

- [x] Onde. Régler séparément l’échelle horizontale et l’échelle verticale
      de 1 à 100 %. Vérifications en série 94.

### Version 0.32.0

- [x] Flou radial. Visualiser la trajectoire selon la quantité et la méthode,
      déplacer le centre avec la souris ou le clavier. Vérifications en série 93.

- [x] Fusion HDR Pro. Retrouver les fichiers `.hdt` de Virage HDR, la courbe
      de tonalité, ses sommets et le lissage des contours. Vérifications en série 92.

- [x] Fusion HDR Pro. Prévisualiser le résultat des réglages et de la
      suppression des fantômes sur les sources alignées. Vérifications en série 91.

- [x] Analyse. Appliquer une échelle ou un choix de points de données
      enregistré directement depuis son sous-menu. Vérifications en série 90.

- [x] Remplacement de couleur. Prélever sur l’image dès l’ouverture,
      ajouter ou retirer des échantillons et basculer temporairement
      entre l’image et le masque. Vérifications en série 89.

- [x] Virage HDR. Charger et enregistrer les préréglages Photoshop `.hdt`,
      régler le lissage des contours et marquer les sommets de la courbe.
      Vérifications en série 88.

- [x] Correspondance de la couleur. Enregistrer et recharger les six mesures Lab
      d’une source, y compris après sa fermeture. Vérifications en série 87.

- [x] Correspondance de couleurs. Appliquer un profil ICC abstrait ou un lien
      de périphérique RVB vers RVB. Vérifications en série 86.

- [x] Correspondance de couleurs. Choisir l’ordre des données et de la table
      d’un fichier `.cube` 3D. Vérifications en série 85.

- [x] Tons foncés/Tons clairs. Charger et enregistrer les réglages au format
      JSON et mémoriser les valeurs par défaut. Vérifications en série 84.

- [x] Courbes. Charger et enregistrer les paramètres prédéfinis de PhotoCraft
      (`.pcrv`) et les retrouver dans la liste. Vérifications en série 83.

- [x] Courbes et Niveaux. Prévisualiser l’écrêtage des points noir et blanc
      pendant le glisser. Vérifications en série 82.

- [x] Échelle de mesure. Une règle temporaire mesure la longueur en pixels sur l’image
      pendant que la boîte est ouverte. Vérifications en série 81.

- [x] Analyse. Mémoriser les échelles et les choix de points de données sous
      des noms et les retrouver d’un document à l’autre. Vérifications en série 80.

- [x] Journal des mesures. Export en texte séparé par des tabulations ou en CSV.
      Vérifications en série 79.

- [x] Avec l’outil Déplacement, Ctrl + clic ajoute un repère à la sélection
      ou l’en retire. Vérifications en série 78.

- [x] Panneau Styles. Parcourir les vignettes en grille et filtrer par groupe.
      Imagine mémorise le choix entre grille et liste. Vérifications en série 77.

### Version 0.31.0

- [x] Panneau Styles. Renommer les groupes et les styles de l’utilisateur
      avec F2 ou le menu contextuel. Vérifications en série 76.

- [x] Style de calque. Les valeurs définies par défaut sont conservées
      pour chaque type d’effet. Vérifications en série 75.

- [x] Transformer en cas de dépôt. Pour une grande sélection, un premier
      aperçu réduit précède le calcul complet. Vérifications en série 74.

- [x] Déplacement basé sur le contenu. Les pixels suivent le pointeur et
      Échap annule le glisser. Les calculs dépassés sont interrompus dans
      Transformer en cas de dépôt. Vérifications en séries 72 et 73.

- [x] Pièce. Raccord de lumière accéléré pour l’aperçu des grandes sélections
      et texture à pleine résolution. Vérifications en série 71.

- [x] Remplissage d’après le contenu. Progression de l’aperçu, interruption
      du calcul et prise en compte du dernier réglage. Vérifications en série 70.

- [x] Sélection › Zone de mise au point. Plage et bruit automatiques, avec
      réutilisation de la mesure de netteté. Vérifications en série 69.

- [x] Fichier › Automatisation › Correction de l’objectif. Choix d’un profil
      Lensfun et adaptation aux EXIF de chaque fichier. Vérifications en série 68.

- [x] Filtre › Correction de l’objectif › Rechercher en ligne. Catalogue Lensfun
      consultable hors connexion après le premier téléchargement. Essais en série 67.

- [x] Textures cubiques DDS et tableaux DX10. Un calque nommé par face ou
      texture, dans l’ordre du fichier. Vérifications en série 66.

- [x] Ouverture des DDS BC7 en RVBA sur 8 bits et BC6H en RVB sur 32 bits
      flottants, y compris les valeurs négatives. Comparaisons en série 65.

- [x] JPEG 2000 en DICOM sur 8 et 16 bits, avec ou sans perte. Comparaisons des
      gris signés, des couleurs et des fichiers à plusieurs images en série 64.

- [x] JPEG de base en DICOM sur 8 bits, en gris et en couleur. Un calque par
      image, même si elle occupe plusieurs fragments. Comparaisons en série 63.

- [x] Lecture DICOM en RLE sans perte, avec ou sans table de décalages, à l’ouverture
      et dans les dossiers. Comparaisons en série 62.
- [x] Fichier › Scripts › Chargement de plusieurs fichiers DICOM. Un calque par image
      dans l’ordre numérique des fichiers. Les fichiers à plusieurs images s’ouvrent aussi
      en calques depuis Fichier › Ouvrir. Vérifications en série 61.
- [x] Options TIFF. L’ordre IBM PC est disponible avec les calques, y compris les groupes,
      masques, textes, réglages et objets dynamiques. Vérifications en série 60.
- [x] Calques vers fichiers. Exporter un TIFF compressé en JPEG par calque sur fond
      blanc, avec qualité réglable. Contrôles en série 59.
- [x] Options TIFF. Compression JPEG de l’image fusionnée en gris, RVB et CMJN 8 bits
      à une qualité de 0 à 12. Les calques gardent leur compression RLE ou ZIP. Série 58.

### Version 0.30.0

- [x] [Publication du 21 décembre 2026](https://github.com/Antidote1911/imagine/actions/runs/50770824415).
      Les empreintes des six téléchargements correspondent à celles de GitHub et les
      symboles de débogage aux exécutables. Ouverture d’un WebP de 1024 × 1024 pixels
      dans l’AppImage Linux et dans la version portable Windows sous Wine.

- [x] TIFF compressés en JPEG. Ouverture des bandes et tuiles en gris, RVB et CMJN
      8 bits, y compris avec tables JPEG partagées. Comparaisons en série 57.

- [x] Options JPEG. Choix de 3, 4 ou 5 balayages progressifs, estimation de taille et
      mémorisation. Comparaison des passes de 195 JPEG avec Photoshop en série 56.
- [x] JPEG 2000. Lecture des JP2 et des flux J2K, J2C et JPC. Enregistrement JP2 avec
      qualité réglable et profil ICC facultatif en 8 et 16 bits. Contrôles en série 55.
- [x] Publications dans GitHub Actions. `tools/tag_release.sh` contrôle les numéros de la dernière version préparée sur `master`
      et pousse son étiquette, qui lance la construction Linux et Windows. Voir le
      [guide de publication](docs/building.fr.md#publier-une-version).
- [x] JPEG XL. Lecture et écriture des images fixes en 8, 16 et 32 bits flottants, en gris
      ou en RVB, avec transparence et profil ICC. À 100 %, l’image fusionnée est enregistrée
      sans perte. Contrôles de compatibilité en série 54.
- [x] Outil Déplacement. Le fond et le contour des formes suivent le tracé bleu dès le
      premier mouvement, à la souris et au clavier. Vérifications en série 53.
- [x] Ouverture et enregistrement des fichiers WebP même sans le module WebP de Qt.
      Orientation EXIF, transparence, profil ICC et import des images animées en calques,
      vérifiés en série 52.
- [x] Options DDS. Choisir la transparence des calques ou une couche alpha, même si le document
      en contient plusieurs. Les couleurs invisibles ne créent plus de liseré dans les mipmaps.
- [x] Enregistrer sous et Enregistrer une copie. Export AVIF en 8 ou 10 bits, qualité de 1 à
      100, transparence et profil ICC facultatif. Contrôles de compatibilité en série 50.
- [x] Tables de correspondance des couleurs. Calcul en virgule flottante sur les calques
      visibles en RVB, ou sur les seuls réglages sélectionnés au premier niveau. En Lab et en
      CMJN, tous les réglages visibles du premier niveau ou la sélection. Essais en série 49.
- [x] Fichier › Exportation › Tables de correspondance des couleurs. Export simultané en
      3DL, CUBE, CSP et Profil ICC sous le même nom. Les fichiers à remplacer sont énumérés
      avant l’écriture. Contrôles de lecture, des gris sombres et des grilles en série 48.
- [x] TIFF à calques. Les références aux objets liés ne forcent plus l’ouverture de la seule
      image fusionnée en ordre Intel. Les sources ne sont jamais consultées à l’ouverture.
- [x] Objets dynamiques. Rééditer le lien au fichier fonctionne aussi sur les aperçus sans
      copie. Un seul choix et une seule annulation pour toutes les occurrences intactes.
      La copie partagée d’Imagine survit au réenregistrement des liens dans Photoshop.
      Si Photoshop refuse de réenregistrer un ancien lien créé par Imagine (erreur −32005),
      ouvrir le fichier dans une version qui inclut `3a7aff6` et en enregistrer une copie.
      Cette correction est postérieure à la 0.29.0.
- [x] Contrôles sur `3a7aff6`. Les 567 tests d’interface passent, ainsi que les tests
      du moteur avec 446 PSD et PSB. Les essais ciblés sur les liens et les TIFF passent
      sous AddressSanitizer et UndefinedBehaviorSanitizer.

### Version 0.29.0

- [x] Publication du 21 décembre 2026. Construction et tests Linux et Windows réussis.
      Les six fichiers téléchargés correspondent aux empreintes publiées. Les symboles
      de débogage correspondent aux exécutables et l’AppImage annonce la version 0.29.0.
- [x] PSD et PSB. Les 47 filtres de la galerie reconnaissent les noms courts et longs.
      Les cadres restent modifiables dans Photoshop et PhotoCraft. Les contours des formes
      acceptent dégradés et motifs. Le lissage des courbes peut encore différer.
- [x] TIFF en ordre Intel. Lecture des calques de texte, plans de travail, formes, cadres,
      styles, objets incorporés, filtres dynamiques et réglages avec compression RLE et ZIP.
- [x] Correspondance de couleurs. Le profil de liaison ICC accompagne la table 3D dans
      les PSD et PSB et restaure le rendu dans Photoshop quand la table d’origine est présente.
- [x] Néon. La taille négative inverse les tons. Deux flous règlent la part du papier et
      l’étendue de la lueur. Chaque Néon garde sa propre couleur en PSD et PSB, y compris dans
      une pile. Les anciens fichiers sans couleur explicite retrouvent le bleu initial.
      L’écart RVB moyen avec Photoshop 28.1 passe de 47,17 à 0,15 sur 255 sur la mire couleur.
      Les 26 réglages progressent sur les trois mires, transitions et textures comprises.
- [x] Contour encré, Noir/Blanc et Sumi-e. Le trait suit les diagonales du pinceau et le contraste
      dépend des tons de toute l’image. Sumi-e dépose l’encre sur les ruptures de pente du côté sombre.
- [x] Crayon Conté. Le premier plan recouvre l’arrière-plan sur un papier gris. Chaque niveau
      dose son propre pigment. Le relief de la texture modifie l’adhérence des deux poudres.
- [x] Photocopie compare deux flous du même gris en prolongeant les bords de la source.
      Pour les 30 réglages noir et blanc sur quatre mires, les 120 rendus correspondent à
      Photoshop 28.1 au pixel près. Avec une palette personnalisée, l’arrondi peut différer.
- [x] Contour postérisé conserve les teintes et limite la luminosité à des paliers de 128 à 2
      niveaux. L’intensité du tracé dépend du contraste des bords sur toute l’image.
      Au réglage initial, l’écart RVB moyen passe de 27,44 à 0,97 sur 255 sur la mire couleur.
- [x] Fresque et Aquarelle. Les zones de petits détails retiennent davantage de pigment.
      L’intensité des ombres d’Aquarelle déplace le point noir de huit centiles par cran.
      Les deux effets et les trois filtres de contours de la série 7 étalent aussi les images
      sans noir ni blanc sur la gamme des tons disponibles.
- [x] Placage de texture et Crayon Conté partagent le même relief de toile, de brique, de toile de
      jute ou de grès. L’échelle agit sur le pas de la texture et la pente des reliefs. Le grès
      retrouve un contraste proche de Photoshop, avec un grain placé différemment.
- [x] Diagonales et Contour lumineux. La balance des directions mélange les deux traits autour
      des changements de ton. Le contour compare les extrêmes locaux de chaque canal après lissage
      médian. Sur les quatre mires, les 260 rendus correspondent à Photoshop 28.1 au pixel près.
- [x] Emballage plastique. Les pentes déplacent le reflet sur les deux axes du document.
      Le lissage précède l’éclairage. À intensité nulle, l’image reste intacte.
- [x] Pastels et Sous-couche utilisent les quatre reliefs de Placage de texture. Pastels dépose les
      traits sur une seule face du grain. Les 41 longueurs de trait et les 20 niveaux de détail
      sont vérifiés sur deux textures chargées. Sous-couche préserve les aplats et montre
      davantage de texture dans les régions contrastées.
- [x] Contour accentué, Croisillons et Couteau à palette. Sur les quatre mires de la série 10,
      les 436 rendus coïncident avec les PNG de Photoshop 28.1. Les essais couvrent les teintes
      saturées, les tailles paires et les passages successifs au bord du document.

- [x] Barbouillage. Les six brosses donnent les mêmes pixels que Photoshop 28.1 pour les
      380 comparaisons à la taille initiale de la série 13. Scintillement resserre les plages
      claires avant l’accentuation. La série 15 vérifie les 50 diamètres avec le champ de
      taille utilisé par Photoshop.
- [x] Verre. La pente et l’épaisseur du relief déterminent le déplacement des pixels.
      Le lissage agit sur la surface puis sur les coordonnées du prélèvement. Les quatre
      motifs standard et les textures chargées utilisent le même calcul de réfraction.

- [x] Un filtre dynamique lié à une texture Photoshop conserve son rendu et son lien.
      Le double-clic permet d’en choisir une copie à incorporer dans la galerie.
- [x] Charger une texture dans Placage de texture, Sous-couche, Pastels, Crayon Conté et Verre.
      La copie en niveaux de gris accompagne chaque effet dans la pile, les actions et les filtres
      dynamiques. Au-delà de 512 px de côté, la copie est réduite en gardant ses proportions.
      L’interface indique le motif utilisé si Photoshop recalcule le filtre dynamique.

- [x] Préférences › Modules externes. L’option « Afficher tous les groupes et noms de la
      Galerie de filtres » affiche les 47 effets dans le menu Filtre. Chaque accès direct
      mémorise le réglage de son effet sans remplacer la pile de la galerie.

- [x] Découpage. Le tracé suit séparément chaque seuil de gris. La simplicité espace les
      sommets et élimine les petits contours. La fidélité préserve les angles. Les 140 réglages
      de la série 12 progressent, y compris les 17 en retrait. Écart moyen de 0,67 sur 255.
- [x] Pinceau à sec. La taille détermine le côté clair ou sombre de la touche. Le détail et
      la texture règlent le choix des couleurs. Les 218 comparaisons de la série 12 donnent
      les mêmes pixels que Photoshop 28.1 sur les mires opaques en RVB 8 bits.

- [x] Papier gaufré. La balance sépare deux hauteurs de papier. Le grain modifie le relief
      avant la mise en couleur. Sur les cinq mires de la série 14, les 140 rendus sans grain
      reproduisent les pixels de Photoshop. Avec grain, l’écart moyen des histogrammes descend
      à 0,09 sur 255. Le placement des grains diffère entre deux passages de Photoshop.

- [x] PSD et PSB. Photoshop tient compte de la taille de Barbouillage et des niveaux de
      Réticulation à la réouverture. Imagine conserve la lecture des anciennes clés et écrit
      les nouveaux champs à la sauvegarde. Les doublons contradictoires restent en lecture seule.

- [x] Réticulation. Les niveaux de premier plan et d’arrière-plan règlent les seuils
      de l’histogramme. La densité règle le ton et le contraste du grain. Sur 410 essais,
      l’écart moyen des histogrammes passe de 57,42 à 4,00 sur 255.

- [x] Vitrail. La lumière centrale agit jusque dans les noirs. Les joints suivent la limite
      des cellules et le bord du document. La taille des morceaux augmente plus rapidement
      au-delà de 40. Sur 285 comparaisons, 265 progressent pour les histogrammes.

- [x] Patchwork. Les carrés de 5 à 15 pixels prennent la couleur moyenne de la zone couverte.
      Le relief éclaire les coutures et les changements de ton. Les 280 essais de la série 16
      progressent à la fois pour les histogrammes et pour l’écart par pixel.

- [x] Effet mosaïque. Les joints gardent la teinte de l’image et leur éclaircissement dépend
      du ton de départ. Le relief agit aussi dans les carreaux. L’écart moyen des histogrammes
      passe de 35,86 à 0,56 sur 255 sur les 265 essais de la série 16.

- [x] Craie/Fusain. Les seuils suivent les tons de l’image, la pression agit sur les deux
      diagonales et le fusain recouvre la craie sur du papier gris. Les 380 essais progressent
      pour les tons et l’écart par pixel.

- [x] Grain photo. La zone de lumière se règle sur les valeurs de l’image avant le grain.
      Les 125 rendus sans grain de la série 17 correspondent à Photoshop au pixel près.

- [x] Lueur diffuse. Deux moyennes de 25 pixels diffusent la lumière. Sans grain, les 125
      rendus de la série 17, les 276 du complément et les 25 essais avec un arrière-plan
      coloré sont identiques à ceux de Photoshop au pixel près.

- [x] Vitrail. Au-delà de la taille 40, la surface du document détermine le nombre de cellules.
      L’écart moyen sur le nombre de morceaux passe de 22,38 % à 4,66 % sur les cinq dimensions
      de la série 18.

- [x] Contour encré. Le contraste local oriente le trait entre les deux diagonales. Les 382
      comparaisons de la série 19 correspondent à Photoshop au pixel près.

- [x] Sumi-e. Le trait revient sur la diagonale opposée après le dépôt d’encre. Les 464
      comparaisons de la série 19 correspondent à Photoshop au pixel près.

- [x] Plâtre. Les huit éclairages suivent le biseau, y compris au bord du document. Les
      464 comparaisons de la série 20 correspondent à Photoshop au pixel près.

- [x] Filtre Tampon. La balance et le lissage préservent les traits fins sur les bords
      contrastés. Les 633 comparaisons de la série 20 sont identiques à celles de Photoshop.

- [x] Bas-relief et Emballage plastique. La projection des pentes et l’arrondi du reflet
      reproduisent les 934 rendus de référence de la série 21 au pixel près.

- [x] Fusain et Crayon de couleur. La pression dépend des ruptures de ton sur une diagonale.
      Les 1 282 comparaisons de la série 22 correspondent à Photoshop au pixel près.

- [x] Chrome et Motif de demi-teintes. Les 2 309 comparaisons des séries 23 et 24 sont
      identiques au pixel près. Après recalcul, les cinq PSD des séries 2 et 3, y compris
      la pile Chrome puis points, retrouvent le rendu réenregistré par Photoshop.

- [x] Aquarelle. Les ombres suivent les détails fins jusqu’aux bords du document.
      Les 774 comparaisons de la série 25 correspondent à Photoshop au pixel près.

- [x] Fresque. Les contrastes sont mesurés avant le lissage et la couleur reste celle
      du pixel d’origine. Les 750 rendus de la série 25 correspondent à Photoshop au pixel près.

- [x] Réticulation sans grain. Les 574 rendus de la série 26, dont les neuf essais
      en couleur, correspondent à Photoshop au pixel près.

- [x] Réticulation avec grain. Les 551 comparaisons d’histogrammes se rapprochent
      de Photoshop. Les grains restent fixes entre l’aperçu et le rendu dans Imagine.

### Version 0.28.0

- [x] Fermeture de la fenêtre. Les vues des documents fermés, y compris les fenêtres flottantes,
      sont détruites au plus tard avec leur page et ne reçoivent plus d’événement après la fermeture.
- [x] Fusion HDR Pro (#15236). En cas d’égalité, l’alignement reste au plus près de la position trouvée.
      Un contrôle par régions évite de décaler le fond pour suivre un sujet mobile.
- [x] Correspondance de la couleur (#25755). Conservation des détails avec une source uniforme ou presque.
      Le Fondu n’agit qu’avec une source explicite.
- [x] Nouveau groupe (#25794, #25796, #25799). Le groupe vide se place au-dessus des calques écrêtés,
      du groupe ouvert ou du frère sélectionné le plus haut. Nouveau calque conserve ses propres règles.
- [x] Photomerge (#16709). Quand l’alignement échoue pour toutes les images, la fusion conserve les pixels
      de chaque source avec un masque et un instantané avant fusion. Les bords ne sont pas remplis.
- [x] Densité + (#12665). L’aérographe accumule jusqu’à l’effet d’un passage à 100 % d’exposition.
- [x] Préférences › Général (#25924). Création facultative d’un calque de pixels au premier trait du Pinceau
      sur du texte ou un objet dynamique. L’annulation du trait retire aussi le calque.
- [x] Noir et blanc. Refus du calque RVB vide sans modifier l’historique, prise en compte de la visibilité
      et du mode de couleur, maintien du réglage sur les masques et les objets dynamiques compatibles.
- [x] Ouverture des grands JPEG séquentiels 8 bits par bandes avec libjpeg-turbo. Contrôle de la mémoire
      avant le décodage. Les JPEG progressifs, à plusieurs passes ou à réorienter restent lus par Qt.
      Essai sous Linux sur une mire JPEG RVB de 6 000 × 4 000 pixels. Le pic de mémoire du processus
      de lecture passe de 331 à 155 Mio par rapport à la version 0.27.0, à pixels RGBA identiques.
- [x] Aller-retour de quatre PSD et d’un PSB entre Imagine et Photoshop 28.1 sous Windows.
      Les cinq fichiers s’ouvrent dans Photoshop sans message ni différence visible avec les aperçus.
      Après réenregistrement, Imagine les relit sans avertissement. Le profil ICC et les 164 673 pixels
      de chaque image sont identiques aux originaux. La pile d’écrêtage conserve ses deux calques
      écrêtés et son groupe vide en PSD comme en PSB. Les objets dynamiques gardent les réglages
      de Chrome seul et de Chrome suivi de Motif de demi-teintes.
- [x] Deuxième série avec Photoshop 28.1. Imagine relit les quatre modifications effectuées
      sous Windows. Chrome garde Détail 2, le Motif de demi-teintes garde Taille 9, le masque
      vectoriel garde une densité de 60 % et le contour du PSB mesure 18 px. Un réexport direct
      sans retouche conserve les quatre images fusionnées à l’identique.
- [x] Troisième série avec Photoshop 28.1. Les trois PSD s’ouvrent sans message dans Photoshop.
      Imagine relit les trois modifications sans avertissement. Sur les cinq PSD de la galerie
      des séries 2 et 3, l’ouverture et la double annulation après masquage et réactivation
      restituent exactement les 164 673 pixels de chaque rendu Photoshop. Avant et après
      recalcul, Imagine conserve les réglages et les pixels lors du réexport en PSD et en PSB,
      directement ou après passage par le format Imagine.
- [x] Premier recalcul de Chrome et du Motif de demi-teintes à points sur les séries 2 et 3.
      Les mires ont révélé deux écarts dans les calculs repris de PhotoCraft.
      Chrome calcule désormais les reflets d’après la pente
      du gris et la trame à points de taille 9 se répète tous les 38 pixels. Après réactivation,
      l’écart absolu moyen par composante RVB sur 255 passe de 101,52 à 3,43 pour Chrome
      (Détail 2), de 101,18 à 5,69 pour Détail 7, de 101,64 à 3,56 pour le motif seul
      et de 122,23 à 6,16 pour Chrome suivi du motif.
- [x] [Essais automatisés de Photoshop 28.1 avec Lutris et Wine](#essais-photoshop-avec-lutris-et-wine).
      Les cinq filtres dynamiques des séries 2 et 3 ont été modifiés par script. Les cinq PNG
      et les images fusionnées des cinq PSD reproduisent les références Windows au pixel près.
      Les 40 rendus de Chrome et des motifs de demi-teintes sont identiques entre deux sessions
      Wine indépendantes. Les écarts avec le moteur d’Imagine sont suivis en section 4.
- [x] Série 5, Motif de demi-teintes. Sur six couples taille/contraste par motif, l’écart absolu
      moyen par composante RVB sur 255 passe de 92,74 à 3,04 pour les lignes, de 93,81 à 3,93
      pour les cercles et de 9,65 à 3,47 pour les points. Les 18 rendus progressent.
- [x] Chrome. Sur 67 couples Détail/Lissage, l’écart moyen passe de 7,03 à 5,18 sur la mire RVB
      et de 15,71 à 7,47 sur les transitions franches. La pile Chrome puis points passe de 6,16
      à 5,85. Les cinq filtres dynamiques conservent leurs paramètres et leur image lors des
      réexports PSD et PSB avant et après recalcul, y compris via le format Imagine.
- [x] Galerie en PSD et PSB. Lecture des identifiants longs et des deux types de direction
      de Plume calligraphique et Aérographe. Les 47 effets restent modifiables en série 34.
- [x] Masques et styles. Six densités de masque vectoriel et seize variantes d’ombre et de contour
      relues et réexportées en PSD et PSB. À 60 % de densité, le nombre de pixels différents de
      Photoshop passe de 35 028 à 879 sur 164 673. Pour le contour de 18 px, il passe de 3 461
      à 1 088. Pour 24 et 32 px, l’écart maximal passe respectivement de 123 et 175 à 2 sur 255.
- [x] Masques vectoriels 8 bits. Lissage des courbes et des obliques sur une grille de
      17 × 15 points. Sur l’ellipse à 100 %, l’écart maximal passe de 9 à 3 sur 255.
- [x] Contours de calque. Les épaisseurs entières sur bords francs des séries 35 et 36
      donnent les mêmes pixels que Photoshop 28.1 sur les 438 essais sans ombre.
- [x] Comparaison des 47 filtres aux réglages initiaux d’Imagine. Sur la mire RVB, deux passages
      de Photoshop donnent 29 rendus identiques entre eux et 18 variables. Le comparateur classe
      les deux groupes séparément.
- [x] Série 6. Fusain et Crayon de couleur distinguent les aplats, les traits et le grain.
      Tampon suit les seuils de la rampe de gris. Plâtre et Bas-relief éclairent la surface selon
      sa position dans le document. Sur les trois mires, 302 rendus se rapprochent de Photoshop
      et quatre étaient déjà identiques. La moyenne des 306 écarts passe de 88,67 à 9,34 sur 255.
- [x] Bas-relief en PSD et PSB. Photoshop attend `LghD` pour la direction, tandis que Plâtre attend
      `LghP`. Les anciens fichiers Imagine avec `LghP` restent lisibles. Un filtre inchangé conserve
      son descripteur original. Après modification des réglages, Imagine écrit la clé attendue.

### Version 0.27.0

- [x] Accueil. « Demander » propose la vignette à l’enregistrement interactif en Imagine, PSD ou PSB.
      Un dialogue unique permet de choisir indépendamment la vignette et l’image fusionnée.
- [x] Correction de l’objectif. Cadran d’angle, chargement de plusieurs profils locaux et recherche par
      fabricant, boîtier et objectif parmi les 16 derniers profils LCP. La distance du sujet dans les EXIF
      complète la focale et l’ouverture, y compris en traitement par lot.
- [x] Filtre dynamique Correction de l’objectif. Le document Imagine et les actions emportent le profil
      et les réglages. L’aperçu repart de l’image avant le filtre et réduit les grandes photos par lignes.
- [x] Options d’enregistrement. Cache JPEG avec couleur de premier plan, d’arrière-plan, blanc, noir
      ou couleur personnalisée. Choix de l’ordre des pixels en TIFF et des octets pour une image aplatie.
      Targa 16 bits RVB 5:5:5, compression RLE facultative et DDS BC4 ou BC5.
- [x] Relecture TIFF. Les couches alpha, les avertissements et le profil d’une image précédente ne
      sont plus repris en cas de réutilisation du tampon.
- [x] Retouche beauté 2.1.0. Quatre préréglages et trois onglets dans le module WebAssembly.
- [x] Taille de l’image et de la zone de travail. Unité Colonnes et gouttière réglables dans
      Unités et règles. Poids de l’image selon le mode et la profondeur. Aperçu du rééchantillonnage,
      avec zoom et déplacement, dans Taille de l’image.
- [x] Échantillonnage. Réglage distinct pour la Baguette magique et suivi des points et de leur
      mode d’affichage lors du recadrage en perspective, de l’annulation et du rétablissement.
- [x] Navigation. Zoom et rotation au pavé tactile, cadrage des vues tournées et raccourcis
      d’outils temporaires. Relâcher une touche pendant un trait laisse le geste se terminer.
- [x] Retouche. Dynamique de forme et Diffusion pour les tampons, intensité commune à Goutte d’eau,
      Netteté et Doigt, couverture maximale par centre avec Protéger les détails. Netteté et Doigt
      travaillent en mode Normal hors du RVB 8 bits.
- [x] Forme d’historique artistique en 16 bits. Le motif du refus dépend de la source, du calque,
      de sa visibilité, de ses verrous et du contenu du groupe.
- [x] Pot de peinture en couleurs indexées. Seuil et Fondu, lissage désactivé, alerte en mode
      Effacer et étape d’historique sous 50 % d’opacité. Le Remplissage de contour indique aussi Seuil.
- [x] Filtre Personnalisé. Chargement et enregistrement des fichiers Photoshop ACF, avec vérification
      de la grille, de l’échelle et du décalage avant tout changement de l’aperçu.
- [x] Remplissage en dégradé. Déplacement du centre sur l’image depuis la boîte et réinitialisation
      de l’alignement dans le cadre du masque ou du document.

### Version 0.26.0

- [x] PSD et PSB. Les ressources et blocs inconnus du document et des calques survivent à un
      enregistrement intermédiaire en `.imagine`. Un rendu remplacé ne réactive pas son ancienne source.
- [x] Niveaux, Courbes et Mélangeur de couches sur les encres CMJN et les axes Lab. Lecture des variantes
      reconnues de Lumière. Imagine conserve Lumière, Clarté et correction du voile et Grain dans un bloc privé.
- [x] Galerie de filtres dynamiques. Lecture et écriture des 47 effets, des choix, de l’ordre et de la
      visibilité. Une option inconnue garde le descripteur entier.
- [x] Objets liés. Copie du contenu et lien relatif dans le PSD. Réédition manuelle du lien. Maillage
      adaptatif des transformations composées et mémorisation du mode d’empilement par Imagine.
- [x] Dispersion. Remplacement manuel d’une carte externe. Tons foncés/Tons clairs personnalisés.
      Les paramètres supplémentaires de Camera Raw sont conservés dans une extension Imagine.
- [x] Formes sans fond et contours en dégradé ou en motif, y compris sur les cadres. Conservation de la
      référence au tracé du texte lors d'une édition. Échantillonnages, groupes et débords des tranches.
      « Demander » propose l’image fusionnée à l’enregistrement interactif d’un PSD ou PSB.
- [x] Essai sur 17 fichiers PSD et PSB d’ag-psd avec passage par le format Imagine. ag-psd relit les
      dimensions et le nombre de calques des 17 sorties. Les trois exemples de texte sur tracé gardent
      leurs courbes après modification du texte. Le corpus local se choisit avec `IMAGINE_PSD_CORPUS`.

### Version 0.25.0

- [x] Diagnostic facultatif des plantages. Journal local des 100 dernières étapes, contexte de la cible,
      mémoire, trace native si disponible, chronologie et export JSON dans Aide. Résolution hors ligne avec
      les symboles de la construction correspondante.
- [x] Tampon de clonage et Pinceau correcteur. Un groupe sans masque ciblé ne provoque plus
      de plantage au prélèvement. Si la source devient illisible, l’aperçu disparaît et le trait est refusé.
- [x] Peinture, retouche et réglages. Vérification de la cible sur les groupes et les calques vides.
      Les aperçus sont annulés sur leur cible d’origine quand on change de calque, de masque ou de couche.

### Version 0.24.0

- [x] Exporter sous. Comparaison avant et après compression, zoom et déplacement synchronisés,
      aperçu d’un calque ou d’une taille de sortie au choix.
- [x] Métadonnées JPEG. Lecture et écriture des huit champs élémentaires en XMP et filtrage à l’export.
- [x] Calques, compositions et plans de travail vers fichiers. PNG-8 et Targa 24 ou 32 bits.
- [x] Plage de couleurs, Teinte/Saturation et Zone de mise au point. Prélèvements, préréglages,
      modes d’affichage et pinceaux de correction de la sélection.

- [x] Processeur d’images. Développement commun à partir du premier RAW, configurations JSON,
      sous-dossiers, numérotation ou exclusion des doublons et bilan enregistrable.

- [x] Réduction du bruit. Intensité et conservation des détails par couche RVB avant les réglages
      généraux, aperçu à 100 % déplaçable et préréglages JSON.

- [x] Pinceau de réglage. Lumière et ses six curseurs, température et teinte dans Couleur et vibrance,
      barre contextuelle synchronisée avec les options. Les PSD conservent la balance des blancs de Vibrance.

- [x] Calques de réglage Clarté et correction du voile et Grain. Calcul sur la pile, propriétés
      en direct, masques, opacité, historique et conservation dans le format Imagine.
      Le Pinceau de réglage propose les deux effets.

- [x] Profils LCP de zoom et fisheye. Interpolation par focale et ouverture EXIF, préréglages
      de correction au format JSON avec leur profil, traitement par lots avec sous-dossiers.

- [x] RAW incorporé dans un objet dynamique Imagine. Double-clic pour reprendre le développement
      depuis le capteur, recadrage avec rotation, lecture et enregistrement explicite des réglages XMP.

- [x] Filtre de développement RAW. Loupe, Main et affichage à 100 % avec calcul du détail en
      arrière-plan jusqu’à 64 Mipixels. Avant garde le cadrage. Cinq zones de l’histogramme,
      alertes d’écrêtage, neuf sondes RVB ou Lab, vectorscope et histogramme détachable.

- [x] Ouverture des RAW. Lecture par LibRaw, développement ProPhoto 16 bits, préférences RAW,
      chargement du fichier .xmp adjacent, aperçu dans Camera Raw et ouverture directe en traitement par lots.

- [x] Correction de l’objectif. Critères EXIF, focale équivalente et profil LCP rectilinéaire
      dans le filtre et en traitement par lot.
- [x] Lecture de l’image principale des fichiers HEIF, HEIC et AVIF.
- [x] TIFF à calques avec image fusionnée, compression RLE ou ZIP et copie aplatie.
      Le Processeur d’images conserve la pile dans le TIFF.
- [x] Filtre dynamique Camera Raw dans les PSD et PSB pour les réglages reconnus des processus 5 et 6.

### Version 0.23.0

- [x] Options d’historique. En mode non linéaire, une nouvelle retouche conserve les états suivants.
      Supprimer ne retire que la ligne choisie. La visibilité des calques peut être exclue de l’historique.
      Annuler une composition ou un instantané rétablit la visibilité des calques concernés.
- [x] Recadrage. Déplacer et tourner la photo sous un cadre droit par défaut. La roue dentée propose
      « Centrer l’aperçu » et le mode classique, accessible aussi avec P pendant le recadrage. Les flèches
      déplacent la photo ou le cadre de 1 pixel, de 10 avec Maj. L’aperçu montre les pixels conservés
      hors du canevas. Un plan de travail unique couvrant tout le canevas suit le cadre à la validation.
      Avec des proportions libres, « Sélection » reprend les limites de la sélection dans les deux barres.
      Les champs signalent et corrigent les valeurs hors limites à la validation (#19769, #19770).
- [x] Informations. L et H suivent le cadre de recadrage en direct, dans l’unité des règles.
      La mesure suit les côtés du cadre, même après rotation et avant rééchantillonnage (#3145).
- [x] Informations. Les options de panneau conservent les deux lectures, leur échelle, les lignes d’état
      et les astuces des huit outils documentés dans PhotoCraft. L’unité suit les règles. Ctrl + Pipette
      déplace un échantillon et les sélecteurs de premier plan et d’arrière-plan prélèvent sur l’image
      (#11749, #17728, #17908, #17963, #19717, #19899).
- [x] Navigation. Ctrl + glisser cadre la zone à afficher, Échap annule le tracé et Ctrl + clic
      zoome d’un cran. Les options du panneau mémorisent la couleur du cadre, prédéfinie ou personnalisée.
- [x] Histogramme. « Composite de réglage » compte les pixels jusqu’au réglage actif inclus, même
      dans un groupe. « Calque sélectionné » tient compte des masques et des groupes. Les vues étendues
      retrouvent la source choisie, la vue compacte montre l’image entière. Le graphique conserve la
      plage tracée, indique les échantillons et superpose le tracé d’origine pendant un aperçu.
      Les grandes images sont comptées en arrière-plan avec les niveaux de cache de PhotoCraft.
      « Actualisation sans cache » relance le calcul exact. Le niveau 1 le rend systématique.

### Écarts qui restent

#### Fichiers et affichage

- [ ] Accueil. L'icône générique reste pour les fichiers sans aperçu exploitable qui dépassent les limites
      de décodage et les PSD et PSB sans JPEG ni image fusionnée véritable. Pour limiter le coût à l'enregistrement,
      Imagine omet le PNG au-delà de 64 Mipixels ou de 512 Mipixels cumulés sur les calques.
      En traitement non interactif, « Demander » conserve la vignette et l’image fusionnée.
- [ ] Maquettes. Les libellés français de la boîte « Paramètres de la maquette » restent à vérifier.
      Ils sont déduits de l'anglais.
- [x] Options JPEG. Les balayages progressifs et les tables de Huffman optimisées sont
      vérifiés en série 56.
- [x] Options TIFF. Compression JPEG de l’image fusionnée et calques en ordre Intel ou Macintosh.
- [x] DDS. Les textures cubiques et les tableaux DX10 s’ouvrent en calques. La lecture des XPM passe par Qt.
- [ ] GIMP (lecture seule, comme PhotoCraft). Un XCF flottant en gamma est ramené en lumière linéaire, celle des
      documents 32 bits (PhotoCraft garde les valeurs telles quelles, ce qui fausse l'affichage) ; le commentaire du XCF
      va dans Fichier › Informations › Description ; un profil ICC illisible ou d'un autre mode est ignoré avec un
      avertissement ; l'étiquette brune de GIMP n'a pas de couleur équivalente (aucune, comme PhotoCraft)
- [ ] Variables et ensembles de données (règles de PhotoCraft) : gardés dans le fichier `.imagine`, pas dans le PSD
      (PhotoCraft non plus) ; le codage Natif (CJK) de l'importation est refusé (PhotoCraft non plus) ; l'exportation
      écrit des PSD seulement (la boîte de PhotoCraft aussi) et s'arrête au premier fichier de remplacement introuvable ;
      les noms de variables ne sont pas vérifiés comme des noms XML (PhotoCraft non plus)
- [ ] Menu Modules externes : libellés français déduits de l'anglais (« Panneau Modules externes », « Parcourir les
      modules externes… », « Gérer les modules externes… »), pas relevés sur un Photoshop français ; la gestion se fait
      dans une boîte d'Imagine (Photoshop ouvre l'application Creative Cloud)
- [ ] Outil Zoom : vitesses du zoom dynamique (×2 pour 150 px) et du zoom maintenu (×2 en 0,6 s) choisies à l'œil,
      celles de Photoshop ne sont pas connues ; « Redimensionner les fenêtres » n'agit que sur un document flottant
      (comme Photoshop, rien pour un onglet) ; « Zoomer sur le point cliqué » est désactivé par défaut, comme Photoshop
- [ ] Aperçu pixel art : PhotoCraft n'en fait qu'une case à cocher ; Imagine montre les pixels nets à tous les zooms
      (affichage sans interpolation), comportement de Photoshop non vérifié. Aperçu du motif : la sélection et
      les extras ne sont dessinés que sur la copie centrale. La sélection déplacée fait le tour (#21860)

#### Correction, sélection et effets

- [x] Correction de l’objectif. Recherche des profils rectilinéaires dans le catalogue Lensfun.
- [ ] Sans EXIF, Imagine prend la plus
      courte focale, la plus grande ouverture et la plus grande distance mesurées. Pour garder la correction
      comme filtre dynamique avec son profil LCP ou Lensfun, enregistrer en Imagine. Le PSD ne conserve que le rendu.
- [ ] Sélection › Ciel : Photoshop emploie un modèle appris ; Imagine suit PhotoCraft (vraisemblance de couleur et de
      texture, croissance depuis le haut, mélange de gaussiennes, filtre guidé), toujours sur l'image fusionnée
- [x] Zone de mise au point. Sept affichages, raccourcis et pinceaux d’ajout et de soustraction sur l’image.
      Les retouches survivent au changement de plage et de bruit. Annulation locale et effacement des traits.
- [x] Zone de mise au point. Estimation du bruit et de la plage sur l’image fusionnée.
      La plage à zéro sélectionne toute l’image. L’augmenter resserre la sélection.
      « Sélectionner et masquer… » ouvre l’espace de travail sur le résultat.
- [ ] Comparer les réglages automatiques et l’échelle du bruit avec Photoshop.
      « Adoucir le contour » est un contour progressif d’un pixel.
- [ ] Sélectionner et masquer. « Améliorer les cheveux » et « Sensible aux objets » sont présents et grisés.
      La détection des cheveux et la segmentation par modèle sont aussi absentes de PhotoCraft.
- [ ] Fluidité : l'outil Visage et le groupe « Fluidité de visage » sont présents et grisés (il faut reconnaître
      les visages) ; « Afficher les repères » et « Afficher l'incrustation de visage » aussi. Le mode « Fusionné » de
      l'arrière-plan suit PhotoCraft, sans mesure de Photoshop. Le fichier de
      maillage (.msh) est propre à Imagine : les maillages de Photoshop ne se lisent pas. Le maillage compte
      64, 40 ou 24 cases sur le grand côté ; 40 est une valeur intermédiaire
- [ ] Menus du clic droit, « Nettoyage du calque » (Améliorer le contour) reste grisé.
      Les barres de défilement recouvrent le bord de la vue au lieu d'être à côté.
- [x] Styles de calque : « Créer un calque » suit PhotoCraft : le biseau donne un seul calque (Photoshop en fait deux, tons clairs
      et tons foncés). Panneau Styles : les styles prédéfinis sont ceux de PhotoCraft (ses propres dessins, pas ceux de
      Photoshop). Groupes de l'utilisateur (Nouveau groupe…, gardés dans les réglages), Charger… et Enregistrer… (`.asl`,
      `core/psd/asl.h` avec importation des motifs). Les effets d'un calque de forme rempli suivent son tracé (#233), série 451
      (`testEffectsFollowPath`).
- [x] Panneau Styles. Vue en grille avec filtre par groupe, vue en liste et
      renommage des groupes et des styles de l’utilisateur.
- [x] Styles de calque. « Définir par défaut » persiste après fermeture d’Imagine.
      « Rétablir les valeurs par défaut » retrouve le réglage de l’effet courant.
- [x] Repères. Ctrl + clic ou Maj + clic avec l’outil Déplacement permet d’en choisir plusieurs.
- [x] Les règles bordent la vue, comme dans Photoshop : série 419, `test_419_objetsb.cpp`.
- [x] Magnétisme : comme dans PhotoCraft, seul le Crayon suit les repères parmi les outils de peinture, et le lasso ne s'aligne
      sur rien.
- [x] Tranches. Le type « Tableau » est conservé et exporté comme une image, règle de PhotoCraft.
- [ ] Sélection d'objet et Sujet utilisent GrabCut et la saillance de PhotoCraft. Photoshop emploie un modèle appris.

#### Texte, retouche et mesures

- [x] Le centre de rotation du cadre de texte se déplace, série 439 (`textPivot439`).
- [ ] Texte : le lissage Windows LCD ignore les sous-pixels et la 3D reste grisée.
- [x] Source de duplication. Sans masquage automatique, les retouches sont
      visibles pendant le trait. L’échantillon du pinceau reste figé au départ.
- [x] Correcteur. Le raccord s’affiche pendant le trait. Au relâchement, le calcul
      complet repart des pixels d’origine et crée une seule étape d’historique.
- [x] Contenu pris en compte (Remplir) : même méthode que PhotoCraft (PatchMatch à plusieurs échelles, pièces de
      7 × 7, vote pondéré, adaptation des couleurs), trous minces mesurés à leur épaisseur (#1366, série 204)
- [x] Remplissage d’après le contenu. Lissage et contour progressif par tracé du Lasso.
      Progression de l’aperçu et abandon des calculs dépassés.
- [ ] Remplissage d’après le contenu. L’image s’affiche une fois le calcul terminé, sans affichage par bandes. Réglages
      retenus par l’étape d’une action, étape vide comprise (#14254, série 204).
- [x] Pièce. Grille réduite pour le raccord de lumière pendant le glisser.
      La texture et le masque restent à pleine résolution. Calcul exact au dépôt.
- [ ] Retirer : pas de mode IA générative (grisé). La complétion est celle de PhotoCraft, descripteurs de texture compris,
      série 251 : mêmes valeurs que lui sur 13 images de synthèse ; pas essayée sur de vraies photos. Accéléré de 1,3 à 2,2
      fois à valeurs identiques, série 255 : long trait de 60 px à 24 Mpx en 3,1 s au lieu de 6,7
- [x] Déplacement basé sur le contenu. Copie sous le pointeur, annulation du glisser
      et interruption de l’aperçu quand le cadre de transformation change.
- [x] Transformer en cas de dépôt. Au-delà de 65 536 pixels dans la zone de départ
      ou d’arrivée, l’application calcule une première approximation, puis le résultat exact.
- [x] Échantillonnage de couleur. La pipette et les points partagent leur taille, indépendante de la
      Baguette magique. Les points suivent la perspective du recadrage et les changements de géométrie
      s’annulent avec l’image. Déplacer un point seul ne crée pas d’étape d’historique.
- [x] Rotation de l’affichage. « Taille écran », le remplissage de l’écran et l’ajustement des calques,
      des plans de travail et des fenêtres flottantes tiennent compte de la rotation et du format des pixels.
- [x] Maintenir une lettre pour un outil temporaire. Durée de 200 à 2 000 ms dans Préférences › Outils.
- [ ] Les gestes de pincement et de rotation dépendent des événements transmis par Qt et le pilote.
      Le sens positif est horaire en vue normale. À confirmer sur pavé tactile physique.
- [x] Analyse. Enregistrer, réutiliser, remplacer et supprimer les paramètres prédéfinis
      de l’échelle de mesure et des points de données.
- [x] Échelle de mesure. Mesurer une longueur directement sur l’image pendant que la boîte est ouverte.
- [x] Les sous-menus d’Analyse donnent accès aux préréglages enregistrés
      de l’échelle de mesure et des points de données.
- [x] Journal des mesures. L’utilisateur peut conserver ses mesures entre deux sessions.
- [x] Journal des mesures. Exporter toutes les lignes ou les lignes sélectionnées en texte tabulé ou en CSV.

#### Filtres et réglages

- [x] Calques de réglage : pipettes vérifiées réglage par réglage ; bouton de réglage sur l'image dans Courbes, Teinte/Saturation
      et Noir et blanc, série 449. Les pas du glisser sont un choix d'Imagine, à comparer à Photoshop.
- [x] Aperçu avec zoom dans les boîtes de filtre (#3769). Vérifications en série 181.
- [ ] Filtres. Onde : le calcul conserve la limite
      de 64 générateurs de PhotoCraft. Dans Netteté optimisée, la réduction du bruit
      diffère de celle de Photoshop sur les points isolés.
      Les filtres de voisinage répètent les pixels du bord du document.
      Dernier filtre rouvre les modules externes (`lastFilterReopensAPlugin`), sauf ceux qui créent un calque.
- [x] Teinte/Saturation. Quatre préréglages Imagine, pipettes de centrage, ajout et retrait,
      quatre poignées de plage et déplacement sur la rampe dans la boîte et les Propriétés.
- [ ] Réglages : bouton « Auto » de Luminosité/Contraste grisé (ni Photoshop ni PhotoCraft ne donnent la méthode) ;
      « Aligner les tons moyens neutres » suit la règle de Couleur automatique (médianes des couches).
      Courbes au crayon :
      Lisser et le retour aux points suivent PhotoCraft (moyenne sur ±3 niveaux, au plus 16 points ajustés sur la
      spline d'Imagine). Bouton Auto de Noir et blanc : recherche de
      PhotoCraft (l'entropie des gris), pas celle de Photoshop ;
      Correspondance de couleurs : les looks d'Adobe ne sont pas fournis (à
      leur place, les huit looks calculés de PhotoCraft) ; profils de liaison RVB vers RVB uniquement ;
      un domaine d'entrée autre que 0..1 est refusé, comme dans PhotoCraft ;
      Correspondance de la couleur : les statistiques
      sont au format JSON d’Imagine, les fichiers Photoshop `.sta` restent à étudier ;
      Virage HDR : le lissage des contours utilise un filtre guidé sur la log-luminance.
      Le rendu peut différer de celui de Photoshop

#### Espaces de travail et typographie

- [x] Espaces de travail personnalisés. Raccourcis clavier, menus et barre d’outils
      peuvent accompagner la disposition des panneaux.
- [x] Repères commentés. Bords et centres des formes et des sélections géométriques,
      déplacement des calques, des pixels sélectionnés et du contour de sélection.
- [x] Repères commentés. Déplacement des composants et des ancrages d’un tracé.
- [x] Repères commentés. Intervalles égaux entre les calques voisins.
- [x] Repères commentés. Distances au calque survolé et aux bords du canevas.
- [x] Format des pixels. Les barres de défilement et les limites de la vue suivent la correction
      sur les axes du document, hors rotation et symétrie de l’affichage.
- [x] Panneau Glyphes : variantes OpenType après leur caractère, « Variantes pour la sélection », insertion et récents avec leur
      fonction, série 249. « Afficher les variantes pour la sélection » : un clic pose la variante. Essais `testTextAlternates`,
      `glyphVariants`, `typeGlyphAlternates`, `glyphsPanel`.
- [x] Variantes de glyphes posées par Photoshop dans un PSD (`Txt2`, `/9 /0`) : lues, et gardées si les caractères ne changent pas, série
      250 (essai `testPsdTextAlternates`). L'essai les injecte dans un PSD d'Imagine : aucun fichier de Photoshop relu.
- [ ] Panneau Glyphes : une variante ajoutée dans Imagine ne tient pas dans un PSD, sauf Variantes stylistiques et les jeux stylistiques ;
      le reste est signalé (il faudrait le numéro du glyphe dans la police de Photoshop).
- [x] Polices manquantes : Qt fournit la police de repli. Imagine détecte les familles absentes et les variantes
      qu'une famille installée n'a pas (#10142, série 202).
- [ ] Texte déformé : les styles sont les approximations de PhotoCraft (pas les formules d'Adobe)
- [x] Texte déformé : clic, sélection, clic droit et ligne de base suivent les lettres dessinées, série 246. Essais `testWarpUnmap`,
      `warpedTextClicks`. Pas essayé : masque de texte, texte vertical ou de paragraphe déformés.
- [ ] Panneau Paragraphe : le sens du paragraphe n'est pas écrit dans le PSD (PhotoCraft non plus). Les listes sont conservées par paragraphe dans les fichiers Imagine.
      En PSD et PSB, les marqueurs apparaissent dans les pixels du calque sans être enregistrés comme attributs de liste.
- [ ] Orthographe : dictionnaires anglais et allemand seulement (ceux de PhotoCraft). Un calque masqué ou verrouillé propose
      Passer ou Tout passer, sans « Ne plus afficher », sans effet dans PhotoCraft.
- [ ] Panneau Caractère : la langue change la césure et la forme des lettres (série 450), mais ne s'écrit pas dans le PSD
      (PhotoCraft non plus) ; crénages Métrique et Optique identiques.
- [ ] Taille de l'aperçu de la police : le texte d'exemple « Exemple » et les tailles en pixels sont des choix d'Imagine, non
      relevés dans Photoshop.

#### Calques, fenêtres et automatisation

- [ ] Sans calque actif, Calque par Copier et Faire apparaître la sélection restent grisés
      (PhotoCraft les laisse actifs pour refuser ensuite « no active layer » :
      une commande active qui ne peut que refuser est traitée comme un défaut)
- [ ] Calque › Masquer tous les objets (règle de PhotoCraft) : un seul masque de fusion, sur le calque actif, avec
      tous les objets trouvés par la détection du sujet ; il remplace un masque existant
- [x] Fenêtre › Disposition : les fenêtres flottantes sont de vraies fenêtres, qui sortent de la principale, série 453. Sous
      Wayland, elles restent dans la zone des documents.
- [ ] À voir sur un écran : fenêtres flottantes sous Windows et macOS, et avec plusieurs écrans (X11 vu avec Openbox sur un seul
      écran, série 455).
- [ ] Menus personnalisés : onze couleurs, série 202 ; couleurs de fond proches de celles de Photoshop, pas relevées ;
      les ensembles enregistrés (fichiers .mnu du dossier menu-sets) nomment les commandes par leur identifiant d'Imagine
      et non par les numéros de Photoshop, que PhotoCraft n'a relevés que pour une dizaine de commandes : un fichier .mnu
      de Photoshop n'est pas lu
- [ ] Personnaliser la barre d'outils : fichiers .tbr lus et écrits, non essayés avec Photoshop
- [x] Tables de correspondance des couleurs. Grille flottante, pile visible en RVB ou réglages
      sélectionnés. Voir les séries 48 et 49 pour les limites de lecture et les essais.
- [ ] Alignement et Fusion automatiques des calques, Photomerge : « Carte de profondeur » et « Contrôle des halos » ne sont pas
      dans la boîte (comme PhotoCraft) ; les photos d'un document à calques n'ont plus leurs données EXIF (lues dans son fichier).
      Un panorama plus grand que la mémoire libre est refusé, série 447 (`panoramaNeedsMemory`).
- [ ] Planche contact II : le Profil suit le mode et reste grisé (profils de travail) ; mise en page et taille des légendes reprises de PhotoCraft
- [x] Colonnes d'icônes sans limite de nombre ; un panneau fermé en flottant se rouvre à sa place. Essais
      `moreThanFourIconColumns`, `closedPanelReopensWhereItFloated`. Dépôt par glisser (série 188) à essayer sous Wayland.
- [x] Réduire en icônes et barre d'état au bas de la zone du document, série 188
- [x] Raccourcis du menu et lettres des outils depuis un panneau flottant (dont Ctrl+Q), série 190 ; à essayer sous Wayland
- [x] Stockage des masques de fusion et des couches alpha : une valeur par pixel au repos, série 186

#### Dimensions, transformations et sortie

- [x] Taille de l'image, limites gardées de l'aperçu (la validation est complète) : au-delà de quatre millions de pixels de
      calcul, il part de l'image fusionnée ; un objet dynamique dont un filtre exige un grand rendu ou la fenêtre garde son rendu
      actuel ; au-delà de 64 fois, Conserver les détails n'accentue pas.
- [ ] Rendu › Flamme, Cadre photo, Arbre (rendus de PhotoCraft) : les dessins sont ceux de PhotoCraft, pas ceux
      de Photoshop ; les 34 arbres et 16 cadres ont les noms de PhotoCraft ; pas de
      choix du type de feuilles ni de « Rendre les formes aléatoires » pour l'arbre
- [x] Modes d'affichage : message à l'entrée du plein écran et panneaux qui paraissent au bord, série 188
- [x] Processeur d'images : réglages XML de Photoshop lus et écrits (le JSON d'Imagine reste lu) ; l'action voit l'image aplatie
      pour le JPEG et les calques pour le PSD et le TIFF, ses enregistrements sont passés, série 447. En traitement récursif au
      même emplacement, les dossiers JPEG, PSD et TIFF sont pris pour des sorties. Pas essayé : un fichier XML relu par Photoshop.
- [x] Chargement des fichiers dans une pile (règles de PhotoCraft) : un fichier à plusieurs calques est aplati. Comparé des deux
      côtés, série 447.
- [x] Assemblage (règles de PhotoCraft) : le document est écrit au format natif ; les objets liés sont copiés dans Links,
      y compris ceux des objets incorporés, jusqu'à huit niveaux (#14081, série 166) ; un fichier lié manquant garde
      son lien
- [x] Rechercher (`Ctrl+F`) : commandes, outils, panneaux et préréglages (pinceaux, formes, dégradés, motifs, styles), série 244.
      Les onglets Apprentissage et Stock restent grisés (pas de contenu en ligne). Essai `searchPresets`.
- [x] Rechercher (`Ctrl+F`) : dernières commandes, nuancier et outils prédéfinis, série 246. Essais `searchRecents`, `searchPresets`.
- [x] Rechercher et remplacer du texte. Surlignage, départ au curseur et question pour un calque masqué ou verrouillé faits,
      série 187 ; fenêtre qui reste ouverte et champs retenus, série 202 ; surlignage d'un texte déformé et
      défilement de la vue jusqu'à l'occurrence, série 244 (essai `findReplaceShowsMatch`)
- [x] Copier CSS (règles de PhotoCraft) : border-radius, line-height et place du texte de point d'après sa police, série 244.
      Un interlignage automatique s'écrit 1.2. Essais `copyCss`, `testLayerCss`.
- [x] Fichier › Informations. Les huit champs élémentaires sont relus et enregistrés en JPEG (XMP APP1),
      en PNG et dans le format natif. Exporter sous et Exportation rapide filtrent aussi le XMP en JPEG.
- [x] Informations. Les douze catégories, série 204 : sept sont vides, comme dans PhotoCraft, et Modèles… y est grisé aussi. Paquet
      XMP du document gardé et montré en entier ; en JPEG, un seul segment (l’historique des ancêtres part en premier).
- [ ] Imprimer (règles de PhotoCraft) : gestion des couleurs par l'imprimante ou par Imagine (profil, mode de rendu, point noir),
      séparations et aperçu de l'épreuve, série 245 (essais `printColors`, `printColorDialog`). Restes : options PostScript
      grisées ; une imprimante du système reçoit les couleurs converties sans profil joint (sRVB quand l'imprimante gère ; un
      profil CMJN demande Linux et Qt 6.8) ; rien n'a été vérifié sur une vraie imprimante. Écarts : Imagine aplatit avant de
      convertir (PhotoCraft convertit les calques) ; épreuve, couleurs non imprimables, blanc du papier et Négatif en plus ; le
      format du papier est aussi dans la boîte (Photoshop le laisse aux paramètres de l'imprimante) ; « Enregistrer au format
      PDF » est ajouté à la liste des imprimantes
- [x] Exporter sous. Zoom, déplacement et comparaison synchronisée de l’original à la taille de sortie
      et du fichier relu. Choix de la taille et du calque prévisualisés. La conversion en sRVB est active.
- [x] Exporter sous. SVG autonome et WebP avec aperçu du fichier relu.
- [x] Exporter sous et Exportation rapide. La palette du GIF et du PNG-8
      est calculée sur l’image selon les réglages de PhotoCraft.
- [ ] Echelle basée sur le contenu (règles de PhotoCraft) : l'aperçu est calculé sur une copie réduite (256 px)
      et se montre dans la pile (mode, masque, style, calques du dessus), série 189. Point de référence fait, série 187. Sur l'arrière-plan, la place laissée prend la couleur
      d'arrière-plan
- [x] Rogner et redresser les photos. Recherche sur l’image fusionnée, dans la sélection
      si elle existe. Les copies sont numérotées dans l’ordre de lecture. Voir la série 146.
- [ ] Déformation : les flèches déplacent tout le cylindre (PhotoCraft choisit une poignée par Page précédente et suivante, sans
      place pour ce focus dans le canevas d'Imagine) ; un cylindre vertical ou distordu lu dans un PSD reste illisible, comme dans
      PhotoCraft (seul l'horizontal a été mesuré). Les noms français des styles sont à vérifier sur Photoshop.
- [ ] Transformation manuelle : (Torsion et Perspective sont faites : coins libres, Ctrl sur
      un coin, Ctrl + Alt + Maj pour la perspective ; un calque de texte ne se tord pas). Point de référence et X, Y relatifs faits, série 187. Six méthodes d’interpolation, série 192 ; la
      préférence Interpolation de l’image est portée en série 195. L’aperçu d’un calque seul se fait à sa place dans la pile, sauf au-delà
      d'environ 4 millions de pixels ; un groupe dont le contenu se fond dans les calques de dessous se montre à sa place (série 189). Photoshop demande s'il faut appliquer la transformation avant une autre commande ; Imagine
      l'applique sans demander, comme PhotoCraft

#### Préférences et commandes

- [ ] Préférences. La page Intégrations IA ne contient qu’une note. Journal de l’historique :
      fichier texte, série 202 ; métadonnées, série 430, sans la fermeture du document, déjà enregistré.
      L’ancienne fonction « Exporter sous » reste grisée.
- [x] Le SVG, le WebP et l’OpenEXR sont disponibles dans les préférences
      d’exportation rapide du document.
- [x] Groupes. Remplir et l’échelle basée sur le contenu sont grisés sur les pixels d’un groupe, un texte dans le groupe grise
      Torsion et Perspective, Déformation refuse tout groupe : règles de PhotoCraft (vérifié en série 204). Une couche
      ciblée ou le mode Masque se remplit quel que soit le calque actif.
- [x] Nuancier. Recherche par nom de nuance, groupe et code RVB.
- [x] Nuancier. Renommer une nuance ou un groupe dans la grille.
- [x] Nuancier. Import de livres de couleurs Adobe (.acb) en RVB, CMJN et Lab.
- [x] Nuancier. Glisser-déposer des nuances et des groupes.
- [x] Sélecteur de couleurs. « Bibliothèques de couleurs » propose la nuance
      la plus proche dans l’ensemble du Nuancier ou dans le livre choisi.
- [ ] Icônes : jeu Lucide en attendant des icônes dessinées sur celles de Photoshop ; plusieurs outils d'un
      même groupe partagent une icône
- [ ] Réglages : icônes de Lucide, pas celles de Photoshop ; pas de « Paramètres prédéfinis de réglage » (version
      récente de Photoshop) ; la boîte du réglage s'ouvre à la place du panneau Propriétés

#### Peinture, formes et tracés

- [x] Forme d’historique artistique. Obscurcir, Éclaircir et dix styles.
      Les paramètres des deux styles bouclés longs sont estimés.
- [x] Contour des formes. Couleur unie, dégradé et motif. Une transformation garde l’épaisseur.
- [x] Contour des formes. « Plus d’options… » permet de personnaliser les tirets.
- [x] Formes. Angle du trait modifiable dans Propriétés.
- [x] Outil Trait. Boîte de dialogue au clic.
- [x] Panneau Formes. Déposer une forme prédéfinie sur l’image.
- [x] Panneau Formes. Renommer, supprimer une forme ou un groupe.
- [x] Panneau Formes. Créer un groupe et réordonner les formes.
- [x] L’aperçu de transformation projette la sélection de pixels quand elle
      se déplace et la maintient en place avec une forme ou un groupe.
- [x] Sélection directe. Rectangle de sélection des points et déplacement
      des ancrages au clavier.
- [x] Tracés. « Aligner les bords » pour les calques de forme.
- [x] Plume libre. Mode Magnétique avec largeur, contraste, fréquence et pression.
- [x] Panneau Tracés. « Options de panneau… » règle les vignettes.
- [x] Plume de courbure. Tangentes, déplacement et double-clic sur les points.
- [x] Plume libre. Placement des points et tangentes selon le geste.
- [x] Plume libre. Fermeture au relâchement et reprise du dernier point.
- [x] Plume libre. Segments droits avec Alt au milieu du tracé.
- [ ] Outil Plan de travail. Comme dans PhotoCraft, les trois autres options de l’engrenage restent grisées.
- [x] Barre des tâches contextuelle : texte, transformation, sélection, masque, recadrage, cadre, forme, dégradé, image, Pinceau
      de réglage, calque détouré (série 418), place épinglée gardée (série 419).
- [ ] Barre des tâches contextuelle : libellés du menu ⋯ à vérifier dans Photoshop.

#### Objets dynamiques et retouche

- [ ] Objets dynamiques (règles de PhotoCraft quand celles de Photoshop ne sont pas connues). Le cadre
      de Transformation manuelle suit l'objet tourné (#17911, série 202) et L et H partent de la taille du contenu, sauf
      sur un objet déformé, rouvert à 100 % (PhotoCraft) ; un objet déformé se convertit en calques, série 251 (règle
      d'Imagine) ; « Ouvrir en tant qu'objet dynamique » nomme le document « nom-1 » (PhotoCraft) ; les objets des
      bibliothèques Creative Cloud ne sont pas gérés ; le badge du panneau Calques est dessiné, pas l'icône de Photoshop
- [ ] Filtres dynamiques (règles de PhotoCraft quand celles de Photoshop ne sont pas connues) : Fluidité, Grand-angle adaptatif, Flamme, Cadre et Arbre
      ne s'écrivent pas en PSD (PhotoCraft non plus) et gardent leur place quand l'objet est redimensionné ou tourné ; un filtre lu dans
      un fichier est reconstruit en rejouant sa boîte, cachée ; l'aperçu d'un filtre modifié montre aussi les filtres du dessus,
      comme dans PhotoCraft (voulu) ; libellés du menu du clic droit et de la boîte d'options traduits de l'anglais ; dans un PSD, les
      réglages d'Image › Réglages gardés en filtres dynamiques sont Niveaux, Courbes (points ou crayon), Teinte/
      Saturation (le jeu caché de « Redéfinir » perdu, PhotoCraft n'ayant pas de place pour lui dans HStr), Négatif, et
      Tons foncés/Tons clairs à ses seules valeurs par défaut ; un Tons foncés/Tons clairs réglé autrement et les autres
      réglages (Luminosité/Contraste, Vibrance, Balance des couleurs…) ne sont pas écrits, comme dans PhotoCraft
- [x] Filtres dynamiques Fluidité, Grand-angle adaptatif, Flamme, Cadre et Arbre : réglages complets, maillage exact, place qui suit
      l'objet (outil Déplacement et Transformation manuelle), série 248. Essais `smartWorkspaceFilters`, `testSmartFilterFollowsMove`,
      `testLiquify`. Pas essayé : objet redimensionné ou tourné, rejeu d'une action de Grand-angle ou de rendu.
- [x] Filtres dynamiques Déformation de la marionnette, Déformation de perspective et modules externes (WebAssembly, Filter Factory),
      série 250. Essais `testSmartWarpFilters`, `testSmartWarpPsd`, `smartWarpFilters`, `smartPluginFilters`. Dans un PSD, la perspective
      s'écrit ; la marionnette seulement si elle vient de Photoshop et n'a pas changé ; un module externe jamais. Module absent :
      l'image enregistrée reste, et le filtre est sauté dès que l'objet est recalculé (PhotoCraft).
- [ ] Pinceau de réglage. Lumière commence à +1 IL, valeur choisie dans Imagine ; Clarté et correction du voile à 50 et 50,
      Grain à 50, comme dans PhotoCraft.
      Le calque Lumière reste modifiable dans le format Imagine. Sa barre contextuelle est propre à Imagine.
      La Correspondance de la couleur part sans table (le look intégré de Photoshop n'est pas à nous).

#### Panneaux et formes prédéfinies

- [ ] Informations. La taille du document avec calques reste une estimation. « Exposition 32 bits »
      reste grisé : c’est un curseur de la barre d’état.
- [ ] Panneaux Bibliothèques et Scripts
- [x] Panneau Formes : Créer un groupe, Créer une forme et Supprimer, série 180. Supprimer ne s'annule pas, comme dans PhotoCraft.
- [x] Symétrie : le menu coche le type courbe, et la symétrie d'après un calque est gardée dans le `.imagine`, série 446.
- [ ] Symétrie : les formes d'Ondulation, Cercle, Spirale et Lignes parallèles sont propres à Imagine, à comparer à Photoshop.
- [x] Paramètres de forme : Créer une forme, courbes de réponse et Pinceau mélangeur, série 180.
- [x] Pinceau mélangeur en 8 bits : calcul en flottants, sélection appliquée une fois au trait, série 291.
- [ ] Jeux PhotoCraft. Un outil inconnu d'Imagine est laissé de côté et nommé (série 291).
      Seuls les réglages pris en charge dans la barre d'options sont appliqués.
- [x] Menus des panneaux. Dans Calques, le calque d'index transparent est en italique, sans style ni nouveau nom au double-clic.

#### Affichage, déplacement et remplissage

- [x] Barre d'état : « Exposition 32 bits » a un curseur qui règle l'aperçu sans changer l'image, série 370 (essai `exactPrecision`).
- [ ] Barre d'état : le texte de « Objets dynamiques » est traduit de l'anglais.
- [x] Trait blanc d'un pixel entre les panneaux et le bord où l'Historique est replié : disparu avec la barre d'ADS, remplacée par la
      colonne d'icônes. Essai `noLightLineByIconColumn`
- [ ] Libellés des menus à relire avec la version française de Photoshop
- [x] Outil Déplacement : avec une sélection, les pixels déplacés restent flottants, série 187
- [x] Remplir : « Script » du motif, série 202, réglages gardés par une action si le motif est dans la bibliothèque. « Contenu
      pris en compte » a la rotation par quarts de tour, l'échelle et la symétrie des sources (#2266, `fillTurnsItsSources`).
- [ ] Éditeur de dégradé (Nouveau : le dégradé entre dans le premier groupe ; Importer et
      Exporter : fichiers .grd) ;
      lissage à 0 % par défaut hors Courbe de transfert du menu Image (Photoshop ouvre ses dégradés à 100 %) ;
      dans la Courbe de transfert et les calques de remplissage, premier plan et arrière-plan deviennent des couleurs fixes
- [ ] Icône « Sélectionner l'intersection » dessinée pour Imagine (pas dans le jeu Lucide installé)

## 1. Moteur

- [ ] Filtres. En 32 bits, les couleurs passent en lumière linéaire. En Lab, les faces sombres de
      l’Extrusion modifient seulement la clarté là où PhotoCraft atténue aussi a et b.
- [x] Calculs qui passent encore par 8 bits : seulement Filter Factory, dont les formules comptent en 256 niveaux par définition.
      Les pixels non changés restent exacts.
- [ ] Modes et profondeurs, écarts avec PhotoCraft : encres d'une image multicouche imprimées à l'écran en 8 bits (leurs
      valeurs, elles, sont exactes) ;
      en 32 bits, ces couleurs sont converties de sRVB en linéaire (PhotoCraft peint la valeur brute ; les champs flottants du sélecteur donnent la valeur du pixel) ; Vibrance
      fusionnée seulement au premier niveau ; courbes de bichromie par points de 10 % ; Correspondance de couleurs
      grisée en CMJN et Lab (PhotoCraft la laisse active puis échoue) ; éclaircies du Flou de l'objectif corrigées en
      CMJN ; Lab hors gamme non identique en Luminosité/Contraste
- [x] Niveaux, Courbes et Mélangeur de couches par encre ou composante, série 178. Couches et « Fusion si » se règlent en
      CMJN et Lab, sans effet sur l'image, comme dans PhotoCraft
- [x] Niveaux en CMJN et Lab : Auto, sur la couche affichée, série 185. Options, Auto de Courbes et pipettes restent
      indisponibles, comme dans PhotoCraft. Tonalité, Contraste et Couleur automatiques du menu Image restent disponibles
- [ ] Mélangeur de couches par encres : son étape d'action s'écrit en évènement Photoshop, avec des clés déduites d'autres
      réglages, à vérifier dans Photoshop. En Lab, elle reste propre à Imagine
- [x] Couleurs : « Fondre le texte avec un gamma » (1,45 au départ) ; l'aperçu d'un texte en cours de transformation ne l'a pas.
- [x] « Demander lors du collage » (série 372) : entre deux documents du même mode aux profils incorporés différents, convertir ou
      garder les valeurs, pour des calques comme pour des pixels. Rien n'est demandé pour une couche, un masque ou une action en
      lecture, ni quand la règle du mode est désactivée. Les trois règles désactivées grisent la case, avec Profils manquants
      (PhotoCraft #14245, qui garde la case sans s'en servir). Essai `pasteProfileQuestion`.
- [x] Convertir en profil : « Aplatir les objets dynamiques » (série 373), dans la boîte et les actions (`rasterizePlaced`). « Aplatir
      l'image » l'emporte. Essai `convertProfileFlattensSmartObjects`.
- [x] Appliquer une image : les 3 cas sur 280 qui diffèrent viennent de l'arrondi du stockage multiplié par l'opacité, rien à
      corriger. Conclusion tirée des deux codes et d'une simulation.
- [x] Calques, compositions de calques et plans de travail vers fichiers. Les huit formats sont actifs,
      dont PNG-8 avec transparence et entrelacement et Targa 24 ou 32 bits.
- [x] Calques vers fichiers. La qualité JPEG va de 0 à 12. La compression TIFF propose
      Sans, LZW, ZIP et JPEG sur fond blanc.
- [ ] Traitement par lots : sources Importer et Bridge grisées (pas de modules d'acquisition ni d'Adobe Bridge) ;
      « Supprimer les boîtes de dialogue d'options d'ouverture » et « … avertissements de profil colorimétrique »
      sans effet (Imagine n'en ouvre pas) ; avec la destination Dossier, chaque document est enregistré dans le
      format de son fichier (celui d'Imagine s'il n'en a pas d'enregistrable), comme une copie, puis fermé.
- [x] Panneau Actions : gestes des panneaux et des outils, Insérer des tracés, Enregistrer sous. Vérifications en série 182.
- [ ] Panneau Actions : les évènements écrits restent à vérifier dans Photoshop. L'ensemble de départ est vide ; Réinitialiser les actions ajoute les six ensembles de
      PhotoCraft. Bibliothèques (Commandes, Cadres, Effets d'image…) grisées : PhotoCraft n'en a pas et les fichiers
      d'Adobe ne sont pas libres. Touches de fonction F2 à F12 (avec Maj, Ctrl) prioritaires sur les raccourcis des menus,
      la boîte le dit ; « Interrompre pour l'annotation audio » grisé (pas d'annotations audio)
- [x] Styles de caractères et de paragraphes, série 212 : libellés traduits de l'anglais ; comme dans PhotoCraft, les formats de
      caractères d'un style de paragraphe ne s'écrivent pas dans un PSD
- [ ] Compositions de calques (règles de PhotoCraft) : la case « Sélection de compositions de calques d'objets
      dynamiques » est grisée (les objets dynamiques n'ont pas de compositions de calques).
      Les libellés français restent à vérifier dans Photoshop.
- [ ] PDF (règles de PhotoCraft 0.24.6) : écrit en 8 bits dans le mode du document (RVB, gris, CMJN) avec son profil ICC,
      série 245 (essai `pdfKeepsColorMode`), tons directs et Multicouche en `/Separation`, série 246 (essai
      `pdfSpotPlates`) ; Lab en RVB ; « Plans de travail en PDF » reste en RVB, tons directs par-dessus, série 249 (essai
      `artboardPdfSpotPlates`) ; un ton direct nommé All ou None change de nom dans le fichier (essai `pdfReservedInkNames`) ; l'impression dans un
      PDF les écrit aussi, série 250 (essai `printSpotPlates`), une imprimante reçoit les couleurs de l'écran et la boîte le dit. Un lecteur qui ne simule pas la
      surimpression ne montre que la dernière encre, comme avec PhotoCraft ; Imagine en avertit. Écarts : vecteurs gardés avec un profil, 32 bits écrits avec la courbe du sRVB, en-tête 1.7 pour un profil ICC v4 ;
      les pages se lisent en pixels (un PDF modifiable n'existe que dans la ligne de
      commande de PhotoCraft) ; EPS et `.ai` enregistré sans PDF lus en pixels par un interpréteur PostScript intégré, série 253 ;
      la qualité JPEG 12 garde la chrominance entière, série 235. Ajouts : résolution et
      pages à lire dans Préférences › Gestion des fichiers (réglables seulement par script dans PhotoCraft) ; « Inclure le
      nom du plan de travail » de Photoshop reste dans « Plans de travail en PDF ». Corrigé par rapport à PhotoCraft : le
      texte sélectionnable a la hauteur de sa ligne (les lignes se mélangeaient à la copie)
- [ ] Plans de travail vers fichiers et en PDF. Style de police des Options de nom, série 249 (essai `artboardNameStyle`).
      Les plans qui se chevauchent sont fusionnés dans l’image. Les libellés français des deux boîtes
      restent à vérifier dans Photoshop.
- [x] Appliquer une image et Opérations. Le groupe Masque permet de choisir une couche
      ou la sélection d’un document compatible. Appliquer une image peut cibler un calque,
      son masque de fusion ou une couche alpha. Voir la série 147.
- [x] Opérations. Aperçu en niveaux de gris et derniers réglages validés pour le document.
      Les sources proposent l’image fusionnée et les calques de pixels des documents
      ouverts de mêmes dimensions. Voir la série 148.
- [x] Appliquer une image. Les choix de calque et de couche suivent le document source,
      y compris dans le groupe Masque. Voir la série 149.
- [x] Plage de couleurs. Charger et Enregistrer conservent les réglages et les prélèvements en JSON Imagine.
- [ ] Plage de couleurs. Détecter les visages reste grisé : PhotoCraft refuse aussi l'option.
      Les fichiers de réglages de Photoshop ne sont pas pris en charge.
- [x] Marionnette sur l'arrière-plan, avec une sélection : il devient « Calque 0 » (PhotoCraft #29674) ; un calque lié à un autre grise
      Marionnette et Perspective (#25372). Série 375, essai `puppetOnBackground`.
- [x] Glisser la vignette d'un masque de fusion ou vectoriel sur un autre calque l'y déplace, Alt l'y copie, avec la question s'il en a
      déjà un (PhotoCraft #10485, #16786, #16787, #27085, #15769, #20646). Série 376, essai `maskDropOnLayer`.
- [x] Ce glisser s'enregistre dans une action, les calques par leur nom (PhotoCraft layerMask.moveTo). Série 403, essai `ownGestureSteps`.
- [x] Peinture jusqu'au bord des pixels d'un calque qui déborde de la toile (PhotoCraft #32204), sous-menu Masque vectoriel sur plusieurs
      calques ou un calque tout verrouillé (#30653), Remplissage, Contour, L, lien et H dans la barre des deux Sélections de tracé
      (#13808, #22745, #33507). Déjà conformes : #27160, #27720, #27890, #28462, #29238, #30654. Série 377, essai
      `paintBeyondCanvasAndPathBar`.
- [x] Tracé d'un texte modifié par la Sélection directe et les outils de point, dans une forme ou sur un tracé (PhotoCraft #9114, #12313),
      série 380, essai `typePathEditing`.
- [x] La Sélection de tracé déplace le tracé d'un texte par sa ligne, et le texte avec lui (aide d'Adobe), série 447, essai
      `pathSelectionMovesTheTypePath463`. Il n'a pas de ligne dans le panneau Tracés, comme dans PhotoCraft.
- [x] Collage sur un calque de réglage (#9863), pointeur de rotation à 200 points de la boîte au plus (#19616), série 379, essai
      `pasteAboveAdjustment`.
- [x] Menu du clic droit de l'Ellipse et du Trait en mode Tracé (#33967), essai `ellipseLinePathMenu` ; point de référence d'une boîte
      tordue au milieu de ses coins (#27205), essai `distortedReference` ; série 382.
      « Maximiser la compatibilité PSD » reste sur Toujours : PhotoCraft met Demander (#25904) mais ne pose pas la question, qu'Imagine
      poserait à chaque enregistrement.
- [x] Rapporteur au journal de mesures : total et deux branches (#16511) ; nom proposé d'un outil prédéfini d'après sa pointe (#25427),
      essai `toolPresetNames` ; groupe de formes réimporté « Encres 2 » (#25337) ; série 381.
- [x] Image importée ou collée, ou forme tracée, hors du plan de travail du calque actif : au premier niveau, ou dans le plan plus haut
      qui la couvrirait (#22471), série 383, essais `testAutoNest` et `newContentLeavesBoard`.
- [x] La même règle pour un texte posé d'un clic (la place du clic, ou celle du texte de substitution) et pour des calques entiers
      collés : le premier qui sort emmène ceux du dessus. Collés avec un plan de travail actif, ils y entrent. Série 403, essais
      `testAutoNest` et `newContentLeavesBoard`.
- [x] Série 384 : Bitmap, Bichromie et Couleurs indexées grisés en gris 16 bits (#25416), Dynamique de forme et Transfert cochés par les
      boutons de pression du Pinceau (#25342), étape Remplir en Derrière ou Effacer refusée sur une transparence verrouillée ou conservée
      (#16707). Essais `colorModeDialogs`, `brushSettingsPanel`, `pencilTransfer`, `fillOnMaskAndChannels`.
- [x] Série 385 : alertes d'Inclinaison, Torsion et Perspective sur un calque verrouillé parmi plusieurs (#25352), damier montré pendant le choix
      dans Préférences (#25998), motif limité à 8 000 pixels de côté (#26221), bascule Déformation grisée pour plusieurs calques ou un groupe
      (#18499). Essai `transformAlertsCheckerAndPatternLimit`. Pendant une transformation, le panneau Calques reste grisé en entier, plus que
      ne le demande #20038.
- [x] Série 386 : Alignement avec les calques liés (#18445), calque seul sur son plan de travail (#7945) ou grisé (#18442), position verrouillée
      qui grise (#18443), calques mesurés hors de la zone de travail (#8660). Essais `testAlign` et `moveAlign`.
- [x] Série 387 : clic en zoom arrière au plus petit zoom (#17923), zoom dynamique à partir de 12 points (#18681), rectangle de taille fixe gardé
      dans l'image (#18143), aucun verrou de calque en Couleurs indexées (#17606, #21686). Essai `zoomFixedMarqueeIndexedLocks`.
- [x] Série 388 : noms d'étape de la Sélection de tracé (#13290), Règles et Extras grisés sans document (#19551), table de couleurs pleine
      enregistrée en 768 octets (#14375), préréglage refusé sur un calque Dégradé aux pixels verrouillés (#24982). Essai
      `pathStepNamesActAndGradientLock`.
- [x] Série 389 : Coller prend les fichiers copiés dans le gestionnaire de fichiers, le premier qui se lit (#21741, #25471), et les panneaux
      Styles de caractères et Styles de paragraphes s'ouvrent dans un même groupe (#27594). Essai `pasteCopiedFilesAndStyleTabs`.
- [x] Série 390 : Ctrl + Tab entre les points d'une courbe et Suppr sur un bout (#14438), rotation arbitraire posée au coin de la boîte non
      arrondie (#14471). Essais `curvePointKeys` et rotation dans les essais du cœur.
- [x] Série 391 : Copier et Coller les attributs de forme dans le menu d'un calque (#18487), refus d'un outil par le verrou du groupe qui
      nomme le groupe (#20890). Essai `shapeAttributesAndGroupLock`. Une action n'enregistre pas ces deux commandes.
- [x] Série 392 : « Supprimer les pixels recadrés » coché et grisé en Couleurs indexées, Bitmap et Multicouche (#17676), barre d'outils
      remise aux premiers outils par Réinitialiser tous les outils (#18193), Incorporer pour tous les objets liés au même fichier (#18182),
      question avant la corbeille d'un réglage dans Propriétés (#20725). Essai `cropModeToolSlotsEmbedAndTrash`. Déjà conformes :
      paliers de dureté (#17694), recherche dans les calques choisis (#18272).
- [x] Série 393 : filtres selon les nouvelles mesures de PhotoCraft. Tourbillon dans le sens horaire, au carré de la distance (#32296) ;
      Carrelage en cases entières, carreaux déplacés vers la droite et le bas, opacité gardée (#32164 à #32168) ; Cisaillement toujours en
      demi-hauteurs et en spline naturelle (#31925, #31926) ; Courbes de niveau s'ouvre sur Supérieur, Flou optimisé sur Basse (#31994) ; orange de départ de Flamme (#30283).
      Essais du cœur. Une ancienne action qui enregistre un Cisaillement rejoue désormais cette courbe. Déjà conformes : Exporter la vidéo
      grisé avec le seul arrière-plan (#18258), espace d'une ligne repliée (#18340), Aperçu de Table des couleurs (#14368).
- [x] Série 394 : Supprimer les calques masqués emporte les calques écrêtés sur eux (#30499) ; nom de l'épreuve dans le titre de l'onglet ;
      Zone de mise au point grisée en Couleurs indexées et en Bitmap (#27013) ; message de Cadre sous 32 px (#31608) ; Cisaillement refusé
      sur un calque vide (#31939) ; journal des mesures : question de la corbeille, menu d'une ligne, coche de l'histogramme ; un fichier
      `.asl` rechargé donne un groupe numéroté (#30935). Essai `proofTitleFrameAndMeasurementMenu`. Déjà conformes : noms des étapes du
      cadre (#31351), modes grisés de la page Document (#30116), curseur N en mode Masque (#31904).
- [x] Série 395 : Onde, Cisaillement, Sphérisation, Tourbillon, Vagues et Zigzag sur toutes les encres d'un document Multicouche ; Echelle basée
      sur le contenu garde une sélection qui n'est pas un rectangle (#30949) ; Cadre d'après des calques garde la fusion d'une image seule
      (#30564) ; espaces avant et après négatifs (#31462) ; primaires de RVB Macintosh hérité (#32405) ; ordre des listes de la Galerie de
      filtres (#30059) ; couleurs de départ du rendu Cadre ; aperçu des options de fusion d'un filtre sans ceux du dessus (#26617).
      Essai `inkTwirlNegativeSpaceAndFiltersAbove`.
- [x] Série 396 : Suppr ou Retour arrière avec une sélection sur l'arrière-plan ouvre Remplir sur Contenu pris en compte, sans rien retenir
      (#18438) ; Retour arrière efface comme Suppr ; en Bitmap, les couleurs peintes et le bord d'un recadrage sont noirs ou blancs
      (#17601, #17679) ; L et H d'un trait, 1 px au moins (#19759). Essai `deleteKeyFillsBackground`.
- [x] Série 397 : un motif du panneau Motifs se glisse sur l'image et va au calque sous le pointeur (#31572 ; le dépôt ne s'enregistre pas
      encore dans une action) ; couche « Monochrome » ou « Bichromie » selon les encres (#30456). Essai `patternDropTargets`.
- [x] Série 398 : Alt + glisser copie aussi les calques liés (#18137) ; un nouveau calque de couleur neutre entre dans le plan qu'il couvre
      (#19649) ; la touche « \ » rend l'image depuis le masque en noir et blanc (#19800) ; un appui dans le panneau Calques valide le
      recadrage en attente (#17660) ; son remplissage revient au choix par défaut (#17687) ; numéro des formes échantillon (#18228).
      Essai `linkedCopyNeutralBoardAndCropFirst`.
- [x] Série 399 : un ancrage glissé avec la Sélection directe se pose sur les repères et la grille (#19821) ; la molette ne change un
      nombre de la barre d'options qu'une fois le champ cliqué (#19747) ; conseil à l'ouverture du contenu d'un objet dynamique
      (#18465). Essai `anchorSnapWheelAndContentsHint`.
- [x] Un signe par famille de modes de fusion dans les listes et les rangées de calques (PhotoCraft #18374) : série 400, essai `blendGlyphsShowPerDocumentAndCropRows`.
- [x] Les réglages d'Affichage › Afficher gardés par document (PhotoCraft #18534) : série 400, essai `blendGlyphsShowPerDocumentAndCropRows`.
- [x] Flèches sur un calque verrouillé : une alerte (#18130) ; Maj sur l'image montre Ajouter dans la barre des rectangles de
      sélection (#18124) ; Éditer le contenu ouvre l'objet du haut parmi ceux sélectionnés (#18464) ; la qualité des Options JPEG a
      le clavier (#12423). Déjà conformes : #18141, #17812, #13026, #18094. Série 402, essai `lockedNudgeShiftAddsAndTopSmartObject`.
- [x] Tranches automatiques autour d'une tranche d'après un calque, comme autour d'une tranche utilisateur (#30834), essai du noyau
      des tranches ; Échap dans le panneau Annotations garde le texte saisi et quitte le champ (#33478), essai `noteTool`. Série 403.
- [x] Boîte de transformation : Annuler et Rétablir en reprennent les pas sans la fermer (#29243), clic hors de la boîte (#25012, #28323,
      #11100, #17019), « Répéter la transformation » (#17860), conseil du Déplacement (#25469). Série 403, essais `openBoxUndoSteps`,
      `clickOutsideBox`, `clickOutsideArtboards`, `scaleBoxCommands`, `againNameAndMoveHint`.
- [x] Points d'une forme dynamique (#27026), glissement sur un champ de la barre d'options (#16814), police absente entre crochets
      (#18327), lettres d'outil dans Adoucissement (#18133). Série 403, essais `deleteLiveShapeAnchors`, `optionsFieldSelectsText`,
      `missingFontInBrackets`, `featherToolLetters`.
- [x] Barre d'options étroite (#26019) : série 419, essai `narrowOptionsBar`. Annuler pendant une saisie de texte (#16374) : série
      405.
- [x] « Appliquer à tous » à la fermeture (#8983, #29991), plein écran réservé à un document (#9349), nom d'une copie (#14169), Entrée dans
      Exporter sous (#13740), échantillonnages cachés par Extras (#11741), dossier manquant d'un lot (#13669), nom des panoramas (#14093),
      commandes toujours visibles (#14335), couleurs des menus (#25065), profils séparés (#9851), « Ne plus afficher » après la conversion
      (#23482). Série 403, essais de `test_403_fichiers.cpp`.
- [x] Édition › Menus : masquer ou colorer un sous-menu entier (#14338). Série 405, essais `hiddenAndColoredSubmenus`, `hiddenCommandsKeepTheirKeys`.
- [x] Sélecteur de formes : disque d'angle et d'arrondi (#11821, #25080, #25081), taille d'origine d'une pointe échantillonnée (#25078),
      clic droit au dehors (#23076). Panneau Formes : recherche (#17657), menu d'une ligne (#27165), alerte et champ vide de la Taille
      (#17651, #17652, #17656), confirmation pour plusieurs formes (#27161). Série 403, essais `brushPickerTip`,
      `rightClickClosesBrushPicker`, `brushesPanelSearch`, `brushesPanelSize`, `deleteSeveralBrushes`.
- [x] Angle, Aire et Tolérance de la barre d'options (#27173, #12630, #32244), sélecteur d'outils prédéfinis (#19788, #16797), nombre de
      segments d'une symétrie (#17375). Série 403, essais `artHistoryFields`, `toolPresetPickerBlank`, `symmetrySegments`.
- [x] Espace de travail et Rechercher au bout de la barre d'options (#16799, #16800), série 430 : cachés quand la page de l'outil
      a besoin de la place, alors que PhotoCraft les garde toujours.
- [x] Calques : nouveau style hors des groupes (#32118), essai `newStyleOutsideGroups` ; mode de fusion survolé (#22767), essai
      `hoveredBlendModePreview` ; menu de l'œil et Alt + clic (#17359, #18489), essai `eyeMenuAndAltClick` ; arrière-plan masqué (#14822),
      effets à l'échelle (#14993), Calque par Couper (#18277) ; objets dynamiques sur toute la sélection (#18287, #18459, #18460, #18462,
      #18466, #18467, #18295, #26923), essais `smartObjectMenuStates`, `smartObjectCommandsOnSelection`, `linkedSmartObjectsHistory`,
      `testConvertSmartProperties` ; disposition de Remplacement de couleur (#26058), essai `replaceColorLayout`. Série 403.
- [ ] Libellés à vérifier sur Photoshop
      français : « Groupe d'objets dynamiques », « Rendu de la pile d'images », les deux lignes du menu de l'œil.
- [x] Couleur choisie vers les textes et les formes sélectionnés (#364, #5568, #9238, #5842), Alt/Ctrl + Retour arrière (#249, #4580), texte
      à Tout verrouiller (#4188, #7718), dégradés qui tournent avec l'image (#9239), repères de JPEG et de TIFF (#7300), deux résolutions
      signalées (#1018), coupe du coréen (#5959), Rotation › Paramétrée d'après la Règle (#660, #12035), message de la Pièce (#1715), échelle de
      mesure sans exposant (#7016). Série 403, essais de `test_403_objetsb.cpp`, `testGradientsTurnWithCanvas`, `testTiffGuidesAndResolutions`.
- [ ] À trancher sur Photoshop : « Sélectionner et masquer » grisé sans sélection (#7520) ; Imagine l'ouvre exprès.
- [x] Ctrl+/ (#30765), Fusionner les couches (#32099), Dupliquer le tracé (#31588), Remplacer le contenu (#31772), Couleur automatique en RVB
      seulement (#30440), lien L et H de l'Échelle basée sur le contenu (#30922), aperçu des polices Grande (#32327), repères d'après la
      forme, Étendre et les pixels transparents, Alt + Réinitialiser de Dispersion (#29516). Déjà conforme : #31842. Série 404, essais de
      `test_404_divers.cpp`, `fontPreviewSize`, `contentAwareScale`.
- [x] Médiane et pixels transparents verrouillés (#30812), tracé de travail en Exclure (#29303), couche dupliquée active (#27478), Derrière
      et Effacer dans Contour, X et Y d'un objet dynamique (#31368), motif du document renommé (#31586), valeurs impossibles des composants
      d'image (#29962), contour de sélection à 125 et 150 % (#7489), Lasso en trait plein (#7495), grille et repères pendant une
      transformation (#5086, #7781), Enregistrer pour le web grisé alors (#6737), unité de Créer un rectangle (#7786). Série 407, essais de
      `test_404_objetsb.cpp`, `testFilters`, `testPaths`, `testImageAssetNames`.
- [x] Égaliser au milieu des classes en 8 bits (#30380), générateurs d'Onde ajoutés (#32440), instantané fusionné qui garde l'arrière-plan
      (#30373), calques vides masqués ou stylés (#30021), Contour sans rien à entourer, nom proposé par Convertir en objet lié (#26920), clic
      sur des tranches verrouillées (#26589), annotation rétablie (#31274), Cristallisation et Dernier filtre (#27685), bulles du Journal des
      mesures, Statistiques en Moyenne. Double-clic du panneau Motifs : déjà conforme. Série 405, essais de `test_405_divers.cpp`,
      `testScripts`, `testWaveMeasured`.
- [x] Couleur en transparence (#1576, #1683, #13433), Rééclairage (#735, #895), Nouveau à partir du Presse-papiers, calque Lumière (#6543),
      Ajouter un masque filtrant (#30607), unités et échelle d'impression (#14136, #14135), JPG progressif d'Exporter sous (#13724), Rogner en
      16 et 32 bits (#9299), étape Remplir en Fondu (#17480). Série 405, essais de `test_404_fichiers.cpp`, `testColorToAlpha`, `testRelight`.
- [x] Ton, Contraste et Couleur automatiques sur un objet dynamique (#30443) : gardés en filtre dynamique, alors que PhotoCraft
      les perd au rendu suivant. Essai `autoAdjustStaysOnSmartObject`.
- [x] Règle : clic sans effet, déplacement entier, flèches, Suppr, Échap, visible sous tous les outils (#11980, #11981, #11985, #11986, #11987) ;
      menu de la Main (#12022), échelle de mesure cochée (#18888), sens du Zoom gardé (#12066, #18191), prise des rectangles à 100 % (#18123),
      limites de la Pièce (#12453), proportions jusqu'à 999,999 (#18148), Maj sur une poignée (#12739), nom des symétries (#17898), point
      d'insertion après Annuler (#16374), limites du panneau Caractère (#17864). Série 405, essais de `test_404_objetsa.cpp`.
- [x] La règle suit les rotations, symétries, recadrages et la zone de travail, avec l'historique ; ses bouts ne sont plus marqués (PhotoCraft #11988)
- [x] Formes récentes dans le sélecteur (#11884, #25077), Pot de peinture au relâchement (#17744), sélecteur de couleur en Lab (#19716, #19720,
      #25355), menu de la Pipette (#19715, #11747), alertes et curseurs des champs (#16809, #16810, #12669, #17741, #18643), « Seuil » en
      Indexé et Bitmap (#11815, #18509), ordre des outils (#25168), une colonne (#13045), Rotation à 0° (#18744), motif gardé (#17753).
      Série 405, essais de `test_404_peinture.cpp`.
- [x] Comparer avec l'original : trois vues, Zoom ou Main retenu (#28253) ; cadence du métrage remplacé (#31785) ; réglages d'export des
      ensembles de données retenus après une exportation finie ; tracé fermé d'un seul point. Série 406, essais `compareWithOriginal`, `testVideoLayers`.
- [x] Fusion HDR Pro des séries de 4 IL au plus (#14021), lecture du montage arrêtée sous une boîte (#30095). Déjà conformes : boutons de
      Niveaux en colonne (#25727), limites d'un objet placé en CMJN et en Lab (#30969). Série 407, essais `testHdrShortBracket`,
      `testPlacedBoundsCmykLab`, `timelinePanel`.
- [x] « Appliquer l'effet aux limites de la zone de travail » dans les étapes Lisser et Contour progressif des fichiers .atn
      (série 413).
- [x] Calques : effets et filtres dynamiques glissés d'un calque à l'autre (#1719, #16909, #4897, #4271), contour par défaut de 1 px intérieur
      (#7765), remplissage limité au plan de travail (#17467), boîtes Nouveau calque et Cadre (#18168, #17372, #19639, #18316), pourcentages
      dans Propriétés (#10784), Pipette pendant Remplacement de couleur (#26058), raccourcis et verrous du panneau (#4475, #4723, #4794),
      #14006, #14546, #14579, #16761, #13885, #14108, #18136. Série 408, essais de `test_404_calques.cpp`.
- [x] Menus des outils de peinture : Gomme en Carré (#11937), Maj + clic droit, modes de la Forme d'historique en Indexé et Bitmap (#12849).
      Alt + clic droit glissé : deux préférences (#17760, #25341), fraction du diamètre (#16793). Valeurs non touchées gardées (#16806). Barre
      d'outils : « … » (#14620), Alt + clic (#10301), outils gardés (#3569). Afficher grisé (#18528), icônes de Réorganiser (#16889), étape de
      la Pièce (#12117). Série 408, essais de `test_405_peinture.cpp`.
- [x] Enregistrer une copie selon le mode (#14170), dossiers d'exportation (#1826, #10192), tailles d'Exporter sous (#13734, #13737, #15028,
      #19404), Atténuer (#13811, #13815), Adapter l'image avec un côté à 0 (#6766), Correction de l'objectif par lots en gris (#13990), profil
      demandé incorporé (#14261), couleur d'une étape Remplir (#17471), rayon du Flou par moyenne en ligne de commande (#27242), nom d'étape
      (#17305). Série 408, essais de `test_405_fichiers.cpp`.
- [x] Correction de l'objectif par lots : 16 bits gardés (#13990).
- [x] Couleur de remplissage dans un document Monochrome (#17478), essai de `core_test`.
- [x] Noms d'historique des outils de forme, du texte vertical et de la déformation ouverte par la barre (PhotoCraft #13244, #13354, #13223, #13300, #13461, #12058, #17579)
- [x] Ctrl + clic droit : calques sous le pointeur avec tous les outils ; Ctrl sans cadre de perspective ; Ctrl + Alt des outils d'analyse (PhotoCraft #307, #20622, #17509, #18083, #13457)
- [x] Touches de zoom et d'épreuve pendant une boîte, molette de Sélectionner et masquer (PhotoCraft #14022, #21311)
- [x] Flèches d'un pixel d'écran, flèche noire du Lasso, icône de la question sur la forme dynamique (PhotoCraft #9511, #19884, #13175)
- [x] Retourner une boîte de transformation tournée et déformée selon ses propres axes (PhotoCraft #20787), série 418
- [x] L'extension tapée est gardée, un fichier déjà ouvert montre son onglet (PhotoCraft #29967, #6598)
- [x] Texte : l'outil d'avant revient après la saisie, trois à cinq clics (PhotoCraft #5528, #3493)
- [x] Mode Masque et cible du masque de fusion ; Ctrl et les repères ; extras et poignées du Déplacement (PhotoCraft #27478, #6294, #6699)
- [x] Unités dans la transformation et les boîtes de repères, étiquette en pourcentage (PhotoCraft #6293, #6082, #8719, #9400)
- [x] Aimantation du recadrage et des coins tordus, Maj pendant le déplacement d'un contour (PhotoCraft #8580, #3928, #6231)
- [x] Transformation manuelle : la boîte déplacée et les poignées d'échelle s'aimantent (suite de PhotoCraft #3928).
- [x] Disposition de repères : champs dans l'unité des règles, cible par plan de travail.
- [x] Menu d'unités de L et H de la transformation : dans la barre d'options.
- [x] Position ne va pas au groupe choisi avec un calque ; tons directs en 32 bits et en niveaux de gris ; Arbre sur un objet dynamique (PhotoCraft #30764, #32128, #32299)
- [x] Lots de Correction de l'objectif en 16 bits, raccourci déjà pris qui attend d'être accepté, options du traitement par lots et du droplet, titre d'Informations, infobulles de l'espace de travail (PhotoCraft #13990, #14310, #14835, #14309, #14882, #13668, #13710, #13713, #13824, #26015)
- [x] Raccourcis montrés dans l'ordre Alt, Maj, Ctrl dans les menus et les boîtes, hors du Mac (PhotoCraft #14549).
- [x] Traitement par lots : fichier non ouvert avant une étape « Ouvrir » qui a la priorité ; option lue par `imagine-cli droplet`
      ; étape Ouvrir d'un .atn reconnue.
- [x] Lignes justifiées : espacements minimum et maximum des mots et des lettres (PhotoCraft #29162)
- [x] Lignes justifiées : bornes de la largeur des glyphes, ponctuation marginale comprise (#29162, `justifiedGlyphWidths430`).
      Avec une tabulation, rien ne change, comme PhotoCraft.
- [x] Barre d'options : Échap et Entrée dans les champs (#16808), Entrée sur l'image pour l'Opacité (#17611), Pinceau mélangeur complet
      (#11948), cadran de rotation (#19013). Croix précise au-delà de 2 000 pixels (#25361, #25589). Forme prédéfinie : question avant un
      outil prédéfini (#17816, #19842), outil masqué (#17653, #18237). Zone de travail : prélèvement par le sélecteur de couleurs
      (#21010), couleur par le Pot de peinture (#12534). Dureté vide (#17600), mode du Dégradé (#17543). Série 406, essais de
      `test_406_peinture.cpp`.
- [x] Contour d'effet : le bord lissé d'une courbe n'est plus placé d'après sa direction, règle annulée par PhotoCraft (#26184)
- [x] Pipettes noire et blanche de Courbes, Remplacement de couleur, nom et place de Fusionner les calques visibles, Renommer grisé, Magnétisme sans
      document, calque opaque sous un masque d'après la transparence, Sélectionner et masquer part de la sélection (PhotoCraft #14377, #26043,
      #30582, #30552, #32394, #30516, #31862)
- [x] Biseau interne : pas d'ombre à l'horizon, texture à la pente du biseau (PhotoCraft #25690, #14841) ; corps de la flamme (#30299) ; simulation
      vers le gris (#30401) ; densité exacte en gris 8 bits (#30403) ; commandes d'images vidéo grisées (#30678) ; menu Image pendant la saisie
      d'un texte (#30411) ; incrustation du Tampon sous Alt + Maj (#27608) ; séparateur après Exposition (#14360) ; étapes des filtres dynamiques nommées par l'effet et l'état (#30611) ; alerte de
      plage de Correspondance de la couleur (#25778). Déjà conformes : #30594,
      #29472, #29291, #25706, #14588, #31998. Patchwork garde les mesures d'Imagine (#28851) ; Appliquer le masque vectoriel n'est dans aucun
      menu de PhotoCraft (#31380)
- [x] SVG aux dégradés répétés (#31738), RAW vers le CMJN (#17772).
- [x] Reste de PhotoCraft : calque de motif listé pendant sa boîte (#25825), déjà fait.
- [x] Objets, repères et tracés : magnétisme de la transformation manuelle, inclinaison par un coin (PhotoCraft #27062, #3437, #10085), unités des
      repères, de L et H et des sélections en Taille fixe (#7910), disposition de repères par plan de travail, document intact après une sélection
      (#6865), lignes du panneau Tracés glissées sur ses boutons (#6552, #6553), texte validé par un clic au panneau Calques (#5584), touches de
      page (#8057), Maj et la molette (#3695, #16778), barre d'espace pendant un tracé (#5748)
- [x] Alignement des outils vectoriels et des transformations sur la grille de pixels (#5751)
- [x] Série 410, calques : Remplir hors de la zone de travail (#17466), essai `fillPastCanvas` ; motif par script limité au plan de travail (#17467), essai `scriptedFillStaysOnArtboard` ; Remplir avec l'historique efface où la source est vide ; Pipette montrée pendant Remplir (#14654), essai `fillShowsEyedropper` ; vignettes (#7165, #7824), essai `thumbnailLoads` ; Propriétés après un calque de remplissage (#4028) ; nom d'une composition changé sur place (#6496), essai `compRenamedInPlace` ; Ctrl + clic sur Nouveau calque relu par une action (#4475), essai `newLayerBelowInActions`.
- [x] Remplir sans sélection, pixels du calque hors de la zone de travail (#17466) : remplis jusqu'à 2^29 pixels si la mémoire
      libre le permet ; au-delà, la zone de travail seule, et la barre d'état le dit, série 447 (`fillFarPixels`).
- [x] Clic droit : Pièce et Déplacement basé sur le contenu dans la sélection, Œil rouge, Masque de texte vertical, Baguette magique (PhotoCraft #12122, #12194, #12577, #12091, #11783)
- [x] Champs hors limites : alerte du comptage, des côtés, des branches et de l'incrustation de Sélection d'objet ; valeur la plus proche pour l'adoucissement, la tolérance et le Lasso magnétique (PhotoCraft #11768, #13304, #16867, #12860, #19768)
- [x] Ctrl + Entrée combine un tracé avec la sélection, nom au pluriel des ancrages glissés, Plume libre en couleurs indexées (PhotoCraft #8015, #7726, #13205, #12840)
- [x] Nouveau repère calcule sur des longueurs ; boutons du Recadrage de perspective le temps d'un cadre (PhotoCraft #10440, #11978)
- [x] Pinceau et Crayon : touche ² tenue pour effacer (#3439, #12049). Panneau Formes rangé à la souris (#17658, #2014, #5862), Pas grisé
      (#28357). Barre d'outils : double-clic sur une case (#17745). Sélecteur d'outils prédéfinis : clic, touches et clic droit (#16796,
      #19787, #19790). Barre d'options : signe d'angle (#18226, #21520), listes des Couleurs indexées (#17537, #12613). Refus du Tampon de
      motif (#12886), curseur du pot (#12534), Alt + clic du Correcteur localisé (#12563, #16323), source de l'historique artistique
      (#21217). Forme définie selon le profil (#21125). Couleurs Web retenues et en aplats (#4995, #4138). Série 407, essais de
      `test_407_peinture.cpp`.
- [x] Peinture : essai en direct des couleurs de la barre d'options et des panneaux (#9886), série 423, `test_420_peinture.cpp`.
- [x] Fichiers et actions (série 410, `test_407_fichiers.cpp`) : étapes Ouvrir et priorités des lots (#17196, #3058, #23111, #4747), noms suivis et
      droplets complets (#6772, #6804, #18371), Dernier filtre (#3091), disposition sans effet (#8457), arrêts de dégradé triés (#24795),
      résolution des métadonnées (#4857, #8775, #8008), WebP en gris (#5875), DPX et Cineon (#8793), profils ICC chargés (#21029, #28211),
      extension ajoutée (#5039), ensembles illisibles (#25089), sous-menus grisés (#1984).
- [x] Fichiers : actions illisibles des réglages gardées (#3346) ; CRC du bloc iCCP d'un PNG (#8599).
- [x] PhotoCraft 0.26, premières nouveautés (série 411, `test_411_divers.cpp`) : onze filtres de plus sur toutes les encres ; refus selon la
      profondeur (#30263, #32466, #32177) ; Échelle basée sur le contenu grisée sur l'arrière-plan sans sélection (#30946) ; Filtre dynamique pour
      un seul calque (#30609) ; Mémoriser la sélection, Nouvelle en dernier (#31821) ; copies de compositions numérotées (#30506) ; Estampage de
      −360 à 360 (#29756) ; Moyenne des couches mêmes en CMJN et Lab (#30049) ; Correction de l'objectif sur le calque entier (#30703) ; ton et
      contraste automatiques sur les encres (#30437) ; vignette d'un style sans effet, fond gardé (#32108), style par défaut (#32106, #32109) ; SVG à
      sa taille physique (#31734) ; plans de travail choisis ajustés à l'écran ; alertes de Densité et Contour progressif (#31690) ; Diffusion
      sur un calque vide (#29484) ; mode Masque dans Récupérer la sélection (#30738) ; champs vidés (#28401) ; calque vide ou débordant ajusté comme Taille
      écran ; invites du panneau Annotations.
- [x] Objets et repères (série 411, `test_407_objetsb.cpp`) : point zéro des règles (#2955, #19589, #19590), outils vectoriels sur la grille de
      pixels (#5751, #19006), polices récentes (#9160, #17343), repères d'une transformation, pourcentages par plan de travail, recadrage de
      perspective (#7061), brouillons abandonnés au changement de document (#7130, #5015), zoom hors de l'image (#3720), historique sur la
      corbeille (#5324), axe d'un repère (#5728).
- [x] Peinture (série 411, `test_408_peinture.cpp`) : couleur essayée en direct dans les boîtes (#9886), code hexadécimal collé (#5398), forme
      importée d'une image (#3279), touches des formes modifiables (#626), refus de la Gomme d'arrière-plan (#18096, #18094) et du Dégradé
      sur un masque (#18637), échelle du remplissage en dégradé dès 1 % (#6797), outils prédéfinis en colonnes (#19844).
- [x] PhotoCraft #31380, Appliquer le masque vectoriel : porté dans la série 416.
- [x] Convertir en profil demande s'il faut pixelliser les objets dynamiques (PhotoCraft #14265), à la place de la case de la
      série 373 ; une action garde `rasterizePlaced` et ne demande rien. Essai `convertProfileFlattensSmartObjects`.
- [x] « Masquer la vidéo modifiée » vide un calque vidéo vide, sans perdre sa peinture (PhotoCraft #30675). Essai dans `core_test`.
- [x] Supprimer une composition de calques demande confirmation, avec « Ne plus afficher » (PhotoCraft #30484), puis plus
      aucune n'est choisie. La lecture du montage n'est pas arrêtée puis reprise autour de la question.
- [x] Effacer les repères s'appelle « Effacer tous les repères » dans l'historique (PhotoCraft #30843).
- [x] Fichiers, second passage : actions et préréglages illisibles gardés de côté (PhotoCraft #3346), EXIF et GPS de la photo (#7436,
      #4876), relief des PNG (#6063), profil PNG abîmé (#8599), extension en minuscules ou majuscules (#1941, #25903), page Interface
      en trois groupes (#15554), résolution de Taille de l'image (#6979), actions et lots (#7207, #7367). Essais `test_408_fichiers`.
- [x] EXIF en JPEG XL, JPEG 2000, AVIF et BigTIFF, commandes récentes de la recherche (PhotoCraft #1824) : série 413.
- [x] Noms d'actions `.atn` anciens sans Unicode : page de code devinée (PhotoCraft #6743, #9698).
- [x] Série 407, calques : effets déplacés dans l'image depuis Style de calque (#5701, #14985, #10763, #14904), essais
      `shadowDragOnImage`, `satinDragOnImage`, `gradientDragOnImage` ; signes du panneau Calques (#20350, #20351, #20347, #4619,
      #9038), essai `layerRowSigns` ; champs grisés quand le masque est affiché seul (#19801), essai `maskAloneGreysFields` ;
      place gardée d'un plan de travail à l'autre (#10489), essai `layerKeepsPlaceBetweenBoards` ; copies au-dessus de leurs
      originaux (#11915), essai `testDuplicateAndGroup` ; densité du masque et noms vides (#4153, #2459), essai
      `maskDensityPicksAndBlankNames` ; point de courbe pris dans l'image (#7473, #7325), essai `curvePointFromImage` ; réglage
      rouvert à ses dernières valeurs (#8900, #9970), essai `adjustmentAtLastSettings`.
- [x] Derniers réglages par Alt pour Tons foncés/Tons clairs, Remplacement de couleur, Tons HDR et Correspondance de la couleur
      (#8900).
- [x] Calques, à vérifier : #22233, #18166, #18167, #17622, #9681, #24209, #18479, #18480, #16974, #17342, #4837, #17361, #16710.
- [x] Lasso polygonal : la partie hors de l'image revient quand on déplace le contour (PhotoCraft #18117). Seulement la nouvelle
      sélection sans contour progressif
- [x] Petites ellipses, menus grisés selon le calque, défilement du Lasso magnétique, pointillés au-dessus des repères (PhotoCraft
      #18105, #19571, #17239, #10671)
- [x] Recadrage de perspective : désélectionne d'abord, aperçu dès deux coins, coins gardés ; cadre du Recadrage sur le document
      actif seul (PhotoCraft #11975, #11804, #13065, #18368)
- [x] Texte vertical et masques de texte : curseurs, clic sur un texte existant (PhotoCraft #12063, #12075)
- [x] Formes, Plume et repères : alerte du triangle, Trait avec Maj, boutons Créer, Annuler rend le tracé, couleur gardée
      (PhotoCraft #13509, #13243, #13582, #6619, #18988)
- [x] Notes, échantillonnages et mesures : icône, menu grisé, panneau Informations, alertes (PhotoCraft #11794, #11733, #11745,
      #11743, #17406, #17407)
- [ ] Un nouveau repère sur un plan de travail suit la couleur des repères de plan de travail ; PhotoCraft lui donne celle des
      repères ordinaires (#18988) : choix gardé, Imagine a les deux préférences.
- [x] Objets comparés : #13063, #11729, #9396, #18533, #10888, #11011, #11252, #9731, #9798, #12590. Écart gardé (#13595) : une
      forme ouverte de la Plume reste sans contour ; PhotoCraft lui en donne un d'un pixel.
- [x] Un recadrage de perspective non rectangulaire pixellise formes, remplissages et textes (#11800), essais de `core_test`. Un
      cadre rectangulaire, même tourné, les garde ; un objet dynamique reste modifiable dans tous les cas.
- [x] Vérification mémoire de la série 410 : 2267 essais sur 2270 réussis, aucune erreur d'AddressSanitizer. Deux des trois échecs
      venaient de la charge (ils passent seuls).
- [x] `paintSmallRules` et `brushResultPreviewModes` échouaient parfois en version de vérification mémoire, plus lente : le Crayon y
      gardait son lissage, et un clic lent sur la Forme d'historique artistique devenait un appui prolongé. Essais corrigés.
- [x] Vérification mémoire de la série 412 : 2351 essais sur 2353 réussis (les deux ci-dessus), aucune erreur d'AddressSanitizer.
- [x] Echelle basée sur le contenu retient Quantité, Protéger et les tons chair jusqu'à la fermeture d'Imagine (PhotoCraft #30921).
      Essai `casAmountAlerts`.
- [x] Récupérer la sélection : la couche du mode Masque ne finit la liste, choisie, que si le calque actif n'a pas de source à lui
      (PhotoCraft #30738). Essai `loadSelectionQuickMask`.
- [x] Filtres et réglages récents de PhotoCraft : valeurs du dernier passage (Halo, Fibres, Cisaillement, étapes de script), bornes
      liées d'Onde, alerte d'Ondulation, Flamme des fichiers `.atn` (#30317), Vibrance en deux temps (#28971), refus par mode (#31870,
      #31998), place et suivi d'un nouveau ton direct (#27562). Essais de `test_411_peinture.cpp`.
- [x] Flamme `.atn` : une étape modifiée se réécrit dans le format de Photoshop, essai dans `test_413_peinture.cpp`.
- [x] Dépôt d'un motif à travers une forme en dégradé à Fond 0 % (#31572), essayé dans `test_411_peinture.cpp`.
- [x] Fichiers et boîtes : EXIF en JPEG XL, JPEG 2000 et AVIF, relu d'un BigTIFF (#7436) ; commandes récentes de la recherche
      (#1824) ; Paramètres RAW par défaut (#17780) ; pages Audio et Vidéo d'Informations ; Dupliquer (#14588) ; Antipoussière
      (#29531), Correspondance de la couleur (#25758), Peinture à l'huile (#31304) ; filtres refusés selon le mode (#29593, #29824,
      #30240, #30255, #30719, #30822, #31313) ; PFM en lumière linéaire (#30972, #30974, #31002) ; section `Crv ` des courbes PSD
      (#16448) ; espaces de travail prédéfinis supprimables (#26020, #28119). Essais de `test_412_fichiers.cpp`.
- [ ] RAW : rendu adapté à l'appareil photo : non fait. RAW propres aux marques et vrai HEIC : non essayés.
- [x] Informations : une modification est une étape d'historique, essai `fileInfoUndo`.
- [x] Série 412, calques : derniers réglages par Alt pour quatre boîtes de plus (#8900), essai `dialogsAtLastSettings` ; icônes
      des réglages sans vignettes (#9038), essai `adjustmentGlyphsWithoutThumbnails` ; compositions et calques ajoutés ensuite
      (#18786), essais `testLayerComps`, `compSelectionStaysInItsDocument` ; styles grisés sur l'Arrière-plan, essai
      `backgroundTakesNoStyle` ; dégradé et motif des incrustations (#14911, #16710, #16974), essais
      `overlayGradientKeepsItsStops`, `overlayPatternGear` ; texture du biseau (#14841), essai `testBevelLightAndTexture` ; export
      d'un masque d'écrêtage (#14813, #15040), essai `exportTakesTheClippingGroup` ; identité après une fusion (#17802), essai
      `mergeKeepsALayer` ; ligne active en mode Masque (#17796), essai `quickMaskTintsTheActiveRow` ; état du Filtre photo
      (#20598), essai `photoFilterPickIsItsOwnStep`.
- [x] Incrustation en dégradé : roue dentée et bouton Nouveau dans sa liste (PhotoCraft #14911).
- [x] Courbe de transfert de dégradé : le préréglage a son propre état d'historique (#20598), série 421, essai
      `gradientPresetIsItsOwnStep`.
- [x] Exporter plusieurs motifs à la fois depuis la boîte (#16974) : le sélecteur le fait déjà.
- [x] Fichiers et boîtes, nouveautés PhotoCraft du 28 décembre et suite de septembre à décembre : XMP en JPEG XL, JPEG 2000 et AVIF ;
      Paramètres RAW (#17772, #17770), étiquette DNG 0xC62F ; ensembles d'outils (#28404, #31884) ; SVG en % (#31734) ; étapes
      `.atn` Désentrelacement et TSL/TSI (#29756) ; étiquette imprimée (#14142, #27921) ; tables (#13749), Ouvrir sous (#14119),
      ensembles de données (#21725), table des couleurs (#14372), menus (#16888, #19606), droplet (#25039) ; 4 096 fichiers au plus
      pour Générer › Images ; Dupliquer supprime les tranches des calques fusionnés. Essais de `test_413_fichiers.cpp`.
- [x] `.atn` : renommer une action change aussi le nom gardé dans une étape Traitement par lots ; « Marquer pour suppression »
      essayé dans une corbeille temporaire.
- [ ] Non essayés : vraie AppImage, vrai Flatpak, vraie imprimante, vraies photos RAW. La page de code d'un `.atn` est devinée
      sans avertir quand elle est incertaine ; hors Linux et Windows, celles à deux octets restent en Latin-1.
- [x] Plusieurs photos RAW : vue en grille, tris, filtres, préréglages d'enregistrement et choix des métadonnées (JPEG).
- [ ] Plusieurs photos RAW : pas d'écriture en DNG ; les réglages d'un DNG ne sont pas gardés par Terminé. Le `.xmp` d'une autre
      application n'est pas remplacé, comme dans PhotoCraft.
- [x] Lassos : la partie hors de l'image se combine dans les quatre modes (PhotoCraft #18117, #34074)
- [x] Plume et Conversion de point : bout le plus proche, segments, copie d'un sous-tracé, point lisse sur un segment droit
      (PhotoCraft #9396, #12741, #12742, #12706, #13205)
- [x] Recadrage : proportion sur une sélection, unités et résolution du Recadrage de perspective, Couleurs indexées et 32 bits
      (PhotoCraft #11011, #11977, #10888, #17677, #17681)
- [x] Boîte Césure : case, aperçu, bornes (PhotoCraft #29152)
- [x] Texte : raccourcis de remise à zéro, texte inchangé sans étape, Multicouche (PhotoCraft #28588, #12050, #13097, #17919,
      #19757)
- [x] Déformer le texte : plusieurs calques, verrou, icônes, cadre d'une ligne (PhotoCraft #32434, #3656, #32423)
- [x] Glyphes et styles : police du panneau, renommer dans la ligne, nouveau style appliqué (PhotoCraft #30288, #30291, #30292,
      #27589, #31488)
- [x] Transformation manuelle : zones de prise mesurées, glisser sans saut (PhotoCraft #28326 à #28328)
- [x] Échantillonnage depuis la table de montage, lame de l'outil Tranche, mode Masque pendant une transformation (PhotoCraft
      #11729, #26608, #17799)
- [x] Césure : seule la limite touchée change quand les paragraphes diffèrent (PhotoCraft #29152)
- [x] Texte dont la police manque : ses pixels sont transformés jusqu'à « Mettre à jour tous les calques de texte » (PhotoCraft
      #7278)
- [x] Transformation › Déformation sur un calque de texte (PhotoCraft #12499, #3004, #20542, #27831), série 419, essais
      `typeWarp418`, `typeWarpAction418`.
- [x] Calques vidéo : début du plan à la tête de lecture, refus de peindre avant (PhotoCraft #30675, #30678). Aligner sur
      Sélection ou Canevas (#10337, #10358). Comparer après un changement de mode (#28254, #28255). Journal des mesures, une
      colonne par point de données (#30403). Vignettes de motif dans leur forme (#31105). Éditeur de contour (#30621). Espaces
      prédéfinis supprimés : nom refusé dans Nouvel espace, absents des menus et des raccourcis. Essais de `test_411_objetsb.cpp`.
- [ ] Aligner sur est dans l'engrenage de l'outil Déplacement, faute de place dans la barre.
- [x] Comparer : ligne au clavier, et retouche refusée depuis Historique, Couches et Tracés.
- [x] Boutons de répartition enregistrés par les actions, épreuve absente de l'onglet pendant un recadrage (PhotoCraft #27962), étape
      de Nouveaux repères d'après la forme (#30850), damier de Comparer. Essais de `test_414_objetsb.cpp`.
- [x] Aperçu de la boîte Césure (#29152, série 415) ; champs de la barre pour une boîte distordue (#28330), étapes de texte
      (#12048), espaces de fin (#12326), série 419.
- [x] Série 416, fichiers (`test_414_fichiers.cpp`) : objets dynamiques convertis au profil du document (#23742) ; plusieurs
      photos RAW ouvertes ensemble (#21760 à #21763) ; `.atn` Traitement par lots (#17198) et Recadrage de perspective avec sa
      boîte (#18090) ; valeur la plus proche insérée dans les préférences (#25960) ; Convertir en cadre en % (#20578) ; XMP et
      EXIF d'un JPEG XL en boîte compressée ; tirets pour les espaces dans les PNG de Calques vers fichiers.
- [x] Série 416, calques : composition dupliquée et marque (#18786), essai `testLayerComps` ; Appliquer le masque vectoriel
      (#31380), essai `applyVectorMaskCommand` ; bulles des masques (#31398), essai `maskFieldTips` ; nouveau motif et renommage
      (#31578), essai `patternsPanelNewAndRename` ; mode d'un calque mis en cadre (#30564) ; calque d'index (#26992), essai
      `hideLayersKeepsIndexLayer` ; déplacement refusé en entier (#18138, #18139), essai `moveRefusedByInnerLock` ; réglages selon
      le mode (#28272, #25661), essai `adjustmentsNeedAMode` ; « Ne plus afficher » des filtres dynamiques (#30216), essai
      `smartFilterNoticeKeptAfterConversion`.
- [x] Forme sans fond : un état à part du Fond à 0 %, les incrustations couvrent son contour (PhotoCraft #16271), essai
      `shapeWithoutFill`. Un ancien fichier garde son rendu.
- [x] Série 416, peinture (`test_413_peinture.cpp`) : étape Flamme modifiée réécrite pour Photoshop (#30317) ; échelle de mesure
      en TIFF (#17416) ; même encre après le mode Masque (#27562) ; menu de Vibrance (#19661), Balance des couleurs réinitialisée
      (#25609) ; vue en grille des Pinceaux ; Changement de mode conditionnel retenu (#13680), limites de Supprimer la frange
      (#30577) ; Doigt sous 100 % (#12956) ; Patchwork pondéré par l'alpha (#28851) ; alertes de plage de huit filtres (#27234,
      #32364, #30717, #32306, #31157, #31639, #29854) ; image de Dispersion en 8 bits (#29512).
- [ ] Doigt sous 100 % : mesuré seulement en RVB 8 bits avec une forme ronde simple ; les autres cas gardent l'ancien calcul
      (#12956).
- [ ] Calques, écarts gardés : menu Fenêtre, la coche suit le panneau ouvert (#19813).
- [x] Série 417 : Médiane sur un carré, coins compris (#30809), essai de `core_test` ; Retirer le cache noir ou blanc refusé avec
      l'arrière-plan parmi les calques choisis (#30604), dans `strokeDialog` ; table des ensembles de données triée et
      abrégée, essai `variablesAndDataSets`. Déjà conformes : #30578, #33069.
- [x] Ligne de commande : `imagine-cli run --control` joue un fichier de commandes JSONL dans la fenêtre ouverte (PhotoCraft
      #3669).
- [x] Série 417, texte et sélections (`test_415_objetsa.cpp`) : texte net après une transformation et dans son aperçu (#5901) ;
      tabulations tous les demi-pouces (#1881) ; cadre de texte PSD mis à l'échelle (#8314) ; tracé chargé sans lissage (#29291) ;
      pixels doux levés en entier en 16 et 32 bits (#7655) ; écart des points du Lasso magnétique (#11687) ; unités au clic droit
      dans la barre d'options (#16812), rayon jusqu'à 150 000 px (#13336) ; déplacement d'une action refusé comme celui de l'outil
      (#18138, #18139).
- [x] Série 417, affichage (`test_416_objetsb.cpp`) : Magnétisme par document (#19809, #19610), éléments d'Affichage décochés
      retenus (#3762), Disposition sans perdre le centre (#16885), Défilement de toutes les fenêtres en pixels de l'image (#9144),
      marques visibles du Comptage (#11764), repère entre deux centres (#16856), profil nommé dans l'onglet (#27962), Statistiques
      pour la séance (#26636).
- [x] PhotoCraft jusqu'à 072a1e96fe : Désaturation 8 bits arrondie vers le bas (#30390), voisins vides blancs dans Tracé des
      contours (#30260), Aperçu du motif par document (#32397), Décontamination des couleurs grisée sans masque actif (#27198),
      Déformation refusée à un calque lié à l'arrière-plan (#28320). Tout faire apparaître étend déjà l'arrière-plan en blanc
      (#30428).
- [x] Pointeur de la Sélection de tranche, flèche et couteau (#26587), boîte Diffusion rouverte où on l'a laissée (#29478). Déjà
      conforme : #19398 (tous les calques collés sont sélectionnés). Série 401, essai `sliceSelectPointerAndDiffusePlace`.
- [x] Menu du panneau Calques réduit au sous-menu Groupe d'onglets pendant un recadrage (#17661) ; barre des tâches sous la boîte de
      l'échelle basée sur le contenu, rotations et symétries grisées (#30936). Série 403, essais
      `blendGlyphsShowPerDocumentAndCropRows` et `contextTaskBars`.
- [x] Rangées « Aperçu du recadrage » du panneau Calques et titre de l'onglet pendant un recadrage (#17661, #17662) : série 400, essai `blendGlyphsShowPerDocumentAndCropRows`.
- [x] Retrait des lignes suivantes d'une liste à puces ou numérotée dans un cadre (PhotoCraft #31460), série 378, essai `listHangingIndent`.
- [x] Alertes du Crayon (#32950), coin de l'image gardé par le format des pixels (#32407), Conversion de point sur une forme verrouillée
      (#33383), méthode d'un nouveau dégradé dynamique (#32926). Série 376, essai `pencilAspectConvertPoint`.
- [ ] Déformation de perspective. Sur un objet dynamique, un filtre dynamique, refusé tant qu'il y a une sélection, série 250. La commande reste grisée sur un calque de texte,
      de forme ou de remplissage et sur l'arrière-plan, comme dans PhotoCraft. Le masque vectoriel lié
      suit, série 244. Il manque le message d'aide animé et la vérification des bulles des trois boutons de redressement
      sur un Photoshop français.
- [ ] Déformation de la marionnette. Sur un objet dynamique, un filtre dynamique, série 250 ; un calque de texte se pixellise d'abord, sur question. La commande
      reste grisée sur un calque de forme ou de remplissage. Seuls les pixels sélectionnés se déforment si une
      sélection est active. La sélection reste en place et le masque vectoriel aussi ; sans
      sélection, il suit quand il est lié, série 244 (essai `warpsMoveLinkedVectorMask`). Les bulles des
      boutons de profondeur restent à vérifier sur un Photoshop français.
- [ ] Galerie de filtres. Les noms des filtres viennent d'une table de traduction de Photoshop CC. Les
      libellés des réglages et des choix restent à vérifier sur un Photoshop français. La
      première ouverture montre Crayon de couleur.
- [ ] Galerie d'effets de flou. Les réglages restent dans une boîte à côté de l'image. Distorsion reste grisée : absente de PhotoCraft, formule de Photoshop non publiée. Courbure
      des flèches de Modifier les formes de flou : formule d'Imagine, à mesurer dans Photoshop (`blurShapesBend`). Bokeh et grain
      (série 248), Flou centré, formes de flou, point de rotation, effets de mouvement, bruits Gaussien et Uniforme
      (série 251) : formules d'Imagine, à comparer à Photoshop. Rotation à 100 flashs : 2,9 s à 24 Mpx au lieu de 8,4, série 255.
- [ ] Eclairage garde une boîte de réglages à côté de l’image. On enregistre ses propres paramètres prédéfinis et on
      règle la couleur de l’ambiance, série 251 ; ceux d’Adobe ne sont pas fournis, leurs valeurs n’étant pas publiées.
- [ ] Flou de forme. La bibliothèque de formes personnalisées contient les formes d’Imagine. Les
      identifiants de formes des actions ATN de Photoshop ne sont pas importés.
- [ ] Sortie HDR
- [ ] Carte graphique pour les aperçus en direct (transformation, calques de réglage, filtres) ; le calcul
      final reste sur le processeur
- [x] Grands PSD et PSB lus et écrits par bandes, à pixels et octets identiques, série 227. Un calque de 30 000 × 30 000 px :
      pointe de mémoire de 8,6 à 2,8 Gio à l'ouverture et de 11,9 à 3,1 Gio à l'enregistrement. Un document s'ouvre si ses
      pixels tiennent dans les trois quarts de la mémoire libre (PhotoCraft demande un accord). Essais `testPsdStreamed`,
      `testPsdLarge`.
- [x] Très grand document vu en entier : un trait et son annulation ne recomposent que les tuiles voisines, série 227. Essais
      `testPyramidCache`, `testPaintedArea`, `undoRefreshesPaintedTilesOnly`.
- [x] Dégradé ou motif posé sur le cadre d'un calque : un trait qui change ce cadre refait tout l'effet à l'écran, série 227.
      Essai `strokeStretchesGradientOverlay`.
- [x] Grands `.imagine`, TIFF, PNG et JPEG lus et écrits par bandes, à octets identiques, série 228. À 20 000 × 20 000 px et
      4 calques, la pointe de mémoire à l'enregistrement passe de 5,7 à 2,5 Gio en `.imagine` (20 s → 2 s) et de 13,5 à 3,2 Gio
      en TIFF à calques. Un TIFF de cette taille se rouvre avec tous ses calques. Essais `testFilesByBands`, `pngBands`.
- [x] Écriture interrompue en `.imagine`, TIFF, PNG, JPEG ou PSD : l'ancien fichier reste entier, série 228. Essai `savesByBands`,
      par une limite de taille, pas sur un disque réellement plein.
- [x] Fichier d'échange, étape 1, série 233 : au-dessus de 70 % de la mémoire (réglable), les tuiles que seuls d'anciens états
      d'historique ou des instantanés tiennent partent sur le disque, et reviennent avant de servir. Mesure sur 6 000 × 4 000,
      10 calques, 20 états, plafond de 1 500 Mo : de 4 140 à environ 1 480 Mo. Annuler un état de 183 Mo relu du disque : 22 à
      32 ms au lieu de 7 à 10. Essais `testScratchFile`, `testHistoryScratch`, `scratchHistory`, `scratchRefused`,
      `scratchPreferences`. Écart : 70 % veut dire 70 % ; chez PhotoCraft, ce réglage va en fait jusqu'à 95 %.
- [x] Fichier d'échange, étape 2, série 236 : sélections, masques filtrants, contenus d'objets dynamiques et tuiles à plusieurs
      places des anciens états partent aussi. Contenu de quatre calques de 24 Mpx modifié huit fois : de 1 417 à 516 Mo. Les
      indices des couleurs indexées restent en mémoire (24 Mo dans la mesure). Essais `testHistoryScratch`, `testScratchFile`.
- [x] Fichier d'échange : le disque coché suivant sert quand le premier refuse ou ne répond pas en 2 s, série 236. PhotoCraft ne
      prend que le premier. Essais `scratchRefused`, `scratchPreferences`.
- [ ] Fichier d'échange, tuiles du document ouvert : étudié, pas fait. 166 lignes de lecture dans 43 fichiers à garder ; une
      relecture ratée ferait perdre le travail en cours, et seuls les très grands documents y gagneraient. En attente d'un besoin
      réel.
- [ ] Fichier d'échange : mesurer la mémoire sous macOS (inactif en attendant), essayer sous Windows, sur un disque lent et sur un
      disque vraiment plein. Un dossier qui cesse de répondre après son ouverture bloque encore l'interface, comme dans PhotoCraft.
- [x] TIFF à calques en ordre Intel lus par bandes, série 241 : 1 002 Mio au lieu de 2 399 pour 1,06 Go.
- [x] JPEG progressifs, OpenEXR et PNG avec bloc eXIf lus par bandes, série 242. À 100 Mpx : 735 Mio au lieu de 830, 2 512 au lieu
      de 4 524, 723 au lieu de 1 090. Essais `jpegBands`, `testFlatRows`, `pngBands`.
- [x] WebP, JPEG XL, HEIF et AVIF passent par bandes, série 447 (`webpGoesByBands`, `testJxlBands`). À 100 Mpx, lecture : 456 Mio
      en WebP (826 avant), 708 en JPEG XL (836), 634 en HEIC (876) ; écriture : 662 en WebP (1 966), 1 322 en JPEG XL sans perte
      (1 972). Sans gain à la lecture : AVIF, WebP sans perte, JPEG XL progressif, que la bibliothèque garde entiers.
- [x] À 100 Mpx, série 448 : JPEG XL avec perte écrit en 814 Mio (6 080 avant), JPEG 2000 lu en 670 Mio en tuiles ou 1 165 en
      tuile unique (1 730), PNG entrelacé 689 (1 060).
- [ ] Encore entiers en mémoire : JPEG XL avec perte en 32 bits ou au profil que libjxl ne décrit pas, coefficients des JPEG
      progressifs ; à l'enregistrement, TIFF à calques en ordre Intel. HEIC en grille : pas essayé sur une vraie photo d'iPhone.
- [x] JPEG 2000 à tuile unique : décodé d'un coup quand il tient dans le quart de la mémoire libre, par morceaux sinon, série 450.
      100 Mpx : 6,0 s, puis 2,9 s.
- [x] TIFF à redresser lus par bandes ; ouverture des BigTIFF couverte par un essai, série 232. Fichier de 4,32 Go : série 234. Essai `testFilesByBands`.
- [x] Écriture en BigTIFF au-delà de 4 Go, calques compris, série 234. Vérifié avec un fichier de 4,32 Go relu à l'identique et
      par libtiff. Pas essayé dans Photoshop. Essai `testFilesByBands`, avec une limite abaissée.
- [x] PNG enregistrés par bandes, compression répartie sur les cœurs, série 234 : 20 000 × 20 000 px en 3,9 s au lieu de 20,5,
      464 Mio au lieu de 1 731. Essai `writesPngByBands`.
- [x] BMP gris : octets de bourrage en fin de rangée mis à zéro, série 232.
- [x] Récupération après un plantage, comme PhotoCraft : copie de secours des documents modifiés toutes les 10 minutes, dans un
      dossier à part, réouverte au lancement suivant ; Préférences › Gestion des fichiers, série 230. Une copie reprise par deux
      lancements qui plantent de suite est laissée de côté au troisième. Essais `recoveryStore`, `recoveryCopies`,
      `recoveryAfterKill` (programme tué puis relancé), `recoveryPreferences`.
- [x] Récupération : seules les tuiles changées s'écrivent, comme dans PhotoCraft, série 231. 24 Mpx et 10 calques : 1,4 s après
      des traits, 12 s pour la première copie. Une coupure à tout instant laisse la copie d'avant entière. Essais
      `testCopyFile`, `recoveryCutShort`.
- [x] Récupération : le contenu d'un objet dynamique ouvert à part retrouve son document parent (ajout d'Imagine), série 231.
      Essai `recoveryContents`.
- [ ] Récupération : à essayer sous Windows et macOS.

## 2. Outils (72)

**Déplacement et sélection**

- [x] Déplacement (Move) — `V`
- [x] Plan de travail (Artboard) — `V`
- [x] Rectangle de sélection (RectMarquee) — `M`
- [x] Ellipse de sélection (EllipseMarquee) — `M`
- [x] Rangée unique (SingleRowMarquee)
- [x] Colonne unique (SingleColumnMarquee)
- [x] Lasso (Lasso) — `L`
- [x] Lasso polygonal (PolygonLasso) — `L`
- [x] Lasso magnétique (MagneticLasso) — `L`
- [x] Sélection d'objet (ObjectSelection) — `W`
- [x] Sélection rapide (QuickSelection) — `W`
- [x] Baguette magique (MagicWand) — `W`
- [x] Pinceau de sélection (SelectionBrush)

**Recadrage et tranches**

- [x] Recadrage (Crop) — `C`
- [x] Correction de perspective par recadrage (PerspectiveCrop) — `C`
- [x] Tranche (Slice) — `C`
- [x] Sélection de tranche (SliceSelect) — `C`
- [x] Image (cadre) (Frame) — `K`

**Mesure**

- [x] Pipette (Eyedropper) — `I`
- [x] Échantillonnage de couleur (ColorSampler) — `I`
- [x] Règle (Ruler) — `I`
- [x] Annotation (Note) — `I`
- [x] Comptage (Count) — `I`

**Retouche**

- [x] Correcteur localisé (SpotHealing) — `J`
- [x] Supprimer (Remove) — `J`
- [x] Correcteur (Healing) — `J`
- [x] Pièce (Patch) — `J`
- [x] Déplacement basé sur le contenu (ContentAwareMove) — `J`. Les réglages défilent dans une fenêtre
      étroite et les boutons de validation et d'annulation restent visibles après le dépôt.
- [x] Œil rouge (RedEye) — `J`
- [x] Tampon de duplication (CloneStamp) — `S`
- [x] Tampon de motif (PatternStamp) — `S`. Espacement resserré pour une fenêtre de 1 200 px. Si la police est
      plus large ou la fenêtre plus étroite, deux flèches permettent de parcourir les réglages de la barre d'options.
- [x] Goutte d'eau (Blur)
- [x] Netteté (Sharpen)
- [x] Doigt (Smudge)
- [x] Densité − (Dodge) — `O`
- [x] Densité + (Burn) — `O`
- [x] Éponge (Sponge) — `O`
- [x] Pinceau de réglage (AdjustmentBrush) — `B`

**Peinture**

- [x] Pinceau (Brush) — `B`
- [x] Crayon (Pencil) — `B`
- [x] Remplacement de couleur (ColorReplacement) — `B`
- [x] Pinceau mélangeur (MixerBrush) — `B`
- [x] Forme d'historique (HistoryBrush) — `Y`
- [x] Forme d'historique artistique (ArtHistoryBrush) — `Y`
- [x] Gomme (Eraser) — `E`
- [x] Gomme d'arrière-plan (BackgroundEraser) — `E`
- [x] Gomme magique (MagicEraser) — `E`
- [x] Dégradé (Gradient) — `G`
- [x] Pot de peinture (PaintBucket) — `G`
- [x] Remplissage de contour (OutlineFill) — `G`

**Texte et vectoriel**

- [x] Texte horizontal (Type) — `T`
- [x] Texte vertical (VerticalType) — `T`
- [x] Masque de texte horizontal (HorizontalTypeMask) — `T`
- [x] Masque de texte vertical (VerticalTypeMask) — `T`
- [x] Plume (Pen) — `P`
- [x] Plume libre (FreeformPen) — `P`
- [x] Plume de courbure (CurvaturePen) — `P`
- [x] Ajout de point d'ancrage (AddAnchorPoint)
- [x] Suppression de point d'ancrage (DeleteAnchorPoint)
- [x] Conversion de point (ConvertPoint)
- [x] Sélection de tracé (PathSelection) — `A`
- [x] Sélection directe (DirectSelection) — `A`
- [x] Rectangle (Rectangle) — `U`
- [x] Ellipse (EllipseShape) — `U`
- [x] Triangle (Triangle) — `U`
- [x] Polygone (Polygon) — `U`
- [x] Étoile (Star) — `U`
- [x] Trait (Line) — `U`
- [x] Forme personnalisée (CustomShape) — `U`

**Navigation**

- [x] Main (Hand) — `H`
- [x] Rotation de l'affichage (RotateView) — `R`
- [x] Zoom (Zoom) — `Z`

Les écarts sur les options, menus contextuels et touches de modification figurent dans les sections 0 et 7.

## 3. Menus (715 commandes)

Toutes les commandes sont dans les menus d'Imagine, dans l'ordre de Photoshop ; celles qui ne sont pas
faites sont grisées. Les libellés viennent de `tools/menus_fr.tsv` (vocabulaire de la version française
de Photoshop, à relire avec un vrai Photoshop français sous les yeux).

### Menu Fichier — 57 commandes

- [x] Nouveau… — `Ctrl+N`
- [x] Ouvrir… — `Ctrl+O`
- [x] Ouvrir sous… — `Ctrl+Alt+Shift+O`
- [x] Ouvrir en tant qu'objet dynamique…

**Ouvrir les fichiers récents** (sous-menu absent du catalogue de PhotoCraft, ajouté)

- [x] Effacer la liste des fichiers récents
- [x] Ouvrir les parties EXR… (PhotoCraft : parties à plat et groupes de couches préfixés en calques, filtre de vue
      stéréo, precomp de la passe beauty d'après les AOV ; écarts : les calques Cryptomatte ne sont pas listés, comme dans la
      boîte de PhotoCraft qui ne les montre pas ; compressions PXR24, B44 et DWA non lues, comme Fichier › Ouvrir)
- [x] Fermer — `Ctrl+W`
- [x] Tout fermer — `Ctrl+Alt+W`
- [x] Fermer les autres — `Ctrl+Alt+P`
- [x] Enregistrer — `Ctrl+S`
- [x] Enregistrer sous… — `Ctrl+Shift+S`
- [x] Enregistrer une copie… — `Ctrl+Alt+S`
- [x] Tout enregistrer
- [x] Version précédente — `F12`
- [ ] Partager (PhotoCraft : feuille de partage de Windows seulement, grisé ailleurs ; Qt n'en offre pas sous Linux)
- [x] Importer et incorporer…
- [x] Importer et lier…
- [x] Assemblage…
- [x] Informations… — `Ctrl+Alt+Shift+I`
- [x] Imprimer… — `Ctrl+P`
- [x] Imprimer une copie — `Ctrl+Alt+Shift+P`
- [x] Quitter — `Ctrl+Q`

**Exportation**

- [x] Exportation rapide au format PNG
- [x] Exporter sous… — `Ctrl+Alt+Shift+W`
- [x] Préférences d'exportation…
- [x] Enregistrer pour le web (hérité)… — `Ctrl+Alt+Shift+S` (PhotoCraft : Original, Optimisé, 2 et 4 vignettes ; GIF, PNG-8,
      PNG-24, JPEG, WebP, WBMP ; paramètres prédéfinis ; table des couleurs décalée ; cache, sRVB, métadonnées ; taille de
      l'image ; tranches et page HTML. Écarts : Perte du GIF et Optimiser selon la taille du fichier grisés (PhotoCraft ne
      les fait pas) ; Verrouiller, Rendre transparentes, Supprimer et les ordres de la table grisés ; pas de clic de tranche
      dans les aperçus (les tranches choisies sont celles de l'outil Sélection de tranche) ; WebP sans métadonnées ; Noir et
      blanc et Niveaux de gris faits, quand PhotoCraft les traite comme Perceptive)
- [x] Plans de travail vers fichiers…
- [x] Plans de travail en PDF…
- [x] Calques vers fichiers…
- [x] Compositions de calques vers fichiers…
- [x] Tables de correspondance des couleurs…
- [x] Ensembles de données sous forme de fichiers…
- [x] Tracés vers Illustrator…
- [x] Rendu vidéo… (suite PNG dans un dossier, sur du noir, comme le menu de PhotoCraft)

**Générer**

- [x] Fichiers d'image (PhotoCraft, Generator de Photoshop : avec Préférences › Modules externes › Activer le
      générateur ; calques nommés « logo.png », « 200% logo@2x.png », « 48x48 icones/a.png8 », « photo.jpg80% », variantes
      « default » ; dans « <document>-assets », maintenant puis à chaque enregistrement)

**Automatisation**

- [x] Traitement par lots…
- [x] Créer un droplet… (PhotoCraft : l'action et les réglages du traitement par lots dans un fichier, un lanceur à
      côté ; écart : sous Windows un `.cmd` plutôt qu'un raccourci `.lnk`)
- [x] Rogner et redresser les photos
- [x] Planche contact II…
- [x] Changement de mode conditionnel…
- [x] Adapter l'image…
- [x] Correction de l'objectif…
- [x] Fusion HDR Pro… (PhotoCraft : sources, IL d'après l'EXIF ou Définir l'IL manuellement, alignement de Ward,
      courbe de réponse de Debevec et Malik, suppression des fantômes, 32/16/8 bits et les quatre méthodes.
      Aperçu en direct, courbe de tonalité, histogramme et préréglages `.hdt` dans Imagine)
- [x] Photomerge…

**Scripts**

- [x] Processeur d'images…
- [x] Supprimer tous les calques vides
- [x] Aplatir tous les effets de calque
- [x] Aplatir tous les masques
- [x] Gestionnaire d'événements de script… (PhotoCraft : huit événements, script ou action du panneau Actions, case
      d'activation ; la boîte suit la disposition de Photoshop)
- [x] Chargement des fichiers dans une pile…
- [x] Chargement de plusieurs fichiers DICOM… (images non compressées, RLE, JPEG de base ou JPEG 2000, un calque par image)
- [x] Statistiques…
- [x] Parcourir… (PhotoCraft : JSON ou une commande par ligne, ExtendScript refusé, une étape d'action qui nomme le
      fichier. Écart : les réglages d'une étape sont ceux des actions d'Imagine (liste des champs de la boîte), pas les
      paramètres nommés des commandes de PhotoCraft, qu'Imagine n'a pas)

**Importation**

- [x] Ensembles de données variables…
- [x] Images vidéo dans des calques… (PhotoCraft : un dossier d'images, les images d'un GIF ou WebP animé et les pages
      d'un TIFF, en calques « Image n » du document actif ; écart : pas de fichier vidéo, comme PhotoCraft)
- [x] Annotations… (PhotoCraft : PSD, PSB ou document Imagine ; positions à l'échelle des hauteurs ; alerte hors de la
      zone de travail)
- [ ] Support WIA… (grisé : PhotoCraft ne le propose que sous Windows, sans pilote d'acquisition branché)

### Menu Edition — 77 commandes

- [x] Annuler — `Ctrl+Z`
- [x] Rétablir — `Ctrl+Shift+Z`
- [x] Basculer vers le dernier état — `Ctrl+Alt+Z`
- [x] Atténuer… — `Ctrl+Shift+F`
- [x] Couper — `Ctrl+X`
- [x] Copier — `Ctrl+C`
- [x] Copier avec fusion — `Ctrl+Shift+C`
- [x] Coller — `Ctrl+V`
- [x] Effacer — `Suppr`
- [x] Rechercher… — `Ctrl+F`
- [x] Orthographe…
- [x] Rechercher et remplacer du texte…
- [x] Remplir… — `Shift+F5`
- [x] Contour…
- [x] Remplissage d'après le contenu…
- [x] Echelle basée sur le contenu — `Ctrl+Alt+Shift+C`
- [x] Déformation de la marionnette
- [x] Déformation de perspective
- [x] Transformation manuelle — `Ctrl+T`
- [x] Alignement automatique des calques…
- [x] Fusion automatique des calques…
- [x] Définir une forme prédéfinie…
- [x] Utiliser comme motif…
- [x] Créer une forme personnalisée…
- [x] Couleurs… — `Ctrl+Shift+K`
- [x] Attribuer un profil…
- [x] Convertir en profil…
- [x] Raccourcis clavier… — `Ctrl+Alt+Shift+K`
- [x] Menus… — `Ctrl+Alt+Shift+M`
- [x] Barre d'outils…

**Collage spécial**

- [x] Coller sans mise en forme
- [x] Coller en place — `Ctrl+Shift+V`
- [x] Coller dedans — `Ctrl+Alt+Shift+V`
- [x] Coller dehors

**Transformation**

- [x] Répéter — `Ctrl+Shift+T`
- [x] Homothétie
- [x] Rotation
- [x] Inclinaison
- [x] Torsion
- [x] Perspective
- [x] Déformation
- [x] Fractionner la déformation horizontalement
- [x] Fractionner la déformation verticalement
- [x] Fractionner la déformation transversalement
- [x] Supprimer le fractionnement de déformation
- [x] Afficher/masquer les repères
- [x] Rotation 180°
- [x] Rotation 90° horaire
- [x] Rotation 90° antihoraire
- [x] Symétrie axe horizontal
- [x] Symétrie axe vertical

**Purger**

- [x] Annuler
- [x] Presse-papiers
- [x] Historiques
- [x] Cache vidéo
- [x] Tout

**Paramètres prédéfinis**

- [x] Gestionnaire des paramètres prédéfinis… (PhotoCraft : Formes, Formes personnalisées, Motifs ; renommer, supprimer ;
      nom de forme déjà pris refusé, l'outil suit la forme renommée ; liste gardée. Charger… importe les formes `.abr` ou les motifs `.pat`.)
- [x] Migrer les paramètres prédéfinis (PhotoCraft : groupes de dégradés, de styles et de formes et outils prédéfinis d'un
      autre fichier de réglages d'Imagine, ajoutés quand leur nom manque ; les motifs ont leur propre bibliothèque)

**Préférences**

- [x] Général… — `Ctrl+K`
- [x] Intégrations IA…
- [x] Interface…
- [x] Espace de travail…
- [x] Notifications…
- [x] Outils…
- [x] Journal de l'historique…
- [x] Gestion des fichiers…
- [x] Exportation…
- [x] Performances…
- [x] Disques de travail…
- [x] Curseurs…
- [x] Transparence et couleurs non imprimables…
- [x] Unités et règles…
- [x] Repères, grille et tranches…
- [x] Modules externes…
- [x] Texte…
- [x] Commandes améliorées…
- [x] Paramètres RAW par défaut…
- [x] Personnaliser les formats de fichier de la boîte Enregistrer… (PhotoCraft #18241 : deux listes, glisser-déposer,
      Monter, Descendre, Activer ou Désactiver le format, Effacer les formats, Rétablir les valeurs par défaut ; Enregistrer
      sous et Enregistrer une copie suivent la liste, un format désactivé proposé devient PSD)

### Menu Image — 62 commandes

**Mode**

- [x] Bitmap
- [x] Niveaux de gris
- [x] Bichromie
- [x] Couleurs indexées
- [x] Couleurs RVB
- [x] Couleurs CMJN
- [x] Couleurs Lab
- [x] Multicouche
- [x] 8 bits/couche
- [x] 16 bits/couche
- [x] 32 bits/couche
- [x] Table des couleurs…

**Réglages**

- [x] Luminosité/Contraste…
- [x] Niveaux… — `Ctrl+L`
- [x] Courbes… — `Ctrl+M`
- [x] Exposition…
- [x] Vibrance…
- [x] Teinte/Saturation… — `Ctrl+U`
- [x] Balance des couleurs… — `Ctrl+B`
- [x] Noir et blanc… — `Ctrl+Alt+Shift+B`
- [x] Filtre photo…
- [x] Mélangeur de couches…
- [x] Correspondance de couleurs…
- [x] Négatif — `Ctrl+I`
- [x] Isohélie…
- [x] Seuil…
- [x] Courbe de transfert de dégradé…
- [x] Correction sélective…
- [x] Tons foncés/Tons clairs…
- [x] Virage HDR…
- [x] Désaturation — `Ctrl+Shift+U`
- [x] Correspondance de la couleur…
- [x] Remplacement de couleur…
- [x] Egaliser
- [x] Ton automatique — `Ctrl+Shift+L`
- [x] Contraste automatique — `Ctrl+Alt+Shift+L`
- [x] Couleur automatique — `Ctrl+Shift+B`
- [x] Taille de l'image… — `Ctrl+Alt+I`
- [x] Taille de la zone de travail… — `Ctrl+Alt+C`
- [x] Recadrer
- [x] Rogner…
- [x] Tout faire apparaître
- [x] Dupliquer…
- [x] Appliquer une image…
- [x] Opérations…
- [x] Appliquer l'ensemble de données…
- [x] Recouvrement…

**Rotation de l'image**

- [x] 180°
- [x] 90° horaire
- [x] 90° antihoraire
- [x] Paramétrée…
- [x] Symétrie horizontale de la zone de travail
- [x] Symétrie verticale de la zone de travail

**Variables**

- [x] Définir…
- [x] Ensembles de données…

**Analyse › Définir l'échelle de mesure**

- [x] Par défaut
- [x] Personnalisé…

**Analyse › Sélectionner des points de données**

- [x] Personnalisé…

**Analyse**

- [x] Enregistrer les mesures
- [x] Outil Règle
- [x] Outil Compteur
- [x] Placer le marqueur d'échelle…

### Menu Calque — 191 commandes

**Nouveau**

- [x] Calque… — `Ctrl+Shift+N`
- [x] Calque d'après l'arrière-plan…
- [x] Arrière-plan d'après un calque
- [x] Groupe…
- [x] Groupe d'après des calques…
- [x] Plan de travail…
- [x] Plan de travail d'après un groupe
- [x] Plan de travail d'après des calques…
- [x] Cadre d'après des calques…
- [x] Convertir en cadre
- [x] Calque par Copier — `Ctrl+J`
- [x] Calque par Couper — `Ctrl+Shift+J`
- [x] Copier CSS
- [x] Copier le SVG
- [x] Dupliquer le calque…
- [x] Exportation rapide au format PNG — `Ctrl+Shift+'`
- [x] Exporter sous… — `Ctrl+Alt+Shift+'`
- [x] Renommer le calque…
- [x] Options de contenu de calque…
- [x] Masquer tous les objets
- [x] Créer un masque d'écrêtage — `Ctrl+Alt+G`
- [x] Nouvelle tranche d'après un calque
- [x] Associer les calques — `Ctrl+G`
- [x] Dissocier les calques — `Ctrl+Shift+G`
- [x] Masquer les calques
- [x] Verrouiller les calques… — `Ctrl+/`
- [x] Lier les calques
- [x] Sélectionner les calques liés
- [x] Fusionner les calques — `Ctrl+E`
- [x] Fusionner les calques visibles — `Ctrl+Shift+E`
- [x] Aplatir l'image

**Supprimer**

- [x] Calque
- [x] Calques masqués

**Style de calque**

- [x] Options de fusion…
- [x] Biseautage et estampage…
- [x] Contour…
- [x] Ombre interne…
- [x] Lueur interne…
- [x] Satin…
- [x] Incrustation couleur…
- [x] Incrustation en dégradé…
- [x] Incrustation de motif…
- [x] Lueur externe…
- [x] Ombre portée…
- [x] Copier le style de calque
- [x] Coller le style de calque
- [x] Effacer le style de calque
- [x] Eclairage global…
- [x] Créer un calque
- [x] Masquer tous les effets
- [x] Mise à l'échelle des effets…

**Filtre dynamique**

- [x] Désactiver les filtres dynamiques
- [x] Supprimer le masque filtrant
- [x] Désactiver le masque filtrant
- [x] Options de fusion…
- [x] Effacer les filtres dynamiques

**Nouveau calque de remplissage**

- [x] Couleur unie…
- [x] Dégradé…
- [x] Motif…

**Nouveau calque de réglage**

- [x] Luminosité/Contraste…
- [x] Couleur et vibrance…
- [x] Clarté et correction du voile…
- [x] Grain…
- [x] Niveaux…
- [x] Courbes…
- [x] Exposition…
- [x] Teinte/Saturation…
- [x] Balance des couleurs…
- [x] Noir et blanc…
- [x] Filtre photo…
- [x] Mélangeur de couches…
- [x] Correspondance de couleurs…
- [x] Correction sélective…
- [x] Négatif…
- [x] Isohélie…
- [x] Seuil…
- [x] Courbe de transfert de dégradé…

**Nouveau calque de filtre**

- [x] Flou › Calque Flou
- [x] Flou › Calque Plus flou
- [x] Flou › Calque Flou gaussien…
- [x] Flou › Calque Flou par moyenne…
- [x] Flou › Calque Flou directionnel…
- [x] Flou › Calque Flou de surface…
- [x] Renforcement › Calque Renforcement
- [x] Renforcement › Calque Plus net
- [x] Renforcement › Calque Contours plus nets
- [x] Renforcement › Calque Accentuation…
- [x] Renforcement › Calque Netteté optimisée…
- [x] Bruit › Calque Ajout de bruit…
- [x] Bruit › Calque Flou intérieur
- [x] Bruit › Calque Médiane…
- [x] Bruit › Calque Antipoussière…
- [x] Pixellisation › Calque Mosaïque…
- [x] Esthétiques › Calque Estampage…
- [x] Esthétiques › Calque Tracé des contours
- [x] Esthétiques › Calque Solarisation
- [x] Divers › Calque Passe-haut…
- [x] Divers › Calque Minimum…
- [x] Divers › Calque Maximum…

**Calque**

- [x] Fondre dans la scène (IA) (menu Calque, après les calques de filtre, règle d'activation de PhotoCraft relevée sur
      Photoshop ; comme PhotoCraft, sans service d'IA configuré, la commande le dit et ne change rien)

**Masque de fusion**

- [x] Tout faire apparaître
- [x] Tout masquer
- [x] Faire apparaître la sélection
- [x] Masquer la sélection
- [x] D'après la transparence
- [x] Supprimer
- [x] Appliquer
- [x] Activer le masque de fusion
- [x] Lier le masque de fusion

**Masque vectoriel**

- [x] Tout faire apparaître
- [x] Tout masquer
- [x] Tracé sélectionné
- [x] Supprimer
- [x] Activer le masque vectoriel
- [x] Lier le masque vectoriel

**Objets dynamiques**

- [x] Convertir en objet dynamique
- [x] Nouvel objet dynamique par Copier
- [x] Faire apparaître dans le Finder
- [x] Mettre à jour le contenu modifié
- [x] Mettre à jour tout le contenu modifié
- [x] Modifier le contenu
- [x] Réinitialiser la transformation
- [x] Rééditer le lien au fichier…
- [x] Remplacer le contenu…
- [x] Exporter le contenu…
- [x] Incorporer l'objet lié
- [x] Incorporer tous les objets liés
- [x] Convertir en objet lié…
- [x] Convertir en calques
- [x] Pixellisation

**Objets dynamiques › Mode d'empilement**

- [x] Sans
- [x] Entropie
- [x] Aplatissement
- [x] Maximum
- [x] Moyenne
- [x] Médiane
- [x] Minimum
- [x] Etendue
- [x] Asymétrie
- [x] Ecart type
- [x] Somme
- [x] Variance

**Calques vidéo**

- [x] Nouveau calque vidéo d'après un fichier… (image, GIF ou WebP animé, TIFF de plusieurs pages ; pas de fichier vidéo, comme PhotoCraft)
- [x] Nouveau calque vidéo vide
- [x] Insérer une image vide
- [x] Dupliquer l'image
- [x] Supprimer l'image
- [x] Remplacer le métrage…
- [x] Interpréter le métrage…
- [x] Afficher la vidéo modifiée
- [x] Restaurer l'image
- [x] Restaurer toutes les images
- [x] Recharger l'image
- [x] Pixellisation

**Pixellisation**

- [x] Texte
- [x] Forme
- [x] Fond
- [x] Masque vectoriel
- [x] Objet dynamique
- [x] Vidéo
- [x] Style de calque
- [x] Calque
- [x] Tous les calques

**Disposition**

- [x] Premier plan — `Ctrl+Shift+]`
- [x] Rapprocher — `Ctrl+]`
- [x] Eloigner — `Ctrl+[`
- [x] Arrière-plan — `Ctrl+Shift+[`
- [x] Inverser

**Combiner les formes**

- [x] Réunir les formes
- [x] Soustraire la forme du premier plan
- [x] Réunir les formes au niveau du chevauchement
- [x] Soustraire les formes au niveau du chevauchement

- [x] Arrondir les angles…

**Alignement**

- [x] Bords supérieurs
- [x] Centres dans le sens vertical
- [x] Bords inférieurs
- [x] Bords gauches
- [x] Centres dans le sens horizontal
- [x] Bords droits

**Répartition**

- [x] Bords supérieurs
- [x] Centres dans le sens vertical
- [x] Bords inférieurs
- [x] Bords gauches
- [x] Centres dans le sens horizontal
- [x] Bords droits
- [x] Horizontalement
- [x] Verticalement

**Cache**

- [x] Décontamination des couleurs…
- [x] Supprimer la frange…
- [x] Retirer le cache noir
- [x] Retirer le cache blanc

### Menu Texte — 80 commandes

**Panneaux**

- [x] Panneau Caractère
- [x] Panneau Paragraphe
- [x] Panneau Glyphes
- [x] Panneau Styles de caractères
- [x] Panneau Styles de paragraphes

**Lissage**

- [x] Sans
- [x] Net
- [x] Précis
- [x] Fort
- [x] Léger
- [x] Windows LCD
- [x] Windows

**Orientation**

- [x] Horizontale
- [x] Verticale

**OpenType**

- [x] Ligatures standard
- [x] Variantes contextuelles
- [x] Ligatures conditionnelles
- [x] Lettres ornées
- [x] Style ancien
- [x] Variantes stylistiques
- [x] Variantes de titrage
- [x] Ornements
- [x] Ordinaux
- [x] Fractions
- [x] Variantes de justification (grisée et décochée comme dans PhotoCraft)
- [x] Métrique proportionnelle (cochée et grisée, comme dans PhotoCraft : le texte est toujours proportionnel)
- [x] Kana
- [x] Italiques romains
- [x] Japonais 78
- [x] Japonais expert
- [x] Japonais traditionnel

**OpenType › Chiffres**

- [x] Par défaut
- [x] Alignés
- [x] Style ancien
- [x] Proportionnels
- [x] Tabulaires
- [x] Proportionnels alignés
- [x] Tabulaires alignés
- [x] Proportionnels elzéviriens
- [x] Tabulaires elzéviriens

**OpenType › Jeux stylistiques**

- [x] Jeu 1
- [x] Jeu 2
- [x] Jeu 3
- [x] Jeu 4
- [x] Jeu 5
- [x] Jeu 6
- [x] Jeu 7
- [x] Jeu 8
- [x] Jeu 9
- [x] Jeu 10
- [x] Jeu 11
- [x] Jeu 12
- [x] Jeu 13
- [x] Jeu 14
- [x] Jeu 15
- [x] Jeu 16
- [x] Jeu 17
- [x] Jeu 18
- [x] Jeu 19
- [x] Jeu 20
- [x] Créer un tracé de travail
- [x] Convertir en forme
- [x] Pixelliser le calque de texte
- [x] Convertir le texte de point et de paragraphe (libellé selon le calque actif)
- [x] Convertir en texte dynamique › Bloc
- [x] Convertir en texte dynamique › Cercle
- [x] Convertir en texte dynamique › Arche
- [x] Convertir en texte dynamique › Arc
- [x] Déformer le texte…
- [x] Correspondance de police…
- [x] Mettre à jour tous les calques de texte
- [x] Gérer les polices manquantes
- [x] Coller le texte Lorem Ipsum
- [x] Charger les styles de texte par défaut
- [x] Enregistrer les styles de texte par défaut

**Taille de l'aperçu de la police**

- [x] Petite
- [x] Moyenne
- [x] Grande
- [x] Très grande
- [x] Enorme

**Options de langue**

- [x] Fonctionnalités par défaut
- [x] Fonctionnalités d'Asie orientale
- [x] Fonctionnalités du Moyen-Orient
- [x] Compositeur Moyen-Orient et Asie du Sud

### Menu Sélection — 25 commandes

- [x] Tout — `Ctrl+A`
- [x] Désélectionner — `Ctrl+D`
- [x] Resélectionner — `Ctrl+Shift+D`
- [x] Intervertir — `Ctrl+Shift+I`
- [x] Convertir en forme
- [x] Tous les calques — `Ctrl+Alt+A`
- [x] Désélectionner les calques
- [x] Rechercher les calques — `Ctrl+Alt+Shift+F`
- [x] Isoler les calques
- [x] Plage de couleurs…
- [x] Zone de mise au point…
- [x] Sujet
- [x] Ciel
- [x] Sélectionner et masquer…
- [x] Etendre
- [x] Généraliser
- [x] Transformer la sélection
- [x] Mode Masque — `Q`
- [x] Récupérer la sélection…
- [x] Mémoriser la sélection…

**Modifier**

- [x] Cadre…
- [x] Lisser…
- [x] Dilater…
- [x] Contracter…
- [x] Contour progressif… — `Shift+F6`

### Menu Filtre — 75 commandes

- [x] Dernier filtre — `Ctrl+Alt+F`
- [x] Convertir pour les filtres dynamiques
- [x] Galerie de filtres…
- [x] Filtre de développement RAW… — `Ctrl+Shift+A` (développement Camera Raw de PhotoCraft, identique au bit près ;
      sections Lumière, Couleur, Effets, Courbe, Mélangeur de couleurs, Étalonnage des couleurs, Détails, Étalonnage ; Auto,
      Avant, histogramme, annulation, paramètres `.xmp` ; filtre dynamique. Mesures sur l’aperçu réduit, détail jusqu’à 64 Mipixels)
- [x] Grand-angle adaptatif… — `Ctrl+Alt+Shift+A` (PhotoCraft : modèles Auto, Fisheye, Perspective, Sphérique complète,
      focale d'après l'EXIF du fichier, contraintes libres, horizontales ou verticales, maillage qui préserve le contenu ;
      outils Contrainte, Main et Zoom ; sans les outils Contrainte polygonale et Déplacement, absents de PhotoCraft)
- [x] Correction de l'objectif… — `Ctrl+Shift+R`
- [x] Fluidité… — `Ctrl+Shift+X`
- [x] Point de fuite… — `Ctrl+Alt+V` (PhotoCraft : plans en perspective, focale tirée des points de fuite, plans
      détachés d'un bord (Ctrl, profondeur, Alt : angle), grille bleue, jaune ou rouge, Coller l'image du presse-papiers
      sur un plan dans ses proportions réelles, Tampon en perspective (Alt-clic : source, Aligné), Nouveau calque.
      Écart : les plans ne sont pas gardés dans le document d'une ouverture à l'autre, comme dans PhotoCraft)

**Flou**

- [x] Moyenne
- [x] Flou
- [x] Plus flou
- [x] Flou par moyenne…
- [x] Flou gaussien…
- [x] Flou de l'objectif…
- [x] Flou directionnel…
- [x] Flou radial…
- [x] Flou de forme…
- [x] Flou optimisé…
- [x] Flou de surface…

**Galerie d'effets de flou**

- [x] Flou de profondeur de champ…
- [x] Flou de diaphragme…
- [x] Inclinaison-Décalage…
- [x] Flou de tracé…
- [x] Flou de rotation…

**Torsion**

- [x] Dispersion…
- [x] Contraction…
- [x] Coordonnées polaires…
- [x] Ondulation…
- [x] Cisaillement…
- [x] Sphérisation…
- [x] Tourbillon…
- [x] Onde…
- [x] Zigzag…

**Bruit**

- [x] Ajout de bruit…
- [x] Flou intérieur
- [x] Antipoussière…
- [x] Médiane…
- [x] Réduction du bruit…

**Pixellisation**

- [x] Demi-teintes couleur…
- [x] Cristallisation…
- [x] Facettes
- [x] Fragmentation
- [x] Mezzo-tinto…
- [x] Mosaïque…
- [x] Pointillisme…

**Rendu**

- [x] Flamme…
- [x] Cadre photo…
- [x] Arbre…
- [x] Nuages
- [x] Nuages par différence
- [x] Fibres…
- [x] Halo…
- [x] Eclairage…

**Renforcement**

- [x] Renforcement
- [x] Contours plus nets
- [x] Plus net
- [x] Netteté optimisée…
- [x] Accentuation…

**Esthétiques**

- [x] Diffusion…
- [x] Estampage…
- [x] Extrusion…
- [x] Tracé des contours
- [x] Peinture à l'huile…
- [x] Solarisation
- [x] Carrelage…
- [x] Courbes de niveau…
- [x] Soufflerie…

**Vidéo**

- [x] Désentrelacement…
- [x] Couleurs NTSC

**Divers**

- [x] Personnalisé…
- [x] TSL/TSI
- [x] Passe-haut…
- [x] Maximum…
- [x] Minimum…
- [x] Translation…

### Menu Affichage — 81 commandes

**Format d'épreuve**

- [x] Personnalisé…
- [x] Espace de travail CMJN
- [x] Plaque cyan de travail
- [x] Plaque magenta de travail
- [x] Plaque jaune de travail
- [x] Plaque noire de travail
- [x] Plaques CMJ de travail
- [x] RVB Macintosh hérité (Gamma 1.8)
- [x] RVB standard Internet (sRGB)
- [x] RVB moniteur
- [x] Daltonisme - Type protanopie
- [x] Daltonisme - Type deutéranopie
- [x] Couleurs d'épreuve — `Ctrl+Y`
- [x] Couleurs non imprimables — `Ctrl+Shift+Y`
- [x] Correction du format des pixels
- [x] Options d'aperçu 32 bits…
- [x] Zoom avant — `Ctrl+=`
- [x] Zoom arrière — `Ctrl+-`
- [x] Taille écran — `Ctrl+0`
- [x] Ajuster le ou les calques à l'écran
- [x] Ajuster le plan de travail à l'écran
- [x] 100 % — `Ctrl+1`
- [x] 200 %
- [x] Taille d'impression
- [x] Taille réelle
- [x] Symétrie axe horizontal
- [x] Extras — `Ctrl+H`
- [x] Règles — `Ctrl+R`
- [x] Magnétisme — `Ctrl+Shift+;`
- [x] Verrouiller les tranches
- [x] Effacer les tranches
- [x] Aperçu du motif
- [x] Aperçu pixel art

**Format des pixels**

- [x] Format des pixels personnalisé…
- [x] Supprimer le format des pixels…
- [x] Réinitialiser les formats des pixels…
- [x] Carré
- [x] D1/DV NTSC (0,91)
- [x] D1/DV PAL (1,09)
- [x] D1/DV NTSC grand écran (1,21)
- [x] HDV 1080/DVCPRO HD 720 (1,33)
- [x] D1/DV PAL grand écran (1,46)
- [x] DVCPRO HD 1080/HDV 1080 (1,5)
- [x] Anamorphosé 2:1 (2)

**Mode d'affichage**

- [x] Mode d'affichage standard
- [x] Mode plein écran avec barre de menus
- [x] Mode plein écran

**Afficher**

- [x] Contours du calque
- [x] Contours de la sélection
- [x] Tracé cible — `Ctrl+Shift+H`
- [x] Grille — `Ctrl+'`
- [x] Repères — `Ctrl+;`
- [x] Repères de la zone de travail
- [x] Repères de plan de travail
- [x] Noms des plans de travail
- [x] Comptage
- [x] Repères commentés
- [x] Tranches
- [x] Annotations
- [x] Limites des carreaux de l'aperçu du motif
- [x] Filet
- [x] Modifier les épingles
- [x] Tout
- [x] Aucun
- [x] Options d'affichage des extras…

**Magnétisme**

- [x] Repères
- [x] Grille
- [x] Calques
- [x] Tranches
- [x] Limites du document
- [x] Tout
- [x] Sans

**Repères**

- [x] Modifier les repères sélectionnés
- [x] Verrouiller les repères — `Ctrl+Alt+;`
- [x] Effacer les repères
- [x] Effacer les repères sélectionnés
- [x] Effacer les repères du plan de travail sélectionné
- [x] Effacer les repères de la zone de travail
- [x] Nouveau repère…
- [x] Nouvelle disposition de repères…
- [x] Nouveaux repères d'après la forme

### Menu Modules externes — 3 commandes

Entre Affichage et Fenêtre, comme dans Photoshop depuis la version 22 (absent du catalogue de PhotoCraft).

- [ ] Panneau Modules externes (modules UXP : hors de portée)
- [ ] Parcourir les modules externes… (boutique d'Adobe : pas d'équivalent)
- [x] Gérer les modules externes… (liste, activer ou désactiver, installer, désinstaller, afficher le dossier)

### Menu Fenêtre — 64 commandes

**Disposition**

- [x] Tout en mosaïque verticale
- [x] Tout en mosaïque horizontale
- [x] 2 vignettes horizontales
- [x] 2 vignettes verticales
- [x] 3 vignettes horizontales
- [x] 3 vignettes verticales
- [x] 3 vignettes empilées
- [x] 4 vignettes
- [x] 6 vignettes
- [x] Tout regrouper dans des onglets
- [x] Cascade
- [x] Mosaïque
- [x] Fenêtre flottante
- [x] Toutes les fenêtres flottantes
- [x] Faire correspondre le zoom
- [x] Faire correspondre la position
- [x] Faire correspondre la rotation
- [x] Tout faire correspondre
- [x] Nouvelle fenêtre

**Espace de travail**

- [x] Les indispensables
- [x] Photographie
- [x] Peinture
- [x] Pixel art
- [x] Graphisme et Web
- [x] Animation
- [x] Réinitialiser l'espace de travail
- [x] Nouvel espace de travail…
- [x] Supprimer l'espace de travail…
- [x] Raccourcis clavier et menus…
- [x] Verrouiller l'espace de travail
- [x] Actions — `Alt+F9`
- [x] Réglages
- [x] Paramètres de forme — `F5`
- [x] Formes
- [x] Couches
- [x] Caractère
- [x] Styles de caractères
- [x] Source de duplication
- [x] Couleur — `F6`
- [x] Glyphes
- [x] Dégradés
- [x] Histogramme
- [x] Historique
- [x] Informations — `F8`
- [x] Compositions de calques
- [x] Calques — `F7`
- [x] Journal des mesures
- [x] Touches de modification
- [x] Navigation
- [x] Annotations
- [x] Paragraphe
- [x] Styles de paragraphes
- [x] Tracés
- [x] Motifs
- [x] Propriétés
- [x] Formes
- [x] Styles
- [x] Nuancier
- [x] Montage
- [x] Outils prédéfinis
- [x] Options
- [x] Outils
- [x] Barre des tâches contextuelle
- [x] Accueil

## 4. Formats de fichiers

| Format | PhotoCraft | Imagine |
|---|---|---|
| PNG, JPEG, WebP, TIFF, BMP | lecture et écriture | WebP avec libwebp, PNG 8 et 16 bits, JPEG RVB, gris et CMJN, TIFF 8, 16 et 32 bits avec profil ICC. Calques TIFF en RVB, gris, CMJN et Lab (Lab jusqu’à 16 bits). Compression JPEG en lecture et écriture (gris, RVB et CMJN 8 bits) |
| OpenEXR, Radiance HDR | lecture et écriture | lecture et écriture en 32 bits ; EXR : pas de PXR24, B44, DWA ni de couches sous-échantillonnées, une seule partie |
| GIF, ICO, XPM, SVG (pixellisé) | lecture (écriture pour GIF, ICO) | lecture selon les modules Qt installés, écriture GIF et export SVG autonome |
| Format natif à calques | `.pcraft` | `.imagine` : lecture et écriture |
| PSD, PSB | lecture et écriture | lecture et écriture avec calques (écarts ci-dessous) |
| OpenRaster `.ora` | lecture et écriture | lecture et écriture : calques, groupes, modes, verrous ; PNG 8 ou 16 bits (32 bits enregistrés en 16 bits) ; pas de PNG flottant à la lecture (Qt n'en lit pas) |
| Krita `.kra`, `.krz` | lecture | lecture : calques de peinture RVBA et gris 8 et 16 bits, groupes, masques de transparence, modes, profil ; autres espaces : l'image fusionnée seule, sans calques (comme PhotoCraft) |
| GIMP `.xcf`, `.xcf.gz`, `.xcfgz` | lecture | lecture (`core/xcf.h`, craft-xcf de PhotoCraft) : versions 0 à 26, tuiles brutes, RLE et zlib ; RVB, gris et indexé (ouvert en RVB) ; entiers 8 et 16 bits (32 bits ouverts en 16), flottants 16, 32 et 64 bits (ouverts en 32) ; calques, groupes (chemins d'éléments, passe-transmission, repliés), masques, modes, opacité, visibilité, verrous, étiquettes, masques d'écrêtage, couches alpha, sélection, repères, résolution, profil, commentaire ; texte, vectoriel et liés en pixels ; sélection flottante, effets non destructifs et tracés signalés et laissés de côté (comme PhotoCraft) |
| Paint.NET `.pdn` | lecture | lecture (`core/pdn.h`, craft-pdn de PhotoCraft, avec son lecteur NRBF) : PDN3, calques de pixels BVRA 8 bits, noms, visibilité, opacité, modes (champ `blendMode` ou anciennes `UserBlendOps`) ; métadonnées signalées |
| Affinity `.af`, `.afphoto`, `.afdesign`, `.afpub` | lecture | lecture (`core/affinity.h`, craft-affinity de PhotoCraft) : pages, plans de travail, groupes, formes, textes, pixels, masques, images ; effets, huit réglages, flou et bruit ; ouvert dans son mode et sa profondeur ; le reste signalé et laissé de côté ; aperçu PNG si le document ne se lit pas |
| Targa, DDS, FITS, DPX/Cineon, Amiga IFF, Netpbm (PBM/PGM/PPM/PAM/PFM) | lecture et écriture | lecture et écriture, image aplatie (`core/rastercodecs.h`, codecs de PhotoCraft) : Targa 8 bits gris, RVB et RVBA, palettes et RLE (un RVBA s'ouvre en arrière-plan avec la couche « Alpha 1 ») ; DDS BC1 à BC5 et non compressé (8 et 16 bits), lecture BC6H (flottants), BC7 (RVBA), textures cubiques et tableaux DX10 ; FITS 8, 16, 32 et 64 bits entiers ou flottants, extensions IMAGE ; DPX 8, 10, 12 et 16 bits (écrit en 8 ou 16 bits selon le document), Cineon 10 bits ; IFF ILBM et PBM 1 à 8 et 24 plans ; Netpbm P1 à P7 et PFM, 8, 16 et 32 bits, CMJN en PAM |
| QOI, PCX, DICOM | lecture | lecture : QOI RVB et RVBA ; PCX 1 à 8 bits, palettes EGA et VGA, 24 bits ; DICOM sans compression ou RLE (gris et RVB en 8 et 16 bits, YBR_FULL en 8 bits, fichiers à plusieurs images et dossiers), JPEG de base sur 8 bits, JPEG 2000 sur 8 et 16 bits |
| HEIF/HEIC | lecture | lecture de l’image principale avec transparence et profil ICC |
| PDF, Illustrator `.ai` avec PDF | lecture des pages en pixels, écriture | lecture (une page par plan de travail, 16 au plus) et écriture (fond aplati, formes et textes simples du haut en vecteurs, texte sélectionnable) |
| EPS, `.ai` PostScript | lecture | lecture en pixels par un interpréteur PostScript intégré (boîte englobante, fond transparent, sans aperçu TIFF ou WMF) |
| Camera Raw (DNG, NEF, CR2, CR3, ARW, RAF, 3FR…) | partiel | lecture selon les boîtiers pris en charge par LibRaw |
| AVIF | absent de PhotoCraft | lecture de l’image principale, écriture en RVB 8 et 10 bits avec transparence et profil ICC |
| JPEG XL | absent de PhotoCraft | images fixes en gris et RVB, 8, 16 et 32 bits flottants, transparence, profil ICC |
| JPEG 2000 | absent de PhotoCraft | JP2 en lecture et écriture, flux J2K en lecture, gris et RVB, 8 et 16 bits, transparence, profil ICC |
| Filtres Filter Factory : `.8bf` autonomes, réglages `.afs`, `.txt`, `.pff` | absents de PhotoCraft | formules lues et interprétées (Filtre › catégorie) |
| Préréglages | partiel | `.abr` formes, `.asl` styles, `.grd` dégradés, `.aco`/`.act`/`.ase`/`.gpl` nuanciers faits, `.acb` en lecture. `.pat` motifs en lecture et en écriture, `.atn` actions en lecture et en écriture (étapes sans équivalent conservées) |

### Essais Photoshop avec Lutris et Wine

Pour vérifier une mire ou un filtre, utiliser le banc local sans demander de manipulation
dans Photoshop. Il ouvre **une copie du document par session**, exécute `Imagine.jsx` et
enregistre les résultats dans un nouveau dossier. Les originaux et les références Windows
restent dans `~/Public/Imagine-Photoshop-2027{,-Serie-2,-Serie-3}`, respectivement sous
`01-Imagine` et `02-Photoshop`. Ne jamais remplacer une référence Windows par une sortie Wine.

**Configuration validée les 20 et 21 décembre 2026.** Photoshop 2027 (28.1.0), préfixe Lutris
`~/Games/adobe-photoshop-2027`, Wine 64 bits `wine-11.23-gecko-x86_64`, DXVK 2.6.2
et VKD3D 2.14. Dans le profil Lutris de Photoshop uniquement, conserver `wine.overrides.dxcore`
à `disabled` (équivalent Wine `dxcore=`). Sans ce réglage, la fenêtre disparaissait au démarrage
et `sniffer-out.txt` indiquait `kExitException`. Le résultat attendu est `kExitNormal`.

Le banc et le script `scripts/Imagine.jsx` résident sur ce poste dans
`~/.local/share/imagine/validation-photoshop/`, hors du dépôt Git.
Le lanceur copie le préfixe par reflink et utilise Bubblewrap sans réseau, un dossier personnel
temporaire et un bureau Xvfb avec Openbox. Il vérifie la boîte de confirmation de son propre
script avant de la valider avec xdotool. Laisser les avertissements de scripts actifs. La signature
de l’installateur local n’a pas pu être validée. Conserver cette isolation et utiliser des mires
synthétiques. L’interface interactive sous Wine reste peu fiable. Inutile de cliquer sur « Jouer ».

**Choisir l’essai.** Le lanceur dépend de la série. Chacun utilise le script de son propre
dossier `scripts/`. Les lanceurs locaux et le préfixe Lutris ne sont pas livrés avec le dépôt.

| À vérifier | Lanceur ou dossier sous `$outil` | Résultat à contrôler |
| --- | --- | --- |
| Ouverture et réenregistrement simples | `banc retour` | `retour.psd`, `rendu.png` et journal complet |
| Chrome et motifs de demi-teintes | `serie` puis `mesurer` | Cinq retours Windows et 40 rendus |
| Les 47 effets de la galerie | `filtres/banc galerie` deux fois, série 5 | Comparer les deux passages avant d’interpréter un écart |
| Calques TIFF Intel et Macintosh | `mesures/tiff-intel`, `mesures/tiff-reglages`, séries 43 et 44 | Comparer les blocs convertis et le rendu pour RLE et ZIP |
| Tables 3D incorporées | `mesures/tables-3d`, série 45 | Contrôler les six réglages après deux lectures et les douze cas anciens |
| Liens TIFF et réédition depuis un aperçu | `mesures/tiff-liens` et `mesures/relier`, séries 46 et 47 | Vérifier les liens et les placements, puis réenregistrer dans Photoshop |

**Depuis la racine d’Imagine**, lancer la série complète ou l’un des essais ciblés ci-dessous.
Chaque destination doit être nouvelle. Pour mesurer la version de travail, utiliser un dossier
`build` configuré et une bibliothèque `build/libimagine_core.a` à jour. Exécuter d’abord ce
bloc dans Bash. Garder le même terminal pour que les variables restent définies.

```bash
outil="$HOME/.local/share/imagine/validation-photoshop"
corpus="$HOME/Public/Imagine-Photoshop-2027"
test -x "$outil/banc" && test -r "$corpus/01-Imagine/01-Mire.psd"
command -v bwrap Xvfb openbox xdotool xwininfo import magick timeout sha256sum
cmake --build build --target imagine_core measure_gallery
sortie=$(mktemp -d "$PWD/build/essai-photoshop.XXXXXXXX")
git rev-parse HEAD > "$sortie/revision.txt"
git status --short > "$sortie/modifications.txt"
printf 'Résultats dans %s\n' "$sortie"
```

**Essai rapide.** Utiliser une nouvelle destination à chaque passage. Le lanceur doit sortir
avec le code zéro, le rapport finir par `Succes` et les deux fichiers être présents.

```bash
"$outil/banc" retour "$corpus/01-Imagine/01-Mire.psd" "$sortie/lecture" &&
    test -s "$sortie/lecture/retour.psd" &&
    test -s "$sortie/lecture/rendu.png" &&
    tr -d '\r' < "$sortie/lecture/rapport.txt" | tail -n 1 | grep -Fx Succes
```

**En cas d’arrêt de Wine**, conserver le dossier incomplet, en particulier `lancement.log`,
`wine.log`, `rapport.txt`, `entrees.sha256` et l’éventuel `echec.jpg`. Rejouer le même
document dans une nouvelle destination. Pour une longue série, séparer les lots et vérifier
les entrées et le nombre de sorties de chacun. Ne pas mélanger deux essais incomplets.
La comparaison de la série 45 avec `rendu.py` demande NumPy et Pillow.

**Série complète et variantes ciblées**

```bash
# Rejouer les cinq modifications, comparer à Windows et produire les 40 variantes.
"$outil/serie" "$sortie/serie" &&
    "$outil/mesurer" "$sortie/serie/galerie" > "$sortie/mesures.csv"

# Exemples indépendants pour ne rejouer qu’un seul essai.
"$outil/banc" dynamique "$corpus-Serie-3/01-Imagine/03-Chrome-mire.psd" "$sortie/transitions"
"$outil/banc" galerie "$corpus/01-Imagine/01-Mire.psd" "$sortie/variantes"
```

- `dynamique` modifie le filtre existant de l’objet dynamique. Série 2, Chrome passe à Détail 2
  et le motif après Chrome à Taille 9. Série 3, le motif seul passe à Taille 9, Chrome seul à
  Détail 7 et Chrome sur les transitions à Lissage 4. `retour` réenregistre sans modifier le filtre.
  Les deux modes produisent `retour.psd` et `rendu.png`.
- `galerie` repart de la mire RVB originale pour chaque rendu. Les fichiers `chrome-D-L.png`
  couvrent Détail 2 et 7 avec Lissage de 0 à 10. Les fichiers `point-T-C.png`, `ligne-T-C.png`
  et `cercle-T-C.png` couvrent les couples taille/contraste 1/0, 3/5, 5/12, 9/12, 9/30 et 12/50.
- **Vérifier la référence.** La commande `serie` doit réussir. Lire `comparaisons.txt` et les
  `rapport.txt`. ImageMagick compare chaque PNG et l’image fusionnée `retour.psd[0]` au
  `02-Photoshop/*.psd[0]` correspondant. La métrique `AE` doit donner zéro pixel différent sur
  513 × 321. En cas d’échec, consulter `lancement.log`, `wine.log` et, si disponible, `echec.jpg`.
  Un fichier absent ou une ouverture sans recalcul ne valide pas le filtre.
- **Mesurer le moteur d’Imagine.** `mesurer` compile un petit programme lié à la bibliothèque
  locale. Il applique chaque réglage à `original.png` avec `gallery::apply`. Le CSV doit contenir
  40 lignes de données avec l’écart absolu moyen par composante RVB, le maximum sur 255 et le
  nombre de pixels différents. Réutiliser le dossier `galerie` pour comparer deux versions du moteur.
- **Vérifier les calques séparément.** Relire les PSD de `serie/retours`, contrôler les paramètres
  et l’image à l’ouverture, puis forcer le recalcul des filtres dynamiques. Vérifier les réexports
  PSD et PSB avant et après recalcul, directement et via le format Imagine. Voir les contrôles
  locaux dans `build/photocraft-1220/serie3/aller-retour.cpp` et les résultats de la série 4
  dans `build/photocraft-1220/serie4/`. Camera Raw reste à valider séparément.

**Série 5.** Pour classer les 47 filtres, garder les variables du bloc précédent et utiliser une
compilation avec interface et tests. Vérifier que le banc isolé contient bien la version du script
à mesurer. En cas de différence, examiner les deux fichiers avant de mettre à jour la copie locale.

```bash
cmake --build build --target measure_gallery &&
    cmp tools/photoshop_gallery.jsx "$outil/filtres/scripts/Imagine.jsx" &&
    "$outil/filtres/banc" galerie "$corpus/01-Imagine/01-Mire.psd" "$sortie/filtres-a" &&
    "$outil/filtres/banc" galerie "$corpus/01-Imagine/01-Mire.psd" "$sortie/filtres-b" &&
    build/measure_gallery "$sortie/filtres-a" "$sortie/filtres-b" > "$sortie/classement.csv"
```

Le CSV donne la moyenne des écarts absolus entre Imagine et les deux rendus de Photoshop,
par composante RVB sur 255. La colonne `maximum` indique le plus grand écart observé.
`variation_Photoshop` mesure l’écart entre les deux passages de Photoshop et `pixels_variables`
compte les pixels qui ont changé entre eux. Lire en priorité les lignes à zéro pixel variable.

Pour les rendus variables, relancer le comparateur avec les deux mêmes séries.

```bash
build/measure_gallery --textures "$sortie/filtres-a" "$sortie/filtres-b" > "$sortie/textures.csv"
```

Les cinq premières colonnes sont inchangées. Les suivantes comparent les distributions de
tons par canal (distance de Wasserstein sur 255) et le contraste à 1, 4 et 16 pixels. Pour
chaque pas, mesurer l’écart absolu moyen entre pixels dans les deux axes et les deux diagonales.
Comparer les quatre directions séparément avant de moyenner. Chaque paire de colonnes donne
l’écart moyen d’Imagine aux deux références, puis leur variation entre elles. Une case vide
correspond à un pas qui dépasse la mire dans les deux axes. Deux passages ne suffisent pas
pour déterminer la variabilité maximale d’un effet aléatoire.

Le 21 décembre 2026, sur la mire couleur et les deux passages de la série 6, les 18 effets
variables ont été mesurés avec le moteur de `1a18c3c`. Pour les tons, Papier gaufré (74,32),
Réticulation (52,45), Vitrail (41,15) et Effet mosaïque (37,03) présentent les plus grands écarts.
Pour le contraste à un pixel, Craie/Fusain arrive en tête (30,64). La Plume calligraphique
a un écart par pixel de 82,01, mais un écart de contraste à un pixel de 0,64 pour une variation
de 0,65 entre les références. Voir `build/photocraft-1220/serie14/rapport.csv`.

Sur un autre poste de test, placer une copie de la mire RVB 8 bits opaque à un seul calque sous
le nom `Mire.psd` à côté de `tools/photoshop_gallery.jsx`. Lancer le script depuis une session
Photoshop sans document ouvert. Renommer le dossier `rendus` entre les deux passages.

Sur ce poste, les lanceurs complémentaires réutilisent la même isolation. Les deux séries Chrome
ajoutent chacune 45 réglages aux 22 du banc principal. Les styles produisent un PSD et un PNG
pour chaque réglage. Comparer les rendus à 60 % et 18 px aux deux références de la série 2.

```bash
mesures="$outil/mesures"
"$mesures/extra/banc" galerie "$corpus/01-Imagine/01-Mire.psd" "$sortie/chrome-rvb"
"$outil/banc" galerie "$mesures/transitions.png" "$sortie/transitions-22"
"$mesures/extra/banc" galerie "$mesures/transitions.png" "$sortie/transitions-45"
"$mesures/styles/banc" dynamique "$corpus-Serie-2/01-Imagine/03-Masque-vectoriel.psd" "$sortie/masques"
"$mesures/styles/banc" dynamique "$corpus-Serie-2/01-Imagine/04-Style.psb" "$sortie/contours"
"$mesures/grands/banc" dynamique "$corpus-Serie-2/01-Imagine/04-Style.psb" "$sortie/grands-contours"
```

Les résultats locaux du 20 décembre 2026 se trouvent dans `build/photocraft-1220/serie5/`.
Voir `catalogue.csv`, `complet-fin.csv`, `dernier.txt` et `aller-retour.log`.

**Série 6.** Rejouer les 102 réglages sur chacune des trois mires. Le lanceur local
`mesures/esquisses` utilise le même préfixe isolé. Les 14 réglages de Fusain, 26 de Plâtre,
21 de Tampon, 25 de Bas-relief et 16 de Crayon de couleur couvrent les valeurs initiales, les
extrêmes et les huit orientations des deux éclairages. Le dernier nombre du fichier de chaque
relief est le rang du choix dans Imagine. Zéro donne Haut pour Plâtre et Bas pour Bas-relief.

```bash
esquisses="$outil/mesures/esquisses"
"$esquisses/banc" galerie "$corpus/01-Imagine/01-Mire.psd" "$sortie/esquisses-rvb"
"$esquisses/banc" galerie "$outil/mesures/transitions.png" "$sortie/esquisses-transitions"
"$esquisses/banc" galerie "$esquisses/textures.png" "$sortie/esquisses-textures"
for mire in rvb transitions textures
do
    "$esquisses/mesurer" "$sortie/esquisses-$mire" > "$sortie/esquisses-$mire.csv" || break
done
```

Le dossier local `build/photocraft-1220/serie6/` contient `comparaisons.csv` pour les 306 rendus,
`catalogue-affines.csv` pour les 47 filtres et `aller-retour.log` pour les échanges PSD et PSB.
Le 20 décembre 2026, un second passage a reproduit les 102 références RVB au pixel près.
Pour les cinq filtres et l’ancien codage de Bas-relief, Imagine a modifié les réglages et vérifié
les réexports PSD et PSB, directement et via le format Imagine. Photoshop 28.1 sous Wine a relu
les six PSD modifiés et confirmé les nouveaux réglages. Après rétablissement des réglages de
référence dans Photoshop, les six PNG et les six images fusionnées sont identiques aux références
Photoshop (`controle.log`). Ce contrôle vérifie les échanges. Le tableau mesure séparément le
recalcul par Imagine aux réglages initiaux, en écart absolu moyen par composante RVB sur 255.

| Effet | RVB avant | RVB après | Transitions après | Textures après |
|---|---:|---:|---:|---:|
| Fusain | 141,38 | 0,56 | 0,14 | 17,82 |
| Plâtre | 118,85 | 9,32 | 3,42 | 31,65 |
| Tampon | 71,35 | 4,05 | 2,66 | 17,19 |
| Bas-relief | 62,29 | 0,31 | 0,38 | 0,52 |
| Crayon de couleur | 54,40 | 16,12 | 7,56 | 23,95 |

**Série 7.** Le banc local `mesures/contours` couvre 19 réglages de Contour encré, 26 de Néon,
19 de Sumi-e, 24 de Noir/Blanc et 32 de Crayon Conté. Dans les noms des fichiers, `m5` représente
la taille −5 de Néon. Les textures et les éclairages suivent l’ordre des choix dans Imagine.

```bash
contours="$outil/mesures/contours"
"$contours/banc" galerie "$corpus/01-Imagine/01-Mire.psd" "$sortie/contours-rvb"
"$contours/banc" galerie "$outil/mesures/transitions.png" "$sortie/contours-transitions"
"$contours/banc" galerie "$outil/mesures/esquisses/textures.png" "$sortie/contours-textures"
for mire in rvb transitions textures
do
    "$contours/mesurer" "$sortie/contours-$mire" > "$sortie/contours-$mire.csv" || break
done
```

Le 20 décembre 2026, l’écart absolu moyen avec Photoshop 28.1 a diminué pour les 360 comparaisons
avec Imagine 0.28.0. Les chiffres ci-dessous portent sur les réglages initiaux, en niveaux RVB sur 255.
Les autres réglages figurent dans `build/photocraft-1220/serie7/comparaisons.csv`.

| Effet | RVB avant | RVB après | Transitions après | Textures après |
|---|---:|---:|---:|---:|
| Contour encré | 47,25 | 14,87 | 0,41 | 17,34 |
| Néon | 47,17 | 0,15 | 0,16 | 0,13 |
| Sumi-e | 40,39 | 4,56 | 3,64 | 18,05 |
| Noir/Blanc | 39,77 | 2,50 | 1,87 | 6,84 |
| Crayon Conté | 38,29 | 25,00 | 23,62 | 27,78 |

Pour chaque effet, deux PSD dynamiques de Photoshop ont été relus et modifiés dans Imagine.
Le premier utilise le noir et le blanc, le second une encre rouge et un fond bleu, avec une lueur
orange pour Néon. Vérifier les réglages et l’image fusionnée avant et après modification, en PSD
et PSB, en direct et via le format Imagine. Après retour aux réglages initiaux dans Photoshop,
les dix PNG et les dix images fusionnées des PSD correspondent aux références au pixel près.
Voir `aller-retour.log` et `controle.log` dans le même dossier local.

**Série 8.** Le banc local `mesures/peinture` comprend 20 réglages de Fresque, 30 de Photocopie,
22 d’Aquarelle, 31 de Contour postérisé et 25 de Placage de texture.

```bash
peinture="$outil/mesures/peinture"
"$peinture/banc" galerie "$corpus/01-Imagine/01-Mire.psd" "$sortie/peinture-rvb"
"$peinture/banc" galerie "$outil/mesures/transitions.png" "$sortie/peinture-transitions"
"$peinture/banc" galerie "$outil/mesures/esquisses/textures.png" "$sortie/peinture-textures"
for mire in rvb transitions textures
do
    "$peinture/mesurer" "$sortie/peinture-$mire" > "$sortie/peinture-$mire.csv" || break
done
```

Le 20 décembre 2026, sur les 384 comparaisons avec le commit `1cbe335`, 378 écarts diminuent.
Les trois essais sans relief restent identiques. Le placement du grain du grès diffère de la
référence et l’écart augmente de 4,31 à 5,34 niveaux selon la mire. Sur un aplat gris à 126,
l’écart-type du grès passe de 2,14 à 17,78 contre 17,96 dans Photoshop. La corrélation entre deux
pixels voisins d’une ligne passe de 0,18 à 0,66 comme dans Photoshop.

| Effet | RVB avant | RVB après | Transitions après | Textures après |
|---|---:|---:|---:|---:|
| Fresque | 37,42 | 6,10 | 2,48 | 22,25 |
| Photocopie | 36,75 | 0,00 | 0,00 | 0,00 |
| Aquarelle | 29,59 | 5,67 | 1,61 | 22,35 |
| Contour postérisé | 27,44 | 0,97 | 0,41 | 0,77 |
| Placage de texture | 22,72 | 16,40 | 13,46 | 15,08 |

Avec le nouveau relief de toile, Crayon Conté passe de 25,00 à 17,13 sur la mire RVB et de
27,78 à 19,17 sur les textures. Les réglages de grès ont la même limite que Placage de texture.
La rampe supplémentaire confirme Photocopie au pixel près sur les 30 réglages. La rampe sans
noir ni blanc vérifie la mise à l’échelle des tons. Dans `build/photocraft-1220/serie8/`,
`comparaisons.csv` donne les écarts par réglage. `aller-retour.log` et `validation.log` couvrent
dix PSD dynamiques modifiés dans Imagine, relus en PSD et PSB et rétablis dans Photoshop.
Les dix aperçus et les dix images fusionnées retrouvent les pixels d’origine après rétablissement.

**Série 9.** Le banc local `mesures/traits` couvre 33 réglages de Diagonales, 32 de Contour
lumineux, 36 de Pastels, 28 d’Emballage plastique et 36 de Sous-couche.

```bash
traits="$outil/mesures/traits"
"$traits/banc" galerie "$corpus/01-Imagine/01-Mire.psd" "$sortie/traits-rvb"
"$traits/banc" galerie "$outil/mesures/transitions.png" "$sortie/traits-transitions"
"$traits/banc" galerie "$outil/mesures/esquisses/textures.png" "$sortie/traits-textures"
"$traits/banc" galerie "$traits/seuils.png" "$sortie/traits-rampe"
for mire in rvb transitions textures rampe
do
    "$traits/mesurer" "$sortie/traits-$mire" > "$sortie/traits-$mire.csv" || break
done
```

Le 20 décembre 2026, par rapport à `edfc90c`, l’écart RVB moyen au réglage initial sur la mire
couleur passe de 16,15 à 0 pour Diagonales et de 15,26 à 0 pour Contour lumineux. Les 132 rendus
de Diagonales et les 128 de Contour lumineux sont identiques aux PNG de référence, y compris
aux bords. Ce résultat porte sur les mires RVB opaques en 8 bits. Les essais incluent les
longueurs paires, les deux extrêmes de la balance des directions et les deux parités du lissage.

Sur les 660 comparaisons, 656 écarts moyens diminuent. Les quatre essais de Pastels sans
relief et à longueur nulle étaient déjà exacts. Voici l’écart RVB moyen sur 255 avec les réglages
initiaux. Les quatre dernières colonnes donnent les résultats après correction.

| Filtre | RVB avant | RVB | Transitions | Textures | Rampe |
| --- | ---: | ---: | ---: | ---: | ---: |
| Diagonales | 16,15 | 0 | 0 | 0 | 0 |
| Contour lumineux | 15,26 | 0 | 0 | 0 | 0 |
| Emballage plastique | 16,83 | 0,10 | 0,12 | 0,36 | 0,07 |
| Pastels | 21,73 | 7,28 | 4,95 | 11,25 | 5,97 |
| Sous-couche | 12,20 | 5,56 | 5,31 | 13,52 | 7,53 |

Les cinq PSD dynamiques ont été rouverts et modifiés dans Imagine, puis relus en PSD et PSB.
Après rétablissement des réglages dans Photoshop, les cinq aperçus et les cinq images fusionnées
retrouvent les pixels de départ. Voir `comparaisons-final.csv`, `aller-retour.log` et
`validation.log` dans `build/photocraft-1220/serie9`.

**Série 10.** Le banc local `mesures/pinceaux` compare 38 réglages de Contour accentué,
36 de Croisillons, 35 de Couteau à palette, 37 de Barbouillage et 38 de Verre.

```bash
pinceaux="$outil/mesures/pinceaux"
"$pinceaux/banc" galerie "$corpus/01-Imagine/01-Mire.psd" "$sortie/pinceaux-rvb"
"$pinceaux/banc" galerie "$outil/mesures/transitions.png" "$sortie/pinceaux-transitions"
"$pinceaux/banc" galerie "$outil/mesures/esquisses/textures.png" "$sortie/pinceaux-textures"
"$pinceaux/banc" galerie "$outil/mesures/traits/seuils.png" "$sortie/pinceaux-rampe"
for mire in rvb transitions textures rampe
do
    "$pinceaux/mesurer" "$sortie/pinceaux-$mire" > "$sortie/pinceaux-$mire.csv" || break
done
```

Le 20 décembre 2026, sur la mire couleur en RVB 8 bits au réglage initial, l’écart moyen
par rapport à Photoshop passe de 7,05 à 0 pour Contour accentué, de 10,69 à 0 pour Croisillons
et de 9,87 à 0 pour Couteau à palette par rapport à `28c5a8b`. Les 152, 144 et 140 comparaisons
respectives donnent les mêmes pixels, y compris au bord du document. Contour accentué et
Couteau à palette tiennent compte de l’arrondi de la teinte et de la saturation de la galerie.
Croisillons accentue chaque passage avant de tracer le suivant. Couteau à palette tranche
les égalités de fréquence en faveur du ton le plus sombre.

Les trois filtres sont restés éditables après modification dans Imagine et relecture en PSD et
PSB. Après rétablissement des réglages dans Photoshop, les trois aperçus et les trois images
fusionnées concordent au pixel près. Voir `traits.log` et `controle-traits.log`.

Dans `build/photocraft-1220/serie10`, les quatre séries complètes commencent par `images-`.
Le premier essai sous Wine s’est interrompu pendant la mire des transitions. Écarter les
dossiers `refs-` de cet essai. La seconde exécution a terminé les quatre mires avec les
six codes de pinceau explicites. Vérifier `Succes` et les 185 PNG, original compris.

Le 21 décembre, les 148 essais de Barbouillage font passer l’écart moyen de 18,11 à 7,15
sur 255 par rapport à `28c5a8b`. La brosse Simple au réglage initial passe de 10,86 à 0 sur
la mire couleur. Dans Photoshop 28.1 sous Wine, les appels directs `PntD` et la galerie
`GEfc` produisent les mêmes pixels aux tailles 1, 8, 15, 32 et 50, bien que `BrsS` change
dans le PSD. Sur 27 essais, l’écart augmente. La série 15 a identifié la cause. Photoshop
attend `Sz  ` pour Barbouillage. Les essais de cette série 10 à taille variable sont obsolètes.

La mire de coordonnées de Verre code x en rouge, y en vert et x + 3y en bleu, modulo 256.
Elle permet de vérifier où le filtre prélève un pixel et s’il mélange des voisins.

```bash
verre="$outil/mesures/refraction"
"$verre/banc" galerie "$verre/coordonnees.png" "$sortie/refraction"
"$pinceaux/mesurer" "$sortie/refraction" > "$sortie/refraction.csv"
```

Sur une période, à déformation 5, lissage 3 et échelle 100 %, le déplacement quadratique
moyen par axe en pixels vaut 5,21 pour Givré, 7,45 pour Blocs, 4,15 pour Toile et 12,77 pour
Petite lentille. Photoshop donne respectivement 5,27, 7,07, 4,30 et 12,71. Sur la mire RVB,
Petite lentille passe de 16,45 à 5,29 sur 255 et Givré à lissage 15 de 6,16 à 0,38.
Le grain de Givré reste différent. Au réglage initial l’écart passe de 10,36 à 11,82.
Sur les 152 essais, il augmente dans 90 cas. La moyenne générale passe de 28,38 à 27,99.

Les retours de Barbouillage et de Verre complètent les trois précédents. Voir les cinq
contrôles dans `validation.log`, les 69 déformations dans `mesure-verre` et les écarts sur
les quatre mires dans `comparaisons-final.csv` du dossier de la série 10.

**Série 11.** Textures importées, le 21 décembre 2026. Dans `build/photocraft-1220/serie11`,
`verifier` produit cinq effets isolés et une pile des cinq en PSD et PSB. Chaque filtre contient
une tuile de 76 × 53 px. Le script compare le rendu, la pile et l’image fusionnée après passage
par le format Imagine. Le test d’interface `galleryTexture` charge un PSD puis un PNG, vérifie
la taille de la copie et efface les sources avant la relecture des trois formats.

```bash
textures="$PWD/build/photocraft-1220/serie11"
bash "$textures/verifier"
"$outil/banc" retour "$textures/motif-glass.psd" "$sortie/verre"
"$outil/banc" retour "$textures/motif-pile.psb" "$sortie/pile"
for nom in verre pile
do
    "$textures/texture" "$sortie/$nom/retour.psd"
done
```

Sans modification, Photoshop 28.1 conserve la tuile de Verre et les cinq tuiles de la pile.
Les PNG obtenus sont identiques aux aperçus d’Imagine. En ramenant la déformation de 10 à 5
avec `serie10/controle/banc dynamique`, Photoshop conserve `imagineTexture` et le nouveau réglage.
Il recalcule toutefois Verre avec Givré. Le PNG est identique à `serie10/retours/glass.png`.
Dans Imagine, chaque effet relit sa propre tuile. Un bloc incomplet conserve la pile en lecture seule.

**Série 12.** Le 21 décembre 2026, 35 réglages de Découpage et 35 de Pinceau à sec
sur quatre mires, puis sur une mire supplémentaire de coins et de traits de 1 à 16 pixels.
La série complémentaire compare les onze valeurs de détail pour les trois textures et
fait varier la taille du pinceau sur la mire de textures.

```bash
decoupage="$outil/mesures/decoupage"
"$decoupage/banc" galerie "$corpus/01-Imagine/01-Mire.psd" "$sortie/decoupage-rvb"
"$decoupage/banc" galerie "$outil/mesures/transitions.png" "$sortie/decoupage-transitions"
"$decoupage/banc" galerie "$outil/mesures/esquisses/textures.png" "$sortie/decoupage-textures"
"$decoupage/banc" galerie "$outil/mesures/traits/seuils.png" "$sortie/decoupage-rampe"
"$decoupage/banc" galerie "$decoupage/coins.png" "$sortie/decoupage-coins"
"$decoupage/gamme/banc" galerie "$outil/mesures/esquisses/textures.png" "$sortie/decoupage-gamme"
for mire in rvb transitions textures rampe coins gamme
do
    "$decoupage/mesurer" "$sortie/decoupage-$mire" > "$sortie/decoupage-$mire.csv" || break
done
```

Par rapport à `347d334`, sur les quatre premières mires, l’écart RVB moyen sur 255 passe de
14,73 à 11,98 pour Découpage et de 14,68 à 0 pour Pinceau à sec. Pour ce dernier, les 35 essais
sur les coins et les 43 de la série complémentaire sont également identiques au pixel près.
Pour Découpage au réglage initial, l’écart passe de 14,97 à 6,42 sur la mire couleur et de
12,33 à 1,21 sur les transitions. Les pertes les plus fortes concernent les textures à 2/4/2
(+7,44) et la mire couleur à 4/4/1 (+6,64), dans l’ordre niveaux, simplicité et fidélité.

Les deux filtres dynamiques créés dans Photoshop restent modifiables dans Imagine. Relire le
document natif, le PSD et le PSB avant et après le passage de 4 à 7 niveaux pour Découpage et
du détail 8 à 4 pour Pinceau à sec. Dans Photoshop, remettre les valeurs initiales sur les PSD
modifiés. Les deux PNG et les deux composites PSD retrouvent exactement les pixels de départ.

**Série 13.** Le 21 décembre 2026, Scintillement sur cinq mires. Le banc parcourt les
41 valeurs de netteté à la taille 8, huit autres diamètres à la netteté 7 et sept valeurs
de netteté pour chacune des cinq autres brosses à la taille 8.

```bash
brosses="$outil/mesures/scintillement"
"$brosses/banc" galerie "$corpus/01-Imagine/01-Mire.psd" "$sortie/brosses-rvb"
"$brosses/banc" galerie "$outil/mesures/transitions.png" "$sortie/brosses-transitions"
"$brosses/banc" galerie "$outil/mesures/esquisses/textures.png" "$sortie/brosses-textures"
"$brosses/banc" galerie "$outil/mesures/traits/seuils.png" "$sortie/brosses-rampe"
"$brosses/banc" galerie "$outil/mesures/decoupage/coins.png" "$sortie/brosses-coins"
for mire in rvb transitions textures rampe coins
do
    "$brosses/mesurer" "$sortie/brosses-$mire" > "$sortie/brosses-$mire.csv" || break
done
```

Par rapport à `228dd6c`, l’écart RVB moyen de Scintillement à la taille 8 passe de 18,67 à 0
sur 255 pour les 205 essais. Les 175 autres essais à la taille 8 restent identiques. Les 40
rendus Photoshop aux tailles 1, 2, 4, 10, 19, 32, 49 et 50 reproduisent ceux de la taille 8
sous Wine. Sur ces essais, l’écart moyen d’Imagine passe de 24,83 à 16,18. Seule la mire des
textures à la taille 49 se dégrade de 0,09. Les tests de tuiles couvrent les six brosses.
Pour les diamètres différents de 8, utiliser désormais les résultats de la série 15.

**Série 14.** Papier gaufré, le 21 décembre 2026. Le banc principal compare 75 réglages
sur les mêmes cinq mires que la série 13. Le comparateur local ajoute aux écarts par pixel
la distance entre les histogrammes et les trois écarts de contraste du mode `--textures`
de la série 5. Chaque variante dispose ici d’une seule référence.

```bash
papier="$outil/mesures/papier"
rampe="$outil/mesures/traits/seuils.png"
"$papier/banc" galerie "$corpus/01-Imagine/01-Mire.psd" "$sortie/papier-rvb"
"$papier/banc" galerie "$outil/mesures/transitions.png" "$sortie/papier-transitions"
"$papier/banc" galerie "$outil/mesures/esquisses/textures.png" "$sortie/papier-textures"
"$papier/banc" galerie "$rampe" "$sortie/papier-rampe"
"$papier/banc" galerie "$outil/mesures/decoupage/coins.png" "$sortie/papier-coins"
"$papier/gamme/banc" galerie "$rampe" "$sortie/papier-gamme"
"$papier/grains/banc" galerie "$rampe" "$sortie/papier-grains"
"$papier/couleurs/banc" galerie "$rampe" "$sortie/papier-couleurs"
for mire in rvb transitions textures rampe coins gamme grains
do
    "$papier/mesurer" "$sortie/papier-$mire" > "$sortie/papier-$mire.csv" || break
done
"$papier/mesurer-couleurs" "$sortie/papier-couleurs" > "$sortie/papier-couleurs.csv"
```

Par rapport à `57b90db`, les 375 essais des cinq mires passent de 103,83 à 18,47 sur 255 en
écart RVB moyen. Les 140 essais sans grain sont exacts. Sur les 235 essais avec grain, l’écart
des histogrammes passe de 90,59 à 0,09. Les écarts de contraste tombent à 0,08, 0,11 et 0,09
aux pas de 1, 4 et 16 pixels. Ces quatre mesures progressent sur les 375 essais. L’écart par
pixel augmente sur la mire couleur à la balance 0 ou 5 et sur les transitions à grain 20 et
relief 25. À la valeur initiale, l’écart avec Photoshop sur la mire couleur est de 23,00 contre
23,03 entre les deux passages de Photoshop.

Sur la rampe, la gamme et les grains complètent les 51 positions de balance, les 26 de relief
et les 21 de grain. Les 67 essais complémentaires sans grain et les cinq essais sans grain
en couleur reproduisent les PNG de Photoshop. Le filtre dynamique passe du grain 0 à 10 dans
Imagine, puis revient à 0 dans Photoshop. Le format natif, le PSD et le PSB conservent les
réglages et les pixels après chaque sauvegarde dans Imagine. Le PNG et le composite PSD après
réinitialisation dans Photoshop sont identiques au départ.

**Série 15.** Le 21 décembre 2026, reprise des tailles de Barbouillage et des niveaux de
Réticulation. Le code de lecture des actions de PhotoCraft a permis de repérer les champs
à vérifier dans Photoshop. Dans `PntD`, `Sz  ` commande bien la taille. `BrsS` est enregistré
dans le PSD mais ignoré au recalcul. Dans `Rtcl`, le premier plan utilise `BlcL` et le fond
`WhtL`. Les anciens champs `FrgL` et `BckL` restent corrects pour Crayon Conté.

Le banc de la série 5 contient les trois corrections. Les deux nouveaux passages sur la mire
couleur donnent toujours 29 effets fixes et 18 variables. Les bancs historiques des séries 10
et 13 sont conservés pour reproduire le diagnostic. Pour les nouveaux essais, exécuter le bloc
suivant avec les mires de la série 14.

```bash
for nom in diametres reticulation
do
    banc="$outil/mesures/$nom"
    "$banc/banc" galerie "$corpus/01-Imagine/01-Mire.psd" "$sortie/$nom-rvb"
    "$banc/banc" galerie "$outil/mesures/transitions.png" "$sortie/$nom-transitions"
    "$banc/banc" galerie "$outil/mesures/esquisses/textures.png" "$sortie/$nom-textures"
    "$banc/banc" galerie "$outil/mesures/traits/seuils.png" "$sortie/$nom-rampe"
    "$banc/banc" galerie "$outil/mesures/decoupage/coins.png" "$sortie/$nom-coins"
    for mire in rvb transitions textures rampe coins
    do
        "$banc/mesurer" "$sortie/$nom-$mire" > "$sortie/$nom-$mire.csv" || break
    done
done
```

Barbouillage parcourt les 50 diamètres pour Simple à netteté nulle et Scintillement à 7.
Les cinq premières brosses sont aussi mesurées à la netteté 7 avec sept tailles. Pour
le premier passage, prendre les quatre cinquièmes de l’effectif entier avant de choisir
le dernier ton conservé. Cela décale le rang d’une unité pour 19 diamètres. Par rapport à
`3c9d967` mesuré sur ces références corrigées, les 190 écarts disparaissent et les 485
autres rendus restent identiques. Les 675 comparaisons concordent au pixel près.

Sur les deux filtres dynamiques, Imagine passe le diamètre de 8 à 18 et le niveau du premier
plan de 40 à 18. Le document natif, le PSD et le PSB conservent les valeurs et les composites.
Après réinitialisation de ces deux champs dans Photoshop, les PNG et les composites des PSD
retrouvent les pixels de départ. La densité de Réticulation est nulle pour rendre ce contrôle
reproductible. Le corpus de relecture comprend maintenant 120 fichiers.

Pour Réticulation, compléter les cinq mires avec les 256 gris de la mire d’aplats.

```bash
niveaux="$outil/mesures/reticulation"
"$niveaux/densites/banc" galerie "$niveaux/aplats.png" "$sortie/reticulation-aplats"
"$niveaux/mesurer" "$sortie/reticulation-aplats" > "$sortie/reticulation-aplats.csv"
```

Le banc complémentaire couvre les 51 densités et sept paires de niveaux supplémentaires.
Les aplats permettent d’estimer le ton moyen, la dispersion et la corrélation entre grains
voisins. Imagine conserve le même grain au recalcul. Les essais de référence avec les clés
corrigées sont dans `build/photocraft-1220/serie15/niveaux-*`. Écarter les dossiers `images-*`
qui utilisent les anciennes clés de niveau.

Sur les 82 réglages des cinq mires, par rapport à `b369385`, les 410 écarts d’histogrammes
diminuent. Les écarts de contraste à 1, 4 et 16 pixels passent respectivement de 19,66, 26,35
et 26,75 à 1,70, 2,20 et 1,65. L’écart par pixel passe de 74,43 à 44,08. Il augmente dans
18 cas, surtout sur la mire couleur à la densité 25 et aux niveaux 0 et 25 (+10,83).
Au réglage initial sur cette même mire, il reste de 54,44 contre une variation de 50,31
entre les deux références. À densité nulle, les 50 essais passent de 73,00 à 10,10.

**Série 16.** Le 21 décembre 2026, 57 réglages de Vitrail, 56 de Patchwork et 53 d’Effet
mosaïque sur cinq mires. Trois aplats supplémentaires isolent l’éclairage et les joints.

```bash
banc="$outil/mesures/mosaiques"
"$banc/banc" galerie "$corpus/01-Imagine/01-Mire.psd" "$sortie/mosaiques-rvb"
"$banc/banc" galerie "$outil/mesures/transitions.png" "$sortie/mosaiques-transitions"
"$banc/banc" galerie "$outil/mesures/esquisses/textures.png" "$sortie/mosaiques-textures"
"$banc/banc" galerie "$outil/mesures/traits/seuils.png" "$sortie/mosaiques-rampe"
"$banc/banc" galerie "$outil/mesures/decoupage/coins.png" "$sortie/mosaiques-coins"
for gris in 0 128 255
do
    "$banc/banc" galerie "$banc/gris-$gris.png" "$sortie/mosaiques-$gris"
done
"$banc/vitrail/banc" galerie "$banc/gris-255.png" "$sortie/mosaiques-vitrail"
"$banc/joints/banc" galerie "$banc/gris-255.png" "$sortie/mosaiques-joints"
for mire in rvb transitions textures rampe coins 0 128 255 vitrail joints
do
    "$banc/mesurer" "$sortie/mosaiques-$mire" > "$sortie/mosaiques-$mire.csv" || break
done
```

Vitrail, par rapport à `599a6a6`. Sur les cinq mires, l’écart moyen des histogrammes passe
de 33,72 à 10,58 sur 255. Les écarts de contraste à 1, 4 et 16 pixels passent de 4,07, 12,86
et 16,82 à 0,77, 1,83 et 3,29. L’écart par pixel passe de 61,27 à 53,66 mais augmente dans
86 cas. Sur les 20 histogrammes en retrait, neuf sont à la taille 50 et sept à la taille 35.
À 50, une seule cellule peut prendre la couleur de toute la mire. Au réglage initial sur la
mire couleur, l’écart des histogrammes passe de 40,81 à 2,66. Sur les 108 variantes sur fond
blanc sans éclairage, il passe de 42,49 à 2,12. Les 35 essais complémentaires couvrent les
20 épaisseurs de joint et les 15 dernières tailles de cellule.

Patchwork, par rapport à `cdeebe6`. Sur les cinq mires et les 56 réglages, l’écart par pixel
passe de 57,21 à 16,24 et celui des histogrammes de 33,20 à 2,35 sur 255. Les 280 résultats
progressent pour ces deux mesures. Aux distances de 1, 4 et 16 pixels, les écarts de contraste
passent de 9,63, 20,45 et 14,76 à 2,33, 3,71 et 2,05. Ils augmentent respectivement dans 14,
8 et 5 cas. La plus petite taille garde le plus d’écart. La variation de hauteur des carrés
est calculée par Imagine et reste stable quand on se déplace dans l’image.

Effet mosaïque, par rapport à `00880f6`. Sur les cinq mires et les 53 réglages, l’écart moyen
des histogrammes baisse pour chaque essai, de 35,86 à 0,56 sur 255 en moyenne. Les différences
de contraste à 1, 4 et 16 pixels passent de 7,51, 12,97 et 13,93 à 0,49, 0,81 et 0,65. Deux
essais reculent à 16 pixels. L’écart par pixel passe de 50,60 à 21,02 et augmente dans neuf
cas, notamment avec de petits carreaux et des joints fins et sombres. Sur la mire couleur
au réglage initial, il vaut 24,92 contre 24,10 entre deux rendus de Photoshop. Les joints
sont dessinés par Imagine et restent en place à chaque recalcul.

Les trois filtres dynamiques ont été relus et modifiés dans Imagine. Les contrôles portent
sur la taille de Vitrail (10 à 5), de Patchwork (4 à 8) et d’Effet mosaïque (12 à 20).
Photoshop a confirmé les trois nouvelles valeurs dans les PSD. Après réinitialisation, chaque
PNG correspond à son propre composite PSD. La position des motifs varie au recalcul.

**Série 17.** Le 21 décembre 2026, 76 réglages de Craie/Fusain, 79 de Lueur diffuse et
78 de Grain photo sur cinq mires. Les 256 gris, le dessin en couleur et les aplats unis
servent à vérifier séparément les seuils, le grain et la couleur du papier.

```bash
banc="$outil/mesures/craie"
"$banc/banc" galerie "$corpus/01-Imagine/01-Mire.psd" "$sortie/craie-rvb"
"$banc/banc" galerie "$outil/mesures/transitions.png" "$sortie/craie-transitions"
"$banc/banc" galerie "$outil/mesures/esquisses/textures.png" "$sortie/craie-textures"
"$banc/banc" galerie "$outil/mesures/traits/seuils.png" "$sortie/craie-rampe"
"$banc/banc" galerie "$outil/mesures/decoupage/coins.png" "$sortie/craie-coins"
for mire in rvb transitions textures rampe coins
do
    "$banc/mesurer" "$sortie/craie-$mire" > "$sortie/craie-$mire.csv" || break
done
for test in aplats couleurs
do
    "$banc/$test/banc" galerie "$banc/aplats.png" "$sortie/craie-$test"
done
for gris in 0 128 255
do
    "$banc/gris/banc" galerie "$outil/mesures/mosaiques/gris-$gris.png" "$sortie/craie-$gris"
done
```

Craie/Fusain, par rapport à `b7231d0`. Sur les 380 comparaisons, l’écart moyen par pixel
passe de 52,77 à 8,01 et celui des histogrammes de 34,80 à 1,41 sur 255. Les deux mesures
progressent pour chaque essai. Les écarts de contraste à 1, 4 et 16 pixels passent de 24,59,
29,15 et 25,72 à 1,24, 1,19 et 0,53. Deux cas reculent à 1 pixel et quatre à 4 pixels.
La craie et le fusain suivent des diagonales opposées. La position des traits et leur
étalement sur les textures fines diffèrent encore.

Grain photo, par rapport à `0a3b869`. Les 125 essais sans grain sont identiques au pixel
près. Sur les 265 essais avec grain, l’écart moyen des histogrammes passe de 24,18 à 0,12
sur 255 et l’écart par pixel de 34,76 à 18,64. Trois écarts par pixel augmentent avec une
intensité de 1 et une zone de lumière de 0. Sur la mire couleur au réglage initial, l’écart
par pixel est de 9,29 contre 9,27 entre deux rendus de Photoshop.

Lueur diffuse, par rapport à `9dcc583`. L’écart par pixel passe de 34,02 à 7,21 et celui
des histogrammes de 30,06 à 0,06 sur 255. Les 125 rendus sans grain sont identiques au pixel
près. Sur les 270 rendus avec grain, tous progressent pour les histogrammes et les trois
contrastes. Onze écarts par pixel augmentent, notamment quand l’intensité de la lueur est nulle.
La seconde passe lit la première jusqu’à 12 pixels au-delà du bord du document. La couleur
d’origine et celle du fond sont arrondies séparément avant addition. Les 25 essais sans grain
avec un fond bleu-vert (20, 180, 210) confirment cet arrondi.

Les trois filtres dynamiques ont été modifiés dans Imagine, puis relus en .imagine, PSD et
PSB. Photoshop a confirmé dans les PSD la pression de Craie/Fusain (1 à 5), l’atténuation de
Lueur diffuse (15 à 7) et la zone de lumière de Grain photo (0 à 10). Les trois PNG issus de
la réinitialisation correspondent aux composites des PSD réenregistrés par Photoshop.

**Complément de la série 17.** Sur les quatre premières mires, 66 réglages de Grain photo
et 79 de Lueur diffuse. Les séries se recoupent, les totaux se lisent séparément. Sur la mire
des textures, Photoshop sous Wine s’est arrêté avant la fin de la série commune. Le journal
est conservé dans `build/photocraft-1220/serie17/tentative-textures`. La reprise en deux
sessions neuves a produit tous les rendus. Les deux originaux ont les mêmes pixels.

```bash
for mire in rvb transitions rampe textures
do
    for filtre in film-seul lueur-seule
    do
        cible="$sortie/$filtre-$mire"
        "$banc/$filtre/banc" galerie "$sortie/craie-$mire/original.png" "$cible" || break 2
        "$banc/mesurer" "$cible" > "$cible.csv" || break 2
    done
done
```

Grain photo. Les 184 essais sans grain du complément sont identiques au pixel près. Les 80
essais avec grain progressent pour les histogrammes, les trois contrastes et l’écart par pixel.

Lueur diffuse. Les 276 rendus sans grain du complément sont identiques au pixel près.
Les 40 rendus avec grain progressent sur les cinq mesures.

**Série 18.** Vitrail sur les grands documents. Les cinq images blanches vont de 800 × 600 à
2 501 × 1 709, dont une en portrait de 1 333 × 2 111. Chaque série couvre 18 réglages, dont
les tailles 41 à 50 avec un joint de 4 sans lumière. Le décompte retient les zones connexes
de plus de 80 pixels au-dessus de 128 sur les fonds blancs. Les deux mires en couleur sont
traitées deux fois dans des sessions distinctes.

```bash
banc="$outil/mesures/mosaiques/grands"
for mire in large-blanc haut-blanc blanc-800 blanc-1280 blanc-1920 large-couleur haut-couleur large-couleur2 haut-couleur2
do
    cible="$sortie/vitrail-$mire"
    "$banc/banc" galerie "$banc/${mire%2}.png" "$cible" || break
    "$banc/mesurer" "$cible" > "$cible.csv" || break
done
```

Par rapport à `300f5c5`, l’écart relatif moyen du nombre de cellules passe de 22,38 % à 4,66 %
sur les 50 décomptes. Il baisse à chacune des cinq dimensions. Les 65 essais sur fond blanc
au-delà de la taille 40 passent de 0,70 à 0,49 sur 255 pour les histogrammes, avec 21 reculs.
Les 52 essais en couleur passent de 11,75 à 11,03, avec 28 reculs. Les différences de contraste
à 1, 4 et 16 pixels passent de 0,21, 0,60 et 0,84 à 0,07, 0,29 et 0,48. La position des cellules
change encore les couleurs prélevées. Sur ces grandes mires, deux passages de Photoshop
diffèrent déjà de 10,63 sur 255 pour les histogrammes. Les tailles jusqu’à 40 sont inchangées.

Sur les petites mires de la série 16, les cinq séries en couleur restent identiques aux
résultats précédents. Sur le fond blanc de 640 × 480, au-delà de la taille 40, l’écart moyen
des histogrammes augmente de 0,77 à 1,04 sur les 24 variantes et de 0,66 à 0,95 sur les dix
tailles avec un joint de 4. Le nombre de morceaux et le contraste des joints peuvent encore
différer, surtout quand il ne reste que quelques cellules.

**Série 19.** Contour encré et Sumi-e. Le banc local reprend les cinq mires de la série 17,
deux mires couleur de 31 × 23 et 20 × 20 pixels et une marche grise de 64 × 1 pixel. Deux
mires de gris supplémentaires isolent les seuils dans les dégradés, les aplats et le bruit.
La dernière mire contient des traits de différentes pentes et des plages de points aléatoires.

```bash
banc="$outil/mesures/encres"
for mire in rvb transitions textures rampe coins temoin carre marche seuils gris obliques
do
    lanceur="$banc/banc"
    source="$banc/$mire.png"
    case "$mire" in
        rvb|transitions|textures|rampe|coins) source="$sortie/craie-$mire/original.png" ;;
        seuils|gris|obliques) lanceur="$banc/seuil/banc" ;;
    esac
    cible="$sortie/encres-$mire"
    "$lanceur" galerie "$source" "$cible" || break
    "$banc/mesurer" "$cible" > "$cible.csv" || break
done
```

Contour encré, par rapport à `2584c2e`. L’écart moyen par canal passe de 10,47 à zéro sur
les 230 rendus principaux. Les 138 rendus des trois petites images et les 14 essais sur gris
correspondent aussi au pixel près. Le choix de la diagonale dépend de l’étendue des gris
sur 3 × 3 pixels, lissée sur 3 × 3. La couronne extérieure intervient dans le lissage avant
de prolonger le masque jusqu’au bord de l’accentuation. Les seuils de noir et de blanc
retirent chacun un nombre entier de pixels à leur extrémité de l’histogramme. Les 297 rendus
de Diagonales sur les neuf mires de la série 9 restent identiques à ceux de Photoshop.

Sumi-e, par rapport à `7e3d856`. L’écart moyen par canal passe de 10,66 à zéro sur les
275 rendus principaux. Les 165 rendus des trois petites images et les 24 sur les mires de gris
et de traits obliques sont exacts. La pression dépend du trait avant correction du contraste.
Elle agit entre deux lissages, avec deux changements de pente aux positions 5 et 7. Le retour
du pinceau suit l’autre diagonale. La couleur est celle de la source moyennée sur 15 × 15.
Les 210 rendus de Couteau à palette sur les six mires de la série 10 restent exacts.

Les PSD dynamiques de la série 7 ont été modifiés dans Imagine. La longueur de Contour encré
passe de 4 à 17 et la pression de Sumi-e de 2 à 7. Les deux fichiers conservent leurs réglages
et leur rendu en .imagine, PSD et PSB, avant et après modification. Le banc local
`encres/controle/banc` en mode `dynamique` vérifie les valeurs modifiées dans Photoshop, puis
rétablit les valeurs d’origine. Les PNG correspondent aux composites des PSD réenregistrés et
aux deux rendus initiaux de Photoshop.

**Série 20.** Plâtre et Tampon. Les cinq mires de la série 17 et les trois petites images
de la série 19 reçoivent chacune 52 réglages de Plâtre et 63 de Tampon. Les deux mires de
formes isolent les bandes, les cercles, les angles et les pentes proches de zéro. La dernière
est aussi traitée avec une encre rose (240, 32, 100) et un fond bleu-vert (20, 180, 210).

```bash
banc="$outil/mesures/biseaux"
for mire in rvb transitions textures rampe coins temoin carre marche biseau pentes couleurs encrage
do
    lanceur="$banc/banc"
    mesure="$banc/mesurer"
    source="$banc/$mire.png"
    case "$mire" in
        rvb|transitions|textures|rampe|coins) source="$sortie/craie-$mire/original.png" ;;
        temoin|carre|marche) source="$outil/mesures/encres/$mire.png" ;;
        biseau|pentes) lanceur="$banc/formes/banc" ;;
        encrage) lanceur="$banc/seuil/banc" ;;
        couleurs) source="$banc/pentes.png"
            lanceur="$banc/couleurs/banc"
            mesure="$banc/mesurer-couleurs" ;;
    esac
    cible="$sortie/biseaux-$mire"
    "$lanceur" galerie "$source" "$cible" || break
    "$mesure" "$cible" > "$cible.csv" || break
done
```

Plâtre, par rapport à `4701800`. L’écart moyen par canal passe de 9,25 à zéro sur les 260
rendus principaux. Les 156 rendus des petites images et les 48 essais sur les formes, dont
16 en couleur, sont aussi identiques au pixel près. Le contour s’étend d’un pixel vers la
droite et le bas. Chaque axe de l’éclairage fait au moins 255 intervalles. La projection
de la pente est lissée avant de réunir les deux axes. À la balance 50, le seuil est 254.
Les contributions de l’encre et du papier sont arrondies séparément. Les 39 essais de Lueur
diffuse sur fond coloré de la série 17 conservent leurs mesures précédentes.

La lumière du PSD dynamique de la série 6 passe de droite à bas droite. La relecture
en .imagine, PSD et PSB conserve le rendu et le réglage. Après réinitialisation dans
Photoshop, le PNG correspond à l’original et au composite du PSD réenregistré.

Tampon, par rapport à `96d2d2d`. L’écart moyen par canal passe de 8,15 à zéro sur les 315
rendus principaux. Les 189 rendus des petites images, les 78 essais sur les formes et les 51
positions de la balance sur la mire d’encrage sont identiques au pixel près. La mire couvre
les 256 gris, des marches de différentes hauteurs, des points isolés et des traits fins.
Un gris égal au seuil reste blanc. Après deux lissages de 11 × 11, l’encre renforce le côté
sombre des ruptures de ton. Le cinquième gris le plus sombre dans un carré de 5 × 5 détermine
la marque. Deux lissages de la largeur choisie précèdent la mise en couleur. La relecture
du filtre dynamique de la série 6 avant et après le passage de la balance de 25 à 30
conserve les réglages et le rendu en .imagine, PSD et PSB. Photoshop relit la nouvelle
balance. Après retour à 25, le PNG et le composite du PSD réenregistré correspondent
au rendu initial.

**Série 21.** Bas-relief et Emballage plastique. Les cinq mires de la série 17, le témoin
et le carré de la série 19 et les pentes de la série 20 reçoivent chacun 54 réglages par
filtre. La mire de pentes reçoit aussi 16 éclairages de Bas-relief en couleur avec le premier
plan et l’arrière-plan de la série 20. Sur la ligne de 64 × 1 pixel, lancer uniquement
Bas-relief. Photoshop 28.1 sous Wine s’est arrêté sur une division par zéro au premier
Emballage plastique. Les 54 PNG de Bas-relief déjà produits sont exploitables.

```bash
banc="$outil/mesures/reliefs"
for mire in rvb transitions textures rampe coins temoin carre marche pentes couleurs
do
    lanceur="$banc/banc"
    mesure="$banc/mesurer"
    source="$sortie/craie-$mire/original.png"
    case "$mire" in
        temoin|carre) source="$outil/mesures/encres/$mire.png" ;;
        marche) source="$outil/mesures/encres/marche.png"
            lanceur="$banc/ligne/banc" ;;
        pentes) source="$outil/mesures/biseaux/pentes.png" ;;
        couleurs) source="$outil/mesures/biseaux/pentes.png"
            lanceur="$banc/couleurs/banc"
            mesure="$banc/mesurer-couleurs" ;;
    esac
    cible="$sortie/reliefs-$mire"
    "$lanceur" galerie "$source" "$cible" || break
    "$mesure" "$cible" > "$cible.csv" || break
done
```

Par rapport à `754a0b2`, l’écart moyen par canal sur les cinq grandes mires passe de
0,47 à zéro pour Bas-relief et de 0,17 à zéro pour Emballage plastique. Les 502 rendus
de Bas-relief et les 432 d’Emballage plastique correspondent à Photoshop au pixel près.
Les 416 rendus de Plâtre des cinq grandes et des trois petites mires restent identiques.
Imagine teste aussi Emballage plastique sur une ligne, une colonne et un pixel, sans
comparaison avec Photoshop pour ces trois cas.

Les trois filtres projettent et lissent chaque axe avant de réunir les coordonnées.
Une pente qui atteint le bout de l’axe revient au début. Les deux reliefs utilisent
au moins 255 intervalles par axe. Emballage plastique emploie les dimensions du document,
puis calcule la luminosité et l’opacité du reflet en deux étapes entières.

Dans les filtres dynamiques des séries 6 et 9, la lumière passe de droite à bas droite
et l’intensité du reflet de 15 à 6. Les réglages et le rendu sont conservés en .imagine,
PSD et PSB. Photoshop relit les changements. Après réinitialisation, les deux PNG sont
identiques aux originaux et aux composites des PSD réenregistrés.

**Série 22.** Fusain et Crayon de couleur. Les cinq grandes mires de la série 17 reçoivent
60 réglages de Fusain et 70 de Crayon de couleur. Les sept mires complémentaires couvrent
les diagonales, les croisements, les petites images, le bruit et des marches d’un seul niveau.
La mire de bandes alterne des traits clairs et sombres à différentes fréquences.

```bash
banc="$outil/mesures/crayons"
for test in rvb transitions textures rampe coins gris seuils obliques temoin carre biseau encrage \
            pression-gris pression-seuils pression-encrage pression-transitions pression-bandes gamme couleurs
do
    mire=${test#pression-}
    mesure="$banc/mesurer"
    case "$mire" in
        rvb|transitions|textures|rampe|coins) source="$sortie/craie-$mire/original.png" ;;
        biseau|encrage) source="$outil/mesures/biseaux/$mire.png" ;;
        bandes) source="$banc/bandes.png" ;;
        gamme|couleurs) source="$sortie/craie-textures/original.png" ;;
        *) source="$outil/mesures/encres/$mire.png" ;;
    esac
    case "$test" in
        rvb|transitions|textures|rampe|coins) lanceur="$banc/banc" ;;
        pression-*) lanceur="$banc/humidite/banc" ;;
        gamme) lanceur="$banc/gamme/banc" ;;
        couleurs) lanceur="$banc/couleurs/banc"
            mesure="$banc/mesurer-couleurs" ;;
        *) lanceur="$banc/mottes/banc" ;;
    esac
    cible="$sortie/crayons-$test"
    "$lanceur" galerie "$source" "$cible" || break
    "$mesure" "$cible" > "$cible.csv" || break
done
```

Par rapport à `2f835a1`, l’écart moyen par canal sur les cinq grandes mires passe de
14,70 à zéro pour Fusain et de 16,95 à zéro pour Crayon de couleur. Les 600 rendus
de Fusain et les 682 de Crayon de couleur sont identiques au pixel près. Ces nombres
incluent les 101 positions de la balance, 50 combinaisons supplémentaires de détail
et de balance, 16 essais en couleur et 220 comparaisons de pression sur cinq mires.
Les 505 contrôles de Contour encré et de Sumi-e sur les cinq grandes mires restent exacts.

Les références Photoshop sont en RVB 8 bits. Dans Imagine, les documents 16 et 32 bits
gardent les nuances du pigment pendant le mélange, le lissage, le classement des deux
diagonales et l’accentuation. Deux damiers séparés d’un quart de niveau sur 255 donnent
le même rendu en 8 bits et restent distincts en profondeur native. Le test d’interface
couvre aussi le CMJN, Lab et les niveaux de gris en 16 bits.

Le huitième dépôt le plus fort d’une diagonale de 9 × 3 pixels fixe la pression.
Le mélange du papier et du pigment précède le lissage sur 3 × 3 et les deux traits
de quinze lignes. Le crayon arrondit le lissage et le fusain le tronque. Pour Fusain,
le noir passe de 50 à 123 selon la balance. Les six niveaux de détail étendent la
plage de gris de 5, 15, 25, 35, 50 ou 65 niveaux, sans dépasser le gris 128 du papier.

Sur les objets dynamiques de la série 6, l’épaisseur du fusain passe de 3 à 5 et la
largeur du crayon de 4 à 8. Les réglages et le rendu sont conservés en .imagine, PSD
et PSB. Photoshop relit les changements. Après retour aux réglages initiaux, le rendu
est identique au PNG d’origine et au composite du PSD réenregistré pour les deux filtres.

**Séries 23 et 24.** Chrome et Motif de demi-teintes sur les cinq grandes mires de la série 17,
le témoin et le carré de la série 19 et les pentes de la série 20. Pour Chrome, chaque image
reçoit les 121 combinaisons de Détail et Lissage. Pour les demi-teintes, les douze tailles
et les trois motifs sont mesurés aux contrastes 0, 5, 12 et 50. À la taille 9, la mire RVB
reçoit aussi les 51 contrastes pour chaque motif. Les 27 essais en couleur reprennent les
couleurs de la série 20. Neuf essais sur le gris uniforme 128 vérifient les profils des motifs.

```bash
banc="$outil/mesures/reflets"
for essai in chrome trame
do
    lanceur="$banc/banc"
    if test "$essai" = trame
    then
        lanceur="$banc/variantes/banc"
    fi
    for mire in rvb transitions textures rampe coins temoin carre pentes
    do
        case "$mire" in
            temoin|carre) source="$outil/mesures/encres/$mire.png" ;;
            pentes) source="$outil/mesures/biseaux/pentes.png" ;;
            *) source="$sortie/craie-$mire/original.png" ;;
        esac
        cible="$sortie/reflets-$essai-$mire"
        "$lanceur" galerie "$source" "$cible" || break 2
        "$banc/mesurer" "$cible" > "$cible.csv" || break 2
    done
done
for essai in gamme couleurs uni-banc
do
    source="$sortie/craie-rvb/original.png"
    mesure="$banc/mesurer"
    case "$essai" in
        couleurs) mesure="$banc/mesurer-couleurs" ;;
        uni-banc) source="$banc/uni.png" ;;
    esac
    cible="$sortie/reflets-$essai"
    "$banc/$essai/banc" galerie "$source" "$cible" || break
    "$mesure" "$cible" > "$cible.csv" || break
done
```

Par rapport à `eb5533d`, l’écart moyen par canal sur les cinq grandes mires passe de
21,38 à zéro pour Chrome et de 3,93 à zéro pour Motif de demi-teintes. Les 968 rendus
de Chrome et les 1 341 de Motif de demi-teintes correspondent à Photoshop au pixel près.

Chrome prolonge le gris déjà lissé avant de mesurer les pentes. Chaque axe se projette
séparément, puis deux lissages des coordonnées précèdent la lecture du gris réfléchi.
La trame continue dans la marge du document. Sur un fond blanc, les deux plages valent
40 et 84 avant lissage. Les seuils de contraste sont pris sur toute la trame visible.
Sur l’aplat 64 × 48, les deux tons mesurés en (15, 9) et (22, 9) passent de 35 et 197
à 40 et 228 quand le contraste passe de 0 à 12. L’histogramme de cet aplat est dissymétrique.

Les cinq PSD réenregistrés dans Photoshop des séries 2 et 3 gardent leurs réglages et leur
rendu à la relecture en .imagine, PSD et PSB, avant et après recalcul. L’écart maximal
après recalcul tombe à zéro pour chacun. Il atteignait 88 sur la pile Chrome puis points
et 255 sur les transitions de Chrome.

**Série 25.** Aquarelle et Fresque. Les cinq grandes mires de la série 17 et les cinq
mires de la série 19 reçoivent chacune 63 réglages d’Aquarelle et 50 de Fresque. Les
bandes, les formes sur fond gris et les variations d’un niveau isolent les détails fins.
Le témoin et le carré passent aussi par les 14 détails d’Aquarelle avec les trois textures,
ombres à zéro, et 48 réglages de Fresque. Deux autres mires de 59 réglages de Fresque
isolent les pentes, les impulsions et les diagonales. Le noir et le blanc couvrent chacun
au moins un quart de ces deux mires afin de neutraliser la correction de contraste.
Certaines combinaisons sont vérifiées dans deux sessions distinctes.

```bash
banc="$outil/mesures/lavis"
for essai in gamme formes extras variations
do
    lanceur="$banc/banc"
    mires="rvb transitions textures rampe coins temoin carre gris seuils obliques"
    case "$essai" in
        formes) lanceur="$banc/formes/banc"; mires="fond bandes dependance" ;;
        extras) lanceur="$banc/extras/banc"; mires="temoin carre" ;;
        variations) lanceur="$banc/variations/banc"; mires="pigment nuance" ;;
    esac
    for mire in $mires
    do
        case "$mire" in
            temoin|carre|gris|seuils|obliques) source="$outil/mesures/encres/$mire.png" ;;
            fond|bandes|dependance|pigment|nuance) source="$banc/$mire.png" ;;
            *) source="$sortie/craie-$mire/original.png" ;;
        esac
        cible="$sortie/lavis-$essai-$mire"
        "$lanceur" galerie "$source" "$cible" || break 2
        "$banc/mesurer" "$cible" > "$cible.csv" || break 2
    done
done
```

Aquarelle reprend le dépôt de Pinceau à sec sur deux couronnes de plus, avec un carré de
7 pixels pour choisir le côté clair ou sombre. À détail maximal, le dépôt tient sur 2 × 2.
La valeur perd deux fois l’écart entre le minimum et le maximum locaux, puis le deuxième
ton le plus clair sur neuf fixe l’ombre. Le point blanc écarte 1 % des pixels et le point
noir avance de huit centiles par cran. La teinte vient du dépôt.

Sur les cinq grandes mires, l’écart moyen par canal d’Aquarelle passe de 8,68 sur 255
dans `8cfebed` à zéro. Les 774 comparaisons RVB 8 bits et les 218 contrôles de Pinceau
à sec correspondent à Photoshop au pixel près. Le PSD dynamique de la série 8 conserve
son rendu en .imagine, PSD et PSB après passage des ombres de 1 à 5. Le retour à 1
dans Photoshop retrouve l’image initiale.

Fresque accentue les écarts avec les quatre voisins directs et retient le minimum sur
2 × 2 pixels. Les deux seuils de contraste écartent chacun 20 % des valeurs de la partie
visible. Le lissage sur 5 × 5 précède le dépôt de Pinceau à sec. Seule la valeur change,
la teinte et la saturation proviennent du pixel d’origine. L’écart moyen par canal sur
les cinq grandes mires passe de 14,25 sur 255 dans `447c1b5` à zéro. Les 750 rendus RVB
8 bits sont identiques au pixel près, y compris les coins du carré de 20 × 20.
Le PSD dynamique de la série 8 conserve le détail réglé à 4 en .imagine, PSD et PSB.
En revenant à 8 dans Photoshop, le PNG et le composite retrouvent l’image initiale.

**Série 26.** Réticulation sans grain. Les cinq mires de la série 17 reçoivent chacune
81 couples de niveaux à densité nulle. L’essai des textures s’est interrompu pendant
la partie avec grain dans Photoshop sous Wine. Journal dans `serie26/tentative-textures`.
Les deux demi-séries ont abouti séparément sur la même source, vérifiée au pixel près.

```bash
banc="$outil/mesures/reticulation-contours"
for lot in gamme gamme1 gamme2 formes zero papier-banc couleurs
do
    lanceur="$banc/$lot/banc"
    mesure="$banc/mesurer"
    case "$lot" in
        gamme) lanceur="$banc/banc"; mires="rvb transitions rampe coins" ;;
        gamme1|gamme2) mires=textures ;;
        formes) mires="temoin carre gris seuils obliques fond bandes dependance pigment nuance" ;;
        zero) mires=couples ;;
        papier-banc) mires=papier ;;
        couleurs) mires=rvb; mesure="$banc/mesurer-couleurs" ;;
    esac
    for mire in $mires
    do
        case "$mire" in
            temoin|carre|gris|seuils|obliques) source="$outil/mesures/encres/$mire.png" ;;
            fond|bandes|dependance|pigment|nuance) source="$outil/mesures/lavis/$mire.png" ;;
            papier|couples) source="$banc/$mire.png" ;;
            *) source="$sortie/craie-$mire/original.png" ;;
        esac
        cible="$sortie/reticulation-$lot-$mire"
        "$lanceur" galerie "$source" "$cible" || break 2
        "$mesure" "$cible" > "$cible.csv" || break 2
    done
done
```

La médiane sur 9 × 9 précède les deux seuils de l’histogramme. Elle efface un trait
isolé de quatre pixels et garde celui de cinq. Les 256 gris de la série 15 déterminent
les tons du papier. Les 4 352 transitions de la mire de couples isolent le mélange avec
le deuxième gris le plus clair sur neuf. Le gain de 20 % intervient avant la première
accentuation, puis après la seconde. Chaque moyenne sur 2 × 2 relit la marge de l’image.

Dans les 405 essais principaux à densité nulle, l’écart moyen par canal passe de 10,77
sur 255 dans `f361d7c` à zéro. Les 100 rendus de formes, les mires de couples et de papier,
les neuf essais en couleur et les 58 contrôles de la série 15 portent le total à 574
comparaisons identiques au pixel près. Les couleurs de premier plan et d’arrière-plan sont
celles de la série 20. Sur le PSD de la série 15, le niveau de premier plan réglé à 18
survit aux enregistrements .imagine, PSD et PSB. Photoshop retrouve l’image initiale
après retour à 40. Les 105 rendus avec grain restent inchangés à ce stade.

**Série 26, avec grain.** Reprendre les mêmes commandes que pour la densité nulle, puis
remesurer les cinq dossiers `niveaux-*` et les 256 gris de la série 15. Un point isolé
agit sur un carré de 3 × 3 avant le tracé des contours. Le nombre de points dans ce carré
dose le mélange du papier sec et du papier couvert. Les 17 aplats de la mire de papier
servent à estimer la courbe de couverture. À densité maximale quelques trous restent
visibles. Les positions dépendent des coordonnées du document dans Imagine et changent
à chaque calcul dans Photoshop.

Sur les 105 essais principaux par rapport à `599e666`, l’écart d’histogramme passe de
3,88 à 0,39 sur 255. Les écarts de contraste à 1, 4 et 16 pixels passent de 2,52 à 0,15,
de 2,90 à 0,23 et de 2,18 à 0,23. Ils augmentent respectivement dans 5, 2 et 1 cas.
Pour les 25 rendus aux niveaux 0 et 25, l’écart d’histogramme passe de 3,59 à 0,35.

Les 551 histogrammes progressent, y compris les 360 rendus des niveaux et les 50 rendus
des aplats de la série 15, les 18 rendus de papier et les 18 essais en couleur. Les écarts
par pixel augmentent dans 19 essais des aplats et 10 du papier. Sur les 65 essais communs
aux deux sessions, l’écart par pixel entre Imagine et Photoshop vaut 37,85 sur 255, contre
37,70 entre les deux passages de Photoshop. Les écarts d’histogramme valent respectivement
0,41 et 0,16. La position des grains diffère. Les 574 contrôles sans grain restent exacts.

**Série 27.** Crayon Conté et Sous-couche. Les cinq mires de la série 17 reçoivent
106 réglages chacune. Les onze mires de formes isolent les variations de teinte, les
traits fins et les niveaux de gris. La mire uniforme sert à comparer le relief des
quatre matières avec Placage de texture, sans confondre l’éclairage et la couleur.

```bash
banc="$outil/mesures/pigments"
for lot in variantes formes etoffes couleurs
do
    lanceur="$banc/$lot/banc"
    mesure="$banc/mesurer"
    case "$lot" in
        variantes) lanceur="$banc/banc"; mires="rvb transitions rampe textures coins" ;;
        formes) mires="temoin carre gris aplats seuils obliques fond bandes dependance pigment nuance" ;;
        etoffes) mires=uni ;;
        couleurs) mires=rvb; mesure="$banc/mesurer-couleurs" ;;
    esac
    for mire in $mires
    do
        case "$mire" in
            temoin|carre|gris|seuils|obliques) source="$outil/mesures/encres/$mire.png" ;;
            aplats) source="$outil/mesures/reticulation/aplats.png" ;;
            fond|bandes|dependance|pigment|nuance) source="$outil/mesures/lavis/$mire.png" ;;
            uni) source="$banc/uni.png" ;;
            *) source="$sortie/craie-$mire/original.png" ;;
        esac
        cible="$sortie/pigments-$lot-$mire"
        "$lanceur" galerie "$source" "$cible" || break 2
        "$mesure" "$cible" > "$cible.csv" || break 2
    done
done
```

**Crayon Conté.** La moyenne sur 5 × 5 précède le réglage de chaque pigment.
Le relief agit avant les deux niveaux. Le fond se dépose sur un gris à 128,
puis le premier plan recouvre le résultat. Les 165 rendus sans relief des cinq
mires passent de 1,64 à 0 sur 255. Les 77 rendus des formes et les 11 essais
avec deux couleurs personnalisées sont aussi identiques au pixel près. Avec
relief, sur 80 rendus, l’écart moyen par pixel passe de 28,95 à 28,66 et celui
des histogrammes de 4,16 à 3,59. La position des grains diffère encore.
L’écart par pixel augmente dans 25 cas et celui des histogrammes dans 12.
Après modification du premier niveau, le filtre reste éditable dans les trois
formats. Dans Photoshop, rétablir sa valeur initiale redonne le PNG témoin et
le composite du PSD au pixel près.

**Série 27, Sous-couche.** Le ton le plus fréquent du pinceau l’emporte, avec priorité
au plus sombre en cas d’égalité. L’écart entre ce ton et la moyenne sur la zone de
couverture dose le papier texturé. La teinte vient de deux moyennes successives
sur 9 × 9. Les marges prolongent les pixels de la source avant les deux opérations.
Les 205 rendus RVB 8 bits sans relief passent de 7,71 à 0 sur 255. Les 99 essais
sur les onze mires de formes sont également exacts. Avec relief, les 80 rendus
progressent de 18,39 à 12,82 en moyenne. L’écart des histogrammes baisse de 3,33
à 1,70, avec 17 hausses. Les 210 rendus de Couteau à palette restent exacts après
la mise en commun du calcul des marges. La taille du pinceau reste modifiable en
`.imagine`, PSD et PSB. Rétablir sa valeur initiale dans Photoshop reproduit le PNG
témoin et le composite du PSD au pixel près.

**Série 28.** Placage de texture, Crayon Conté, Sous-couche et Pastels. Sur un gris
uniforme, mesurer séparément l’éclairage, l’inversion et l’échelle. Balayer les 51
positions du relief sur la toile et le grès et vérifier les valeurs intermédiaires
sur les deux autres matières. Les transitions et la mire de textures isolent
l’application du relief à chaque pigment.

```bash
banc="$outil/mesures/matieres"
for lot in lumiere densite application
do
    mires=uni
    if [ "$lot" = application ]; then mires="transitions textures"; fi
    for mire in $mires
    do
        source="$banc/uni.png"
        if [ "$mire" != uni ]; then source="$sortie/craie-$mire/original.png"; fi
        cible="$sortie/matieres-$lot-$mire"
        "$banc/$lot/banc" galerie "$source" "$cible" || break 2
        "$banc/mesurer" "$cible" > "$cible.csv" || break 2
    done
done
```

Les réponses aux intensités 1 à 40 prédisent les pentes sur les pixels qui ne
saturent pas. Aux positions 41 à 50, les facteurs mesurés sont 50, 60, 70, 80,
100, 120, 160, 200, 300 et 400. La valeur du curseur ne change pas dans le fichier.

Le bilan ajoute aux 436 rendus avec relief de cette série les réglages non nuls de
Placage de texture en série 8, de Pastels et Sous-couche en série 9 et des cinq
mires et du gris uniforme en série 27. Sur les 214 cas au-dessus de 40, l’écart
des histogrammes baisse de 7,06 à 0,86 sur 255, avec six hausses pour Pastels.
L’écart par pixel passe de 39,72 à 39,03, avec 92 hausses. Les 822 contrôles de 1
à 40 n’ont pas changé. Les textures d’Imagine restent procédurales.

**Série 28, éclairage et tissage.** Les trois hauteurs voisines opposées à la lumière
se soustraient aux trois hauteurs du côté éclairé. Ce calcul garde le même poids pour
un coin que pour un côté. Les briques de la première rangée ont un joint à mi-longueur.
Les deux toiles combinent fils, croisements et grain. Imagine calcule chaque motif
à sa première utilisation et le conserve pour les tuiles suivantes.

```bash
banc="$outil/mesures/matieres"
cible="$sortie/matieres-echelles"
"$banc/echelles/banc" galerie "$sortie/craie-rampe/original.png" "$cible"
"$banc/mesurer" "$cible" > "$cible.csv"
```

En ajoutant ces 80 contrôles à des échelles de 55 à 197 %, les 1 116 rendus donnent
un écart moyen de 2,04 puis 0,54 sur 255 entre histogrammes. L’écart de contraste
à 1, 4 et 16 pixels passe de 3,82, 5,46 et 5,24 à 0,93, 1,38 et 1,72. Les 80 contrôles
seuls passent de 2,54 à 0,51 pour les histogrammes. Les motifs ne se superposent pas
à ceux de Photoshop. Sur l’ensemble, 108 écarts d’histogramme et 796 écarts par pixel
augmentent. L’écart moyen par pixel passe de 23,06 à 24,79. Les 152 mesures de Verre
de la série 10 restent inchangées après la modification de la préparation des surfaces.
Les cinq textures de la série 11 restent modifiables dans les trois formats.

**Série 29.** Texture externe de Photoshop 28.1 pour Windows. Sous Wine, un premier
essai s’est figé après la création du motif, puis un second à l’appel de `app.refresh()`.
Les deux journaux restent dans `serie29/natif-{1,2}`. La procédure reproductible
sépare la création de la texture et l’ouverture de la galerie. La boîte française
« Charger une texture… » est pilotée dans le seul écran virtuel de 1 600 × 1 000 px.
Elle sélectionne `Tissu.psd`, la mire témoin de la série 19 convertie en 31 × 23 gris.
Une seconde session ouvre l’objet dynamique sans disposer de ce fichier.

```bash
banc="$outil/mesures/liens"
"$banc/choix/banc" galerie "$sortie/craie-transitions/original.png" "$sortie/lien-natif"
"$outil/banc" retour "$sortie/lien-natif/motif.psd" "$sortie/lien-absent"
magick compare -metric AE "$sortie/lien-natif/rendu.png" "$sortie/lien-absent/rendu.png" null:
for mire in transitions textures
do
    cible="$sortie/liaison-$mire"
    "$banc/liaison/banc" galerie "$sortie/craie-$mire/original.png" "$cible" || break
    "$banc/mesurer" "$cible" > "$cible.csv" || break
done
```

Photoshop présente `TxtT` comme un alias. Le PSD contient un bloc `Pth ` de type
`txtu`, deux longueurs et un chemin UTF-16 en petit-boutiste. Aucune hauteur dans
ce champ. Imagine conserve le descripteur entier, sans ouvrir de chemin issu du PSD.
Au double-clic, seul le nom apparaît dans le titre du sélecteur. Un effet inconnu,
un chemin incomplet ou la présence simultanée d’une copie incorporée et d’un lien
dans le même effet laissent la pile en lecture seule. Le test `galleryLinkedTexture`
couvre les deux annulations, le choix d’un autre nom, l’historique et la réouverture
d’un PSB après suppression de la source.

Les deux PSD de Photoshop gardent leurs réglages et leur rendu après passage en
`.imagine`, PSD et PSB dans Imagine. Photoshop ouvre le PSB sans le motif et retrouve
le PNG au pixel près. Après incorporation, la copie grise et le rendu recalculé dans
Imagine sont aussi exacts. Le relief multiplie les trois hauteurs de chaque côté
avant deux arrondis distincts. Inverser le relief inverse chaque hauteur avant cette
opération. Les 102 essais à 100 % de Placage de texture, Crayon Conté et Sous-couche
sont exacts, y compris les huit éclairages. Le grain des Pastels et la déformation
de Verre restent à vérifier séparément.

**Série 29, mise à l’échelle.** Sur un fond à 128, tester 35 échelles de 50 à 200 %
avec lumière du haut, de droite et de la diagonale inversée. Photoshop sous Wine
s’est arrêté au neuvième rendu du lot complet. Le journal reste dans
`serie29/tentative-taille`. Les deux lots séparés ont abouti.

```bash
banc="$outil/mesures/liens"
for lot in taille1 taille2
do
    cible="$sortie/liaison-$lot"
    "$banc/$lot/banc" galerie "$outil/mesures/matieres/uni.png" "$cible" || break
    "$banc/mesurer" "$cible" > "$cible.csv" || break
done
```

La réduction pondère les pixels par la surface couverte. L’agrandissement aligne
les extrémités et interpole les gris avec deux poids calculés en simple précision.
Dans les deux cas, le gris est arrondi après chaque axe, en commençant par la largeur.
Les 105 rendus sont identiques au pixel près. Avec les deux mires précédentes, les
149 rendus de Placage de texture, 44 de Crayon Conté et 44 de Sous-couche sont exacts.
Sur les mêmes essais, l’écart moyen de Pastels passe de 0,21 à 0,17 sur 255. Celui de
Verre reste proche de 34,7. Ces chiffres portent sur le motif externe de 31 × 23 px.

**Série 30.** Verre avec une texture importée. La mire de 512 × 256 gris alterne
une colonne constante et une rampe verticale. Elle expose les 65 536 couples de gris
voisins. La couleur du plan permet de retrouver les coordonnées du pixel prélevé.
Les 21 niveaux de déformation donnent 21 rapports d’indices de réfraction, de
0,9999 à 0,75. La pente la plus raide peut encore déplacer un pixel de deux
positions au réglage zéro.

```bash
banc="$outil/mesures/refraction"
"$banc/matrice/banc" galerie "$banc/plan.png" "$sortie/verre-paires"
"$banc/mesurer" "$sortie/verre-paires" "$banc/paires.png" > "$sortie/verre-paires.csv"
for mire in coordonnees controles
do
    cible="$sortie/verre-$mire"
    "$banc/verre/banc" galerie "$banc/$mire.png" "$cible" || break
    "$banc/mesurer" "$cible" > "$cible.csv" || break
done
```

Inverser le relief avant les deux moyennes périodiques. Après réfraction, borner
les coordonnées à zéro, les lisser deux fois puis réfléchir les dépassements
à droite et en bas. Les 28 rendus du plan et les 20 rendus sur les transitions
et textures de la série 29 correspondent au pixel près à Photoshop 28.1 en RVB
8 bits opaque. L’écart moyen de ces 20 rendus passe de 34,70 à 0 sur 255.
Sur les 99 rendus de 513 × 391 px, les 1 572 pixels différents se trouvent tous
dans la dernière colonne. L’écart moyen passe de 29,63 à 0,0021 sur 255.
Avec les mêmes réglages sur 509 × 379 px, les 99 rendus sont exacts.
Les 152 rendus des quatre motifs standard sont inchangés.

**Série 31.** Pastels. Des bandes diagonales isolent les 256 tons du pigment.
La texture de 3 × 3 px dépose le pigment sur une ligne sur trois. Tester les
41 longueurs, les 20 niveaux de détail et le relief sur cinq mires. Les deux
premières sources de la boucle sont les PNG de la série 29.

```bash
banc="$outil/mesures/pastels"
for mire in transitions textures diagonales coins petite
do
    lot=liaison
    motif=hauteur-imagine
    entree="$banc/$mire.png"
    case "$mire" in
        transitions|textures) entree="$sortie/liaison-$mire/original.png" ;;
        coins|petite) lot=traits
                      motif=grain ;;
    esac
    cible="$sortie/pastels-$mire"
    "$banc/$lot/banc" galerie "$entree" "$cible" || break
    "$banc/mesurer" "$cible" "$banc/$motif.png" > "$cible.csv" || break
done
```

Les moyennes diagonales tronquent le résultat après chaque passe en RVB 8 bits.
Une longueur impaire au curseur donne une fenêtre paire. Après les deux passes,
le centre se décale d’un pixel vers le haut et la gauche. Le détail pondère les
deux côtés du trait séparément. Deux gains de 20 % puis le retrait de 51 niveaux
donnent le pigment à mélanger à l’original.

Avec les textures chargées, les 430 rendus et les 44 de la série 29 correspondent
au pixel près à Photoshop 28.1. L’écart RVB moyen passe de 2,21 à 0 sur 255.
Sur les 196 rendus avec motifs standard des séries 9 et 28, il passe de 9,43 à
9,10 avec 186 baisses et 10 hausses. L’écart des histogrammes passe de 0,47 à 0,21.
La différence de contraste à un pixel passe de 0,27 à 0,30. Le grain des matières
générées par Imagine reste différent.

**Série 32.** Verre avec les quatre motifs standard. Reprendre le plan de 1 024 × 768 px
de la série 30. Comparer les 15 lissages, l’inversion et les changements d’échelle
aux déformations 5 et 20. Compléter par huit autres niveaux de 0 à 19. Le programme
décode la position du prélèvement et vérifie le canal de contrôle. Mesurer séparément
la bande extérieure de 64 px et le centre de l’image.

```bash
banc="$outil/mesures/verre"
for lot in diffuse forte paliers
do
    cible="$sortie/verre-$lot"
    "$banc/$lot/banc" galerie "$banc/plan.png" "$cible" || break
    "$banc/mesurer" "$cible" > "$cible.csv" || break
done
```

Sur les 288 rendus, l’écart absolu moyen de position par axe passe de 15,42 à
12,53 px sur les bords et de 17,18 à 14,35 px au centre. À déformation maximale,
l’écart entre les amplitudes quadratiques moyennes au bord passe de 8,96 à 1,76 px.
Pour Givré, il passe de 3,35 à 0,31 px sur l’ensemble des réglages.

Sur les 152 rendus RVB de la série 10, l’écart moyen passe de 27,99 à 25,74 sur 255.
Les 12 lentilles et les 12 pavés progressent. Sur Givré, l’écart des histogrammes
descend de 0,39 à 0,32 et celui du contraste à un pixel de 0,60 à 0,19. L’écart RVB
monte de 21,72 à 21,98. Sur les quatre motifs, 69 écarts RVB diminuent, 4 restent
égaux et 79 augmentent, dont 74 sur Givré. Les grains sont propres à Imagine.

Les 246 comparaisons de la série 30 restent identiques aux mesures précédentes.
Après le bord, une seule période du déplacement suffit. Sur une image de
4 096 × 3 072 px avec texture chargée, le pic mémoire du processus de mesure
passe de 598 640 à 500 328 Kio. Les quatre canaux restent identiques bit à bit.

**Série 33.** Découpage. Reprendre les cinq premières mires et les rendus de la série 12.
Sur trois d’entre elles, croiser les niveaux 2, 4 et 8 avec les onze valeurs de simplicité
et les trois fidélités. Les mires géométriques complémentaires isolent la taille des formes,
les angles, les trous, les diagonales et les seuils de luminosité.

```bash
banc="$outil/mesures/contours-decoupage"
for mire in rvb transitions textures rampe coins
do
    "$banc/mesurer" "$sortie/decoupage-$mire" > "$sortie/reprise-$mire.csv" || break
done
for mire in rvb transitions textures
do
    "$banc/diffuse/banc" galerie "$sortie/decoupage-$mire/original.png" "$sortie/contours-$mire" || break
    "$banc/mesurer" "$sortie/contours-$mire" > "$sortie/contours-$mire.csv" || break
done
for mire in carres1 carres2 rectangles ilots isole bord courbes disque jonction bandes pente damier angles-fins
do
    case "$mire" in
        rectangles) lot=largeur ;;
        bandes|isole) lot="$mire" ;;
        pente|damier) lot=diffuse ;;
        *) lot=seuils ;;
    esac
    "$banc/$lot/banc" galerie "$banc/$mire.png" "$sortie/contours-$mire" || break
    "$banc/mesurer" "$sortie/contours-$mire" > "$sortie/contours-$mire.csv" || break
done
```

À simplicité 4, un rectangle de 2 × 17 px subsiste et un carré de 9 × 9 px disparaît.
La longueur du contour détermine ce seuil. La fidélité garde les changements de direction
les plus marqués, même entre deux sommets régulièrement espacés. Les aplats prennent la
couleur moyenne des pixels couverts après simplification, puis un lissage sur les quatre
voisins directs adoucit les bords.

Par rapport à `89d01b2`, les 175 comparaisons de la série 12 progressent. L’écart RVB moyen
sur 255 passe de 11,98 à 0,67 sur les quatre premières mires, de 21,40 à 0,67 sur les 17 cas
auparavant en retrait et de 14,43 à 3,58 sur la mire de coins. Les 297 rendus de la nouvelle
grille progressent aussi, de 14,91 à 0,67 en moyenne. Certains réglages sont communs aux deux
séries. Des différences persistent aux jonctions des traits fins et sur les textures.
Le filtre dynamique reste modifiable dans le document Imagine, le PSD et le PSB. Photoshop
28.1 relit les 7 niveaux et retrouve son PNG et son composite PSD initiaux au pixel près
au retour à 4 niveaux avec le mode `dynamique` du banc de contrôle.

**Série 34.** Identifiants de la Galerie de filtres. Photoshop 28.1 fournit un nom long
réversible pour 178 des 183 codes interrogés. Les cinq clés de structure `GEfc`, `GEfs`,
`GEfk`, `GEft` et `GELv` restent des codes à quatre caractères. Interpréter les noms dans
leur contexte. Par exemple, `colorPalette` désigne Crayon de couleur, `numberOfLayers`
le nombre de niveaux de Découpage et `scratchDisks` les points du Motif de demi-teintes.
Les chaînes `size` et `blue` gardent leur longueur explicite de quatre octets. Avec une
longueur nulle, Photoshop relit `size` comme un code différent de `Sz  `.

```bash
banc="$outil/mesures/identifiants"
serie="$sortie/identifiants"
mkdir -p "$serie"
"$banc/lecture/banc" galerie "$outil/mesures/contours-decoupage/pente.png" "$serie/natif"
"$banc/directions/banc" galerie "$outil/mesures/esquisses/textures.png" "$serie/directions"
"$banc/mesurer" "$serie" directions directions
"$banc/mesurer" "$serie"
for f in codes.psd codes.psb noms.psd noms.psb
do
    "$banc/pile-banc/banc" galerie "$serie/piles/$f" "$serie/retour-$f" || break
    cmp "$serie/retour-codes.psd/rapport.txt" "$serie/retour-$f/rapport.txt" || break
    magick compare -metric AE "$serie/retour-codes.psd/rendu.png" "$serie/retour-$f/rendu.png" null: || break
done
"$banc/mesurer" "$serie" "$serie"/retour-*/retour.psd
```

Deux essais d’ouverture successive sous Wine se sont arrêtés après le premier fichier.
Exécuter chaque pile dans une session isolée. Les 47 effets sont présents et seul Découpage
est visible. Les quatre journaux des réglages et les quatre rendus sont identiques. Imagine
retrouve aussi les réglages et les pixels après réenregistrement des quatre piles dans
Photoshop, puis passage par les formats Imagine, PSD et PSB.

Sur les 47 PSD individuels de Photoshop, 45 étaient modifiables avant ce travail et les 47
le sont maintenant. Les 94 variantes PSD et PSB à noms longs conservent leurs réglages et
leur rendu. Dans Plume calligraphique et Aérographe, les quatre directions sont reconnues
avec les deux types `SDir` et `StrD`. Sur les 16 rendus, le plus faible contraste entre
pixels voisins suit toujours la direction demandée. Les codes courts restent la forme
d’écriture habituelle. Un paramètre inconnu ou en double conserve la pile en lecture seule.

**Série 35.** Masques vectoriels 8 bits. Les rectangles à coordonnées fractionnaires
isolent les pas de 15 et 17 sur 255. Les longues droites peu inclinées permettent de placer
les 15 lignes de mesure de chaque pixel. Les courbes de Bézier sont subdivisées en fonction
de leur courbure sur la grille de 17 × 15 points. La grille sert au masque avant inversion,
densité et contour progressif. Les sélections et le calcul en 16 et 32 bits restent inchangés.

Reprendre les dossiers `masques`, `contours` et `grands-contours` de la série 5. Les nouvelles
mires comprennent des étoiles, des coins arrondis, des triangles, des obliques, des courbes
asymétriques et 75 cercles de 6 à 460 px de diamètre.

```bash
banc="$outil/mesures/masques"
for f in Formes.psd Fractions.psd Contours.psb Tailles.psd Variantes.psd Precision.psd
do
    case "$f" in
        Tailles.psd|Variantes.psd|Precision.psd) lot=precis ;;
        *) lot=banc-ps ;;
    esac
    "$banc/$lot/banc" dynamique "$banc/$f" "$sortie/ref-${f%.*}" || break
done
"$banc/mesurer" "$sortie"/ref-{Formes,Fractions,Contours,Tailles,Variantes,Precision}     "$sortie"/{masques,contours,grands-contours} > "$sortie/masques-et-contours.csv"
```

Par rapport à `79ef216`, les 17 masques de densité non nulle progressent en écart moyen
et les trois essais à densité nulle donnent les mêmes pixels. Sur l’ellipse de la série 5,
à 100 %, 178 pixels diffèrent au lieu de 1 022 et l’écart maximal passe de 9 à 3 sur 255.
À 60 %, 104 pixels diffèrent au lieu de 879. À 100 % sur les quatre nouvelles mires,
le nombre de pixels différents passe de 5 553 à 1 401 sur les formes, de 70 024 à 1 136
sur les positions fractionnaires, de 35 359 à 9 149 sur les cercles et de 14 121 à 5 523
sur les variantes. Quelques écarts locaux atteignent 18 au lieu de 16 sur les positions
fractionnaires et les variantes. Les 29 contours de calque sont inchangés.
Le contrôle supplémentaire sur un carré de 4 px placé à x = 1,3 px donne exactement les
64 pixels de Photoshop, dont 180 et 75 sur les deux bords. Les valeurs flottantes restent
0,7 et 0,3. Pour les 50 documents, le passage par le format Imagine et les réexports PSD et PSB
conservent le rendu et l’image fusionnée au pixel près. Au-delà de 2 048 px, le banc lit
les plans de l’image fusionnée directement, sans passer par l’aperçu de l’accueil.

**Série 36.** Contour de calque, en RVB 8 bits sur des bords francs. Photoshop 28.1
arrondit les coûts des trois pas du chanfrein avant de les additionner. Sur la mire à angle
droit, l’épaisseur de 80 px laisse ainsi une opacité de 24 sur 255 sur le pixel suivant.
En position centrée, les côtés intérieur et extérieur se partagent la portée. Chaque contour
de la pile conserve sa couverture sur un octet par pixel. Les bords translucides, les tailles
fractionnaires et les grandes profondeurs gardent leur calcul des distances.

```bash
banc="$outil/mesures/contours-calque"
serie="$sortie/contours-calque"
mkdir -p "$serie"
for i in 1 2
do
    "$banc/g$i/banc" dynamique "$banc/Angle.psd" "$serie/ref-$i" || break
done
for position in InsF CtrF OutF
do
    "$banc/$position/banc" dynamique "$banc/Positions.psd" "$serie/ref-$position" || break
done
"$banc/transparence/banc" dynamique "$banc/Alpha.psd" "$serie/ref-alpha"
"$banc/mesurer" "$serie"/ref-{1,2,InsF,CtrF,OutF,alpha} > "$serie/contours.csv"
```

Les 250 épaisseurs extérieures de 1 à 250 px, les 52 épaisseurs aux trois positions
et les 19 essais sur fond transparent donnent les mêmes pixels prémultipliés que Photoshop,
soit 425 comparaisons. Les 13 variantes de formes de la série 35 sont aussi identiques.
Par rapport à `df98bf9`, sur la mire avec ombre de la série 5, l’écart maximal à 70 px
passe de 8 à 0 sur 255. Il reste au plus 2 sur les 16 réglages avec ombre. Les 50 retours
de la série 35 conservent leurs images après les passages par Imagine, PSD et PSB.

**Série 37.** Cadres créés dans Photoshop 28.1 par la commande `framedGroupSection`.
Un seul groupe porte le bloc `frgb`, le masque `vsms` et le contour `vstk`. Le masque
donne le tracé à afficher. Photoshop reconstruit celui d’un cadre libre à partir de
`framedGroupPath` à la réouverture. Modifier uniquement `framedGroupRect` et `vsms`
fait revenir l’ancien tracé au prochain enregistrement. Conserver les champs de résolution
et de nom du cadre. Retirer l’ancienne origine de forme `vogk` si le tracé change.

```bash
banc="$outil/mesures/cadres"
serie="$sortie/cadres"
mkdir -p "$serie"
"$banc/cadres/banc" retour "$banc/Mire.png" "$serie/natifs"
"$banc/mesurer" "$serie/exports" "$serie"/natifs/*.psd
for f in interieur.psd exterieur.psd interieur-modifie.psb vide-modifie.psd deux-modifie.psb rotation-modifie.psd ellipse.psb
do
    "$banc/unitaire/banc" retour "$serie/exports/$f" "$serie/retour-$f" || break
done
LECTURE=1 "$banc/mesurer" "$serie/controle" "$serie"/retour-*/retour.psd
```

Sous Wine, garder une session par fichier à la relecture. L’ouverture du deuxième document
a bloqué deux essais groupés. Les six PSD initiaux gardent leurs blocs de cadre à l’identique
après passage par le projet Imagine puis en PSD et PSB. La tentative de contour par script
dans `contour.psd` laisse le contour désactivé. Le banc se sert de cette copie pour créer
l’ellipse. Dans Imagine, il ajoute un contour bleu de 8 px et déplace le cadre sur les variantes
modifiées. Photoshop retrouve les sept documents, y compris le cadre vide, le cadre hors
du canevas et les deux cadres distincts. Sur les retours, les pixels prémultipliés des cinq
documents rectangulaires correspondent à l’image fusionnée de Photoshop. Écart maximal de
2 sur 255 en rotation et de 36 sur 255 sur le contour de l’ellipse.

**Série 38.** Cadres neufs d’Imagine. Un même groupe porte le masque, le contour,
le descripteur Photoshop et le bloc PhotoCraft. Les deux témoins sans `pcFr` sont restés
des groupes ordinaires dans PhotoCraft. Ne reprendre la précision du tracé `pcFr` que si
sa conversion aux coordonnées fixes du PSD donne encore le masque du fichier. Garder les
deux groupes pour les anciens cadres PhotoCraft, les groupes d’images et les tracés qui
ne peuvent pas être décrits par un cadre Photoshop.

```bash
banc="$outil/mesures/cadres-neufs"
serie="$sortie/cadres-neufs"
"$banc/mesurer" "$serie"
"$banc/photocraft" "$serie"/[0-3].ps?
for f in "$serie"/[0-3].ps?
do
    "$banc/controler" "$f" "$serie/pc-${f##*/}" || break
done
for f in 0.psd 1.psb 2.psd 3.psb
do
    "$banc/unitaire/banc" retour "$serie/$f" "$serie/retour-$f" || break
    "$banc/controler" "$serie/$f" "$serie/retour-$f/retour.psd" || break
done
for f in 0.psb 1.psd 2.psb 3.psd
do
    "$banc/deplacer/banc" retour "$serie/$f" "$serie/deplace-$f" || break
    DEPLACE=1 "$banc/controler" "$serie/$f" "$serie/deplace-$f/retour.psd" || break
done
```

Le lecteur local de PhotoCraft (`1406730458`, dépendances Cargo en cache) retrouve les
32 cadres, les 24 images et les 24 contours des huit fichiers sans avertissement. Après
réenregistrement, les huit rendus dans Imagine sont identiques aux originaux. Photoshop
28.1 reconnaît également les 32 cadres. Dans les quatre fichiers simplement réenregistrés,
le masque de fusion, l’image et les opérations sur les tracés reviennent dans Imagine avec
un écart maximal de 1 sur 255 sur deux à six pixels par document. Dans les quatre autres,
Photoshop déplace chaque tracé de 3 px à droite et de 6 px vers le bas et incorpore le
calque ordinaire « Fond » dans le cadre vide. Sur la quatrième mire, le contour de
l’intersection dans l’image fusionnée de Photoshop suit seulement le bord commun.
Le rendu d’Imagine trace aussi les segments éliminés, avec un écart maximal de 190 sur 255.

**Série 39.** Contours des cadres et des formes composées. Découper les segments aux
intersections puis garder ceux qui séparent l’intérieur de l’extérieur. Deux formes
réunies qui se touchent seulement conservent leur bord commun. En exclusion, le trait
suit les deux tracés. « Fusionner les composants de forme » utilise aussi ces intersections
pour les polygones fermés. Les courbes gardent l’ajustement d’après le masque pour cette
commande. (Découpage exact depuis la série 242.) Au-delà de 256 sous-tracés, de 1 536 segments ou de 8 192 paramètres de découpe,
le calcul conserve le rendu précédent pour limiter le travail par tuile.

```bash
banc="$outil/mesures/intersections"
serie="$sortie/intersections"
"$banc/mesurer" "$serie/mires"
for i in 0 1 2
do
    "$banc/unitaire/banc" retour "$serie/mires/$i.psd" "$serie/ref-$i" || break
done
"$banc/mesurer" lecture "$serie"/ref-*/retour.psd > "$serie/contours.csv"
"$banc/aleatoire"
```

Photoshop 28.1, trois positions de contour, quatre opérations et huit paires de formes.
Par rapport à `f466b8e`, 40 comparaisons s’améliorent, 56 sont inchangées. L’écart absolu
moyen passe de 10,58 à 0,042 sur 255. Les 48 paires de rectangles à coordonnées entières
correspondent au pixel près. Il reste localement jusqu’à 129 sur 255 après soustraction
de deux ellipses avec contour extérieur. Sur les 15 000 combinaisons de deux à six polygones,
l’écart de couverture avant et après fusion reste inférieur à 0,000001.
Sur la quatrième mire de la série 38, l’écart maximal passe de 190 à 89 sur 255.

**Série 40.** Lissage des contours vectoriels en RVB 8 bits. Les polygones du trait
et le masque sont balayés sur la même grille de 17 × 15 points. Les courbes suivent
la subdivision de la série 35. Les contours des documents de grande profondeur
conservent leurs couvertures continues. Pour un trait de 1 px centré sur un bord entier,
la répartition mesurée vaut 120 et 135 sur les colonnes, 119 et 136 sur les rangées.

```bash
banc="$outil/mesures/contours-vectoriels"
serie="$sortie/contours-vectoriels"
"$banc/mesurer" "$serie/exports"
for i in 0 1 2
do
    "$banc/unitaire/banc" retour "$banc/mires/$i.psd" "$serie/ref-$i" || break
done
"$banc/mesurer" lecture "$serie"/ref-*/retour.psd > "$serie/contours.csv"
for f in 1.psb 0.psd 2.psb 1.psd
do
    "$banc/unitaire/banc" retour "$serie/exports/$f" "$serie/controle-$f" || break
done
RECT=1 "$banc/mesurer" lecture "$serie"/controle-*/retour.psd > "$serie/rectangles.csv"
```

Six épaisseurs de 1 à 22 px, sept formes et trois positions. Sur les 126 références
Photoshop 28.1 et les 96 de la série 39, l’écart cumulé baisse de 39 % par rapport à
`2e92122`. 145 comparaisons progressent, 63 restent identiques et 14 régressent,
surtout sur des ellipses à trait centré. Les mires initiales ont montré que Photoshop
arrondit les rectangles de type 1 au pixel. Enregistrer un rectangle fractionnaire comme
un tracé libre de type 4 préserve les quatre bords dans le masque. Sur les quatre retours
PSD et PSB, les 24 rectangles conservent leurs coordonnées à 0,0001 px près. L’écart de
rendu est nul sur 23 d’entre eux et de 1 sur 255 sur trois pixels du dernier.

**Série 41.** Déformation Cylindre des objets dynamiques. Deux courbures, orientation
horizontale ou verticale, perspectives horizontale et verticale à 0, ±35 ou ±100 %,
seules ou combinées. Photoshop 28.1 conserve ces trois réglages et calcule le cylindre
à partir des sept valeurs de `warpValues`. Sur chaque planche, les douze cellules sont
identiques au pixel près entre elles, avant et après redimensionnement à 125 % dans
Photoshop. Ce contrôle isole l’effet des réglages génériques sur la géométrie.

```bash
banc="$outil/mesures/cylindre"
serie="$sortie/cylindre"
"$banc/mesurer" "$serie/normal"
EXTREMES=1 "$banc/mesurer" "$serie/fort"
for cas in normal fort
do
    "$banc/redimensionner/banc" retour "$serie/$cas/axes.psd" "$serie/ps-$cas" || break
    "$banc/mesurer" lecture "$serie/ps-$cas"/{ouvert,retour}.psd
done
"$banc/verifier" "$serie/modifie" "$serie/ps-normal"/{ouvert,retour}.psd
EXTREMES=1 "$banc/verifier" "$serie/modifie-fort" "$serie/ps-fort"/{ouvert,retour}.psd
"$banc/redimensionner/banc" retour "$serie/modifie/modifie-0.psd" "$serie/controle-psd"
"$banc/redimensionner/banc" retour "$serie/modifie-fort/modifie-0.psb" "$serie/controle-psb"
RETOUR=1 "$banc/verifier" "$serie/verification" "$serie/controle-psd"/{ouvert,retour}.psd
RETOUR=1 EXTREMES=1 "$banc/verifier" "$serie/verification" "$serie/controle-psb"/{ouvert,retour}.psd
```

Les 48 objets issus des quatre enregistrements restent modifiables. Changer leur
enroulement à 0,57 dans Imagine puis les relire en `.imagine`, PSD et PSB préserve
leurs réglages sans avertissement. Les deux planches modifiées, une par format Adobe,
conservent leurs 24 cylindres à l’ouverture puis après un nouveau calcul dans Photoshop.
Les valeurs incomplètes ou invalides restent refusées.

**Série 42.** Contours de forme en dégradé et en motif. Sur une forme sélectionnée,
ouvrir le menu du contour dans Propriétés, la barre contextuelle du rectangle ou la
barre d’options des formes. Le dialogue de remplissage agit sur le trait, avec son
propre cadre d’alignement. L’aperçu laisse le fond intact. Annuler restaure le trait
initial, y compris son absence. Valider inscrit une seule étape d’historique.

```bash
banc="$outil/mesures/peinture-contour"
serie="$sortie/peinture-contour"
"$banc/mesurer" "$serie/exports"
for ext in psd psb
do
    "$banc/photoshop/banc" retour "$serie/exports/traits.$ext" "$serie/retour-$ext" || break
done
"$banc/mesurer" lecture "$serie"/retour-*/retour.psd
```

Huit rectangles tracés dans Imagine, cinq styles de dégradé et trois variations d’un
motif de 19 × 17 px, aux trois alignements. Le passage par `.imagine` conserve le
rendu à l’identique. Photoshop 28.1 reconnaît les 16 contours des deux exports PSD
et PSB. Après translation de chaque forme de 3 px à droite et 2 px vers le bas puis
réenregistrement, Imagine retrouve les types, angles, échelles et inversions des
dégradés ainsi que les dimensions du motif, sans avertissement.

**Série 43.** TIFF Photoshop en ordre Intel. La conversion des champs de calque conserve
les données brutes, les identifiants longs et le contenu des objets incorporés. Elle
réutilise le lecteur des descripteurs PSD pour les champs numériques, les codes courts
et le texte UTF-16. Un bloc inconnu ou tronqué laisse l’image fusionnée intacte.

```bash
banc="$outil/mesures/tiff-intel"
serie="$sortie/tiff-intel"
mkdir -p "$serie"
for f in "$banc"/mires/*.ps{d,b}
do
    nom=$(basename "$f")
    "$banc/photoshop/banc" retour "$f" "$serie/${nom%.*}" || break
done
"$banc/photoshop16/banc" retour "$banc/mires/masque.psd" "$serie/masque16"
"$banc/photoshop32/banc" retour "$banc/mires/masque.psd" "$serie/copie32"
"$banc/mesurer" "$serie"/{contours,cylindres,masque,style,cadres,galerie,masque16,copie32}
```

Huit planches, deux compressions de calques (RLE et ZIP), deux ordres d’octets. Sur
les 16 paires produites par Photoshop 28.1, le bloc de calques Intel converti et son
équivalent Macintosh coïncident octet par octet. Les rendus des deux lectures dans
Imagine sont identiques. Les mires comprennent les huit contours de la série 42, les
douze cylindres de la série 41, quatre cadres, un masque vectoriel, des styles et la
galerie en filtre dynamique. En 16 bits, le masque vectoriel est toujours présent.
La conversion en 32 bits aplatit la mire dans Photoshop. Le script duplique alors
le calque et déplace la copie pour vérifier les deux plans de pixels en virgule flottante.

**Série 44.** Textes, plans de travail et réglages des TIFF Intel. Dans `TySh`, le
texte et son descripteur sont en ordre Macintosh entre la matrice et la déformation
en ordre Intel. Les réglages conservent leurs données étendues, dont les courbes par
points ou au crayon, les plages de teinte et les arrêts des dégradés.

```bash
banc="$outil/mesures/tiff-reglages"
serie="$sortie/tiff-reglages"
"$banc/generer" "$serie/mires"
PLUS=1 "$banc/generer" "$serie/variantes"
for nom in texte reglages
do
    "$banc/photoshop/banc" retour "$serie/mires/$nom.psd" "$serie/$nom" || break
    "$banc/photoshop/banc" retour "$serie/variantes/$nom.psd" "$serie/plus-$nom" || break
done
"$banc/mesurer" "$serie"/{texte,reglages,plus-texte,plus-reglages}
```

Deux textes avec accents, plages de caractères, cadre et rotation, un plan de travail
et quinze réglages par pile. Sur les huit paires Intel et Macintosh, le bloc de calques
converti et les pixels rendus dans Imagine sont identiques. Les seize paires de la
série 43 restent identiques. La mire supplémentaire de Correspondance de couleurs
se rouvre dans Photoshop comme un calque de pixels dès la lecture du PSD. Elle ne
compte donc pas parmi les quinze réglages vérifiés dans les TIFF.

**Série 45.** Correspondance de couleurs. Avec un champ `profile` vide, Photoshop
transformait le réglage en calque de pixels. Avec un champ absent, il perdait
l’effet au réenregistrement. Le profil de liaison ICC RVB vers RVB et la longueur
de `clrL` alignée sur quatre octets permettent de garder le réglage et son rendu.

```bash
banc="$outil/mesures/tables-3d"
serie="$sortie/tables-3d"
"$banc/verifier" "$serie/mires"
"$banc/mesurer" "$serie/anciens"
ANCIEN="$serie/anciens/profils.psd" "$banc/verifier" "$serie/repares"
"$banc/rendre/banc" retour "$serie/mires/tables.psd" "$serie/lecture"
"$banc/rendre/banc" retour "$serie/lecture/temoin.psd" "$serie/reprise"
"$banc/rendre/banc" retour "$serie/repares/tables.psb" "$serie/correction"
"$banc/verifier" 6 "$serie/lecture/temoin.psd" "$serie/reprise/temoin.psd"
"$banc/verifier" 12 "$serie/correction/temoin.psd"
python3 "$banc/rendu.py" "$serie"/{lecture,reprise,correction}
"$banc/tiff/banc" retour "$serie/mires/tables.psb" "$serie/tiff"
"$outil/mesures/tiff-reglages/mesurer" "$serie/tiff"
```

Les six réglages restent modifiables après les deux lectures dans Photoshop 28.1
(`.cube` de 2³, 17³, 32³ et 65³, `.3dl` et `.look` de 2³). Sur les douze cas
anciens, Imagine complète les huit profils vides ou absents et conserve les quatre
autres. L’écart maximal sur la mire RVB est de 1 sur 255, avec ou sans tramage.
Les six tables survivent aussi aux quatre TIFF Intel et Macintosh, RLE et ZIP.
La grille ICC est limitée à 255³, la table originale à 256³ reste incorporée.

**Série 46.** Objets liés dans les TIFF Intel. Photoshop 28.1 a placé un PSD et
un PNG liés puis un PNG incorporé dans chaque mire. Le nom du PSD contient un accent.
Les fichiers sources sont absents à la relecture. Le bloc `lnkE` garde la date et
la taille de la source, indépendamment de la présence d’une copie. Les descripteurs
de provenance des calques et celui de l’enregistrement accéléré sont aussi convertis.

```bash
banc="$outil/mesures/tiff-liens"
serie="$sortie/tiff-liens"
"$outil/mesures/tiff-reglages/generer" "$serie/mires"
for bits in '' 16 32
do
    "$banc/photoshop$bits/banc" retour "$serie/mires/texte.psd" "$serie/liens$bits" || break
done
"$banc/mesurer" "$serie"/liens{,16,32}
"$banc/verifier" "$serie"/liens{,16,32}
```

Les six paires Intel et Macintosh, en 8, 16 et 32 bits avec les deux compressions,
donnent des blocs de calques et des pixels identiques après conversion. Les douze
fichiers gardent leurs deux liens et le même rendu après passage par `.imagine`,
PSD et PSB. Avec une longueur invalide, le document initial reste intact.

**Série 47.** Rééditer un lien depuis son aperçu. Le PSD de Photoshop et ses quatre
TIFF contiennent deux exemplaires du même PSD, dont un tourné de 23° à 68 % d’opacité,
et un autre lien vers un PNG. Rééditer le lien du second rétablit les deux placements
et laisse le PNG intact. L’écart avec l’aperçu Photoshop vaut 0,51 sur 255 en moyenne,
74 au maximum après recalcul. Le rendu d’Imagine reste identique après passage par
`.imagine`, PSD et PSB.

```bash
banc="$outil/mesures/relier"
serie="$sortie/relier"
"$outil/mesures/tiff-reglages/generer" "$serie/mires"
"$banc/photoshop/banc" retour "$serie/mires/texte.psd" "$serie/repere"
"$banc/verifier" "$serie/repere" "$serie/exports"
"$banc/controle/banc" retour "$serie/exports/liens.psd.psd" "$serie/psd"
"$banc/controle/banc" retour "$serie/exports/intel-zip.tif.psb" "$serie/psb"
"$banc/archives" "$serie"/{psd,psb}/relus.psd
"$banc/remplacer/banc" retour "$serie/exports/liens.psd.psd" "$serie/autre"
```

Le format de lien v2 d’Imagine donnait une source sans nom puis une erreur −32005
à l’enregistrement dans Photoshop 28.1. Avec le lien v7, la copie est rangée dans
`imagineLinkedContents` du descripteur externe. Photoshop conserve les 196 526
octets à l’identique et remplace correctement les deux occurrences si on change
ensuite la source dans Photoshop. Les dix anciens exports de la mire sont mis
à niveau à l’enregistrement. Les liens de bibliothèque et les options étrangères
restent intacts. Si le placement d’une occurrence est incomplet, aucune n’est remplacée.

**Série 48.** Tables de correspondance exportées en fichiers séparés. Le Mélangeur de couches
permute les composantes (bleu, rouge, vert). Les trois rampes se terminent à 255, 38 et 5
sur 255. Les titres, les noms de fichier et les mentions de copyright comportent des accents.

- OpenColorIO 2.6.0 relit CUBE et CSP à 7, 17, 32, 65 et 129 points. Sur les nœuds vérifiés,
  l’écart maximal est inférieur à 0,001 sur 255. En 3DL, l’écart reste inférieur à 0,03 pour
  la rampe complète. Le lecteur déduit la profondeur du maximum, lit 38 comme 152 et refuse
  la dernière rampe. FFmpeg relit les trois formats à 17 points, y compris les gris sombres,
  à un niveau près sur 255. Imagine garde les valeurs 3DL de sortie sur 12 bits.
- OpenColorIO refuse les grilles de 255 et 256 points. Un contrôle distinct a compté
  les 16 581 375 et 16 777 216 lignes et vérifié 343 nœuds par table dans chaque format texte.
  Le lecteur CUBE et 3DL d’Imagine s’arrête à 129 points, comme celui de PhotoCraft.
- Le lien ICC autonome v4 conserve les deux textes en Unicode. Lecture de la grille binaire
  et transformation RVB avec Little CMS jusqu’à 255 points par axe. À 256, seul le profil
  est recalculé à 255. Les liens incorporés en PSD et PSB restent en v2.1 (série 45).

**Série 49.** Portée des tables et précision de la grille. Les réglages sélectionnés se calculent
sans masque ni écrêtage. Pour la pile RVB, la grille remplace le fond ligne par ligne, y compris
en cas de masquage fort. Au-delà de 65 536 lignes à fusionner, la boîte propose de réduire la grille.

- Mires de PhotoCraft. Sur 200 × 150 pixels avec un Négatif masqué à moitié, 169 nœuds sur
  343 sont inversés, 174 restent intacts. Le gris moyen vaut exactement 0,5. Contrôles sur une
  image de 1 × 1 et une autre de 200 000 × 150 000, un calque vert à demi opaque, les réglages
  cachés, les sélections mixtes, le masquage fort et les profondeurs de 8, 16 et 32 bits.
- Mêmes essais de lecture qu’en série 48 sur la grille flottante. Sur 255, les écarts mesurés
  restent sous 0,001 en CUBE et CSP et sous 0,032 en 3DL sur la rampe complète avec OpenColorIO.
  Le problème des rampes sombres de ce lecteur persiste. FFmpeg reste à un niveau près à 17 points.
  Dans Imagine, la mention de profondeur en tête d’un export 3DL distingue un maximum de 1 sur
  4 095 d’un blanc normalisé. Les six grandes grilles texte ont les comptes et les 343 nœuds
  attendus. La lecture directe du lien ICC donne un écart inférieur à 0,002 sur 255.

**Série 50.** Export AVIF d’une image fusionnée avec libheif. Le module AOM de l’AppImage
produit du 4:4:4, avec compression sans perte de l’alpha. Les autres encodeurs AV1 peuvent
avoir des options différentes. Le format reste lisible sans encodeur et disparaît alors des
choix d’enregistrement. Un document de 16 ou 32 bits est ramené à 10 bits par composante.

- Deux séries de 32 fichiers, libheif 1.23.7 et 1.17.6 (Ubuntu 24.04). Quatre tailles de
  1 × 3 à 96 × 98, 8 et 10 bits, avec ou sans alpha, qualités 19 et 92, profil Display P3.
  Relecture avec Imagine et avec avifdec. Le profil, les dimensions et la profondeur sont
  conservés. Les 64 images relues en 8 bits ont la transparence attendue au niveau près,
  avec un écart maximal de 8 sur 255 pour les couleurs sur l’ensemble des deux qualités.
- Avec et sans les modules d’Ubuntu, les formats proposés et les options d’enregistrement
  correspondent à la présence de l’encodeur. Sans module, le moteur refuse l’écriture avec un
  message explicite. Les fichiers sources HEIC et HEIF restent en lecture seule.
- Les boîtes d’options d’enregistrement utilisaient deux noms pour un même contexte de traduction.
  Le catalogue anglais emploie désormais le même nom que les boîtes.

**Série 51.** Transparence DDS. Le choix initial suit PhotoCraft, qui privilégie la couche
alpha si elle est seule dans une image en couleur. Imagine permet aussi de choisir la transparence
des calques ou l’une des couches alpha. Les tons directs et le masque temporaire sont exclus.
BC4 et BC5 signalent la perte de l’alpha. Les mipmaps en gris et en couleur pondèrent les
composantes par l’opacité, à la différence de la moyenne simple de PhotoCraft.

- Un damier de rouge opaque et de bleu transparent de 8 × 8 pixels donnait un dernier niveau violet
  (128, 0, 128, 128). Il garde maintenant le rouge (255, 0, 0, 128).
- Relecture indépendante avec Pillow de 20 fichiers, sans compression et en BC1, BC2 et BC3.
  Les 2 132 pixels des 64 niveaux, de 1 à 17 pixels de côté, gardent la couleur visible et
  l’opacité attendue compte tenu de la compression. Contrôles complémentaires en gris avec alpha,
  sur une colonne seule et avec une couche manquante ou de taille incorrecte.

**Série 52.** Ouverture WebP. Sans le module WebP facultatif de Qt, les listes de formats
l’omettaient et l’ouverture renvoyait « Unsupported image format ». Le lecteur et le codeur
liés à Imagine utilisent libwebp pour la lecture, les aperçus et les exportations. Lorsque
les deux modules coexistent, Imagine choisit le sien pour l’orientation EXIF et l’animation.

- Le WebP RVB de 1 024 × 1 024 pixels qui reproduisait la panne s’ouvre dans la fenêtre
  principale. Les 1 048 576 pixels décodés sont identiques à ceux de Pillow.
- Contrôles avec et sans le module WebP de Qt. Huit orientations EXIF sur une mire de 17 × 9
  pixels avec transparence et profil ICC. Les trois images d’un WebP animé de 7 × 5 pixels
  conservent leurs couleurs et leur opacité. Durées lues de 90, 120 et 150 ms.
- Dans « Enregistrer pour le Web », le formulaire qui contient la ligne du cache gère
  directement sa visibilité. Le contrôle sous UBSan ne signale plus de conversion invalide
  à l’ouverture du dialogue et au changement de format.

**Série 53.** Outil Déplacement sur les formes. La zone à rafraîchir était calculée d’après
les pixels du calque. Sur un calque de forme, ces pixels sont absents et la zone était vide.
Le tracé se déplaçait dans le document, mais la vue gardait la forme à son ancienne place.
Seuls les calques de pixels sans masque de fusion utilisent désormais ce calcul.

- Rectangle, ellipse, triangle et polygone tracés à la souris. Les quatre reproduisaient
  le défaut. La couleur affichée suit maintenant le glisser, y compris au passage d’une tuile
  à l’autre, au relâchement, après Annuler et après Rétablir.
- Contrôle supplémentaire sur un rectangle avec un contour intérieur de 6 pixels déplacé
  de 10 pixels par Maj + flèche. Mêmes résultats en rendu logiciel et en OpenGL sous Xvfb.

**Série 54.** JPEG XL. Lecture du flux nu et du conteneur, avec reconnaissance d’après le
contenu. La qualité de 1 à 100 est mémorisée séparément de celle de l’AVIF. Les animations
sont refusées et un message signale les couches supplémentaires qui ne sont pas conservées.

- Les versions 0.7 et 0.13 de libjxl relisent chacune les 48 exports de chacune des deux
  versions. Gris et RVB de 51 × 29 pixels, avec et sans transparence ou profil ICC, en 8,
  16 et 32 bits flottants, aux qualités 91 et 100.
- À 100 %, le lecteur indépendant jxl-oxide restitue les valeurs des 48 exports sans perte.
  Les deux versions d’Imagine restituent aussi les pixels de huit images produites par cjxl
  à partir de PNG de référence en 8 et 16 bits.
- Sur de petites images flottantes, le prédicteur automatique pouvait faire échouer l’écriture
  ou modifier des valeurs. Avec la prédiction nulle à 100 %, chacune des deux versions restitue
  bit pour bit les 456 mires HDR, y compris les valeurs négatives et supérieures à 1.

**Série 55.** JPEG 2000. Les fichiers JP2 conservent les gris, les couleurs, la transparence
et le profil ICC. À 100 %, l’encodage réversible conserve les composantes de l’image fusionnée
en 8 et 16 bits. Un message prévient de la conversion des documents 32 bits en 16 bits.
Dans un flux J2K sans conteneur, Imagine interprète la dernière composante comme une opacité
si le fichier en a deux ou quatre. Les DICOM compressés restent hors de cet essai.

- Les versions 2.5.0 et 2.5.4 d’OpenJPEG relisent les 128 sorties de chacune, de 1 × 1
  à 260 × 260 pixels, avec et sans profil, aux qualités 86 et 100.
- Le décodeur JPEG 2000 de FFmpeg restitue les pixels des 32 JP2 de 51 × 29 pixels
  enregistrés sans perte. Dans l’autre sens, les deux versions lisent sans écart huit JP2
  et huit J2K produits par FFmpeg. Les JP2 gris et alpha de FFmpeg sont marqués sYCC malgré
  l’absence de chrominance. Une mire indépendante de 3 × 2 pixels couvre ce cas dans l’interface.

**Série 56.** Options JPEG. Le nombre de balayages s’active en mode Progressif, modifie
l’estimation du poids et se mémorise après validation. Annuler laisse intacts le fichier
et le dernier choix. La ligne de base optimisée ajuste les tables de Huffman, y compris en 4:2:0.

- Essai sur une mire de 513 × 321 pixels. Photoshop 28.1 et Imagine produisent chacun 195 JPEG,
  soit treize crans de qualité, trois modes (gris, RVB et CMJN) et cinq choix de format (standard,
  optimisé, progressif à 3, 4 et 5 balayages). Les séquences de passes, le sous-échantillonnage et
  les intervalles de redémarrage concordent. Les tables de quantification peuvent différer.
- En RVB, les choix 3, 4 et 5 donnent respectivement 7, 10 et 14 marqueurs SOS. Les hautes
  fréquences sont transmises séparément pour chaque composante. Le passage de 4:2:0 à 4:4:4
  se fait entre les crans 6 et 7. Pillow retrouve, pour les 156 variantes d’Imagine, les
  pixels de la version standard correspondante.

**Série 57.** Lecture des TIFF à compression JPEG (code 7). Les bandes et tuiles
peuvent contenir leurs propres tables ou utiliser celles de l’étiquette 347. L’ancien
codage JPEG (code 6) et les couches supplémentaires entrelacées restent exclus.

- Ouverture de 15 fichiers Photoshop 28.1 et de 32 fichiers libtiff, en niveaux de gris,
  RVB direct, YCbCr et CMJN. Les trois documents Photoshop à calques conservent chacun
  leurs deux calques. Les 46 images fusionnées lisibles par Pillow et libtiff concordent
  au pixel près.
- Pour le CMJN sous-échantillonné que libtiff refuse, comparaison avec une copie sans
  compression réenregistrée par Photoshop. La répétition des valeurs de magenta et de
  jaune ramène l’écart maximal de 33 à 1 sur 255.
- Le test automatique lit les six tuiles d’une mire de 37 × 19 pixels en ordre Macintosh,
  vérifie les bords incomplets et rejette une table de quantification endommagée.

**Série 58.** Écriture des TIFF à compression JPEG. La qualité de 0 à 12 concerne
l’image fusionnée et les niveaux de la pyramide. Le choix reste grisé pour les couches
séparées, la transparence, les couches supplémentaires, les profondeurs supérieures à
8 bits, les modes autres que gris, RVB ou CMJN et les largeurs supérieures à 65 500 pixels.

- Essai de 72 TIFF à plat, en gris, RVB et CMJN, aux qualités 0, 4, 6, 7, 8 et 12, sur
  deux tailles de mire et dans les deux ordres d’octets. Pour les trois TIFF à calques,
  Imagine relit la pile Photoshop puis la réécrit en ordre Macintosh. Pillow et Imagine
  décodent les mêmes pixels pour les 75 images fusionnées.
- Photoshop 28.1 retrouve deux calques dans chacun des trois TIFF. Comparaison des
  fichiers aplatis avec les copies sans compression de Photoshop. Sur la mire RVB au
  cran 4, garder la couleur à pleine résolution (4:4:4) ramène l’écart maximal de 117 à
  2 sur 255. Au cran 8, l’écart maximal est également de 2. En gris au cran 8 et en
  CMJN au cran 12, il est de 1.
- Les tests contrôlent les limites de bandes, le profil ICC, la pyramide, les choix
  incompatibles et le maintien de la qualité après annulation du dialogue.

**Série 59.** Calques vers fichiers. Le choix « JPEG (fond blanc) » active la qualité
de 0 à 12 pour le TIFF. Les autres compressions gardent la transparence. Le test du
dialogue passe de TIFF à Targa puis à PNG-8 et vérifie que la qualité cesse de s’appliquer.
Sur un calque rouge entouré de transparence, les TIFF JPEG aux crans 1 et 12 ont des
tailles différentes. Le cran 12 conserve le rouge à cinq niveaux près, sur fond blanc
avec profil ICC. Le TIFF ZIP du même calque conserve ses pixels transparents.

**Série 60.** Écriture des TIFF à calques en ordre Intel. Les tailles, les signatures,
les champs numériques et les descripteurs de calques sont convertis dans les deux sens.
Les images incorporées, les données brutes et les chaînes conservent leur encodage.
Un bloc non reconnu interrompt la conversion et propose de choisir Macintosh.

- Sur 446 PSD et PSB, les 892 blocs de calques produits en RLE et ZIP sont identiques
  octet par octet après conversion en ordre Intel et retour en ordre Macintosh.
- Pour dix mires (réglages, texte, masque vectoriel, style, traits, liens en 8, 16 et
  32 bits, galerie et cadres), les deux compressions conservent les pixels de l’image
  fusionnée et le nombre de calques à la relecture. Photoshop 28.1 ouvre et réenregistre
  une variante de chaque mire. Imagine retrouve les mêmes nombres de calques et les
  mêmes profondeurs sur les dix copies.
- Les trois mires à liens sont aussi vérifiées avec le lecteur d’images de l’application.
  Le PNG incorporé reste un objet dynamique aux trois profondeurs. Seuls les deux liens
  externes sans source sont signalés, avant et après le passage par Photoshop.
- Les tests automatiques vérifient les deux ordres, le choix par défaut, le refus d’un
  bloc inconnu, les groupes, le masque, l’opacité, le mode de fusion et une image
  fusionnée compressée en JPEG avec calques ZIP.

**Série 61.** Fichier › Scripts › Chargement de plusieurs fichiers DICOM. Le dossier
est lu sans parcourir les sous-dossiers. Les fichiers signés DICM sans extension, DCM,
DC3, DIC et DICOM sont classés par nom, en tenant compte des nombres. Les images du
premier fichier sont en haut. Les calques numérotés ne reprennent pas les noms des
fichiers. L’annulation et les erreurs laissent les documents ouverts intacts.

- Comparaison avec pydicom 3.0.2 sur 30 mires synthétiques de trois images chacune.
  VR explicite dans les deux ordres d’octets et VR implicite en ordre Intel. Gris
  MONOCHROME1 et MONOCHROME2 en 8, 16 et 12 bits signés sur 16, RVB entrelacé et
  par couche en 8 et 16 bits. Les 90 images concordent au pixel près. Le chargement
  du dossier produit une pile de 90 calques.
- Le test d’interface ouvre le sélecteur de dossier par la commande du menu et charge
  six calques de tailles, modes et profondeurs différents. Le test du moteur rejette
  les nombres d’images invalides et les données de pixels tronquées, même lorsqu’une
  autre balise suit les pixels.

**Série 62.** DICOM en RLE sans perte. Chaque fragment contient une image, avec un
segment par octet de composante. Le décodeur vérifie les limites des lignes et des
segments ainsi que la table de décalages lorsqu’elle est présente.

- Les 80 fichiers de pydicom 3.0.2 contiennent chacun trois images, avec des aplats
  et des motifs de 17, 127, 128 ou 513 pixels de large. Les 240 images concordent au
  pixel près en gris et en RVB, en 8 et 16 bits, y compris les gris signés sur 12 bits.
  Le script charge les 240 calques dans le même document.
- Les tests vérifient les octets de poids fort et faible des plans 16 bits, le RVB,
  les tables vides et renseignées, les décalages erronés, les segments incomplets et
  les nombres d’images incohérents.

**Série 63.** DICOM en JPEG de base. Le lecteur rejoint les fragments de chaque
image d’après la table de décalages ou, si elle est vide, les marqueurs JPEG.
Les dimensions, la profondeur et le nombre de composantes sont contrôlés avant
la lecture des lignes.

- Les 120 fichiers produits avec pydicom contiennent chacun trois images, en un,
  deux ou cinq fragments, avec ou sans table. Les 360 images correspondent aux
  pixels lus par Pillow en MONOCHROME1 et 2, RVB, YBR_FULL et YBR_FULL_422. Le
  chargement du dossier produit 360 calques.
- Les tests couvrent les gris inversés, le décodage couleur, les dimensions qui
  contredisent le JPEG, les décalages incorrects et les fichiers incomplets.

**Série 64.** DICOM en JPEG 2000, avec ou sans perte. Le décodeur vérifie les
dimensions, les composantes, la précision et le signe du flux J2K avant de lire
les pixels. Il conserve les gris inversés et laisse OpenJPEG restituer les
couleurs des images YBR_RCT et YBR_ICT.

- Les 112 fichiers produits avec pydicom et OpenJPEG contiennent 336 images sur
  un ou trois fragments, avec ou sans table de décalages. La pile a 336 calques.
  Les pixels correspondent aux sources en mode sans perte et aux plans PGX
  d’OpenJPEG en mode avec perte, y compris les gris signés sur 12 bits.
- Les tests du moteur vérifient les gris et le RVB sur 8 et 16 bits. Les conteneurs
  JP2 placés dans les fragments, les canaux alpha et les dimensions incohérentes
  sont refusés.

**Série 65.** Textures DDS BC6H et BC7 avec en-tête DX10. Le lecteur de blocs
bcdec 0.985 conserve les hautes lumières et les valeurs négatives du BC6H signé.
Le BC7 garde les quatre composantes, y compris l’alpha.

- Les 20 textures synthétiques couvrent les 14 modes BC6H et les 8 modes BC7,
  avec des dimensions de 1 × 1 à 512 × 510 pixels. Les 82 244 blocs donnent
  1 307 336 pixels. Le contrôle sous ASan et UBSan passe aussi.
- En BC6H, Imagine restitue les valeurs flottantes d’OpenGL sur NVIDIA. Mesa
  diffère sur quatre octets d’une texture signée. En BC7, Imagine, Mesa et Pillow
  concordent. Les 298 octets qui diffèrent sur NVIDIA relèvent tous du mode 2.
- Les tests couvrent un bloc de ce mode, la transparence, les quatre coins
  d’une image de 5 × 5 pixels, un bloc tronqué et le refus de l’alpha prémultiplié.

**Série 66.** Textures cubiques DDS et tableaux DX10. Chaque face ou élément
devient un calque à pleine résolution. Les autres calques sont masqués pour que
leurs pixels ne passent pas à travers les zones transparentes du premier.
L’écriture DDS reste limitée à une texture 2D.

- Le contrôle porte sur les 63 combinaisons non vides de faces d’un ancien en-tête
  et 32 tableaux ou cubes DX10, avec ou sans niveaux de mip. Sur les 600 calques de
  ces 95 fichiers, les noms, l’ordre, la visibilité et les pixels correspondent.
- Les tests vérifient les décalages entre les faces en BC1 et BC4, les tableaux de
  deux cubes, les dimensions impaires, les niveaux de mip et les données tronquées.

**Série 67.** Filtre › Correction de l’objectif › Rechercher en ligne. Le premier
accès télécharge le catalogue Lensfun depuis GitHub. La recherche par fabricant,
objectif ou monture se fait localement, sans envoyer la photo ni les EXIF.
Les profils rectilinéaires choisis sont conservés avec les préréglages et les actions.

- Le catalogue du 21 décembre 2026 contient 1 512 profils rectilinéaires avec
  des mesures de distorsion. Le téléchargement réel et la réouverture dans un
  environnement sans accès au réseau retrouvent le Canon EF-S 10–22 mm.
- La comparaison avec Lensfun 0.3.99 porte sur les 1 334 références dont le nom
  correspond sans ambiguïté. Aux focales mesurées, les écarts restent inférieurs
  à 0,001 pixel sur 117 820 points de géométrie et 62 120 positions de couleur.
  Pour le Tamron 35–70 mm, le banc sélectionne explicitement les deux mesures
  PTLens mêlées au modèle poly3 dans la même fiche.
- Les 103 660 mesures de vignetage concordent à 0,00003 près après limitation du
  gain à 20. Une courbe négative en dehors du cercle utile laisse le bord noir.
  Entre les mesures, Imagine conserve son interpolation par focale, ouverture
  et distance. Les profils fisheye locaux restent accessibles au format LCP.

**Série 68.** Correction de l’objectif par lots. La boîte affiche le profil
retenu et enregistre la fiche Lensfun avec les réglages. Un profil LCP local
ou la correspondance par focale restent disponibles.

- Le test choisit un profil dans le catalogue local, rouvre les réglages, efface
  le cache de test et vérifie que la grille est corrigée. Une fiche illisible
  est signalée avant toute écriture.
- Un zoom synthétique corrige deux grilles du même dossier. L’image sans EXIF
  prend la première focale et celle dont les EXIF indiquent 16 mm retrouve
  exactement les pixels prévus pour la mesure à cette focale.

**Série 69.** Zone de mise au point. Les deux cases Auto affichent les
valeurs estimées et peuvent être désactivées séparément. Le bruit est estimé
sur les plages peu texturées. Après soustraction du bruit, un seuil d’Otsu
sépare les valeurs de netteté en deux groupes dont on prend le milieu des moyennes.

- Les tests comparent le masque en réglage manuel, le damier sur fond lisse,
  deux niveaux de grain, un aplat et une image trop petite. Les changements
  de réglages conservent les retouches au pinceau.
- Sur 15 scènes synthétiques de 349 × 207 à 3 043 × 2 097, changer la plage
  ne relit aucun pixel du document. La petite mire très bruitée reste difficile
  à séparer du fond. Aucun étalonnage sur les valeurs de Photoshop.

**Série 70.** Remplissage d’après le contenu. Le panneau Aperçu indique
l’avancement des passes de recherche et de vote, pondérées par la surface
à traiter à chaque résolution. Changer les options interrompt aussi les
recherches en cours à l’intérieur des bandes.

- Les tests comparent les pixels produits avec ou sans suivi de progression,
  vérifient que le pourcentage augmente et interrompent le travail en cours.
- Le test d’interface enchaîne plusieurs changements, puis Appliquer pendant
  un calcul. Les résultats et les notifications d’un ancien aperçu sont ignorés.
  La barre disparaît aussi en échantillonnage personnalisé sans source.

**Série 71.** Pièce en mode Normal. L’aperçu calcule le raccord de lumière
sur une grille visant 128 × 128 cellules, avec le pas maximal de 64 de
PhotoCraft. Le résultat interpolé s’ajoute à la texture source d’origine.

- Essais en Source et Destination avec des rayures d’un pixel et une
  sélection adoucie. Le test d’interface déplace la pièce deux fois,
  vérifie l’absence de trace à la position intermédiaire, annule et rétablit.
- Sur sept mires de 64 à 1 523 pixels de côté, l’écart maximal avec le
  calcul complet est d’un niveau sur 255. Pour la mire de 1 024 pixels,
  les médianes de trois passages sur la machine de test sont de 59 ms
  en aperçu et 493 ms au calcul complet.

**Série 72.** Déplacement basé sur le contenu. Les pixels de la sélection
suivent le pointeur sans modifier le document. L’aperçu tient compte du masque
et du choix d’échantillonner tous les calques. Échap restaure aussi la zone
d’origine pendant un glisser avec la Pièce.

- Le test lit les pixels affichés sur la toile et ceux du calque pendant le
  geste, annule, recommence et vérifie le dépôt. L’historique reste intact
  jusqu’à la validation.

**Série 73.** Transformer en cas de dépôt. Modifier ou fermer le cadre interrompt
la recherche de textures et le remplissage de l’ancienne position. Les deux
modifications restent provisoires jusqu’au terme du calcul.

- Le test interrompt la lecture de la zone d’origine après la pose sur la cible.
  Les deux zones conservent leurs pixels. Un calcul annulé avant de commencer
  n’écrit rien non plus.

**Série 74.** Transformer en cas de dépôt. La première passe des grandes
sélections travaille sur une grille d’environ 25 600 pixels au maximum pour
la zone la plus grande. Les deux fenêtres d’échantillonnage sont traitées
séparément. Au retour, le masque en pleine résolution fixe les limites de
la zone déplacée. Le second calcul repart des pixels d’origine.

- Le test couvre une sélection elliptique déplacée, tournée et étendue,
  ainsi que l’annulation du calcul et les petites sélections.
- Essais de six tailles de grille sur trois déplacements, dont une rotation
  de 90° et une symétrie tournée de 42°. Aucune modification hors des zones
  attendues. La grille de 160 × 160 donne un premier rendu en 140, 324 et
  155 ms sur cette mire. Les calculs complets prennent 185, 537 et 245 ms.
  Le premier rendu est plus doux, en particulier sur les détails fins.

**Série 75.** Style de calque. Les effets définis par défaut utilisent le
format de style d’Imagine et une entrée distincte par type dans les préférences.
L’ombre portée, la lueur interne et l’incrustation en dégradé continuent à
reprendre les derniers réglages validés pendant la session.

- Le test enregistre un contour de 37 pixels, le rétablit après modification,
  ferme la boîte et vérifie la relecture. Une valeur tronquée ou d’un autre
  type laisse les réglages d’usine en place.

**Série 76.** Panneau Styles. F2 et le menu contextuel proposent de renommer
un style ou un groupe de l’utilisateur. Le renommage conserve les effets et la
sélection dans la liste. Un nom déjà pris reçoit un numéro comme à l’importation.

- Les tests vérifient les noms accentués, les homonymes, le refus d’un nom vide,
  l’annulation, la protection des styles fournis et les données enregistrées.
  Renommer un style ne l’applique pas au document.

**Série 77.** Vue en grille du panneau Styles. Le menu bascule entre grille
et liste. Les vignettes se répartissent selon la largeur du panneau.
Le filtre propose tous les styles ou un groupe. La boîte Style de calque
garde sa liste indépendante du choix du panneau.

- Le test passe de la liste à la grille, filtre un groupe, applique un style,
  change de vue, vérifie la mémorisation à la réouverture, renomme le style
  avec F2 et le supprime. Changer de vue ne réapplique pas le style.

**Série 78.** Outil Déplacement. Ctrl + clic ajoute ou retire un repère
sans créer d’état d’historique. Ctrl + glisser conserve le déplacement.

- Le test sélectionne des repères avec Ctrl et Maj, en efface deux d’un coup,
  annule la suppression et déplace un repère avec Ctrl depuis Déplacement et
  Rectangle de sélection.

**Série 79.** Journal des mesures. Le texte tabulé (`.txt`, `.tsv`) et le CSV
partagent l’ordre des colonnes et le traitement des cellules destinées aux
tableurs. Imagine vérifie l’écriture avant de remplacer le fichier.

- Les tests couvrent les virgules, guillemets, retours à la ligne, tabulations,
  noms accentués et textes pouvant être interprétés comme des formules.
- Dans l’interface, l’export du journal complet en CSV puis d’une seule mesure
  en `.txt` et `.TSV` conserve le facteur et les unités de l’échelle.

**Série 80.** Analyse. Les échelles et les points de données ont chacun
leurs paramètres prédéfinis. Les longueurs minimales valent 0,0001.
Le nom peut contenir des accents et des barres obliques. Les points de
données utilisent leurs clés indépendantes de la langue de l’interface.

- Le test enregistre une échelle, annule la boîte, la rouvre puis applique
  l’échelle. Il refuse puis accepte la suppression, ignore une échelle
  invalide et vérifie que les trois cases Nombre restent synchronisées.

**Série 81.** Échelle de mesure. Une règle temporaire sur la vue active
met à jour la longueur en pixels. Maj contraint l’angle par pas de 45°.
Échap pendant le glisser restaure la ligne et la longueur précédentes.

- Le test trace une diagonale de 150 pixels, annule un déplacement
  d’extrémité et valide une échelle de 150 pixels pour 2,5 cm. La ligne
  du document reste intacte. Une seule annulation rétablit l’échelle.
  Un deuxième essai ferme la boîte avec Échap sans changer l’échelle.

**Série 82.** Courbes et Niveaux. L’alerte d’écrêtage des ombres
ou des hautes lumières utilise les valeurs de l’image fusionnée avant la
conversion vers les couleurs de l’écran. Elle disparaît au relâchement.
Les calques, l’historique et l’export ne reçoivent pas les couleurs d’alerte.

- Essais en 16 bits sur deux valeurs proches des limites et en 32 bits
  sur un rouge supérieur à 1. Le test d’interface déplace les deux points
  de Courbes, annule, puis valide les Niveaux et annule l’opération.

**Série 83.** Courbes. Le menu de la roue dentée enregistre et charge les
paramètres prédéfinis PhotoCraft 0.24.6 (`.pcrv`, version 1). La suppression
dans la liste ne touche pas au fichier. Comme dans PhotoCraft, la liste
est limitée à 1 000 entrées et chaque fichier à 1 Mio.

- Dans Propriétés, la liste et sa roue dentée occupent toute la largeur
  disponible. Contrôle du panneau de 315 × 390 pixels sans défilement horizontal.

- PhotoCraft 0.24.6 a généré 120 fichiers par points ou au crayon en RVB, CMJN,
  Lab et niveaux de gris. Imagine les a relus et réenregistrés. PhotoCraft
  retrouve les mêmes valeurs pour les 120 courbes, avec et sans contrôle mémoire.
- Les tests couvrent les courbes RVB, CMJN et Lab, les valeurs fractionnaires,
  les couches absentes et les courbes au crayon. Un essai dans la boîte
  charge, enregistre, supprime et rappelle un paramètre après réouverture.

**Série 84.** Tons foncés/Tons clairs. Les dix valeurs de la boîte sont
enregistrées dans un fichier JSON ou comme valeurs par défaut. Seuls les
réglages explicitement mémorisés persistent après annulation. Le fichier
utilise les paramètres de `image.adjustments.shadowsHighlights` de PhotoCraft.

- PhotoCraft 0.24.6 a appliqué le fichier enregistré par Imagine à une image
  RVB de 128 × 96 pixels, avec un écrêtage des blancs de 0,125 %.
- Tests avec et sans contrôle mémoire. Enregistrement, chargement, refus
  d’une valeur hors plage sans modification, réouverture et réinitialisation.

**Série 85.** Correspondance de couleurs. Les deux ordres d’une table
`.cube` 3D (#14423) sont modifiables sans rouvrir le fichier et conservés
dans le document, y compris les PSD et PSB. Les tables 1D, les fichiers
`.3dl` et `.look` et les looks intégrés gardent leur propre ordre.

- Les quatre combinaisons donnent les mêmes valeurs que la commande directe
  de PhotoCraft 0.24.6 sur un pixel rouge en 8, 16 et 32 bits.
- Imagine a rouvert 24 PSD et PSB couvrant les quatre combinaisons et les
  trois profondeurs. Sur les mires de 17 × 17 pixels, l’écart maximal est
  d’un demi-niveau en 8 bits et nul en 16 et 32 bits.
- Photoshop 28.1 a reconnu les quatre calques de correspondance et enregistré
  les quatre mires 8 bits en TIFF avec un écart maximal d’un demi-niveau.
  À la réouverture des PSD et PSB, le rendu de PhotoCraft 0.24.6 en ligne
  de commande suit l’ordre par défaut pour les quatre combinaisons.

**Série 86.** Correspondance de couleurs. Transformation directe par Little CMS
pour les profils ICC abstraits Lab ou XYZ et les liens RVB vers RVB. Le fichier
`.imagine` garde le profil, l’espace RVB du réglage abstrait et une grille de
secours 33³ pour les anciens lecteurs. Les PSD et PSB conservent le profil
d’origine dans le calque de réglage.

- Après réouverture de 16 PSD et PSB, comparaison à Little CMS sur 524 288
  pixels en sRVB, Display P3, RVB compatible Adobe et sRVB linéaire.
  Aucun écart sur les valeurs 8 bits. Une première version utilisant une
  grille 65³ perdait jusqu’à dix niveaux sur les profils abstraits.
- Photoshop 28.1 a reconnu les quatre calques de l’essai. Les deux liens
  donnent les mêmes pixels. Sur le profil abstrait en sRVB, l’écart moyen
  est de 0,52 niveau et le maximum de 9. Le retour du document Display P3
  est en sRVB 2014 sur le banc, ce qui empêche une comparaison à profil égal.

**Série 87.** Correspondance de la couleur. Le fichier JSON de statistiques
contient les moyennes et écarts types Lab D50 utilisés par Imagine. La source
peut être un document, un calque, une sélection ou un fichier de statistiques.
Les changements de curseur réutilisent les mesures. Si la cible est aussi la
source, le calcul se fait sur les pixels d’origine, avant l’aperçu.

- Test avec et sans contrôle mémoire. Sur une mire bicolore, mesure du seul
  aplat vert malgré la neutralisation en cours, fermeture du document et
  chargement sur une image grise. L’aplat retrouve le vert à un niveau près.
- Un écart type négatif est refusé sans perdre les mesures déjà chargées.
  L’annulation restaure le gris de départ.

**Série 88.** Virage HDR. Les préréglages Photoshop `.hdt` (hdrt 3, hdra 6)
conservent la méthode, les réglages avancés, le lissage, la courbe et ses
sommets. Adaptation locale et Exposition et gamma ont chacune leur couple
de valeurs. Retirer un préréglage de la liste conserve son fichier.

- Lecture et réécriture à l’octet près des 16 préréglages fournis avec
  Photoshop et de quatre variantes enregistrées dans Photoshop 28.1.
  Le même logiciel a chargé et réenregistré à l’identique un fichier créé
  par Imagine avec des sommets et le lissage activé.
- Vérification du lissage sur une transition entre deux gris. Tests de
  rejet des fichiers tronqués, des points désordonnés et des valeurs hors
  limites. Essais de la liste, des changements de méthode et de la remise
  à zéro avec et sans contrôle mémoire.

**Série 89.** Remplacement de couleur. La pipette reste disponible sur
la vue pendant toute la durée de la boîte. Elle partage avec Plage de
couleurs le curseur, les touches temporaires et la prise sur la vignette.

- Sur une image bicolore, prélèvement direct du premier aplat, ajout du
  second avec Maj, retrait avec Alt et retour au bouton sélectionné.
  Ctrl montre l’image sous le masque tant que la touche reste enfoncée.
- Contrôle des couleurs d’origine sous l’aperçu et du rayon localisé.
  La validation produit une seule étape d’historique. Les tests de la
  pipette passent aussi sous X11 sur un écran virtuel.

**Série 90.** Image › Analyse. Les sous-menus Définir l’échelle de mesure
et Sélectionner des points de données affichent les préréglages à la suite
des commandes fixes. Les boîtes et les sous-menus relisent les mêmes valeurs.

- Contrôle dans Photoshop 28.1 sur une mire réglée à 100 pixels pour 2,5 mm.
  La boîte propose l’enregistrement et la suppression de l’échelle. Le bouton
  Charger, grisé dans Imagine, était absent de la boîte de référence.
- Essais avec une échelle invalide, un nom comportant une esperluette et
  une barre oblique, ouvertures répétées et suppression. Une seule étape
  d’historique pour l’échelle, annulable. Le choix de points de données
  reste actif à la réouverture de la boîte.

**Série 91.** Fusion HDR Pro. L’aperçu utilise les mêmes expositions et
le même alignement que le document final. Pour les grandes images, il réduit
les sources à 512 × 384 pixels au plus et adapte le rayon à cette échelle.
Il garde en mémoire la radiance des deux variantes, avec et sans suppression
des fantômes. Les changements de tonalité réutilisent cette radiance.

- Mire de trois expositions à −2, 0 et +2 IL. Sur les 3 072 pixels, l’écart
  entre l’aperçu à taille réelle et le composite 16 bits affiché ne dépasse
  pas un niveau sur 255. En 32 bits, l’image linéaire reste indépendante
  des réglages de tonalité.
- Essais de la boîte avec changements d’exposition et de profondeur.
  Annuler conserve le document actif et les réglages précédents.

**Série 92.** Fusion HDR Pro et Virage HDR partagent leur liste de
préréglages et le menu de fichiers `.hdt`. En adaptation locale, l’onglet
de la courbe affiche l’histogramme du résultat prévisualisé. La case Sommet
marque une rupture de tangente sur le point sélectionné. Les réglages de
tonalité sont sans effet sur la radiance 32 bits.

- Réutilisation dans Fusion HDR Pro d’un fichier chargé par Virage HDR.
  Conservation du lissage, des deux sommets, des valeurs d’exposition et
  de gamma propres à chaque méthode. Par défaut rétablit le rayon de 6 px
  de la fusion.
- Ajout d’un point sur la courbe avec actualisation de l’aperçu. Vérification
  de la relecture des réglages et du retour aux valeurs précédentes après
  annulation.

**Série 93.** Filtre › Flou › Flou radial. Le carré du centre montre
des arcs pour la rotation et des segments dirigés vers le centre pour
le zoom. Leurs longueurs suivent les valeurs du filtre. La méthode et la
qualité sont placées à gauche du carré.

- Comparaison visuelle dans Photoshop 28.1 pour les deux méthodes aux
  quantités 1, 10, 30, 55 et 100, au centre et après déplacement.
- Essais du clic, du glisser, des flèches et de la touche Début. Sur une
  mire noire et blanche, contrôle du flou après décentrage, à l’aperçu,
  à la validation et après annulation.

**Série 94.** Filtre › Torsion › Onde. Les réglages Horiz. et Vert.
multiplient le déplacement de leur axe de 1 à 100 %. La longueur d’onde et
la graine aléatoire restent inchangées. Le calcul réutilise le déplacement
de chaque ligne et de chaque colonne.

- Quinze rendus d’une mire de coordonnées dans Photoshop 28.1. Pour les
  ondes sinusoïdales, triangulaires et carrées, la mise à l’échelle agit sur
  un seul axe à la fois. Les déformations de départ restent celles de PhotoCraft.
- À 100 % sur les deux axes, les 72 variantes de contrôle produisent les
  mêmes pixels qu’avant, à l’octet près. Tests d’échelle par axe dans une
  sélection, du filtre dynamique, de la mémorisation et de l’annulation.

**Série 95.** Filtre › Flou › Flou radial. Les actions et les filtres
dynamiques mémorisent la position du centre. Le rendu sur un objet
dynamique rapporte les coordonnées au contenu placé avant filtrage.

- Trois PSD de Photoshop 28.1 avec une, deux puis trois occurrences du
  filtre. Relecture des six centres dans Imagine après enregistrement
  en PSD et en PSB. Photoshop a conservé les trois positions du dernier
  document en réenregistrant chacun des deux formats.
- Rappel du centre par une action, réouverture du filtre, annulation et
  déplacement de l’objet. Les anciens fichiers Imagine sans position
  utilisent le milieu. Un descripteur de point inconnu reste intact.

**Série 96.** Filtre › Renforcement › Netteté optimisée. Deux groupes de
réglages pour les tons foncés et les tons clairs. L’estompage dépend de la
luminosité locale, de la transparence et du contraste des bords. À zéro
sur les deux plages, le calcul reste celui de PhotoCraft.

- Deux mires de 512 × 256 et 47 rendus dans Photoshop 28.1. Sur la première,
  comparaison de la variation introduite par l’estompage pour 30 réglages
  distincts ou répétés. Écart absolu moyen de 0,79 niveau sur 255, avec
  95 % des écarts sous 1,86 niveau. Cette mesure porte sur l’estompage
  seul. L’accentuation de base reste différente.
- Relecture des six valeurs de Photoshop après un passage par Imagine en
  PSD et PSB. Les deux fichiers réenregistrés par Photoshop conservent
  les triplets 54 %, 22 %, 51 px et 38 %, 73 %, 15 px.
- Tests sur le calque de filtre en 8, 16 et 32 bits, sur toute l’image et
  à cheval sur deux tuiles. Le bloc facultatif `LSTN` complète `LFTR` dans
  les fichiers Imagine sans changer la lecture des anciens calques.

**Série 97.** Filtre › Renforcement › Netteté optimisée. Le menu Supprimer
propose les flous gaussien, de l’objectif et directionnel. La correction
du flou de l’objectif emploie une ouverture circulaire. Le flou directionnel
suit le cadran de −180 à 180°. La méthode et l’angle sont enregistrés
dans les actions, les filtres dynamiques et les calques de filtre.

- Vingt-huit rendus sur une mire de points et de bords dans Photoshop 28.1.
  Contrôle de la direction à 0, 45 et 90°, du rayon et du bruit. Les noyaux
  restent des approximations. La réduction du bruit à 50 % atténue les points
  isolés plus fortement dans Photoshop.
- Onze PSD issus de Photoshop, relus après écriture en PSD et en PSB. Dans
  ces objets créés par script, Photoshop a parfois enregistré `lensBlur`
  avec un angle. Le rendu reste alors celui de l’objectif. Pour `MtnB`,
  Photoshop a conservé la correction directionnelle à −45° en réenregistrant
  le PSD et le PSB d’Imagine.

**Série 98.** Filtre › Pixellisation › Demi-teintes couleur. La trame se
calcule sur chaque encre du document CMJN. La boîte nomme les couches actives
et accepte des angles de −10 000 à 10 000°. Sur un masque ou une image en
niveaux de gris, seul le premier angle agit. Le calcul réutilise le rayon de
chaque point dans la tuile et conserve l’origine de la trame.

- Dix-sept TIFF CMJN de 512 × 384 pixels comparés à PhotoCraft 0.24.6.
  Les 13 369 344 valeurs des quatre couches concordent, y compris aux angles
  extrêmes et aux rayons de 4 et 127 pixels.
- Dix rendus CMJN dans Photoshop 28.1 confirment l’ordre des quatre angles.
  La phase et le lissage des points peuvent différer de ceux de Photoshop.

**Série 99.** Filtre › Dernier filtre. La première ligne du menu reprend
le nom du filtre validé. Ctrl + Alt + F et le clic simple répètent le calcul.
Alt fait apparaître des points de suspension si la boîte peut reprendre
ses réglages. Un clic ouvre alors cette boîte. Annuler conserve le filtre
précédent. Sur un objet dynamique, valider en ajoute un nouveau.

- Essai avec un rayon de flou gaussien de 2,4 pixels et une préférence de
  14,5 pixels. Après annulation, la boîte propose encore 2,4 pixels. Modification
  à 6 pixels puis répétition au clavier, par le menu et par une action enregistrée.
- Fibres réutilise le motif et les couleurs validés et rend aux outils leurs
  couleurs courantes. Les filtres sans réglages restent à application immédiate.

**Série 100.** Image › Ton, Contraste et Couleur automatiques. Les trois
commandes reprennent les seuils et les couleurs cibles enregistrés dans
Niveaux ou Courbes. Chacune garde son algorithme. Seule Couleur automatique
reprend l’option « Aligner les tons moyens neutres », conformément au
[guide Adobe](https://helpx.adobe.com/lt/photoshop/using/making-quick-tonal-adjustments.html).
Alt + clic sur Auto ouvre les options dans les deux boîtes.

- Vérification sur une mire dont les ombres extrêmes représentent 1 % des
  pixels et les hautes lumières 2 %. Essais avec des seuils différents,
  des cibles colorées et l’alignement des tons moyens activé puis désactivé.
- Sans préférence enregistrée, les commandes conservent leur comportement
  initial. La méthode de calcul des tons moyens repose sur les médianes.

**Série 101.** Image › Réglages › Niveaux. Huit préréglages dans la liste
et commandes de chargement, d’enregistrement et de suppression dans la roue
dentée. Les actions retrouvent les valeurs des couches même si le préréglage
a été retiré de la liste.

- Fichiers Photoshop `.alv` de 29 entrées et extension `Lvls` jusqu’à 62.
  Le réglage composite et quatre couches sont disponibles. Une couche unique
  utilise le premier enregistrement. Les réglages supplémentaires non neutres
  sont refusés. Le gamma du format va de 0,10 à 9,99.
- Les huit fichiers de Photoshop 28.1 se réécrivent à l’octet près.
  Photoshop a chargé puis réenregistré à l’identique les 630 octets d’un
  fichier d’Imagine comportant une composite et trois réglages RVB distincts,
  dont une sortie bleue inversée.

**Série 102.** Image › Réglages › Courbes. Les fichiers Photoshop `.acv`
complètent les fichiers PhotoCraft `.pcrv`. La liste les garde dans son
format interne. Les actions retrouvent aussi les courbes des couches qui
n’étaient pas affichées pendant l’enregistrement.

- Lecture des versions 1 (masque et extension `Crv `), 4 et 5. Écriture
  en version 4. Entre 2 et 19 points par couche, de 0 à 255. Les entrées
  doivent rester distinctes après arrondi. Sur une seule couche active,
  la première courbe du fichier fait foi.
- Les neuf fichiers de Photoshop 28.1 se réécrivent à l’octet près.
  Photoshop a chargé puis réenregistré une courbe d’Imagine de 78 octets.
  Seul le numéro de version a changé de 4 à 5. Relecture de la version 5,
  export en version 4 et répétition de l’action sur les trois couches RVB.

**Série 103.** Image › Réglages › Courbes. Le format Photoshop `.amp`
conserve les tables de 256 niveaux sans les convertir en points. L’ouverture
active le crayon. Trois tables seules correspondent aux composantes RVB.
Dans les autres cas, la première est la table composite.

- Quinze fichiers réenregistrés par Photoshop 28.1 et comparés à la sortie
  d’Imagine sur des documents RVB, CMJN et en niveaux de gris. Les quinze
  fichiers sont identiques, y compris les tables neutres après le noir.
- Sur une couche unique, vérification de la conversion de cinq jeux de
  trois tables RVB en gris. Les 1 280 valeurs concordent, dont 512 cas
  proches des seuils d’arrondi.

**Série 104.** Image › Réglages › Mélangeur de couches.

- Six choix en RVB, de l’infrarouge noir et blanc aux filtres de couleur.
  La roue dentée charge et enregistre les fichiers `.cha`. Les listes RVB,
  CMJN et Lab sont indépendantes. Les actions gardent toutes les sorties.
- Les six préréglages fournis avec Photoshop 28.1 et trois mélanges de
  contrôle réenregistrés par Photoshop sont relus et réécrits à l’identique.
  Les essais couvrent un mélange RVB, sa variante monochrome avec sorties
  masquées et les quatre encres d’un document CMJN. Le format ne porte
  pas le nom du mode. En trois composantes, un coefficient d’encre noire
  ou une quatrième sortie non nulle entraîne un refus.

**Série 105.** Image › Réglages › Exposition.

- Chargement, enregistrement et liste de fichiers `.eap`. Les trois valeurs
  restent à leur précision d’origine tant que leur champ reste intact.
- Les quatre préréglages de Photoshop et un fichier de contrôle avec
  exposition −1,5, décalage 0,125 et gamma 2,5 passent l’aller-retour
  à l’octet près. Photoshop a aussi réenregistré le fichier de contrôle
  sans changement.

**Série 106.** Image › Réglages › Correction sélective.

- La roue dentée charge et enregistre la méthode et les 36 valeurs des
  neuf gammes dans un fichier Photoshop `.asv`. Changer la gamme affichée
  garde le préréglage actif. Modifier une valeur ou la méthode passe à
  « Personnalisé ». Une action rejoue ces valeurs sans dépendre de la liste.
- Les fichiers de contrôle relatif et absolu produits par Imagine concordent
  à l’octet près avec les fichiers réenregistrés par Photoshop 28.1, y
  compris la remise à zéro des quatre entrées réservées du premier groupe.

**Série 107.** Image › Réglages › Teinte/Saturation.

- Les préréglages `.ahu` conservent le réglage global, le jeu de valeurs
  de Redéfinir, les limites et les corrections des six plages. Les choix
  existants restent aux mêmes places pour les actions enregistrées.
- Les huit fichiers de 100 octets fournis avec Photoshop 28.1 sont relus
  et réécrits à l’identique. Deux essais avec les six plages décalées,
  avec et sans Redéfinir, conservent les 100 octets des réglages après
  passage par Photoshop. La version 28.1 ajoute 92 octets à l’enregistrement.
  Imagine lit cette variante avec les six pastilles et les sept emplacements
  vides observés. Il exporte la version courte et refuse les extensions
  inconnues.

**Série 108.** Image › Réglages › Noir et blanc.

- Les douze choix reprennent les coefficients des fichiers de Photoshop.
  Charger et enregistrer un `.blw` conserve aussi la couleur de teinte RVB,
  même si elle est désactivée. Les actions gardent la couleur exacte en plus
  de la teinte et de la saturation affichées. Le bouton Auto met à jour les
  six curseurs et passe à « Personnalisé ».
- Les douze fichiers fournis avec Photoshop 28.1 et un mélange teinté de
  contrôle conservent leurs coefficients et leur teinte à la précision des
  flottants. Photoshop a rechargé puis réenregistré le réglage de contrôle.
  Seuls le type de préréglage et le nom du fichier changent dans le descripteur.

**Série 109.** Filtre › Dernier filtre › Dispersion.

- Alt + clic propose « Carte précédente » avant les documents ouverts et
  la commande de choix du fichier. La copie de la carte est indépendante du
  numéro d’onglet et conserve la précision des pixels sur un calque ordinaire.
  Un objet dynamique reprend les deux couches incorporées à son filtre.
- Essai après fermeture du document de déplacement. Une annulation et un
  clic simple conservent le décalage initial de deux pixels. Le passage de
  10 à 20 % le porte à quatre pixels. Sur un objet dynamique, 15 % déplace
  le contenu de trois pixels et une annulation n’ajoute aucun filtre.

**Série 110.** Affichage › Format des pixels.

- Le rapport largeur sur hauteur des pixels appartient au document. Il suit
  son historique et ses vues. Désactiver la correction reste un choix
  d’affichage indépendant. Le bloc facultatif `PASP` du fichier Imagine
  conserve le rapport et le nom du format personnalisé.
- Les fichiers PSD et PSB utilisent la ressource 1064, versions 1 et 2.
  Un rapport modifié s’écrit en version 2. Une ressource inchangée est
  conservée, y compris si sa valeur ne permet pas de corriger l’affichage.
  Le format Adobe ne conserve que le rapport.
- Photoshop 28.1 a ouvert les mires de 256 × 128 pixels produites par Imagine
  aux rapports 1,25 en PSD et 2 en PSB. Imagine a relu chaque rapport après
  réenregistrement en PSD, puis 1,4587 après modification dans Photoshop.
  Les dimensions et les pixels du document ne sont pas rééchantillonnés.

**Série 111.** Défilement et correction du format des pixels.

- En vue droite, la barre horizontale mesure la largeur après correction.
  Le déplacement inverse conserve la position dans le document. Si l’image
  dépasse la vue, au moins 100 pixels d’écran de chaque axe restent visibles,
  ou l’axe entier s’il est plus court.
- Essais sur une image de 4 000 × 200 aux rapports 2, 0,5 et 1,4587. Les
  deux butées, le déplacement de la barre, le retour aux bords de l’image,
  le retour aux pixels carrés et la réduction à 5 % sont couverts.

**Série 112.** Correcteur pendant le trait.

- Le pinceau peint le masque du trait. Les mouvements se regroupent sur
  16 ms. L’aperçu calcule le raccord autour de la dernière portion du trait.
  Au-delà de 4 096 pixels, il réduit la grille du raccord de lumière et
  conserve la texture et la couverture à pleine résolution.
- Au relâchement, l’image d’origine est restaurée avant le calcul exact du
  trait entier. L’aperçu en attente est arrêté. Le mode Remplacer conserve
  la couleur de la source dès l’aperçu.
- Sur une mire de 144 × 64, deux taches de niveau 20 retrouvent le gris 180
  du fond pendant le geste, avec une source de niveau 45. Un geste rapide
  donne les mêmes 9 216 pixels. Une seule annulation restaure les deux taches.
  Le test du moteur conserve le damier lors du raccord sur grille réduite.

**Série 113.** Source de duplication.

- L’incrustation du Tampon et du Correcteur suit les changements de pixels
  du document source. Seule la zone touchée est relue, avec la marge des
  styles. Si un filtre peut agir à distance, la fusion entière est refaite.
- Essai sur une mire rouge et blanche. La peinture posée en x = 50 est
  immédiatement visible dans l’incrustation en x = 80, sauf si « Masquer
  automatiquement » est coché. Le même trait prolongé en x = 80 y dépose
  bien le blanc initial. Vérifié pour le calque actif, les calques actif
  et inférieurs et tous les calques, sans étape d’historique supplémentaire.

**Série 114.** Repères commentés des formes et des sélections.

- Le rectangle ou l’ellipse de sélection et les formes en cours de dessin
  s’alignent aussi sur le calque actif. Le cadre d’une forme suit le tracé
  effectif, avec ses contraintes de taille et de proportions.
- Le déplacement du contour utilise les limites initiales de la sélection.
  Le déplacement de ses pixels écarte le calque modifié des cibles.
  La vue efface les anciens repères en entier.
- Essai sur deux carrés. Vérification des verticales à 50 et 90 pixels
  pendant les gestes, de leur disparition au relâchement et de la commande
  qui les masque. Le test vérifie aussi la position des pixels déplacés.

**Série 115.** Repères commentés des tracés.

- La flèche noire utilise le cadre des courbes sélectionnées. La flèche
  blanche suit les points d’ancrage choisis, sans étendre le cadre à leurs
  tangentes. Les composants immobiles du même tracé servent aussi de cibles.
- Essai sur deux carrés. Le déplacement du second fait apparaître les
  repères de bord et de centre aux abscisses 50 et 70. Après annulation,
  le déplacement d’un seul point sur la verticale 90 laisse son voisin
  en 270. Les traits disparaissent au relâchement.

**Série 116.** Intervalles égaux avec l’outil Déplacement.

- Les deux voisins les plus proches servent à prolonger une rangée ou une
  colonne. Entre deux voisins, le calque se place à égale distance de chacun.
  Une cible d’alignement plus proche reste prioritaire. Les mesures suivent
  l’unité des règles et la couleur des repères commentés.
- Essai sur trois rectangles de tailles différentes. À 100 %, le calque
  est attiré à huit pixels d’écran de sa destination et reste libre à neuf.
  Les deux intervalles de 80 pixels sont mesurés en ligne puis en colonne.
  Le test couvre aussi Ctrl en cours de glisser, l’annulation, la sortie de
  la rangée et les trois commandes qui désactivent le magnétisme d’intervalle.

**Série 117.** Mesures au survol avec Déplacement.

- Hors glisser, maintenir Ctrl et survoler le fond montre les marges du
  calque actif. Sur un autre calque, les repères montrent les intervalles
  entre les cadres ou les marges si l’un des cadres englobe l’autre.
  Les mesures disparaissent en relâchant Ctrl et ne changent pas le document.
- Mire de 500 × 350. Les quatre marges mesurent 90, 330, 125 et 175 pixels.
  L’objet à droite se situe à 140 pixels. Celui en diagonale est décalé de
  160 pixels en largeur et de 85 en hauteur. Vérification des captures,
  du masquage des repères et du nombre d’étapes d’historique.

**Série 118.** Nouvel espace de travail.

- Les trois cases de capture sont indépendantes et décochées par défaut.
  Les raccourcis comprennent les lettres des outils et les touches secondaires.
  Les menus gardent la visibilité et la couleur des commandes. La barre
  conserve ses groupes et les outils supplémentaires.
- L’espace retrouve ses modifications en revenant d’un autre espace.
  Réinitialiser le ramène aux réglages enregistrés. Les anciennes dispositions
  à deux champs continuent de ne rappeler que les panneaux.
- Essai de chaque option seule, des trois ensemble et du remplacement d’un
  espace complet par un espace limité aux panneaux. Vérification du rappel
  des touches effacées, des noms d’ensembles, des couleurs et du classement
  des outils après changement de fenêtre.

**Série 119.** Journal des mesures.

- La case Conserver le journal est décochée par défaut. Une fois cochée, elle
  enregistre les mesures, les noms de documents et les compteurs dans un fichier
  local à chaque modification. La décocher efface ce fichier et laisse les
  mesures disponibles dans la session.
- La relecture garde le choix courant des points de données. Le journal est
  remplacé en une seule opération après écriture ou lecture complète. Un fichier
  illisible reste en place avec un avertissement.
- Essais de réouverture après mesures et suppressions, avec règle, unités et
  histogrammes par couche. Les exports CSV et tabulés restent identiques.
  Contrôle de la numérotation, d’un journal tronqué et d’une écriture impossible.

**Série 120.** Exporter sous au format SVG.

- Le document et les calques choisis suivent le même réglage de taille, de
  zone de travail, de transparence et de suffixes que les autres formats.
  Les couleurs sont en sRVB. Seuls les champs de copyright et de contact
  peuvent être intégrés à la demande.
- Les formes unies à un seul tracé en haut de la pile RVB sRVB restent
  vectorielles, y compris les courbes de Bézier et les contours centrés
  continus. Les calques en dessous sont fusionnés dans un PNG intégré.
  Un masque progressif, un effet, un autre mode de fusion ou un contour
  intérieur ou extérieur entraîne aussi la fusion de la forme concernée.
- Essais du déplacement d’un rectangle, d’une ellipse, du cadrage propre
  à chaque calque et du lot à deux tailles. Comparaison du rendu pixellisé
  à celui du document avant et après rognage. Trois SVG relus avec librsvg
  et vérification d’un agrandissement vectoriel à 1 600 %.

**Série 121.** Exportation rapide au format SVG.

- La page Exportation des préférences enregistre le format SVG. La commande
  de Fichier en reprend le nom, l’emplacement, la transparence et les champs
  de copyright et de contact. L’espace de sortie est toujours le sRVB.
- Sur un document contenant des pixels et un rectangle éditable, contrôle
  du fichier créé dans le dossier de ressources, du fond blanc demandé et
  de l’absence de description privée. Les deux commandes produisent le même
  SVG octet pour octet. La commande rapide du menu Calque reste en PNG.

**Série 122.** Palettes GIF et PNG-8.

- Palette sélective jusqu’à 256 couleurs, tramage par diffusion à 88 %.
  Les pixels d’opacité inférieure à 50 % prennent l’entrée transparente.
  Les autres sont posés sur blanc en GIF et gardent leur couleur en PNG-8.
  Le PNG-8 conserve le profil et les champs XMP demandés.
- Comparaison avec PhotoCraft 0.24.6 sur dix mires dont des aplats, du bruit,
  un dégradé d’opacité et une image entièrement transparente. À pixels source
  identiques, les 437 546 pixels de chaque format concordent après décodage.
  Même contrôle en passant aux deux logiciels les valeurs issues du rendu
  prémultiplié d’Imagine. L’arrondi de ce rendu peut déjà modifier les couleurs
  des pixels semi-transparents de l’original.
- Contrôle du seuil à 127 et 128 sur 255, du cache, du profil, de la taille
  limite du GIF et du premier écart de diffusion observé sur le dégradé.

**Série 123.** Exportation rapide WebP et OpenEXR.

- Le WebP propose le mode sans perte par défaut et sa propre qualité de 1 à 100.
  Le réglage 100 avec perte produit bien un fichier VP8. Le lecteur WebP intégré
  et Enregistrer pour le web gèrent aussi le paquet XMP.
- L’OpenEXR passe par le rendu linéaire en 32 bits. Les options de métadonnées
  et de conversion en sRVB sont masquées pour ce format. Les JPEG rapides
  sont progressifs. L’extension saisie pour le document détermine le format,
  y compris en majuscules. Une extension inconnue préserve le fichier existant.
- Essai de réouverture d’un WebP transparent avec profil et copyright, sans
  description privée. Contrôle du dossier de ressources, des préférences
  séparées pour le JPEG et le WebP et des valeurs EXR 3,5, −0,5, 0,125 et
  0,5 pour l’alpha.

**Série 124.** Exporter sous au format WebP.

- Qualité de 1 à 100 et case Sans perte propres à la boîte, indépendantes du
  JPEG et de l’exportation rapide. Le fichier relu sert à la comparaison avec
  l’original, y compris après redimensionnement et ajout de marges.
- Contrôle des blocs WebP de profil et de copyright, du rendu sans perte
  avec opacité partielle, du retour à la qualité choisie et de la sortie
  d’un calque rogné en deux tailles sur un fond blanc.

**Série 125.** Tirets personnalisés.

- Les options de l’outil, les propriétés et la barre contextuelle du rectangle
  partagent un éditeur de 1 à 32 paires de longueurs. L’aperçu utilise le
  moteur de contour de l’image, y compris pour les points à bouts arrondis.
- Contrôle de trois paires avec un décalage de −1,25 après annulation,
  rétablissement, relecture des préférences et aller-retour Imagine, PSD et
  PSB. Le moteur répète les listes impaires sans invalider ses itérateurs.

**Série 126.** Angle du trait.

- L’angle du trait actif se règle au centième de degré, autour de son milieu.
  Un simple passage dans le champ préserve la direction exacte. Le champ se
  désactive pendant une transformation ou si la position ou les pixels sont
  verrouillés.
- Vérification à −90° et 37,25° avec une pointe et un contour personnalisé.
  La longueur, le centre et l’épaisseur restent fixes. L’annulation et le
  rétablissement retrouvent les extrémités exactes.

**Série 127.** Créer un trait.

- Un clic sans glisser propose les dimensions du trait actif ou, à défaut,
  100 px à 0°. L’épaisseur vient de l’outil. Le point cliqué sert de départ
  ou de milieu au choix. Les pointes et le mode de dessin restent ceux de
  l’outil.
- Vérification par clic sur le canevas. Annuler laisse les calques et l’outil
  intacts. Un trait vertical de 80,5 px est centré sur le clic, puis le suivant
  part de ce point et mesure 76,25 px à 30°. Annulation et rétablissement vérifiés.

**Série 128.** Dépôt d’une forme prédéfinie.

- Le panneau Formes emporte une copie du tracé. Comme dans PhotoCraft,
  le dépôt le centre sous le pointeur, à proportions constantes, dans un carré
  de 30 % du petit côté de l’image, avec un minimum de 8 px. Le nom de la
  forme est numéroté sur le nouveau calque. L’outil reste actif.
- Vue tournée de 27°, en miroir et corrigée avec des pixels au rapport
  1,25. Contrôle du tracé exact et de sa couleur, d’un dépôt hors image,
  de deux dépôts successifs et de l’annulation puis du rétablissement.

**Série 129.** Noms et suppression dans le panneau Formes.

- Double clic, F2 et menu contextuel pour renommer une forme ou son groupe.
  Une confirmation précède la suppression au clavier ou par le menu.
  Les sélecteurs des outils et des filtres restent en lecture seule.
- Contrôle du nom dans le sélecteur et les préférences, des noms vides et
  des collisions entre groupes, du refus puis de la confirmation d’une
  suppression et de la mise à jour des autres listes.

**Série 130.** Classement des formes.

- Un groupe vide possède une entrée dans les préférences. La lecture
  accepte toujours l’ancien format. La commande Déplacer vers et le
  glisser-déposer actualisent le sélecteur et la bibliothèque commune.
- Vérification du classement entre groupes, à l’intérieur d’un groupe et
  entre dossiers. Une opération commencée avant une autre modification de
  la bibliothèque ne peut plus déplacer une ligne différente. Relecture de
  deux groupes, dont un vide, par le lecteur de préférences.

**Série 131.** Sélection directe au clavier.

- Les flèches déplacent les ancrages sélectionnés et leurs deux tangentes.
  Les appuis se regroupent dans l’historique selon les préférences. Un
  segment seul ne se déplace pas par cette commande.
- Contrôle de deux ancrages à la fois, puis d’un seul, avec annulation et
  rétablissement. Sur une forme dynamique, la conversion en tracé normal
  demande confirmation. Vérification du refus, de l’accord et de l’annulation.
  Le rectangle de sélection était déjà couvert par le test des menus de tracés.

**Série 132.** Options du panneau Tracés.

- Vignettes masquées ou de 24, 36 et 64 px. La taille par défaut reste 36 px.
  Les tracés du document et celui du calque actif suivent le même réglage.
- Contrôle de l’annulation de la boîte, de la préférence à la réouverture,
  du tracé actif et de l’historique. Ctrl + clic charge une sélection seulement
  si la vignette est visible.

**Série 133.** Aligner les bords.

- Comme dans PhotoCraft, la géométrie utilisée pour peindre le fond et le
  contour est ajustée à partir des limites extérieures de la forme entière.
  Le tracé dynamique reste intact. L’option est enregistrée dans Imagine et
  dans le bloc `sn2P` des fichiers PSD et PSB.
- Contrôles sur des coordonnées fractionnaires et négatives, un contour
  intérieur, centré ou extérieur, un évidement et une forme plus fine qu’un
  demi-pixel. Annulation, rétablissement et retour au rendu d’origine après
  désactivation. Essais de relecture dans les trois formats.
- Les 24 PSD produits par PhotoCraft 0.24.6 conservent leur réglage. Après
  prémultiplication, les quatre rectangles alignés sans tirets sont identiques
  au rendu de PhotoCraft. Sur l’ensemble des images, 2 867 pixels sur 165 888
  diffèrent. L’écart maximal atteint 23 sur 255 sur l’ellipse en pointillé.
- Photoshop 28.1 a ouvert les mêmes 24 fichiers et confirmé les 24 états
  d’alignement. Les deux rectangles sans contour sont identiques au pixel
  près. Sur le lot complet, 3 403 pixels diffèrent entre Photoshop et
  Imagine. L’écart atteint 255 sur 255 sur certains tirets et sur le
  contour extérieur de l’ellipse.
- [ ] Rapprocher de Photoshop la position des tirets et les contours
  extérieurs, en vérifiant aussi les rendus de référence de PhotoCraft.

**Série 134.** Transformation avec une sélection de pixels.

- Le contour de la sélection disparaissait pendant la transformation d’une
  forme. Il reste animé à sa position initiale pendant le déplacement et la
  déformation. Le réglage Affichage › Afficher › Contours de la sélection
  permet de le masquer.
- Contrôle avant et après correction sur un rectangle déplacé de 130 pixels,
  annulation et passage à la grille de déformation. Les tests de transformation
  des pixels et du contour seul vérifient que le contour projeté est unique.

**Série 135.** Plume magnétique.

- L’option Magnétique de la Plume libre utilise le détecteur de bords du
  Lasso magnétique. Largeur, contraste, fréquence et pression sont mémorisés
  séparément. Le réglage est disponible dans la barre et dans l’engrenage.
- Le tracé se construit par portions entre les points fixés. Entrée le garde
  ouvert. Le premier point ou un double-clic le ferme. Alt permet de tracer
  des segments droits ou de dessiner à main levée. Retour arrière retire
  un point et Échap abandonne le geste.
- Essai sur un carré noir en suivant les bords à quatre pixels de distance.
  Contrôle du tracé ouvert, du calque de forme fermé, de la fermeture droite
  avec Alt, des préférences, de l’annulation et de la sélection inchangée.

**Série 136.** Plume de courbure.

- Les deux extrémités d’un tracé ouvert visent les poignées voisines.
  Un point existant peut être déplacé sans ajouter d’ancrage. La courbe se
  recalcule autour des points lisses, en préservant les sommets.
- Le double-clic alterne entre sommet et point lisse. Sur un tracé terminé,
  cliquer sur un segment puis glisser y insère et déplace un point en une
  seule étape d’historique.
- Contrôles sur une courbe ouverte à quatre points, la boucle obtenue en
  cliquant au départ et un carré terminé. Le test initial reproduisait deux
  tangentes manquantes et l’ajout d’un cinquième point lors du déplacement.

**Série 137.** Ajustement des courbes de la Plume libre.

- Le calcul conserve les angles vifs et cherche les changements de direction
  sur les axes horizontal et vertical. La longueur des portions ajustées
  dépend de l’écart toléré et de la rotation de la tangente. La fin du
  geste est conservée pendant le rééchantillonnage des longues séquences.
- Comparaison directe avec la fonction Rust `fit_trace` de PhotoCraft 0.24.6
  sur 347 gestes synthétiques ouverts et fermés, avec plusieurs tolérances.
  Avant correction, 344 présentaient des différences. Les 9 511 ancrages
  et leurs poignées concordent maintenant à moins de 2 × 10⁻¹² pixel.
- Les tests du cœur couvrent un L à trois points, un trait irrégulier,
  une parabole, un cercle, les coordonnées invalides et 50 001 échantillons.

**Série 138.** Fin et reprise d’un tracé à main levée.

- La position du relâchement est prise en compte même si aucun événement
  de mouvement ne l’a précédée. Un geste de plus de 24 pixels écran se
  ferme à trois pixels du départ sur chaque axe. Échap abandonne le geste.
- Sur un tracé de travail affiché, Ctrl + clic sélectionne le dernier
  point ou le dernier segment. Au survol du dernier point, la plume
  indique qu’un glissement va prolonger le tracé. Sans sélection, partir
  de la même extrémité laisse le tracé inchangé.
- Contrôles à 100 % et 200 %, avec des écarts de trois et quatre pixels
  écran, un raccord sans doublon et une seule étape d’annulation.

**Série 139.** Segments droits de la Plume libre.

- Maintenir Alt au relâchement du bouton permet de poursuivre à la souris
  ou au stylet par des segments droits. Chaque portion à main levée garde
  son ajustement. Les poignées d’un segment droit restent sur les ancrages.
- Un clic droit ou Retour arrière retire le dernier segment. Relâcher Alt
  termine le tracé en une seule opération. Échap ou un changement de cible
  abandonne le geste.
- Essais sur une courbe prolongée par une droite, un triangle fermé,
  l’annulation et deux tracés enregistrés dans le même document.

**Série 140.** Forme d’historique artistique.

- Obscurcir et Éclaircir comparent les composantes de la source et du
  calque sur leur zone de recouvrement. En CMJN, une plus grande quantité
  d’encre assombrit la couleur. Comme dans le menu des modes de fusion, ces
  deux modes sont indisponibles pour la couleur Lab 8 bits.
- Les dix styles sont utilisables. Pour Serré bouclé long et Lâche bouclé
  long, Imagine reprend la dispersion et la rotation des boucles courtes,
  la taille des touches longues et un pas allongé. Ce sont des estimations,
  car PhotoCraft laisse les deux styles désactivés.
- Essais en RVB, niveaux de gris et CMJN, sur fond transparent et
  semi-transparent, avec opacité réduite ou transparence verrouillée.
  Les contrôles de la barre suivent la cible et conservent le mode choisi.

**Série 141.** Recherche dans le Nuancier.

- Le champ accepte une partie du nom de la nuance ou du groupe sans
  distinguer les majuscules. Il reconnaît aussi le code RVB affiché dans
  l’infobulle, avec ou sans le signe `#`.
- Les groupes correspondants s’ouvrent pendant la recherche. Échap dans
  le champ rétablit la disposition précédente. Créer une nuance ou un
  groupe efface le filtre pour rendre le nouvel élément visible.
- Vérification du premier plan, de l’arrière-plan avec Alt, des résultats
  vides et de la suppression d’une nuance filtrée. La suppression d’un
  groupe entier est désactivée pendant la recherche.

**Série 142.** Renommer dans le Nuancier.

- F2 ou un double-clic ouvre un champ sur le groupe ou près de la nuance.
  Entrée ou un clic ailleurs valide le nom. Échap annule. Les noms vides
  sont ignorés et les doublons numérotés.
- Essais sur une nuance filtrée et un groupe replié. La sélection disparaît
  si le nouveau nom ne répond plus au filtre. Si une autre fenêtre remplace
  la bibliothèque pendant la saisie, le nouveau contenu reste intact.

**Série 143.** Déplacer dans le Nuancier.

- Glisser une nuance à gauche ou à droite d’une autre pour l’insérer
  avant ou après, ou sur le titre d’un groupe pour l’ajouter à la fin.
  Un dossier replié s’ouvre pour montrer la nuance déposée. Le déplacement
  garde les composantes d’origine et la nature de la nuance.
- Glisser un titre pour déplacer tout un groupe. Un repère horizontal
  montre sa destination. Échap annule. Le défilement se déclenche près
  du bord. Il faut effacer la recherche pour modifier l’ordre.
- Essais de déplacement d’un ton direct CMJN dans une rangée, entre
  groupes et vers un dossier vide. Vérification du premier plan, des
  positions invalides, de l’annulation et du remplacement de la bibliothèque.

**Série 144.** Livres de couleurs Adobe.

- Le Nuancier reconnaît la signature 8BCB et l’extension `.acb`. Ouvrir
  ou déposer un livre ajoute un groupe. Les libellés, les affixes, les
  encres CMJN inversées et le Lab sont lus dans leur modèle. Les cases
  vides de mise en page sont ignorées.
- Le marqueur final distingue quadrichromie et tons directs. En son absence,
  Imagine suppose des tons directs. Le format ACB est en lecture seule.
  Références utilisées pour le [format Adobe](https://www.adobe.com/devnet-apps/photoshop/fileformatashtml/)
  et le [codage des composantes et du marqueur](https://ates.dev/pages/acb-spec/).
- Contrôle local des 12 livres de Photoshop 28.1 avec une seconde lecture
  indépendante. Les 5 158 noms, modèles et types de couleur concordent,
  avec un écart inférieur à 0,000006 sur les composantes. Les 85 cases
  vides sont écartées. Réouverture après export ASE vérifiée pour tous les
  livres. Essais RVB synthétiques, versions et modèles inconnus, troncatures
  et longueurs invalides. Aucun catalogue commercial n’est distribué.

**Série 145.** Bibliothèques de couleurs.

- Le sélecteur compare la couleur actuelle aux nuances du livre choisi
  ou de tous les groupes du Nuancier. La recherche filtre les noms et
  les numéros d’encre sans distinguer les majuscules. La nuance la plus
  proche est présélectionnée parmi les résultats.
- La distance ΔE76 se calcule en Lab D50, avec les valeurs d’origine des
  nuances Lab, y compris hors du gamut sRVB. Le sélecteur utilise le profil
  CMJN du document ou, à défaut, celui de l’espace de travail.
- Les tons directs sont signalés. Valider reprend la couleur dans le
  sélecteur sans créer de couche de ton direct ni modifier le Nuancier.
  Les motifs, les dégradés et les couleurs de modèle inconnu sont écartés.
- Contrôle des encres CMJN après validation, de l’annulation et des listes
  vides. À 100 %, 150 % et 200 %, la surbrillance de la ligne laisse
  intacte la couleur de la vignette sélectionnée.
- Essai local sur 5 158 nuances de 12 livres Adobe. Pour 32 couleurs de
  départ, les 448 choix concordent avec un second calcul sur chaque livre,
  sur le Nuancier complet et sur les 106 résultats de la recherche « 42 ».

**Série 146.** Rogner et redresser les photos.

- La commande tient compte de la visibilité et du verrouillage des pixels du
  calque actif et de ses groupes parents. Elle reste grisée en couleurs indexées.
- La recherche porte sur l’image fusionnée. Dans une sélection discontinue,
  les pixels couverts à moins de 50 % prennent la couleur du fond pour la
  détection. Le redressement bicubique utilise les pixels d’origine.
- Chaque copie a un arrière-plan opaque et reprend le mode de couleur,
  la profondeur, le profil et la résolution du scan. Contrôle en RVB 16 et
  32 bits, y compris au-delà du blanc, gris, CMJN, Lab et bichromie.
- Sur un scan synthétique de 6 000 × 4 000 pixels, la lecture ligne par ligne
  pendant la détection a réduit le pic de mémoire du processus de 526 à 241 Mio.
  Les six photos ont gardé leur ordre, leurs dimensions et leur couleur au centre.

**Série 147.** Précision d’Opérations et choix du masque dans les deux commandes.

- Dans Opérations, le masque part du document actif et du calque Fusionné,
  même avec un seul calque. La première couche alpha est proposée si elle
  existe. Appliquer une image part du premier document compatible.
- Les masques des deux commandes acceptent les documents ouverts de mêmes
  dimensions et de même profondeur. La sélection du document choisi figure
  dans la liste des couches si elle existe. Contrôle du changement de source,
  de l’inversion et des couvertures à 0, 128 et 255. Le libellé « Sélection »
  reste lisible après un changement de source à 100 %, 150 % et 200 %.
- Nouvelle couche écrit le résultat à la profondeur du document. Auparavant,
  les 16 et 32 bits passaient par une sélection à 8 bits. Nouveau document
  écrit directement la densité d’encre noire dans la couche « Alpha 1 » du
  document Multicouche et garde la résolution. Sélection reste en 8 bits.
- Vérification du Produit du rouge sur le vert dosé par le bleu, pour les
  trois destinations en 8, 16 et 32 bits. Annuler et Rétablir conservent
  les valeurs de la couche. Vérification complémentaire en CMJN 16 bits.
- Sur un dégradé multiplié par du blanc, la nouvelle couche et le nouveau
  document conservent les 65 536 niveaux en 16 bits et les 262 144 valeurs
  testées en 32 bits. L’écart absolu maximal est inférieur à 0,0000001.

**Série 148.** Aperçu et réglages d’Opérations.

- Les trois destinations montrent la même couche en niveaux de gris sur
  tout le canevas. Alt+P rétablit l’image d’origine et réactive l’aperçu.
  Un changement de source, de fusion, d’opacité ou de masque relance le
  calcul en arrière-plan. Un calcul dépassé ne remplace jamais le dernier.
- OK reprend les valeurs affichées ou calcule celles du dernier réglage si
  la validation précède le rafraîchissement. Annuler laisse intacts l’image,
  les couches, la sélection, l’historique et les réglages précédents.
- Essai avec un calcul mis en attente et cent changements rapides d’opacité.
  Seul le dernier résultat apparaît. Fermer la boîte pendant le calcul laisse
  le canevas intact, même lorsque la tâche se termine après la fermeture.
- Le mode de fusion est partagé entre les documents. Les sources, l’inversion,
  l’opacité, l’échelle, le décalage et la destination suivent le document ouvert.
  Le masque repart décoché. Une couche alpha disparue laisse place au choix
  par défaut. En RVB avec arrière-plan, Fusionné commence sur Rouge et ne
  propose pas Transparence.
- Sur une image RVB synthétique de 6 000 × 4 000 pixels, comparaison de Gris
  sur Vert inversé, dosée par Bleu à 73 %. Le calcul par bandes et le calcul
  sur les couches entières donnent les mêmes 24 millions de valeurs flottantes,
  bit pour bit. Le pic mémoire du processus de test passe de 882 à 254 Mio.

**Série 149.** Mémorisation des sources dans Appliquer une image.

- Les choix de calque et de couche sont conservés par document ouvert, séparément
  pour l’image et le masque. OK retient aussi les cases Masque et Inverser.
  Annuler conserve les réglages validés précédemment.
- La fermeture d’un onglet précédent ne décale plus les choix. Si la source
  disparaît, l’image reprend le document actif et le masque le premier document
  compatible. Une couche alpha supprimée cède la place au choix par défaut.
- Conserver la transparence est grisé et décoché sur l’arrière-plan ou une
  couche isolée. Valider sur cette cible conserve le choix fait sur le calque
  précédent pour le prochain calque compatible.
- Contrôle avec quatre documents, deux choix de masque, un nouveau calque en
  tête de pile, la suppression d’une couche alpha et la fermeture de deux onglets.

**Série 150.** Aperçu de Taille de l’image dans la profondeur du document.

- Les filtres de la commande calculent les pixels visibles en coordonnées d’arrivée.
  Chaque calque est rééchantillonné avant la fusion, avec son masque en bilinéaire.
  Une nouvelle saisie, le zoom ou un déplacement annulent le calcul précédent.
- Comparaison pixel par pixel avec la commande validée pour les huit méthodes du moteur,
  les calques décalés, les masques, les objets dynamiques et les zones transparentes.
  Les 1 024 cadrages du banc local concordent. Essai de Bilinéaire puis Au plus proche
  sur une image RVB 32 bits avec des hautes lumières, réduite au seizième.
- Après cent changements de largeur pendant un calcul mis en attente, seul le dernier
  réglage s’affiche. À 400 %, les deux coins opposés de l’image correspondent au rendu
  validé. La fermeture de la boîte avant la fin du calcul laisse le document intact.
- Sur une photo de synthèse RVB de 6 000 × 4 000 pixels réduite à 300 × 200 avec
  Automatique, les 60 000 pixels affichés sont identiques au résultat complet.
  Le processus de test utilise au maximum 112 Mio pour l’aperçu et 204 Mio pour
  le redimensionnement complet.

**Série 151.** Position du collage de pixels (#21540, #12522, #6759).

- Le presse-papiers reconnaît le document source tant qu’il reste ouvert.
  Coller y centre les pixels peints sur la sélection, même déplacée. Sans sélection,
  une copie visible qui tient dans le document garde sa position. Hors champ,
  elle revient au centre de la vue. Coller en place conserve ses coordonnées.
- Dans une autre image, la marge du rectangle reste sur chaque axe où elle tient.
  Le contenu qui dépasse est calé à gauche ou en haut. Coller dedans et Coller
  dehors centrent le rectangle entier sous le masque, même au bord du document.
- Vérification des quatre côtés, de l’annulation, des copies avec fusion, du
  presse-papiers externe et des encres CMJN 16 bits. La copie native reprend le
  rectangle calculé pour le presse-papiers sans produire deux fois la même image.
- Un essai de Couper puis Coller en 16 et 32 bits confirme qu’une opacité de
  0,02 % compte dans le centrage, même si elle disparaît en 8 bits. Après
  fermeture de la source, un autre document de même taille reprend bien la marge.

**Série 152.** Voile des masques de texte (#12083).

- Les deux outils utilisent les tuiles visibles sur le damier de la vue.
  Le rouge par défaut se mélange en lumière linéaire après composition du damier.
  La taille des cases reste fixe à l’écran quand le zoom change.
- Une couleur ou une opacité personnalisée du mode Masque utilise le mélange
  ordinaire. Les lettres restent en clair, même avec Zones sélectionnées.
- Vérification avec Qt hors écran et OpenGL sous Xvfb avec Mesa, à 100 et 200 %,
  sur damier noir et blanc, aplat opaque et bleu semi-transparent. Contrôle du
  rouge à 70 %, d’un voile vert et de la sélection obtenue sans nouveau calque.
- Même contrôle avec une échelle d’écran doublée. Le rafraîchissement par zones
  de 47 × 61 pixels et le rendu en une seule passe concordent pixel par pixel,
  y compris après une rotation de la vue de 90°.

**Série 153.** Contour intérieur d’un groupe contenant un remplissage (#16209).

- Pour calculer la forme des effets du groupe, les pixels de chaque remplissage
  s’arrêtent au bord du document. Les calques écrêtés suivent leur base. Les
  pixels non écrêtés et les ombres peuvent toujours dépasser après recadrage.
- Vérification en RVB 8, 16 et 32 bits sur les quatre bords, avec sous-groupe,
  base masquée ou cachée et calque plus grand que le document. Hors du document,
  le remplissage garde sa couleur sans contour intérieur. L’ombre d’un remplissage
  qui dépasse contribue encore à l’ombre du groupe.

**Série 154.** Dépôt d’un dégradé sur un calque à Fond nul.

- Sur un calque de pixels en mode Normal avec Masquage réglé sur Sans, Imagine
  teste les effets au point de dépôt quand le Fond vaut 0 %. Sur un calque
  écrêté, il vérifie aussi ce que sa base peint à ce point.
- Vérification en RVB 8, 16 et 32 bits du dépôt sur un contour extérieur, au centre
  transparent, au-delà du contour, sur une incrustation couleur et avec un masque noir.
  Contrôle du calque ciblé, de l’écrêtage et de l’annulation de chaque dépôt.

**Série 155.** Contraste du pointeur de peinture.

- Imagine lit les tuiles d’affichage en vraie grandeur, après choix des couches et
  conversion pour l’écran. La transparence prend le gris moyen du damier. Le fond
  autour du document compte comme sombre. Les tuiles hors vue qui ne sont pas
  encore calculées sont ignorées pour éviter une fusion au déplacement du pointeur.
- Comme dans PhotoCraft, la majorité des pixels sur un carré de 65 × 65 décide
  du contraste. Au-delà de 100 %, son rayon diminue avec le zoom. Vérification
  du seuil entre les gris 102 et 103, du vert à 174, du bord d’image, du damier
  et du passage du composite aux couches Rouge et Vert. Un masque seul et une
  conversion écran modifient aussi le contour à pointeur fixe. La couleur reste
  fixe pendant le trait et se met à jour au relâchement et à l’annulation.

**Série 156.** Contour des pointes échantillonnées.

- Tracé à 50 % de couverture, avec îlots et trous. La vue garde le contour de
  la pointe en mémoire et lui applique les transformations du tampon. Le tracé
  est limité à 512 sommets et les raccords arrondis évitent les pics (#23897).
- Contrôle d’une pointe creuse, de deux îlots, des niveaux 127 et 128 et d’une
  pointe texturée dont les grains restent visibles après simplification.
  En fenêtre, comparaison avec le tampon déposé après écrasement,
  retournement et rotation de 90°, puis changement de taille et retour au rond.
- La définition d’une pointe utilise déjà le gris de travail à 20 % de gain de
  point. Les dossiers des formes importées sont repris dans le panneau Formes.

**Série 157.** Renommage dans le panneau Formes (#17655).

- Le double-clic sur le nom ouvre la saisie dans la liste. La vignette choisit
  la forme. Le panneau et le gestionnaire mettent à jour les noms pour tous
  les outils qui ont choisi cette forme.
- Vérification d’Entrée, d’Échap, d’un nom vide et de noms déjà pris. Après
  rechargement, le groupe intégré et les dossiers renommés gardent leurs noms,
  y compris quand les formes d’un dossier sont séparées par un autre dossier.

**Série 158.** Pot de peinture par tuiles.

- En mode contigu, la recherche ne franchit un bord de tuile que si la région
  l’atteint. Elle peut revenir par un autre côté. Les pixels partiellement
  couverts par le lissage ne propagent pas le remplissage. En mode non contigu,
  une bordure d’un pixel par tuile suffit pour lisser les raccords.
- Comparaison pixel par pixel avec le calcul précédent sur 48 cas, avec et sans
  lissage, sur les pixels contigus ou toute l’image, pour le pot, la transparence
  verrouillée et la règle de la baguette. Contrôle du décalage du calque, de la
  sélection en deux morceaux, de la fusion et de l’annulation.
- Sur un document de 100 000 × 85 000 pixels, la recherche d’un point isolé
  lit sa couleur et une seule tuile. Remplissage et annulation vérifiés avec
  une limite de 1 Gio en session hors écran, avec et sans Tous les calques.

**Série 159.** Alerte de symétrie du Pinceau mélangeur (#17385, #21614).

- Le premier tampon affiche l’alerte sans prendre le focus ni capter les
  mouvements. La boîte prend la main à la fin du geste. Alt pour prélever
  une couleur ne déclenche pas l’alerte.
- Essais à la souris et au stylet simulés, puis glisser sous X11 avec Xvfb.
  Le trait continue sans copie symétrique et crée un seul état d’historique.
  L’alerte ne revient plus dans la session. Seule la case « Ne plus afficher »
  enregistre ce choix pour les prochaines sessions.

**Série 160.** Limite de mémoire de la pyramide d’affichage.

- Chaque vue garde jusqu’à 512 tuiles de 256 × 256 pixels, tous niveaux
  confondus. La zone demandée reste disponible même quand elle dépasse ce
  budget. Les réductions se calculent par lots. Les répétitions d’un motif
  gardent leurs tuiles jusqu’au dessin. Quand la tuile d’origine n’est plus
  en mémoire, le pointeur du pinceau lit le contraste sur la réduction affichée.
- Comparaison avec la version `44c25eb` sur 400 demandes d’affichage, après retouches
  et changements de filtre. Les 1 020 tuiles visibles sont identiques.
  Essais avec deux tuiles de cache, des bords impairs et des zones transparentes.
  Vérification de 768 tuiles dans une même vue en mode Aperçu du motif.
- Image uniforme de 16 384 × 16 384 pixels. Vue d’ensemble, parcours complet
  à 100 %, retouche et retour à la vue d’ensemble. Le processus d’essai du
  moteur a atteint 159 Mio de mémoire résidente sous Linux.

**Série 161.** Transformation manuelle dans le panneau Navigation (#17186).

- Le canevas et la vignette dessinent les mêmes pixels mobiles, y compris
  pendant une torsion ou une déformation. Le panneau réutilise les vignettes
  du fond et des calques supérieurs entre deux mouvements. Avec un masque
  fixe, il reprend la composition du canevas.
- Essais hors écran et sous X11 avec Xvfb et Openbox. Contrôle avant le
  relâchement, avec un calque opaque ou translucide au-dessus, un écrêtage
  et un masque fixe. Saisie d’une largeur de 40 % dans la barre d’options,
  réouverture du panneau pendant le geste, abandon, validation et annulation
  par l’historique.

**Série 162.** Mesures de tons et d’effets reprises de PhotoCraft.

- Réglages : Vibrance (#26731), point noir des Niveaux et plage vide ou inversée
  (#25750), poids sur 14 bits du Seuil (#26664), écrêtages de Tons foncés/Tons
  clairs (#26552), Correspondance de couleurs sans effet en CMJN et Lab 8 bits
  (#25617), poids du Noir et blanc bornés à la lecture et à l’écriture (#25567).
- Effets : lueur interne Précise sur un alpha translucide (#14928), contour plat
  de la lueur Plus douce (#15001), alpha du calque dans les modes spéciaux (#25497).
- Pile d’images : Somme écrêtée et codée en sRVB hors du 32 bits (#26642).
  Fusion HDR : décalage confirmé sur plus de quatre lignes et colonnes (#22744).
- Interface : calques de réglage et de remplissage grisés selon le mode, Tons
  foncés/Tons clairs grisé en 32 bits, sur un calque masqué ou plusieurs calques
  (#26564), histogramme du Seuil sur la sélection (#26669), nouveau motif pris
  en tête de la bibliothèque (#25813).
- `core_test` passe. `ui_test` passe en 14 parties simultanées. Un essai laissait
  Alt tenue pour le suivant ; `cleanup` remet désormais les touches à zéro.

**Série 163.** Édition : seconde partie des changements de PhotoCraft.

- Supprimer et remplir la sélection, absente jusqu’ici, dans le menu contextuel des
  sélections. L’opacité de l’entourage est gardée si plus de 7/8 de la couronne la
  partage (#20157). Correction : le Remplissage d’après le contenu remplace les
  pixels d’un calque translucide au lieu de se superposer à eux.
- Tranches : colonnes automatiques sous une tranche intérieure (#26594), noms des
  états (#26597). Rogner : grisé en Bitmap (#26693), sans effet ni état s’il n’y a
  rien à garder (#26690).
- Plans de travail : numéro suivant le plus grand, taille du plan le plus haut dans
  la boîte, copie par Alt + glisser du nom (#25457).
- Transformation : le cadre entoure ce que montre un masque lié (#12724). Variables :
  elles partent avec leur calque (#26707). Style de calque : dix contours et dix
  ombres portées au plus (#15140, #14891).
- `core_test` passe. `ui_test` passe en 13 parties simultanées.

**Série 164.** Affichage et boîtes : troisième partie des changements de PhotoCraft.

- Règles : pas des graduations selon l’unité et le zoom (#26013), suivi aussi par
  les repères posés avec Maj. Aperçu Pixel Art : pixels nets en zoom arrière (#9831).
- Courbes : Entrée et Sortie de 0 à 32768 en 16 bits (#4657). Correction sélective :
  la méthode validée et l’aperçu restent jusqu’à la fermeture (#26546). Balance des
  couleurs : l’aperçu est une préférence. Calque et filtre dynamique nommés
  « Couleur et vibrance » (#26734).
- Déplacement : l’arrière-plan se déplace en Couleurs indexées et en Bitmap, sans
  magnétisme, et découvre du blanc (#19857) ; la sélection automatique le prend
  (#25482). Tout verrouiller le retient.
- Piles d’images : ordre des modes, aide, nombre minimal de fichiers et choix
  retenus (#26636, #26638 à #26640). Recouvrement : refusé si le seul calque est
  masqué (#26678). BMP : 0 plan de couleur lu comme 1 (#26850).
- Contrôle : `core_test` et les 13 parties de `ui_test` passent. Pas de passage avec
  `--sanitize` pour les séries 162 à 164.

**Série 165.** Outils et automatisation : quatrième partie des changements de PhotoCraft.

- Paramètres de forme : pages grisées selon le mode de la Gomme et pour le Pinceau
  mélangeur (#25421). Cadre triangulaire ou polygonal : il remplit sa boîte (#22430).
- Seuil : « état précédent » se grise après Rétablir (#26662).
- Sélection rapide : les pixels transparents du calque restent hors de la sélection
  sans « Échantillonner tous les calques » (#12919).
- Traitement par lots : refusé avant toute écriture si un résultat ou le journal
  remplacerait un autre fichier traité ou un document ouvert. Le dossier de
  destination n’est retenu qu’après un traitement réussi.
- Correspondance de la couleur : les cases de sélection validées sont retenues.
- Contrôle : `core_test` et les 14 parties de `ui_test` passent.

**Série 166.** Importation, assemblage et impression : cinquième partie des changements de PhotoCraft.

- Assemblage : les fichiers liés à l’intérieur des objets incorporés sont copiés aussi,
  jusqu’à huit niveaux (#14081). Le dossier s’appelle « Dossier nom du document » (#13098).
- Historique : « Importer et incorporer un objet dynamique », « Importer et lier un objet
  dynamique » ou « Importer une image » (#14106). La mise à jour automatique d’un fichier
  lié s’appelle « Mettre à jour les objets dynamiques » (#14117).
- Créer un polygone part de la taille du polygone actif. Contour part toujours de la
  couleur de premier plan (#26645).
- Impression : barres des repères au centre et deux mires en étoile (#14141).
- Masques : Tout verrouiller refuse Densité et Contour progressif. Propriétés : note
  « Aucune option pour Négatif ».
- Contrôle : `core_test` et les 16 parties de `ui_test` passent.

**Série 167.** Accueil, Contour et Correction de l’objectif : sixième partie des changements de PhotoCraft.

- Accueil : sans document ouvert, Ctrl+V ouvre l’image du presse-papiers dans un nouveau
  document à un calque. Une copie faite dans Imagine garde son mode et sa profondeur.
- Contour : un clic sur l’image prend la couleur appliquée et celle de premier plan, sans
  changer la pastille. Une couleur choisie ensuite dans le sélecteur l’emporte (#26650).
- Correction de l’objectif par lots : les réglages restent jusqu’à la fermeture du logiciel,
  sans les dossiers ni l’option des sous-dossiers.
- Courbe de transfert de dégradé : Réinitialiser reprend les couleurs de premier plan et
  d’arrière-plan du moment en RVB 8 bits.
- Contrôle : `core_test` et `ui_test` passent (695 essais). La vérification mémoire complète
  des séries 162 à 166 ne signale aucune erreur mémoire ; pour la série 167, elle porte sur
  les dix essais touchés. `savedDocumentPresets` attend maintenant que la boîte soit active.

**Série 168.** Outils, formes et tracés : septième partie des changements de PhotoCraft.

- Formes dynamiques : cadre, rayons, centre et extrémités du trait réglables sur l’image. Polygone,
  étoile et triangle ont un rayon commun plafonné (#13314, #16376). Taille minimale des traits à pointes (#23414).
- Sélection de tracé : Maj suit l’axe le plus proche (#13707), magnétisme de la forme déplacée (#13285, #20769).
  Les calques de forme deviennent des cibles du magnétisme et des repères commentés.
- Tracés : Transformation manuelle des points choisis (#13209, #19684) et Répéter. Symétrie d’après une forme
  ou un masque vectoriel, dernière symétrie utilisée (#17378, #17379).
- Peinture : opacité du Crayon en seuil et pointeur interdit des outils de densité et de netteté en Couleurs
  indexées et en Bitmap (#25530, #12817), sélecteur compact du Correcteur localisé (#12580).
- Zone hors plans de travail : les pixels des calques y sont visibles (#19313, #17309, #19384).
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (661 essais). Pas de passage avec `--sanitize`.

**Série 169.** Panneaux, texte et préférences : huitième partie des changements de PhotoCraft.

- Propriétés : page des calques sélectionnés ensemble (#25385), onglets Réglage et Masque du Négatif.
- Texte : boutons et valeurs de plusieurs calques (#25366), réglages gardés pour le texte suivant (#12463, #26425),
  nom de calque tapé conservé (#26495), polices variables.
- Objets et filtres dynamiques : commandes grisées quand la cible est masquée ou verrouillée (#20772, #25398).
  Un filtre importé que l’on ne sait pas calculer ne s’active plus (`172075ac56`).
- Préférences : couleur du canevas personnalisée (#25946), Grands onglets en direct (#26017), « Ne pas ajouter copie »
  (#25907), infobulles (#25954, #25968), curseur Gamut (#25997).
- Rechercher garde la requête jusqu’au changement de document (#26538). Contour : Alt + Annuler réinitialise (#26646).
- Sans essai propre : infobulle du cadenas, encre ciblée après le mode Masque, événement des scripts, sélecteur de formes.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (665 essais). Pas de passage avec `--sanitize`.

**Série 170.** Fichiers, impression et automatisation : neuvième partie des changements de PhotoCraft.

- Informations : page Données GPS, lue dans l’EXIF (#13834). Impression : bordure et couleur du papier (#14147, #14145).
- Piles : canevas agrandi et métadonnées du fichier du bas (#13999). Planche contact II : page dans le mode choisi,
  images converties de leur profil, légendes et masques (#13700, #13701, #13703).
- Traitement par lots : numéros de série et contrôle des sorties (#14875). Droplets : dossier demandé (#15872).
  Ensembles de données : progression, Annuler et images manquantes signalées (#26707).
- Collage d’un SVG, résolution écrite à l’exportation (#10105), pointes ABR ignorées signalées (#25339).
- Actions `.atn` : les 11 fichiers livrés avec Photoshop 2027 se lisent, se réécrivent et se relisent à l’identique.
  Sur 1 673 étapes, 545 n’ont pas d’équivalent. Elles sont gardées, et arrêtent la lecture si elles sont activées.
  Les actions n’ont pas été jouées ni comparées à Photoshop.
- Correction : les pipettes des boîtes gardaient une référence à une fenêtre fermée, d’où un plantage.
- Contrôle : `core_test` et les 32 parties de `ui_test` passent (669 essais). Pas de passage avec `--sanitize`.
  Le rendu OpenGL aux zooms intermédiaires (#24460) est mesuré sur une mire à 73 %, avec le rendu logiciel de
  Mesa : l’écart moyen avec la moyenne exacte passe de 10,5 à 0,3 niveau.
- Correction : chaque texture d’affichage reprend un pixel de ses voisines. Une ligne marquait la jonction des
  tuiles, avec jusqu’à 40 niveaux d’écart.

**Série 171.** Réglages et effets : dixième partie des changements de PhotoCraft, jusqu’à `e6f1498314`.

- Calque Grain : bruit propre au calque et proportionné au canevas, à 8, 16 et 32 bits, absent des tables
  de couleurs exportées (#1748). Teinte/Saturation : les plages superposées ajoutent leurs facteurs.
- Modes : un RVB linéaire quittant le 32 bits passe dans l’espace de travail, le gris revient au gris de travail (#16585).
  Seuil refusé en 32 bits, Bitmap, Couleurs indexées et Multicouche (#26656).
- Niveaux : un noir au-delà du blanc devient un seuil (#25750). Alt+P bascule l’aperçu dans Niveaux et Exposition (#25745).
- Effets de calque : un nouvel effet part des derniers réglages validés (#14932, #14945, #25681, #25702).
- Sélecteur de couleurs : la couleur reçue garde sa précision tant qu’on n’en choisit pas une autre.
- Contrôle : `core_test` et les 32 parties de `ui_test` passent (670 essais).
  La vérification mémoire des séries 168 à 171 ne signale aucune erreur dans Imagine. Elle a révélé un texte trop court
  dans l’essai des actions `.atn`, et des essais qui dépendaient de la vitesse ou de l’ordre d’exécution, corrigés.

**Série 172.** Effets, filtres et couleurs 32 bits.

- Taille de l’image : « Mettre à l’échelle les styles », cochée par défaut (#8341, #14989, #10694, #14769).
- Effets de calque : les derniers réglages des ombres, de la lueur interne et des incrustations couleur et dégradé
  restent d’un lancement à l’autre (#14877, #14899, #14870, #14932).
- Lueurs en dégradé : la Variation déplace les couleurs sans toucher à l’opacité (#14946, #14921, #14949, #14925).
- Nuages par différence, masques et modules externes traitent le calque au-delà du document.
- Sélecteur de couleurs en 32 bits : champs R, V et B sans borne (`91c4551534`). Remplir, Contour, Pinceau, Crayon, Gomme,
  Pot de peinture, formes en pixels et Pipette gardent ces valeurs. Le Dégradé s’arrête au blanc, comme dans PhotoCraft
  (corrigé en série 185).
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (671 essais). Vérification mémoire faite avec la série 174.

**Série 173.** Tracés, symétrie et pinceaux.

- Formes composées : les contours d’un composant sont réunis avant l’opération (`PathOp::Join`). L’intersection d’un
  trait à pointes ou d’une forme à trous fonctionne, y compris en PSD et dans `.imagine`.
- Forme d’historique en Couleurs indexées : chaque état garde les indices d’origine (`c48e3a7f5f`, #17837).
- Symétrie de peinture gardée dans les tracés du document, l’historique, `.imagine` et les PSD ; « Transformer la
  symétrie » (#17376, #17379, #17381, #17383, #17384, #25447).
- Segment cliqué : ses deux points choisis restent creux.
- Sélecteurs de formes et de pinceaux : le bord droit les élargit et leur taille est retenue (#26408).
- Paramètres de forme : mise à jour de la forme choisie, avec ou sans les options de l’outil (#20093, #2007). La case
  dans la flèche du bouton est un choix d’Imagine ; PhotoCraft n’a qu’une commande.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (674 essais). Vérification mémoire faite avec la série 174.

**Série 174.** Actions Photoshop et menus des panneaux.

- Actions `.atn` : sur les 1 673 étapes des 11 fichiers de Photoshop 2027, 97 restent conservées sans être jouées
  (545 en série 170). Les 11 fichiers se relisent à l’identique et 8 se réécrivent à l’octet près.
- Les 181 actions ont été jouées sans plantage. Beaucoup s’arrêtent, faute de contexte adapté ou sur une étape conservée.
  Aucun résultat n’a été comparé à Photoshop.
- Taille de l’image, Taille de la zone de travail, Nouveau calque et Remplir s’enregistrent en évènements de Photoshop,
  option « Mettre à l’échelle les styles » comprise. Remplir en mode Derrière ou Effacer garde l’évènement d’Imagine.
- Désélectionner sans sélection n’arrête plus une action (#6744).
- Raccourcis clavier : 138 lignes de 19 panneaux dans « Menus des panneaux » (`4db3b00c73`, `5934c7454e`, `14db571083`,
  `2e099c5a88`).
- Correction : un menu de panneau fermé gardait ses touches actives.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (677 essais). Vérification mémoire des
  séries 172 à 174 en 40 parties : aucune erreur signalée. Un essai échouait par son rythme (`photoshopShortcutOffer`, Échap envoyée
  avant que la boîte soit active) ; corrigé, il passe seul dans les deux versions.

**Série 175.** Moteur de peinture.

- Paramètres de forme : pages Texture, Forme double et Pose du pinceau, verrous de section, Protéger la texture,
  Échelle d’inclinaison et Projection du pinceau, en 8, 16 et 32 bits.
- Fichiers `.abr` : ces pages sont lues et écrites, pointes et motifs gardent leurs 16 bits. Un motif ou une pointe
  double absents du fichier sont signalés.
- 26 formes intégrées sèches, humides et à effets spéciaux, calculées. Contrôlées à l’œil seulement, sans comparaison
  pixel par pixel avec PhotoCraft.
- L’inclinaison, la molette et la rotation du stylet pilotent les dynamiques. Non essayé avec un vrai stylet.
- Contour d’un tracé : la pression, simulée ou pleine, n’est plus remplacée par la Pose du pinceau, sauf case cochée.
- Mesure, nouvelles pages désactivées : 3 à 47 % plus rapide selon le trait (rond doux de 1 000 pixels, 1 190 puis
  952 ms). Une mesure refaite pendant d’autres compilations ne permet pas de conclure.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (678 essais). Vérification mémoire faite avec la série 176.

**Série 176.** Texte.

- Réglages de paragraphe par paragraphe : saisie, `.imagine`, styles, lecture et écriture PSD.
- Sens du paragraphe : automatique, de gauche à droite ou de droite à gauche (#11111).
- Texte sur un tracé et dans une forme fermée : création au clic, saisie en direct, repères de début et de fin, passage de
  l’autre côté, « Libérer le texte du tracé » (#218, #12704). Texte sur un tracé lu et écrit en PSD (#7962).
- Texte dans une forme à contours réunis (`PathOp::Join`, série 173) : le trou reste au texte.
- Texte vertical : retraits, espaces et justification ; une colonne pleine se coupe entre les mots.
- Cases Césure retirées (revenue dans le panneau Paragraphe, série 278). Ctrl+Alt+Maj+H bascule l’attribut.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (682 essais). Vérification mémoire des séries 175 et 176 : aucune erreur, aucun échec.

**Série 177.** Actions, symétrie, menus et Couleurs indexées.

- Actions `.atn` : 21 étapes sur 1 673 restent conservées (97 en série 174). Les valeurs que Photoshop ajoute seul ont été
  mesurées dans Photoshop 28.1.
- Nouveau calque de dégradé : son masque est visé dès la création. Les étapes 5 à 7 de « Marbled Glass » passent.
- « Masquer la symétrie » (#17380) : l’axe disparaît, les traits restent reflétés. Réglage du document, hors historique.
- Couleurs indexées (#17837, #17538) : un clic simple de la Forme d’historique ignore un Flux réduit, PNG et GIF gardent
  l’entrée d’origine de chaque pixel, le panneau Informations la montre (« Idx »).
- Édition › Menus : les lignes des menus de panneau se masquent et se colorent (#14447), sauf celles du panneau Calques, comme
  dans PhotoCraft.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (683 essais). Vérification mémoire faite avec la série 178.

**Série 178.** Couleurs et réglages par encre.

- 32 bits : texte, formes, Couleur unie, arrêts de dégradé, plans de travail, comptage, Remplir derrière et panneau Couleur
  gardent les valeurs au-delà du blanc, dans `.imagine` et en PSD.
- Objets dynamiques en bichromie ou multicouche : calcul en virgule flottante si l’hôte n’est pas en RVB 8 bits. Erreur
  maximale 0,00195 puis 0,00002 ; en 3 000 × 3 000, 110 puis 192 ms.
- Image › Réglages › Niveaux et Courbes agissent sur C, M, J, N ou L, a, b, le Mélangeur de couches sur C, M, J, N.
- Filtres dynamiques d’un PSD : les encres et composantes sont nommées par Imagine. PhotoCraft ne les écrit pas ; à vérifier
  dans Photoshop.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (685 essais). Vérification mémoire des séries 177 et 178 : aucune erreur, aucun échec.

**Série 179.** Espaces de travail des filtres.

- Fluidité : espace qui couvre la fenêtre d’Imagine, lasso de blocage, tourbillon antihoraire, reconstruction dans le
  panneau, touches de PhotoCraft. Échap pendant un trait n’annule que ce trait. La partie visible d’une grande image
  agrandie est calculée en pleine résolution.
- Galerie de filtres : même espace, annuler et rétablir sur la pile, Monter et Descendre, vignettes fixes, aperçu par bandes.
- Galerie d’effets de flou : épingles déplacées aux flèches, zoom et déplacement de la vue pendant la boîte, cadre et poignées
  du calque cachés (#22805, sans essai).
- Fluidité ouverte dans le logiciel sous Openbox (X11) : elle couvre la fenêtre, et Échap la referme sans rien changer.
  Non essayé sous Wayland.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (687 essais). Vérification mémoire faite avec la série 180.

**Série 180.** Pinceaux.

- Panneau Formes et Paramètres de forme : Créer une forme (taille, réglages de l’outil et couleur au choix), Créer un groupe,
  Supprimer.
- Courbes de réponse pour chaque pilotage : 16 points au plus, modèles Linéaire, Douce et Dure.
- Pinceau mélangeur : pointes, Dynamique de forme, Diffusion, Texture à chaque pointe, Transfert (humidité et mélange), Pose et
  Aérographe. Avec un stylet, la pression dose maintenant son flux. 600 pixels en 8 bits : 266 puis 197 ms.
- 32 bits : le Pinceau mélangeur et le Doigt gardent les couleurs au-delà du blanc.
- Correction : la barre d’options restait vide après un outil aux options plus larges que la fenêtre.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (688 essais). Vérification mémoire des séries 179 et 180 : aucune erreur, aucun échec.

**Série 181.** Boîtes de filtre.

- Aperçu dans les boîtes (#3769, #9648) : zoom de 12,5 à 800 %, déplacement, comparaison en tenant la case Aperçu, clic sur
  l’image pour centrer. Flou gaussien sur 5000 × 4000 : 190 ms sans l’aperçu, 187 ms avec.
- Flou de tracé : 64 tracés au plus, chacun avec sa vitesse et son effilé. À partir de deux tracés, une version plus ancienne
  d’Imagine refuse le réglage enregistré. Glisser dans le vide ajoute un tracé au lieu de remplacer l’unique.
- Eclairage : champs X et Y pour la source et la cible.
- Galerie de filtres : fermer abandonne le calcul (Échap pendant Découpage sur 24 Mpx : 0,1 s), Ctrl+Espace et Alt+Espace
  zooment. Alt+Espace, souvent pris par le gestionnaire de fenêtres, n’a été essayé que hors écran.
- Correction : « Calcul… » restait affiché si la vue changeait pendant un calcul (vérifié à l’œil, sans essai automatique).
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (692 essais). Vérification mémoire : aucune erreur ;
  un essai envoyait Suppr avant que la boîte soit active, corrigé et rejoué trois fois.

**Série 182.** Enregistrement des actions.

- Panneaux Calques, Couches, Tracés et Historique : les gestes deviennent des étapes. Annuler et Rétablir ne s’enregistrent
  pas, comme dans PhotoCraft.
- Outils de sélection, déplacement, recadrage, remplissage, texte et transformation. Traits de peinture avec « Permettre
  l’enregistrement d’outil », désactivé par défaut. « Insérer des tracés ».
- Enregistrer sous, Enregistrer une copie et Exporter sous gardent format, réglages et emplacement. Une commande annulée
  n’ajoute plus d’étape. Le traitement par lots prioritaire saute aussi les étapes écrites pour Photoshop.
- Les commandes de zoom s’enregistrent, comme dans PhotoCraft. Un changement de mode joué par une action ne pose plus de question.
- Une étape s’écrit en évènement Photoshop si elle se relit à l’identique ; sinon elle reste propre à Imagine et le panneau la
  signale. Aucun évènement n’a été vérifié dans Photoshop.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent, avec la série 183 (703 essais). Vérification mémoire faite avec la série 184.

**Série 183.** Changements de PhotoCraft jusqu’à `f304dd26bf` : formes, transformations, texte, menus et fichiers.

- Transformation des points (#16902) : ancres de plusieurs sous-tracés, d’une forme ou d’un masque vectoriel. Rotation et
  Symétrie s’y limitent.
- Texte : hauteur de la zone d’un texte de point (#20136), clic entre les lettres d’un texte importé (#25623), Coller pendant
  la saisie (#18977). Texte vertical, exposant et vrai PSD de Photoshop non essayés.
- Propriétés : Entrée dans un champ ne valide plus la boîte de transformation (#18645).
- Menus contextuels des formes et de l’Ellipse (#13705, #13706), des outils de sélection (#17084, « Remplissage IA… » grisé).
- Préférences : champs hexadécimaux du damier (#26402, remplacés par deux pastilles en série 190, #25985), « Ignorer les métadonnées de rotation » (#25913). Le contenu d’un objet
  dynamique lié s’ouvre toujours redressé, sinon l’enregistrer tournerait l’objet placé.
- Barre d’outils : pastilles grises (#18311), lettres des outils supplémentaires masqués (#12594).
- Contrôle : voir la série 182.

**Série 184.** Changements de PhotoCraft jusqu’à `f304dd26bf` : peinture et outils.

- Bords humides d’après la couverture du trait (#17439). Gomme Carré aux zooms 33,33 et 66,67 % (#21054).
- Remplacement de couleur : modes fondus sur les encres en CMJN (#16876), fin de trait (#12524).
- Couleurs indexées et Bitmap : disque net à la largeur demandée (#19259). Forme double et Texture non essayées.
- Anneau du curseur (#25362), nom proposé et nom des pointes `.abr` (#20184).
- Groupes refusés par les outils de peinture, avec curseur et alertes (#13090).
- Échantillonnages de couleur dans l’historique (#11728, #14734). Ils marquent aussi le document comme modifié.
- Vue d’ensemble de la Main avec `H` (#18847) : elle manquait entièrement. Clic sur un coin avec Déplacement (#25468). Curseur de
  sélection déplaçable, Baguette magique hors du document (#12572).
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (706 essais). Vue d’ensemble contrôlée dans le logiciel sous X11.
  Vérification mémoire des séries 182 à 184 : aucune erreur, aucun échec.

**Série 185.** Couleurs, filtres de rendu et exportation.

- Niveaux en CMJN et Lab : Auto règle la couche affichée (0,1 % écrêté à chaque bout). Les pipettes de Niveaux et de Courbes
  sont grisées dans ces modes. La règle vient d’une révision de `craft-libs` voisine de celle que PhotoCraft demande.
- PNG-8 d’un document en Couleurs indexées : la table et l’entrée de chaque pixel sont gardées. Fichiers non ouverts dans un
  autre logiciel.
- Flamme, Cadre photo et Arbre : aperçu avec zoom.
- Pinceau mélangeur : Charger, Nettoyer et trois bascules dans Raccourcis clavier › Outils et dans les actions (#13056, #11959).
- 32 bits : essais de Contour, Gomme, formes en pixels, Dégradé et Pipette au-delà du blanc.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (707 essais). Vérification mémoire faite avec la série 186.

**Série 186.** Mémoire des masques.

- Au repos, un masque de fusion, un masque filtrant ou une couche alpha garde une valeur par pixel au lieu de quatre.
- 6000 × 4000, dix calques masqués, en 8, 16 et 32 bits : 960, 1 921 et 2 881 Mio deviennent 241, 481 et 961 Mio. Historique
  après 20 traits : 123, 236 et 350 Mio deviennent 38, 67 et 123 Mio.
- Rendu : 37, 184 et 251 ms deviennent 30, 172 et 203 ms. Pinceau inchangé, à 1,5 % près en 16 bits. Chaque trait enregistré
  coûte environ 0,5 ms de plus.
- Image, fichiers `.imagine` et PSD identiques avant et après. Les anciens fichiers se relisent avec les mêmes valeurs.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (707 essais). Vérification mémoire des séries 185 et 186 : aucune
  erreur, aucun échec.

**Série 187.** Transformation, pixels déplacés et recherche de texte.

- Point de référence de la Transformation manuelle et de l’Échelle basée sur le contenu : grille de neuf points, glisser sur
  l’image avec aimantation, Alt + glisser même masqué, X et Y relatifs. Il est masqué au départ, comme dans PhotoCraft ; une
  case et une préférence le montrent.
- Outil Déplacement avec une sélection : la pièce déplacée se reprend sans perte au bord ni dessous, jusqu’à la désélection,
  un changement d’outil ou Entrée. Ses déplacements forment un seul état d’historique et une seule étape d’action. Une
  sélection partielle des couches de couleur est posée à chaque mouvement, comme avant.
- Rechercher et remplacer du texte : occurrence surlignée, départ au curseur pendant la saisie, question pour un calque masqué
  ou verrouillé.
- Alt ne prend plus la Pipette pendant une transformation avec un outil de peinture. Orthographe ne valide plus la saisie.
- Deux essais antérieurs perturbaient les suivants : `colorPickerLight` et `propertiesHoldEnter`.
- Regardé sous X11 (xvfb, openbox). Non essayés : Wayland, un gestionnaire de fenêtres qui prend Alt + glisser, Photoshop.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent, avec la série 188 (713 essais).

**Série 188.** Colonnes de panneaux et modes d’affichage.

- Double flèche ou double-clic en tête d’une colonne : réduction en icônes et retour. Colonnes réduites gardées d’un lancement à
  l’autre et dans les espaces de travail. Les anciennes dispositions se relisent.
- Un onglet, un groupe, une fenêtre flottante ou une icône sortie se dépose sur une colonne d’icônes.
- Barre d’état au bas de la zone du document (#19805).
- Plein écran, ou panneaux masqués par Tab : ils paraissent quand le pointeur reste au bord (#19874, #19876, #16842, #16843,
  #16847). Message à l’entrée du plein écran (#19189). Bouton de mode d’affichage actif dans la barre d’outils.
- Regardé sous X11 (xvfb, openbox). Non essayés : Wayland, où le dépôt passe par un autre chemin du code, plusieurs écrans et
  un gestionnaire de fenêtres avec composition.
- Contrôle : voir la série 187.

**Correction Windows, version 0.38.0.** Les modules externes pouvaient tous échouer d’un lancement à l’autre. MinGW ignore
`__declspec(thread)` : la limite de pile du premier fil, gardée par WAMR, servait à tous. `cmake/wamr/win_thread_mingw.c`
la rend propre à chaque fil (contrôlé sous Wine : fausse dans trois fils sur trois avant, juste après). Défaut présent dans
la 0.37.0.

**Série 189.** Changements de PhotoCraft jusqu’à `e843793ed8` : peinture, calques et transformations.

- Forme prédéfinie tirée d’un document CMJN ou Lab : encre calculée par le gris de travail (#21405).
- Gomme : trait continu à faible pression (#19086), Taille et Espacement vides en mode Carré (#26585).
- Anneau du curseur des grandes pointes douces (#25431). Options de rattrapage grisées en mode corde tendue ou à 0 % (#13163).
- Pinceau de réglage : Lumière hors RVB 8 et 16 bits (#25441).
- Copies de calques masqués centrées sur la partie visible (#22431).
- Propriétés suit la Transformation manuelle en cours (#17888). Pointeur noir du point de référence (#12587) : le dessin de la
  flèche peut différer, la révision de `craft-libs` demandée n’est pas lisible ici.
- Aperçu dans la pile pour un groupe fondu dans les calques de dessous et pour l’échelle basée sur le contenu (#17296). Sur
  6000 × 4000, un pas prend 30 ms pour un groupe en Produit (90 ms tourné) au lieu de 5 à 9, et 100 à 145 ms pour l’échelle
  basée sur le contenu au lieu de 33 à 65.
- Multicouche : Déplacement emporte toutes les encres de l’arrière-plan (#25413).
- Non essayés : stylet réel, écran à 200 %, thème clair.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (717 essais). Vérification mémoire passée ensuite sur `50a4b53` (808 essais, aucun défaut).

**Série 190.** Changements de PhotoCraft jusqu’à `e843793ed8` : interface, préférences et fenêtres de document.

- Convertir tous les outils prédéfinis en formes : chaque forme garde son nom, même déjà pris (#20690).
- Remplissage d’après le contenu sur un calque verrouillé : l’espace de travail s’ouvre, Appliquer refuse avec un message (#23469).
- Opacité de Remplir et de Contour : valeur hors de 1 à 100 ou fractionnaire ramenée à la plus proche, avec une alerte (#16899).
  Une alerte ouverte depuis une boîte à pipette n’est plus cachée par la fenêtre posée sur l’image.
- Préférences : Réinitialiser les préférences à la fermeture (#25928) ; Taille de cache des tuiles et trois boutons
  d’optimisation (#25958), sans mesure de vitesse ; deux pastilles pour le damier et les couleurs non imprimables (#25985).
- Des outils de groupes différents partagent une lettre ; Maj + lettre les parcourt dans l’ordre de la barre (#21295).
- Une saisie de texte continue dans la vue du document où l’on clique (#16897). Échap limité au calcul du document actif :
  pas examiné.
- Vues d’un même document numérotées « :1 », « :2 ». Onglets glissés d’un cadre à l’autre ou rendus flottants, Échap annule ;
  une fenêtre flottante lâchée par son titre sur une barre s’y ancre (#16415).
- Vu, non corrigé : le carré entre les deux barres de défilement laisse voir un bout de l’image.
- Non essayés : Wayland (onglets glissés, raccourcis d’un panneau flottant), plusieurs écrans, échelle autre que 100 %,
  Windows, Qt 6.8.3.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent. Vérification mémoire passée sur `93d5c58` (727 essais ui,
  aucun défaut), correctifs du pinceau et des panneaux compris.

**Série 191.** Changements de PhotoCraft jusqu’à `3f5427fccd` : calques.

- Remplir : les modes de fusion qui ont leur propre règle prennent l’opacité et la couverture dans la fusion (#27894).
- Dupliquer le calque : grisé en Couleurs indexées, Bitmap et Multicouche, Alt + glisser refusé alors (#27888) ; ligne Plan
  de travail (#14613), copie rangée dans le plan choisi (#27852) ; un document créé à partir de calques démarre non
  enregistré (#27844).
- Outil Déplacement : un appui sur le nom d’un plan de travail le sélectionne et passe à l’outil Plan de travail (#25451).
- Filtre Sélectionné : liste les calques créés pendant qu’il agit, et la ligne revient quand on annule une suppression
  (#27799, #27800). Sélection › Tous les calques ne prend que les calques listés (#27747).
- Barre des tâches contextuelle, calque d’image : Plus de propriétés en premier dans le menu ⋯ (#16947).
- Les écarts qui restaient sont portés en séries 193 et 196.
- Non essayés : Alt + glisser d’une étiquette de plan, Tous les calques rejoué par une action, Remplir avec motif ou
  historique hors RVB, filtre Sélectionné dans un cadre. Rien vérifié à l’écran.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent. Vérification mémoire passée avec la série 192.

**Série 192.** Changements de PhotoCraft jusqu’à `3f5427fccd` : transformation, réglage Clarté et correction du voile.

- Transformation manuelle : six méthodes d’interpolation, Bicubique automatique au départ ; plus lisse, plus net et
  automatique donnent les valeurs de pixels des essais de PhotoCraft (#15898). En RVB 32 bits, les trois bicubiques fixes
  sont grisés.
- Question avant qu’une distorsion change une forme dynamique en tracé (#25350). Déformation : Échap désarme d’abord un
  fractionnement (#27832), une ancre choisie à un croisement retire ses deux lignes (#27818).
- Propriétés : cadre de plusieurs calques ou d’un groupe pendant la transformation (#19064). Recadrage en perspective :
  ordre des boutons de l’invite (#14965, #21052).
- Clarté et correction du voile : rendu mesuré de PhotoCraft à la place du développement Camera Raw, par tuiles sans
  couture, en RVB, gris, CMJN et Lab, à 8, 16 et 32 bits ; refusé dans les tables de correspondance (#22746).
- PSD : objets dynamiques lus et écrits jusqu’à 8 niveaux ; au-delà, l’enregistrement n’est qu’une copie.
- Lissage : quand le pointeur s’arrêtait juste après une mise à jour, la fin provisoire du trait pouvait ne pas le
  rejoindre ; elle est refaite 8 ms plus tard au plus. L’essai `smoothedStrokeTail`, sensible à la charge, est corrigé.
- Temps d’un pas d’aperçu de transformation sur 6000 × 4000 (machine chargée, à 15 % près) : le nouveau réglage de départ
  coûte 15 à 70 % de plus que Bicubique sur une boîte mise à l’échelle (90 % : 163 à 191 ms ; 150 × 70 % : 103 à 173 ms),
  rien sur un déplacement. Clarté : environ 1 s pour un rendu entier.
- Écarts qui restent (préférence Interpolation, objets dynamiques et sélection sur plusieurs calques : portés en série 195). Clarté : le calque
  est gardé dans un PSD (bloc privé), alors que PhotoCraft impose une copie ;
  proposé dans tous les cas par le Pinceau de réglage.
- Non essayés : l’application à l’écran, les nouvelles méthodes avec un masque seul, Transformer à nouveau et les actions,
  Correction du voile dans un objet dynamique. `craft-libs` non lu.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent. Vérification mémoire passée (734 essais, aucune erreur ASan). Jusqu’ici,
  les comportements indéfinis (UBSan) étaient écrits dans les journaux sans faire échouer le passage ; refait en série 194.

**Série 193.** Suites des séries 191 et 192 : Forme d’historique artistique, calques.

- Forme d’historique artistique : générateur de traits de PhotoCraft (#18336), longueur selon la pression du stylet et
  croissance des grandes pointes (#21963). Comparé au code de PhotoCraft compilé seul, 8 styles × 3 cas : traits et
  touches identiques, pixels à 1 niveau près. Le trait se peint pendant le geste (PhotoCraft le peint au relâchement).
- Dupliquer le calque : l’origine reste active après une copie vers un autre document (#14605) ; seuls les documents RVB,
  Niveaux de gris, CMJN et Lab sont proposés, avec l’origine (#14612).
- Calque › Nouveau et boutons du panneau Calques grisés selon le mode de l’image (#16762, #17370, #18163, #20028, #24475).
- Barre des tâches contextuelle : Masquer, Réinitialiser, Épingler dans le menu ⋯.
- Arrière-plan changé en « Calque 0 » par une commande : le panneau Calques gardait l’ancien nom et l’ancien cadenas.
  `Session::commit` annonce maintenant ce changement. Liste des méthodes d’interpolation élargie : « Bicubique
  automatique » était coupé.
- Écarts qui restent : longueurs de Boucle serrée longue et Boucle lâche longue estimées, PhotoCraft n’a pas ces styles.
  Tenue de l’appui : série 202.
- Non essayés : stylet réel, refus du cadenas et du double-clic de l’Arrière-plan, « Nouveau calque » rejoué par une
  action dans ces modes. `craft-libs` non lu.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent. Vérification mémoire faite avec la série 194.

**Série 194.** Curseurs de peinture, fin du trait du Pinceau mélangeur, Pinceau de réglage.

- Préférences › Curseurs complète, Pinceau mélangeur et Pinceau de réglage : voir les lignes cochées de « Écarts qui restent ».
- Traits sans horodatage (Pinceau mélangeur, Tampon de motif) : la fin provisoire ne disparaît plus après 40 ms de
  pointeur immobile.
- Non essayés : suivi de la souris sur un vrai écran, forte densité.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (739 essais). Vérification mémoire de tout le
  code, séries 193 et 194 comprises : ni erreur ASan, ni comportement indéfini (UBSan), qui font maintenant échouer le passage.

**Série 195.** Interpolation de l’image et vitesse de la transformation.

- Préférences › Général › Interpolation de l’image réglable, Bicubique automatique au départ, suivie par les commandes qui
  la lisent dans PhotoCraft (#15898, #18091, #17578, #17881). Le recadrage en perspective automatique passe en Bicubique
  hors de 8 bits.
- Objets dynamiques : la méthode choisie en validant une boîte devient celle de l’objet, sans variante.
- Plusieurs calques avec une sélection de pixels : seule la partie sélectionnée des calques de pixels, de réglage et de
  remplissage est transformée (#19064) ; Propriétés suit la boîte.
- Déformation en Au plus proche : contour franc, à l’aperçu comme à la validation.
- Mise à l’échelle RVB 8 bits : un pas d’aperçu sur 6000 × 4000 passe de 97 à 180 ms à 14 à 27 ms (32 fils, machine
  chargée), environ trois fois plus rapide avec de la transparence. Pixels identiques à l’ancien calcul sur 1 500 cas au
  hasard. Les 16 et 32 bits, les réductions sous un quart et les rotations gardent l’ancien temps.
- Panneau Couleur : les champs R, V et B, trop étroits, montraient « 2 » au lieu de « 255 ». Essai `colorPanelFieldsFit`.
- Non essayé : l’application lancée à la main. `craft-libs` non lu.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (742 essais) ; une réduction vue à l’écran. Vérification
  mémoire passée avec les séries 196 et 197.

**Série 196.** Curseurs des autres outils, bouton Groupe, vitesse du Pinceau mélangeur, champs de nombre.

- Outils sans pointe : le curseur de PhotoCraft en Standard, sa croix ouverte en Précis ; flèche pendant le
  redimensionnement de la forme (#25363), « Choisir un objet » (#17619), cible Alt du Pinceau mélangeur. L’outil
  Déplacement prend son curseur, une flèche avec une croix à quatre branches, aussi sur l’étiquette d’un plan de travail.
- Calque › Nouveau : conditions selon les calques choisis (#17306, #14709, #18190, #17327).
- Bouton Groupe du panneau Calques : plusieurs calques choisis, ou Maj, sont associés ; Ctrl crée un groupe vide au-dessous,
  Alt ouvre la boîte.
- Pinceau mélangeur : au-delà de 1 024 px, le trait se peint au relâchement, comme dans PhotoCraft. Un tampon est maintenant
  calculé sur plusieurs cœurs,
  à un niveau près : en 8 bits, 10 → 2 ms à 500 px, 44 → 6 ms à 1 024 px, 228 → 30 ms à 2 500 px ; en 16 bits, 20 → 7,
  85 → 19 et 413 → 61 ms (32 fils, machine calme).
- Barre d’options : largeur et hauteur des sélections et des tranches, échelle du motif, trop étroites pour leurs plus
  grandes valeurs. L’essai `shownValuesFit` parcourt la barre de chaque outil et chaque panneau.
- Gestes de la Plume, segment à main levée et Plume de courbure : portés en série 201.
- Non essayés : vrai écran, forte densité, stylet. `craft-libs` lu à une révision plus ancienne que celle de PhotoCraft.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (756 essais, séries 196 et 197 ensemble). Vérification
  mémoire passée avec les séries 195 à 197, sans défaut signalé ; un essai dépendait d’un voisin, corrigé.

**Série 197.** Changements de PhotoCraft jusqu’à `7f1b3e572e` : texte, calques, magnétisme.

- Conversions de texte sur tous les calques choisis, clic droit sur le seul calque cliqué (#27881) ; soulignement et barré
  gardés par Convertir en forme et Créer un tracé de travail (#27914) ; styles par défaut : portés en série 204 (#27927).
- Remplir refusé avec plusieurs calques choisis (#27902) ; filtre « Vide » et textes vides (#27847) ; noms gardés par
  Dupliquer le calque (#27856).
- Magnétisme aux tranches (#27954, #27955) et à la position de départ (#16855, #25408) ; portée de 7 pixels d’écran au lieu
  de 8 (#16858, #19583), 8 pour les espacements égaux ; à distance égale, un bord l’emporte sur le centre.
- Lasso polygonal, Ctrl-clic (#18112, #21652) ; Déformation, Entrée (#27757) ; aide de la Transformation manuelle dans
  Infos (#25382).
- Défauts anciens corrigés : contours du texte vertical dépendants de la résolution d’écran ; « Personnalisé… » de la
  déformation ouvert deux fois.
- Non essayés : application à l’écran, Remplir rejoué par une action avec plusieurs calques, glisser réel du cadre de
  Recadrage vers une tranche, Alt + glisser avec la position de départ.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (756 essais, séries 196 et 197 ensemble). Vérification
  mémoire passée avec les séries 195 à 197, sans défaut signalé ; un essai dépendait d’un voisin, corrigé.

**Série 198.** Signes des curseurs, objets dynamiques, L et H, actions sur les groupes.

- Signes +, − et × des outils de sélection, signes des plumes, flèche du Pot de peinture (#12539), pointes de flèche de
  Déplacement pendant un glisser (#18160). La Plume reprend un tracé ouvert par l’un de ses bouts.
- Objets dynamiques : barre de Transformation manuelle sans inclinaison ni Interpolation (#17883, #25394) ; les rotations
  et symétries prédéfinies leur donnent Au plus proche.
- L et H de Propriétés suivent la sélection de pixels ; la sélection transformée passe toujours en Bilinéaire.
- Pinceau mélangeur : Alt + clic refusé au-delà de 1 024 px.
- Le Lasso polygonal se ferme à 3 px sur chaque axe au lieu de 7 (#20370), la Plume de courbure à partir de trois points ;
  les outils Tranche ne s’aimantent à aucune tranche. Essais `closingDistances`, `snapToSliceEdges`.
- Actions : groupe rejoué au-dessous ; « Supprimer un groupe et son contenu » gardé dans un `.atn` (clé `deleteContained`,
  non vérifiée dans Photoshop).
- Image d’après un seul plan de travail reste grisé : PhotoCraft laisse la commande active, mais elle échoue.
- L et H sans calque touché, curseurs du Masque rapide, copie Ctrl + Alt et ciseaux : portés en série 201.
- Non essayés : vrai écran, forte densité, stylet, `.atn` ouvert dans Photoshop.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (765 essais). Vérification mémoire passée ; elle a signalé
  un seul défaut, dans une fenêtre détruite sans avoir été fermée, corrigé en série 199.

**Série 199.** Changements de PhotoCraft jusqu’à `f1ee41b557` : masques, actions, cadres, magnétisme, Remplir.

- Une sélection limite la transformation au masque ciblé ; masque délié indépendant des verrous ; calques liés emportés
  par la Transformation manuelle (#22382, #22085, #11217).
- Enregistrer une copie dans un dossier, lu et écrit dans un `.atn` ; le fichier du document n’est remplacé qu’avec accord
  (#17197, #21262).
- Convertir en cadre garde la taille exacte du calque (#19453) ; forme personnalisée d’après le tracé choisi et celui du
  calque actif (#14284).
- L’Arrière-plan n’est plus une cible du magnétisme aux calques ; centre de la zone de travail avec Limites du document
  (#27922). Le filtre Sélectionné liste le contenu d’un groupe choisi (#27796).
- Sélecteur de couleurs des préférences montré sous Windows seulement (#21967).
- Remplir sur un masque ou une seule couche : modes de couleur, Derrière, Effacer et transparence conservée grisés ; une
  étape d’action qui les demande est refusée (#27910). Essai `fillOnMaskAndChannels`.
- Grille affichée pendant qu’Extras est décoché (#18532, #28098), commune à tous les documents ; une vue ouverte sans les
  extras ne montre plus la grille de pixels, les annotations ni les contours. Essai `gridWithoutExtras`.
- Gomme : angle de la forme dans la barre d’options, vide et grisé en Carré (#25423). Essai `eraserAngle`.
- Avec une sélection, la boîte de transformation d’un calque de pixels et les contrôles de l’outil Déplacement sont la
  sélection (#5297), comme les étapes d’action. Pas de contrôles sur un calque qui bouge entier avec une sélection
  (#21860), sur l’Arrière-plan seul (#11101), ni sur un calque masqué ou verrouillé (#25466). Essai
  `transformBoxIsTheSelection`.
- Une fenêtre détruite sans avoir été fermée se cache d’abord (signalé par UBSan). Essai `windowDestroyedWhileShown`.
- Non essayés : vrai écran, forte densité, Windows, `.atn` de Photoshop avec une copie dans un dossier.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (776 essais). Vérification mémoire passée, sans défaut.

**Série 200.** Changements de PhotoCraft de `f1ee41b557` à `fe65e5675f`.

- Pointes échantillonnées réduites par un filtre en tente [1, 2, 1] au lieu d’une moyenne par deux (#18235, #19087) ; le
  contour du curseur suit la taille et la place réellement peintes (#19337). Valeurs mesurées sur PhotoCraft dans `core_test`.
- Remplir en Normal, document Lab : mélange sur L, a et b (#27909).
- Déformation : fractionner la grille par défaut n’ajoute que la ligne demandée (#27820). Essai `warpTransform`.
- Conversions de texte grisées sur un calque verrouillé (#27912), sauf Pixelliser, qui ne regarde que le verrou du calque.
  Créer un tracé de travail retire la sélection dans la même étape (#28144). Essai `convertSelectedTexts`.
- Menu Calque grisé pendant une transformation (#27896). Essai `layerMenuDuringTransform`.
- « Dupliquer le plan de travail » dans le titre de la boîte (#28137). Essai `duplicateDialogTitle`.
- Barres des tâches : le menu ⋯ d’un masque commence par ses propres lignes (#23457) ; un nouveau dégradé demande son nom
  et Inverser n’a plus l’aspect d’un bouton enfoncé (#23451). Essais `contextTaskBars`, `gradientTaskBar`.
- Déjà conformes : grille gardée en quittant Déformation (#27785), diamètre recalculé à chaque trait (#27511).
- Sans objet ici : #23505 (egui), #24195, #15469 et #21289 (moteur, mises à jour).
- Une graine de filtre imposée le reste après chaque filtre : l’essai `filters` tirait la sienne au hasard et échouait de
  temps en temps sur Soufflerie.
- Non essayés : vrai écran, Windows.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (785 essais, séries 200 et 201 ensemble).
  Vérification mémoire passée, sans défaut.

**Série 201.** Gestes de la Plume et des lassos, curseurs, enregistrement, Supprimer l’arrière-plan.

- Plume : le dernier point rétracte ou retire sa tangente, Alt saisit celle du point précédent (#10726, #12893). La Plume de
  courbure reprend un tracé ouvert ; un tracé neuf se ferme dès deux points, un tracé repris à partir de trois (la série 198
  en demandait trois partout). Essais `penLastPointAndPreviousHandle`, `curvaturePenResumesOpenPath`, `closingDistances`.
- Lassos : main levée avec Alt dans le Lasso polygonal (#20371), segments droits avec Alt dans le Lasso, sommet posé au
  relâchement (#18111), opération fixée au premier appui (#18115), ligne de deux points sans sélection (#18113). Essais
  `lassoFreehandAndStraight`, `testOutlineDraft`.
- Curseurs : flèche simple en Masque rapide inactif, copie Ctrl + Alt, ciseaux de Ctrl (#19882, #20372, #18121). Essai
  `moveStandInCursors`.
- L et H de Propriétés changent le contour seul quand la sélection ne touche pas le calque (#19629).
- Convertir en cadre part du contour des lettres.
- Supprimer l’arrière-plan : sujet masqué sans modèle externe, calques verrouillés compris (#19672, #23448). Essai
  `removeBackground`.
- Enregistrer une copie : Calques et Couches alpha (#19865), dans une petite boîte propre à Imagine ; PhotoCraft n’en fait que
  des paramètres de commande. Enregistrer et Tout enregistrer demandent avant de remplacer un fichier modifié ailleurs
  (#6596). Essais `copyWithoutLayersOrAlpha`, `saveAsksWhenChangedOnDisk`.
- Écarts qui restent : barre des tâches après un détourage ; copie sans calques ou sans couches alpha absente des `.atn` ;
  Ctrl + Alt + glisser règle la pointe avec les outils à pointe, au lieu de copier. `craft-libs` lu à `49a8278`.
- Non essayés : vrai écran, stylet, boîtes de fichiers du bureau, qualité du détourage sur des photos.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (785 essais, séries 200 et 201 ensemble).
  Vérification mémoire passée, sans défaut.

**Série 202.** Écarts anciens fermés : objets dynamiques, texte, motifs par script, journal.

- La boîte de transformation d’un objet dynamique suit son contenu, tourné ou non (#17911). Essai
  `smartObjectBoxStaysOnTheObject`.
- Rechercher et remplacer du texte : fenêtre qui reste ouverte, champs retenus (#14665, #18261, #18264, #18267, #18271). Essais
  `findReplaceWindow`, `findReplaceWarnings`.
- Forme d’historique artistique : l’appui tenu continue de peindre (#12625, #18332). Essai `artHistoryHeldPress`.
- Page préc. et Page suiv. pendant la saisie (#17905). Essai `textPageKeys`.
- Édition › Menus : onze couleurs (#14336). Essai `menuColorList`.
- Polices manquantes : variante absente d’une famille installée (#10142). Essai `missingFontFace`.
- Édition › Remplir : motifs par script (#17428 à #17433). Essais `testScriptedPatterns`, `scriptedPatternFill`.
- Préférences › Journal de l’historique : fichier texte, une ligne par état. Essai `historyLogFile`.
- Portables notés ici : tous portés en série 204.
- Non essayés : vrai écran, Photoshop, motif par script en Couleurs indexées ou rejoué par une action.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (794 essais). Vérification mémoire
  passée, sans défaut.

**Série 203.** Changements de PhotoCraft de `fe65e5675f` à `9d1b5e00bb`.

- Texte dynamique, disposition Bloc (#16203) : menu Texte, bascules de la barre d’options et de la barre des tâches, section
  de Propriétés, clés du PSD. Essais `testDynamicText`, `dynamicTextBlock`, `dynamicTextCommands`.
- Pinceau de réglage : Clarté et correction du voile à 50 et 50, Grain à 50, en RVB 8 et 16 bits, une graine par calque Grain
  (#25442). Essais `grainLayerSeeds`, `adjustmentBrushModes`.
- Créer un tracé de travail garde ouverte la saisie d’un masque de texte (#28145). Essai `workPathWhileTyping`.
- Curseur interdit des outils de peinture et du Dégradé sur un calque verrouillé (#28277). Essai `lockedLayerCursors`.
- Ctrl + flèches déplace le calque avec les outils que Ctrl change en Déplacement (#28294). Essai `ctrlMovesWithTools`.
- Tout flotter garde le document actif au premier plan (#28371). Essai `floatAllKeepsActive`.
- Écarts qui restent : Cercle, Arche et Arc ne sont pas composés, comme dans PhotoCraft ; ils restent dans le PSD. Le SVG
  copié d’un texte dynamique ne garde pas le corps de chaque ligne. Les coupures de ligne sont celles de Qt.
- Non essayés : vrai écran, PSD de Photoshop avec texte dynamique, comparaison pixel à pixel avec PhotoCraft.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (801 essais). Vérification mémoire passée, sans défaut.

**Série 204.** Écarts anciens fermés : Informations, actions, symétrie, remplissages.

- Fichier › Informations : douze catégories, paquet XMP gardé, TIFF et WebP. Essais `testXmpPacket`, `testCameraRows`,
  `fileInfoKeepsPacket`.
- Contenu pris en compte : trous minces (#1366). Essai `testThinContentFill`.
- Remplissage d’après le contenu dans les actions (#14254). Essai `contentAwareFillActions`.
- Clarté et Correction du voile : marge de 512 px au plus, image réduite au-delà de 16 mégapixels.
- Styles de texte par défaut : styles nommés du document, ajoutés à un autre (#27923). Essai `defaultTypeStyles`.
- Symétrie : points du trait reflétés. Essais `testSymmetry`, `pathExtras`.
- Dégradé de bruit d’un PSD : pixels de Photoshop. Essai `testPsdNoiseFill`.
- Remplir une couche ou le mode Masque, un groupe étant actif. Essai `fillRefusedWithSeveralLayers`.
- Actions : Déformation, marionnette et perspective ; évènement `perspectiveWarpTransform` lu (#10710). Essai `warpActions`.
- Écarts qui restent : titre gardé avec « Copyright et coordonnées » dans PhotoCraft ; raccords de plus de quatre Clarté empilées ;
  forme remplie d’un dégradé de bruit ; perspective d’un `.atn` qui nomme un autre calque.
- Non essayés : vrai écran, Photoshop, tablette réelle.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (809 essais, séries 204 et 205 ensemble).

**Série 205.** Changements de PhotoCraft de `9d1b5e00bb` à `658952fd38`.

- Valeurs près du pointeur pendant un geste, et leur préférence dans Outils (#18999, #25458). Essai `dragReadout`.
- Déformation d’un objet dynamique : la dernière se rouvre, une autre la remplace, Réinitialiser la retire (#27783, #12491).
  Essai `storedWarpReopens`.
- Dégradé sur un masque ou une couche alpha en 16 et 32 bits : rampes mesurées (#19361, #18670, #18671, #12010). Essais dans
  `core_test`.
- Dupliquer le calque : la copie se place d’après ce que montre un groupe ou un masque (#27850) ; l’arrière-plan le reste vers un
  nouveau document (#28113). Essais `testCopyOffset`, `duplicateBackgroundToNew`.
- Transformer une partie choisie de l’arrière-plan le garde arrière-plan, sur la couleur d’arrière-plan (#28099). Essai
  `transformBackgroundSelection`.
- Curseur interdit des outils de peinture sur un calque de texte (#28274). Essai `typeLayerCursors`.
- Propriétés › Transformation retient aussi Ctrl + A, les chiffres et Tab pendant la boîte (#25387). Essai
  `propertiesHoldEnter`.
- Déjà conformes : #27937, #28094, #28419. Sans objet : #28682 (ligne de commande).
- Écarts qui restent : un objet dynamique avec un masque lié ne rouvre pas sa déformation, une nouvelle s’y ajoute, car le masque a
  suivi la première ; une boîte déjà déplacée ajoute aussi une déformation au lieu de remplacer l’ancienne, que PhotoCraft perd.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (809 essais, séries 204 et 205 ensemble). Vérification mémoire passée, sans
  défaut.

**Série 206.** Changements de PhotoCraft de `658952fd38` à `c1023ffe26`, et ses langues.

- Barre d'outils à deux colonnes : carrés de couleur agrandis (#27035). Essai `toolbarColumns`.
- Outil prédéfini surligné tant qu'une touche d'outil est tenue, effacé par un autre outil (#27037). Essai `springToolKeys`.
- Sélecteur d'outils prédéfinis : 267 × 169 au départ et au moins (#19786, #27036).
- 33 langues tirées de craft-i18n (`e56d26244b`), choisies d'après le système par les règles de PhotoCraft. En arabe, hébreu
  et ourdou, la fenêtre se lit de droite à gauche. Essai `catalogLanguages`, captures en allemand et en hébreu.
- Écart : l'intérieur des panneaux et les boîtes se retournent aussi, par Qt ; PhotoCraft les laisse de gauche à droite.
- Non essayés : relecture par des personnes qui parlent ces langues, polices des écritures d'Asie sous Windows, vrai écran.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (810 essais).

**Série 207.** Fenêtres flottantes à onglets, ligne de commande, et PhotoCraft jusqu'à `428441a8b9`.

- Fenêtres flottantes à onglets : un nouveau document, un onglet ou une fenêtre déposés s'y joignent (#19797, #20664). Essai
  `floatingWindowTabs`.
- Nouvelle fenêtre : un onglet juste après la vue active, dans le même groupe (#28420). Essai `newWindowForDocument`.
- Toutes les fenêtres flottantes, Cascade et Mosaïque : pas, tailles et état des commandes de PhotoCraft (#16887, #16890,
  #16892, #28370). Essai `floatCascadeTile`.
- Objet dynamique et calque de remplissage : curseur interdit dans tous les modes, pour six outils de plus ; le Pinceau garde sa
  pointe s'il crée un calque (#28282). Essai `smartAndFillCursors`.
- Alt avec un outil de forme : l'appui prélève le premier plan et le Fond, et le curseur l'annonce (#13245, #28276). Essai
  `shapeAltEyedropper`.
- `imagine-cli` : convertir, décrire, exécuter des commandes, traiter un dossier, sans écran. Dix essais `cli*`.
- Déformation, Grille › Personnalisé… : la boîte pouvait se rouvrir après OK. Essai `warpEnterAfterPick`.
- Écarts : déposer sur une autre fenêtre flottante et y réordonner les onglets sont propres à Imagine ; rendre flottant depuis
  une mosaïque garde les cadres.
- Non essayés : fenêtres à la vraie souris, sous Wayland et en échelle fractionnaire, calque déposé sur un onglet flottant ;
  `imagine-cli` comparé au vrai `photocraft-cli` ; pixels de ses sorties AVIF, JPEG XL, JPEG 2000, HDR et GIF.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (824 essais).

**Série 208.** Gamma du texte, dernières étapes d'action, et PhotoCraft jusqu'à `c1f08eb017`.

- Couleurs, « Fondre le texte avec un gamma » : 1,45, actif au départ, dans la fusion, les styles, le CMJN et l'export. Cinq
  calques de texte pleine page (3000 × 2000) : 34 → 85 ms en 8 bits. Essais `testTextGamma`, `textGammaSetting`.
- Actions : transformation d'un tracé, dégradés modifiés sur l'image, œil des filtres dynamiques, Sélection rapide et d'objet,
  options de fusion, durée des traits, Remplir avec Script. Essai `ownGestureSteps`.
- Ajuster à l'écran agrandit les petites images (#27039), dans la partie que laissent les barres et les règles, avec 11 pixels de
  marge (#17924). La vue d'ensemble (H tenue) suit la même règle. Essai `fitOnScreenEnlarges`.
- Sélection rapide : signe + ou − dans l'anneau, curseur de déplacement sur la sélection, Échap abandonne le trait (#28278). Essai
  `quickSelectionCursor`.
- Fermer une des deux vues d'un document (#28425) : déjà fait.
- Écart : l'œil d'un filtre enregistre l'état choisi ; PhotoCraft enregistre une bascule.
- Non essayés : `.atn` de ces étapes dans Photoshop, vitesse du gamma en 32 bits et en CMJN.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (836 essais, séries 208 et 209 ensemble).

**Série 209.** Panneau Montage, calques vidéo et Rendu vidéo, comme dans PhotoCraft.

- Montage : création (30 images à 30 i/s), lecture en boucle, tête de lecture, une piste par calque. Gardé dans `.imagine` et dans le
  PSD (ressource 1075). Essais `testTimeline`, `testPsdTimeline`, `timelinePanel`, `motionWorkspace`.
- Calques vidéo : les douze commandes, images retouchées une à une ; taille, rotation, recadrage et changement de mode
  s'appliquent à toutes. Essais `testVideoLayers`, `testVideoFollowsDocument`, `videoLayerCommands`, `footageFiles`.
- Rendu vidéo : suite PNG sur du noir. Essai `renderVideoFrames`.
- Enregistrer pour le web : lecture de l'animation dans les aperçus. Essai `saveForWebAnimation`.
- La disposition des panneaux passe à la version 15 : celle qui était enregistrée revient une fois à celle de départ.
- Limites, celles de PhotoCraft : pas de fichier vidéo ; le PSD ne garde que l'image actuelle d'un calque vidéo.
- Non essayés : PSD animé venant de Photoshop, lecture en vraie session, annulation du Rendu vidéo. Une action ne retient pas le
  chemin du métrage choisi.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (836 essais, séries 208 et 209 ensemble).
  Vérification mémoire des séries 206 à 209 : passée sans défaut (931 réussis). Paquets Linux et Windows construits.

**Série 210.** Changements de PhotoCraft de `c1f08eb017` à `5df5fdb37c`.

- Styles de texte par défaut : styles nommés du document, chargés aussi pendant la saisie (#27923). Essai `defaultTypeStyles`.
- Déplacement : la distance près du pointeur suit l'unité des règles (#28921). Essai `dragReadout`.
- Repères commentés, survol avec Ctrl : étendue entière des calques choisis, avec ou sans sélection (#28920). Essai
  `smartGuidesWithSelection`.
- Plan de travail copié vers un autre document : placé à côté de ce qui s'y trouve, zone de travail agrandie (#28103). Essais
  `testDuplicatedBoards`, `duplicateLayerDialog`.
- Table de montage #191919 par défaut, noms des plans lisibles sur tout gris (#25943, #25945). Essai `boardNamesReadable`.
- Modes d'écran depuis un panneau flottant (#27051) : déjà fait. Essai `screenModeFromFloatingPanel`.
- Contour des objets mesurés (#16860) et pointes ouvertes (#19848) : faits en série 211. L'encre des noms de
  plans est déduite des essais de PhotoCraft (craft-libs 0352075f non lu).
- Non essayés : vrai écran, copie d'un plan contenant du texte ou un groupe.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (840 essais).

**Série 211.** Changements de PhotoCraft de `5df5fdb37c` à `720a2ee4d7`.

- Magnétisme et repères commentés : forme à contour par son tracé, pixels sélectionnés, cadre commun des calques choisis, signe
  décimal du système (#28922, #28927, #28932, #28935).
- Sélection directe : ajouter ou supprimer un point depuis le menu du clic droit (#25563, #27223). Essai `directSelectionPointRows`.
- Transformation : avec une sélection, le verrou des pixels décide ; sinon celui de la position (#28136). Essai
  `transformLocksAndSelection`. Contrôles de Déplacement et point de référence (#25467) : déjà fait.
- Barre du texte : Plus de propriétés, corps hors bornes ramené à la plus proche valeur ; Entrée dans ce champ n'ajoute plus une
  ligne au texte (#25606). Essai `typeTaskBar`.
- `imagine-cli` : résumé de `commands`, noms proches, texte coupé par son cadre (#27730, #28290). Essais `cliCommands`,
  `cliTextCut`, `textCutByItsBox`.
- Barre d'options : les champs s'élargissent avec la police du système (« 10 % » du Lissage était coupé dans l'AppImage). Essai
  `barFieldsFollowTheFont`.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (853 essais, séries 211 et 212 ensemble).

**Série 212.** Écarts anciens fermés : styles, actions, fond des formes, plein écran.

- Texte CMJN d'un PSD : encres exactes jusqu'aux pixels. Essais `testTextInks`, `textInks`.
- Styles de paragraphe avec formats de caractères, styles partiels, « Aucun », pages des Options de style. Essais `testTextStyles`,
  `testPartialTextStyles`, `textStylesPanels`.
- Actions : modification partielle d'un tracé, préréglage de dégradé, boîte Contenu du calque d'un dégradé, symétrie, Forme
  d'historique artistique. Essai `ownGestureSteps`.
- Fond d'une forme dans la barre des tâches et Propriétés : Aucune couleur, Couleur…, Dégradé…. Essai `shapeFillPaint`.
- Plein écran quand tous les documents flottent (#16846). Essai `fullScreenFloating`.
- Pluriels des langues : une ligne `@plural` par texte. Essai `catalogLanguages`.
- Non essayés : ces étapes dans Photoshop, plein écran sous un vrai gestionnaire de fenêtres.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (853 essais, séries 211 et 212 ensemble).
  Vérification mémoire des séries 210 à 212 : passée sans défaut.

**Série 213.** Changements de PhotoCraft de `720a2ee4d7` à `27daf5bb78`.

- Outils de forme : Ctrl donne la Sélection de tracé (#25464). Essai `shapeCtrlPathSelection`.
- Transformation : objets dynamiques montrés sans leurs filtres, aussi dans un groupe, avec un avis (#25570, #21137). Essai
  `transformSmartFilterPreview`. Couleurs du profil dans la boîte (#28956) : déjà fait. Essai `transformPreviewKeepsTheProfile`.
- Déformation : question avant qu'une autre grille perde les points déplacés ; la liste Grille montre la grille réelle, et « Par
  défaut » revient à un seul carreau (#27835). Essai `warpGridQuestion`.
- Préférences : nombre de fichiers récents entier, de 0 à 100, avec alerte (#25911). Essai `recentFilesPreference`.
- Un calque masqué d'un groupe compte dans le cadre de la boîte, comme dans PhotoCraft.
- Non essayés : filtres pendant la transformation d'un cadre et « Transformer à nouveau », vrai écran.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (858 essais).

**Série 214.** Écarts signalés par les séries 210 à 212.

- Barre des formes : Fond et Contour en Aucune couleur, Couleur…, Dégradé….
- Encres CMJN d'un PSD gardées exactes pour les remplissages, les contours et les effets.
- Actions : boîtes Couleur unie et Motif ouvertes par double-clic dans le panneau Calques.
- Magnétisme aux plans de travail et aux lettres du texte de point ; étiquettes et flèches de PhotoCraft.
- Barre des tâches pour un calque de texte choisi seul. Masque vectoriel visé seul : rotation, symétrie, déplacement (#28136).
- `imagine-cli` : réglages nommés, `select.rect`, `command.list`, complétions et pages de manuel. Essais `cliNamedSettings`,
  `cliSelectRect`, `cliDocs`. Un filtre sans réglages prend les valeurs de départ de PhotoCraft, plus celles de la dernière boîte.
- Non essayés : complétions fish, elvish et PowerShell, comparaison avec photocraft-cli, vrai écran.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (867 essais).
- Paquets Linux et Windows construits à blanc sur GitHub, sans publication.

**Série 215.** Pilotage externe et fenêtre posée sur l'image.

- `imagine-cli serve` (JSON, une demande par ligne) et `mcp`, `imagine --control` et `mcp --bridge` : 127.0.0.1 seulement,
  jeton demandé, fichiers limités aux dossiers accordés. Essais `remote…`.
- Eclairage passait sous ses poignées et ne se déplaçait plus (Wayland) ; Flamme, Cadre photo et Arbre étaient couverts de
  noir (AppImage, donc XWayland). La fenêtre transparente posée sur l'image est maintenant une fille de celle de l'image, sous
  la boîte, pour toutes les boîtes qui prélèvent ou glissent sur l'image. Sous Windows et X11 seul, rien ne change. Essai
  `pickWindowStaysUnderItsDialog` ; vérifié dans packarch sans écran, en Wayland et en XWayland.
- AppImage : modules Wayland de Qt ajoutés. Sans eux, elle passait toujours par XWayland.
- AppImage, suite : modules OpenGL de Qt pour Wayland ajoutés ; ils manquaient avec les précédents. La construction échoue
  désormais si l'un d'eux est absent. AppImage essayée dans packarch sans écran, en Wayland et en XWayland.
- Panneau Calques : les champs Opacité et Fond suivent la police du système, leur « % » n'est plus coupé. Essai
  `barFieldsFollowTheFont` étendu.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (886 essais), sur le code de la 0.40.0.
  AddressSanitizer et UBSan : 986 contrôles réussis, aucun défaut, sur le code d'avant les deux dernières corrections.

**Série 216.** Masques vectoriels, tracé de travail et derniers réglages nommés.

- Masque vectoriel : Ctrl + clic sur sa vignette le récupère comme sélection, Maj + clic le désactive, un clic sur le lien le
  délie. Ctrl + Maj ou Alt ajoute, soustrait ou croise. Un calque de remplissage créé avec un tracé actif est masqué par lui.
  Essais `vectorMaskClicks`, `fillMaskedByPath`.
- Magnétisme aux bords et au centre de la sélection. Le Recadrage en perspective ne s'accroche, à son départ, qu'aux limites du
  document. Essai `selectionSnap`.
- Barre des tâches du texte aussi avec les outils de masque de texte. Essai `typeLayerTaskBar`.
- Actions : calques de remplissage et de réglage du bouton du panneau Calques, enregistrés, rejoués et écrits en `.atn`. Essai
  `newLayerButtonActions`.
- `imagine-cli` : Dispersion, Cisaillement, Flou de forme, galerie de flous, Eclairage, Galerie de filtres (`filter.gallery.…`)
  et Camera Raw. Essai `cliNamedSettings`.
- Tracé de travail non choisi : montré et modifiable avec les outils de tracé, et par Ctrl avec un outil de forme (#25464,
  #6079). Ctrl + Entrée le cache ; il reste dans le panneau. Essai `shownWorkPath`.
- Pilotage externe : la carte de Dispersion et les valeurs internes d'une étape ne peuvent pas désigner un fichier hors des
  dossiers accordés. Essai `remoteCommands` complété.
- Laissé : `pinSpace`, `shapeId`, `encodingGamma` et `layer` de Camera Raw en ligne de commande ; la sélection du masque
  vectoriel et certains remplissages (encres CMJN exactes, dégradés complexes) dans les `.atn`.
- Non essayés : `.atn` dans Photoshop, PSD de Photoshop avec un tracé de travail, vrai écran.
- Contrôle : `core_test` et les 28 parties de `ui_test` passent (967 contrôles). AddressSanitizer et UBSan : les neuf essais
  du lot, aucun défaut.

**Série 217.** Filtre Camera Raw et durée des essais.

- Camera Raw lit les valeurs avec la courbe du profil du document : gamma 1,8 en ProPhoto, 563/256 en Adobe RVB, 1 en sRVB
  linéaire, sinon la courbe du sRVB. L'aperçu la suit, un filtre dynamique la garde, aussi en PSD. Essai
  `cameraRawFollowsTheProfile`.
- Un document 0.40.0 ou plus ancien relit ses filtres comme avant. L'inverse n'est pas vrai : la 0.40.0 ne sait pas relire un
  filtre dynamique Camera Raw enregistré en ProPhoto, en Adobe RVB ou en sRVB linéaire par cette version.
- `tests/ui_test.cpp` est compilé sans optimisation : 46 s au lieu de 187 s.
- Contrôle : suite complète sans échec (892 essais d'interface et `core_test`) ; les quatre essais Camera Raw passent aussi sous
  AddressSanitizer.

**Série 218.** Séparation de fréquences (demande de l'utilisateur, d'après Affinity ; absente de Photoshop et de PhotoCraft).

- [x] Filtre › Divers › Séparation de fréquences… : deux volets, Rayon (aussi en glissant sur l'aperçu), Gaussien, Médian ou
  Bilatéral avec Tolérance. Basse et Haute fréquence groupées au-dessus du calque, qui reste intact ; un seul état
  d'historique ; RVB et gris, 8, 16 et 32 bits ; actions et ligne de commande (`layer.frequencySeparation`).
- [x] Basculer entre basse et haute fréquence (Ctrl+Alt+H), reconnues à la structure du groupe et non à leurs noms.
- En RVB 8 bits, le groupe redonne l'image au niveau près : la basse change d'un niveau, en damier, là où le détail ne
  serait pas exact. Un calque transparent, masqué, ou qui n'est pas en mode Normal à 100 % reçoit un groupe écrêté à lui.
- Vérifié sur deux portraits avec les trois méthodes : écart nul après un aller et retour en PSD. Commande complète sur
  24 Mpx, rayon 10, ouverture comprise : 1,8 s, 2,5 s et 3,8 s. Essais `testFrequencySeparation` et `frequencySeparation`.
- Contrôle : suite complète sans échec (893 essais d'interface et `core_test`) ; 19 essais liés, dont `core_test`, sans défaut sous
  AddressSanitizer.
- [x] Aperçu pendant un glisser, image de 24 Mpx : de 9 à 100 calculs par seconde selon la méthode, le rayon et le zoom. Le
      Bilatéral à petit rayon, image entière affichée, passe de 4 à 12 par un calcul plus grossier le temps du geste.
- [ ] Réglages modifiables après coup (choix de l'utilisateur : plus tard).

### PSD et PSB, ce qui reste

- [x] Texture choisie dans Photoshop pour Windows. Le lien et le rattachement manuel sont vérifiés en série 29.
- [x] Texture incorporée. Les 35 échelles intermédiaires sont vérifiées en série 29.
- [x] Verre. La déformation avec une texture incorporée est vérifiée en série 30.
- [x] Verre. Les bords à forte déformation et le grain de Givré et de Toile sont mesurés en série 32.
- [x] Découpage. Les textures à deux niveaux, la faible fidélité et les 17 cas en retrait
      de la série 12 sont vérifiés en série 33.
- [x] Pour les 18 effets variables, comparer les distributions de tons et les textures. Les
      commandes et les premiers résultats figurent à la série 5.
- [x] Réticulation. Les contours à densité nulle sont vérifiés en série 26.
- [x] Réticulation avec grain. Les tons aux niveaux 0 et 25 et le contraste des grains sont
      vérifiés en série 26.
- [x] Vitrail. Les grands documents et les formats portrait et paysage sont mesurés en série 18.
- [x] Sous-couche. Les couleurs, les grandes brosses et la couverture sont vérifiées en série 27.
- [x] Pastels. Le dépôt du pigment sur les textures fines est vérifié en série 31.
- [x] Bas-relief et Emballage plastique. Les arrondis près des bords et les petits formats
      sont vérifiés en série 21.
- [x] Contour encré. Le changement de diagonale et les seuils de contraste sont vérifiés en série 19.
- [x] Sumi-e. Le dépôt d’encre sur les textures et les traits fins est vérifié en série 19.
- [x] Crayon Conté. Les deux couleurs et leurs niveaux sont vérifiés sans relief en série 27.
- [x] Les dix derniers niveaux de relief des quatre matières sont vérifiés en série 28.
- [x] Crayon Conté et Placage de texture. Le grain et le contraste des quatre matières sont
      vérifiés à différentes échelles en série 28. Les motifs restent propres à Imagine.
- [x] Fresque. Les aplats, les diagonales et les détails fins sont vérifiés en série 25.
- [x] Aquarelle. Les ombres et la couleur des détails fins sont vérifiées en série 25.
- [x] Plâtre. Le biseau et les huit directions de lumière sont vérifiés en série 20.
- [x] Fusain et Crayon de couleur. Le grain et la pression sont vérifiés en série 22.
- [x] Tampon. Les bords à fort contraste et les seuils de la balance sont vérifiés en série 20.
- [x] Chrome. Les transitions franches, les bords et les 121 couples de réglages sont
      vérifiés en série 23.
- [x] Motif de demi-teintes. Les trois motifs, les seuils à Contraste 50 et la pile
      Chrome puis points sont vérifiés en série 24.
- [x] Masques vectoriels. Bords lissés, tracés fractionnaires et courbes vérifiés en série 35.
- [x] Contours de calque. Les épaisseurs de 1 à 250 px et les trois positions sont
      vérifiées en série 36 sur des bords francs.
- [x] Galerie en PSD et PSB. Les codes courts et noms longs sont vérifiés en série 34.
      Les extensions propres à Imagine restent modifiables uniquement dans Imagine.
- [x] Cadres natifs de Photoshop. Lecture et réenregistrement en PSD et PSB vérifiés en série 37.
- [x] Cadres créés dans Imagine. Modification dans Photoshop et PhotoCraft vérifiée en série 38.
- [x] Contours composés. Les segments éliminés par une intersection, une réunion ou une
      soustraction sont vérifiés en série 39.
- [x] Lissage des contours vectoriels 8 bits et cadres fractionnaires vérifiés en série 40.
- [ ] Affiner les courbes décalées, notamment les contours centrés des ellipses de la série 40.
- [x] Déformation de la marionnette et Déformation de perspective se recalculent sur un objet dynamique, série 250.
- [ ] Camera Raw. Les masques locaux, profils, réglages HDR et versions de processus inconnus restent
      non modifiables. Correspondances Adobe des primaires et des options avancées du vignettage à vérifier.
      L’essai d’exposition de la deuxième série reste à faire sur un poste avec accélération
      graphique. Camera Raw ne s’est pas ouvert dans la machine virtuelle QEMU utilisée.
- [x] TIFF Intel. Formes, cadres, masques, styles, objets incorporés et filtres dynamiques vérifiés en série 43.
- [x] TIFF Intel. Textes, plans de travail et quinze réglages vérifiés en série 44.
- [x] Correspondance de couleurs. Réouverture et rendu des tables 3D vérifiés en série 45.
- [x] TIFF Intel. Objets liés aux fichiers externes vérifiés en série 46.
- [x] TIFF Intel : annotations, style de groupe, montage, alias, motifs 16 et 32 bits, masque avec réglages et tout bloc fait d'un
      descripteur, série 241. Essais `testIntelBlocks`, `testLayeredTiff`.
- [x] TIFF Intel : un bloc de structure inconnue (`tySh`, `Alph`, provenance `CAI ` remplie) est écarté avec un avertissement, les
      calques restent, série 241. Essai `testIntelUnknownBlocks`.
- [x] TIFF Intel : un bloc connu mais abîmé est écarté avec un avertissement, les calques restent, série 243. Une longueur de bloc
      fausse ou une pile coupée font encore ouvrir la seule image fusionnée. Essai `testIntelDamagedBlocks`.
- [x] TIFF Intel : à l'enregistrement, un bloc inconnu venu d'un PSD est retiré seul et signalé, série 249 ; l'ordre Macintosh le garde.
      Essais `testIntelUnknownBlocks`, `testIntelDamagedBlocks`. Pas ouvert dans Photoshop.
      PhotoCraft le retire avec un avertissement.
- [x] Fusionner les composants de forme. Intersections de polygones vérifiées en série 39.
- [x] Formes. Édition des contours en dégradé ou en motif vérifiée en série 42.
- [x] Formes. Fusion exacte des courbes : coupées aux intersections, points d'origine gardés, pointes nettes, série 242. À 1 200 px :
      5 à 15 points au lieu de 309 à 1 065. Écart voulu avec PhotoCraft, qui ajuste un contour. Essais `testCutCurves`, `testBakePath`.
- [x] Formes : les 6 cas où le découpage n'était pas sûr passent ; 0 refus sur 216 000 nouveaux tracés au hasard, série 453.
- [x] Cylindre. Orientation et distorsions génériques vérifiées en série 41.
- [x] Lien sans copie lisible. Réédition manuelle depuis l’aperçu et copie partagée vérifiées en série 47.
- [ ] Pour un élément de bibliothèque, le rendu et les blocs originaux restent conservés
      tant que les pixels sont intacts et en place.
- [x] La grille des transformations composées va jusqu'à 64 × 64 carreaux (PhotoCraft #6913), et celles de Photoshop, jusqu'à 50
      par côté,
      se relisent d'un PSD, série 454 (`testPsdWarpOfManyPatches`). Pas relu dans Photoshop.
- [ ] Texte dans une forme : enregistré en PSD comme texte de paragraphe, avec un avertissement (comme PhotoCraft).

## 5. Autres grands blocs de PhotoCraft

- [x] Camera Raw. Ouverture des RAW et lecture des réglages .xmp, choix de l’espace, de la profondeur,
      de la résolution, du dématriçage, de la netteté et de l’ouverture comme objet dynamique.
- [ ] Écarts RAW. LibRaw décode les conteneurs et assure la calibration et le dématriçage AHD.
      Les noyaux Bayer bilinéaire et Malvar–He–Cutler et le gamma ProPhoto viennent de PhotoCraft.
      Les réglages s’appliquent après dématriçage. Repli sur l’aperçu JPEG : série 418. Pas d’ajustement des
      couleurs sur celle-ci. Le profil de sortie par défaut est ProPhoto. Le fichier XMP est lu sans réécriture
      automatique. Le cadre se règle par les quatre bords et un angle de −45 à +45°. Hors du format
      Imagine, l’objet dynamique conserve le rendu sans la source RAW.
- [x] Texte sur un tracé, césure, écritures de droite à gauche et options du Moyen-Orient, série 176. Les mots se
      coupent depuis la série 278 ; avant, comme dans PhotoCraft (#6710), la césure n’était qu’un attribut gardé dans le PSD.
- [x] Texte sur un tracé, série 235 : lignes suivantes sur la moitié opposée d'un tracé fermé (#19136), par la commande
      `type.setPathPlacement` seulement, comme dans PhotoCraft ; repères déplacés aux flèches. Export PDF en pixels, copie SVG à
      plat et Déformer le texte sans effet : PhotoCraft fait de même. Essais `testTextPaths`, `textOnPath`, `textOnPathLayout`,
      `cliTextPathPlacement`.
- [x] Texte sur un tracé : Tab et Maj+Tab d'un repère à l'autre, série 239. Essai `textOnPath`. À vérifier dans PhotoCraft : à la
      révision lisible de `craft-libs`, Tab y masque les panneaux.
- [ ] Texte sur un tracé : aucun PSD enregistré par Photoshop n’a été relu.
- [x] Polices variables. Axes gardés par plage, dans les styles de caractères et dans le fichier Imagine.
      Curseurs dans Caractère et Propriétés, à partir de Qt 6.9. Vérifications en série 169.
- [ ] Polices variables. Les axes ne sont pas écrits dans les PSD (PhotoCraft non plus). Les paquets
      publiés utilisent Qt 6.8.3, donc sans ces curseurs.
- [x] Espaces de travail dédiés à Fluidité et à la Galerie de filtres, série 179. La Galerie d’effets de flou garde sa boîte
      à côté de l’image, comme dans PhotoCraft.
- [x] Import et export des actions Photoshop `.atn`. Vérifications en série 170.
- [ ] Actions `.atn`. 19 étapes sur 1 673 des ensembles de Photoshop restent gardées sans être jouées : chemins de Mac, lot vide,
      « Auto color balance » et « Auto adjust tone », fonctions génératives, motifs absents. Le Cisaillement des actions s'écarte
      de Photoshop jusqu'à 8 pixels sur une courbe extrême. Aucune action n'a été comparée en entier. Une action désignée par son
      rang et le filtre Camera Raw se jouent depuis la série 447 ; pas une cible par identifiant, ni un rang sans ensemble.
- [x] Actions `.atn` : Enregistrer en PDF (« High Quality Print ») et en GIF non entrelacé, vers un chemin de ce système, série 248 (essai
      `copySteps`). Le PDF n'est pas réduit à 300 ppp comme le demande le préréglage.
- [x] Nouveaux calques de remplissage : le masque est visé dès la création, série 177.
- [x] Ligne de commande `imagine-cli` : `convert`, `info`, `run`, `batch`, `droplet`, `commands`, série 207. Essais `cli*`.
- [x] Ligne de commande : réglages nommés de PhotoCraft (`{"radius":2}`), complétions et pages de manuel, série 214.
- [x] Ligne de commande : tous les réglages nommés de PhotoCraft, lus par `batch` dans le mode de chaque document, série 216.
- [x] Masque vectoriel : clics sur la vignette et le lien, remplissage masqué par le tracé actif, série 216.
- [x] Magnétisme à la sélection en cours, série 216.
- [x] Filtre Camera Raw : courbe de transfert du document (ProPhoto, Adobe RVB, linéaire), série 217.
- [x] Tracé de travail non choisi : les outils de tracé le modifient sans le choisir, les commandes le visent quand même, série 219.
      Contrôle : 894 essais d'interface et `core_test` ; 70 essais de tracés et de formes sous AddressSanitizer.
- [x] Tracé de travail : la Plume ne le choisit qu'à la fin du dessin, et annuler la reprise l'abandonne ; sans tracé choisi, les
      commandes visent le tracé de travail même devant une forme, sinon le tracé du calque ; Fusionner les composants avec la
      Plume fond aussi un tracé de travail caché. Série 220, essais `commandsWithoutChosenPath`, `workPathStaysUnchosen` et
      `mergePathComponents`.
- [x] Tracé d'une forme active : montré sans être choisi dans le panneau Tracés ; en mode Tracé, la Plume et les outils de forme
      commencent un tracé de travail, série 223. Essai `activeShapeStaysUnchosen`.
- [x] Fusionner les composants d'un masque vectoriel visé, série 223. Essai `mergeVectorMaskComponents`.
- [x] Tracés : un tracé enregistré choisi le reste devant une forme active ; fusion refusée avec un sous-tracé ouvert,
      série 225. Essais `savedPathStaysChosen` et `mergeRefusesOpenSubpaths`.
- [x] Tracés : le tracé de travail reste choisi quand une forme devient active, série 227. Essai `workPathStaysChosen`.
- [x] Pilotage externe de PhotoCraft : `imagine-cli serve` et `mcp`, `imagine --control`, série 215.
- [ ] Pilotage externe, non porté : réglage des Préférences qui ouvre le port à chaque lancement, tâches de fond, boîtes et
      clavier pilotés, pression du stylet.
- [x] Les 33 autres langues de PhotoCraft, série 206.
- [ ] Langues : 2 400 à 2 840 textes sur 7 200 environ traduits (535 en hindi), le reste en anglais. Un seul des 34 textes à
      pluriel est dans les catalogues (24 langues). Qt n'a pas de
      traduction de ses boîtes dans toutes ces langues.
- [ ] Prise en charge de macOS.

### Modules externes

- [x] Retouche beauté 2.1.0. Quatre préréglages et trois onglets. Les extensions facultatives
      `imaginePresets` et `imagineSection` sont aussi disponibles pour les autres modules WebAssembly.
- [ ] WebAssembly. Le délai est vérifié entre les bandes. WAMR ne peut pas interrompre un appel
      en cours et limite chaque appel à 2³¹ − 1 instructions. L’aperçu affiche le calque seul dans la boîte.
      Les actions restent à prendre en charge pour ces modules (filtres dynamiques : série 250).
- [ ] Filter Factory. `rst` suit FilterFoundry, qui ne reproduit pas Filter Factory (images rst_1 à rst_6 différentes ;
      l'algorithme n'est pas connu) ; les filtres autonomes protégés de FilterFoundry (ressource OBFS chiffrée) ne
      sont pas lus ; les arguments d'une fonction sont évalués de gauche à droite (l'ordre de Filter Factory,
      compilé en C, n'est pas connu ; il ne compte qu'avec put ou rnd dans les arguments) ; `cnv` au bord de la
      sélection répète le bord du rectangle (Photoshop peut donner les pixels autour) ; avec rnd ou put, l'aperçu
      échantillonné ne suit pas la même suite que le résultat (comme FilterFoundry) ; un fichier de réglages n'a
      pas de noms de curseurs (« Contrôle n », « Table n »)
- [ ] **Modules natifs `.8BF`** (plus tard, Windows d'abord ; Linux par un processus Wine) : hôte dans un processus
      séparé, pixels en mémoire partagée (comme PSFilterPdn pour Paint.NET) ; lecture des PIPL, `FilterRecord`,
      fonctions de rappel, suites PICA ; catégorie PIPL = sous-menu du menu Filtre. Compatibilité partielle : les
      gros modules du commerce vérifient souvent qu'ils tournent dans Photoshop. Vérifier la licence des en-têtes
      du SDK Adobe, ou repartir de la documentation. PhotoCraft ne le fait pas.

Les panneaux CEP/UXP dépendent de l’API de script de Photoshop et restent hors de portée.

## 6. Où faire mieux que PhotoCraft

Points relevés dans les retours d'utilisateurs de PhotoCraft (étude du 10 décembre 2026) :

- [ ] Réactivité : curseur et pinceau sans retard, y compris avec de grands pinceaux et de grandes images
- [x] Tablettes : survol, tap au pic de pression, double-clic, bouton du corps, bout gomme, courbe de pression, rotation par le
      plus court chemin (PhotoCraft prend le long), série 225. Essais `tabletPen` et `tabletPreferences`, par évènements simulés.
- [ ] Tablettes : essayer avec un vrai stylet sous X11 et Wayland : approche et éloignement, stylet retourné, bouton du corps
      pendant un trait, taps légers, molette et rotation, souris et stylet en alternance, courbes de pression.
- [x] Aperçu en direct dans tous les filtres : calcul hors du fil de l'interface, partie visible à la résolution affichée, puis
      calque entier au repos, série 221. Sur 24 Mpx, vue entière : flou gaussien 2,8 → 28,7 images par seconde, Accentuation
      1,6 → 24, Réduction du bruit 0,4 → 8,6. Essais `livePreview` et `core_test`.
- [x] Aperçu en direct : Galerie de filtres en vue entière, Dispersion, calques de filtre et filtres dynamiques suivent le
      curseur, calculés dans un fil à part ; version réduite d'Ondulation, Demi-teintes, Pointillisme, Extrusion, Carrelage,
      Fibres, Halo et Éclairage, série 224. Geste essayé en 16 et 32 bits, CMJN et Lab, et fermeture pendant un calcul.
      Essais `livePreviewTargets`, `livePreviewClosing`, `testReducedFilters`.
- [x] Galerie de filtres : Tampon, Bas-relief, Chrome, Patchwork et Emballage plastique calculés trois fois plus vite, mêmes
      pixels (5 à 8 images par seconde sur 12 Mpx, vue entière), série 226. Essai `testGalleryAverages`.
- [x] Aperçu en direct : calque de filtre sous d'autres calques, dans un groupe ou fusionné, et filtre dynamique au milieu d'une
      pile, 0 à 6 → 14 à 16 images par seconde ; OK d'un calque de filtre ne recompose plus la vue dans le fil de l'interface,
      série 226. Essais `testReducedPile`, `livePreviewTargets`, `livePreviewAccept`.
- [x] Calques de filtre sans réglage, annuler et rétablir : la vue se compose dans un autre fil, attente de l'interface
      300 → 25 à 45 ms (12 Mpx). OK d'un filtre dynamique ou ordinaire garde l'aperçu complet, 90 à 410 → 15 ms, série 229.
      Essais `latePicture`, `livePreviewAccept`.
- [x] Aperçu en direct sous Clarté, Grain ou Lumière : version réduite pendant le geste, série 229. Essais `testReducedPile`,
      `livePreviewTargets`.
- [x] Aperçu en direct sous Lumière : première image de 4,2 à 0,6 s sur 24 Mpx, et deux documents composés ensemble ne se
      prennent plus leur calcul (plus de 55 s → 1,1 s), série 232.
- [x] Filtre dynamique sans boîte, visibilité et opacité d'un filtre dynamique : calculés dans un autre fil, attente de
      l'interface de 119 à 606 ms → 8 à 20 ms (12 Mpx), série 232. Un clic ou une touche attend le résultat.
- [x] Peindre sur le masque filtrant : les filtres se calculent une fois hors du fil de l'interface, puis seules les tuiles
      touchées sont mélangées, série 234. 24 Mpx : 740 à 802 ms → 14 à 18 ms au relâchement. Essais `testFilterMaskRender`,
      `lateFilterMask`.
- [x] Masque filtrant : l'image suit le trait du Pinceau, du Crayon, de la Gomme, du Tampon de motif et de la Forme
      d'historique tant que la mise à jour tient en 16 ms, série 239. À 24 Mpx et 1000 px : 0,8 ms en RVB 8 bits, 11 en 16 bits,
      15 à 17 en CMJN. Essais `testFilterMaskRender`, `lateFilterMask`.
- [x] Masque filtrant : l'image suit le trait avec tous les outils qui peignent, et dès la fin du calcul des filtres pour un trait
      commencé avant, série 243. Le Dégradé classique change l'image au relâchement, comme dans PhotoCraft. Essai `lateFilterMask`.
- [x] Grands pinceaux : tampons du Clonage, de la Forme d'historique et des retouches répartis sur les cœurs, et tous les
      pinceaux en 16 et 32 bits, série 222. À 1000 px sur 24 Mpx, 15 à 39 ms par position deviennent 1 à 5. Essai `testSharedDabs`.
- [x] Correcteur : raccord au relâchement sur plusieurs cœurs, 9,4 s → 0,5 s pour un long trait de 1000 px, série 222. Essai
      `testSharedHealing`.
- [x] Styles de calque : cartes des effets gardées pendant le trait tant que la forme du calque ne change pas, série 222. Essai
      `testStyleWhilePainting`.
- [x] Peindre au bord d'un calque à Contour ou à Biseautage : cartes des effets réparties sur les cœurs, 300 ms deviennent 90
      au premier appui, série 223. Essai `testSharedEffectMaps`.
- [x] Contour et Biseautage : seule la zone du trait est refaite, image la plus lente 140 à 194 → 15 à 29 ms (24 Mpx),
      série 226. Essai `testEffectMapsUpdate`. En 32 bits, un biseau doux peut différer d'un arrondi (2,4e-7) du calcul complet.
- [x] Contour de 10 px : première image après l'appui 60 à 80 → 14 ms (24 Mpx, 8 bits), série 229. Essai `testEffectMapsUpdate`.
- [x] Contour de 40 px : premier appui de 88 à 19 ms au bord d'un grand calque (8 bits), série 232.
- [x] Documents 16 bits : relâchement du bouton, 50 à 60 ms deviennent 10 à 23 (bornes du contenu lues tuile par tuile), série 223.
- [x] Documents 16 bits : Flou et Pinceau mélangeur de 1000 px, 5,8 et 5,3 → 2,1 et 1,8 ms par position, mêmes pixels, série 240.
      Essais `testExactDabs`, `testDabTiles`.
- [x] Trait en retard : une image à intervalle régulier, mêmes pixels, série 229. Mélangeur de 1000 px en 16 bits, machine
      chargée : 0,5 à 1,5 s sans image deviennent 0,2 à 0,4. Essai `lateStroke`.
- [x] Forme double sur plusieurs cœurs : à 1000 px, 5,5 ms par position deviennent 1,5, série 223.
- [x] Correcteur au relâchement : 750 ms deviennent 400 à 460 pour un long trait de 1000 px, mêmes pixels, série 223.
- [x] Correcteur : attente au relâchement d'un long trait divisée par 1,7 à 2, mêmes pixels, série 240. 24 Mpx, 3 calques : 104 à
      300 → 55 à 152 ms en 8 bits, 121 à 329 → 71 à 197 ms en 16 bits. Essai `testHealingPasses`.
- [x] Correcteur : au relâchement d'un trait de 1000 px sur 6000 × 4000, la fenêtre attend 19 ms en 8 bits et 24 ms en 32 bits ;
      le reste se calcule à part, mesuré en série 449.
- [x] PSD : contrôle strict de chaque fichier écrit par les essais (`tests/psdstrict.h`, sans code commun avec le lecteur) ;
      blocs de calque alignés à 4 octets et repère des effets, série 225. 518 fichiers relus par ImageMagick, 508 par GIMP (il
      refuse les images fusionnées en ZIP, que la spécification permet).
- [x] PSD abîmés : essai à graine fixe `testPsdAltered` ; contours et tirets démesurés bornés, série 225. Un contour de forme de
      plus de 64 millions de pixels n'est plus gardé hors du document à l'enregistrement ni à la pixellisation.
- [ ] Fichiers PSD relus sans erreur par Photoshop. À y comparer : version des échantillonneurs (ressource 1073) et règle de
      remplissage (2999).
- [ ] Stabilité : pas de régression d'une version à l'autre (tests à chaque fonction ajoutée)
- [x] Export AVIF avec transparence et profil ICC, série 50.
- [x] Lecture et écriture JPEG XL, série 54.
- [x] Lecture et écriture JPEG 2000, série 55.
- [x] DDS avec transparence, choix de l’alpha et contrôle des mipmaps en série 51.

## 7. Écarts avec PhotoCraft

Dernière référence examinée le 27 décembre 2026, PhotoCraft 0.24.6 (`ddaf9d7ebd`).
Les [notes de portage](todo-archive.md) conservent les relevés détaillés, les numéros de tickets et les vérifications.

### Comparaison du 27 décembre 2026

La série 315 reprend les calculs de filtres de `ddaf9d7ebd` à `d91b3ffe44` (983 commits hors fusions).
La série 316 reprend des refus selon le document et des règles de calques et de couches.
Les séries 317 à 321 reprennent des règles de peinture, de sélection, de masques, de presse-papiers et de menus.
Déjà conformes : boîtes d’Ajout de bruit (#27292), de Demi-teintes couleur (#27321), de Lisser (#32008) et de Coordonnées
polaires (#31640), filtres dynamiques d’un calque tout verrouillé (#30610), damier d'une vue pivotée (#34342),
Suppression de point d'ancrage dans un groupe (#33480).
Vérification mémoire (AddressSanitizer) du 28 décembre 2026, série 360 : 1955 essais, aucune erreur.
- [x] Le reste de cet intervalle, ticket par ticket : un dossier de métrage accepte les images `.hdr` (#30032, série 374, essai
      `videoFramesToLayers`). Déjà conformes : Disposition avec des plans de travail (#11263, remplacé par #27087). Sans objet ici : essais
      et commentaires de PhotoCraft, son interface egui, ses commandes sans interface (#32524, #34062).

Les séries 312 et 313 reprennent les changements visibles de `b729d1577c` à `ddaf9d7ebd`.
**Migrer les paramètres prédéfinis** garde l’import depuis un fichier de réglages d’Imagine
(essai `migratePresets`). La référence affiche un avis quand elle ne trouve rien à migrer (#30854).
Les étapes de Flou de forme d’Imagine enregistrent une seule forme, sans ambiguïté entre deux sources.

### Comparaison du 20 décembre 2026

La [comparaison du 18 au 20 décembre](https://github.com/storytold/photocraft/compare/f37fda8355...1406730458)
inclut 957 commits, dont 394 fusions. Les 267 tests ciblés de PhotoCraft ont réussi. Les cas de décalage HDR,
d’aplatissement du contraste et de création d’un groupe écrêté ont été reproduits dans Imagine 0.27.0.

### Autres changements de PhotoCraft à comparer

- [x] **Cibles et historique.** Groupes verrouillés, objets dynamiques masqués et filtre dynamique importé dont le
      rendu est indisponible (#20772, #25398, `172075ac56`). Vérifications en série 169.
- [x] **Fichiers.** Avertissement pour les pointes ABR à soies, érodables et d’aérographe ignorées (#25339), série 170.
      Symétries des PSD, nombre de segments compris (#25447), série 173.
- [x] **Aperçus et styles.** Rendu aux zooms intermédiaires (#24460), déplacement de l’incrustation de motif
      sur l’image (#14966) et motifs mis à l’échelle au rééchantillonnage (`8ccefb9731`), série 170.
- [x] Taille de l’image. Option « Mettre à l’échelle les styles », série 172.

Imagine propose déjà le motif et l’exclusion des calques de réglage dans le Correcteur (#12104, #12105),
ainsi que le choix du mode de Netteté (#12943). PhotoCraft a retiré le nouveau modèle local de sélection
du sujet et de suppression de l’arrière-plan (`30d485d89d`). Ces commandes gardent leur méthode intégrée.

### Filtres, réglages et effets

- [x] Nuages par différence, masques et modules externes : les pixels du calque hors du document comptent, série 172.
- [ ] Correction de l’objectif : PhotoCraft perd les pixels du calque hors du document. Imagine les garde, exprès.
- [ ] Filter Factory reste limité au document. Sur un masque vide, un module externe traite le document dans Imagine
      et ne fait rien dans PhotoCraft.
- [ ] Moyenne : la couleur cachée des pixels transparents ne compte pas (PhotoCraft la compte) ; gardé exprès
- [x] Dégradé Lisse sur les masques en niveaux de gris : tables d’opacité 32 bits (#18672, #18673), série 171.
- [x] Lueurs en dégradé : la Variation ne change plus l’opacité (#14946, #14921), série 172.
- [x] Effets de calque : derniers réglages gardés d’un lancement à l’autre pour les mêmes effets que PhotoCraft, série 172.

### Peinture et retouche

- [x] Formes sèches, humides et effets spéciaux ; outils prédéfinis convertis en formes, série 175.
- [x] Corde du lissage : cachée au départ et réglable dans Préférences › Curseurs, avec sa couleur (#16828, #21276). Imagine la
      montrait toujours. Le retard du pinceau vient du Lissage (10 % au départ) et suit le même calcul que PhotoCraft.
- [x] Pinceau en retard sur le pointeur : un seul curseur, l'anneau de la pointe, déplacé par le système (peint dans la vue
      au-delà de 256 pixels), au lieu d'une croix suivie d'un anneau ; bras autour des très petites pointes (#13602). La fin du
      trait encore en attente dans le lissage et l'arrondi se montre pendant le geste (PhotoCraft, LiveStroke::push). Sur
      6000 × 4000, pointe de 400 pixels et souris à 1000 Hz : retard de peinture de 13 ms au plus au lieu de 214.
- [x] Sous Wayland, Qt gardait chaque image dessinée jusqu'au rafraîchissement suivant et bloquait la souris pendant
  ce temps : une image de retard sur le trait (17 ms mesurées dans une vraie session, contre 8 pour PhotoCraft). Plus
  d'attente à la présentation sous Wayland ; au plus 240 images par seconde pendant un geste (PhotoCraft #4472), la
  cadence de l'écran sinon (`main.cpp`, `FrameCap`). Mesuré au banc avec une souris à 1000 Hz : même écart curseur-trait
  que PhotoCraft à Lissage 10 % et 50 %, presque nul à 0 %. Non couvert par un essai automatique (dépend de Wayland).
- [x] Un groupe de panneaux dont les onglets tiennent sans le bouton « liste des onglets » mais pas avec lui se
  redessinait en boucle au repos (le bouton apparaissait et disparaissait sans fin, processeur occupé) : cinquième
  correctif d'ADS dans `cmake/patch-qtads.cmake`, essai `panelTabsSettle`. Les correctifs 3 à 5 ne sont pas encore
  reportés dans Hydra64 et DollyDbg.
- [x] Après une pause du pointeur, le premier segment du trait ne s'affichait qu'au mouvement suivant (fin provisoire
  non refaite) : corrigé, essai `smoothedStrokeTail`.
- [x] Pinceau mélangeur : fin provisoire du trait lissé montrée pendant le geste, sans user la charge de la forme
      (PhotoCraft, mixer_live.rs) ; elle reste montrée quand le pointeur s’arrête. Essai `mixerStrokeTail`.
- [x] Préférences › Curseurs : page complète de PhotoCraft (Curseurs de peinture, Contour de la pointe, croix dans la
      pointe, seulement la croix ou pas de curseur pendant la peinture, Autres curseurs, couleur de l’aperçu de la forme),
      Verr. maj, limite des petites pointes (#25432). Essais `paintingCursors`, `cursorPreferences`.
- [ ] Préférences › Curseurs : libellés français à vérifier dans Photoshop. Pas portée : la cellule du
      Crayon et du Carré de la Gomme calée sur les pixels (elle ferait perdre le curseur du système). Verr. maj non essayé sur un vrai clavier.
      Règle #25432 déduite des essais de PhotoCraft (craft-libs 344c16f non lu).
- [x] Pinceau de réglage : effets grisés selon le mode et la profondeur de l’image, choix indisponible gardé avec alerte
      (#25443), refus en couleurs indexées. Essai `adjustmentBrushModes`. Texte français des alertes à vérifier.
- [ ] Formes `.abr`. Pointes ramenées à 2 500 pixels de côté et motifs à 1 024. Le format ne garde ni le bord crénelé, ni
      la cadence de l’aérographe, ni les courbes de réponse.

### Sélections, recadrage, tracés et transformations

- [x] Tracés : les points du trait sont reflétés, série 204. Le papillon sur la ligne du tracé n’a pas été vérifié à l’œil.
- [x] Formes composées, série 173.
- [x] Forme d’historique en Couleurs indexées, séries 173 et 177.
- [x] Couleurs indexées. Le PNG-8 garde la table et les entrées, série 185. Enregistrer pour le web recalcule la palette,
      comme PhotoCraft.
- [x] Sélecteurs de formes et de pinceaux élargis par le bord droit (#26408), série 173.

### Calques, documents et panneaux

- [x] Fenêtre flottante à plusieurs documents, agrandie de sa rangée d'onglets (#20664), série 207.
- [x] Plein écran avec tous les documents flottants : les fenêtres se cachent et l'actif remplit la zone (#16846), série 212.
- [ ] Écrire les triangles et polygones dynamiques dans les PSD. PhotoCraft ne leur connaît pas d’origine `vogk`.
- [x] Correspondance de police. Case Favorites seulement, propre à Imagine. Vérifications en série 169.
- [x] Couleurs au-delà du blanc en 32 bits. Remplacement de couleur et Gomme d’arrière-plan refusent le RVB 32 bits ; la
      Dynamique de la couleur et les dégradés s’arrêtent au blanc. PhotoCraft fait de même.
- [x] Calque de dégradé de bruit d’un PSD : pixels rendus par Photoshop, tant que le remplissage ne change pas (série 204). Sans ces
      pixels, ou pour une forme : du noir au blanc, avec un message. Le bloc du fichier est gardé.
- [x] Raccourcis clavier. Menus de 19 panneaux, série 174.
- [x] Tout verrouiller, règles de PhotoCraft, série 235 : seuls les dix effets sont refusés, par le verrou du calque lui-même ;
      un texte verrouillé cliqué devient actif, avec une alerte ; un texte neuf est validé avant d'être verrouillé. Essai
      `lockAllStylesAndTyping`.
- [x] Changements de PhotoCraft de `f1707fe6d3` à `ebc0248071`, calques et documents, série 237 :
      - dossier « Document Fonts » à côté du fichier ouvert (#5464), essai `documentFontsFolder` ;
      - Déformation : les flèches déplacent tout en gardant le style (#27831) ; Afficher/masquer les repères et leurs options
        (#28970, #12501), essais `testWarpCylinder`, `warpTransform` ;
      - transformations et déformations refusées sur un calque de pixels masqué (#28115), essai `hiddenLayerTransform` ;
      - copie de calques vers un autre document : centrage et masques déliés (#27139, #27089, #9684), « Coller en place » dans
        l'historique (#29685), essais `testCopyOffset`, `duplicateLayerDialog` ;
      - objets dynamiques : cadre gardé quand le contenu change de taille (#11529, #27064), Exporter le contenu pour un seul
        objet incorporé (#27007), essais `testSmartObjects`, `smartObjects` ;
      - Recadrage : calque actif seul rempli (#28485) ; couches : composite ciblée après un changement de mode (#29067) ; barre
        des tâches : sélection avant forme (#29026).
- [x] Déformation : « Réinitialiser l'outil » remet les options des repères ; changer de forme garde le déplacement des flèches,
      série 239. Essais `warpTransform`, `photocraftTools`.
- [x] Dupliquer la couche vers ce document, un document ouvert de même taille ou un nouveau, inversée ou non (#29523), série 239.
      Essai `duplicateChannelTo`.
- [x] Dupliquer la couche : couches de couleur, gris et masque temporaire ; toute copie s'enregistre dans les actions, série 243.
      Essai `duplicateChannelSteps`.
- [ ] Dupliquer la couche : une copie vers un autre document, inversée ou du masque temporaire s'enregistre par une étape propre à
      Imagine, que Photoshop ne lit pas dans un `.atn`.
- [x] Changements de PhotoCraft de `f1707fe6d3` à `ebc0248071`, outils et affichage, série 238 :
      - Contracter en octogone, bords adoucis gardés (#26969) ; aires qui se touchent par un coin : tracés séparés (#29322) ;
      - Forme d'historique artistique : départ près du blanc (#28459) ; Plume calligraphique en deux couleurs (#28809) ;
      - Antipoussière : pistes des curseurs ; en ligne de commande, valeurs hors plage ramenées au bord, Extrusion aussi
        (#29536, #29584, #29820) ;
      - Contour du tracé au Crayon à plein flux (#27179) ; Imagine garde des pixels francs aussi sur les tracés courbes ;
      - Fond du tracé, Options de tranche, menu du tracé d'une forme (#29250, #29408, #27724) ;
      - Ctrl+Tab dans l'ordre d'ouverture (#27775), tiret des cibles de Magnétisme (#23447), format des pixels personnalisé
        (#27905), Supprimer l'espace de travail (#28125) ;
      - Main et Zoom momentanés avec plusieurs documents, Ctrl et Alt avec la Main (#27038, #28534).
- [x] Changements de PhotoCraft de `794d96ce26` à `8514f6e448`, série 247 :
      - Dupliquer le calque vers un plan de travail du même document (#27140), place comptée depuis le plan d'origine (#28104),
        essais `duplicateLayerArtboards`, `testCopyOffset` ; Convertir en objet lié : ce calque seul (#26917) ;
      - filtres Visible et Verrouillé selon les groupes (#27784, #27807) ; raison des réglages grisés (#26481) ;
      - styles de caractères : la liste change sans étape d'historique, Redéfinir en deux étapes (#27592, #27593) ;
      - Correction sélective et Cristallisation refusées sur un calque vide (#26545, #27719) ; écrêtages au millième (#26556) ;
        Antipoussière : médiane d'un carré (#29525) ; Contour du tracé refusé sur un calque masqué ou plusieurs calques
        (#29335) ; Contracter garde le choix des limites dans un `.atn` (#26973) ;
      - flèche noire dans la transformation (#28312), intervalles égaux d'une rangée (#28968, #28969), cadre de recadrage
        caché après Échap ou Entrée (#27080), barre des tâches de toutes les formes (#29033), touche du masque (#29107),
        X et Y en lecture seule avec des plans de travail (#30118) ;
      - 3 vignettes gardent les cadres (#28394), Tout regrouper garde l'onglet de devant (#27781) ; Unités et règles :
        colonnes dans leur unité et Taille Point/Pica (#26003, #26005), essai `columnSizeUnits`.
      Écarts gardés : une copie vers un plan de travail s'écrit dans un `.atn` par une étape propre à Imagine, avec un
      avertissement, là où PhotoCraft refuse ; un style créé pendant une saisie reste après son annulation ; Contour du tracé refusé
      aussi au Pinceau sur un calque masqué par son groupe ; résolutions des Préférences à partir de 1.
- [x] Flèche noire de la transformation, page Unités et règles, cadre de recadrage caché (série 247) : vus sur un écran X11, série
      455.
- [x] Repères commentés centrés sur le bord avec OpenGL (#25436) : vus sur un écran X11, série 455.
- [x] Rangées d'onglets et gouttières plus claires, comme PhotoCraft (`craft-libs` #11020), série 239.
- [x] Retour haptique de certaines souris (#25897) : écarté, Qt n'a pas d'équivalent.
- [ ] La recherche des Préférences est en haut à droite. Qt ne permet pas de la placer dans la barre de titre.

- [x] Changements de PhotoCraft de `e6f1498314` à `f304dd26bf`, séries 183 et 184.
- [x] Pinceau mélangeur : cinq commandes attribuables à une touche et enregistrées dans les actions (#13056), série 185.

Les relevés antérieurs au 20 décembre ont classé environ 1 900 commits de PhotoCraft par domaine. Certains
ont été écartés sur leur seul titre (moteur interne, modes de couleur, formats ou fonctions absents d’Imagine).
Il peut rester des changements de comportement à examiner.

## 8. En dernier, après la photographie

- [x] Calques vidéo et édition du métrage (images, GIF et WebP animés, TIFF de plusieurs pages, dossiers), série 209.
- [ ] Source de duplication pour la vidéo, avec Décalage d’image et Verrouiller l’image : absente de PhotoCraft.
- [x] Panneau Montage : lecture, tête de lecture et pistes en lecture seule, série 209.
- [ ] Animation image par image, transitions, son et images clés : absents de PhotoCraft.
- [x] Rendu vidéo en suite PNG, série 209.
- [ ] Lecture de fichiers vidéo (mp4, mov…) : absente de PhotoCraft.
