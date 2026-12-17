"""Effets compiles (.aex) charges par un hote minimal, sans After Effects.

Usage : python tests/check_effect.py [ancien.aex nouveau.aex]   (apres compilation avec le SDK)

Compare l'effet 2.4 et l'effet 2.5 : memes reglages enregistres, memes images, quand l'objectif est coupe.
Verifie aussi la zone demandee (erreur 25::237) et l'objectif. Ne remplace pas l'essai dans After Effects.
"""
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "native" / "build" / "ae" / "Release"
HOST = BUILD / "check_effect.exe"
OLD = Path(sys.argv[1]) if len(sys.argv) > 2 else ROOT / "native" / "dist" / "2.4" / "CameraSim.aex"
NEW = Path(sys.argv[2]) if len(sys.argv) > 2 else BUILD / "CameraSim.aex"
TMP = Path(tempfile.mkdtemp()) / "image.raw"
TYPES = {8: np.uint8, 16: np.uint16, 32: np.float32}
results = []


def check(name, ok, detail=""):
    results.append(bool(ok))
    print(("OK    " if ok else "ECHEC ") + name + " : " + detail)


def params(aex):
    r = subprocess.run([HOST, aex, "params"], capture_output=True)
    lines = r.stdout.decode("cp1252", "replace").splitlines()
    return lines[0].split("\t")[1:], {int(x.split("\t")[0]): x.split("\t")[1:] for x in lines[1:]}


def render(aex, sets=None, bits=32, rect=(0, 0, 320, 180), old=False):
    TMP.unlink(missing_ok=True)
    args = ["%d=%g" % kv for kv in (sets or {}).items()]
    r = subprocess.run([HOST, aex, "render", TMP, str(bits), *map(str, rect), *(["ancien"] if old else []), *args], capture_output=True)
    if r.returncode:
        raise RuntimeError("%s %s : %s" % (Path(aex).name, args, r.stdout.decode("cp1252", "replace").strip()))
    return np.fromfile(TMP, TYPES[bits]).reshape(rect[3] - rect[1], rect[2] - rect[0], 4)


v_old, p_old = params(OLD)
v_new, p_new = params(NEW)
check("numero de version", v_old[0] == "1179649" and v_new[0] == "1212417", "%s -> %s" % (v_old[0], v_new[0]))
check("options de l'effet", v_old[1:] == v_new[1:], "identiques")
check("reglages de la 2.4", all(p_new.get(k) == v for k, v in p_old.items()), "%d inchanges" % len(p_old))
check("reglages ajoutes", set(p_new) - set(p_old) == set(range(210, 232)), "210 a 231")

# Chaque reglage pousse a une autre valeur : la 2.5 rend-elle la meme image que la 2.4 ?
cases = []
for k, (kind, lo, hi, dflt, _, _, menu) in p_old.items():
    lo, hi, dflt = float(lo), float(hi), float(dflt)
    if kind == "7":
        cases += [{k: i + 1} for i in range(menu.count("|") + 1) if i + 1 != dflt]
    elif kind == "4":
        cases.append({k: 1 - dflt})
    elif kind == "10":
        cases.append({k: dflt + (min(hi, max(1.0, 3 * dflt)) - dflt) * 0.5})
cases += [{1: c, 209: g} for c in range(1, 8) for g in (1, 2)]
bad, errors, changed = [], [], 0
ref = render(OLD)
for s in cases:
    try:
        a = render(OLD, s)
        b = render(NEW, s, old=True)
    except RuntimeError as e:
        errors.append(str(e))
        continue
    changed += not np.array_equal(a, ref)
    if not np.array_equal(a, b, equal_nan=True):
        bad.append((s, float(np.nanmax(np.abs(a - b)))))
check("projet 2.4 ouvert en 2.5 : memes images", not bad and not errors, "%d reglages essayes, %d changent l'image %s %s" % (len(cases), changed, bad[:5], errors[:3]))
check("projet 2.4 ouvert en 2.5, 8 et 16 bits", all(np.array_equal(render(OLD, bits=b), render(NEW, bits=b, old=True)) for b in (8, 16)), "identiques")

new = render(NEW)
check("effet neuf : filtre corrige", not np.array_equal(new, ref) and np.array_equal(new, render(NEW, {231: 1}, old=True))
      and np.array_equal(ref, render(NEW, {231: 2})), "menu 231 : 1 = corrige, 2 = ancien")
gap = max(float(np.abs(render(NEW, {**c, 203: 2, 209: 1}) - render(NEW, {**c, 203: 2, 209: 2})).max()) for c in ({1: 1}, {1: 2}, {1: 1, 28: 2.6, 29: 0.4}))
check("filtre corrige, carte = processeur", gap <= 1e-6, "ecart max %.2g" % gap)

# A 320 px de large, la frange au plan de nettete est plus petite que le pixel : defocus de 300 um.
ON = {211: 1, 220: 300}
rect = (37, 21, 211, 140)
for name, s in (("defaut", {}), ("objectif", ON), ("obturateur deroulant", {201: 20})):
    full = render(NEW, s)
    part = render(NEW, s, rect=rect)
    check("zone demandee, " + name, np.array_equal(part, full[rect[1]:rect[3], rect[0]:rect[2]]), "meme image, recadree")

base = render(NEW)
lens = render(NEW, ON)
check("case decochee", np.array_equal(base, render(NEW, {220: 300})), "le defocus seul ne fait rien")
check("objectif actif", np.isfinite(lens).all() and not np.array_equal(base, lens), "ecart max %.3g" % np.abs(lens - base).max())
# Bruit et convertisseur actifs : un ecart de 1e-8 pose pile sur un seuil fait basculer un photosite d'un niveau,
# soit 13 pixels apres le dematricage de Malvar. On admet deux photosites au plus par image.
gap, flips = 0.0, 0
for k in range(1, 10):
    d = np.abs(render(NEW, {**ON, 212: k, 209: 1}) - render(NEW, {**ON, 212: k, 209: 2})).max(-1)
    gap, flips = max(gap, float(d.max())), max(flips, int((d > 1e-6).sum()))
check("objectif, carte = processeur", gap <= 3e-4 and flips <= 26, "9 objectifs, %d pixels differents au plus, ecart max %.2g" % (flips, gap))
# Mouvement ignore (203) : son estimation differe un peu entre carte et processeur sur la seconde trame du
# camescope (0,003 au plus, deja en 2.4, objectif coupe). On mesure ici l'objectif seul.
gap = max(float(np.abs(render(NEW, {**ON, **c, 203: 2, 209: 1}) - render(NEW, {**ON, **c, 203: 2, 209: 2})).max())
          for c in ({1: 6}, {1: 7}, {1: 3, 13: 2}, {1: 1, 13: 3}))
check("objectif, carte = processeur (3 CCD, camescope, video)", gap <= 1e-5, "ecart max %.2g" % gap)
ok = all(np.isfinite(render(NEW, {**ON, 1: c}, bits=b).astype(float)).all() for c in range(1, 8) for b in (8, 16, 32))
check("objectif, 7 cameras, 8/16/32 bits", ok, "aucune erreur")

ANALOG = [x.with_name("CameraSimAnalog.aex") for x in (OLD, NEW)]
check("signal analogique 2.4 = 2.5", params(ANALOG[0]) == params(ANALOG[1]) and
      all(np.array_equal(render(ANALOG[0], bits=b), render(ANALOG[1], bits=b)) for b in (8, 16, 32)), "reglages et images identiques")

print("\n%d / %d controles reussis" % (sum(results), len(results)))
sys.exit(0 if all(results) else 1)
