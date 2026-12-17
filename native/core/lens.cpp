#include "lens.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <string_view>
#include <utility>

#include "profiles_data.h"

namespace camsim {

namespace {

const double LAMBDA_V = 440.0, LAMBDA_MIN = 380.0;     // debut de la remontee violette ; debut des donnees (nm)
const double R_MIN_PX = 0.05;
const int SUPER = 8;                                   // 8 x 8 points par pixel du noyau
const int G = LENS_G, B = LENS_BANDS, L = LENS_WL;
const size_t TABLE = (size_t)3 * G * G * 3;

// Donnees d'une camera : fractions par bande (spectral.band_table) et longueur d'onde moyenne des bandes.
struct Bands {
    std::once_flag once;
    std::vector<double> frac;                          // B x 3 x G x G x 3
    double centre[LENS_BANDS];
};

void build(Bands& o, const double* resp) {
    for (int b = 0; b < B; ++b) {
        double total = 0, sum = 0;
        for (int l = 0; l < L; ++l) {
            double r = 0;
            for (int c = 0; c < 3; ++c) r += std::max(resp[l * 3 + c], 0.0);
            r *= LENS_BAND_WEIGHTS[b * L + l];
            total += r;
            sum += r * LENS_WAVELENGTHS[l];
        }
        o.centre[b] = total > 0 ? sum / total : 0.5 * (LENS_BAND_EDGES[b] + LENS_BAND_EDGES[b + 1]);
    }
    o.frac.assign(B * TABLE, 0.0);
#pragma omp parallel for
    for (int n = 0; n < 3 * G * G; ++n) {
        const double* cf = LENS_COEF + (size_t)n * 3;
        double spec[LENS_WL], r[LENS_BANDS][3] = {}, total[3] = {};
        for (int l = 0; l < L; ++l) {                  // spectre de Jakob et Hanika (2019)
            const double x = (LENS_WAVELENGTHS[l] - 380.0) / 400.0;
            const double z = cf[0] * x * x + cf[1] * x + cf[2];
            spec[l] = 0.5 + z / (2.0 * std::sqrt(1.0 + z * z));
        }
        for (int b = 0; b < B; ++b)
            for (int c = 0; c < 3; ++c) {
                double a = 0;
                for (int l = 0; l < L; ++l) a += spec[l] * LENS_BAND_WEIGHTS[b * L + l] * resp[l * 3 + c];
                r[b][c] = std::max(a, 0.0);
                total[c] += r[b][c];
            }
        for (int b = 0; b < B; ++b)
            for (int c = 0; c < 3; ++c) o.frac[b * TABLE + (size_t)n * 3 + c] = total[c] > 0 ? r[b][c] / total[c] : 1.0 / B;
    }
}

// Calculees une seule fois par camera (rendu multi-images : premier fil arrive), puis lues seulement.
const Bands& bands_of(const Profile& P, bool spectral) {
    static Bands cache[PROFILE_COUNT][2];
    int i = 0;
    while (i < PROFILE_COUNT - 1 && PROFILES[i] != &P) {
        if (std::string_view(PROFILES[i]->key) == P.key) break;
        ++i;
    }
    Bands& o = cache[i][spectral ? 1 : 0];
    std::call_once(o.once, [&] { build(o, spectral ? P.resp_spectral : P.resp_matrix); });
    return o;
}

void disk_kernel(LensGroup& g, double spherical) {
    const int nx = std::max(0, (int)std::ceil(g.rx + 0.5) - 1), ny = std::max(0, (int)std::ceil(g.ry + 0.5) - 1);
    if ((nx == 0 && ny == 0) || std::max(g.rx, g.ry) < R_MIN_PX) return;
    g.nx = nx;
    g.ny = ny;
    g.kernel.assign((size_t)(2 * ny + 1) * (2 * nx + 1), 0.0);
    double sum = 0;
    for (int j = -ny; j <= ny; ++j)
        for (int i = -nx; i <= nx; ++i) {
            double a = 0;
            for (int v = 0; v < SUPER; ++v)
                for (int u = 0; u < SUPER; ++u) {
                    const double x = (i + ((u + 0.5) / SUPER - 0.5)) / g.rx, y = (j + ((v + 0.5) / SUPER - 0.5)) / g.ry;
                    const double rho2 = x * x + y * y;
                    if (rho2 <= 1.0) a += std::max(0.0, 1.0 + spherical * g.side * (2.0 * rho2 - 1.0));
                }
            g.kernel[(size_t)(j + ny) * (2 * nx + 1) + i + nx] = a;
            sum += a;
        }
    for (double& k : g.kernel) k /= sum;
}

// Bords en miroir sans repeter le bord (cv2.BORDER_REFLECT_101), pour un debordement quelconque.
int mirror(int i, int n) {
    if (n == 1) return 0;
    const int p = 2 * (n - 1);
    i = ((i % p) + p) % p;
    return i < n ? i : p - i;
}

}  // namespace

const double* lens_preset(int i) { return LENS_PRESETS[std::clamp(i, 0, LENS_PRESET_COUNT - 1)]; }
int lens_preset_count() { return LENS_PRESET_COUNT; }

void lens_pixel_um(const Profile& P, const Settings& s, int w, int h, const int* window, double* px, double* py) {
    double mw = P.sensor_mm[0], mh = P.sensor_mm[1];
    if (s.lens.sensor_mm > 0) {
        mh = s.lens.sensor_mm * mh / mw;
        mw = s.lens.sensor_mm;
    }
    if (window) {
        mw = mw * window[0] / P.sensor_w;
        mh = mh * window[1] / P.sensor_h;
    } else if (s.on_sensor_grid) {
        *px = mw * 1000.0 / P.sensor_w;
        *py = mh * 1000.0 / P.sensor_h;
        return;
    }
    const double aspect = (double)w / h, width = aspect >= mw / mh ? mw : mh * w / h;
    *px = *py = width * 1000.0 / w;
}

LensPlan lens_plan(const Profile& P, const Settings& s, bool spectral, int w, int h, const int* window) {
    const LensSettings& o = s.lens;
    const double* pre = lens_preset(o.preset);
    const auto pick = [](double v, double d) { return v == LENS_FROM_PRESET ? d : v; };
    const double N = std::max(pick(o.f_number, pre[0]), 1e-3), focal = pick(o.focal_mm, pre[1]);
    const double scale = o.scale_with_focal ? focal / pre[1] : 1.0;
    const double zs = scale * pick(o.zsec_um, pre[2]), zp = scale * pick(o.zprim_um, pre[3]), zv = scale * pick(o.zviolet_um, pre[4]);
    const Bands& bd = bands_of(P, spectral);
    double px, py;
    lens_pixel_um(P, s, w, h, window, &px, &py);

    LensPlan plan;
    double eq[LENS_BANDS], r[LENS_BANDS];
    std::map<std::pair<int, double>, std::vector<int>> found;      // ordre des cles : rayon, puis cote
    const double step = o.exact ? 1e-6 : 0.25;
    bool equalized = false;
    for (int b = 0; b < B; ++b) {
        const double lam = bd.centre[b], u = (lam - o.lambda0_nm) / 100.0;
        const double v = std::max(0.0, (LAMBDA_V - lam) / (LAMBDA_V - LAMBDA_MIN));
        const double d = o.defocus_um + zs * u * u + zp * u + zv * v * v * v;
        double um = std::abs(d) / (2.0 * N);
        if (o.diffraction) {
            const double airy = 1.22 * lam / 1000.0 * N;
            um = std::sqrt(um * um + 0.25 * airy * airy);
        }
        r[b] = um / px;
        found[{(int)std::floor(r[b] / step + 0.5), o.spherical != 0 && d < 0 ? -1.0 : 1.0}].push_back(b);
        const double mid = 0.5 * (LENS_BAND_EDGES[b] + LENS_BAND_EDGES[b + 1]);
        eq[b] = mid < 450 ? o.eq_violet : (mid >= 490 && mid <= 570 ? o.eq_green : (mid > 600 ? o.eq_red : 1.0));
        equalized |= eq[b] != 1.0;
    }
    for (const auto& f : found) {
        LensGroup g;
        g.bands = f.second;
        g.side = f.first.second;
        for (int b : g.bands) g.rx += r[b];
        g.rx /= (double)g.bands.size();
        g.ry = g.rx * px / py;
        g.table.assign(TABLE, 0.0);
        for (int b : g.bands)
            for (size_t i = 0; i < TABLE; ++i) g.table[i] += eq[b] * bd.frac[b * TABLE + i];
        disk_kernel(g, o.spherical);
        plan.groups.push_back(std::move(g));
    }
    if (equalized)
        for (int c = 0; c < 3; ++c) {
            double a = 0;                              // blanc : derniere case de la premiere table
            for (int b = 0; b < B; ++b) a += eq[b] * bd.frac[b * TABLE + ((size_t)G * G - 1) * 3 + c];
            plan.white_gain[c] = a > 1e-9 ? 1.0 / a : 1.0;
        }
    return plan;
}

void lens_rebuild(std::vector<float>& rgb, double ev, double threshold) {
    if (ev <= 0) return;
    const double span = std::max(1.0 - threshold, 1e-6);
#pragma omp parallel for
    for (int64_t i = 0; i < (int64_t)rgb.size() / 3; ++i) {
        float* p = &rgb[(size_t)i * 3];
        const double t = std::clamp((std::max({p[0], p[1], p[2]}) - threshold) / span, 0.0, 1.0);
        if (t <= 0) continue;
        const double g = std::exp2(ev * t * t * (3.0 - 2.0 * t));
        for (int c = 0; c < 3; ++c) p[c] = (float)(p[c] * g);
    }
}

void lens_apply(const LensPlan& plan, const float* scene, std::vector<float>& cam, int w, int h) {
    const size_t N = (size_t)w * h;
    std::vector<float> out(N * 3, 0.0f), pad;
    for (const LensGroup& g : plan.groups) {
        const int nx = g.nx, ny = g.ny, W = w + 2 * nx;
        const bool blur = !g.kernel.empty();
        // Part de la lumiere de ce groupe (meme interpolation que la couleur spectrale), bords en miroir en largeur.
        pad.resize((size_t)W * h * 3);
#pragma omp parallel for
        for (int y = 0; y < h; ++y) {
            float* row = &pad[(size_t)y * W * 3];
            for (int x = 0; x < w; ++x) {
                const size_t i = ((size_t)y * w + x) * 3;
                const double v[3] = {std::max(0.0f, scene[i]), std::max(0.0f, scene[i + 1]), std::max(0.0f, scene[i + 2])};
                int k = 0;
                if (v[1] > v[k]) k = 1;
                if (v[2] > v[k]) k = 2;
                const double m = v[k] > 0 ? v[k] : 1.0;
                const double u = v[k == 0 ? 1 : 0] / m * (G - 1), q = v[k == 2 ? 1 : 2] / m * (G - 1);
                const int iu = std::clamp((int)u, 0, G - 2), iq = std::clamp((int)q, 0, G - 2);
                const double fu = u - iu, fq = q - iq;
                const double w00 = (1 - fu) * (1 - fq), w10 = fu * (1 - fq), w01 = (1 - fu) * fq, w11 = fu * fq;
                const double* T = &g.table[((size_t)(k * G + iu) * G + iq) * 3];
                for (int c = 0; c < 3; ++c)
                    row[(x + nx) * 3 + c] = (float)((T[c] * w00 + T[G * 3 + c] * w10 + T[3 + c] * w01 + T[G * 3 + 3 + c] * w11) * cam[i + c]);
            }
            for (int x = 1; x <= nx; ++x)
                for (int c = 0; c < 3; ++c) {
                    row[(nx - x) * 3 + c] = row[(nx + mirror(-x, w)) * 3 + c];
                    row[(nx + w - 1 + x) * 3 + c] = row[(nx + mirror(w - 1 + x, w)) * 3 + c];
                }
        }
        if (!blur) {
#pragma omp parallel for
            for (int64_t i = 0; i < (int64_t)N * 3; ++i) out[i] += pad[i];
            continue;
        }
        // Convolution directe. Sur une ligne du noyau, la partie interieure du disque a partout le meme poids :
        // si elle est longue, elle passe par une somme cumulee de la ligne d'image ; le reste, pixel par pixel.
        const int KW = 2 * nx + 1;
        struct Run { int a, b; };
        std::vector<Run> runs(2 * ny + 1, Run{0, 0});          // [a, b) de poids egal
        for (int j = 0; j < 2 * ny + 1; ++j) {
            const double* k = &g.kernel[(size_t)j * KW];
            int best = 0;
            for (int a = 0; a < KW;) {
                int b = a + 1;
                while (b < KW && k[b] == k[a]) ++b;
                if (b - a > best && k[a] > 0) { best = b - a; runs[j] = {a, b}; }
                a = b;
            }
            if (best < 12) runs[j] = {0, 0};
        }
#pragma omp parallel
        {
            std::vector<double> acc((size_t)w * 3), cum((size_t)(W + 1) * 3);
#pragma omp for schedule(static)
            for (int y = 0; y < h; ++y) {
                std::fill(acc.begin(), acc.end(), 0.0);
                for (int j = 0; j < 2 * ny + 1; ++j) {
                    const float* src = &pad[(size_t)mirror(y + j - ny, h) * W * 3];
                    const double* k = &g.kernel[(size_t)j * KW];
                    const Run run = runs[j];
                    if (run.b > run.a) {
                        for (int c = 0; c < 3; ++c) cum[c] = 0;
                        for (int i = 0; i < W * 3; ++i) cum[i + 3] = cum[i] + src[i];
                        const double wt = k[run.a];
                        const double *hi = &cum[(size_t)run.b * 3], *lo = &cum[(size_t)run.a * 3];
                        for (int i = 0; i < w * 3; ++i) acc[i] += wt * (hi[i] - lo[i]);
                    }
                    for (int t = 0; t < KW; ++t) {
                        if (k[t] == 0 || (t >= run.a && t < run.b)) continue;
                        const double wt = k[t];
                        const float* p = src + (size_t)t * 3;
                        for (int i = 0; i < w * 3; ++i) acc[i] += wt * p[i];
                    }
                }
                float* o = &out[(size_t)y * w * 3];
                for (int i = 0; i < w * 3; ++i) o[i] += (float)acc[i];
            }
        }
    }
#pragma omp parallel for
    for (int64_t i = 0; i < (int64_t)N; ++i)
        for (int c = 0; c < 3; ++c) cam[i * 3 + c] = (float)(std::max(out[i * 3 + c], 0.0f) * plan.white_gain[c]);
}

}  // namespace camsim
