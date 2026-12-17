// Liste des reglages de l'effet CameraSim (numero enregistre, type, bornes, defaut, nom), puis rendu d'une image
// avec les valeurs par defaut et avec l'objectif, par le meme chemin que l'effet. Sans After Effects ni SDK.
#include <cstdio>
#include <vector>

#include "camera_params.h"

static void dump(const char* label, double* v) {
    const int w = 64, h = 48;
    std::vector<float> in(w * h * 3), out(w * h * 3);
    for (int i = 0; i < w * h; ++i)
        for (int c = 0; c < 3; ++c) in[i * 3 + c] = (i % w > 20 && i % w < 40 && i / w > 14 && i / w < 34) ? 6.0f : 0.02f * (c + 1);
    v[P_DEVICE] = 2;
    camsim::FrameSettings fs = Settings(v);
    camsim::process_frame(in.data(), out.data(), w, h, 3, fs);
    double s[3] = {0, 0, 0};
    for (int i = 0; i < w * h * 3; ++i) s[i % 3] += out[i];
    std::printf("rendu\t%s\t%.9g\t%.9g\t%.9g\n", label, s[0], s[1], s[2]);
}

int main() {
    double v[P_COUNT] = {};
    for (int i = 1; i < P_COUNT; ++i) {
        const Param& p = PARAMS[i];
        v[i] = p.dflt;
        std::printf("%d\t%d\t%g\t%g\t%g\t%s\t%s\n", (int)disk_id(i), (int)p.kind, p.vmin, p.vmax, p.dflt, p.name, p.choices ? p.choices : "");
    }
    bool on[P_COUNT];
    Applicable(v, on);
    std::printf("grises");
    for (int i = 1; i < P_COUNT; ++i) if (!on[i]) std::printf("\t%d", (int)disk_id(i));
    std::printf("\n");
    dump("defaut", v);
#ifndef CHECK_24
    v[P_OLPF_MODEL] = old_project_value(P_OLPF_MODEL);
    dump("ancien", v);                // projet 2.4 : ancien filtre passe-bas
    v[P_OLPF_MODEL] = PARAMS[P_OLPF_MODEL].dflt;
    std::printf("objectifs\t%d\n", camsim::lens_preset_count());
    v[P_DEFOCUS] = 500;
    dump("coupe", v);                 // case decochee : les autres reglages de l'objectif n'agissent pas
    v[P_DEFOCUS] = 0;
    v[P_LOCA] = 1;
    v[P_LENS_SENSOR] = 1;
    dump("objectif", v);
    const camsim::LensSettings L = Settings(v).cam.lens;
    const camsim::Profile& P = camsim::get_profile(0);
    camsim::Settings a, b;
    a.lens = L;
    a.lens.loca = b.lens.loca = true;
    b.lens.sensor_mm = 1;
    const camsim::LensPlan x = camsim::lens_plan(P, a, true, 64, 48, nullptr), y = camsim::lens_plan(P, b, true, 64, 48, nullptr);
    bool same = x.groups.size() == y.groups.size();
    for (size_t i = 0; same && i < x.groups.size(); ++i) same = x.groups[i].rx == y.groups[i].rx;
    std::printf("defauts_objectif\t%d\n", same ? 1 : 0);
    Applicable(v, on);
    std::printf("grises_objectif");
    for (int i = 1; i < P_COUNT; ++i) if (!on[i]) std::printf("\t%d", (int)disk_id(i));
    std::printf("\n");
#endif
    return 0;
}
