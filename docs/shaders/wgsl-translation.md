# T40: Translating the game's shaders to WGSL

**Result: every shader in the game's shader packages translates to WGSL, and Dawn builds a render pipeline from every translation.** That is 8,091 distinct shaders in the GOG install (version 3.1.0.29), which include all 1,676 the game creates on the way into and around the creature creator. Measured on 2026-12-11 in a cloud session, on Mesa's lavapipe software adapter.

The translator is Spode's own code. It turns the player's own game files into WGSL on the player's machine. No shader from the game is in this repository, as source, bytecode or translation, and none may be added: the tests use shaders assembled by hand for the purpose.

## The parts

| Part | Where | What it does |
| --- | --- | --- |
| Reader | `src/spode/shaders/d3d9_bytecode.hpp` | Splits Direct3D 9 bytecode of shader models 2 and 3 into declarations, constants and instructions |
| Translator | `src/spode/shaders/d3d9_to_wgsl.hpp` | Turns a shader into a WGSL module, one statement per instruction, and reports the vertex inputs, the values passed between the stages and the textures |
| Tool | `apps/shader-translate` | Runs both over packages or bare bytecode files and counts; `--compile` also builds a pipeline in Dawn from each translation; `--write` saves the translations |

The translator's header is the reference for how a translated module meets a WebGPU pipeline (where constants, textures, vertex inputs and the values between the stages go) and for the places where it differs from Direct3D 9 or rests on Direct3D's documentation alone.

## What the game's shaders use

The shader packages (see [T35's reader](../../src/spode/formats/shader_package.hpp)) hold 22,085 shaders, 8,091 of them distinct:

| Version | Distinct shaders |
| --- | --- |
| vs_2_0 | 4,043 |
| vs_3_0 | 1,112 |
| ps_2_0 | 902 |
| ps_2_x (the tool prints `ps_2_1`) | 849 |
| ps_3_0 | 1,185 |

They use 34 instructions: abs, add, cmp, dp2add, dp3, dp4, exp, expp, frc, ifc, else, endif, lit, log, loop, endloop, lrp, mad, max, min, mov, mova, mul, nrm, pow, rcp, rep, endrep, rsq, sge, sincos, slt, texkill and texld (plain, and projected in three shaders). The translator handles these, plus sub, logp and nop, and refuses everything else, naming it or giving its number. Other things the survey found, which shaped the translator:

- No subroutines, no predicates, no bool constants, no break. Every loop count is a constant the shader defines.
- Relative addressing only of float constants, by `a0` or by the loop counter, and only in vertex shaders.
- Textures only in pixel shaders: 2D and cube, samplers 0 to 11. No depth output and one render target.
- Between the stages: texture coordinates 0 to 7 and colors 0 and 1. No register carries two usages.
- Source modifiers: negate, absolute value and both. Destination modifiers: saturate and partial precision.

## How it was checked

1. **Hand-computed outputs.** `tests/shaders/wgsl_render_test.cpp` translates nine pairs of hand-assembled shaders, draws with them in Dawn and compares each pixel with a value worked out by hand from Direct3D 9's description of the instructions. It runs in CI as `wgsl_render`.
2. **The whole install.** `spode-shader-translate --compile <install folder>` reports `translated to WGSL: 8091` and `compiled by Dawn: 8091`. For this, each translation is joined with a stand-in for the other stage (a pixel shader that reads nothing, or a vertex shader that writes every value the pixel shader reads) and built into a render pipeline, so Dawn compiles the WGSL and creates the pipeline on the adapter. A driver may put off some of its own compiling until a draw, which this does not do. It takes about 100 seconds; translation alone takes under a second.
3. **The creator route.** The original game was run under Wine in a cloud session with a Direct3D 9 layer between it and Wine that saved every shader the game created and noted each pair it drew with. The run went from launch through the main menu into the creature creator, added a part, opened paint mode and opened the test drive. The layer is throwaway code kept with its output in the private repository.
   - The game created 2,081 shaders, 1,676 of them distinct, all vs_3_0 or ps_3_0. Every one is byte for byte a shader from the packages, so the game does not build shaders at run time on this route, and check 2 covers them all.
   - It drew with 72 distinct pairs of a vertex and a pixel shader (103 distinct shaders). A throwaway program, kept beside the layer in the private repository, translated both shaders of each pair and passed the two modules to `spode::gpu::pipeline_errors()`, with a `vec4f` vertex attribute at each location the vertex shader reads. All 72 gave no error, so the values passed between the stages match up. `spode-shader-translate` has no mode for pairs, so this check is not repeatable from this repository alone.

## What is not done

- **No comparison with the original's pixels.** A translation that compiles can still compute something else. The hand-computed test covers the instructions one by one (all but expp, logp and nop); comparing frames against the oracle is the renderer's job.
- **Choices not checked against the game**, each stated in the translator's header: `texkill` on all four components, the clamp of a model 2 vertex shader's colors, what an unwritten output holds, rounding in `mova`, and division by zero.
- **The half-pixel offset** of Direct3D 9 is left to the renderer.
- **Integer vertex formats.** Every vertex input is a `vec4f`; the renderer has to convert the game's UBYTE4 bone indices.
- **Shadow maps.** A Direct3D 9 shader samples a depth texture like any other and the hardware compares. WGSL needs a different texture type for that. Which samplers the game uses this way is in its material states, not its shaders, and was not looked into.
- **The route** covered the creator's build, paint and test drive modes for a few seconds each, with one part and no painting or animation picked. Other routes may draw with other pairs, and nothing here shows that the game builds no shaders at run time elsewhere. A shader that comes from the packages is covered by check 2 whatever the route.
