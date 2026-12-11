# compare

Judge layer 3: scores how different two frames look and two recordings sound. It is used when the exact layers (state hashes, command hashes and function records, in `harness/judge`) cannot apply, for example when Spode draws through another graphics API than the original.

| Function | Input | Score |
| --- | --- | --- |
| `compare_images` (`image.h`) | Two 8-bit sRGB images, as in a golden's IMAGE record | FLIP error from 0 to 1: the mean, the worst tile and the worst pixel |
| `compare_audio` (`audio.h`) | Two 16-bit recordings, as in a golden's AUDIO records | STFT distance from 0 to 1: the mean and the worst frame |

Identical inputs score exactly zero. The worst tile and the worst frame exist because a small changed area or a short click barely moves a mean.

The image score is LDR-FLIP (Andersson et al., 2020), written from the paper and NVIDIA's BSD-3-Clause reference code. The tests check it against values from NVIDIA's `flip-evaluator` package. The audio score is defined in `audio.h`; the tests check it against values from a separate script that uses numpy's FFT.

The pass marks are not in this library: `thresholds.h` reads them from `gates/perceptual-thresholds.txt`, which only the operator approves. When that file exists, the image and audio tests also run against it and check that each known small change passes and each known large change fails.
