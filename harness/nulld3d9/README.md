# nulld3d9: a Direct3D 9 that renders nothing

A replacement `d3d9.dll` for running the original game as an oracle with rendering turned off.
It accepts every Direct3D 9 call and draws nothing, so a frame costs almost no time and no GPU,
display or OpenGL driver is involved.

What it does:

- Creates every kind of object the API has. Buffers, textures and surfaces hand out real memory
  when locked, so the caller can fill them.
- Remembers the state a caller can read back: render targets, viewport, textures, streams,
  shaders, shader constants, render and sampler states.
- Counts presented frames and prints the frame rate to stderr every two seconds.
- Reports a shader model 3 card with common limits.

What it does not do:

- Anything that reads rendered pixels back gets zeros. That includes `GetRenderTargetData` and
  locking a render target. Thumbnails and any game logic that depends on a rendered image will
  differ from a real run.
- Occlusion queries always report one visible pixel.
- State blocks capture and apply nothing.
- The device holds no reference on the objects bound to it, where Direct3D 9 does. A texture,
  buffer, shader or surface that the caller releases while it is still bound reads back as not
  bound.
- `MultiplyTransform` is ignored. States and transforms that were never set read back as zero,
  not as the Direct3D defaults.

## Build

Needs the 32-bit MinGW cross-compiler (`g++-mingw-w64-i686` on Ubuntu).

```sh
harness/nulld3d9/build.sh <output folder>
```

## Use under Wine

Copy `d3d9.dll` next to the game executable and tell Wine to prefer it:

```sh
WINEDLLOVERRIDES="d3d9=n" wine SporeApp.exe -w -r:1280x720
```

Without the override Wine keeps using its own Direct3D, so the file can stay in place.
`tools/oracle/wine/boot-headless.sh` does this and also removes the display.
Measurements are in [docs/oracle/headless-framecap.md](../../docs/oracle/headless-framecap.md).
