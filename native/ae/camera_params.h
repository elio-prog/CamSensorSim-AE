// Reglages de l'effet CameraSim, sans rien du SDK After Effects : table, numeros enregistres dans les projets,
// lecture des valeurs, reglages grises. Controle par tests/check_ae_params.py (outil check_params).
#pragma once
#include <algorithm>
#include <cmath>

#include "frame.h"
#include "lens.h"

namespace {

// ------------------------------------------------------------------ table des reglages
enum Kind { T_TOPIC, T_END, T_FLOAT, T_CHECK, T_POPUP };

struct Param {
    Kind kind;
    const char* name;
    double vmin, vmax, smin, smax, dflt;   // curseurs ; case a cocher : dflt ; menu : dflt = choix (1..)
    int precision;
    const char* choices;                   // menus : "a|b|c"
};

// Les noms courts (cle) servent a lire les valeurs ; l'ordre fixe les identifiants : ne pas le changer
// sans changer la version de l'effet (les projets enregistres en dependent).
enum Id {
    P_INPUT = 0,
    P_PROFILE, P_SPACE, P_DEVICE,
    G_SHOT, P_ISO, P_EV, P_EXPOSURE, P_TEMP, P_SEED, G_SHOT_END,
    G_LENS, P_LOCA, P_LENS, P_FNUM, P_FOCAL, P_ZSEC, P_ZPRIM, P_ZVIOLET, P_LAMBDA0, P_LENS_SCALE, P_DEFOCUS, P_SPHERICAL,
    P_DIFFRACTION, P_EQ_VIOLET, P_EQ_GREEN, P_EQ_RED, P_LENS_SENSOR, P_LENS_QUALITY, P_HL_REBUILD, P_HL_THRESHOLD, G_LENS_END,
    G_RES, P_RESOLUTION, P_UPSCALE, P_VIDEO_MODE, P_VIDEO_READOUT, G_RES_END,
    G_TIME, P_READOUT, P_DIRECTION, P_MOTION, P_MOTION_QUALITY, P_FLICK_HZ, P_FLICK_DEPTH, P_FLICK_PHASE, G_TIME_END,
    G_NOISE, P_SHOT_NOISE, P_READ_MODEL, P_READ_GAIN, P_ROW_GAIN, P_BIAS_GAIN, P_PRNU_MULT, P_DARK_MULT, P_HOT_FRAC, P_HOT_GAIN, G_NOISE_END,
    G_SENSOR, P_OLPF_H, P_OLPF_V, P_OLPF_MODEL, P_ADC_BITS, P_FULL_WELL, P_SHADING, G_SENSOR_END,
    G_DEFECTS, P_COL_FPN, P_COL_GAIN, P_DEAD, P_STUCK, P_DEAD_COLS, P_DEAD_ROWS, G_DEFECTS_END,
    G_FAULTS, P_ROW_BIT, P_ROW_BIT_ONE, P_COL_BIT, P_COL_BIT_ONE, P_ROW_ERR, P_COL_ERR, P_INTERF, P_INTERF_PERIOD,
    P_BITSLIP, P_LINE_SHIFT, P_LINE_SHIFT_MAX, P_LINE_PERSIST, G_FAULTS_END,
    G_ADC, P_DNL, P_INL, P_ADC_BIT, P_ADC_BIT_ONE, P_SPARKLE, G_ADC_END,
    G_CCD, P_SMEAR, P_ANTIBLOOM, P_CTI_V, P_CTI_H, P_BLOCKED, P_INTERLACE, P_REG_RDX, P_REG_RDY, P_REG_BDX, P_REG_BDY, G_CCD_END,
    G_CAM, P_CHROMA_BW, P_CHROMA_2H, P_CHROMA_GAIN, P_FIELD_FLICKER, P_LINE_CRAWL, G_CAM_END,
    G_ISP, P_DEMOSAIC, P_WB_R, P_WB_B, P_CLIP, P_SPECTRAL, P_BLACK_OFFSET, G_ISP_END,
    G_DSP, P_DSP_MODE, P_KNEE, P_KNEE_SLOPE, P_WHITE_CLIP, P_DETAIL_H, P_DETAIL_V, P_CORING, P_LIMIT, P_HL_CHROMA, G_DSP_END,
    P_COUNT
};

const Param PARAMS[P_COUNT] = {
    {T_TOPIC, "", 0, 0, 0, 0, 0, 0, nullptr},
    {T_POPUP, "Camera", 0, 0, 0, 0, 1, 0, nullptr},                     // choix remplis au demarrage
    {T_POPUP, "Espace de travail", 0, 0, 0, 0, 1, 0, "ACEScg lineaire|sRGB (non lineaire)|Rec.709 lineaire"},
    {T_POPUP, "Calcul", 0, 0, 0, 0, 1, 0, "Carte graphique NVIDIA (si disponible)|Processeur"},
    {T_TOPIC, "Prise de vue"},
    {T_FLOAT, "ISO", 25, 409600, 50, 25600, 800, 0},
    {T_FLOAT, "Exposition (diaph.)", -10, 10, -4, 4, 0, 2},
    {T_FLOAT, "Temps de pose (s)", 0.00001, 10, 0.0005, 0.1, 0.02, 4},
    {T_FLOAT, "Temperature du capteur (C)", -40, 120, 0, 70, 30, 1},
    {T_FLOAT, "Numero de serie (graine)", 1, 99999, 1, 999, 1, 0},
    {T_END, ""},
    {T_TOPIC, "Objectif (franges colorees)"},                          // noms : 31 caracteres au plus (limite d'AE)
    {T_CHECK, "Aberration chromatique", 0, 0, 0, 0, 0},
    {T_POPUP, "Objectif type", 0, 0, 0, 0, 1, 0,                       // meme ordre que lens.PRESETS
     "50 mm f/1,4 standard|50 mm f/1,2 ancien|Apochromatique moderne|300 mm f/4 ancien (sans ED)|300 mm f/2,8 ED|"
     "Zoom de kit 18 mm f/3,5|Cinema 35 mm T2|Smartphone|Personnalise (tout a 0)"},
    {T_FLOAT, "Ouverture f/ (-1 = type)", -1, 64, -1, 22, -1, 2},
    {T_FLOAT, "Focale mm (-1 = type)", -1, 2000, -1, 600, -1, 1},
    {T_FLOAT, "Spectre secondaire (-1 = type)", -1, 3000, -1, 300, -1, 1},
    {T_FLOAT, "Plus bleu (-) / plus rouge (+)", -2000, 2000, -150, 150, 0, 1},   // s'ajoute a l'objectif type
    {T_FLOAT, "Exces violet (-1 = type)", -1, 4000, -1, 400, -1, 1},
    {T_FLOAT, "Longueur d'onde nette (nm)", 400, 700, 480, 600, 550, 0},
    {T_CHECK, "Aberration suit la focale", 0, 0, 0, 0, 0},
    {T_FLOAT, "Defocus (+ devant, - derriere)", -5000, 5000, -300, 300, 0, 1},
    {T_FLOAT, "Aberration spherique", -1, 1, -1, 1, 0, 2},
    {T_CHECK, "Diffraction", 0, 0, 0, 0, 1},
    {T_FLOAT, "Egaliseur : violet x", 0, 10, 0, 2, 1, 2},
    {T_FLOAT, "Egaliseur : vert x", 0, 10, 0, 2, 1, 2},
    {T_FLOAT, "Egaliseur : rouge x", 0, 10, 0, 2, 1, 2},
    {T_FLOAT, "Largeur capteur mm (-1=profil)", -1, 100, -1, 60, -1, 2},
    {T_POPUP, "Precision", 0, 0, 0, 0, 2, 0, "Exacte|Rapide"},
    {T_FLOAT, "Blancs 8/16 bits : + diaph.", 0, 10, 0, 6, 0, 2},
    {T_FLOAT, "Seuil des blancs 8/16 bits", 0, 1, 0.8, 1, 0.95, 3},
    {T_END, ""},
    {T_TOPIC, "Resolution et lecture video"},
    {T_POPUP, "Resolution de la simulation", 0, 0, 0, 0, 1, 0, "Celle de l'image|Vraie grille du capteur"},
    {T_POPUP, "Agrandissement", 0, 0, 0, 0, 1, 0, "Lanczos|Bilineaire|Plus proche"},
    {T_POPUP, "Mode video (appareils photo)", 0, 0, 0, 0, 1, 0, "Photo|1080p|4K"},
    {T_POPUP, "Lecture video", 0, 0, 0, 0, 1, 0, "Celle de l'appareil|Tout lire|1 ligne sur 3|Regroupement 3x3|Regroupement vertical par 2"},
    {T_END, ""},
    {T_TOPIC, "Temps et mouvement"},
    {T_FLOAT, "Temps de lecture des lignes (ms, 0 = global)", 0, 200, 0, 60, 0, 1},
    {T_POPUP, "Sens de lecture", 0, 0, 0, 0, 1, 0, "Du haut vers le bas|Du bas vers le haut"},
    {T_POPUP, "Mouvement entre images", 0, 0, 0, 0, 1, 0, "Estime sur les images voisines|Ignore"},
    {T_POPUP, "Precision du mouvement", 0, 0, 0, 0, 1, 0, "Fine (comme le moteur de reference)|Rapide (deux fois moins fine)"},
    {T_FLOAT, "Scintillement de l'eclairage (Hz, 0 = aucun)", 0, 1000, 0, 120, 0, 1},
    {T_FLOAT, "Profondeur du scintillement", 0, 1, 0, 1, 0.3, 2},
    {T_FLOAT, "Phase du scintillement (degres)", -360, 360, -180, 180, 0, 1},
    {T_END, ""},
    {T_TOPIC, "Bruit"},
    {T_CHECK, "Bruit de photons", 0, 0, 0, 0, 1},
    {T_POPUP, "Bruit de lecture", 0, 0, 0, 0, 1, 0, "Tukey-lambda (calibre)|Gaussien|Aucun"},
    {T_FLOAT, "Bruit de lecture x", 0, 100, 0, 10, 1, 2},
    {T_FLOAT, "Bruit de ligne x", 0, 200, 0, 30, 1, 2},
    {T_FLOAT, "Biais du noir par voie x", 0, 200, 0, 20, 1, 2},
    {T_FLOAT, "Non-uniformite (%, -1 = profil)", -1, 50, -1, 5, -1, 2},
    {T_FLOAT, "Courant d'obscurite (e-/s a 20 C, -1 = profil)", -1, 1000000, -1, 500, -1, 1},
    {T_FLOAT, "Part de pixels chauds", 0, 0.1, 0, 0.005, 0, 4},
    {T_FLOAT, "Force des pixels chauds", 0, 100000, 0, 5000, 1000, 0},
    {T_END, ""},
    {T_TOPIC, "Capteur"},
    {T_FLOAT, "Filtre passe-bas horizontal (px)", 0, 4, 0, 2, 1, 2},
    {T_FLOAT, "Filtre passe-bas vertical (px)", 0, 4, 0, 2, 1, 2},
    {T_POPUP, "Calcul du filtre passe-bas", 0, 0, 0, 0, 1, 0, "Corrige|Ancien (2.4)"},
    {T_FLOAT, "Profondeur (bits, 0 = profil)", 0, 16, 0, 14, 0, 0},
    {T_CHECK, "Saturation du puits", 0, 0, 0, 0, 1},
    {T_FLOAT, "Ombrage vers les coins (-1 = profil)", -1, 1, -1, 0.6, -1, 2},
    {T_END, ""},
    {T_TOPIC, "Defauts fixes"},
    {T_FLOAT, "Decalage des colonnes (DN)", 0, 1000, 0, 40, 0, 1},
    {T_FLOAT, "Ecart de gain des colonnes", 0, 1, 0, 0.1, 0, 3},
    {T_FLOAT, "Part de pixels morts", 0, 1, 0, 0.01, 0, 4},
    {T_FLOAT, "Part de pixels colles", 0, 1, 0, 0.003, 0, 4},
    {T_FLOAT, "Colonnes mortes", 0, 200, 0, 12, 0, 0},
    {T_FLOAT, "Lignes mortes", 0, 200, 0, 8, 0, 0},
    {T_END, ""},
    {T_TOPIC, "Pannes"},
    {T_FLOAT, "Bit d'adresse de ligne colle (-1 = aucun)", -1, 15, -1, 12, -1, 0},
    {T_CHECK, "... colle a 1 (sinon a 0)", 0, 0, 0, 0, 0},
    {T_FLOAT, "Bit d'adresse de colonne colle (-1 = aucun)", -1, 15, -1, 12, -1, 0},
    {T_CHECK, "... colle a 1 (sinon a 0) ", 0, 0, 0, 0, 0},
    {T_FLOAT, "Lignes lues au mauvais endroit", 0, 1, 0, 0.08, 0, 3},
    {T_FLOAT, "Colonnes lues au mauvais endroit", 0, 1, 0, 0.08, 0, 3},
    {T_FLOAT, "Parasite d'alimentation (DN)", 0, 5000, 0, 200, 0, 1},
    {T_FLOAT, "Periode du parasite (px)", 2, 100000, 40, 4000, 517.3, 1},
    {T_FLOAT, "Glissement de bits", 0, 15, 0, 15, 0, 0},
    {T_FLOAT, "Lignes qui glissent", 0, 1, 0, 0.1, 0, 3},
    {T_FLOAT, "Glissement maximal (px)", 0, 1000, 0, 64, 8, 0},
    {T_CHECK, "Synchro perdue (glissements cumules)", 0, 0, 0, 0, 0},
    {T_END, ""},
    {T_TOPIC, "Convertisseur"},
    {T_FLOAT, "Marches irregulieres (LSB)", 0, 5, 0, 1.2, 0, 2},
    {T_FLOAT, "Courbure (LSB)", 0, 5000, 0, 400, 0, 1},
    {T_FLOAT, "Bit colle (-1 = aucun)", -1, 15, -1, 13, -1, 0},
    {T_CHECK, "... colle a 1 (sinon a 0)  ", 0, 0, 0, 0, 1},
    {T_FLOAT, "Bits inverses au hasard", 0, 1, 0, 0.02, 0, 4},
    {T_END, ""},
    {T_TOPIC, "CCD et 3 capteurs"},
    {T_FLOAT, "Trainee verticale x", 0, 10000, 0, 200, 1, 1},
    {T_FLOAT, "Protection contre l'eblouissement (0 = profil, 1 = aucune)", 0, 10000, 0, 300, 0, 0},
    {T_FLOAT, "Perte au transfert vertical (-1 = profil)", -1, 0.1, -1, 0.002, -1, 5},
    {T_FLOAT, "Perte au transfert horizontal (-1 = profil)", -1, 0.1, -1, 0.002, -1, 5},
    {T_FLOAT, "Colonnes bloquees", 0, 100, 0, 10, 0, 0},
    {T_POPUP, "Lecture entrelacee", 0, 0, 0, 0, 1, 0, "Profil|Non|Par trames"},
    {T_FLOAT, "Rouge decale en X (px)", -32, 32, -4, 4, 0, 2},
    {T_FLOAT, "Rouge decale en Y (px)", -32, 32, -4, 4, 0, 2},
    {T_FLOAT, "Bleu decale en X (px)", -32, 32, -4, 4, 0, 2},
    {T_FLOAT, "Bleu decale en Y (px)", -32, 32, -4, 4, 0, 2},
    {T_END, ""},
    {T_TOPIC, "Camescope"},
    {T_FLOAT, "Bande passante des couleurs (MHz)", 0, 7, 0.1, 4, 1, 2},
    {T_CHECK, "Couleur verticale moyennee (2H)", 0, 0, 0, 0, 0},
    {T_FLOAT, "Niveau de couleur x", 0, 5, 0, 2, 1, 2},
    {T_FLOAT, "Ecart entre trames (-1 = profil)", -1, 1, -1, 0.15, -1, 3},
    {T_FLOAT, "Ecart entre lignes (-1 = profil)", -1, 1, -1, 0.2, -1, 3},
    {T_END, ""},
    {T_TOPIC, "Traitement"},
    {T_POPUP, "Dematricage", 0, 0, 0, 0, 1, 0, "Malvar-He-Cutler|Bilineaire|Plus proche"},
    {T_FLOAT, "Balance des blancs : rouge x", 0.1, 10, 0.25, 4, 1, 3},
    {T_FLOAT, "Balance des blancs : bleu x", 0.1, 10, 0.25, 4, 1, 3},
    {T_CHECK, "Ecretage des hautes lumieres", 0, 0, 0, 0, 1},
    {T_CHECK, "Couleur spectrale (vraies courbes)", 0, 0, 0, 0, 1},
    {T_FLOAT, "Erreur de niveau noir (DN)", -2000, 2000, -150, 150, 0, 1},
    {T_END, ""},
    {T_TOPIC, "Etage video"},
    {T_POPUP, "Etage video (coude, contours)", 0, 0, 0, 0, 1, 0, "Profil|Actif|Coupe"},
    {T_FLOAT, "Point de coude (1 = 100 %)", 0.1, 2, 0.6, 1, 0.85, 3},
    {T_FLOAT, "Pente au-dessus du coude", 0, 1, 0.05, 1, 0.25, 3},
    {T_FLOAT, "Ecretage du blanc", 0.5, 2, 0.9, 1.1, 1.07, 3},
    {T_FLOAT, "Accentuation horizontale", 0, 10, 0, 2.5, 0.6, 2},
    {T_FLOAT, "Accentuation verticale", 0, 10, 0, 2, 0.4, 2},
    {T_FLOAT, "Seuil des details", 0, 0.5, 0, 0.05, 0.01, 3},
    {T_FLOAT, "Amplitude maximale des halos", 0, 2, 0.02, 0.4, 0.12, 3},
    {T_FLOAT, "Couleurs reduites dans les blancs", 0, 1, 0, 1, 0.8, 2},
    {T_END, ""},
};

// Identifiant enregistre dans les projets (uu.id). After Effects y retrouve les valeurs de chaque reglage :
// un reglage garde le sien pour toujours, meme si sa place change. Les reglages de la version 2.1 gardent
// leur ancien numero (leur place en 2.1) ; ceux ajoutes en 2.2 (groupe Temps et mouvement) prennent 200 et plus.
// A chaque nouveau reglage : un numero neuf, jamais reutilise.
int disk_id(int index) {
    // 2.2 : G_TIME 200, P_READOUT 201, P_DIRECTION 202, P_MOTION 203, P_FLICK_HZ 204, P_FLICK_DEPTH 205,
    //       P_FLICK_PHASE 206, G_TIME_END 207. 2.3 : P_MOTION_QUALITY 208. 2.4 : P_DEVICE 209.
    // 2.5 : groupe de l'objectif, 210 (G_LENS) a 230 (G_LENS_END), dans l'ordre de la liste.
    if (index >= G_LENS && index <= G_LENS_END) return 210 + (index - G_LENS);
    const int lens = G_LENS_END - G_LENS + 1;
    if (index == P_OLPF_MODEL) return 231;                   // 2.5 aussi
    if (index == P_DEVICE) return 209;
    int j = index > P_DEVICE ? index - 1 : index;            // place dans la liste 2.3
    if (index > G_LENS_END) j -= lens;
    if (index > P_OLPF_MODEL) j -= 1;
    const int t0 = G_TIME - 1 - lens;                        // G_TIME dans la liste 2.3
    if (j < t0) return j;
    if (j <= t0 + 3) return 200 + (j - t0);
    if (j == t0 + 4) return 208;
    if (j <= t0 + 8) return 204 + (j - (t0 + 5));
    return j - 9;
}

// Valeur donnee aux projets enregistres avant l'arrivee du reglage, quand elle differe du defaut (sinon -1) :
// ils gardent ainsi leur rendu. After Effects : PF_ParamFlag_USE_VALUE_FOR_OLD_PROJECTS.
int old_project_value(int index) { return index == P_OLPF_MODEL ? 2 : -1; }

camsim::FrameSettings Settings(const double* v) {
    camsim::FrameSettings fs;
    camsim::Settings& s = fs.cam;
    const int prof = std::clamp((int)v[P_PROFILE] - 1, 0, camsim::profile_count() - 1);
    s.profile = prof;
    s.iso = v[P_ISO];
    s.ev = v[P_EV];
    s.exposure_time_s = v[P_EXPOSURE];
    s.temperature_c = v[P_TEMP];
    s.seed = (uint32_t)std::max(1.0, v[P_SEED]);
    camsim::LensSettings& L = s.lens;
    const auto preset_if_negative = [](double x) { return x < 0 ? camsim::LENS_FROM_PRESET : x; };
    L.loca = v[P_LOCA] != 0;
    L.preset = (int)v[P_LENS] - 1;
    L.f_number = v[P_FNUM] <= 0 ? camsim::LENS_FROM_PRESET : std::max(v[P_FNUM], 0.5);
    L.focal_mm = v[P_FOCAL] <= 0 ? camsim::LENS_FROM_PRESET : v[P_FOCAL];
    L.zsec_um = preset_if_negative(v[P_ZSEC]);
    L.zprim_um = camsim::lens_preset(L.preset)[3] + v[P_ZPRIM];  // ajoute : pas de valeur speciale, donc animable
    L.zviolet_um = preset_if_negative(v[P_ZVIOLET]);
    L.lambda0_nm = v[P_LAMBDA0];
    L.scale_with_focal = v[P_LENS_SCALE] != 0;
    L.defocus_um = v[P_DEFOCUS];
    L.spherical = v[P_SPHERICAL];
    L.diffraction = v[P_DIFFRACTION] != 0;
    L.eq_violet = v[P_EQ_VIOLET];
    L.eq_green = v[P_EQ_GREEN];
    L.eq_red = v[P_EQ_RED];
    L.sensor_mm = v[P_LENS_SENSOR];
    L.exact = v[P_LENS_QUALITY] == 1;
    L.hl_rebuild_ev = v[P_HL_REBUILD];
    L.hl_threshold = v[P_HL_THRESHOLD];
    fs.resolution = (int)v[P_RESOLUTION] - 1;
    fs.upscale = (int)v[P_UPSCALE] - 1;
    fs.video_mode = (int)v[P_VIDEO_MODE] - 1;
    fs.video_readout = (int)v[P_VIDEO_READOUT] - 2;             // 1 = celle de l'appareil -> -1
    s.shot_noise = v[P_SHOT_NOISE] != 0;
    s.read_model = (camsim::ReadModel)std::clamp((int)v[P_READ_MODEL] - 1, 0, 2);
    s.read_noise_gain = v[P_READ_GAIN];
    s.row_noise_gain = v[P_ROW_GAIN];
    s.color_bias_gain = v[P_BIAS_GAIN];
    s.prnu_sigma = v[P_PRNU_MULT] < 0 ? -1.0 : v[P_PRNU_MULT] / 100.0;
    s.dark_current = v[P_DARK_MULT] < 0 ? -1.0 : v[P_DARK_MULT];
    s.hot_pixel_fraction = v[P_HOT_FRAC];
    s.hot_pixel_gain = v[P_HOT_GAIN];
    s.olpf_h_px = v[P_OLPF_H];
    s.olpf_v_px = v[P_OLPF_V];
    s.olpf_fourier = v[P_OLPF_MODEL] == 2;
    s.adc_bits = (int)v[P_ADC_BITS];
    s.clip_full_well = v[P_FULL_WELL] != 0;
    s.sensor_shading = v[P_SHADING];
    s.column_fpn_dn = v[P_COL_FPN];
    s.column_gain_sigma = v[P_COL_GAIN];
    s.dead_pixel_fraction = v[P_DEAD];
    s.stuck_pixel_fraction = v[P_STUCK];
    s.dead_columns = (int)v[P_DEAD_COLS];
    s.dead_rows = (int)v[P_DEAD_ROWS];
    s.row_address_bit = (int)v[P_ROW_BIT];
    s.row_address_value = v[P_ROW_BIT_ONE] != 0;
    s.col_address_bit = (int)v[P_COL_BIT];
    s.col_address_value = v[P_COL_BIT_ONE] != 0;
    s.row_address_error_rate = v[P_ROW_ERR];
    s.col_address_error_rate = v[P_COL_ERR];
    s.interference_dn = v[P_INTERF];
    s.interference_period_px = v[P_INTERF_PERIOD];
    s.bitslip = (int)v[P_BITSLIP];
    s.line_shift_rate = v[P_LINE_SHIFT];
    s.line_shift_max_px = (int)v[P_LINE_SHIFT_MAX];
    s.line_shift_persist = v[P_LINE_PERSIST] != 0;
    s.adc_dnl_lsb = v[P_DNL];
    s.adc_inl_lsb = v[P_INL];
    s.adc_stuck_bit = (int)v[P_ADC_BIT];
    s.adc_stuck_value = v[P_ADC_BIT_ONE] != 0;
    s.adc_sparkle_rate = v[P_SPARKLE];
    s.ccd_smear_gain = v[P_SMEAR];
    s.ccd_antiblooming = v[P_ANTIBLOOM] > 0 ? v[P_ANTIBLOOM] : -1.0;
    s.ccd_cti_v = v[P_CTI_V];
    s.ccd_cti_h = v[P_CTI_H];
    s.ccd_blocked_columns = (int)v[P_BLOCKED];
    s.interlace = (int)v[P_INTERLACE] - 2;                      // Profil -1, Non 0, Par trames 1
    s.registration_r_dx = v[P_REG_RDX];
    s.registration_r_dy = v[P_REG_RDY];
    s.registration_b_dx = v[P_REG_BDX];
    s.registration_b_dy = v[P_REG_BDY];
    s.cmyg_chroma_bw_mhz = v[P_CHROMA_BW];
    s.cmyg_vertical_2h = v[P_CHROMA_2H] != 0;
    s.cmyg_chroma_gain = v[P_CHROMA_GAIN];
    s.cmyg_field_flicker = v[P_FIELD_FLICKER];
    s.cmyg_line_crawl = v[P_LINE_CRAWL];
    s.demosaic = (camsim::Demosaic)std::clamp((int)v[P_DEMOSAIC] - 1, 0, 2);
    s.wb_red = v[P_WB_R];
    s.wb_blue = v[P_WB_B];
    s.clip_highlights = v[P_CLIP] != 0;
    s.spectral = v[P_SPECTRAL] != 0;
    s.isp_black_offset_dn = v[P_BLACK_OFFSET];
    s.use_gpu = v[P_DEVICE] == 1;
    fs.dsp_mode = (int)v[P_DSP_MODE] - 1;
    fs.dsp.knee_point = v[P_KNEE];
    fs.dsp.knee_slope = v[P_KNEE_SLOPE];
    fs.dsp.white_clip = v[P_WHITE_CLIP];
    fs.dsp.detail_h = v[P_DETAIL_H];
    fs.dsp.detail_v = v[P_DETAIL_V];
    fs.dsp.coring = v[P_CORING];
    fs.dsp.limit = v[P_LIMIT];
    fs.dsp.highlight_chroma = v[P_HL_CHROMA];
    fs.readout_time_s = v[P_READOUT] / 1000.0;
    fs.bottom_to_top = v[P_DIRECTION] == 2;
    fs.fast_motion = v[P_MOTION_QUALITY] == 2;
    fs.flicker_hz = v[P_FLICK_HZ];
    fs.flicker_depth = v[P_FLICK_DEPTH];
    fs.flicker_phase = v[P_FLICK_PHASE] * 3.14159265358979323846 / 180.0;
    return fs;
}

// Un reglage qui n'agit pas avec la camera et les choix actuels est grise (il garde sa valeur).
void Applicable(const double* v, bool* on) {
    const int prof = std::clamp((int)v[P_PROFILE] - 1, 0, camsim::profile_count() - 1);
    const int kind = camsim::profile_kind(prof);
    const bool bayer = kind == 0, three = kind == 1, cmyg = kind == 2, ccd = !bayer;
    const camsim::Profile& P = camsim::get_profile(prof);
    const bool has_video = bayer && (P.video_has[0] || P.video_has[1]);
    const int vmode = (int)v[P_VIDEO_MODE] - 1;
    const bool video = has_video && camsim::profile_video_mode(prof, vmode);
    double dspv[8];
    const bool dsp_profile = camsim::profile_dsp(prof, dspv);
    const int dsp_mode = (int)v[P_DSP_MODE] - 1;
    const bool dsp = dsp_mode == 1 || (dsp_mode == 0 && dsp_profile);
    double prnu, dsnu, dark;
    camsim::profile_defaults(prof, &prnu, &dsnu, &dark);
    const double dark_eff = v[P_DARK_MULT] >= 0 ? v[P_DARK_MULT] : dark;
    for (int i = 0; i < P_COUNT; ++i) on[i] = true;
    for (int i = P_LENS; i <= P_HL_THRESHOLD; ++i) on[i] = v[P_LOCA] != 0;
    on[P_FOCAL] = v[P_LOCA] != 0 && v[P_LENS_SCALE] != 0;
    on[P_HL_THRESHOLD] = v[P_LOCA] != 0 && v[P_HL_REBUILD] > 0;
    on[P_OLPF_MODEL] = v[P_OLPF_H] > 0 || v[P_OLPF_V] > 0;
    on[P_UPSCALE] = v[P_RESOLUTION] == 2 || video;
    on[P_VIDEO_MODE] = has_video;
    on[P_VIDEO_READOUT] = video;
    on[P_EXPOSURE] = on[P_TEMP] = dark_eff > 0;
    on[P_HOT_FRAC] = dark_eff > 0;
    on[P_HOT_GAIN] = dark_eff > 0 && v[P_HOT_FRAC] > 0;
    on[P_ROW_BIT_ONE] = v[P_ROW_BIT] >= 0;
    on[P_COL_BIT_ONE] = v[P_COL_BIT] >= 0;
    on[P_INTERF_PERIOD] = v[P_INTERF] > 0;
    on[P_LINE_SHIFT_MAX] = on[P_LINE_PERSIST] = v[P_LINE_SHIFT] > 0;
    on[P_ADC_BIT_ONE] = v[P_ADC_BIT] >= 0;
    for (int i = P_SMEAR; i <= P_INTERLACE; ++i) on[i] = ccd;
    for (int i = P_REG_RDX; i <= P_REG_BDY; ++i) on[i] = three;
    for (int i = P_CHROMA_BW; i <= P_LINE_CRAWL; ++i) on[i] = cmyg;
    on[P_DEMOSAIC] = bayer;
    on[P_SPECTRAL] = camsim::profile_has_spectral(prof);
    for (int i = P_KNEE; i <= P_HL_CHROMA; ++i) on[i] = dsp;
    on[P_CORING] = on[P_LIMIT] = dsp && (v[P_DETAIL_H] > 0 || v[P_DETAIL_V] > 0);
    // Temps : le sens de lecture compte pour l'obturateur et le scintillement ; le mouvement pour l'obturateur
    // et la seconde trame des cameras entrelacees.
    const bool fields = !video && (cmyg || (three && (v[P_INTERLACE] == 1 ? P.interlace : v[P_INTERLACE] == 3)));
    on[P_DIRECTION] = v[P_READOUT] > 0;
    on[P_MOTION] = v[P_READOUT] > 0 || fields;
    on[P_MOTION_QUALITY] = on[P_MOTION] && v[P_MOTION] == 1;
    on[P_FLICK_DEPTH] = on[P_FLICK_PHASE] = v[P_FLICK_HZ] > 0;
}

}  // namespace
