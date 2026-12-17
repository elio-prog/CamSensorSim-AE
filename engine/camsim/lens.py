"""Franges colorees de l'objectif : aberration chromatique axiale (LoCA), la cause optique des franges violettes.

Physique
- L'indice du verre depend de la longueur d'onde : chaque couleur fait son point a une distance un peu
  differente. Un objectif corrige (achromat) rassemble deux longueurs d'onde ; l'ecart restant, le spectre
  secondaire, suit une parabole dont le sommet est pres du vert (telescope-optics.net, "Secondary spectrum").
- Sur le capteur, une longueur d'onde decalee de dz (um) donne une tache de diametre |dz| / N : la frange
  diminue en 1/N quand on ferme le diaphragme.
- Au plan de nettete, le violet et le rouge sont flous et le vert est net : halo magenta-violet symetrique.
  Devant (defocus > 0) il se renforce ; derriere (defocus < 0), c'est le vert qui deborde.
- La frange ne devient visible qu'autour des zones surexposees : dans la source, le capteur sature et reste
  blanc ; a cote, la petite part etalee suffit a colorer le fond. Il n'y a donc aucun masque ici : le flou
  s'applique a toute la lumiere, avant le capteur.

Methode
- La reponse de la camera est decoupee en 14 bandes de longueurs d'onde (spectral.band_fractions) ; la somme
  des bandes redonne exactement l'image de depart. Chaque bande est floutee avec son propre rayon.
- Les spectres viennent de Jakob et Hanika (2019), les sensibilites des mesures rawtoaces : la couleur des
  franges n'est jamais imposee.

Limites
- Pas de courbe dz(l) mesuree et publiee pour un objectif photo precis : le modele a trois termes est cale sur
  des ordres de grandeur. Les valeurs marquees (+) dans PRESETS sont des extrapolations.
- Lentille mince, meme tache dans tout le champ, ni coma ni spherochromatisme complet.
- Image plane : un seul defocus pour toute l'image (pas de carte de profondeur).
- La tache est centree sur le pixel : plus petite que lui, elle n'en sort pas et ne floute rien.
- Franges coupees au bord de l'image (bords en miroir, comme le filtre passe-bas).
"""
import math

import cv2
import numpy as np

from . import spectral as sp

LAMBDA_V, LAMBDA_MIN = 440.0, 380.0      # debut de la remontee violette ; debut des donnees spectrales (nm)
R_MIN_PX = 0.05                          # en dessous : pas de flou
SUPER = 8                                # surechantillonnage du disque (8 x 8 points par pixel)
STEP = {"exacte": 1e-6, "rapide": 0.25}  # les bandes de rayons voisins (px) sont floutees ensemble

# Objectifs types : f/, focale (mm), spectre secondaire, equilibre bleu/rouge, exces violet (um).
# (+) = extrapolation de modelisation, pas une mesure publiee.
PRESETS = {
    "50_f14": (1.4, 50.0, 35.0, -5.0, 60.0),        # etalement mesure 30-60 um (Planar, Nikkor, Pop. Photo. 1981-83) ; violet (+)
    "50_f12_ancien": (1.2, 55.0, 60.0, -10.0, 120.0),   # Canon FD 50/1,2 : 80 um (meme source) ; violet (+)
    "apo": (1.4, 55.0, 7.0, 0.0, 15.0),             # Zeiss Otus : environ 1 px de frange (Ming Thein, 2013) ; (+)
    "300_f4_ancien": (4.0, 300.0, 160.0, -20.0, 200.0),  # sans verre ED : regle focale / 1850 = 162 um ; violet (+)
    "300_f28_ed": (2.8, 300.0, 30.0, 0.0, 40.0),    # verres a dispersion partielle anormale ; (+)
    "kit_18_f35": (3.5, 18.0, 10.0, 0.0, 30.0),     # regle focale / 1850 ; violet (+)
    "cine_35_t2": (2.0, 35.0, 15.0, 0.0, 30.0),     # (+)
    "smartphone": (1.8, 6.0, 3.0, 0.0, 10.0),       # (+)
    "perso": (1.4, 50.0, 0.0, 0.0, 0.0),            # tout vient des reglages
}


def focal_shift_um(lam, zsec, zprim, zviolet, lambda0):
    """Decalage focal chromatique dz (um) ; > 0 : le point se fait derriere le capteur."""
    lam = np.asarray(lam, dtype=np.float64)
    u = (lam - lambda0) / 100.0
    v = np.maximum(0.0, (LAMBDA_V - lam) / (LAMBDA_V - LAMBDA_MIN))
    return zsec * u * u + zprim * u + zviolet * v ** 3


def pixel_um(profile, h, w, grid=False, window=None, sensor_mm=None):
    """Taille (largeur, hauteur) en um, sur le capteur, d'un pixel de l'image de travail (h, w).

    grid      : l'image de travail est la vraie grille (un pixel = un photosite, pas toujours carre).
    window    : partie du capteur lue en video, [largeur, hauteur] en photosites.
    sensor_mm : largeur imposee du capteur ; la hauteur garde les proportions du profil.
    """
    mw, mh = (float(v) for v in profile["sensor_size_mm"])
    if sensor_mm is not None:
        mw, mh = float(sensor_mm), float(sensor_mm) * mh / mw
    pw, ph = (float(v) for v in profile["sensor_pixels"])
    if grid:
        return mw * 1000.0 / pw, mh * 1000.0 / ph
    if window is not None:
        mw, mh = mw * float(window[0]) / pw, mh * float(window[1]) / ph
    # Meme cadrage que resolution.sensor_grid : l'image garde ses proportions dans la zone utile.
    width = mw if w / h >= mw / mh else mh * w / h
    px = width * 1000.0 / w
    return px, px


def disk_kernel(rx, ry, spherical=0.0, side=1.0):
    """Tache de flou : disque (ellipse si les pixels ne sont pas carres), poids = surface couverte.

    spherical : repartition de l'aberration spherique, bord renforce d'un cote du point et centre renforce
    de l'autre (Nasse, Zeiss, "Depth of field and bokeh") : intensite 1 + s signe (2 rho^2 - 1).
    Renvoie None si la tache reste dans le pixel central.
    """
    nx, ny = max(0, math.ceil(rx + 0.5) - 1), max(0, math.ceil(ry + 0.5) - 1)
    if (nx == 0 and ny == 0) or max(rx, ry) < R_MIN_PX:
        return None
    sub = (np.arange(SUPER) + 0.5) / SUPER - 0.5
    x = (np.arange(-nx, nx + 1)[:, None] + sub[None, :]).ravel() / rx
    y = (np.arange(-ny, ny + 1)[:, None] + sub[None, :]).ravel() / ry
    rho2 = x[None, :] ** 2 + y[:, None] ** 2
    i = np.where(rho2 <= 1.0, np.maximum(0.0, 1.0 + spherical * side * (2.0 * rho2 - 1.0)), 0.0)
    k = i.reshape(2 * ny + 1, SUPER, 2 * nx + 1, SUPER).sum(axis=(1, 3))
    return k / k.sum()


def rebuild_highlights(x, ev, threshold):
    """APPROXIMATION, pas de la physique : redonne de l'energie aux blancs ecretes d'une source 8/16 bits.

    Gain de 1 au seuil a 2^ev pour un maximum RVB de 1, montee douce (smoothstep). Inutile en 32 bits.
    """
    if ev <= 0.0:
        return x
    m = x.max(axis=-1)
    t = np.clip((m - threshold) / max(1.0 - threshold, 1e-6), 0.0, 1.0)
    return x * np.exp2(ev * t * t * (3.0 - 2.0 * t))[..., None]


class Lens:
    """Aberration chromatique axiale d'un objectif devant une camera donnee."""

    def __init__(self, settings, profile, response):
        """response (81, 3) : reponse de la camera par longueur d'onde (lumiere D65 comprise)."""
        s = settings
        if s["lens_preset"] not in PRESETS:
            raise ValueError("lens_preset inconnu : %r" % s["lens_preset"])
        if s["lens_quality"] not in STEP:
            raise ValueError("lens_quality inconnu : %r" % s["lens_quality"])
        pick = lambda key, default: default if s[key] is None else float(s[key])
        n0, f0, zs, zp, zv = PRESETS[s["lens_preset"]]
        self.n = pick("lens_f_number", n0)
        self.focal = pick("lens_focal_mm", f0)
        if self.n <= 0 or self.focal <= 0:
            raise ValueError("l'ouverture et la focale doivent etre positives")
        scale = self.focal / f0 if s["lens_scale_with_focal"] else 1.0    # spectre secondaire proportionnel a f
        self.z = tuple(scale * pick(k, d) for k, d in
                       (("lens_zsec_um", zs), ("lens_zprim_um", zp), ("lens_zviolet_um", zv)))
        self.settings, self.profile = s, profile
        self.table = sp.band_table(response)                              # (B, 3, G, G, 3)
        self.centres = sp.band_centres(response)
        mid = 0.5 * (sp.BAND_EDGES[:-1] + sp.BAND_EDGES[1:])
        self.eq = np.ones(len(mid))
        self.eq[mid < 450.0] = float(s["lens_eq_violet"])
        self.eq[(mid >= 490.0) & (mid <= 570.0)] = float(s["lens_eq_green"])
        self.eq[mid > 600.0] = float(s["lens_eq_red"])
        # L'egaliseur change la couleur des franges, pas celle d'un gris net.
        self.white_gain = np.ones(3)
        if np.any(self.eq != 1.0):
            g = (self.eq[:, None] * self.table[:, 0, -1, -1]).sum(axis=0)
            self.white_gain = np.where(g > 1e-9, 1.0 / np.maximum(g, 1e-9), 1.0)

    def defocus_um(self):
        """Defocus de chaque bande (um, cote image) : celui du sujet plus le decalage chromatique."""
        return float(self.settings["lens_defocus_um"]) + focal_shift_um(
            self.centres, *self.z, float(self.settings["lens_lambda0_nm"]))

    def radii_um(self):
        """Rayon de la tache de chaque bande sur le capteur (um)."""
        geo = np.abs(self.defocus_um()) / (2.0 * self.n)
        if not self.settings["lens_diffraction"]:
            return geo
        airy = 1.22 * self.centres / 1000.0 * self.n                      # rayon du disque d'Airy
        return np.sqrt(geo ** 2 + (0.5 * airy) ** 2)

    def groups(self, px):
        """Bandes a flouter ensemble : liste de (rx, ry, cote du point, [bandes]). px = (um, um)."""
        step = STEP[self.settings["lens_quality"]]
        spherical = float(self.settings["lens_spherical"])
        r = self.radii_um() / px[0]
        side = np.where(self.defocus_um() >= 0.0, 1.0, -1.0) if spherical else np.ones(len(r))
        found = {}
        for b in range(len(r)):
            found.setdefault((int(math.floor(r[b] / step + 0.5)), side[b]), []).append(b)
        out = []
        for (_, sd), bands in sorted(found.items()):
            rx = float(sum(r[b] for b in bands) / len(bands))
            out.append((rx, rx * px[0] / px[1], float(sd), bands))
        return out

    def apply(self, scene_ap1, cam, window=None):
        """Image de la camera sans objectif (cam) -> avec les franges. scene_ap1 donne les spectres."""
        s = self.settings
        h, w = cam.shape[:2]
        grid = window is None and s["sensor_resolution"] == "capteur"
        px = pixel_um(self.profile, h, w, grid, window, s["lens_sensor_mm"])
        look = sp.ChromaLookup(scene_ap1)
        out = np.zeros_like(cam)
        for rx, ry, side, bands in self.groups(px):
            part = look(np.tensordot(self.eq[bands], self.table[bands], axes=1)) * cam
            k = disk_kernel(rx, ry, float(s["lens_spherical"]), side)
            if k is not None:
                part = cv2.filter2D(part, cv2.CV_64F, k, borderType=cv2.BORDER_REFLECT_101)
            out += part
        return np.maximum(out, 0.0) * self.white_gain
