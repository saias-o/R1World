# Audit de l'illumination globale (Saida / R1World)

10 novembre 2026. Moteur au commit `12d195f`, jeu sur `main`.
Aucun fichier du moteur n'a été modifié et le jeu n'a pas été lancé.
Ce document pose les problèmes et propose une solution pour chacun ; le code viendra après.

## En bref

Les trois observations ont chacune des causes identifiées.

**« Elle est coûteuse. »** Le calcul des sondes lui-même est bon marché
(0,29 ms GPU par image sur la RTX 4070). Ce qui coûte, c'est la
**re-voxélisation de la scène** : 75 % du temps GPU de la GI et tous ses pics
(jusqu'à 13 ms sur la 4070). Elle tourne presque à chaque image, même caméra
immobile, pour trois raisons qui n'ont pas lieu d'être (P1, P2, P3).

**« Les ombres, même proches, sont cassées. »** Trois défauts se cumulent :

1. Chaque sonde tire toujours les mêmes rayons, et pas les mêmes que sa
   voisine. L'erreur de chaque sonde est donc figée et différente de celle d'à
   côté : des taches fixes. Le modèle donne 18 à 40 % d'écart le long d'un mur
   où la bonne réponse est constante, **Ultra compris** (P7).
2. Les sondes sont trop espacées pour dessiner une ombre : 2 m seulement dans
   une boîte de 22 × 6 × 22 m autour du joueur, puis 4, 8, 16 m (P8).
3. Là où les sondes voisines sont dans un mur, le calcul retombe sur le ciel
   ouvert ou sur du noir au lieu de s'appuyer sur les sondes valides (P9).

**« On la voit se charger devant nous. »** Ce n'est pas un retard de calcul :
une sonde qui entre dans le volume est tracée en 0,2 s environ. C'est la
**frontière entre deux résolutions** qui avance avec le joueur : chaque
cascade donne une réponse différente au même endroit (sol trop clair de 0 à
5 % à 2 m, de 6 à 11 % à 4 m, de 27 à 30 % à 8 m), donc l'éclairage change
quand on approche (P13). S'y ajoutent une convergence lente et relancée par le
streaming (P14).

**Pourquoi les corrections précédentes n'ont pas suffi.** Les tests de la GI
mesurent l'énergie reçue en quelques points de scènes synthétiques. Aucun ne
mesure la régularité de l'éclairage dans l'espace ni sa continuité quand on
avance. On peut donc les faire passer sans corriger ce que l'œil voit (P15).

## 1. Méthode

| Source | Ce qu'elle établit |
|---|---|
| Documents lus | `CLAUDE.md`, `docs/PLAN.md`, `docs/WORLD.md`, `docs/DEVELOPMENT.md`, `engine/AGENTS.md`, `engine/ROADMAP.md`, `engine/SPEC.md` §4.1 |
| Historique Git | Moteur : `ad2620b` (GI extérieure), `0fff10c` (scintillement), `7c5e03e` (High/Ultra), `7b33d9f` (cache des contributeurs) |
| Code lu en entier | `GIVolume`, `GIClipmap`, `GIContributors`, shaders `ddgi_*`, `gi_sampling`, `voxelize`, `lighting`, `ambient_occlusion_gi/upsample`, réglages du jeu |
| Traces existantes | `game/generated/building-review/walk-after.json` et `rivoli-1080-after.json` (RTX 4070, Paris, GI Auto, 600 images, 6 novembre) |
| Ordonnanceur réel hors ligne | `GIClipmap.cpp` du moteur compilé seul, piloté par des trajets simulés |
| Modèle des shaders | Port Python du tracé, du mélange et de la lecture des sondes, sur une rue dont la réponse exacte est connue |

Chaque affirmation porte son niveau de preuve :
**mesuré** (trace du jeu), **calculé** (code réel du moteur exécuté hors ligne),
**modélisé** (port des shaders), **lu** (code), **à confirmer** (demande une
capture en jeu).

Les scripts sont dans `game/generated/gi-audit/` (voir l'annexe).
Les fichiers cités sont sous `engine/shaders/` pour les shaders,
`engine/src/render/` et `engine/src/render/gi/` pour le C++ du moteur,
`game/native/world/` pour le jeu.

## 2. Ce que fait la GI aujourd'hui

Le moteur place des **sondes** sur des grilles qui suivent la caméra. Chaque
sonde lance des rayons dans une copie grossière de la scène en **voxels**
(petits cubes), retient la lumière reçue par direction, et les surfaces lisent
les sondes voisines. Cette lumière **remplace** l'ambiance et le ciel diffus
(`lighting.glsl:423`) : toute l'occlusion du ciel passe donc par les sondes.

R1World utilise le mode Follow (`game/scenes/earth.scene:220`) : six grilles
emboîtées (**cascades**) de 16 × 8 × 16 sondes, soit 12 288 sondes
(cinq grilles sur un GPU intégré).

| Cascade | Écart des sondes | Voxel | Boîte | Zone à plein poids |
|---|---|---|---|---|
| c0 | 2 m | 0,5 m | 30 × 14 × 30 m | 22 × 6 × 22 m |
| c1 | 4 m | 1 m | 60 × 28 × 60 m | 44 × 12 × 44 m |
| c2 | 8 m | 2 m | 120 × 56 × 120 m | 88 × 24 × 88 m |
| c3 | 16 m | 4 m | 240 × 112 × 240 m | 176 × 48 × 176 m |
| c4 | 32 m | 8 m | 480 × 224 × 480 m | 352 × 96 × 352 m |
| c5 | 64 m | 16 m | 960 × 448 × 960 m | 704 × 192 × 704 m |

La zone à plein poids ne fait que 23 % du volume de chaque boîte : le reste
est un fondu sur deux cellules vers la cascade suivante (**calculé**).
En hauteur, c0 n'est à plein poids que d'environ 4 m sous l'œil à 2 m
au-dessus : une façade est éclairée par c1 dès le premier étage.

Réglages par qualité (`Renderer.cpp:119`) :

Auto choisit un palier selon le GPU ; High et Ultra sont les choix du menu.

| Qualité | Sondes/image | Rayons | Lecture | Hystérésis |
|---|---|---|---|---|
| Auto, GPU intégré (Medium) | 128 | 40 | demi-résolution, 4 sondes | 0,8 |
| Auto, GPU dédié sans ray tracing (High) : **MX450** | 192 | 48 | idem | 0,8 |
| Auto, GPU dédié avec ray tracing (Ultra) : RTX 4070 | 256 | 64 | idem | 0,8 |
| High choisi | 1 024 | 96 | par pixel, 8 sondes | 0,6 |
| Ultra choisi | toutes | 128 | par pixel, 8 sondes, voxels 2× plus fins | 0,3 |

High et Ultra gardent le même écart de sondes et la même couverture
(SPEC §4.1). Ils ne peuvent donc pas corriger un défaut d'espacement.

## 3. Mesures

### Coût sur la RTX 4070 (traces existantes, GI Auto)

| Poste | Marche à Paris | Caméra fixe, Rivoli 1080p |
|---|---|---|
| GPU, image entière | 5,41 ms | 4,16 ms |
| GPU, GI (voxels + sondes) | 1,18 ms, p95 4,0, **max 13,4** | 0,57 ms, max 6,8 |
| dont voxélisation | 0,89 ms, p95 3,8, max 13,2 | 0,37 ms, max 6,5 |
| dont tracé des rayons | 0,26 ms | 0,18 ms |
| dont mélange | 0,03 ms | 0,02 ms |
| GPU, lecture demi-résolution | 0,12 ms | 0,08 ms |
| CPU, `GI/Prepare` | 1,27 ms, max 5,6 | 0,79 ms |
| Images où la voxélisation tourne | 545 sur 600 | 442 sur 600 |

La GI n'a pas été mesurée sur la MX450 dans son état actuel. Les seuls chiffres
disponibles viennent des documents (image de 45 à 22 ms après le cache des
contributeurs, PLAN) et ne séparent pas la voxélisation.

### Ordonnanceur (calculé avec le code réel)

| Palier | Période de rafraîchissement d'une sonde | Sonde entrante tracée en |
|---|---|---|
| Medium | 56 images (c0, c1), 112 (c2+) | ≤ 0,2 s |
| High (MX450) | 43 images (c0, c1), 85 (c2+) | ≤ 0,2 s |
| Ultra (RTX) | 32 images (c0, c1), 64 (c2+) | ≤ 0,2 s |
| High choisi | 8 images (c0, c1), 16 (c2+) | ≤ 0,2 s |

Une invalidation complète du volume remet 1 536 briques en file : 24 images
pour les revoxéliser au palier Ultra, 36 au palier High.

### Qualité (modèle : rue de 14 m entre deux façades de 18 m, ciel seul)

Le long d'une façade, à 1 m du mur, la réponse exacte est constante (0,320).

| Variante | Valeurs obtenues | Écart crête à crête |
|---|---|---|
| Actuel, Auto (64 rayons fixes par sonde, 4 sondes) | 0,252 à 0,380 | 24 à 40 % |
| Actuel, High (96 rayons, 8 sondes) | 0,284 à 0,404 | 23 à 37 % |
| Actuel, Ultra (128 rayons, 8 sondes) | 0,288 à 0,366 | 18 à 20 % |
| Un seul jeu de 64 rayons partagé par toutes les sondes | 0,256 ou 0,30 selon la position de la grille | 0 à 1 %, mais biais de −6 à −20 % |
| 64 rayons retournés à chaque mise à jour, accumulés | 0,320 à 0,338 | 4 à 6 % |

Erreur moyenne sur le sol de la rue, rayons accumulés, selon la cascade :

| Cascade | Sol | Façade |
|---|---|---|
| c0 (2 m) | +0,5 à +4,5 % | −3 à −7 % |
| c1 (4 m) | +6 à +11 % | −6 à −16 % |
| c2 (8 m) | +27 à +30 % | −12 à −31 % |

### Captures en jeu (10 novembre, RTX 4070, hors ligne, sans fenêtre)

29 captures dans `game/generated/gi-audit/captures/`, planches dans
`sheets/`, prises par `capture_gi.py` avec l'exécutable déjà compilé.
Dépouillement partiel : la série de la rue des Lombards n'est pas analysée.

- **P7 confirmé.** Vue `irradiance` de la place du Châtelet : en Auto le sol
  est couvert de taches en facettes de 2 à 4 m (`sheets/ground-irr.png`),
  écart de 22 % sur un sol dégagé où rien n'occulte. En Ultra il reste 11 %,
  en taches douces.
- **P13 non confirmé sur une place dégagée.** Les mêmes points du sol, vus à
  54, 34 puis 14 m, ne varient que de 1 à 5 % (`walk_points.py`). Le modèle
  prédisait l'écart dans une rue étroite : c'est la série `lomb-*` qui doit
  trancher, elle reste à lire.
- **P11 non visible** sur le champ ensoleillé de Lasné. À revoir à l'ombre.
- **P10 non tranché** : Auto et High diffèrent sur 3,5 % des pixels au pied de
  la façade (`sheets/foot-diff.png`), pas encore examinés de près.
- **Hors GI :** à Lasné, des objets en magenta (texture manquante, budget des
  assets décodés, PLAN §7) : 9 refus avec la GI coupée, 25 en Auto.
- En Ultra, le mur blanc d'une maison de Lasné prend une teinte verte nette
  (rebond de l'herbe), absente en Auto : à regarder avec P12.

## 4. Problèmes et solutions

### A. Coût

#### P1. Des objets qui bougent sont voxélisés comme du décor

**Constat (mesuré).** Caméra immobile, la GI reçoit 2 invalidations par image
en continu et revoxélise une brique à chaque image.

**Cause (lu, à confirmer).** Est exclu de la voxélisation ce qui est animé par
squelette ou porté par un corps physique non statique (`GIContributors.hpp:18`).
Un objet rigide attaché à un os ne l'est pas : pistolet du joueur
(`combat.cpp:58`), gilet, casquette et arme des policiers (`police.cpp:184`),
casque (`traffic.cpp:83`). Il bouge avec l'animation, donc son ancienne et sa
nouvelle boîte sont invalidées à chaque image (`GIVolume.cpp:124`).
Chaque brique invalidée est vidée puis tous les maillages qui la touchent sont
redessinés trois fois.

**Solution.** Seul le décor fixe contribue aux voxels. Deux règles génériques
dans le moteur : exclure tout descendant d'un `BoneAttachmentBehaviour` ou d'un
nœud animé, et rétrograder automatiquement un contributeur dont la pose change
plusieurs images de suite (il redevient contributeur après un temps de repos).
Un réglage par nœud reste possible (déjà prévu, ROADMAP §5).

**Vérification.** Compteur `GI/Invalidations` à 0 et `GI/VoxelBricks` à 0 sur
une vue fixe ; un test moteur avec un objet attaché à un os.

#### P2. Un changement du relief lointain invalide tout le volume

**Constat (mesuré).** Trois fois en deux secondes à l'arrivée à Paris :
1 472 briques remises en file à chaque fois, pics de voxélisation de 10,7 à
13,2 ms GPU sur la 4070.

**Cause (lu).** Dès qu'un niveau des anneaux de relief ou la liste de leurs
trous change, la GI invalide chaque cascade en entier (`GIVolume.cpp:151`).
Or le jeu change un trou à chaque tuile montée ou retirée et recharge un
niveau quand le joueur s'éloigne (`distant.cpp:200` et `:241`). Les anneaux
couvrent surtout ce qui est loin, mais c0 est revoxélisé aussi.

**Solution.** Invalider seulement la boîte de ce qui a changé : l'emprise du
niveau rechargé, et les trous ajoutés ou retirés (différence entre l'ancienne
et la nouvelle liste). `TerrainRingsNode` expose ces boîtes ; `GIVolume` les
passe à `invalidate`.

**Vérification.** Test du moteur : changer un trou n'invalide que les briques
qu'il recouvre. En jeu : plus de file à 1 472 briques au montage d'une tuile.

#### P3. Les cascades lointaines redessinent trop de géométrie, trop fine

**Constat (mesuré, lu).** Les pics de 10 à 13 ms tombent sur les images où une
cascade lointaine est revoxélisée. Une brique de c5 est un cube de 128 m : tous
les maillages qui la touchent sont dessinés, trois fois chacun (un passage par
axe, `GIVolume.cpp:276`).

**Cause (lu).** Un groupe de LOD contribue par son niveau **le plus fin**
chargé, quelle que soit la cascade (`GIContributors.hpp:34`). Un bâtiment Near
de milliers de triangles est donc dessiné dans c5, où un voxel fait 16 m.
Le repli sur un LOD grossier (`GIVolume.cpp:273`) ne concerne que les chaînes
de LOD d'un `MeshNode`, pas les groupes qu'utilise R1World.
Le budget se compte en briques, pas en géométrie dessinée.

**Solution.**
- Choisir le niveau selon la taille du voxel : le plus grossier dont l'erreur
  reste sous un demi-voxel. Pour c3 et au-delà, les boîtes Far suffisent.
- Ignorer un maillage plus petit qu'un voxel de la cascade.
- Compter le budget en triangles dessinés par image, et étaler une cascade
  lointaine sur plusieurs images.

**Vérification.** `--profile` sur le parcours `walk` : `DDGI/Voxelize` sans pic
au-dessus de 2 ms sur la 4070, puis la même mesure sur la MX450.

#### P4. Trois cascades sur six rapportent peu

**Constat (modélisé, lu).** À 8 m d'écart (c2) le sol est déjà trop clair de
27 à 30 %. À 16, 32 et 64 m (c3 à c5), avec des voxels de 4 à 16 m, une rue de
14 m fait entre un et trois voxels de large : la plupart des sondes sont dans
les bâtiments et ne comptent pas.

**Cause.** Ces cascades représentent la moitié des sondes, plus du tiers des
mises à jour, et l'essentiel du coût de voxélisation (P3).

**Solution.** Passer à quatre cascades au plus (2, 4, 8, 16 m, soit 240 m de
portée) et rendre au-delà l'éclairage du ciel sans sondes (l'ambiance actuelle
hors couverture). Le budget libéré va à c0 et c1. À dimensionner par mesure.

**Vérification.** Comparaison visuelle sur les vues de la galerie au-delà de
120 m, GI à 4 et à 6 cascades.

#### P5. La lecture par pixel fait double travail

**Constat (calculé, lu).** 77 % du volume de chaque cascade est en zone de
fondu : la plupart des pixels lisent deux cascades. En High et Ultra cela fait
8 sondes × 2 textures × 2 cascades = 32 lectures par pixel, à pleine
résolution (`gi_sampling.glsl:50` et `:102`).

**Solution.** Réduire le fondu à une cellule. Garder la lecture en
demi-résolution pour toutes les qualités, avec un agrandissement qui respecte
les normales (voir P10) ; High et Ultra y gagnent plus de sondes et de rayons,
pas un chemin par pixel séparé.

**Vérification.** `Scene/Opaque` en High avant et après, à vue fixe.

#### P6. Le palier Auto ne suit pas la puissance réelle

**Constat (lu).** Le palier est déduit du type de GPU
(`VulkanDevice.cpp:398`) : tout GPU dédié sans ray tracing est « High ».
La MX450 de référence (2 Gio) reçoit donc 6 cascades, 192 sondes et 48 rayons.
Il n'y a pas de régulateur (SPEC : « no adaptive GPU budget controller »).
Par ailleurs `GI/Prepare` reparcourt à chaque image la liste de tous les
contributeurs, environ 40 000 à Paris (`GIVolume.cpp:117`) : 1,27 ms CPU sur
la machine de développement, un travail proportionnel à la taille du monde.

**Solution.** Régler le budget de sondes et de triangles voxélisés sur le
temps GPU mesuré de la GI (moyenne glissante de `GPU/DDGI`), avec un plafond
par mode du jeu. Remplacer le parcours des contributeurs par une liste des
nœuds dont la pose a changé.

**Vérification.** `--profile` sur la MX450 : temps GPU de la GI sous le
plafond choisi, `GI/Prepare` proche de zéro sur une scène au repos.

### B. Ombres cassées

#### P7. Chaque sonde tire toujours les mêmes rayons, différents de sa voisine

**Constat (modélisé).** Voir le tableau de la section 3 : 18 à 40 % d'écart
crête à crête le long d'un mur où la réponse est constante, à toutes les
qualités. C'est la première cause des taches fixes.

**Cause (lu).** Le commit `0fff10c` a supprimé la rotation des rayons à chaque
image pour arrêter un scintillement. Chaque sonde garde désormais un jeu de
rayons fixe, brouillé par son numéro (`ddgi_trace.comp:10`). La SPEC le dit :
le bruit dans le temps a été échangé contre une erreur fixe dans l'espace.
Le scintillement venait d'ailleurs : la décision « sonde dans un mur » tient à
un seuil de 25 % de rayons (`ddgi_blend.comp:42`) et l'hystérésis adaptative
réagit au bruit d'une seule mise à jour (`ddgi_blend.comp:35`).

**Solution.**
- Une seule rotation, **partagée par toutes les sondes** et renouvelée à
  chaque mise à jour. L'erreur d'une image est alors la même pour les sondes
  voisines (pas de taches) et s'annule dans le temps par l'hystérésis.
- Classification stable : accumuler la part de rayons arrière dans le temps et
  décider avec deux seuils (invalide au-dessus de 30 %, valide sous 20 %).
- Convergence rapide déclenchée par les événements, pas par le bruit :
  l'ordonnanceur sait quelles sondes ont vu leur géométrie changer et le
  transmet au shader (le champ `w` du planning est libre).

**Vérification.** Le modèle (`ddgi_model2.py`) puis une mesure d'ondulation
le long d'un mur dans la scène `canyon` du moteur ; le cas `stability`
existant doit rester à zéro scintillement.

#### P8. Les sondes sont trop espacées pour dessiner des ombres

**Constat (calculé, modélisé).** Les sondes à 2 m ne valent pleinement que
dans 22 × 6 × 22 m autour du joueur. À 11 m devant lui commence le fondu vers
4 m, à 22 m vers 8 m. L'occlusion à l'écran (SSAO) ne porte qu'à 0,75 m.
Entre 0,75 m et l'écart des sondes, rien ne décrit l'ombre.

**Cause.** La GI remplace tout l'éclairage du ciel : la forme des ombres
indirectes ne peut pas être plus fine que la grille. Aucune qualité ne change
l'écart des sondes.

**Solution (structure, à décider, voir section 7).** Séparer les échelles :
- Les sondes ne portent plus que le lent : rebonds colorés et part de ciel
  visible à grande échelle.
- Le ciel lui-même reste calculé par pixel (les harmoniques du ciel, déjà
  dans le moteur), multiplié par cette part de ciel visible. En terrain
  dégagé le résultat est alors exactement celui sans GI, sans bruit.
- Le champ proche (1 à 8 m) vient d'une occlusion directionnelle par pixel :
  étendre la passe d'occlusion existante pour qu'elle fournisse une direction
  moyenne dégagée et un rayon plus long, au même nombre de lectures.

En attendant cette décision : recentrer c0 en hauteur (deux rangées sous
l'œil, six au-dessus) et ramener le fondu vertical à une cellule.

**Vérification.** Vues de rue de la galerie avec `SAIDA_GI_DEBUG=irradiance`,
avant et après.

#### P9. Sans sonde valide à côté, le calcul retombe sur le ciel ou sur du noir

**Constat (modélisé).** Dans le modèle, des points du sol de la rue reçoivent
le ciel ouvert en Auto (+222 %). Dans une pièce fermée, la face intérieure du
mur côté rue reçoit 0,28 à 0,39 au lieu de 0 quand une rangée de sondes tombe
dans l'épaisseur du mur. Le modèle n'applique pas le décalage de sonde décrit
plus bas : ce second chiffre est à confirmer en jeu.

**Cause (lu).** La couverture vaut quatre fois le poids des sondes valides
(`gi_sampling.glsl:76`) : sous 25 % d'appui, le reste vient de la cascade plus
grossière, puis du ciel non occulté (`lighting.glsl:439`). Les coins rentrants
et les pieds de mur, où l'occlusion devrait être la plus forte, sont justement
ceux qui ont le moins de sondes valides. À l'inverse, si tous les poids sont
minuscules, la somme est divisée par 0,005 et le résultat tend vers le noir.
Enfin une sonde logée dans un voxel plein est tracée 0,3 cellule plus loin
(`ddgi_trace.comp:78`), mais la lecture croit qu'elle est restée sur la grille
(`gi_sampling.glsl:25`) : ses distances de visibilité ne correspondent plus.

**Solution.**
- Normaliser par la somme des poids, sans plancher à 0,005.
- Couverture pleine dès qu'une sonde valide appuie ; le fondu vers la cascade
  suivante ne dépend que de la distance au bord.
- Remplir chaque sonde invalide avec la moyenne de ses voisines valides, pour
  qu'aucune cellule ne soit sans appui.
- Enregistrer le décalage de chaque sonde déplacée et l'utiliser à la lecture.

**Vérification.** Modèle (`ddgi_model4.py`), cas `room` et `canyon` du moteur,
puis les arcades de Rivoli en jeu.

#### P10. En demi-résolution, la lumière bave d'une surface sur l'autre

**Constat (lu, à confirmer).** L'agrandissement pondère ses quatre points par
la profondeur seulement (`ambient_occlusion_upsample.frag:43`). À la jonction
d'un mur et du sol, les profondeurs sont proches et les normales opposées :
l'éclairage du sol passe sur le pied du mur et inversement, sur deux pixels.
C'est l'endroit où l'œil attend une ombre de contact. La normale est
reconstruite depuis la profondeur (`ambient_occlusion_gi.frag:53`), donc
fausse sur les silhouettes.

**Solution.** Pondérer aussi par la ressemblance des normales, reconstruites à
pleine résolution au pixel d'arrivée. Coût : trois lectures de profondeur.

**Vérification.** Capture rapprochée d'un pied de façade, Auto contre High.

#### P11. L'herbe et les plantes lisent la sonde la plus proche

**Constat (lu, à confirmer).** Par sommet, sans interpolation
(`gi_sampling.glsl:121`). L'éclairage change d'un coup tous les 2 m, et
l'écart entre deux sondes voisines atteint 20 à 40 % (P7). Si la sonde la plus
proche est sous le sol, la valeur vient de la cascade suivante : des bandes
qui suivent les courbes de niveau sur une pente.

**Solution.** Interpoler quatre sondes par sommet pour l'herbe.
Ce chemin sert aussi aux arbres, qui ne doivent pas changer d'aspect : la
correction se limite à l'herbe tant que la décision n'est pas prise (section 7).

**Vérification.** Vue d'une prairie en pente, mode `irradiance`.

#### P12. Défauts de la scène en voxels

**Constat (lu).**
- Le feuillage est écrit avec une opacité de 0,4 (`GIVolume.cpp:275`) mais un
  rayon s'arrête dès 0,25 (`ddgi_trace.comp:47`) : un arbre est un bloc plein.
  La SPEC annonce une opacité réduite que le tracé n'applique pas.
- Les trois écritures d'un voxel ne sont pas ordonnées (`voxelize.frag:27`) :
  la couleur d'un triangle peut se retrouver avec la normale d'un autre.
- Le rayon d'ombre solaire part d'une face de voxel : sur un toit en pente ou
  un talus, l'escalier des voxels ombre le voxel voisin.
- Les distances de visibilité sont plafonnées à 200 cellules
  (`ddgi_trace.comp:118`), alors qu'aucune lecture ne dépasse 1,73 cellule.

**Mesure du dernier point (modélisé).** Dehors, aucun effet. À travers un mur
mince, plafonner à 2,6 cellules réduit la fuite maximale de 0,100 à 0,032 ;
avec 16 texels de visibilité et un exposant de 50, à 0,008.

**Solution.** Traiter l'opacité comme une transmission le long du rayon.
Écrire couleur et normale dans une seule texture, ou choisir le triangle le
plus couvrant. Décaler le départ du rayon d'ombre selon la normale stockée.
Plafonner les distances à 1,5 diagonale de cellule.
Le premier point change l'éclairage sous les arbres : voir la section 7.

**Vérification.** Cas `room` du moteur ; vue d'une rue plantée.

### C. Chargement visible

#### P13. La frontière entre deux cascades se voit et avance avec le joueur

**Constat (modélisé).** Voir le second tableau de la section 3. Entre c2 et
c0, le sol s'assombrit d'environ 20 % et les façades s'éclaircissent de 10 à
25 %.
Ces frontières sont à 11–15 m, 22–30 m et 44–60 m devant le joueur. Elles
existent à toutes les qualités, puisque l'espacement est le même.

**Cause.** Chaque cascade a ses propres voxels (0,5, 1, 2 m) et son propre
écart de sondes : elle ne voit pas la même scène, donc ne donne pas la même
occlusion. L'ordonnancement n'y est pour rien (section 5).

**Solution.** Celle de P8 : si l'occlusion vient d'un terme par pixel,
identique à toute distance, les sondes ne portent plus que des rebonds lents
dont l'écart entre cascades est faible. Sans ce changement, on ne peut que
repousser la frontière (c0 plus large) et l'adoucir, pas la supprimer.

**Vérification.** Séquence de captures en avançant de 60 m vers une façade,
caméra et heure fixes.

#### P14. La convergence est lente, et le streaming la relance sous nos yeux

**Constat (calculé).** Avec une hystérésis de 0,8, il faut une dizaine de
mises à jour pour atteindre 90 % d'un changement modéré. Une sonde de c0
est mise à jour toutes les 32 images sur la 4070 (5,5 s à 60 images/s) et
toutes les 43 images sur la MX450 (15 s à 30 images/s) ; le double pour c2 et
au-delà. Chaque rebond supplémentaire demande un tour de plus.

**Cause (lu).** 12 288 sondes pour 192 à 256 mises à jour par image.
Et chaque événement de streaming relance le processus dans le champ de vision :
le niveau Near d'un bâtiment, chargé vers 75 m, remplace le Mid comme
contributeur et invalide son emprise dans les six cascades (P3) ; chaque objet
de rue monté fait de même ; chaque tuile montée invalide tout (P2).

**Solution.**
- Une représentation GI stable par objet et par cascade (P3) : un LOD plus fin
  qui arrive ne change rien si le niveau retenu est déjà chargé.
- Moins de sondes (P4) et priorité à celles qui sont proches et dans le champ.
- Hystérésis haute au repos, basse seulement pour les sondes dont la
  géométrie vient de changer (P7).

**Vérification.** `clipmap_probe` hors ligne pour les périodes ; en jeu,
`GI/Invalidations` pendant un trajet sans changement de tuile.

### D. Vérification

#### P15. Les tests ne mesurent pas ce que l'œil voit

**Constat (lu).** `tools/verify_global_illumination.py` compare l'énergie
moyenne de carrés de 8 × 8 pixels en quelques points, sur des scènes
synthétiques à une seule cascade. Rien ne mesure l'ondulation le long d'une
surface, l'écart entre cascades, ni la stabilité pendant qu'une tuile se monte.
Le commit `7c5e03e` a pu annoncer ses cas au vert avec les défauts ci-dessus.

**Solution.**
- Des vues GI dans la galerie du jeu (`tools/gallery.py`) : rue étroite,
  arcades, prairie en pente, rue plantée, chacune en rendu normal et en mode
  `irradiance`, à caméra, heure et météo fixes.
- Deux mesures dans le corpus du moteur : ondulation le long d'un mur (P7) et
  écart de valeur au passage d'une cascade (P13).
- Le modèle Python reste l'outil pour essayer un réglage sans lancer le moteur.

## 5. Soupçons écartés

- **Retard de l'ordonnanceur.** Écarté (calculé) : une sonde entrante est
  tracée en 0,25 s au plus à pied comme à 50 km/h, à 30 et 60 images/s. Seul c0
  prend du retard à 30 m/s sur les paliers bas (jusqu'à 10 cellules).
- **Plafond des distances de visibilité comme cause des ombres cassées
  dehors.** Écarté (modélisé) : aucun effet dans la rue ni sous une arcade.
  Il ne joue qu'à travers un mur mince (P12).
- **Nombre de rayons.** Passer de 64 à 128 rayons fixes ne réduit l'écart que
  de 40 à 20 %. C'est la répartition des rayons qui compte, pas leur nombre (P7).

## 6. Ordre de travail proposé

**Lot 0 : voir avant de toucher.** Les vues GI de la galerie et un
`--profile` sur la MX450 (P15). Demande de lancer le jeu, donc ton accord.

**Lot 1 : défauts, sans changer l'architecture.**
P7 (rayons partagés et retournés), P9 (appui des sondes), P1 (objets mobiles),
P2 (invalidation du relief), P10 (agrandissement avec normales), le plafond
de P12. Chacun se vérifie d'abord hors écran. C'est le lot qui doit faire
disparaître les taches fixes près du joueur et les pics de coût.

**Lot 2 : coût de structure.**
P3 (LOD par taille de voxel, budget en triangles), P4 (quatre cascades),
P5 (une seule lecture), P6 (budget réglé sur le temps mesuré), P14.

**Lot 3 : séparer les échelles.**
P8 et P13. C'est le seul lot qui supprime la frontière entre cascades et qui
donne des ombres indirectes à l'échelle du mètre. Il change le rôle des
sondes : à décider avant de le commencer.

Les lots 1 et 2 sont utiles quel que soit le choix du lot 3.

## 7. Décisions à prendre

1. **Lot 3.** Accepter que le ciel soit calculé par pixel et que les sondes ne
   portent que les rebonds et la part de ciel visible ? L'occlusion à l'écran
   aurait un rayon plus long, ce qui change son aspect actuel.
2. **Portée.** La GI doit-elle couvrir au-delà de 240 m ? Sinon c4 et c5
   disparaissent (P4).
3. **Arbres.** P11 et P12 modifient la lumière que reçoivent l'herbe et les
   arbres, et l'ombre indirecte sous les arbres. Les arbres restent-ils
   strictement inchangés, herbe seule corrigée ?
4. **MX450.** En mode Standard, la GI Auto y est active au palier High.
   Quel plafond de temps GPU lui donner, ou la couper sur ce matériel ?
5. **Captures.** À quel moment puis-je lancer les vues de la galerie ?

## 8. Limites de cet audit

- Aucune image du jeu n'a été regardée. Les défauts P10, P11 et l'effet
  visible de P12 sont déduits du code.
- Le modèle ne contient que le ciel, sans soleil ni rebond, sur une rue droite
  à géométrie exacte. Il isole les sondes et leur lecture ; il ignore les
  trous de voxélisation et les matériaux. Ses pourcentages donnent un ordre de
  grandeur, pas la valeur en jeu.
- Les coûts viennent d'une RTX 4070. Rien n'est mesuré sur la MX450.
- L'attribution des 2 invalidations par image aux objets attachés aux os (P1)
  est la lecture la plus probable, pas une mesure.
- Les solutions ne sont pas chiffrées en gain : elles le seront par les
  mesures de chaque lot.

Les Radiance Cascades ne sont pas proposées (ROADMAP §5 du moteur).
Quand le code sera écrit, `engine/SPEC.md` et `engine/ROADMAP.md` porteront
l'état et les travaux, comme l'exige `engine/AGENTS.md` ; ce document reste
dans le dépôt du jeu.

## Annexe : reproduire

Depuis `game/generated/gi-audit/`, sans fenêtre et sans GPU.

```powershell
python gi_trace.py ..\building-review\walk-after.json ..\building-review\rivoli-1080-after.json
python gi_dump.py ..\building-review\walk-after.json 0 60
```

```powershell
$env:PATH = 'C:\msys64\ucrt64\bin;' + $env:PATH
g++ -O2 -std=c++20 -I..\..\..\engine\src -I..\..\..\engine\third_party\glm clipmap_probe.cpp ..\..\..\engine\src\render\gi\GIClipmap.cpp -o clipmap_probe.exe
.\clipmap_probe.exe
```

```powershell
python ddgi_model.py
python ddgi_model2.py
python ddgi_model4.py
```

| Script | Rôle |
|---|---|
| `gi_trace.py`, `gi_series.py`, `gi_dump.py` | Coûts et compteurs GI d'une trace `--profile` |
| `clipmap_probe.cpp` | Périodes, latences et invalidations avec le vrai `GIClipmap` |
| `ddgi_model.py` | Rue, rayons fixes ou accumulés, par cascade |
| `ddgi_model2.py` | Jeu de rayons partagé |
| `ddgi_model3.py`, `ddgi_model4.py` | Arcade, mur mince et pièce fermée |

Les modèles prennent plusieurs minutes chacun.
