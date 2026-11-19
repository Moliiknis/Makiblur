// Streak — optical flow and vector motion blur. Pure C++ with no After Effects dependencies,
// unit-tested on its own (tests/flow_test.cpp).
//
// Flow: coarse-to-fine dense Lucas-Kanade. At every pyramid level the second image is warped by the
// current estimate, a 2x2 system built from box-filtered gradient products is solved per pixel, and
// the field is smoothed so flat areas inherit motion from textured neighbours.
// Blur: every pixel averages the frame along its own motion vector across the shutter.

#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <exception>
#include <memory>
#include <mutex>
#include <thread>
#include <type_traits>
#include <vector>

#ifdef _WIN32
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <Windows.h>
#endif

#if defined(_M_X64) || defined(__SSE2__)
    #include <emmintrin.h>
    #define STREAK_SSE 1
#endif

namespace streak
{

// ---------- threads ----------
//
// A frame makes several hundred parallel loops, most of them a millisecond or less, so the loops share
// threads that already exist: the caller works too, and helpers come from the system thread pool (which
// also keeps several frames rendering at once from each starting a full set of threads).

namespace detail
{

struct Job
{
    std::atomic<int> next{0}; // first index nobody has taken yet
    std::atomic<int> left{0}; // indices not finished yet
    int n = 0, chunk = 1;
    void (*call)(void* fn, int begin, int end) = nullptr;
    void* fn = nullptr; // lives on the caller's stack: only touched while `left` is above zero
    std::mutex m;
    std::condition_variable cv;
    std::exception_ptr error;

    void work()
    {
        for (int b = next.fetch_add(chunk); b < n; b = next.fetch_add(chunk))
        {
            const int e = std::min(b + chunk, n);
            try
            {
                call(fn, b, e);
            }
            catch (...)
            {
                std::lock_guard<std::mutex> lock(m);
                if (!error)
                    error = std::current_exception();
            }
            if (left.fetch_sub(e - b) == e - b)
            {
                std::lock_guard<std::mutex> lock(m);
                cv.notify_all();
            }
        }
    }
};

#ifdef _WIN32
inline VOID CALLBACK Helper(PTP_CALLBACK_INSTANCE, PVOID context)
{
    std::unique_ptr<std::shared_ptr<Job>> job(static_cast<std::shared_ptr<Job>*>(context));
    (*job)->work();
}
#endif

/** Asks for `helpers` more threads on the job. One that arrives after the work is done finds nothing to take. */
inline void Launch(const std::shared_ptr<Job>& job, int helpers)
{
    for (int i = 0; i < helpers; i++)
    {
#ifdef _WIN32
        auto* ref = new std::shared_ptr<Job>(job);
        if (!TrySubmitThreadpoolCallback(Helper, ref, nullptr))
        {
            delete ref;
            return; // the caller does what the helpers would have
        }
#else
        std::thread([job] { job->work(); }).detach();
#endif
    }
}

inline int Threads()
{
    static const int n = static_cast<int>(std::max(1u, std::min(std::thread::hardware_concurrency(), 16u)));
    return n;
}

} // namespace detail

/** Calls fn(begin, end) over [0, n) split into runs of at least `grain`, on several threads. */
template <typename F>
void ParallelRange(int n, int grain, F&& fn)
{
    if (n <= 0)
        return;
    const int threads = detail::Threads();
    if (n < 32 || threads == 1)
    {
        fn(0, n);
        return;
    }
    auto job = std::make_shared<detail::Job>();
    job->n = n;
    job->left = n;
    job->chunk = std::max(std::max(grain, 1), n / (threads * 4));
    job->fn = &fn;
    job->call = [](void* f, int b, int e) { (*static_cast<std::remove_reference_t<F>*>(f))(b, e); };
    detail::Launch(job, std::min(threads, (n + job->chunk - 1) / job->chunk) - 1);
    job->work();
    std::unique_lock<std::mutex> lock(job->m);
    job->cv.wait(lock, [&] { return job->left.load() == 0; });
    if (job->error)
        std::rethrow_exception(job->error);
}

template <typename F>
void ParallelFor(int n, F fn)
{
    ParallelRange(n, 1, [&](int begin, int end) {
        for (int i = begin; i < end; i++)
            fn(i);
    });
}

/** Single-channel float image, values roughly 0..1. Reads outside clamp to the edge. */
struct Gray
{
    int w = 0, h = 0;
    std::vector<float> p;

    Gray() = default;
    Gray(int W, int H) : w(W), h(H), p(static_cast<size_t>(W) * H, 0.0f) {}

    float& at(int x, int y) { return p[static_cast<size_t>(y) * w + x]; }
    float get(int x, int y) const
    {
        x = std::min(std::max(x, 0), w - 1);
        y = std::min(std::max(y, 0), h - 1);
        return p[static_cast<size_t>(y) * w + x];
    }
    float sample(float fx, float fy) const
    {
        fx = std::min(std::max(fx, 0.0f), static_cast<float>(w - 1));
        fy = std::min(std::max(fy, 0.0f), static_cast<float>(h - 1));
        const int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy);
        const int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
        const float tx = fx - x0, ty = fy - y0;
        const float a = p[static_cast<size_t>(y0) * w + x0], b = p[static_cast<size_t>(y0) * w + x1];
        const float c = p[static_cast<size_t>(y1) * w + x0], d = p[static_cast<size_t>(y1) * w + x1];
        return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * ty;
    }
};

/** Motion field in pixels of the image it was computed on. */
struct Field
{
    int w = 0, h = 0;
    std::vector<float> u, v;

    Field() = default;
    Field(int W, int H) : w(W), h(H), u(static_cast<size_t>(W) * H, 0.0f), v(static_cast<size_t>(W) * H, 0.0f) {}

    /** Bilinear lookup at image-space coordinates of an image `scale` times larger, in that image's pixels. */
    void at(float x, float y, float scale, float& ou, float& ov) const
    {
        const float fx = std::min(std::max((x + 0.5f) / scale - 0.5f, 0.0f), static_cast<float>(w - 1));
        const float fy = std::min(std::max((y + 0.5f) / scale - 0.5f, 0.0f), static_cast<float>(h - 1));
        const int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy);
        const int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
        const float tx = fx - x0, ty = fy - y0;
        auto lerp2 = [&](const std::vector<float>& f) {
            const float a = f[static_cast<size_t>(y0) * w + x0], b = f[static_cast<size_t>(y0) * w + x1];
            const float c = f[static_cast<size_t>(y1) * w + x0], d = f[static_cast<size_t>(y1) * w + x1];
            const float top = a + (b - a) * tx, bottom = c + (d - c) * tx;
            return top + (bottom - top) * ty;
        };
        ou = lerp2(u) * scale;
        ov = lerp2(v) * scale;
    }
};

/** Half-size image, 2x2 box average. */
inline Gray Downsample2(const Gray& src)
{
    Gray dst(std::max(1, src.w / 2), std::max(1, src.h / 2));
    ParallelFor(dst.h, [&](int y) {
        for (int x = 0; x < dst.w; x++)
            dst.at(x, y) = 0.25f * (src.get(2 * x, 2 * y) + src.get(2 * x + 1, 2 * y) + src.get(2 * x, 2 * y + 1) +
                                    src.get(2 * x + 1, 2 * y + 1));
    });
    return dst;
}

/** Box filter of radius r, edges normalised by the samples actually covered. `tmp` is scratch space. */
inline void BoxBlur(std::vector<float>& a, int w, int h, int r, std::vector<float>& tmp)
{
    if (r <= 0)
        return;
    tmp.resize(a.size());
    ParallelFor(h, [&](int y) {
        const float* row = a.data() + static_cast<size_t>(y) * w;
        float* out = tmp.data() + static_cast<size_t>(y) * w;
        double sum = 0;
        int cnt = 0;
        for (int x = 0; x <= std::min(r, w - 1); x++, cnt++)
            sum += row[x];
        for (int x = 0; x < w; x++)
        {
            out[x] = static_cast<float>(sum / cnt);
            const int add = x + r + 1, sub = x - r;
            if (add < w) { sum += row[add]; cnt++; }
            if (sub >= 0) { sum -= row[sub]; cnt--; }
        }
    });
    // Down the columns a band of rows at a time, with one running sum per column: memory is read and
    // written along rows. A band starts from a fresh sum, so it pays to keep bands several windows tall.
    ParallelRange(h, 8 * (2 * r + 1), [&](int y0, int y1) {
        std::vector<double> sum(w, 0.0);
        const int first = std::max(y0 - r, 0), last = std::min(y0 + r, h - 1);
        for (int y = first; y <= last; y++)
        {
            const float* row = tmp.data() + static_cast<size_t>(y) * w;
            for (int x = 0; x < w; x++)
                sum[x] += row[x];
        }
        int cnt = last - first + 1;
        for (int y = y0; y < y1; y++)
        {
            float* out = a.data() + static_cast<size_t>(y) * w;
            const double inv = 1.0 / cnt;
            for (int x = 0; x < w; x++)
                out[x] = static_cast<float>(sum[x] * inv);
            const int add = y + r + 1, sub = y - r;
            if (add < h)
            {
                const float* row = tmp.data() + static_cast<size_t>(add) * w;
                for (int x = 0; x < w; x++)
                    sum[x] += row[x];
                cnt++;
            }
            if (sub >= 0)
            {
                const float* row = tmp.data() + static_cast<size_t>(sub) * w;
                for (int x = 0; x < w; x++)
                    sum[x] -= row[x];
                cnt--;
            }
        }
    });
}

struct FlowParams
{
    int window = 3;        // LK window radius at every level
    int iterations = 4;    // warp-solve rounds per level
    int smoothRadius = 2;  // flow smoothing radius after each round
    int minLevelSize = 16; // coarsest pyramid level is at least this many pixels on its short side
    float lambda = 1e-4f;  // Tikhonov term: keeps the solve stable where there is no texture
};

/** The image and its halvings, down to a short side of at least `minLevelSize`. */
inline std::vector<Gray> BuildPyramid(Gray g, int minLevelSize)
{
    std::vector<Gray> levels;
    levels.push_back(std::move(g));
    while (std::min(levels.back().w, levels.back().h) / 2 >= minLevelSize)
        levels.push_back(Downsample2(levels.back()));
    return levels;
}

/** Dense flow from image a to image b, given as pyramids of the same size: a(x) ~ b(x + flow(x)). */
inline Field EstimateFlow(const std::vector<Gray>& pa, const std::vector<Gray>& pb, const FlowParams& prm = {})
{
    Field f(pa.back().w, pa.back().h);
    std::vector<float> tmp;
    for (int level = static_cast<int>(pa.size()) - 1; level >= 0; level--)
    {
        const Gray& A = pa[level];
        const Gray& B = pb[level];
        if (f.w != A.w || f.h != A.h)
        {
            // Upsample the coarser estimate; vectors double with the resolution.
            Field up(A.w, A.h);
            const float sx = static_cast<float>(f.w) / A.w, sy = static_cast<float>(f.h) / A.h;
            ParallelFor(A.h, [&](int y) {
                for (int x = 0; x < A.w; x++)
                {
                    float uu, vv;
                    f.at((x + 0.5f) * sx - 0.5f, (y + 0.5f) * sy - 0.5f, 1.0f, uu, vv);
                    up.u[static_cast<size_t>(y) * A.w + x] = uu / sx;
                    up.v[static_cast<size_t>(y) * A.w + x] = vv / sy;
                }
            });
            f = std::move(up);
        }

        const int w = A.w, h = A.h;
        const size_t n = static_cast<size_t>(w) * h;
        std::vector<float> ixx(n), ixy(n), iyy(n), ixt(n), iyt(n);
        for (int it = 0; it < prm.iterations; it++)
        {
            ParallelFor(h, [&](int y) {
                const float* a1 = A.p.data() + static_cast<size_t>(y) * w;
                const float* a0 = A.p.data() + static_cast<size_t>(std::max(y - 1, 0)) * w;
                const float* a2 = A.p.data() + static_cast<size_t>(std::min(y + 1, h - 1)) * w;
                const float* bp = B.p.data();
                const float xMax = static_cast<float>(w - 2), yMax = static_cast<float>(h - 2);
                for (int x = 0; x < w; x++)
                {
                    const size_t i = static_cast<size_t>(y) * w + x;
                    const float wx = x + f.u[i], wy = y + f.v[i];
                    // b at the warped position, and its differences one pixel either side.
                    float bc, bx, by;
                    if (wx >= 1.0f && wy >= 1.0f && wx < xMax && wy < yMax)
                    {
                        // Away from the border the five bilinear reads share their weights and 12 pixels.
                        const int x0 = static_cast<int>(wx), y0 = static_cast<int>(wy);
                        const float tx = wx - x0, ty = wy - y0;
                        const float* r1 = bp + static_cast<size_t>(y0) * w + x0;
                        const float* r0 = r1 - w;
                        const float* r2 = r1 + w;
                        const float* r3 = r2 + w;
                        const float m0 = r0[0] + (r0[1] - r0[0]) * tx, m3 = r3[0] + (r3[1] - r3[0]) * tx;
                        const float m1 = r1[0] + (r1[1] - r1[0]) * tx, m2 = r2[0] + (r2[1] - r2[0]) * tx;
                        const float l1 = r1[-1] + (r1[0] - r1[-1]) * tx, l2 = r2[-1] + (r2[0] - r2[-1]) * tx;
                        const float q1 = r1[1] + (r1[2] - r1[1]) * tx, q2 = r2[1] + (r2[2] - r2[1]) * tx;
                        bc = m1 + (m2 - m1) * ty;
                        bx = (q1 + (q2 - q1) * ty) - (l1 + (l2 - l1) * ty);
                        by = (m2 + (m3 - m2) * ty) - (m0 + (m1 - m0) * ty);
                    }
                    else
                    {
                        bc = B.sample(wx, wy);
                        bx = B.sample(wx + 1, wy) - B.sample(wx - 1, wy);
                        by = B.sample(wx, wy + 1) - B.sample(wx, wy - 1);
                    }
                    // Gradients averaged over a and the warped b: robust to moderate residual motion.
                    const float gx = 0.25f * (a1[std::min(x + 1, w - 1)] - a1[std::max(x - 1, 0)] + bx);
                    const float gy = 0.25f * (a2[x] - a0[x] + by);
                    const float gt = bc - a1[x];
                    ixx[i] = gx * gx;
                    ixy[i] = gx * gy;
                    iyy[i] = gy * gy;
                    ixt[i] = gx * gt;
                    iyt[i] = gy * gt;
                }
            });
            for (auto* m : {&ixx, &ixy, &iyy, &ixt, &iyt})
                BoxBlur(*m, w, h, prm.window, tmp);

            ParallelFor(h, [&](int y) {
                for (int x = 0; x < w; x++)
                {
                    const size_t i = static_cast<size_t>(y) * w + x;
                    const float a11 = ixx[i] + prm.lambda, a12 = ixy[i], a22 = iyy[i] + prm.lambda;
                    const float det = a11 * a22 - a12 * a12;
                    if (det <= 1e-12f)
                        continue;
                    float du = (-a22 * ixt[i] + a12 * iyt[i]) / det;
                    float dv = (a12 * ixt[i] - a11 * iyt[i]) / det;
                    // One round never moves more than a pixel at this level; bigger moves are the coarser levels' job.
                    const float len = std::sqrt(du * du + dv * dv);
                    if (len > 1.0f)
                    {
                        du /= len;
                        dv /= len;
                    }
                    f.u[i] += du;
                    f.v[i] += dv;
                }
            });
            BoxBlur(f.u, w, h, prm.smoothRadius, tmp);
            BoxBlur(f.v, w, h, prm.smoothRadius, tmp);
        }
    }
    return f;
}

/** Dense flow from image a to image b: a(x) ~ b(x + flow(x)). */
inline Field EstimateFlow(const Gray& a, const Gray& b, const FlowParams& prm = {})
{
    return EstimateFlow(BuildPyramid(a, prm.minLevelSize), BuildPyramid(b, prm.minLevelSize), prm);
}

/** Duplicate-frame test: mean absolute difference below `threshold` (0..1 grey levels). */
inline bool SameFrame(const Gray& a, const Gray& b, float threshold = 0.002f)
{
    if (a.w != b.w || a.h != b.h)
        return false;
    double sum = 0;
    for (size_t i = 0; i < a.p.size(); i++)
        sum += std::fabs(a.p[i] - b.p[i]);
    return sum / std::max<size_t>(a.p.size(), 1) < threshold;
}

/** RGBA float image (premultiplied), interleaved. */
struct Rgba
{
    int w = 0, h = 0;
    std::vector<float> p;

    Rgba() = default;
    Rgba(int W, int H) : w(W), h(H), p(static_cast<size_t>(W) * H * 4, 0.0f) {}

    void sample(float fx, float fy, float out[4]) const
    {
        fx = std::min(std::max(fx, 0.0f), static_cast<float>(w - 1));
        fy = std::min(std::max(fy, 0.0f), static_cast<float>(h - 1));
        const int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy);
        const int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
        const float tx = fx - x0, ty = fy - y0;
        const float* a = &p[(static_cast<size_t>(y0) * w + x0) * 4];
        const float* b = &p[(static_cast<size_t>(y0) * w + x1) * 4];
        const float* c = &p[(static_cast<size_t>(y1) * w + x0) * 4];
        const float* d = &p[(static_cast<size_t>(y1) * w + x1) * 4];
        for (int k = 0; k < 4; k++)
        {
            const float top = a[k] + (b[k] - a[k]) * tx, bottom = c[k] + (d[k] - c[k]) * tx;
            out[k] = top + (bottom - top) * ty;
        }
    }

#ifdef STREAK_SSE
    /** `sample`, with the four channels in one register. */
    __m128 sample(float fx, float fy) const
    {
        fx = std::min(std::max(fx, 0.0f), static_cast<float>(w - 1));
        fy = std::min(std::max(fy, 0.0f), static_cast<float>(h - 1));
        const int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy);
        const int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
        const __m128 tx = _mm_set1_ps(fx - x0), ty = _mm_set1_ps(fy - y0);
        const float* base = p.data();
        const __m128 a = _mm_loadu_ps(base + (static_cast<size_t>(y0) * w + x0) * 4);
        const __m128 b = _mm_loadu_ps(base + (static_cast<size_t>(y0) * w + x1) * 4);
        const __m128 c = _mm_loadu_ps(base + (static_cast<size_t>(y1) * w + x0) * 4);
        const __m128 d = _mm_loadu_ps(base + (static_cast<size_t>(y1) * w + x1) * 4);
        const __m128 top = _mm_add_ps(a, _mm_mul_ps(_mm_sub_ps(b, a), tx));
        const __m128 bottom = _mm_add_ps(c, _mm_mul_ps(_mm_sub_ps(d, c), tx));
        return _mm_add_ps(top, _mm_mul_ps(_mm_sub_ps(bottom, top), ty));
    }
#endif
};

struct BlurParams
{
    float shutter = 0.5f;   // fraction of the per-frame motion swept (0.5 = 180 degrees)
    int maxSamples = 16;
    float minMotion = 0.3f; // pixels; shorter streaks are left sharp
};

/**
 * Motion blur of `img` along `motion` (per-frame vectors, computed at 1/scale of img's size).
 * Each output pixel averages samples spread over [-shutter/2, +shutter/2] of its own vector.
 * Only the `width` x `height` part of `img` at (`left`, `top`) is made: that is the image returned.
 */
inline Rgba Smear(const Rgba& img, const Field& motion, float scale, const BlurParams& prm, int left, int top,
                  int width, int height)
{
    Rgba out(width, height);
    ParallelFor(height, [&](int row) {
        const int y = row + top;
        for (int col = 0; col < width; col++)
        {
            const int x = col + left;
            float u, v;
            motion.at(static_cast<float>(x), static_cast<float>(y), scale, u, v);
            u *= prm.shutter;
            v *= prm.shutter;
            float* o = &out.p[(static_cast<size_t>(row) * width + col) * 4];
            const float len = std::sqrt(u * u + v * v);
            if (len < prm.minMotion)
            {
                const float* s = &img.p[(static_cast<size_t>(y) * img.w + x) * 4];
                for (int k = 0; k < 4; k++)
                    o[k] = s[k];
                continue;
            }
            const int n = std::min(std::max(static_cast<int>(std::ceil(len)) + 1, 2), std::max(prm.maxSamples, 2));
#ifdef STREAK_SSE
            __m128 acc = _mm_setzero_ps();
            for (int k = 0; k < n; k++)
            {
                const float t = static_cast<float>(k) / (n - 1) - 0.5f;
                acc = _mm_add_ps(acc, img.sample(x + u * t, y + v * t));
            }
            _mm_storeu_ps(o, _mm_div_ps(acc, _mm_set1_ps(static_cast<float>(n))));
#else
            float acc[4] = {0, 0, 0, 0}, s[4];
            for (int k = 0; k < n; k++)
            {
                const float t = static_cast<float>(k) / (n - 1) - 0.5f;
                img.sample(x + u * t, y + v * t, s);
                for (int c = 0; c < 4; c++)
                    acc[c] += s[c];
            }
            for (int c = 0; c < 4; c++)
                o[c] = acc[c] / n;
#endif
        }
    });
    return out;
}

/** Motion blur of the whole of `img`. */
inline Rgba Smear(const Rgba& img, const Field& motion, float scale, const BlurParams& prm)
{
    return Smear(img, motion, scale, prm, 0, 0, img.w, img.h);
}

/** Per-frame motion at the current frame from flows to the frames before and after it.
    `prev` points back in time, so it is negated; frame distances above 1 (skipped duplicates)
    are divided out. Either side may be missing (empty field) at the ends of the clip. */
inline Field CombineMotion(const Field& next, float nextDist, const Field& prev, float prevDist)
{
    const bool hasNext = next.w > 0, hasPrev = prev.w > 0;
    const Field& ref = hasNext ? next : prev;
    Field m(ref.w, ref.h);
    for (size_t i = 0; i < m.u.size(); i++)
    {
        float su = 0, sv = 0;
        int cnt = 0;
        if (hasNext) { su += next.u[i] / nextDist; sv += next.v[i] / nextDist; cnt++; }
        if (hasPrev) { su -= prev.u[i] / prevDist; sv -= prev.v[i] / prevDist; cnt++; }
        if (cnt)
        {
            m.u[i] = su / cnt;
            m.v[i] = sv / cnt;
        }
    }
    return m;
}

/** Colour-coded vectors for checking the flow: hue = direction, brightness = speed. */
inline void VectorColor(float u, float v, float maxLen, float rgb[3])
{
    const float len = std::sqrt(u * u + v * v);
    const float val = std::min(1.0f, len / std::max(maxLen, 1e-3f));
    float h = (std::atan2(v, u) / 6.2831853f + 0.5f) * 6.0f;
    const float r = std::min(std::max(std::fabs(h - 3.0f) - 1.0f, 0.0f), 1.0f);
    const float g = std::min(std::max(2.0f - std::fabs(h - 2.0f), 0.0f), 1.0f);
    const float b = std::min(std::max(2.0f - std::fabs(h - 4.0f), 0.0f), 1.0f);
    rgb[0] = r * val;
    rgb[1] = g * val;
    rgb[2] = b * val;
}

} // namespace streak
