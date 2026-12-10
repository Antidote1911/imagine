# Imagine — feuille de route

Imagine est un éditeur d'images à calques en C++ 20 et Qt 6 (panneaux : Qt Advanced Docking System).
Ce fichier aligne **toutes les fonctions de PhotoCraft 0.24.5** (lui-même calqué sur Photoshop) pour suivre
l'avancement. On commence par la base (section 0), puis on remonte la liste.

**Priorité du projet : ressembler à Photoshop.** L'organisation des panneaux, des options et des outils doit
être identique à celle de Photoshop (ordre, groupes, noms, raccourcis, disposition). Le détail est dans
`CLAUDE.md`.

- `[x]` fait dans Imagine, `[ ]` à faire.
- Inventaire tiré du dépôt `storytold/photocraft` : catalogue des menus (670 commandes), liste des outils
  (71), tables de formats, `docs/gaps.md`.
- Avancement : menus 31/670, outils 5/71.

## 0. La base

### Fait (version 0.1)

- [x] Projet CMake, cœur `imagine_core` sans Qt, interface `imagine_ui`, tests `core_test` et `ui_test`
- [x] Pixels RGBA 8 bits prémultipliés en tuiles de 256 px partagées (copie à l'écriture)
- [x] Image fusionnée gardée en cache, recalculée seulement dans la zone modifiée
- [x] Calques : ajout, suppression, duplication, ordre, renommage, visibilité, opacité
- [x] Fusion avec le calque inférieur, aplatir l'image
- [x] 13 modes de fusion : normal, produit, superposition, incrustation, obscurcir, éclaircir, densité couleur − et +,
      lumière crue, lumière tamisée, différence, exclusion, addition
- [x] Pinceau rond et gomme : taille, dureté, opacité plafonnée par trait, flux, espacement
- [x] Tablette graphique : pression sur la taille, gomme du stylet reconnue (pression sur le flux : dans le
      cœur, sans bouton dans l'interface)
- [x] Pipette (aussi Alt avec le pinceau), main (aussi barre d'espace et bouton du milieu)
- [x] Zoom centré sur le curseur (Alt + molette), taille écran, 100 %, 200 %
- [x] Historique de 100 états (tuiles partagées), panneau Historique cliquable
- [x] Ouvrir les formats lus par Qt (PNG, JPEG, WebP, TIFF, BMP, GIF…), orientation EXIF, glisser-déposer
- [x] Enregistrer en PNG, JPEG, WebP, TIFF, BMP (image aplatie)
- [x] Documents en onglets, panneaux ancrables et détachables, disposition mémorisée
- [x] Deux correctifs d'ADS dans `cmake/patch-qtads.cmake` : fenêtres flottantes sans parent, panneau replié
      sur un bord sans plantage (trouvé par ASan)

### Disposition de Photoshop

Fait :

- [x] Barre d'options de l'outil en haut, sous les menus ; réglages du pinceau et de la gomme dans l'ordre de
      Photoshop (les réglages pas encore faits sont présents et grisés)
- [x] Barre d'outils à icônes : les 71 outils, dans l'ordre et les groupes de Photoshop, menu du groupe par
      appui long ou clic droit, raccourcis (lettre, Maj + lettre pour l'outil suivant du groupe)
- [x] Couleurs de premier plan et d'arrière-plan en bas de la barre d'outils (X permute, D rétablit)
- [x] Espace de travail « Les indispensables » : Couleur, Nuancier, Dégradés, Motifs ; Propriétés, Réglages ;
      Calques, Couches, Tracés ; Historique replié sur le bord droit
- [x] Panneau Couleur (cube de teinte) et panneau Nuancier
- [x] Panneau Calques : filtre, mode de fusion et opacité, verrous et fond, œil à gauche, vignettes, boutons du
      bas dans l'ordre de Photoshop, glisser pour changer l'ordre
- [x] Les neuf menus de Photoshop complets, en français, commandes non faites grisées
- [x] Molette : défilement ; Ctrl + molette : défilement horizontal ; Alt + molette : zoom
- [x] Outil Zoom (clic, Alt + clic), outil Pipette avec son curseur
- [x] Titre d'onglet « nom @ zoom (calque, RVB/8) * », barre d'état avec le zoom à gauche

Écarts qui restent :

- [ ] Sélecteur de couleurs de Photoshop (aujourd'hui celui de Qt)
- [ ] Icônes : jeu Lucide en attendant des icônes dessinées sur celles de Photoshop ; plusieurs outils d'un
      même groupe partagent une icône
- [ ] Barre d'outils sur deux colonnes quand la fenêtre est trop basse (aujourd'hui les derniers outils
      passent dans un menu de débordement)
- [ ] Panneaux Dégradés, Motifs, Réglages, Couches, Tracés : présents mais vides
- [ ] Panneau Propriétés : n'affiche que la taille du document
- [ ] Panneaux Bibliothèques, Informations, Navigation, Histogramme, Scripts, Formes, Paramètres de forme
- [ ] Menus des panneaux (bouton en haut à droite de chaque panneau)
- [ ] Nouveau calque : boîte de dialogue de Photoshop (nom, couleur, mode, opacité)
- [ ] Nouveau document : boîte de dialogue de Photoshop (préréglages, résolution, mode, contenu de l'arrière-plan)
- [ ] Calque « Arrière-plan » verrouillé comme dans Photoshop
- [ ] Pression du stylet sur l'opacité (bouton présent dans la barre d'options, grisé)
- [ ] Raccourcis des commandes grisées montrés dans les menus mais inactifs tant que la commande n'est pas faite
- [ ] Thème sombre absent des tests d'interface (les captures de `ui_test` sont en clair)
- [ ] Champ de zoom modifiable dans la barre d'état, menu des informations du document
- [ ] Documents détachables et côte à côte (menu Fenêtre › Réorganiser)
- [ ] Trait blanc d'un pixel entre les panneaux et le bord où l'Historique est replié
- [ ] Libellés des menus à relire avec la version française de Photoshop

### Reste à faire pour finir la base, dans l'ordre

- [ ] Format natif à calques `.imagine` (aujourd'hui un document à plusieurs calques ne s'enregistre qu'aplati)
- [ ] Calques avec position et limites propres (plus grands ou plus petits que le document), outil Déplacement
- [ ] Sélections : rectangle, ellipse, lasso ; tout sélectionner, désélectionner, intervertir ; contour animé
- [ ] Les outils de peinture respectent la sélection
- [ ] Copier, couper, coller, coller sur un nouveau calque ; presse-papiers du système
- [ ] Remplir, pot de peinture, dégradé
- [ ] Recadrage ; taille de l'image ; taille de la zone de travail ; rotation et symétrie de l'image
- [ ] Transformation manuelle (échelle, rotation) d'un calque
- [ ] Masques de calque
- [ ] Groupes de calques, verrouillages, sélection de plusieurs calques
- [ ] Fichiers récents, préférences, raccourcis modifiables
- [ ] Fusion des calques sur plusieurs cœurs
- [ ] Versions réduites de l'image (mipmaps) pour un zoom arrière net et rapide sur les grandes images
- [ ] Empaquetage : fichier `.desktop`, icône, PKGBUILD

## 1. Moteur

- [ ] Profondeurs 16 bits et 32 bits flottant par couche (aujourd'hui 8 bits seulement)
- [ ] Modes : niveaux de gris, CMJN, Lab, couleurs indexées, bitmap, bichromie, multicouche
- [ ] Gestion des couleurs ICC : profil du document, de l'écran, conversion, épreuvage à l'écran
- [ ] Les 14 autres modes de fusion de Photoshop : fondu, densité linéaire − et +, couleur plus foncée, couleur
      plus claire, lumière vive, lumière linéaire, lumière ponctuelle, mélange maximal, soustraction, division,
      teinte, saturation, couleur, luminosité ; transfert et masquage pour les groupes
- [ ] Opacité de fond distincte de l'opacité, options de fusion avancées (masquage, fusion conditionnelle)
- [ ] Masques de fusion, masques vectoriels, masques d'écrêtage, densité et contour progressif des masques
- [ ] Calques de réglage et de remplissage (liste : menu Calque › New Adjustment Layer et New Fill Layer)
- [ ] Styles de calque : ombre portée, ombre interne, lueurs externe et interne, biseau et estampage, satin,
      incrustations couleur, dégradé et motif, contour
- [ ] Objets dynamiques (incorporés, liés) et filtres dynamiques
- [ ] Couches : couches alpha, couches de ton direct ; panneau Couches
- [ ] Tracés et calques de forme vectoriels
- [ ] Plans de travail, compositions de calques, tranches, annotations, repères, grille
- [ ] Montage (animation par images et vidéo)
- [ ] Affichage par la carte graphique, sortie HDR
- [ ] Très grands documents (PSB, plus de 30 000 px) sans tout charger en mémoire

## 2. Outils (71)

**Déplacement et sélection**

- [ ] Déplacement (Move) — `V`
- [ ] Plan de travail (Artboard) — `V`
- [ ] Rectangle de sélection (RectMarquee) — `M`
- [ ] Ellipse de sélection (EllipseMarquee) — `M`
- [ ] Rangée unique (SingleRowMarquee)
- [ ] Colonne unique (SingleColumnMarquee)
- [ ] Lasso (Lasso) — `L`
- [ ] Lasso polygonal (PolygonLasso) — `L`
- [ ] Lasso magnétique (MagneticLasso) — `L`
- [ ] Sélection d'objet (ObjectSelection) — `W`
- [ ] Sélection rapide (QuickSelection) — `W`
- [ ] Baguette magique (MagicWand) — `W`
- [ ] Pinceau de sélection (SelectionBrush)

**Recadrage et tranches**

- [ ] Recadrage (Crop) — `C`
- [ ] Correction de perspective par recadrage (PerspectiveCrop) — `C`
- [ ] Tranche (Slice) — `C`
- [ ] Sélection de tranche (SliceSelect) — `C`
- [ ] Image (cadre) (Frame) — `K`

**Mesure**

- [x] Pipette (Eyedropper) — `I`
- [ ] Échantillonnage de couleur (ColorSampler) — `I`
- [ ] Règle (Ruler) — `I`
- [ ] Annotation (Note) — `I`
- [ ] Comptage (Count) — `I`

**Retouche**

- [ ] Correcteur localisé (SpotHealing) — `J`
- [ ] Supprimer (Remove) — `J`
- [ ] Correcteur (Healing) — `J`
- [ ] Pièce (Patch) — `J`
- [ ] Déplacement basé sur le contenu (ContentAwareMove) — `J`
- [ ] Œil rouge (RedEye) — `J`
- [ ] Tampon de duplication (CloneStamp) — `S`
- [ ] Tampon de motif (PatternStamp) — `S`
- [ ] Goutte d'eau (Blur)
- [ ] Netteté (Sharpen)
- [ ] Doigt (Smudge)
- [ ] Densité − (Dodge) — `O`
- [ ] Densité + (Burn) — `O`
- [ ] Éponge (Sponge) — `O`
- [ ] Pinceau de réglage (AdjustmentBrush)

**Peinture**

- [x] Pinceau (Brush) — `B`
- [ ] Crayon (Pencil) — `B`
- [ ] Remplacement de couleur (ColorReplacement) — `B`
- [ ] Pinceau mélangeur (MixerBrush) — `B`
- [ ] Forme d'historique (HistoryBrush) — `Y`
- [ ] Forme d'historique artistique (ArtHistoryBrush) — `Y`
- [x] Gomme (Eraser) — `E`
- [ ] Gomme d'arrière-plan (BackgroundEraser) — `E`
- [ ] Gomme magique (MagicEraser) — `E`
- [ ] Dégradé (Gradient) — `G`
- [ ] Pot de peinture (PaintBucket) — `G`

**Texte et vectoriel**

- [ ] Texte horizontal (Type) — `T`
- [ ] Texte vertical (VerticalType) — `T`
- [ ] Masque de texte horizontal (HorizontalTypeMask) — `T`
- [ ] Masque de texte vertical (VerticalTypeMask) — `T`
- [ ] Plume (Pen) — `P`
- [ ] Plume libre (FreeformPen) — `P`
- [ ] Plume de courbure (CurvaturePen) — `P`
- [ ] Ajout de point d'ancrage (AddAnchorPoint)
- [ ] Suppression de point d'ancrage (DeleteAnchorPoint)
- [ ] Conversion de point (ConvertPoint)
- [ ] Sélection de tracé (PathSelection) — `A`
- [ ] Sélection directe (DirectSelection) — `A`
- [ ] Rectangle (Rectangle) — `U`
- [ ] Ellipse (EllipseShape) — `U`
- [ ] Triangle (Triangle) — `U`
- [ ] Polygone (Polygon) — `U`
- [ ] Étoile (Star) — `U`
- [ ] Trait (Line) — `U`
- [ ] Forme personnalisée (CustomShape) — `U`

**Navigation**

- [x] Main (Hand) — `H`
- [ ] Rotation de l'affichage (RotateView) — `R`
- [x] Zoom (Zoom) — `Z`

Reste aussi, pour chaque outil : sa barre d'options, son menu contextuel, ses touches de modification.
Pour le pinceau : formes prédéfinies, forme importée d'une image (`.abr`), dynamique de forme, diffusion,
texture, forme double, dynamique de couleur, transfert, pose du pinceau, lissage, symétrie.

## 3. Menus (670 commandes)

Toutes les commandes sont dans les menus d'Imagine, dans l'ordre de Photoshop ; celles qui ne sont pas
faites sont grisées. Les libellés viennent de `tools/menus_fr.tsv` (vocabulaire de la version française
de Photoshop, à relire avec un vrai Photoshop français sous les yeux).

### Menu Fichier — 55 commandes

- [x] Nouveau… — `Ctrl+N`
- [x] Ouvrir… — `Ctrl+O`
- [ ] Ouvrir sous… — `Ctrl+Alt+Shift+O`
- [ ] Ouvrir en tant qu'objet dynamique…
- [ ] Ouvrir les parties EXR…
- [x] Fermer — `Ctrl+W`
- [x] Tout fermer — `Ctrl+Alt+W`
- [ ] Fermer les autres — `Ctrl+Alt+P`
- [x] Enregistrer — `Ctrl+S`
- [x] Enregistrer sous… — `Ctrl+Shift+S`
- [ ] Enregistrer une copie… — `Ctrl+Alt+S`
- [ ] Version précédente — `F12`
- [ ] Partager
- [ ] Importer et incorporer…
- [ ] Importer et lier…
- [ ] Assemblage…
- [ ] Informations… — `Ctrl+Alt+Shift+I`
- [ ] Imprimer… — `Ctrl+P`
- [ ] Imprimer une copie — `Ctrl+Alt+Shift+P`
- [x] Quitter — `Ctrl+Q`

**Exportation**

- [ ] Exportation rapide au format PNG
- [ ] Exporter sous… — `Ctrl+Alt+Shift+W`
- [ ] Préférences d'exportation…
- [ ] Enregistrer pour le web (hérité)… — `Ctrl+Alt+Shift+S`
- [ ] Plans de travail vers fichiers…
- [ ] Plans de travail vers PDF…
- [ ] Calques vers fichiers…
- [ ] Compositions de calques vers fichiers…
- [ ] Tables de correspondance des couleurs…
- [ ] Ensembles de données sous forme de fichiers…
- [ ] Tracés vers Illustrator…
- [ ] Rendu vidéo…

**Générer**

- [ ] Fichiers d'image

**Automatisation**

- [ ] Traitement par lots…
- [ ] Créer un droplet…
- [ ] Rogner et redresser les photos
- [ ] Planche contact II…
- [ ] Changement de mode conditionnel…
- [ ] Adapter l'image…
- [ ] Correction de l'objectif…
- [ ] Fusion HDR Pro…
- [ ] Photomerge…

**Scripts**

- [ ] Processeur d'images…
- [ ] Supprimer tous les calques vides
- [ ] Aplatir tous les effets de calque
- [ ] Aplatir tous les masques
- [ ] Gestionnaire d'événements de script…
- [ ] Chargement des fichiers dans une pile…
- [ ] Chargement de plusieurs fichiers DICOM…
- [ ] Statistiques…
- [ ] Parcourir…

**Importation**

- [ ] Ensembles de données variables…
- [ ] Images vidéo dans des calques…
- [ ] Annotations…
- [ ] Support WIA…

### Menu Edition — 74 commandes

- [x] Annuler — `Ctrl+Z`
- [x] Rétablir — `Ctrl+Shift+Z`
- [ ] Basculer vers le dernier état — `Ctrl+Alt+Z`
- [ ] Atténuer… — `Ctrl+Shift+F`
- [ ] Couper
- [ ] Copier
- [ ] Copier avec fusion — `Ctrl+Shift+C`
- [ ] Coller
- [ ] Effacer
- [ ] Rechercher… — `Ctrl+F`
- [ ] Orthographe…
- [ ] Rechercher et remplacer du texte…
- [ ] Remplir… — `Shift+F5`
- [ ] Contour…
- [ ] Remplissage d'après le contenu…
- [ ] Echelle basée sur le contenu — `Ctrl+Alt+Shift+C`
- [ ] Déformation de la marionnette
- [ ] Déformation de perspective
- [ ] Transformation manuelle — `Ctrl+T`
- [ ] Alignement automatique des calques…
- [ ] Fusion automatique des calques…
- [ ] Définir une forme prédéfinie…
- [ ] Utiliser comme motif…
- [ ] Créer une forme personnalisée…
- [ ] Couleurs… — `Ctrl+Shift+K`
- [ ] Attribuer un profil…
- [ ] Convertir en profil…
- [ ] Raccourcis clavier… — `Ctrl+Alt+Shift+K`
- [ ] Menus… — `Ctrl+Alt+Shift+M`
- [ ] Barre d'outils…

**Collage spécial**

- [ ] Coller en place — `Ctrl+Shift+V`
- [ ] Coller dedans — `Ctrl+Alt+Shift+V`
- [ ] Coller dehors

**Transformation**

- [ ] Répéter — `Ctrl+Shift+T`
- [ ] Homothétie
- [ ] Rotation
- [ ] Inclinaison
- [ ] Torsion
- [ ] Perspective
- [ ] Déformation
- [ ] Fractionner la déformation horizontalement
- [ ] Fractionner la déformation verticalement
- [ ] Fractionner la déformation transversalement
- [ ] Supprimer le fractionnement de déformation
- [ ] Rotation 180°
- [ ] Rotation 90° horaire
- [ ] Rotation 90° antihoraire
- [ ] Symétrie axe horizontal
- [ ] Symétrie axe vertical

**Purger**

- [ ] Annuler
- [ ] Presse-papiers
- [ ] Historiques
- [ ] Cache vidéo
- [ ] Tout

**Paramètres prédéfinis**

- [ ] Gestionnaire des paramètres prédéfinis…
- [ ] Migrer les paramètres prédéfinis

**Préférences**

- [ ] Général… — `Ctrl+K`
- [ ] Intégrations IA…
- [ ] Interface…
- [ ] Espace de travail…
- [ ] Outils…
- [ ] Journal de l'historique…
- [ ] Gestion des fichiers…
- [ ] Exportation…
- [ ] Performances…
- [ ] Disques de travail…
- [ ] Curseurs…
- [ ] Transparence et couleurs non imprimables…
- [ ] Unités et règles…
- [ ] Repères, grille et tranches…
- [ ] Modules externes…
- [ ] Texte…
- [ ] Commandes améliorées…
- [ ] Paramètres RAW par défaut…

### Menu Image — 60 commandes


**Mode**

- [ ] Bitmap
- [ ] Niveaux de gris
- [ ] Bichromie
- [ ] Couleurs indexées
- [ ] Couleurs RVB
- [ ] Couleurs CMJN
- [ ] Couleurs Lab
- [ ] Multicouche
- [ ] 8 bits/couche
- [ ] 16 bits/couche
- [ ] 32 bits/couche
- [ ] Table des couleurs…

**Réglages**

- [ ] Luminosité/Contraste…
- [ ] Niveaux… — `Ctrl+L`
- [ ] Courbes… — `Ctrl+M`
- [ ] Exposition…
- [ ] Vibrance…
- [ ] Teinte/Saturation… — `Ctrl+U`
- [ ] Balance des couleurs… — `Ctrl+B`
- [ ] Noir et blanc… — `Ctrl+Alt+Shift+B`
- [ ] Filtre photo…
- [ ] Mélangeur de couches…
- [ ] Correspondance de couleurs…
- [ ] Négatif — `Ctrl+I`
- [ ] Isohélie…
- [ ] Seuil…
- [ ] Courbe de transfert de dégradé…
- [ ] Correction sélective…
- [ ] Tons foncés/Tons clairs…
- [ ] Virage HDR…
- [ ] Désaturation — `Ctrl+Shift+U`
- [ ] Correspondance de la couleur…
- [ ] Remplacement de couleur…
- [ ] Egaliser
- [ ] Ton automatique — `Ctrl+Shift+L`
- [ ] Contraste automatique — `Ctrl+Alt+Shift+L`
- [ ] Couleur automatique — `Ctrl+Shift+B`
- [ ] Taille de l'image… — `Ctrl+Alt+I`
- [ ] Taille de la zone de travail… — `Ctrl+Alt+C`
- [ ] Recadrer
- [ ] Rogner…
- [ ] Tout faire apparaître
- [ ] Dupliquer…
- [ ] Appliquer une image…
- [ ] Opérations…
- [ ] Appliquer l'ensemble de données…
- [ ] Recouvrement…

**Rotation de l'image**

- [ ] 180°
- [ ] 90° horaire
- [ ] 90° antihoraire
- [ ] Paramétrée…
- [ ] Symétrie horizontale de la zone de travail
- [ ] Symétrie verticale de la zone de travail

**Variables**

- [ ] Définir…
- [ ] Ensembles de données…

**Analyse › Sélectionner des points de données**

- [ ] Personnalisé…

**Analyse**

- [ ] Enregistrer les mesures
- [ ] Outil Règle
- [ ] Outil Comptage
- [ ] Placer le marqueur d'échelle…

### Menu Calque — 165 commandes


**Nouveau**

- [x] Calque… — `Ctrl+Shift+N`
- [ ] Calque d'après l'arrière-plan…
- [ ] Arrière-plan d'après un calque
- [ ] Groupe…
- [ ] Groupe d'après des calques…
- [ ] Plan de travail…
- [ ] Plan de travail d'après un groupe
- [ ] Plan de travail d'après des calques…
- [ ] Cadre d'après des calques…
- [ ] Convertir en cadre
- [x] Calque par Copier — `Ctrl+J`
- [ ] Calque par Couper — `Ctrl+Shift+J`
- [ ] Copier CSS
- [x] Dupliquer le calque…
- [ ] Exportation rapide au format PNG — `Ctrl+Shift+'`
- [ ] Exporter sous… — `Ctrl+Alt+Shift+'`
- [ ] Renommer le calque…
- [ ] Options de contenu de calque…
- [ ] Masquer tous les objets
- [ ] Créer un masque d'écrêtage — `Ctrl+Alt+G`
- [ ] Nouvelle tranche d'après un calque
- [ ] Associer les calques
- [ ] Dissocier les calques
- [ ] Masquer les calques
- [ ] Verrouiller les calques… — `Ctrl+/`
- [ ] Lier les calques
- [ ] Sélectionner les calques liés
- [x] Fusionner les calques — `Ctrl+E`
- [ ] Fusionner les calques visibles — `Ctrl+Shift+E`
- [x] Aplatir l'image

**Supprimer**

- [x] Calque
- [ ] Calques masqués

**Style de calque**

- [ ] Options de fusion…
- [ ] Biseautage et estampage…
- [ ] Contour…
- [ ] Ombre interne…
- [ ] Lueur interne…
- [ ] Satin…
- [ ] Incrustation couleur…
- [ ] Incrustation en dégradé…
- [ ] Incrustation de motif…
- [ ] Lueur externe…
- [ ] Ombre portée…
- [ ] Copier le style de calque
- [ ] Coller le style de calque
- [ ] Effacer le style de calque
- [ ] Eclairage global…
- [ ] Créer un calque
- [ ] Masquer tous les effets
- [ ] Mise à l'échelle des effets…

**Filtre dynamique**

- [ ] Désactiver les filtres dynamiques
- [ ] Supprimer le masque filtrant
- [ ] Désactiver le masque filtrant
- [ ] Options de fusion…
- [ ] Effacer les filtres dynamiques

**Nouveau calque de remplissage**

- [ ] Couleur unie…
- [ ] Dégradé…
- [ ] Motif…

**Nouveau calque de réglage**

- [ ] Luminosité/Contraste…
- [ ] Niveaux…
- [ ] Courbes…
- [ ] Exposition…
- [ ] Vibrance…
- [ ] Teinte/Saturation…
- [ ] Balance des couleurs…
- [ ] Noir et blanc…
- [ ] Filtre photo…
- [ ] Mélangeur de couches…
- [ ] Correspondance de couleurs…
- [ ] Négatif…
- [ ] Isohélie…
- [ ] Seuil…
- [ ] Courbe de transfert de dégradé…
- [ ] Correction sélective…

**Masque de fusion**

- [ ] Tout faire apparaître
- [ ] Tout masquer
- [ ] Faire apparaître la sélection
- [ ] Masquer la sélection
- [ ] D'après la transparence
- [ ] Supprimer
- [ ] Appliquer
- [ ] Activer le masque de fusion
- [ ] Lier le masque de fusion

**Masque vectoriel**

- [ ] Tout faire apparaître
- [ ] Tout masquer
- [ ] Tracé sélectionné
- [ ] Supprimer
- [ ] Activer le masque vectoriel
- [ ] Lier le masque vectoriel

**Objets dynamiques**

- [ ] Convertir en objet dynamique
- [ ] Nouvel objet dynamique par Copier
- [ ] Faire apparaître dans le Finder
- [ ] Mettre à jour le contenu modifié
- [ ] Mettre à jour tout le contenu modifié
- [ ] Modifier le contenu
- [ ] Réinitialiser la transformation
- [ ] Rééditer le lien au fichier…
- [ ] Remplacer le contenu…
- [ ] Exporter le contenu…
- [ ] Incorporer l'objet lié
- [ ] Incorporer tous les objets liés
- [ ] Convertir en objet lié…
- [ ] Convertir en calques
- [ ] Pixellisation

**Objets dynamiques › Mode d'empilement**

- [ ] Sans
- [ ] Entropie
- [ ] Aplatissement
- [ ] Maximum
- [ ] Moyenne
- [ ] Médiane
- [ ] Minimum
- [ ] Etendue
- [ ] Asymétrie
- [ ] Ecart type
- [ ] Somme
- [ ] Variance

**Calques vidéo**

- [ ] Nouveau calque vidéo vide
- [ ] Nouveau calque vidéo d'après un fichier…
- [ ] Insérer une image vide
- [ ] Dupliquer l'image
- [ ] Supprimer l'image
- [ ] Remplacer le métrage…
- [ ] Interpréter le métrage…
- [ ] Afficher la vidéo modifiée
- [ ] Restaurer l'image
- [ ] Restaurer toutes les images
- [ ] Recharger l'image
- [ ] Pixellisation

**Pixellisation**

- [ ] Texte
- [ ] Forme
- [ ] Fond
- [ ] Masque vectoriel
- [ ] Objet dynamique
- [ ] Vidéo
- [ ] Style de calque
- [ ] Calque
- [ ] Tous les calques

**Disposition**

- [x] Premier plan — `Ctrl+Shift+]`
- [x] Rapprocher — `Ctrl+]`
- [x] Eloigner — `Ctrl+[`
- [x] Arrière-plan — `Ctrl+Shift+[`
- [ ] Inverser

**Combiner les formes**

- [ ] Réunir les formes
- [ ] Soustraire la forme du premier plan
- [ ] Réunir les formes au niveau du chevauchement
- [ ] Soustraire les formes au niveau du chevauchement
- [ ] Fusionner les composants de forme

**Alignement**

- [ ] Bords supérieurs
- [ ] Centres dans le sens vertical
- [ ] Bords inférieurs
- [ ] Bords gauches
- [ ] Centres dans le sens horizontal
- [ ] Bords droits

**Répartition**

- [ ] Bords supérieurs
- [ ] Centres dans le sens vertical
- [ ] Bords inférieurs
- [ ] Bords gauches
- [ ] Centres dans le sens horizontal
- [ ] Bords droits
- [ ] Horizontalement
- [ ] Verticalement

**Cache**

- [ ] Décontamination des couleurs…
- [ ] Supprimer la frange…
- [ ] Retirer le cache noir
- [ ] Retirer le cache blanc

### Menu Texte — 74 commandes


**Panneaux**

- [ ] Panneau Caractère
- [ ] Panneau Paragraphe
- [ ] Panneau Glyphes
- [ ] Panneau Styles de caractères
- [ ] Panneau Styles de paragraphes

**Lissage**

- [ ] Sans
- [ ] Net
- [ ] Précis
- [ ] Fort
- [ ] Léger
- [ ] Windows LCD
- [ ] Windows

**Orientation**

- [ ] Horizontale
- [ ] Verticale

**OpenType**

- [ ] Ligatures standard
- [ ] Variantes contextuelles
- [ ] Ligatures conditionnelles
- [ ] Lettres ornées
- [ ] Style ancien
- [ ] Variantes stylistiques
- [ ] Variantes de titrage
- [ ] Ornements
- [ ] Ordinaux
- [ ] Fractions

**OpenType › Chiffres**

- [ ] Par défaut
- [ ] Alignés
- [ ] Style ancien
- [ ] Proportionnels
- [ ] Tabulaires
- [ ] Proportionnels alignés
- [ ] Tabulaires alignés
- [ ] Proportionnels elzéviriens
- [ ] Tabulaires elzéviriens

**OpenType › Jeux stylistiques**

- [ ] Jeu 1
- [ ] Jeu 2
- [ ] Jeu 3
- [ ] Jeu 4
- [ ] Jeu 5
- [ ] Jeu 6
- [ ] Jeu 7
- [ ] Jeu 8
- [ ] Jeu 9
- [ ] Jeu 10
- [ ] Jeu 11
- [ ] Jeu 12
- [ ] Jeu 13
- [ ] Jeu 14
- [ ] Jeu 15
- [ ] Jeu 16
- [ ] Jeu 17
- [ ] Jeu 18
- [ ] Jeu 19
- [ ] Jeu 20
- [ ] Créer un tracé de travail
- [ ] Convertir en forme
- [ ] Pixelliser le calque de texte
- [ ] Convertir en texte de paragraphe
- [ ] Convertir en texte de point
- [ ] Déformer le texte…
- [ ] Mettre à jour tous les calques de texte
- [ ] Remplacer toutes les polices manquantes
- [ ] Résoudre les polices manquantes…
- [ ] Coller le texte Lorem Ipsum
- [ ] Charger les styles de texte par défaut
- [ ] Enregistrer les styles de texte par défaut

**Taille de l'aperçu de la police**

- [ ] Petite
- [ ] Moyenne
- [ ] Grande
- [ ] Très grande
- [ ] Enorme

**Options de langue**

- [ ] Fonctionnalités par défaut
- [ ] Fonctionnalités d'Asie orientale
- [ ] Fonctionnalités du Moyen-Orient
- [ ] Compositeur Moyen-Orient et Asie du Sud

### Menu Sélection — 25 commandes

- [ ] Tout — `Ctrl+A`
- [ ] Désélectionner — `Ctrl+D`
- [ ] Resélectionner — `Ctrl+Shift+D`
- [ ] Intervertir
- [ ] Convertir en forme
- [ ] Tous les calques — `Ctrl+Alt+A`
- [ ] Désélectionner les calques
- [ ] Rechercher les calques — `Ctrl+Alt+Shift+F`
- [ ] Isoler les calques
- [ ] Plage de couleurs…
- [ ] Zone de mise au point…
- [ ] Sujet
- [ ] Ciel
- [ ] Sélectionner et masquer…
- [ ] Etendre
- [ ] Généraliser
- [ ] Transformer la sélection
- [ ] Mode Masque — `Q`
- [ ] Récupérer la sélection…
- [ ] Mémoriser la sélection…

**Modifier**

- [ ] Cadre…
- [ ] Lisser…
- [ ] Dilater…
- [ ] Contracter…
- [ ] Contour progressif… — `Shift+F6`

### Menu Filtre — 75 commandes

- [ ] Dernier filtre — `Ctrl+Alt+F`
- [ ] Convertir pour les filtres dynamiques
- [ ] Galerie de filtres…
- [ ] Filtre de développement RAW… — `Ctrl+Shift+A`
- [ ] Grand-angle adaptatif… — `Ctrl+Alt+Shift+A`
- [ ] Correction de l'objectif… — `Ctrl+Shift+R`
- [ ] Fluidité… — `Ctrl+Shift+X`
- [ ] Point de fuite… — `Ctrl+Alt+V`

**Flou**

- [ ] Moyenne
- [ ] Flou
- [ ] Plus flou
- [ ] Flou par moyenne…
- [ ] Flou gaussien…
- [ ] Flou de l'objectif…
- [ ] Flou directionnel…
- [ ] Flou radial…
- [ ] Flou de forme…
- [ ] Flou optimisé…
- [ ] Flou de surface…

**Galerie d'effets de flou**

- [ ] Flou de profondeur de champ…
- [ ] Flou de diaphragme…
- [ ] Inclinaison-Décalage…
- [ ] Flou de tracé…
- [ ] Flou de rotation…

**Torsion**

- [ ] Dispersion…
- [ ] Contraction…
- [ ] Coordonnées polaires…
- [ ] Ondulation…
- [ ] Cisaillement…
- [ ] Sphérisation…
- [ ] Tourbillon…
- [ ] Onde…
- [ ] Zigzag…

**Bruit**

- [ ] Ajout de bruit…
- [ ] Flou intérieur
- [ ] Antipoussière…
- [ ] Médiane…
- [ ] Réduction du bruit…

**Pixellisation**

- [ ] Demi-teintes couleur…
- [ ] Cristallisation…
- [ ] Facettes
- [ ] Fragmentation
- [ ] Mezzo-tinto…
- [ ] Mosaïque…
- [ ] Pointillisme…

**Rendu**

- [ ] Flamme…
- [ ] Cadre photo…
- [ ] Arbre…
- [ ] Nuages
- [ ] Nuages par différence
- [ ] Fibres…
- [ ] Halo…
- [ ] Eclairage…

**Renforcement**

- [ ] Renforcement
- [ ] Contours plus nets
- [ ] Plus net
- [ ] Netteté optimisée…
- [ ] Accentuation…

**Esthétiques**

- [ ] Diffusion…
- [ ] Estampage…
- [ ] Extrusion…
- [ ] Tracé des contours
- [ ] Peinture à l'huile…
- [ ] Solarisation
- [ ] Carrelage…
- [ ] Courbes de niveau…
- [ ] Soufflerie…

**Vidéo**

- [ ] Désentrelacement…
- [ ] Couleurs NTSC

**Divers**

- [ ] Personnalisé…
- [ ] TSL/TSI
- [ ] Passe-haut…
- [ ] Maximum…
- [ ] Minimum…
- [ ] Translation…

### Menu Affichage — 79 commandes


**Format d'épreuve**

- [ ] Personnalisé…
- [ ] Espace de travail CMJN
- [ ] Plaque cyan de travail
- [ ] Plaque magenta de travail
- [ ] Plaque jaune de travail
- [ ] Plaque noire de travail
- [ ] Plaques CMJ de travail
- [ ] RVB Macintosh hérité (Gamma 1.8)
- [ ] RVB standard Internet (sRGB)
- [ ] RVB moniteur
- [ ] Daltonisme - Type protanopie
- [ ] Daltonisme - Type deutéranopie
- [ ] Couleurs d'épreuve — `Ctrl+Y`
- [ ] Couleurs non imprimables — `Ctrl+Shift+Y`
- [ ] Correction du format des pixels
- [ ] Options d'aperçu 32 bits…
- [x] Zoom avant — `Ctrl+=`
- [x] Zoom arrière — `Ctrl+-`
- [x] Taille écran — `Ctrl+0`
- [ ] Ajuster le ou les calques à l'écran
- [ ] Ajuster le plan de travail à l'écran
- [x] 100 % — `Ctrl+1`
- [x] 200 %
- [ ] Taille d'impression
- [ ] Taille réelle
- [ ] Symétrie axe horizontal
- [ ] Extras — `Ctrl+H`
- [ ] Règles — `Ctrl+R`
- [ ] Magnétisme — `Ctrl+Shift+;`
- [ ] Verrouiller les tranches
- [ ] Effacer les tranches
- [ ] Aperçu du motif
- [ ] Aperçu pixel art

**Format des pixels**

- [ ] Format des pixels personnalisé…
- [ ] Carré
- [ ] D1/DV NTSC (0,91)
- [ ] D1/DV PAL (1,09)
- [ ] D1/DV NTSC grand écran (1,21)
- [ ] HDV 1080/DVCPRO HD 720 (1,33)
- [ ] D1/DV PAL grand écran (1,46)
- [ ] DVCPRO HD 1080/HDV 1080 (1,5)
- [ ] Anamorphosé 2:1 (2)

**Mode d'affichage**

- [ ] Mode d'affichage standard
- [ ] Mode plein écran avec barre de menus
- [ ] Mode plein écran

**Afficher**

- [ ] Contours du calque
- [ ] Contours de la sélection
- [ ] Tracé cible — `Ctrl+Shift+H`
- [ ] Grille — `Ctrl+'`
- [ ] Repères — `Ctrl+;`
- [ ] Repères de la zone de travail
- [ ] Repères de plan de travail
- [ ] Noms des plans de travail
- [ ] Comptage
- [ ] Repères commentés
- [ ] Tranches
- [ ] Annotations
- [ ] Grille de pixels
- [ ] Aperçu de la forme
- [ ] Filet
- [ ] Modifier les épingles
- [ ] Tout
- [ ] Options d'affichage des extras…

**Magnétisme**

- [ ] Repères
- [ ] Grille
- [ ] Calques
- [ ] Tranches
- [ ] Limites du document
- [ ] Tout
- [ ] Sans

**Repères**

- [ ] Modifier les repères sélectionnés
- [ ] Verrouiller les repères — `Ctrl+Alt+;`
- [ ] Effacer les repères
- [ ] Effacer les repères sélectionnés
- [ ] Effacer les repères du plan de travail sélectionné
- [ ] Effacer les repères de la zone de travail
- [ ] Nouveau repère…
- [ ] Nouvelle disposition de repères…
- [ ] Nouveaux repères d'après la forme

### Menu Fenêtre — 63 commandes


**Disposition**

- [ ] Tout en mosaïque verticale
- [ ] Tout en mosaïque horizontale
- [ ] 2 vignettes horizontales
- [ ] 2 vignettes verticales
- [ ] 3 vignettes horizontales
- [ ] 3 vignettes verticales
- [ ] 3 vignettes empilées
- [ ] 4 vignettes
- [ ] 6 vignettes
- [ ] Tout regrouper dans des onglets
- [ ] Cascade
- [ ] Mosaïque
- [ ] Fenêtre flottante
- [ ] Toutes les fenêtres flottantes
- [ ] Faire correspondre le zoom
- [ ] Faire correspondre la position
- [ ] Faire correspondre la rotation
- [ ] Tout faire correspondre
- [ ] Nouvelle fenêtre

**Espace de travail**

- [ ] Les indispensables
- [ ] Photographie
- [ ] Peinture
- [ ] Pixel art
- [ ] Graphisme et Web
- [ ] Animation
- [ ] Réinitialiser l'espace de travail
- [ ] Nouvel espace de travail…
- [ ] Supprimer l'espace de travail…
- [ ] Raccourcis clavier… — `Ctrl+Alt+Shift+K`
- [ ] Verrouiller l'espace de travail
- [ ] Actions — `Alt+F9`
- [ ] Réglages
- [ ] Paramètres de forme — `F5`
- [ ] Formes
- [ ] Couches
- [ ] Caractère
- [ ] Styles de caractères
- [ ] Source de duplication
- [x] Couleur — `F6`
- [ ] Glyphes
- [ ] Dégradés
- [ ] Histogramme
- [x] Historique
- [ ] Informations — `F8`
- [ ] Compositions de calques
- [x] Calques — `F7`
- [ ] Journal des mesures
- [ ] Touches de modification
- [ ] Navigation
- [ ] Annotations
- [ ] Paragraphe
- [ ] Styles de paragraphes
- [ ] Tracés
- [ ] Motifs
- [x] Propriétés
- [ ] Formes
- [ ] Styles
- [x] Nuancier
- [ ] Montage
- [ ] Outils prédéfinis
- [x] Options
- [x] Outils
- [ ] Barre des tâches contextuelle

## 4. Formats de fichiers

| Format | PhotoCraft | Imagine |
|---|---|---|
| PNG, JPEG, WebP, TIFF, BMP | lecture et écriture | lecture et écriture, 8 bits, image aplatie |
| GIF, ICO, PBM/PGM/PPM, SVG (pixellisé) | lecture (écriture pour GIF, ICO) | lecture selon les modules Qt installés |
| Format natif à calques | `.pcraft` | à faire (`.imagine`) |
| PSD, PSB | lecture et écriture | à faire |
| OpenRaster `.ora` | lecture et écriture | à faire |
| Krita `.kra`, GIMP `.xcf`, Paint.NET `.pdn`, Affinity | lecture | à faire |
| HEIF/HEIC, OpenEXR, Radiance HDR, Targa, DDS, QOI, FITS, DICOM, DPX/Cineon, Amiga IFF | lecture (souvent écriture) | à faire |
| PDF Photoshop | pages en pixels | à faire |
| Camera Raw (DNG, NEF, ARW, RAF, 3FR…) | partiel | à faire |
| AVIF, JPEG XL, JPEG 2000, EPS, PCX, CR3 Canon | absents de PhotoCraft | à faire : occasion de faire mieux |
| Préréglages : `.abr` formes, `.atn` actions, `.asl` styles, `.grd` dégradés, `.aco`/`.ase` nuanciers, `.pat` motifs | partiel | à faire |

## 5. Autres grands blocs de PhotoCraft

- [ ] Camera Raw : développement, panneaux de réglage, fichiers `.xmp`, étalonnage, profils d'objectif
- [ ] Texte : panneaux Caractère, Paragraphe, Glyphes, styles ; texte curviligne ; polices variables ; écritures
      de droite à gauche
- [ ] Espaces de travail dédiés : Sélectionner et masquer, Fluidité, Galerie de filtres, Galerie d'effets de
      flou, Point de fuite, Remplissage d'après le contenu
- [ ] Automatisation : actions (enregistrement, lecture, `.atn`), traitement par lot, processeur d'images, scripts
- [ ] Ligne de commande et pilotage externe (PhotoCraft : `photocraft-cli` et serveur MCP)
- [ ] Modules d'extension
- [ ] Impression
- [ ] Traductions (PhotoCraft : 12 langues)
- [ ] Windows et macOS

## 6. Où faire mieux que PhotoCraft

Points relevés dans les retours d'utilisateurs de PhotoCraft (étude du 10 décembre 2026) :

- [ ] Réactivité : curseur et pinceau sans retard, y compris avec de grands pinceaux et de grandes images
- [ ] Tablettes : pression régulière, inclinaison et rotation du stylet (Qt les fournit sur toutes les plateformes)
- [x] Panneaux détachables en fenêtres séparées (Qt Advanced Docking System)
- [ ] Aperçu en direct dans tous les filtres
- [ ] Fichiers PSD relus sans erreur par Photoshop
- [ ] Stabilité : pas de régression d'une version à l'autre (tests à chaque fonction ajoutée)
- [ ] AVIF, JPEG XL, import PDF, DDS avec transparence
- [ ] Animation image par image
