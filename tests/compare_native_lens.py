"""Franges colorees de l'objectif : coeur natif C++ (native/core/lens.cpp) contre moteur Python (lens.py).

Usage : python tests/compare_native_lens.py   (apres compilation de native/)

Sans bruit ni filtre passe-bas : meme image a 1e-5 pres (ecart maximal rapporte au maximum de l'image).
"""
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "engine"))

from camsim import CameraSim, lens                    # noqa: E402

CLI = ROOT / "native" / "build" / "core" / "Release" / "camsim_cli.exe"
PROFILES = ["sonya7s2", "nikond850", "canoneos5d4", "canoneos70d", "canoneos700d", "kai0373_3ccd", "icx409ak_camcorder"]
CMOS, THREE, CAM = range(5), 5, 6
PRESETS = list(lens.PRESETS)
TOL = 1e-5
results = []


def check(name, ok, detail):
    results.append(bool(ok))
    print(("OK    " if ok else "ECHEC ") + name + " : " + detail)


def native(img, **kw):
    h, w, _ = img.shape
    with tempfile.TemporaryDirectory() as td:
        a, b = Path(td) / "in.raw", Path(td) / "out.raw"
        img.astype("<f4").tofile(a)
        r = subprocess.run([str(CLI), str(a), str(b), str(w), str(h), "1"] + ["%s=%r" % (k, float(v)) for k, v in kw.items()],
                           capture_output=True, text=True)
        if r.returncode != 0:
            raise RuntimeError(r.stderr)
        return np.fromfile(b, dtype="<f4").reshape(h, w, 3).astype(np.float64), float(r.stdout.split()[0])


PY = dict(shot_noise=False, read_noise_model="off", row_noise_gain=0.0, color_bias_gain=0.0, prnu_sigma=0.0, dsnu_rel_sigma=0.0,
          dark_current_e_per_s=0.0, quantize=False, olpf_h_px=0.0, olpf_v_px=0.0, dsp_enabled="off")
C = dict(shot_noise=0, read_model=2, row_noise_gain=0, color_bias_gain=0, prnu_sigma=0, dsnu_rel_sigma=0, dark_current=0, quantize=0,
         olpf_h_px=0, olpf_v_px=0, dsp_mode=2)
OPEN_PY, OPEN_C = dict(clip_full_well=False, clip_highlights=False), dict(clip_full_well=0, clip_highlights=0)


def gap(img, prof, lens_kw, py=None, c=None):
    """Ecart relatif maximal entre les deux moteurs. lens_kw : reglages Python de l'objectif."""
    ckw = {}
    for k, v in lens_kw.items():
        if k == "lens_preset":
            ckw[k] = PRESETS.index(v)
        elif k == "lens_quality":
            ckw["lens_exact"] = v == "exacte"
        else:
            ckw[k] = v
    s = CameraSim(PROFILES[prof], **{**PY, "lens_loca": True, **lens_kw, **(py or {})})
    a = s.process_frame(img.astype(np.float32).astype(np.float64), 1)[0]
    b, _ = native(img, **{**C, "profile": prof, "lens_loca": 1, **ckw, **(c or {})})
    return float(np.abs(a - b).max() / np.abs(a).max())


# Image d'essai : degrade, couleurs saturees, noir, details fins, disque a +3 diaphragmes.
h, w = 90, 128
yy, xx = np.mgrid[0:h, 0:w]
img = np.stack([0.02 + 0.6 * xx / w, 0.02 + 0.4 * yy / h, 0.05 + 0.3 * (1 - xx / w)], -1)
img[10:30, 10:40] = (0.35, 0.0, 0.0)
img[50:75, 8:30] = (0.0, 0.02, 0.9)
img[40:50, 8:30] = 0.0
img[:, 118:] = np.where((np.arange(w)[118:] % 2) == 0, 0.5, 0.05)[None, :, None]
img[np.hypot(xx - 75, yy - 45) <= 16] = 8.0
MM = dict(lens_sensor_mm=2.0)                         # gros plan : des rayons de plusieurs pixels

if not CLI.exists():
    print("outil natif introuvable : %s (compiler d'abord native/)" % CLI)
    sys.exit(1)

worst = max(gap(img, p, MM, dict(spectral=s), dict(spectral=s == "on")) for p in CMOS for s in ("on", "off"))
check("appareils photo, deux chemins de couleur", worst < TOL, "10 cas, capteur sature compris : ecart maximal %.1e" % worst)
worst = max(gap(img, 0, dict(MM, lens_quality=q), OPEN_PY, OPEN_C) for q in ("exacte", "rapide"))
check("sans ecretage", worst < TOL, "precision exacte et rapide : %.1e" % worst)
worst = max(gap(img, p, dict(lens_preset=k)) for k in PRESETS for p in (0, 1))
check("objectifs types, taille reelle du capteur", worst < TOL, "%d cas : %.1e" % (2 * len(PRESETS), worst))
CASES = dict(
    ouverture=dict(lens_f_number=2.8), focale=dict(lens_focal_mm=135, lens_scale_with_focal=1),
    aberrations=dict(lens_zsec_um=120, lens_zprim_um=-60, lens_zviolet_um=300, lens_lambda0_nm=520),
    equilibre_moins_un=dict(lens_zprim_um=-1), devant=dict(lens_defocus_um=80), derriere=dict(lens_defocus_um=-80),
    spherique_plus=dict(lens_defocus_um=60, lens_spherical=0.8), spherique_moins=dict(lens_spherical=-0.8, lens_defocus_um=-20),
    diffraction=dict(lens_diffraction=0), egaliseur=dict(lens_eq_violet=5, lens_eq_green=0.5, lens_eq_red=2),
    egaliseur_nul=dict(lens_eq_violet=0, lens_eq_green=0, lens_eq_red=0), blancs=dict(lens_hl_rebuild_ev=3, lens_hl_threshold=0.4),
    grand_flou=dict(lens_defocus_um=900))
for name, kw in CASES.items():
    e = max(gap(img, 0, dict(MM, lens_quality=q, **kw), OPEN_PY, OPEN_C) for q in ("exacte", "rapide"))
    check("reglage " + name, e < TOL, "%.1e" % e)
e = gap(img, THREE, dict(lens_preset="300_f4_ancien"), dict(interlace="off"), dict(interlace=0))
check("3 CCD (matrice)", e < TOL, "%.1e" % e)
e = gap(img, CAM, dict(lens_preset="300_f4_ancien"), dict(cmyg_chroma_bw_mhz=1.0), {})
check("camescope", e < TOL, "%.1e" % e)
for name, p in (("3 CCD", THREE), ("camescope", CAM)):
    e = gap(img, p, dict(lens_preset="300_f4_ancien"), dict(sensor_resolution="capteur"), dict(resolution=1))
    check("vraie grille, %s (tache en ellipse)" % name, e < 5e-5, "%.1e" % e)
# Mode video : 5e-5, car ses redimensionnements donnent deja 1.4e-5 d'ecart sans l'objectif.
for m, code in (("1080p", 1), ("4k", 2)):
    e = gap(img, 2, dict(MM, lens_sensor_mm=8.0), dict(video_mode=m), dict(video_mode=code))
    check("mode video %s (5D Mark IV)" % m, e < 5e-5, "%.1e" % e)

# Objectif coupe : les autres reglages de l'objectif ne changent rien (image identique bit a bit).
a, _ = native(img, profile=0)
b, _ = native(img, profile=0, lens_preset=3, lens_defocus_um=500, lens_hl_rebuild_ev=4)
check("objectif coupe", np.array_equal(a, b), "image identique bit a bit, bruit compris")
# Deux calculs : meme image (aucun etat global).
a, _ = native(img, profile=0, lens_loca=1)
b, _ = native(img, profile=0, lens_loca=1)
check("resultat reproductible", np.array_equal(a, b), "deux calculs identiques")

hd = np.tile(img, (12, 15, 1))[:1080, :1920]
for q in (0, 1):
    t0 = native(hd, profile=0, warmup=1)[1]
    t1 = native(hd, profile=0, warmup=1, lens_loca=1, lens_exact=q)[1]
    t2 = native(hd, profile=0, warmup=1, lens_loca=1, lens_exact=q, lens_defocus_um=1500)[1]
    print("      temps en HD, %s : +%.0f ms (camera seule %.0f ms) ; tres flou : +%.0f ms" % ("exacte" if q else "rapide", t1 - t0, t0, t2 - t0))

print("\n%d / %d comparaisons reussies" % (sum(results), len(results)))
sys.exit(0 if all(results) else 1)
