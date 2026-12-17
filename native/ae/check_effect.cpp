// Hote minimal : charge un effet .aex et l'appelle comme After Effects (declaration des reglages, zone demandee,
// rendu, reglages grises), sans After Effects. Ne remplace pas l'essai dans After Effects.
//
//   check_effect <effet.aex> params
//   check_effect <effet.aex> render <sortie.raw> <bits 8|16|32> <gauche> <haut> <droite> <bas> [ancien] [numero=valeur ...]
//
// "ancien" : projet enregistre avant l'arrivee des reglages marques USE_VALUE_FOR_OLD_PROJECTS (ils prennent
// "value" au lieu de "dephault").
//
// Les reglages sont donnes par numero enregistre, comme dans un projet. Le calque fait W x H.
#include "AEConfig.h"
#include "entry.h"
#include "AE_Effect.h"
#include "AE_EffectCB.h"
#include "AE_EffectCBSuites.h"
#include "AE_EffectSuites.h"
#include "SPBasic.h"
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#undef min
#undef max

namespace {

const int W = 320, H = 180;
struct Added { PF_ParamDef def; std::string menu; };
std::vector<Added> g_params(1);
int g_bits = 32, g_ui = 0;
std::map<A_long, int> g_checked;                    // identifiant -> decalage en images
std::vector<std::vector<char>> g_pix(4);
PF_EffectWorld g_world[4];                          // avant, courante, apres, sortie

int bytes() { return g_bits == 32 ? 16 : g_bits == 16 ? 8 : 4; }

void make_world(int k, int w, int h, int ox, int oy) {
    g_pix[k].assign((size_t)w * h * bytes() + 64, 0);
    PF_EffectWorld& e = g_world[k];
    std::memset(&e, 0, sizeof(e));
    e.width = w; e.height = h; e.rowbytes = w * bytes(); e.origin_x = ox; e.origin_y = oy;
    e.data = reinterpret_cast<PF_PixelPtr>(g_pix[k].data());
}

void fill(int k, int shift) {
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const int u = x - shift * 3;
            float c[3] = {0.02f + 0.3f * u / W, 0.05f + 0.2f * y / H, 0.1f};
            if (u > 150 && u < 170 && y > 60 && y < 80) c[0] = c[1] = c[2] = 20.0f;
            if ((u / 8) % 5 == 0 && y > 110) c[0] = c[1] = c[2] = 1.5f;
            char* p = g_pix[k].data() + ((size_t)y * W + x) * bytes();
            auto q = [](float v, int m) { return (int)((v > 1 ? 1 : v < 0 ? 0 : v) * m + 0.5f); };
            if (g_bits == 32) *reinterpret_cast<PF_PixelFloat*>(p) = {1.0f, c[0], c[1], c[2]};
            else if (g_bits == 16) *reinterpret_cast<PF_Pixel16*>(p) = {32768, (A_u_short)q(c[0], 32768), (A_u_short)q(c[1], 32768), (A_u_short)q(c[2], 32768)};
            else *reinterpret_cast<PF_Pixel8*>(p) = {255, (A_u_char)q(c[0], 255), (A_u_char)q(c[1], 255), (A_u_char)q(c[2], 255)};
        }
}

PF_Err add_param(PF_ProgPtr, PF_ParamIndex, PF_ParamDefPtr d) {
    Added a{*d, ""};
    if (d->param_type == PF_Param_POPUP) a.menu = d->u.pd.u.namesptr;
    g_params.push_back(a);
    return 0;
}
PF_Err checkout_param(PF_ProgPtr, PF_ParamIndex i, A_long, A_long, A_u_long, PF_ParamDef* p) {
    if (i < 0 || i >= (int)g_params.size()) return PF_Err_BAD_CALLBACK_PARAM;
    *p = g_params[i].def;
    return 0;
}
PF_Err checkin_param(PF_ProgPtr, PF_ParamDef*) { return 0; }

PF_Err checkout_layer(PF_ProgPtr, PF_ParamIndex, A_long id, const PF_RenderRequest*, A_long t, A_long step, A_u_long, PF_CheckoutResult* r) {
    if (g_checked.count(id)) { std::printf("identifiant en double\t%d\n", (int)id); return PF_Err_BAD_CALLBACK_PARAM; }
    g_checked[id] = (int)(t / step) - 5;
    std::memset(r, 0, sizeof(*r));
    r->result_rect = r->max_result_rect = {0, 0, W, H};
    r->ref_width = W; r->ref_height = H;
    return 0;
}
PF_Err checkout_pixels(PF_ProgPtr, A_long id, PF_EffectWorld** w) {
    if (!g_checked.count(id)) return PF_Err_BAD_CALLBACK_PARAM;
    *w = &g_world[1 + g_checked[id]];
    return 0;
}
PF_Err checkin_pixels(PF_ProgPtr, A_long) { return 0; }
PF_Err checkout_output(PF_ProgPtr, PF_EffectWorld** w) { *w = &g_world[3]; return 0; }

PF_Err pixel_format(const PF_EffectWorld*, PF_PixelFormat* f) {
    *f = g_bits == 32 ? PF_PixelFormat_ARGB128 : g_bits == 16 ? PF_PixelFormat_ARGB64 : PF_PixelFormat_ARGB32;
    return 0;
}
PF_Err update_ui(PF_ProgPtr, PF_ParamIndex i, const PF_ParamDef* d) { g_params[i].def.ui_flags = d->ui_flags; ++g_ui; return 0; }

PF_WorldSuite2 g_ws;
PF_ParamUtilsSuite3 g_ps;
SPErr acquire(const char* name, int32 version, const void** s) {
    if (!std::strcmp(name, kPFWorldSuite)) *s = &g_ws;
    else if (!std::strcmp(name, kPFParamUtilsSuite)) *s = &g_ps;
    else { std::printf("suite inconnue\t%s\t%d\n", name, (int)version); return 1; }
    return 0;
}
SPErr release(const char*, int32) { return 0; }

double value(const PF_ParamDef& d) {
    return d.param_type == PF_Param_FLOAT_SLIDER ? d.u.fs_d.value : d.param_type == PF_Param_CHECKBOX ? d.u.bd.value :
           d.param_type == PF_Param_POPUP ? d.u.pd.value : 0;
}

}  // namespace

typedef PF_Err (*Entry)(PF_Cmd, PF_InData*, PF_OutData*, PF_ParamDef**, PF_LayerDef*, void*);

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    HMODULE dll = LoadLibraryA(argv[1]);
    Entry entry = dll ? (Entry)GetProcAddress(dll, "EffectMain") : nullptr;
    if (!entry || !GetProcAddress(dll, "PluginDataEntryFunction2")) { std::printf("chargement impossible\n"); return 1; }
    g_ws.PF_GetPixelFormat = pixel_format;
    g_ps.PF_UpdateParamUI = update_ui;
    SPBasicSuite sp;
    std::memset(&sp, 0, sizeof(sp));
    sp.AcquireSuite = acquire;
    sp.ReleaseSuite = release;
    static PF_InData in;
    static PF_OutData out;
    in.inter.add_param = add_param;
    in.inter.checkout_param = checkout_param;
    in.inter.checkin_param = checkin_param;
    in.pica_basicP = &sp;
    in.width = W; in.height = H;
    in.downsample_x = in.downsample_y = {1, 1};
    in.time_step = 1; in.time_scale = 25; in.current_time = 5;
    if (PF_Err e = entry(PF_Cmd_GLOBAL_SETUP, &in, &out, nullptr, nullptr, nullptr)) return std::printf("erreur global %d\n", (int)e), 1;
    const unsigned version = out.my_version, f1 = out.out_flags, f2 = out.out_flags2;
    if (PF_Err e = entry(PF_Cmd_PARAMS_SETUP, &in, &out, nullptr, nullptr, nullptr)) return std::printf("erreur reglages %d\n", (int)e), 1;
    if (out.num_params != (A_long)g_params.size()) return std::printf("nombre de reglages faux\n"), 1;

    const bool ancien = argc > 9 && !std::strcmp(argv[9], "ancien");
    if (!ancien)
        for (auto& p : g_params)
            if (p.def.param_type == PF_Param_POPUP && (p.def.flags & PF_ParamFlag_USE_VALUE_FOR_OLD_PROJECTS)) p.def.u.pd.value = p.def.u.pd.dephault;

    if (!std::strcmp(argv[2], "params")) {
        std::printf("version\t%u\t%u\t%u\n", version, f1, f2);
        std::vector<PF_ParamDef*> ptr;
        for (auto& p : g_params) ptr.push_back(&p.def);
        if (PF_Err e = entry(PF_Cmd_UPDATE_PARAMS_UI, &in, &out, ptr.data(), nullptr, nullptr)) return std::printf("erreur interface %d\n", (int)e), 1;
        for (size_t i = 1; i < g_params.size(); ++i) {
            const PF_ParamDef& d = g_params[i].def;
            const bool f = d.param_type == PF_Param_FLOAT_SLIDER;
            std::printf("%d\t%d\t%g\t%g\t%g\t%d\t%s\t%s\n", (int)d.uu.id, (int)d.param_type, f ? d.u.fs_d.valid_min : 0,
                        f ? d.u.fs_d.valid_max : 0, value(d), (d.ui_flags & PF_PUI_DISABLED) ? 1 : 0, d.PF_DEF_NAME, g_params[i].menu.c_str());
        }
        return 0;
    }
    if (argc < 9) return 2;
    g_bits = std::atoi(argv[4]);
    const PF_LRect ask = {std::atoi(argv[5]), std::atoi(argv[6]), std::atoi(argv[7]), std::atoi(argv[8])};
    for (int k = ancien ? 10 : 9; k < argc; ++k) {
        const int id = std::atoi(argv[k]);
        const char* eq = std::strchr(argv[k], '=');
        bool found = false;
        for (auto& p : g_params)
            if (eq && &p != &g_params[0] && p.def.uu.id == id) {
                found = true;
                const double v = std::atof(eq + 1);
                if (p.def.param_type == PF_Param_FLOAT_SLIDER) p.def.u.fs_d.value = v;
                else if (p.def.param_type == PF_Param_CHECKBOX) p.def.u.bd.value = (A_long)v;
                else if (p.def.param_type == PF_Param_POPUP) p.def.u.pd.value = (A_long)v;
            }
        if (!found) return std::printf("reglage inconnu\t%s\n", argv[k]), 1;
    }
    for (int k = 0; k < 3; ++k) { make_world(k, W, H, 0, 0); fill(k, k - 1); }

    PF_PreRenderInput pi;
    PF_PreRenderOutput po;
    std::memset(&pi, 0, sizeof(pi));
    std::memset(&po, 0, sizeof(po));
    pi.output_request.rect = ask;
    pi.bitdepth = (short)g_bits;
    PF_PreRenderCallbacks pcb{checkout_layer, nullptr};
    PF_PreRenderExtra pe{&pi, &po, &pcb};
    if (PF_Err e = entry(PF_Cmd_SMART_PRE_RENDER, &in, &out, nullptr, nullptr, &pe)) return std::printf("erreur preparation %d\n", (int)e), 1;
    const PF_LRect r = po.result_rect;
    // Regle d'After Effects (erreur 25::237) : le resultat ne depasse jamais la zone demandee.
    if (r.left < ask.left || r.top < ask.top || r.right > ask.right || r.bottom > ask.bottom) return std::printf("zone trop grande\n"), 1;
    make_world(3, r.right - r.left, r.bottom - r.top, r.left, r.top);

    PF_SmartRenderInput si;
    std::memset(&si, 0, sizeof(si));
    si.output_request = pi.output_request;
    si.bitdepth = (short)g_bits;
    PF_SmartRenderCallbacks scb;
    std::memset(&scb, 0, sizeof(scb));
    scb.checkout_layer_pixels = checkout_pixels;
    scb.checkin_layer_pixels = checkin_pixels;
    scb.checkout_output = checkout_output;
    PF_SmartRenderExtra se;
    std::memset(&se, 0, sizeof(se));
    se.input = &si;
    se.cb = &scb;
    if (PF_Err e = entry(PF_Cmd_SMART_RENDER, &in, &out, nullptr, nullptr, &se)) return std::printf("erreur rendu %d\n", (int)e), 1;
    FILE* f = nullptr;
    if (fopen_s(&f, argv[3], "wb") || !f) return 1;
    std::fwrite(g_pix[3].data(), 1, (size_t)g_world[3].rowbytes * g_world[3].height, f);
    std::fclose(f);
    std::printf("zone\t%d\t%d\t%d\t%d\n", (int)r.left, (int)r.top, (int)r.right, (int)r.bottom);
    return 0;
}
