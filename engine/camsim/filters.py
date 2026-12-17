"""Filtre passe-bas optique colle sur le capteur (filtre anti-moire).

Un filtre passe-bas classique est fait de lames birefringentes qui dedoublent
chaque rayon : une fois horizontalement, une fois verticalement. Chaque point de
l'image devient donc quatre points, ecartes de d pixels. Sa reponse en frequence est

    MTF(fx, fy) = cos(pi * d_h * fx) * cos(pi * d_v * fy)

Avec d = 1 pixel, la reponse s'annule a la frequence de Nyquist (0,5 cycle par
pixel) : c'est le reglage "theorique" qui supprime le moire. d = 0 : pas de filtre.

Deux calculs (reglage olpf_model) :

- "photosites" (corrige, par defaut) : la lumiere est deplacee de +d/2 et -d/2 puis
  recueillie de nouveau par les photosites. A l'interieur d'un photosite, la lumiere est
  supposee varier en ligne droite, avec une pente limitee par les voisins (reconstruction
  conservative et monotone : van Leer 1977, J. Comput. Phys. 23, 276). La lumiere reste
  positive et sa somme est gardee : deux copies de la scene ne peuvent pas onduler.
  HYPOTHESE : repartition dans le photosite. Le contraste des details moyens est donc un peu
  plus bas que la theorie (0,625 au lieu de 0,707 a 0,25 cycle par pixel, pour d = 1).
- "fourier" (ancien, versions 2.4 et avant) : la reponse exacte est appliquee dans le domaine
  de Fourier. Juste pour un detail periodique, mais un bord ou un point tres lumineux
  ondule sur plus de 15 pixels, ce qu'un vrai filtre ne fait pas (Gibbs). Garde pour que
  les projets existants rendent a l'identique.
"""
import numpy as np


def optical_low_pass(img, d_h, d_v, pad=16):
    """img : (H, W, C) en lumiere lineaire. d_h, d_v : ecart des points, en pixels."""
    if d_h <= 0 and d_v <= 0:
        return img
    h, w = img.shape[:2]
    x = np.pad(img, ((pad, pad), (pad, pad), (0, 0)), mode="reflect")
    H, W = x.shape[:2]
    fy = np.fft.fftfreq(H)[:, None]
    fx = np.fft.rfftfreq(W)[None, :]
    mtf = np.cos(np.pi * max(d_h, 0.0) * fx) * np.cos(np.pi * max(d_v, 0.0) * fy)
    spec = np.fft.rfft2(x, axes=(0, 1)) * mtf[..., None]
    out = np.fft.irfft2(spec, s=(H, W), axes=(0, 1))[pad:pad + h, pad:pad + w]
    return np.maximum(out, 0.0)      # la lumiere ne peut pas etre negative


def _split_axis(u, d):
    """Deux copies de la lumiere, a +d/2 et -d/2, le long du premier axe ; memes calculs que olpf_split (C++)."""
    a = 0.5 * d
    m = int(np.floor(a))
    f = a - m
    pad = m + 2
    x = np.pad(u, ((pad, pad),) + ((0, 0),) * (u.ndim - 1), mode="reflect")
    left, right = x[1:-1] - x[:-2], x[2:] - x[1:-1]
    slope = np.minimum(np.abs(0.5 * (left + right)), 2.0 * np.minimum(np.abs(left), np.abs(right)))
    slope = np.where(left * right > 0, np.copysign(slope, left), 0.0)
    x = x[1:-1]                                    # meme decoupe que la pente : pixel i -> indice i + m + 1
    n = u.shape[0]

    def at(v, k):
        return v[m + 1 + k:m + 1 + k + n]
    near, far = 0.5 * f, 0.5 * (1.0 - f)           # centre de chaque morceau, depuis le centre du photosite
    plus = (1.0 - f) * (at(x, -m) - at(slope, -m) * near) + f * (at(x, -m - 1) + at(slope, -m - 1) * far)
    minus = (1.0 - f) * (at(x, m) + at(slope, m) * near) + f * (at(x, m + 1) - at(slope, m + 1) * far)
    return 0.5 * (plus + minus)


def four_point_filter(img, d_h, d_v):
    """Filtre a quatre points sans ondulation : horizontal puis vertical, bords en miroir."""
    out = np.asarray(img, dtype=np.float64)
    if d_h > 0:
        out = np.moveaxis(_split_axis(np.moveaxis(out, 1, 0), d_h), 0, 1)
    if d_v > 0:
        out = _split_axis(out, d_v)
    return np.maximum(out, 0.0) if d_h > 0 or d_v > 0 else img


def low_pass(img, d_h, d_v, model="photosites"):
    """Filtre passe-bas du capteur, selon le reglage olpf_model."""
    if model not in ("photosites", "fourier"):
        raise ValueError("olpf_model : photosites ou fourier")
    return (four_point_filter if model == "photosites" else optical_low_pass)(img, d_h, d_v)


def subpixel_shift(plane, dx, dy, pad=16):
    """Decale un plan (H, W) de (dx, dy) pixels, valeurs non entieres comprises (phase de Fourier)."""
    if dx == 0 and dy == 0:
        return plane
    h, w = plane.shape
    x = np.pad(plane, ((pad, pad), (pad, pad)), mode="reflect")
    H, W = x.shape
    fy = np.fft.fftfreq(H)[:, None]
    fx = np.fft.rfftfreq(W)[None, :]
    spec = np.fft.rfft2(x) * np.exp(-2j * np.pi * (fx * dx + fy * dy))
    return np.maximum(np.fft.irfft2(spec, s=(H, W))[pad:pad + h, pad:pad + w], 0.0)
