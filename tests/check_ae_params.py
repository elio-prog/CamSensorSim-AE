"""Reglages de l'effet After Effects (native/ae/camera_params.h), sans After Effects ni SDK.

Usage : python tests/check_ae_params.py   (apres compilation de native/)

Un projet enregistre retrouve ses valeurs par le numero de chaque reglage : ceux de la version 2.4
(tests/ae_params_2.4.txt) doivent garder numero, type, bornes, defaut et menu, et rendre la meme image.
"""
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "engine"))
from camsim import lens                               # noqa: E402

TOOL = ROOT / "native" / "build" / "core" / "Release" / "check_params.exe"
results = []


def check(name, ok, detail=""):
    results.append(bool(ok))
    print(("OK    " if ok else "ECHEC ") + name + " : " + detail)


def read(text):
    params, other = {}, {}
    count = 0
    for line in text.splitlines():
        f = line.split("\t")
        if f[0].isdigit():
            params[int(f[0])] = f[1:]
            count += 1
        else:
            other["rendu " + f[1] if f[0] == "rendu" else f[0]] = f[2:] if f[0] == "rendu" else f[1:]
    return params, other, count


old, oref, n_old = read((ROOT / "tests" / "ae_params_2.4.txt").read_text())
new, out, n_new = read(subprocess.run([str(TOOL)], capture_output=True, text=True, check=True).stdout)
check("numeros uniques", len(new) == n_new and len(old) == n_old, "%d reglages et groupes" % n_new)
changed = [k for k in old if new.get(k) != old[k]]
check("reglages de la 2.4 inchanges", not changed, "%d compares, modifies : %s" % (len(old), changed))
check("numeros neufs", sorted(set(new) - set(old)) == list(range(210, 232)), "210 a 231")
check("noms des nouveaux reglages", all(len(new[k][5 - 1]) <= 31 for k in range(210, 232)), "31 caracteres au plus")
check("menu des objectifs", len(new[212][5].split("|")) == len(lens.PRESETS) == int(out["objectifs"][0]), "%d choix" % len(lens.PRESETS))
check("projet 2.4 : meme rendu", out["rendu ancien"] == oref["rendu defaut"], " ".join(out["rendu ancien"]))
check("effet neuf : filtre passe-bas corrige", out["rendu defaut"] == out["rendu coupe"] != out["rendu ancien"], " ".join(out["rendu defaut"]))
check("objectif actif : l'image change", out["rendu objectif"] != out["rendu defaut"], "")
check("valeurs par defaut = objectif type du moteur", out["defauts_objectif"] == ["1"], "memes rayons")
check("grises, objectif coupe", set(out["grises"]) == set(oref["grises"]) | {str(k) for k in range(212, 230)}, "211 seul actif")
check("grises, objectif actif", set(out["grises_objectif"]) == set(oref["grises"]) | {"214", "229"}, "focale et seuil seulement")
print("\n%d / %d controles reussis" % (sum(results), len(results)))
sys.exit(0 if all(results) else 1)
