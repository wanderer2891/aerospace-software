# orbit3dviewer

3D viewer of the Earth in space for the CubeSat simulation (Qt 6 + OpenGL 3.3).
It receives cse telemetry (v2, refs/sim/cse/telemetry.hpp) over UDP, spins the
Earth with the packet's ERA, and draws the CubeSat and its orbit trail in ECI.

## Build (Windows, MSVC 2022, Qt 6.8.0 at C:\Qt\6.8.0)

From a Developer PowerShell / x64 Native Tools prompt, in this folder:

    cmake -S . -B build -G "Visual Studio 17 2022" -A x64
    cmake --build build --config Release
    build\Release\orbit3dviewer.exe

Use another Qt with `-DQT_ROOT=C:/path/to/qt`. The UDP code is compiled from
`..\..\sim\cse` (udp.cpp, telemetry.hpp); change it with `-DCSE_DIR=...`. Build Release or RelWithDebInfo
unless your Qt build also has the debug libraries. After each build,
windeployqt copies the Qt DLLs next to the exe (turn off with -DORBIT3D_DEPLOY=OFF).

## Run

    orbit3dviewer [--port <udp port>] [--textures <dir>]

then start the simulation with telemetry to that port (default 5005):

    build\cse --udp 127.0.0.1:5005

`--port 0` turns UDP off. Only one program gets the datagrams on a port, so close
udp_monitor (or give it another port) while the viewer runs.

Textures are read from `--textures`, else `textures\` next to the exe, else
this folder's `textures\`. Needs about 0.7 GB of GPU memory with the 8k maps.

Controls: left drag rotates, the wheel zooms, F toggles following the CubeSat,
C clears the trail, Space spins the Earth (demo, before telemetry arrives),
R resets the view.

The overlay shows the packet count, packets lost (gaps in seq), the packet rate,
and t, altitude, latitude, longitude, speed and ERA from the last packet. The
trail is cleared when cse restarts (seq or t going back). The Sun direction is
fixed for now, because the packet doesn't carry it.

## Frames

World = ECI (inertial frame I), unit = Earth radius (6378.137 km), Z = North.
The Earth is drawn in its Earth-fixed frame rotated about Z by the Earth
rotation angle (ERA, Greenwich from X_I), as in telemetry v2.

## Files

- `src/sphere.*`: UV sphere mesh (Earth-fixed, equirectangular UVs)
- `src/earthview.*`: OpenGL widget: stars, Earth, clouds, atmosphere, trail, camera
- `src/udpreceiver.*`: background thread that receives and checks telemetry packets
- `shaders/`: GLSL 330 shaders (embedded as Qt resources)
- `textures/`: Solar System Scope 8k maps, CC BY 4.0 (see textures/CREDITS.md)
