# Imagine — notes de portage jusqu’à la version 0.22.0

Ce relevé conserve les choix d’implémentation, les références aux modifications de PhotoCraft
et les vérifications déjà effectuées. La [feuille de route](todo.md) regroupe les écarts encore ouverts
et le catalogue des outils et des menus.

## Base et interface

### Fondations

- [x] Projet CMake, cœur `imagine_core` sans Qt, interface `imagine_ui`, tests `core_test` et `ui_test`
- [x] Pixels RGBA 8 bits prémultipliés en tuiles de 256 px partagées (copie à l'écriture) ; à côté, les valeurs exactes du
      document dans les autres modes et profondeurs (`src/core/nativepixels.h`)
- [x] Image fusionnée en pyramide de tuiles (taille réelle, puis chaque niveau deux fois plus petit) : seules
      les tuiles visibles sont calculées, sur plusieurs cœurs, au niveau proche du zoom ; une modification
      n'invalide que les tuiles touchées
- [x] Affichage par la carte graphique (OpenGL ou OpenGL ES, tuiles en textures), avec repli logiciel
      automatique (`IMAGINE_SOFTWARE=1` le force)
- [x] Calques : ajout, suppression, duplication, ordre, renommage, visibilité, opacité
- [x] Fusion avec le calque inférieur, aplatir l'image
- [x] Les 27 modes de fusion de Photoshop, dans l'ordre et les groupes de son menu (formules de PhotoCraft ;
      fondu par un bruit fonction de la position dans le document, stable d'une tuile à l'autre)
- [x] Les 14 modes de Paint.NET sont lus dans les PDN3 récents et anciens. Réflexion, Lueur, Négation,
      Ou exclusif et les deux formules de Densité couleur de Paint.NET apparaissent quand le calque ou
      l'effet les emploie, sans allonger la liste habituelle. Le format `.imagine` les conserve.
      Le PSD et le PSB signalent leur remplacement par Normal. OpenRaster garde Réflexion, Lueur et Négation.
- [x] Pinceau rond et gomme : taille, dureté, opacité plafonnée par trait, flux, espacement
- [x] Tablette graphique : pression sur la taille, gomme du stylet reconnue (pression sur le flux : dans le
      cœur, sans bouton dans l'interface)
- [x] Pipette (aussi Alt avec le pinceau), main (aussi barre d'espace et bouton du milieu)
- [x] Zoom centré sur le curseur (Alt + molette), taille écran, 100 %, 200 %
- [x] Historique (50 états par défaut, réglable dans les préférences ; tuiles partagées), panneau Historique cliquable
- [x] Ouvrir les formats lus par Qt (PNG, JPEG, WebP, TIFF, BMP, GIF…), orientation EXIF, glisser-déposer
- [x] Enregistrer en PNG, JPEG, WebP, TIFF, BMP (image aplatie)
- [x] Boîtes Options JPEG, Options TIFF, Options Targa et Options DDS (PhotoCraft format_prompts) avant Enregistrer,
      Enregistrer sous et Enregistrer une copie : qualité de 0 à 12 avec ses préréglages et la taille du fichier, Standard
      de la ligne de base, Ligne de base optimisée et Progressif (départ : la qualité du JPEG ouvert, sinon la dernière
      réponse) ; compression Sans, LZW ou ZIP, pyramide d'images, transparence ; 24 ou 32 bits/pixel ; compression BC1 à
      BC3 et mipmaps. Le traitement par lots et les scripts écrivent sans elles ; une action les relève et les rejoue
- [x] Qualité du JPEG estimée à l'ouverture et conservée dans le document (bloc facultatif `JPGQ` du format
      `.imagine`). Si le cran proposé reste inchangé ou que le traitement par lots ne précise pas de qualité,
      le codeur reprend la valeur estimée sur 100, même si le fichier a été déplacé ou remplacé.
- [x] Métadonnées FITS et DPX conservées pendant les retouches et dans le bloc facultatif `META` du format
      `.imagine`. Les cartes FITS descriptives de l'en-tête principal et de l'extension IMAGE gardent leur ordre
      et leurs répétitions, y compris COMMENT, HISTORY, les noms HIERARCH et les chaînes longues CONTINUE.
      Les champs de structure sont recalculés. En DPX, les neuf champs de PhotoCraft sont conservés, dont
      le projet, la cadence et le code temporel. Aller-retour vérifié avec les codecs de PhotoCraft.
- [x] FITS et PFM 32 bits. Les couleurs d'un document avec profil sont converties en sRVB ou en sGray
      en virgule flottante. Sans profil, les nombres du document sont gardés (PhotoCraft `prepare_flat`).
- [x] Format natif à calques `.imagine` : calques, positions, modes, sélection ; tuiles compressées (zlib),
      blocs nommés (un bloc inconnu est ignoré à la lecture), écriture par fichier temporaire
- [x] Calques avec leur propre position, sans limites : ce qui sort du document est gardé ; outil Déplacement
      (glisser, Maj pour contraindre, flèches : 1 px, 10 px avec Maj)
- [x] Sélection : masque 8 bits en tuiles, dans l'historique ; rectangle, ellipse, rangée et colonne d'un pixel,
      lasso, lasso polygonal ; modes nouvelle sélection, ajouter (Maj), soustraire (Alt), intersection
      (Maj + Alt) ; Maj et Alt pendant le tracé : carré ou cercle, à partir du centre ; lissage
- [x] Tout sélectionner, désélectionner, resélectionner, intervertir ; contour animé
- [x] Le pinceau et la gomme respectent la sélection
- [x] Couper, copier, copier avec fusion, coller sur un nouveau calque, coller en place, effacer ; presse-papiers
      du système (image), la position d'origine voyage avec la copie
- [x] Remplir (contenu, mode, opacité, conserver les zones transparentes), Alt et Ctrl + Retour arrière
- [x] Pot de peinture (tolérance, lissage, pixels contigus, tous les calques, mode, opacité)
- [x] Dégradé du premier plan vers l'arrière-plan : linéaire, radial, incliné, réfléchi, en losange ; inverser,
      simuler, mode, opacité ; Maj contraint à 45° ; case Mode « Dégradé » (calque Dégradé posé et retouché sur l'image,
      par défaut) ou « Dégradé classique » (pixels peints), Mode et Opacité montrés pour le classique ou un masque (#12015)
- [x] Documents en onglets, panneaux ancrables et détachables, disposition mémorisée
- [x] Écran d'accueil au lancement et à la fermeture du dernier document. Nouveau, Ouvrir, glisser-déposer,
      fichiers récents en grille ou en liste avec vignettes, tri, dossier et retrait de la liste. Retour par la
      maison de la barre d'options ou Fenêtre › Accueil, Échap pour retrouver l'éditeur. Affichage automatique
      et fichiers récents réglables dans Préférences › Général et Interface.
- [x] Vignettes de l'accueil. Les PSD et PSB sans JPEG lisible montrent leur image fusionnée sans ouvrir les
      calques ni les objets incorporés. Comme dans PhotoCraft, le décodage est limité à 2 048 px par côté,
      64 Mio pour le fichier et 64 Mio pour les couches décompressées. Les fichiers `.imagine` peuvent contenir
      un aperçu PNG de 256 px au plus (bloc facultatif `THMB` après `HEAD`). L'accueil lit les aperçus intégrés
      même dans les fichiers de plus de 64 Mio et garde la fusion des anciens fichiers Imagine de petite taille.
- [x] Aide › À propos d'Imagine. Boîte compacte avec papillon animé et version sur la même rangée que le titre.
      Les ailes se replient en perspective autour de l'axe du corps, avec un léger retard des pointes et un
      éclairage qui suit leur inclinaison. Le corps et les antennes restent fixes. Deux battements d'amplitudes
      différentes précèdent une pause ailes ouvertes.
      Présentation réunit l'environnement technique, la carte graphique et les liens Site officiel et Code source
      GitHub sur une ligne. Informations système, Crédits et Licences défilent dans la boîte. Le bouton Copier les
      informations reste disponible dans les quatre onglets.
- [x] Quatre correctifs d'ADS dans `cmake/patch-qtads.cmake` : fenêtres flottantes sans parent, panneau replié
      sur un bord sans plantage, destruction du gestionnaire et retrait des fenêtres supprimées par la
      disposition enregistrée avant de quitter l'accueil (plantage au clic sur une vignette).
- [x] Panneaux flottants rattachés à la fenêtre principale (fenêtre parente : `xdg_toplevel.set_parent` sous
      Wayland, `WM_TRANSIENT_FOR` sous X11) : ils restent devant elle comme dans Photoshop, même après un clic
      dans la fenêtre ou un lâcher sur elle (sous Wayland, ADS ne les gardait pas devant)

### Disposition de Photoshop

- [x] Panneaux détachables en fenêtres séparées (Qt Advanced Docking System)
- [x] Barre d'options de l'outil en haut, sous les menus ; réglages du pinceau et de la gomme dans l'ordre de
      Photoshop (les réglages pas encore faits sont présents et grisés)
- [x] Barre d'outils à icônes : les 72 outils, dans l'ordre et les groupes de Photoshop, menu du groupe par
      appui long ou clic droit, raccourcis (lettre, Maj + lettre pour l'outil suivant du groupe)
- [x] Couleurs de premier plan et d'arrière-plan en bas de la barre d'outils (X permute, D rétablit)
- [x] Espace de travail « Les indispensables » : Couleur, Nuancier, Dégradés, Motifs ; Propriétés, Réglages ;
      Calques, Couches, Tracés ; Historique replié sur le bord droit
- [x] Panneau Couleur (cube de teinte) et panneau Nuancier : nuances par défaut de PhotoCraft en groupes repliables,
      carrés jointifs, clic (premier plan), Alt ou Ctrl + clic (arrière-plan), double-clic ou F2 (renommer par une
      boîte), Suppr ; en bas Créer un groupe, Créer une nuance, Supprimer ; menu : nouvelle nuance, nouveau groupe,
      importer, remplacer, exporter (.aco, .act, .ase) et réinitialiser ; fichiers .aco, .act, .ase, .gpl (lecture et
      écriture) et .css (écriture) dans src/core/swatchfile. Écarts : renommer passe par une boîte (PhotoCraft renomme
      sur place) ; ni glisser-déposer des nuances ni recherche ; la bibliothèque est gardée en .ase dans les réglages
- [x] Panneau Calques : filtre, mode de fusion et opacité, verrous et fond, œil à gauche, vignettes, boutons du
      bas dans l'ordre de Photoshop, glisser pour changer l'ordre
- [x] Les dix menus de Photoshop complets (Modules externes compris), en français, commandes non faites grisées
- [x] Menus plus hauts que l'écran : défilement par flèches en haut et en bas, comme Photoshop (style `MenuScrollStyle`
      et garde de hauteur dans `src/ui/theme.cpp`, car X11 rend au menu toute sa hauteur après l'ouverture)
- [x] Molette : défilement ; Ctrl + molette : défilement horizontal ; Alt + molette : zoom
- [x] Outil Zoom (clic, Alt + clic), outil Pipette avec son curseur
- [x] Outil Zoom complet : paliers de Photoshop (clic, Zoom avant et arrière, boutons du panneau Navigation), zoom
      dynamique (glisser à droite : avant, à gauche : arrière, autour du point appuyé), rectangle de zoom (zoom dynamique
      désactivé, ou Maj), zoom continu bouton maintenu (préférence « Zoom animé »), « Zoom toutes fenêtres »,
      « Redimensionner les fenêtres » (fenêtre flottante du document), « Plein écran », Ctrl + Espace et Alt + Espace
      (outil Zoom momentané), double-clic sur l'outil Zoom (100 %) et sur la Main (taille écran) ; Main : « Défilement de
      toutes les fenêtres » et Maj ; préférences « Le zoom redimensionne les fenêtres » (Zoom avant et arrière du clavier)
      et « Zoomer sur le point cliqué » ; réglages gardés d'un lancement à l'autre
- [x] Titre d'onglet « nom @ zoom (calque, RVB/8) * », barre d'état avec le zoom à gauche
- [x] Aspect de PhotoCraft : palette sombre « Pro » (panneaux 50, zone de travail 40, joints 30), listes et champs
      plats, onglets des documents et des panneaux, barre de titre d'Imagine (icône, menus, nom du document avec
      un point s'il n'est pas enregistré, boutons de fenêtre ; déplacement et redimensionnement par le
      gestionnaire de fenêtres), ombre portée sous l'image (OpenGL et repli logiciel)
- [x] Colonne des panneaux réduits en icônes à gauche des panneaux ouverts (Navigation, Histogramme,
      Informations | Historique, Actions, Compositions de calques | Formes), volet au clic, comme PhotoCraft ;
      plus d'onglets verticaux sur le bord (masquage automatique d'ADS, absent de Photoshop) ; une icône ou un
      onglet du volet se tire hors de la colonne et devient un panneau ordinaire, ancrable ailleurs (sauf espace
      verrouillé) ; la colonne occupe toute la place que le séparateur lui réserve ; le volet reste ouvert après
      un clic ailleurs, sauf avec « Réduire automatiquement les panneaux d'icônes » (désactivé par défaut, comme
      Photoshop et PhotoCraft) ; Fenêtre › un panneau de la colonne fait reparaître son icône si son groupe était
      masqué, puis ouvre son volet

### Fonctionnalités et correctifs

- [x] Format d'épreuve et Couleurs d'épreuve par le profil CMJN de travail ; Personnalisé… (profil, mode de rendu, point
      noir, papier, encre) ; Couleurs non imprimables (règles de PhotoCraft)
- [x] Sélectionner et masquer. Le calcul de l'aperçu se fait en arrière-plan, sur une copie de 1600 pixels
      de côté au plus ou à pleine taille avec « Aperçu haute qualité ». Les retouches sont conservées en pleine
      taille. Seul le dernier réglage s'affiche. Fermer la boîte n'attend pas la fin du calcul.
- [x] Décontaminer les couleurs garde les valeurs du document, y compris les quatre encres CMJN et les hautes
      lumières en 32 bits. Les quatre sorties vers un calque ou un document conservent cette précision.
      Calque › Cache › Décontamination des couleurs utilise l'alpha du calque entier, même hors du document,
      et conserve la transparence (PhotoCraft `decontaminate_surface`).
- [x] Vignettes du panneau Calques, tailles petite, moyenne et grande ou icônes (#20343, #20345).
      Le clic droit choisit la taille et le cadrage d'après le document, le plan de travail ou les pixels
      du calque (#20344). Les deux choix sont enregistrés.
- [x] Sélection d'objet et Sujet (PhotoCraft). Affinage du contour à pleine résolution par tuiles de 192 px
      avec une marge de 12 px, puis lissage à mi-poids et recadrage du masque sur les pixels couverts.
- [x] Panneau Source de duplication (bouton de la barre d'options du Tampon de duplication et du Correcteur,
      Fenêtre › Source de duplication) : cinq sources, chacune avec son point, son document et son calque (la source
      peut être dans un autre document ouvert), décalage X/Y, L et H liés ou non, angle, symétries, « Réinitialiser la
      transformation » ; incrustation (opacité, Normal/Obscurcir/Eclaircir/Différence, Ecrêté, Masquer
      automatiquement, Inverser) ; « Ignorer les calques de réglage » ; règles de PhotoCraft (clone_source.rs)
- [x] Forme d'historique, Forme d'historique artistique et « Effacer de l'historique » : source choisie dans la colonne
      de gauche du panneau Historique, un état ou un instantané, par défaut l'instantané d'ouverture (règles de
      PhotoCraft history_source_cmds.rs : état retenu par son identifiant et gardé quand les plus anciens partent, état
      rétablissable source gardé par une nouvelle étape en dernier et en italique #12844, plus de source quand elle est
      supprimée et refus de peindre, Purger › Historiques revient à la source par défaut)
- [x] Forme d'historique : d'une source qui n'a qu'un calque, un calque qu'elle n'a pas est peint avec ce calque
      (PhotoCraft #12620 : calque de pixels dans le mode et la profondeur du document ; Effacer de l'historique toujours,
      sa case ne se grise que devant une source de deux calques ou plus, #17692) ; un instantané « Calques fusionnés »
      sert donc de source
- [x] Pièce : la réparation suit le pointeur pendant le glisser, sans état d'historique (PhotoCraft patch_preview ; pas la
      Pièce d'après le contenu, calculée au relâchement comme dans PhotoCraft) ; « Transparent » est gardé sans changer le
      résultat, comme dans PhotoCraft (#12123). Écart : l'aperçu se calcule en pleine résolution (PhotoCraft réduit le
      calcul des grandes sélections à 128 × 128 cellules pour suivre le pointeur)
- [x] Échantillonnage de couleur : points gardés dans le fichier (comme les PSD), qui suivent le recadrage, la
      taille de l'image et les rotations ; menu du clic droit (sur « #n » du panneau Informations ou sur le point
      avec l'outil) : Supprimer et le mode d'affichage du point (couleurs réelles, niveaux de gris, RVB, Web, TSL,
      CMJN, Lab, total d'encre, opacité) ; les deux lectures du haut ont le même menu (leur pipette)
- [x] Œil rouge : un clic, ou un rectangle tracé autour de l'œil (comme dans Photoshop : la recherche couvre le
      rectangle, 512 pixels de côté au plus)
- [x] Règle : la ligne de mesure (et le rapporteur) est enregistrée avec le document, hors de l'historique
      (règle de PhotoCraft)
- [x] OpenType grise les fonctions absentes des langues et écritures sélectionnées (#18314).
      Comme dans PhotoCraft, le menu garde ses choix usuels si une plage n'a pas de langue ou requiert une police de repli.
- [x] Filtre du panneau Calques : Plan de travail suit la sélection, Groupe montre les dossiers et leur contenu.
      Les deux gardent les groupes fermés. Les autres filtres explorent aussi les groupes fermés et conservent
      le retrait. Isoler l'image d'un cadre conserve sa ligne et la cible active. Les 18 choix d'Attribut couvrent
      aussi les formes masquées et les options de fusion avancées (#10881)
- [x] Filtre Objet dynamique (#18181, #18654) : les liens de bibliothèque d'un PSD ou PSB ont leur bouton et
      leur badge. La référence du descripteur externe les distingue des fichiers locaux ou incorporés. Quand
      l'image de remplacement est retouchée, le filtre et le badge suivent le changement, y compris après annulation
- [x] Sélection › Désélectionner les calques (PhotoCraft) : aucun calque actif ni sélectionné, sans étape d'historique ; aussi par
      un clic dans l'espace vide du panneau Calques, un filtre changé dans sa barre qui cache tous les calques sélectionnés,
      un clic de l'outil Déplacement sur le plan de travail, et la sélection automatique pressée sur un calque qu'elle ne
      prend pas (rectangle qui, sans calque touché, n'en garde aucun). Les commandes sur les calques sont grisées d'après le
      relevé de PhotoCraft, les outils de peinture refusent dans la barre d'état, un nouveau calque va en haut de la pile
- [x] Sans calque actif, la couche alpha ciblée reste peignable. Récupérer la sélection propose la composite et
      les composantes du mode, avec inversion et opérations sur la sélection. Sur un arrière-plan seul, cette commande
      attend une couche enregistrée ou le mode Masque (#13293).
- [x] Planche contact II : unités pouces, cm et pixels, résolution en pixels/pouce ou pixels/cm, Mode (niveaux de gris, RVB,
      CMJN, Lab) et Profondeur (8, 16 bits) ; valeurs par défaut de PhotoCraft (20,32 × 25,4 cm, 118,11 pixels/cm, aplatie)
- [x] Masques de fusion déliés : Ctrl+T montre l'image à travers le masque pendant la transformation du masque
      ou des pixels. Sur une forme ou un groupe, cibler le masque transforme le masque seul. Une sélection limite
      la partie déplacée et Alt + clic sur la vignette garde la vue en gris pendant la transformation
- [x] Taille de l'image : résolution (pixels/pouce ou /centimètre), unités de Photoshop (pourcentage, pixels,
      pouces, centimètres, millimètres, points, picas), case Rééchantillonnage (sans elle, seule la résolution
      change)
- [x] Taille de la zone de travail : unités de Photoshop (pourcentage, pixels, unités physiques)
- [x] Combiner les formes (règles de PhotoCraft) : « Fusionner les composants de forme » de la barre d'options
      agit aussi sur le tracé choisi du panneau Tracés
- [x] Tab : masquer ou montrer les panneaux, les outils et la barre d'options ; Maj + Tab : les panneaux seuls ;
      dans un champ ou pendant la saisie d'un texte, Tab garde son rôle
- [x] Rotations et symétries d'Edition › Transformation : avec une sélection, seuls les pixels sélectionnés tournent
      (autour du centre de leur cadre) et la sélection les suit, comme Photoshop
- [x] Dans Raccourcis clavier › Outils, « Basculer le mode d'aperçu » permet de remplacer ou d'effacer la touche
      N de Sélection d'objet. L'infobulle suit le raccourci et les ensembles de touches le conservent.
- [x] Import des raccourcis Photoshop (`.kys` et `Keyboard Shortcuts.psp`, #1163) par la boîte Raccourcis
      clavier, Fichier › Ouvrir et glisser-déposer. Commandes en français ou en anglais, identifiants
      PhotoCraft, outils, touches Windows, Mac et AZERTY. Vérification des modifications et conflits avant
      validation. Une entrée sans touche conserve le réglage actuel, sauf réaffectation.
- [x] Exporter au format Photoshop `.kys` l'ensemble affiché dans la boîte, commandes puis outils.
      Libellés anglais, identifiants PhotoCraft, touches Mac et indication des combinaisons non représentables.
- [x] Raccourcis de menus multiples. Jusqu'à huit touches supplémentaires, modifiables et supprimables
      séparément. Configurations nommées, résumé, import et export Photoshop. F2, F3, F4, Maj + Retour
      arrière, Maj + F7, Ctrl + +, Ctrl + Alt + 0, F9 et Ctrl + F4 hors Mac suivent PhotoCraft.
- [x] Signaler les raccourcis réservés par le système à la saisie et lors du chargement d'un
      ensemble. Les combinaisons dépendent de la plateforme, comme dans PhotoCraft.
- [x] Plusieurs raccourcis par outil et pour « Basculer le mode d'aperçu ». Maj + lettre enregistre
      la lettre seule (#14308) et parcourt les outils qui la partagent. Les ensembles d’Imagine
      gardent toutes les lettres, le format Photoshop ne garde que la première pour chaque outil.
- [x] Annuler, rétablir et tout réinitialiser dans Raccourcis clavier. Un import ou une réaffectation
      forme un seul pas. Historique propre à chaque ensemble, limité à 500 pas et 64 Mio comme dans PhotoCraft.
- [x] Proposer une seule fois au démarrage l’ensemble actif de Photoshop sous Windows et macOS.
      Ignorer un ensemble identique ou des raccourcis déjà personnalisés. Import manuel sous Linux.
- [x] Propositions à l’import des raccourcis Photoshop. Comparaison des mots et des paires de
      caractères de craft-keymap, jusqu’à cinq choix sur les 200 premiers noms non reconnus.
      Recherche et attribution manuelle, exclusion par ligne et recalcul des conflits avant validation.
- [x] Anciens raccourcis d’annulation (#14319, #18435). Au démarrage, Ctrl + Z alterne entre
      annuler et rétablir. Après un ou plusieurs pas dans l’historique, il revient à l’état de
      départ ou reprend le parcours. Le menu Édition indique l’action suivante.
- [x] Anciens raccourcis des couches (#14325, #18436). Ciblage et récupération de la sélection selon
      le mode, la profondeur et le masque de fusion actif. Numéros dans le panneau, priorité des touches
      personnelles, avertissement après une sélection dont aucun pixel ne dépasse 50 %.
- [x] Les ensembles internes du dossier shortcut-sets utilisent les identifiants d'Imagine.
      Les catégories Menus des panneaux et Espaces de travail restent vides comme dans PhotoCraft.
- [x] Transformer un groupe emporte les calques entiers et les masques liés de chaque dossier. La sélection
      de pixels reste en place sur les groupes et les formes (#21860). Déplacer un enfant seul sous un masque
      de groupe fixe donne le même résultat en aperçu et après validation. Les masques de fusion liés des
      formes suivent le tracé.
- [x] Triangle de groupe. Alt ouvre ou ferme tous les dossiers. Clic droit pour agir sur le dossier ou sur
      les autres, sans étape d’historique (#17358). Dans une sélection mixte, refermer un groupe remplace
      ses enfants sélectionnés par le dossier. Réduire tous les groupes crée une étape seulement si nécessaire.
      Annuler retrouve précisément les dossiers ouverts avant la commande (#17363).
- [x] Verrou « Empêcher l’imbrication automatique dans les plans de travail » (#18156, #18158) dans le panneau
      Calques et la boîte Verrouiller les calques. Il s’applique aux calques, groupes et plans, y compris aux
      calques écrêtés et aux sélections multiples, et se conserve en Imagine, PSD et PSB.
- [x] Plusieurs calques sélectionnés. Les fichiers Imagine, PSD et PSB gardent la sélection et son calque actif,
      même dans un groupe imbriqué, ou l’absence de cible. Les ressources PSD 1024 et 1069 sont recalculées
      pour les calques exportés. Le mode, l’opacité, le fond et les verrous s’appliquent à toute la sélection.
- [x] Sélecteur de couleurs de Photoshop (carré et bande des neuf composantes T, S, L, L, a, b, R, V, B ; aperçu
      nouveau et actuel ; champs TSL, Lab, RVB, CMJN, hexadécimal ; Couleurs Web uniquement), partout à la place
      de celui de Qt
- [x] Sélecteur de couleurs : CMJN et Lab par les profils, alertes de couleur non imprimable et non Web
- [x] Barre d’outils sur plusieurs colonnes quand la fenêtre est trop basse. Le nombre choisi revient en agrandissant la fenêtre.
- [x] Panneau Réglages : « Ajouter un réglage » et les seize boutons des calques de réglage, en trois rangées
- [x] Panneau Dégradés : les dégradés prédéfinis de PhotoCraft en groupes repliables (Basiques, Bleus… Neutres) ;
      un clic choisit le dégradé de l'outil Dégradé
- [x] Dégradés : bibliothèque gardée dans les réglages (en .grd), import des .grd (un groupe au nom du fichier, ses
      dossiers en sous-groupes ; `core/psd/grd.h`), export du dégradé choisi (menu du panneau « Exporter les dégradés
      sélectionnés… », bouton Exporter de l'éditeur, chemin des groupes gardé en dossiers)
- [x] Panneau Dégradés après la version 0.17.0 (#17724, #17550). Le double-clic ou F2 renomme un dégradé,
      un groupe ou un sous-groupe. Les doublons sont refusés. Suppr demande confirmation. Le menu du panneau
      importe des fichiers `.grd` et exporte un groupe entier avec ses dossiers. Les noms et les groupes vides
      restent en place à la réouverture.
- [x] Le panneau Dégradés s'ouvre en grille avec des vignettes en diagonale. La liste montre le nom et un
      aperçu horizontal. Taille de 20 à 96 px, 40 px par défaut. Les couleurs suivent celles de PhotoCraft.
      Comme PhotoCraft, l'import d'un `.grd` ignore les dégradés de bruit.
- [x] Comptage. La pastille garde la couleur du groupe et le numéro ressort sur une ombre. Le curseur et
      le clic visent le repère le plus proche à huit points d'écran. Ajout et déplacement au centre du pixel,
      même hors de l'image. Un ajout réactive Afficher › Comptage et respecte les groupes masqués.
- [x] Lasso magnétique. Les ancres s'espacent de 8 + (100 − fréquence) × 0,9 points d'écran selon PhotoCraft.
      Maj + crochets règle la largeur aux limites. La pression du stylet peut réduire la recherche jusqu'à
      1 px. Alt + glisser trace à main levée, Alt + clic pose un segment droit et Alt + Entrée ferme en ligne droite.
      Retour arrière retire une ancre et recalcule le segment jusqu'au pointeur.
- [x] Forme d'historique artistique. En RVB 8 bits, la pression du stylet règle la taille ou, à dureté
      maximale, l'opacité. En Lab et CMJN 8 bits, les modes Teinte, Saturation, Couleur et Luminosité
      s'appliquent aux couches de couleur quand plusieurs sont sélectionnées.
- [x] Le Pinceau de sélection affiche le masque pendant le trait dans l'une des treize couleurs de PhotoCraft.
      Soustraire est grisé sans sélection. Alt inverse le mode et le signe du curseur. Maj + clic prolonge le
      trait en ligne droite. Échap termine le geste au point atteint. Hors du geste, Entrée sélectionne l'opacité.
- [x] Contour des calques de forme : couleur (ou « Aucune couleur »), épaisseur, Options de contour (trait plein,
      tirets, points ; Intérieur, Centre, Extérieur ; extrémités et angles) ; peint par-dessus le fond, le Fond du
      panneau Calques ne dose que le fond (PhotoCraft) ; enregistré, pixellisé avec la forme
- [x] Formes : Maj, Alt, Maj + Alt au début du glisser ajoutent la forme au calque de forme choisi (Combiner,
      Soustraire, Intersection), comme Photoshop ; les touches gardent ensuite leur rôle
- [x] Formes : L et H de la barre d'options montrent la taille du calque de forme choisi et la changent (depuis
      son coin haut gauche ; le lien garde les proportions)
- [x] Tracés : « Créer : Masque » (masque vectoriel d'après le tracé choisi) et « Créer : Forme » (calque de
      forme « Forme n » avec le fond et le contour des outils de forme ; le tracé de travail devient la forme, règle
      de PhotoCraft)
- [x] Options de tracé (engrenage des plumes et des formes) : épaisseur (0,5 à 8 px) et couleur de l'affichage
      des tracés, partagées par les outils ; même réglage que Préférences › Repères, grille et tranches › Tracé
      (Options de tracé, Largeur avec Autre, 1, 2 et 3 px, aperçu 32 × 32) ; groupe Commandes › Couleur des commandes,
      gardée seulement comme dans PhotoCraft (#18995)
- [x] Options de tracé, pastille de couleur et bouton Par défaut dans l'engrenage (#25230).
      La couleur par défaut suit l'accent du thème. Les préférences et les outils partagent la couleur
      choisie et l'épaisseur, indépendamment du fond et du contour des formes.
- [x] Plume › Élastique : le segment suivant suit le pointeur (désactivé par défaut, comme Photoshop)
- [x] Alignement des tracés (aligner, répartir, répartir l'espacement ; Aligner sur : Sélection ou Zone de travail)
      et Disposition des tracés (premier plan, avancer, reculer, arrière-plan) sur les composants choisis, comme
      Photoshop (PhotoCraft les grise encore)
- [x] Plumes en mode Forme : le premier point (ou le trait de la Plume libre) crée un calque de forme « Forme n »
      avec le fond et le contour des outils de forme ; avec une autre opération que « Nouveau calque », le tracé
      s'ajoute au calque de forme choisi ; la barre montre alors Fond, Contour, L et H (partagés avec les outils de
      forme)
- [x] Correction de perspective par recadrage avec magnétisme des coins et des poignées sur les bords de la zone de travail
- [x] Outil Plan de travail, option « Imbriquer les calques automatiquement » pour les déplacements aux
      flèches (#18153). Un glisser avec Déplacement garde l’imbrication automatique (#18155).
- [x] Fond du prochain plan de travail et des plans sélectionnés dans la barre d’options, en une seule étape.
- [x] Boutons « + » autour du plan choisi, Alt + clic pour dupliquer son contenu. Placement à 100 px
      en évitant les autres plans, y compris vers la gauche et le haut. Insér ajoute un plan à droite.
- [x] Huit poignées pour redimensionner un plan sans déplacer son contenu. Glisser son nom ou son contenu
      le déplace avec ses calques. Un clic sur une partie vide passe à l’outil Déplacement.
- [x] Propriétés du plan actif avec formats prédéfinis, largeur, hauteur, position et fond. Le contenu
      suit les changements de position.
- [x] Plan de montage entre les plans de travail. Les calques libres et la partie couverte par un ancien
      arrière-plan restent visibles (#5712, #9549, #17309).
- [x] Passe-transmission des plans de travail en 8, 16 et 32 bits. Le fond est peint une seule fois
      sous les calques du plan et les réglages restent dans son rectangle (#9329).
- [x] Surveillance des objets dynamiques liés (#18180). Taille et date vérifiées en arrière-plan toutes les
      deux secondes dans le document actif et au retour dans l'onglet ou l'application. Un état d'historique
      par fichier pour toutes ses copies, commun aux vues. Un fichier modifié pendant la fermeture est
      signalé à la réouverture et garde les pixels enregistrés jusqu'à la mise à jour. Un fichier absent ou
      illisible conserve la dernière image et l'annulation tient jusqu'à la prochaine modification.
- [x] Réimporter des formes ou des dégradés (#10640). En cas de doublon, nouveau groupe numéroté
      par défaut, remplacement ou annulation. Une erreur de lecture laisse les groupes intacts.
      Un remplacement conserve les formes intégrées et détache les références des autres outils.
- [x] Fichier › Ouvrir et glisser-déposer des bibliothèques Photoshop dans le panneau correspondant.
      Formes (`.abr`) avec sélection de la première, dégradés (`.grd`), styles (`.asl`), motifs (`.pat`) et
      nuances (`.aco`, `.act`, `.ase`). Un dépôt mixte garde le cadre visé pour l'image.
- [x] Dépôt de fichiers sur le canevas (#4833, #12806). Placement dans la vue visée, dans l'ordre reçu,
      avec le cadre sous le pointeur comme cible même en vue tournée. Un dépôt distinct valide la
      transformation précédente. Hors canevas, ouverture en documents séparés dans l'ordre naturel des noms.
- [x] Dépôt d'un PDF multipage (#13136). Un calque par page de la plage choisie, dans l'ordre et dans
      la limite de 16 pages. Chaque objet dynamique ne garde que sa page. Échap passe à la suivante.
      Un cadre et la commande Importer et incorporer reçoivent l'ensemble en une seule image.
- [x] Importer et incorporer plusieurs fichiers (#14107). Lecture dans l'ordre choisi, un calque et une
      transformation par fichier. Échap passe au suivant sans état à rétablir. Le placement et sa
      transformation s'annulent ensemble. Un changement de document suspend la série. Elle laisse intact
      un cadre actif et se poursuit après une erreur de lecture. Importer et lier reste limité à un fichier.
- [x] Préférences › Général, placement (#8492). Redimensionner et Toujours créer des objets dynamiques
      sont actifs par défaut. Ignorer la transformation est décoché. Les liens et les images de cadres
      restent des objets dynamiques. Une petite image incorporée tient à 100 % dans le cadre. Une image
      liée ou trop grande le couvre, sauf si le redimensionnement est désactivé.
- [x] Nuages, Nuages par différence et Fibres suivent le cadre du contenu placé sur un objet dynamique.
      Le motif se déplace avec lui, même hors de la page. Fibres et Onde conservent le motif choisi avec
      « Randomiser » à la réouverture et dans Dernier filtre. Annuler préserve le dernier filtre validé.
- [x] Dispersion sur objet dynamique (#7423). Les réglages et la carte incorporée sont conservés dans le
      fichier Imagine. La boîte peut reprendre ou remplacer la carte. Comme dans PhotoCraft, l’incorporation
      garde deux couches de 8 bits et accepte jusqu’à 16 777 216 pixels.
- [x] Outil Image (règles de PhotoCraft). L’image devient un objet dynamique sauf si le calque est vide.
      Convertir en cadre donne à un texte un cadre rectangulaire. La vue, Propriétés et les deux vignettes de
      Calques permettent de cibler le cadre, son image ou les deux. Le masque de fusion reste distinct.
      Le nom « Cadre Rouge » suit la traduction d’Imagine, sans vérification sur un Photoshop français.
- [x] Pinceau mélangeur (PhotoCraft). Alt + clic charge l'image sous la forme ou la seule couleur du point
      avec « Charger uniquement les couleurs unies ». La vignette montre la charge du prochain trait, y compris
      le prélèvement de 64 × 64 pixels et sa transparence. Elle suit le nettoyage et la couleur de premier plan.
- [x] Sélection rapide (PhotoCraft). Le trait s'affiche pendant le geste et la coupe se fait au relâchement.
      Angle, Échantillonner tous les calques, Améliorer le contour, Sélectionner le sujet. Alt soustrait et
      marque le curseur, sauf sans sélection. En mode Nouvelle sélection, cliquer à l'intérieur désélectionne
      et glisser à l'intérieur déplace le contour. Refus en couleurs indexées et en mode Bitmap.
- [x] Panneau Motifs : les motifs intégrés de PhotoCraft (Géométriques, Textures) et « Mes motifs » ; un clic
      choisit le motif des outils et de Remplir
- [x] Le panneau Motifs renomme (F2), supprime (Suppr, avec confirmation), importe et exporte une sélection
      de motifs Photoshop `.pat`. Une nouvelle importation actualise le même identifiant, même après renommage.
      La bibliothèque retrouve les motifs, leur précision et leur palette entre les sessions.
- [x] Le panneau Motifs propose une grille et une liste avec les noms. Les vignettes sont réglables de
      20 à 96 px. La sélection multiple et les groupes ouverts sont conservés au changement de vue.
- [x] Panneau Couches : Nouvelle couche… et Alt + clic sur « Créer une couche » ouvrent la boîte Nouvelle couche (nom, La
      couleur indique, couleur, opacité ; PhotoCraft #11451) ; une couche alpha se glisse pour changer l'ordre (« Ordre des
      couches », la cible suit) ou sur un bouton du bas (Supprimer, Créer : une copie, Récupérer : la sélection)
- [x] Forme d'historique sur la couche alpha de même rang, le mode Masque et les masques de fusion.
      En RVB 8 bits, curseur interdit si la source ne contient pas la couche correspondante (#19628).
- [x] Gomme magique, Gomme d'arrière-plan et Remplacement de couleur sur les masques, la couche alpha
      ou le mode Masque (#19627, #20162, #17784, #18097). Le curseur suit la cible et la profondeur.
      Par précaution, la Gomme magique laisse également intacts les pixels du calque sous la couche ciblée.
- [x] Panneau Couches, aperçu pendant la peinture sur une ou plusieurs couches de couleur.
      Le composite respecte les couches ciblées et conserve la transparence, en 8, 16 et 32 bits.
- [x] Panneau Propriétés (règles de PhotoCraft) : Document (Zone de travail, orientation, Règles et grilles, Repères),
      calque (Transformer L/H liés, X, Y ; Aligner et répartir ; Actions rapides), masque (Affiner, boutons du masque),
      Aspect d'un calque de forme (fond, contour, épaisseur, type, alignement, extrémités, angles)
- [x] Propriétés conserve ses champs et le défilement pendant le glissement d’une valeur. Les dimensions
      du texte se mettent à jour en direct. La barre d’options et la barre contextuelle affichent le corps
      en entier, décimales et unité comprises. Le contour d’une forme reste réglable jusqu’au relâchement
      ou à Échap. Les icônes de répartition restent en place et les actions rapides passent sur une colonne
      quand la largeur manque.
- [x] Propriétés affiche le nom et le type de la cible. Les sections se replient séparément et gardent
      leur état en changeant de calque. Les commandes des 16 calques de réglage tiennent dans le panneau
      à 315 px de large, y compris Courbes, Balance des couleurs et Correspondance de couleurs.
- [x] Un calque de texte propose Caractère, Paragraphe et Options de texte (lissage et orientation).
      Les champs suivent le point d’insertion, la sélection de caractères ou les calques de texte choisis.
      Pendant la saisie d’un masque de texte, Propriétés garde le calque actif pour cible (#12078).
- [x] Document propose les dimensions liées et les unités des règles. Comme dans PhotoCraft, X et Y de la
      zone de travail restent fixes et le remplissage est grisé en présence d’un arrière-plan.
- [x] Transformer affiche les limites communes de plusieurs calques (#17862) ou les composants choisis
      avec Sélection de tracé (#13296). L et H se lient, X et Y déplacent la cible. La barre d’état signale
      les dimensions nulles qu’une mise à l’échelle ne peut pas modifier. Combiner les formes
      et Aligner et répartir restent accessibles en sélection multiple, y compris sur l’arrière-plan.
- [x] Propriétés regroupe les rayons du rectangle, les pointes de flèche du trait et le contour du cadre
      avec leurs formes respectives. Les commandes des dégradés et des masques tiennent en largeur réduite.
- [x] Panneau Informations : couleur sous le pointeur dans le mode du document (CMJN et Lab par les profils), X et Y, L et H de la sélection, « Doc »,
      échantillons de couleur
- [x] Panneau Navigation : vignette, cadre rouge de la vue (clic ou glisser pour déplacer), champ et curseur du
      zoom, boutons zoom arrière et avant
- [x] Panneau Histogramme : couches du mode du document, source, statistiques, niveau
      survolé ou plage glissée ; la sélection limite les pixels comptés
- [x] Formes (Fenêtre › Formes) : taille, groupe « Formes générales » (paires Rond flou / Rond dur de Photoshop, puis
      les formes rondes de PhotoCraft), vignette de la pointe et du trait ; un clic choisit la forme de l'outil
      actif (taille gardée pour les formes rondes, mode, opacité, flux et pression de la barre d'options gardés :
      règle de PhotoCraft) ; bouton Paramètres de forme
- [x] Formes et sélecteur de la barre d’options, menu d’import et d’export des formes sélectionnées en `.abr` ; voir #25008.
- [x] Sélecteur de formes prédéfinies de la barre d'options : Taille, Dureté, puis la liste des formes
- [x] Paramètres de forme (`F5`, et le bouton de la barre d'options des outils de peinture) : rangé avec Formes
      dans la colonne d'icônes ; sections Forme de la pointe (taille, retournements, angle, arrondi, dureté, pas),
      Dynamique de forme, Diffusion, Dynamique de la couleur, Transfert, Bruit, Bords humides, Aérographe,
      Lissage (la case coupe le lissage de la barre d'options), avec aperçu du trait ; règles de PhotoCraft
      (crates/paint : dynamics.rs, rng.rs, render.rs). Le curseur suit l'angle et l'arrondi
- [x] Lissage du trait (barre d'options du pinceau, du crayon, de la gomme, du tampon de motif et du pinceau
      mélangeur) et ses options : Mode Corde tendue, Rattrapage du trait, Rattrapage à la fin du trait, Ajuster
      pour le zoom ; 10 % par défaut (gomme : 0 %) ; retard dans le temps, corde dessinée ; règles et mesures de
      PhotoCraft (dynamics.rs, Smoother)
- [x] Aérographe (bouton de la barre d'options du pinceau, de la gomme, du tampon de motif et du tampon de
      duplication ; case Aérographe du panneau Paramètres de forme) : deux tampons au clic, puis 10 par
      seconde pointeur immobile (règle de PhotoCraft)
- [x] Symétrie de peinture (papillon de la barre d'options du pinceau, du crayon et de la gomme) : Verticale,
      Horizontale, Double axe, Diagonale, Radiale et Mandala (nombre de segments demandé), axes dessinés sur
      l'image, une seule couverture pour le trait et ses copies ; géométrie de PhotoCraft (symmetry.rs)
- [x] Pointes échantillonnées (Edition › Définir une forme prédéfinie…) : la sélection, ou tout le document, de
      l'image fusionnée devient une pointe (noir = pleine peinture, blanc ou transparent = aucune ; recadrée, 5000 px
      au plus), à la fin de la liste du panneau Formes, gardée d'une séance à l'autre, choisie pour l'outil ; la pointe
      suit la taille, l'angle, l'arrondi et les retournements (règles de PhotoCraft, sampled_brush)
- [x] Réglages des outils gardés d'un lancement à l'autre (comme Photoshop) : outil actif, couleurs de premier plan et
      d'arrière-plan, formes des outils de peinture et de retouche (avec pointe et dynamiques), mode de la gomme,
      options du tampon, du pot de peinture, de la baguette et du recadrage
- [x] Outils prédéfinis (Fenêtre › Outils prédéfinis, sélecteur en tête de la barre d'options) : créer (Nom, « Inclure
      la couleur » pour les outils qui peignent), choisir, renommer (double-clic), supprimer, « Outil actif seulement »,
      gardés d'une séance à l'autre ; même modèle que PhotoCraft (presets/tools.rs : outil, options, couleur)
- [x] Outils prédéfinis. Une nouvelle bibliothèque reprend les 21 préréglages de PhotoCraft dans leur ordre
      d'origine. Chacun ne modifie que les options qu'il contient. Une liste enregistrée, même vide, est conservée.
- [x] Outils prédéfinis. Convertir en forme prédéfinie conserve les réglages présents et la couleur éventuelle.
      La conversion groupée traite les huit outils compatibles de PhotoCraft, numérote les doublons et peut
      retirer les seuls originaux convertis après confirmation. La case garde le dernier choix validé de la séance.
- [x] Outils prédéfinis. Charger, enregistrer et remplacer des jeux PhotoCraft (`.pcpresets`), rétablir les
      21 outils de départ ou les ajouter à la bibliothèque, retrouver les 100 derniers jeux enregistrés dans le
      menu. La bibliothèque accepte 1 000 outils, la lecture est limitée à 16 Mio par fichier. Les réglages
      importés qui ne sont pas modifiables dans Imagine sont conservés à la réécriture du jeu.
- [x] Outils prédéfinis. Jeux « Formats d'impression » (cinq sélections à 300 ppp, cinq recadrages
      à la résolution du document) et « Tailles de texte » (16 combinaisons). En taille fixe, le clic droit
      sur la largeur ou la hauteur de la sélection change son unité indépendamment de l'autre axe.
- [x] Panneau Touches de modification (Fenêtre) : Maj, Ctrl et Alt restent enfoncés tant que leur bouton est coché, pour
      les clics, traits et la molette sur l'image (comme PhotoCraft : touches verrouillées)
- [x] Menus du clic droit : panneau Calques (ligne d'un calque, d'un groupe, de plusieurs calques, vignette,
      masque, masque vectoriel, effets, zone vide ; ordre relevé par PhotoCraft, couleurs du calque en bas), image
      (outils de sélection avec ou sans sélection, Déplacement : calques sous le pointeur, Zoom et Main,
      Recadrage, transformation en cours ; outils de peinture : sélecteur de formes prédéfinies), onglet du document,
      panneaux Historique (avancer, reculer, nouveau document, nouvel instantané, supprimer, effacer l'historique),
      Couches et Tracés
- [x] Panneau Historique : instantanés (instantané d'ouverture nommé d'après le document, #12845 ; bouton « Créer un
      instantané », Alt + clic ou option pour la boîte « Nouvel instantané » : Nom, De : Document entier, Calques
      fusionnés, Calque actif ; clic : le document y revient en un nouvel état nommé d'après lui ; double-clic :
      renommer ; corbeille ou Supprimer), colonne de la source de la Forme d'historique, boutons du bas (nouveau
      document, nouvel instantané, supprimer), menu du panneau dans l'ordre de PhotoCraft avec « Options d'historique… »
      (premier instantané automatique, instantané à chaque enregistrement nommé avec l'heure, boîte Nouvel instantané
      par défaut)
- [x] Vignettes des instantanés du panneau Historique (#6087). Les lignes visibles montrent le
      contenu enregistré sur 32 points. Un changement de document écarte les anciennes vignettes.
- [x] Annuler « Effacer l’historique » rend les états précédents et suivants et la source de la Forme
      d’historique, y compris un état gardé uniquement comme source (#12844). Une modification ou une
      purge abandonne les états mis de côté.
- [x] Double-clic sur la vignette d'un calque de texte, ou sur un texte avec l'outil Déplacement : saisie du texte
- [x] Barres de défilement de la fenêtre du document (grisées quand l'image tient dans la vue)
- [x] Nouveau calque : boîte de dialogue de Photoshop (Calque › Nouveau › Calque…, Alt + clic sur « Créer un
      calque ») : nom, masque d'écrêtage, couleur, mode, opacité, remplissage par la couleur neutre du mode
- [x] Couleurs des calques : les douze de Photoshop, clic droit sur l'œil (calques sélectionnés), dans les
      boîtes Nouveau calque et Nouveau groupe ; fond de la colonne de l'œil ; enregistrées dans le fichier
- [x] Nouveau document : boîte de Photoshop (catégories et préréglages, récents et presse-papiers, nom,
      largeur et hauteur dans six unités, orientation, résolution, contenu de l'arrière-plan) ; résolution du
      document enregistrée dans le fichier
- [x] Nouveau document : mode, profondeur et profil colorimétrique
- [x] Nouveau document. Enregistrer, renommer et supprimer jusqu'à 256 préréglages. Le volet de saisie garde
      le nom du document. Les 20 créations récentes et les préréglages reprennent aussi les unités, le mode,
      la profondeur, le profil et le fond. Les anciens formats récents restent lisibles.
- [x] Nouveau document. Le plan de travail contient un calque vide et porte le fond choisi. Les formats Web
      et Mobile activent la case. Les options avancées proposent les formats de pixels du menu Affichage.
      L'ajustement à l'écran des images, calques et plans tient compte de la largeur corrigée des pixels.
- [x] Nouveau document. Les six catégories de PhotoCraft réunissent 44 formats. La boîte démarre sur
      Récents, à 1 920 × 1 080 px et 72 ppp au premier lancement. Les dimensions nominales des papiers
      A, B, C et DL sont conservées lors des changements d'unité, d'orientation et de résolution.
- [x] Calque « Arrière-plan » verrouillé comme dans Photoshop : seul calque d'un nouveau document blanc et
      d'une image opaque ouverte, toujours en bas, pixels transparents et position verrouillés ; la gomme et Effacer posent la couleur d'arrière-plan ; ce que la zone de travail, le
      recadrage ou la rotation ajoutent prend une couleur ; un clic sur le cadenas ou un double-clic le change
      en calque ; comme dans PhotoCraft, ajouter un masque, valider une transformation (manuelle, rotation,
      symétrie) ou changer son opacité ou son mode de fusion le change d'abord en « Calque 0 »
- [x] Pression du stylet sur l'opacité (bouton de la barre d'options des outils de peinture et du tampon) : elle
      remplace le pilotage et le minimum de l'opacité du Transfert (règle et mesures de PhotoCraft)
- [x] Les tests d'interface et les captures de `ui_test` utilisent le thème sombre d'Imagine dès la première fenêtre.
- [x] Les flèches de la barre d'options donnent accès aux réglages des pinceaux, de la Forme d'historique
      artistique et des outils de retouche même quand la fenêtre est étroite.
- [x] Champ de zoom modifiable dans la barre d'état, menu des informations du document (Tailles du document,
      Profil, Dimensions, Échelle de mesure, Tailles du disque de travail, Efficacité, Durée, Outil actif,
      Progression de l'enregistrement, Nombre de calques ; choix gardé)
- [x] Documents côte à côte et flottants (menu Fenêtre › Disposition)
- [x] Outils de sélection : glisser à l'intérieur de la sélection (mode Nouvelle sélection) ou flèches pour
      déplacer son contour ; barre d'espace pendant le tracé pour déplacer le rectangle, l'ellipse ou la forme
- [x] Outils de sélection : Alt au relâchement du lasso pour passer au lasso polygonal (relâcher Alt ferme la
      sélection) ; rangée et colonne d'un pixel qui suivent le pointeur jusqu'au relâchement
- [x] Outils de sélection : « Sélectionner et masquer… » de la barre d'options ouvre l'espace de travail, même sans
      sélection (PhotoCraft)
- [x] Remplir : contenu « Historique » (et Ctrl + Alt + Retour arrière) d'après la source de la Forme d'historique, calque,
      masque ou couche alpha ; un calque que la source n'a pas y est transparent, l'arrière-plan blanc (#17465) ; grisé
      sans source de la taille, du mode et de la profondeur du document (#17464)
- [x] Dégradé : sélecteur de dégradés prédéfinis dans la barre d'options, arrêts de couleur et d'opacité,
      « Transparence », « Méthode » (Perceptuelle, Linéaire, Classique, Lisse, Bandes ; Lisse par défaut, cuite à
      Lissage 100 % comme le tracé de PhotoCraft)
- [x] Éditeur de dégradé (clic sur l'aperçu de l'outil Dégradé, de la Courbe de transfert, du remplissage en
      dégradé et de l'incrustation de dégradé) : paramètres prédéfinis, nom, lissage, arrêts de couleur et
      d'opacité, milieux, groupe Arrêts ; méthodes Perceptive, Linéaire, Classique et Lisse (cuisson de PhotoCraft)
- [x] Afficher › Extras (Ctrl+H) pour masquer le contour de la sélection

### Étapes de la mise en place

- [x] Format natif à calques `.imagine`
- [x] Calques avec position et limites propres (plus grands ou plus petits que le document), outil Déplacement
- [x] Sélections : rectangle, ellipse, lasso ; tout sélectionner, désélectionner, intervertir ; contour animé
- [x] Les outils de peinture respectent la sélection
- [x] Copier, couper, coller, coller sur un nouveau calque ; presse-papiers du système
- [x] Remplir, pot de peinture, dégradé
- [x] Recadrage (outil et Image › Recadrer) ; taille de l'image ; taille de la zone de travail ; rotation et
      symétrie de l'image et du calque ; rogner ; tout faire apparaître
- [x] Transformation manuelle d'un calque ou de la sélection (échelle, rotation, inclinaison, déplacement)
- [x] Transformation manuelle et Déformation gardent leurs réglages accessibles par les flèches de la barre
      d'options quand la fenêtre est étroite ou que la police prend plus de place.
- [x] Masques de fusion : menu Calque › Masque de fusion, bouton du panneau Calques, vignette (cible des outils,
      Maj + clic, lien, Ctrl + clic), pinceau, gomme, remplissages et dégradé sur le masque, suivi dans la
      géométrie et le format `.imagine`
- [x] Groupes de calques (passe-transmission ou isolés, masque, opacité, ouverts ou fermés dans le panneau,
      dépôt au centre du groupe même fermé ou vide, Alt pour copier), verrouillages (pixels transparents, pixels de
      l'image, position, tout), sélection de plusieurs calques (Ctrl + clic, Maj + clic) pour associer, fusionner,
      supprimer, déplacer
- [x] Fichiers récents (Fichier › Ouvrir les fichiers récents), préférences (boîte à pages de Photoshop :
      info-bulles, zoom à la molette, réduction automatique des panneaux d'icônes, longueur de la liste des
      fichiers récents, états d'historique,
      processeur graphique, réinitialisation), raccourcis modifiables (Edition › Raccourcis clavier…)
- [x] Fusion des calques sur plusieurs cœurs (tuiles de l'affichage)
- [x] Versions réduites de l'image (mipmaps) pour un zoom arrière net et rapide sur les grandes images
- [x] Empaquetage : icône (papillon), fichier `.desktop`, type MIME `.imagine`, métadonnées AppStream,
      règles d'installation CMake, PKGBUILD (`packaging/arch`, construction sans réseau)

## Moteur

- [x] Profondeurs 16 bits et 32 bits flottant par couche
- [x] Modes : niveaux de gris, CMJN, Lab, couleurs indexées, bitmap, bichromie, multicouche
- [x] Gestion des couleurs ICC (LittleCMS) : profil du document, de l'écran, conversion, épreuvage à l'écran
- [x] Calcul dans le mode et la profondeur du document (compositeur, fusion de calques, réglages, transformations,
      remplissages, dégradé, pinceau, gomme, flous), vérifié contre PhotoCraft
- [x] Filtres (menus Filtre, Galerie de filtres, Galerie d'effets de flou, Fluidité, Correction de l'objectif) sur les
      valeurs exactes du document, avec les règles de PhotoCraft par mode : encres lues en clarté (Minimum, Maximum,
      Solarisation, Tracé des contours, Courbes de niveau, Personnalisé, Demi-teintes), RVB pour l'Estampage, TSL/TSI, NTSC,
      les rendus et la Galerie, luminance commune pour Facettes, Diffusion et Soufflerie ; sans borne en 32 bits. Écarts :
      les couleurs de premier plan et d'arrière-plan passent en lumière linéaire en 32 bits, et les faces sombres de
      l'Extrusion ne touchent que la clarté en Lab (PhotoCraft prend les valeurs sRVB telles quelles et atténue aussi a et
      b). La carte de Dispersion garde ses 16 bits
- [x] Outils de retouche sur les valeurs exactes du document (16 et 32 bits, CMJN, Lab, gris ; règles de PhotoCraft) :
      Goutte d'eau, Netteté, Doigt, Densité, Éponge, Remplacement de couleur, Gomme d'arrière-plan, tampons, formes
      d'historique, Pinceau mélangeur, Correcteur, Correcteur localisé, Pièce, Déplacement selon le contenu, Retirer, Yeux
      rouges, Remplir d'après le contenu. Refus selon le mode et la profondeur repris de PhotoCraft (couleurs indexées,
      Bitmap, état d'historique d'un autre mode ou d'une autre profondeur). Écarts : les modes de la Netteté et du Doigt
      s'appliquent dans tous les formats (PhotoCraft revient à Normal hors du RVB 8 bits) ; la forme d'historique
      artistique donne toujours le même texte de refus en 16 bits
- [x] Copier, Copier avec fusion et Coller (même entre documents : mêmes valeurs si le format est le même, sinon par le RVB
      sans passer par 8 bits ; les autres logiciels reçoivent l'image 8 bits), Échelle basée sur le contenu (coutures sur les
      couches du document ; aperçu en 8 bits), commandes Cache, sur les valeurs exactes du document
- [x] Motif pris dans un document 16 ou 32 bits, CMJN, Lab ou gris : ses valeurs servent à Remplir, au Pot de peinture, au
      Tampon de motif, au Correcteur et à la Pièce, aux calques de remplissage et aux effets (gardées dans `.imagine`, et en
      PSD dans leur mode et leur profondeur : Patt, Pat2 ou Pat3) ; un motif en couleur prend le gris du profil dans un
      document en gris 8 ou 16 bits (PhotoCraft) ; le Tampon de motif accepte en couleurs indexées un motif de même palette
- [x] Texte dans le format du document (couleur exacte, couverture en 16 bits) ; formes et effets de calque : calculés en
      flottant
- [x] Objets dynamiques : le contenu garde le mode, la profondeur et le profil du document (il repartait en RVB 8 bits) ;
      rendu, modes d'empilement, Importer, Convertir en calques et Ouvrir en tant qu'objet dynamique sur les valeurs
      exactes ; en 32 bits, statistiques d'empilement de PhotoCraft ; Chargement des fichiers dans une pile : mode,
      profondeur et profil du fichier du bas, 16 bits si un fichier l'est
- [x] Modules externes WebAssembly : ils reçoivent les couches du document (CMJN, Lab, gris, 16 et 32 bits), une seule pour un
      masque ou une couche alpha, comme dans PhotoCraft ; avec `imagineLayerCopy`, du RVB dans tous les modes
- [x] Masques de fusion, masques filtrants, couches alpha et de ton direct à la profondeur du document (16 et 32 bits) :
      fusion, peinture, filtres, transformations, conversions, Appliquer une image et Opérations, `.imagine`, PSD, TIFF. La
      sélection reste en 8 bits à toute profondeur, comme dans PhotoCraft
- [x] Les 27 modes de fusion de Photoshop (fondu, densité linéaire +, couleur plus foncée et plus claire, lumière
      vive, linéaire et ponctuelle, mélange maximal, soustraction, division, teinte, saturation, couleur,
      luminosité ajoutés aux 13 premiers)
- [x] Crayon (bord net, tampons sur la grille des pixels, effacement automatique) et modes de la gomme (pinceau,
      crayon, pavé de 16 pixels d'écran), règles de PhotoCraft
- [x] Pot de peinture : règle de correspondance de PhotoCraft (couleur non prémultipliée, alpha à part ; écart
      des demi-paires de couches mesuré sur Photoshop)
- [x] Modes des outils de peinture comme Photoshop : pinceau, pot de peinture et Remplir avec « Derrière » et
      « Effacer », dégradé avec « Derrière » ; grisés sans transparence (arrière-plan, masque, pixels transparents
      verrouillés), et sur un masque les modes de couleur (règle de PhotoCraft)
- [x] Opacité de fond (Fond du panneau Calques) : multipliée à l'opacité, sauf pour les huit modes spéciaux
      dont elle change le mélange (règle de PhotoCraft) ; enregistrée dans `.imagine`
- [x] Options de fusion avancées (règles de PhotoCraft) : couches R, V, B, masquage (aucun, faible, fort),
      fusion conditionnelle (Gris, Rouge, Vert, Bleu, curseurs scindés par Alt), « Fusionner les effets
      intérieurs en tant que groupe », « Fusionner les calques écrêtés en groupe », « Les calques transparents
      définissent la forme », « Le masque de fusion / vectoriel masque les effets » ; enregistrées dans
      `.imagine`, copiées avec le style de calque
- [x] Masques d'écrêtage (Ctrl+Alt+G, Alt + clic sur la ligne entre deux calques, case « Utiliser le calque
      précédent… » des boîtes « Nouveau calque », un calque de réglage peut servir de base ; base fusionnée à part avec ses calques
      écrêtés, posée avec son opacité et son mode ; réglages écrêtés sur la base seule ; règle de PhotoCraft)
- [x] Masques vectoriels
- [x] Masque de fusion à l'affichage (Photoshop) : seul en gris (Alt + clic sur sa vignette, il devient la cible),
      en surimpression (touche « \ », Alt + Maj + clic) ; « Options du masque de fusion… » (couleur et opacité, une
      seule pour le document, gardées dans le fichier et reprises par les nouveaux documents : règle de PhotoCraft) ;
      couche provisoire « <calque> Masque » du panneau Couches, en italique après les couleurs (œil : surimpression ;
      clic : cible ; Ctrl + clic : sélection ; double-clic sur la vignette : options ; Dupliquer en fait une couche
      alpha ; Supprimer supprime le masque : règles de PhotoCraft)
- [x] Transformation et masque (règles de PhotoCraft) : un masque délié ciblé se transforme seul (Ctrl+T, perspective,
      déformation) ; un masque lié suit son calque même ciblé ; avec une sélection, seule sa partie sélectionnée
      bouge et la place quittée prend la valeur hors du masque ; l'aperçu montre les pixels à travers le masque lié
- [x] Densité et contour progressif des masques de fusion et des masques vectoriels (panneau Propriétés, non
      destructifs ; densité puis flou
      à trois passes de boîte étendue de variance exacte σ² = f² + min(f, 1)/6, le masque continuant au-delà de la
      zone de travail : règles de PhotoCraft, rampe de Photoshop à 2 niveaux près ; enregistrés dans .imagine)
- [x] Calques de réglage : les 16 de Photoshop (menu Calque › Nouveau calque de réglage et bouton du panneau
      Calques), appliqués à ce qui est dessous dans la fusion (masque, opacité, mode ; enfermés dans un groupe
      isolé), réglés en direct dans le panneau Propriétés comme dans Photoshop (pas de boîte : une pause inscrit
      « Modifier le calque … » dans l'historique ; histogrammes de l'image du dessous ; rangée du bas : écrêter,
      état précédent maintenu, valeurs par défaut, visibilité, supprimer), fusionnés vers le bas, enregistrés
      dans `.imagine` ; Ctrl+T, les rotations et symétries transforment leur masque (règle de PhotoCraft)
- [x] Calques de remplissage Couleur unie et Dégradé (géométrie du dégradé de PhotoCraft : angle, échelle,
      cinq styles, « Aligner sur le calque », extrémités calées sur les pixels), pixellisation
- [x] Calque de remplissage Motif (motif, échelle ; enregistré dans le fichier)
- [x] Styles de calque : ombre portée, ombre interne, lueurs externe et interne, biseau et estampage, satin,
      incrustations couleur, dégradé et motif, contour (formules de PhotoCraft, mesurées sur Photoshop) ; éclairage
      global ; boîte Style de calque ; « fx » et liste des effets dans le panneau Calques ; enregistrés dans le fichier
- [x] Style de calque. Déplacer Grossi ou Taille dans Ombre portée et Lueur externe conserve
      les champs et le défilement du panneau Propriétés pendant l’aperçu.
- [x] Objets dynamiques incorporés et liés : contenu partagé par les copies, transformations sans perte (suite
      d'homographies et de déformations reprise depuis le contenu), mode d'empilement, enregistrés dans le fichier
      (contenu écrit une fois pour toutes ses copies)
- [x] Filtres dynamiques : un filtre du menu Filtre sur un objet dynamique s'ajoute à ses filtres, refaits à chaque
      rendu ; réglages de la boîte gardés (et graine, couleurs), masque filtrant (blanc, ou d'après la sélection),
      options de fusion, filtres masqués ; enregistrés dans le fichier, calcul reconstruit à l'ouverture
- [x] Couches alpha et panneau Couches (RVB, Rouge, Vert, Bleu, couches alpha ; Ctrl+2 à Ctrl+9) ; affichage
      d'une couche seule ou en surimpression ; peinture dans une couche ; enregistrées dans le fichier
- [x] Couches de ton direct (Nouvelle couche de ton direct…, Fusionner la couche de ton direct), Diviser et Fusionner les couches
- [x] Atténuer après un filtre, un réglage, un remplissage ou un trait, y compris sur un masque de fusion,
      une couche alpha ou en mode Masque (#7382, #13803). Une deuxième atténuation remplace la première (#13804).
      Changer la visibilité d'un autre calque garde la commande disponible (#13805). Négatif sur un masque
      uniforme, décalé ou partiellement sélectionné aux trois profondeurs.
- [x] Alt + Annuler dans Atténuer rétablit les valeurs d'ouverture après un changement d'opacité,
      ou 100 % en mode Normal si seul le mode a changé (#13812, #15104).
- [x] Taille d'impression. Préférences › Unités et règles propose les résolutions d'impression et d'écran
      de 1 à 10 000 ppp. Taille d'impression prend la partie entière des ppp de l'écran. Taille réelle
      se sert des dimensions physiques du moniteur, puis de la préférence si elles manquent. Nouveau
      document applique les résolutions aux formats fournis et au presse-papiers.
- [x] Plage de couleurs. La pipette agit dès l'ouverture sur l'image ou la vignette avec Maj pour ajouter
      et Alt pour soustraire. Niveaux de gris, Cache noir, Cache blanc et Masque montrent la sélection sur
      l'image sans modifier les couleurs prélevées. Les deux aperçus respectent la sélection existante.
- [x] Plage de couleurs. Une limite pour les tons clairs ou foncés, deux pour les tons moyens, de 0 à 255.
      La tolérance des tons, de 0 à 100 %, est indépendante de la tolérance des couleurs prélevées et des
      tons chair. Couleurs non imprimables utilise le profil du document et le format d'épreuve de la vue.
- [x] Plage de couleurs. Le compteur, Effacer les échantillons et les signes de la pipette suivent les
      clics et les touches Maj et Alt. Ctrl maintenu inverse temporairement la vue de la vignette. La
      tolérance recalcule les ajouts et retraits dans leur ordre, sans ajouter le premier plan au premier
      prélèvement avec Maj.
- [x] Plage de couleurs. La pipette et les deux aperçus suivent le profil du composite, y compris
      l'espace de travail d'un document sans profil. Seuls les documents 8 bits passent par la grille
      Lab 8 bits. Les autres gardent les valeurs du composite flottant. Calcul par tuiles dans la sélection.
- [x] Dispersion. La commande demande le fichier après OK. Une carte prise parmi les documents ouverts
      permet l'aperçu direct. Le lecteur de documents accepte aussi les PSD et PSB et la carte garde sa
      profondeur. Annuler l'une ou l'autre étape ne modifie ni l'image ni le dernier filtre.
- [x] Flou de l'objectif. Un clic sur l'aperçu de l'image règle la distance focale d'après la transparence
      d'origine, le masque de fusion ou une couche alpha, avec Inverser. Plus rapide réduit l'aperçu au-delà
      de cinq mégapixels si le zoom le permet. Plus précis, OK et Dernier filtre gardent la pleine résolution.
- [x] Déformation de perspective. En Disposition, les poignées rondes déplacent les arêtes en gardant les
      coins liés. Page précédente et Page suivante parcourent les coins des plans. Les flèches déplacent le
      coin, l'arête ou le plan choisi de 1 px ou de 10 avec Maj, dans le sens de la vue. Échap ou Annuler
      pendant un glisser reprend le geste seul.
- [x] Déformation de la marionnette. H masque les épingles. L'angle automatique suit la rotation du triangle
      sous l'épingle, y compris au début d'une rotation avec Alt. Inser pose une épingle. Page précédente et
      suivante, Début, Fin, Ctrl+A et les flèches permettent de choisir et de déplacer les épingles. La pose
      et son glisser forment un seul geste annulable, Échap le reprend sans quitter la déformation.
- [x] Menu des épingles de la marionnette (#16734). Le clic droit sur le maillage propose la pose.
      Sur une épingle, la rotation automatique et la profondeur s'appliquent à elle seule et Supprimer
      au groupe choisi. Les deux menus proposent la sélection ou la suppression de toutes les épingles
      et l'affichage du maillage.
- [x] Galerie de filtres. Découpage suit les contours communs aux zones, place les sommets d'après
      les pixels mélangés du bord, conserve les angles vifs et simplifie les polygones selon Simplicité
      et Fidélité. Le remplissage tient compte de la surface couverte dans chaque pixel.
- [x] Galerie d'effets de flou. Les poignées se règlent directement sur la vue, en tenant compte du
      zoom, de la rotation et de la sélection. Jusqu'à 64 épingles par flou de profondeur de champ,
      de diaphragme ou de rotation, chacune avec sa propre intensité. Anneaux, axes, arrondi, contour
      progressif, largeur et transition de la bande, orientation et points du tracé sont déplaçables.
      Les cinq effets cochés se cumulent. Dernier filtre et les actions enregistrées conservent les
      épingles. Sur un objet dynamique, elles suivent les limites du contenu avant filtrage et se
      modifient à nouveau après réouverture du fichier Imagine.
- [x] Eclairage. Jusqu’à 16 lumières indépendantes sur l’image, avec couleur et intensité. Le spot a
      une cible et un cône réglables, le point une portée et la lumière infinie un angle et une élévation.
      Texture avec relief inversable. Réglages conservés dans les actions et les filtres dynamiques.
- [x] Halo et Flou de forme dans les actions et sur un objet dynamique. Le centre du halo suit les limites
      du contenu avant filtrage. Le tracé de la forme est conservé dans le fichier Imagine même si
      la bibliothèque change. Sa vignette reste affichée pendant l’édition du filtre.
- [x] Flou de forme. Les neuf empreintes de PhotoCraft sont disponibles avec leurs vignettes.
      Forme personnalisée ouvre la bibliothèque. La convolution respecte l’orientation du tracé,
      les trous et la couverture partielle des contours. Les sommes de lignes sont réutilisées par bandes.
- [x] Transformer la sélection (#5297). Le contour animé suit la transformation du masque ou des pixels
      sélectionnés, y compris en perspective et en déformation. Les trous restent visibles. Le déplacement
      basé sur le contenu respecte aussi la visibilité des contours et anime la zone déplacée.
- [x] Mode Masque (#17492, #19852) : quitter le mode après avoir effacé toute la sélection avertit « Aucun
      pixel n'est sélectionné ». « Ne plus afficher » reste indépendant de la Baguette magique. Un clic ou
      dépôt sur la corbeille du panneau Couches rend la sélection. Une copie devient une couche alpha ordinaire
- [x] Tracés et calques de forme vectoriels (panneau Tracés, plumes, sélection de tracé, outils de forme, calques de
      forme, masques vectoriels)
- [x] Affichage par la carte graphique

## Portage de PhotoCraft 0.24.6

### Fusion HDR et statistiques

- [x] Fusion HDR Pro
- [x] Statistiques. Les onze modes reprennent les formules de PhotoCraft.

### Filtres, réglages et effets

- [x] Réglages comme filtres dynamiques : Image › Réglages sur un objet dynamique (sauf Virage HDR et Correspondance de la
      couleur, comme PhotoCraft) ; le réglage est gardé entier, sa boîte en repart quand on le modifie
- [x] Correspondance de couleurs : looks intégrés, `.3dl` (ligne Mesh, mise en forme), `.look` (UTF-16 compris), tables 1D
      (étalées sur 33³, refusées si la cuisson les décale), dossier des tables 3D (Préférences › Gestion des fichiers) ;
      le fichier chargé est rangé tel quel dans le PSD, dans son format (PhotoCraft)
- [x] Contour d'une forme par-dessus les effets internes (75500e3b19) : repeint après eux, sous l'effet Contour ; un calque
      fondu d'abord dans ce qui est dessous y fond aussi son contour dans son mode (#21901)
- [x] Dégradé dynamique (#12015) : un tracé pose un calque Dégradé (« Nouveau calque Dégradé », un état ; le calque de pixels
      vide actif seul, montré, sans masque ni verrou, le devient à sa place), un tracé ailleurs le redessine ; sur l'image,
      début et fin, arrêts de couleur et milieux, zones mesurées et bande d'ajout (#17496, #17497), Alt prélève dans l'arrêt
      choisi, arrêts de bout, arrachage à 100 px (#17498), Maj + glisser pour un nouveau calque, centre d'un radial qui
      déplace tout, anneau du radial, angulaire au centre des pixels, milieux de l'angulaire (#18677), Gauche et Droite qui
      tournent la ligne autour de son début (#18678 ; milieu choisi : décalé), Espace qui déplace la ligne, Échap, clic
      droit pendant le tracé, Suppr (arrêt, ou calque si un bout est choisi), double-clic : couleur de l'arrêt ; barre
      d'options (style, Inverser, Tramage) appliquée au calque choisi ; section Dégradé du panneau Propriétés (barre des
      arrêts, Style, Angle, Échelle 10 à 150 %, Inverser, Tramage, Aligner sur le calque, Réinitialiser l'alignement)
- [x] Dégradé dynamique (#19546) : barre des tâches sous la ligne, préréglages, style, inversion, sélection
      commune à l’image et aux Propriétés. Ligne des arrêts d’opacité, ajout, déplacement, retrait et réglage par
      le curseur de la barre. Un glissement donne un seul état d’historique.
- [x] Avec l’outil Dégradé, Entrée ouvre et referme le sélecteur au pointeur dans les deux modes (#17545).
      Les options restent accessibles dans une fenêtre étroite. Le cadran d’angle des Propriétés gère le glisser,
      Maj, les flèches, la molette, Page précédente et Page suivante.
- [x] Dégradé dynamique (#18676) : poignée du rapport elliptique des styles Radial et Losange, de 1 à 20.
      Les deux axes sont indépendants. Le rapport et les arrêts opaques intermédiaires sont conservés dans
      les fichiers Imagine, PSD et PSB.
- [x] Remplissage de motif : glisser le motif sur l'image pendant que sa boîte est ouverte (lié au calque, pas sur un
      calque verrouillé ; la molette passe à la vue)

### Peinture et retouche

- [x] Source de la Forme d'historique : un autre état ou un instantané que celui de l'ouverture
- [x] « Transformer en cas de dépôt » du Déplacement selon le contenu (PhotoCraft cam_transform) : échelle par axe
      (1 à 10 000 %, symétrie comprise) et rotation autour du centre de la zone, la sélection transformée avec le
      contenu et gardée là où il tombe ; boîte sur la pièce déposée (déplacer, poignées, pivoter hors de la boîte),
      aperçu calculé à part quand elle se repose ; Entrée, ✓ ou double-clic valident en un état, Échap, ⊘, Annuler ou un
      autre outil abandonnent tout le déplacement ; refus de PhotoCraft (zone de plus de 16 Mi pixels avant ou après la
      transformation, rien sur l'image)
- [x] Avertissement de pression dans Paramètres de forme : Crayon avec la pression pour la taille ou l'opacité, triangle
      devant la ligne Contrôle, Pression de la plume montrée et grisée, le réglage gardé ; minimums grisés selon PhotoCraft
- [x] « Derrière » et « Effacer » montrés « Normal » pour le Crayon sans transparence, le réglage gardé (#20490) ; alerte de
      symétrie du Pinceau mélangeur, une fois par session avec « Ne plus afficher », le trait peint sans symétrie (#17385,
      #21614). Écart : l'alerte vient au relâchement du premier trait (une boîte ouverte pendant l'appui prendrait le
      relâchement). Préférences › Général › « Réinitialiser toutes les boîtes d'avertissement » (après confirmation, comme
      PhotoCraft) oublie tous les « Ne plus afficher »

### Sélections, recadrage, tracés et transformations

- [x] Sélection d'objet et « Choisir un objet » du Pinceau de réglage (PhotoCraft). Aperçu après 120 ms au
      survol, repris au clic. Actualisation automatique ou manuelle, « Afficher tous les objets » (aussi en
      maintenant N), couleur, opacité, contour et modes d'affichage de l'incrustation
- [x] Tracés (PhotoCraft) : « Tracé de détourage… » (menu du panneau et clic droit des plumes ; Tracé : Aucun ou un tracé
      enregistré, Flèche 0 à 100 ; « Tracé de détourage » et « Effacer le tracé de détourage » dans l'historique ; en gras
      dans le panneau ; fichier natif ; ressource 2999 des PSD lue et écrite, gardée telle quelle tant qu'elle nomme le
      tracé, seule sa flèche récrite) ; « Créer un tracé de symétrie » et « Désactiver le tracé de symétrie » (clic droit
      d'une ligne du panneau, menu des plumes) : le trait se reflète par rapport au segment le plus proche du tracé aplati
      (12 segments par courbe, 1024 au plus), suit les retouches et le nouveau nom du tracé, s'arrête quand il est
      supprimé ; Transformation libre du tracé (Sélection de tracé ou directe, menu des plumes) : boîte sur les ancrages et
      tangentes, aperçu du tracé, torsion, perspective et déformation, rotations et symétries d'Édition › Transformation,
      un état « Transformer le tracé », même sur l'arrière-plan ; Suppr sur un segment cliqué avec la Sélection directe
      le retire seul (un sous-tracé fermé s'ouvre, un ouvert se coupe ; refus de PhotoCraft pour une autre opération que
      Combiner ou deux moitiés qui se chevauchent) ; la Sélection directe prise après la Plume tire les tangentes du
      dernier point (3d77d27f95)
- [x] Poignées des cadres et de leur contenu. Huit poignées, aperçu découpé par le cadre, Maj et Alt,
      validation au relâchement, annulation par Échap, déplacement aux flèches et cible dans Propriétés.
      Déformation Cylindre également faite.
- [x] Cadre du Mode masque montré par les commandes de transformation de l'outil Déplacement (8d6ded454f) ; propriétés vives du Trait (c07312973d, 9857e645c0, d66fda1f0b : L et H
      en longueur et épaisseur, angle en lecture seule, symétries) ; lignes angle et longueur du panneau Informations
      pendant la Règle (A, D ou D1/D2 du rapporteur, X/Y et L/H tirés de la mesure)
- [x] Placement hors cadre (#14102, #14103, #14105). Résolution physique de la source avant ajustement à
      la page. Centrage sur la partie visible si les deux axes sont coupés dans une vue sans rotation.
      Pour Importer et incorporer, priorité au rectangle de sélection à bords nets. Sa désélection
      s'annule avec le placement. Le calque importé se transforme en entier, même avec une autre sélection.
- [x] Demi-pixel à l'importation (#14114, 58e4597989). Les objets dynamiques liés ou incorporés conservent leur
      centre exact dans la transformation, à 100 % et après réduction. Seuls les pixels affichés sont arrondis.

### Calques, documents et panneaux

- [x] Glisser (et Alt + glisser : les copies) plusieurs calques sélectionnés dans le panneau Calques : ils arrivent l'un sur
      l'autre, dans leur ordre, en une étape d'historique
- [x] Calques glissés du panneau Calques sur la vue (fenêtre flottante, cadre) ou l'onglet d'un autre document : copiés dedans
- [x] Masques vectoriels sur les groupes : Calque › Masque vectoriel, fusion de tout le contenu, PSD
- [x] Ajuster à l'écran et Remplir l'écran d'une fenêtre flottante (#21055) : toute la zone des documents, Remplir l'y
      étend, Ajuster l'enroule autour de l'image, le coin supérieur gauche bouge seulement s'il le faut
- [x] Recherche dans les Préférences (#18242 à #18246) : champ en haut à droite (275 px, focus à l'ouverture), pages
      filtrées, « voir tous les résultats » puis sept réglages au plus, Alt+P et Alt+N ; Qt ne permet pas de le mettre dans
      la barre de titre comme PhotoCraft
- [x] Zoom inversé par Ctrl + Alt (#18196, #21635) : Ctrl+Alt+=, Ctrl+Alt++ et Ctrl+Alt+- inversent « Le zoom redimensionne
      les fenêtres » pour ce zoom ; chaque variante suit la touche de sa commande et cède aux raccourcis de l'utilisateur
- [x] L'alerte de fond perdu de l'impression nomme la plus grande largeur possible (PhotoCraft) ; le fond perdu est
      refusé même sans repères de coupe

**Déjà réglé par Qt** (la mécanique de PhotoCraft n'est pas reprise) : mise en page et dessin du texte, emoji, coupure des
mots et des caractères, couleurs pleines (4:4:4) des JPEG de qualité maximale, menus et presse-papiers, bornes des champs, ordre des touches affiché, dégradés radiaux des SVG
lus, impression, fenêtres et dialogues du système.

**Commits de PhotoCraft du 15 au 17 décembre 2026** (14198a29e5 → 70bc214c87, 144 PR fusionnées, environ 690 sujets,
relecture du 17 décembre 2026). Le catalogue des menus est repris (Coller sans mise en forme, Notifications…, les quatre groupes de
Nouveau calque de réglage, Fondre dans la scène (IA), OpenType japonais, Convertir le texte de point et de paragraphe, Correspondance
de police…, Gérer les polices manquantes, Format des pixels, Afficher › Limites des carreaux de l'aperçu du motif et Aucun ; Grille
de pixels et Aperçu de la forme gardés sans ligne de menu).

- [x] Minimum/Maximum, Arrondi en disque de rayon r + 0,5 (#15156) ; Yeux rouges contre une peau rosée au flash (#25049) ;
      Flou par moyenne de boîte sans la fraction du rayon (#14918) : Imagine tronquait déjà le rayon
- [x] Virage HDR, Tons clairs sans inverser l'ordre des tons et Tons foncés sans effet (#14724) ; Déformation de la
      perspective sur tout le calque malgré la sélection (#25055 ; Imagine ne la fait pas encore sur un objet dynamique) ;
      Atténuer en Densité couleur +/−, Lumière vive, Mélange maximal et Différence comme le Fond d'un calque (#13807, RVB
      8 bits comme PhotoCraft)
- [x] Effets de calque : Lueur externe « Plus flou » à contour plat (#15006) ; point du contour Anneau à 0,914 (#17342) ;
      Variation de la Lueur interne en dégradé, curseur actif (#14925) ; Incrustation de motif non liée et droite lue aux
      indices de pixels, phase arrondie (#14961) ; contour d'un calque de remplissage arrêté à la zone de travail (#16209 ;
      pas encore pour un groupe qui contient un calque de remplissage) ; angle propre de 90° de l'Ombre interne (#15895)
- [x] Dégradé : menu Méthode (Perceptuelle, Linéaire, Classique, Lisse, Bandes ; #12004 ; Transparence montrée pour le seul
      Dégradé classique, #12009) ; Angulaire accroché au centre des pixels, couture de la couleur de départ (#13061) ;
      Classique dans la couche Gris d'un document en niveaux de gris 8 ou 16 bits (#17542) ; motif d'un calque de remplissage calé
      sur l'origine du document, carreaux gardés en place quand le masque s'en va ou que « Lier au calque » change (#19912).
      Sans objet : extrémités de même position (#19348, tables des masques 32 bits ; Imagine tenait déjà les bouts) et Lissage
      100 des calques de remplissage enregistrés (#19911, actions `.atn`)
- [x] Dégradé : niveaux de gris d'un masque de fusion selon la méthode (tables mesurées de PhotoCraft, `core/gradientmask.h`) :
      masque 8 ou 16 bits d'un document RVB, gris de travail de chaque arrêt en Dégradé classique (128 → 105, rouge → 107,
      #17548) ; rampe RVB de Lisse, Perceptive et Linéaire convertie dans le gris de travail sur un masque 8 bits avec Dot Gain
      20 % (77 au milieu d'un noir vers blanc Lisse, rouge vers bleu de 76 à 28 en mode Dégradé, #17547) ; document en niveaux
      de gris 8 ou 16 bits : le gris du Dégradé classique dans les deux modes (#18673) ; masque d'un document en niveaux de gris
      32 bits : Y mesuré de Lisse et Perceptive, Linéaire cuite comme Classique, valeurs exactes (#18672). Écarts : Lisse pose
      237,9 au lieu de 240 à x = 670 (conversion lcms du profil Dot Gain 20 %, à 2,5 niveaux près) ; tables d'opacité du masque
      32 bits (fondu de Lisse, opacité 50 % à 128/255) non portées : Imagine peint un masque avec des arrêts opaques ; arrêts unis
      sans méthode (Y) sans objet : l'outil a toujours une méthode
- [x] Dépôt d'un dégradé du panneau Dégradés sur l'image (1a67d02b95) : le calque visible le plus haut sous le pointeur (masques,
      groupes, base d'un calque écrêté, texte entre ses lettres) ; pixels : calque Dégradé juste au-dessus, écrêté (pas sur
      l'arrière-plan ni un calque entièrement verrouillé, alors au-dessus de ses calques écrêtés) ; calque de forme : son fond
      (refusé s'il est verrouillé) ; calque de remplissage : son dégradé ; texte : une Incrustation en dégradé Lisse ; ailleurs :
      au-dessus du calque actif ; hors de l'image : rien. Écarts : un calque de pixels au Fond nul n'est touché que par ses
      pixels (PhotoCraft compte aussi ses effets)
- [x] Gommes et peinture : Gomme magique (paires de couches à moitié en RVB 8 et 16 bits #18064, frange de lissage en RVB 8 bits
      #11996, Alt + clic prélève #11998, région hors de la sélection sans effet #11997) ; Gomme d'arrière-plan, Rechercher les
      contours (#18062) ; gomme et pot de peinture en Couleurs indexées à 0 ou 100 % (seuil 50 %, #17683, #17747) ; Pinceau
      mélangeur humide (#11942), Charge et Débit 1-100 % (#11951) ; Forme d'historique artistique sans tampon (#18336) ; bord d'un
      pixel des ellipses dures (#18101) ; Effacer de l'historique sans état de calque (#17692) ; Baguette magique sur la couche RVB
      ciblée. Écarts : Gomme magique en CMJN 8 bits non portée (pas de CMJN) ; alerte du pot Effacer en Couleurs indexées absente ;
      un pot sous 50 % ne laisse pas d'état d'historique (PhotoCraft en laisse un). Sans objet : rythme de la Forme d'historique
      artistique pendant l'appui (#18332, autre modèle dans Imagine) et Seuil dans son mode (#18509, elle refuse l'indexé et ne
      peint qu'en Normal) ; forme échantillonnée à demi-taille (#18235, pas de mip ni de point chaud) ; préréglages Aquarelle
      (#24841, pas de formes aquarelle)
- [x] Calques et objets : Copier garde la marge transparente d'une sélection rectangulaire nette, Tout sélectionner et les
      sélections progressives ou irrégulières prennent les bornes des pixels copiés (#12522) ; vignettes du panneau Calques
      moyennées sur 4 × 4 pixels (#12055) ; Convertir en calques demande s'il faut garder la transformation d'un objet mis à
      l'échelle, tourné, incliné ou déformé (Non : contenu à sa taille, centré sur les coins ; « Ne plus afficher » retenu
      avec Oui, #18468) ; Convertir en objet dynamique garde l'opacité et le mode dans le contenu, objet à 100 %, calque à 0 %
      accepté, compositions reportées sur l'objet (#18463) ; Remplir derrière, commande sans ligne de menu (#19674) ; Définir
      un motif grisé hors d'un rectangle net, zone transparente refusée ; Opérations, nouvelle couche ciblée (#14514) ;
      Exposition refusée en CMJN, Lab, Couleurs indexées et Multicouche (#14630). Déjà tenus : Coller sur un calque de réglage
      crée toujours un calque dans Imagine (#9863) ; Remplir › Derrière et Effacer (#14646). Convertir en maquette :
      voir les commits du 18 décembre 2026. Écarts :
      Fondre dans la scène (IA) : actif comme dans PhotoCraft, sans service d'IA ; Coller dans le document source ne centre pas les pixels peints quand la copie garde une
      marge (#21540) ; la barre des tâches qui porte Remplir derrière attend l'Interface
- [x] Texte : Coller sans mise en forme et Coller les attributs de texte dans le menu contextuel de la saisie, Coller sans
      mise en forme aussi dans Édition › Collage spécial (#19578) ; Afficher les variantes pour la sélection (#19579) ;
      Gérer les polices manquantes, une ligne par face, « Ne pas remplacer » par défaut, police par défaut et polices du
      document, case Remplacer tout (#18322) ; bulle d'aide du triangle de police manquante (#18326, triangle déjà dessiné) ;
      retrait de première ligne pris en compte dans le texte de point centré et vertical (#11111) ; romain tourné dans les
      colonnes verticales, réglage « Alignement vertical standard des caractères romains », lu et écrit dans le PSD (#16375) ;
      voile rouge du masque de texte mêlé en lumière linéaire (#12083) ; Métriques proportionnelles toujours cochée et grisée.
      Correspondance de police (#17510) faite : la reconnaissance de PhotoCraft (Otsu, lignes, glyphes normalisés sur
      32 × 32, moyenne des 4/5 meilleurs) sur les polices installées, dessinées par Qt ; boîte sur l'image réglable par
      ses coins, ses côtés et son intérieur. Écarts : l'étoile garde la famille favorite dans les réglages, mais la
      liste des polices d'Imagine n'a pas encore de filtre des favoris où la retrouver ;
      réglage Chiffres du panneau Caractère (#10996, #6685) fait : occidentaux, contextuels, indiens, arabes-indiens et
      persans, dessinés sans changer le texte, pas écrits dans le PSD (PhotoCraft non plus) ; Options de langue : un choix retenu qui ne change
      ni les panneaux ni la composition (comme PhotoCraft ; Photoshop y montre les réglages d'Asie orientale ou du Moyen-Orient) ; Kana, Italiques romaines et formes
      japonaises (#18310, #18312) faits : actifs sur du texte japonais dont la police a la fonction ; Variantes de
      justification (#18313) reste grisée et décochée comme dans PhotoCraft ; le voile du masque mêle la transparence sur du blanc
      (PhotoCraft prend l'image affichée, damier compris)

- [x] Interface. Formes dynamiques du Rectangle, de l'Ellipse, du Triangle, du Polygone, de l'Étoile et du Trait (section Forme du panneau Propriétés : taille, rayons, côtés, rapport de l'étoile, épaisseur et pointes de flèche ; libellés d'historique de PhotoCraft ; origine vogk des PSD lue et écrite ; suivies par déplacements et mises à l'échelle, enregistrées dans le format natif, question avant d'en faire un tracé normal) et barre des tâches du rectangle dynamique ; vérification des mises à jour toutes les heures ; bouton « Menu du panneau » de chaque zone, Groupe d'onglets en
      tête (#19814) ; Planche contact II en cm, pixels/cm, quatre modes et 16 bits ; page Notifications des Préférences (info-bulles, alertes
      système, mode silencieux), info-bulles enrichies de la barre d'outils, cartes avec le nom, la lettre et ce que fait
      l'outil (#17388, #17389, #17390) ; ensembles de menus et de raccourcis clavier
      enregistrés, Enregistrer, Nouveau et Supprimer, question avant de changer d'ensemble (#14450, #14326) ; Supprimer et
      Réinitialiser les formats des pixels ; limites du calque au survol, trait de 1 px sur les pixels du bord, ligne du panneau
      Calques teintée, groupe de préférences Couleur de ligne, Largeur, Couleur du panneau (#18994) ; menu du clic droit
      de la transformation manuelle dans les groupes mesurés, Échelle basée sur le contenu, Déformation de la marionnette,
      Faire pivoter l'objet, Convertir le point d'ancrage et Afficher/masquer les repères grisés, menu du placement
      (Placer, Annuler) d'un objet dynamique incorporé (#16728, #16732) ; 2, 3, 4 et 6 vues placent les documents comme
      PhotoCraft les a mesurés (#16884), et depuis des cadres déjà séparés ou des fenêtres flottantes, lus colonne par
      colonne : le cadre actif en tête et le reste qui le rejoint, ou le dernier onglet libre du dernier cadre qui en a
      plusieurs pour chaque cadre qui manque (#19780) ; Tout regrouper dans des onglets dans l'ordre des cadres ;
      Mosaïque remplie colonne par colonne dans l'ordre des onglets (#16887) ; 4 et 6 vues comptent les fenêtres
      (#19909) ; barres des tâches de la sélection (#16752), du masque de fusion (#16753), de la transformation manuelle
      (#16756), du recadrage (#10890), du cadre (#19676, #19677, #19679) et du calque d'image, une place commune, menu ⋯ Masquer, Épingler, Réinitialiser, une barre déplacée qui
      suit son ancre ; Rotation et Symétrie changent la boîte ouverte, la symétrie suit l'écran sur un quart de tour
      (#19621) ; Processeur d'images : TIFF fusionné sur du blanc, sans alpha (#13898)

**Commits de PhotoCraft du 17 au 18 décembre 2026** (70bc214c87 → 76fc61a093, 155 PR fusionnées dont le lot d'intégration
#25487, relecture du 18 décembre 2026).

- [x] Virage HDR (#25311). Rayon et Intensité affichés tronqués à 7 px et 0,52. Passer d’un champ à l’autre
      conserve les valeurs initiales de 7,68 et 0,5296 pour l’aperçu et le rendu.
- [x] Vibrance dans Propriétés (#25343). Les deux champs indiquent le signe des valeurs positives.
      Les bulles et descriptions accessibles des champs et des curseurs donnent la plage de −100 à +100.
- [x] Alt + Annuler dans les quinze boîtes des réglages proposés en calque. Réinitialiser conserve la boîte
      et l’état de l’aperçu. Balance des couleurs (#25535) remet les neuf décalages à zéro, revient aux tons
      moyens et garde le choix de luminosité. La Courbe de transfert reprend les couleurs actives, la méthode
      Classique et le lissage à 100 %.
- [x] Lueurs interne et externe, technique Précise (#24009). Largeur pleine arrondie au pixel avant de
      calculer la décroissance. Grain de la lueur externe borné par le curseur Bruit (#24914), atténué aux
      bords et stable entre un rendu complet et un rendu partiel.
- [x] Fusion si (#23998). Les deux paires se croisent librement. Glisser préserve l’écart, Alt sépare
      les moitiés et Échap annule le geste. Quatre poignées accessibles au clavier, conservation des plages
      dans les fichiers Imagine et PSD. Un simple OK sans modification ne crée aucune étape d’historique.
- [x] Estampage du contour extérieur (#24006). Relief dirigé vers l’extérieur à partir du bord de la forme.
      La couverture du bord lissé intervient une seule fois, même avec plusieurs contours, en Fondu ou à 0 %.
- [x] Contour en dégradé d’un groupe (#24131). Dégradé sur la zone de travail hors des plans de travail.
      Dans un plan de travail, le cadre suit les pixels des enfants, sans inclure le fond. Vérifié en 8, 16 et 32 bits.
- [x] Contour en dégradé (#16766). Simuler et Méthode, y compris Forme éclatée. Tramage continu entre
      tuiles en 8, 16 et 32 bits. Sans alignement, cadre du calque sans l’épaisseur du contour. Lecture et
      écriture du tramage Dthr et de la méthode dans les PSD.
- [x] Contour rond autour des courbes lissées (#23372). Position et direction du bord selon sa couverture,
      côté intérieur comme extérieur. Disque lissé, coins, formes translucides et rendu partiel vérifiés.
- [x] Dégradé 32 bits noir et blanc (#25531, #17541). En RVB et en gris, permuter les arrêts équivaut
      à cocher Inverser, sauf pour Bandes. Courbes en lumière linéaire vérifiées sur les pixels natifs.
- [x] Remplissage d’après le contenu, contour progressif et lissage du Lasso (#23792). Réglages par
      tracé, retouches franches et douces combinées sur 8 bits, frange exclue de la zone d’échantillonnage.
- [x] Opacité de fond et huit modes spéciaux (#23394, #23763, #15697). Le Fond reste dans la formule
      du mode avec les effets, les contours vectoriels et l’écrêtage. Vérifié en RVB 8, 16 et 32 bits.
- [x] Calques de filtre (#11408). Les 22 filtres portent sur les calques visibles en dessous dans la même pile.
      La sélection devient un masque. Aperçu, réouverture des 14 dialogues, historique, écrêtage, opacité, modes de
      fusion, couches et Fusion si. Rendu par tuiles en 8, 16 et 32 bits. Les fichiers `.imagine` qui en contiennent
      demandent la version 2 du format. Les formats PSD, PSB, OpenRaster et la copie SVG signalent les omissions.
- [x] Remplir (#16707). Conserver les zones transparentes tient compte du verrou et de l’arrière-plan.
      Derrière et Effacer grisent et ignorent la case sans modifier la préférence.
- [x] Remplissage de contour (#22322). Main levée, segments avec Alt, rectangle et ellipse. Fond, trait ou les
      deux en une seule étape, couleur moyenne avant adoucissement sur le calque ou l’image visible, sélection
      conservée, création facultative d’un calque. La barre d’options défile dans les fenêtres étroites.
- [x] Contour du tracé (#16182). Les 17 outils utilisent chacun leur forme et leur traitement. Les sous-tracés
      sélectionnés se peignent en une seule étape d’historique. La pression simulée varie même sur un segment droit.
      Le bouton du panneau utilise le Pinceau quel que soit l’outil actif.
- [x] Correcteur localisé, Contenu pris en compte (#12583). Un clic recopie un motif opaque sans le décaler
      si toutes ses répétitions concordent autour du tampon. Sinon le remplissage habituel reste en place.
- [x] Crayon et gomme en mode Crayon. Contours des pointes rondes mesurés en RVB 8 et 16 bits, y compris
      les variations de dureté en 8 bits (#17698, #17699). La pression d’opacité du Crayon active le Transfert
      pour le trait, l’aperçu et le panneau, sans changer l’état mémorisé (#23682).
- [x] Outil Retirer. Après les boutons Ajouter et Soustraire, le champ Taille accepte 1 à 5 000 px, avec un
      curseur et une alerte en cas de dépassement. Seul le bouton de pression pilote la taille, même avec des
      réglages enregistrés par une ancienne version (#21916, #12547).
- [x] Clic droit avec les quatorze outils de peinture. Dans l’image, il ouvre les formes. Hors de l’image, il
      donne accès aux couleurs de la zone de travail (#25107).
- [x] Saisie dans le sélecteur de formes. Un texte incorrect conserve la dernière valeur et ferme le sélecteur.
      Un dépassement insère la valeur limite et laisse le sélecteur ouvert sous l’alerte (#25073, #11817).
- [x] Sélecteur de formes prédéfinies. Recherche dans les dossiers, clic pour essayer une forme, double-clic
      ou Entrée pour valider, Échap pour revenir aux réglages initiaux, même depuis la recherche (#25070 à #25072).
      Le sélecteur se centre sous le bouton ou s’ouvre près du clic droit dans l’image (#25074, #25075).
- [x] Correcteur, taille pilotée par la pression de la plume au départ, avertissement tablette, arrondi de 0 à 100 %
      (#23765). Le sélecteur et le panneau Formes suivent les neuf points mesurés pour la taille (#25069).
- [x] Échantillonnage de couleur. Maj + Alt + clic avec un outil de peinture ajoute ou supprime un point, un ajout
      réussi réaffiche les marques (#24864). Maj maintient la contrainte même hors du document (#23965). La Pipette et
      les Informations arrondissent les demi-niveaux au pair en 8 et 16 bits, sans arrondir en 32 bits (#16131).
- [x] Teinte de l'aperçu Alt + clic droit selon l'opacité de la forme, pleine pour le Remplacement de couleur (#23954, #14058)
- [x] Yeux rouges : une pupille sombre et saturée (rouge plus de deux fois le vert) n'est plus prise pour de la peau (#25524) ;
      calque Luminosité/Contraste refusé en Bitmap et en Couleurs indexées, commande, bouton du panneau Réglages et menu du
      panneau Calques grisés (#25580) ; Mode Masque refusé en Bitmap par une alerte, sortir reste permis (#25432) ; le calque
      déplacé redevient une cible du magnétisme à la fin du geste (#25450) ; Image › Mode nomme son état comme la ligne du
      menu (« Niveaux de gris », « 16 bits/couche »…, #15245) ; Journal des mesures, « Règle N », « Comptage N » et « Mesure N »
      à compteurs séparés (#16648), aire arrondie à six chiffres significatifs (#24928) ; Informations « 0,0° », jamais
      « -0,0° » (#24077)
- [x] Déformation et Fractionner la déformation grisées sur plusieurs calques, un groupe ou un plan de travail ; un
      calque dans le plan de travail se déforme (#18500, #25376)
- [x] Sélection de tracé (#16046). Les flèches déplacent les composants choisis de 1 px, de 10 avec Maj, sans perdre
      la sélection ni la forme dynamique. Préférences › Outils regroupe les déplacements successifs des mêmes
      composants, calques, pixels ou contours de sélection dans un état d’historique, avec un délai réglable (#18141).
- [x] Transformation manuelle lissée dans les limites des coins d’origine après rotation, inclinaison,
      torsion ou perspective (#25147). La réduction droite 8 bits arrondit les quatre côtés, conserve l’opacité
      du bord et garde les positions exactes à l’intérieur (#25183).
- [x] Pendant la transformation, l’aperçu compose les pixels déplacés sous le masque délié du calque ou du
      groupe, avec l’opacité, les effets et l’écrêtage du document (#4560).
- [x] Une boîte choisie pendant la Déformation garde la grille et emporte les points de contrôle. Retour à la
      grille, Annuler et Rétablir avant validation, une seule application, refus d’un cadre dégénéré (#12493).
- [x] Correction de perspective par recadrage avec poignées de côté, mouvement sur les lignes de fuite,
      modificateurs Maj et Alt, magnétisme des bords, rotation extérieure et déplacement au clavier
      (#11801, #18081, #11803). Le double-clic sur une poignée ne valide pas le cadre (#11806).
- [x] Propriétés du trait dynamique. Les symétries visent le trait affiché et les calques liés, autour de son
      centre, en conservant la sélection et les pixels hors du cadre du trait (#24703, #11217).
- [x] Définir une forme personnalisée juge chaque sous-tracé à part : refusée quand aucun n'enclôt de surface (deux
      droites, un X), gardée pour un triangle à côté d'une droite (#23968) ; Créer un triangle s'ouvre sur le cadre du
      contour du triangle actif, et Créer une ellipse sur la taille de l'ellipse active ou 100 × 100 sur un calque de
      pixels (#24004, #13229) ; une forme ajoutée par Maj, Alt ou Maj + Alt au début du glisser donne l'état « Outil
      Triangle » ou « Outil Polygone » (#25225)
- [x] Taille de l'image efface la ligne de la Règle, même pour la résolution seule ; l'échelle de mesure et le journal
      restent (#16575) ; en Bitmap et en Couleurs indexées, Automatique et Au plus proche seulement, et le rééchantillonnage
      se fait toujours au plus proche (#14791) ; Afficher › Tout grisé quand tout ce qu'il affiche l'est déjà, Aucun quand
      tout est masqué ; Tout affiche chaque élément sauf les Tranches et rallume les Extras (#25186, all_shown)
- [x] Affichage › Afficher recalcule Tout et Aucun sans accéder à une liste temporaire déjà détruite au démarrage.
- [x] Journal des mesures en gris 16 bits (#16582). Les statistiques arrondissent chaque valeur sur 0 à 32768,
      l'histogramme garde la valeur brute. En gris 32 bits, la médiane garde les hautes lumières.
- [x] Isoler les calques garde la sélection de départ de chaque document jusqu'à la réactivation du filtre (#25124).
      Alt + ] et Alt + [ parcourent les calques en sautant le contenu des groupes fermés, Maj étend la sélection.
      Alt + point et Alt + virgule atteignent les extrémités de la pile (#25346).
- [x] Nouvel outil prédéfini garde le dernier choix « Inclure la couleur » validé pour le Pinceau (#25428).
      Les menus et le filtre des calques montrent les douze pastilles rondes (#17201). Le dépôt au centre d'un
      groupe y place les calques sélectionnés, même si le groupe est vide (#21728).
- [x] Calques, glisser directement un calque inactif par son nom ou sa vignette. Le changement de sélection conserve
      la ligne pressée jusqu’au dépôt. Vérifié à la souris sur des groupes vides, remplis, ouverts et repliés.
- [x] Une sélection déposée sur un groupe y entre dans l’ordre, même si le glisser a commencé sur un autre
      calque sélectionné que le calque actif. La sélection est conservée et une annulation suffit (#22082).
- [x] Sortie d’un groupe par glisser, même si seul le retrait change. Le trait de dépôt suit le niveau visé
      sous le dernier enfant, y compris dans les groupes imbriqués. Le vide en bas vise la racine en respectant
      l’Arrière-plan. Vérifié sur X11 et Wayland, avec un et plusieurs calques.
- [x] Calques › Options de panneau… reprend les sept réglages de PhotoCraft. Taille et cadrage des vignettes,
      masque par défaut des remplissages, développement des nouveaux effets, ajout de « copie », aperçu du
      déplacement et icônes de masque. Les réglages sont conservés après validation. Une sélection produit
      toujours un masque de remplissage et un changement de style conserve le choix manuel d’ouverture.
- [x] Aperçu sur la toile pendant le déplacement des calques. Le survol suit la cible, le retrait et Alt,
      y compris dans un groupe masqué. Sortir de la liste ou annuler rétablit l’image sans toucher à l’historique.
      Alt au-dessus de la ligne d’origine duplique sur place.
- [x] Corbeille du panneau Calques. Un masque de fusion ciblé est supprimé seul sur un calque ou un groupe,
      sans toucher aux enfants, même avec un masque délié. Suppr dans la liste suit la cible. Glisser la vignette
      du masque propose de le supprimer ou de l’appliquer sur un calque de pixels. Alt le supprime directement
      (#3113, #3119, #19602). Un clic sur la corbeille avec les pixels ciblés demande confirmation.
- [x] Historique › Nouveau document ouvre une copie indépendante à l'état choisi sans déplacer l'historique
      de l'original (#19942). Fichier › Tout enregistrer traite une fois chaque document modifié, rétablit l'onglet
      actif et signale les documents restés à enregistrer, y compris les copies aplaties (#20857).
- [x] PSD et PSB à calques avec compatibilité maximale, noms Unicode des tracés enregistrés dans le bloc `pths`
      (#25448). Une rangée RLE trop longue est rognée à sa largeur et signalée, sans perdre le reste du calque.
      Un paquet tronqué reste une erreur (#24170).
- [x] Propriétés › Objet dynamique › Interpolation (#24348) recalcule le placement depuis le contenu en une étape.
      Au plus proche, Bilinéaire et Bicubique sont désactivés pendant une transformation, en cas de verrouillage
      total du calque ou d'un groupe parent, ou si un filtre visible ne peut pas être recalculé.
- [x] PSD et PSB à calques réenregistrés sans modification (#24316). L'image fusionnée d'origine et sa compression
      restent intactes après annulation ou modification des métadonnées. Le rendu est recalculé en cas de changement
      de contenu ou de format, de données illisibles ou de budget mémoire insuffisant (copie limitée à 256 Mio).
- [x] Calque › Arrondir les angles… et action rapide de Propriétés (#24374). Le rayon de 1 à 10 000 px
      (10 par défaut) s'applique en aperçu puis en un seul état aux formes tracées sélectionnées. Les extrémités
      ouvertes, les points lisses et les formes dynamiques restent en place, les raccords suivent les courbes.
- [x] Caractère (#24393, #24567). Les boutons et le sous-menu OpenType suivent Texte pour la métrique proportionnelle,
      Kana et les italiques romains. Les deux sous-menus indisponibles gardent leur flèche. Seules les commandes de
      fermeture suivent la réinitialisation.
- [x] Un raccourci pour les deux sens de conversion du texte de point et de paragraphe (`type.togglePointParagraph`,
      #11645). La saisie est validée avant conversion. Si elle supprime le calque vide, le calque du dessous reste intact.
      Le texte en excès déclenche la même demande de confirmation que dans le menu.
- [x] Caractère (#17900, #17961). Famille vide si les styles diffèrent entre calques, tailles comparées à leur échelle,
      Autre grisé en tête des tailles, valeurs de crénage groupées et disponibles en saisie. L'approche reste disponible.
- [x] Préférences › Unités et règles › Texte. Points, pixels et millimètres pour le corps dans les deux barres,
      l'interlignage et le décalage vertical dans Caractère, les retraits et les espaces dans Paragraphe.
      Les pixels suivent la résolution du document. Changer d'unité ne modifie ni le texte ni son historique.
- [x] Corps dans Caractère et dans la barre d'options (#17865, #12053). Une saisie incorrecte rétablit la valeur précédente
      sans modifier l'historique. Hors de 0,01 à 1 296 pt, la borne la plus proche est retenue. Une seule alerte par saisie.
- [x] Échap dans la famille de polices (#19861) ferme la liste, restaure le choix validé et libère les raccourcis.
- [x] Clic sur un texte dont une police manque (#21057). Annuler par défaut laisse la sélection intacte.
      Remplacer change les seules plages concernées du calque et la saisie se valide ou s'annule avec elles.
      Gérer ouvre la boîte des polices manquantes du document. Sans style explicite, Caractère affiche celui
      que Qt utilise pour le rendu.
- [x] Clic sur un texte PSD ou PSB importé (#24476). Si les pixels d'origine sont décalés de plus d'une demi-hauteur
      de ligne, ils guident le clic et la zone de composition vide est ignorée. Sinon, les espaces entre lettres restent actifs.
- [x] Texte › OpenType selon la langue (#18314). Les commandes suivent les fonctions GSUB et GPOS de chaque plage
      sélectionnée et de chaque calque visé, y compris les combinaisons de chiffres et les jeux stylistiques.
- [x] Aperçu de police au survol (#23441) dans la barre des tâches contextuelle, la barre d'options et le panneau
      Caractère. L'aperçu suit la sélection ou le calque actif, disparaît en quittant la liste et ne crée aucun état d'historique.
- [x] Orthographe pendant la saisie (#24352). Préférence activée par défaut, soulignement sur la vue, langues
      absentes signalées, corrections, Tout ignorer pour la session et ajout au dictionnaire au clic droit.
- [x] Largeurs fractionnelles des calques de texte (#5608). Lecture et écriture de UseFractionalGlyphWidths en PSD et PSB,
      conservation dans le format Imagine. Sans largeurs fractionnaires, les avances suivent le pixel du document,
      avec maintien des tabulations et de la justification. Le menu Caractère reste en lecture seule comme dans PhotoCraft.
- [x] Listes à puces et numérotées pendant la saisie (#17396). En début de paragraphe, une espace après `1.`, `a)`,
      `*` ou `-` crée la liste. Entrée la poursuit, Retour arrière retire le marqueur en début d’élément.
      Option dans Préférences › Texte, annulation de la conversion, conservation dans le format Imagine et au collage avec styles.
- [x] Mode Masque (#14012, #19871). L’info-bulle indique la commande, son raccourci et le double-clic. Le double-clic
      active le mode et ouvre les options communes avec le panneau Couches. La session retient la couleur, l’opacité et les zones indiquées.
- [x] Format des pixels (#25194). Même liste continue dans le menu et la boîte de suppression, boutons à droite.
- [x] Barre d’outils (#13426). Une ou deux colonnes au choix et autant de colonnes supplémentaires que nécessaire
      en réduisant la fenêtre. La largeur temporaire ne remplace pas le choix enregistré.
- [x] Ctrl + clic sur un titre de menu (#14333) révèle ses commandes masquées et celles des sous-menus pour une ouverture.
- [x] Raccourcis clavier (#14315). La catégorie choisie détermine l’en-tête et la recherche, et reste sélectionnée après Annuler.
- [x] Enregistrer pendant une transformation (#22850). La transformation est validée avant l’écriture, y compris
      pour Enregistrer sous et Enregistrer une copie. La copie laisse le document modifié.
- [x] Le bouton Annotations de la barre d’options suit la visibilité du panneau (#25133).
- [x] Informations indique comment prélever la couleur de premier plan sur l’image pendant Remplir (#14654).
      Le clic fonctionne quel que soit l’outil et suit la rotation de la vue.
- [x] Formes Photoshop `.abr` (#25008). Lecture des versions 1, 2 et 6 à 10, écriture 6.2 avec dossiers, pointes
      partagées, formes calculées, dynamiques et réglages d’outil. Le panneau exporte la sélection dans l’ordre
      de la liste. Le gestionnaire charge les formes. Aller-retour testé avec le lecteur et l’écrivain de PhotoCraft.

- [x] Limites des carreaux de l'aperçu du motif en RVB (85, 142, 240) (#18315)

**Commits de PhotoCraft du 18 décembre 2026** (76fc61a093 → f37fda8355, PR #25509, #25922, #15412, #16152) :

- [x] Convertir en maquette (b0ca5c998b, une seule méthode, sans estimation de profondeur) : fond (calque de pixels ou objet
      dynamique visible, document RVB), carte de profondeur masquée facultative et illustration voisins dans une pile ;
      l'illustration devient un objet dynamique (« Convertir en maquette ») qui porte le filtre dynamique « Paramètres de la
      maquette » : Dispersion d'après la carte des plis (fold_surface) ou la projection de la carte de profondeur
      (project_surface), ancrée sur la zone de travail, puis ombrage d'après le fond (éclairage ambiant, texture fine,
      tons clairs et ombres, normales de surface, segmentation et masquage des couleurs) ; zone de travail de 8 mégapixels
      au plus ; boîte de réglages avec aperçu (double-clic sur le filtre) ; commande au clic droit d'une ligne sélectionnée
      du panneau Calques quand elle est possible. La carte est refaite quand le fond ou la carte de profondeur change, quand
      la zone de travail change et quand l'éclairage global change pour un fond qui s'en sert (0a71077e16, 533ef44acd,
      dans l'ordre des dépendances). Les plis et l'ombrage restent ancrés sur le fond pendant le déplacement de
      l'illustration et suivent le fond quand on le déplace (0faa6b41f8). Taille de l'image ajuste les échelles de
      dispersion. Convertir le fond en objet dynamique conserve la maquette. Enregistrer sous propose le format
      `.imagine` pour garder la maquette modifiable. Les autres formats écrivent une copie sans écraser le fichier
      du document, y compris en traitement par lots (mockup_export_loses_editability).
- [x] Lors de l'écriture d'un PSD ou d'un PSB, le calque de maquette garde ses plis et son ombrage sous forme de
      pixels. Un avertissement le signale. Les autres objets dynamiques restent indépendants, comme dans
      `psd_export` de PhotoCraft pour `__mockupSurface`.
- [x] Effets de calque anciens (`lrFX`) gardés à côté des nouveaux quand le style n'a pas changé (056fce6633) : déjà le cas
      (un style inchangé réécrit tous ses blocs d'origine)

## PSD et PSB

- [x] Cadres PSD et PSB au format de PhotoCraft. Échange dans les deux sens en RVB 8, 16 et 32 bits.
      Les groupes, le masque vectoriel et le contour sont lisibles séparément. Les blocs pcFr, pcFc et pcFs
      rétablissent le cadre éditable. Le format de cadre propre à Photoshop reste inconnu.
- [x] Dispersion dans les PSD et PSB. Les deux couches incorporées du bloc DspD sont lues, éditables
      et réécrites. Les cartes déjà incorporées sont acceptées jusqu’à 67 108 864 pixels comme dans PhotoCraft.
- [x] Halo dans les PSD et PSB. Les quatre types d’objectif, la luminosité et les deux coordonnées
      du centre sont éditables. Les blocs de Halo, Nuages, Nuages par différence et Fibres obtenus à
      partir des exemples Photoshop de PhotoCraft sont réécrits à l’identique.
- [x] Filtre PSD non reconnu. Le descripteur reste intact, y compris les options de fusion inconnues.
      Changer l’œil, l’opacité ou le mode de fusion ne modifie que le champ correspondant.
- [x] Galerie de filtres dans les PSD et PSB. Chrome et Motif de demi-teintes sont éditables seuls
      ou en pile, avec couleurs, ordre et visibilité. Les effets masqués sont conservés. Une pile
      importée qui contient un effet inconnu reste intacte et non modifiable, comme dans PhotoCraft.
- [x] Le fichier Imagine conserve aussi les données de filtre qui dépassent 64 Kio. Les filtres PSD
      non reconnus n’occupent pas le cache des calculs et leurs données sont conservées pour le retour en PSD.
- [x] Filtres dynamiques PSD et PSB recalculés par le moteur, même dans un objet imbriqué ou sans fenêtre.
      Négatif, Niveaux, Courbes et Teinte/Saturation sont modifiables. Tons foncés/Tons clairs se lit et
      s'écrit aux valeurs par défaut (identifiant 781 sans descripteur). Le format Imagine garde les valeurs
      personnalisées. Les réglages de Désaturation et d'Égaliser se recalculent aussi dans ce format.
- [x] Corrigé par rapport à PhotoCraft : un calque de couleur unie avec un masque vectoriel est bien découpé par ce masque

## Modules externes

- [x] **1. Filtres WebAssembly, interface de PhotoCraft (ABI v1)** : les mêmes `.wasm` marchent dans les deux
      logiciels (docs/plugins.md). Hôte dans `src/core/plugin.cpp` (sans Qt) sur WAMR 2.4.6 (interpréteur
      rapide, téléchargé à la configuration, `cmake/wamr`) ; JSON du cœur dans `src/core/json.cpp`.
  - [x] Exports `memory`, `pc_abi_version`, `pc_manifest`, `pc_alloc`, `pc_filter` vérifiés (présence et types) ;
        manifeste de PhotoCraft (id, nom nettoyé et imprimable, paramètres `number`/`int`/`bool`/`choice` dans
        l'ordre, `unit: "px"`, `overlap` ≤ 256, `area`) ; valeurs vérifiées (défaut, bornes, entiers arrondis)
  - [x] Isolation : aucun import (module refusé, l'import nommé), budget d'instructions (50 M par appel + 4 000 par
        échantillon), 512 Mio par instance (mémoire initiale plus grande refusée), 2 Gio par exécution
        (le maximum déclaré par le module fixe le nombre de bandes en parallèle), 60 s par
        exécution, pile de 256 Kio, instance neuve par bande, fonction de démarrage appelée par l'hôte sous budget ;
        toute erreur laisse le document intact, sans état d'historique ; type du fichier nommé (PE, ELF, Mach-O, zip)
  - [x] Pixels `f32` dans les couches du document (`format` = profondeur | alpha | mode), bandes de 256 px en parallèle avec la marge `overlap` (bords
        répétés), zone `content` ou `canvas`, `_image` dans les paramètres ; NaN : ancienne valeur ; sélection
        appliquée par l'hôte
  - [x] Interface : sous-menu Filtre › Modules externes en bas du menu Filtre, comme PhotoCraft (modules par nom,
        « … » quand il y a des réglages) ; menu Modules externes › Gérer les modules externes… (installer : vérifie
        et copie le module dans le dossier d'Imagine ; activer ou désactiver ; désinstaller ; afficher le dossier), boîte générée depuis le manifeste avec valeurs retenues et grand
        aperçu (`src/ui/pluginpreview.cpp` : zoom, déplacement, séparateur avant/après ; zone visible seule, à la
        résolution affichée, dans un fil à part, longueurs `px` réduites d'autant comme PhotoCraft), Dernier filtre ;
        avec une sélection, seuls sa zone et le contexte `overlap` sont calculés ;
        dossier d'Imagine et Préférences › Modules externes › Dossier de modules externes supplémentaires (relu au
        changement), fichiers refusés nommés dans la barre d'état
  - [x] Retouche beauté (`examples/plugins/beauty-retouch-c`) : lissage fin, moyen et large par
        filtre guidé, seuil, rougeurs, brillances, masque de peau réglable (teinte, plage, adoucissement) et affichable ;
        sortie sur copie par le manifeste, en un état d’historique.
  - [x] Tests : l'exemple Invert de PhotoCraft (`tests/fixtures/invert.wasm`), l'exemple Postérisation d'Imagine
        (`examples/plugins/posterize-c`, en C), modules hostiles assemblés par `tests/wasmbuilder.h`
- [x] **2. Filtres Filter Factory** : interpréteur du langage de formules (`r g b a x y ctl(n)`…) et extraction
      de la formule des `.8bf` produits par Filter Factory, sans exécuter leur code (comme FilterFoundry).
      Cœur sans Qt dans `src/core/filterfactory.cpp`, branché sur le registre des modules (`Plugin::loadFilterFactory`).
  - [x] Lecture : ressource PARM cherchée dans tout le `.8bf` (Photoshop et Premiere, Windows et Mac OS : chaînes C en
        Windows-1252 ou Pascal en Mac OS Roman), fichiers de réglages `.afs`, `.txt` (`%RGB-1.0`) et `.pff` (ordre de
        Premiere) ; dossiers de modules et « Installer un module externe… » les acceptent
  - [x] Langage de FilterFoundry (parser.y, lexer.l) : priorités, virgule séparateur ou opérateur, `?:`, `//`,
        hexadécimal, `t` ; entiers de 32 bits, division par zéro : 0 ; variables et fonctions de Filter Factory 3.0.4
        pour Windows avec ses tables (cos, c2d, c2m) et ses arrondis (rnd, rst, sqr, tan, r2x, rad, d, m, M, i, u, v,
        get) ; ajouts de FilterFoundry (rmax…, pow, sqrt, src0…)
  - [x] Menu Filtre : un sous-menu par catégorie en bas du menu (ou le sous-menu existant de ce nom), comme
        Photoshop ; boîte des curseurs utilisés (noms du filtre ; une table : deux curseurs sous son nom) si le
        filtre la demande, sinon application directe ; aperçu échantillonné à la pleine taille ; Dernier filtre
  - [x] Zone et couches comme Photoshop : X × Y = rectangle de la sélection ou zone de travail ; 4 couches pour un
        calque, 3 pour l'arrière-plan, 1 pour un masque ou une couche alpha ; rnd, rst et put calculés dans l'ordre
  - [x] Tests : `tests/ffbuilder.h` fabrique des `.8bf` (Windows, Mac OS, Premiere) et des `.afs`
  - [x] Vérifié sur les cas de test de FilterFoundry (non copiés dans le dépôt, GPL) : 24 des 31 images produites par
        Filter Factory sont rendues au pixel près ; `factory30.8bf` (Filter Factory 3.0) et les filtres autonomes de
        FilterFoundry 1.6 et 1.7 sont lus ; les 70 `.afs` valides s'analysent. Trois règles de Filter Factory que
        FilterFoundry ne suit pas y ont été prises : `?:`, `&&` et `||` évaluent tous leurs opérandes ; `map` d'une
        courbe descendante compte depuis le haut ; `dmin`, `dmax`, `umin`… valent 0 et 1024 ou 255
- [x] Menu principal « Modules externes » de Photoshop (versions récentes, UXP), entre Affichage et Fenêtre :
      « Gérer les modules externes… » liste les modules WebAssembly et Filter Factory, les active ou les
      désactive (retenu), les installe et les désinstalle ; l'installation a quitté le sous-menu Filtre › Modules
      externes. Écarts : libellés français déduits (pas relevés sur un Photoshop français) ; le panneau et
      « Parcourir » restent grisés (modules UXP, boutique d'Adobe)

## Traductions et distribution

- [x] Traductions : français (langue des sources) et anglais (`translations/imagine_en.ts`), choix dans
      Préférences › Interface
- [x] Windows : archive construite par `.github/workflows/release.yml` (MSYS2, MinGW)
