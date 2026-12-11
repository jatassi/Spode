// Judge layer 3, images: how different two frames look, scored with FLIP
// (Andersson et al., "FLIP: A Difference Evaluator for Alternating Images",
// 2020; the LDR variant, as revised in NVIDIA's reference code v1.2 and
// later). Written from the paper and checked against the reference.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace spode::compare {

struct ImageOptions {
    // How many pixels cover one degree of the viewer's sight. The default is
    // FLIP's own: a 3840-pixel, 0.7 m wide screen seen from 0.7 m. A lower
    // number means a closer viewer, who sees small differences more. Must be
    // from 4 to 1000: below that the filters are narrower than a pixel, and
    // above it they are wider than any frame.
    double pixels_per_degree = 67.020643;
    // Side of the square tiles used for ImageScore::worst_tile, in pixels.
    std::uint32_t tile = 16;
};

struct ImageScore {
    // Each pixel's FLIP error is between 0 (same) and 1.
    double mean = 0;        // over the whole image
    double worst_tile = 0;  // the highest mean over any one tile; finds a
                            // small changed area that `mean` averages away
    double max = 0;         // the single worst pixel
};

// Compares two images of 8-bit sRGB pixels, 3 bytes each, rows from the top
// (the layout of a golden's IMAGE record). Returns false and sets `error` if
// width, height or the tile size is zero, pixels_per_degree is out of range
// or either image is not width * height * 3 bytes. Identical images score exactly zero. If `map` is
// given it receives each pixel's error, rows from the top.
bool compare_images(std::span<const std::uint8_t> reference, std::span<const std::uint8_t> test,
                    std::uint32_t width, std::uint32_t height, const ImageOptions& options,
                    ImageScore& score, std::string& error, std::vector<float>* map = nullptr);

}  // namespace spode::compare
