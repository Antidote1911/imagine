# Retouche beauté

Retouche beauté atténue les irrégularités de lumière, les rougeurs locales et les petits reflets tout en conservant le grain de peau. Imagine crée un calque de pixels nommé **Retouche beauté** au-dessus de la source.

## Utilisation

1. Dans la version d’Imagine qui accompagne ce module, ouvrir **Filtre › Modules externes › Installer un module externe…** et choisir [beauty-retouch.wasm](beauty-retouch.wasm). Pour reconstruire le module depuis le C, lancer `./build.sh` avec Clang et wasm-ld.
2. Activer la vignette du calque de pixels et la couche composite RVB. Si le fond, les vêtements ou le maquillage ont des teintes proches de la peau, sélectionner la zone du visage à traiter. Une sélection progressive permet de fondre la correction aux bords.
3. Ouvrir **Filtre › Modules externes › Retouche beauté…**. Examiner une joue, les cils et le bord du nez à **100 %** (molette pour zoomer, glisser pour se déplacer). Tirer la ligne **Avant/après** pour comparer avec l’original, puis valider. Avec une sélection, seule sa zone est calculée, ce qui accélère aussi la validation.

La version 2.1 ajoute quatre préréglages. **Naturel** réduit le lissage et le rayon, **Gros plan**
augmente le rayon sans lisser fortement les pores. **Rougeurs** et **Brillances** isolent la correction
correspondante et coupent le lissage. Chaque préréglage rétablit l’affichage du résultat.
Les onglets **Lissage**, **Teint** et **Masque** partagent le même aperçu. Un changement manuel
affiche **Personnalisé**. Choisir **Par défaut** restaure les valeurs du tableau.

| Réglage | Effet |
|---|---|
| Lissage fin (0–100, défaut 15) | Atténue le grain et les pores. À garder bas pour éviter l’effet plastique. |
| Lissage moyen (0–100, défaut 50) | Atténue les petites irrégularités, à l’échelle du rayon. |
| Lissage large (0–100, défaut 40) | Atténue les plaques et les ombres douces, jusqu’à trois fois le rayon. |
| Seuil (0–100, défaut 40) | Relief à partir duquel un écart compte comme un contour. L’augmenter lisse davantage, le baisser protège mieux le modelé. |
| Rayon (0–10 px, défaut 5) | Taille des détails moyens ; les deux autres lissages en dépendent. L’augmenter pour un visage cadré de près ou une photo très détaillée. |
| Corriger les rougeurs (0–100, défaut 50) | Rapproche la couleur d’une petite zone plus rouge de celle de son voisinage. Une joue uniformément chaude garde sa couleur. |
| Corriger les brillances (0–100, défaut 0) | Assombrit les petits reflets et leur rend la teinte de la peau voisine. Les voisinages très contrastés (dents, yeux, mèches) sont évités. Un reflet bien plus large que trois fois le rayon n’est pas reconnu. |
| Cibler la peau (activé) | Pondère les pixels selon leur couleur. Sous une lumière colorée, sélectionner la peau à la main et décocher cette case. |
| Teinte de peau (0–50, défaut 22) | Centre du ciblage, en degrés : 0 pour le rouge, 50 pour un ocre jaune. |
| Plage de teintes (0–100, défaut 50) | Largeur du ciblage autour de cette teinte. La réduire pour écarter des lèvres, des cheveux ou un vêtement. |
| Adoucissement du masque (0–12 px, défaut 3) | Fond les bords du masque et en retire le bruit. |
| Affichage (Résultat, Masque de peau) | « Masque de peau » montre en blanc ce qui sera traité. **Revenir à « Résultat » avant de valider**, sinon le calque créé contient le masque. |

Pour régler le ciblage, choisir d’abord **Affichage : Masque de peau**, ajuster la teinte, la plage et l’adoucissement, puis revenir à **Résultat**.

L’original et le résultat sont conservés dans le fichier **.imagine**. Un arrière-plan opaque ordinaire reste visible sous la copie, dont on peut alors doser l’opacité ou peindre le masque. Pour les autres calques, Imagine masque l’original afin de préserver le rendu des transparences et des effets. Pour retrouver cet original, masquer la copie et réafficher la source. Pour changer un réglage après validation, masquer le résultat précédent, réafficher et sélectionner la source, puis relancer le module. Sur un autre hôte ABI v1, ou une version antérieure d’Imagine, dupliquer le calque manuellement avant application.

## Choix de retouche

Le correcteur manuel permet de choisir les imperfections passagères à retirer et les marques à garder. Le *dodge & burn* éclaircit ou assombrit localement la peau pour égaliser son modelé. La séparation de fréquences donne un contrôle distinct sur les tons et sur les détails fins. Le module automatise l’uniformisation locale et laisse à la personne qui retouche le choix d’effacer une marque au correcteur. [Formation Beauty Retouch](https://retouchingacademylab.com/learn/beauty-retouch/) · [Séparation de fréquences et correcteur](https://retouchingacademy.com/skin-retouching-tips-for-beginners-frequency-separation/)

Portraiture propose un masque de peau et un lissage sélectif. Beauty Box Photo distingue notamment le masque, l’intensité du lissage et la préservation des petits détails. Ici, le ciblage repose sur la couleur des pixels. Un objet ocre peut donc être inclus, et une peau éclairée en bleu peut être écartée. La sélection du document permet de préciser la zone à corriger. [Imagenomic Portraiture](https://www.imagenomic.com/Products/Portraiture) · [Manuel Beauty Box Photo](https://digitalanarchy.com/manuals/BeautyBoxPhoto3-manual.pdf)

Le lissage est un filtre guidé calculé à trois rayons et pondéré par le masque de peau et l’alpha. Les écarts entre deux rayons forment les bandes fine, moyenne et large, dosées séparément. Des tables de sommes rendent le coût indépendant du rayon, et toutes les sommes sont entières : le résultat ne dépend pas du découpage en bandes. La marge de 72 pixels couvre deux fois le rayon large et l’adoucissement. Le module déclare 64 Mio de mémoire au plus, ce qui permet à Imagine de traiter davantage de bandes en parallèle.
