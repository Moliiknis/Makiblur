// Streak — motion blur from optical flow.
//
// PreRender checks out the current frame and its neighbours (one frame each way, two when skipping
// duplicate drawings) over the whole layer, since flow needs context beyond the requested area.
// SmartRender estimates flow to each neighbour (Flow.h), averages them into per-frame motion and
// smears the current frame along it. It asks the host for a neighbour's pixels only when it turns out
// to need them: the frames two away are rendered only when the nearer one is a duplicate.

#include "Streak.h"
#include "MakiUI.h"
#include "Flow.h"

#include <algorithm>
#include <cmath>
#include <new>
#include <type_traits>
#include <vector>

namespace
{

using namespace streak;

// Checkout ids: current frame, then neighbours at -1, +1, -2, +2 source frames.
enum
{
    kCur = 1,
    kPrev1,
    kNext1,
    kPrev2,
    kNext2,
    kSlots
};
constexpr int kOffsets[kSlots] = {0, 0, -1, 1, -2, 2};

struct Plan
{
    bool has[kSlots] = {};
    PF_LRect rect[kSlots] = {};
    PF_LRect outRect = {0, 0, 0, 0};
    float shutter = 0.5f;
    int samples = 24;
    int quality = Quality_NORMAL;
    float smoothness = 40;
    float minMotion = 0.3f; // in buffer pixels (already scaled for the render's downsampling)
    bool skipDupes = true;
    int output = Output_BLURRED;
};

void DeletePlan(void* data)
{
    delete reinterpret_cast<Plan*>(data);
}

bool IsEmpty(const PF_LRect& r)
{
    return r.right <= r.left || r.bottom <= r.top;
}

bool SameRect(const PF_LRect& a, const PF_LRect& b)
{
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

PF_Err CheckoutAt(PF_InData* in_data, A_long index, PF_ParamDef* def)
{
    AEFX_CLR_STRUCT(*def);
    return PF_CHECKOUT_PARAM(in_data, index, in_data->current_time, in_data->time_step, in_data->time_scale, def);
}

// Duration of one source frame in layer time units: the footage's own rate (so a 24 fps clip in a
// 60 fps comp compares real neighbouring frames), else the comp frame.
A_long SourceFrameStep(PF_InData* in_data)
{
    try
    {
        AEGP_SuiteHandler suites(in_data->pica_basicP);
        AEGP_LayerH layerH = NULL;
        AEGP_ItemH itemH = NULL;
        AEGP_ItemType type = AEGP_ItemType_NONE;
        if (!suites.PFInterfaceSuite1()->AEGP_GetEffectLayer(in_data->effect_ref, &layerH) && layerH &&
            !suites.LayerSuite9()->AEGP_GetLayerSourceItem(layerH, &itemH) && itemH &&
            !suites.ItemSuite9()->AEGP_GetItemType(itemH, &type) && type == AEGP_ItemType_FOOTAGE)
        {
            AEGP_FootageInterp interp;
            AEFX_CLR_STRUCT(interp);
            if (!suites.FootageSuite5()->AEGP_GetFootageInterpretation(itemH, FALSE, &interp))
            {
                const double fps = interp.conform_fpsF > 0 ? interp.conform_fpsF : interp.native_fpsF;
                if (fps > 0)
                    return static_cast<A_long>(std::llround(in_data->time_scale / fps));
            }
        }
    }
    catch (...)
    {
    }
    return in_data->time_step > 0 ? in_data->time_step : static_cast<A_long>(in_data->time_scale / 24);
}

float Ratio(const PF_RationalScale& s)
{
    return s.den ? static_cast<float>(s.num) / static_cast<float>(s.den) : 1.0f;
}

// ---------- pixels ----------

template <typename P>
struct Depth;
template <>
struct Depth<PF_Pixel8>
{
    static constexpr float kMax = PF_MAX_CHAN8;
};
template <>
struct Depth<PF_Pixel16>
{
    static constexpr float kMax = PF_MAX_CHAN16;
};
template <>
struct Depth<PF_PixelFloat>
{
    static constexpr float kMax = 1.0f;
};

template <typename P>
inline P* PixelAt(PF_EffectWorld* world, int x, int y)
{
    return reinterpret_cast<P*>(reinterpret_cast<char*>(world->data) + static_cast<size_t>(y) * world->rowbytes) + x;
}

// Premultiplied float copy of a world, stored [alpha, red, green, blue] like AE pixels.
// Flow.h blurs the four channels alike, so the order is ours to choose.
template <typename P>
Rgba ToRgba(PF_EffectWorld* w)
{
    Rgba img(w->width, w->height);
    const float k = 1.0f / Depth<P>::kMax;
    ParallelFor(w->height, [&](int y) {
        const P* src = PixelAt<P>(w, 0, y);
        float* d = &img.p[static_cast<size_t>(y) * w->width * 4];
        for (int x = 0; x < w->width; x++, d += 4)
        {
            d[0] = src[x].alpha * k;
            d[1] = src[x].red * k;
            d[2] = src[x].green * k;
            d[3] = src[x].blue * k;
        }
    });
    return img;
}

// Luma at 1/scale of the world's size (box average), for flow.
template <typename P>
Gray ToGray(PF_EffectWorld* w, int scale)
{
    Gray g(std::max(1, w->width / scale), std::max(1, w->height / scale));
    const float k = 1.0f / (Depth<P>::kMax * scale * scale);
    ParallelFor(g.h, [&](int y) {
        for (int x = 0; x < g.w; x++)
        {
            float s = 0;
            for (int j = 0; j < scale; j++)
            {
                const P* src = PixelAt<P>(w, x * scale, std::min(y * scale + j, w->height - 1));
                for (int i = 0; i < scale && x * scale + i < w->width; i++)
                    s += 0.2126f * src[i].red + 0.7152f * src[i].green + 0.0722f * src[i].blue;
            }
            g.at(x, y) = s * k;
        }
    });
    return g;
}

template <typename P>
void WriteOut(PF_EffectWorld* out, const Rgba& img, int dx, int dy)
{
    const float m = Depth<P>::kMax;
    const int w = out->width, h = out->height;
    ParallelFor(h, [&](int y) {
        const int sy = y + dy;
        P* dst = PixelAt<P>(out, 0, y);
        for (int x = 0; x < w; x++)
        {
            const int sx = x + dx;
            if (sx < 0 || sy < 0 || sx >= img.w || sy >= img.h)
            {
                dst[x] = P();
                continue;
            }
            const float* s = &img.p[(static_cast<size_t>(sy) * img.w + sx) * 4];
            if constexpr (std::is_same<P, PF_PixelFloat>::value)
            {
                dst[x].alpha = s[0];
                dst[x].red = s[1];
                dst[x].green = s[2];
                dst[x].blue = s[3];
            }
            else
            {
                using Ch = decltype(dst[x].red);
                auto q = [m](float v) { return static_cast<Ch>(std::min(std::max(v, 0.0f), 1.0f) * m + 0.5f); };
                dst[x].alpha = q(s[0]);
                dst[x].red = q(s[1]);
                dst[x].green = q(s[2]);
                dst[x].blue = q(s[3]);
            }
        }
    });
}

// Output pixel (x, y) is the source's pixel (x + dx, y + dy), unchanged; transparent outside the source.
template <typename P>
void CopyOut(PF_EffectWorld* out, PF_EffectWorld* src, int dx, int dy)
{
    const int x0 = std::min(std::max(-dx, 0), static_cast<int>(out->width));
    const int x1 = std::max(std::min(static_cast<int>(src->width) - dx, static_cast<int>(out->width)), x0);
    ParallelFor(out->height, [&](int y) {
        P* dst = PixelAt<P>(out, 0, y);
        const int sy = y + dy;
        const bool inside = sy >= 0 && sy < src->height;
        const int a = inside ? x0 : out->width, b = inside ? x1 : out->width;
        std::fill(dst, dst + a, P());
        if (b > a)
            std::copy(PixelAt<P>(src, a + dx, sy), PixelAt<P>(src, b + dx, sy), dst + a);
        std::fill(dst + b, dst + out->width, P());
    });
}

// The frames of one render, asked of the host as they turn out to be needed: a checkout is what makes
// the host render that frame of everything below the effect.
struct Frames
{
    PF_InData* in_data = NULL;
    PF_SmartRenderExtra* extra = NULL;
    const Plan* plan = NULL;
    const PF_WorldSuite2* worldSuite = NULL;
    PF_PixelFormat format = PF_PixelFormat_INVALID; // of the current frame; the output's must match
    PF_EffectWorld* worlds[kSlots] = {};
    bool asked[kSlots] = {};
    PF_Err err = PF_Err_NONE;

    PF_EffectWorld* input(int slot)
    {
        if (!asked[slot] && plan->has[slot] && !err)
        {
            asked[slot] = true;
            err = extra->cb->checkout_layer_pixels(in_data->effect_ref, slot, &worlds[slot]);
            if (err)
                worlds[slot] = NULL;
        }
        return worlds[slot];
    }

    // After every input that will be needed: AE refuses an input checkout that follows the output's.
    PF_EffectWorld* output()
    {
        PF_EffectWorld* out = NULL;
        PF_PixelFormat outFormat = PF_PixelFormat_INVALID;
        if (!err)
            err = extra->cb->checkout_output(in_data->effect_ref, &out);
        if (!err && out)
            err = worldSuite->PF_GetPixelFormat(out, &outFormat);
        if (!err && out && outFormat != format)
            err = PF_Err_BAD_CALLBACK_PARAM;
        return err ? NULL : out;
    }

    void release()
    {
        for (int slot = kCur; slot < kSlots; slot++)
            if (worlds[slot])
            {
                const PF_Err e = extra->cb->checkin_layer_pixels(in_data->effect_ref, slot);
                if (!err)
                    err = e;
            }
    }
};

template <typename P>
void Process(const Plan& plan, Frames& frames)
{
    PF_EffectWorld* cur = frames.input(kCur);
    const int scale = plan.quality == Quality_BEST ? 1 : plan.quality == Quality_FAST ? 4 : 2;
    FlowParams fp;
    fp.window = 2 + static_cast<int>(plan.smoothness / 30);
    fp.smoothRadius = 1 + static_cast<int>(plan.smoothness / 25);
    // Both flows start from the current frame: its pyramid is built once.
    const std::vector<Gray> p0 = BuildPyramid(ToGray<P>(cur, scale), fp.minLevelSize);
    const Gray& g0 = p0[0];

    // A neighbour only counts when it covers the same area as the current frame.
    auto usable = [&](int slot) {
        if (!plan.has[slot] || !SameRect(plan.rect[slot], plan.rect[kCur]))
            return false;
        PF_EffectWorld* w = frames.input(slot);
        return w && w->width == cur->width && w->height == cur->height;
    };

    // Nearest neighbour in each direction that shows a different drawing.
    // (Windows headers define `near` and `far` as macros, hence the longer names.)
    auto pick = [&](int nearSlot, int farSlot, Gray& g, float& dist) {
        if (!usable(nearSlot))
            return false;
        g = ToGray<P>(frames.input(nearSlot), scale);
        dist = 1;
        if (plan.skipDupes && SameFrame(g0, g))
        {
            if (!usable(farSlot))
                return false;
            g = ToGray<P>(frames.input(farSlot), scale);
            dist = 2;
            if (SameFrame(g0, g))
                return false;
        }
        return true;
    };

    Gray gn, gp;
    float dn = 1, dp = 1;
    const bool hasNext = pick(kNext1, kNext2, gn, dn);
    const bool hasPrev = pick(kPrev1, kPrev2, gp, dp);

    PF_EffectWorld* out = frames.output();
    if (!out)
        return;
    const int dx = plan.outRect.left - plan.rect[kCur].left, dy = plan.outRect.top - plan.rect[kCur].top;
    if (!hasNext && !hasPrev)
    {
        CopyOut<P>(out, cur, dx, dy); // a still frame, or the clip's only drawing: nothing to blur
        return;
    }

    auto flowTo = [&](Gray& g) { return EstimateFlow(p0, BuildPyramid(std::move(g), fp.minLevelSize), fp); };
    const Field fn = hasNext ? flowTo(gn) : Field();
    const Field fpv = hasPrev ? flowTo(gp) : Field();
    const Field motion = CombineMotion(fn, dn, fpv, dp);

    // The part of the current frame the output shows: nothing outside it is computed.
    const int left = std::min(std::max(dx, 0), static_cast<int>(cur->width));
    const int top = std::min(std::max(dy, 0), static_cast<int>(cur->height));
    const int width = std::max(std::min(dx + static_cast<int>(out->width), static_cast<int>(cur->width)) - left, 0);
    const int height = std::max(std::min(dy + static_cast<int>(out->height), static_cast<int>(cur->height)) - top, 0);

    if (plan.output == Output_VECTORS)
    {
        // Brightness saturates at 20 px/frame of motion.
        Rgba vis(width, height);
        ParallelFor(height, [&](int y) {
            for (int x = 0; x < width; x++)
            {
                float u, v, rgb[3];
                motion.at(static_cast<float>(x + left), static_cast<float>(y + top), static_cast<float>(scale), u, v);
                VectorColor(u, v, 20.0f, rgb);
                float* d = &vis.p[(static_cast<size_t>(y) * width + x) * 4];
                d[0] = 1;
                d[1] = rgb[0];
                d[2] = rgb[1];
                d[3] = rgb[2];
            }
        });
        WriteOut<P>(out, vis, dx - left, dy - top);
        return;
    }

    BlurParams bp;
    bp.shutter = plan.shutter;
    bp.maxSamples = plan.samples;
    bp.minMotion = plan.minMotion;
    const Rgba img = ToRgba<P>(cur);
    WriteOut<P>(out, Smear(img, motion, static_cast<float>(scale), bp, left, top, width, height), dx - left, dy - top);
}

} // namespace

// ---------- command handlers ----------

static PF_Err About(PF_InData* in_data, PF_OutData* out_data, PF_ParamDef* params[], PF_LayerDef* output)
{
    PF_SPRINTF(out_data->return_msg, "%s v%d.%d\rMotion blur from optical flow, with duplicate-frame skipping for animation.",
               SK_NAME, MAJOR_VERSION, MINOR_VERSION);
    return PF_Err_NONE;
}

static PF_Err GlobalSetup(PF_InData* in_data, PF_OutData* out_data, PF_ParamDef* params[], PF_LayerDef* output)
{
    out_data->my_version = PF_VERSION(MAJOR_VERSION, MINOR_VERSION, BUG_VERSION, STAGE_VERSION, BUILD_VERSION);
    out_data->out_flags = PF_OutFlag_DEEP_COLOR_AWARE | PF_OutFlag_WIDE_TIME_INPUT | PF_OutFlag_SEND_UPDATE_PARAMS_UI;
    out_data->out_flags2 = PF_OutFlag2_AUTOMATIC_WIDE_TIME_INPUT | PF_OutFlag2_SUPPORTS_SMART_RENDER |
                           PF_OutFlag2_FLOAT_COLOR_AWARE | PF_OutFlag2_SUPPORTS_THREADED_RENDERING;
    MakiUI_Register(in_data, SK_NAME);
    return PF_Err_NONE;
}

static PF_Err ParamsSetup(PF_InData* in_data, PF_OutData* out_data, PF_ParamDef* params[], PF_LayerDef* output)
{
    PF_Err err = PF_Err_NONE;
    PF_ParamDef def;

    PF_ADD_POPUPX(MAKIUI_NAME, MakiUI_NUM_CHOICES, MakiUI_FULL, MAKIUI_CHOICES, MAKIUI_FLAGS, UI_DISK_ID);
    PF_ADD_FLOAT_SLIDERX("Shutter Angle", 0, 1440, 0, 720, 180, PF_Precision_INTEGER, 0, 0, SHUTTER_DISK_ID);
    PF_ADD_FLOAT_SLIDERX("Max Samples", 2, 128, 2, 64, 24, PF_Precision_INTEGER, 0, 0, SAMPLES_DISK_ID);
    AEFX_CLR_STRUCT(def);
    PF_ADD_POPUP("Flow Quality", 3, Quality_NORMAL, "Fast (1/4 res)|Normal (1/2 res)|Best (full res)", QUALITY_DISK_ID);
    PF_ADD_FLOAT_SLIDERX("Smoothness", 0, 100, 0, 100, 40, PF_Precision_INTEGER, 0, 0, SMOOTHNESS_DISK_ID);
    PF_ADD_FLOAT_SLIDERX("Min Motion (px)", 0, 20, 0, 5, 0.3, PF_Precision_TENTHS, 0, 0, MIN_MOTION_DISK_ID);
    PF_ADD_CHECKBOXX("Skip Duplicate Frames", TRUE, 0, SKIP_DUPES_DISK_ID);
    AEFX_CLR_STRUCT(def);
    PF_ADD_POPUP("Output", 2, Output_BLURRED, "Blurred|Motion Vectors", OUTPUT_DISK_ID);

    out_data->num_params = SK_NUM_PARAMS;
    return err;
}

static PF_Err PreRender(PF_InData* in_data, PF_OutData* out_data, PF_PreRenderExtra* extra)
{
    PF_Err err = PF_Err_NONE;
    PF_ParamDef shutter, samples, quality, smooth, minMotion, skip, outputP;
    ERR(CheckoutAt(in_data, SK_SHUTTER, &shutter));
    ERR(CheckoutAt(in_data, SK_SAMPLES, &samples));
    ERR(CheckoutAt(in_data, SK_QUALITY, &quality));
    ERR(CheckoutAt(in_data, SK_SMOOTHNESS, &smooth));
    ERR(CheckoutAt(in_data, SK_MIN_MOTION, &minMotion));
    ERR(CheckoutAt(in_data, SK_SKIP_DUPES, &skip));
    ERR(CheckoutAt(in_data, SK_OUTPUT, &outputP));
    if (err)
        return err;

    auto plan = new (std::nothrow) Plan;
    if (!plan)
        return PF_Err_OUT_OF_MEMORY;
    plan->shutter = static_cast<float>(shutter.u.fs_d.value / 360.0);
    plan->samples = static_cast<int>(samples.u.fs_d.value + 0.5);
    plan->quality = quality.u.pd.value;
    plan->smoothness = static_cast<float>(smooth.u.fs_d.value);
    plan->minMotion = static_cast<float>(minMotion.u.fs_d.value) * Ratio(in_data->downsample_x);
    plan->skipDupes = skip.u.bd.value != 0;
    plan->output = outputP.u.pd.value;

    // Flow needs the whole frame, not just the requested area.
    PF_RenderRequest req = extra->input->output_request;
    req.rect = PF_LRect{-1000000, -1000000, 1000000, 1000000};
    const A_long step = SourceFrameStep(in_data);
    const int slots = plan->skipDupes ? kSlots : kNext1 + 1;
    PF_LRect maxRect = {0, 0, 0, 0};

    for (int slot = kCur; slot < slots && !err; slot++)
    {
        const A_long when = in_data->current_time + kOffsets[slot] * step;
        if (when < 0 && slot != kCur)
            continue;
        PF_CheckoutResult result;
        AEFX_CLR_STRUCT(result);
        ERR(extra->cb->checkout_layer(in_data->effect_ref, SK_INPUT, slot, &req, when, in_data->time_step,
                                      in_data->time_scale, &result));
        if (!err && !IsEmpty(result.result_rect))
        {
            plan->has[slot] = true;
            plan->rect[slot] = result.result_rect;
            if (slot == kCur)
                maxRect = result.max_result_rect;
        }
    }
    if (err || !plan->has[kCur])
    {
        delete plan;
        return err;
    }

    // Output only what was asked for, within the current frame.
    const PF_LRect& asked = extra->input->output_request.rect;
    PF_LRect out = plan->rect[kCur];
    out.left = std::max(out.left, asked.left);
    out.top = std::max(out.top, asked.top);
    out.right = std::min(out.right, asked.right);
    out.bottom = std::min(out.bottom, asked.bottom);
    if (out.right < out.left)
        out.right = out.left;
    if (out.bottom < out.top)
        out.bottom = out.top;

    plan->outRect = out;
    extra->output->result_rect = out;
    extra->output->max_result_rect = maxRect;
    extra->output->pre_render_data = plan;
    extra->output->delete_pre_render_data_func = DeletePlan;
    return err;
}

static PF_Err SmartRender(PF_InData* in_data, PF_OutData* out_data, PF_SmartRenderExtra* extra)
{
    PF_Err err = PF_Err_NONE;
    const Plan* plan = reinterpret_cast<const Plan*>(extra->input->pre_render_data);
    if (!plan || !plan->has[kCur])
        return err;

    AEFX_SuiteScoper<PF_WorldSuite2> worldSuite(in_data, kPFWorldSuite, kPFWorldSuiteVersion2, out_data);
    Frames frames;
    frames.in_data = in_data;
    frames.extra = extra;
    frames.plan = plan;
    frames.worldSuite = worldSuite.get();

    // Only the current frame up front: Process asks for the neighbours it needs, then for the output.
    PF_EffectWorld* cur = frames.input(kCur);
    if (cur)
        frames.err = worldSuite->PF_GetPixelFormat(cur, &frames.format);
    if (cur && !frames.err)
    {
        try
        {
            switch (frames.format)
            {
            case PF_PixelFormat_ARGB128:
                Process<PF_PixelFloat>(*plan, frames);
                break;
            case PF_PixelFormat_ARGB64:
                Process<PF_Pixel16>(*plan, frames);
                break;
            default:
                Process<PF_Pixel8>(*plan, frames);
                break;
            }
        }
        catch (const std::bad_alloc&)
        {
            frames.err = PF_Err_OUT_OF_MEMORY;
        }
    }
    frames.release();
    return frames.err;
}

extern "C" DllExport PF_Err PluginDataEntryFunction2(PF_PluginDataPtr inPtr,
                                                     PF_PluginDataCB2 inPluginDataCallBackPtr,
                                                     SPBasicSuite* inSPBasicSuitePtr,
                                                     const char* inHostName,
                                                     const char* inHostVersion)
{
    // The registration macro assigns to a local named `result`.
    PF_Err result = PF_Err_INVALID_CALLBACK;
    result = PF_REGISTER_EFFECT_EXT2(inPtr, inPluginDataCallBackPtr, SK_NAME, SK_MATCH_NAME, SK_CATEGORY,
                                     AE_RESERVED_INFO, "EffectMain", SK_SUPPORT_URL);
    return result;
}

// Minimal keeps only Shutter Angle.
static void UpdateInterface(PF_InData* in_data, PF_ParamDef* params[])
{
    const bool minimal = params[SK_UI]->u.pd.value == MakiUI_MINIMAL;
    bool hidden[SK_NUM_PARAMS] = {};
    for (int i = SK_UI + 1; i < SK_NUM_PARAMS; ++i)
        hidden[i] = minimal && i != SK_SHUTTER;
    MakiUI_Apply(in_data, hidden, SK_NUM_PARAMS);
}

PF_Err EffectMain(
    PF_Cmd cmd, PF_InData* in_data, PF_OutData* out_data, PF_ParamDef* params[], PF_LayerDef* output, void* extra)
{
    PF_Err err = PF_Err_NONE;
    try
    {
        switch (cmd)
        {
        case PF_Cmd_ABOUT:
            err = About(in_data, out_data, params, output);
            break;
        case PF_Cmd_GLOBAL_SETUP:
            err = GlobalSetup(in_data, out_data, params, output);
            break;
        case PF_Cmd_PARAMS_SETUP:
            err = ParamsSetup(in_data, out_data, params, output);
            break;
        case PF_Cmd_UPDATE_PARAMS_UI:
        case PF_Cmd_USER_CHANGED_PARAM:
            UpdateInterface(in_data, params);
            break;
        case PF_Cmd_SMART_PRE_RENDER:
            err = PreRender(in_data, out_data, reinterpret_cast<PF_PreRenderExtra*>(extra));
            break;
        case PF_Cmd_SMART_RENDER:
            err = SmartRender(in_data, out_data, reinterpret_cast<PF_SmartRenderExtra*>(extra));
            break;
        }
    }
    catch (PF_Err& thrown_err)
    {
        err = thrown_err;
    }
    return err;
}
