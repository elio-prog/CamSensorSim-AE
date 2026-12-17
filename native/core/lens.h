// Franges colorees de l'objectif : aberration chromatique axiale. Portage de engine/camsim/lens.py, qui
// explique la physique, les sources et les limites. Memes bandes, meme noyau, memes bords que Python.
#pragma once
#include <vector>

#include "camsim.h"

namespace camsim {

// Une ligne du noyau : poids non nuls dans [lo, hi) ; [a, b) : longue partie de poids egal (interieur du
// disque), prise d'un coup par une somme cumulee de la ligne d'image (a = b : pas de telle partie).
struct LensRun {
    int lo, a, b, hi;
};

// Un groupe de bandes floutees ensemble.
struct LensGroup {
    double rx = 0, ry = 0, side = 1;
    std::vector<int> bands;
    std::vector<double> table;               // part du groupe dans la reponse, par couleur : 3 x G x G x 3
    int nx = 0, ny = 0;                      // demi-tailles du noyau ; noyau vide : pas de flou
    std::vector<double> kernel;              // (2 ny + 1) x (2 nx + 1), somme 1
    std::vector<LensRun> runs;               // une par ligne du noyau
};

struct LensPlan {
    std::vector<LensGroup> groups;
    double white_gain[3] = {1, 1, 1};        // l'egaliseur laisse un gris net neutre
};

// Objectif type i : f/, focale (mm), spectre secondaire, equilibre bleu/rouge, exces violet (um).
const double* lens_preset(int i);
int lens_preset_count();

// Taille (um) d'un pixel de l'image de travail sur le capteur. window : partie lue en video, ou nul.
void lens_pixel_um(const Profile& P, const Settings& s, int w, int h, const int* window, double* px, double* py);

LensPlan lens_plan(const Profile& P, const Settings& s, bool spectral, int w, int h, const int* window);

// Redonne de l'energie aux blancs ecretes d'une source 8/16 bits (approximation) ; rgb : n pixels.
void lens_rebuild(std::vector<float>& rgb, double ev, double threshold);

// cam : reponse de la camera sans objectif (w x h x 3), remplacee par la reponse avec les franges.
// scene : lumiere de scene ACEScg, qui donne le spectre de chaque pixel.
void lens_apply(const LensPlan& plan, const float* scene, std::vector<float>& cam, int w, int h);

}  // namespace camsim
