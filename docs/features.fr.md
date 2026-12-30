# Fonctions

[English](features.md) · [Retour au README](../README.fr.md)

La liste détaillée de ce que fait Imagine, par thème. Les commandes de menu pas encore faites sont visibles mais
grisées dans le logiciel ; les écarts connus avec Photoshop sont listés dans [todo.md](../todo.md).

## Interface et espaces de travail

- Préférences › Interface › **Afficher les couleurs des menus** éteint les couleurs données dans Édition › Menus. Fermer, Enregistrer,
  Quitter et Menus ne peuvent pas être masqués.
- Les modes plein écran demandent un document ouvert. Fermer le dernier rend le mode standard.
- Tout fermer et Fermer les autres proposent **Appliquer à tous** tant que plusieurs documents ont des modifications. Quitter demande
  pour chacun.
- L'écran d'accueil permet de créer un document, de déposer une image ou de rouvrir un fichier récent.
  Affichez les fichiers en grille ou en liste et triez-les par dernière ouverture, nom ou date de création.
  Un clic droit permet d'ouvrir le dossier ou de retirer un fichier de la liste sans le supprimer du disque.
- L'accueil lit les vignettes intégrées aux fichiers Imagine, PSD et PSB. Sans vignette, il peut afficher
  l'image fusionnée d'un PSD ou d'un PSB de 2 048 px par côté au plus, dans la limite de 64 Mio pour le fichier
  et pour les pixels décompressés. Pour ne pas enregistrer de vignette, choisissez « Jamais » pour
  « Aperçus d'image » dans Préférences › Gestion des fichiers. « Demander » vous laisse choisir
  à chaque enregistrement. En PSD et PSB, vous pouvez décider séparément si le fichier doit aussi
  contenir l’image fusionnée. L’annulation conserve le fichier précédent. Les traitements par lot
  incluent les aperçus quand la préférence est sur « Demander ».
- L'accueil garde sur le disque de petites images des fichiers récents pour s'ouvrir plus vite. Elles s'effacent quand un fichier
  quitte la liste.
- Le bouton en forme de maison de la barre d'options et Fenêtre › Accueil ramènent à l'accueil sans fermer
  les documents. Échap revient à l'éditeur. Dans Edition › Préférences, la page Général règle l'affichage
  automatique de l'accueil et la page Interface permet d'y masquer les fichiers récents.
- Aide › À propos d'Imagine affiche la version à côté du papillon animé. Ses ailes se replient en perspective
  autour du corps, puis restent ouvertes un instant entre deux séries de battements. L'onglet Présentation indique le rendu
  et la carte graphique, puis propose les liens Site officiel et Code source GitHub sur une seule ligne.
  Les trois autres onglets regroupent les informations système, les crédits et les licences. Copier les
  informations place la version et les détails techniques dans le presse-papiers pour signaler un problème.
- **Récupération après un plantage.** Les documents modifiés sont copiés toutes les 10 minutes (Préférences › Gestion des
  fichiers) dans un dossier à part, `~/.local/state/Imagine/Recovery` sous Linux, et se rouvrent au lancement suivant. Vos
  propres fichiers ne sont jamais touchés. Après la première copie, seules les parties modifiées sont écrites. Le contenu
  d’un objet dynamique ouvert à part retrouve son document quand les deux sont récupérés.
- Quand la mémoire manque, les anciens états d’historique passent sur un disque de travail et reviennent quand vous en avez
  besoin. Un très grand historique enregistré dans un fichier s'ouvre de la même façon. **Préférences › Performances** règle la quantité de mémoire utilisable, en Mo et en pourcentage de la RAM, et montre la plage idéale ; **Disques de travail** choisit les dossiers
  et la taille maximale du fichier d’échange. Si le premier disque est plein, inaccessible ou ne répond pas, le suivant de
  la liste sert. La taille maximale vaut pour chaque disque.
- **Rapports de plantage.** Pour documenter un problème, activez le diagnostic dans Édition › Préférences ›
  Performances. Il est désactivé par défaut. Reproduisez le problème, puis ouvrez Aide › Rapports de plantage.
  Après une interruption, Imagine présente le rapport au prochain démarrage interactif. Vous pouvez aussi
  examiner la session en cours. L’onglet Chronologie présente d’abord les derniers gestes avec l’outil,
  le calque et la cible. L’onglet Rapport JSON détaille aussi les réglages, la mémoire et la pile d’appels
  disponible. Copiez le JSON ou enregistrez-le et joignez le résultat attendu au rapport.
  Le journal local garde les 100 derniers événements techniques, sans photos, chemins de documents, noms de
  calques ni frappes. Aucun envoi automatique. Fermer normalement Imagine ou désactiver le diagnostic efface
  le journal en cours. Les dix derniers rapports restent consultables et peuvent être supprimés individuellement.
- Interface disposée comme Photoshop : barre d'options, barre d'outils (les 72 outils de PhotoCraft, tous faits), menus complets
  en français, en anglais ou dans 37 langues traduites en partie (commandes non faites grisées), panneaux de l'espace de travail « Les indispensables » avec la
  colonne des panneaux réduits en icônes (une icône ou un onglet tiré hors de la colonne devient un panneau
  ordinaire ; un panneau glissé sur une colonne d'icônes s'y range ; la double flèche en tête d'une colonne la réduit en
  icônes ou la rouvre) ; aspect de PhotoCraft : barre de titre d'Imagine portant les menus,
  champs plats, ombre portée sous l'image
- Clic droit sur la bande de tête d'une colonne de panneaux : ses réglages et **Options d'interface…**.
- Espaces de travail : Outils de base (seize cases dans la barre d'outils, les autres outils derrière « … »), Les indispensables, Photographie, Peinture, Pixel art, Graphisme et Web, Animation ; chacun garde ses modifications jusqu'à Réinitialiser ; nouveau, supprimer, verrouiller
- Dans **Fenêtre › Espace de travail › Nouvel espace de travail**, choisissez les réglages
  à conserver avec les panneaux. **Raccourcis clavier** inclut les lettres des outils,
  **Menus** garde les couleurs et les commandes masquées, et **Barre d’outils** conserve
  les groupes et les outils supplémentaires. Les cases décochées laissent les réglages
  en cours inchangés quand vous passez à cet espace.
- **Nouveau document** s'ouvre sur les éléments récents. Au premier lancement, les champs proposent
  1 920 × 1 080 pixels à 72 ppp. Si le presse-papiers contient une image, ses dimensions sont prioritaires.
  Les six catégories regroupent 44 formats. Choisissez une unité physique avant de changer la résolution
  pour conserver la taille du papier. En pixels, la largeur et la hauteur restent fixes.
- Dans **Fichier › Nouveau**, le bouton à droite du nom enregistre un préréglage sans créer de document.
  L'onglet **Enregistrés** peut en contenir 256. Sélectionnez une ligne pour reprendre ses réglages,
  appuyez sur `F2` pour la renommer ou sur `Suppr` pour la supprimer. Un double-clic crée le document.
  Le nom de l'image reste celui que vous avez saisi.
- **Récents** conserve les réglages des 20 dernières créations. Comme les préréglages enregistrés, il reprend
  les dimensions, les unités, la résolution, le mode colorimétrique, la profondeur, le profil et l'arrière-plan.
- Cochez **Plans de travail** pour créer un plan aux dimensions de l'image avec un calque vide. Le plan
  porte la couleur de fond choisie. Les formats Web et Mobile cochent cette case automatiquement.
- Dans **Options avancées**, choisissez le **Format des pixels** parmi les formats du menu Affichage,
  y compris vos formats personnalisés. Le zoom tient compte de la correction du format des pixels.
  La boîte retient le dernier choix de plan de travail et de format des pixels. Un clic sur un préréglage
  enregistré ou récent rétablit les pixels carrés et décoche Plans de travail.
- Edition › Rechercher (Ctrl+F) ouvre un volet à droite de la fenêtre : commandes de menu, outils, panneaux, pinceaux, formes,
  dégradés, motifs, styles, couleurs du nuancier et outils prédéfinis, accents et casse ignorés. Survolez un résultat pour voir où il
  se trouve. Pour un outil supplémentaire, le repère indique le bouton « … » de la barre d’outils.
  Le volet occupe au plus la moitié de la fenêtre. Les flèches parcourent les résultats disponibles sans quitter le champ.
  Avec Qt 6.8 ou une version ultérieure, Imagine annonce aussi le nombre de résultats et la ligne choisie au lecteur d’écran.
  Entrée montre tous les résultats, ou lance le premier si vous activez la sélection rapide dans les préférences du volet.
- Édition › Menus permet de masquer ou de colorer des commandes. Ctrl + clic sur le titre d’un menu affiche toutes ses commandes et celles de ses sous-menus jusqu’à sa fermeture.
  **Menu pour : Menus des panneaux** règle aussi les menus des panneaux, sauf celui du panneau Calques.
  Un sous-menu entier se masque ou se colore aussi, et une commande masquée garde son raccourci.
- Fichier › Nouveau à partir du Presse-papiers ouvre l'image copiée dans un nouveau document.
- Paramètres d'impression : la position et la taille en pouces, centimètres, millimètres, points ou picas ; échelle de 0,01 à 1500 %.
- Dans Édition › Raccourcis clavier, la recherche porte sur les commandes de la catégorie choisie. La boîte retient la dernière catégorie consultée, même après Annuler.
- Les grands onglets sont activés par défaut. La mention **[mis à l'échelle]** apparaît dans le titre
  quand la correction du format des pixels étire la vue du document.
- Quand les onglets ne tiennent pas, un bouton au bout de la barre donne la liste des documents.
- Quand la place manque, les onglets de derrière raccourcissent leur titre.
- Les groupes d'outils s'ouvrent au survol. Pour l'éviter : Préférences › Outils › « Afficher les groupes d’outils au survol dans la barre d’outils ».
- La flèche de la barre d’outils permet de choisir une ou deux colonnes ; à deux, les carrés de couleur sont plus grands. Si la fenêtre est trop basse, des colonnes supplémentaires apparaissent jusqu’à ce que la hauteur suffise.
- À deux colonnes, le mode Masque et le mode d'affichage ont chacun leur rangée.
- Edition › Barre d'outils : groupes réordonnés, outils mis de côté dans les outils supplémentaires (bouton « … ») ; la rangée Afficher montre ou cache tout de suite le bouton « … », les couleurs, le mode Masque et le mode d'affichage
- Les menus plus hauts que l'écran défilent (flèches en haut et en bas) au lieu de dépasser en bas
- Barre d'état : champ de zoom modifiable et menu des informations du document (tailles, dimensions, outil actif, nombre de calques…)
- Exposition 32 bits, dans ce menu : un curseur éclaircit ou assombrit l’aperçu d’un document 32 bits, sans changer l’image. Un double-clic le remet à zéro
- Menus du clic droit : panneau Calques (calque, groupe, plusieurs calques, vignette, masque, masque vectoriel, effets), image (selon l'outil), onglet du document
- Sans sélection, un clic droit avec un rectangle de sélection, un lasso, Sélection rapide ou Pièce ouvre le menu du calque de
  pixels actif.
- Réglages des outils gardés d'un lancement à l'autre : outil actif, couleurs, formes (avec pointe et dynamiques)
- Couleurs de premier plan et d'arrière-plan propres à chaque cible, comme dans PhotoCraft : l'image, les masques et une couche seule (alpha, ton direct, encre), toutes les encres d'un document Multicouche, le mode Masque. Elles reviennent quand la cible revient ; `D` donne blanc et noir sur un masque ou une couche, noir et blanc sur l'image ou toutes les encres. Celles du mode Masque et de toutes les encres ne sont pas gardées d'un lancement à l'autre.
- Dans un document Multicouche, la composite cible toutes les encres : peinture, retouches, remplissages et huit filtres (flous par moyenne, gaussien, directionnel, radial, de forme et de surface, Dispersion, Pincement) agissent sur chacune, en une seule étape. Les réglages, les transformations et les autres filtres demandent une seule couche. Coller y ajoute un calque ; avec une seule encre ciblée, le collage va dans cette encre.
  Ces huit filtres calculent leur aperçu en arrière-plan et affichent ensemble toutes les encres mises à jour.
- Avec Tout fermer, Fermer les autres et Quitter, Annuler dans Enregistrer sous ramène la question du document au lieu d'arrêter la fermeture.
- Une action qui applique un style garde son nom et le prend dans le panneau Styles à la lecture. L'étape échoue si le style n'y est plus. Dans un `.atn`, elle est écrite comme l'évènement de Photoshop, sauf pour un style ajouté aux effets.
- Un plan de travail redimensionné garde le nom de sa taille prédéfinie, dans les fichiers PSD et `.imagine` aussi.
- En mode Masque, la première lecture du panneau Informations donne la valeur du masque, sur une seule ligne N.
- Une action enregistre les réglages de **Sélectionner et masquer**, y compris la sortie et **Échantillonner tous les calques**.
  Le fichier `.atn` les conserve au format de Photoshop. Si vous ciblez explicitement le masque de fusion ou utilisez les outils
  de retouche de cet espace, Imagine le signale à l’export et garde une étape propre à Imagine pour reproduire le résultat.
  L’action se joue sans rouvrir l’espace de travail.
- Si un calque a plusieurs masques de fusion, une action qui charge une sélection depuis une vignette garde le rang du masque
  dans une étape propre à Imagine. L’action s’arrête si ce rang n’existe plus.
- Si un profil de travail est sur un partage qui ne répond pas, une conversion attend le fichier au lieu d'utiliser un autre profil.
- Panneau et sélecteur Outils prédéfinis : un outil et ses options (et sa couleur au besoin) sous un nom.
  Une nouvelle bibliothèque contient 21 préréglages, dont une sélection carrée, un recadrage qui conserve
  les pixels et un dégradé radial. Chaque préréglage conserve les options qu'il ne précise pas. Par exemple,
  « Remplir tous les pixels similaires » décoche Pixels contigus et garde la tolérance en cours.
  Une mise à jour conserve votre liste, même si vous avez supprimé tous les outils prédéfinis.
  Le Pinceau garde le dernier choix « Inclure la couleur » validé pendant la séance.
- Le sélecteur d'outils prédéfinis a un bouton d'options, avec le menu du panneau.
- Dans le menu du panneau, **Enregistrer les outils prédéfinis…** écrit la bibliothèque entière dans un fichier
  PhotoCraft (`.pcpresets`), y compris les outils masqués par le filtre. **Charger des outils prédéfinis…** ajoute
  un jeu ; chaque outil garde son nom, même s'il est déjà dans la liste. **Remplacer les outils prédéfinis…** propose d'abord de sauvegarder la liste
  actuelle. Pour retrouver les 21 outils de départ, choisissez **Réinitialiser les outils prédéfinis…**, puis
  **Ajouter** pour garder les vôtres ou **OK** pour les remplacer. Le menu donne aussi accès aux 100 derniers
  jeux enregistrés. La bibliothèque accepte 1 000 outils et chaque fichier peut peser jusqu'à 16 Mio.
- Le jeu **Formats d'impression** propose les formats 4 × 6, 5 × 7 et 8 × 10 pouces, A3 et A4. Le Rectangle
  de sélection garde le nombre de pixels calculé à 300 ppp. Par exemple, à 150 ppp, la sélection 4 × 6
  mesure 8 × 12 pouces. Le recadrage 4 × 6 garde ses dimensions en pouces à la résolution de l'image.
  En mode **Taille fixe**, le rectangle de sélection reste en entier dans l'image. Faites un clic droit sur la largeur ou la hauteur pour choisir son unité
  parmi pixels, pouces, centimètres, millimètres, points, picas et pourcentage de l'image.
- **Tailles de texte** propose 9, 12, 24 et 48 points pour Inter Regular, Medium et SemiBold et pour
  JetBrains Mono Regular. Si la police est absente, le système utilise une police de remplacement.
- Dans le menu du panneau Outils prédéfinis, choisissez **Convertir en forme prédéfinie** pour retrouver
  l'outil sélectionné dans le panneau Formes avec un aperçu du trait. La forme reprend la couleur si vous
  l'aviez incluse. L'original reste dans la liste. **Tout convertir en formes prédéfinies…** crée un groupe
  et propose de supprimer les seuls outils convertis. La conversion accepte le Pinceau, le Crayon, la Gomme,
  le Pinceau mélangeur, le Tampon de duplication, le Pinceau d'historique, Flou et Éclaircir.
  Les 21 préréglages de départ concernent d'autres outils. Créez par exemple un préréglage du Pinceau
  pour essayer la conversion.
- Panneau Touches de modification : Maj, Ctrl et Alt gardés enfoncés pour le tactile et le stylet sur l'image
- Fichiers récents, préférences (info-bulles, zoom à la molette, zoom animé, élan de la Main, le zoom redimensionne les fenêtres,
  zoomer sur le point cliqué, longueur de la liste des fichiers récents,
  états d'historique, processeur graphique), raccourcis clavier et menus modifiables, enregistrés en ensembles nommés
  (Edition › Raccourcis clavier…, Edition › Menus…) ; info-bulles enrichies des outils et mode silencieux
  (Préférences › Notifications)
- Préférences › Général › Interpolation de l’image : méthode de départ de Transformation manuelle,
  Rotation de l’image, Recadrage et Recadrage en perspective. Taille de l’image s’ouvre toujours sur Automatique.
- **Préférences › Général › Sélecteur de couleurs HUD** : choisissez une bande de teinte ou une roue chromatique, en plusieurs tailles.
- Un GIF opaque d'une seule image s'ouvre sur l'Arrière-plan ; les autres s'ouvrent sur un calque.
- Dans Édition › Raccourcis clavier, sélectionnez une commande de menu, puis cliquez sur
  **Ajouter un raccourci**. Vous pouvez ajouter jusqu’à huit combinaisons à la touche principale.
  Cliquez sur une combinaison pour la modifier ou la supprimer. **Utiliser par défaut** rétablit
  toutes les touches de la commande. F2, F3 et F4 servent aussi à couper, copier et coller.
  Imagine signale les touches réservées par votre système lors de la saisie et de l’import.
- Dans la catégorie **Outils**, ajoutez d’autres lettres de A à Z. Maj + lettre passe à l’outil
  suivant parmi ceux qui partagent cette lettre. Vous pouvez aussi définir plusieurs touches
  pour maintenir l’aperçu de Sélection d’objet.
- Cochez **Utiliser les anciens raccourcis d’annulation** dans Édition › Raccourcis clavier pour
  que Ctrl+Z alterne entre annuler et rétablir la dernière modification. Imagine enregistre ce choix
  immédiatement, même si vous annulez la boîte de dialogue. Relancez Imagine pour l’appliquer.
  Parcourez l’historique avec Ctrl+Alt+Z et Ctrl+Maj+Z, puis tapez Ctrl+Z pour revenir à l’état de départ.
- **Annuler la modification** et **Rétablir la modification** agissent sur les raccourcis de l’ensemble
  en cours. Un import ou une réaffectation compte pour une seule modification. **Tout réinitialiser…**
  rétablit les raccourcis d’origine après confirmation. Validez avec **OK** pour les appliquer.
- Dans Édition › Raccourcis clavier, cliquez sur **Importer…** pour lire un ensemble Photoshop
  (`.kys` ou `Keyboard Shortcuts.psp`). Vous pouvez aussi l’ouvrir ou le déposer dans Imagine.
  L’aperçu indique les touches attribuées et retirées, ainsi que les lignes ignorées.
  Cliquez sur **Importer**, puis sur **OK** pour appliquer les changements. Les commandes absentes
  du fichier gardent leur raccourci sauf si une autre commande le reprend.
- Dans l’onglet **Correspondances** de l’aperçu, décochez les lignes à exclure. Sélectionnez une
  ligne pour modifier la commande cible dans **Associer à**. Si le nom est inconnu ou ambigu,
  choisissez une suggestion ou recherchez la commande. L’onglet **Modifications** se met à jour
  après chaque choix. Aucune suggestion ne s’applique automatiquement.
- Sous Windows et macOS, Imagine peut proposer au démarrage l’ensemble actif de la version la plus
  récente de Photoshop. Cette offre apparaît une seule fois si elle change des touches et que vous
  n’avez pas déjà personnalisé les vôtres. Cliquez sur **Importer** ou **Ne pas importer**. Fermer
  la fenêtre sans répondre reporte la question au prochain démarrage.
- **Exporter au format .kys…** enregistre les raccourcis affichés dans la boîte, y compris les touches
  par défaut et les modifications en cours. Le format Photoshop ne garde que la première lettre de
  chaque outil. Imagine signale les touches omises. Les ensembles nommés d’Imagine les conservent
  toutes. Vous pouvez annuler la boîte après l'export pour garder vos raccourcis actuels.
- Historique (50 états par défaut) ; instantanés du panneau Historique (le document tel qu'ouvert, Nouvel instantané du
  document entier, des calques fusionnés ou du calque actif, renommer, supprimer) et Options d'historique
- Dans **Options d'historique**, cochez **Autoriser l'historique non linéaire** pour essayer plusieurs
  retouches à partir du même état. Après un retour en arrière, la nouvelle retouche s’ajoute à la fin
  de la liste sans effacer les essais précédents. Un clic droit sur un état puis **Supprimer** retire
  uniquement cet état. Le premier état est protégé.
- Pour comparer des calques sans ajouter d’étape à chaque clic sur l’œil, décochez **Rendre les
  modifications de visibilité des calques annulables**. Annuler et Rétablir conservent alors votre choix.
  Une composition ou un instantané qui modifie la visibilité reste annulable en entier.
- Dans le panneau Historique, chaque instantané affiche une vignette de l’image mémorisée.
  Cliquez dans la colonne de gauche pour choisir la source de la Forme d’historique ou sur la
  vignette ou le nom pour restaurer l’instantané.
- Après **Effacer l’historique** dans le panneau Historique, **Annuler** restaure la liste des états
  et la source de la Forme d’historique sans modifier l’image. Une nouvelle étape d’historique ou une
  purge supprime définitivement les états effacés.
- Dans le panneau Historique, Nouveau document ouvre une copie indépendante à l'état choisi. Le menu du clic
  droit permet aussi de copier un instantané. Le document d'origine garde toutes ses étapes d'historique.
- Edition › Purger (Annuler, Presse-papiers, Historiques, Tout). Purger ne s’enregistre pas dans une action.
- Fichier › Tout fermer, Fermer les autres et Quitter vont du dernier document ouvert au plus ancien ; depuis le menu d’un
  onglet, ils partent de l’onglet actif, vers la gauche, puis vers la droite.
- Historique enregistré avec le document (`.imagine`), au choix dans le menu du panneau Historique : états, instantanés et source
  reviennent à la réouverture. Ce que vous avez supprimé (calques, zones recadrées, anciens textes) reste alors dans le fichier :
  choisissez **Purger l'historique du fichier…** avant de le donner. Les autres formats n'en contiennent jamais.
- Branches : avec cette option, retoucher après un retour en arrière garde l'ancienne suite, à retrouver sous les états du panneau.
- Tous les champs en px, %, ° se règlent aussi en glissant : sur leur nom, ou sur la valeur, bouton maintenu (Maj : dix
  fois plus vite, Alt : dix fois plus fin) ; les bornes et les réglages de départ sont ceux de PhotoCraft.
  Dans la barre d'options, seuls le nom, l'icône et l'unité se glissent ; glisser sur la valeur choisit du texte.
- Lettres des outils modifiables et partagées dans un groupe ; barres d'outils enregistrées et relues (`.tbr`).
  Une case de Personnaliser la barre d’outils désactive les lettres des outils supplémentaires masqués.
- **Préférences › Gestion des fichiers › Ignorer les métadonnées de rotation** ouvre les fichiers JPEG, PNG et WebP fixes
  sans les redresser. Les images importées et les objets dynamiques restent redressés.
- Préférences : Réinitialiser toutes les boîtes d'avertissement (Général), Réinitialiser les préférences à la fermeture (Général), couleurs et taille du damier de transparence, couleur autour de l'image pour chaque mode d'écran, ouverture
  des documents en onglets ou en fenêtres flottantes ; Repères, grille et tranches › Tracé (Options de tracé et largeur,
  partagées avec l'engrenage des outils de tracé) et Commandes (Couleur des commandes) ; champ Rechercher dans les
  préférences (pages filtrées, réglages proposés, Précédent et Suivant par Alt+P et Alt+N) ; Edition › Personnaliser
  les formats de fichier de la boîte Enregistrer (les formats d'Enregistrer sous et d'Enregistrer une copie, dans leur ordre)
- Chaque espace de travail retient si sa barre d'options est affichée.
- Préférences › Interface › Bordure : ombre portée, ligne noire d'un pixel ou rien autour de l'image.
- La recherche des **Préférences** peut montrer tous les réglages trouvés et entoure celui que vous choisissez.
- Le **Gestionnaire de paramètres prédéfinis** range aussi les outils prédéfinis.
- Pour réinitialiser les préférences, fermez les autres fenêtres d’Imagine et maintenez **Ctrl+Alt+Maj**
  au lancement sous Windows ou X11. Sur toutes les plateformes, y compris Wayland, vous pouvez aussi lancer
  `imagine --reset-preferences`. Imagine demande confirmation et conserve les fichiers récents, les paramètres
  prédéfinis et les jeux de raccourcis enregistrés.
- Maintenez Ctrl+Alt au lancement (X11 et Windows) pour choisir les disques de travail avant l'ouverture.
- **Préférences › Disques de travail** montre les disques de l'ordinateur et leur place libre. Cochez ceux à employer et
  ordonnez-les avec les flèches. **Ajouter un disque…** permet de choisir un dossier.
  Imagine garde en réserve 5 % de la capacité de chaque disque, avec un minimum de 1 Gio.
  Quand un disque atteint cette limite, Imagine essaie le suivant ou garde les états en mémoire.

## Documents, affichage et navigation

- Double-clic sur l'outil Rotation de l'affichage : la vue revient à 0°.
- **Taille écran** agrandit aussi les petites images, et ajuste la vue au document tourné, y compris avec des pixels non
  carrés.
  **Remplir l’écran** garde les quatre coins de la vue dans l’image. Vous pouvez aussi ajuster
  les calques sélectionnés ou le plan de travail actif.
  En vue droite, les barres de défilement suivent la largeur corrigée. Si vous déplacez
  l’image au-delà de ses bords, une partie reste visible.
- Dans **Préférences › Commandes améliorées**, le pincement pour zoomer est activé au départ.
  Cochez **Faire pivoter l’affichage avec le pavé tactile** pour tourner la vue à deux doigts.
  Les gestes disponibles dépendent du pilote. Le zoom conserve le point situé sous les doigts.
- Maintenez **R** pour tourner la vue et reprendre ensuite l’outil précédent. Dans **Préférences › Outils**,
  réglez la durée de maintien des raccourcis temporaires ou désactivez-les. Un clic sur l’image pendant
  le maintien suffit à rendre le changement temporaire, même avant le délai.

- Outil Zoom : paliers de Photoshop au clic, zoom dynamique (glisser à gauche ou à droite), rectangle de zoom (sans zoom
  dynamique, ou avec Maj), zoom continu bouton maintenu, Zoom toutes fenêtres, Redimensionner les fenêtres (documents
  flottants), Plein écran ; Main : Défilement de toutes les fenêtres (ou Maj) ; double-clic sur l'outil Zoom : 100 %,
  sur la Main : taille écran
- Le zoom va jusqu'à 12 800 %. Le plus petit laisse deux pixels d'écran au petit côté de l'image, entre 0,1 % et 50 %.
- **Zoom avant** est grisé au plus grand zoom.
- **Échap** garde la sélection avec le Pinceau, le Crayon, Déplacement et les rectangles de sélection. Pour la retirer, faites Ctrl + D.
  **Image › Rotation de l'image** la retire ; **Sélection › Resélectionner** la rend. **Calque par Couper** ne prend qu'un calque à la
  fois.
- Affichage › Mode d'affichage : standard, plein écran avec barre de menus, plein écran (`F`, `Maj+F`). En plein écran, ou
  quand `Tab` a masqué les panneaux, amenez le pointeur au bord pour les faire paraître
- Le bouton Mode d'affichage de la barre d'outils ouvre un volet avec les trois modes.
- Affichage › Taille réelle, Taille d'impression, Ajuster le ou les calques à l'écran ; Afficher › Grille de pixels, Contours de la sélection, Contours du calque
- Dans **Préférences › Unités et règles**, **Taille Point/Pica** compte 72 ou 72,27 points par pouce dans les règles et les tailles.
- Dans **Préférences › Unités et règles**, choisissez la résolution d'impression et celle de l'écran
  de 1 à 10 000 ppp. Les préréglages papier conservent leurs dimensions physiques. Les grilles en pixels
  utilisent la résolution d'impression. Les formats écran et le presse-papiers gardent leur taille en pixels
  à la résolution de l'écran.
- Double-cliquez sur une règle pour ouvrir **Préférences › Unités et règles**.
- **Taille d'impression** divise la partie entière de la résolution d'écran configurée par la résolution
  de l'image. **Taille réelle** utilise les dimensions physiques de l'écran annoncées par le système et
  se rabat sur la préférence si ces mesures manquent. Ces commandes modifient seulement le zoom.
- Barre des tâches contextuelle (Fenêtre › Barre des tâches contextuelle), sous ce qu'elle concerne : la sélection (Modifier la sélection, Inverser, Créer un masque, Remplir, Nouveau calque de réglage, Désélectionner), le masque de fusion ciblé (Soustraire du masque ou Ajouter au masque, Densité et Contour progressif, Désactiver le masque, Affichage du masque), la transformation manuelle (rotations de 90°, symétries, Annuler, Terminé), le recadrage (paramètres prédéfinis, Redresser, Annuler, Terminé), le cadre (Importer ou Remplacer l'image, ajustement, couleur, épaisseur et alignement du contour), le calque de forme (Fond, Contour, épaisseur et type du contour, Rayon des angles d'un rectangle, d'un triangle ou d'un polygone, Dupliquer le calque, Plus de propriétés), le calque d'image (Sélectionner le sujet, Transformation manuelle, Ajouter une image, Plus de propriétés) et le texte saisi ; déplacée par sa poignée, position épinglée ou réinitialisée
- Nuancier : nuances en groupes repliables, import et export .aco, .act, .ase (et .gpl et .acb en lecture), nouvelle nuance, nouveau groupe, renommer, supprimer, réinitialiser.
  Double-cliquez sur une nuance ou un groupe, ou appuyez sur F2, pour modifier son nom.
  Validez avec Entrée ou annulez avec Échap.
  Faites glisser une nuance entre deux couleurs ou sur un titre pour l’ajouter à la
  fin du groupe. Faites glisser le titre pour déplacer le groupe. Échap annule le geste.
  Effacez la recherche avant de changer l’ordre.
  Recherchez un nom de nuance, un groupe ou un code RVB comme `#1A73E8`.
  Échap dans le champ rétablit les groupes repliés. Pendant la recherche, vous pouvez
  supprimer une nuance individuelle. Effacez le champ pour supprimer un groupe entier.
- Menu du panneau (bouton ≡ de chaque groupe de panneaux) : groupe d'onglets, lignes propres au panneau, faire flotter, ancrer, déplacer vers un autre groupe, fermer, monter ou descendre le groupe
- Fenêtre › Disposition : documents en mosaïque (2 à 6 vignettes, tout en mosaïque), en cascade ou flottants ; les documents déjà répartis gardent leurs cadres ; Ajuster à l'écran et Remplir l'écran redimensionnent une fenêtre flottante dans la zone des documents ; glisser un onglet vers un autre cadre, ou hors des barres pour le rendre flottant (Échap annule) ; lâcher une fenêtre flottante par son titre sur une barre d'onglets pour l'ancrer ; déposer un onglet ou une fenêtre sur la barre de titre d'une fenêtre flottante l'y joint en onglet ; Cascade et Mosaïque rangent les fenêtres flottantes sans les ancrer ; les vues d'un même document sont numérotées « :1 », « :2 » ; Tout regrouper, au menu d'un onglet, garde l'onglet de devant
- Fenêtre › Disposition : faire correspondre le zoom, la position, la rotation ou tout entre les documents ouverts
- Fenêtre › Disposition › Nouvelle fenêtre : une deuxième vue du même document, dans un onglet à côté de la première (zoom, défilement et rotation propres)
- Pour parcourir une grande photo, chaque vue garde en mémoire les tuiles les plus
  récentes, jusqu’à 128 Mio de pixels. La zone visible reste disponible même si elle
  dépasse cette limite. Revenir sur une zone oubliée recalcule son affichage.
- Dans **Fenêtre › Navigation**, cliquez ou faites glisser la souris dans la vignette pour déplacer la vue.
  Le champ et le curseur règlent le zoom. Maintenez **Ctrl** et tracez un rectangle pour afficher toute
  la zone au relâchement. **Échap** annule le tracé et **Ctrl + clic** agrandit d’un cran autour du point choisi.
  Pour changer la couleur du cadre, ouvrez **Options de panneau…** dans le menu du panneau ou par clic droit
  sur la vignette. Imagine mémorise la couleur choisie parmi les sept teintes proposées ou avec **Personnalisée…**.
  Pendant une **Transformation manuelle**, la vignette suit les pixels déplacés ou déformés
  et montre les calques qui les recouvrent. Les poignées et la grille restent sur le canevas.
- Affichage › Symétrie axe horizontal : la vue d'un document en miroir, sans changer ses pixels
- Le **format des pixels** est commun à toutes les vues d’un document. Il suit
  Annuler et Rétablir et se conserve dans les fichiers Imagine, PSD et PSB.
  Un fichier Imagine garde aussi le nom du format personnalisé. Vous pouvez
  désactiver **Affichage › Correction du format des pixels** pour afficher des pixels
  carrés sans modifier le rapport enregistré ni rééchantillonner l’image.
- Affichage › Format des pixels propose les préréglages et les formats personnalisés dans le même ordre que la boîte de suppression. Supprimer un format de la liste conserve la correction affichée dans le document.
- Un format de pixels personnalisé peut être enregistré sans nom.
- Enregistrer un format des pixels dont le facteur est déjà dans la liste renomme cette entrée. Deux formats peuvent porter le même nom.
- Affichage › Afficher le calque actif seul : l'image ne montre que le calque actif, ses groupes et la base de son écrêtage, et suit le calque actif ; le Navigateur aussi. Le document, son historique et le panneau Calques ne changent pas
- Affichage › Comparer avec l'original se montre de trois façons, au choix dans la barre d'options : divisé gauche/droite, divisé haut/bas, original seul. Divisé gauche/droite : l'image telle qu'elle a été ouverte à gauche d'une ligne à faire glisser, l'image courante à droite. Elle suit les rotations, les recadrages et les changements de taille. La barre d’options ne montre plus que le Zoom, la Main et **Fermer la comparaison** ; **Échap**, **Entrée**, un autre outil ou une retouche la quittent. Indisponible avec des plans de travail.
- Les menus de fond et de contour des formes et des cadres montrent aussi les nuances du Nuancier : un clic en choisit une
- Affichage › Aperçu du motif (indisponible avec des plans de travail ; le document répété tout autour, les déplacements bouclent aux bords de la zone de travail, règle de PhotoCraft ; Affichage › Afficher › Limites des carreaux de l'aperçu du motif entoure le document lui-même en bleu) et Aperçu pixel art (pixels nets à tous les zooms)
- Affichage › Afficher : contours du calque et de la sélection, tracé cible, grille, repères et tranches se règlent pour chaque document. Un nouveau document reprend la dernière grille et les derniers repères choisis, même après un redémarrage
- Chaque famille de modes de fusion a son signe, dans les listes et devant le nom des calques dont le mode n'est pas Normal
- Pendant un recadrage (hors mode classique), le panneau Calques montre l'Aperçu du recadrage à la place des calques, et l'onglet porte ce nom
- Maj tenue sur l'image avec un rectangle ou une ellipse de sélection montre **Ajouter à la sélection** dans la barre d'options
- Quand **Extras** est désactivé, le menu **Affichage › Afficher** indique les éléments masqués par un tiret.
  Les limites des carreaux gardent leur coche, même pendant l’aperçu du motif.
- Affichage › Format d'épreuve et Couleurs d'épreuve (`Ctrl+Y`) : CMJN de travail ou profil personnalisé, plaques CMJN, RVB Macintosh hérité (avec les primaires de cet écran en 8 bits), daltonisme (protanopie, deutéranopie), par fenêtre (règles de PhotoCraft)
- Avec Couleurs d'épreuve, le titre de l'onglet nomme l'épreuve, par exemple « RVB/8/Cyan ».
- La plaque d'une seule encre s'affiche en gris neutre.
- Affichage par la carte graphique (OpenGL), image fusionnée calculée par tuiles sur plusieurs cœurs et à
  plusieurs échelles : zoom et défilement fluides sur les grandes images
- Grands pinceaux : la peinture, le clonage, les retouches, la Forme double et le raccord du Correcteur se calculent sur plusieurs cœurs, en 8,
  16 et 32 bits. Les effets d’un calque ne sont pas recalculés quand la peinture ne change pas sa forme.
  En 16 et 32 bits, Flou et le Pinceau mélangeur suivent le pointeur jusqu’à 1000 px.
- Les pixels semi-transparents se mêlent au damier en lumière linéaire. Dans Préférences, l’image montre tout de suite le damier choisi ; Annuler rend l’ancien.
- Chaque volet de document a sa barre d'état.
- **Zoomer toutes les fenêtres** multiplie le zoom de chaque vue par le même facteur.
- **Mettre à jour automatiquement les documents ouverts** (Préférences) relit un fichier changé par une autre application ; un
  document modifié pose d'abord la question.
- Une préférence rend l'ancienne boîte **Nouveau document**, sur une seule colonne.
- Fenêtre › Disposition › Faire correspondre la rotation tourne chaque image autour de son centre.

## Modes de couleur, profondeur et profils

- Image › Mode : Bitmap, Niveaux de gris, Bichromie, Couleurs indexées, RVB, CMJN, Lab et Multicouche ; 8, 16 et 32 bits par
  couche ; Table des couleurs ; les valeurs exactes sont gardées dans le document, pas seulement une copie RVB, masques de
  fusion et couches alpha compris. Si le nouveau mode ne garde pas certains calques de réglage, Imagine demande s'il faut les
  supprimer ou aplatir l'image ; une action enregistre ce choix.
  Bitmap, Bichromie et Couleurs indexées sont grisés en Niveaux de gris 16 bits : passez d'abord en 8 bits
- Fusion, réglages, transformations, remplissages, dégradés, pinceau, gomme, outils de retouche, filtres, texte,
  formes, objets dynamiques et modules WebAssembly sont calculés dans le mode et la profondeur du document ; seuls les
  filtres Filter Factory passent encore par 8 bits : voir [todo.md](../todo.md)
- Comme dans PhotoCraft, les commandes sans objet dans un mode ou une profondeur sont grisées
- Profils ICC : Edition › Couleurs (`Ctrl+Maj+K`), Attribuer un profil, Convertir en profil ; questions à l'ouverture quand
  le profil manque ou diffère, et au collage entre deux profils différents (convertir ou garder les valeurs) ; image affichée par le profil du document et celui de l'écran
- Edition › Couleurs › Fondre le texte avec un gamma : adoucit les bords du texte avec un gamma (1,45, actif au départ)
- Affichage › Couleurs non imprimables (`Ctrl+Maj+Y`) et Options d'aperçu 32 bits ; Fichier › Automatisation › Changement de
  mode conditionnel
- En mode Bitmap, Remplir et Remplir le tracé restent en noir et blanc ; l'opacité est un seuil à 50 %.

## Règles, repères, mesures et informations

- Une couche dupliquée dans son document devient la couche active.
- Créer un rectangle (et les autres formes) : un clic droit sur la largeur ou la hauteur choisit l'unité.
- La grille et les repères restent visibles pendant une transformation ou une déformation.
- Générer › Composants d'image signale une qualité JPEG hors de 1 à 10 et une échelle de 0 % dans un nom de calque.
- Renommer un motif le renomme aussi dans le document ouvert qui l'utilise.
- Règle : glissez sa ligne ou le sommet du rapporteur pour la déplacer en entier, ou utilisez les flèches (Maj : 10 pixels). Suppr l'efface. Elle reste
  visible sous les autres outils ; **Extras** la cache.
- Affichage › Extras cache aussi les repères des échantillonnages de couleur ; leurs valeurs restent dans le panneau Informations.
- Avec l’outil Déplacement, utilisez Ctrl + clic ou Maj + clic pour ajouter ou retirer un repère de la sélection.
  Vous pouvez ensuite modifier ou effacer les repères choisis en une fois. Ctrl + glisser déplace un repère.
- Règles (`Ctrl+R`), repères (tirés des règles, Nouveau repère, Nouvelle disposition de repères, Nouveaux repères d'après la forme, verrouiller, effacer, modifier les repères sélectionnés), grille (`Ctrl+'`), Extras (`Ctrl+H`) et magnétisme (`Ctrl+Maj+;`) sur les repères, la grille, les calques, les tranches, les limites du document et la sélection en cours (bords et centre) ; une sélection ou une forme que l'on trace ne suit que les repères, la grille et les tranches
- Rotation de l'image › Paramétrée… propose l'angle mesuré avec la Règle. Les repères enregistrés par Photoshop dans un JPEG ou un TIFF
  sont repris à l'ouverture. Nouveaux repères d'après la forme suit les bords de la forme.
- Nouvelle disposition de repères : paramètres prédéfinis (5 colonnes et 3 lignes, 8 colonnes, 12 colonnes) ; la dernière disposition validée revient à l'ouverture
- Préférences › Interface : couleur et bordure de la zone de travail propres à chaque mode d'affichage et aux documents à plans de travail
- Transformer à nouveau répète aussi une rotation ou une symétrie du menu Transformation.
  Elle est grisée si la dernière transformation est une perspective ou une torsion et que la cible contient du texte modifiable.
- Enregistrer pour le Web : la page HTML n'a d'images d'espacement que si le tableau en a besoin
- Le filtre Couleurs NTSC est lu et écrit comme filtre dynamique dans les PSD
- **Affichage › Afficher › Repères commentés** signale les alignements des bords et des centres
  pendant le dessin d’une forme ou d’une sélection rectangulaire ou elliptique. Ces repères
  apparaissent aussi en déplaçant un calque, une sélection ou son contour.
  Avec la flèche noire, les repères suivent les composants entiers du tracé. Avec la flèche
  blanche, ils suivent les points d’ancrage sélectionnés.
  Les calques de forme servent aussi de repères et de cibles du magnétisme ; une forme à contour s’aligne par son tracé. Des
  pixels sélectionnés ne s’alignent sur aucun calque. Avec plusieurs calques choisis, les distances partent de leur cadre commun.
- Avec **Déplacement**, approchez un calque de deux autres pour reproduire leur espacement
  ou pour le centrer entre eux. Tous les intervalles égaux de la rangée s’affichent dans l’unité des règles.
  Activez **Repères commentés**, **Magnétisme** et **Magnétisme › Calques**. Maintenez **Ctrl**
  pendant le glisser pour suspendre le magnétisme.
  À 100 %, si vous déplacez un seul calque, les repères commentés signalent aussi les intervalles
  exactement égaux quand le magnétisme est désactivé.
- Avec le magnétisme, un calque déplacé s’aligne aussi sur sa position de départ. Les tranches affichées, y compris d’après
  un calque, attirent l’outil Déplacement, le Rectangle de sélection, le Rectangle et le Recadrage.
  Les bords et le centre de la zone de travail attirent avec **Magnétisme › Limites du document**.
- Avec **Déplacement**, maintenez **Ctrl** sans cliquer et survolez le fond pour connaître
  les distances entre le calque actif et les bords du document. Survolez un autre calque
  pour mesurer les écarts entre les deux. Les **Repères commentés** doivent être visibles.
- Poser, déplacer ou supprimer un échantillonnage de couleur s’annule comme toute autre étape.
- Avec l’outil **Main**, maintenez `H` et le bouton de la souris pour voir l’image entière. Déplacez le cadre, puis relâchez
  pour revenir à votre zoom à cet endroit.
- Avec **Déplacement** et les options de transformation affichées, à 100 %, cliquez sur un coin pour ouvrir la transformation.
  Pour les autres poignées, faites glisser.
- Panneau Informations (F8) : couleur sous le pointeur (en Couleurs indexées, aussi l'entrée de la table des couleurs), position, taille de la sélection et du document ; outil
  Échantillonnage de couleur (dix points au plus, gardés avec le document) ; chaque lecture et chaque point a son
  mode (couleurs réelles, niveaux de gris, RVB, Web, TSL, CMJN, Lab, total d'encre, opacité)
- La **Pipette** et l’outil **Échantillonnage de couleur** utilisent la même taille de prélèvement.
  Celle de la **Baguette magique** est indépendante. Les points suivent le recadrage en perspective.
  Annuler le recadrage rétablit aussi les points sortis du cadre, avec leur mode de lecture.
- Dans le panneau Informations, le bouton sous le numéro d'un point d'échantillonnage choisit son mode, dont TSI, et son échelle :
  8, 16 ou 32 bits.
- Dans le menu du panneau **Informations**, ouvrez **Options de panneau…** pour choisir les deux lectures
  de couleur, leur échelle (8, 16 ou 32 bits) et les lignes d’état. Vous pouvez afficher ensemble les dimensions,
  le profil et le nombre de calques, par exemple. Le choix reste indépendant de la barre d’état. L’icône de
  règle près de X et Y change l’unité des mesures dans le panneau et sur les règles du document.
- **Afficher les astuces sur les outils** adapte l’aide au geste, au pointeur et aux touches maintenues
  pour le Pinceau, le Dégradé, la Pipette, les lassos polygonal et magnétique, le Texte horizontal,
  la Rotation de l’affichage et le Zoom. Avec la Pipette, Ctrl + glisser sur un échantillon déplace ce point.
  Dans le sélecteur de couleur de premier plan ou d’arrière-plan, cliquez sur la photo pour prélever une
  couleur. Validez avec OK ou choisissez Annuler pour garder la couleur de départ.
- En Couleurs indexées, Bitmap et Multicouche, **Supprimer les pixels recadrés** reste coché et grisé.
- Avec **Recadrage**, les champs **L** et **H** du panneau Informations indiquent en direct les dimensions
  du cadre sur la photo, dans l’unité des règles. Même si vous inclinez le cadre, ils mesurent ses côtés.
  La taille de sortie choisie prend effet à la validation.
- Avec les outils de peinture qui utilisent Alt pour la pipette, Maj + Alt + clic pose un échantillon ou supprime
  celui sous le pointeur. Avec l’outil Échantillonnage de couleur, Maj contraint le déplacement à un axe,
  même si le pointeur sort de l’image. À mi-chemin entre deux niveaux de couleur, la moyenne choisit le niveau
  pair en 8 et 16 bits. En 32 bits, elle conserve les fractions et les hautes lumières.
- Dans **Fenêtre › Histogramme**, survolez un niveau ou faites glisser la souris sur une plage pour
  en lire les statistiques. Un clic droit sur le graphique ouvre le menu des vues.
  La **Vue compacte** montre l’image entière. Avec plusieurs calques, la **Vue étendue** et la
  **Vue de toutes les couches** permettent aussi de choisir **Calque sélectionné**.
  Quand un calque de réglage est actif, **Composite de réglage** montre le résultat jusqu’à ce
  réglage inclus, sans les calques du dessus. Le panneau retrouve ce choix dès qu’il redevient disponible.
  Si une sélection est active, seuls les pixels sélectionnés à 50 % ou plus sont comptés.
  Pendant l’aperçu d’un réglage, le contour du graphique d’origine permet de comparer les deux états.
  Les repères numérotés correspondent aux échantillons de couleur du panneau Informations.
- La plage relevée dans l'Histogramme s'efface quand vous changez de source.
- Au-delà de 16 777 216 pixels, **Histogramme** peut travailler sur un échantillon de l’image.
  **Pixels** indique alors le nombre de points examinés. Une sélection active, un style de calque,
  un filtre ou un masque vectoriel nécessitant le rendu complet conserve le calcul exact.
  Cliquez sur le triangle d’avertissement, double-cliquez sur le graphique ou choisissez
  **Actualisation sans cache** pour compter tous les pixels jusqu’à la prochaine modification.
  Dans **Préférences › Performances**, réglez **Niveaux de cache** de 1 à 8 (4 par défaut), ainsi que la **Taille de cache des tuiles** (prise en compte au prochain lancement) ; trois boutons d’optimisation règlent les deux.
  Choisissez 1 pour toujours compter tous les pixels.
- Règle : ligne de mesure et rapporteur (Alt), gardés avec le document, valeurs dans la barre d'options et le panneau Informations (angle, longueurs ; en pixels ou dans les unités de
  l'échelle de mesure), « Redresser le calque » (Alt : sans recadrer)
- Image › Analyse (règles de PhotoCraft) : Définir l'échelle de mesure, Sélectionner des points de données,
  Enregistrer les mesures (sélection : surface, périmètre, circularité, valeurs de gris par élément 4-connexe ;
  règle : longueur et angle ; comptage), panneau Journal des mesures, Placer le marqueur d'échelle
- Ouvrez **Image › Analyse › Définir l’échelle de mesure › Personnalisé…**, puis tracez une ligne
  directement sur l’image. Sa longueur en pixels se met à jour pendant le tracé. Déplacez une extrémité
  pour affiner la mesure ou maintenez Maj pour un angle multiple de 45°. Échap annule le glisser en cours.
  Indiquez la longueur réelle et son unité, puis validez avec **OK**. La règle du document reste intacte.
- Dans **Image › Analyse**, enregistrez une échelle ou un choix de points de données sous un nom.
  Pour le réutiliser dans un autre document, choisissez son nom directement sous
  **Définir l’échelle de mesure** ou **Sélectionner des points de données**.
  Ouvrez **Personnalisé…** pour modifier ou supprimer un préréglage.
  **Par défaut** rétablit une échelle de 1 pour 1 en pixels ou coche tous les points de données.
  **Annuler** laisse les mesures du document intactes. Les paramètres enregistrés restent disponibles.
- Cochez **Conserver le journal** dans le Journal des mesures pour retrouver les mesures
  et les noms des documents au prochain lancement. Par défaut, le journal est limité
  à la session. Décochez la case pour supprimer la copie locale tout en gardant les
  mesures à l’écran jusqu’à la fermeture d’Imagine.
- Dans le Journal des mesures, sélectionnez les lignes à exporter ou laissez la sélection vide pour
  exporter le journal entier. Choisissez le texte séparé par des tabulations (`.txt`, `.tsv`) ou le CSV
  (`.csv`). Les deux formats conservent les colonnes utilisées par les lignes exportées.
- Dans le Journal des mesures, la corbeille demande confirmation. Un clic droit sur une ligne propose **Exporter…** et **Supprimer** pour elle seule. La colonne Histogramme montre une coche.
- Dans le Journal des mesures, les lignes que vous venez d'enregistrer sont déjà sélectionnées.
- Au survol, chaque en-tête du Journal des mesures dit ce que contient sa colonne.
- Dans le Journal des mesures, le blanc vaut 255 en 8 bits, 32 768 en 16 bits et 1 en 32 bits. Les mesures
  en 32 bits conservent les valeurs supérieures à 1.
- Dans le Journal des mesures, la médiane reste vide en 32 bits RVB et niveaux de gris.
- L'outil Compteur (`I`) pose des repères numérotés par groupe au centre des pixels, à l'endroit où vous relâchez
  le bouton. Échap annule la pose ou le déplacement. Glissez un repère
  pour le déplacer ou faites Alt + clic pour le supprimer. Un ajout réactive Affichage › Afficher › Comptage
  et laisse les groupes masqués. Imagine conserve les groupes dans le document et les modifications dans l'historique.
  Les repères gardent leurs coordonnées quand l'image est recadrée, redimensionnée ou pivotée.
- Outil Annotation (`I`) et panneau Annotations : notes avec auteur et couleur, gardées dans le document ; Fichier ›
  Importation › Annotations reprend celles d'un PSD ou d'un document Imagine. Le bouton de la barre d'options
  reste enfoncé tant que le panneau est visible. **Échap** garde le texte saisi et quitte le champ.
- Règles en sept unités (pixels, pouces, centimètres, millimètres, points, picas, pour cent)
- La **Pipette** glissée sur une autre fenêtre de document en prend la couleur.
- Avec la **Pipette**, Alt enfoncé à l'appui envoie la couleur à l'arrière-plan pour tout le glisser.
- La règle de gauche espace ses graduations pour que chaque nombre soit écrit en entier.

## Calques et groupes

- Documents en onglets, calques avec opacité, visibilité et les 27 modes de fusion de Photoshop ; chaque calque a sa position
  et garde ce qui sort du document (outil Déplacement)
- Calque « Arrière-plan » verrouillé comme dans Photoshop (opaque, toujours en bas ; il devient un calque par
  un clic sur son cadenas ou un double-clic)
- Groupes de calques (passe-transmission ou isolés, avec masque), ouverts ou fermés dans le panneau Calques ;
  verrous (pixels transparents, pixels de l'image, position, tout) ; plusieurs calques sélectionnés à la fois
  (Ctrl + clic, Maj + clic) pour les associer, les fusionner, les supprimer ou les déplacer, et glissés ensemble dans
  le panneau Calques (Alt : leurs copies), ou sur la vue ou l'onglet d'un autre document pour les y copier
- Les fichiers PSD et PSB sont lus et écrits par bandes. Un document de 20 000 ou 30 000 pixels de côté s'ouvre si ses pixels
  tiennent dans les trois quarts de la mémoire libre. À l'enregistrement, Imagine prévient s'il en faudrait plus pour le rouvrir.
- Les fichiers `.imagine`, TIFF, PNG et JPEG sont aussi écrits par bandes, et les grands TIFF, PNG et JPEG courants lus de même. Si
  l'écriture échoue, l'ancien fichier reste intact.
- Les fichiers Imagine, PSD et PSB avec calques conservent les calques sélectionnés et le calque actif.
  Si vous avez désélectionné tous les calques, la liste se rouvre sans cible.
- Boîte Nouveau calque (masque d'écrêtage, couleur, mode, opacité, remplissage neutre) ; couleurs des calques (clic droit sur l'œil)
- Dans le panneau Calques, survoler un mode de fusion le montre sur l'image avant de le choisir. Un clic droit sur l'œil masque ce calque
  ou tous les autres ; Alt + clic sur l'œil fait de même pour les autres.
- `Ctrl+/` verrouille entièrement les calques sélectionnés, ou retire leurs verrous ; Calque › Verrouiller les calques… ouvre la boîte.
- Un nouveau style se range après les groupes du panneau Styles.
- Pixelliser, Convertir en calques et Convertir en objet incorporé agissent sur tous les objets dynamiques sélectionnés. Remplacer le
  contenu renomme un calque qui portait le nom de l'ancien fichier.
- Calque › Masquer les calques, Lier les calques (les calques liés se déplacent ensemble), Sélectionner les calques liés
- Calque › Lier par propriété… : des calques partagent ce que l'on coche (pixels, transformation, opacité et fond, mode de fusion, réglages,
  filtres dynamiques, masque filtrant, style, masques). Ce qui change sur l'un change sur les autres, en une seule étape d'historique ; les autres calques le montrent
  déjà pendant le trait, la transformation ou le réglage. Chaque calque garde sa place.
  Un filtre réglé à une place de l'image (Fluidité, Marionnette, maquette…) et le masque filtrant gardent leur place sur chaque objet ; un tel filtre demande la
  même échelle et la même rotation. À la création, le calque actif donne ses valeurs aux autres. Un calque verrouillé garde ce que son verrou protège, et la barre
  d'état le dit. Un signe dans le panneau Calques montre le lien, son infobulle les propriétés ; la même boîte les change ou délie. Copiés
  ensemble, des calques gardent un lien entre eux. Le fichier `.imagine` demande alors une version d'Imagine qui connaît ces liens ; un PSD
  ou un TIFF garde le contenu de chaque calque, sans le lien, avec un avertissement.
- Faites un clic droit sur une vignette ou dans l’espace vide du panneau Calques pour choisir sa taille
  ou remplacer les aperçus par des icônes. Le cadrage peut suivre le document, le plan de travail du calque
  ou les pixels du calque. Les masques restent cliquables dans les quatre tailles.
- Dans le menu du panneau Calques, **Options de panneau…** regroupe la taille et le cadrage des vignettes,
  l’aperçu des déplacements, l’ajout de « copie » aux noms des duplicatas et l’ouverture de la liste des
  nouveaux effets. Activez les icônes de masque pour distinguer un masque de fusion (cercle) d’un masque
  vectoriel (trait oblique). Si vous désactivez le masque par défaut des remplissages, une sélection active
  crée toujours son propre masque. Les calques de réglage gardent leur masque.
- Dans le panneau Calques, choisissez **Plan de travail** pour voir les plans qui contiennent les calques
  sélectionnés. Sans sélection ou avec un calque hors plan, toute la pile reste visible. **Groupe** montre les
  dossiers et leur contenu. Ces deux filtres gardent les dossiers ouverts ou fermés.
- Les recherches par nom, type, effet, mode, attribut, couleur ou objet dynamique trouvent aussi les calques
  des dossiers fermés. Le retrait indique leur profondeur. **Attribut** propose neuf critères et leurs
  contraires, dont les options de fusion avancées (couches exclues, fusion conditionnelle, etc.).
- Dans **Objet dynamique**, le bouton Bibliothèque retrouve les éléments liés à une bibliothèque dans un
  PSD ou PSB. Imagine utilise leur rendu enregistré sans se connecter à la bibliothèque. Le lien est conservé
  lors du réenregistrement en PSD ou PSB tant que les pixels du rendu restent intacts et en place.
- Un PSD ou PSB garde les objets dynamiques emboîtés jusqu'à 8 niveaux. Au-delà, Enregistrer demande un autre fichier et
  propose .imagine.
- Sélection › Rechercher les calques, Isoler les calques.
  Le filtre Sélectionné garde les calques choisis à son activation, même quand la sélection change, et liste
  aussi les calques créés pendant qu'il agit. Un groupe choisi y apparaît avec tout son contenu. Chaque
  document garde sa liste. Désactivez puis réactivez le filtre pour reprendre la sélection actuelle.
- Faites glisser un calque par son nom ou sa vignette, même s’il n’est pas encore sélectionné. Relâchez au centre
  de la ligne du groupe quand elle s’encadre pour y placer le calque. Le groupe peut être vide ou fermé.
  Pour déplacer plusieurs calques, sélectionnez-les avec Ctrl ou Maj puis faites glisser l’un d’eux. Ils gardent
  leur ordre et une seule annulation les remet à leur place. Maintenez Alt pour les copier.
- Relâchez un calque de pixels sur la ligne d’un cadre vide pour en faire son image. Sur un cadre déjà rempli, seul un
  objet dynamique remplace l’image. L’image garde sa place dans le document.
  Pendant le glissement, la toile montre le résultat du déplacement ou de la copie, y compris sous le masque
  d’un dossier. Échap annule l’aperçu sans ajouter d’étape à l’historique.
- Alt + clic sur le triangle d’un dossier ouvre ou ferme tous les groupes. Un clic droit sur le triangle
  permet d’agir sur ce dossier ou sur tous les autres. Pour retrouver les dossiers ouverts avec **Annuler**,
  choisissez **Réduire tous les groupes** dans le menu du panneau Calques.
- Pour sortir un calque du groupe, déposez-le sur le bord supérieur du dossier ou juste au-dessus du calque
  qui suit le groupe. Sous le dernier enfant, glissez vers la gauche pour remonter d’un ou plusieurs niveaux.
  Le trait indique le retrait choisi. Un dépôt dans le vide en bas de la liste place le calque à la racine,
  au-dessus de l’éventuel Arrière-plan.
- Outil Déplacement : sélection automatique (calque ou groupe, Ctrl pour un clic), options de transformation, boutons d'alignement et de répartition ; Calque › Alignement et Calque › Répartition
- **Calque › Alignement** compte aussi les calques liés : un calque lié au seul calque choisi vient à lui. Un calque seul s'aligne sur la
  sélection ou sur son plan de travail ; sinon, la commande est grisée. Un calque qui dépasse de l'image se mesure en entier.
- **Calque › Répartition** compte aussi les calques liés aux calques choisis. Si vous avez sélectionné
  des pixels ou si des calques liés se trouvent dans un groupe, les partenaires se déplacent ensemble.
- Pour déplacer une forme, appuyez sur **V** et faites-la glisser. Son fond et son contour
  suivent le tracé bleu. Les flèches déplacent la forme d’un pixel, **Maj + flèche** de dix pixels.
- Outil Déplacement avec une sélection : tiré depuis l’intérieur, il déplace les pixels sélectionnés (Alt les duplique, les flèches les décalent) et
  les garde entiers, même hors du document, jusqu'à la désélection, un changement d'outil ou Entrée ; sans sélection, Alt + glisser duplique le calque et Maj + clic en sélection automatique ajoute un calque à la sélection
- Tiré depuis l'extérieur de la sélection, l'outil Déplacement prend le calque entier, et la sélection le suit. Alt copie le calque.
- **Pipette** › Échantillon : Calque actif (la couleur sous son masque), Actif et inférieurs, Tous les calques, avec ou sans les réglages.
- **Calque par Copier** sur une forme avec une sélection copie la forme entière, encore modifiable.
- **Calque par Copier** ne copie pas de pixels sélectionnés d'un calque où Tout verrouiller est actif. Sans sélection, le
  calque entier est copié, sans ses verrous.
- **Coller dedans** et **Coller dehors** gardent le calque collé dans l'image.
- Outil Plan de travail : un clic droit dans un plan liste les calques sous le pointeur, avec leurs groupes.
- Avec l'outil Plan de travail, tirez le nom d'un plan pour le déplacer. Dans le plan, un clic choisit un calque et un glisser le
  déplace, avec l'outil Déplacement.
- **Effacer le style de calque** remet aussi le mode de fusion, l'opacité et le fond.
- Dans un document Multicouche, l'outil Déplacement emporte toutes les encres de l'arrière-plan.
- Calque › Disposition › Inverser ; Calque › Exportation rapide au format PNG (le calque seul, rogné)
- Calque › Disposition déplace plusieurs calques choisis ensemble, avec leurs calques écrêtés et leurs groupes
- Convertir en Niveaux de gris avec une seule couche active ne garde que cette couche, après une question
- Un style de calque collé dans un document d'une autre résolution garde sa taille imprimée
- Un calque que le filtre du panneau Calques cache ne reste pas sélectionné
- Peinture : la Forme d'historique artistique peint avec la pointe choisie ; les touches de chiffre règlent l'opacité, le flux et le lissage ;
  l'inclinaison du stylet allonge la pointe ; les outils prédéfinis gardent la forme personnalisée, le dégradé et le motif ;
  Fond du tracé accepte l'historique
- Annuler garde les calques choisis juste avant l'étape annulée. Avec plusieurs calques choisis, le Pinceau et la Gomme demandent d'en choisir un seul
- Une **transformation** qui ne fait que déplacer des pixels arrive sur des pixels entiers.
- **Importer des annotations** lit aussi les fichiers PDF.
- Les repères d'un plan de travail ne se montrent que sur lui ; une préférence montre ceux des plans inactifs.
- Le clic droit de l'outil **Tranche** combine, divise et ordonne les tranches.
- **Ctrl+Maj+B** et **Ctrl+Maj+I** prennent le vrai gras et le vrai italique de la police quand elle les a.
- Un calque dupliqué vers un autre document va au plan de travail qu'il recouvre.
- Image › Dupliquer ; Image › Recouvrement (CMJN et Multicouche issu du CMJN, 8 bits : chaque encre passe sous ses voisines aux bords des couleurs) ; Calque › Renommer le calque ; Calque › Cache (Supprimer la frange, Retirer le cache noir, Retirer le cache blanc, Décontamination des couleurs : la frange prend les couleurs opaques voisines, comme dans Sélectionner et masquer)
- **Décontamination des couleurs** corrige aussi les franges qui dépassent du document. La transparence du
  calque reste intacte. La commande et l’option **Décontaminer les couleurs** de Sélectionner et masquer
  conservent la précision du document, y compris les encres CMJN et les hautes lumières en 32 bits.
- Calque › Supprimer › Calques masqués, avec les calques écrêtés sur un calque masqué
- Panneau Compositions de calques : visibilité, position et apparence des calques retenues et rétablies, dernier état
  du document, mise à jour par propriété, avertissement des calques supprimés ; Fichier › Exportation › Compositions
  de calques vers fichiers
- Calque › Dupliquer le calque : nom, document de destination et plan de travail choisi, un ou plusieurs calques (grisé en Couleurs indexées, Bitmap et Multicouche) ; après une copie vers un autre document, l’original reste actif ; une action retrouve ce document par son nom et, s’il n’est pas ouvert, fait la copie dans le document actif ; un plan de travail copié vers un autre document se place à côté de ce qui s’y trouve et agrandit la zone de travail ; un calque seul se copie aussi dans un plan de travail du même document
- Dans le panneau Calques, **Créer un groupe** range les calques choisis dans le groupe. Ctrl + clic crée un groupe vide
  sous le calque actif, Alt + clic ouvre la boîte de dialogue.
- Outil Déplacement : un appui sur le nom d'un plan de travail le sélectionne et passe à l'outil Plan de travail
- Outil Déplacement : un rectangle tiré dans le vide choisit les calques qu'il touche ; Ctrl le prend un instant depuis les
  autres outils ; les limites du calque s'affichent au survol
- Les masques d'écrêtage suivent les calques ajoutés, déplacés, associés ou supprimés
- Un simple calque de pixels a des menus courts dans le panneau Calques. Préférences › Interface › « Afficher les
  menus contextuels et déroulants simplifiés » rend les menus complets.
- Un clic droit sur L, H, X ou Y dans Propriétés choisit l'unité de ce champ, jusqu'au prochain changement de
  l'unité des règles.
- L'outil Déplacement copie des calques, les pixels sélectionnés ou un arrière-plan seul dans un autre document :
  relâchez sur son image, ou passez par son onglet. Maj les met à la même place ou au centre, Échap annule. Leurs
  couleurs suivent le document d'arrivée.
- Outil Déplacement : pendant le tracé du rectangle qui choisit des calques, la **barre d'espace** le déplace. Le panneau Informations montre sa taille.
- Options de transformation : sur un calque vidéo vide, le cadre est le canevas et les pixels suivent les poignées.

## Masques, fusion et styles de calque

- Masques de fusion : tout faire apparaître ou masquer, d'après la sélection ou la transparence, appliquer,
  supprimer, activer, lier ; ils se peignent au pinceau, à la gomme, au pot de peinture, au dégradé et par Remplir
- Déliez le masque, cliquez sur sa vignette puis appuyez sur Ctrl+T. L’aperçu montre ce que le masque
  révèle pendant le déplacement. Le calque, le tracé de la forme ou le contenu du groupe reste en place.
  Pour déplacer une partie du masque, sélectionnez-la avant Ctrl+T. Pour déplacer l’image sous un masque
  fixe, cliquez sur la vignette du calque avant Ctrl+T.
- Dans le panneau Calques, cliquez sur la vignette du masque puis sur la corbeille ou appuyez sur Suppr
  dans la liste sans sélection de pixels. Seul le masque disparaît, le calque ou le groupe garde son contenu.
  Glissez la vignette du masque sur la corbeille pour choisir entre Supprimer et Appliquer. Appliquer est
  réservé aux calques de pixels. Alt pendant le dépôt supprime le masque directement, sans modifier les pixels.
  Glissez la vignette d'un masque de fusion ou vectoriel sur un autre calque pour l'y déplacer, avec Alt pour l'y copier.
  Si ce calque a déjà un masque, Imagine demande s'il faut le remplacer.
  Un clic sur la corbeille avec le calque lui-même ciblé demande confirmation.
- Masques composés : un calque, un groupe ou un calque de réglage, de filtre ou de remplissage peut avoir jusqu'à 64 masques de
  fusion. Calque › Masque de fusion › Ajouter un masque de plus part de la sélection s'il y en a une. Chaque masque s'ajoute aux
  précédents, s'en soustrait, les croise ou les exclut ; il s'active, s'inverse sans changer ses pixels, se lie, se renomme et change de
  place, et a sa densité et son contour progressif. Le panneau Calques lui donne une ligne sous le calque, le panneau Propriétés une
  liste, et le panneau Couches une ligne pour chacun ; les outils peignent le masque choisi. `imagine-cli info` les décrit. Le fichier `.imagine` les garde (il demande alors une version d'Imagine qui les
  connaît) ; un PSD reçoit un seul masque, au même résultat, avec un avertissement.
- Masques dynamiques : un masque de fusion calculé d'après l'image, qui la suit quand elle change. Calque › Masque de fusion › Masque
  dynamique propose la luminosité (avec une courbe), une plage de teintes (teinte, largeur, adoucissement, saturation minimale) et une
  bande de fréquences (rayon fin, rayon large, intensité). La courbe montre l'histogramme de l'image lue. Prélever la teinte, puis un
  clic dans l'image, centre la plage sur la couleur cliquée ; sur une couleur terne, la saturation minimale descend pour l'inclure. Il lit le calque ou le groupe, ou les calques en dessous ; un calque de
  réglage, de filtre ou de remplissage lit toujours ce qui est dessous. Il se combine avec les autres masques et se règle en direct dans
  le panneau Propriétés. Il suit la retouche pendant le geste, par étapes sur un grand document, et prend ses valeurs exactes au relâchement. On ne le peint pas : Convertir en masque peint fige ses valeurs. Une
  image en niveaux de gris n'a pas de plage de teintes. Le fichier `.imagine` garde ses réglages (il demande alors une version d'Imagine
  qui les connaît) ; un PSD ou un TIFF reçoit ses valeurs, avec un avertissement. Ses
  réglages, comme l'ordre, l'opération et le nom d'un masque, s'enregistrent dans les actions d'Imagine. Le glisser d'un masque sur un
  autre calque aussi.
- Affichage du masque de fusion : Alt + clic sur sa vignette le montre seul, `\` en surimpression rouge ; « Options du
  masque de fusion… » règle la couleur et l'opacité de la surimpression
- Masques vectoriels, sur les calques et les groupes : Calque › Masque vectoriel (Tout faire apparaître, Tout masquer, Tracé sélectionné, Supprimer, Activer, Lier) et Calque › Pixellisation › Forme, Fond et Masque vectoriel ; dans le panneau Calques, Ctrl + clic sur sa vignette le récupère comme sélection, Maj + clic le désactive, un clic sur le lien le délie ; un calque de remplissage créé avec un tracé actif est masqué par lui
  En RVB 8 bits, une grille de 17 × 15 points par pixel lisse les bords des masques vectoriels
  et les contours des calques de forme et des cadres.
  La densité et le contour progressif s’appliquent après ce lissage. Les documents 16 et
  32 bits conservent les nuances intermédiaires du masque.
- `Ctrl`+clic sur un masque vectoriel sans tracé sélectionne toute la zone de travail.
- Masques d'écrêtage (Ctrl+Alt+G, Alt + clic sur la ligne entre deux calques, « Utiliser le calque précédent pour créer un masque d'écrêtage » ; un calque de réglage peut servir de base) ; opacité de fond
- Fusion avancée : couches, masquage (aucun, faible, fort), fusion conditionnelle avec curseurs scindés, et les cinq options de groupe (effets intérieurs, calques écrêtés, forme définie par la transparence, masques qui masquent les effets)
- Courbes de fusion : Style de calque › Options de fusion dose l'opacité d'un calque selon la valeur de son image, ou de ce qui se trouve
  dessous, avec une courbe pour l'ensemble et une pour chaque couche. Elles s'ajoutent à Fusionner si et agissent aussi en
  CMJN et en Lab. Un PSD ne les connaît pas : Imagine les y enregistre en curseurs ou en masque et vous prévient.
- Dans Fusion si, le curseur noir peut passer à droite du blanc. Alt sépare les moitiés d’un curseur.
  Glisser sans Alt conserve leur écart. Cela fonctionne pour Ce calque et Calque sous-jacent, sur chaque
  couche. Valider sans changement laisse l’historique intact.
- Dans les huit modes de fusion où le réglage Fond modifie le calcul des couleurs, il conserve cet effet
  après écrêtage ou ajout d’un style de calque. À 0 % de fond, le contour vectoriel reste visible.
- Contour en dégradé propose Simuler et les méthodes Perceptive, Linéaire, Classique et Lisse, y compris
  avec Forme éclatée. Les fichiers Imagine et PSD conservent ces choix. Avec **Aligner sur le calque**,
  le dégradé couvre la zone de travail pour un groupe ordinaire et le contour lui-même pour un calque seul,
  un plan de travail ou un groupe qu’il contient. Sans alignement, il couvre les limites du calque.
- Quand tous les contours sont extérieurs, l’estampage du contour part du bord de la forme et s’atténue
  vers l’extérieur. Le relief reste visible même à 0 % d’opacité du contour.
- Les lueurs interne et externe en mode Précise arrondissent la largeur de la partie pleine au pixel
  le plus proche. Le bruit de la lueur externe varie dans les limites du curseur et s’atténue au bord.
- Dans le menu du panneau Styles, choisissez **Vue en grille** pour parcourir les vignettes.
  Vous pouvez afficher tous les styles ou filtrer par groupe. Le survol indique le groupe et le nom du style.
  **Vue en liste** retrouve le style sélectionné. Imagine conserve la vue choisie au prochain démarrage.
- Dans le panneau Styles, sélectionnez un de vos styles ou groupes, puis appuyez sur F2
  ou choisissez **Renommer…** dans le menu contextuel. Imagine ajoute un numéro si le nom existe déjà.
- Dans Style de calque, **Nom** renomme le calque ; **Définir par défaut** mémorise les réglages de l’effet courant, même après
  redémarrage. **Rétablir les valeurs par défaut** rappelle ces réglages pour cet effet uniquement.
- Styles de calque : ombre portée, ombre interne, lueurs externe et interne, biseautage et estampage, satin, incrustations couleur, en dégradé et de motif, contour ; boîte Style de calque avec aperçu en direct, éclairage global, copier/coller/effacer le style, mise à l'échelle des effets, masquer tous les effets, pixelliser le style, créer des calques d'après les effets ; « fx » et liste des effets dans le panneau Calques ; panneau Styles (styles prédéfinis, Nouveau style, nouveau groupe, chargement et enregistrement des bibliothèques de styles .asl)
  Sur les bords francs en 8 bits, chaque contour de 1 à 250 px conserve son propre lissage,
  y compris quand plusieurs contours se superposent. En position centrée, une largeur impaire
  se répartit à parts égales de chaque côté du bord.
- Pour encadrer l’image, appliquez un **Contour** en position **Intérieur** à un groupe contenant
  un calque de remplissage qui couvre toute l’image. Là où d’autres pixels du groupe dépassent
  après un recadrage, le contour suit le bord de ces pixels.
- Fichier › Scripts › Aplatir tous les effets de calque
- Un clic sur le nom d'un plan de travail masqué vise son masque. La barre des tâches du masque sert aussi aux groupes.

## Calques de filtre

- Dans **Calque › Nouveau calque de filtre**, choisissez un des 39 filtres. Un filtre agit sur les calques visibles
  en dessous de lui dans le document ou dans son groupe. Les pixels d’origine restent intacts.
- La sélection devient le masque du filtre. Peignez sur le masque pour limiter l’effet ou réglez son opacité,
  son mode de fusion et ses options de fusion. Un filtre dans un groupe en mode Passe-transmission isole ce groupe.
- Les 28 filtres réglables ont un aperçu en direct. Double-cliquez sur leur vignette ou choisissez
  **Calque › Options de contenu de calque** pour les modifier. Les 11 autres s’appliquent dès le clic.
- Cristallisation, Mezzo-tinto, Diffusion, Soufflerie et Ajout de bruit gardent le même motif aléatoire, même après
  réouverture du fichier.
- Les calques de filtre fonctionnent en 8, 16 et 32 bits. Enregistrez en `.imagine` pour les conserver.
  Seuls les documents qui en contiennent exigent une version d’Imagine qui les prend en charge.
  Les exports PSD, PSB, OpenRaster et la copie SVG signalent les calques omis. L’image fusionnée d’OpenRaster
  et celle des PSD et PSB enregistrés avec la compatibilité maximale conservent le rendu.
- **Déformation › Calque Dispersion…** déplace les pixels du dessous d’après leurs propres couleurs, ou d’après un calque ou
  un groupe choisi dans « Source de la carte ». L’effet suit ce calque pendant le geste, même masqué ; sur un
  grand document, il se met à jour moins souvent.
- Flou optimisé, Personnalisé, Demi-teintes couleur, Pointillisme, Réduction du bruit, Peinture à l'huile et Flou de l'objectif gardent tous leurs
  réglages. Pointillisme et Flou de l'objectif gardent aussi leur motif aléatoire.
  Pointillisme prend la couleur d'arrière-plan à la création ; changez-la ensuite dans sa boîte. Flou de l'objectif prend sa profondeur dans la
  transparence des calques du dessous, une couche alpha ou un masque de fusion, et la suit quand elle change. Si la source est supprimée, la
  dernière carte reste.

## Calques de réglage et de remplissage

- Les 18 calques de réglage (Calque › Nouveau calque de réglage et bouton du panneau Calques),
  avec masque, opacité et mode de fusion ; réglés en direct dans le panneau Propriétés (écrêter au calque, état
  précédent maintenu, valeurs par défaut, visibilité, supprimer) ; enregistrés dans `.imagine`
- **Clarté et correction du voile** a deux curseurs de −100 à +100. La correction du voile retire ou ajoute de la brume
  par rapport à la couleur la plus claire de l'image ; la clarté renforce ou adoucit le contraste local. Le réglage
  fonctionne en RVB, niveaux de gris, CMJN et Lab, à 8, 16 et 32 bits. **Grain** règle la quantité,
  la taille et la rugosité. Le motif reste stable au zoom et à la réouverture. Le Pinceau de réglage
  permet de peindre chaque effet sur son masque. Imagine peut aussi rouvrir ces réglages et ceux de
  **Lumière** dans un PSD ou PSB grâce à une extension qui lui est propre. Pour les autres lecteurs,
  incluez l’image fusionnée lors de l’enregistrement.
- En CMJN, Niveaux, Courbes et Mélangeur de couches donnent accès aux quatre encres, noir compris.
  En Lab, les trois composantes se règlent séparément. Les commandes d’Image › Réglages font de même (Mélangeur de couches
  sauf en Lab). Dans ces modes, Auto de Niveaux règle la couche affichée et Options est absent. Les pipettes
  de Niveaux y lisent les encres ou les valeurs Lab (sans point gris en Lab) ; celles de Courbes sont grisées. Couches et Fusion si s’y enregistrent,
  sans effet sur l’image.
- Panneau Réglages : un clic ajoute un calque de réglage
- Le panneau Propriétés affiche le nom et le type du calque actif. Repliez les sections dont vous n’avez
  pas besoin pour garder les réglages utiles à portée de main.
  - **Texte** — Caractère donne accès à la police, au style, au corps, à l’interlignage, au crénage, à l’approche,
    aux échelles, à la couleur et aux options OpenType. Paragraphe regroupe l’alignement, la justification,
    les retraits et les espacements. Options de texte permet de régler le lissage et l’orientation.
    Les champs suivent la sélection de caractères et les calques de texte sélectionnés.
  - **Document** — Réglez la taille et l’orientation de la zone de travail, liez ses dimensions, choisissez
    l’unité des règles et affichez les grilles ou les repères.
  - **Calques et tracés** — Transformer affiche la position et la taille de l’ensemble des calques sélectionnés.
    Avec l’outil Sélection de tracé, ces champs agissent sur les seuls composants choisis. Le panneau permet aussi
    d’aligner et de répartir les calques, de combiner les formes et de lancer les actions rapides disponibles.
  - **Formes, cadres et masques** — Réglez le fond et le contour, les rayons d’un rectangle, les pointes de flèche
    d’un trait, le contour d’un cadre ou encore la densité et le contour progressif d’un masque.
- Pinceau de réglage (`B`) : peindre un réglage (Niveaux, Courbes, Exposition…) là où on le veut ; le trait crée
  le calque de réglage et peint son masque (Ajouter, Soustraire), « Choisir un objet » surligne l'objet au survol et lui applique le réglage au clic,
  Incrustation montre les zones peintes. La barre contextuelle propose le réglage, « Choisir un objet », la taille
  et Propriétés ; sur un calque de réglage masqué, elle a aussi Ajouter, Soustraire, Incrustation et « Ajouter un nouveau réglage ».
  **Clarté et correction du voile** démarre à 50 et 50, **Grain** à 50, en RVB 8 et 16 bits.
  **Lumière** démarre à +1 IL. Ajustez l’exposition, le contraste, les tons clairs, les ombres, les blancs et
  les noirs dans Propriétés. Le format `.imagine` conserve ce réglage. **Couleur et vibrance** propose aussi
  la température et la teinte de la balance des blancs.
  La liste grise les réglages que le mode ou la profondeur de l’image n’acceptent pas.
- Avec le Pinceau de réglage, Alt + clic prélève une couleur.
- Calques de remplissage : Couleur unie, Dégradé (cinq styles, angle, échelle, aligner sur le calque) et Motif (angle,
  échelle, lier au calque, aligner sur l'origine ; un glisser sur l'image déplace le motif lié pendant que sa boîte est
  ouverte) ; Calque › Pixellisation
- Outil Dégradé : en mode Dégradé (par défaut), un tracé pose un calque de remplissage Dégradé (le calque de pixels vide
  choisi le devient) et un tracé ailleurs le redessine ; son début et sa fin, ses arrêts de couleur et leurs milieux se
  retouchent sur l'image (ajout, déplacement, arrachage, Alt prélève, flèches pour le tourner), la barre d'options et le
  panneau Propriétés le modifient en direct ; le Dégradé classique peint les pixels ; sur un masque de fusion, chaque méthode
  pose les niveaux de gris de Photoshop (conversion dans le gris de travail)
- Dans **Remplissage en dégradé**, faites glisser le dégradé directement sur l’image.
  **Réinitialiser l’alignement** le recentre dans la zone délimitée par le masque si **Aligner sur
  le calque** est coché, ou dans l’image entière si la case est décochée. Validez tous les déplacements
  en une seule étape ou cliquez sur **Annuler** pour retrouver la position initiale.
- Sur un calque Dégradé, la barre des tâches contextuelle permet de choisir ou de créer un dégradé prédéfini,
  de changer de style et d’inverser le dégradé. Cliquez sur **Modifier les arrêts d’opacité**, puis sur un arrêt
  de la ligne. Le cercle de la barre ouvre le curseur d’opacité. Le panneau Propriétés et l’image indiquent le
  même arrêt. Un seul **Annuler** rétablit la valeur d’avant le glissement.
- Avec l’outil Dégradé, **Entrée** ouvre le sélecteur de dégradés prédéfinis au pointeur. Appuyez à nouveau
  sur **Entrée** pour le refermer sans rien choisir. Le raccourci laisse la priorité aux champs de saisie,
  au tracé en cours et aux poignées du dégradé.
- Dans Propriétés, tournez le cadran **Angle** pour orienter le dégradé. Maintenez **Maj** pour avancer
  par pas de 45°. **Échap** annule le geste. Les flèches et la molette règlent l’angle par pas de 1°,
  de 10° avec **Maj** ou de 0,1° avec **Alt**.
- Dans les styles **Radial** et **Losange**, tirez la poignée perpendiculaire à la ligne vers le centre
  pour aplatir le dégradé. Le centre et le grand rayon restent en place. Le rapport des rayons varie de
  1 à 20. Les fichiers Imagine, PSD et PSB conservent ce réglage.
- En RVB et en niveaux de gris 32 bits, le Dégradé classique peint les dégradés opaques noir et blanc en
  lumière linéaire. Permuter les deux couleurs revient à cocher Inverser. La méthode Bandes garde la
  première couleur jusqu’au deuxième arrêt.

## Objets dynamiques et filtres dynamiques

- Objets dynamiques incorporés ou liés : Calque › Objets dynamiques (convertir, Nouvel objet dynamique par Copier,
  Modifier le contenu dans son propre onglet, Remplacer et Exporter le contenu, Rééditer le lien, Mettre à jour le
  contenu modifié, Incorporer (tous les calques liés au même fichier), Convertir en objet lié (ce calque seul), Convertir en calques, Réinitialiser la transformation, Mode
  d'empilement), Fichier › Ouvrir en tant qu'objet dynamique, Importer et incorporer, Importer et lier ;
  transformations sans perte (toujours recalculées depuis le contenu). Les copies partagent leur contenu.
  Convertir en calques accepte aussi un objet déformé : un contenu d'un seul calque peut garder sa déformation, plusieurs calques reviennent sans elle.
  Le panneau Calques affiche un badge et permet de filtrer les objets selon l'état du lien. Statistiques,
  Chargement des fichiers dans une pile, les cadres et l'Assemblage utilisent les objets dynamiques.
- Un contenu enregistré à une autre taille remplit le même cadre dans le document.
- Imagine vérifie les fichiers liés du document actif toutes les deux secondes et au retour dans le document
  ou l'application. Quand un fichier change, toutes ses copies se mettent à jour ensemble. Annuler rétablit
  leur contenu précédent jusqu'à une mise à jour manuelle ou une nouvelle modification du fichier.
- Si le fichier lié a changé pendant que le document était fermé, Imagine conserve l'image enregistrée et
  signale le lien modifié. Choisissez Calque › Objets dynamiques › Mettre à jour le contenu modifié pour
  charger la nouvelle version. L'image reste aussi intacte si le fichier est introuvable ou illisible.
- Déposez des images sur le canevas pour les incorporer au document visé dans l'ordre reçu.
  Un dépôt sur un cadre remplace son contenu, même si le cadre n'est pas sélectionné.
  Hors du canevas, les fichiers s'ouvrent dans des onglets distincts, dans l'ordre naturel de leurs noms.
- Dans un document à plans de travail, l'image déposée va au centre du plan actif, où que soit le pointeur. Pour choisir un autre plan,
  cliquez d'abord sur l'un de ses calques.
- Une image collée ou importée, ou une nouvelle forme, dont le centre est hors du plan de travail du calque actif se place au-dessus de
  ce plan, ou dans celui qu’elle recouvre : elle n’est plus coupée.
- Une forme qui dépasse du canevas reste entière après **Convertir en objet dynamique**. Un dégradé ou un motif réglé sur le canevas garde
  sa place.
- Déposez un PDF multipage sur le canevas pour placer chaque page sur son propre calque. Imagine
  suit la plage choisie dans Préférences › Gestion des fichiers, dans la limite de 16 pages. Échap
  ignore la page en cours. Un dépôt sur un cadre et la commande Importer et incorporer conservent
  les pages côte à côte dans une seule image.
- Dans Fichier › Importer et incorporer, sélectionnez plusieurs fichiers pour placer chaque image
  sur son propre calque. Validez la transformation pour passer à la suivante ou appuyez sur Échap pour
  ignorer l'image en cours. Chaque placement validé s'annule en une étape. La série attend votre retour
  si vous changez de document et laisse intact le contenu d'un cadre sélectionné.
- Dans Préférences › Général, désactivez Redimensionner l'image lors du placement pour laisser
  déborder une image trop grande. Désactivez Toujours créer des objets dynamiques lors du placement
  pour incorporer l'image sur un calque de pixels. Cochez Ignorer la transformation lors du placement
  pour valider l'importation directement.
- Les fichiers liés et le contenu des cadres restent des objets dynamiques. Dans un cadre, une image
  incorporée qui tient en largeur et en hauteur se centre à 100 %. Par défaut, une image plus grande
  ou liée couvre le cadre. Le remplacement de son contenu s'annule en une étape.
- Hors cadre, une image de résolution supérieure garde sa taille physique avant l'ajustement à la page.
  Une image de résolution inférieure garde ses dimensions en pixels. Les objets dynamiques conservent
  les décalages positifs au demi-pixel près et l'affichage initial s'aligne sur la grille des pixels.
- Si le zoom coupe la page sur les deux axes sans rotation de la vue, Importer et incorporer et
  Importer et lier centrent l'image sur la partie visible. Sinon, le centre de la page sert de repère.
  Pour Importer et incorporer, une sélection rectangulaire à bords nets est prioritaire. L'importation
  la désélectionne et Annuler la rétablit.
- Pendant la transformation, les objets dynamiques s’affichent sans leurs filtres, appliqués à nouveau à la validation.
- Dans Propriétés › Objet dynamique, le réglage Interpolation propose Au plus proche, Bilinéaire et Bicubique.
  Chaque changement recalcule le placement depuis le contenu d'origine et s'annule en une étape.
  Une méthode choisie pendant une Transformation manuelle devient celle de l’objet.
- Filtres dynamiques : une commande du menu Filtre ou d'Image › Réglages (sauf Virage HDR et Correspondance de la couleur)
  appliquée à un objet dynamique devient un filtre dynamique, refait
  à chaque rendu ; lignes du panneau Calques (masque filtrant, chaque filtre avec son œil, double-clic pour le
  modifier ou modifier ses options de fusion), Calque › Filtre dynamique (désactiver, masque filtrant, Options de
  fusion, effacer), Filtre › Dernier filtre ; enregistrés avec leurs réglages
- Fluidité, Grand-angle adaptatif, Flamme et Cadre deviennent aussi des filtres dynamiques ; Arbre est grisé sur un objet dynamique, mais ceux d'un document existant restent modifiables. Double-cliquez sur leur ligne pour retrouver le maillage, les contraintes ou les réglages. Ils suivent l'objet quand vous le déplacez. Un PSD ne les garde pas : Imagine vous prévient.
- Déformation de la marionnette, Déformation de perspective et les modules externes deviennent aussi des filtres dynamiques. Un PSD garde la perspective ; pour les autres, Imagine vous prévient. Si un module externe manque à l'ouverture, l'image enregistrée reste affichée et un message le nomme.
- Dans un PSD ou PSB, double-cliquez sur le filtre dynamique Camera Raw pour modifier la lumière,
  la couleur, les courbes, le détail ou les effets. Imagine reconnaît les processus 5 et 6.
  Un filtre contenant un réglage inconnu reste intact dans le fichier, sans édition partielle.
- Nuages, Nuages par différence et Fibres suivent les limites du contenu de l’objet dynamique.
  Le motif se déplace avec l’objet. Dans Fibres et Onde, « Randomiser » crée un nouveau motif.
  Une fois validé, ce motif est conservé dans le fichier Imagine et par Filtre › Dernier filtre.
- La liste des filtres dynamiques d'un calque se replie dans le panneau Calques
- Convertir en maquette (clic droit sur les lignes sélectionnées du panneau Calques) : une illustration posée sur une
  photographie (tissu, papier…) en prend les plis, la lumière et la trame ; on sélectionne l'image de fond, une carte de
  profondeur masquée facultative et l'illustration. L'illustration devient un objet dynamique avec le filtre dynamique
  « Paramètres de la maquette » (profondeur, éclairage ambiant, texture fine, tons clairs et ombres, normales de surface,
  segmentation et masquage des couleurs). Pendant qu'on fait glisser l'illustration, les plis et l'ombrage restent
  ancrés sur le fond. Ils s'actualisent aussi quand on déplace ou retouche le fond. La maquette reste modifiable
  dans le format `.imagine`. Pour un PSD ou un PSB, Imagine écrit une copie et signale que le calque de
  l'illustration devient un calque de pixels. Les plis et l'ombrage restent visibles, le fond reste séparé.
- Une déformation faite sur un objet dynamique tourné se rouvre avec sa grille, même après un enregistrement en PSD.
- Peindre sur un texte ou un objet dynamique propose **En savoir plus**, qui ouvre la documentation.

## Plans de travail, cadres et tranches

- La bordure **Ombre portée** suit chaque plan de travail lorsque vous faites pivoter la vue.
- Plan de travail (`V`) : tracer des plans de travail (ou les poser d'un clic, aux tailles prédéfinies) qui
  découpent leurs calques et peignent leur fond ; le canevas s'agrandit pour les contenir ; glisser un plan le déplace
  avec son contenu ; Calque › Nouveau › Plan de travail…, d'après un groupe ou d'après des calques
- Outil Image (`K`) : tracer un cadre (rectangle, ellipse, triangle, polygone, forme personnalisée, avec contour) ;
  tracé sur un calque, il en fait son image découpée par la forme ; glisser dans un cadre déplace son image ;
  Calque › Nouveau › Cadre d'après des calques… et Convertir en cadre (un texte donne un cadre à la forme de ses lettres)
- Tranches (`C`) : outils Tranche et Sélection de tranche (tracer, choisir, déplacer, redimensionner, ordre, promouvoir, diviser, aligner et répartir, Options de tranche), tranches d'après un calque, Affichage › Verrouiller les tranches et Effacer les tranches ; les tranches sont enregistrées dans les fichiers `.imagine`
- Un double-clic sur une tranche automatique ouvre ses options. Elle devient une tranche utilisateur si vous en changez une.
- **Lisser les indentations en étoile** arrondit les creux d’un cadre en étoile.
- Avec l’outil Image, saisissez le bord du cadre pour le déplacer et tirez une de ses huit poignées pour
  le redimensionner. **Maj** sur un coin garde les proportions et **Alt** fixe le centre. L’image reste en place.
- Faites glisser l’intérieur pour déplacer l’image. Double-cliquez pour passer de **Image** à **Les deux**
  et inversement. Les poignées de l’image restent accessibles même hors du cadre. Relâchez pour valider
  ou appuyez sur **Échap** pour annuler le geste.
- Dans Calques, cliquez sur la première vignette pour choisir la forme du cadre, sur la seconde pour
  choisir l’image ou sur le nom pour choisir les deux. Le masque de fusion éventuel a sa propre vignette.
- Dans Propriétés, choisissez **Cadre**, **Image** ou **Les deux** pour indiquer ce que déplacent les flèches
  (un pixel, dix avec **Maj**). Vous pouvez aussi remplir le cadre, l’adapter à l’image ou centrer l’image.
- Avec l’outil Plan de travail, cliquez sur un **+** pour ajouter un plan vide de même taille et de même
  fond de ce côté. **Alt + clic** duplique aussi les calques du plan. **Insér** ajoute un plan à droite.
- Tirez une poignée pour redimensionner le plan sans déplacer son contenu. **Maj** sur un coin garde les
  proportions, **Alt** garde le centre. Les flèches déplacent le plan, **Alt + flèche** modifie sa taille
  et **Maj** porte le pas à dix pixels. **Échap** annule le geste en cours.
- Faites glisser le nom du plan ou son contenu pour déplacer l’ensemble. Un clic dans une partie vide
  passe à l’outil Déplacement.
- Dans les options de l’outil Plan de travail, choisissez un fond blanc, noir, transparent ou personnalisé.
  Le réglage s’applique au prochain plan et à tous les plans sélectionnés, y compris par l’un de leurs calques.
  Une seule annulation rétablit les fonds précédents.
- Sélectionnez le plan lui-même dans Calques pour régler son format, sa position et son fond dans
  **Propriétés**. Les coordonnées X et Y déplacent ses calques avec lui. Même si plusieurs plans sont
  sélectionnés, ce panneau modifie uniquement le plan actif.
- En **Passe-transmission**, les calques de réglage agissent sur le fond du plan et sur les calques
  visibles dessous, dans les limites du plan. Choisissez **Normal** pour isoler ses calques.
- L’espace entre les plans reprend la couleur du plan de montage choisie dans les préférences.
  Les calques placés hors des plans restent visibles. Cette couleur ne fait pas partie de l’image exportée.
- Dans l’engrenage, décochez **Imbriquer les calques automatiquement** pour déplacer un calque avec les
  flèches sans changer de plan de travail.
- Des calques collés, ou un texte posé d'un clic, hors du plan de travail actif vont dans le plan plus haut qui les couvre, ou au
  premier niveau.
- Quand vous glissez un calque sur un plan de travail, il le rejoint automatiquement. Dans le panneau Calques,
  activez **Empêcher l’imbrication automatique dans les plans de travail** pour le garder dans son groupe ou
  son plan actuel. Sur un plan de travail, ce verrou empêche aussi de capturer les calques qu’il recouvre.
  Vous pouvez toujours déplacer les pixels et réorganiser les calques à la main dans le panneau.
- **Calque › Verrouiller les calques** montre les verrous du calque sélectionné le plus haut et les donne à toute
  la sélection.
- **Tout verrouiller** empêche d’ajouter ou de modifier les effets du calque. Copier, coller, effacer ou masquer son style
  reste possible.
- Calque › Nouvelle tranche d'après un calque crée une tranche par calque sélectionné.
- L'Ellipse de sélection, l'Ellipse et le Trait s'aimantent aussi aux tranches.

## Sélections

- **Tout verrouiller** garde aussi le masque du calque : ni le peindre, ni y coller, ni le supprimer. Ajouter un masque de
  fusion le donne à tous les calques choisis qui n'en ont pas ; si l'un d'eux est tout verrouillé, aucun n'en reçoit.
- Sélections : rectangle, ellipse, rangée, colonne, lasso, lasso polygonal, baguette magique ; ajouter,
  soustraire, intersection ; contour progressif ; tout sélectionner, désélectionner, resélectionner, intervertir ;
  Sélection › Modifier (cadre, lisser, dilater, contracter, contour progressif), étendre, généraliser ; le
  pinceau et la gomme respectent la sélection
- Sélection › Modifier › Contracter garde la pente d'un contour progressif. Une action `.atn` garde son choix « Appliquer l'effet aux limites de la zone de travail ».
- Lasso polygonal : un clic à 3 px du premier point le ferme. Ctrl + clic ferme le tracé avec le point cliqué. Avec un seul sommet, il annule et désélectionne.
- Un lasso qui repasse sur lui-même dans le même sens ne laisse pas de trou.
- Lasso et Lasso polygonal : Alt passe de la main levée aux segments droits, et inversement. Espace déplace le tracé en
  cours ; un clic droit ou Retour arrière retire le dernier point.
- Outils de sélection : glisser à l'intérieur de la sélection ou les flèches déplacent son contour ; la barre d'espace pendant le tracé déplace la forme ; Alt au relâchement du lasso passe aux segments droits
- Sélection › Transformer la sélection. Le contour animé suit les poignées, même en perspective ou en déformation. Les pixels restent visibles sans voile de couleur. Pour masquer le contour, décochez Affichage › Afficher › Contours de la sélection.
- Le Lasso magnétique (`L`) suit les bords de l'image. Augmentez la fréquence pour rapprocher les points
  d'ancrage ou cliquez pour en poser un. Alt + glisser trace à main levée, Alt + clic pose un segment droit.
  Activez la pression du stylet dans la barre d'options pour réduire la largeur de recherche en appuyant plus fort.
- Le Lasso magnétique suit aussi les bords pâles ; augmentez le **Contraste** s'il accroche le bruit.
- Avec Sélection rapide (`W`), peignez sur une zone pour étendre la sélection jusqu'aux contours. Cochez
  « Améliorer le contour » pour ajuster le bord aux détails de l'image et l'adoucir légèrement vers l'intérieur.
  En mode Nouvelle sélection, un clic dans la sélection la désélectionne et un glissement à l'intérieur déplace
  son contour. Un signe + ou − dans l'anneau de la forme indique si le trait ajoutera ou soustraira. Un clic sur la table de montage désélectionne aussi, sauf en mode Soustraire.
- Avec Sélection d'objet (`W`), survolez un objet pour le voir en surbrillance, puis cliquez pour le sélectionner.
  Vous pouvez aussi l'entourer au rectangle ou au lasso. Maintenez `N` pour voir tous les objets détectés ou activez
  « Afficher tous les objets ». La roue dentée permet de choisir l'actualisation automatique ou manuelle et de régler
  la couleur, le contour, l'opacité et l'affichage de l'incrustation. En mode manuel, cliquez sur Actualiser après une retouche.
- Sélection › Sujet et les boutons « Sélectionner le sujet » trouvent l'objet le plus saillant par la méthode de
  PhotoCraft (GrabCut et saillance). Pour Sujet et Sélection d'objet, le contour est affiné à la résolution de l'image.
  Calque › Masquer tous les objets utilise les objets trouvés comme masque de fusion.
- Supprimer l’arrière-plan (barre des tâches contextuelle et Propriétés) trouve le sujet du calque et cache le reste avec
  un masque de fusion. Le calcul se fait sur votre ordinateur, sans modèle externe.
- Le Pinceau de sélection (`L`) affiche la sélection pendant le tracé. La roue dentée donne le choix entre
  13 couleurs de superposition. En mode Ajouter, tracez une boucle puis relâchez pour sélectionner son intérieur.
  Alt inverse le mode pour un trait. Maj + clic trace une ligne droite depuis la fin du trait précédent.
- Le mode Masque (`Q`) permet de peindre la sélection. Double-cliquez sur son bouton pour l’activer et régler la couleur, l’opacité et les zones à colorer (masquées ou sélectionnées). La session conserve ces réglages. La ligne Masque du panneau Couches ouvre les mêmes options au double-clic.
  Pour récupérer la sélection, appuyez sur `Q` ou glissez la ligne Masque sur la corbeille du panneau Couches.
  Si vous avez effacé toute la sélection de départ, un avertissement le signale. Glissez la ligne sur
  « Créer une couche » pour garder une copie du masque dans une couche alpha.
- En mode Masque, choisir une couche alpha la montre seule. Le masque revient quand vous choisissez une autre couche.
- **Sélection › Etendre** avec un groupe actif sélectionne tout le canevas.
- Sélection › Plage de couleurs (couleurs échantillonnées en Lab, familles de teintes, tons, tons chair ; groupes de couleurs localisés)
  Les couleurs prélevées sont comparées en Lab selon le profil du document ou, à défaut, l’espace de travail.
  Le prélèvement et la sélection conservent la précision des images 16 et 32 bits.
  Cliquez sur l’image ou la vignette pour prélever une couleur. Maj ajoute un échantillon et Alt en
  soustrait un. Sur l’image, choisissez entre Niveaux de gris, Cache noir, Cache blanc et Masque pour
  prévisualiser le résultat. La pipette lit toujours l’image d’origine. Une sélection existante limite
  le résultat. Seul le bouton OK inscrit une étape dans l’historique.
  Le compteur indique les ajouts et les retraits. Modifier la tolérance recalcule le résultat dans
  l’ordre des clics. Effacer les échantillons revient à la couleur de premier plan. Maintenez Ctrl pour
  basculer temporairement la vignette entre Image et Sélection.
  Enregistrer conserve les réglages, les couleurs Lab et l’ordre des prélèvements dans un fichier JSON
  Imagine. Charger adapte les positions des groupes localisés aux dimensions de l’image ouverte.
  Le masque est recalculé sur cette image. Les fichiers de réglages Photoshop ne sont pas compatibles.
  Réglez la limite basse des tons clairs, la limite haute des tons foncés ou les deux limites des tons
  moyens. Les niveaux vont de 0 à 255 et partagent une tolérance distincte de 0 à 100 %.
  Couleurs non imprimables sélectionne les couleurs que le profil d’épreuve actif ne peut pas reproduire,
  même si l’avertissement est masqué.
- Sélection › Ciel : le ciel bleu, couvert ou de coucher de soleil, aussi vu entre les branches (méthode de PhotoCraft)
- Supprimer et remplir la sélection, au clic droit avec les outils de sélection : remplace la sélection d'après son entourage, garde son opacité et désélectionne
- Edition › Remplissage d'après le contenu… : l'espace de travail de Photoshop sur la sélection du calque actif, avec la Brosse d'échantillonnage (ajouter ou soustraire), le Lasso de la zone de remplissage (nouvelle, ajouter, soustraire, intersection, Dilater et Contracter), la Main et le Zoom ; zone d'échantillonnage Automatique, Rectangulaire ou Personnalisée, teintée dans la couleur et l'opacité choisies, Échantillonner tous les calques ; Adaptation des couleurs et de la rotation, Mise à l'échelle, Miroir ; panneau Aperçu calculé à part ; sortie vers le calque actif, un nouveau calque ou une copie du calque ; Appliquer, OK et son propre historique (calculs de PhotoCraft)
- Dans cet espace de travail, chaque tracé du Lasso conserve ses réglages de Lissage et de Contour progressif.
  Les pixels du bord reçoivent une fraction du remplissage et restent exclus de l’échantillonnage.
  La barre du panneau Aperçu indique la progression de la recherche des textures. Si vous modifiez
  les réglages pendant le calcul, Imagine interrompt la recherche et reprend avec les dernières valeurs.
- Sélection › Sélectionner et masquer… (`Ctrl+Alt+R`) : l'espace de travail de Photoshop sur la sélection ou le masque de fusion, avec Sélection rapide, Pinceau Améliorer le contour, Pinceau, Sélection d'objet, Lasso et Lasso polygonal, Sélectionner un sujet ; sept affichages (Pelure d'oignon, Tracés de sélection, Incrustation, Sur fond noir, Sur fond blanc, Noir et blanc, Sur les calques), Afficher le contour et Afficher l'original ; Rayon, Rayon dynamique, Lisser, Contour progressif, Contraste, Décaler le contour, Décontaminer les couleurs ; sortie vers la sélection, le masque de fusion, un nouveau calque ou un nouveau document, avec ou sans masque ; son propre historique et Mémoriser les paramètres (calculs de PhotoCraft)
  L’aperçu se calcule en arrière-plan pendant que vous ajustez le contour. **Aperçu haute qualité** affiche
  le résultat à pleine résolution. Les retouches et la sortie finale utilisent toujours la pleine résolution.
- Sélection › Zone de mise au point… détecte les parties nettes de l’image fusionnée.
  Les deux cases Auto estiment le bruit dans les zones peu texturées et la plage de netteté après
  correction du bruit. Décochez l’une d’elles pour affiner la valeur proposée. Une plage de zéro
  sélectionne toute l’image. Augmentez-la pour ne garder que les zones les plus nettes.
  Choisissez Pellicule (V), Fourmis en marche (M), Incrustation (O), Sur noir (A),
  Sur blanc (T), Noir et blanc (K) ou Sur les calques (Y). Avec Aperçu activé, utilisez + ou − pour
  peindre directement sur le masque. Alt inverse le pinceau et Ctrl+Z annule le dernier trait.
  Modifier la plage ou le bruit de l’image conserve les traits. Adoucir le contour s’applique après
  les retouches. Choisissez ensuite l’une des six sorties ou poursuivez dans Sélectionner et masquer.
- Sélection › Convertir en forme : le contour de la sélection devient un calque de forme rempli de la couleur de premier plan (règle de PhotoCraft)
- Dans la barre des tâches d'une sélection, le seau ouvre un menu de remplissages.

## Couches et opérations

- Couches de ton direct (Nouvelle couche de ton direct, Fusionner la couche de ton direct), Diviser et Fusionner les couches
- Fusionner les couches prend des documents en niveaux de gris aplatis, de même taille et de même profondeur.
- Sur une couche de ton direct ou une encre Multicouche, le noir pose l’encre pleine : Pinceau, Pot de peinture, Remplir, Contour
  et outils de forme en pixels
- Si vous peignez sur une ou plusieurs couches de couleur avec le composite visible, l’aperçu pendant le trait
  conserve les autres composantes et la transparence, comme le résultat après relâchement.
- **Sélection › Récupérer la sélection…** peut utiliser la luminosité de l’image composite ou une composante
  de couleur, même si aucun calque n’est sélectionné. Avec un arrière-plan seul, la commande attend une couche
  enregistrée ou le mode Masque.
  Si vous choisissez **Soustraire** ou **Intersection** sans sélection de départ, toute la couche devient la sélection.
- Un **Ctrl + clic** sur la vignette d’un calque de réglage ou de remplissage sélectionne toute l’image.
  Cliquez avec la même touche sur la vignette de son masque pour récupérer le masque seul.
  Sur une forme, le geste sélectionne les pixels du dessin et de son contour.
- **Échap** pendant un trait l'abandonne, sans étape d'historique. Le Pinceau et la Gomme sans accumulation et le Crayon, à la souris,
  et la Forme d'historique artistique gardent le leur.
- Un jeu d'outils prédéfinis qui contient un outil inconnu d'Imagine se charge sans cet outil, et un message le nomme.
- **Pinceau mélangeur** : une sélection à bord flou dose le trait entier, et un flux faible reste précis en 8 bits.
- **Pinceau mélangeur** : sa charge s'épuise avec le chemin parcouru, même en revenant sur place.
- Dans un document Lab ou CMJN, **Remplir** écrit exactement les valeurs Lab ou CMJN choisies pour la couleur de premier plan ou
  d'arrière-plan. Ces valeurs reviennent à la session suivante.
- Dans le nom d'un calque, Tab passe au calque suivant et Maj+Tab au précédent.
- Dans le menu du panneau **Propriétés**, vous pouvez rétablir les réglages de départ d’un **Filtre photo**
  ou les valeurs par défaut d’**Isohélie**. Les deux réglages partagent l’option **Sélection automatique du paramètre**.
- Panneau Couches : les couches du mode de couleur et les couches alpha (`Ctrl+2` à `Ctrl+9`), une couche seule ou en surimpression colorée, peinture dans une couche, Mémoriser et Récupérer la sélection, Options de couche, Nouvelle couche… (Alt + clic sur « Créer une couche »), glisser une couche alpha pour changer l'ordre ou sur un bouton du bas
- Une nouvelle couche alpha prend le numéro qui suit le plus haut.
- Premier plan et Arrière-plan font sortir le calque de son groupe, un niveau à la fois.
- Les couches alpha, les tons directs et le mode Masque suivent tout ce qui change l'image entière : taille de l'image et de la zone
  de travail, recadrage, redressement, recadrage en perspective, rotation et symétrie. Un recadrage garde ce qui sort du cadre :
  **Image › Tout faire apparaître** le ramène
- Panneau Couches › **Dupliquer la couche…** : le nom, le document de destination (celui-ci, un document ouvert de même taille
  ou un nouveau en niveaux de gris) et Inverser. Elle sert aussi pour une couche de couleur, le gris et le masque temporaire, et
  chaque copie s’enregistre dans les actions.
- Appuyez sur Ctrl+Alt+2 pour récupérer la luminosité de l’image comme sélection ou sur Ctrl+\ pour
  cibler le masque de fusion du calque actif. Dans **Édition › Raccourcis clavier**, vous pouvez
  attribuer une touche à la récupération de chaque couche, ainsi qu’aux commandes des menus de panneau
  (catégorie **Menus des panneaux**). Si aucun pixel n’est sélectionné à plus
  de 50 %, Imagine vous prévient que les contours de la sélection seront invisibles.
- Cochez **Utiliser les anciens raccourcis des couches** et validez avec **OK**. Le panneau Couches
  affiche immédiatement la nouvelle numérotation. Ajoutez Alt pour récupérer la sélection correspondante.
  Vos raccourcis personnels restent prioritaires. Voir les [raccourcis des couches](shortcuts.fr.md#couches).
- **Image › Appliquer une image** combine une source avec le calque actif, son masque de fusion
  ou la couche alpha ciblée. Dans **Image › Opérations**, choisissez deux couches et un mode de
  fusion. Enregistrez le résultat dans une nouvelle couche, un nouveau document Multicouche ou
  une sélection. La couche et le document gardent la profondeur de l’image active. La sélection
  utilise 8 bits.
- Dans **Opérations**, le canevas affiche en niveaux de gris le résultat de la fusion sur toute
  l’image. Appuyez sur **Alt+P** pour comparer avec l’original. Validez avec **OK** pour retrouver
  les réglages à la prochaine ouverture sur ce document. Le mode de fusion est commun aux documents.
  À chaque ouverture, **Aperçu** est coché et **Masque…** est décoché.
- Dans les deux commandes, cochez **Masque…** pour doser l’effet avec une couche ou une sélection.
  Choisissez un document ouvert de mêmes dimensions et de même profondeur. Le blanc applique
  tout l’effet, le noir préserve la cible ou la source 2. Cochez **Inverser** pour échanger ces rôles.
- **Appliquer une image** retrouve le calque et la couche choisis pour chaque document source,
  séparément pour l’image et le masque. Si la source a été fermée, la commande reprend le document
  actif pour l’image et le premier document compatible pour le masque. **Annuler** conserve les
  réglages du dernier **OK**. Lorsque **Conserver la transparence** est grisé, votre choix reste
  disponible pour le prochain calque qui accepte cette option.
- Un document a 56 couches au plus, mode Masque compris.
- Coller dans un masque, une couche alpha, un ton direct ou le mode Masque ciblé y pose la luminosité des pixels,
  qui restent sélectionnés. Sur un calque de réglage ou de remplissage, le collage fait un nouveau calque, sauf si le masque est
  affiché seul ou choisi dans le panneau Couches.
- Avec une couche de couleur ciblée (Rouge, Vert, Bleu, Cyan…), **Copier** la prend seule, en niveaux de gris, et
  **Coller** pose la luminosité des pixels dans cette couche du calque actif, sans nouveau calque. **Couper** et
  **Effacer** y mettent la couleur d'arrière-plan. Les autres couches et la transparence ne changent pas. Avec
  plusieurs couches ciblées, chacune garde la sienne ; il en faut autant au collage qu'à la copie.
- **Calculs** propose aussi les calques sans pixels, par leur masque ou leur transparence.

## Peinture

- Sélecteur de formes : les sept dernières formes employées sont en tête, avec leur taille et leur outil. L'engrenage masque cette rangée ou la recherche.
- Le Pot de peinture remplit au relâchement ; Échap avant de relâcher l'annule.
- Pipette : un clic droit sur l'image règle la taille de l'échantillon ou copie la couleur (HTML, hexadécimal), aussi quand le sélecteur de couleur est ouvert.
- Dans un document Lab de 8 ou 16 bits, le sélecteur de couleur garde les valeurs Lab prélevées telles quelles.
- Barre d'options : la flèche d'un pourcentage ouvre un curseur ; Échap rend la valeur d'avant.
- Tablettes graphiques : la pression, l’inclinaison, la rotation et la molette du stylet règlent le pinceau. Le bout gomme
  choisit la Gomme, et la pointe rend l’outil d’avant. Dans **Préférences › Outils**, désactivez la pression ou réglez sa
  courbe (Linéaire, Douce, Dure ou vos propres points).
- Un tracé enregistré choisi dans le panneau Tracés le reste quand un calque de forme devient actif. **Fusionner les
  composants de forme** demande des tracés fermés : fermez ou supprimez d’abord les sous-tracés ouverts.
- Pinceau et gomme (taille, dureté, opacité, flux), pression du stylet sur la taille et l'opacité, pipette, main, zoom
- Crayon à bord net avec effacement automatique. La pression d’opacité active temporairement le Transfert
  et ses variations d’opacité. Avec le Pinceau et le Crayon, les boutons de pression cochent Dynamique de forme et Transfert
  dans Paramètres de forme et verrouillent leur Contrôle. La gomme propose les modes Pinceau, Crayon et Pavé.
  Pour les pointes rondes mesurées en RVB, le Crayon et la gomme en mode Crayon suivent le même contour
  pixel par pixel. En 8 bits, la dureté modifie aussi quelques pixels du bord.
- Aérographe (accumulation pointeur immobile)
- Symétrie de peinture (verticale, horizontale, double axe, diagonale, ondulation, cercle, spirale, lignes parallèles, radiale, mandala), ou d'après un tracé quelconque (Créer un tracé de symétrie, dans le panneau Tracés ou le menu du clic droit de la Plume : le trait se reflète par rapport à la partie la plus proche du tracé, courbes comprises, et suit ses retouches), d'un calque de forme ou d'un masque vectoriel. Le menu du papillon propose aussi Dernière symétrie utilisée et Tracé sélectionné.
  Un type choisi dans ce menu crée son tracé dans le panneau Tracés et ouvre la boîte de transformation ; Transformer la
  symétrie la rouvre. La symétrie suit l'historique et s'enregistre dans les fichiers Imagine et PSD, sauf celle
  prise d'un calque. Masquer la symétrie cache l'axe ; les traits restent reflétés
  Chaque copie suit les points reflétés du trait.
- Lissage du trait (pourcentage, Mode Corde tendue, Rattrapage du trait, Rattrapage à la fin du trait, Ajuster pour le zoom) : le pinceau
  suit le pointeur avec un léger retard ; mettez-le à 0 % pour un tracé immédiat. Préférences › Curseurs peut montrer la corde
  entre les deux
- Le contour de la pointe est le pointeur lui-même : il suit la souris sans retard ; quatre bras entourent les très petites pointes
- Préférences › Curseurs : choisissez le curseur des outils de peinture (Standard, Précis, Pointe normale, Pointe pleine
  taille), l’épaisseur du contour, la croix au centre de la pointe, et ce qui reste visible pendant le trait. Réglez à part
  le curseur des autres outils et la couleur de l’aperçu de la forme. **Verr. maj** échange le curseur précis et la pointe.
  Les autres outils montrent leur propre pointeur, ou une croix ouverte en Précis.
- Aperçu du pinceau : le résultat du prochain clic se voit sous la pointe avant de cliquer (Pinceau, Crayon, Gomme, tampons,
  Correcteurs, Pinceau mélangeur, Gomme d'arrière-plan, Pinceau de réglage, Densité, Goutte d'eau, Netteté, Formes d'historique…), sur un calque, un
  masque, un masque filtrant ou une couche alpha. Avec Maj, toute la ligne se montre. L'outil Suppression n'a pas d'aperçu. Une grande
  pointe attend que le pointeur s'arrête. Préférences › Curseurs permet de le couper.
- Le curseur de taille des formes réserve la moitié de sa course aux tailles jusqu’à 100 px et atteint 5 000 px.
  Le Correcteur utilise par défaut la pression de la plume pour la taille et accepte un arrondi de 0 à 100 %.
- Ouvrez le sélecteur de formes dans la barre d’options ou par clic droit dans l’image. Recherchez une forme ou un dossier.
  Un clic essaie la forme. Un double-clic ou Entrée la valide. Échap rétablit la forme et les réglages de départ.
  Une saisie incorrecte conserve la dernière valeur valide. Un dépassement ramène la valeur à la limite du champ.
  Tirez un bord ou le coin du sélecteur pour l’agrandir ; sa taille est retenue.
- Dans ce sélecteur, le disque règle l'angle (glissez la flèche) et l'arrondi (glissez un des deux points). Au clavier : flèches 1°,
  Maj 15°, Alt pour l'arrondi. Une pointe échantillonnée propose **Rétablir la taille d'origine**. Un clic droit hors du sélecteur le ferme.
- Avec les outils de peinture, y compris le Crayon, le Pinceau mélangeur et le Tampon de motif, faites un clic droit
  autour de l’image pour changer la couleur de la zone de travail.
- Le contour du pointeur passe du blanc au noir selon les tons sous la pointe, y compris quand une seule
  couche est affichée. Il garde sa couleur pendant le trait.
- **Édition › Définir une forme prédéfinie** crée une pointe à partir de la sélection. Le pointeur suit
  les contours de la pointe à 50 % de couverture, y compris les trous, et tient compte de l’angle, de
  l’arrondi et des retournements. Si aucun contour ne se dégage, il garde l’anneau habituel.
- Dans le panneau **Formes**, double-cliquez sur le nom d’une forme, d’un groupe ou d’un sous-dossier
  pour le modifier. Validez avec Entrée ou annulez avec Échap. Les outils qui utilisent une forme
  renommée la conservent sous son nouveau nom.
- **Créer une forme** enregistre l’outil actif, avec ou sans sa taille, ses réglages et sa couleur. Le nom proposé reprend celui
  de la pointe et sa taille. Choisissez des formes puis
  **Créer un groupe** pour les ranger. Supprimer ne s’annule pas ; pour un groupe, une confirmation est demandée.
- Dans le panneau Formes ou le sélecteur de la barre d’options, importez des formes Photoshop (`.abr`, versions 1, 2 et 6 à 10)
  ou exportez les formes sélectionnées (version 6.2). Le bouton Charger du Gestionnaire des paramètres prédéfinis accepte
  aussi ces fichiers. Les dossiers, les pointes et les dynamiques prises en charge restent disponibles après redémarrage.
  Texture, Forme double et Pose du pinceau sont importées et exportées. Les pointes gardent leurs 16 bits et sont limitées
  à 2 500 pixels de côté. Un avertissement signale un motif ou une pointe absents du fichier.
  Les courbes de réponse ne sont pas gardées dans ce format.
- Le panneau Formes propose aussi les groupes Formes sèches, Formes humides et Formes à effets spéciaux.
- Dans le panneau Formes, **Rechercher une forme** filtre la liste ; un clic droit sur une ligne la renomme ou la supprime.
  Supprimer plusieurs formes demande une confirmation.
- Edition › Paramètres prédéfinis › Gestionnaire des paramètres prédéfinis renomme et supprime formes, formes personnalisées et motifs ; Migrer les paramètres prédéfinis ajoute les groupes de dégradés, de styles et de formes et les outils prédéfinis d'un autre fichier de réglages d'Imagine
  Il gère aussi les contours et importe les fichiers `.shc` de Photoshop. Un contour qui associe des angles et des points
  lissés garde les deux, aussi dans les PSD.
- Panneau Paramètres de forme (F5) : angle, arrondi et retournements de la pointe, Dynamique de forme, Diffusion, Texture, Forme double, Dynamique de la couleur, Transfert et Pose du pinceau, avec un aperçu du trait.
  Le cadenas d'une section garde ses réglages quand vous changez de forme. Protéger la texture garde le même motif d'une forme à l'autre.
  Le bouton de courbe à côté de **Contrôle** règle la réponse à la pression, à l'inclinaison ou au fondu.
  Un bouton met à jour la forme choisie ; sa flèche permet d'inclure les options de l'outil (mode, opacité, flux et pression)
- Modes de peinture comme dans Photoshop : tous les modes de fusion pour le pinceau, le pot de peinture, le
  dégradé et Remplir, avec « Derrière » et « Effacer »
- Avec le **Pot de peinture**, cochez **Pixels contigus** pour remplir la zone reliée au point cliqué.
  Décochez cette option pour chercher les couleurs proches dans toute l’image. **Tous les calques**
  échantillonne l’image fusionnée. La sélection limite la peinture. Imagine lit les pixels par tuiles
  sans garder une copie complète de l’image en mémoire.
- Avec la palette Exacte et de la transparence, le calque « Index » ne se masque pas, ne se renomme pas et ne se déplace pas. Il redevient
  un calque ordinaire hors des Couleurs indexées.
- En Couleurs indexées et en Bitmap, un texte de point horizontal validé est peint dans l'image, à bords nets, et ses lettres restent sélectionnées.
  Une sélection existante limite la peinture aux pixels sélectionnés à 50 % ou plus. Si l’image comporte plusieurs calques
  de pixels ou si son unique calque de pixels est masqué ou verrouillé, la barre d’état signale que seules les lettres ont été sélectionnées.
  Une action conserve le texte et sa mise en forme. Rejouée sur une image RVB, elle crée un calque de texte modifiable.
- En couleurs indexées, le Pot de peinture propose **Seuil** et **Fondu**. En mode Seuil, une couleur
  de premier plan remplit la région dès 50 % d’opacité. En dessous, le clic reste dans l’historique
  sans modifier les pixels. Pour effacer des pixels, convertissez d’abord l’image en RVB.
- Remplissage de contour (`G`, avec le Dégradé et le Pot de peinture). Dessinez à main levée, cliquez avec
  `Alt` pour tracer des segments ou faites glisser un rectangle ou une ellipse. Relâchez `Alt` ou appuyez
  sur `Entrée` pour fermer le contour. `Échap` annule le dessin. Remplissez la forme, tracez son contour ou
  combinez les deux pour un trait de la couleur d’arrière-plan. La moyenne peut se prendre sur le calque
  actif ou tous les calques visibles. La sélection limite la peinture et reste en place. Même avec
  « Nouveau calque », une seule annulation suffit.
- Le Pinceau mélangeur suit les pointes, la Dynamique de forme, la Diffusion, la Texture à chaque pointe, le Transfert et la
  Pose de Paramètres de forme. Transfert ajoute les variations de l’humidité et du mélange.
  Avec le lissage, la fin du trait se voit pendant le geste.
  Au-delà de 1 024 px, le trait apparaît au relâchement.
- Avec **Projection du pinceau**, une pointe ronde s'allonge dans le sens où penche le stylet, et l'anneau du pointeur aussi.
- Le Pinceau mélangeur (`B`) ramasse et mêle les couleurs du calque. Avec `Alt` + clic, prélevez l'image sous
  la forme (jusqu'à 1 024 px). Sa vignette montre la charge du prochain trait. Dans son menu, cochez « Charger uniquement les
  couleurs unies » pour prélever la seule couleur sous le pointeur. Le même menu permet de nettoyer la forme
  ou de la charger avec la couleur de premier plan.
  Si la symétrie est active, une alerte apparaît dès le début du premier trait. Vous pouvez terminer
  le trait, qui reste sans symétrie, puis cocher **Ne plus afficher** pour les prochaines sessions.
- La Forme d'historique artistique (`Y`) peint l'état d'historique source par traits qui suivent ses contours, selon dix
  styles. La Zone règle combien de traits l'appui sème autour du pointeur ; la pression du stylet, quand elle règle la
  taille, règle aussi leur longueur.
  Les deux styles bouclés longs espacent davantage les touches. **Obscurcir** et **Éclaircir**
  comparent la source et le calque composante par composante en RVB, niveaux de gris et CMJN 8 bits.
  En RVB 8 bits, la pression du stylet peut régler la taille et, avec une dureté de 100 %, l'opacité.
  En Lab et CMJN 8 bits, sélectionnez plusieurs couches de couleur pour utiliser les modes Teinte, Saturation,
  Couleur ou Luminosité. Si vous passez à une seule couche, le mode Normal s'applique jusqu'à ce que vous
  sélectionniez à nouveau plusieurs couches de couleur.
  En 16 bits, le trait est refusé sans modifier le document. Vérifiez le calque et la source d’historique,
  puis utilisez une copie en 8 bits pour peindre.
- **Baguette magique** : sur un calque, elle prend tous les pixels visibles de la couleur, même à demi transparents.
- **Baguette magique**, calque Lab ou CMJN 8 bits : la **Tolérance** se mesure sur les couches du document ; 0 et 1 ne prennent que
  la même couleur. En RVB, elle laisse de côté les couleurs d'une autre teinte.
- **Échap** pendant un trait de Pinceau ou de Crayon à la souris l'arrête là et le garde.
- Après **Annuler**, Maj + clic avec le Crayon, la Gomme ou le Tampon de duplication pose une seule touche.
- Forme d'historique artistique : les chiffres règlent l'opacité.
- **Biseautage** › Contour : l'Étendue choisit la part du biseau que la courbe couvre.
- Les commandes Image longues se calculent en arrière-plan, avec une boîte de progression ; Annuler ou Échap laisse le document intact.
- Un calque Flou de l'objectif suit sa carte de profondeur pendant que vous la peignez.
- La colonne Calques, Couches et Tracés descend à 208 pixels. Son en-tête passe sur plusieurs lignes quand la place manque.
- `Alt` + glisser avec l'outil Déplacement copie aussi les calques liés ; les copies ne sont liées qu'entre elles.
- Dans la barre d'options, la molette ne change un nombre qu'après un clic dans son champ.
- Pendant un recadrage, un clic dans le panneau Calques valide d'abord le cadre.
- `Suppr` ou `Retour arrière` avec une sélection sur l'arrière-plan ouvre Remplir sur **Contenu pris en compte** ; Edition › Effacer remplit tout de suite.
- Edition › Remplir › Motif › Script dispose le motif selon un script, avec ses réglages et un aperçu.
- Préférences › Journal de l'historique écrit une ligne par état dans un fichier texte, dans les métadonnées du document, ou dans les deux.
- Un motif défini depuis l’image est limité à 8 000 pixels de côté.
- Motifs : panneau Motifs, Edition › Utiliser comme motif, Remplir et Pot de peinture avec un motif, outil
  Tampon de motif (`S`), source « Motif » du Correcteur, calque de remplissage Motif.
  Si la barre d'options manque de place, utilisez les flèches pour voir les autres réglages du Tampon de motif,
  des pinceaux et des outils de retouche.
- Utilisez Fichier › Ouvrir ou déposez une bibliothèque Photoshop dans Imagine pour afficher
  ses formes (`.abr`), dégradés (`.grd`), styles (`.asl`), motifs (`.pat`) ou nuances (`.acb`, `.aco`, `.act`, `.ase`)
  dans le panneau correspondant. La première forme importée est sélectionnée. Les nouvelles nuances
  s'ajoutent à celles du nuancier. Les livres Adobe (`.acb`) conservent leurs couleurs
  RVB, CMJN ou Lab. Exportez en `.ase` pour garder les tons directs.
- Si un groupe de formes ou de dégradés existe déjà, choisissez **Importer dans un nouveau groupe**
  pour conserver les deux versions. Le nouveau nom reçoit un numéro, par exemple « Encres 2 » pour des formes et « Encres (2) » pour des dégradés.
  **Remplacer** supprime les anciens éléments du groupe après lecture du fichier. Cette suppression
  est irréversible. Les formes intégrées sont conservées.
- Les panneaux Motifs et Dégradés s'ouvrent en grille. Utilisez les boutons du bas pour passer de la grille
  à la liste avec les noms. Le curseur règle la taille des vignettes de 20 à 96 pixels. Le changement de vue
  conserve la sélection et les dossiers ouverts.
- Le panneau Motifs importe les fichiers `.pat` et exporte les motifs sélectionnés. Ouvrez ou déposez un fichier
  dans Imagine pour ajouter ses motifs. Le gestionnaire des paramètres prédéfinis peut aussi les charger.
  F2 renomme le motif dans le panneau. Suppr demande confirmation. La bibliothèque est conservée au redémarrage.
- Un clic droit sous les motifs n'ouvre pas de menu.
- Dans le panneau Dégradés, double-cliquez sur un nom ou appuyez sur F2 pour renommer un dégradé,
  un groupe ou un sous-groupe. Suppr demande confirmation. Le menu du panneau permet d’importer des fichiers
  `.grd` et d’exporter un dégradé ou un groupe entier avec ses dossiers.
- Glissez un dégradé sur l’image pour l’appliquer au calque sous le pointeur. Sur un calque de pixels, Imagine
  ajoute un calque Dégradé écrêté. Sur une forme ou un remplissage Dégradé, il remplace le fond. Sur du texte,
  il ajoute une Incrustation en dégradé. Avec un calque de pixels en mode **Normal** et un **Fond** à 0 %,
  déposez le dégradé sur un effet visible pour cibler ce calque. Dans une zone transparente, le dépôt
  atteint le calque visible en dessous.
- Glissez de même un motif du panneau Motifs : calque Motif écrêté sur des pixels, fond d’une forme, Incrustation de motif sur du texte.
  Dans l’éditeur de dégradé, Nouveau ajoute le dégradé à la bibliothèque.
- Sélecteur de couleurs de Photoshop (carré et bande pour T, S, L, L, a, b, R, V, B ; champs TSL, Lab, RVB, CMJN et hexadécimal ; Couleurs Web uniquement ; alertes de couleur non imprimable ou non Web)
  Dans un document 32 bits, les champs R, V et B acceptent des valeurs en virgule flottante, négatives ou
  au-delà du blanc.
- Dans le sélecteur, ouvrez **Bibliothèques de couleurs** pour trouver la nuance la plus proche
  de la couleur actuelle. Choisissez un groupe du Nuancier dans **Livre** ou gardez **Toutes les nuances**.
  Saisissez une partie du nom ou du numéro d’encre pour filtrer la liste. Plus la valeur ΔE76 est faible,
  plus la nuance est proche. Validez avec **OK** pour la reprendre dans le sélecteur.
- Alt + glisser du bouton droit règle la taille et la dureté de la forme ; Maj + Alt + clic droit ouvre un sélecteur de
  couleurs sur l'image ; Maj tenue montre le segment que tracera le clic
- Chaque outil retient sa forme prédéfinie ; `,` et `.` passent à la précédente ou à la suivante, ← et → tournent la pointe
- Pinceau mélangeur : combinaisons toutes prêtes (Sec, Humide, Mouillé…). Dans Raccourcis clavier › Outils, attribuez des
  touches pour charger ou nettoyer le pinceau et changer ses options

- Dans **Préférences › Général**, activez **Créer un calque en peignant sur du texte ou un objet dynamique**
  pour peindre au Pinceau sur un calque de pixels juste au-dessus. Le texte ou l’objet reste modifiable.
  Annuler le premier trait retire aussi ce nouveau calque. L’option est désactivée par défaut.
- Dans les Paramètres de forme, les sections sans effet sur l'outil actif sont grisées.

## Retouche

- Pour utiliser **Densité −**, **Densité +** ou la **Forme d’historique**, sélectionnez un seul calque.
  En tons moyens avec **Protéger les tons**, les deux outils de densité tiennent compte de l’exposition
  sur une couche RVB isolée, une couche alpha et en mode Masque en 8 bits, ainsi qu’en gris 16 bits.
  En RVB 32 bits, **Densité −** suit la gamme et l’exposition ; **Protéger les tons** n’y change rien.
- Avec **Densité +**, activez l’aérographe et maintenez le pointeur en place pour assombrir la zone
  progressivement, jusqu’au résultat d’un passage à 100 % d’exposition.

- Outils de retouche (règles de PhotoCraft, mesurées sur Photoshop) : Goutte d'eau, Netteté (Protéger les
  détails), Doigt (peinture au doigt), Densité − et + (plage, exposition, Protéger les tons), Eponge
  (désaturer ou saturer, Vibrance), Remplacement de couleur et Gomme d'arrière-plan (échantillonnage, limites, tolérance) ; Alt
  échange Densité − et +, Goutte d'eau et Netteté
- Goutte d’eau, Netteté et Doigt partagent l’**Intensité** (1 à 100 %). Chaque outil conserve sa forme.
  Les tampons de retouche suivent **Dynamique de forme** et **Diffusion**. Avec **Protéger les détails**,
  des tampons de même centre ne renforcent que la couverture supplémentaire. Hors RVB 8 bits, Netteté
  et Doigt utilisent le mode Normal sans modifier le mode choisi dans la barre d’options.
- Avec la Goutte d'eau, tapez un chiffre pour régler l'**Intensité** (3 : 30 %, 45 : 45 %, 0 : 100 %). `Maj` + `+` ou `−` passe au
  mode suivant ou précédent ; `Maj` + `Alt` + lettre en choisit un (N Normal, K Obscurcir, G Éclaircir, U Teinte, T Saturation,
  C Couleur, Y Luminosité). La lettre d'un autre mode, comme M pour Produit, règle le calque actif.
- `Maj` + `+` ou `−` et `Maj` + `Alt` + lettre règlent le mode de l'outil : Pinceau, Crayon, Forme d'historique, Tampons,
  Correcteur, Pot de peinture et Dégradé. Q choisit Derrière et R Effacer. Avec un outil sans mode, comme Déplacement, ces
  touches règlent le mode des calques choisis.
- Avec l’outil Retirer, peignez sur un objet ou entourez-le pour le remplacer par son entourage.
  Réglez la taille entre 1 et 5 000 px au clavier ou avec le curseur accessible par la flèche.
  Le bouton de pression de la plume pilote la taille indépendamment des autres outils.
- Avec Retirer et « Créer un nouveau calque », chaque trait suivant se remplit d'après l'image visible.
- Tant que des traits de l'outil Retirer attendent, les menus et les lettres d'outil sont retenus : Entrée applique, Échap annule,
  `Ctrl+Z` reprend le dernier trait.
- Densité − et Densité + s'accumulent à chaque passage d'un même trait, jusqu'à l'effet d'un passage à 100 %. Avec Densité +, les
  chiffres règlent l'exposition.
- Une pointe ronde de 1 px peint des pixels entiers. Échap garde un trait commencé à la souris avec le Tampon ou le Flou.
- Correcteur localisé : le trait est rempli d'après son entourage (contenu pris en compte, création de texture
  ou correspondance de l'approximation) et fondu dans l'image.
  En mode Contenu pris en compte, un clic sur une texture opaque régulière prolonge le motif quand il se répète
  exactement autour de la zone à corriger.
- **Correcteur**. Alt + clic pose la source, commune avec le Tampon de duplication. La texture
  copiée prend la couleur et l’éclairage du voisinage pendant le trait. Au relâchement,
  Imagine recalcule le raccord sur tout le trait à pleine résolution. **Remplacer** garde
  les couleurs de la source. Vous pouvez aussi régler **Aligné** et **Échantillon**.
- Pièce : sélection au lasso, puis glisser la sélection pour la réparer avec un autre endroit (Source) ou
  la dupliquer là (Destination), fondue dans l’image. En mode Normal, l’aperçu conserve la texture
  à pleine résolution pendant le glisser. Pour les grandes sélections, le raccord de lumière est
  d’abord approximatif. Relâchez pour appliquer le calcul complet.
- Œil rouge : un clic sur une pupille rouge, ou un rectangle tracé autour de l'œil (taille de la pupille, quantité d'obscurcissement)
- Tampon de duplication (Alt + clic pose la source ; Aligné ; échantillon : calque actif, calque actif et
  inférieurs, tous les calques) et panneau Source de duplication : cinq sources, même dans un autre document,
  décalage, échelle, angle, symétries et incrustation de la source.
  Décochez **Masquer automatiquement** pour voir l’incrustation s’actualiser pendant le trait.
  Le Tampon continue de prélever les pixels d’origine jusqu’au relâchement.
- Forme d'historique, Forme d'historique artistique et « Effacer de l'historique » de la gomme, depuis la source choisie
  dans la colonne de gauche du panneau Historique (un état ou un instantané ; par défaut le document tel qu'il a été
  ouvert) ; Edition › Remplir › Historique (Ctrl+Alt+Retour arrière) remplit depuis la même source
- La Forme d’historique restaure aussi le masque de fusion, la couche alpha ciblée et le mode Masque.
- Une étape d’action qui remplit en mode Derrière ou Effacer est refusée si le calque verrouille sa transparence ou si l’étape la conserve.
  Pour une couche alpha, elle lit la même position dans la liste de l’état source, même après un changement de nom.
  Le masque temporaire possède sa propre source.
- Dans Édition › Remplir, cliquez sur l’image pour choisir la couleur de premier plan. Le panneau Informations
  rappelle ce geste. Le verrou des pixels transparents impose leur conservation. Les modes Derrière et Effacer
  désactivent la case sans perdre le réglage choisi en mode Normal.
  La commande est grisée quand plusieurs calques sont choisis, sauf sur un masque ou une couche.
- La Gomme magique règle la tolérance et l’opacité, peut se limiter aux pixels contigus ou échantillonner
  tous les calques. L’arrière-plan devient « Calque 0 ».
- Avec Pièce et Déplacement basé sur le contenu, Maj limite le glisser à un axe ; les flèches déplacent la sélection de
  Déplacement basé sur le contenu.
- Sur un texte ou un objet dynamique, Pièce et Déplacement basé sur le contenu demandent d'abord de pixelliser le calque.
- Sur un texte, une forme, un remplissage ou un objet dynamique, les outils qui peignent, le Pot de peinture, la Gomme magique et
  Yeux rouges demandent aussi de pixelliser. L'appui qui ouvre la question ne peint rien : le suivant commence le trait.
- Échap arrête un trait de Remplacement de couleur et le garde.
- La Gomme magique, la Gomme d’arrière-plan et le Remplacement de couleur laissent les masques et les couches
  alpha intacts. En RVB 8 bits, le curseur interdit signale ces cibles sur les calques de pixels, de réglage
  et de remplissage. Pour remplacer une couleur, sélectionnez toutes les composantes de l’image.
- Contenu pris en compte (correspondance de pièces à plusieurs échelles, sur le modèle de PhotoCraft) :
  Edition › Remplir › Contenu pris en compte, Correcteur localisé (son type par défaut) et outil Pièce
- Déplacement basé sur le contenu. Les pixels sélectionnés suivent le pointeur. Échap annule le geste,
  y compris avec l’outil Pièce. Au dépôt, Déplacer remplit la zone d’origine avec les pixels voisins.
  Étendre laisse l’original en place.
  Avec Transformer en cas de dépôt, redimensionnez ou faites pivoter la zone dans son cadre. La modification
  du cadre interrompt le calcul de l’aperçu précédent. Annuler et Rétablir reprennent les changements du cadre. Entrée ou ✓ valide, Échap annule le déplacement.
  Pour les grandes sélections, un premier aperçu plus doux s’affiche pendant le calcul du rendu complet.
  Dans une fenêtre étroite, les flèches font défiler les réglages. Annuler et Valider restent visibles à droite.
- Supprimer : traits en attente, ajouter et soustraire, incrustation réglable, résultat sur un nouveau calque

## Édition, recadrage et transformation

- Pendant une transformation, **Annuler** et **Rétablir** reprennent les pas de la boîte ; **Échap** l'abandonne. Un clic sur la table de
  montage ou sur les pixels d'un autre calque la valide.
- Couper, copier, coller (presse-papiers du système), coller en place, coller dedans et dehors, effacer ; remplir, pot de peinture, dégradé
- Dans le document d’origine, **Coller** centre les pixels peints sur la sélection active, même si
  le rectangle copié comporte une marge transparente. Sans sélection, la copie va au milieu de la zone de
  travail si celle-ci est entièrement à l’écran ; sinon elle garde sa position si elle est encore visible
  et tient dans le document. Utilisez **Coller en place** pour retrouver
  sa position d’origine même après avoir fait défiler la vue.
  Entre deux documents de même résolution mais de tailles différentes, **Coller en place** conserve
  la taille des pixels copiés et la position relative de leur centre dans l’image.
- Sans sélection, **Copier** prend les calques sélectionnés entiers : **Coller** les recrée avec leur nom, leur opacité, leur mode,
  leur masque et leurs styles, un texte restant modifiable. L’arrière-plan devient un calque ordinaire. **Coller dedans** et
  **Coller dehors** demandent des pixels, donc une copie faite avec une sélection. **Couper** demande toujours une sélection.
- Dans un autre document, Imagine garde la marge transparente sur chaque axe où elle tient.
  Si les pixels peints dépassent eux-mêmes la largeur ou la hauteur disponible, le collage s’aligne
  sur le bord gauche ou supérieur.
- Edition › Contour (intérieur, centre ou extérieur, mode et opacité)
- Édition › Atténuer modifie l’opacité et le mode de fusion du dernier filtre, réglage, remplissage ou trait.
  La commande agit aussi sur les masques de fusion, les couches alpha et en mode Masque, en 8, 16 et 32 bits.
  Si vous la répétez, la nouvelle atténuation remplace la précédente dans l’historique.
  Après un changement d’opacité, Alt + Annuler rétablit les valeurs d’ouverture de la boîte.
  Si seul le mode a changé, ce raccourci rétablit le mode Normal à 100 %.
- Avec **Recadrage** (`C`), tracez un cadre, puis faites glisser la photo à l’intérieur ou faites-la pivoter en
  glissant à l’extérieur. Le cadre reste droit. Les flèches déplacent la photo d’un pixel, ou de dix avec Maj.
  La roue dentée permet de désactiver **Centrer l’aperçu**. Pour déplacer et incliner le cadre sur la photo fixe,
  activez **Utiliser le mode classique** ou appuyez sur `P` pendant le recadrage.
- Les pixels conservés hors de l’image réapparaissent dans l’aperçu du mode par défaut. Un plan de travail
  unique couvrant toute l’image prend les dimensions du cadre à la validation. Annuler permet de revenir
  sur chaque geste avant de valider.
- Si une sélection est active et les proportions sont libres, **Sélection** apparaît en tête des préréglages
  dans la barre d’options et la barre des tâches contextuelle. Choisissez cette entrée pour ajuster le cadre
  aux limites de la sélection. Vous pouvez encore le modifier ou annuler cette étape avant de valider avec Entrée.
- Choisissez des proportions ou une taille prédéfinie, enregistrez les vôtres ou indiquez L x H x Résolution.
  Vous pouvez aussi redresser la photo en traçant une ligne, régler le masque, remplir les bords d’après le
  contenu et afficher les tiers, la grille, les diagonales, le triangle, le nombre d’or ou la spirale d’or.
- Si un nombre dépasse les limites du champ, Imagine vous avertit et le ramène à la limite la plus proche.
  Après conversion, l’image ne peut pas dépasser 300 000 pixels par côté. Si vous indiquez une résolution,
  elle doit être comprise entre 1 et 10 000 pixels par pouce. En cas de dépassement, le cadre reste modifiable.
- Taille de l'image, taille de la zone de travail, rogner, tout faire apparaître, rotation et
  symétrie de l'image ou d'un calque
- Correction de perspective par recadrage (`C`). Tracez un cadre ou cliquez ses quatre coins. Les poignées de côté
  suivent les lignes de fuite et s’aimantent aux bords du document à huit pixels d’écran. Maintenez Maj pour garder
  les proportions, Alt pour déplacer aussi le côté opposé ou Ctrl pour inverser le magnétisme. Glissez à l’extérieur
  pour faire pivoter le cadre. Entrée ou un double-clic à l’intérieur redresse l’image.
- Dans **Taille de l’image**, la molette agrandit l’aperçu de 100 à 800 % et le glisser déplace la vue.
  L’aperçu recalcule les calques et leurs masques en arrière-plan, dans la profondeur du document,
  même pour une forte réduction. Il peut simplifier les effets qui exigent un rendu intégral de grande
  taille et l’accentuation au-delà d’un agrandissement de 64 fois. La validation applique le calcul
  complet. Décochez **Rééchantillonnage** pour modifier la résolution ou la taille imprimée sans
  changer le nombre de pixels.
  Le menu de l’engrenage propose **Mettre à l’échelle les styles**, cochée par défaut, pour redimensionner
  les effets de calque avec l’image.
- **Taille de l’image** et **Taille de la zone de travail** proposent les colonnes. Réglez la largeur et
  la gouttière, chacune dans son unité, dans **Préférences › Unités et règles**. Avec les valeurs initiales, deux
  colonnes de 180 points et leur gouttière de 12 points occupent 372 pixels à 72 ppp. Le poids estimé
  de l’image aplatie tient compte du mode de couleur et de la profondeur.
- Transformation manuelle (échelle, rotation, inclinaison, déplacement) d'un calque ou de la sélection, avec
  répétition et rotation paramétrée de l'image. Une réduction droite en 8 bits conserve l’opacité des pixels de
  bord. En rotation, inclinaison, torsion ou perspective, le lissage reste dans les limites des coins transformés.
  Affichez le point de référence depuis la barre d'options, puis glissez-le ou choisissez une case de la grille ;
  `Alt` + glisser le déplace même masqué. X et Y peuvent être relatifs à ce point.
  La barre d'options propose Au plus proche, Bilinéaire, Bicubique, Bicubique plus lisse, Bicubique plus net et
  Bicubique automatique (par défaut). En RVB 32 bits, les trois bicubiques fixes sont grisés.
  Imagine demande confirmation avant qu'une distorsion change une forme dynamique en tracé normal.
  L’aperçu tient compte des masques déliés du calque et de ses groupes. Les pixels se déplacent sous le masque
  fixe, avec les mêmes effets, réglages et écrêtages que dans le document.
- Pendant la Transformation manuelle d'un calque de pixels ou d'un objet dynamique, L, H, X et Y du panneau Propriétés
  suivent la boîte. Avec plusieurs calques ou un groupe, ils donnent le cadre de leurs calques tels que la boîte les place.
- Avec une sélection, plusieurs calques choisis ne transforment que leur partie sélectionnée ; groupes, textes, formes et
  objets dynamiques vont en entier. Si le masque de fusion est ciblé, la sélection limite la transformation à ce masque.
- Les calques liés aux calques choisis se transforment avec eux.
- Pour les pixels sélectionnés d'un seul calque, la boîte de transformation est la sélection elle-même. Avec plusieurs
  calques ou des calques liés, elle entoure les calques entiers, mais seuls les pixels sélectionnés bougent.
- En Distorsion ou en Perspective, la barre d'options montre la taille et l'angle de la boîte, et vous pouvez les taper.
- En Transformation manuelle et en Déformation, les flèches de la barre d'options permettent de parcourir
  les réglages quand la fenêtre est étroite.
- Si vous transformez un groupe, ses calques et ses masques liés se déplacent ensemble, y compris dans
  les sous-groupes. Si vous déplacez seulement un enfant, le masque du dossier reste en place. La sélection
  de pixels reste au même endroit quand vous transformez un groupe ou une forme. Son contour reste
  visible pendant la transformation et la déformation. Si vous transformez les pixels sélectionnés,
  le contour suit leur déplacement.
- Edition › Transformation › Torsion et Perspective (Ctrl sur un coin pour le tirer librement)
- Dans la barre des tâches d’un dégradé, le bouton de création demande un nom avant d’ajouter le dégradé aux préréglages.
- Edition › Transformation › Déformation : grille de Bézier fractionnable, grilles 3 × 3 à 5 × 5 ou personnalisée
  (Taille de grille personnalisée), plusieurs ancres choisies par Maj + clic ou un rectangle tracé avec Maj et
  déplacées ensemble, les quinze styles et le Cylindre (cinq poignées : coins, inflexion, bas, enroulement), gardé
  comme cylindre dans les PSD et PSB. Les sept paramètres du cylindre définissent sa géométrie. L’orientation et
  les deux distorsions génériques du fichier restent enregistrées quand on déplace une poignée ou tout le cylindre.
  Depuis la grille, reprenez les poignées de taille, rotation, inclinaison, torsion ou
  perspective pour déplacer la déformation avec le cadre. Le retour à la grille, Annuler et Rétablir conservent les
  points déplacés. Entrée applique l’ensemble en une étape et Échap abandonne le tout.
  Si des points ont été déplacés, choisir une autre taille de grille demande une confirmation, puis repart d’une grille plane.
- En Déformation, les flèches déplacent toute la grille d'un pixel, de dix avec Maj, sans changer son style.
- Edition › Transformation › **Afficher/masquer les repères** montre ou cache les lignes de repère de la grille de déformation.
  Le bouton Paramètres de la barre d'options règle leur couleur, leur opacité, leur densité et leur affichage.
- Un calque de pixels ou un objet dynamique masqué ne se transforme pas : affichez-le d'abord.
- Sur un objet dynamique déjà déformé, **Déformation** rouvre sa grille ou son style au lieu d'en ajouter un.
  **Réinitialiser la déformation**, dans la barre d'options, remet la grille à plat ; validez pour retirer la déformation.
- Pendant un déplacement, une transformation, un recadrage ou le tracé d'une sélection ou d'une forme, une bulle montre près
  du pointeur le chemin parcouru, la taille ou l'angle. **Préférences › Outils › Afficher les valeurs de transformation**
  choisit son coin ou la masque.
- Transformer une partie choisie de l'arrière-plan le garde arrière-plan : le vide prend la couleur d'arrière-plan.
- Dans Édition › Déformation de la marionnette, poser les épingles sur le maillage qui couvre les pixels opaques
  du calque. Choisir Rigide, Normal ou Distorsion et régler la densité, l'extension et la profondeur des épingles.
  Maj + clic sélectionne plusieurs épingles à déplacer ensemble. La barre d'options indique l'angle local d'une
  épingle en rotation automatique. Glisser à proximité avec Alt pour fixer un angle à partir de cette orientation.
  Alt + clic supprime une épingle. H masque ou affiche les épingles et Affichage › Afficher › Filet règle
  séparément le maillage. Ctrl+Z annule un geste et Entrée applique la déformation en une seule étape.
  Le clic droit sur le maillage ajoute une épingle. Sur une épingle, il permet de régler sa profondeur,
  de rétablir sa rotation automatique ou de supprimer les épingles choisies. Les deux menus permettent
  aussi de sélectionner ou de supprimer toutes les épingles et de masquer ou d'afficher le maillage.
  Sans sélection, le masque de fusion et le masque vectoriel liés suivent le calque.
- Sur l'arrière-plan, la marionnette demande une sélection ; il devient alors un calque ordinaire.
- Le mode, la densité et l'extension de la marionnette repartent de leurs valeurs de départ à chaque déformation.
- Dans Édition › Déformation de perspective, tracer les plans en mode Disposition. Glisser une poignée carrée
  pour déplacer un coin ou une poignée ronde pour déplacer une arête. Les coins proches s'aimantent et les
  arêtes communes entraînent les deux plans. En mode Déformation, glisser un coin pour déformer l'image,
  redresser une arête avec Maj + clic ou redresser automatiquement les arêtes presque verticales et horizontales.
  Page précédente et Page suivante parcourent les coins. Les flèches déplacent la poignée choisie d'un pixel,
  ou de dix avec Maj.
  Sans sélection, le masque de fusion et le masque vectoriel liés suivent le calque.
- Edition › Echelle basée sur le contenu (coutures, avec Quantité, couche alpha ou tons chair à protéger)
- Édition › Transformation › Convertir le point d'ancrage de la déformation change un point de la grille en angle ou
  en point lisse.
- Les points d'angle d'une déformation restent dans le fichier Imagine ; un PSD les rend lisses.
- Edition › Basculer vers le dernier état passe d'un état à l'autre. Elle est grisée après Annuler ou Rétablir, jusqu'à la prochaine modification.

## Réglages

- Dans les quinze boîtes de réglage qui ont un équivalent en calque de réglage, maintenez **Alt** pour
  transformer **Annuler** en **Réinitialiser**. Vous pouvez reprendre les réglages sans fermer la boîte.
  Balance des couleurs remet les trois plages à zéro et sélectionne les tons moyens en conservant votre
  choix pour la luminosité. La Courbe de transfert de dégradé reprend les couleurs de premier plan et
  d’arrière-plan, la méthode Classique et le lissage à 100 %.
- Dans **Image › Réglages › Remplacement de couleur**, cliquez directement
  sur l’image ou la vignette pour prélever une couleur. **Maj + clic** ajoute
  un échantillon et **Alt + clic** en retire un. Le curseur indique le mode
  actif. Maintenez **Ctrl** pour alterner entre l’image et le masque dans la
  vignette. En relâchant la touche, vous retrouvez l’affichage choisi.
- La vignette de Remplacement de couleur montre le document entier et tient compte de la sélection.
- Dans **Image › Réglages › Virage HDR**, ouvrez le menu à côté de
  **Paramètre prédéfini** pour charger ou enregistrer un fichier Photoshop
  `.hdt`. Retirer un préréglage de la liste conserve le fichier sur le disque.
  **Adaptation locale** et **Exposition et gamma** mémorisent séparément
  les deux valeurs. En adaptation locale, activez **Contours plus lisses**
  pour atténuer les halos. Sélectionnez un point de la courbe et cochez
  **Sommet** pour créer un angle. Le rendu peut différer de celui de Photoshop.
- Virage HDR affiche le rayon en pixels entiers et l’intensité au centième, en conservant la précision des
  réglages pour le rendu. Dans Propriétés, Vibrance et Saturation affichent le signe des valeurs positives
  et indiquent les limites de −100 à +100 au survol des champs et des curseurs.
- Dans **Correspondance de couleurs**, les lignes **Abstrait** et **Lien de
  périphérique** chargent les profils ICC ou ICM. Un profil abstrait passe
  par le Lab ou le XYZ en utilisant le profil RVB du document, ou le sRVB si
  le document n’a pas de profil RVB. Un lien doit relier deux espaces RVB.
  Vous pouvez ainsi réutiliser le fichier ICC créé avec **Fichier › Exportation ›
  Tables de correspondance des couleurs**. Le calque conserve le profil incorporé.
- Dans **Correspondance de couleurs**, choisissez un fichier `.cube` 3D.
  **Ordre des données** indique comment lire les trois valeurs de chaque ligne
  (RVB par défaut). **Ordre de la table** indique quel canal varie le plus vite
  (le rouge en BVR, le bleu en RVB). L’ordre initial est BVR. Imagine conserve
  le fichier d’origine et ces deux choix dans les calques de réglage.
- Dans **Correspondance de la couleur**, choisissez la source, son calque ou
  l’image fusionnée et, si nécessaire, sa sélection. **Enregistrer les statistiques…**
  écrit les moyennes et écarts types Lab dans un fichier JSON d’Imagine. Avec
  **Aucun** comme source, le calcul porte sur la cible avant l’aperçu.
  **Charger les statistiques…** permet de réutiliser ces mesures même après
  fermeture de la source. Le fichier ne contient ni image ni chemin d’accès.
- Dans Tons foncés/Tons clairs, **Enregistrer…** et **Charger…** échangent les dix
  réglages dans un fichier Photoshop `.shh`, ou au format JSON avec la commande
  `image.adjustments.shadowsHighlights` de PhotoCraft. Cochez **Afficher plus d’options**, puis **Enregistrer par défaut** pour
  les retrouver dès la prochaine ouverture, même si vous annulez le réglage de l’image.
  Pour retrouver les valeurs d’origine, maintenez **Alt** et cliquez sur **Réinitialiser**.
- Dans **Niveaux**, choisissez parmi huit préréglages pour assombrir, éclaircir ou
  renforcer le contraste. La roue dentée permet de charger et d’enregistrer un réglage
  Photoshop (`.alv`). Sur une couche isolée, Imagine utilise le réglage de la composite
  du fichier. Les réglages personnels restent disponibles à la prochaine ouverture.
  Les supprimer de la liste conserve leurs fichiers.
- Dans **Mélangeur de couches**, six préréglages RVB convertissent la photo en noir et
  blanc. Utilisez la roue dentée pour charger et enregistrer les mélanges Photoshop
  (`.cha`). Le fichier conserve les coefficients et la constante de chaque sortie,
  même en mode Monochrome. Les listes personnelles sont séparées par mode de couleur.
  Un mélange qui utilise l’encre noire nécessite un document CMJN.
- Dans **Exposition**, la roue dentée permet d’échanger des préréglages Photoshop
  (`.eap`). Imagine conserve la précision des valeurs du fichier pour les champs
  que vous ne modifiez pas. Retirer un préréglage de la liste conserve son fichier.
- Dans **Correction sélective**, chargez et enregistrez les fichiers Photoshop
  (`.asv`) depuis la roue dentée. Chaque préréglage conserve la méthode relative
  ou absolue et les quatre valeurs d’encre de chacune des neuf gammes de couleurs.
- Dans **Teinte/Saturation**, la roue dentée permet de charger et d’enregistrer
  les préréglages Photoshop (`.ahu`). Les six plages de teinte gardent leurs limites
  et leurs réglages. Cochez ou décochez **Redéfinir** pour retrouver les valeurs de
  chaque mode. Imagine enregistre la variante de 100 octets du format.
- Dans **Noir et blanc**, choisissez parmi douze préréglages, dont Infrarouge,
  Densité neutre et les filtres à contraste élevé. La roue dentée charge et
  enregistre les fichiers Photoshop (`.blw`). Ils conservent les six coefficients
  et la couleur de teinte RVB, même quand la case **Teinte** est décochée.
- Dans **Courbes**, la roue dentée permet de charger et d’enregistrer des préréglages
  PhotoCraft (`.pcrv`) ou des courbes par points Photoshop (`.acv`). Le format ACV
  utilise 2 à 19 points par couche avec des coordonnées entières de 0 à 255.
  Pour conserver les 256 valeurs d’un tracé au crayon, choisissez le format PhotoCraft
  ou **Courbes au crayon Photoshop** (`.amp`). L’ouverture d’un fichier AMP active
  le crayon. Enregistrer des courbes par points en AMP échantillonne chaque courbe
  sur 256 niveaux.
  Si le fichier modifie une couche indisponible, Imagine signale l’incompatibilité.
  Le menu déroulant retrouve les courbes enregistrées et chargées. Supprimer un paramètre
  prédéfini de la liste conserve son fichier sur le disque.
- Dans Courbes, cochez **Afficher l’écrêtage**, puis déplacez le point noir ou blanc.
  Vous pouvez aussi maintenir Alt en le déplaçant, ici ou sur les curseurs d’entrée de Niveaux.
  Les ombres écrêtées apparaissent en noir sur fond blanc, les hautes lumières écrêtées en blanc
  sur fond noir. La couleur signale qu’une partie des composantes est écrêtée.
  L’affichage normal revient dès que vous relâchez le pointeur.
- Image › Réglages avec aperçu en direct : Luminosité/Contraste, Niveaux, Courbes, Exposition, Vibrance, Teinte/Saturation,
  Balance des couleurs, Noir et blanc, Filtre photo, Mélangeur de couches, Courbe de transfert de dégradé,
  Correction sélective, Tons foncés/Tons clairs, Correspondance de couleurs (.cube, .3dl, .look, looks intégrés, dossier des tables 3D dans Préférences › Gestion des fichiers), Virage HDR,
  Correspondance de la couleur, Remplacement de couleur, Négatif, Isohélie,
  Seuil, Désaturation, Egaliser (formules mesurées sur Photoshop, reprises de PhotoCraft) ; pipettes de point noir, gris et
  blanc de Niveaux et Courbes, qui prélèvent sur l'image, depuis la boîte comme depuis le panneau Propriétés ;
  Auto et Options de correction automatique des couleurs (algorithme, dont Rechercher les couleurs claires et foncées et Améliorer la luminosité et le contraste ; tons moyens neutres, couleurs cibles et
  écrêtage) ; Auto de Noir et blanc ; Remplacement de couleur avec ajout et soustraction d'échantillons et
  couleurs localisées ; Courbes au crayon (dessin, Maj pour un segment droit, Lisser, retour aux points) ;
  Tab et Maj + Tab masquent les panneaux ; contour des calques de forme (couleur, épaisseur, trait plein, tirets ou points, intérieur, centre ou
  extérieur, extrémités et angles) ; éditeur de dégradé (paramètres prédéfinis, lissage, arrêts de couleur et d'opacité,
  milieux) et méthodes Perceptive, Linéaire, Classique et Lisse, pour l'outil Dégradé, la Courbe de transfert de
  dégradé, les calques de remplissage Dégradé et l'incrustation de dégradé
- Dans Teinte/Saturation, choisissez une famille ou prélevez une couleur sur l’image avec la pipette.
  Maj étend la plage et Alt la réduit. Les poignées intérieures délimitent la zone de plein effet,
  les extérieures règlent les transitions. Faites glisser le centre pour déplacer toute la plage.
  Les flèches gauche et droite la décalent de 1° ou de 10° avec Maj. Un double-clic rétablit les
  bornes de la famille. Ces commandes sont aussi dans Propriétés. Les préréglages Imagine renforcent
  ou réduisent la saturation, ou appliquent un virage sépia ou cyanotype.
- Dans **Niveaux** et **Courbes**, cliquez sur **Options…** ou faites **Alt + clic**
  sur **Auto** pour choisir les couleurs cibles et les seuils d’écrêtage des ombres
  et des tons clairs. Cochez **Enregistrer comme valeurs par défaut** pour les
  réutiliser dans le menu **Image**. **Ton automatique** étire les couches séparément,
  **Contraste automatique** utilise les mêmes points noir et blanc pour toutes les
  couches. Seule **Couleur automatique** reprend aussi **Aligner les tons moyens neutres**.
- Ton, Contraste et Couleur automatiques ; Fusionner les calques visibles ; Sélection › Tous les calques, Désélectionner les calques
  (aussi par un clic dans l'espace vide du panneau Calques ou sur le plan de travail avec l'outil Déplacement : aucun calque
  n'est actif, un nouveau calque va en haut de la pile)

## Filtres et modules externes

- **Filtre › Bruit › Réduction du bruit** affiche l’aperçu à gauche des réglages. Faites-le glisser pour examiner
  une autre zone. Décochez Aperçu pour comparer avec l’original. En mode Avancé, réglez séparément
  l’intensité et la conservation des détails du rouge, du vert et du bleu. Les réglages généraux
  s’appliquent ensuite. Charger et Enregistrer une copie utilisent des préréglages JSON.

- Menu Filtre avec aperçu en direct (règles de PhotoCraft) : Moyenne, Flou, Plus flou, flous par moyenne,
  gaussien, directionnel, radial, de surface, optimisé, de forme et de l'objectif ; Galerie d'effets de flou (profondeur de
  champ, diaphragme, inclinaison-décalage, tracé, rotation) ; Ajout de bruit, Flou intérieur, Antipoussière,
  Médiane, Réduction du bruit ; Renforcement, Plus net, Contours plus nets, Accentuation, Netteté optimisée ; Tourbillon,
  Contraction, Sphérisation, Ondulation, Onde, Coordonnées polaires, Dispersion, Cisaillement, Zigzag ; Facettes,
  Fragmentation, Mosaïque, Demi-teintes couleur, Cristallisation, Mezzo-tinto, Pointillisme ; Nuages, Nuages
  par différence, Fibres, Halo, Eclairage ; Diffusion, Estampage, Tracé des contours, Solarisation, Carrelage, Courbes de niveau,
  Soufflerie, Peinture à l'huile, Extrusion ; Passe-haut, Minimum, Maximum, Translation, Personnalisé, TSL/TSI ; Désentrelacement, Couleurs
  NTSC ; Dernier filtre (Ctrl+Alt+F)
- Les boîtes de filtre montrent aussi le résultat dans un aperçu. Glissez pour le déplacer, cliquez pour le centrer,
  double-cliquez pour voir toute l’image. Dans la plupart des filtres, un clic sur l’image y centre l’aperçu.
  Maintenez la case Aperçu enfoncée pour revoir l’image sans le filtre.
- Sur une grande image, l’aperçu suit le curseur : la partie visible est calculée d’abord, à la résolution affichée,
  puis toute l’image dès que vous vous arrêtez.
- Il en va de même pour la Dispersion, les calques de filtre, les filtres dynamiques et la Galerie de filtres. Pendant le
  geste, l’image peut être une approximation à la résolution affichée ; au repos, elle est celle que donne OK.
- Un calque de filtre placé sous d’autres calques ou dans un groupe, et un filtre dynamique suivi d’autres filtres, se
  montrent aussi pendant le geste. OK attend que l’image complète soit prête, puis la garde
  telle quelle.
- Sur un grand document, un filtre dynamique appliqué sans boîte, son œil et son opacité se calculent sans bloquer
  l’interface. L’image d’avant reste affichée jusqu’au résultat ; un clic ou une touche attend la fin du calcul.
- Peindre sur le masque filtrant ne relance pas les filtres : l'image suit le trait, avec tous les outils de peinture et de retouche. Avec une très grande forme, elle est mise à
  jour au relâchement.
- Filtre › Divers › **Couleur en transparence** retire une couleur de l'image et la rend transparente ; Filtre › Rendu › **Rééclairage**
  remplace l'ombrage de l'image par celui d'une lampe. Les deux servent aussi de filtres dynamiques.
- Calque › Filtre dynamique › **Ajouter un masque filtrant** remet un masque supprimé ; une sélection en donne la forme.
- Calque › Nouveau calque de réglage › **Lumière** (Luminosité/Contraste dans les modes où Lumière n'existe pas).
- Cristallisation tire de nouvelles cellules à chaque Dernier filtre.
- **Filtre › Divers › Séparation de fréquences** sépare le calque actif en deux calques groupés au-dessus de lui : **Basse
  fréquence** (tons et couleurs) et **Haute fréquence** (grain et détails, en Lumière linéaire). Ensemble, ils redonnent
  l’image ; l’original reste intact dessous. L’aperçu montre les deux côte à côte : glissez sur l’image pour régler le
  rayon, avec le bouton du milieu pour la déplacer. Les méthodes Médian et Bilatéral gardent les contours nets. Le teint se
  retouche sur la basse, les défauts de peau sur la haute, avec le Correcteur ou le Tampon réglé sur Calque actif.
  Ctrl+Alt+H passe d’un calque à l’autre. Documents RVB et niveaux de gris, en 8, 16 ou 32 bits.
- Dans **Filtre › Divers › Personnalisé**, chargez ou enregistrez une grille de 5 × 5 coefficients,
  son échelle et son décalage au format Photoshop `.acf`. Charger actualise l’aperçu. Enregistrer écrit
  le fichier sans appliquer le filtre. Annuler rend à l’image son état initial.
- Dans Soufflerie, **Décalage** déplace des portions de lignes. Avec une sélection, les pixels restent dans ses limites.
- En CMJN, **Nuages** mélange directement les encres des couleurs de premier plan et d’arrière-plan.
- Dans Halo, cliquez sur la vignette pour déplacer le centre du reflet. Sur un objet dynamique, il suit
  les limites du contenu quand vous déplacez ou redimensionnez l’objet.
  Dans les fichiers PSD et PSB, le centre, la luminosité et le type d’objectif restent modifiables.
- Flou de forme propose Cercle, Anneau, Carré, Losange, Triangle, Hexagone, Étoile, Cœur et Croix.
  Choisissez Forme personnalisée pour ouvrir la bibliothèque. Le flou respecte l’orientation du dessin,
  ses trous et ses contours lissés. Le filtre dynamique et les actions enregistrées gardent une copie du
  tracé choisi. Vous pouvez renommer ou supprimer la forme dans la bibliothèque sans changer le résultat.
- Dans Filtre › Rendu › Eclairage, combinez jusqu’à 16 lumières. Cliquez sur une source numérotée
  pour choisir sa couleur et son intensité. Déplacez le spot ou sa cible, ou placez-les exactement avec les champs X et Y, puis faites glisser les carrés
  du cône pour régler son ouverture. Le cercle d’une lumière ponctuelle délimite sa portée. Pour une
  lumière infinie, glissez autour du centre pour l’orienter et vers le centre pour l’élever. Les réglages
  de surface et de texture sont communs. Décochez Blanc en haut pour inverser le relief de la texture.
  Sur un objet dynamique, double-cliquez sur le filtre pour reprendre toutes les lumières.
  Enregistrez vos réglages comme paramètre prédéfini et choisissez la couleur de la lumière ambiante.
- La première ligne du menu **Filtre** affiche le nom du dernier filtre appliqué.
  Cliquez dessus ou appuyez sur **Ctrl + Alt + F** pour le répéter. Un calque de texte
  est alors pixellisé dans la même étape d’historique. Pour modifier
  les réglages, ouvrez le menu puis maintenez **Alt**. Si le nom se termine par
  **…**, cliquez pour retrouver les valeurs validées. Sur un objet dynamique,
  valider ajoute un filtre. Annuler conserve le précédent et ses réglages.
- Dans Fibres, Alt + Réinitialiser rend les valeurs et le motif de l'ouverture. Les angles de Demi-teintes couleur vont de −360 à
  360 degrés.
- Dans Flou gaussien, Médiane, Passe-haut, Minimum, Maximum, Translation, Réduction du bruit, Tourbillon, Sphérisation, Ondulation,
  Cisaillement, Coordonnées polaires, Courbes de niveau, Mezzo-tinto et TSL/TSI, Alt + **Réinitialiser** rend les valeurs de
  l'ouverture.
- Dans **Filtre › Pixellisation › Demi-teintes couleur**, choisissez un rayon maximal
  de 4 à 127 pixels et un angle par couche. En CMJN, le quatrième angle oriente
  uniquement la trame du noir. Sur un masque ou en niveaux de gris, seul le premier
  angle est actif. Le filtre conserve la transparence.
- Dans **Filtre › Torsion › Onde**, réglez **Horiz.** et **Vert.** de 1 à 100 % pour atténuer le
  déplacement sur chaque axe. À 50 %, les pixels se déplacent deux fois moins loin sur cet axe.
  Le motif garde la même longueur d’onde. **Randomiser** génère un nouveau motif.
- Dans **Filtre › Renforcement › Netteté optimisée**, ouvrez **Supprimer**. Choisissez
  **Flou gaussien** pour une accentuation générale, **Flou de l’objectif** pour réduire
  la largeur des halos ou **Flou directionnel** pour corriger un bougé dans une direction.
  Dans ce dernier cas, saisissez l’angle ou déplacez le cadran. Les flèches le règlent
  au degré près, les touches Page précédente et Page suivante par pas de 45°.
  Dépliez **Tons foncés/Tons clairs** pour doser l’effet selon la luminosité.
  Augmentez **Estompage** pour atténuer la netteté dans les ombres ou les hautes lumières.
  Élargissez la **Gamme de tons** pour inclure davantage de tons moyens. Le **Rayon** définit
  le voisinage utilisé pour évaluer la luminosité. Laissez les deux estompages à zéro pour
  appliquer le même gain à toutes les tonalités. Les actions, les calques de filtre et les
  filtres dynamiques conservent les six réglages.
- Dans **Filtre › Flou › Flou radial**, le carré **Centre du flou** montre les trajectoires de
  la rotation ou du zoom. Réglez la quantité pour modifier leur longueur. Cliquez ou faites glisser
  le centre dans le carré. Utilisez les flèches pour l’ajuster et **Début** pour le recentrer.
  Les actions et les filtres dynamiques conservent sa position. Sur un objet dynamique, le centre
  suit le contenu quand vous le déplacez. Vous pouvez aussi le modifier après réouverture d’un PSD ou PSB.
- Dans Flou de tracé, glissez sur l’image pour ajouter un tracé. Glissez sa ligne pour le déplacer ;
  Maj + clic ajoute un point. Chaque tracé a sa vitesse et son effilé.
  Décochez **Flou centré** pour une traînée d'un seul côté. Cochez **Modifier les formes de flou** pour régler la vitesse et la direction à chaque bout avec les flèches rouges. Le point au milieu d'une flèche la courbe.
- Dans la Galerie d'effets de flou, cochez les effets à cumuler et sélectionnez celui à régler sur l’image.
  Les flèches déplacent l’épingle de 1 pixel (10 avec Maj). Le zoom et le déplacement de la vue restent possibles.
  Cliquez pour ajouter jusqu’à 64 épingles par flou de profondeur de champ, de diaphragme ou de rotation.
  Déplacez une épingle ou tournez son anneau pour régler le flou. Sur un diaphragme, les points intérieurs
  règlent le contour progressif et le carré règle l’arrondi. Dans Inclinaison-Décalage, déplacez les lignes
  pleines pour délimiter la zone nette, les pointillés pour régler la transition et les points pour orienter
  la bande. Avec une sélection active, les épingles se placent dans ses limites. Affichage › Afficher ›
  Modifier les épingles masque ou montre les poignées sur l’image. Dernier filtre et les actions
  enregistrées conservent toutes les épingles. À la prochaine ouverture, chaque effet reprend la forme
  et l’intensité de la dernière épingle choisie. Sur un objet dynamique, les épingles suivent les limites
  du contenu avant filtrage. Double-cliquez sur le filtre dynamique dans le panneau Calques pour
  les modifier, même après réouverture du fichier Imagine.
  L'onglet Effets éclaircit et colore les lumières des zones floues (Lumière bokeh, Couleur bokeh, Gamme de lumières). L'onglet Bruit rend du grain à ce que le flou a lissé.
  Dans Flou de rotation, Alt + glisser le centre place le point de rotation. L'onglet Mouvement découpe les flous de tracé et de rotation en flashs. Le bruit peut être un grain, gaussien ou uniforme.
- Dans Flou de l’objectif, choisissez la transparence, le masque de fusion ou une couche alpha comme
  carte de profondeur. Cliquez sur l’image pour régler la distance focale du flou. Inverser s’applique
  aussi à la distance prélevée. Sur une image de plus de cinq mégapixels, Plus rapide peut réduire
  la résolution de l’aperçu selon le zoom. Plus précis et OK conservent la pleine résolution.
- Dans Dispersion, réglez les échelles horizontale et verticale, l’ajustement de la carte et les bords.
  Cliquez sur OK pour choisir un fichier de 512 Mo maximum, y compris au format PSD ou PSB. Pour voir
  l’effet en direct, choisissez un document ouvert comme carte. Dernier filtre conserve une copie de la carte.
  Maintenez **Alt** et cliquez sur **Dispersion…** en tête du menu Filtre pour reprendre les
  réglages avec **Carte précédente**, même après fermeture de la source. Vous pouvez aussi
  choisir une autre carte. Annuler conserve celle utilisée lors de la dernière validation.
- La carte de Dispersion peut aussi venir du document : un calque, un groupe ou « Ce qui se trouve sous le calque », à la
  fin de la liste « Source de la carte ». Elle couvre la zone de travail, à la profondeur du document : le rouge décale
  horizontalement, le vert verticalement, et une zone transparente ne décale rien. Le calque choisi peut rester masqué.
  Un objet dynamique garde le lien : l’effet suit ce calque pendant que vous le déplacez, le peignez ou le transformez, et prend sa valeur
  exacte au relâchement. Si le calque est supprimé, la dernière carte reste.
  Un choix qui ferait dépendre l’objet de lui-même est grisé. Seul le format `.imagine` garde le lien : un PSD reçoit
  la carte figée, avec un avertissement. En ligne de commande : `mapLayer` (identifiant ou nom) ou `mapBelow`.
  Sur un objet dynamique, le fichier Imagine conserve la carte. Double-cliquez sur Dispersion et
  gardez « Carte incorporée » pour régler l’effet, ou choisissez une autre carte. L’incorporation
  utilise deux couches de 8 bits et accepte jusqu’à 16 777 216 pixels.
  Imagine peut aussi lire, modifier et enregistrer les cartes incorporées aux PSD et PSB.
  Si la carte manque ou dépend d’un fichier externe, double-cliquez sur Dispersion et choisissez une
  nouvelle carte. Le lien d’origine reste intact jusqu’à la validation du remplacement.
- La Galerie de filtres couvre la fenêtre d’Imagine. `Ctrl+Z` et `Ctrl+Maj+Z` agissent sur sa pile, Monter et Descendre
  changent l’ordre des effets.
- Galerie de filtres : les 47 filtres de la galerie de Photoshop (Artistiques, Contours, Distorsion, Esquisse,
  Esthétiques, Textures) empilés en calques d'effet (œil, nouveau, supprimer, glisser pour changer l'ordre), avec
  vignettes et aperçu zoomable ; aussi en filtre dynamique.
  Pour accéder aux effets directement depuis le menu **Filtre**, ouvrir **Préférences › Modules
  externes** et cocher **Afficher tous les groupes et noms de la Galerie de filtres**.
  Chaque entrée ouvre un effet seul et retrouve ses derniers réglages. La commande
  **Galerie de filtres…** garde sa pile séparément.
  Imagine relit et enregistre les 47 effets dans les PSD et PSB avec leurs paramètres, les couleurs de la pile,
  leur ordre et leur visibilité. Les effets restent modifiables avec les codes courts et les noms
  longs de Photoshop, y compris les quatre directions de Plume calligraphique et d’Aérographe.
  Si un réglage est inconnu ou figure en double, Imagine conserve la pile complète en lecture seule.
  Dans Placage de texture, Sous-couche, Pastels, Crayon Conté et Verre, **Charger une texture…**
  utilise une image, y compris un PSD ou un PSB, comme relief. Imagine en incorpore une copie
  en niveaux de gris dans le filtre. La transparence correspond au gris moyen. Au-delà de 512 px
  sur le côté le plus long, la copie est réduite en gardant ses proportions. Le fichier d’origine
  peut ensuite être déplacé. Chaque calque d’effet garde sa propre texture.
  Le réglage d’échelle conserve les gris des extrémités quand vous agrandissez la texture.
  Quand vous la réduisez, il moyenne les gris selon la surface qu’ils occupent.
  Dans Verre, les gris clairs du motif donnent un verre plus épais. Inverser
  échange les creux et les bosses. Le lissage adoucit à la fois le relief et les
  déplacements. À déformation zéro, une pente très raide peut encore décaler l’image
  d’un ou deux pixels. Masquez l’effet pour voir l’original.
  Si un PSD ou un PSB créé avec Photoshop pour Windows indique un fichier externe, Imagine
  conserve le lien et l’aperçu sans ouvrir ce fichier. Double-cliquez sur le filtre dynamique
  dans le panneau Calques et choisissez une copie pour chaque texture demandée. Validez la
  galerie pour remplacer les liens par les copies incorporées. Annuler préserve les liens.
  En PSD ou PSB, Imagine conserve cette copie dans une extension. Si Photoshop recalcule le filtre
  dynamique, il utilise le dernier motif standard choisi. Son nom apparaît sous le bouton de chargement.
  Pour conserver exactement le rendu dans Photoshop, appliquer le filtre sur un calque de pixels.
  Dans Chrome, Détail règle la finesse de la surface réfléchie. Lissage adoucit les changements
  de direction des reflets, y compris au bord du document. Le Motif de demi-teintes aligne
  les points et les lignes sur le document et centre les cercles sur celui-ci. Le contraste
  tient compte de l’histogramme de toute la trame après lissage. À 50, une trame comportant
  plusieurs tons se réduit aux couleurs de premier plan et d’arrière-plan.
  Dans Papier gaufré, la balance répartit l’image entre les teintes de premier plan et
  d’arrière-plan. Le relief accentue les variations de hauteur du papier et de son grain.
  À grain nul, il souligne les bords horizontaux. Les grains restent fixes entre l’aperçu
  et le rendu, mais leur position peut différer de celle de Photoshop.
  Dans Réticulation, les niveaux de premier plan et d’arrière-plan règlent les seuils
  d’ombre et de lumière. À densité nulle, le filtre élimine les points isolés avant de
  mesurer ces seuils sur l’image entière, puis accentue les contours. Une densité plus
  élevée modifie les zones encrées et le contraste du grain. Les grains restent au même
  endroit entre l’aperçu et le rendu. Leur position peut différer de celle de Photoshop.
  Photocopie laisse la couleur d’arrière-plan dans les aplats et dessine les contours avec la
  couleur de premier plan. Dans Contour postérisé, la postérisation règle le nombre de tons
  sans modifier les teintes. L’intensité règle la proportion des bords qui deviennent noirs.
  Contour accentué assombrit les bords sous 25 et les éclaircit au-dessus. À 25, il reste
  le lissage médian. Croisillons superpose jusqu’à trois passages de traits en diagonale.
  Couteau à palette reprend la valeur la plus fréquente dans le voisinage. La taille du trait
  détermine aussi la zone où les couleurs se mélangent.
  Découpage dessine les aplats de couleur en suivant chaque seuil de gris. Les raccords de
  traits fins et certaines textures peuvent encore différer de Photoshop.
  Dans Pinceau à sec, la taille du pinceau règle la zone qui détermine si la touche est claire
  ou sombre. Augmenter le détail conserve les petits motifs. La texture renforce le contraste
  des touches en puisant les couleurs dans les tons extrêmes du voisinage.
  Dans Barbouillage, la taille du pinceau règle la zone où les tons clairs s’étendent. La netteté
  renforce leurs contours avant la finition de la brosse. Scintillement resserre ces zones avant
  de souligner les reflets. La taille du pinceau de Barbouillage et les deux niveaux de
  Réticulation restent réglables dans Photoshop après l’export en PSD ou PSB. Imagine relit
  aussi ces réglages dans ses anciens fichiers.
  Verre déplace des pixels entiers. Inverser peut changer à la fois le sens et l’amplitude
  du déplacement, surtout dans Blocs. Au bord droit et en bas, le prélèvement revient
  en miroir vers l’intérieur de l’image. Imagine calcule ses quatre motifs. La position
  des grains peut différer de celle de Photoshop.
  Dans Vitrail, la couleur de premier plan dessine les joints entre les morceaux de verre
  et le cadre. L’intensité lumineuse éclaircit le centre du document, y compris les noirs.
  Au-delà de la taille 40, le nombre de morceaux dépend de la surface du document.
  Chaque morceau prend la couleur d’un point de l’image. À grande taille, le changement de
  position des cellules peut modifier de larges zones par rapport à Photoshop.
  Dans Lueur diffuse, les tons clairs répandent la couleur d’arrière-plan sur les zones
  voisines. Augmentez l’atténuation pour limiter cette lumière aux reflets les plus vifs.
  La granularité ajoute du bruit au masque après la diffusion.
  La couleur cachée des pixels transparents ne luit pas sur leurs voisins.
  Dans Grain photo, Zone de lumière choisit les tons à éclaircir en fonction de l’image.
  Le réglage Intensité dose cet éclaircissement. Le grain modifie la luminosité sans
  déplacer les seuils. Réduisez le grain à zéro pour ne garder que les hautes lumières.
  Dans Craie/Fusain, les deux plages se règlent selon la répartition des tons du document.
  La craie et le fusain suivent des diagonales opposées. Le fusain recouvre la craie quand
  les plages se croisent. Entre les traits, le papier reste gris même si on dessine en couleur.
  Dans Effet mosaïque, les joints conservent la teinte des pixels qu’ils recouvrent.
  Leur éclaircissement agit surtout sur les tons clairs. Le relief souligne aussi les
  détails à l’intérieur des carreaux. Le tracé des joints peut différer de celui de Photoshop.
  Dans Patchwork, chaque carré prend la couleur moyenne de la zone qu’il recouvre. La taille
  règle son côté de 5 à 15 pixels. Le relief accentue la différence de lumière entre les
  deux bords des coutures. Le quadrillage reste fixe quand on déplace l’aperçu.
  Dans Diagonales, la balance répartit les traits montants et descendants selon les tons de
  l’image. La netteté accentue le résultat. Contour lumineux lisse chaque canal par une médiane,
  puis éclaire les écarts locaux selon la largeur et la luminosité choisies.
  Aquarelle reprend les couleurs de Pinceau à sec. Détail et Texture règlent le dépôt de
  couleur. Chaque cran d’intensité des ombres place le point noir huit centiles plus haut.
  Fresque accentue les contours tout en conservant la teinte et la saturation du pixel
  d’origine. Les deux filtres règlent le contraste sur toute l’image, même sans noir ni blanc.
  Placage de texture, Crayon Conté, Sous-couche et Pastels partagent les mêmes matières.
  L’éclairage souligne les fils de la toile et de la toile de jute, les joints de la brique ou
  le grain du grès. Les dix derniers niveaux de relief renforcent les ombres et les hautes
  lumières par paliers de plus en plus marqués. Imagine calcule ses propres motifs.
  La position des fils et du grain peut donc différer de celle de Photoshop.
  Pastels dépose des traits diagonaux sur une face du relief. Leur longueur règle
  l’étalement du pigment. Le détail accentue la différence de ton entre les deux
  côtés du trait. À relief nul, l’image reste intacte. En 16 et 32 bits, les traits
  conservent les nuances intermédiaires.
  Dans Sous-couche en RVB 8 bits, le pinceau retient le ton le plus fréquent.
  La couverture détermine la zone de comparaison avec les tons voisins. Plus le ton
  choisi s’écarte de leur moyenne, plus le papier est visible. Un aplat reste uni.
  Emballage plastique centre son reflet sur le document et le déforme suivant les variations de ton.
  Le lissage adoucit le reflet avant que l’intensité règle son opacité.
  Dans Néon, une taille négative inverse les tons. La lueur se diffuse entre les couleurs de premier
  plan et d’arrière-plan. Chaque Néon de la pile conserve sa propre couleur de lueur en PSD et PSB.
  Contour encré, Noir/Blanc et Sumi-e calculent leur contraste sur l’ensemble de l’image.
  Dans Contour encré, les traits changent de diagonale selon le contraste des pixels voisins.
  Les intensités de noir et de blanc agissent après l’accentuation des contours.
  Dans Sumi-e, la pression assombrit le côté ombré des contours avant le retour du pinceau
  sur la diagonale opposée. La largeur règle l’étendue du dépôt d’encre. À pression nulle,
  elle ne change pas le rendu. Crayon Conté dépose deux couleurs sur un papier gris.
  Le réglage de chaque niveau tient compte du relief. Le premier plan recouvre en partie
  la couleur d’arrière-plan. À relief nul, seuls les tons de l’image et les deux couleurs
  choisies déterminent le dépôt.
  Fusain et Crayon de couleur déposent le pigment le long des diagonales et laissent le papier
  apparent dans les aplats. Dans Fusain, la balance déplace le seuil du noir et le détail règle
  la plage de gris entre les deux couleurs. Dans Crayon de couleur, la luminosité du papier va
  du noir au blanc. À pression nulle, seul le papier reste visible. En 16 et 32 bits, les deux
  filtres conservent les nuances du pigment entre les niveaux 8 bits.
  Le filtre Tampon renforce le côté sombre des contours
  et élimine les points isolés. Le lissage arrondit les traits avant l’application des couleurs
  de premier plan et d’arrière-plan.
  Les huit directions de lumière de Plâtre et de Bas-relief tiennent compte de la position dans le
  document. Dans Plâtre, le lissage modifie la silhouette et la lumière suit le biseau de son
  contour. Dans Bas-relief, le détail règle la finesse des pentes et le lissage adoucit leur
  éclairage. Sur les petites images, chaque axe de l’éclairage couvre au moins 256 pixels.
  Imagine relit aussi la direction de Bas-relief des anciens PSD et PSB créés avec Imagine.
  Après modification d’un filtre dynamique, le rendu peut différer de celui de Photoshop, surtout
  sur les textures fines et les contours très contrastés.
  Découpage suit les contours à chaque niveau de gris, puis calcule la couleur moyenne de
  chaque forme. Augmenter la simplicité des contours espace les sommets et supprime les
  petits contours. Augmenter la fidélité des contours conserve davantage d’angles.
- La Galerie de filtres s'ouvre en RVB et en niveaux de gris 8 bits, ou sur un masque. Ailleurs, activez les groupes de
  la galerie dans les Préférences pour ouvrir un effet seul depuis le menu Filtre. Une action enregistrée joue aussi un
  effet seul dans ces modes.
- Dans les fichiers PSD et PSB, Négatif, Niveaux, Courbes et Teinte/Saturation restent modifiables
  et se recalculent quand le contenu de l'objet change. Tons foncés/Tons clairs conserve aussi les valeurs
  personnalisées, y compris les rayons, la correction colorimétrique et l’écrêtage.
- Quand Imagine ne reconnaît pas un filtre dynamique PSD, son contenu est conservé dans le fichier
  Imagine pour le prochain export PSD. L’effet lui-même reste non modifiable.
- Filtre › Fluidité (`Ctrl+Maj+X`), dans un espace qui couvre la fenêtre : déformation avant, reconstruction, lissage, tourbillon horaire et antihoraire, contraction, dilatation, décalage à gauche, masques de blocage (au pinceau ou au lasso, `L`) et de libération, options du masque, maillage visible, enregistré et rechargé, arrière-plan (calculs de PhotoCraft).
  `P` montre l'aperçu, `[` et `]` changent la taille, Échap pendant un trait n'annule que ce trait
- Filtre › Grand-angle adaptatif (`Alt+Maj+Ctrl+A`) : des contraintes tracées sur l'image (Maj pour horizontale ou
  verticale) redressent les lignes qu'un objectif fisheye, grand-angle ou sphérique courbe ; focale d'après l'EXIF du
  fichier, échelle, liste des contraintes, annulation dans l'espace de travail
- Filtre › Filtre de développement RAW (`Maj+Ctrl+A`) : le développement Camera Raw de PhotoCraft sur le calque —
  Lumière (Auto), Couleur, Effets (texture, clarté, correction du voile, vignetage, grain), Courbe, Mélangeur de
  couleurs, Étalonnage des couleurs, Détails (netteté, réduction du bruit) et Étalonnage, avec aperçu et histogramme,
  Avant, annulation et fichiers de paramètres Camera Raw `.xmp`. La loupe et la main gardent le cadrage entre
  Avant et Après. À 100 %, le détail se calcule en arrière-plan jusqu’à 64 Mipixels. Glisser sur les cinq zones de
  l’histogramme règle la lumière. Les triangles montrent en bleu les ombres écrêtées et en rouge les hautes
  lumières écrêtées. Le menu contextuel propose les mesures RVB ou Lab, le vectorscope et le détachement du panneau.
- Filtre › Point de fuite (`Ctrl+Alt+V`) : plans en perspective tracés sur l'image (grille bleue, jaune ou rouge),
  plans perpendiculaires détachés de leurs bords, l'image du presse-papiers collée sur un plan dans ses proportions
  réelles, duplication en perspective avec l'outil Tampon, résultat sur le calque ou sur un nouveau calque
- Point de fuite : avec une sélection, seuls ses pixels changent, dans l'aperçu aussi.
- **Correction de l’objectif** est indisponible en RVB 32 bits, CMJN, Lab et Multicouche.
  Un filtre dynamique déjà appliqué continue de produire son effet. Le traitement par lots ignore
  les fichiers incompatibles et les signale dans son compte rendu.
- Filtre › Correction de l'objectif (`Ctrl+Maj+R`) : outils Suppression de la déformation, Redressement, Déplacement de la grille ; déformation, aberration chromatique, vignetage, perspective, angle, échelle, mise à l'échelle auto, modes de contour, profils d'objectif génériques (modèle de PhotoCraft).
  Les données EXIF indiquent l’appareil et l’objectif. La focale équivalente 24 × 36, ou la focale réelle
  si elle manque, sélectionne le profil générique. « Choisir un profil d’objectif » charge un profil
  `.lcp` rectilinéaire ou fisheye. Sélectionnez plusieurs fichiers pour les comparer. Filtrez les
  16 derniers profils locaux par fabricant, boîtier et objectif. La correction tient compte de la
  focale, de l’ouverture et de la distance du sujet si les EXIF et le profil les indiquent.
  **Rechercher en ligne** télécharge le catalogue de [Lensfun](https://lensfun.github.io/) depuis GitHub.
  La recherche par fabricant, objectif ou monture se fait sur cet ordinateur. La photo et ses données
  EXIF restent locales. Les profils rectilinéaires du catalogue restent disponibles hors connexion.
  Utilisez **Actualiser le catalogue** pour récupérer les mises à jour.
  Sous Personnalisé, réglez l’angle au cadran ou au clavier. Le menu Paramètres enregistre et
  charge les réglages au format JSON avec le profil LCP ou Lensfun, réévalué pour chaque photo.
  Sur un objet dynamique, double-cliquez sur le filtre pour le modifier. Les actions et les fichiers
  Imagine conservent une copie du profil qui reste utilisable si vous déplacez le fichier LCP.
- Filtre › Rendu › Flamme, Cadre photo et Arbre (rendus de PhotoCraft), avec le même aperçu zoomable que les autres filtres
- Un dossier de modules externes ou un profil sur un partage réseau éteint ne bloque plus la fenêtre ; il se charge dès qu'il répond.
- Modules externes WebAssembly (filtres), avec l'interface de PhotoCraft (ABI v1 : le même `.wasm` marche dans les
  deux), exécutés dans un bac à sable (interpréteur WAMR : aucun import, budgets d'instructions, de mémoire et de
  temps) : Filtre › Modules externes, Modules externes › Gérer les modules
  externes… (installer, activer, désinstaller), boîte
  construite d'après le manifeste avec aperçu navigable et séparateur avant/après, Edition › Préférences › Modules externes › Dossier de
  modules externes supplémentaires. Voir [docs/plugins.fr.md](plugins.fr.md)
- Filtres Filter Factory : les formules des filtres `.8bf` produits par Filter Factory d'Adobe (jamais leur code) et
  des fichiers de réglages `.afs`, interprétées comme Filter Factory 3.0.4 ; un sous-menu de Filtre par catégorie,
  comme dans Photoshop. Voir [docs/plugins.fr.md](plugins.fr.md#filtres-filter-factory)
- Le module [Retouche beauté](../examples/plugins/beauty-retouch-c) corrige le teint, les rougeurs et les brillances sur une copie du calque : lissage fin, moyen et large, masque de peau réglable et affichable.
  Les onglets **Lissage**, **Teint** et **Masque** partagent le réglage **Affichage**. Quatre préréglages sont disponibles, **Naturel**, **Gros plan**, **Rougeurs** et **Brillances**.

## Texte

- Dans le panneau Calques, glissez un effet, ou l'icône fx pour tous les effets, sur un autre calque. Alt les copie.
- Glissez un filtre dynamique pour changer son ordre, ou sur un autre objet dynamique.
- Ctrl + clic sur Nouveau calque crée le calque sous le calque actif. Ctrl + Alt + Maj + N le crée sans ouvrir de boîte.
- Un clic sur le cadenas d'un calque ôte ses verrous.
- Dans Propriétés, la largeur, la hauteur et la position d'un calque acceptent un pourcentage.
- Maj + clic droit sur l'image avec un outil de peinture : ses modes de fusion ou sa gamme de tons, et « Modifier la forme… ». La Gomme en Carré montre ses trois modes au clic droit.
- Alt + glisser du bouton droit : Préférences › Outils choisit si le mouvement vertical règle la dureté, l'opacité ou rien.
- Barre d'outils : chaque case garde son dernier outil d'un lancement à l'autre ; Alt + clic passe au suivant. « … » reprend le dernier outil supplémentaire ; un clic droit en donne la liste.
- Affichage › Afficher : les éléments absents du document sont grisés.
- Enregistrer une copie n'offre que les types de fichier qui prennent le mode et la profondeur du document.
- Les exportations commencent dans le dossier de la dernière réussie ; chaque document retient son dossier d'enregistrement pendant la session.
- Exporter sous : dix tailles au plus, retenues d'une fois à l'autre ; plusieurs tailles ne remplacent jamais un fichier du dossier.
- Adapter l'image : 0 laisse un côté libre.
- Correction de l'objectif par lots : une image en niveaux de gris 8 bits est écrite en RVB.
- Enregistrer sous, Enregistrer une copie et les composants d'image gardent l'extension telle qu'elle est tapée (« Foo.PNG »).
- Ouvrir un fichier déjà ouvert montre son onglet. Fichier › Ouvrir en tant que en ouvre une seconde copie.
- Texte : deux clics choisissent le mot, trois la ligne, quatre le paragraphe, cinq tout le texte.
- Double-cliquer sur un texte avec un autre outil ouvre la saisie ; l'outil d'avant revient quand elle est validée ou annulée.
- Les champs X, Y, L et H de la transformation et les boîtes des repères acceptent une unité (« 2 cm », « 1 in », « 300 px ») ; celles des repères, aussi un pourcentage de l'image.
- Ctrl déplace un repère avec les outils dont Ctrl donne l'outil Déplacement, pas avec les plumes, les formes, le recadrage ni les tranches.
- Masquer les extras cache aussi les poignées de l'outil Déplacement.
- Le cadre de recadrage s'aimante par ses bords et son centre ; un coin tordu s'aimante aux repères.
- Maj retient un point d'ancrage sur 45°.
- La règle suit l'image quand vous la faites pivoter, la retournez, la recadrez ou changez la zone de travail. **Taille de l'image** et **Redresser** l'effacent ; Annuler la rend.
- Outil Déplacement : une flèche déplace le calque d'un pixel d'écran, soit 2 pixels de l'image à 50 %. Maj + flèche le déplace toujours de 10 pixels.
- Ctrl + clic droit sur l'image liste les calques sous le pointeur, avec tous les outils.
- Dans une boîte de réglage ou de filtre, les raccourcis de zoom, **Couleurs d'épreuve** et **Couleurs non imprimables** agissent sur l'image.
- Correction de l'objectif par lots : une image RVB ou en niveaux de gris 16 bits reste en 16 bits (sauf en JPEG).
- Raccourcis clavier : une touche déjà utilisée attend d'être acceptée, et la boîte dit quelle commande la perdra.
- Résumer… écrit les touches dans l'ordre Alt, Maj, Ctrl.
- Traitement par lots : avec la priorité sur « Ouvrir », seule une étape « Ouvrir » de l'action ouvre les fichiers ; changer de source remet ses options à zéro.
- Créer un droplet ne propose plus le fichier de la fois précédente ; son journal d'erreurs ne peut pas l'écraser.
- Informations porte le nom du document sans son extension.
- Les préférences d'espace de travail ont leurs infobulles.
- Une ligne justifiée peut se serrer jusqu'aux espacements minimum de la boîte **Justification** pour prendre un mot de plus, et s'étirer jusqu'au maximum des mots, puis des lettres.
- Barre d'options : dans un champ, Entrée valide et Échap remet la valeur d'avant ; les deux rendent le clavier à l'image. Avec le Pinceau, Entrée sur l'image va au champ Opacité.
- Pinceau mélangeur : aérographe, angle de la forme et pression pour la taille dans la barre d'options.
- Rotation de l'affichage : un cadran donne l'angle à la souris.
- Sélecteur de couleurs ouvert : cliquez ou glissez sur l'image ou à côté pour prélever une couleur.
- Pot de peinture : Maj + clic à côté de l'image donne la couleur de premier plan à la zone de travail.
- Nouvel outil prédéfini avec le Pinceau : Imagine propose d'abord une forme prédéfinie.
- **Sélectionner et masquer** part de la sélection quand il y en a une, même si un masque de fusion est ciblé.
- **Fusionner les calques visibles**, sans arrière-plan, garde le nom et la place du calque actif.
- **Niveaux de gris** utilise la simulation des **Couleurs** pour les tons perdus d'un document RVB 8 bits.
- Pendant la saisie d'un texte, le menu **Image** ne garde que **Taille de la zone de travail**.
- Les commandes d'images des **calques vidéo** sont grisées tant qu'elles n'ont rien à faire.
- **Transformation manuelle** : la boîte déplacée et ses poignées d'échelle s'aimantent aux repères, à la grille, aux calques et aux bords du document ; maintenez Ctrl pour l'empêcher. Un clic droit sur L ou H choisit leur unité ; X et Y suivent celle des règles.
- **Inclinaison** : un coin glisse le long d'un seul bord ; avec Alt, le coin opposé part en sens inverse.
- **Repères** : les boîtes de dialogue s'affichent dans l'unité des règles. Nouvelle disposition de repères peut s'appliquer aux plans de travail sélectionnés.
- **Sélections en Taille fixe** : tapez une longueur avec son unité, comme « 2 cm ».
- **Barre d'espace pendant un tracé** : déplace tout le cadre, qui s'aimante par ses bords et son centre.
- **Navigation** : Page haut et Page bas défilent d'un écran (Ctrl : de côté ; Maj : 10 points) ; Origine et Fin vont aux coins de l'image. Maj + molette, quand elle zoome, passe au palier suivant ; Ctrl + Maj + molette défile d'une page de côté.
- **Tracés** : glissez une ligne sur un bouton du bas du panneau pour récupérer le tracé comme sélection, le copier ou le supprimer.
- **Texte** : un clic sur une ligne du panneau Calques valide la saisie.
- **Enregistrement** : changer seulement la sélection ne marque plus le document comme modifié.
- Sans sélection, Édition › Remplir prend aussi les pixels du calque situés hors de la zone de travail. Sur un plan de travail, le remplissage s'arrête à son bord, motifs par script compris.
- Remplir avec l'historique rend aussi la transparence de la source : là où elle était vide, le calque s'efface.
- Pendant la boîte Remplir, la Pipette est montrée et un clic dans l'image prélève la couleur ; l'outil choisi revient à la fermeture.
- Panneau Calques : avec Ctrl, le pointeur devient une main au-dessus d'une vignette qui se charge en sélection, avec +, − ou × selon Maj et Alt.
- Un nouveau calque de remplissage ouvre le panneau Propriétés.
- Panneau Compositions de calques : un double-clic sur le nom le change sur place, à côté il ouvre les options.
- Outil Pièce : un clic droit dans la sélection propose de la réparer avec le motif, ou de l'utiliser comme source ou comme destination.
- Baguette magique : un clic droit donne les tailles d'échantillon, les modes de sélection, **Étendre** et **Généraliser**.
- **Affichage › Nouveau repère** accepte un calcul, par exemple `100% / 3`, `100% - 50px` ou `1in + 2`. Un nombre sans unité ajouté ou retiré prend l'unité du premier.
- Pinceau et Crayon : tenez la touche à gauche du 1 pour effacer avec la forme de l'outil.
- Panneau Formes : glissez les formes et les dossiers pour les ranger ; plusieurs formes choisies vont ensemble.
- Barre d'outils : double-cliquez sur une case pour ouvrir la liste de ses outils.
- Sélecteur d'outils prédéfinis : un clic applique et le laisse ouvert, un double-clic le ferme ; les flèches passent d'un outil à l'autre, le clic droit ouvre le menu de la ligne.
- Barre d'options : glissez sur le signe d'angle pour tourner la forme.
- Sélecteur de couleurs : « Couleurs Web uniquement » est retenu, et le carré ne montre que ces couleurs.
- Définir une forme prédéfinie suit le profil RVB du document.
- Actions : « Ouvrir » s'enregistre avec son fichier, et se lit et s'écrit en .atn ; Dernier filtre s'enregistre comme le filtre repris ; renommer une action suit dans celles qui l'appellent.
- Traitement par lots : avec la priorité sur « Ouvrir », le fichier s'ouvre à l'étape Ouvrir ; avec la priorité sur « Enregistrer sous », l'image écrite est celle de l'étape d'enregistrement, et rien n'est écrit sans cette étape. Un droplet emporte les actions appelées.
- La résolution est lue dans les métadonnées des JPEG, PNG et WebP, et gardée dans les WebP et les JPEG CMJN.
- Un WebP en gris garde ses tons ; un DPX ou un Cineon prévient quand il perd des bits.
- Couleurs et Format d'épreuve chargent un profil ICC.
- Une extension ajoutée au nom ne remplace plus un fichier sans question.
- Un sous-menu sans commande disponible est grisé.
- En Multicouche, onze filtres de plus passent sur toutes les encres, de même que Ton et Contraste automatiques.
- **Estampage** accepte un angle de −360 à 360. **Moyenne** calcule celle des encres en CMJN et des couches en Lab.
- **Correction de l'objectif** traite tout le calque de pixels, même avec une sélection.
- **Styles** : un style sans effet montre une vignette blanche barrée de rouge ; le style par défaut remet la fusion à la normale.
- Un **SVG** en pouces, centimètres, millimètres, points ou picas s'ouvre à sa taille, à 72 pixels par pouce.
- **Mémoriser la sélection** propose les couches existantes, puis Nouvelle. **Récupérer la sélection** s'ouvre sur le mode Masque s'il est actif.
- **Point zéro des règles** : faites glisser le coin des règles. Les règles, la grille et le panneau Informations comptent à partir de lui.
  Maj l'aimante aux graduations, Ctrl suspend le magnétisme, un double-clic sur le coin le remet en haut à gauche. Le document le garde.
- **Grille de pixels** : Préférences › Outils › « Aligner les outils vectoriels et les transformations sur la grille de pixels » (cochée au
  départ) place sur des pixels entiers les points de Plume et de Trait, les formes tracées et la transformation d'une forme ou d'un tracé.
- **Polices récentes** : les dernières polices choisies viennent en tête du menu. Préférences › Texte règle leur nombre (10 au départ).
- **Recherche de police** : tapez quelques lettres de la famille et du style (`gras deja`), dans n'importe quel ordre.
  La liste montre chaque style trouvé ; **Entrée** prend le premier.
- **Transformation manuelle** : les repères commentés montrent sur quoi la boîte ou la poignée s'aimante.
- **Disposition de repères** : une valeur en % se calcule sur chaque plan de travail choisi.
- **Recadrage de perspective** : en traçant le cadre, Maj donne un carré et Alt part du centre.
- **Historique** : faites glisser un état ou un instantané sur la corbeille pour le supprimer.
- **Zoom** : à la molette ou au pincement hors de l'image, l'image reste en vue.
- **Sélecteur de couleurs** : ouvert depuis une boîte, il y montre la couleur essayée ; Annuler rend celle d'avant. Un code hexadécimal se
  colle avec ou sans #.
- **Importer des formes** accepte aussi une image : ses parties sombres deviennent une pointe à son nom.
- **Raccourcis clavier**, Outils : les touches de taille, de dureté et de forme prédéfinie se changent.
- Panneau **Outils prédéfinis** : colonnes quand il est large ; Texte seulement, Petite liste ou Grande liste.
- **Convertir en profil** demande s'il faut pixelliser les objets dynamiques quand l'un d'eux est visible au premier niveau et que
  « Aplatir l'image » n'est pas cochée. Une action rejouée ne demande rien.
- **Masquer la vidéo modifiée** vide un calque vidéo sans métrage ; sa peinture revient quand on l'affiche à nouveau.
- Supprimer une composition de calques demande confirmation ; « Ne plus afficher » passe la question les fois suivantes.
- Un fichier d'actions ou de préréglages illisible n'est jamais écrasé : l'original est gardé dans le dossier `Unreadable` des
  données d'Imagine, et un message le signale.
- Les données EXIF et GPS d'une photo restent dans les fichiers JPEG, PNG, WebP, TIFF, JPEG XL, JPEG 2000, AVIF, PSD et `.imagine`
  enregistrés. **Enregistrer pour le web** ne les écrit qu'avec Toutes les métadonnées.
- **Préférences › Gestion des fichiers** choisit l'extension en minuscules ou en majuscules.
- **Taille de l'image** : avec le rééchantillonnage, changer la résolution garde la taille d'impression quand l'unité est physique.
- Un traitement par lots qui écrit ses fichiers passe les étapes Exporter sous.
- Style de calque : sur les pages Ombre portée, Ombre interne, Satin et Incrustation en dégradé, un glisser dans l'image déplace
  l'effet. Réinitialiser l'alignement remet le dégradé à sa place.
- Panneau Calques : un calque masqué montre une case vide à la place de l'œil ; le cadenas est plein quand tout est verrouillé, au
  trait sinon ; un calque de forme porte un signe sur sa vignette.
- Un calque glissé d'un plan de travail à un autre dans le panneau garde sa place par rapport au plan.
- Dupliquer plusieurs calques pose chaque copie au-dessus de son original, même dans des groupes différents.
- L'outil Déplacement tient compte de la densité et du contour progressif du masque pour choisir un calque dans l'image.
- Courbes : Ctrl + clic dans l'image pose un point sur la courbe à la valeur cliquée.
- Un réglage choisi avec Alt s'ouvre avec les valeurs de son dernier OK, jusqu'à la fermeture d'Imagine.
- Lasso polygonal : un contour qui sort de l'image garde sa partie extérieure. Elle reparaît quand on déplace la sélection.
- Recadrage de perspective : dès le deuxième coin cliqué, le cadre suit le pointeur avec sa grille.
- Plume : **Annuler** après la fin d'un tracé le rend à la Plume, qui le continue. Les annulations suivantes ôtent ses points un à
  un.
- Outils de forme en mode **Tracé** : **Créer : Sélection…**, **Masque** ou **Forme** à partir du tracé.
- Un repère garde la couleur choisie dans les préférences au moment de sa création.
- Un clic avec un outil Masque de texte sur un calque de texte modifie ce texte. Avec Maj, il commence un masque.
- **Echelle basée sur le contenu** rouvre avec ses derniers réglages, jusqu'à la fermeture d'Imagine.
- **Halo**, **Fibres** et **Cisaillement** rouvrent avec le centre, le motif et la courbe du dernier passage.
- Les étapes **Flamme** des fichiers `.atn` se lisent et s'exécutent.
- **Vibrance** : Réinitialiser revient d'abord aux réglages de départ, puis aux valeurs par défaut.
- Une nouvelle couche de ton direct se place avant les couches alpha et devient la couche active.
- **Rechercher**, champ vide, montre les huit dernières commandes utilisées.
- **Informations** a des pages Audio et Vidéo modifiables. Une valeur fausse empêche OK.
- **Image › Dupliquer** : « Calques fusionnés seulement » garde la transparence. Avec Alt, la copie se fait sans boîte.
- **Antipoussière** garde la transparence, et les pixels transparents ne comptent pas comme voisins.
- **Correspondance de la couleur** : la Luminance réglée seule garde la teinte des couleurs, en RVB 8 bits.
- **Peinture à l'huile** : l'Échelle ne change que la grosseur du relief.
- Antipoussière, Médiane, Halo, Peinture à l'huile, NTSC, TSL/TSI et Extrusion sont grisés dans les modes et les profondeurs que
  Photoshop refuse. Un masque ou une couche alpha les prend toujours.
- Un fichier **PFM** contient la lumière linéaire. Il n'a pas de transparence : une image en couleurs se pose sur du blanc.
- **Supprimer l'espace de travail** propose aussi les espaces prédéfinis ; **Préférences** les rétablit.
- Compositions de calques : appliquer une composition qui retient la visibilité masque les calques ajoutés depuis sa capture.
  Mettre à jour la composition les y fait entrer.
- Style de calque : l'Arrière-plan ne prend pas de style. Le convertir d'abord en calque.
- Incrustation en dégradé : le dégradé garde ses points médians et sa transparence ; « Gris, blanc » est en tête de la liste.
- Incrustation de motif : le menu à côté du motif permet d'en créer, de le renommer, de le supprimer, de l'importer, de
  l'exporter, de remettre les motifs par défaut et de changer la vue de la liste.
- Exporter un calque d'un masque d'écrêtage exporte la base et tous les calques écrêtés.
- En mode Masque, la ligne du calque actif prend la couleur du masque dans le panneau Calques.
- Tons foncés/Tons clairs, Remplacement de couleur, Correspondance de la couleur et Tons HDR s'ouvrent aussi à leurs derniers
  réglages avec Alt.
- Les **Informations** (XMP) d'un document restent aussi dans les fichiers JPEG XL, JPEG 2000 et AVIF.
- **Paramètres RAW par défaut** : tout profil installé peut servir de sortie, même CMJN, avec un mode de rendu. Le numéro de série
  d'un DNG est reconnu.
- **Outils prédéfinis** : le menu du panneau liste les ensembles présents dans leur dossier. Un outil prédéfini fourni avec Imagine
  remet d'abord l'outil à ses réglages de départ.
- L'étiquette imprimée est le titre de l'onglet. **Ouvrir sous** nomme le format refusé.
- Fichiers `.atn` : les étapes Désentrelacement et TSL/TSI se lisent et s'écrivent.
- **Créer un droplet** sous Linux : le lanceur fonctionne aussi pour Imagine en AppImage ou en Flatpak.
- **Générer › Images** écrit 4 096 fichiers au plus en une fois.
- Lasso polygonal : la partie hors de l'image compte aussi quand vous ajoutez, retirez ou croisez une sélection.
- Conversion de point : glissez un segment pour le déplacer. Alt + clic choisit son sous-tracé, Alt + glisser le copie.
- Recadrage de perspective : **L** et **H** acceptent une unité, et **Résolution** fixe celle du résultat.
- Une proportion choisie quand le cadre vient d'une sélection donne le plus grand cadre centré dans l'image.
- **Césure…** (menu du panneau Paragraphe) active la césure et montre ses réglages en direct pendant la saisie.
- Texte › Déformer le texte s'applique à tous les calques de texte choisis. Un calque verrouillé en position l'empêche.
- Panneau Glyphes : la police choisie va au calque de texte ou à l'outil Texte.
- Styles de caractères : **Renommer le style** (menu du panneau) change le nom dans la liste.
- En mode Multicouche, un texte s'imprime dans les encres visées et devient la sélection.
- Un fichier vidéo ouvert comme calque commence à la tête de lecture. Avant ce début, le calque est vide et ne se peint pas.
- Aligner sur (engrenage de l'outil Déplacement, ou Propriétés) aligne les calques entre eux ou sur le canevas. Les actions et les
  fichiers `.atn` gardent ce choix.
- Comparer avec l'original : la barre des tâches contextuelle propose les vues et Terminé. Après un changement de mode ou de bits,
  seul l'original est montré.
- Le journal des mesures montre une colonne par point de données choisi.
- Styles de calque : Modifier le contour… ouvre l'éditeur de contour, qui charge et enregistre des fichiers `.shc`.
- Les boutons de répartition de l'outil Déplacement s'enregistrent dans les actions.
- Comparer avec l'original mêle les pixels transparents au damier comme le canevas ; le panneau Propriétés attend, et un appui
  dans le panneau Calques finit la comparaison.
- Version précédente suit une copie enregistrée sur le fichier du document.
- L'onglet ne nomme plus l'épreuve pendant un recadrage.
- Un **objet dynamique** dont le contenu a un autre profil est converti au profil du document.
- Plusieurs **photos RAW** ouvertes ensemble partagent une fenêtre Camera Raw, avec un film fixe. Une retouche passe à toutes les
  photos choisies. On peut synchroniser, copier et coller les réglages, donner des notes et des étiquettes, trier, filtrer, et
  enregistrer la série dans un dossier sans jamais remplacer un fichier. **Terminé** garde les réglages dans des fichiers `.xmp`,
  sauf ceux d'un DNG.
- Les actions `.atn` jouent les étapes **Traitement par lots** et **Recadrage de perspective**. Avec sa boîte activée, le
  recadrage attend Entrée ; Échap arrête l'action.
- Une modification des **Informations** est une étape d'historique. Les métadonnées compressées d'un JPEG XL sont lues.
- Dans les **Préférences**, une valeur hors plage est remplacée par la plus proche, avec une alerte. **Convertir en cadre**
  accepte un pourcentage de la taille du calque.
- **Masque vectoriel** : la commande Appliquer le masque vectoriel l'intègre aux pixels du calque, densité et contour progressif
  compris. On l'atteint par un raccourci à définir.
- **Panneau Motifs** : « Nouveau motif… » crée un motif de l'image et le place après celui qui est choisi. Un double-clic sur un
  motif le renomme.
- **Déplacement** : si un calque choisi, un calque lié ou un calque du groupe a sa position verrouillée, rien ne bouge et un
  message le dit.
- **Calques de réglage** : ceux que le mode de couleur ne permet pas sont grisés, dont Teinte/Saturation en niveaux de gris.
- **Panneau Pinceaux** : une vue en grille montre les formes en vignettes de taille réglable ; la vue choisie est retenue.
- **Vibrance** : le menu de Propriétés propose Sélection automatique du paramètre et Réinitialiser.
- **Doigt** : sous 100 % d'Intensité, les touches qui se chevauchent n'entraînent plus la couleur trop loin.
- **Filtres** : huit filtres de plus, dont Flou directionnel, Tourbillon et Halo, remplacent une valeur hors plage par la plus
  proche et le disent. Une image de Dispersion doit être en 8 bits par couche.
- **Fichiers TIFF** : l'échelle de mesure du document est gardée.
- **Changement de mode conditionnel** rouvre avec les derniers réglages utilisés.
- **Médiane** prend la médiane d'un carré, coins compris, comme Antipoussière.
- **Ensembles de données** : la table se trie par nom, valeur ou calque et abrège les textes et les chemins.
- **Recadrage de perspective** : si le cadre n'est pas un rectangle, les formes, les remplissages et les textes deviennent des
  pixels. Sinon, ils restent modifiables.
- Un texte agrandi par Transformation manuelle est redessiné net, dans l'aperçu comme après validation. Si sa police manque, ses
  pixels sont transformés jusqu'à **Texte › Mettre à jour tous les calques de texte**.
- Les **tabulations** d'un texte s'arrêtent tous les demi-pouces. Un ancien fichier garde son écart.
- Boîte **Césure** : une limite qui diffère d'un paragraphe à l'autre reste vide, et seules celles que vous changez sont écrites.
- Barre d'options : un clic droit sur l'épaisseur du contour, le rayon des angles ou la taille fixe du Recadrage propose les
  unités. La longueur ne change pas. Le rayon va jusqu'à 150 000 px.
- **Comparer avec l'original** : après un clic sur la ligne, les flèches la déplacent de 1 %, Maj + flèches ou Page de 10 %, Début
  et Fin aux bords. L'original suit l'épreuve, l'exposition 32 bits et les couches montrées ; ses styles et ses textes sont
  refaits à la nouvelle taille. Les panneaux de retouche attendent la fin.
- **Magnétisme** et ses cibles sont propres à chaque document. Au lancement suivant, Extras, Grille de pixels, Comptage,
  Annotations et Magnétisme restent décochés s'ils l'étaient.
- **Fenêtre › Disposition** garde le zoom et le centre de chaque vue. **Défilement de toutes les fenêtres** déplace les vues
  montrées du même nombre de pixels de l'image.
- Avec plusieurs groupes de **Comptage**, la barre d'options montre les marques visibles, puis celles du groupe actif entre
  parenthèses.
- **Affichage › Aperçu du motif** est propre à chaque document ; un nouveau document prend le réglage du document courant.
- **Décontamination des couleurs** demande un masque de fusion activé. **Déformation** est grisée pour un calque lié à
  l'arrière-plan.
- Panneau **Dégradés** : la commande **Dégradés hérités** ajoute les anciens dégradés en onze sous-groupes. Les sélecteurs de
  l'outil Dégradé, du calque de dégradé et de l'Incrustation en dégradé ont une roue dentée, un bouton **Nouveau** et cinq vues.
- **Teinte/Saturation** : sept pastilles choisissent la plage de couleurs.
- **Gomme magique**, calque Lab ou CMJN 8 bits : la **Tolérance** se compare sur les couches du document.
- **Crayon** en 32 bits : la pointe est un peu plus petite ; aux tailles 2 et 4, il ne peint rien.
- Après un changement d'outil, Maj + clic commence un nouveau trait au lieu de relier le dernier.
- **Maj + Entrée** dans un texte : ce retour à la ligne est gardé dans les PSD.
- Plusieurs photos RAW : **G** passe en grille. Triez et filtrez par note, étiquette, date, type, appareil ou objectif.
  **Enregistrer les images** garde des préréglages et laisse choisir les métadonnées du JPEG, avec ou sans le lieu.
- **Paramètres RAW par défaut** : **Rendu de l'appareil photo** approche les couleurs et les tons du JPEG que l'appareil a mis
  dans le fichier RAW.
- Journal de l'historique **Détaillé** : chaque ligne donne aussi les réglages de la boîte.
- Forme avec **Aucun** comme fond : les incrustations de couleur, de dégradé ou de motif couvrent son contour.
- Panneau Calques : Entrée valide **Opacité** ou **Fond** et rend le clavier à l'image, Échap remet la valeur d'avant. Un nom trop
  long est abrégé au milieu.
- Avec l'outil **Déplacement**, un clic sur la ligne d'un plan de travail prend l'outil Plan de travail.
- Supprimer un calque depuis un menu demande confirmation. **Ne plus afficher** la retire ; **Préférences › Général** la remet.
- **Style de calque** : un nouveau satin part à 90°, 50 px de distance et 80 px de taille ; les lueurs partent en blanc.
- Un document avec des calques vidéo n'écrase plus son PSD, PSB ou TIFF : **Enregistrer** propose le format d'Imagine, qui garde
  toutes les images.
- Un fichier RAW dont les données du capteur sont illisibles s'ouvre avec l'aperçu mis par l'appareil photo.
- Les options d'une action disent si sa touche de fonction est déjà prise.
- Une image garde son centre quand la fenêtre, un panneau ou la disposition change la taille de sa vue. Cliquer dans un autre
  document ne déplace aucune image.
- Outil **Tranche** : le pointeur devient une croix quand le calque actif ou son groupe a **Tout verrouiller**.
- **Déformation**, grille personnalisée : de 1 à 50 lignes et colonnes. Une autre valeur est ramenée à la plus proche, avec une
  alerte.
- Après **Supprimer l'arrière-plan**, la barre des tâches contextuelle remplit l'arrière-plan d'une couleur, retouche le masque au
  pinceau et règle son affichage. Son menu l'inverse, le réinitialise, le charge comme sélection ou le désactive.
- Fichier › **Ouvrir sous** lit le format Photoshop Raw, après avoir demandé la taille, les couches et la profondeur.
- **Imprimer** propose des formats photo, carte postale et JIS, et un format Personnalisé.
- Préférences › Espace de travail › **Activer la barre d'options étroite** remplace les libellés longs par des icônes.
- Dans **Taille de l'image**, Alt+1 à Alt+8 choisissent la méthode de rééchantillonnage (pas Alt+3), et la résolution va jusqu'à
  30 000 ppp.
- Enregistrer par-dessus un fichier garde ses étiquettes et ses droits d'accès étendus, sous Linux et macOS.
- Changer la **Taille de la zone de travail** retire la sélection ; Annuler la rend.
- **Calques vers fichiers** refuse un document qui n'a qu'un arrière-plan, et un nom de fichier de plus de 255 octets.
- Les TIFF YCbCr sans compression JPEG et les OpenEXR à une seule couche s'ouvrent en RVB.
- Les règles bordent l'image : le centre de la vue et le zoom se comptent dans la place qu'elles laissent.
- La barre des tâches contextuelle épinglée retrouve sa place au lancement suivant.
- Le zoom de la barre d'état accepte un pourcentage ou un rapport, par exemple 1/3 ou 3:2. Hors des bornes, la valeur la plus
  proche est prise et une alerte le dit.
- **Redresser le calque** est grisé pour l'arrière-plan, un groupe, plusieurs calques ou un calque dont la position est
  verrouillée.
- Préférences › Outils › **Défilement au-delà des bords** : une image plus petite que la vue peut aussi être déplacée.
- Un clic droit sur l'onglet d'une fenêtre flottante ouvre le menu des onglets ; **Tout regrouper** y amène tous les documents.
- Édition › Transformation › **Déformation** marche sur un calque de texte : choisissez un style et son inflexion dans la barre
  d'options. Le texte reste modifiable.
- **L** et **H** du Recadrage se donnent aussi en colonnes (« 2 col »). La taille d'une colonne vient des préférences.
- Un PSD garde les réglages du style de paragraphe de base.
- Les espaces à la fin d'un texte de point ne décalent plus son alignement. Un texte centré ou aligné à droite qui finit par une
  espace se déplace donc un peu quand il est redessiné.
- `Ctrl+Alt+T` ouvre la transformation manuelle sur une copie du calque ou des pixels sélectionnés ; Échap retire la copie.
  `Ctrl+Alt+Maj+T` répète la dernière transformation sur une nouvelle copie.
- Avec plusieurs calques choisis, **Créer un masque d'écrêtage** les écrête sur le plus bas d'entre eux.
- Un calque verrouillé que vous tirez montre ses repères sans bouger ; un message explique le refus au relâchement.
- Appliquer un masque désactivé coupe quand même le calque.
- Une poignée au début de la **barre d'options** la détache et la pose où vous voulez dans la fenêtre ; lâchée sous la barre de
  menus, elle reprend sa place. Chaque espace de travail garde la sienne.
- **Remplir** en Couleurs indexées reste dans la table des couleurs : chaque pixel est rempli ou laissé. La boîte grise ce que les
  Couleurs indexées et le Bitmap refusent.
- Sur un ton direct ou une encre Multicouche, la couleur peinte ou remplie suit l'espace de gris des Couleurs.
- Le **Crayon** en Produit, en CMJN et en Lab 8 et 16 bits, multiplie les valeurs mêmes des couches.
- La **Gomme magique** en 32 bits distingue les valeurs au-delà du blanc.
- Le **Pinceau de réglage** refuse de peindre le masque d'un calque de réglage masqué.
- La **Flamme de bougie** du filtre Flamme dessine une flamme effilée par tracé.
- **Couleurs** peut désaturer l'affichage d'un pourcentage choisi ; l'image ne change pas.
- **Nouvelle disposition de repères** a une liste Couleur ; la couleur choisie devient celle des repères suivants.
- **Appliquer une image** et **Opérations** listent les documents ouverts de même taille et de même profondeur, dans leur ordre
  d'ouverture.
- **Enregistrer pour le Web** signale une tranche trop grande avant d'écrire le premier fichier.
- Un fichier dont le nom n'est pas de l'Unicode valable est refusé avec un message, à l'ouverture comme à l'enregistrement.
- Le menu du panneau **Glyphes** trie la grille par identifiant de glyphe (GID/CID) ou par Unicode, et efface les glyphes récents.
- Un texte vidé retrouve son contenu avec Échap ou un clic ailleurs. Ctrl + Entrée garde le calque vide, nommé « Calque N ».
- L'**espacement des mots** s'applique à chaque espace, même quand il y en a plusieurs de suite.
- Un clic du **Rectangle** ou de l'**Ellipse** dans la forme active n'ouvre pas la boîte de taille.
- Une image en mode **Bitmap** se recadre droite : Redresser et Rotation › Paramétrée sont grisés.
- Le **Lasso magnétique** suit l'image fusionnée quand le calque actif n'a pas de pixels à lui.
- **Flamme** : des flammes multiples le long d'un tracé en suivent les virages.
- **Comparer avec l'original** fonctionne aussi sur les états d'un historique enregistré, à partir de cette version.
- Le titre d'un document protégé par copyright commence par ©.
- **Exporter sous** garde des préréglages nommés, à enregistrer, renommer et supprimer.
- Les **Préférences** peuvent ouvrir en ACEScg les fichiers OpenEXR, au lieu de sRVB linéaire.
- À l'ouverture, Imagine signale une animation dont seule la première image est importée et un JPEG tronqué.
- Dans le panneau **Actions**, glissez une ligne pour la déplacer, la dupliquer ou la supprimer. Appliquer une composition de
  calques s'enregistre dans une action.
- Dans **Nouveau document**, l'orientation choisie tourne aussi les formats fournis.
- **Plans de travail vers fichiers** incorpore le profil de l'espace de travail quand le document n'en a pas.
- Pendant le choix d'une couleur, le texte, la forme ou l'arrêt de dégradé la montre aussitôt. Annuler rend l'image, OK fait une
  seule étape.
- Le **Sélecteur de couleurs** garde la teinte d'un noir ou d'un gris choisi en TSL.
- **Onde** a un curseur pour les générateurs, chaque longueur d'onde et chaque amplitude.
- Dans les boîtes de filtre, **Alt** + Réinitialiser rend les valeurs d'usine, et un nombre hors plage est ramené à la plus proche
  valeur permise, avec une alerte.
- **Isohélie**, **Seuil** et l'option Utiliser l'ancienne version de **Luminosité/Contraste** s'ouvrent toujours aux valeurs de
  départ.
- Un fichier **OpenEXR** qui déclare ses primaires (Rec. 2020, Display P3, ACES2065-1, ACEScg…) s'ouvre avec le profil linéaire
  correspondant, sans changer ses pixels.
- **Fusion HDR Pro** rouvre sa liste quand les images choisies n'ont pas la même taille.
- Un clic dans la sélection avec un outil de sélection, en mode Nouvelle sélection, la supprime, sauf avec le Lasso magnétique.
- Un cadre vide s'aligne par ses bords. Dans Tracés vers Illustrator, les tracés enregistrés viennent avant le tracé de travail.
- Le menu Texte > **Orientation** agit sur tous les calques de texte choisis.
- Le panneau **Styles de paragraphes** demande avant de supprimer un style.
- Glissez le long des yeux du panneau **Calques** pour afficher ou masquer plusieurs lignes d'un coup : chacune prend l'état de la
  première, en une seule étape d'historique.
- Échap pendant ce glisser rend à chaque ligne son état d'avant et ne laisse rien dans l'historique. De même dans le
  panneau **Couches**.
- Opacité et Fond : la valeur tapée s'applique avec Entrée ou Tab. Tab passe d'un champ à l'autre.
- Verrouiller les pixels d'un calque remplace le verrou de la transparence.
- Pendant un recadrage, un clic sur une ligne du panneau **Calques** valide le cadre et agit sur le calque à cette
  place.
- Le nom du plan de travail du calque actif est en gras.
- Glissez des filtres dynamiques sur un calque de pixels, de texte, de forme ou de remplissage : il devient un objet
  dynamique et les reçoit, en une seule étape. Avec Alt, ils sont copiés.
- Panneau **Compositions de calques** : trois marques à droite de chaque ligne disent si elle applique la visibilité, la
  position et l'apparence. Un clic en change une, un glisser la change sur plusieurs lignes.
- Un cadre fait d'un calque vide garde un contenu modifiable, à peindre plus tard.
- Avec **Alt** sur la ligne entre deux calques, le pointeur montre si le clic va écrêter le calque ou le libérer.
- Un plan de travail replié reçoit les nouveaux calques de réglage, de remplissage et les groupes quand il est actif.
- **Navigation** : la molette sur l'aperçu zoome autour du centre de la vue. Faites glisser le cadre pour déplacer la vue, ou
  cliquez ailleurs pour l'y centrer ; Échap annule le déplacement. Au clavier (Tab jusqu'à l'aperçu), les flèches déplacent la vue
  d'un dixième, de la moitié avec Maj ; Début centre le document, + et − changent le zoom.
- **Historique** : chaque état a l'icône de sa sorte d'étape. **Histogramme** : la vue compacte garde la source choisie.
- **Couches** : Récupérer la couche comme sélection marche aussi sur la composite et les couches de couleur ; faites glisser sur
  les yeux pour afficher ou masquer plusieurs couches.
- Le panneau **Informations** montre la ligne du dégradé en cours de tracé. Avec Maj, sa fin suit le pointeur sur l'angle à 45° le
  plus proche.
- **Pot de peinture** : un clic droit sur l'image ouvre ses modes.
- Les sélecteurs du premier plan et de l'arrière-plan s'ouvrent là où le dernier des deux s'est fermé.
- **Paramètres de forme** avertit quand la taille suit la pression et qu'aucun stylet n'a servi.
- **Effacer de l'historique** est grisé quand la source d'historique a une autre taille d'image.
- **Historique** : quand le pointeur est sur la liste, Suppr supprime la ligne choisie. Un clic droit sur un instantané
  propose Renommer. Un clic sur un autre état
  garde la couche ciblée et les yeux ouverts.
- **Onglets** : un clic du milieu ferme le document.
- **Barre d'options** : dans un champ cliqué, la molette avec Maj avance de dix pas.
- **Navigation** : l'aperçu se met à jour à la fin d'un trait. **Histogramme** : un compte sans cache reste quand vous
  choisissez un autre calque.
- **Enregistrer pour le Web** se rouvre sur le dernier onglet choisi. **Sélection d'objet** : si le calque actif est
  vide sous le clic, la barre d'état le dit.
- **Rogner et désincliner les photos** garde la photo entière et laisse de côté l'ombre du couvercle. L'aperçu de
  **Camera Raw** s'affiche d'abord à la taille de l'écran, puis en entier.
- **Renforcement**, **Plus net** et **Contours plus nets** s'arrêtent sur un calque vide, avec un message. Le **marqueur
  d'échelle** propose trois polices et des tailles fixes.
- Les **actions Photoshop** jouent aussi Tons foncés/Tons clairs, Peinture à l'huile, Correspondance de la couleur sans
  source, Recouvrement, Zone de mise au point, Sélectionner le ciel et Supprimer l'arrière-plan.
- Dans un document **CMJN**, une couleur choisie par ses encres est peinte avec ces encres. **Fond du tracé** garde
  aussi les valeurs CMJN ou Lab exactes.
- En **Aperçu du motif**, le Tampon de duplication et le Correcteur passent d'un bord de l'image à l'autre.
- Un clic droit sur l'onglet d'un panneau le ferme, ferme son groupe ou réduit sa colonne en icônes. Un clic droit sur
  l'icône d'un panneau réduit le ferme ou développe la colonne.
- Les flèches des poignées suivent l'affichage tourné ou en miroir.
- Un outil prédéfini de **Recadrage** donne sa proportion au cadre affiché. En plein écran, Échap revient au mode
  standard si aucun recadrage n'est en attente.
- **Ajouter un plan de travail** s'arrête quand vous changez d'outil.
- Avec l'outil **Déplacement**, le calque choisi dans l'image se montre dans le panneau Calques. Alt + clic droit
  n'ouvre son groupe que si « Développer le groupe de calques au clic » est coché.
- Un document s'ouvre au palier de zoom qui le montre en entier. **Taille écran** remplit ensuite la vue exactement.
- En Taille fixe, tapez une valeur avec son unité (`5 cm`) : le champ passe à cette unité.
- Le bouton des panneaux de la barre d'options de l'outil **Texte** affiche ou masque le panneau Caractère.
- **Exporter sous** en ICO accepte des images de 256 × 256 pixels au plus.
- Un fichier WebP s'enregistre comme il est venu : sans perte, ou à sa qualité estimée. Un autre document s'enregistre
  en WebP sans perte.
- Double-cliquez sur le nom d'une action pour le modifier sur place. Entrée ou Tab le valide, Échap l'abandonne.
- Dans **Camera Raw**, les curseurs de température, de teinte et du Mélangeur de couleurs montrent leurs couleurs. Une
  pointe de l'histogramme n'écrase plus le reste.
- **Calque de remplissage Motif** : si le calque actif est un calque de pixels vide, il devient le motif et garde son
  nom, son mode et son opacité, sauf ce que vous changez dans la boîte.
- **Tampon des calques visibles** : l'image va dans le calque actif s'il est vide, affiché, sans verrou, masque ni
  écrêtage ; sinon dans un nouveau calque.
- **Tampon des calques visibles** (Ctrl+Alt+Maj+E) fusionne une copie de tous les calques visibles. **Ctrl+Alt+E**
  fusionne une copie du calque actif dans le calque de pixels du dessous ou, si plusieurs calques sont sélectionnés,
  dans un nouveau calque. Les calques d'origine ne changent pas. Alt avec une commande Fusionner du menu Calque fait la
  même chose.
- Une icône de panneau fermée le reste au lancement suivant et dans l'espace de travail enregistré.
- Changer d'outil pendant un glisser abandonne ce geste. Un recadrage déjà en attente reprend son cadre d'avant le
  geste.
- **Correction du format des pixels** : l'étirement n'est qu'un aperçu. Une note le rappelle quand vous remettez la
  correction.
- Outil **Déplacement** avec la sélection automatique : un clic entre deux plans de travail désélectionne les calques.
- Dans l'historique, « Décalage » désigne un calque déplacé aux flèches, « Dupliquer » une copie de pixels par Alt +
  glisser.
- **Sélection d'objet**, sans « Échantillonner tous les calques » : un clic sur un groupe ou sur un calque d'une seule
  couleur sélectionne tout le document. Un clic à côté du seul objet d'un calque sélectionne tout sauf cet objet.
- **Sélection rapide** sur un groupe, sans « Échantillonner tous les calques » : elle ne prend que le disque de la
  pointe.
- En Multicouche, annuler l'entrée en mode Masque vise de nouveau l'encre d'avant. Ctrl+2 y garde le masque pour cible.
- Un filtre dynamique d'un PSD qu'Imagine ne sait pas calculer garde son effet. Tant qu'il est visible, les autres
  changements de la pile sont refusés ; supprimez-le d'abord.
- L'aperçu de la **Transformation manuelle** tient compte du mode de fusion du calque.
- Dans le panneau **Calques**, la case d'un cadre montre sa place en blanc dès qu'il a un contenu. La case du contenu
  indique s'il s'agit d'un objet dynamique, d'une forme ou d'une vidéo.
- **Recadrage** : Annuler et Valider apparaissent dans la barre d'options quand un cadre est en cours, ou quand valider
  supprimerait des pixels hors de l'image. Réinitialiser est grisé tant qu'il n'y a rien à défaire.
- **Recadrage** : un clic dans le panneau Calques valide le recadrage en cours, puis agit sur le calque visé.
- **Journal des mesures** : la largeur que vous donnez à une colonne reste jusqu'à la fermeture du panneau.
- Glisser sur le libellé d'un champ avec Alt : la valeur avance dix fois moins vite.
- **Sélection d'objet** : si le cadre tracé ne contient aucun objet, une alerte le dit ; cochez « Ne plus afficher »
  pour ne plus la voir.
- **Pipette** : continuez le glisser au-delà du bord de l'image, barres de défilement comprises, pour faire défiler la
  vue.
- **Créer une forme** : une taille hors des limites est ramenée à la plus proche, et une alerte donne la plage permise.
- **Pixels transparents verrouillés** : un pixel à demi transparent prend la couleur entière, et garde sa transparence.
- **Crayon** : dans un document Lab 8 ou 16 bits, une couleur choisie en Lab est peinte avec ses valeurs, même hors du
  sRVB.
- **Retirer** : Ctrl + Alt + glisser soustrait de la zone peinte.
- Pour enlever un arrêt de dégradé, tirez-le hors de la barre, vers le haut ou vers le bas.
- **Filtres dynamiques** : tant qu'un filtre qu'Imagine ne sait pas calculer est visible, son masque filtrant ne peut
  pas être modifié et la transformation de l'objet ne peut pas être réinitialisée. Transformer ou déformer l'objet garde
  l'effet. Une fois masqué, ce filtre ne peut plus être réactivé.
- **Fusion automatique des calques** : si les zones transparentes ne peuvent pas être remplies, rien ne change et un
  message dit pourquoi.
- **Sélecteur de couleurs** : sur l'image, la pipette suit la Taille et l'Échantillon de l'outil Pipette.
- **Filtre des calques** : « Effet » ne liste que les calques dont l'effet est activé ; « Incrustation » regroupe
  couleur, dégradé et motif. Une couleur unie avec un masque vectoriel compte comme une forme.
- Les boutons **Liste à puces** et **Liste numérotée** du panneau Paragraphe s'appliquent aux paragraphes sélectionnés.
  Cliquez de nouveau pour retirer la liste.
- **Déformation** : pour supprimer un fractionnement, choisissez d'abord un point où deux lignes se croisent, hors du
  bord.
- Avec plusieurs calques, un texte de paragraphe compte par sa boîte de texte dans le cadre de transformation.
- **Calque › Disposition** : les commandes sans effet sont grisées, par exemple En avant quand le calque du haut est
  choisi, ou toutes quand l'Arrière-plan l'est.
- **Panneau Calques** : Ctrl + clic sur l'icône d'un plan de travail l'ajoute aux calques choisis ou l'en retire. Sur le
  dossier d'un groupe, ce clic ne fait rien.
- **Affichage › Rotation de la vue vers la gauche** et **vers la droite** tournent la vue de 15° ; **Réinitialiser la
  vue** la redresse. L'image n'est pas modifiée.
- Le Recadrage et le Corps du texte lisent le point et la virgule comme marque décimale.
- **Copier un sous-tracé** : avec l'outil Ajout ou Suppression de point d'ancrage, faites glisser un point en maintenant
  Alt.
- **Plans de travail vers fichiers** : avec les zones de chevauchement, les calques placés hors des plans et visibles
  au-dessus d'un plan sont dans son fichier.
- **Couleurs indexées** : si vous changez la table et son entrée transparente, les pixels qu'elle cachait reviennent.
- Actions `.atn` : Rogner, Supprimer la frange, Mettre les effets à l'échelle, les verrous et les liens de calques, les
  compositions de calques, les modes d'empilement, les calques vidéo d'après un fichier, Diviser les couches et
  Fusionner la couche de ton direct se lisent, se jouent et s'écrivent.
- **Filtres dynamiques** : modifier ou retirer la déformation d'un objet garde aussi l'effet d'un filtre qu'Imagine ne
  sait pas calculer. Masqué, ce filtre peut être copié ou déplacé sur un autre calque.
- **Transformation manuelle** : dans un groupe d'écrêtage, l'aperçu tient compte des modes de fusion et des calques de
  réglage.
- **Couches** : annuler la suppression ou le déplacement d'une couche rend aussi la couche ciblée et les couches
  affichées.
- **Style de calque** : un nombre hors plage prend la valeur permise la plus proche, et une alerte le signale. Une
  opacité effacée garde sa valeur. L'opacité du fond se borne sans alerte.
- Éditeur de dégradé, type **Bruit** : rugosité, modèle de couleur, bornes de chaque composante, couleurs restreintes,
  transparence et Aléatoire. Les fichiers `.grd` gardent ces réglages. Les couleurs diffèrent de celles de Photoshop
  pour les mêmes réglages.
- En **Aperçu du motif**, un trait du Correcteur qui passe un bord se raccorde sans couture, déjà pendant le trait.
- En CMJN, un dégradé **Classique** garde les encres choisies dans le Sélecteur, même tramé, à plusieurs couleurs ou
  dans un autre mode que Normal.
- Au bout de la **barre d'options**, une loupe ouvre la recherche et un second bouton donne la liste des espaces de
  travail. Ils se cachent quand l'outil a besoin de la place.
- **Galerie d'effets de flou** : Grain, Gaussien et Uniforme gardent chacun leurs réglages tant que la boîte est
  ouverte.
- Pendant une **transformation manuelle**, vous pouvez encore régler le mode de fusion, l'opacité et le fond dans le
  panneau Calques, sauf sur une forme dynamique. Ces réglages restent si vous annulez la transformation. Les calques et
  l'historique attendent qu'elle soit validée ou annulée.
- **Affichage › Afficher › Contours du calque** encadre chaque calque choisi. Un groupe reçoit un cadre autour de son
  contenu visible.
- **Dimensions des formes** : après une saisie illisible, une alerte le dit et le champ garde le nombre par lequel elle
  commence, ou la valeur d'avant.
- **Nouveaux repères d'après la forme** figure aussi dans le menu contextuel de la Sélection de tracé. Il faut un calque
  de forme actif.
- **Outil Image** : le cadre prend l'image ou l'objet dynamique le plus haut sous lui, même s'il n'est pas actif. S'il
  n'y en a pas, il prend le calque de texte, de forme ou de remplissage actif.
- **Plumes en mode Forme** : L et H montrent la taille de la forme pendant que vous la tracez.
- **Déplacement** avec Sélection automatique : Maj + clic ajoute un calque aux calques choisis, ou l'en retire.
- Une liste à puces ou numérotée posée sur des calques de texte s'enregistre dans une action. À la lecture, elle
  s'applique aux calques de texte sélectionnés.
- Avec l'outil **Texte horizontal**, un cadre pointillé autour du curseur annonce un nouveau texte. Sans ce cadre, le
  clic reprend le texte sous le pointeur.
- Outil **Sélection directe** : maintenez Alt et faites glisser un segment pour déplacer une copie du sous-tracé. Alt
  sur un point, ou Alt + Maj sur un segment, déplace le sous-tracé lui-même.
- Pendant une **Marionnette** ou une **Déformation de perspective**, vous pouvez encore régler le mode de fusion,
  l'opacité, le fond et les verrous dans le panneau Calques. Ces réglages restent si vous annulez la déformation.
- **Déplacement basé sur le contenu** : tant que vous n'avez pas validé la boîte de transformation, une action dans
  Calques, Historique, Couches ou Tracés abandonne le déplacement.
- Les champs **L** et **H** d'une forme acceptent deux décimales et une unité, par exemple « 2 cm ».
- **Transformation manuelle** : avec Maj, la rotation avance par pas de 15° à partir de l'angle du calque.
- Les **échantillonnages de couleur** restent sur leur pixel quand un nouveau plan de travail agrandit la zone de
  travail.
- Outil **Forme personnalisée** : le nouveau calque porte le nom de la forme, suivi d'un numéro.
- **Réinitialiser les caractères** ne change pas la langue du texte.
- Faites glisser la vignette d'un **masque vectoriel** sur la corbeille du panneau Calques pour le supprimer. Avec Alt,
  il est supprimé sans confirmation.
- En **Aperçu du motif**, une sélection déplacée hors de l'image revient par le bord opposé.
- Dans Édition › Remplir › Contenu pris en compte, **Adaptation de la rotation**, **Mise à l'échelle** et **Miroir**
  permettent de tourner, redimensionner ou retourner les parties copiées.
- **Réduire**, dans le menu d'un onglet de panneau, ne garde que les onglets du groupe. Cliquez sur un onglet pour le
  rouvrir.
- Un panneau fermé dans sa fenêtre flottante se rouvre à la même place avec le menu **Fenêtre**, même après avoir
  relancé Imagine. Réinitialiser l'espace de travail le remet dans sa colonne d'icônes.
- Alt + clic sur **Filtre › Dernier filtre** rouvre aussi la boîte d'un module externe, sur ses derniers réglages.
- Les actions Photoshop jouent les étapes qui importent, remplacent, relient ou exportent un fichier local.
- Une action ne remplace jamais une photo RAW ni le fichier d'un document ouvert par le contenu d'un objet dynamique.
- **Transformation manuelle** : une poignée de côté garde les proportions. Maintenez Maj pour étirer un seul axe.
- **Torsion et Perspective** : un coin s'arrête avant que l'image se replie sur elle-même.
- **Molette** : chaque cran change le zoom de 10 %. Avec Maj, la molette fait défiler d'une page.
- **Rectangle et Ellipse de sélection** : avec Maj, le côté du carré est le plus petit côté du tracé. En Proportions
  fixes, le cadre tient dans le tracé.
- **Recadrage** : Annuler et Rétablir reprennent les étapes du cadre, sans toucher au document.
- **Règles** : elles restent justes quand l'affichage est tourné ou en miroir.
- **Grille de pixels** : le trait s'adapte à la clarté de chaque pixel et ne se dessine pas sur les pixels transparents.
- **Texte** : pendant la saisie, Couper, Copier et Tout sélectionner du menu portent sur les caractères. Le texte
  composé avec une méthode de saisie s'affiche souligné dans l'image.
- **Convertir en forme** : choisissez la tolérance du tracé, en pixels.
- **Panneau Tracés** : Ctrl + clic sur une vignette charge la sélection. Ajoutez Maj pour l'additionner, Alt pour la
  soustraire, les deux pour garder l'intersection.
- **Jeux de données** : le texte remplacé prend les réglages du premier paragraphe.
- Une exportation vers un dossier ne remplace pas le fichier d'un autre document ouvert. Fermez-le ou choisissez un
  autre dossier.
- Un message prévient quand un fichier enregistré ne garde pas les métadonnées XMP d'origine.
- Dans le panneau **Calques**, Suppr ou Retour arrière supprime le calque choisi. Si une ligne de filtre dynamique est
  choisie, seul ce filtre est supprimé ; sur **Filtres dynamiques**, ils le sont tous.
- Une action enregistre les réglages de texte faits sans saisie en cours (police, corps, couleur, alignement, retraits,
  liste…) et les applique aux calques de texte sélectionnés à la lecture.
- **Afficher les polices similaires**, sous la liste des polices, ne montre que les polices installées les plus proches
  de celle que vous venez de survoler, ou de celle du texte.
- Dans la boîte **Justification**, le minimum et le maximum de la largeur des glyphes servent aussi à remplir les
  lignes.
- **Dupliquer le calque** vers un nouveau document n'emporte que les styles de texte utilisés.
- **Convertir en forme** : la tolérance choisie s'enregistre dans l'action. En ligne de commande : `tolerance`, de 0,5 à
  10 pixels.
- **Onglets** : déposez des fichiers sur la barre d'onglets pour les ouvrir à cette place.
- **Écrans à haute densité** : l'image reste nette quand l'affichage est agrandi à 125 ou 200 %.
- **Masques** : sur un calque déjà masqué, le bouton « Ajouter un masque vectoriel » du panneau Calques emploie le tracé
  choisi. Avec Alt, il masque l'intérieur. Le même bouton est dans le panneau Tracés.
- **Style de calque** : l'ouvrir depuis le panneau Calques valide la transformation en cours.
- **Molette** : faire défiler un panneau ne modifie plus les réglages qui passent sous le pointeur.
- **Alignement automatique** : une alerte prévient quand aucun calque ne correspond.
- **Règle** : maintenez Alt sur une extrémité pour ouvrir le rapporteur ; le pointeur montre un angle.
- **Forme personnalisée** : la boîte de nom montre la forme.
- **Suppr et Retour arrière** suppriment la ligne choisie dans Couches, Tracés, Styles, Actions et les styles de texte,
  comme déjà dans Nuancier, Dégradés, Motifs et Formes. Le calque n'est pas touché.
- **Métadonnées** : un message prévient quand des métadonnées XMP mal formées ne sont pas gardées en TIFF ou en PSD.
- **Teinte/Saturation** : tirez un fondu pour déplacer ce côté de la plage.
- **Courbes** : agrandissez la boîte pour agrandir le tracé.
- **Balance des couleurs** : double-cliquez sur un curseur pour le remettre à zéro ; la molette le règle, par 10 avec
  Maj.
- **Propriétés** : deux boutons répartissent l'espacement des calques choisis.
- **Préférences › Interface** : « Afficher le cadre lors du déplacement d'un calque » ne montre que le cadre jusqu'au
  relâchement.
- **Supprimer et remplir la sélection** fonctionne aussi sur un calque vide, à partir de l'image visible.
- Pendant la saisie d'un texte de paragraphe, faites glisser les huit poignées du cadre : les lignes se recomposent et
  les lettres gardent leur taille. Un « + » dans le coin bas droit signale que le texte déborde.
- Une action retient l'état choisi pour une fonction OpenType : la rejouer ne l'inverse jamais.
- L'outil Yeux rouges demande une image en couleurs, hors CMJN et couleurs indexées.
- Un PSD qui utilise une police variable installée s'ouvre avec elle, sans alerte de police manquante.
- **Zoom** : à 100 %, un pixel de l'image occupe un pixel de l'écran, quelle que soit l'échelle d'affichage du bureau.
  Les paliers de zoom sont animés ; « Zoom animé » dans les préférences les rend immédiats.
- **Déformation** : sur un grand calque, une boîte montre l'avancement. Annuler ou Échap revient à la grille.
- **Pixelliser** : les commandes agissent sur tous les calques sélectionnés.
- **Sélectionner et masquer** : les tracés de sélection sont animés.
- **Déplacement basé sur le contenu** : un message prévient quand la zone sélectionnée est vide.
- **Raccourcis** : si la commande est grisée, la barre d'état dit pourquoi.
- **Texte › Options de langue** : chiffres arabes, hindi ou farsi, et alignement vertical des caractères romains.
- **Recadrage en perspective** : le contour des formes suit la mise à l'échelle.
- Réduisez autant de colonnes de panneaux que vous voulez : chacune garde sa propre colonne d'icônes.
- **Ton**, **Contraste** et **Couleur automatiques** s'appliquent aux objets dynamiques, en filtre dynamique modifiable.
  Ils sont grisés si l'objet a déjà d'autres filtres dynamiques.
- **Préférences › Interface › Afficher les couches en couleur** : une couche montrée seule prend sa couleur au lieu
  d'être en gris, sur l'image et dans le panneau Couches.
- **Actions** : une étape conditionnelle importée de Photoshop joue l'une ou l'autre action selon le document (« Si », «
  Alors », « Sinon ») ; `imagine-cli` la propose sous le nom `actions.conditional`. **Enregistrer pour le web**
  s'enregistre et se rejoue dans une action ; si le nom proposé est gardé, seul le dossier est retenu et chaque document
  prend son propre nom. L'étape ne remplace jamais le fichier du document. Vérifier l'orthographe et Enregistrer les
  mesures se jouent aussi.
- **Préférences › Interface** : « Curseurs de couleur dynamiques » (panneau Couleur), « Utiliser la barre de titre du
  système » (au prochain lancement) et « Afficher le nom du fichier dans la barre de titre ».
- **Enregistrer pour le web** commence dans le dossier de la dernière exportation réussie, sinon à côté du document. Un
  **TIFF** de plus de 53 couches supplémentaires dit combien n'ont pas été importées. **Rechercher** place en premier la
  commande dont le nom est exactement celui tapé.
- Échap pendant un glisser avec Déplacement remet le calque en place ; pendant le tracé d'un rectangle ou d'une ellipse
  de sélection, il l'abandonne.
- Tenir le bouton d'un groupe d'outils puis le quitter ouvre sa liste.
- Dégradés, Motifs et Formes ont sous leur liste des boutons pour créer et supprimer.
- Un masque affiché montre son contour progressif et sa densité.
- Baguette magique : quand un masque ou une couche est affiché à la place de l'image, elle sélectionne d'après lui.
- Le masque filtrant suit Taille de l'image, la rotation de l'image et le recadrage en perspective.
- Correction de l'objectif, Grand-angle adaptatif et Point de fuite sont indisponibles quand un masque ou une couche est
  ciblé.
- **Trait** : tirez une poignée de côté pour changer l'épaisseur et la largeur des pointes ; Alt garde l'axe en place.
  Le masque lié suit la forme.
- **Tranche** : une tranche tracée s'aimante aux bords des autres. Un clic choisit la tranche sous le pointeur, un
  double-clic ouvre ses options.
- **Recadrage** : les champs de proportions acceptent un nombre suivi d'une unité, par exemple « 400 px ».
- **Transformation** : sur un grand calque, une boîte montre l'avancement. Annuler ou Échap revient à la boîte de
  transformation.
- **Liste des polices** : les lignes sont à peine plus hautes que l'exemple ; la liste montre plus de polices aux
  grandes tailles.
- **Forme personnalisée** : les formes que vous créez apparaissent à la fin du sélecteur de la barre d'options.
- Corps, interligne, décalage vertical, retraits et espaces du texte se comptent en points à la résolution du document :
  24 pt font 100 px à 300 ppp. Les textes existants gardent leur aspect ; un outil Texte prédéfini enregistré avant
  garde son nombre de points. `imagine-cli info` donne aussi ces longueurs en points.
- La boîte **Justification** montre son aperçu pendant la saisie d'un texte ; la valeur optimale suit le minimum et le
  maximum qui la dépassent.
- Une valeur refusée dans le panneau **Paragraphe** est signalée.
- Texte › Taille de l'aperçu de la police › **Aucune** retire l'exemple de la liste des polices.
- Couleurs indexées : l'entrée transparente a la couleur du cache, blanche sans cache, et aucun pixel opaque ne la
  prend.
- Enregistrer un PSD garde son choix d'image fusionnée ; Enregistrer sous, une copie et un PSB suivent la préférence.
- Tout fermer et Fermer les autres proposent « Appliquer à tous » à chaque question, la dernière comprise.
- Ensembles de données : la ligne choisie reste après un renommage ou une suppression.
- Supprimer l'espace de travail : Alt+E et Alt+S en français, Alt+W et Alt+D en anglais.
- Calque › Nouveau calque de réglage : une lettre d'accès par ligne.
- Un calcul se tape dans un champ numérique : 1920/2, 30+15, (2+3)*4.
- Un double-clic sur un curseur de réglage, de filtre ou de masque remet la valeur d'origine.
- Fluidité : Annuler et Rétablir agissent aussi depuis un champ de nombre.
- Aplatir l'image agit sur un seul calque ordinaire.
- Menus au clavier : Alt et une lettre, F10, puis la lettre d'une ligne ; les lettres se soulignent.
- Clic droit sur la barre de titre d'une fenêtre de document flottante : Dupliquer, Taille de l'image, Taille de la zone
  de travail, Informations et Imprimer, pour ce document.
- Le menu d'un groupe de panneaux s'ouvre aussi par un clic droit sur la partie vide de la rangée d'onglets, ou sur la
  poignée d'un groupe d'icônes.
- Glissez le bord entre les documents et les panneaux du bas : toutes les rangées changent de hauteur.
- **Edition › Remplir** s'ouvre sur **Contenu pris en compte** quand il y a une sélection. Alt + Annuler rend les
  réglages d'origine.
- **Teinte/Saturation** : le rail de chaque curseur montre les couleurs qu'il donne.
- Panneaux Dégradés et Motifs : glissez un dossier pour le changer de place.
- Le bouton de la forme, dans la barre d'options, montre la pointe en cours.
- Transformation manuelle : les grandes transformations de plusieurs calques, d'un texte ou d'un objet dynamique, la
  Déformation de la marionnette et la Déformation de perspective se calculent sans figer la fenêtre. Une progression
  s'affiche ; Annuler ou Échap rouvre la boîte telle qu'elle était. Sur un objet dynamique, la Marionnette et la
  Déformation de perspective se terminent en arrière-plan, sans progression.
- Annotations : quand le panneau est réduit en icône, le bouton de la barre d'options montre si son volet est ouvert.
- OpenEXR : les images profondes s'ouvrent, leurs échantillons fusionnés selon la profondeur. Si le fichier contient
  aussi une image plate, c'est elle qui s'ouvre.
- Linux : sous X11, la fenêtre se rattache à l'icône de son lanceur.
- Masque de texte : les lettres hors de l'image restent dans la sélection et reviennent quand on la déplace.
- Options de style de caractère : la page OpenType règle dix fonctions.
- Texte : pendant la saisie, Ctrl montre le centre de rotation du cadre, qui se déplace à la souris.
- Petites capitales : celles de la police quand elle en a.
- Panneau Glyphes : les glyphes récents gardent leur taille.
- PSD : le nom de polices comme Arial Rounded MT Bold est bien lu.
- Champs numériques des boîtes et des panneaux : Maj + flèche avance de dix pas, Ctrl + flèche d'un dixième de pas.
- Raccourcis clavier › Espaces de travail : les touches de Sélectionner et masquer et de Remplissage d'après le contenu
  se changent. « Appliquer à toutes les commandes » donne la touche d'un outil au même outil de ces espaces.
- Paramètres de forme : un double-clic sur un curseur remet la valeur d'une forme neuve.
- Un calque au Fond à 0 % dans un mode particulier (Densité couleur +, Différence…) laisse les couleurs du dessous
  intactes.
- Objets dynamiques : ils se transforment avec Bicubique plus lisse, plus net et automatique ; leurs masques suivent ;
  la méthode est gardée dans le PSD.
- TIFF à calques : les calques sont enregistrés avec le bloc que Photoshop attend pour les lire.
- Verrouiller les pixels d'un objet dynamique empêche d'ajouter un filtre ou un réglage ; ceux en place restent
  modifiables.
- Un réglage de PSD non pris en charge porte un triangle d'alerte. Un texte de PSD sans pixels est dessiné à
  l'ouverture.
- En Bitmap, la Gomme a un bord net et agit à partir de 50 % d'opacité.
- Enregistrer : un grand document s'enregistre sans figer la fenêtre. L'onglet et la barre d'état l'indiquent, et vous
  pouvez continuer à travailler. Ce que vous changez pendant ce temps n'est pas dans le fichier : le document reste
  marqué comme modifié. Annuler, dans la barre d'état, garde l'ancien fichier (formats Imagine, PSD, PSB, TIFF, PNG, WebP, PDF et OpenRaster).
  Fermer ou quitter attend la fin de l'enregistrement.
- Préférences › Gestion des fichiers › **Enregistrer en arrière-plan** : vous continuez à travailler pendant qu'un grand
  document s'enregistre. Décochée, la fenêtre attend la fin.
- Pendant **Tout enregistrer**, Annuler finit le document en cours et laisse les suivants. Pendant une action ou un lot,
  il garde l'ancien fichier et arrête tout.
- `imagine-cli` ne remplace pas un fichier qu'une autre application a modifié depuis sa lecture.
- Vérifier l'orthographe ouvre le calque de texte et y choisit le mot.
- Ouvrir : la liste des types propose chaque format à part. Les images XPM2 s'ouvrent.
- Enregistrer sous : ICO, jusqu'à 256 × 256 pixels. Choisir un autre type change l'extension proposée.
- Préférences : échelle de l'interface de 75 à 300 % et dessin à faible latence, au prochain lancement.
- Couleurs, profil du moniteur « Automatique » : sous X11, l'affichage suit le profil ICC que le bureau donne à l'écran
  par colord. Les fichiers ne changent pas.
- Le tampon des calques visibles se pose au-dessus du groupe ouvert actif ; un collage, un texte ou une forme, au-dessus
  d'un groupe ouvert qui a son propre verrou.
- **Yeux rouges** : une alerte dit pourquoi l'outil ne peut pas agir sur un masque, un calque de réglage ou plusieurs
  calques.
- Flou directionnel, Estampage, Peinture à l'huile et Rééclairage : un cadran règle l'angle. Les flèches le tournent
  d'un degré, de dix avec Maj.
- Dans une boîte de filtre ou de réglage simple, Ctrl+Z défait le dernier réglage et Maj+Ctrl+Z le refait.
- Une photo sans profil dont les données EXIF annoncent sRVB s'ouvre en sRVB, sauf avec **Préférences › Ignorer la
  balise de profil EXIF**.
- **Autres curseurs : Précis** et Verr. maj valent aussi pour les pipettes des boîtes de dialogue.
- **Alignement automatique des calques** : si rien n'est trouvé, l'alerte rappelle que les images devraient se recouvrir
  d'environ 40 %.
- En mode Bitmap, **Négatif** est le seul filtre ou réglage disponible. La Gomme y laisse du noir ou du blanc, sans
  gris.
- Plusieurs valeurs tapées de suite dans **Opacité** ou **Fond** ne font qu'un état d'historique.
- **Pipette** : à 100 % et en dessous, une moyenne couvre une zone de l'écran, donc plus de pixels de l'image quand la
  vue s'éloigne.
- Les textes d'information d'un PNG (logiciel, commentaire, réglages d'un générateur…) restent dans le fichier
  enregistré. **Fichier › Informations** remplace le titre, l'auteur, la description et le copyright.
- **Importer** un gros fichier ne fige plus la fenêtre : au-delà d'une demi-seconde, une boîte permet d'annuler.
- **Rechercher et remplacer** ouvre le calque de texte et y choisit le mot trouvé, avec l'outil Texte.
- La question du profil incorporé peut retenir la réponse pour les prochaines images. **Édition › Couleurs…** remet la
  question.
- **Préférences › Exporter le presse-papiers** : décoché, les pixels copiés se collent dans Imagine, mais pas dans les
  autres applications.
- **Créer un rectangle…** et les boîtes voisines : la largeur et la hauteur ont chacune leur unité, en pixels à chaque
  ouverture.
- **Le zoom redimensionne les fenêtres** vaut aussi pour 100 %, 200 %, Taille réelle et Taille d'impression.
- Dans les boîtes de réglage, Courbes, Niveaux et Teinte/Saturation comprises, Ctrl+Z défait le dernier réglage et
  Maj+Ctrl+Z le refait, même pour une couche, une plage ou un ton qui n'est plus affiché.
- Une boîte de réglage déplacée se rouvre au même endroit.
- Tout sélecteur de couleurs ouvert prélève une couleur d'un clic sur l'image, quel que soit l'endroit d'où il a été
  ouvert.
- La Teinte de Noir et blanc et le cache d'Enregistrer pour le Web suivent la couleur en direct pendant le choix ;
  Annuler rend celle d'avant.
- Panneau **Calques** : le bouton fx ouvre les Options de fusion et la liste des effets. Le clic droit ouvre aussi son
  menu, et celui de Nouveau calque de réglage.
- **Forme d'historique** en mode Fondu, transparence verrouillée : chaque pixel touché reprend la couleur entière de la
  source.
- Panneau **Motifs** : créez, renommez et supprimez des groupes ; un groupe vide reste. Avec un groupe à vous ou un
  groupe vide, une version d'avant ne lit plus la bibliothèque de motifs.
- Panneau **Styles** : réordonnez les dossiers en les glissant.
- Une fenêtre flottante de panneaux se réduit en icônes, par le menu de son onglet.
- **Appliquer une image** accepte un calque dont les pixels sont verrouillés et garde sa transparence.
- Préférences › Outils : chaque réglage s'explique au survol.
- **Remplacer le contenu**, **Rééditer le lien** et **Mettre à jour** ne figent plus la fenêtre et peuvent s'annuler.
- Ctrl + Inser copie et Maj + Inser colle.
- Sous Windows, un droplet se lance par un raccourci : enregistrez de nouveau vos anciens droplets.
- Deux fenêtres d'Imagine gardent chacune leurs réglages.
- Transformer un masque, une sélection, une copie ou un fichier importé, et l'**Échelle basée sur le contenu**, ne
  bloquent plus la fenêtre sur un grand document ; annuler le calcul rouvre la boîte.
- La **Déformation** d'un objet dynamique emporte son masque filtrant.
- Les effets d'un groupe suivent ceux de ses calques.
- Les textes enregistrés en PSD portent le vrai nom de leur police.
- Un SVG dont une image manque ne remplace plus le contenu d'un objet dynamique.
- Un document `.imagine` qui garde son historique s'enregistre lui aussi sans figer la fenêtre, avec l'historique du
  moment où vous avez choisi Enregistrer.
- Ctrl+Z et Maj+Ctrl+Z agissent aussi dans la **Correspondance des couleurs**. Dans la Galerie de filtres, Camera Raw,
  Point de fuite, Grand angle adaptatif, Sélectionner et masquer, Remplissage d'après le contenu et Zone de mise au
  point, ils agissent même quand un champ numérique est actif ; une saisie en cours est défaite en premier.
- Une boîte de réglage plus haute que l'écran fait défiler ses réglages ; OK et Annuler restent visibles.
- **Remplissage d'après le contenu** : l'aperçu montre les pixels exacts du résultat, quelle que soit la taille de la
  zone.
- RAW : les corrections d'ombrage et de distorsion écrites dans un fichier DNG sont appliquées à l'ouverture.
- Pipette : avec Maj, une croix indique qu'un clic pose un échantillon ; avec Maj+Alt sur un échantillon, des ciseaux
  indiquent qu'un clic le supprime. Avec l'outil Échantillonnage de couleur, Alt suffit.
- Gomme : quand seules certaines couches de couleur sont choisies, elle y peint la couleur d'arrière-plan et garde la
  transparence.
- Nouveau calque, « Remplir avec la couleur neutre » : en CMJN 8 bits, l'image ne change plus.
- Exportation : un avis prévient quand le dossier n'a pas pu être mis sur disque.
- Les objets dynamiques liés se mettent à jour sans figer la fenêtre, avec Annuler.
- **Mode portable** : créez un fichier vide `portable.txt` à côté du programme ; réglages et données vont dans
  `ImagineData`, au même endroit.
- Importez les formes personnalisées de Photoshop (`.csh`). Une version d'avant d'Imagine ne lit pas les formes ainsi
  ajoutées.
- Les actions qui floutent avec une de ces formes, ou qui appliquent un profil de correspondance de couleurs, se jouent.
- La question sur la compatibilité PSD et PSB a une case « Ne plus afficher ».
- **Soufflerie** agit sur toutes les encres d'un document Multicouche en une seule étape, et **Désentrelacement** alerte
  sur un calque vide.
- Changer un filtre dynamique ne recalcule que lui et ceux qui le suivent.
- Pendant une transformation, le panneau **Calques** reste utilisable : un clic sur un autre calque ou sur un bouton du
  bas applique d'abord la transformation, et l'œil des autres calques se règle sous la boîte.
- Une action qui transforme un grand document ne fige plus la fenêtre ; Annuler arrête l'action.
- Si une autre application change le fichier pendant l'enregistrement, Imagine demande avant de le remplacer.
  **Annuler** garde la version de l'autre application.
- Quand vous choisissez **Enregistrer** en fermant un document, une boîte montre l'avancement ; **Annuler** garde le
  document ouvert et l'ancien fichier. La barre d'état montre le pourcentage enregistré.
- Un fichier ouvert depuis le bureau arrive dans la fenêtre d'Imagine déjà ouverte. `--new-instance` ouvre une autre
  fenêtre.
- **Rendu vidéo** écrit aussi un GIF ou un WebP animé, une couche alpha pour une suite PNG, et une partie des images
  seulement.
- **Traitement par lots** suit les règles de **Couleurs…** à l'ouverture, et pose leurs questions sauf si **Supprimer
  les avertissements de profil colorimétrique** est coché.
- Les hautes lumières saturées d'une photo RAW sont reconstruites d'après les couleurs voisines (capteurs Bayer, méthodes AHD et Bilinéaire). Une zone entièrement brûlée devient un blanc neutre.
- La symétrie de peinture d'après un tracé courbe ou un calque est gardée dans le fichier `.imagine`.
- **Camera Raw** et **Point de fuite** s'ouvrent à la taille et à la place où vous les avez laissés.
- Sélection › Modifier › Cadre : autour d'un seul rectangle, jusqu'à 20 px, les coins extérieurs sont coupés à 45°.
- Pinceau : avec **Bords humides**, le bord plus foncé reste net à un flux, une opacité ou un arrondi plus bas.
- Glisser tous les filtres d'un objet dynamique sur un autre apporte aussi leur masque, si l'autre n'a qu'un masque
  blanc intact.
- **Traitement par lots** de photos RAW : la première demande ses réglages, les suivantes les prennent, sauf si les
  boîtes d'ouverture sont supprimées.
- Le **Processeur d'images** lit et écrit les fichiers de réglages XML de Photoshop.
- Ouvrir et enregistrer un grand **WebP**, **JPEG XL** ou **HEIC** prend moins de mémoire.
- La **Sélection de tracé** déplace le tracé d'un texte, et le texte avec lui.
- Après un arrêt brutal, une copie de secours plus ancienne que le fichier demande toujours avant de le remplacer.
- Dans **Paramètres de forme**, décochez **Pas** : les touches s'espacent selon la vitesse du geste.
- Une transformation ou un panorama trop grand pour la mémoire de l'ordinateur est refusé avec sa taille, et rien ne
  change.
- Sans sélection, **Remplir** couvre aussi les pixels du calque hors de la zone de travail. S'ils sont trop éloignés
  pour la mémoire libre, seule la zone de travail est remplie et la barre d'état le dit.
- Une souris à défilement fin règle les champs de la barre d'options cran par cran.
- Un long calcul de l'outil **Suppression** ou du **Remplissage d'après le contenu** ne fige plus la fenêtre et
  s'annule.
- Les photos RAW **RW2**, **ORF**, **RAF** et **CR3** gardent leurs données de prise de vue.
- **JPEG XL** avec perte : fichiers bien plus petits et beaucoup moins de mémoire. Grands **JPEG 2000** et **PNG** :
  moins de mémoire à l'ouverture.
- **Sélecteur de couleur** : un code court est complété, et un nombre hors plage prend la valeur la plus proche avec une
  alerte.
- La roue dentée de l'outil **Ellipse** propose Cercle, Taille fixe, Proportionnel et À partir du centre, à part de ceux
  du Rectangle.
- Avec **Conversion de point**, la **barre d'espace** déplace le point pendant que vous tirez ses tangentes.
- **Créer un tracé** remplace la sélection par le tracé, en une seule étape d'historique.
- Le menu du panneau **Propriétés** d'un calque **Niveaux** enregistre et charge ses préréglages, ouvre les options
  automatiques et montre l'écrêtage.
- Panneau **Glyphes** : deux boutons agrandissent ou réduisent les glyphes sans changer les cases, et un glyphe récent
  garde sa police.
- **Flou radial › Zoom** étale chaque point vers le centre et vers le dehors, comme Photoshop.
- Un document **CMJN** éprouvé dans son propre profil n'a plus de **couleurs non imprimables**.
- Une **couche de ton direct** créée depuis une sélection en prend la place. **Ctrl + clic** sur Créer une couche ouvre
  sa boîte.
- Une forme du panneau **Formes** déposée hors du document devient celle de l'outil Forme personnalisée.
- **Aperçu du motif** prévient que les calques de pixels s'y transforment mal ; « Ne plus afficher » coupe la note.
- Photos **RAW** : les réglages de ton agissent sur la lumière de la scène, avant la courbe de l'appareil. Une photo
  déjà réglée peut changer d'aspect si vous la développez de nouveau.
- **Coller un dessin vectoriel** copié dans une autre application : Imagine demande s'il doit devenir un objet
  dynamique, des pixels, un tracé ou un calque de forme. L'objet dynamique garde les pixels du dessin à sa taille. Un
  calque de forme ne prend qu'une seule forme.
- **Courbes**, **Teinte/Saturation** et **Noir et blanc** : un bouton permet de cliquer dans l'image et de faire glisser
  pour régler le ton ou la couleur sous le pointeur. Dans Teinte/Saturation, Ctrl règle la teinte.
- Le **biseau ciselé** garde des facettes nettes le long des bords obliques.
- **Soufflerie**, méthode Bourrasque : les traînées sont unies et longues de 10 à 50 pixels, avec des vides entre elles.
- **Nouveaux repères d'après la forme** prend toutes les formes choisies, ou celles d'un groupe.
- Le panneau **Montage** a un bouton pour revenir à la première image. Chaque document garde sa propre information dans
  la **barre d'état** ; un nouveau document prend la dernière choisie.
- Calque de réglage **Développement RAW** (Calque › Nouveau calque de réglage) : les réglages du filtre de développement
  RAW, modifiables à tout moment, avec masque et opacité. En RVB et en niveaux de gris. Un fichier `.imagine` qui en
  contient un ne s'ouvre pas dans la 0.48.0 ou une version plus ancienne.
- Sur une grande image, un filtre ou un réglage long ne fige plus la fenêtre ; une boîte de progression permet de
  l'annuler. Le **Dégradé** suit le pointeur.
- Les informations **XMP** des fichiers RW2, ORF, RAF et CR3 sont lues à l'ouverture.
- La frappe dans un long texte de grande taille est environ dix fois plus rapide, et les transformations se valident ou
  s'annulent plus vite sur un grand document.
- L'aperçu de l'**échelle basée sur le contenu** s'affine dès que la boîte s'arrête.
- La **langue** du panneau Caractère choisit aussi la forme des lettres, si la police en a.
- La molette change la taille du texte et l'interligne à partir de la valeur écrite, même au-delà de 100 pt.
- Les grands **PSD**, **PSB** et **OpenRaster** s'enregistrent environ deux fois plus vite, et les grands **JPEG 2000**
  s'ouvrent plus vite.
- Le **JPEG XL** avec perte est plus fidèle à l'image.
- Les étapes **Réduction du bruit** des actions Photoshop se lisent et s'écrivent.
- Les **effets** d'un calque de forme rempli suivent son tracé : un contour fait tout le tour, même là où un dégradé
  s'efface, et ne longe plus le bord du document. L'aspect de tels calques peut changer.
- **Ouvrir en tant qu'objet dynamique** accepte plusieurs fichiers.
- Un **SVG** fait pour bloquer l'ordinateur est refusé, avec un message.
- **OpenRaster** : un calque déplacé ne perd plus de pixels à l'enregistrement. Un `.ora` écrit par la 0.47.0 ou la
  0.48.0 peut être incomplet : enregistrez-le de nouveau depuis l'original.
- **Déplacer un calque** dans un grand document suit bien mieux le pointeur.
- La **langue** du panneau Caractère agit aussi sur le texte vertical, sépare « fi » en turc et resserre « l·l » en
  catalan. La largeur d'un tel texte peut changer quand on le retouche.
- **Importer des ensembles de données** ne crée plus deux ensembles du même nom, et l'info-bulle d'un motif donne
  toujours son mode.
- **Ouvrir** un fichier et **Version précédente** ne figent plus la fenêtre et s'annulent.
- Les grands fichiers **OpenRaster** se rouvrent. Imagine refuse d'écrire un fichier qu'il ne saurait pas relire, et
  l'ancien reste.
- Les TIFF, PNG et PSD à calques s'enregistrent plus vite.
- Les **fenêtres flottantes** des documents sont de vraies fenêtres : elles sortent de la fenêtre principale, aussi vers
  un autre écran. Sous Wayland, elles restent dans la zone des documents.
- Un **SVG** trop long à dessiner ne fige plus la fenêtre et s'annule.
- Un calque avec des courbes de fusion se dessine plus vite s'il est petit.
- Le premier réglage d'une boîte **s'annule** toujours, même s'il est fait dès l'ouverture.
- Un **filtre long** écrit son résultat sur le calque, le masque ou la couche où il a été lancé.
- **Doigt**, **Netteté**, **Gomme magique**, **dégradés** et **motifs** sont nettement plus rapides sur les grandes
  images.
- **Krita** : les grands documents s'ouvrent selon la mémoire libre.
- Les **photos RAW** s'ouvrent sans figer la fenêtre, et Annuler arrête leur lecture.
- **JPEG 2000** et **TIFF à couches séparées** s'écrivent avec moins de mémoire quand elle manque.
- Un document flottant **rendu à la barre d'onglets** s'affiche tout de suite.
- **Flou de l'objectif** : le bruit prend toute sa force en RVB 8 bits.
- **Maj + clic** avec le Pinceau continue la ligne après « Calque d'après l'arrière-plan ».
- La **grille des pointes** montre la forme choisie, puis garde le défilement fait à la main.
- Un outil prédéfini du **Pinceau de réglage** garde Ajouter ou Soustraire, ou sa couleur s'il en a une.
- **Fusionner la couche de ton direct** demande avant d'aplatir les calques.
- Les flèches de l'outil **Tranche** suivent l'écran dans une vue tournée ou retournée.
- Peindre ou déplacer un calque sous un réglage **Développement RAW** ou **Lumière** ne fige plus la fenêtre : une
  ébauche suit le geste, l'image exacte la remplace.
- **PSD** : les déformations de plus de 16 carreaux par côté sont relues.
- Un texte peut s'enrouler autour d'un **cylindre** et rester modifiable (Édition › Transformation › Déformation).
- Le **Tsume** resserre les caractères : panneau Caractère, avec Texte › Options de langue › Fonctionnalités d'Asie
  orientale.
- **PSD** : le Tsume et le cylindre d'un texte sont gardés à l'ouverture et à l'enregistrement.
- **Définir une sélection** (panneau Tracés) garde son contour progressif et son lissage d'une fois à l'autre ; le
  bouton du panneau s'en sert aussi.
- **Sélection directe** : tirer un segment courbe le plie, sans déplacer ses points. « Contraindre le déplacement du
  tracé » garde la direction de ses tangentes.
- **Conversion de point** : les tangentes s'aimantent aux repères et à la grille.
- **Styles de texte** : Maj + clic applique un style au calque de texte, comme un clic ; Alt + clic aussi pour un style
  de paragraphe.
- Un document de plus de 1000 groupes emboîtés se récupère après un arrêt imprévu. Un TIFF à calques en ordre Intel
  s'enregistre avec moins de mémoire.
- Panneau **Glyphes** : il montre toute la police, quelle qu'elle soit, et suit celle du texte.
- La **liste des polices** s'ouvre sur la police du texte et montre plus de noms. Un nom inconnu rend celui d'avant.
- Un **double-clic sur un style de texte** ouvre ses options.
- La frappe est plus rapide dans un long texte de plusieurs paragraphes avec **Tsume**, et les actions gardent ce
  réglage.
- Les **PNG** RVB 16 bits à couleur transparente s'ouvrent correctement.
- Une **boîte de dialogue** plus grande que l'écran s'y réduit : son contenu défile et ses boutons restent visibles.
- Sous X11, les **fenêtres flottantes** restent devant la fenêtre principale et gardent leur ordre au retour du plein
  écran.
- Le **volet d'une icône** de panneau s'ouvre au-dessus des images flottantes (sauf sous Wayland).
- Un panneau seul dans une **fenêtre flottante** garde son onglet et son menu.
- **Réinitialiser l'espace de travail** rend aussi les barres d'options et d'outils masquées.
- Les **barres des tâches** des formes, des masques et des dégradés se cachent pendant un geste sur l'image.
- **Échap**, bouton tenu, abandonne le glisser d'une tranche, d'un repère, d'un point de tracé, d'une forme, de la
  Sélection d'objet ou du rectangle de zoom.
- Valider le **déplacement** de grands calques est plus de dix fois plus rapide.
- **Alt** ou **Maj + Alt** trace une première sélection quand il n'y en a pas ; une rangée ou une colonne se voit dès
  l'appui.
- Sur un écran à **125, 150 ou 175 %**, l'image s'affiche sans ligne répétée ni perdue.
- Une **vue tournée** garde des pixels nets à partir de 200 %.
- Quand l'**angle de la forme** suit la direction, la première empreinte du trait la suit aussi.
- Les aperçus de **Camera Raw**, de **Correction de l'objectif**, de **Grand angle adaptatif** et de **Point de fuite**
  sont lissés entre 100 et 200 %.
- **Contracter** une sélection qui dépasse de l'image part de son vrai contour, sans retrait au bord de l'image.
- **Échap** abandonne un glisser de la boîte de transformation sans la fermer.
- Le panneau **Informations** guide pendant l'**Échelle basée sur le contenu**.
- Les **tirets** d'une forme fermée ne sont plus coupés à son point de départ.
- Les options d'un **style de caractère** règlent aussi le crénage, la casse, la position et l'alignement vertical
  romain.
- Dans une fenêtre étroite, la **barre d'options** de chaque outil défile au lieu de disparaître.
- La frappe est plus rapide dans un long texte, sur un tracé et quand beaucoup de mots sont soulignés.
- Les **tabulations** s'arrêtent à la bonne place avec une approche ou un Tsume.
- **Nouveau plan de travail** accepte une largeur et une hauteur en cm, en pouces ou dans une autre unité, de 4 à 32 000
  px.
- Sans sélection, **Copier** et **Coller** prennent les calques entiers même quand leur masque est ciblé ; montrez le
  masque (Alt+clic) pour copier ou coller dedans.
- Un **panneau flottant** s'ouvre à la taille de son contenu et montre son onglet actif ; un fichier déposé dessus
  s'ouvre.
- Dans le panneau **Caractère**, une valeur hors plage est remplacée par la plus proche.
- Texte : outils Texte horizontal et vertical et les deux Masques de texte (`T`) : un clic pose un texte de point, un glisser un cadre de paragraphe ; police, style, taille, lissage, alignement et couleur dans la barre d'options et dans la barre des tâches contextuelle qui flotte sous le texte saisi (police, corps, couleur, alignement, texte déformé ; déplacée par sa poignée, position épinglée ou réinitialisée, Fenêtre › Barre des tâches contextuelle) ; Ctrl + Entrée ou Échap valide, Ctrl + . annule ; les calques de texte restent modifiables après une taille d'image ou une transformation ; menu Texte : lissage, orientation, Créer un tracé de travail, Convertir en forme, conversion point/paragraphe, Pixelliser le calque de texte
- Pendant la saisie d'un texte, Alt+Retour arrière et Alt+Suppr effacent un mot. Ctrl+Maj+L, C, R, J ou F aligne tout le
  texte à gauche, au centre, à droite, le justifie ou justifie aussi sa dernière ligne.
- **Texte dynamique** (Texte › Convertir en texte dynamique › Bloc) donne à chaque ligne le corps qui lui fait remplir la
  largeur du cadre. Le bouton Texte dynamique de la barre d'options ou de la barre des tâches l'active et le désactive. Dans
  Propriétés, réglez l'espacement des mots et l'interligne : le cadre prend la hauteur du bloc. Les PSD gardent ce réglage.
  Cercle, Arche et Arc sont gardés, mais pas encore dessinés.
- Texte › Enregistrer les styles de texte par défaut retient les styles de caractères et de paragraphes du document, aussi
  pour le prochain lancement ; Charger les styles de texte par défaut les ajoute à un autre document. Pour les noms qu’il a déjà, choisissez Remplacer, Ignorer ou Annuler.
- Les conversions de texte agissent sur tous les calques de texte choisis ; par clic droit, sur le seul calque cliqué.
  **Convertir en forme** et **Créer un tracé de travail** gardent le soulignement et le texte barré.
  Un calque verrouillé ne se convertit pas. **Créer un tracé de travail** retire la sélection.
- **Texte › Lissage** change tous les calques de texte sélectionnés et coche le lissage du plus haut.
- Avec **Masque de texte horizontal** ou **Masque de texte vertical**, les lettres laissent voir
  l’image et son damier de transparence. Le voile autour des lettres reprend la couleur et l’opacité
  du mode Masque. Validez le texte pour créer une sélection sans ajouter de calque.
- Double-clic sur la vignette d'un calque de texte, ou sur un texte avec l'outil Déplacement, pour le modifier ; barres de défilement du document
- Panneau Caractère : interlignage, approche, crénage, échelles, décalage de la ligne de base, faux gras et italique, capitales, exposant, indice, souligné, barré
- Avec une police variable, les panneaux Caractère et Propriétés montrent un curseur par axe (graisse, largeur, inclinaison…).
  Si les versions fixe et variable d’une même famille sont installées, les graisses et chasses supplémentaires restent accessibles.
  Les valeurs sont gardées dans les styles de caractères et le fichier Imagine. Il faut une version compilée avec Qt 6.9 ou plus.
- Survolez une famille de polices dans la barre des tâches contextuelle, la barre d’options ou le panneau Caractère pour l’essayer sur les caractères sélectionnés. Hors saisie, l’aperçu porte sur le calque de texte actif. Quittez la liste pour retrouver la police initiale ou cliquez pour valider.
- Le panneau Caractère laisse vides les valeurs qui diffèrent entre les calques sélectionnés. Les valeurs numériques de crénage sont disponibles pendant la saisie. Échap dans la liste des familles rétablit la police choisie et rend le clavier à la vue.
- Dans **Préférences › Unités et règles › Texte**, choisissez les points, pixels ou millimètres.
  L'unité s'applique au corps, à l'interlignage, au décalage de la ligne de base, aux retraits et aux espaces
  de paragraphe. Une saisie sans suffixe utilise cette unité. Par exemple, à 144 ppp, un corps de 12 pt
  s'affiche à 24 px. Changer d'unité conserve les mesures du texte.
- Le corps accepte les points, pixels, pouces, centimètres, millimètres et picas. La barre d'options et le panneau Caractère signalent une saisie invalide ou une taille hors de l'intervalle de 0,01 à 1 296 pt.
- Les boutons OpenType du panneau Caractère et son menu reprennent les réglages du menu Texte. La métrique proportionnelle reste active. Kana et Italiques romains deviennent disponibles pour le texte japonais si la police les prend en charge.
- Dans Édition › Raccourcis clavier › Texte, attribuez une touche à « Basculer entre texte de point et texte de paragraphe ». Le raccourci valide la saisie et demande confirmation avant de supprimer du texte qui déborde du cadre.
- En début de paragraphe, tapez `1.`, `a)`, `*` ou `-` puis une espace pour commencer une liste. Entrée la poursuit et Retour arrière en début d’élément retire sa puce ou son numéro. Dans un cadre, les lignes suivantes d’un élément aligné à gauche se rangent sous son texte. Annuler juste après la conversion rétablit le préfixe tapé. Le texte brut collé reste tel quel.
- La détection automatique des listes se règle dans Préférences › Texte. Le format Imagine conserve les puces et les numéros séparément du texte modifiable. En PSD et PSB, les marqueurs figurent uniquement dans les pixels du calque.
- Avec un outil Texte, cliquez sur un tracé pour écrire le long de la courbe, ou dans une forme fermée pour la remplir de
  texte. Avec Sélection de tracé ou Sélection directe, déplacez les repères de début et de fin, ou menez le texte de l’autre
  côté du tracé. **Libérer le texte du tracé**, au menu contextuel, le remet à plat.
  La Sélection directe et les outils de point modifient aussi ce tracé ou cette forme, et le texte s’y replace.
- Cliquez sur le repère de début ou de fin, ou sur le texte, puis utilisez les flèches : ils avancent d’une unité le long du
  tracé, de dix avec `Maj`.
- Après un clic sur un repère, Tab et Maj+Tab passent d'un repère à l'autre, et Échap le lâche.
- La commande `type.setPathPlacement` d’`imagine-cli` place le texte actif sur son tracé : `start`, `end`, `flip`
  et `lowerHalf`. Avec `lowerHalf`, sur un tracé fermé, les lignes après la première suivent la moitié opposée, à
  l’endroit. Un PSD ne garde pas ce réglage : Imagine le signale à l’enregistrement.
- Panneau Paragraphe, réglé paragraphe par paragraphe, avec le sens du texte (automatique, de gauche à droite ou de droite à
  gauche) : les sept alignements (justifications comprises), retraits, espace avant et après
- Panneaux Styles de caractères et Styles de paragraphes : créer, appliquer, remplacements (« + »), effacer le
  remplacement, redéfinir, options, supprimer ; les styles sont gardés dans le document
- Dans **Glyphes**, les glyphes sans caractère associé restent visibles dans la police entière.
  Leur infobulle indique leur numéro. Les activer laisse le texte intact.
- **Coller les attributs de texte** applique le style du premier caractère copié dans Imagine à la
  sélection. Si le presse-papiers contient seulement du texte brut, le style de la sélection reste inchangé.
  L’alignement, les retraits, les espaces avant et après et la césure de son paragraphe vont aussi aux
  paragraphes de la sélection, ou à celui du point d’insertion.
- Panneau Glyphes : les caractères de la police par catégorie, chacun suivi de ses variantes OpenType, les variantes du
  caractère sélectionné, glyphes récents, double-clic pour insérer. Les variantes posées par Photoshop dans un PSD sont lues et gardées
- Dans « Les indispensables », Fenêtre › Glyphes ajoute au panneau sa propre icône sous les autres et l’ouvre à côté. Dans les
  autres espaces de travail, il s’ouvre dans une fenêtre flottante.
- Texte › OpenType propose les ligatures, variantes, lettres ornées, ordinaux, fractions, chiffres et jeux stylistiques disponibles pour la police, la langue et l’écriture du texte. Une seule plage compatible suffit dans une sélection de caractères ou de calques. Sans langue définie ou en cas de police de repli, le menu garde ses choix habituels.
- Pour le japonais, le menu propose aussi Kana, Italiques romains et les formes Japonais 78, expert et traditionnel si la police les prend en charge. Variantes de justification reste grisée.
- Les calques de texte PSD et PSB conservent leurs largeurs fractionnaires. Quand le fichier les désactive, Imagine arrondit les avances au pixel du document en tenant compte de la transformation du calque. Le format Imagine conserve aussi ce réglage.
- Panneau Caractère : langue du texte, une parmi 59, par caractère
- Panneau Caractère : Chiffres (occidentaux, contextuels, des écritures indiennes, arabes-indiens, persans), dessinés sans changer le texte tapé
- Texte › Déformer le texte : les quinze styles, horizontal ou vertical, inflexion et distorsions, avec aperçu ; pendant la saisie, un clic vise la lettre dessinée
- Préférences › Texte › Vérifier l’orthographe pendant la saisie est activé par défaut. Un trait rouge apparaît sous chaque mot inconnu dès que vous le quittez. Le texte sélectionné, les sigles en capitales, les liens, les adresses électroniques et les mots contenant des chiffres sont ignorés. Les traits restent à l’écran et ne figurent pas dans l’image exportée.
- Un clic droit sur un mot propose jusqu’à trois corrections. « Tout ignorer » vaut jusqu’à la fermeture d’Imagine. « Ajouter au dictionnaire » conserve le mot pour les prochaines sessions. Le correcteur utilise l’anglais par défaut et reconnaît aussi l’allemand. Pour une autre langue, un message signale l’absence de dictionnaire une fois par saisie.
- Edition › Orthographe (dictionnaires anglais et allemand, comme PhotoCraft ; Remplacer, Tout remplacer, Tout ignorer, Ajouter à votre dictionnaire ; tous les calques ou ceux choisis, ou le texte en cours de saisie)
- Edition › Rechercher et remplacer du texte (tous les calques ou ceux choisis, vers l'avant ou l'arrière, casse, mot entier, accents) : l'occurrence est choisie dans son calque, même dans un texte déformé, la vue va jusqu'à elle, la recherche part du curseur pendant la saisie, et Imagine demande quoi faire d'un calque masqué ou verrouillé. La fenêtre reste ouverte pendant le travail et garde ses champs d'une ouverture à l'autre
- Texte › Correspondance de police… : une boîte posée sur l'image, réglable par ses coins, ses côtés et son intérieur, et les dix polices installées les plus proches du texte qu'elle contient (romain ou japonais) ; un clic montre la police sur les calques de texte sélectionnés, OK la leur donne et en fait celle de l'outil Texte ; étoile des favoris (reconnaissance de PhotoCraft)
  Cochez **Favorites seulement** pour limiter la recherche à vos familles favorites.
- Placez des polices dans un dossier **Document Fonts** à côté d'un fichier : Imagine les utilise à l'ouverture, sans les
  installer.
- Texte › Remplacer et résoudre les polices manquantes, enregistrer et charger les styles de texte par défaut
- Si une police manque au clic de l'outil Texte, Annuler conserve la sélection. Remplacer utilise la police par défaut pour les passages concernés sur ce calque. Une seule annulation rétablit la police et la saisie. Gérer ouvre la liste des polices manquantes du document.
- Dans un PSD ou un PSB, l'outil Texte repère les lettres aux emplacements visibles dans le fichier, même quand la police locale décale la composition. Si la composition correspond, on peut aussi cliquer entre les lettres.
- Texte › Options de langue : Fonctionnalités par défaut, d'Asie orientale ou du Moyen-Orient (un choix retenu)
- Texte › Taille de l'aperçu de la police : un exemple de chaque police dans la liste des polices
- Une couleur choisie dans le panneau Couleur ou le Nuancier s'applique aux calques de texte et de forme sélectionnés. `Alt+Retour arrière`
  et `Ctrl+Retour arrière` aussi ; avec Maj, ces raccourcis conservent les zones transparentes.
- Une police, un corps, une couleur ou un style pour chaque plage de caractères d'un même calque
- Corps automatique, variantes de glyphes proposées sous le caractère choisi (un clic dans « Afficher les variantes pour
  la sélection » pose la variante), boîte « Taille du texte de paragraphe »
- Les menus des panneaux Styles de caractères et Styles de paragraphes chargent ceux d'un fichier PSD ou PSB. Remplacer
  met à jour les styles de même nom, Ignorer les garde. Ctrl + clic choisit plusieurs styles à supprimer.
  Gardez une copie `.imagine` si vous utilisez des styles nommés et interdisez la césure des mots à majuscule.
  Dans ce cas, un réenregistrement du PSD dans Photoshop peut supprimer les noms des styles et leur association au texte.
- Menu du panneau Paragraphe › Justification… : l'interlignage automatique va de 0 à 500 % du corps, paragraphe par
  paragraphe (120 % au départ). La même boîte règle l'espacement des mots, celui des lettres et la largeur des glyphes. Les
  lignes prennent la valeur optimale, et une ligne justifiée part d'elle. Un PSD garde ces réglages.
- Menu du panneau Paragraphe › **Ponctuation marginale romaine** : dans un cadre, le point, la virgule ou le guillemet
  qui commence ou finit une ligne sort du bord, et les lettres s'alignent sur le cadre. Un PSD garde ce réglage.
- Menu du panneau Paragraphe › **Réinitialiser le paragraphe** : retraits, espaces, alignement et listes reviennent aux réglages de
  départ. Les caractères ne changent pas.
- **Césure** (panneau Paragraphe) coupe les mots en fin de ligne, dans la langue du texte. Dans un cadre de texte
  vertical, elle les coupe au bas des colonnes. Dans un paragraphe de droite à gauche, seuls les mots latins se coupent.
- Seuls les mots de plus de six lettres se coupent. Les limites d'un PSD (longueur des mots, lettres gardées, traits d'union de
  suite, zone, mots à majuscule) sont suivies et gardées, paragraphe par paragraphe. Menu du panneau Paragraphe › **Césure…** les change.

## Tracés et formes

- Dans l’engrenage des plumes et des formes, cliquez sur la pastille pour choisir la couleur d’affichage des tracés.
  **Par défaut** reprend la couleur du thème et conserve l’épaisseur. Ces options sont partagées avec les préférences.
- Avec la **Sélection directe**, cliquez sur un point ou faites glisser un
  rectangle autour de plusieurs points. Les flèches déplacent ces ancrages
  et leurs tangentes de 1 px, ou de 10 px avec **Maj**. Un clic sur un segment
  seul ne suffit pas pour le déplacer au clavier.
- Un clic de la **Sélection directe** sur la forme d'un autre calque rend ce calque actif.
- Dans le menu du panneau **Tracés**, ouvrez **Options de panneau…** pour
  masquer les vignettes ou choisir une petite, moyenne ou grande vignette.
  **Ctrl + clic** sur une vignette charge le tracé comme sélection.
- Dans le panneau Tracés, le bouton de contour utilise le Pinceau. Alt + clic ouvre « Contour du tracé ».
  Le contour est refusé sur un calque masqué et avec plusieurs calques choisis.
  Choisissez parmi 17 outils de peinture et de retouche, chacun avec ses propres réglages.
  « Simuler la pression » fait varier la pression de zéro aux extrémités à son maximum au milieu de chaque sous-tracé.
  Une seule annulation retire tous les contours de l’opération.
- Pour un contour du tracé avec le Tampon ou le Correcteur, posez d'abord la source avec Alt + clic dans l'image.
- Avec la **Plume**, appuyez sur le dernier point pour retirer sa tangente de sortie, ou faites glisser pour en tirer
  une nouvelle. Alt règle la tangente du point précédent.
- Avec la **Plume de courbure**, faites glisser un point pour ajuster la courbe. Maintenez Ctrl
  pour déplacer le point sans recalculer les tangentes voisines. Un double-clic sur un point
  le transforme en sommet ou en point lisse. Cliquez sur un segment d’un tracé terminé pour
  y ajouter un point et faites-le glisser dans le même geste. Cliquez sur le bout d’un tracé ouvert pour le choisir,
  puis cliquez de nouveau pour le continuer.
- Avec **Élastique**, dans le menu de la roue dentée, la Plume de courbure montre en tirets la courbe que tracerait le clic suivant.
- Avec la **Plume libre**, ouvrez la roue dentée et réglez **Ajustement de courbe**.
  Une petite valeur suit les détails du geste. Une valeur plus élevée atténue les irrégularités.
  Les sommets marqués et les changements de direction guident le placement des points.
- Le tracé de travail choisi le reste quand un calque de forme devient actif.
- Pour prolonger un tracé de travail avec la **Plume libre**, dessinez depuis son premier
  ou son dernier point. En mode **Forme** avec **Nouveau calque**, prolongez de la même façon la forme
  ouverte choisie, si elle n’est pas verrouillée. Appuyez sur Échap pour abandonner le geste. Pour fermer une boucle, relâchez le pointeur sur le point de départ.
- Pour ajouter des segments droits, maintenez Alt en relâchant le bouton de la souris,
  puis cliquez aux endroits voulus. Un clic droit ou Retour arrière retire le dernier
  segment. Relâchez Alt pour valider l’ensemble du tracé.
- Avec la **Plume libre**, cochez **Magnétique** et cliquez près d’un bord. Suivez-le avec le
  pointeur et cliquez pour fixer des points. Entrée termine un tracé ouvert. Cliquez sur le premier
  point ou double-cliquez pour fermer le tracé. Alt + double-clic le ferme par une droite.
  Retour arrière retire le dernier point, Échap annule. La roue dentée règle la largeur de
  détection, le contraste, la fréquence et la pression du stylet, indépendamment du Lasso magnétique.
- Tracés : Plume, Plume libre et Plume de courbure (`P`), ajout, suppression et conversion de point d'ancrage, sélection de tracé et sélection directe (`A`) ; panneau Tracés (tracé de travail, tracés enregistrés, fond, contour, sélection avec Ctrl + Entrée, tracé de travail d'après la sélection, Tracé de détourage… avec sa flèche, gardé dans les PSD) ; le tracé de travail se montre et se modifie sans être choisi, et Ctrl + Entrée le cache ; Transformation libre du tracé (avec la Sélection de tracé ou directe, ou un tracé choisi dans le panneau Tracés avec tout autre outil et sans sélection, Édition › Transformation manuelle et les commandes de Transformation agissent sur le tracé choisi seul, déformation et torsion comprises) ; la Sélection directe supprime un seul segment cliqué ; les tracés suivent le recadrage, la taille de l'image et les rotations
- Le tracé d’un calque de forme actif se montre et se modifie sans être choisi : en mode Tracé, la Plume commence un tracé de
  travail. Choisissez sa ligne dans le panneau Tracés pour y dessiner. **Fusionner les composants de forme** agit aussi sur un
  masque vectoriel visé. La commande coupe les courbes exactement : les points d’origine restent en place et les pointes sont
  nettes.
- Un dégradé prédéfini ne change pas un calque Dégradé dont les pixels sont verrouillés : un message le dit.
- Dans une courbe, `Ctrl + Tab` et `Ctrl + Maj + Tab` passent d’un point à l’autre tant qu’un point est choisi.
- Clic droit sur un calque de forme du panneau Calques : **Copier les attributs de forme** (remplissage et contour), puis
  **Coller les attributs de forme** sur un ou plusieurs calques de forme.
- **Coller** prend aussi les fichiers copiés dans le gestionnaire de fichiers : le premier qu’Imagine sait lire devient un calque.
- Formes : Rectangle, Ellipse, Triangle, Polygone (et étoiles), Étoile, Trait (avec pointes de flèche) et Forme personnalisée (34 formes prédéfinies reprises de PhotoCraft, panneau Formes, Edition › Créer une forme personnalisée) (`U`), en mode Forme (calques de forme), Tracé ou Pixels ; Maj pour les carrés, cercles et traits à 45°, Alt pour partir du centre, un clic ouvre « Créer un rectangle » ; Rectangle, Ellipse, Triangle, Polygone, Étoile et Trait donnent des formes dynamiques : taille, rayons des angles, côtés, rapport de l'étoile et épaisseur du trait restent modifiables dans le panneau Propriétés (section Forme ; Transformer montre la longueur, l'épaisseur et l'angle d'un trait), déplacements et mises à l'échelle les gardent, les outils de tracé demandent avant d'en faire un tracé normal, les PSD les gardent (vogk) ; les calques de forme se modifient avec les outils de tracé et la transformation manuelle
- Dans Propriétés, les boutons de symétrie du trait retournent le trait et les calques qui lui sont liés autour
  de son propre centre. Les autres calques sélectionnés restent en place.
- Avec Sélection de tracé (`A`), les flèches déplacent les composants choisis de 1 px, ou de 10 px avec
  `Maj`. Les formes dynamiques restent modifiables. Préférences › Outils permet de regrouper les appuis
  successifs sur les flèches en une seule annulation. Le délai par défaut est de cinq secondes. Ce réglage
  vaut aussi pour les déplacements de calques, de pixels sélectionnés et de contours de sélection.
- Avec un outil de forme, maintenez `Ctrl` pour utiliser Sélection de tracé.
- Une forme choisie avec Sélection de tracé ou un outil de forme montre son cadre sur l’image. Glissez les poignées
  pour changer sa taille (**Maj** sur un coin garde les proportions), les pastilles pour arrondir les coins, avec **Alt** pour un seul coin d’un rectangle.
  Avec l’Ellipse en mode Tracé, la dernière ellipse du tracé de travail a le même cadre.
  Avec l’Ellipse et le Trait en mode Tracé, un clic droit remplit ou contourne la dernière forme dessinée seule.
- La **Pipette** prend aussi la couleur de ce qui entoure l'image. En mode Masque, sur une couche alpha ou une seule couche de couleur, elle en lit la valeur en gris.
- **Lisser** garde l'adouci d'une sélection : les coins s'arrondissent, les poussières et les petits trous disparaissent.
- **Mémoriser** et **Récupérer la sélection** mêlent les pixels à demi sélectionnés comme des couches : récupérer deux fois une luminosité en Intersection la resserre sur les tons clairs.
- **Arbre** se dresse en entier dans la sélection, ou dans l'image s'il n'y en a pas.
  Sur un objet dynamique, le filtre garde le cadre de la sélection d’origine, même si vous le modifiez avec une autre sélection active.
- **Taille de l'image** met aussi à l'échelle le contour progressif des masques.
- **Ton**, **Contraste** et **Couleur automatiques** demandent un seul calque, visible et aux pixels non verrouillés.
- **Couleur automatique** demande aussi un document RVB.
- **Goutte d'eau**, **Netteté** et **Doigt** gardent chacun leur **Intensité**.
- **Crayon** : un trait se pose sur un repère proche ; l'**Inversion auto** compare les seules couches ciblées.
- **Pipette** : quand un masque est visé, elle en lit le gris. Alt + clic dans une autre fenêtre change la couleur d'arrière-plan.
- **Échap** pendant un trait de **Forme d'historique** ou de **Gomme d'arrière-plan** termine le trait et le garde.
- Un calque masqué ne se remplit pas, ne s'efface pas et ne se filtre pas : affichez-le d'abord. Copier reste possible.
- Dans un plan de travail, **Tout sélectionner** ne prend que ce plan.
- Panneau Tracés : **Alt + clic** sur « Récupérer le tracé comme sélection » propose de soustraire, **Maj + Alt** l'intersection.
- Le tracé de travail choisi dans le panneau tourne et se reflète seul avec Édition › Transformation.
- La barre d'options du **Dégradé** règle le prochain dégradé ; ceux d'un calque se changent dans **Propriétés**.
- Les points d’ancrage à transformer peuvent appartenir à plusieurs sous-tracés, à une forme ou à un masque vectoriel.
  Rotation et Symétrie s’y limitent aussi.
- Avec Sélection directe, choisissez des points d’ancrage puis **Transformation manuelle** (`Ctrl+T`) pour ne
  transformer que ces points. **Edition › Transformation › Répéter** s’applique aussi aux tracés.
- Sélectionnez une forme puis ouvrez **Propriétés › Aspect › Contour** pour choisir un dégradé
  ou un motif. Le même menu figure dans la barre d’options et la barre contextuelle des rectangles.
  Ajustez l’angle, l’échelle et l’alignement sur la toile. Les tirets et l’épaisseur restent modifiables
  séparément. Annuler rétablit le contour précédent et laisse le fond intact.
- Cochez **Aligner les bords** dans la barre d’options pour caler le rendu
  d’une forme sur les pixels. Le fond et le contour s’ajustent ensemble.
  La forme garde ses points d’ancrage et ses dimensions exactes. Décochez
  l’option pour retrouver le rendu aux coordonnées d’origine. Avec l’option, la Sélection de tracé pose une forme déplacée
  entière sur des pixels entiers.
- Dans **Options du contour › Plus d'options…**, réglez de 1 à 32 paires
  de tirets et d’espaces. Les valeurs sont des multiples de l’épaisseur du
  contour. Avec un contour de 4 px, un tiret de 3,5 mesure 14 px. Pour obtenir
  un point, choisissez des extrémités arrondies et un tiret de longueur zéro.
  Le **Décalage** déplace le début du motif. Retrouvez ces réglages dans
  **Propriétés › Personnalisé…** ou via **Autre…** dans la barre du rectangle.
- Faites glisser une vignette du panneau **Formes** sur l’image pour créer
  un calque de forme centré au point de dépôt. La forme garde ses proportions
  et prend la couleur de fond de l’outil de forme. L’outil en cours reste actif.
- Dans le panneau **Formes**, double-cliquez sur une forme ou un groupe
  pour le renommer, ou sélectionnez-le et appuyez sur **F2**. La touche
  **Suppr** demande confirmation. Supprimer un groupe retire aussi ses formes
  de la bibliothèque. Les formes déjà dessinées restent dans le document.
- Dans le menu contextuel de **Formes**, choisissez **Nouveau groupe…**.
  Faites glisser les formes pour les classer dans ce groupe, ou utilisez
  **Déplacer vers**. Vous pouvez aussi déplacer les groupes entre eux.
  Les groupes vides sont conservés à la fermeture.
- Avec l'outil Trait, tapez une largeur, une hauteur ou une épaisseur avec son unité, par exemple `5 mm`.
- Avec l’outil **Trait**, cliquez sans glisser pour saisir la longueur,
  l’angle et l’épaisseur. Le clic place le début du trait. Cochez **À partir
  du centre** pour placer son milieu à cet endroit. Si un trait est actif,
  la boîte reprend sa longueur et son angle.
- Tirez une extrémité d'un trait pour l'allonger sans changer son épaisseur ; Alt garde son milieu.
- Pour orienter un trait, sélectionnez son calque et saisissez son **Angle**
  dans **Propriétés › Transformer**. Le trait tourne autour de son milieu.
  À 0° il pointe à droite et à −90° vers le haut. Sa longueur reste inchangée.
- Calque › Combiner les formes (réunir, soustraire, intersection, exclusion, fusionner les composants).
  Une forme à trous ou un trait à pointes compte pour un seul composant dans ces opérations
- Le contour d’une forme ou d’un cadre composé suit les bords qui subsistent après une réunion,
  une soustraction ou une intersection. En fusionnant des polygones fermés, Imagine conserve les
  coordonnées des sommets et des intersections. Les courbes et les tracés très complexes restent approchés.
- Calque › Arrondir les angles… ou Propriétés › Actions rapides arrondit les angles des formes tracées sélectionnées.
  L'aperçu montre les raccords sur les droites et les courbes. Les points lisses et les extrémités des tracés ouverts
  restent en place. Les formes dynamiques gardent leurs propres réglages de rayon.
- Avec Sélection de tracé, Contour du tracé ne contourne que les composants choisis.
- Avec Sélection de tracé ou Sélection directe, **Édition › Couper** coupe les points ou les composants choisis. Collez-les
  ensuite dans un autre tracé.
- Un point de tracé choisi part avec ses deux segments par **Suppr**. L'outil Suppression de point d'ancrage joint ses voisins.
- Avec Conversion de point, Alt + glisser sur un sommet ne tire qu'une tangente. Avec Suppression de point d'ancrage, **Entrée**
  cache le tracé enregistré choisi.
- Sur une forme, le premier clic de Suppression de point d'ancrage montre les points, le suivant en retire un.
- Avec Ajout de point d'ancrage, glissez pour courber le tracé ; la barre d'espace déplace le nouveau point.
- Avec Ajout de point d'ancrage sur une forme, Échap retire les points choisis ; un second Échap cache le tracé.

## Automatisation

- Panneau Actions : enregistrement des commandes de menu et des réglages de leurs boîtes, des gestes des panneaux Calques,
  Couches, Tracés et Historique et de ceux des outils de sélection, recadrage, déplacement, remplissage, texte et
  transformation (Déformation, marionnette et perspective comprises), réglages de Remplissage d’après le contenu ;
  transformations d’un tracé, dégradés modifiés sur l’image, œil des filtres dynamiques, Sélection rapide, Sélection
  d’objet, options de fusion et remplissages avec script ; traits de peinture en option, avec leur durée (Permettre
  l’enregistrement d’outil) ; Insérer des tracés ; format et
  emplacement gardés par Enregistrer sous et Exporter sous ; lecture (accélérée, pas à
  pas, avec pause), étapes et commandes de boîte de dialogue activables, points d'arrêt, Insérer une commande de
  menu, touches de fonction, mode Bouton, ensembles enregistrés et chargés ; Fichier › Automatisation › Traitement par
  lots (dossier ou fichiers ouverts, enregistrer et fermer ou dossier, dénomination des fichiers, journal des erreurs)
- Vous pouvez ouvrir, jouer et enregistrer les actions Photoshop (`.atn`), y compris celles qui en exécutent une autre. Les étapes qu’Imagine ne sait pas jouer sont
  conservées et signalées.
  L'enregistrement en PDF et en GIF non entrelacé se joue quand son dossier existe sur cet ordinateur.
- Fichier › Automatisation › Créer un droplet : une action et les réglages du traitement par lots enregistrés en
  droplet, avec un lanceur à côté (entrée `.desktop` sous Linux, `.command` sous macOS, `.cmd` sous Windows) ; les
  fichiers déposés dessus sont traités (`imagine --droplet fichier`)
- **Fichier › Scripts › Processeur d’images** traite les documents ouverts ou un dossier, sous-dossiers
  compris. Choisissez JPEG, PSD ou TIFF, seuls ou ensemble, et fixez les dimensions maximales de chaque
  format. L’action éventuelle s’exécute avant le redimensionnement. Charger et Enregistrer conservent
  la configuration dans un fichier JSON.
  - **Ouvrir la première image pour appliquer les paramètres** ouvre le premier RAW lisible dans Camera Raw.
    Son cadrage et ses réglages remplacent ceux des fichiers XMP suivants pour ce traitement uniquement.
    Les autres formats gardent leur rendu. Annuler ferme le traitement avant toute écriture.
  - Chaque format a son dossier. Vous pouvez reproduire l’arborescence source. Les fichiers existants sont
    conservés et les copies numérotées, sauf si vous cochez **Ignorer les fichiers existants**.
    La recherche exclut la destination située sous la source. Au même emplacement, elle ignore les JPG
    dans JPEG, les PSD dans PSD et les TIF dans TIFF. Le bilan par fichier s’enregistre au format texte.
- Fichier › Scripts › Chargement des fichiers dans une pile (un calque par fichier, le premier en haut)
- **Fichier › Scripts › Chargement de plusieurs fichiers DICOM…** crée un document à partir des fichiers
  du dossier choisi, sans parcourir les sous-dossiers. Imagine lit les images non compressées, le RLE
  sans perte, le JPEG de base sur 8 bits et le JPEG 2000 avec ou sans perte sur 8 ou 16 bits. Une image
  JPEG ou JPEG 2000 peut occuper plusieurs fragments. Les gris signés sont ramenés à la plage du document.
  Les fichiers `.dcm`, `.dc3`, `.dic`,
  `.dicom` et les fichiers sans extension signés DICM sont triés par nom, en tenant compte des nombres.
  Chaque image devient un calque numéroté, la première en haut. Un fichier à plusieurs images s’ouvre
  aussi de cette façon depuis **Fichier › Ouvrir**. La pile conserve les gris ou passe en RVB si elle
  contient une image couleur, et passe en 16 bits dès qu’une image est en 16 bits. Une erreur de lecture
  ou une annulation interrompt l’import sans créer de document partiel.
- Fichier › Importation › Images vidéo dans des calques : les images d'un dossier (et celles d'un GIF ou d'un WebP
  animé, les pages d'un TIFF) deviennent des calques du document actif
- Fichier › Scripts › Statistiques (médiane, moyenne, maximum… d'une pile d'images)
- Fichier › Scripts › Parcourir : lance un fichier script, un identifiant de commande par ligne (suivi si besoin des
  réglages de sa boîte en liste JSON, au format des actions : `filter.blur.gaussianBlur ["s:4.5"]`) ou une liste JSON
  d'étapes ; enregistré dans une action comme une seule étape qui nomme le fichier. L'ExtendScript de Photoshop (.js,
  .jsx) est refusé
- Fichier › Scripts › Gestionnaire d'événements de script : un script ou une action s'exécute au démarrage d'Imagine, ou
  quand un document est créé, ouvert, enregistré, fermé, imprimé ou exporté (ou à chaque événement)
- Édition › Alignement automatique des calques : six projections (automatique, perspective, collage, cylindrique, sphérique,
  repositionner), suppression du vignetage et distorsion géométrique ; Fusion automatique des calques : panorama ou pile
  d'images (mise au point étendue), tons et couleurs continus, remplissage des zones transparentes
- **Fichier › Automatisation › Photomerge** crée un panorama à partir d’un dossier ou des documents ouverts.
  Si aucune image ne s’aligne, la commande garde les sources dans des calques séparés. Quand la fusion
  est activée, des masques limitent les recouvrements et l’instantané initial conserve les sources sans masque.
  Le remplissage des bords nécessite un alignement.
- Fichier › Automatisation › Fusion HDR Pro : au moins deux expositions (fichiers, dossier ou documents ouverts) fusionnées
  en une image à grande gamme dynamique : expositions d'après l'EXIF (ou données à la main), alignement automatique,
  suppression des fantômes, et un résultat 32 bits ou 16/8 bits par Adaptation locale, Égaliser l'histogramme, Exposition
  et gamma ou Compression des tons clairs.
  L’aperçu réagit aux réglages de tonalité et à la suppression des fantômes. Il utilise les sources
  alignées, réduites si nécessaire. Sur les grandes images, les détails peuvent différer du résultat final.
  En 32 bits, l’aperçu affiche la radiance sans appliquer de réglage de tonalité.
  En 8 ou 16 bits, retrouvez les préréglages `.hdt` de **Virage HDR**. Choisissez **Adaptation locale**
  pour lisser les contours et modifier la courbe. L’histogramme montre la répartition des tons de l’aperçu.
  Sélectionnez un point intérieur puis cochez **Sommet** pour créer un angle.
- Fichier › Automatisation › Planche contact II (dossier, fichiers ou documents ouverts ; légendes en calques de texte ; aplatissement au choix ; pouces, cm ou pixels ; niveaux de gris, RVB, CMJN ou Lab, 8 ou 16 bits)
- **Fichier › Automatisation › Rogner et redresser les photos** repère les photos espacées sur un fond
  uniforme dans l’image fusionnée. Pour limiter la recherche, sélectionnez une partie du scan.
  Chaque photo s’ouvre redressée dans une copie numérotée, avec le mode, la profondeur, le profil
  et la résolution du scan. L’original reste intact. La commande est grisée en couleurs indexées
  ou si le calque actif ou l’un de ses groupes est masqué ou verrouillé pour les pixels.
- Après **Rogner et redresser les photos**, la première photo est au premier plan.
- Fichier › Automatisation › Correction de l'objectif : corrige un dossier d'images, avec un profil générique choisi selon la focale EXIF de chaque fichier ou un même profil LCP ou Lensfun pour tout le dossier.
  **Rechercher en ligne** permet de choisir un profil Lensfun. Imagine garde ce profil avec les réglages
  du lot et l’adapte aux EXIF de chaque fichier, même sans connexion. « Inclure tous les sous-dossiers » reproduit leur arborescence dans le dossier de destination.
- Panneau Actions : ensemble « Actions par défaut » ; Planche contact II : réglages enregistrés et relus
- Fenêtre › Montage : crée un montage (30 images à 30 i/s), le lit en boucle, déplace la tête de lecture et montre une piste par calque.
- Un document en Couleurs indexées ou Bitmap ne peut pas recevoir de montage.
- Cliquez sur la cadence du panneau Montage, comme **30 i/s**, pour la changer. Sans calque vidéo, la durée en secondes reste la même.
- Calque › Calques vidéo : un calque dont chaque image se retouche, vide ou d'après une image, un GIF ou un WebP animé, ou un TIFF de plusieurs pages ; insérer, dupliquer, supprimer, restaurer et recharger une image, remplacer et interpréter le métrage. Les fichiers vidéo (mp4, mov…) ne sont pas lus. Toutes les images sont gardées dans un fichier .imagine ; un PSD garde le montage et l'image actuelle.
- Un calque vidéo créé d'après un fichier se place au-dessus du groupe actif.
- Fichier › Exportation › Rendu vidéo : une suite d'images PNG numérotées, posées sur du noir.

## Ligne de commande

`imagine-cli` travaille sans écran. `convert` change un fichier de format, `info` décrit un document en JSON, `run` exécute
des commandes de menu, `batch` joue une action sur un dossier, `droplet` lance un droplet et `commands` résume les
commandes par groupe (`--all` les liste toutes, `commands select` montre un groupe). `run` et `info --detail` signalent un texte
que son cadre coupe, avec la taille qu'il lui faudrait.
Un fichier source n'est jamais remplacé sans `--in-place`. `imagine-cli <commande> --help` donne les options.
Les réglages se donnent par leur nom, comme dans photocraft-cli ; `imagine-cli commands ID` les montre. Sans réglages, un filtre
prend ses valeurs de départ. Les complétions et les pages de manuel sont installées sous Linux.

    imagine-cli convert photo.psd photo.webp --quality 85
    imagine-cli run photo.png --cmd image.adjustments.invert --out negatif.png
    imagine-cli run photo.png --cmd filter.blur.gaussianBlur --params '{"radius":2}' --out flou.png
    imagine-cli run photo.png --cmd filter.filterGallery --params '{"list":true}'
    imagine-cli batch --actions web.atn --action Réduire --in photos --out web --format jpg
    imagine-cli convert affiche.psd affiche.pdf --pdf-standard x4-2008 --pdf-bleed-mm 3

`--params '{"list":true}'` montre les effets de la Galerie de filtres ; chacun se joue aussi par `filter.gallery.EFFET`.

Avec l'AppImage, un lien nommé `imagine-cli` vers le fichier lance la ligne de commande.

Pour un PDF/X, `--pdf-output-profile` choisit le profil de l'imprimeur et `--pdf-keep-colors` garde celui du document.
Dans `imagine-cli run`, `file.saveAs` refuse un type qui ne garde pas tout le document. Ajoutez `--allow-loss`, ou employez
`file.saveACopy`.

### Piloter Imagine depuis un autre programme

`imagine-cli serve` garde une session ouverte, sans écran, et lit des demandes JSON, une par ligne :

    imagine-cli serve --automation-read-root photos --automation-write-root sortie
    {"id": 1, "method": "doc.open", "params": {"path": "photo.png"}}
    {"id": 2, "method": "engine.execute", "params": {"command": "image.adjustments.invert"}}
    {"id": 3, "method": "doc.save", "params": {"path": "negatif.png"}}

La méthode `methods` donne la liste. Avec `--port`, le programme écoute sur un port de cette machine.

`imagine-cli mcp` sert le protocole MCP, pour qu'un assistant modifie des images. Il demande les deux mêmes dossiers.

`imagine --control PORT` laisse un programme piloter la fenêtre ouverte ; `imagine-cli mcp --bridge PORT` y relie un
assistant.

- Rien n'écoute sans ces options, et le port n'est ouvert que sur cette machine (127.0.0.1).
- Un jeton est demandé. Il s'affiche au lancement, ou se garde dans un fichier avec `--control-token-file`.
- Les fichiers sont lus et écrits seulement dans les dossiers donnés. Sans dossier, aucun fichier.
- Les commandes qui ouvrent d'autres fichiers ou changent les préférences sont refusées.
- `imagine-cli run --control PORT --control-token-file FICHIER script.jsonl` joue un fichier de commandes dans la fenêtre ouverte.
  Chaque ligne est un objet JSON : `command`, puis au besoin `params` et `saveAs`. `saveAs` garde le résultat ; `"$nom"` ou
  `"$nom/champ"` le remet dans une ligne suivante, et `"$$nom"` écrit un vrai dollar. Le script est vérifié en entier avant
  la connexion et s'arrête à la première erreur, en donnant sa ligne. Ce qui est déjà fait reste fait.

## Fichiers, exportation et impression

- Exporter sous ne part que du bouton **Exporter** ; Entrée valide le champ en cours.
- Fichier › Tout enregistrer traite chaque document modifié une fois, puis revient à l'onglet de départ.
  Si vous annulez un enregistrement, les suivants continuent. Le bilan signale les documents qui restent à
  enregistrer, notamment ceux dont seule une copie aplatie a été écrite.
- Format à calques `.imagine` (calques, positions, masques, sélection, mode de couleur, profondeur et profil)
- Fichiers Photoshop (PSD et PSB) : ouverts et enregistrés avec leurs calques, groupes, masques, styles, calques de réglage,
  textes, formes, objets dynamiques, couches et profil. Les noms Unicode des tracés sont conservés dans les fichiers à calques
  avec compatibilité maximale. Imagine signale les rangées RLE trop longues et récupère les pixels du calque.
  Lors d'un réenregistrement au même format avec compatibilité maximale, Imagine conserve l'image fusionnée
  d'origine si elle est valide et que le contenu est resté inchangé, y compris après annulation d'une retouche.
- Pour **Correspondance de couleurs**, Imagine enregistre la table 3D et le profil ICC dont Photoshop
  se sert pour afficher l’effet. Si le profil manque dans un ancien PSD ou PSB, ouvrez le fichier
  dans Imagine et enregistrez une copie. La table doit encore être présente. Pour une table de 256³
  points, seule la grille du profil est rééchantillonnée à 255³.
- Un passage par `.imagine` conserve les blocs PSD inconnus, les ressources et les réglages non interprétés.
  Les échantillonnages de couleur, les groupes et les débords des tranches sont repris à l’enregistrement.
  Dans les préférences de gestion des fichiers, choisissez **Demander** pour décider à chaque enregistrement
  interactif si le PSD ou le PSB doit contenir une image fusionnée.
- Un objet lié enregistré par Imagine dans un PSD ou un PSB conserve une copie du contenu et le nom
  du fichier source. Imagine ne consulte pas les fichiers externes à l’ouverture.
  Si Photoshop n’a enregistré qu’un aperçu, repérez le lien manquant dans le panneau Calques et
  choisissez **Calque › Objets dynamiques › Rééditer le lien au fichier**. La source choisie
  remplace tous ses aperçus intacts avec leurs placements respectifs. Une seule annulation les rétablit.
  Si une transformation ou un filtre ne peut pas être restitué, Imagine conserve les aperçus.
  Pour un ancien lien créé dans Imagine que Photoshop refuse de réenregistrer (erreur −32005),
  ouvrez le document dans Imagine et enregistrez une copie.
  Le mode d’empilement et les réglages
  supplémentaires d’étalonnage et de vignettage de Camera Raw sont propres à Imagine.
- Les formes sans fond restent vectorielles. Les dégradés et les motifs des contours restent modifiables.
  Un texte sur un tracé reste sur son tracé dans le PSD et se modifie sur la courbe. Un texte dans une forme y devient un texte de paragraphe.
- Dans les fichiers PSD et PSB, Imagine reconnaît les cadres de Photoshop, vides ou avec une image.
  Après modification du tracé ou du contour dans Imagine, Photoshop retrouve un cadre modifiable.
  Les cadres dessinés dans Imagine, vides ou contenant un objet dynamique, sont aussi modifiables
  dans Photoshop et PhotoCraft. Un rectangle à coordonnées fractionnaires est enregistré comme
  un tracé libre pour éviter son arrondi dans Photoshop. Le lissage des courbes peut différer.
  Les anciens cadres de PhotoCraft, les cadres contenant plusieurs calques et les tracés incompatibles
  conservent leurs groupes, leur masque vectoriel et leur contour séparé.
- Fichiers OpenRaster (`.ora`) : ouverts et enregistrés avec leurs calques, groupes (isolés ou en passe-transmission),
  positions, noms, opacité, visibilité, modes de fusion (noms SVG et Krita) et verrous ; les autres calques sont enregistrés
  comme leurs pixels, masques appliqués
- Fichiers Krita (`.kra`, `.krz`) : ouverts avec leurs calques de peinture (RVB et niveaux de gris, 8 et 16 bits), groupes,
  masques de transparence, modes de fusion et profil ; les autres espaces de couleurs s'ouvrent comme l'image fusionnée de Krita
- Fichiers GIMP (`.xcf`, `.xcf.gz`) : ouverts avec leurs calques, groupes, masques de calque, modes de fusion, verrous,
  couleurs d'étiquette, couches alpha, sélection, repères, résolution et profil ; images RVB, niveaux de gris et indexées,
  8, 16 et 32 bits
- Les fichiers Affinity (`.af`, `.afphoto`, `.afdesign`, `.afpub`) s'ouvrent avec leurs pages et plans de travail, groupes, formes, textes,
  calques de pixels, masques et images placées, dans leur mode et leur profondeur : RVB, Niveaux de gris, CMJN ou Lab, en 8, 16 ou 32 bits. Si
  ce mode devait faire perdre un calque de réglage, le document reste en RVB 8 bits et Imagine le dit. Les effets de calque deviennent des styles de calque ; Niveaux, Courbes, TSL,
  Luminosité et contraste (en Courbes), Noir et blanc, Inverser, Recolorer et Correction sélective, des calques de réglage modifiables ; les
  flous gaussiens et l'Ajout de bruit, des calques de filtre ; les dégradés de transparence, des masques. Les autres réglages et filtres
  dynamiques ne sont pas repris ; Imagine dit ce qui manque ou n'est qu'approché. Le texte reste modifiable, avec sa mise en forme par
  paragraphe, le souligné, le barré, les capitales et les fonctions OpenType, même sur un tracé ou dans une forme. Le contour de tout un texte devient un Contour de
  calque. Un document CMJN garde son profil incorporé. Un cadre à plusieurs
  colonnes s'ouvre en une seule. Un tableau s'ouvre en groupe : un cadre de texte par case remplie et ses filets ; les fonds
  des cases ne sont pas repris. Le contenu des pages maîtresses et les numéros de page s'ouvrent sur chaque page. Un objet à plusieurs fonds ou
  contours s'ouvre en groupe, un calque de forme par fond ; un fond d'image devient un Motif. Le mode
  Moyenne devient Normal à moitié d'opacité, et Effacer un **Masquage** faible. Si le document ne se lit pas, son petit
  aperçu s'ouvre. Imagine n'écrit pas ce format : Enregistrer demande un nouveau fichier.
- Les fichiers Paint.NET (`.pdn`) s'ouvrent avec leurs calques, noms, visibilité, opacité et 14 modes de fusion.
  Le panneau Calques affiche les modes propres à Paint.NET quand le calque sélectionné les utilise.
  Le format `.imagine` les conserve tous. OpenRaster garde Réflexion, Lueur et Négation. En PSD ou PSB,
  Imagine signale les modes sans équivalent et les enregistre en Normal.
- Ouverture des formats lus par Qt et enregistrement en PNG, JPEG, TIFF et BMP. Un TIFF de plus de 4 Go est
  enregistré en BigTIFF, calques compris ; certains logiciels ne lisent pas cette forme.
- Imagine ouvre et enregistre les **WebP** même si le module WebP de Qt est absent. L’ouverture
  tient compte de l’orientation EXIF, de la transparence et du profil ICC. Pour charger chaque image
  d’un WebP animé dans un calque, utilisez **Fichier › Importation › Images vidéo dans des calques**.
- Les grands JPEG, progressifs compris, et les images OpenEXR se chargent par bandes directement dans les tuiles du calque pour
  limiter la mémoire nécessaire. Les images à réorienter d’après les données
  EXIF passent par le lecteur Qt.
- Dans **Options JPEG**, choisissez **Progressif** puis **3**, **4** ou **5** balayages. La taille
  estimée suit ce choix. Plus il y a de balayages, plus l’image apparaît par étapes dans un lecteur
  qui affiche le JPEG en cours de chargement. À qualité égale, le rendu final est le même qu’avec
  la ligne de base. Imagine mémorise le dernier nombre de balayages validé.
- Pour **JPEG 2000**, Imagine ouvre les fichiers `.jp2` et les flux bruts `.j2k`, `.j2c` et `.jpc`.
  Les flux bruts ne précisent ni le profil ni le rôle des couches. Imagine les interprète en gris
  ou en RVB, avec une transparence pour les flux à deux ou quatre composantes.
  **Fichier › Enregistrer une copie › JPEG 2000** crée un fichier JP2 en gris ou en RVB avec
  transparence et profil ICC facultatif. À **100 %**, les valeurs de l’image fusionnée en 8 ou
  16 bits sont conservées sans perte. Les documents 32 bits sont convertis en 16 bits.
- Imagine ouvre et enregistre les images fixes **JPEG XL** (`.jxl`) en RVB ou en niveaux de gris,
  avec transparence, en 8, 16 ou 32 bits flottants par couche. Choisissez **Fichier › Enregistrer
  une copie › JPEG XL**. La qualité **100 %** conserve sans perte les valeurs de l’image fusionnée.
  Réduisez-la pour compresser davantage. Laissez **Inclure le profil ICC** coché pour conserver
  le profil du document. Les animations et les couches supplémentaires séparées ne sont pas prises
  en charge.
- HEIF, HEIC et AVIF. Imagine ouvre l’image principale avec sa transparence et son profil ICC.
  Les sources 10 et 12 bits s’ouvrent en 16 bits. Les transferts HDR PQ et HLG ne sont pas reproduits.
  Les photos HEIC en grille, comme celles des iPhone, s’ouvrent sans garder deux fois l’image en
  mémoire (libheif 1.19 ou plus).
- Pour exporter en **AVIF**, choisissez **Fichier › Enregistrer une copie**, puis AVIF. Réglez la
  qualité de 1 à 100 et choisissez d’inclure ou non le profil ICC. L’image fusionnée conserve la
  transparence. La sortie est en RVB 8 bits pour les documents 8 bits et en RVB 10 bits pour les
  autres. Sans profil, les couleurs sont converties en sRVB. Le format est proposé à l’enregistrement
  si libheif dispose d’un encodeur AV1.
- Les TIFF conservent les calques, groupes et masques dans les blocs Photoshop, ainsi qu’une image
  fusionnée pour les autres lecteurs. Dans Options TIFF, choisissez RLE ou ZIP pour les calques, ou
  « Supprimer les calques et enregistrer une copie ». Le Processeur d’images conserve les calques.
  L’ouverture des TIFF Photoshop en ordre Intel conserve aussi les textes, les plans de travail,
  les formes, les cadres, les styles, les objets dynamiques incorporés et les filtres de la galerie
  en compression RLE ou ZIP. Les réglages tels que Niveaux, Courbes et Teinte/Saturation restent modifiables.
  Annotations, styles de groupe, montage et motifs 16 bits sont aussi lus et enregistrés en ordre Intel.
  Dans ces fichiers, les données abîmées ou inconnues d’Imagine sont écartées et signalées à l’ouverture ; les calques restent.
  Imagine conserve les références des objets liés sans consulter les fichiers externes. Si la source
  manque, l’aperçu reste visible. Une modification de ses pixels ou de sa position peut rompre le lien.
  Si la pile est illisible, Imagine ouvre l’image fusionnée avec un avertissement.
  Imagine lit aussi les TIFF à compression JPEG moderne en niveaux de gris, RVB ou CMJN
  8 bits, par bandes ou par tuiles, même lorsque les tables JPEG sont partagées.
- Enregistrer, Enregistrer sous et Enregistrer une copie valident la transformation en cours avant d'écrire le fichier.
  Après l'enregistrement d'une copie, l'original reste à enregistrer. Une action qui enregistre une copie ne remplace
  le fichier du document que si vous l'aviez accepté en l'enregistrant.
- Enregistrer, Enregistrer sous et Enregistrer une copie proposent les options de chaque format.
  - **JPEG** accepte une qualité de 0 à 12, avec les préréglages Faible, Moyenne, Élevée et Maximum.
    Le poids estimé suit le réglage de qualité, la couleur du cache et le format standard, optimisé ou progressif.
    Pour remplacer la transparence, choisissez le premier plan, l’arrière-plan, le blanc, le noir ou une autre
    couleur. « Sans » retire la transparence sans mélanger les couleurs à un fond.
  - **TIFF** propose les pixels entrelacés ou par couche, les compressions Sans, LZW, ZIP et JPEG,
    la pyramide d’images et la transparence. Le JPEG compresse avec perte l’image fusionnée, à une qualité
    de 0 à 12. Il accepte les images entrelacées en gris, RVB ou CMJN 8 bits de 65 500 pixels de large
    au maximum, sans transparence ni couche supplémentaire. Décochez **Enregistrer la transparence**
    pour placer l’image fusionnée sur du blanc. Les calques restent en RLE ou ZIP. Vous pouvez choisir
    l’ordre IBM PC (Intel) ou Macintosh, avec ou sans calques. Un bloc inconnu venu d’un PSD
    ne se convertit pas en ordre Intel : il n’est pas dans le fichier, et un avertissement le dit. L’ordre Macintosh le garde.
  - **Targa** enregistre les images couleur en 16, 24 ou 32 bits par pixel, avec ou sans compression RLE.
    Le mode 16 bits utilise cinq bits par couleur. Seul le mode 32 bits conserve la couche alpha.
  - **DDS** permet de choisir la transparence des calques ou une couche alpha. Avec une couche
    alpha, Imagine pose l’image sur du blanc avant d’appliquer cette couche. Sans compression,
    l’alpha garde ses 8 bits. BC1 applique un seuil de 50 %, BC2 conserve 16 niveaux et BC3
    compresse l’opacité par blocs. BC4 (gris) et BC5 (rouge et vert) ignorent l’alpha. Les mipmaps
    pondèrent les couleurs par l’opacité pour éviter les liserés.
- Une copie en PSD, en PSB ou en TIFF à calques peut laisser les couches alpha ; en PSD et PSB, elle peut aussi être
  aplatie. Les tons directs restent.
- Enregistrer demande avant de remplacer un fichier qu’une autre application a modifié depuis son ouverture ou son
  dernier enregistrement.
- Imagine estime la qualité d'un JPEG à l'ouverture. Si vous laissez le curseur à sa position initiale,
  Imagine réutilise cette valeur sans l'arrondir au cran affiché. Le document `.imagine` la conserve même
  si vous déplacez ou remplacez le JPEG d'origine.
- Targa, DDS, FITS, DPX, Cineon, Amiga IFF et Netpbm (PBM, PGM, PPM, PAM, PFM) : ouverts et enregistrés (image aplatie) ;
  QOI, PCX et DICOM (sans compression, RLE sans perte, JPEG de base ou JPEG 2000) : ouverts. Un Targa 32 bits s'ouvre en arrière-plan avec une couche « Alpha 1 », et la
  seule couche alpha est enregistrée comme alpha du Targa 32 bits. Les textures DDS non
  compressées et les formats BC1 à BC5 se lisent et s’enregistrent. Imagine ouvre aussi les DDS BC7 en
  RVBA sur 8 bits et les BC6H en RVB sur 32 bits flottants, en conservant les valeurs négatives des
  textures signées et les hautes lumières. À l’ouverture d’une texture cubique ou d’un tableau DX10,
  chaque face ou texture devient un calque nommé à pleine résolution. Seul le premier calque est visible.
  L’enregistrement DDS écrit une seule texture 2D. FITS : 8, 16 et 32 bits ; DPX : 8 à 16 bits
- FITS conserve les informations d'observation, notamment l'objet, le télescope, le temps de pose et les
  commentaires successifs. Les dimensions et le codage des pixels sont recalculés à l'enregistrement.
- DPX conserve le créateur, le projet, le copyright, la date de création, la caractéristique de transfert,
  la colorimétrie, le numéro d'image, la cadence et le code temporel. Vous pouvez enregistrer vos retouches
  en `.imagine` avant de revenir au format FITS ou DPX sans perdre ces métadonnées.
- Pour les FITS 32 bits, Imagine convertit les couleurs du profil en sRVB ou en sGray en virgule
  flottante. Les valeurs d'une image sans profil restent inchangées. Un PFM est enregistré en lumière linéaire, sans transparence.
- Ouverture des fichiers RAW des appareils photo (DNG, NEF, CR2, CR3, ARW, RAF, RW2, ORF, 3FR et autres,
  selon le boîtier). Imagine développe les données du capteur en ProPhoto RVB 16 bits. Le fichier `.xmp`
  du même nom est lu à l’ouverture. Édition › Préférences › Paramètres RAW par défaut permet de choisir le
  dématriçage, le profil de sortie, la profondeur, la résolution, la netteté et l’ouverture comme objet dynamique.
  Le traitement par lots utilise ces réglages sans ouvrir la boîte. Enregistrer sous conserve le RAW d’origine.
  Ouvrir en tant qu’objet dynamique incorpore le RAW au document `.imagine`. Un double-clic sur la
  vignette permet de reprendre le développement, même sans le fichier d’origine. Recadrage règle les
  quatre bords et l’angle. Enregistrer les paramètres écrit un XMP avec le cadrage. Les formats PSD
  et TIFF conservent uniquement l’image développée.
- PNG 16 bits ; TIFF en 8, 16 et 32 bits (RVB, niveaux de gris, CMJN, Lab) ; JPEG en niveaux de gris et CMJN ; OpenEXR et
  Radiance HDR en 32 bits
- Fichier › Ouvrir les parties EXR : les parties et groupes de couches d'un rendu OpenEXR à plusieurs parties ou à calques
  s'ouvrent en calques (filtre de vue stéréo, precomp de la passe beauty d'après les AOV)
- PDF (et fichiers Illustrator `.ai` qui contiennent un PDF) : chaque page devient un plan de travail ; résolution et pages
  à lire dans Préférences › Gestion des fichiers
- EPS et fichiers Illustrator `.ai` enregistrés sans PDF : le dessin s'ouvre en pixels dans un plan de travail à la taille de sa
  boîte englobante, sur fond transparent, à la résolution choisie pour les PDF. Une police du système remplace
  celle qui n’est pas dans le fichier. Imagine le signale et recherche les symboles de ZapfDingbats parmi les caractères
  Unicode disponibles sur le système.
- Dans un PSD, un calque de dégradé de bruit s’affiche avec les pixels de Photoshop tant que vous ne modifiez pas son dégradé.
- Enregistrer en PDF : les textes et les formes simples du haut de la pile restent des vecteurs, le texte se sélectionne ;
  une page par plan de travail. Le PDF garde le mode du document (RVB, niveaux de gris ou CMJN) et son profil ICC.
  Les tons directs sont écrits comme des encres en surimpression, et un document Multicouche comme ses seules encres. Un lecteur
  qui ne simule pas la surimpression ne montre que la dernière encre. Un ton direct nommé « All » ou « None » prend un autre
  nom dans le PDF, qui réserve ces deux noms
- Fichier › Ouvrir sous (le format choisi dans la boîte, quelle que soit l'extension) et Fichier › Automatisation › Adapter l'image
- Fichier › Assemblage (un dossier avec le document et son dossier Links)
- **Fichier › Informations** conserve le titre, l’auteur, sa fonction, la description, les mots-clés,
  le statut du copyright, sa mention et son URL. Imagine lit et écrit ces champs en XMP dans les PNG,
  JPEG, TIFF et WebP, et garde les autres informations du fichier. Les pages **Données de l’appareil photo**,
  **Historique** et **Données brutes** montrent ce que le fichier contient. Pour un JPEG, un paquet dépassant 65 504 octets est signalé avant de remplacer le fichier.
  Dans **Exporter sous** et **Exportation rapide**, vous pouvez retirer ces informations ou ne garder que
  l’auteur, sa fonction et les droits. Le Processeur d’images garde la mention de copyright et son statut en JPEG.
  La page **Données GPS** montre la position, l’altitude, la direction et l’heure enregistrées dans la photo.
- Fichier › Exportation › Exporter sous et Calque › Exporter sous (PNG, JPG, GIF, SVG, WebP, ICO ; taille de l'image et de la zone de travail, Tout mettre à l'échelle avec suffixes)
  Choisissez le calque et la taille à examiner quand plusieurs fichiers sont prévus. « Côte à côte »
  compare l’image avant compression au fichier relu, aux mêmes dimensions. La molette zoome autour du
  pointeur et le glisser déplace les deux vues ensemble. « 100 % » montre les pixels du fichier.
  Un double-clic ajuste l’image à la vue. Ces commandes ne modifient pas l’exportation.
  Dans un document à plusieurs plans de travail, cochez ceux à écrire. Chacun a son fichier, à son nom.
- En **WebP**, décochez **Sans perte** pour régler la qualité de 1 à 100.
  Le réglage 100 peut encore modifier les couleurs. Utilisez **Sans perte** pour
  les conserver. L’aperçu montre le fichier relu à la taille choisie.
- En **GIF** et en **PNG** avec **Fichier plus petit (8 bits)**, Imagine calcule
  une palette de 256 couleurs au maximum. Avec **Transparence**, les pixels à moins
  de 50 % d’opacité deviennent transparents. Les autres deviennent opaques sur
  un fond blanc en GIF et conservent leur couleur en PNG-8.
- Choisissez **SVG** pour obtenir un fichier autonome en sRVB. Dans un document RVB
  en sRVB, les formes unies à un seul tracé en haut de la pile restent modifiables,
  y compris avec un contour centré continu. Les calques sous ces formes, les photos
  et les effets complexes sont intégrés dans une image PNG. Utilisez **Calque ›
  Exporter sous** pour obtenir un fichier par calque, rogné à ses limites visibles.
- Dans **Fichier › Exportation › Préférences d’exportation**, choisissez **SVG** pour
  exporter le document en une commande. Décochez **Transparence** pour placer les
  zones transparentes sur un fond blanc. L’exportation rapide du menu Calque reste en PNG.
- Dans les mêmes préférences, choisissez **WebP** pour conserver la transparence
  et le profil. Le mode **Sans perte** est activé au départ. Décochez-le pour régler
  la qualité de 1 à 100. Le réglage JPEG reste indépendant. Choisissez **OpenEXR**
  pour conserver les valeurs HDR en lumière linéaire. Si vous saisissez une extension
  différente dans la boîte de destination, elle détermine le format du document exporté.
- Fichier › Automatisation › Modules externes Generator › Fichiers d'image (avec Préférences › Modules externes › Activer le générateur) : les calques
  nommés comme des fichiers (`logo.png`, `200% logo@2x.png`, `48x48 icones/a.png8`, `photo.jpg80%`, plusieurs séparés
  par des virgules ; un calque `default 50% bas/` pour des variantes) sont écrits dans un dossier `<document>-assets`,
  maintenant puis à chaque enregistrement
- Fichiers d'image : un calque qui a sa propre taille la garde dans toutes les variantes. Un « ? » dans un nom devient « _ ».
- Si deux calques écrivent le même fichier d'image, celui du bas le garde.
- Fichier › Exportation › Enregistrer pour le web (hérité) : aperçus Original, Optimisé, 2 et 4 vignettes avec poids et temps de téléchargement ; GIF, PNG-8, PNG-24, JPEG, WebP et WBMP ; paramètres prédéfinis, table des couleurs, cache, métadonnées, taille de l'image ; tranches avec page HTML
- Fichier › Exportation › Préférences d'exportation (format, qualité, emplacement dans un dossier `nom-assets`, métadonnées de l'exportation rapide)
- Image › Variables (Définir, Ensembles de données) et Image › Appliquer l'ensemble de données (avec aperçu) : la visibilité, le texte ou les pixels d'un calque (méthode, alignement, écrêtage ; un objet dynamique reçoit l'image comme contenu) liés à des ensembles de valeurs ; Fichier › Importation › Ensembles de données variables (CSV ou tabulations, codages Automatique, ISO Latin 1, Mac OS Roman, UTF-8, UTF-16) ; Fichier › Exportation › Ensembles de données sous forme de fichiers (un PSD par ensemble, nom de fichier à jetons, compatibilité Unix) (règles de PhotoCraft)
  L’exportation des ensembles de données montre sa progression, peut être annulée et signale les images manquantes.
- Dans **Fichier › Exportation**, les commandes **Calques vers fichiers**, **Compositions de calques vers
  fichiers** et **Plans de travail vers fichiers** proposent BMP, JPEG, PDF, PSD, Targa, TIFF, PNG-8 et PNG-24.
  Chaque commande mémorise ses réglages de format.
  **Compositions de calques vers fichiers** règle aussi la transparence et l'entrelacement du PNG-24, le BMP en 24 ou 32 bits,
  le codage ZIP ou JPEG du PDF et la compatibilité du PSD.
  - **PNG-8** écrit un fichier `.png` avec une palette de 256 couleurs au maximum. Vous pouvez activer
    l’entrelacement et la transparence. Les pixels à moins de 50 % d’opacité deviennent alors transparents.
    Les autres sont mélangés à du blanc. Sans transparence, le fond est blanc. Un document en Couleurs indexées
    garde sa table des couleurs.
  - **Targa** écrit un fichier `.tga` en sRVB sans profil ICC. Choisissez 32 bits pour garder les niveaux
    de transparence ou 24 bits pour poser les pixels sur du blanc.
  - Pour les calques, vous pouvez limiter l’export aux calques visibles, les rogner, régler la qualité JPEG
    et choisir la compression TIFF. **JPEG (fond blanc)** remplace la transparence de chaque TIFF
    par du blanc et active la qualité de 0 à 12. Pour conserver la transparence, choisissez Sans, LZW ou ZIP.
- Fichier › Exportation › Plans de travail vers fichiers et en PDF (un document à
  plusieurs pages ou un par plan, ordre des pages inversé, codage ZIP ou JPEG) : zones de chevauchement, arrière-plan, nom du plan dans une
  bordure, avec sa police, son style, son corps et sa couleur, et tons directs du document en PDF ; Affichage › Ajuster le plan de travail à l'écran, Afficher › Repères de plan de travail, Effacer les
  repères du plan de travail sélectionné
- **Fichier › Exportation › Tables de correspondance des couleurs** demande un arrière-plan et au
  moins un calque de réglage. Un calque Clarté et correction du voile doit d'abord être masqué : une table ne peut pas
  contenir un réglage qui lit les pixels voisins. Cochez un ou plusieurs formats (3DL, CUBE, CSP ou Profil ICC) et
  donnez un nom commun aux fichiers. Imagine demande confirmation avant de remplacer les fichiers existants.
  - En RVB, **Tous les calques visibles** remplace l’arrière-plan par une grille de couleurs pour
    le calcul. Les pixels, les groupes et les masques influencent le résultat à chaque point de la
    grille. Si l’image est trop petite, réduisez le nombre de points ou sélectionnez les réglages.
  - **Réglages sélectionnés** est proposé par défaut si la sélection ne contient que des réglages
    visibles du premier niveau. Cette portée ignore leurs masques et l’écrêtage. En Lab et en CMJN,
    le choix porte sur tous ces réglages ou sur la sélection. La table produite reste en RVB.
  - Choisissez de 7 à 256 points par axe (32 par défaut). À 256, seul le profil de liaison ICC RVB
    est limité à 255 points. Pour relire une table CUBE ou 3DL dans Imagine, restez à 129 ou moins.
  - Pour les rendus sombres, préférez CUBE ou CSP. Certains lecteurs 3DL déduisent la profondeur
    de la valeur la plus élevée et peuvent éclaircir ou refuser une table sur 12 bits.
- Fichier › Exportation › Tracés vers Illustrator (.ai)
- Calque › Copier CSS (classe, fond, rayon des coins, interlignage, opacité, position, taille et z-index comme les écrit Photoshop)
- Fichier › Imprimer et Imprimer une copie (position, mise à l'échelle du support, repères de coupe et de montage, étiquettes, émulsion vers le bas, négatif ; imprimante ou PDF).
  Dans un PDF, les tons directs sont imprimés comme des encres, ou sur leur propre page en séparations. Une imprimante ne les reçoit pas
  Vous pouvez ajouter une bordure et une couleur d’arrière-plan au papier.
  La gestion des couleurs revient à l'imprimante ou à Imagine (profil de l'imprimante, mode de rendu, compensation du point noir,
  aperçu de l'épreuve). Un document CMJN peut aussi s'imprimer en séparations.
- Calque › Copier SVG : le calque ou le groupe en SVG, formes et textes compris
- PDF : textes à plusieurs styles gardés en vecteurs
- Enregistrer en PDF : **PDF/X-1a**, **PDF/X-3** et **PDF/X-4** pour un imprimeur, avec le profil de sortie, la rogne et le fond
  perdu. La page est aplatie et les tons directs sont laissés de côté, avec un avertissement.
- Un PDF ordinaire garde les annotations du document, sauf avec des plans de travail. La version des plans de travail en PDF suit le
  profil ICC, jusqu'à PDF 2.0.
- GIF : une perte réglable allège le fichier.
