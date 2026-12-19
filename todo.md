# Imagine — feuille de route

Imagine est un éditeur d'images à calques en C++ 20 et Qt 6 (panneaux : Qt Advanced Docking System).
Ce fichier aligne **toutes les fonctions de PhotoCraft 0.24.6** (lui-même calqué sur Photoshop) pour suivre
l'avancement. On commence par la base (section 0), puis on remonte la liste.

**Priorité du projet : un portage fidèle de PhotoCraft**, seule référence (noms, réglages de base, plages, calculs), dont
l'organisation est celle de Photoshop. Quand Qt règle déjà un problème que PhotoCraft implante à la main, la version
de Qt est gardée. Le [guide de contribution](CONTRIBUTING.md) précise les règles du projet. Les écarts restants figurent en section 7.

- `[x]` fait dans Imagine, `[ ]` à faire.
- Inventaire tiré du dépôt `storytold/photocraft` : catalogue des menus (670 commandes), liste des outils
  (72), tables de formats, `docs/gaps.md`.
- Avancement : menus 692/715, outils 72/72.

## 0. La base

### Fait (version 0.1)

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

Fait :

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

Écarts qui restent :

- [ ] Accueil. L'icône générique reste pour les fichiers sans aperçu exploitable qui dépassent les limites
      de décodage et les PSD et PSB sans JPEG ni image fusionnée véritable. Pour limiter le coût à l'enregistrement,
      Imagine omet le PNG au-delà de 64 Mipixels ou de 512 Mipixels cumulés sur les calques. Comme pour le JPEG
      des PSD, « Jamais » désactive l'écriture et « Demander » suit « Toujours » sans poser la question.

- [ ] Maquettes. Les libellés français de la boîte « Paramètres de la maquette » restent à vérifier.
      Ils sont déduits de l'anglais.
- [ ] Boîtes d'options d'enregistrement : Options JPEG sans Cache ni nombre de Balayages (grisés : le codeur JPEG de Qt
      pose toujours le blanc sous la transparence et ne choisit pas le nombre de balayages ; PhotoCraft ne les offre pas
      non plus) ; Ligne de base optimisée passe par l'écriture optimisée de Qt (tables de Huffman
      ajustées, aussi en 4:2:0, où PhotoCraft garde les tables standard à cause de son décodeur) ; Options TIFF sans
      compression JPEG, ordre des pixels par couche ni ordre des octets Macintosh (grisés : l'encodeur TIFF ne les écrit
      pas) et, faute de TIFF à calques, Compression des calques grisée sur « Supprimer les calques » (sans la note
      « L'inclusion de calques augmente la taille du fichier » ni « Ne plus afficher ») ; Options Targa : 16 bits/pixel
      grisé (absent de PhotoCraft), Compresser (RLE) coché et grisé (l'encodeur compresse toujours) ; Options DDS
      sans BC4 ni BC5 (que le codeur écrit, mais que PhotoCraft n'offre pas à l'enregistrement)
- [ ] Comme PhotoCraft, Imagine ne lit pas les DICOM compressés (JPEG, JPEG 2000, RLE), les DDS BC6H, BC7
      ni les textures cubiques. La lecture des XPM passe par Qt.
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
- [ ] Filtres Filter Factory : `rst` différent de Filter Factory (comme FilterFoundry) ; filtres protégés de
      FilterFoundry (OBFS) non lus ; arguments évalués de gauche à droite ; `cnv` borné au rectangle de la sélection ;
      aperçu de rnd/put différent du résultat (détail en section 5, modules d'extension)
- [ ] Outil Zoom : vitesses du zoom dynamique (×2 pour 150 px) et du zoom maintenu (×2 en 0,6 s) choisies à l'œil,
      celles de Photoshop ne sont pas connues ; « Redimensionner les fenêtres » n'agit que sur un document flottant
      (comme Photoshop, rien pour un onglet) ; « Zoomer sur le point cliqué » est désactivé par défaut, comme Photoshop

- [ ] Aperçu pixel art : PhotoCraft n'en fait qu'une case à cocher ; Imagine montre les pixels nets à tous les zooms
      (affichage sans interpolation), comportement de Photoshop non vérifié. Aperçu du motif : la sélection et
      les extras ne sont dessinés que sur la copie centrale ; un déplacement de la sélection ne boucle pas

- [ ] Correction de l'objectif : pas de base de profils de fabricants (données propriétaires) ni de lecture des
      données EXIF ; la liste « Profils d'objectif » propose des profils génériques par focale (ceux de PhotoCraft),
      les critères de recherche et « Rechercher en ligne » sont grisés. Le menu Paramètres n'a ni « Charger »
      ni « Enregistrer », et le réglage Angle n'a pas de cadran. Automatisation › Correction de l'objectif : un
      dossier source sans sous-dossiers, TIFF grisé sans le module TIFF de Qt, profils LCP non lus (« Choisir... »
      grisé), le profil générique est choisi d'après la focale EXIF des JPEG et TIFF

- [x] Format d'épreuve et Couleurs d'épreuve par le profil CMJN de travail ; Personnalisé… (profil, mode de rendu, point
      noir, papier, encre) ; Couleurs non imprimables (règles de PhotoCraft)

- [ ] Sélection › Ciel : Photoshop emploie un modèle appris ; Imagine suit PhotoCraft (vraisemblance de couleur et de
      texture, croissance depuis le haut, mélange de gaussiennes, filtre guidé), toujours sur l'image fusionnée

- [ ] Zone de mise au point : calcul de PhotoCraft (énergie du laplacien, filtre guidé), toujours sur l'image
      fusionnée. Seul le mode d'affichage « Fourmis en marche » est fait (les autres sont grisés) ; les outils Ajout
      et Soustraction de zone de mise au point sont grisés. « Sélectionner et masquer... » sélectionne la zone puis
      ouvre l'espace de travail, comme dans Photoshop. « Auto » prend le
      milieu de la plage (3,75) et un bruit nul, sans l'estimation de Photoshop ; la plage du bruit (0 à 1) n'est
      pas mesurée sur Photoshop. « Adoucir le contour » est un contour progressif d'un pixel

- [x] Sélectionner et masquer. Le calcul de l'aperçu se fait en arrière-plan, sur une copie de 1600 pixels
      de côté au plus ou à pleine taille avec « Aperçu haute qualité ». Les retouches sont conservées en pleine
      taille. Seul le dernier réglage s'affiche. Fermer la boîte n'attend pas la fin du calcul.
- [x] Décontaminer les couleurs garde les valeurs du document, y compris les quatre encres CMJN et les hautes
      lumières en 32 bits. Les quatre sorties vers un calque ou un document conservent cette précision.
      Calque › Cache › Décontamination des couleurs utilise l'alpha du calque entier, même hors du document,
      et conserve la transparence (PhotoCraft `decontaminate_surface`).
- [ ] Sélectionner et masquer. « Améliorer les cheveux » et « Sensible aux objets » sont présents et grisés.
      La détection des cheveux et la segmentation par modèle sont aussi absentes de PhotoCraft.

- [ ] Fluidité : l'outil Visage et le groupe « Fluidité de visage » sont présents et grisés (il faut reconnaître
      les visages) ; « Afficher les repères » et « Afficher l'incrustation de visage » aussi. L'aperçu travaille sur
      une copie réduite à 4 Mpx au plus (flou quand on zoome fort sur une grande image). Le mode « Fusionné » de
      l'arrière-plan mélange l'image et l'arrière-plan selon l'opacité, sans mesure de Photoshop. Le fichier de
      maillage (.msh) est propre à Imagine : les maillages de Photoshop ne se lisent pas. Les pas du maillage Petit et
      Grand viennent de PhotoCraft (64 et 24 px), Moyen (40 px) est une valeur intermédiaire

- [x] Vignettes du panneau Calques, tailles petite, moyenne et grande ou icônes (#20343, #20345).
      Le clic droit choisit la taille et le cadrage d'après le document, le plan de travail ou les pixels
      du calque (#20344). Les deux choix sont enregistrés.
- [ ] Menus du clic droit, « Nettoyage du calque » (Améliorer le contour) reste grisé.
      Les barres de défilement recouvrent le bord de la vue au lieu d'être à côté.

- [ ] Styles de calque : « Créer un calque » suit PhotoCraft : le biseau donne un seul calque (Photoshop en
      fait deux, tons clairs et tons foncés). Panneau Styles : les styles prédéfinis sont ceux de PhotoCraft (ses
      propres dessins, pas ceux de Photoshop) ; présentation en liste seulement (« Vue en grille » grisée dans le menu
      du panneau) ; groupes de l'utilisateur (Nouveau groupe…, gardés dans les réglages), Charger… et Enregistrer…
      (`.asl`, `core/psd/asl.h` ; les motifs du fichier entrent dans la bibliothèque des motifs) ; pas de
      renommage. Dans la boîte, la variation des lueurs est présente et grisée ;
      pas d'éditeur de
      contour personnalisé (listes des préréglages seulement). Moteur : le biseau ciselé n'a pas les bords nets au
      sous-pixel de PhotoCraft, les contours de calques vectoriels ne sont pas traités comme des tracés, la règle
      d'opacité de fond des modes spéciaux (Densité couleur −…) n'est pas appliquée. « Définir par défaut » ne
      dure que le temps du programme.

- [ ] Règles et repères : les règles sont dessinées par-dessus la vue (dans Photoshop, elles la bordent) ; pas de
      Ctrl + clic sur un repère avec l'outil Déplacement pour en choisir plusieurs à la souris (Maj + clic les
      ajoute) ; le magnétisme ne s'applique pas encore au lasso ni au pinceau
- [ ] Tranches : pas d'enregistrement pour le Web (les options de tranche sont gardées dans le fichier mais ne
      servent pas encore) ; le type « Tableau » est gardé comme dans PhotoCraft mais rien ne l'exporte
- [ ] Sélection d'objet et Sujet utilisent GrabCut et la saillance de PhotoCraft. Photoshop emploie un modèle appris.
- [x] Sélection d'objet et Sujet (PhotoCraft). Affinage du contour à pleine résolution par tuiles de 192 px
      avec une marge de 12 px, puis lissage à mi-poids et recadrage du masque sur les pixels couverts.
- [ ] Texte : pas de texte sur un tracé, d'axes de polices variables ni de césure
      ; 3D grisé ; lissages par les courbes de couverture de PhotoCraft (Windows LCD sans sous-pixels) ; les tailles
      sont en points à 72 ppp ; le texte vertical pose les caractères debout l'un sous l'autre (pas de rotation des
      caractères latins) ; pendant la saisie, le cadre tourne autour de son centre seulement ; Page préc. et Page
      suiv. ne déplacent pas le point d'insertion
- [x] Panneau Source de duplication (bouton de la barre d'options du Tampon de duplication et du Correcteur,
      Fenêtre › Source de duplication) : cinq sources, chacune avec son point, son document et son calque (la source
      peut être dans un autre document ouvert), décalage X/Y, L et H liés ou non, angle, symétries, « Réinitialiser la
      transformation » ; incrustation (opacité, Normal/Obscurcir/Eclaircir/Différence, Ecrêté, Masquer
      automatiquement, Inverser) ; « Ignorer les calques de réglage » ; règles de PhotoCraft (clone_source.rs)
- [ ] Source de duplication : Décalage d'image et Verrouiller l'image (vidéo) grisés ; l'incrustation est l'image
      d'avant le trait
- [x] Forme d'historique, Forme d'historique artistique et « Effacer de l'historique » : source choisie dans la colonne
      de gauche du panneau Historique, un état ou un instantané, par défaut l'instantané d'ouverture (règles de
      PhotoCraft history_source_cmds.rs : état retenu par son identifiant et gardé quand les plus anciens partent, état
      rétablissable source gardé par une nouvelle étape en dernier et en italique #12844, plus de source quand elle est
      supprimée et refus de peindre, Purger › Historiques revient à la source par défaut)
- [x] Forme d'historique : d'une source qui n'a qu'un calque, un calque qu'elle n'a pas est peint avec ce calque
      (PhotoCraft #12620 : calque de pixels dans le mode et la profondeur du document ; Effacer de l'historique toujours,
      sa case ne se grise que devant une source de deux calques ou plus, #17692) ; un instantané « Calques fusionnés »
      sert donc de source
- [ ] Correcteur : la correction est calculée au relâchement (pendant le trait, la source est dupliquée telle
      quelle)
- [ ] Contenu pris en compte (Remplir) : même méthode que PhotoCraft (PatchMatch à plusieurs échelles, pièces de
      7 × 7, vote pondéré, adaptation des couleurs), écrite plus simplement : pas de traitement particulier des trous
      fins (l'espace de travail Remplissage d'après le contenu a les variantes tournées, mises à l'échelle et en miroir)
- [ ] Remplissage d'après le contenu… : comme le moteur de PhotoCraft, le Lasso de l'espace de travail ignore Contour
      progressif et Lissage (la zone tracée est prise telle quelle) ; l'aperçu se calcule en entier à chaque changement,
      sans barre de progression (PhotoCraft avance par bandes) ; l'enregistrement d'une étape vide dans une action
      (réglages mémorisés seuls, #14254) n'est pas fait
- [x] Pièce : la réparation suit le pointeur pendant le glisser, sans état d'historique (PhotoCraft patch_preview ; pas la
      Pièce d'après le contenu, calculée au relâchement comme dans PhotoCraft) ; « Transparent » est gardé sans changer le
      résultat, comme dans PhotoCraft (#12123). Écart : l'aperçu se calcule en pleine résolution (PhotoCraft réduit le
      calcul des grandes sélections à 128 × 128 cellules pour suivre le pointeur)
- [ ] Retirer : pas de mode IA générative (grisé) ; la complétion n'utilise pas les descripteurs de texture de
      PhotoCraft
- [ ] Déplacement selon le contenu › Transformer en cas de dépôt : l'aperçu de la boîte se calcule toujours en pleine
      résolution avec la marge réduite de PhotoCraft (48 px), sans son passage grossier puis exact pour une sélection de
      plus de 256 × 256 pixels (la réduction de la zone et de la sélection n'est pas portée) ; un aperçu en cours n'est
      pas interrompu (le calcul n'a pas d'arrêt : il finit, puis est écarté) ; pas de copie des pixels sous le pointeur
      pendant le glisser (seul le contour suit, comme pour la Pièce)
- [x] Échantillonnage de couleur : points gardés dans le fichier (comme les PSD), qui suivent le recadrage, la
      taille de l'image et les rotations ; menu du clic droit (sur « #n » du panneau Informations ou sur le point
      avec l'outil) : Supprimer et le mode d'affichage du point (couleurs réelles, niveaux de gris, RVB, Web, TSL,
      CMJN, Lab, total d'encre, opacité) ; les deux lectures du haut ont le même menu (leur pipette)
- [ ] Échantillonnage de couleur : la pipette, l'échantillonnage et la baguette partagent la taille
      d'échantillonnage ; les points
      ne suivent pas la correction de perspective par recadrage
- [ ] Rotation de l'affichage : angle positif dans le sens horaire (sens de Photoshop non vérifié, PhotoCraft
      le tient d'une bibliothèque absente du clone) ; pas de rotation à deux doigts sur pavé tactile ni de
      touche R maintenue pour un usage temporaire ; « Taille écran » ne tient pas compte de la rotation
- [x] Œil rouge : un clic, ou un rectangle tracé autour de l'œil (comme dans Photoshop : la recherche couvre le
      rectangle, 512 pixels de côté au plus)
- [x] Règle : la ligne de mesure (et le rapporteur) est enregistrée avec le document, hors de l'historique
      (règle de PhotoCraft)
- [ ] Analyse (règles de PhotoCraft) : Échelle de mesure sans mesure de la longueur en pixels à la règle pendant que
      la boîte est ouverte ; paramètres prédéfinis d'échelle et de points de données grisés ;
      le journal ne garde ses lignes que jusqu'à la fermeture d'Imagine ; export en CSV (Photoshop :
      texte séparé par des tabulations) ; la taille du texte du marqueur d'échelle est convertie en pixels à la
      résolution du document, puis gardée telle quelle dans le calque de texte
- [ ] Outils de retouche (règles de PhotoCraft) : les dynamiques de la forme ne s'appliquent pas aux tampons de
      retouche ; Goutte d'eau, Netteté et Doigt gardent chacun leur Intensité (PhotoCraft la partage) ; la Netteté
      avec « Protéger les détails » ne suit pas, comme PhotoCraft, la couverture déjà appliquée par des tampons de
      même centre
- [ ] Calques de réglage : les icônes des réglages sont celles de Lucide les plus proches (pas celles de
      Photoshop). Dans Propriétés, la mise en page des commandes est celle des boîtes (Photoshop les resserre) ;
      pas de pipettes ni de bouton « main » (réglage sur l'image).
- [ ] Filtres : pas de vignette d'aperçu avec zoom dans les boîtes (l'aperçu se fait sur l'image) ; curseurs
      linéaires (Photoshop les rend progressifs sur les grands rayons) ; Onde : « Echelle » grisée (absente de
      PhotoCraft) ; Personnalisé : Charger… et Enregistrer… grisés ; Netteté optimisée : version de base de PhotoCraft
      (Supprimer : Flou gaussien seulement, pas de réglages Tons foncés/Tons clairs) ; Demi-teintes couleur : la couche 4
      (CMJN) est grisée ; Flou radial : le centre se place dans le carré, sans aperçu des lignes du flou ; Dernier
      filtre applique le filtre sans rouvrir sa boîte ; les filtres de voisinage répètent les pixels du bord du
      document
- [ ] Calques de remplissage : le centre du dégradé ne se déplace pas en glissant sur l'image (« Réinitialiser
      l'alignement » grisé). Motif : fait, un glisser sur l'image le déplace pendant que la boîte est ouverte, lié au calque
      (PhotoCraft #12834 ; fenêtre transparente sur la vue, rattachée à la boîte modale)

- [ ] Réglages : bouton « Auto » de Luminosité/Contraste grisé (ni Photoshop ni PhotoCraft ne donnent la méthode) ; paramètres prédéfinis de Teinte/Saturation
      (seulement « Par défaut ») ; pipettes et curseurs de plage de Teinte/Saturation absents (étendue des
      plages par défaut de Photoshop) ; Niveaux et Courbes : « Améliorer la luminosité et le contraste »
      (algorithme par défaut d'Auto dans Photoshop, méthode inconnue) grisé, Auto part du contraste par couche ;
      « Aligner les tons moyens neutres » suit la règle de Couleur automatique (médianes des couches) ; les
      options enregistrées ne changent pas Image › Ton, Contraste et Couleur automatiques ; Courbes au crayon :
      Lisser et le retour aux points suivent PhotoCraft (moyenne sur ±3 niveaux, au plus 16 points ajustés sur la
      spline d'Imagine) ; « Afficher l'écrêtage » et paramètres prédéfinis grisés ; bouton Auto de Noir et blanc : recherche de
      PhotoCraft (l'entropie des gris), pas celle de Photoshop ; Tons foncés/Tons clairs : Charger…, Enregistrer… et
      « Enregistrer par défaut » grisés ; Correspondance de couleurs : les looks d'Adobe ne sont pas fournis (à
      leur place, les huit looks calculés de PhotoCraft) ; Abstrait et Lien de périphérique grisés (PhotoCraft les
      charge mais ne sait pas les appliquer) ; pas d'Ordre des données ni d'Ordre de la table pour un .cube (#14423) ;
      un domaine d'entrée autre que 0..1 est refusé, comme dans PhotoCraft ; Remplacement de couleur : la prise sur l'image demande un clic sur un
      bouton de pipette (Photoshop la permet dès l'ouverture) ; Correspondance de la couleur : pas de chargement ni
      d'enregistrement des statistiques ; Virage HDR : seule la méthode Adaptation locale (les trois autres,
      absentes de PhotoCraft, sont grisées), pas de « Contours plus lisses » ni de paramètres prédéfinis ;
      calcul en 8 bits seulement

- [ ] Espaces de travail : seule la disposition des panneaux est gardée (« Raccourcis clavier », « Menus » et
      « Barre d'outils » de la boîte Nouvel espace de travail sont grisés) ; Graphisme et Web et Animation n'ont
      pas les panneaux Caractère et Montage, qui n'existent pas encore ; composition des espaces prédéfinis reprise
      de PhotoCraft
- [ ] Repères commentés : seulement au déplacement d'un calque avec l'outil Déplacement (pas des sélections,
      formes ni tracés) ; pas de mesure des distances ni des intervalles égaux
- [ ] Format des pixels : réglage de la vue (pas enregistré dans le fichier) ; le nom d'un format personnalisé
      n'est pas gardé ; avec la correction, l'image ne bute plus contre les bords en défilant (comme la rotation)
- [ ] Panneau Glyphes : caractères codés seulement (les variantes OpenType d'un caractère sont proposées sous la
      sélection pendant la saisie)
- [ ] Polices manquantes : Qt fournit la police de repli. Imagine détecte les familles absentes. Une variante
      manquante d'une famille installée peut lui échapper, car le style du texte importé ne conserve pas le nom
      PostScript exact de la police du PSD (#10142).
- [ ] Texte déformé : les styles sont les approximations de PhotoCraft (pas les formules d'Adobe) ; pendant la
      saisie, le point d'insertion et la sélection suivent le texte droit, pas le texte déformé
- [x] OpenType grise les fonctions absentes des langues et écritures sélectionnées (#18314).
      Comme dans PhotoCraft, le menu garde ses choix usuels si une plage n'a pas de langue ou requiert une police de repli.
- [ ] Panneau Paragraphe : réglages pour tout le calque (pas par paragraphe) ; Césure grisée ; texte vertical sans
      retraits ni justification. Les listes sont conservées par paragraphe dans les fichiers Imagine.
      En PSD et PSB, les marqueurs apparaissent dans les pixels du calque sans être enregistrés comme attributs de liste.
- [ ] Orthographe : dictionnaires anglais et allemand seulement (ceux de PhotoCraft ; le français et les autres langues
      ne sont pas vérifiés) ; hors saisie, le mot montré rend son calque actif sans le sélectionner dans le texte
      (PhotoCraft ouvre la saisie du calque) ; pas d'étape enregistrée dans une action ; la case « Ne plus afficher » des
      questions des calques masqués ou verrouillés est absente (PhotoCraft ne lui donne pas d'effet)
- [ ] Panneau Caractère : la langue (59 langues de PhotoCraft) est retenue par plage, mais ne change ni la composition
      (Qt ne l'associe pas à une plage de texte), ni la césure, et ne s'écrit pas dans le PSD (PhotoCraft
      non plus) ; crénage Métrique et Optique identiques
- [ ] Taille de l'aperçu de la police : le texte d'exemple « Exemple » et les tailles en pixels sont des choix
      d'Imagine (ceux de Photoshop et de PhotoCraft n'ont pas été relevés) ; pas de taille « Sans »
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
- [ ] Sans calque actif, Calque par Copier et Faire apparaître la sélection restent grisés
      (PhotoCraft les laisse actifs pour refuser ensuite « no active layer » :
      une commande active qui ne peut que refuser est traitée comme un défaut)
- [ ] Calque › Masquer tous les objets (règle de PhotoCraft) : un seul masque de fusion, sur le calque actif, avec
      tous les objets trouvés par la détection du sujet ; il remplace un masque existant
- [ ] Fenêtre › Disposition : les fenêtres flottantes restent dans la zone des documents (Photoshop les laisse sortir
      de la fenêtre) ; on ne glisse pas encore un onglet hors de sa barre ni d'un cadre à l'autre ; une deuxième
      vue d'un document (Nouvelle fenêtre) n'a pas de suffixe « :2 » dans son titre
- [ ] Menus personnalisés : pas des menus des panneaux ; couleurs de fond proches de celles de Photoshop, pas relevées ;
      les ensembles enregistrés (fichiers .mnu du dossier menu-sets) nomment les commandes par leur identifiant d'Imagine
      et non par les numéros de Photoshop, que PhotoCraft n'a relevés que pour une dizaine de commandes : un fichier .mnu
      de Photoshop n'est pas lu
- [ ] Personnaliser la barre d'outils : fichiers .tbr lus et écrits, non essayés avec Photoshop
- [ ] Tables de correspondance des couleurs : format .CUBE seulement (3DL, CSP et Profil ICC grisés : PhotoCraft
      n'écrit que le .CUBE ; .3dl et .look sont lus par Correspondance de couleurs) ; seuls
      les calques de réglage visibles du niveau supérieur sont cuits, sans masques, sur une grille 8 bits (règle de
      PhotoCraft ; Photoshop cuit toute la pile)
- [ ] Statistiques : formules des onze modes reprises de PhotoCraft
- [ ] Alignement et Fusion automatiques des calques, Photomerge : correspondances vérifiées contre PhotoCraft. « Carte de
      profondeur » et « Contrôle des halos » ne sont pas dans la boîte (comme PhotoCraft) ; les photos d'un document à
      calques n'ont plus leurs données EXIF (lues dans son fichier) ; Photomerge n'a pour limite que 30 000 px de côté et
      600 millions de pixels (PhotoCraft compte aussi la mémoire)
- [x] Planche contact II : unités pouces, cm et pixels, résolution en pixels/pouce ou pixels/cm, Mode (niveaux de gris, RVB,
      CMJN, Lab) et Profondeur (8, 16 bits) ; valeurs par défaut de PhotoCraft (20,32 × 25,4 cm, 118,11 pixels/cm, aplatie)
- [ ] Planche contact II : le Profil suit le mode et reste grisé (profils de travail) ; la page est faite en RVB 8 bits puis
      convertie (PhotoCraft la crée dans le mode choisi) ; mise en page et taille des légendes reprises de PhotoCraft
- [ ] Colonne d'icônes : un panneau sorti n'y revient pas par glisser-déposer (Photoshop l'accepte) ; il y
      revient quand on le ferme, alors que Photoshop le fait disparaître de l'espace de travail
- [ ] Panneaux : pas de bouton « Réduire en icônes » (double flèche) en tête des colonnes ; la barre d'état reste au bas de la fenêtre, alors que Photoshop et PhotoCraft la mettent au
      bas de la zone du document

- [x] Masques de fusion déliés : Ctrl+T montre l'image à travers le masque pendant la transformation du masque
      ou des pixels. Sur une forme ou un groupe, cibler le masque transforme le masque seul. Une sélection limite
      la partie déplacée et Alt + clic sur la vignette garde la vue en gris pendant la transformation
- [ ] Stockage des masques de fusion : le masque est gardé en quatre couches (trois fois plus de mémoire que nécessaire)

- [ ] Recadrage : voir « Pas encore porté de PhotoCraft » (section 7)
- [x] Taille de l'image : résolution (pixels/pouce ou /centimètre), unités de Photoshop (pourcentage, pixels,
      pouces, centimètres, millimètres, points, picas), case Rééchantillonnage (sans elle, seule la résolution
      change)
- [ ] Taille de l'image : pas d'unité « Colonnes », pas d'aperçu
- [x] Taille de la zone de travail : unités de Photoshop (pourcentage, pixels, unités physiques)
- [ ] Taille de la zone de travail : pas d'unité « Colonnes »
- [ ] Rendu › Flamme, Cadre photo, Arbre (rendus de PhotoCraft) : les dessins sont ceux de PhotoCraft, pas ceux
      de Photoshop ; les 34 arbres et 16 cadres ont les noms de PhotoCraft ; pas de zoom dans l'aperçu, pas de
      choix du type de feuilles ni de « Rendre les formes aléatoires » pour l'arbre
- [x] Combiner les formes (règles de PhotoCraft) : « Fusionner les composants de forme » de la barre d'options
      agit aussi sur le tracé choisi du panneau Tracés
- [x] Tab : masquer ou montrer les panneaux, les outils et la barre d'options ; Maj + Tab : les panneaux seuls ;
      dans un champ ou pendant la saisie d'un texte, Tab garde son rôle
- [ ] Modes d'affichage : le message de Photoshop à l'entrée du plein écran manque ; en plein écran, pas de
      panneaux qui apparaissent au bord de l'écran ; avec Tab, pas de panneaux qui apparaissent au bord de la fenêtre
- [ ] Processeur d'images (règles de PhotoCraft : JPEG, PSD et TIFF) : « Ouvrir la première image… », Charger… et
      Enregistrer… grisés ; « Exécuter l'action » joue l'action du panneau Actions sur chaque image, avant le
      redimensionnement
- [ ] Chargement des fichiers dans une pile (règles de PhotoCraft) : un fichier à plusieurs calques est aplati
- [ ] Assemblage (règles de PhotoCraft) : le document est écrit au format natif ; seuls les objets liés du premier
      niveau sont copiés dans Links (pas ceux d'un objet incorporé dans un autre) ; un fichier lié manquant garde
      son lien
- [ ] Rechercher (`Ctrl+F`) : cherche les commandes de menu et les outils ; les onglets Apprentissage et Stock
      sont grisés (pas de contenu en ligne), les panneaux de réglages et les préréglages ne sont pas cherchés
- [ ] Rechercher et remplacer du texte (règles de PhotoCraft) : les calques de texte masqués ou verrouillés sont
      sautés sans l'avertissement de Photoshop ; l'occurrence trouvée n'est pas surlignée dans le texte (seul son
      calque devient actif) ; la boîte ne cherche pas depuis le curseur pendant la saisie d'un texte
- [ ] Copier CSS (règles de PhotoCraft) : pas de border-radius (Imagine ne garde pas le rectangle arrondi ou
      l'ellipse d'une forme, seulement son tracé) ; le texte de point est placé au coin de ses pixels, non d'après
      les mesures de sa police ; line-height vaut toujours 1.2
- [ ] Fichier › Informations : seule la catégorie Élémentaire se modifie (Données brutes montre son XMP), les dix
      autres sont grisées, Modèles… aussi ; le XMP est gardé dans les PNG et le format natif, pas dans les JPG
      (seul le copyright y passe, en commentaire, à l'exportation)
- [ ] Imprimer (mise en page et repères de PhotoCraft) : la gestion des couleurs se limite à « L'imprimante gère
      les couleurs » et « Pas de gestion des couleurs » (profil, mode de rendu, épreuve grisés) ; Description, Fond,
      Contour et les options PostScript sont grisés (Description imprime le texte de Fichier › Informations) ; le format du papier est aussi dans la boîte (Photoshop le
      laisse aux paramètres de l'imprimante) ; « Enregistrer au format PDF » est ajouté à la liste des imprimantes
- [ ] Exporter sous : SVG et les métadonnées « Copyright et coordonnées » sont grisés ; l'aperçu n'a ni zoom ni vue
      côte à côte ; « Convertir en sRVB » n'a pas d'effet (le document est déjà en sRVB) ; le GIF est réduit à 256
      couleurs par la palette de Qt
- [ ] Echelle basée sur le contenu (règles de PhotoCraft) : l'aperçu est calculé sur une copie réduite (256 px) ; le
      point de référence reste au centre (grisé). Sur l'arrière-plan, la place laissée prend la couleur
      d'arrière-plan
- [ ] Rogner et redresser les photos (règles de PhotoCraft) : cherche sur l'image fusionnée, pas sur le calque
      actif ; les documents s'appellent « … copie 1 », « … copie 2 »
- [ ] Déformation (règles et styles de PhotoCraft ; Cylindre et ses cinq poignées, grille Personnalisée… et choix de
      plusieurs ancres faits) : les flèches déplacent tout le cylindre (PhotoCraft choisit une poignée par Page
      précédente et suivante, sans place pour ce focus dans le canevas d'Imagine) ; un cylindre vertical ou distordu
      lu dans un PSD reste illisible, comme dans PhotoCraft (seul l'horizontal a été mesuré). Taille de grille
      personnalisée ramène une valeur hors de 1 à 50 par le champ de Qt, sans l'alerte « Valeur la plus proche
      insérée ». Les noms français des styles sont à vérifier sur Photoshop. Un calque de texte ne se déforme
      pas (Photoshop passe par Déformer le texte)
- [ ] Transformation manuelle : (Torsion et Perspective sont faites : coins libres, Ctrl sur
      un coin, Ctrl + Alt + Maj pour la perspective ; un calque de texte ne se tord pas), point de référence toujours au centre (son emplacement est grisé), pas de
      positionnement relatif. Sans masque délié, l’aperçu ordinaire reste au-dessus des autres calques en
      mode Normal. Annuler (Ctrl+Z) abandonne la transformation en dehors des pas de grille et de boîte. Photoshop demande s'il faut appliquer la transformation avant une autre commande ; Imagine
      l'applique sans demander
- [x] Rotations et symétries d'Edition › Transformation : avec une sélection, seuls les pixels sélectionnés tournent
      (autour du centre de leur cadre) et la sélection les suit, comme Photoshop
- [ ] Préférences : seuls les réglages des info-bulles, du zoom (molette, zoom animé, le zoom redimensionne les
      fenêtres, zoomer sur le point cliqué), du dossier de modules externes supplémentaires, de la liste des fichiers récents,
      de la réduction automatique des panneaux d'icônes (Espace de travail), de l'exportation rapide (format SVG et ancienne fonction « Exporter sous » grisés), des états d'historique, du
      processeur graphique, des résolutions d'impression et d'écran, du placement et la réinitialisation sont faits. Les autres sont
      présents et grisés, et plusieurs pages (Intégrations IA, Journal de l'historique,
      Disques de travail, Repères, Modules externes, Texte, Commandes améliorées) n'ont qu'une
      note. « Paramètres RAW par défaut… » reste grisé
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
- [ ] Groupes. Remplir et l’échelle basée sur le contenu restent grisés sur un groupe. La présence d’un calque
      de texte grise torsion, perspective et déformation.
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
- [ ] Sélecteur de couleurs : « Bibliothèques de couleurs » grisé
- [ ] Icônes : jeu Lucide en attendant des icônes dessinées sur celles de Photoshop ; plusieurs outils d'un
      même groupe partagent une icône
- [x] Barre d’outils sur plusieurs colonnes quand la fenêtre est trop basse. Le nombre choisi revient en agrandissant la fenêtre.
- [x] Panneau Réglages : « Ajouter un réglage » et les seize boutons des calques de réglage, en trois rangées
- [ ] Réglages : icônes de Lucide, pas celles de Photoshop ; pas de « Paramètres prédéfinis de réglage » (version
      récente de Photoshop) ; la boîte du réglage s'ouvre à la place du panneau Propriétés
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
- [ ] Forme d'historique artistique. Les modes Obscurcir et Éclaircir et les styles « Serré bouclé long »
      et « Lâche bouclé long » restent grisés. Le moteur de PhotoCraft ne les implémente pas.
- [x] Le Pinceau de sélection affiche le masque pendant le trait dans l'une des treize couleurs de PhotoCraft.
      Soustraire est grisé sans sélection. Alt inverse le mode et le signe du curseur. Maj + clic prolonge le
      trait en ligne droite. Échap termine le geste au point atteint. Hors du geste, Entrée sélectionne l'opacité.
- [x] Contour des calques de forme : couleur (ou « Aucune couleur »), épaisseur, Options de contour (trait plein,
      tirets, points ; Intérieur, Centre, Extérieur ; extrémités et angles) ; peint par-dessus le fond, le Fond du
      panneau Calques ne dose que le fond (PhotoCraft) ; enregistré, pixellisé avec la forme
- [ ] Contour des formes : couleur unie seulement (pas de dégradé ni de motif), « Plus d'options… » grisé
      (tirets personnalisés) ; une transformation garde l'épaisseur du contour, comme Photoshop
- [x] Formes : Maj, Alt, Maj + Alt au début du glisser ajoutent la forme au calque de forme choisi (Combiner,
      Soustraire, Intersection), comme Photoshop ; les touches gardent ensuite leur rôle
- [x] Formes : L et H de la barre d'options montrent la taille du calque de forme choisi et la changent (depuis
      son coin haut gauche ; le lien garde les proportions)
- [ ] Formes : le
      panneau Propriétés n'a pas les rayons par coin ni l'angle des formes ; les formes prédéfinies sont
      celles de PhotoCraft (les bibliothèques de Photoshop ne sont pas libres) ; le panneau Formes ne permet ni de
      glisser une forme sur l'image, ni de renommer, supprimer ou ranger les formes ; le Trait n'a pas de boîte de
      dialogue au clic ; une transformation manuelle d'un calque de forme montre son rendu en aperçu, comme un calque
      de pixels, et ignore la sélection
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
- [ ] Tracés : « Aligner les bords » et le Lasso magnétique de la Plume libre sont grisés ; le menu du panneau n'a pas « Options de
      panneau… » ; la Plume de courbure place ses tangentes au tiers des cordes (règle
      estimée) et Alt + clic y pose un sommet ;
      la Sélection directe ne fait pas de rectangle de sélection des points ; les flèches ne déplacent pas les
      points ; la Plume libre ajuste ses courbes par la méthode de Schneider (PhotoCraft place ses points autrement)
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
- [ ] Outil Plan de travail. Comme dans PhotoCraft, les trois autres options de l’engrenage restent grisées.
- [ ] Barre des tâches contextuelle (disposition de PhotoCraft) : texte saisi, transformation manuelle, sélection,
      masque de fusion ciblé, recadrage, cadre, calque de forme (rectangle dynamique), calque de remplissage dégradé
      et calque d'image. Il manque encore celle
      du calque détouré (Supprimer l'arrière-plan manque) ; les pastilles Fond et Contour de
      la barre des formes ne prennent qu'une couleur unie (pas de dégradé ni de motif, comme le panneau Propriétés) ; Supprimer l'arrière-plan grisé (IA) ; libellés du menu ⋯
      et bulles traduits de l'anglais (PhotoCraft n'a pas de traduction) ; la position épinglée vaut pour la vue, pas
      pour l'écran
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
- [ ] Objets dynamiques (règles de PhotoCraft quand celles de Photoshop ne sont pas connues). Le cadre
      de Transformation manuelle reste aligné sur la page, pas sur
      l'objet tourné, et L et H ne sont pas relatifs à la taille d'origine du contenu ; un objet déformé ne se
      convertit pas en calques (il faut le pixelliser) ; « Ouvrir en tant qu'objet
      dynamique » nomme le document « nom-1 » (PhotoCraft) ; les objets des bibliothèques Creative Cloud et les
      fichiers PSB ne sont pas gérés ; le badge du panneau Calques est dessiné, pas l'icône de Photoshop
- [x] Nuages, Nuages par différence et Fibres suivent le cadre du contenu placé sur un objet dynamique.
      Le motif se déplace avec lui, même hors de la page. Fibres et Onde conservent le motif choisi avec
      « Randomiser » à la réouverture et dans Dernier filtre. Annuler préserve le dernier filtre validé.
- [x] Dispersion sur objet dynamique (#7423). Les réglages et la carte incorporée sont conservés dans le
      fichier Imagine. La boîte peut reprendre ou remplacer la carte. Comme dans PhotoCraft, l’incorporation
      garde deux couches de 8 bits et accepte jusqu’à 16 777 216 pixels.
- [ ] Filtres dynamiques (règles de PhotoCraft quand celles de Photoshop ne sont pas connues) : les filtres dont
      les réglages ne sont pas tous dans les champs de leur boîte restent grisés sur un objet dynamique (Fluidité,
      Correction de l'objectif, rendus
      Flammes, Cadre et Arbre) ; les modules externes ne deviennent pas des filtres dynamiques ; un filtre lu dans
      un fichier est reconstruit en rejouant sa boîte, cachée ; le masque filtrant peint n'est appliqué qu'à la
      fin du trait ; l'aperçu d'un filtre modifié montre aussi les filtres
      du dessus ; libellés du menu du clic droit et de la boîte d'options traduits de l'anglais ; dans un PSD, les
      réglages d'Image › Réglages gardés en filtres dynamiques sont Niveaux, Courbes (points ou crayon), Teinte/
      Saturation (le jeu caché de « Redéfinir » perdu, PhotoCraft n'ayant pas de place pour lui dans HStr), Négatif, et
      Tons foncés/Tons clairs à ses seules valeurs par défaut ; un Tons foncés/Tons clairs réglé autrement et les autres
      réglages (Luminosité/Contraste, Vibrance, Balance des couleurs…) ne sont pas écrits, comme dans PhotoCraft
- [x] Outil Image (règles de PhotoCraft). L’image devient un objet dynamique sauf si le calque est vide.
      Convertir en cadre donne à un texte un cadre rectangulaire. La vue, Propriétés et les deux vignettes de
      Calques permettent de cibler le cadre, son image ou les deux. Le masque de fusion reste distinct.
      Le nom « Cadre Rouge » suit la traduction d’Imagine, sans vérification sur un Photoshop français.
- [ ] Pinceau de réglage (règles de PhotoCraft) : Lumière, « Clarté et suppression de la brume » et Grain grisés
      (Imagine n'a pas ces réglages) ; « Couleur et vibrance » est la Vibrance (sans température ni teinte) ; la
      Correspondance de la couleur part sans table (le look intégré de Photoshop n'est pas à nous). La barre des
      tâches contextuelle manque encore pour cet outil
- [x] Pinceau mélangeur (PhotoCraft). Alt + clic charge l'image sous la forme ou la seule couleur du point
      avec « Charger uniquement les couleurs unies ». La vignette montre la charge du prochain trait, y compris
      le prélèvement de 64 × 64 pixels et sa transparence. Elle suit le nettoyage et la couleur de premier plan.
- [ ] Annotation : Fichier › Importation › Annotations… reste grisé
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
- [ ] Informations : pas de ligne
      d'aide de l'outil, pas de menu du panneau (options d'affichage), L et H ne suivent ni le cadre de
      recadrage ni la Règle ; « Doc » avec calques est une estimation (étendue de chaque calque et masques)
- [x] Panneau Navigation : vignette, cadre rouge de la vue (clic ou glisser pour déplacer), champ et curseur du
      zoom, boutons zoom arrière et avant
- [ ] Navigation : pas de Ctrl + glisser pour tracer la zone à afficher, ni de menu du panneau (couleur du cadre)
- [x] Panneau Histogramme : couches du mode du document, source, statistiques, niveau
      survolé ou plage glissée ; la sélection limite les pixels comptés
- [ ] Histogramme : vues compacte (par défaut), étendue et de toutes les couches, Afficher les statistiques, Afficher
      les couches en couleur, Actualisation sans cache (menu du panneau, gardés d'une session à l'autre) ; reste :
      « Composite de réglage » grisé ; tous les pixels sont comptés (niveau de cache 1)
- [ ] Panneaux Bibliothèques, Scripts
- [x] Formes (Fenêtre › Formes) : taille, groupe « Formes générales » (paires Rond flou / Rond dur de Photoshop, puis
      les formes rondes de PhotoCraft), vignette de la pointe et du trait ; un clic choisit la forme de l'outil
      actif (taille gardée pour les formes rondes, mode, opacité, flux et pression de la barre d'options gardés :
      règle de PhotoCraft) ; bouton Paramètres de forme
- [ ] Formes : les groupes Formes sèches, humides et effets spéciaux (pointes échantillonnées, textures) manquent ;
      Créer un groupe, Créer une forme et Supprimer sont grisés.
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
- [ ] Symétrie : Ondulation, Cercle, Spirale, Lignes parallèles et « Transformer la symétrie » sont grisés ; un choix du
      papillon ne crée pas de tracé de symétrie dans le panneau Tracés (la symétrie d'après un tracé du panneau est
      faite) ; l'axe reste au centre du document où il a été choisi
- [x] Pointes échantillonnées (Edition › Définir une forme prédéfinie…) : la sélection, ou tout le document, de
      l'image fusionnée devient une pointe (noir = pleine peinture, blanc ou transparent = aucune ; recadrée, 5000 px
      au plus), à la fin de la liste du panneau Formes, gardée d'une séance à l'autre, choisie pour l'outil ; la pointe
      suit la taille, l'angle, l'arrondi et les retournements (règles de PhotoCraft, sampled_brush)
- [ ] Pointes échantillonnées : le curseur reste un cercle (Photoshop montre le contour de la pointe) ; le gris est
      tiré de la luminance, pas de l'espace de travail Gris ; pas de dossiers ni de renommage dans le panneau Formes
- [ ] Paramètres de forme : Texture, Forme double, Pose du pinceau et
      Protéger la texture présents et grisés ; « Échelle d'inclinaison » et « Projection du pinceau » grisés ;
      sans stylet, l'inclinaison est nulle, la molette à 1, la rotation à 0 ; les réglages ne sont pas enregistrés
      dans des formes prédéfinies (bouton Créer une forme grisé)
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
- [ ] Jeux PhotoCraft. Les identifiants d'outils inconnus d'Imagine entraînent le refus du fichier entier.
      Seuls les réglages pris en charge dans la barre d'options sont appliqués.
- [x] Panneau Touches de modification (Fenêtre) : Maj, Ctrl et Alt restent enfoncés tant que leur bouton est coché, pour
      les clics, traits et la molette sur l'image (comme PhotoCraft : touches verrouillées)
- [ ] Menus des panneaux (bouton en haut à droite de chaque panneau) : bouton « Menu du panneau » sur chaque zone, avec
      Groupe d'onglets en tête (#19814), puis les lignes du panneau, puis celles du dock (Faire flotter, Ancrer le
      panneau, Déplacer le panneau vers, Fermer, Fermer le groupe d'onglets, Réduire, Monter et Descendre le groupe,
      Faire flotter le groupe d'onglets). Lignes propres au panneau faites pour Couleur, Actions, Historique, Couches,
      Caractère, Outils prédéfinis (celles de leur menu du clic droit), Nuancier, Paramètres de forme (Effacer les commandes de
      forme ; Nouvelle forme prédéfinie grisée comme « Créer une forme », verrous et Texture absents), Calques (ordre de PhotoCraft, Options de filtrage › Afficher les
      filtres), Histogramme (vues et cases) et Informations (Échantillonnages de couleur : cache les points dans la vue
      et le panneau) ; Tracés, Paragraphe et Compositions n'en ont pas (PhotoCraft), Propriétés (masque de fusion pour cible : options et
      chargements en sélection), Motifs et Dégradés (renommer, supprimer, importer et exporter),
      Styles (vues, Nouveau groupe…,
      Charger…, Enregistrer… : le style choisi, sinon tous). Styles de caractères et de paragraphes : Effacer le
      remplacement, Redéfinir, Nouveau, Dupliquer (copie juste après sa source), Supprimer, Options ; « Sélectionner
      tous les styles inutilisés » grisé (PhotoCraft le montre sans rien faire). Dans le menu Calques,
      le cas du calque d'index transparent reste à distinguer. Écart : Réduire est grisé (ADS ne réduit pas
      une zone à sa barre d'onglets)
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
- [ ] Panneau Historique : Options d'historique › « Autoriser l'historique non
      linéaire » grisé (pas encore fait) et « Rendre les modifications de visibilité des calques annulables » coché et
      grisé (elles le sont toujours)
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
- [ ] Raccourcis des commandes grisées montrés dans les menus mais inactifs tant que la commande n'est pas faite
- [x] Les tests d'interface et les captures de `ui_test` utilisent le thème sombre d'Imagine dès la première fenêtre.
- [x] Les flèches de la barre d'options donnent accès aux réglages des pinceaux, de la Forme d'historique
      artistique et des outils de retouche même quand la fenêtre est étroite.
- [x] Champ de zoom modifiable dans la barre d'état, menu des informations du document (Tailles du document,
      Profil, Dimensions, Échelle de mesure, Tailles du disque de travail, Efficacité, Durée, Outil actif,
      Progression de l'enregistrement, Nombre de calques ; choix gardé)
- [ ] Barre d'état : « Exposition 32 bits » grisé ; le texte de « Objets dynamiques » est traduit
      de l'anglais ;
      tailles du document estimées d'après les tuiles des calques ; la barre est
      au bas de la fenêtre, pas sous chaque document
- [x] Documents côte à côte et flottants (menu Fenêtre › Disposition)
- [ ] Trait blanc d'un pixel entre les panneaux et le bord où l'Historique est replié
- [ ] Libellés des menus à relire avec la version française de Photoshop
- [ ] Outil Déplacement : avec une sélection, les pixels
      déplacés sont posés à chaque mouvement (pas de pixels flottants qu'on peut encore déplacer sans perte au
      bord du calque)
- [x] Outils de sélection : glisser à l'intérieur de la sélection (mode Nouvelle sélection) ou flèches pour
      déplacer son contour ; barre d'espace pendant le tracé pour déplacer le rectangle, l'ellipse ou la forme
- [x] Outils de sélection : Alt au relâchement du lasso pour passer au lasso polygonal (relâcher Alt ferme la
      sélection) ; rangée et colonne d'un pixel qui suivent le pointeur jusqu'au relâchement
- [x] Outils de sélection : « Sélectionner et masquer… » de la barre d'options ouvre l'espace de travail, même sans
      sélection (PhotoCraft)
- [x] Remplir : contenu « Historique » (et Ctrl + Alt + Retour arrière) d'après la source de la Forme d'historique, calque,
      masque ou couche alpha ; un calque que la source n'a pas y est transparent, l'arrière-plan blanc (#17465) ; grisé
      sans source de la taille, du mode et de la profondeur du document (#17464)
- [ ] Remplir : « Script » du motif grisé ; avec « Contenu pris en compte »,
      pas de rotation, d'échelle ni de symétrie des sources
- [x] Dégradé : sélecteur de dégradés prédéfinis dans la barre d'options, arrêts de couleur et d'opacité,
      « Transparence », « Méthode » (Perceptuelle, Linéaire, Classique, Lisse, Bandes ; Lisse par défaut, cuite à
      Lissage 100 % comme le tracé de PhotoCraft)
- [x] Éditeur de dégradé (clic sur l'aperçu de l'outil Dégradé, de la Courbe de transfert, du remplissage en
      dégradé et de l'incrustation de dégradé) : paramètres prédéfinis, nom, lissage, arrêts de couleur et
      d'opacité, milieux, groupe Arrêts ; méthodes Perceptive, Linéaire, Classique et Lisse (cuisson de PhotoCraft)
- [ ] Éditeur de dégradé : type Bruit grisé (Nouveau : le dégradé entre dans le premier groupe ; Importer et
      Exporter : fichiers .grd) ;
      lissage à 0 % par défaut hors Courbe de transfert du menu Image (Photoshop ouvre ses dégradés à 100 %) ;
      dans la Courbe de transfert et les
      calques de remplissage, premier plan et arrière-plan deviennent des couleurs fixes ; pas de dégradé
      modifiable après coup sur le document
- [ ] Pot de peinture : la région est cherchée sur tout le document en mémoire
- [x] Afficher › Extras (Ctrl+H) pour masquer le contour de la sélection
- [ ] Icône « Sélectionner l'intersection » dessinée pour Imagine (pas dans le jeu Lucide installé)

### Reste à faire pour finir la base, dans l'ordre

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

## 1. Moteur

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
- [ ] Calculs qui passent encore par 8 bits (les pixels changés perdent leur précision, les autres restent exacts) : filtres
      Filter Factory (leurs formules comptent en 256 niveaux) ; image d'un contenu d'objet dynamique en bichromie ou multicouche
- [x] Masques de fusion, masques filtrants, couches alpha et de ton direct à la profondeur du document (16 et 32 bits) :
      fusion, peinture, filtres, transformations, conversions, Appliquer une image et Opérations, `.imagine`, PSD, TIFF. La
      sélection reste en 8 bits à toute profondeur, comme dans PhotoCraft
- [ ] Modes et profondeurs, écarts avec PhotoCraft : encres d'une image multicouche imprimées à l'écran en 8 bits (leurs
      valeurs, elles, sont exactes) ;
      couleurs des calques (texte, fond, effets) gardées en sRVB 8 bits, converties au format du document à la fusion ;
      en 32 bits, ces couleurs sont converties de sRVB en linéaire (PhotoCraft peint la valeur brute) ; Vibrance
      fusionnée seulement au premier niveau ; courbes de bichromie par points de 10 % ; Correspondance de couleurs
      grisée en CMJN et Lab (PhotoCraft la laisse active puis échoue) ; éclaircies du Flou de l'objectif corrigées en
      CMJN ; Lab hors gamme non identique en Luminosité/Contraste
- [ ] Niveaux, Courbes et Mélangeur de couches par encre ou composante (C, M, J, N, L, a, b) ; Couches et « Fondre si »
      des options de fusion grisées en CMJN et Lab
- [ ] Gestion des couleurs : « Demander lors du collage » grisé ; Convertir en profil sans « Aplatir les objets
      dynamiques » ; « Fondre le texte avec un gamma » absent ; profil de l'écran à choisir à la main (« Automatique » :
      sRVB) ; Appliquer une image : 3 cas comparés sur 280 diffèrent de PhotoCraft (RVB 8 bits semi-transparent)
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
- [ ] Calques vers fichiers : types BMP, JPEG, PDF, PSD, TIFF et PNG-24 (Targa et PNG-8 grisés) ; qualité JPEG de 0 à
      12 (case Qualité, comme PhotoCraft) et compression TIFF (Sans, LZW, ZIP ; JPEG grisé)
- [ ] Traitement par lots : sources Importer et Bridge grisées (pas de modules d'acquisition ni d'Adobe Bridge) ;
      « Supprimer les boîtes de dialogue d'options d'ouverture » et « … avertissements de profil colorimétrique »
      sans effet (Imagine n'en ouvre pas) ; avec la destination Dossier, chaque document est enregistré dans le
      format de son fichier (celui d'Imagine s'il n'en a pas d'enregistrable), comme une copie, puis fermé. Créer
      un droplet… reste grisé (il faudrait un petit programme à part)
- [ ] Panneau Actions : seules les commandes de menu s'enregistrent (avec les réglages de leur boîte, relevés champ
      par champ) ; pas les opérations des panneaux (Calques, Couches, Tracés…), ni les tracés des outils (« Permettre
      l'enregistrement d'outil » et « Insérer des tracés » grisés), ni les boîtes de fichier (Enregistrer sous…
      redemande le fichier à la lecture). Les actions s'enregistrent en JSON (`*.json`), pas au format `.atn` de
      Photoshop, qui n'est pas lu. L'ensemble « Actions par défaut » est vide et les bibliothèques (Commandes,
      Cadres, Effets d'image…) sont grisées : leurs actions sont faites d'opérations qu'Imagine n'enregistre pas
      encore. Touches de fonction F2 à F12 (avec Maj, Ctrl) prioritaires sur les raccourcis des menus, sans
      avertissement quand la touche sert déjà ; « Interrompre pour l'annotation audio » grisé (pas d'annotations
      audio)
- [ ] Styles de caractères et de paragraphes : un style s'applique à tout le calque de texte (Imagine n'a pas de
      mise en forme par plage) ; un style de paragraphe ne retient que les réglages du panneau Paragraphe (Photoshop y
      met aussi les formats de caractères) ; « Aucun » garde la mise en forme du calque ; les boîtes d'options n'ont
      qu'une page (pas de couleur ni de fonctions OpenType) ; pas de menu de panneau ; libellés traduits de l'anglais
- [ ] Compositions de calques (règles de PhotoCraft) : la case « Sélection de compositions de calques d'objets
      dynamiques » est grisée (les objets dynamiques n'ont pas de compositions de calques) ; le menu du panneau s'ouvre par clic droit (pas de bouton de
      menu en tête du panneau) ; Compositions de calques vers fichiers écrit BMP, JPEG, PDF, PSD, TIFF et PNG-24 (Targa
      et PNG-8 grisés) ; libellés français traduits de l'anglais, pas relevés sur un Photoshop
      français
- [ ] PDF (règles de PhotoCraft 0.24.6) : toujours écrit en RVB 8 bits, sans tons directs, CMJN, niveaux de gris ni profil
      ICC ; les pages se lisent en pixels (un PDF modifiable n'existe que dans la ligne de
      commande de PhotoCraft) ; EPS et `.ai` enregistré sans PDF non lus (PhotoCraft a son propre interpréteur PostScript) ;
      un JPEG de qualité 12 garde la chrominance réduite (l'écrivain JPEG de Qt ne sait pas l'éviter). Ajouts : résolution et
      pages à lire dans Préférences › Gestion des fichiers (réglables seulement par script dans PhotoCraft) ; « Inclure le
      nom du plan de travail » de Photoshop reste dans « Plans de travail en PDF ». Corrigé par rapport à PhotoCraft : le
      texte sélectionnable a la hauteur de sa ligne (les lignes se mélangeaient à la copie)
- [ ] Plans de travail vers fichiers et en PDF (règles de PhotoCraft) : types BMP, JPEG, PDF, PSD, TIFF et PNG-24
      (Targa et PNG-8 grisés) ; les Options de nom n'ont pas de choix de style de
      police ; les plans qui chevauchent sont fusionnés dans l'image ;
      libellés français des deux boîtes traduits de l'anglais, pas relevés sur un Photoshop français
- [ ] Appliquer une image et Opérations : pas de Masque (case présente et grisée) ; sources limitées aux
      calques de pixels et aux documents ouverts de même taille ; Appliquer une image cible le calque, pas
      une couche ni un masque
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
- [ ] Plage de couleurs. Détecter les visages reste grisé faute de détecteur dans PhotoCraft. Charger et
      Enregistrer restent grisés en l'absence de prise en charge du format de réglages.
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
- [ ] Déformation de perspective. La commande reste grisée sur un objet dynamique, un calque de texte,
      de forme ou de remplissage et sur l'arrière-plan, comme la marionnette. Le masque vectoriel ne suit
      pas. Il manque le message d'aide animé et la vérification des bulles des trois boutons de redressement
      sur un Photoshop français.
- [x] Déformation de la marionnette. H masque les épingles. L'angle automatique suit la rotation du triangle
      sous l'épingle, y compris au début d'une rotation avec Alt. Inser pose une épingle. Page précédente et
      suivante, Début, Fin, Ctrl+A et les flèches permettent de choisir et de déplacer les épingles. La pose
      et son glisser forment un seul geste annulable, Échap le reprend sans quitter la déformation.
- [x] Menu des épingles de la marionnette (#16734). Le clic droit sur le maillage propose la pose.
      Sur une épingle, la rotation automatique et la profondeur s'appliquent à elle seule et Supprimer
      au groupe choisi. Les deux menus proposent la sélection ou la suppression de toutes les épingles
      et l'affichage du maillage.
- [ ] Déformation de la marionnette. La commande reste grisée sur un objet dynamique, un calque de texte,
      de forme ou de remplissage et sur l'arrière-plan. Seuls les pixels sélectionnés se déforment si une
      sélection est active. La sélection reste en place et le masque vectoriel ne suit pas. Les bulles des
      boutons de profondeur restent à vérifier sur un Photoshop français.
- [x] Galerie de filtres. Découpage suit les contours communs aux zones, place les sommets d'après
      les pixels mélangés du bord, conserve les angles vifs et simplifie les polygones selon Simplicité
      et Fidélité. Le remplissage tient compte de la surface couverte dans chaque pixel.
- [ ] Galerie de filtres. Les noms des filtres viennent d'une table de traduction de Photoshop CC. Les
      libellés des réglages et des choix restent à vérifier sur un Photoshop français. « Charger une
      texture… » manque pour Placage de texture, Sous-couche, Pastels, Crayon Conté et Verre. Les vignettes
      utilisent l'image ouverte et la première ouverture montre Crayon de couleur. La préférence « Afficher
      tous les groupes et noms de la Galerie de filtres » reste grisée.
- [x] Galerie d'effets de flou. Les poignées se règlent directement sur la vue, en tenant compte du
      zoom, de la rotation et de la sélection. Jusqu'à 64 épingles par flou de profondeur de champ,
      de diaphragme ou de rotation, chacune avec sa propre intensité. Anneaux, axes, arrondi, contour
      progressif, largeur et transition de la bande, orientation et points du tracé sont déplaçables.
      Les cinq effets cochés se cumulent. Dernier filtre et les actions enregistrées conservent les
      épingles. Sur un objet dynamique, elles suivent les limites du contenu avant filtrage et se
      modifient à nouveau après réouverture du fichier Imagine.
- [ ] Galerie d'effets de flou. Les réglages restent dans une boîte à côté de l'image. Le flou de tracé
      n'accepte qu'un tracé. Distorsion, Flou centré, Modifier les formes de flou, les effets bokeh, de
      mouvement et le bruit restent à faire.
- [x] Eclairage. Jusqu’à 16 lumières indépendantes sur l’image, avec couleur et intensité. Le spot a
      une cible et un cône réglables, le point une portée et la lumière infinie un angle et une élévation.
      Texture avec relief inversable. Réglages conservés dans les actions et les filtres dynamiques.
- [ ] Eclairage garde une boîte de réglages à côté de l’image. Les paramètres prédéfinis restent grisés
      et la couleur de l’ambiance n’est pas réglable.
- [x] Halo et Flou de forme dans les actions et sur un objet dynamique. Le centre du halo suit les limites
      du contenu avant filtrage. Le tracé de la forme est conservé dans le fichier Imagine même si
      la bibliothèque change. Sa vignette reste affichée pendant l’édition du filtre.
- [x] Flou de forme. Les neuf empreintes de PhotoCraft sont disponibles avec leurs vignettes.
      Forme personnalisée ouvre la bibliothèque. La convolution respecte l’orientation du tracé,
      les trous et la couverture partielle des contours. Les sommes de lignes sont réutilisées par bandes.
- [ ] Flou de forme. La bibliothèque de formes personnalisées contient les formes d’Imagine. Les
      identifiants de formes des actions ATN de Photoshop ne sont pas importés.
- [ ] Réduction du bruit : le mode Avancé (réglages par couche) et Enregistrer une copie des paramètres sont
      grisés
- [x] Transformer la sélection (#5297). Le contour animé suit la transformation du masque ou des pixels
      sélectionnés, y compris en perspective et en déformation. Les trous restent visibles. Le déplacement
      basé sur le contenu respecte aussi la visibilité des contours et anime la zone déplacée.
- [x] Mode Masque (#17492, #19852) : quitter le mode après avoir effacé toute la sélection avertit « Aucun
      pixel n'est sélectionné ». « Ne plus afficher » reste indépendant de la Baguette magique. Un clic ou
      dépôt sur la corbeille du panneau Couches rend la sélection. Une copie devient une couche alpha ordinaire
- [x] Tracés et calques de forme vectoriels (panneau Tracés, plumes, sélection de tracé, outils de forme, calques de
      forme, masques vectoriels)
- [ ] Plans de travail, compositions de calques, tranches, annotations, repères, grille
- [ ] Montage (animation par images et vidéo)
- [x] Affichage par la carte graphique
- [ ] Sortie HDR
- [ ] Carte graphique pour les aperçus en direct (transformation, calques de réglage, filtres) ; le calcul
      final reste sur le processeur
- [ ] Pyramide d'affichage : limite de mémoire (aujourd'hui toutes les tuiles vues sont gardées)
- [ ] Très grands documents (PSB, plus de 30 000 px) sans tout charger en mémoire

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

Reste aussi, pour chaque outil : sa barre d'options, son menu contextuel, ses touches de modification.
Pour le pinceau : formes prédéfinies, forme importée d'une image (`.abr`), texture, forme double, pose du
pinceau (dynamique de forme, diffusion, dynamique de la couleur, transfert, lissage et symétrie sont faits).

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
- [ ] Rendu vidéo…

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
      courbe de réponse de Debevec et Malik, suppression des fantômes, 32/16/8 bits et les quatre méthodes ; sans
      aperçu en direct ni courbe de tonalité dans la boîte, comme le formulaire de PhotoCraft)
- [x] Photomerge…

**Scripts**

- [x] Processeur d'images…
- [x] Supprimer tous les calques vides
- [x] Aplatir tous les effets de calque
- [x] Aplatir tous les masques
- [x] Gestionnaire d'événements de script… (PhotoCraft : huit événements, script ou action du panneau Actions, case
      d'activation ; la boîte suit la disposition de Photoshop)
- [x] Chargement des fichiers dans une pile…
- [ ] Chargement de plusieurs fichiers DICOM… (grisé : PhotoCraft ne le fait pas, sa commande renvoie toujours une erreur)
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
- [ ] Paramètres RAW par défaut…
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
- [ ] Clarté et correction du voile… (grisé comme dans PhotoCraft, #17622 : réglage spatial, alors que les calques de
      réglage s'appliquent pixel par pixel ; le calcul existe, Filtre de développement RAW)
- [ ] Grain… (grisé, même raison)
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

- [x] Texte
- [x] Forme
- [x] Fond
- [x] Masque vectoriel
- [x] Objet dynamique
- [ ] Vidéo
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
      Avant, histogramme, annulation, paramètres `.xmp` ; filtre dynamique. Écarts : pas de pipettes d'échantillonnage ni
      d'affichage de l'écrêtage, l'aperçu est la copie réduite entière, sans zoom)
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
- [ ] Montage
- [x] Outils prédéfinis
- [x] Options
- [x] Outils
- [x] Barre des tâches contextuelle
- [x] Accueil

## 4. Formats de fichiers

| Format | PhotoCraft | Imagine |
|---|---|---|
| PNG, JPEG, WebP, TIFF, BMP | lecture et écriture | lecture et écriture, image aplatie : PNG 8 et 16 bits, JPEG RVB, gris et CMJN, TIFF 8, 16 et 32 bits en RVB, gris, CMJN et Lab, avec le profil ICC ; pas de calques ni de JPEG dans les TIFF |
| OpenEXR, Radiance HDR | lecture et écriture | lecture et écriture en 32 bits ; EXR : pas de PXR24, B44, DWA ni de couches sous-échantillonnées, une seule partie |
| GIF, ICO, XPM, SVG (pixellisé) | lecture (écriture pour GIF, ICO) | lecture selon les modules Qt installés |
| Format natif à calques | `.pcraft` | `.imagine` : lecture et écriture |
| PSD, PSB | lecture et écriture | lecture et écriture avec calques (écarts ci-dessous) |
| OpenRaster `.ora` | lecture et écriture | lecture et écriture : calques, groupes, modes, verrous ; PNG 8 ou 16 bits (32 bits enregistrés en 16 bits) ; pas de PNG flottant à la lecture (Qt n'en lit pas) |
| Krita `.kra`, `.krz` | lecture | lecture : calques de peinture RVBA et gris 8 et 16 bits, groupes, masques de transparence, modes, profil ; autres espaces : l'image fusionnée seule, sans calques (comme PhotoCraft) |
| GIMP `.xcf`, `.xcf.gz`, `.xcfgz` | lecture | lecture (`core/xcf.h`, craft-xcf de PhotoCraft) : versions 0 à 26, tuiles brutes, RLE et zlib ; RVB, gris et indexé (ouvert en RVB) ; entiers 8 et 16 bits (32 bits ouverts en 16), flottants 16, 32 et 64 bits (ouverts en 32) ; calques, groupes (chemins d'éléments, passe-transmission, repliés), masques, modes, opacité, visibilité, verrous, étiquettes, masques d'écrêtage, couches alpha, sélection, repères, résolution, profil, commentaire ; texte, vectoriel et liés en pixels ; sélection flottante, effets non destructifs et tracés signalés et laissés de côté (comme PhotoCraft) |
| Paint.NET `.pdn` | lecture | lecture (`core/pdn.h`, craft-pdn de PhotoCraft, avec son lecteur NRBF) : PDN3, calques de pixels BVRA 8 bits, noms, visibilité, opacité, modes (champ `blendMode` ou anciennes `UserBlendOps`) ; métadonnées signalées |
| Affinity `.af`, `.afphoto`, `.afdesign`, `.afpub` | lecture | à faire (PhotoCraft le lit : `crates/io/src/affinity.rs` et craft-affinity) |
| Targa, DDS, FITS, DPX/Cineon, Amiga IFF, Netpbm (PBM/PGM/PPM/PAM/PFM) | lecture et écriture | lecture et écriture, image aplatie (`core/rastercodecs.h`, codecs de PhotoCraft) : Targa 8 bits gris, RVB et RVBA, palettes et RLE (un RVBA s'ouvre en arrière-plan avec la couche « Alpha 1 ») ; DDS BC1 à BC5 et non compressé (8 et 16 bits) ; FITS 8, 16, 32 et 64 bits entiers ou flottants, extensions IMAGE ; DPX 8, 10, 12 et 16 bits (écrit en 8 ou 16 bits selon le document), Cineon 10 bits ; IFF ILBM et PBM 1 à 8 et 24 plans ; Netpbm P1 à P7 et PFM, 8, 16 et 32 bits, CMJN en PAM |
| QOI, PCX, DICOM | lecture | lecture : QOI RVB et RVBA ; PCX 1 à 8 bits, palettes EGA et VGA, 24 bits ; DICOM non compressé (8 et 16 bits, MONOCHROME1/2, RVB, YBR_FULL) |
| HEIF/HEIC | lecture | à faire |
| PDF, Illustrator `.ai` avec PDF | lecture des pages en pixels, écriture | lecture (une page par plan de travail, 16 au plus) et écriture (fond aplati, formes et textes simples du haut en vecteurs, texte sélectionnable) |
| EPS, `.ai` PostScript | lecture | à faire |
| Camera Raw (DNG, NEF, ARW, RAF, 3FR…) | partiel | à faire |
| AVIF, JPEG XL, JPEG 2000, CR3 Canon | absents de PhotoCraft | à faire : occasion de faire mieux |
| Filtres Filter Factory : `.8bf` autonomes, réglages `.afs`, `.txt`, `.pff` | absents de PhotoCraft | formules lues et interprétées (Filtre › catégorie) |
| Préréglages | partiel | `.abr` formes, `.asl` styles, `.grd` dégradés, `.aco`/`.act`/`.ase`/`.gpl` nuanciers faits. `.pat` motifs en lecture et en écriture. Restent les actions `.atn` |

**PSD et PSB, ce qui reste** (vérifié contre PhotoCraft et, dans les deux sens, avec
ImageMagick en gris, RVB et CMJN ; jamais ouvert dans Photoshop, ni essayé avec un fichier de Photoshop)

- [x] Cadres PSD et PSB au format de PhotoCraft. Échange dans les deux sens en RVB 8, 16 et 32 bits.
      Les groupes, le masque vectoriel et le contour sont lisibles séparément. Les blocs pcFr, pcFc et pcFs
      rétablissent le cadre éditable. Le format de cadre propre à Photoshop reste inconnu.
- [ ] Lus et gardés dans le PSD, mais sans effet : niveaux, courbes et mélangeur par encre CMJN ou Lab,
      ancienne luminosité étendue, température et teinte de Vibrance
- [x] Dispersion dans les PSD et PSB. Les deux couches incorporées du bloc DspD sont lues, éditables
      et réécrites. Les cartes déjà incorporées sont acceptées jusqu’à 67 108 864 pixels comme dans PhotoCraft.
- [ ] Les cartes de Dispersion liées par un chemin externe et les cartes au format inconnu sont conservées
      comme filtres non modifiables dans les PSD.
- [x] Halo dans les PSD et PSB. Les quatre types d’objectif, la luminosité et les deux coordonnées
      du centre sont éditables. Les blocs de Halo, Nuages, Nuages par différence et Fibres obtenus à
      partir des exemples Photoshop de PhotoCraft sont réécrits à l’identique.
- [x] Filtre PSD non reconnu. Le descripteur reste intact, y compris les options de fusion inconnues.
      Changer l’œil, l’opacité ou le mode de fusion ne modifie que le champ correspondant.
- [x] Galerie de filtres dans les PSD et PSB. Chrome et Motif de demi-teintes sont éditables seuls
      ou en pile, avec couleurs, ordre et visibilité. Les effets masqués sont conservés. Une pile
      importée qui contient un effet inconnu reste intacte et non modifiable, comme dans PhotoCraft.
- [ ] Les 45 autres effets de galerie ne sont pas exportés en filtres dynamiques PSD.
- [x] Le fichier Imagine conserve aussi les données de filtre qui dépassent 64 Kio. Les filtres PSD
      non reconnus n’occupent pas le cache des calculs et leurs données sont conservées pour le retour en PSD.
- [x] Filtres dynamiques PSD et PSB recalculés par le moteur, même dans un objet imbriqué ou sans fenêtre.
      Négatif, Niveaux, Courbes et Teinte/Saturation sont modifiables. Tons foncés/Tons clairs se lit et
      s'écrit aux valeurs par défaut (identifiant 781 sans descripteur). Le format Imagine garde les valeurs
      personnalisées. Les réglages de Désaturation et d'Égaliser se recalculent aussi dans ce format.
- [ ] Filtres dynamiques gardés sans recalcul comme dans PhotoCraft. Tons foncés/Tons clairs avec des valeurs
      personnalisées dans un PSD, Camera Raw, Déformation de la marionnette, Déformation de perspective.
- [ ] Formes : un contour en dégradé ou en motif est rendu d'une seule couleur, une forme sans fond devient des pixels,
      la réunion de sous-tracés est approchée
- [ ] Objets dynamiques : les objets liés depuis Imagine sont incorporés. Un lien externe ou de bibliothèque et
      une déformation en cylindre gardent le rendu du PSD et les blocs originaux tant que ses pixels restent
      intacts et en place. Pas d'édition du contenu dans ce cas. Déformations ramenées à une grille 4 × 4,
      mode d'empilement non enregistré
- [ ] Texte : réglages de paragraphe pour tout le calque ; un texte sur tracé perd son tracé si on le modifie
- [ ] Les blocs inconnus d'un PSD sont réécrits dans un PSD, mais pas gardés dans un `.imagine`
- [ ] Échantillonnages de couleur non repris ; débords et groupe des tranches perdus si on les modifie ; « Maximiser la
      compatibilité : Demander » agit comme « Toujours » (comme PhotoCraft)
- [x] Corrigé par rapport à PhotoCraft : un calque de couleur unie avec un masque vectoriel est bien découpé par ce masque

## 5. Autres grands blocs de PhotoCraft

- [ ] Camera Raw : profils d'objectif, ouverture des fichiers RAW (développement, panneaux de réglage, fichiers `.xmp` et
      étalonnage : faits, Filtre de développement RAW)
- [ ] Texte : texte curviligne ; polices variables ; écritures
      de droite à gauche
- [ ] Espaces de travail dédiés : Fluidité, Galerie de filtres, Galerie d'effets de
      flou (Remplissage d'après le contenu et Point de fuite : faits)
- [ ] Automatisation : actions (enregistrement et lecture des commandes de menu : fait ; `.atn` : à faire), traitement
      par lots (fait), processeur d'images, scripts
- [ ] Ligne de commande et pilotage externe (PhotoCraft : `photocraft-cli` et serveur MCP)
- [ ] Modules d'extension (plan ci-dessous, dans l'ordre)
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
          sortie sur copie par le manifeste, en un état d’historique. À faire : préréglages, boîte en sections.
    - [x] Tests : l'exemple Invert de PhotoCraft (`tests/fixtures/invert.wasm`), l'exemple Postérisation d'Imagine
          (`examples/plugins/posterize-c`, en C), modules hostiles assemblés par `tests/wasmbuilder.h`
    - [ ] Écarts : la durée n'est vérifiée qu'entre les bandes (WAMR sans gestion des fils ne peut pas arrêter un
          appel en cours ; le budget d'instructions borne chaque bande) ; budget d'instructions plafonné à 2³¹ − 1
          par appel (compteur 32 bits de WAMR) ; l'aperçu montre le calque seul, dans la boîte et non sur le document ; pas de filtres dynamiques ni d'actions (absents d'Imagine)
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
    - [ ] Écarts : `rst` suit FilterFoundry, qui ne reproduit pas Filter Factory (images rst_1 à rst_6 différentes ;
          l'algorithme n'est pas connu) ; les filtres autonomes protégés de FilterFoundry (ressource OBFS chiffrée) ne
          sont pas lus ; les arguments d'une fonction sont évalués de gauche à droite (l'ordre de Filter Factory,
          compilé en C, n'est pas connu ; il ne compte qu'avec put ou rnd dans les arguments) ; `cnv` au bord de la
          sélection répète le bord du rectangle (Photoshop peut donner les pixels autour) ; avec rnd ou put, l'aperçu
          échantillonné ne suit pas la même suite que le résultat (comme FilterFoundry) ; un fichier de réglages n'a
          pas de noms de curseurs (« Contrôle n », « Table n »)
  - [ ] **3. Vrais `.8BF`** (plus tard, Windows d'abord ; Linux par un processus Wine) : hôte dans un processus
        séparé, pixels en mémoire partagée (comme PSFilterPdn pour Paint.NET) ; lecture des PIPL, `FilterRecord`,
        fonctions de rappel, suites PICA ; catégorie PIPL = sous-menu du menu Filtre. Compatibilité partielle : les
        gros modules du commerce vérifient souvent qu'ils tournent dans Photoshop. Vérifier la licence des en-têtes
        du SDK Adobe, ou repartir de la documentation. PhotoCraft ne le fait pas.
  - Hors de portée : panneaux CEP/UXP (applications JavaScript qui demandent l'API de script de Photoshop).
  - [x] Menu principal « Modules externes » de Photoshop (versions récentes, UXP), entre Affichage et Fenêtre :
        « Gérer les modules externes… » liste les modules WebAssembly et Filter Factory, les active ou les
        désactive (retenu), les installe et les désinstalle ; l'installation a quitté le sous-menu Filtre › Modules
        externes. Écarts : libellés français déduits (pas relevés sur un Photoshop français) ; le panneau et
        « Parcourir » restent grisés (modules UXP, boutique d'Adobe)
- [ ] Impression
- [x] Traductions : français (langue des sources) et anglais (`translations/imagine_en.ts`), choix dans
      Préférences › Interface ; les autres langues de PhotoCraft (12) restent à faire
- [x] Windows : archive construite par `.github/workflows/release.yml` (MSYS2, MinGW) ; macOS reste à faire
- [ ] macOS

## 6. Où faire mieux que PhotoCraft

Points relevés dans les retours d'utilisateurs de PhotoCraft (étude du 10 décembre 2026) :

- [ ] Réactivité : curseur et pinceau sans retard, y compris avec de grands pinceaux et de grandes images
- [ ] Tablettes : pression régulière, inclinaison et rotation du stylet (Qt les fournit sur toutes les plateformes)
- [x] Panneaux détachables en fenêtres séparées (Qt Advanced Docking System)
- [ ] Aperçu en direct dans tous les filtres
- [ ] Fichiers PSD relus sans erreur par Photoshop
- [ ] Stabilité : pas de régression d'une version à l'autre (tests à chaque fonction ajoutée)
- [ ] AVIF, JPEG XL, DDS avec transparence
- [ ] Animation image par image

## 7. Pas encore porté de PhotoCraft (0.24.6, commit 76fc61a093)

Relevé du 15 décembre 2026, après la relecture des outils, filtres, réglages, effets, sélections, textes, calques, menus et
boîtes. Les commandes de menu non faites sont les cases vides de la section 3.

**Grands blocs absents**

- [ ] Formats : Affinity, HEIF, EPS et Illustrator en PostScript, Camera Raw (tableau de la
      section 4)
- [ ] Camera Raw : ouverture des fichiers RAW (Remplissage d'après le contenu…, Grand-angle adaptatif, Point de fuite et Filtre de développement RAW : faits)
- [x] Fusion HDR Pro
- [ ] Vidéo et Montage : calques vidéo, panneau Montage, rendu vidéo, animation
- [ ] Automatisation : `.atn` (scripts Parcourir et événements, droplets, variables et ensembles de données : faits)
- [ ] Ligne de commande et serveur de pilotage de PhotoCraft
- [ ] Texte : sur un tracé, axes de polices variables, césure, options du Moyen-Orient
      Les styles de caractères ne conservent pas encore les coordonnées de variation des polices.
      Les curseurs correspondants manquent donc dans Caractère et dans Propriétés.

**Filtres, réglages et effets**

- [ ] Filtres encore limités au document quand le calque en dépasse : Extrusion, Carrelage, Nuages, Fibres, Moyenne,
      Translation, déformations, Fluidité, Correction de l'objectif, modules externes, masques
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
- [ ] Moyenne : la couleur cachée des pixels transparents ne compte pas (PhotoCraft la compte) ; gardé exprès

**Peinture et retouche**

- [x] Source de la Forme d'historique : un autre état ou un instantané que celui de l'ouverture
- [ ] Formes sèches, humides et effets spéciaux ; outils prédéfinis convertis en formes
- [x] « Transformer en cas de dépôt » du Déplacement selon le contenu (PhotoCraft cam_transform) : échelle par axe
      (1 à 10 000 %, symétrie comprise) et rotation autour du centre de la zone, la sélection transformée avec le
      contenu et gardée là où il tombe ; boîte sur la pièce déposée (déplacer, poignées, pivoter hors de la boîte),
      aperçu calculé à part quand elle se repose ; Entrée, ✓ ou double-clic valident en un état, Échap, ⊘, Annuler ou un
      autre outil abandonnent tout le déplacement ; refus de PhotoCraft (zone de plus de 16 Mi pixels avant ou après la
      transformation, rien sur l'image)
- [ ] Contour du pointeur d'après la couche affichée
- [x] Avertissement de pression dans Paramètres de forme : Crayon avec la pression pour la taille ou l'opacité, triangle
      devant la ligne Contrôle, Pression de la plume montrée et grisée, le réglage gardé ; minimums grisés selon PhotoCraft
- [x] « Derrière » et « Effacer » montrés « Normal » pour le Crayon sans transparence, le réglage gardé (#20490) ; alerte de
      symétrie du Pinceau mélangeur, une fois par session avec « Ne plus afficher », le trait peint sans symétrie (#17385,
      #21614). Écart : l'alerte vient au relâchement du premier trait (une boîte ouverte pendant l'appui prendrait le
      relâchement). Préférences › Général › « Réinitialiser toutes les boîtes d'avertissement » (après confirmation, comme
      PhotoCraft) oublie tous les « Ne plus afficher »

**Sélections, recadrage, tracés et transformations**

- [ ] Recadrage : mode où l'image bouge sous un cadre droit (celui de départ dans PhotoCraft ; Imagine garde le « Mode
      classique », sans la case, ni la touche P, ni « Centrer l'aperçu ») ; flèches sur le cadre ; plan de travail
      redimensionné avec le cadre ; entrée Sélection des préréglages ; alertes des valeurs hors limites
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
- [ ] Tracés, écarts : le tracé de détourage n'est pas écrit dans les TIFF (Imagine n'écrit pas de ressources Photoshop
      dans ses TIFF ; PhotoCraft ne l'écrit que dans ses TIFF à calques). La symétrie d'après un tracé reste un réglage
      des outils, comme les autres symétries d'Imagine : pas d'état « Tracé de symétrie » dans l'historique ni de marque
      dans le fichier (PhotoCraft la garde dans le document), pas d'après le tracé d'un calque de forme ou d'un masque
      vectoriel, pas de « Dernière symétrie utilisée » ; chaque tampon se reflète (PhotoCraft reflète les points du trait,
      même résultat sur un axe droit) ; le tracé de symétrie est signalé par une bulle d'aide, pas par le papillon. La
      Transformation libre du tracé prend tout le tracé (pas « Transformation manuelle des points » sur les points
      choisis, #13209) ; Transformation › Répéter ne la reprend pas. Un segment cliqué montre ses deux points choisis
      (pleins) là où Photoshop les montre creux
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

**Calques, documents et panneaux**

- [x] Glisser (et Alt + glisser : les copies) plusieurs calques sélectionnés dans le panneau Calques : ils arrivent l'un sur
      l'autre, dans leur ordre, en une étape d'historique
- [x] Calques glissés du panneau Calques sur la vue (fenêtre flottante, cadre) ou l'onglet d'un autre document : copiés dedans
- [x] Masques vectoriels sur les groupes : Calque › Masque vectoriel, fusion de tout le contenu, PSD
- [x] Ajuster à l'écran et Remplir l'écran d'une fenêtre flottante (#21055) : toute la zone des documents, Remplir l'y
      étend, Ajuster l'enroule autour de l'image, le coin supérieur gauche bouge seulement s'il le faut
- [ ] Fenêtre flottante agrandie de sa rangée d'onglets (#20664) : les fenêtres flottantes d'Imagine ne tiennent qu'un
      document, sans rangée d'onglets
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
de pixels et Aperçu de la forme gardés sans ligne de menu). Reste à porter, par domaine :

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
      voir les commits du 18 décembre 2026 (section 7). Écarts :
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
- [ ] Interface : formes dynamiques : triangle et polygone ne s'écrivent pas dans les PSD (PhotoCraft
      ne leur connaît pas d'origine vogk) ; Processeur d'images : TIFF à calques
      (Imagine n'écrit pas de TIFF à calques). Fait : formes dynamiques du Rectangle, de l'Ellipse, du Triangle, du Polygone, de l'Étoile et du Trait (section Forme du panneau Propriétés : taille, rayons, côtés, rapport de l'étoile, épaisseur et pointes de flèche ; libellés d'historique de PhotoCraft ; origine vogk des PSD lue et écrite ; suivies par déplacements et mises à l'échelle, enregistrées dans le format natif, question avant d'en faire un tracé normal) et barre des tâches du rectangle dynamique ; vérification des mises à jour toutes les heures ; bouton « Menu du panneau » de chaque zone, Groupe d'onglets en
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
#25487, relecture du 18 décembre 2026). Reste à porter, par domaine :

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
- [ ] Formes `.abr` encore limitées par le moteur de peinture. Texture, Forme double et Pose du pinceau signalées
      à l’import. Pointes ramenées à 8 bits et à 2 500 pixels de côté au maximum.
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

**Commits de PhotoCraft** : environ 1 900 ont été classés par domaine. Une partie n'a été écartée que sur son titre
(moteur interne, modes de couleur, formats ou fonctions absents d'Imagine) : un comportement visible peut s'y cacher.
