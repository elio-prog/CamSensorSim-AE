# CLAUDE.md — CamSensorSim-AE

Guide pour Claude Code dans ce dépôt. À lire en entier avant toute modification.
Tâche en cours : **intégrer les franges violettes (purple fringing)** dans l'effet CameraSim.
La spécification technique complète est dans `docs/FRANGES_VIOLETTES.md`. Ce fichier donne les règles du
projet, l'architecture réelle du code et le plan de travail.

---

## 1. Le projet en bref

Simulateur physique de caméra pour After Effects (Windows, AE 2025). Une image de scène linéaire
(ACEScg) traverse une caméra simulée : couleur spectrale, filtre passe-bas, capteur (photons, électrons,
bruit, saturation), électronique, convertisseur, traitement interne (balance des blancs, dématriçage,
matrice), étage vidéo, et en option un signal analogique.

| Dossier | Rôle |
|---|---|
| `engine/camsim/` | **Moteur Python (NumPy) = référence, seule source de vérité.** Tout nouveau modèle est d'abord écrit ici. |
| `native/core/` | Portage C++17 du moteur (CPU, OpenMP). `camsim.cpp` (chaîne caméra), `frame.cpp` (image complète), `util.cpp` (FFT, filtres, redimensionnements). |
| `native/gpu/` | Noyaux CUDA (`kernels.cu`) compilés par **NVRTC** à la construction, pilote chargé à l'exécution. Pas de cuFFT, pas de bibliothèque CUDA : seulement le pilote. |
| `native/ae/` | Effets After Effects : `CameraSim.cpp` (+ `CameraSimPiPL.r`), `camera_params.h` (table des réglages, `disk_id()`, `Applicable()`, sans le SDK), `CameraSimAnalog.cpp`, `ae_io.h`. |
| `native/cli/main.cpp` | `camsim_cli` : outil de comparaison natif ↔ Python, réglages en `cle=valeur`. |
| `tools/` | `export_native.py` (profils et tables → `native/core/profiles_data.h`), `export_schema.py` (→ `ae/settings_schema.json`), `make_fiche.py` (fiche avant/après de chaque réglage). |
| `tests/` | `test_*.py` (moteur Python) et `compare_*.py` (natif ↔ Python, GPU ↔ CPU). |
| `docs/CAHIER_DES_CHARGES.md` | Document de conception : physique, sources, décisions, avancement. **À mettre à jour à chaque étape.** |

## 2. Règles non négociables (issues de `docs/CAHIER_DES_CHARGES.md` §1 et §3)

1. **Réalisme physique d'abord.** Chaque modèle s'appuie sur une publication, un brevet, une fiche technique ou
   une mesure, cité en commentaire et dans le cahier des charges. Toute valeur non mesurée est marquée comme
   une **hypothèse** ou une **extrapolation**.
2. **Ordre physique de la chaîne.** Un défaut s'applique là où il naît. L'objectif agit sur la lumière
   **avant** le capteur : jamais d'effet RVB posé sur l'image finale.
3. **Lumière linéaire et vraies unités** : µm, mm, nm, f/, électrons. Pas de « pourcentage de flou ».
4. **Beaucoup de réglages**, chacun avec une plage réaliste (curseur) et une plage « hors limites » plus large
   (valeur saisie) pour le créatif.
5. **Python d'abord, natif ensuite, GPU enfin.** Chaque étape est comparée à la précédente par un test
   automatique. Aucun étage n'est déclaré « fait » sans son test.
6. **Déterminisme.** Le résultat ne dépend ni de l'ordre de calcul des images, ni du rendu multi-images, ni du
   choix CPU/GPU (l'écart GPU ↔ CPU actuel est nul ou de l'ordre de 1e-7 : garder ce niveau).
7. **Un réglage désactivé rend exactement l'image d'avant.** Le nouvel effet est coupé par défaut, et les
   projets AE existants doivent s'ouvrir et rendre à l'identique.

## 3. Conventions de code

- **Langue : français** partout (commentaires, noms de réglages, messages, docs). Dans le code, commentaires
  **en ASCII sans accents** (voir les fichiers existants). Les fichiers `.md` gardent les accents.
- Python : fonctions pures et courtes, docstring qui explique la physique et la source. Réglages dans
  `pipeline.DEFAULTS` (clé `snake_case`, commentaire d'une ligne), décrits une seule fois dans
  `schema.GROUPS` (libellé, familles de caméras, `mut`, `hint`). `None` = « valeur du profil ».
- C++ : même découpage et mêmes noms que le Python. Nouveau champ dans `camsim::Settings` (`camsim.h`),
  lecture dans `native/cli/main.cpp`, paramètre AE dans `CameraSim.cpp`.
- Tests : style existant, `check(nom, ok, detail)` qui affiche `OK` / `ECHEC`, script lancé directement
  (`python tests/test_xxx.py`). Pas de pytest.
- Les données des profils (`engine/camsim/profiles/*.json`) gardent leur provenance (`*_source`).
- Après un changement de profil, de couleur spectrale ou de table : `python tools/export_native.py`.
  Après un changement de réglage : `python tools/export_schema.py`.

## 4. Construire et tester

```
# Moteur Python (marche aussi sous Linux/macOS)
python -m venv .venv && .venv\Scripts\pip install -r requirements.txt
.venv\Scripts\python tools\fetch_cie_d65.py
.venv\Scripts\python tests\test_core.py           # et les autres tests/test_*.py

# Natif (Windows, Visual Studio 2022+, SDK AE, CUDA 12.9 facultatif)
cmake -S native -B native/build/ae -A x64 -DAE_SDK="<AE SDK>/Examples" -DCUDA_TOOLKIT="C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v12.9"
cmake --build native/build/ae --config Release
python tests\compare_native.py                    # natif <-> Python ; compare_gpu.py : GPU <-> CPU
```

Si l'environnement ne permet pas de compiler (pas de Windows, pas de SDK), écrire et tester toute la partie
Python, écrire le C++ avec soin, et **dire clairement à l'utilisateur ce qui n'a pas pu être compilé ni
comparé**. Ne jamais livrer de `.aex` non testé dans `plugin/`.

`CAMSIM_TIMING=1` : temps de chaque étape. Les effets écrivent aussi `%TEMP%\CameraSim_temps.txt`.

## 5. Ce que l'architecture impose pour cet effet

Points du code qui décident de l'intégration. Les lire dans le code avant de commencer.

1. **Décision de périmètre levée.** Le cahier des charges (§4.1 et §10) dit « optique hors périmètre ». Le
   2026-12-17, l'utilisateur a demandé d'intégrer les franges violettes dans CameraSim : c'est une **exception
   limitée à l'aberration chromatique axiale (LoCA) et aux effets capteur associés**. Il faut le noter dans
   §4.1, §10 et §12 du cahier des charges. Le reste de l'optique (distorsion, vignettage, flare, flou de
   mouvement, aberration latérale complète) reste hors périmètre. Ne pas l'ajouter sans demande.
2. **Point d'insertion unique : la conversion scène → caméra.** Python : `CameraSim.scene_to_cam`
   (`pipeline.py`), appelée par `_to_camera` **et** par `video.video_frame` (mode vidéo). Natif : la lambda
   `to_camera` de `process_impl` (`camsim.cpp`), et le noyau `k_scene_to_cam` sur GPU. L'aberration doit agir
   **pendant** cette conversion (décomposition par bandes de longueur d'onde, voir la spec §4), puis on garde
   l'ordre existant : décalage 3 CCD → filtre passe-bas → capteur.
3. **La couleur spectrale existe déjà.** `spectral.py` reconstruit un spectre par pixel (Jakob et Hanika 2019)
   et l'intègre avec les **sensibilités mesurées** des capteurs (rawtoaces). Le modèle de franges doit
   réutiliser ces courbes, pas les gaussiennes approximatives du rapport de recherche. La fuite du filtre
   rouge dans le violet est donc déjà dans les mesures. Les profils sans courbes (3 CCD, caméscope, tubes) ou
   avec `spectral=off` passent par l'observateur CIE et la matrice du profil.
4. **La partie capteur existe déjà en grande partie.** Saturation du puits (`clip_full_well`), éblouissement
   CCD (`ccd.blooming`), gains de balance des blancs appliqués sur la mosaïque, écrêtage, trois dématriçages
   (`isp.py`). La teinte violette produite par les gains de balance des blancs **apparaît d'elle-même** si
   l'optique est juste et que les hautes lumières dépassent 1 en 32 bits. Ne pas dupliquer ces étages. Ce qui
   manque côté capteur : diaphonie (crosstalk) et débordement latéral des CMOS (phase 4).
5. **Pas d'extension du calque.** `PreRender` demande toujours le calque entier et la sortie a la taille de
   l'entrée. Les franges sont donc coupées au bord du calque, avec des bords en miroir comme le filtre
   passe-bas. C'est acceptable : le documenter, ne pas changer `PreRender` pour ça.
6. **GPU = CUDA maison, pas le rendu GPU d'After Effects.** Ignorer les conseils du rapport sur
   `PF_Cmd_SMART_RENDER_GPU`, Metal ou OpenCL. Le chemin GPU actuel (`bayer_gpu`) ne couvre que les appareils
   photo à mosaïque de Bayer hors mode vidéo, et il retombe sur le CPU sinon. Pas de cuFFT : les flous GPU se
   font par sommes directes.
7. **Taille physique des pixels.** Le rayon du flou se calcule en µm sur le capteur puis en pixels du tampon
   courant : `px_um = largeur_image_sur_capteur_um / largeur_tampon_px`. Cela marche en résolution image, en
   vraie grille (le tampon est alors la grille), en mode vidéo et en aperçu à résolution réduite (le tampon
   rétrécit, le rayon en pixels aussi). Les CMOS ont `pixel_pitch_um = [1, 1]` (forme relative seulement) :
   il faut ajouter la **taille réelle du capteur en mm** aux profils, avec sa source.
8. **Identifiants des réglages AE.** `disk_id()` dans `CameraSim.cpp` donne à chaque réglage un numéro
   enregistré dans les projets. Les nouveaux réglages prennent des numéros neufs (**210 et plus**, jamais
   réutilisés). Si le groupe est inséré au milieu de l'interface, `disk_id()` doit continuer à rendre les
   anciens numéros pour les anciens réglages. La version 2.2 a déjà cassé les projets (« missing data in
   file ») en renumérotant. Tester l'ouverture d'un projet 2.4 avant de livrer. Version de l'effet :
   **2.5** (`PF_VERSION` dans `GlobalSetup`, `About`, et `CameraSimPiPL.r` si la version y figure).
9. **Rendu multi-images.** L'effet déclare `SUPPORTS_THREADED_RENDERING` : aucun état global modifiable,
   tables en lecture seule, tampons par appel. Pour les tables coûteuses, cache thread-safe ou calcul dans
   `export_native.py`.

## 6. Plan de travail (une phase = un commit testé)

Détails, formules et réglages : `docs/FRANGES_VIOLETTES.md`.

**Phase 0. Préparation**
- Ajouter `sensor_size_mm` (largeur, hauteur) à chaque profil, avec la source (fiche du fabricant). Pour les
  CCD, recouper avec `sensor_pixels × pixel_pitch_um`. Pour les tubes, la taille utile de la cible.
- Mettre à jour le cahier des charges (§4.1, §10) : exception LoCA, date, demande de l'utilisateur.

**Phase 1. Python, modèle optique en 2D (sans carte de profondeur)**
- Nouveau module `engine/camsim/lens.py` : Δz(λ), rayon par bande, noyau disque discrétisé, décomposition
  par bandes, application.
- `spectral.Spectral` : tables de **fractions par bande** (somme = 1 par construction). Même chose pour le
  chemin matrice (`color.CameraColor`).
- `CameraSim.scene_to_cam` applique l'aberration si `lens_loca` est actif. `video.py` en profite donc
  automatiquement.
- Réglages `lens_*` dans `DEFAULTS` et un groupe « Objectif (franges colorées) » dans `schema.GROUPS`, puis
  `export_schema.py`.
- `tests/test_lens.py` (liste minimale dans la spec §9).

**Phase 2. Natif CPU + effet AE**
- `export_native.py` exporte les tables de fractions par bande (taille raisonnable, voir la spec §6).
- `camsim.cpp` : même algorithme, même discrétisation du disque, mêmes bords que Python.
- `Settings`, `camsim_cli`, groupe de réglages AE (numéros 210+), `Applicable()` pour griser,
  `tests/compare_native_lens.py` (tolérance 1e-5 sans bruit).
- Repli : si l'aberration est active, `bayer_gpu` n'est pas utilisé (journal : « objectif : processeur »).

**Phase 3. GPU**
- Noyaux décomposition par bandes + flou disque par sommes de lignes. Branchement dans `bayer_gpu` avant
  `k_expose_a`. `tests/compare_gpu.py` étendu : écart ≤ 1e-6.

**Phase 4. Capteur (facultatif, sur demande)**
- Diaphonie optique et électrique entre photosites voisins de la mosaïque, et débordement latéral CMOS des
  électrons au-delà du puits. Dans `sensor._expose_plane` et `expose_plane`, avec des sources (Agranov 2001,
  brevets cités dans la spec).

**Phase 5. Profondeur (facultatif, sur demande)**
- Paramètre calque « Carte de profondeur » (`PF_ADD_LAYER`, lecture dans `PreRender` avec un identifiant
  neuf, par exemple 1003). Défocus par pixel, donc magenta devant et vert derrière. Rayon variable, donc
  « scatter-as-gather » avec poids de recouvrement.

**À chaque phase** : tests verts, `make_fiche.py` complété pour les nouveaux réglages (scène avec point très
lumineux sur fond sombre et branches sur ciel), section datée dans le §12 du cahier des charges (ce qui est
fait, mesures, comparaisons, limites), README (EN + FR) si une fonction visible change.

## 7. À ne pas faire

- Pas de décalage RVB géométrique ni de teinte violette posée sur l'image : la couleur doit venir du spectre,
  des sensibilités du capteur et de la balance des blancs.
- Pas de masque de hautes lumières dans le modèle physique. Le flou s'applique à toute la lumière, et c'est la
  saturation du capteur qui rend la frange visible. Un masque n'est permis que pour la reconstruction
  facultative des sources 8/16 bits déjà écrêtées (spec §5.5), étiquetée comme approximation.
- Ne pas grossir les valeurs par défaut pour « voir l'effet ». Sur une image HD d'un plein format, une LoCA
  réaliste fait de l'ordre du pixel au plan de netteté (spec §3.4). Les grandes franges viennent du défocus
  et de la surexposition, ou des plages « hors limites ».
- Ne pas toucher aux numéros de réglages existants, ni aux valeurs par défaut des réglages existants.
- Ne pas modifier `references/third_party/` (données sous licence). Pas de nouvelle dépendance Python sans
  le dire (scipy n'est pas dans `requirements.txt` : utiliser NumPy et OpenCV).
- Pas de `git push` ni de publication sans demande explicite de l'utilisateur.
