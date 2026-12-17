# Franges violettes (purple fringing) — spécification d'intégration dans CameraSim

> Demande de l'utilisateur (2026-12-17) : intégrer les franges violettes à CameraSim, de la façon la plus
> réaliste possible et avec le plus de réglages possible. Ce document adapte une recherche documentaire
> (physique, littérature, outils du marché) à l'architecture réelle du dépôt. Le plan de travail et les règles
> du projet sont dans `CLAUDE.md`.

---

## 1. Résultat attendu

Dans CameraSim, un nouveau groupe **« Objectif (franges colorées) »**, coupé par défaut. Une fois activé, la
lumière de chaque longueur d'onde est floutée selon son propre défocus (aberration chromatique axiale,
« LoCA »), avant le capteur. Ensuite, la chaîne existante (saturation du puits, éblouissement CCD, balance
des blancs sur la mosaïque, dématriçage) transforme ce flou en franges, comme dans une vraie caméra :

- **violet / magenta** autour des hautes lumières surexposées, au plan de netteté et devant lui ;
- **vert** derrière le plan de netteté (dès qu'on donne un défocus négatif ou une carte de profondeur) ;
- franges qui **diminuent en 1/N** quand on ferme le diaphragme, et qui **grandissent avec la focale** et la
  surexposition ;
- couleur exacte qui dépend **de la caméra choisie** (ses sensibilités spectrales mesurées, sa balance des
  blancs).

Ce que ce n'est **pas** : un décalage RVB ou un halo teinté posé sur l'image (ce que font Red Giant Universe
Chromatic Aberration, Prism Blur de Resolve ou Magic Bullet Looks). C'est ce qui distingue CameraSim de ces
outils.

## 2. Physique (à résumer dans la docstring de `lens.py`)

### 2.1 Cause optique principale : l'aberration chromatique axiale (LoCA)
- L'indice du verre dépend de la longueur d'onde. Un objectif corrigé fait converger deux longueurs d'onde
  (achromat) ou trois (apochromat) dans le même plan. Le reste s'appelle le **spectre secondaire**. Pour un
  achromat, la courbe foyer/longueur d'onde est une parabole : le sommet (foyer le plus court) est près du
  vert, et les branches remontent vers le bleu-violet et vers le rouge (telescope-optics.net, « Secondary
  spectrum »).
- Ordre de grandeur : spectre secondaire d'un doublet BK7/F2 ≈ f/2000 par rapport à la raie d
  (telescope-optics.net). Mesures Popular Photography 1981-83 (transcription d'amateur, longueurs d'onde non
  précisées) : étalement bleu-vert-rouge de 0,06 mm pour le Nikkor 50 f/1,4, de 0,03 mm pour le Zeiss Planar
  50 f/1,4 et de 0,08 mm pour le Canon FD 50 f/1,2.
- Diamètre du cercle de flou côté image ≈ Δz / N. La LoCA ne change pas quand on ferme le diaphragme, mais sa
  **visibilité baisse en 1/N** : elle a presque disparu vers f/2,8 à f/4 sur les focales fixes testées
  (photozone/OpticalLimits).
- Signe, constant dans les tests d'objectifs : magenta (rouge + bleu) devant le point de netteté, vert
  derrière (OpticalLimits, Nikkor Z 24 mm f/1,8 S ; PetaPixel 2026). Au plan de netteté, seuls le rouge et le
  bleu sont flous, ce qui donne un halo magenta-violet **symétrique**, de tous les côtés de l'objet
  (Wikipedia, « Purple fringing »).
- L'aberration **latérale** (grandissement qui dépend de λ) est autre chose : décalage radial des couleurs,
  sans flou, franges complémentaires rouge/cyan et bleu/jaune. Elle reste hors périmètre.

### 2.2 Contribution du capteur
- **Saturation et débordement de charge.** Imatest (« Chromatic Aberration ») attribue une grande partie du
  purple fringing au blooming, pire sur les petits pixels (< 2 µm). Le brevet US 8339462 le dit aussi.
  Kim & Park (EUSIPCO 2008) traitent les 10 % supérieurs de l'échelle comme potentiellement touchés.
- **Pourquoi violet.** Le brut est surtout vert, et la balance des blancs relève le rouge et le bleu. Un
  débordement ou une diaphonie à peu près neutre dans le brut devient pourpre une fois développé (Imatest ;
  Photo Review). **Dans CameraSim, ce mécanisme existe déjà** (gains appliqués sur la mosaïque dans
  `isp.develop` / `camsim.cpp`).
- **Diaphonie (crosstalk)** optique, électrique et spectrale. Elle croît vers les bords à cause de l'angle des
  rayons. Agranov 2001 mesure 34 % optique et 35 % électrique pour un pixel de 7,8 µm. Brevets US 8471921 et
  US 7968923. Elle manque encore : voir la phase 4.
- **Violet et proche UV.** Les filtres de Bayer laissent passer un peu de violet dans le canal rouge. Les
  sensibilités mesurées de rawtoaces (380-780 nm), utilisées par CameraSim, contiennent déjà cette fuite :
  **ne pas la remodéliser**.

### 2.3 Pourquoi seulement autour des hautes lumières
La lumière défocalisée d'une bande violette ne représente qu'une petite part de l'énergie d'un pixel. Sur un
fond sombre à côté d'une source à +4 EV, cette part suffit pour colorer nettement le fond. Dans la source
elle-même, le capteur sature et reste blanc. Il faut donc **de la lumière de scène non écrêtée (32 bits)**.
C'est ce qui rend inutile un masque de hautes lumières dans le modèle physique.

## 3. Modèle optique

Notation : λ en nm, longueurs en µm côté image, rayons en pixels du tampon courant.

### 3.1 Décalage focal chromatique Δz(λ)
Modèle à trois termes (rapport de recherche, forme de parabole + remontée violette de type Cauchy) :

```
u(λ)  = (λ - λ0) / 100
Δz(λ) = Z_sec * u^2  +  Z_prim * u  +  Z_v * max(0, (λ_v - λ) / (λ_v - λ_min))^3
λ_v = 440 nm, λ_min = 380 nm (debut des donnees spectrales)
```
- `Z_sec` (spectre secondaire, ≥ 0) : rouge et bleu font leur point derrière le vert (Δz > 0).
- `Z_prim` (résidu primaire) : < 0 rend la frange plus bleue-violette, > 0 plus rouge-magenta.
- `Z_v` (excès violet) : remontée rapide sous 440 nm, à l'origine du violet « pur ».
- Convention : Δz > 0 veut dire que la longueur d'onde fait son point plus loin de l'objectif que le capteur.

### 3.2 Défocus et rayon
```
δ(λ)    = δ_obj + Δz(λ)                    // δ_obj : defocus de l'objet, µm cote image
                                           //   > 0 : objet devant le plan net ; < 0 : derriere
                                           //   mode 2D : δ_obj = reglage "Defocus" (lens_defocus_um)
R_geo   = |δ(λ)| / (2 N px_um)             // rayon du cercle de flou, en px
R_diff  = 1.22 * (λ/1000) * N / px_um      // rayon d'Airy, en px
R(λ)    = sqrt(R_geo^2 + (0.5 R_diff)^2)   // plancher de diffraction (si "Diffraction" actif)
```
Avec une carte de profondeur (phase 5), lentille mince : `v(d) = f d / (d - f)`,
`δ_obj = (v(d) - v(d_f)) * 1000` (f, d, d_f en mm).

### 3.3 Taille physique d'un pixel du tampon
```
image_sur_capteur_mm = partie du capteur couverte par l'image (meme regle de cadrage que resolution.sensor_grid :
                       l'image garde ses proportions, la largeur ou la hauteur du capteur limite)
px_um = image_sur_capteur_mm.largeur * 1000 / largeur_tampon_px
```
Valable en résolution image, en vraie grille, en mode vidéo (calcul fait au moment de `scene_to_cam`) et en
aperçu réduit d'After Effects (le tampon reçu est déjà réduit). Il faut `sensor_size_mm` dans chaque profil
(phase 0, avec source). Le réglage « Largeur du capteur (mm) » (−1 = profil) permet de forcer une autre
valeur.

### 3.4 Ordres de grandeur (à mettre dans les tests et dans la fiche)
Préréglage « 50 mm f/1,4 standard » (Z_sec 35, Z_prim −5, Z_v 60 µm), Sony a7S II (35,6 mm de large) :

| Tampon | px_um | R à 450 nm (Δz ≈ 40 µm) | R à 400 nm (Δz ≈ 104 µm) |
|---|---|---|---|
| 1920 px (HD, résolution image) | 18,5 | ≈ 0,8 px | ≈ 2,0 px |
| 4240 px (vraie grille) | 8,4 | ≈ 1,7 px | ≈ 4,4 px |

Au plan de netteté, sur une image HD, la frange **réaliste est fine** : un à quelques pixels. Les grandes
franges viennent de la surexposition (+3 à +6 EV), du défocus (`lens_defocus_um`), des longues focales non ED
et des plages hors limites. **Ne pas gonfler les valeurs par défaut.**

### 3.5 Forme de la tache (PSF)
- Par défaut : **disque uniforme** de rayon R (défocus géométrique), discrétisé par **surface couverte** :
  poids d'un pixel = aire de son carré à l'intérieur du disque, par suréchantillonnage fixe 8 × 8. Somme
  normalisée à 1. Le même code doit servir en Python et en C++ pour garantir la parité.
- Option aberration sphérique `lens_spherical` s ∈ [−1, 1] : intensité ∝ 1 + s · signe(δ) · (2ρ² − 1),
  ρ = distance / R. D'un côté du point, la tache a un bord marqué ; de l'autre, un centre plein (Nasse, Zeiss,
  « Depth of field and bokeh »). Poids négatifs ramenés à 0, puis normalisation.
- Si R < 0,05 px : pas de flou (noyau identité).

## 4. Décomposition spectrale par bandes (le cœur de l'intégration)

Le flou dépend de λ, mais la chaîne travaille en RVB caméra. On découpe donc la réponse de la caméra en
**B bandes de longueurs d'onde**. Chaque bande est floutée avec son rayon, puis les bandes sont additionnées.

### 4.1 Fractions par bande (chemin spectral)
`Spectral` connaît, pour chaque chromaticité de la table (k, i, j), le spectre reconstruit S(λ) et la réponse
`resp = Σ_λ S(λ) D65(λ) ssf_c(λ)`. On ajoute, pour chaque bande b :

```
resp_b[k,i,j,c] = Σ_{λ ∈ bande b} S(λ) D65(λ) ssf_c(λ)
frac_b[k,i,j,c] = resp_b / Σ_b resp_b              // somme sur b = 1 exactement (si resp = 0 : 1/B)
```
Puis, par pixel : `cam = scene_to_cam(x)` (inchangé) et `cam_b = frac_b(chromaticite(x)) ⊙ cam`.
Par construction, **Σ_b cam_b = cam** : sans aberration, l'image ne change pas du tout (test d'identité).
La fuite violette du filtre rouge, le creux du vert et le reste viennent des courbes mesurées.

### 4.2 Chemin matrice (3 CCD, caméscope, tubes, `spectral=off`)
Même spectre reconstruit (Jakob et Hanika), intégré avec l'observateur CIE 1931 et D65 par bande, puis
`cam_b = M_profil · XYZ_b`. Valeurs négatives ramenées à 0, puis fractions normalisées comme en 4.1. La couleur
reste celle de la matrice du profil. Seule la répartition spatiale dépend de λ. C'est une approximation :
l'écrire dans le cahier des charges.

### 4.3 Bandes
Proposition, plus fines dans le bleu-violet où Δz varie vite :
`380, 410, 430, 450, 470, 490, 510, 530, 550, 570, 590, 620, 650, 690, 780 nm` (14 bandes).
Le rayon d'une bande se calcule à sa **longueur d'onde moyenne pondérée** par D65 × (somme des trois
sensibilités). Les bornes peuvent changer, mais elles doivent être identiques en Python, dans l'export natif
et dans les tests.

### 4.4 Coût
Par linéarité, les bandes qui ont le même rayon se somment **avant** le flou (mode « Exact » : rayons égaux à
1e-6 près ; mode « Rapide » : rayons regroupés par pas de 0,25 px). Les bandes de rayon < 0,05 px ne sont pas
floutées. Avec les valeurs par défaut, il reste typiquement 4 à 7 flous de 3 plans.

## 5. Algorithme (référence Python, `engine/camsim/lens.py`)

```
def apply_loca(scene_ap1, sim, s):
    # scene_ap1 : (H, W, 3) ACEScg lineaire, deja passe par l'obturateur
    cam   = sim.scene_to_cam_plain(scene_ap1)              # chemin actuel, inchange
    if not s["lens_loca"]: return cam
    frac  = sim.band_fractions(scene_ap1)                  # (H, W, B, 3), somme sur B = 1
    px_um = pixel_um(sim.profile, s, H, W)                 # §3.3
    R     = band_radii(s, px_um)                           # (B,) §3.2, avec les reglages du preset
    eq    = spectral_eq(s, band_centres)                   # (B,) egaliseur, 1 par defaut (§7)
    out   = 0
    for groupe in grouper_par_rayon(R, s["lens_quality"]):
        img  = sum(frac[..., b, :] * cam * eq[b] for b in groupe)
        out += blur_disk(img, R[groupe], s["lens_spherical"], signe(δ[groupe]))
    if any(eq != 1):                                       # l'egaliseur ne doit pas changer le blanc
        out *= white_correction(eq)                        # gains qui gardent un gris neutre sans flou
    return out
```
- `blur_disk` : `cv2.filter2D` sur chaque plan en `float64` avec le noyau du §3.5, **bords en miroir sans
  répétition du bord** (`cv2.BORDER_REFLECT_101`, comme `np.pad(mode="reflect")` dans `filters.py`). Vérifier
  que le C++ utilise le même mode que `filter_axis`.
- Ordre ensuite **inchangé** : décalage 3 CCD → filtre passe-bas → capteur.
- `CameraSim.scene_to_cam` devient `apply_loca(...)`. `video.video_frame` l'appelle déjà : rien d'autre à
  faire pour le mode vidéo.
- L'alpha n'est pas touché.

### 5.5 Sources 8/16 bits déjà écrêtées (facultatif, étiqueté « approximation »)
En 8/16 bits, ou avec une image déjà développée, les sources lumineuses valent au plus 1 : il n'y a plus
d'énergie à étaler. Réglage `lens_hl_rebuild_ev` (0 = coupé) : avant `apply_loca`, chaque pixel dont le
maximum RVB dépasse `lens_hl_threshold` (0,95) est multiplié par un gain qui monte en douceur jusqu'à
2^ev (genou en smoothstep sur [seuil, 1]). Ce n'est pas physique : c'est une reconstruction plausible, à
documenter comme telle. L'effet AE peut afficher dans l'indice : « en 32 bits linéaire, inutile ».

## 6. Natif (C++ et GPU)

### 6.1 Données
`tools/export_native.py` exporte, pour chaque profil, la table `frac` (B × 3 × G' × G' × 3) et les
longueurs d'onde moyennes des bandes. Budget : **≤ 2 Mo au total** dans `profiles_data.h`. Les fractions
varient lentement, donc on peut prendre G' = 24 (sous-échantillonnage de la grille 48) et éventuellement
stocker en `uint16`. Vérifier en Python que l'erreur d'interpolation reste < 1e-3 en relatif sur la mire de
test. Ajouter `sensor_size_mm` à `Profile`.

### 6.2 Flou disque CPU
Pour la parité avec Python, utiliser **le même noyau discret** (code de construction recopié, même
suréchantillonnage). Implémentation conseillée : convolution directe séparée en **segments de ligne**. Chaque
ligne du noyau a une partie intérieure de poids égal, traitée par sommes cumulées de la ligne d'image, plus
quelques pixels de bord traités un par un. Coût ≈ N · (2R+1) · 3. Parallélisme OpenMP par ligne, en
respectant `ThreadShare`. Tolérance natif ↔ Python : 1e-5 relatif, sans bruit.

### 6.3 GPU (phase 3)
- `k_bands` : scène → B cartes caméra pondérées (même interpolation que `k_scene_to_cam`), ou directement les
  groupes de §4.4.
- `k_disk_rows` : même algorithme qu'en 6.2, un fil par pixel de sortie. Accumulation en `float` avec
  **somme compensée** (Kahan, comme le filtre passe-bas GPU) : les cartes grand public sont très lentes en
  double.
- Branchement dans `bayer_gpu` à la place de `k_scene_to_cam`, avant `k_filter_axis` et `k_expose_a`.
- Tant que la phase 3 n'est pas faite : si `lens_loca` est actif, `process_impl` n'utilise pas `bayer_gpu`, et
  le journal l'indique.

Fait en phase 3 (2026-12-17), noyaux `k_lens_split`, `k_lens_cum`, `k_lens_blur`, `k_lens_end`. Différence avec le
plan ci-dessus : calcul en **double**, pas en `float` compensé. Les sommes cumulées laissent peu d'opérations par
pixel, donc le double reste rapide, et l'image est identique à celle du processeur.

### 6.4 Effet After Effects
- Nouveau groupe juste après « Prise de vue » (place physique dans la chaîne). Numéros disque 210 et plus
  (§7), `disk_id()` adapté. Test d'ouverture d'un projet 2.4 obligatoire.
- `Applicable()` : tout le groupe est grisé si la case principale est décochée. « Défocus » et « Aberration
  sphérique » sont grisés tant qu'aucune profondeur n'est fournie. Les réglages du préréglage restent
  actifs : −1 veut dire « valeur du préréglage ».
- `PreRender` inchangé (calque entier). Pas de nouveau drapeau PiPL.
- Version 2.5.

## 7. Réglages

Convention du projet : **−1 (natif) / `None` (Python) = valeur du préréglage**. Les curseurs couvrent la
plage réaliste ; la saisie va jusqu'à la plage hors limites.

| Clé Python | Libellé AE | Type | Curseur | Hors limites | Défaut | N° disque |
|---|---|---|---|---|---|---|
| — | Objectif (franges colorées) | groupe | | | | 210 |
| `lens_loca` | Aberration chromatique de l'objectif | case | | | non | 211 |
| `lens_preset` | Objectif type | menu | voir §8 | | 50 mm f/1,4 standard | 212 |
| `lens_f_number` | Ouverture (f/) | float | 0,95–22 | 0,5–64 | 1,4 | 213 |
| `lens_focal_mm` | Focale (mm) | float | 8–600 | 1–2000 | 50 | 214 |
| `lens_zsec_um` | Spectre secondaire (µm) | float | 0–300 | 0–3000 | −1 | 215 |
| `lens_zprim_um` | Équilibre bleu / rouge (µm) | float | −150–150 | ±2000 | −1 | 216 |
| `lens_zviolet_um` | Excès violet (µm) | float | 0–400 | 0–4000 | −1 | 217 |
| `lens_lambda0_nm` | Longueur d'onde nette (nm) | float | 480–600 | 400–700 | 550 | 218 |
| `lens_scale_with_focal` | LoCA proportionnelle à la focale | case | | | non | 219 |
| `lens_defocus_um` | Défocus (µm, + devant, − derrière) | float | −300–300 | ±5000 | 0 | 220 |
| `lens_spherical` | Aberration sphérique | float | −1–1 | | 0 | 221 |
| `lens_diffraction` | Diffraction | case | | | oui | 222 |
| `lens_eq_violet` | Égaliseur : violet (< 450 nm) × | float | 0–2 | 0–10 | 1 | 223 |
| `lens_eq_green` | Égaliseur : vert (490-570 nm) × | float | 0–2 | 0–10 | 1 | 224 |
| `lens_eq_red` | Égaliseur : rouge (> 600 nm) × | float | 0–2 | 0–10 | 1 | 225 |
| `lens_sensor_mm` | Largeur du capteur (mm), −1 = profil | float | 4–60 | 1–100 | −1 | 226 |
| `lens_quality` | Précision | menu | Exacte / Rapide | | Rapide | 227 |
| `lens_hl_rebuild_ev` | Blancs écrêtés de la source : reconstruction (EV) | float | 0–6 | 0–10 | 0 | 228 |
| `lens_hl_threshold` | Seuil des blancs écrêtés | float | 0,8–1 | | 0,95 | 229 |
| — | fin du groupe | | | | | 230 |

Ajustements faits en phase 2 (2026-12-17), effet After Effects seulement :
- **N° 216, équilibre bleu / rouge :** −1 µm est une vraie valeur de ce réglage, il ne peut donc pas vouloir dire
  « objectif type ». Dans l'effet, la valeur **s'ajoute** à celle de l'objectif type (défaut 0 = inchangé).
- **N° 213 et 214 :** défaut −1 = valeur de l'objectif type, pour qu'un changement de préréglage agisse.
- **Défocus et aberration sphérique** restent actifs sans carte de profondeur : ils agissent en 2D.
- Noms raccourcis : After Effects coupe les noms à 31 caractères.

Remarques :
- `lens_scale_with_focal` : Z_sec, Z_prim et Z_v sont multipliés par `focale / focale_du_préréglage` (le
  spectre secondaire est proportionnel à f, ≈ f/1850 pour un achromat). Cela permet de simuler un zoom avec
  un seul préréglage.
- L'égaliseur reprend l'idée de Jeong et al. (The Visual Computer, 2016). Le gain s'applique à la lumière de
  la bande, puis une correction globale garde le gris neutre sans flou. C'est le levier créatif : pousser le
  violet à ×5 donne des franges exagérées mais toujours cohérentes avec le capteur.
- **Pas de réglage « teinte de la frange »** : la couleur vient du spectre, du capteur et de la balance des
  blancs (règle 1 du projet). Si l'utilisateur en veut un, le lui demander d'abord et l'étiqueter
  « hors physique ».
- Les réglages « Vue de contrôle » (frange seule × gain, carte des rayons, brut avant balance des blancs)
  sont utiles pendant le réglage. Ils ne font pas partie de la chaîne : à proposer comme menu séparé
  (n° 231+) seulement si l'utilisateur le veut.

Réglages des phases 4 et 5 (numéros à attribuer à la suite, jamais réutilisés) :
- Capteur : `sensor_crosstalk` (part de la charge cédée aux 4 voisins, %, défaut 0), `sensor_crosstalk_edge`
  (supplément dans les coins, %), `cmos_overflow` (part de l'excès au-delà du puits qui déborde sur les
  voisins au lieu d'être drainée, 0–1, défaut 0). À placer dans le groupe « Capteur ».
- Profondeur : calque « Carte de profondeur », interprétation (distance en m / normalisée proche = blanc /
  normalisée proche = noir / disparité), proche et lointain (m), distance de mise au point (m), point de
  mesure de la mise au point, défocus maximal (px).

## 8. Préréglages d'objectifs

Valeurs marquées † : **extrapolations de modélisation**, pas des mesures publiées (à écrire en commentaire et
dans le cahier des charges).

| Préréglage | f/ | Focale | Z_sec | Z_prim | Z_v | Origine |
|---|---|---|---|---|---|---|
| 50 mm f/1,4 standard (défaut) | 1,4 | 50 | 35 | −5 | 60† | étalement mesuré 30-60 µm (Planar, Nikkor 50/1,4, Pop Photo) |
| 50 mm f/1,2 ancien (années 70-80) | 1,2 | 55 | 60 | −10 | 120† | Canon FD 50/1,2 : 80 µm |
| Apochromatique moderne | 1,4 | 55 | 7† | 0 | 15† | Ming Thein, Zeiss Otus : environ 1 px de franges |
| Téléobjectif 300 mm f/4 sans verre ED | 4 | 300 | 160 | −20 | 200† | règle f/1850 → ≈ 162 µm |
| Téléobjectif 300 mm f/2,8 ED | 2,8 | 300 | 30† | 0 | 40† | verres à dispersion partielle anormale |
| Zoom de kit 18 mm f/3,5 | 3,5 | 18 | 10 | 0 | 30† | la latérale domine en courte focale (hors périmètre) |
| Optique cinéma 35 mm T2 | 2 | 35 | 15† | 0 | 30† | optiques ciné très corrigées |
| Objectif de smartphone | 1,8 | 6 | 3† | 0 | 10† | franges surtout d'origine capteur (phase 4) |
| Personnalisé | — | — | — | — | — | les réglages −1 valent 0 |

Le préréglage ne change pas la caméra : il remplit seulement Z_sec, Z_prim, Z_v, f/ et la focale quand ces
réglages valent −1. Lors du choix d'un préréglage, f/ et la focale sont copiés dans les curseurs (comme les
autres valeurs de profil dans `UpdateParamsUI`), ou laissés à −1 : à décider avec l'utilisateur.

## 9. Tests

### `tests/test_lens.py` (Python, phase 1)
1. **Identité** : `lens_loca` coupé, ou Z = 0 avec diffraction coupée et défocus 0 → sortie identique à avant
   (écart 0, et pas seulement 1e-12, si le code évite le chemin quand il est inactif). Avec les fractions et
   tous les rayons nuls → écart < 1e-9.
2. **Fractions** : somme sur les bandes = 1 à 1e-12 ; une couleur neutre redonne `white_raw` ; les fractions
   de la bande 380-410 nm dans le canal rouge du Sony sont > 0 (fuite mesurée).
3. **Énergie** : somme de chaque canal caméra conservée à 1e-6 près (sans les bords : mire centrée sur fond
   noir).
4. **Disque blanc** : disque de valeur 8 (+3 EV) sur fond noir, préréglage par défaut, tampon où
   px_um ≈ 4,4 µm → anneau violet de 5 à 10 px. À f/2,8, largeur divisée par deux (± 15 %). À f/5,6, à peine
   visible (pas de pixel de frange > 1 % du blanc après développement).
5. **Balayage d'exposition** : disque à 0,5 ; 1 ; 4 ; 16 ; 64. Pas de frange visible sous la saturation, puis
   visibilité croissante. Visibilité = chroma moyenne de la couronne après `develop`.
6. **Signe** : `lens_defocus_um` = +80 → couronne magenta (R et B > V) ; −80 → couronne verte (V > R et B).
7. **Plausibilité (Kim & Park 2008)** : sur un rendu sRGB 8 bits du test 4, la majorité des pixels de frange
   voisins des zones ≥ 230 vérifient B − V > 25 et R − B < 25. L'intérieur saturé n'est pas détecté.
8. **Ordres de grandeur du §3.4** : rayons calculés à 1 % près.
9. **Mode vidéo et vraie grille** : même scène, rayons en px dans le rapport des largeurs de tampon.

### `tests/compare_native_lens.py` (phase 2)
Mêmes images que `compare_native.py` plus la mire du test 4. Natif ↔ Python sans bruit : écart max 1e-5
relatif. Préréglages, égaliseur, aberration sphérique, chemin matrice (3 CCD), chemin spectral (Sony, Nikon),
`lens_quality` exacte et rapide.

### `tests/compare_gpu.py` étendu (phase 3)
Écart GPU ↔ CPU ≤ 1e-6 avec l'objectif actif, avec et sans bruit.

### Contrôle visuel (à montrer à l'utilisateur)
- `tools/make_fiche.py` : une carte par réglage du groupe. La scène de la fiche a déjà un point très lumineux
  dans le noir ; ajouter des branches fines sur un ciel à +2 EV.
- Comparer aux recadrages LoCA publiés par OpticalLimits et CameraLabs aux mêmes ouvertures : magenta devant,
  neutre au point, vert derrière.
- Test croisé facultatif : un TIFF 16 bits passé dans Lightroom « Supprimer la frange » (violet, plage par
  défaut) doit perdre l'essentiel de sa frange. Sinon, la teinte n'est pas réaliste.

## 10. Capteur (phase 4, sur demande)

Dans `sensor._expose_plane` (et `expose_plane` en C++, et `k_expose_a` sur GPU) :
- **Diaphonie** : sur les électrons attendus, **avant** le bruit de photons (la diaphonie optique déplace de
  la lumière ; on y range l'électrique, faute de modèle séparé). `e' = (1 − 4k) e + k Σ voisins(e)`, avec
  `k(r) = k0 + k1 r²` (r : distance normalisée au centre). Les voisins d'un pixel de Bayer sont d'une autre
  couleur, et c'est ce qui crée la contamination de couleur. Énergie conservée.
- **Débordement CMOS** : après le bruit de photons, l'excès au-delà du puits est en partie drainé (fraction
  `1 − cmos_overflow`) et le reste est réparti sur les 4 voisins, en une ou deux passes. Pour les CCD,
  `ccd.blooming` existe déjà : ne pas l'appliquer en double.
- Sources à citer : Agranov et al. 2001 (mesure de la diaphonie), brevets US 8471921 / US 7968923, Imatest.
  Valeurs par défaut à 0 : le comportement actuel ne change pas.

## 11. Profondeur (phase 5, sur demande)

- Paramètre calque AE, lu dans `PreRender` (`checkout_layer` avec un identifiant neuf, 1003) à
  `current_time`. Même taille que le calque, sinon rééchantillonnage bilinéaire. Légère moyenne 3 × 3 de la
  profondeur pour éviter le scintillement.
- Rayon variable par pixel et par bande : « scatter-as-gather ». Chaque pixel de sortie rassemble ses voisins
  dont le disque le couvre, avec poids 1/aire, et un **poids de recouvrement** pour qu'un objet net au premier
  plan ne reçoive pas la frange de l'arrière-plan. Défocus maximal plafonné (réglage, défaut 64 px) pour borner
  le coût.
- C'est aussi ce mécanisme qui permettra une variation dans le champ, si l'utilisateur la demande (la LoCA est
  à peu près constante dans le champ ; ce qui augmente vers les bords est surtout la latérale et la
  diaphonie).

## 12. Limites connues (à recopier dans le cahier des charges)

- Pas de courbe Δz(λ) mesurée publiée pour un objectif photo précis. Le modèle est paramétrique et calé sur
  des ordres de grandeur. Les préréglages † sont des extrapolations.
- La part capteur ou optique du purple fringing reste discutée (Wikipedia qualifie certains mécanismes capteur
  d'hypothétiques ; Imatest dit que ce n'est pas de l'aberration chromatique ; Photographylife accuse surtout
  l'optique). Le modèle combine les deux avec des réglages séparés : c'est un choix d'ingénierie.
- Lentille mince, défocus pur, tache en disque. Pas de sphérochromatisme complet, ni de coma, ni de taches
  hors axe réelles (il faudrait l'optique polynomiale de Hanika et Dachsbacher 2014).
- Chemin matrice (§4.2) : la répartition par bande passe par l'observateur CIE, pas par des courbes de
  capteur.
- Franges coupées au bord du calque (pas d'extension du tampon).
- Sources 8/16 bits : la reconstruction des blancs (§5.5) n'est pas physique.

## 13. Sources

- Wikipedia, « Purple fringing » et « Chromatic aberration » — https://en.wikipedia.org/wiki/Purple_fringing
- telescope-optics.net, « Secondary spectrum, spherochromatism » — https://www.telescope-optics.net/secondary_spectrum_spherochromatism.htm
- Mesures Popular Photography (transcription) — http://herron.50megs.com/Page.htm
- OpticalLimits, Nikkor Z 24 mm f/1,8 S — https://opticallimits.com/nikon/nikon-z/nikkor-z-24mm-f-1-8-s-review/
- PetaPixel (2026), « What is longitudinal chromatic aberration » — https://petapixel.com/2026/06/14/what-is-longitudinal-chromatic-aberration-and-why-is-it-so-hard-to-correct/
- H. H. Nasse (Zeiss), « Depth of field and bokeh » — https://lenspire.zeiss.com/photo/app/uploads/2022/02/technical-article-depth-of-field-and-bokeh.pdf
- Ming Thein, Zeiss Otus 1.4/55 — https://blog.mingthein.com/2013/12/18/zeiss-otus-1-4-55-part-ii/
- Imatest, « Chromatic Aberration » — https://www.imatest.com/docs/sfr_chromatic/
- Photo Review, « Colour fringing explained » — https://www.photoreview.com.au/tips/shooting/colour-fringing-explained/
- Photographylife, « What is purple fringing » — https://photographylife.com/what-is-purple-fringing
- Kim & Park, EUSIPCO 2008 (détection du purple fringing) — https://www.eurasip.org/Proceedings/Eusipco/Eusipco2008/papers/1569101556.pdf
- Kang, « Automatic Removal of Chromatic Aberration from a Single Image », CVPR 2007 (DOI 10.1109/CVPR.2007.383214)
- Agranov et al. 2001 (diaphonie) — https://www.imagesensors.org/Past%20Workshops/2001%20Workshop/2001%20Papers/pg%20133%20Agranov.pdf
- Brevets USPTO : US 8339462, US 8582878, US 8471921, US 7968923 — https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/8339462
- Jeong, Lee, Kwon & Lee, « Expressive chromatic accumulation buffering for defocus blur », The Visual Computer 32 (2016) — https://link.springer.com/article/10.1007/s00371-016-1244-x
- Hanika & Dachsbacher, « Efficient Monte Carlo rendering with realistic lenses », CGF 33(2), 2014 — https://onlinelibrary.wiley.com/doi/10.1111/cgf.12301
- Adobe Lightroom Journal, contrôles de correction des franges (2012) — https://blogs.adobe.com/lightroomjournal/2012/04/new-color-fringe-correction-controls.html
- Jakob & Hanika 2019 et données rawtoaces : déjà citées dans `spectral.py` et `THIRD_PARTY_NOTICES.md`.
