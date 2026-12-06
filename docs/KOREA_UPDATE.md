# Corée — monuments, règles de contenu et références

Les monuments sont des recettes de `game/tools/r1/landmark_recipes_korea.py`,
enregistrées dans `game/tools/r1/landmarks.py` et cuites par
`python -m r1.landmarks` dans `game/assets/world/landmarks/`. Les profils
régionaux et les règles résidentielles sont dans `game/assets/world/atlas.json`.
Les observations de dimensions, d'usages et de formes de toit priment sur tout
ce qui suit (CLAUDE.md règle 4).

## Monuments

Seize lieux, dix au Sud et six au Nord, chacun ancré sur son élément OSM et
mesuré d'abord, puis proportionné sur des photographies datées et localisées à
l'échelle d'une cote mesurée. Chaque recette nomme dans sa docstring ce qui est
mesuré, publié ou lu sur photo. Aucun modèle téléchargé ni photogrammétrie.

| Lieu | Élément OSM | Hauteur | Sommets (0 / 1 / 2) | Mesures et références |
|---|---|---:|---|---|
| Gwanghwamun | way 170199440 | 22,6 m | 6 600 / 1 852 / 548 | socle OSM 31,1 × 13 m ; passages publiés ; photo frontale (Huntsmanleader, 20 déc. 2023, CC0) |
| Geunjeongjeon, cour, galerie, Geunjeongmun | way 170199428 | 28,5 m | 20 478 / 5 078 / 1 536 | relevé 3D OSM du pavillon ; plan de 1930 (B004580, domaine public) ; photo (Basile Morin, 5 juin 2024, CC BY-SA 4.0) |
| Gyeonghoeru | way 170199469 | 22,9 m | 5 906 / 2 164 / 144 | 7 × 5 travées, 48 piliers de 4,7 m publiés ; photo du relevé de 1930 (B004674, domaine public) |
| Sungnyemun | relation 10647050 | 23,1 m | 9 216 / 1 844 / 400 | emprise du toit OSM 34,3 × 21,5 m ; photo de 2013 (CC BY-SA 3.0) |
| Heunginjimun et son ongseong | way 765957003 | 21,3 m | 9 508 / 2 206 / 582 | emprise OSM du socle et de l'ongseong |
| N Seoul Tower | relation 16474080 | 236,7 m | 2 566 / 1 355 / 802 | 236,7 m, antenne de 101 m, observatoire vers 136 m (Structurae, CTBUH), fût de 10 m et observatoire de 30 m (great-towers.com) ; photo lointaine (Devianagloria, 11 sept. 2023, CC BY-SA 4.0) |
| Lotte World Tower | way 879571752 | 554,5 m | 1 038 / 484 / 484 | plan et joints OSM ; effilement publié (KPF, ENR) ; silhouette (Ox1997cow, 12 mai 2019, CC BY-SA 3.0) |
| Cheomseongdae | way 382132601 | 9,17 m | 796 / 296 / 193 | 9,17 m, Ø 4,93 et 2,85 m, 27 assises, fenêtre de 95 cm (Encyclopédie de la culture coréenne) ; courbe mesurée sur photo frontale (Bernard Gagnon, 6 oct. 2022, CC0) |
| Seokgatap | node 6227294714 | 10,75 m | 1 767 / 856 / 532 | toits dans le rapport 8 : 7 : 6 (relevé photogrammétrique, 1984) ; photo frontale du CHA (28 oct. 2009, KOGL type 1) |
| Dabotap | node 6227294715 | 10,4 m | 4 385 / 805 / 649 | 10,4 m sur un socle de 7,4 m (étude géotechnique) ; photo d'angle (Bernard Gagnon, 6 oct. 2022, CC0) |
| Hôtel Ryugyong | way 407995274 | 330 m | 1 887 / 1 150 / 765 | ailes de 100 × 18 m inclinées à 75°, cône de 40 m (Wikipedia, Koryo Group) ; socle et axes des ailes : contour OSM à symétrie d'ordre 3 ; photos (Christophe95, 13 oct. 2018, CC BY-SA 4.0) |
| Tour du Juche et groupe statuaire | way 31647011 | 170 m | 3 923 / 2 500 / 2 269 | relevé OSM des dix-huit gradins, du col doré et de la torche ; groupe de bronze de 30 m (way 594906119) ; photo (Bjørn Christian Tørrissen, 17 mars 2014, CC BY-SA 3.0) |
| Arc de triomphe de Pyongyang | node 3737102551 | 60 m | 3 346 / 900 / 368 | 60 × 50 m, arches de 27 m (publié) ; corniche et gradins OSM ; photo (Uwe Brodrecht, 9 oct. 2015, CC BY-SA 2.0) |
| Taedongmun | way 398135432 | 18,2 m | 8 184 / 1 580 / 318 | toit inférieur OSM 25,4 × 14,4 m ; photo frontale (David Stanley, 8 oct. 2010, CC BY 2.0) |
| Monument de la Fondation du Parti | way 1066389749 | 50 m | 1 490 / 735 / 617 | relevé OSM des parties (anneau de 49,5 m, trois poings) ; photo de l'ouest (Bjørn Christian Tørrissen, 17 mars 2014, CC BY-SA 3.0) |
| Paldalmun (Suwon) | way 1024560873 | 20,1 m | 9 180 / 2 228 / 764 | socle et ongseong OSM (26,2 × 12,1 m ; anneau de 39 m, porte de 10 × 6 m) ; photo sud (Mobius6, 29 sept. 2024, CC BY-SA 4.0) |

`test_landmarks.py` vérifie les budgets des trois niveaux (32 768 / 12 288 /
4 096 sommets), les albédos, la hauteur officielle et celle de la silhouette au
niveau 2.

**Résidence.** Le jeu réserve aux monuments 5 % de la part des neuf tuiles
résidentes dans l'arène `GeometryRegistry` (`world/lifecycle.cpp` :
1 048 576 × 0,85, moins la police, soit environ 42 300 sommets). Le quartier le
plus chargé est Gyeongbokgung : la première capture de Gwanghwamun a été
refusée, l'arène saturant (1 048 561 sommets sur 1 048 576) pendant le
remplacement d'une tuile dense alors que les monuments y prenaient 42 664
sommets au niveau 0, plus leurs voisins lointains : au-delà de la réserve.
Les trois modèles ont été allégés
sans changer leur silhouette (faîtages des arêtiers à demi-pas, poteaux
octogonaux lisses, consoles et balustres plus espacés, toits secondaires moins
découpés) : 32 984 sommets au niveau 0, environ 36 000 avec les niveaux
lointains de Sungnyemun, Heunginjimun et de la N Seoul Tower.

Le vocabulaire `r1/sculpt.py` gagne `eaved_roof` : toit de tuiles coréen
en croupe (우진각), à demi-croupe (팔작), à pignons (맞배) ou en pavillon
(모임), aux égouts relevés aux angles (앙곡) et avancés en plan (안허리),
avec sous-face, rives de chevrons, faîtages enduits et épis (취두). Un toit
en croupe peut s'arrêter à mi-pente (`upto`) : le toit inférieur des portes
et pavillons à deux toits (중층).

**Albédos.** Le dancheong, fond vert de terre verte portant des motifs
rouges, bleus et blancs, se moyenne en vert-bleu sombre ; les colonnes en
oxyde de fer rouge sont plus sombres que sur les photos ensoleillées ; les
giwa, terre cuite grise, sont aussi sombres que l'ardoise. Granits, tuiles,
enduits et bois portent les textures photographiées du projet, ramenées aux
albédos de la recette.

## Références photographiques

Les paramètres reproductibles et les crédits sont dans
`game/tools/korea_views.json` ; `python tools/capture_korea.py` (depuis
`game/`, après `Play.ps1 -BuildOnly`) capture chaque vue au point, au cap, à la
focale, à la date et à la météo estimée de la photographie, et produit la
planche `game/generated/korea-update/index.html`. Quand la fiche ne publie pas
la position de l'appareil, elle est reconstituée d'après le cadrage et la vue
le dit. Une capture dont le journal signale une erreur, des observations
provisoires ou une texture refusée par le budget des assets décodés est
refusée, jamais montrée comme complète. Le refus de la patrouille de police
de placer une voiture loin de toute route (cour de temple, parc) ne dit rien
de l'image : il est noté à côté d'elle.

## Régions de l'Atlas

Une région peut désormais nommer des pays (`"countries": ["KR"]`). Elle ne
s'applique alors qu'à un point de ce pays : un rectangle ne suit pas la ligne
de démarcation. `profileFor` reçoit le pays de la réponse OSM quand le tuilage
le connaît ; sinon les frontières embarquées répondent, et seulement pour un
point d'une région qui le demande. Un pays inconnu ne satisfait jamais une
région filtrée : le comportement antérieur s'applique.

| Profil | Rectangle | Pays | Contenu |
|---|---|---|---|
| `KR_BUKCHON` | Bukchon | — | hanok d'un niveau, enduit de chaux, bois, giwa, toits à demi-croupe |
| `KR_JEONJU_HANOK` | village hanok de Jeonju | — | même principe |
| `SEOUL` | Séoul | — | villas de 3 à 5 niveaux, brique rouge, enduit, granit ; toits plats à étanchéité verte |
| `BUSAN` | Busan | — | idem, peintures pastel des quartiers en pente |
| `PYONGYANG` | Pyongyang | — | barres de 5 à 20 niveaux, enduits pastel, toits plats |
| `KOREA_SOUTH` | Corée du Sud | KR | bourgs bas, toits plats, en croupe ou à pignons de tuiles émaillées bleues ou rouges |
| `KOREA_NORTH` | Corée du Nord | KP | maisons d'un niveau à enduit blanc, toits de giwa ou de tuile ciment |

Les régions coréennes sont placées avant `RUSSIA_SIBERIA` et `JAPAN` : la côte
est de la Corée du Sud (Busan, Gyeongju, Ulsan, Pohang) tombait dans le
rectangle japonais, et le nord-est de la Corée du Nord dans le sibérien.
Fukuoka reste japonaise, Yanji (Chine) sibérienne : le test
`Region.the_two_koreas_follow_their_border_not_a_box` le vérifie.

Règles résidentielles : `kr.village`, `kr.bukchon.hanok`, `kr.jeonju.hanok`
et `kp.village` (rangées de maisons coopératives). Comme au Japon, elles ne
s'appliquent qu'aux logements éligibles, jamais aux bâtiments publics ni aux
dimensions observées.

Cerisiers : aucune part publiée des cerisiers parmi les arbres d'alignement
coréens n'a été trouvée (Séoul publie seulement que ginkgo, platane et zelkova
en font environ 64 %) ; la Corée garde donc le taux septentrional générique de
5 % des arbres urbains sans identité botanique. Les cerisiers cartographiés
(`genus=Prunus`, `species=*`) sont reconnus partout.

## Halls des enclos patrimoniaux

Un hall de palais ou une galerie de temple est souvent cartographié comme un
simple `building=yes` : l'a priori générique en faisait un bloc de brique de
trois niveaux, coiffé de la flèche inférée des lieux de culte. En Corée, un
bâtiment situé dans un enclos patrimonial (lieu de culte bouddhiste ou
confucéen, site historique daté de la Corée) ou que OSM date lui-même d'une
dynastie coréenne prend le style Atlas `kr.heritage` ou `kp.heritage` : un
niveau de poteaux et de treillis sous un toit de giwa à demi-croupe, sans
flèche (`native/gen/heritage.cpp`). Les étiquettes de hauteur, de forme de toit
et de matériau gardent la priorité ; les immeubles modernes (appartements,
bureaux, plus de trois niveaux) sont exclus. Le manifeste de cuisson compte ces
halls (`heritageHalls`). Ces styles portent `homes: false` : le plan
résidentiel ne les choisit jamais pour une maison ordinaire.

La version du générateur passe à 68 (`kVersion`) : chaque tuile est recuite
depuis les observations déjà en cache, sans nouveau téléchargement.

## Vérifications

Tests, depuis `game/` (`docs/DEVELOPMENT.md`) :

- `python -B -m unittest discover -s tools\r1\tests -t tools` : 144 tests
  réussis, dont les 22 des monuments. La suite demande NumPy : le Python 3.13
  du poste ne l'a pas, et huit modules sans rapport avec la Corée (ciels,
  véhicules, scène du joueur…) ne s'y importent pas.
- `generated\tools\r1test.exe` : 501 réussis ; les deux échecs sont les
  tests Cook déjà signalés, dont les observations de Grenoble (`27038_26176`)
  et de Paris (`27771_23987`) manquent au cache du poste, sous toute version.
- `ctest -L headless` : 12 sur 12.

Captures (`tools/capture_korea.py`, planche
`game/generated/korea-update/index.html`) :

| Vue | Résultat | Raison |
|---|---|---|
| Gwanghwamun, Bukchon, monument de la Fondation du Parti | vérifiées | — |
| Geunjeongjeon | refusée | tuiles non cuites à temps (`FAIL data timeout`) : le service attendait la mémoire de l'hôte (7,4 Go) |
| Cheomseongdae, Dabotap, Paldalmun, Ryugyong, Arc de triomphe, Taedongmun | refusées | de 9 à 79 refus du budget des assets décodés |

Les passages précédents de ces six vues, avant que l'outil ne refuse les
textures manquantes, ont servi à comparer silhouettes, proportions et
implantation aux photographies : très proches pour Cheomseongdae, Ryugyong et
Taedongmun, proches pour Dabotap, Paldalmun et l'Arc. Les passages refusés ont
remplacé leurs images. Le débordement du budget n'est pas propre à la Corée
(PLAN §7) : la vue de Shibuya en compte 4. Les monuments n'y ajoutent rien,
car ils partagent les textures du projet sans image embarquée. Devant
Dabotap, le ciel et le granit sont dessinés avec la texture manquante.

Smoke, proxys fermés, sur Wonhwa-ro à Gyeongju (`--spawn 129.2177868
35.8394586`) après une première visite : code 0, marqueur `PASS`, aucune
erreur ; coup encaissé et relevé, conduite, sortie en mouvement, moto,
triches et marche de 201 m (aucun passant à portée : le combat est sauté).
La tuile du départ et ses voisines visitées viennent du cache ; cinq tuiles
que la première visite n'avait pas atteintes restent provisoires, leurs deux
requêtes OSM et une de canopée échouant comme attendu.

Les autres essais ont échoué sur des causes générales :

- première visite de Wonhwa-ro, en ligne : marche de 22 m entre une tuile en
  sol plat provisoire et sa voisine (`RELIEF-LAYER-MISSING` : couche de
  relief installée absente du poste, PLAN §7) ;
- arrêt de bus de Cheomseongdae, en ligne puis hors ligne, à l'identique : la
  voiture s'arrête à 18,7 m des 60 m dégagés (16,84 m/s en pointe), sur un
  cap qui quitte la chaussée vers un carrefour ; obstacle non identifié ;
- même arrêt, hors ligne avant la visite du parcours : la tuile du passant
  renversé est recuite et remplacée (`UPGRADED`) pendant le contrôle du
  combat ;
- Jongno, en ligne, à 70 m de la Jongno Tower (133 m) : le joueur apparaît à
  80 m d'altitude et la voiture se gare 10,7 m au-dessus de lui ; il ne peut
  la rejoindre.

## Limites visibles

- Les albédos des profils sont des estimations de matériau sur photographies,
  pas des mesures radiométriques.
- Le générateur dessine désormais la forme OSM `hipped-and-gabled` (팔작) :
  croupes jusqu'à 42 % du rampant, puis pignon droit, toutes pentes égales.
  Les hanok de Bukchon et de Jeonju la tirent sept fois sur dix. Elle ne
  reproduit ni la courbure des égouts ni les épis des toits de tuiles réels.
- Les enclos des palais sont souvent des relations `historic=castle`, que la
  requête de tuile ne récupère pas : seuls les bâtiments datés y deviennent
  des halls. Les enclos de temples (`amenity=place_of_worship`) sont récupérés.
- Le relief GLO-90 est un modèle de surface : près des bâtiments il remonte de
  quelques mètres et recouvre en partie la cour pavée de Geunjeongjeon.
- Les îles absentes des frontières embarquées (Jeju, Ulleungdo) ne prennent
  le profil coréen que si la réponse OSM porte le pays.
- Lion de Dabotap, terrasses et ponts de Bulguksa : non dessinés. Les trois
  figures du groupe statuaire de la tour du Juche sont des volumes simplifiés
  (membres en tubes, têtes en ellipsoïdes) : silhouette et outils, pas portraits.
- Arc de triomphe : les piliers du relevé OSM sont cachés par le toit sur
  l'imagerie ; leur position vient des photographies.
- N Seoul Tower : les parties OSM (observatoire à 88-112 m, 23,5 m) contredisent
  les hauteurs publiées et toutes les photos ; la recette suit ces dernières.
