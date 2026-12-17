// CameraSim, effet After Effects (SmartFX, 8 / 16 / 32 bits, rendu multi-images).
// Module mince : il relie les curseurs d'After Effects a la chaine du coeur natif (native/core/frame.h).
// Tout ce qui se calcule image par image y est : cameras CMOS, 3 CCD et camescope, defauts et pannes,
// vraie grille du capteur, mode video des appareils photo, etage video. Le signal analogique est un effet a part (CameraSimAnalog.cpp).
#define PF_DEEP_COLOR_AWARE 1
#define NOMINMAX
#include <windows.h>
#include "AEConfig.h"
#include "entry.h"
#include "AE_Effect.h"
#include "AE_EffectCB.h"
#include "AE_EffectCBSuites.h"
#include "AE_EffectSuites.h"
#include "AE_Macros.h"
#include "Param_Utils.h"
#include "String_Utils.h"
#include "SPBasic.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>
#include <string>
#include <vector>

#include "frame.h"
#include "profile.h"
#include "../gpu/gpu.h"
#include "ae_io.h"
#include "camera_params.h"
#include "log.h"

namespace {

enum Space { SPACE_ACESCG = 1, SPACE_SRGB = 2, SPACE_LIN709 = 3 };

// Rec.709 lineaire <-> ACEScg (memes matrices que engine/camsim/sources.py, Bradford D65 -> D60).
const double REC709_TO_AP1[9] = {0.6130974024, 0.3395231462, 0.0473794514, 0.0701937225, 0.9163538791,
                                 0.0134523985, 0.0206155929, 0.1095697729, 0.8698146342};
const double AP1_TO_REC709[9] = {1.7050509927, -0.6217921207, -0.0832588720, -0.1302564175, 1.1408047366,
                                 -0.0105483191, -0.0240033568, -0.1289689761, 1.1529723329};

inline double srgb_decode(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }
inline double srgb_encode(double x) { x = std::max(x, 0.0); return x <= 0.0031308 ? 12.92 * x : 1.055 * std::pow(x, 1 / 2.4) - 0.055; }

inline void mat3(const double* m, const double* a, double* b) {
    for (int k = 0; k < 3; ++k) b[k] = m[k * 3] * a[0] + m[k * 3 + 1] * a[1] + m[k * 3 + 2] * a[2];
}

PF_Err About(PF_InData* in_data, PF_OutData* out_data, PF_ParamDef* params[], PF_LayerDef* output) {
    const std::string gpu_info = camsim::gpu::describe();
    PF_SPRINTF(out_data->return_msg, "CameraSim 2.5\rCarte graphique : %s\rSimulation physique d'une camera : capteur, electronique, traitement, "
                                     "etage video. Signal analogique : effet CameraSim Analogique, a placer apres.", gpu_info.c_str());
    return PF_Err_NONE;
}

PF_Err GlobalSetup(PF_InData* in_data, PF_OutData* out_data, PF_ParamDef* params[], PF_LayerDef* output) {
    out_data->my_version = PF_VERSION(2, 5, 0, PF_Stage_DEVELOP, 1);
    // Journal des temps : %TEMP%\\CameraSim_temps.txt
    char tmp[MAX_PATH] = {0};
    if (GetTempPathA(MAX_PATH, tmp)) camsim::set_log_file((std::string(tmp) + "CameraSim_temps.txt").c_str());
    out_data->out_flags = PF_OutFlag_DEEP_COLOR_AWARE | PF_OutFlag_NON_PARAM_VARY | PF_OutFlag_SEND_UPDATE_PARAMS_UI;
    out_data->out_flags2 = PF_OutFlag2_SUPPORTS_SMART_RENDER | PF_OutFlag2_FLOAT_COLOR_AWARE |
                           PF_OutFlag2_SUPPORTS_THREADED_RENDERING;
    return PF_Err_NONE;
}

int count_choices(const char* s) {
    int n = 1;
    for (; *s; ++s) n += (*s == '|');
    return n;
}

PF_Err ParamsSetup(PF_InData* in_data, PF_OutData* out_data, PF_ParamDef* params[], PF_LayerDef* output) {
    PF_Err err = PF_Err_NONE;
    PF_ParamDef def;
    std::string names;
    for (int i = 0; i < camsim::profile_count(); ++i) {
        if (i) names += "|";
        names += camsim::profile_name(i);
    }
    for (int id = 1; id < P_COUNT && !err; ++id) {
        const Param& p = PARAMS[id];
        AEFX_CLR_STRUCT(def);
        switch (p.kind) {
            case T_TOPIC:
                PF_ADD_TOPIC(p.name, disk_id(id));
                break;
            case T_END:
                PF_END_TOPIC(disk_id(id));
                break;
            case T_FLOAT:
                PF_ADD_FLOAT_SLIDERX(p.name, p.vmin, p.vmax, p.smin, p.smax, p.dflt, p.precision, PF_ValueDisplayFlag_NONE, PF_ParamFlag_SUPERVISE, disk_id(id));
                break;
            case T_CHECK:
                PF_ADD_CHECKBOXX(p.name, p.dflt != 0 ? 1 : 0, PF_ParamFlag_SUPERVISE, disk_id(id));
                break;
            case T_POPUP: {
                const char* ch = (id == P_PROFILE) ? names.c_str() : p.choices;
                const int old = old_project_value(id);
                if (old < 0) {
                    PF_ADD_POPUPX(p.name, count_choices(ch), (int)p.dflt, ch, PF_ParamFlag_SUPERVISE, disk_id(id));
                } else {                          // "value" : anciens projets ; "dephault" : effet neuf
                    def.param_type = PF_Param_POPUP;
                    def.flags = PF_ParamFlag_SUPERVISE | PF_ParamFlag_USE_VALUE_FOR_OLD_PROJECTS;
                    PF_STRNNCPY(def.PF_DEF_NAME, p.name, sizeof(def.PF_DEF_NAME));
                    def.uu.id = disk_id(id);
                    def.u.pd.num_choices = (A_short)count_choices(ch);
                    def.u.pd.value = old;
                    def.u.pd.dephault = (A_short)p.dflt;
                    def.u.pd.u.namesptr = ch;
                    ERR(PF_ADD_PARAM(in_data, -1, &def));
                }
                break;
            }
        }
    }
    out_data->num_params = P_COUNT;
    return err;
}

const A_long ID_PREV = 1001, ID_NEXT = 1002;   // identifiants des images voisines (uniques)

PF_Err ReadParams(PF_InData* in_data, double* v);

bool NeedsNeighbors(const double* v) {
    return v[P_MOTION] == 1 && camsim::frame_needs_neighbors(Settings(v));
}

PF_Err PreRender(PF_InData* in_data, PF_OutData* out_data, PF_PreRenderExtra* extra) {
    PF_Err err = PF_Err_NONE;
    PF_RenderRequest req = extra->input->output_request;
    PF_CheckoutResult in_result;
    // Les motifs figes dependent de la position dans le calque, et plusieurs etages (grille du capteur,
    // signal analogique) travaillent sur l'image entiere : on demande toujours le calque entier, une seule
    // fois par identifiant (AE refuse les doublons).
    const auto scaled = [](A_long v, const PF_RationalScale& s) {
        return (A_long)std::ceil((double)v * s.num / (s.den ? s.den : 1));
    };
    req.rect.left = 0;
    req.rect.top = 0;
    req.rect.right = scaled(in_data->width, in_data->downsample_x);
    req.rect.bottom = scaled(in_data->height, in_data->downsample_y);
    ERR(extra->cb->checkout_layer(in_data->effect_ref, P_INPUT, P_INPUT, &req, in_data->current_time,
                                  in_data->time_step, in_data->time_scale, &in_result));
    if (!err) {
        // Le resultat ne doit pas depasser la zone demandee par After Effects (zoom, region d'interet) :
        // l'image complete est calculee, seule la zone demandee est rendue.
        const PF_LRect asked = extra->input->output_request.rect, got = in_result.result_rect;
        PF_LRect r;
        r.left = std::max(asked.left, got.left);
        r.top = std::max(asked.top, got.top);
        r.right = std::min(asked.right, got.right);
        r.bottom = std::min(asked.bottom, got.bottom);
        if (r.right < r.left) r.right = r.left;
        if (r.bottom < r.top) r.bottom = r.top;
        extra->output->result_rect = r;
        extra->output->max_result_rect = in_result.max_result_rect;
        extra->output->solid = FALSE;
    }
    // Obturateur deroulant et seconde trame : l'image precedente et la suivante, pour estimer le mouvement.
    double V[P_COUNT];
    std::memset(V, 0, sizeof(V));
    ERR(ReadParams(in_data, V));
    if (!err && NeedsNeighbors(V) && in_data->time_step != 0) {
        PF_CheckoutResult r;
        ERR(extra->cb->checkout_layer(in_data->effect_ref, P_INPUT, ID_PREV, &req, in_data->current_time - in_data->time_step,
                                      in_data->time_step, in_data->time_scale, &r));
        ERR(extra->cb->checkout_layer(in_data->effect_ref, P_INPUT, ID_NEXT, &req, in_data->current_time + in_data->time_step,
                                      in_data->time_step, in_data->time_scale, &r));
    }
    return err;
}

PF_Err ReadParams(PF_InData* in_data, double* v) {
    PF_Err err = PF_Err_NONE, err2 = PF_Err_NONE;
    for (int i = 1; i < P_COUNT && !err; ++i) {
        if (PARAMS[i].kind == T_TOPIC || PARAMS[i].kind == T_END) continue;   // pas des reglages
        PF_ParamDef p;
        AEFX_CLR_STRUCT(p);
        ERR(PF_CHECKOUT_PARAM(in_data, i, in_data->current_time, in_data->time_step, in_data->time_scale, &p));
        if (!err) {
            switch (p.param_type) {
                case PF_Param_FLOAT_SLIDER: v[i] = p.u.fs_d.value; break;
                case PF_Param_CHECKBOX: v[i] = p.u.bd.value ? 1.0 : 0.0; break;
                case PF_Param_POPUP: v[i] = p.u.pd.value; break;
                default: v[i] = 0.0; break;
            }
        }
        ERR2(PF_CHECKIN_PARAM(in_data, &p));
    }
    return err;
}

// ------------------------------------------------------------------ reglages grises
// Un reglage qui n'agit pas avec la camera et les choix actuels est grise (il garde sa valeur).
double ui_value(const PF_ParamDef* p) {
    switch (p->param_type) {
        case PF_Param_FLOAT_SLIDER: return p->u.fs_d.value;
        case PF_Param_CHECKBOX: return p->u.bd.value ? 1.0 : 0.0;
        case PF_Param_POPUP: return p->u.pd.value;
        default: return 0.0;
    }
}

PF_Err UpdateParamsUI(PF_InData* in_data, PF_ParamDef* params[]) {
    PF_Err err = PF_Err_NONE;
    double v[P_COUNT];
    bool on[P_COUNT];
    for (int i = 0; i < P_COUNT; ++i) v[i] = params[i] ? ui_value(params[i]) : 0.0;
    Applicable(v, on);
    const PF_ParamUtilsSuite3* ps = nullptr;
    ERR(in_data->pica_basicP->AcquireSuite(kPFParamUtilsSuite, kPFParamUtilsSuiteVersion3, (const void**)&ps));
    for (int i = 1; i < P_COUNT && !err && ps; ++i) {
        if (PARAMS[i].kind == T_TOPIC || PARAMS[i].kind == T_END || !params[i]) continue;
        const bool disabled = (params[i]->ui_flags & PF_PUI_DISABLED) != 0;
        if (disabled == !on[i]) continue;
        PF_ParamDef copy = *params[i];
        if (on[i]) copy.ui_flags &= ~PF_PUI_DISABLED;
        else copy.ui_flags |= PF_PUI_DISABLED;
        ERR(ps->PF_UpdateParamUI(in_data->effect_ref, i, &copy));
    }
    if (ps) in_data->pica_basicP->ReleaseSuite(kPFParamUtilsSuite, kPFParamUtilsSuiteVersion3);
    return err;
}

template <typename Pix, int MAXV>
void to_float(const PF_EffectWorld* w, int x, int y, double* rgb, float* a) {
    const Pix* p = reinterpret_cast<const Pix*>(reinterpret_cast<const char*>(w->data) + (size_t)y * w->rowbytes) + x;
    rgb[0] = p->red / (double)MAXV;
    rgb[1] = p->green / (double)MAXV;
    rgb[2] = p->blue / (double)MAXV;
    *a = p->alpha / (float)MAXV;
}

PF_Err SmartRender(PF_InData* in_data, PF_OutData* out_data, PF_SmartRenderExtra* extra) {
    PF_Err err = PF_Err_NONE, err2 = PF_Err_NONE;
    PF_EffectWorld *input = nullptr, *output = nullptr;
    camsim::Timer tm;
    if (tm.on) camsim::log("CameraSim : image %lld", in_data->time_step ? (long long)(in_data->current_time / in_data->time_step) : 0LL);
    ERR(extra->cb->checkout_layer_pixels(in_data->effect_ref, P_INPUT, &input));
    tm.lap("calque d'entree (After Effects)");
    ERR(extra->cb->checkout_output(in_data->effect_ref, &output));
    double V[P_COUNT];
    std::memset(V, 0, sizeof(V));
    ERR(ReadParams(in_data, V));
    if (err || !input || !output) return err;

    const PF_WorldSuite2* ws = nullptr;
    ERR(in_data->pica_basicP->AcquireSuite(kPFWorldSuite, kPFWorldSuiteVersion2, (const void**)&ws));
    PF_PixelFormat fmt = PF_PixelFormat_INVALID;
    if (!err) ERR(ws->PF_GetPixelFormat(input, &fmt));
    if (ws) in_data->pica_basicP->ReleaseSuite(kPFWorldSuite, kPFWorldSuiteVersion2);
    if (err) return err;

    // Image complete (calque entier demande dans PreRender) ; la sortie n'en est qu'une partie.
    const int w = input->width, h = input->height;
    const int space = (int)V[P_SPACE];
    camsim::FrameSettings fs = Settings(V);
    const long long frame = in_data->time_step ? (long long)in_data->current_time / in_data->time_step : 0;
    fs.fps = (in_data->time_step > 0 && in_data->time_scale > 0) ? (double)in_data->time_scale / in_data->time_step : 25.0;
    const bool neighbors = NeedsNeighbors(V) && in_data->time_step != 0;
    PF_EffectWorld *wprev = nullptr, *wnext = nullptr;
    if (neighbors) {
        ERR(extra->cb->checkout_layer_pixels(in_data->effect_ref, ID_PREV, &wprev));
        ERR(extra->cb->checkout_layer_pixels(in_data->effect_ref, ID_NEXT, &wnext));
        tm.lap("images voisines (After Effects)");
    }

    try {
        camsim::ThreadShare share;              // part des coeurs de cette image (rendu multi-images)
        std::vector<float> rgb, out((size_t)w * h * 3), alpha, prev, next;
        aeio::load(input, fmt, w, h, space, rgb, &alpha);
        tm.lap("conversion d'entree");
        // Une image voisine entierement transparente (avant ou apres le calque) est ignoree.
        const bool has_prev = !err && neighbors && aeio::load(wprev, fmt, w, h, space, prev, nullptr);
        const bool has_next = !err && neighbors && aeio::load(wnext, fmt, w, h, space, next, nullptr);
        if (neighbors) tm.lap("conversion des images voisines");
        camsim::process_frame(rgb.data(), out.data(), w, h, frame, fs, has_prev ? prev.data() : nullptr,
                              has_next ? next.data() : nullptr);
        tm.lap("calcul (total)");
        aeio::store(output, fmt, w, h, aeio::output_region(input, output), space, out, alpha);
        tm.lap("conversion de sortie");
        if (tm.on) camsim::log("CameraSim : %d x %d, %s, total %.0f ms", w, h, fmt == PF_PixelFormat_ARGB128 ? "32 bits" :
                               (fmt == PF_PixelFormat_ARGB64 ? "16 bits" : "8 bits"), tm.total_ms());
    } catch (const std::bad_alloc&) {
        err = PF_Err_OUT_OF_MEMORY;
    }
    ERR2(extra->cb->checkin_layer_pixels(in_data->effect_ref, P_INPUT));
    if (neighbors) {
        ERR2(extra->cb->checkin_layer_pixels(in_data->effect_ref, ID_PREV));
        ERR2(extra->cb->checkin_layer_pixels(in_data->effect_ref, ID_NEXT));
    }
    return err;
}

}  // namespace

extern "C" DllExport PF_Err PluginDataEntryFunction2(PF_PluginDataPtr inPtr, PF_PluginDataCB2 inPluginDataCallBackPtr,
                                                     SPBasicSuite* inSPBasicSuitePtr, const char* inHostName,
                                                     const char* inHostVersion) {
    PF_Err result = PF_Err_INVALID_CALLBACK;
    result = PF_REGISTER_EFFECT_EXT2(inPtr, inPluginDataCallBackPtr, "CameraSim", "CameraSim Camera", "CameraSim",
                                     AE_RESERVED_INFO, "EffectMain", "https://example.invalid");
    return result;
}

extern "C" DllExport PF_Err EffectMain(PF_Cmd cmd, PF_InData* in_data, PF_OutData* out_data, PF_ParamDef* params[],
                                       PF_LayerDef* output, void* extra) {
    PF_Err err = PF_Err_NONE;
    try {
        switch (cmd) {
            case PF_Cmd_ABOUT: err = About(in_data, out_data, params, output); break;
            case PF_Cmd_GLOBAL_SETUP: err = GlobalSetup(in_data, out_data, params, output); break;
            case PF_Cmd_PARAMS_SETUP: err = ParamsSetup(in_data, out_data, params, output); break;
            case PF_Cmd_SMART_PRE_RENDER: err = PreRender(in_data, out_data, (PF_PreRenderExtra*)extra); break;
            case PF_Cmd_USER_CHANGED_PARAM:
            case PF_Cmd_UPDATE_PARAMS_UI: err = UpdateParamsUI(in_data, params); break;
            case PF_Cmd_SMART_RENDER: err = SmartRender(in_data, out_data, (PF_SmartRenderExtra*)extra); break;
            default: break;
        }
    } catch (PF_Err& e) {
        err = e;
    } catch (...) {
        err = PF_Err_INTERNAL_STRUCT_DAMAGED;
    }
    return err;
}
