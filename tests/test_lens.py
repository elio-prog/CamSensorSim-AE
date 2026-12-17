"""Tests de l'aberration chromatique de l'objectif (franges violettes, lens.py).

Usage : python tests/test_lens.py   (depuis le dossier CameraSim_AE)
"""
import sys
import time
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "engine"))

from camsim import CameraSim, lens, load_profile, resolution   # noqa: E402
from camsim import spectral as sp                              # noqa: E402
from camsim.color import AP1_TO_SRGB, preview_srgb             # noqa: E402

results = []


def check(name, ok, detail):
    results.append(bool(ok))
    print(("OK    " if ok else "ECHEC ") + name + " : " + detail)


# Camera sans bruit ni filtre passe-bas.
Q = dict(shot_noise=False, read_noise_model="off", row_noise_gain=0.0, color_bias_gain=0.0, quantize=False,
         olpf_h_px=0.0, olpf_v_px=0.0)
N, PX, RAD = 240, 4.4, 40                       # mire : 240 px de 4,4 um, disque de 40 px
MM = N * PX / 1000.0
yy, xx = np.mgrid[0:N, 0:N] - (N - 1) / 2.0
DIST = np.hypot(xx, yy) - RAD                   # distance au bord du disque


def disk(value, background=0.0):
    s = np.full((N, N, 3), background)
    s[DIST <= 0] = value
    return s


def sim(cam="sonya7s2", **kw):
    return CameraSim(cam, **{**Q, "lens_loca": True, "lens_sensor_mm": MM, **kw})


def ring(img, a, b):
    return img[(DIST > a) & (DIST <= b)].mean(axis=0)


rng = np.random.default_rng(3)
noise = rng.random((90, 160, 3)) ** 3 * 4.0
noise[:20] = 0.0                                # zone noire
sat = np.eye(3)[rng.integers(0, 3, (90, 160))] * rng.random((90, 160, 1))     # couleurs pures (cas limites)

# 1. Identite.
ref = CameraSim("sonya7s2", seed=2).process(noise, 1)
off = CameraSim("sonya7s2", seed=2, lens_preset="300_f4_ancien", lens_defocus_um=500.0).process(noise, 1)
check("objectif coupe", np.array_equal(ref, off), "image identique bit a bit, quels que soient les autres reglages")
worst = 0.0
for cam in ("sonya7s2", "nikond850", "kai0373_3ccd", "icx409ak_camcorder", "plumbicon_xq1410"):
    for x in (noise, sat):
        plain = CameraSim(cam).scene_to_cam(x)
        z = CameraSim(cam, lens_loca=True, lens_preset="perso", lens_diffraction=False).scene_to_cam(x)
        worst = max(worst, float(np.abs(z - plain).max()))
check("objectif parfait", worst < 1e-12, "somme des bandes non floutees = image de depart a %.1e pres (5 cameras)" % worst)

# 2. Fractions par bande.
S = CameraSim("sonya7s2", lens_loca=True)
T = S.lens.table
M = CameraSim("kai0373_3ccd", lens_loca=True).lens.table
err = max(np.abs(T.sum(0) - 1).max(), np.abs(M.sum(0) - 1).max())
check("fractions : somme", err < 1e-12 and T.min() >= 0 and M.min() >= 0, "1 a %.1e pres, aucune part negative" % err)
g = S.scene_to_cam(np.ones((8, 8, 3)))[4, 4]
check("fractions : gris", np.allclose(g, S.spectral.white_raw, atol=1e-3), "blanc uniforme -> %s (blanc brut %s)" % (
    np.round(g, 4), np.round(S.spectral.white_raw, 4)))
red = T[:2, 0, -1, -1, 0].sum()
check("fuite violette du filtre rouge", T[0, 0, -1, -1, 0] > 0 and red > 0.01,
      "%.1f %% du signal rouge d'un blanc vient de 380-430 nm (courbes mesurees du Sony)" % (100 * red))

# 3. Energie conservee (mire loin des bords).
worst = 0.0
for kw in (dict(), dict(lens_defocus_um=80.0, lens_spherical=0.7), dict(lens_preset="300_f4_ancien"), dict(lens_quality="exacte")):
    a = sim(**kw).scene_to_cam(disk(8.0)).sum((0, 1))
    b = sim(lens_loca=False).scene_to_cam(disk(8.0)).sum((0, 1))
    worst = max(worst, float(np.abs(a / b - 1).max()))
check("energie conservee", worst < 1e-9, "ecart %.1e par canal" % worst)

# 4. Noyau : comparaison avec une convolution ecrite a la main, pixels non carres compris.
k = lens.disk_kernel(3.3, 2.4, 0.6, -1.0)
img = rng.random((24, 31))
ny, nx = k.shape[0] // 2, k.shape[1] // 2
pad = np.pad(img, ((ny, ny), (nx, nx)), mode="reflect")
hand = sum(k[j, i] * pad[j:j + 24, i:i + 31] for j in range(k.shape[0]) for i in range(k.shape[1]))
import cv2                                                     # noqa: E402
e = np.abs(cv2.filter2D(img, cv2.CV_64F, k, borderType=cv2.BORDER_REFLECT_101) - hand).max()
area = [abs((lens.disk_kernel(r, r) > 0).size and 1 / lens.disk_kernel(r, r).max() / (np.pi * r * r) - 1) for r in (3.0, 6.4, 12.7)]
check("noyau disque", e < 1e-12 and k.shape == (5, 7) and max(area) < 0.01,
      "filtre = somme directe a %.1e pres (bords en miroir) ; aire du disque a %.1f %% pres" % (e, 100 * max(area)))

# 5. Ordres de grandeur (spec 3.4).
z = lens.PRESETS["50_f14"][2:]
dz = lens.focal_shift_um([450.0, 400.0], *z, 550.0)
got = [float(d / (2 * 1.4 * lens.pixel_um(load_profile("sonya7s2"), w * 9 // 16, w)[0])) for w in (1920, 4240) for d in dz]
want = [40.0 / 2.8 / (35600 / 1920), 104.03 / 2.8 / (35600 / 1920), 40.0 / 2.8 / (35600 / 4240), 104.03 / 2.8 / (35600 / 4240)]
check("ordres de grandeur", np.allclose(got, want, rtol=0.01), "Sony : %.1f et %.1f px en HD, %.1f et %.1f px sur la vraie grille (450 et 400 nm)" % tuple(got))

# 6. Anneau violet, et diminution en 1/N. Largeur : ou le bleu tombe sous 1 % de la source, avant la mosaique.
def width(n):
    s = sim(lens_f_number=n, lens_diffraction=False, lens_quality="exacte")
    b = s.scene_to_cam(disk(8.0))[N // 2, :, 2]
    d = DIST[N // 2]
    right = xx[N // 2] > 0
    d, b = d[right], b[right] / b.max()
    i = int(np.argmax(b < 0.01))
    return d[i - 1] + (b[i - 1] - 0.01) / (b[i - 1] - b[i])


out = sim().process(disk(8.0)) @ AP1_TO_SRGB.T
r = ring(out, 2, 4)
w14, w28, w56 = width(1.4), width(2.8), width(5.6)
check("anneau violet", r[2] > r[0] > r[1] and 5 <= w14 <= 10, "a 2-4 px du bord, RVB lineaire %s ; largeur %.1f px" % (np.round(r, 2), w14))
check("largeur en 1/N", abs(w28 / w14 - 0.5) < 0.075, "%.1f px a f/1,4 ; %.1f px a f/2,8 ; %.1f px a f/5,6" % (w14, w28, w56))
far = lambda n: np.abs(ring(sim(lens_f_number=n).process(disk(8.0)), 3, 5)).max()
check("presque invisible a f/5,6", far(5.6) < 0.01 < far(1.4), "a 3-5 px du bord : %.4f du blanc, contre %.2f a f/1,4" % (far(5.6), far(1.4)))

# 7. Exposition : la frange ne grandit qu'avec la lumiere (aucun masque, aucun seuil).
def chroma(v, **kw):
    """Saturation moyenne affichee de la couronne (sRGB 8 bits), fond gris a 2 % ; objectif moins sans objectif."""
    f = lambda on: ring(np.ptp(preview_srgb(sim(lens_loca=on, **kw).process(disk(v, 0.02))).astype(float), axis=-1), 2, 10)
    return f(True) - f(False)


levels = [chroma(v) for v in (0.05, 0.5, 1, 4, 16, 64)]
check("balayage d'exposition", all(b > a for a, b in zip(levels, levels[1:])) and levels[0] < 2 and levels[-1] > 60,
      "ecart de couleur moyen (0-255) pour un disque a 0,05 ; 0,5 ; 1 ; 4 ; 16 ; 64 : " + ", ".join("%.0f" % v for v in levels))

# 8. Signe du defocus : magenta devant, vert derriere (brut equilibre en blanc).
def balanced(d):
    s = sim(lens_defocus_um=d)
    return ring(s.scene_to_cam(disk(8.0)) * s.color.wb_gains, 2, 6)


f, b = balanced(80.0), balanced(-80.0)
check("signe du defocus", f[0] > f[1] and f[2] > f[1] and b[1] > b[0] and b[1] > b[2],
      "devant %s : magenta ; derriere %s : vert" % (np.round(f, 2), np.round(b, 2)))

# 9. Plausibilite (Kim et Park, EUSIPCO 2008) : leur detecteur reconnait la frange.
img = preview_srgb(sim().process(disk(8.0, 0.02))).astype(int)
near = cv2.dilate((img.min(-1) >= 230).astype(np.uint8), np.ones((9, 9), np.uint8)) > 0
fringe = near & (DIST > 0) & (np.ptp(img, axis=-1) > 25)
hit = (img[..., 2] - img[..., 1] > 25) & (img[..., 0] - img[..., 2] < 25)
check("detecteur de Kim et Park", hit[fringe].mean() > 0.5 and hit[DIST < -5].mean() == 0,
      "%.0f %% des pixels de frange reconnus, 0 dans le disque sature" % (100 * hit[fringe].mean()))

# 10. Le decoupage en 14 bandes contre un calcul longueur d'onde par longueur d'onde (81).
edges = sp.BAND_EDGES
for d in (0.0, 80.0):
    a = sim(lens_quality="exacte", lens_defocus_um=d).scene_to_cam(disk(1.0))
    q = sim(lens_quality="rapide", lens_defocus_um=d).scene_to_cam(disk(1.0))
    sp.BAND_EDGES = np.arange(377.5, 783.0, 5.0)
    try:
        full = sim(lens_quality="exacte", lens_defocus_um=d).scene_to_cam(disk(1.0))
    finally:
        sp.BAND_EDGES = edges
    ea, eq = np.abs(a - full).max(), np.abs(q - full).max()
    check("14 bandes contre 81 longueurs d'onde", ea < 0.03 and eq < 0.04,
          "defocus %+.0f um : %.1f %% du blanc au pire (exacte), %.1f %% (rapide)" % (d, 100 * ea, 100 * eq))

# 11. Egaliseur : pousse la frange, laisse un gris neutre.
s5 = sim(lens_eq_violet=5.0)
grey = s5.process(np.full((32, 32, 3), 0.18))[16, 16]
check("egaliseur", np.allclose(grey, grey.mean(), rtol=2e-3) and chroma(8.0, lens_eq_violet=5.0) > chroma(8.0),
      "gris 0,18 -> %s ; frange %.0f -> %.0f" % (np.round(grey, 4), chroma(8.0), chroma(8.0, lens_eq_violet=5.0)))

# 12. Taille des pixels : image, vraie grille (photosites rectangulaires), mode video recadre.
p = load_profile("sonya7s2")
hg, wg = resolution.sensor_grid(p, 1080, 1920)
a, b = lens.pixel_um(p, 1080, 1920)[0], lens.pixel_um(p, hg, wg, grid=True)[0]
check("image et vraie grille", abs(a / b / (wg / 1920) - 1) < 1e-3, "%.2f et %.2f um par pixel" % (a, b))
p = load_profile("icx409ak_camcorder")
a = lens.pixel_um(p, 582, 560, grid=True)
check("photosites rectangulaires", np.allclose(a, (6.5, 6.25)), "camescope : %.2f x %.2f um, tache en ellipse sur la grille" % a)
p = load_profile("canoneos5d4")
full, crop = (lens.pixel_um(p, 1080, 1920, window=p["video_modes"][m]["window"])[0] for m in ("1080p", "4k"))
check("mode video recadre", abs(full / crop - 3780 / 2160) < 0.02, "5D Mark IV : %.1f um en 1080p, %.1f um en 4K recadre (frange 1,75 fois plus large ; la hauteur limite)" % (full, crop))
small = np.full((108, 192, 3), 0.02)
small[40:60, 80:110] = 8.0
K = {**Q, "lens_preset": "300_f4_ancien", "lens_sensor_mm": 2.0}
for name, cam, kw in (("mode video", "canoneos5d4", dict(video_mode="4k")), ("vraie grille", "icx409ak_camcorder", dict(sensor_resolution="capteur")),
                      ("tube", "plumbicon_xq1410", {}), ("3 CCD", "kai0373_3ccd", {})):
    a = CameraSim(cam, **K, lens_loca=True, **kw).process_frame(small, 0)[0]
    b = CameraSim(cam, **K, **kw).process_frame(small, 0)[0]
    d = (a - b)[34:66, 72:118]
    check("chaine complete, " + name, a.shape == b.shape and np.isfinite(a).all() and np.abs(d).max() > 0.05, "ecart maximal %.2f" % np.abs(d).max())

# 13. Reconstruction des blancs ecretes (approximation).
x = np.full((4, 4, 3), 0.5)
x[0] = 1.0
y = lens.rebuild_highlights(x, 3.0, 0.95)
check("blancs ecretes", np.allclose(y[0], 8.0) and np.array_equal(y[1:], x[1:]) and lens.rebuild_highlights(x, 0.0, 0.95) is x,
      "1,0 -> 8 a +3 diaphragmes ; sous le seuil, rien ne change")

# 14. Petite image, grand flou : pas d'erreur.
t = CameraSim("sonya7s2", lens_loca=True, lens_defocus_um=5000.0, lens_sensor_mm=1.0).scene_to_cam(np.ones((6, 9, 3)))
check("flou plus grand que l'image", np.isfinite(t).all() and np.ptp(t[..., 1]) < 1e-9, "image unie inchangee")

# 15. Temps de calcul en HD.
hd = np.full((1080, 1920, 3), 0.18)
for q in ("rapide", "exacte"):
    s = CameraSim("sonya7s2", lens_loca=True, lens_quality=q)
    t0 = time.time()
    s.scene_to_cam(hd)
    n = len(s.lens.groups(lens.pixel_um(s.profile, 1080, 1920)))
    print("      temps en HD, %s : %.1f s, %d groupes" % (q, time.time() - t0, n))

print("\n%d / %d tests reussis" % (sum(results), len(results)))
sys.exit(0 if all(results) else 1)
