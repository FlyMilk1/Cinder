# HeliosRender

Standalone DirectX 12 rendering engine library featuring both DXR ray tracing (BLAS/TLAS acceleration structures, shadow rays, point lighting) and D3D12 rasterization, decoupled from Qt and application shells.

## Project Structure

```text
HeliosRender/
├── assets/
│   ├── models/             # Example 3D models (.obj, .fbx, .gltf, .stl)
│   └── scenes/             # Example .crtscene files referencing model paths
├── shaders/
│   ├── rasterization/      # Compiled rasterization HLSL shaders
│   └── raytracing/         # Runtime-compiled DXR shader library
├── src/
│   ├── HeliosRender.h      # Umbrella header
│   ├── camera/             # Camera constant buffer and movement controller
│   ├── renderer/           # DXRenderer and runtime DXC shader compiler
│   ├── resources/          # DirectX 12 buffers, heaps, textures, SBT, and AS wrappers
│   ├── scene/              # Scene graph, .crtscene loader, MeshLoader, and scene objects
│   └── utils/              # Stopwatch, shape helpers, and shared POD structs
├── tests/
│   └── HeliosRenderTests/  # Unit tests and Win32 DXR visual render test executable
└── third_party/
    ├── cgltf/              # glTF 2.0 / GLB loader
    ├── directx/            # DirectX 12 Agility / D3DX12 headers
    ├── DXCompiler/         # DirectX Shader Compiler headers, libs, and DLLs
    ├── rapidjson/          # RapidJSON for .crtscene parsing
    ├── tinyobjloader/      # Wavefront OBJ loader
    └── ufbx/               # Autodesk FBX loader
```

## Supported 3D Model Formats

`MeshLoader` supports loading triangle meshes from:
- `.obj` (Wavefront OBJ via `tinyobjloader`)
- `.fbx` (ASCII & Binary FBX via `ufbx`)
- `.gltf` / `.glb` (glTF 2.0 via `cgltf`)
- `.stl` (ASCII & Binary STL)

## Scene Format (`.crtscene`)

Scene files use JSON where objects reference external 3D model files by path (resolved relative to the `.crtscene` file or working directory) along with optional transforms:

```json
{
  "settings": {
    "background_color": [0.10, 0.14, 0.22]
  },
  "camera": {
    "position": [0.0, 2.3, -5.8],
    "rotation": [0.0, 0.0, -0.26]
  },
  "lights": [
    { "position": [4.0, 5.5, -3.0], "intensity": 45.0 }
  ],
  "objects": [
    {
      "name": "Cube",
      "path": "../models/cube.obj",
      "position": [-2.0, 0.6, 0.2],
      "rotation": [0.0, 0.45, 0.0],
      "scale": [1.0, 1.0, 1.0]
    }
  ]
}
```

`"file_path"` and `"model_path"` are accepted as aliases for `"path"`, and `"origin"` is accepted as an alias for `"position"`. Legacy inline `"vertices"` / `"triangles"` definitions remain supported as a fallback.

## Building

Open `HeliosRender.sln` in Visual Studio or build via MSBuild:

```powershell
msbuild HeliosRender.sln /t:Rebuild /p:Configuration=Debug /p:Platform=x64
msbuild HeliosRender.sln /t:Rebuild /p:Configuration=Release /p:Platform=x64
```

Outputs are written to `x64/Debug/` or `x64/Release/`, including `HeliosRender.lib`, `HeliosRenderTests.exe`, `dxcompiler.dll`, `dxil.dll`, and `ray_tracing_shader.hlsl`.

## Running the Win32 Visual Render & Unit Tests

Run `HeliosRenderTests.exe` to validate `MeshLoader` and `SceneLoader` and open a Win32 window rendering `assets/scenes/test_scene.crtscene` with DXR:

```powershell
# Interactive Win32 viewer (WASD + Space/Shift to move camera, ESC to close)
.\x64\Debug\HeliosRenderTests.exe

# Automated timed test run with screenshot capture
.\x64\Debug\HeliosRenderTests.exe --duration 3 --screenshot rendered_preview.bmp

# Headless loader unit tests only
.\x64\Debug\HeliosRenderTests.exe --unit-only
```

CLI options:
- `--unit-only`: run only mesh & scene loader tests without opening a window
- `--duration <seconds>`: close the Win32 window automatically after `<seconds>` seconds
- `--screenshot <path.bmp>`: save a 24-bit BMP of the rendered frame
- `--scene <path>`: load a custom `.crtscene` file

## Integrating into an Application

1. Add `D:\repos\HeliosRender\src`, `D:\repos\HeliosRender\third_party\directx`, `D:\repos\HeliosRender\third_party\DXCompiler\inc`, and `D:\repos\HeliosRender\third_party\rapidjson` to your consumer project's **Additional Include Directories** (or reference `HeliosRender.vcxproj` directly).
2. Link `HeliosRender.lib`, `d3d12.lib`, `dxgi.lib`, and `dxcompiler.lib`.
3. Ensure `dxcompiler.dll`, `dxil.dll`, and `ray_tracing_shader.hlsl` are present in the application's working/output directory (or call `DXRenderer::setRayTracingShaderPath(...)`).
4. Initialize and render using a native Win32 `HWND`:

```cpp
#include "HeliosRender.h"

DXRenderer renderer;
renderer.prepareForRendering(hwnd, width, height, true); // true = DXR ray tracing, false = rasterization

Scene scene;
SceneLoader::loadScene("assets/scenes/test_scene.crtscene", &scene);
CameraSceneObject* camPtr = scene.getMainCamera();

renderer.updateSceneVerticesVB(&scene);
const auto bg = scene.getBackgroundColor();
renderer.setBackgroundColor(bg.x, bg.y, bg.z, 1.0f);
renderer.updateSceneLights(&scene);
renderer.updateCameraBuffer(camPtr->getCameraBuffer());

FrameData frameData{};
renderer.renderFrame(frameData);
```
