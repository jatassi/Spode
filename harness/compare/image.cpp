#include "image.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace spode::compare {
namespace {

struct Color {
    float x = 0, y = 0, z = 0;
};

// FLIP's constants, named as in the paper.
constexpr float kQc = 0.7f, kPc = 0.4f, kPt = 0.95f;  // color pipeline
constexpr float kW = 0.082f, kQf = 0.5f;              // feature pipeline
// Contrast sensitivity as Gaussians: amplitude a and width b for the
// achromatic (Y), red-green (Cx) and the two blue-yellow (Cz) terms.
constexpr float kBY = 0.0047f, kBCx = 0.0053f;
constexpr float kACz1 = 34.1f, kBCz1 = 0.04f, kACz2 = 13.5f, kBCz2 = 0.025f;
constexpr Color kWhite = {0.950428545f, 1.0f, 1.088900371f};  // D65

float srgb_to_linear(float s) {
    return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f);
}

Color linear_to_xyz(Color c) {
    return {(10135552.0f * c.x + 8788810.0f * c.y + 4435075.0f * c.z) / 24577794.0f,
            (2613072.0f * c.x + 8788810.0f * c.y + 887015.0f * c.z) / 12288897.0f,
            (1425312.0f * c.x + 8788810.0f * c.y + 70074185.0f * c.z) / 73733382.0f};
}

Color xyz_to_linear(Color c) {
    return {3.241003275f * c.x - 1.537398934f * c.y - 0.498615861f * c.z,
            -0.969224334f * c.x + 1.875930071f * c.y + 0.041554224f * c.z,
            0.055639423f * c.x - 0.204011202f * c.y + 1.057148933f * c.z};
}

// YCxCz is CIELAB without the cube root, so filtering it is filtering light.
Color xyz_to_ycxcz(Color c) {
    float x = c.x / kWhite.x, y = c.y / kWhite.y, z = c.z / kWhite.z;
    return {116.0f * y - 16.0f, 500.0f * (x - y), 200.0f * (y - z)};
}

Color ycxcz_to_xyz(Color c) {
    float y = (c.x + 16.0f) / 116.0f;
    return {(y + c.y / 500.0f) * kWhite.x, y * kWhite.y, (y - c.z / 200.0f) * kWhite.z};
}

// CIELAB with the Hunt adjustment: chroma counts for less where it is dark.
Color xyz_to_hunt_lab(Color c) {
    auto f = [](float t) {
        const float delta = 6.0f / 29.0f;
        return t > delta * delta * delta ? std::cbrt(t) : t / (3.0f * delta * delta) + 4.0f / 29.0f;
    };
    float x = f(c.x / kWhite.x), y = f(c.y / kWhite.y), z = f(c.z / kWhite.z);
    float l = 116.0f * y - 16.0f;
    return {l, 0.01f * l * 500.0f * (x - y), 0.01f * l * 200.0f * (y - z)};
}

float hyab(Color a, Color b) {
    return std::fabs(a.x - b.x) + std::hypot(a.y - b.y, a.z - b.z);
}

std::vector<Color> to_ycxcz(std::span<const std::uint8_t> rgb) {
    std::array<float, 256> linear;
    for (int i = 0; i < 256; ++i) linear[i] = srgb_to_linear(static_cast<float>(i) / 255.0f);
    std::vector<Color> out(rgb.size() / 3);
    for (std::size_t i = 0; i < out.size(); ++i)
        out[i] = xyz_to_ycxcz(linear_to_xyz({linear[rgb[3 * i]], linear[rgb[3 * i + 1]], linear[rgb[3 * i + 2]]}));
    return out;
}

// One pass of a separable filter along x (`step` 1) or y (`step` width).
// `weigh` adds one weighted input pixel to an output pixel. Past the border
// the nearest pixel repeats.
template <typename Weigh>
std::vector<Color> convolve(const std::vector<Color>& in, std::uint32_t width, std::uint32_t height, bool along_x,
                            int radius, Weigh weigh) {
    std::vector<Color> out(in.size());
    const long w = width, h = height;
    for (long y = 0; y < h; ++y)
        for (long x = 0; x < w; ++x) {
            Color sum;
            for (int k = -radius; k <= radius; ++k) {
                long xx = along_x ? std::clamp(x + k, 0L, w - 1) : x;
                long yy = along_x ? y : std::clamp(y + k, 0L, h - 1);
                weigh(sum, in[yy * w + xx], k + radius);
            }
            out[y * w + x] = sum;
        }
    return out;
}

// What the eye resolves: each channel blurred by its contrast sensitivity,
// then clamped to displayable colors and moved to Hunt-adjusted CIELAB.
// The blue-yellow filter is a sum of two Gaussians, kept apart through both
// passes (in y and z) and added at the end.
std::vector<Color> spatial_filter(const std::vector<Color>& ycxcz, std::uint32_t width, std::uint32_t height, float ppd) {
    const float pi = std::numbers::pi_v<float>;
    const int radius = static_cast<int>(std::ceil(3.0f * std::sqrt(kBCz1 / (2.0f * pi * pi)) * ppd));
    std::vector<Color> ycx(2 * radius + 1), cz(2 * radius + 1);
    Color ycx_sum, cz_sum;
    for (int i = 0; i <= 2 * radius; ++i) {
        float d = static_cast<float>(i - radius) / ppd, e = -pi * pi * d * d;
        ycx[i] = {std::sqrt(pi / kBY) * std::exp(e / kBY), std::sqrt(pi / kBCx) * std::exp(e / kBCx), 0};
        cz[i] = {std::sqrt(kACz1 * std::sqrt(pi / kBCz1)) * std::exp(e / kBCz1),
                 std::sqrt(kACz2 * std::sqrt(pi / kBCz2)) * std::exp(e / kBCz2), 0};
        ycx_sum.x += ycx[i].x, ycx_sum.y += ycx[i].y;
        cz_sum.x += cz[i].x, cz_sum.y += cz[i].y;
    }
    const float cz_norm = std::hypot(cz_sum.x, cz_sum.y);
    for (int i = 0; i <= 2 * radius; ++i) {
        ycx[i].x /= ycx_sum.x, ycx[i].y /= ycx_sum.y;
        cz[i].x /= cz_norm, cz[i].y /= cz_norm;
    }
    // First pass: x holds Y, y holds Cx; a second image holds the two Cz terms.
    auto ycx_pass = [&](Color& sum, Color p, int i) { sum.x += ycx[i].x * p.x, sum.y += ycx[i].y * p.y; };
    auto cz_first = [&](Color& sum, Color p, int i) { sum.x += cz[i].x * p.z, sum.y += cz[i].y * p.z; };
    auto cz_second = [&](Color& sum, Color p, int i) { sum.x += cz[i].x * p.x, sum.y += cz[i].y * p.y; };
    auto a = convolve(convolve(ycxcz, width, height, true, radius, ycx_pass), width, height, false, radius, ycx_pass);
    auto b = convolve(convolve(ycxcz, width, height, true, radius, cz_first), width, height, false, radius, cz_second);
    for (std::size_t i = 0; i < a.size(); ++i) {
        Color rgb = xyz_to_linear(ycxcz_to_xyz({a[i].x, a[i].y, b[i].x + b[i].y}));
        rgb = {std::clamp(rgb.x, 0.0f, 1.0f), std::clamp(rgb.y, 0.0f, 1.0f), std::clamp(rgb.z, 0.0f, 1.0f)};
        a[i] = xyz_to_hunt_lab(linear_to_xyz(rgb));
    }
    return a;
}

// Edge strength (x) and point strength (y) of the lightness channel at each
// pixel: the lengths of the first- and second-derivative-of-Gaussian
// responses.
std::vector<Color> features(const std::vector<Color>& ycxcz, std::uint32_t width, std::uint32_t height, float ppd) {
    const float sigma = 0.5f * kW * ppd;
    const int radius = static_cast<int>(std::ceil(3.0f * sigma));
    // x: Gaussian, y: its first derivative, z: its second derivative. The
    // positive and the negative weights of a derivative each sum to one.
    std::vector<Color> f(2 * radius + 1);
    float g_sum = 0, d_pos = 0, d_neg = 0, dd_pos = 0, dd_neg = 0;
    for (int i = 0; i <= 2 * radius; ++i) {
        float x = static_cast<float>(i - radius), g = std::exp(-x * x / (2.0f * sigma * sigma));
        f[i] = {g, -x * g, (x * x / (sigma * sigma) - 1.0f) * g};
        g_sum += g;
        (f[i].y > 0 ? d_pos : d_neg) += std::fabs(f[i].y);
        (f[i].z > 0 ? dd_pos : dd_neg) += std::fabs(f[i].z);
    }
    for (Color& c : f) c = {c.x / g_sum, c.y / (c.y > 0 ? d_pos : d_neg), c.z / (c.z > 0 ? dd_pos : dd_neg)};

    // Along x: derivatives in x, and a plain blur for the y derivatives.
    auto first = [&](Color& sum, Color p, int i) {
        float gray = (p.x + 16.0f) / 116.0f;
        sum.x += f[i].y * gray, sum.y += f[i].z * gray, sum.z += f[i].x * gray;
    };
    auto pass1 = convolve(ycxcz, width, height, true, radius, first);
    std::vector<Color> out(pass1.size());
    const long w = width, h = height;
    for (long y = 0; y < h; ++y)
        for (long x = 0; x < w; ++x) {
            float dx = 0, ddx = 0, dy = 0, ddy = 0;
            for (int k = -radius; k <= radius; ++k) {
                Color p = pass1[std::clamp(y + k, 0L, h - 1) * w + x], wt = f[k + radius];
                dx += wt.x * p.x, ddx += wt.x * p.y, dy += wt.y * p.z, ddy += wt.z * p.z;
            }
            out[y * w + x] = {std::hypot(dx, dy), std::hypot(ddx, ddy), 0};
        }
    return out;
}

}  // namespace

bool compare_images(std::span<const std::uint8_t> reference, std::span<const std::uint8_t> test, std::uint32_t width,
                    std::uint32_t height, const ImageOptions& options, ImageScore& score, std::string& error,
                    std::vector<float>* map) {
    const std::uint64_t pixels = std::uint64_t{width} * height;
    if (pixels == 0 || options.tile == 0) {
        error = "width, height and tile size must be above zero";
        return false;
    }
    if (!(options.pixels_per_degree >= 4 && options.pixels_per_degree <= 1000)) {
        error = "pixels per degree must be from 4 to 1000";
        return false;
    }
    if (reference.size() != pixels * 3 || test.size() != pixels * 3) {
        error = "an image is not width * height * 3 bytes";
        return false;
    }
    score = {};
    std::vector<float> flip(pixels, 0.0f);
    // Equal bytes give exactly zero below too; this only saves the work.
    if (!std::equal(reference.begin(), reference.end(), test.begin())) {
        const float ppd = static_cast<float>(options.pixels_per_degree);
        const auto ref = to_ycxcz(reference), tst = to_ycxcz(test);
        const auto ref_lab = spatial_filter(ref, width, height, ppd), tst_lab = spatial_filter(tst, width, height, ppd);
        const auto ref_feat = features(ref, width, height, ppd), tst_feat = features(tst, width, height, ppd);
        // The largest color difference there is: pure green against pure blue.
        const float cmax = std::pow(hyab(xyz_to_hunt_lab(linear_to_xyz({0, 1, 0})), xyz_to_hunt_lab(linear_to_xyz({0, 0, 1}))), kQc);
        for (std::size_t i = 0; i < flip.size(); ++i) {
            // Color: differences below pc * cmax fill [0, pt]; the rest fill (pt, 1].
            float dc = std::pow(hyab(ref_lab[i], tst_lab[i]), kQc);
            dc = dc < kPc * cmax ? dc * kPt / (kPc * cmax) : kPt + (dc - kPc * cmax) / (cmax - kPc * cmax) * (1.0f - kPt);
            // Features: an edge or point that appears or vanishes raises the error.
            float df = std::max(std::fabs(ref_feat[i].x - tst_feat[i].x), std::fabs(ref_feat[i].y - tst_feat[i].y));
            df = std::pow(df / std::numbers::sqrt2_v<float>, kQf);
            flip[i] = std::pow(dc, 1.0f - df);
        }
    }
    double total = 0;
    for (std::uint32_t ty = 0; ty < height; ty += options.tile)
        for (std::uint32_t tx = 0; tx < width; tx += options.tile) {
            const std::uint32_t y_end = std::min<std::uint64_t>(height, std::uint64_t{ty} + options.tile);
            const std::uint32_t x_end = std::min<std::uint64_t>(width, std::uint64_t{tx} + options.tile);
            double sum = 0;
            for (std::uint32_t y = ty; y < y_end; ++y)
                for (std::uint32_t x = tx; x < x_end; ++x) {
                    const float e = flip[std::size_t{y} * width + x];
                    sum += e;
                    score.max = std::max<double>(score.max, e);
                }
            total += sum;
            score.worst_tile = std::max(score.worst_tile, sum / (double(y_end - ty) * (x_end - tx)));
        }
    score.mean = total / static_cast<double>(pixels);
    if (map) *map = std::move(flip);
    return true;
}

}  // namespace spode::compare
