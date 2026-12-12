# orbit3dviewer

3D viewer of the Earth in space for the CubeSat simulation (Qt 6 + OpenGL 3.3).
Step 2: textured Earth only. UDP telemetry (orbit, ERA) comes next.

## Build (Windows, MSVC 2022, Qt 6.8.0 at C:\Qt\6.8.0)

From a Developer PowerShell / x64 Native Tools prompt, in this folder:

    cmake -S . -B build -G "Visual Studio 17 2022" -A x64
    cmake --build build --config Release
    build\Release\orbit3dviewer.exe

Use another Qt with `-DQT_ROOT=C:/path/to/qt`. Build Release or RelWithDebInfo
unless your Qt build also has the debug libraries. After each build,
windeployqt copies the Qt DLLs next to the exe (turn off with -DORBIT3D_DEPLOY=OFF).

## Run

    orbit3dviewer [--textures <dir>]

Textures are read from `--textures`, else `textures\` next to the exe, else
this folder's `textures\`. Needs about 0.7 GB of GPU memory with the 8k maps.

Controls: left drag rotates, the wheel zooms, Space spins the Earth (demo), R resets the view.

## Frames

World = ECI (inertial frame I), unit = Earth radius (6378.137 km), Z = North.
The Earth is drawn in its Earth-fixed frame rotated about Z by the Earth
rotation angle (ERA, Greenwich from X_I), as in telemetry v2.

## Files

- `src/sphere.*`: UV sphere mesh (Earth-fixed, equirectangular UVs)
- `src/earthview.*`: OpenGL widget: stars, Earth, clouds, atmosphere, camera
- `shaders/`: GLSL 330 shaders (embedded as Qt resources)
- `textures/`: Solar System Scope 8k maps, CC BY 4.0 (see textures/CREDITS.md)
