// Unit tests for Flow.h plus a visual check (tests/obj/streak_demo.bmp). Build/run: tests\run_tests.ps1

#include "../Flow.h"

#include <chrono>
#include <cstdint>
#include <cstdio>

using namespace streak;

static int failures = 0;
#define CHECK(cond, ...)                                     \
    do                                                       \
    {                                                        \
        if (!(cond))                                         \
        {                                                    \
            std::printf("FAIL %s:%d  ", __FILE__, __LINE__); \
            std::printf(__VA_ARGS__);                        \
            std::printf("\n");                               \
            failures++;                                      \
        }                                                    \
    } while (0)

// Smooth, continuous value noise: lets a shifted copy be sampled at exact sub-pixel offsets.
static float Hash(int x, int y)
{
    uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xffff) / 65535.0f;
}
static float Noise(float x, float y)
{
    const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    float tx = x - x0, ty = y - y0;
    tx = tx * tx * (3 - 2 * tx);
    ty = ty * ty * (3 - 2 * ty);
    const float a = Hash(x0, y0), b = Hash(x0 + 1, y0), c = Hash(x0, y0 + 1), d = Hash(x0 + 1, y0 + 1);
    return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * ty;
}
static float Texture(float x, float y)
{
    return 0.6f * Noise(x / 9.0f, y / 9.0f) + 0.4f * Noise(x / 3.5f + 50, y / 3.5f + 50);
}

static Gray Shifted(int w, int h, float dx, float dy)
{
    Gray g(w, h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            g.at(x, y) = Texture(x - dx, y - dy);
    return g;
}

// Median flow over the central region (edges see content entering from outside).
static void CentralMedian(const Field& f, float& mu, float& mv)
{
    std::vector<float> us, vs;
    for (int y = f.h / 4; y < 3 * f.h / 4; y++)
        for (int x = f.w / 4; x < 3 * f.w / 4; x++)
        {
            us.push_back(f.u[static_cast<size_t>(y) * f.w + x]);
            vs.push_back(f.v[static_cast<size_t>(y) * f.w + x]);
        }
    std::nth_element(us.begin(), us.begin() + us.size() / 2, us.end());
    std::nth_element(vs.begin(), vs.begin() + vs.size() / 2, vs.end());
    mu = us[us.size() / 2];
    mv = vs[vs.size() / 2];
}

static void WriteBmp(const char* path, const Rgba& img)
{
    const int rowBytes = (img.w * 3 + 3) & ~3, size = rowBytes * img.h;
    unsigned char hdr[54] = {'B', 'M'};
    auto put = [&](int off, int v) { for (int i = 0; i < 4; i++) hdr[off + i] = (v >> (8 * i)) & 255; };
    put(2, 54 + size); put(10, 54); put(14, 40); put(18, img.w); put(22, img.h);
    hdr[26] = 1; hdr[28] = 24; put(34, size);
    FILE* f = std::fopen(path, "wb");
    if (!f) return;
    std::fwrite(hdr, 1, 54, f);
    std::vector<unsigned char> row(rowBytes, 0);
    for (int y = img.h - 1; y >= 0; y--)
    {
        for (int x = 0; x < img.w; x++)
        {
            const float* p = &img.p[(static_cast<size_t>(y) * img.w + x) * 4];
            auto q = [](float v) { return static_cast<unsigned char>(std::min(std::max(v, 0.0f), 1.0f) * 255 + 0.5f); };
            row[x * 3] = q(p[3]); row[x * 3 + 1] = q(p[2]); row[x * 3 + 2] = q(p[1]);
        }
        std::fwrite(row.data(), 1, rowBytes, f);
    }
    std::fclose(f);
}

int main(int argc, char** argv)
{
    // 1. Known translations, sub-pixel to large, are recovered.
    const float cases[][2] = {{0.4f, 0.0f}, {3.5f, -2.0f}, {12.0f, 0.0f}, {-7.25f, 9.5f}};
    const Gray a = Shifted(256, 192, 0, 0);
    for (const auto& c : cases)
    {
        const Gray b = Shifted(256, 192, c[0], c[1]);
        const Field f = EstimateFlow(a, b);
        float mu, mv;
        CentralMedian(f, mu, mv);
        std::printf("shift (%6.2f, %6.2f) -> flow (%6.2f, %6.2f)\n", c[0], c[1], mu, mv);
        CHECK(std::fabs(mu - c[0]) < 0.25f && std::fabs(mv - c[1]) < 0.25f, "flow off for shift (%.2f, %.2f)", c[0], c[1]);
    }

    // 2. No motion -> no flow, and duplicates are recognised.
    {
        const Field f = EstimateFlow(a, a);
        float mu, mv;
        CentralMedian(f, mu, mv);
        CHECK(std::fabs(mu) < 0.05f && std::fabs(mv) < 0.05f, "static image has flow (%.3f, %.3f)", mu, mv);
        CHECK(SameFrame(a, a), "identical frames not detected as duplicates");
        CHECK(!SameFrame(a, Shifted(256, 192, 2, 0)), "moved frame detected as a duplicate");
    }

    // 3. Combining both directions averages forward and (negated) backward flow; skipped frames divide out.
    {
        Field next(2, 1), prev(2, 1);
        next.u = {4, 4}; next.v = {0, 0};
        prev.u = {-2, -2}; prev.v = {0, 0}; // two frames back after skipping a duplicate
        const Field m = CombineMotion(next, 2.0f, prev, 1.0f);
        CHECK(std::fabs(m.u[0] - 2.0f) < 1e-5f, "combined motion %.3f, expected 2", m.u[0]);
        const Field onlyNext = CombineMotion(next, 1.0f, Field(), 1.0f);
        CHECK(std::fabs(onlyNext.u[0] - 4.0f) < 1e-5f, "one-sided motion %.3f, expected 4", onlyNext.u[0]);
    }

    // 4. Smear: a one-pixel dot moving 10 px/frame at 180 degrees becomes a ~5 px streak; a static field leaves it sharp.
    {
        Rgba dot(64, 9);
        float* p = &dot.p[(static_cast<size_t>(4) * 64 + 32) * 4];
        p[0] = p[1] = p[2] = p[3] = 1.0f;
        Field motion(64, 9);
        std::fill(motion.u.begin(), motion.u.end(), 10.0f);
        BlurParams bp;
        bp.shutter = 0.5f;
        const Rgba out = Smear(dot, motion, 1.0f, bp);
        int lit = 0;
        float total = 0;
        for (int x = 0; x < 64; x++)
        {
            const float v = out.p[(static_cast<size_t>(4) * 64 + x) * 4];
            if (v > 0.01f) lit++;
            total += v;
        }
        std::printf("streak: %d lit pixels, energy %.3f\n", lit, total);
        CHECK(lit >= 4 && lit <= 7, "streak length %d, expected about 5", lit);
        CHECK(std::fabs(total - 1.0f) < 0.15f, "streak energy %.3f, expected about 1", total);

        const Rgba same = Smear(dot, Field(64, 9), 1.0f, bp);
        CHECK(same.p[(static_cast<size_t>(4) * 64 + 32) * 4] == 1.0f, "static pixel was blurred");
    }

    // 5. Visual: a textured disc moving 24 px/frame over a still background, blurred from estimated flow.
    {
        const int W = 480, H = 270;
        auto frame = [&](float shift) {
            Rgba img(W, H);
            for (int y = 0; y < H; y++)
                for (int x = 0; x < W; x++)
                {
                    const float dx = x - (200 + shift), dy = y - 135.0f;
                    const bool disc = dx * dx + dy * dy < 60 * 60;
                    const float t = disc ? 0.35f + 0.65f * Texture(dx * 1.5f, dy * 1.5f) : 0.15f + 0.25f * Texture(x * 0.7f, y * 0.7f);
                    float* p = &img.p[(static_cast<size_t>(y) * W + x) * 4];
                    p[0] = 1;
                    p[1] = disc ? t : t * 0.8f;
                    p[2] = disc ? t * 0.55f : t * 0.9f;
                    p[3] = disc ? t * 0.2f : t;
                }
            return img;
        };
        auto gray = [](const Rgba& img, int scale) {
            Gray g(img.w / scale, img.h / scale);
            for (int y = 0; y < g.h; y++)
                for (int x = 0; x < g.w; x++)
                {
                    float s = 0;
                    for (int j = 0; j < scale; j++)
                        for (int i = 0; i < scale; i++)
                        {
                            const float* p = &img.p[(static_cast<size_t>(y * scale + j) * img.w + x * scale + i) * 4];
                            s += 0.2126f * p[1] + 0.7152f * p[2] + 0.0722f * p[3];
                        }
                    g.at(x, y) = s / (scale * scale);
                }
            return g;
        };
        const Rgba prev = frame(-24), cur = frame(0), next = frame(24);
        const int scale = 2;
        const Field fn = EstimateFlow(gray(cur, scale), gray(next, scale));
        const Field fp = EstimateFlow(gray(cur, scale), gray(prev, scale));
        const Field motion = CombineMotion(fn, 1, fp, 1);
        float u, v;
        motion.at(200, 135, static_cast<float>(scale), u, v);
        std::printf("disc centre motion: (%.2f, %.2f), expected (24, 0)\n", u, v);
        CHECK(std::fabs(u - 24) < 1.5f && std::fabs(v) < 1.0f, "disc motion (%.2f, %.2f)", u, v);
        motion.at(420, 40, static_cast<float>(scale), u, v);
        CHECK(std::hypot(u, v) < 1.0f, "background moving (%.2f, %.2f)", u, v);

        BlurParams bp;
        bp.shutter = 0.5f;
        bp.maxSamples = 32;
        const Rgba blurred = Smear(cur, motion, static_cast<float>(scale), bp);
        Rgba sheet(W, H * 2);
        std::copy(cur.p.begin(), cur.p.end(), sheet.p.begin());
        std::copy(blurred.p.begin(), blurred.p.end(), sheet.p.begin() + cur.p.size());
        WriteBmp(argc > 1 ? argv[1] : "streak_demo.bmp", sheet);
    }

    // 6. Timing at 1080p, Normal quality: two flows at 960x540 plus a full-size smear.
    {
        const Gray a540 = Shifted(960, 540, 0, 0), b540 = Shifted(960, 540, 6, 2);
        Rgba frame(1920, 1080);
        for (size_t i = 0; i < frame.p.size(); i += 4)
            frame.p[i] = frame.p[i + 1] = 1.0f;
        const auto t0 = std::chrono::steady_clock::now();
        const Field f1 = EstimateFlow(a540, b540);
        const Field f2 = EstimateFlow(a540, b540);
        const auto t1 = std::chrono::steady_clock::now();
        BlurParams bp;
        bp.maxSamples = 24;
        const Rgba out = Smear(frame, CombineMotion(f1, 1, f2, 1), 2.0f, bp);
        const auto t2 = std::chrono::steady_clock::now();
        auto ms = [](auto d) { return std::chrono::duration<double, std::milli>(d).count(); };
        std::printf("1080p Normal: flow x2 %.0f ms, smear %.0f ms\n", ms(t1 - t0), ms(t2 - t1));
    }

    if (failures)
    {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("flow: all checks passed\n");
    return 0;
}
