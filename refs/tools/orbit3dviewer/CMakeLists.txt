# orbit3dviewer - 3D Earth + CubeSat orbit viewer (Qt 6 / OpenGL 3.3).
#
# Windows, MSVC 2022 against Qt 6.8.0:
#   cmake -S . -B build -G "Visual Studio 17 2022" -A x64
#   cmake --build build --config Release
#   build\Release\orbit3dviewer.exe
#
# Linux (tested on WSL2 Ubuntu 24.04, system Qt 6.4.2, gcc 13):
#   sudo apt install qt6-base-dev libgl-dev     (once)
#   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build
#   ./build/orbit3dviewer
cmake_minimum_required(VERSION 3.21)
project(orbit3dviewer VERSION 0.1 LANGUAGES CXX)

if(NOT WIN32 AND NOT (UNIX AND NOT APPLE))
    message(FATAL_ERROR "orbit3dviewer supports Windows (MSVC 2022) and Linux only.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(WIN32)
    # Qt location. Override with -DQT_ROOT=... if Qt moves.
    set(QT_ROOT "C:/Qt/6.8.0" CACHE PATH "Qt 6 install prefix (folder that holds bin/ and lib/cmake/)")
    if(EXISTS "${QT_ROOT}/msvc2022_64/lib/cmake/Qt6")
        set(QT_ROOT "${QT_ROOT}/msvc2022_64")   # installer layout
    endif()
    list(APPEND CMAKE_PREFIX_PATH "${QT_ROOT}")
    set(ORBIT3D_QT_MIN 6.5)
else()
    # Linux: the distro Qt (e.g. /usr/lib/x86_64-linux-gnu/cmake/Qt6) is found
    # by default. Pass -DCMAKE_PREFIX_PATH=/path/to/Qt/6.x/gcc_64 for another one.
    # Ubuntu 24.04 ships Qt 6.4.2, which is enough for this app.
    set(ORBIT3D_QT_MIN 6.4)
endif()

# cse sources shared with the simulation harness (udp.cpp, telemetry.hpp).
set(CSE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../sim/cse" CACHE PATH "refs/sim/cse folder")
if(NOT EXISTS "${CSE_DIR}/udp.cpp")
    message(FATAL_ERROR "udp.cpp not found in CSE_DIR=${CSE_DIR}")
endif()

find_package(Qt6 ${ORBIT3D_QT_MIN} REQUIRED COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets)
qt_standard_project_setup()

qt_add_executable(orbit3dviewer
    src/main.cpp
    src/earthview.cpp
    src/earthview.hpp
    src/sphere.cpp
    src/sphere.hpp
    src/udpreceiver.cpp
    src/udpreceiver.hpp
    "${CSE_DIR}/udp.cpp"
    "${CSE_DIR}/udp.hpp"
    "${CSE_DIR}/telemetry.hpp"
)
target_include_directories(orbit3dviewer PRIVATE "${CSE_DIR}")

qt_add_resources(orbit3dviewer "shaders"
    PREFIX "/shaders"
    BASE shaders
    FILES
        shaders/earth.vert
        shaders/earth.frag
        shaders/clouds.frag
        shaders/atmosphere.frag
        shaders/stars.vert
        shaders/stars.frag
        shaders/line.vert
        shaders/line.geom
        shaders/line.frag
        shaders/solid.frag
)

target_link_libraries(orbit3dviewer PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets)
if(WIN32)
    target_link_libraries(orbit3dviewer PRIVATE ws2_32)   # Winsock (udp.cpp)
endif()

# Textures are large (~40 MB), so they are not embedded or copied: the app
# looks next to the exe first, then in this source folder (see main.cpp).
target_compile_definitions(orbit3dviewer PRIVATE
    ORBIT3D_TEXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/textures")
if(WIN32)
    target_compile_definitions(orbit3dviewer PRIVATE
        NOMINMAX WIN32_LEAN_AND_MEAN _USE_MATH_DEFINES)
endif()

if(MSVC)
    target_compile_options(orbit3dviewer PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(orbit3dviewer PRIVATE -Wall -Wextra)
endif()

if(WIN32)
    # Copy the Qt DLLs next to the exe after each build, so it runs from the build folder.
    option(ORBIT3D_DEPLOY "Run windeployqt after each build" ON)
    find_program(WINDEPLOYQT_EXE windeployqt HINTS "${QT_ROOT}/bin")
    if(ORBIT3D_DEPLOY AND WINDEPLOYQT_EXE)
        add_custom_command(TARGET orbit3dviewer POST_BUILD
            COMMAND "${WINDEPLOYQT_EXE}" --no-translations --no-compiler-runtime
                    "$<TARGET_FILE:orbit3dviewer>"
            COMMENT "windeployqt orbit3dviewer")
    elseif(ORBIT3D_DEPLOY)
        message(WARNING "windeployqt not found in ${QT_ROOT}/bin: add ${QT_ROOT}/bin to PATH to run the exe.")
    endif()
endif()

# Linux: nothing to deploy, the system Qt libraries are found at run time.
# Under WSL2 the window opens through WSLg (or an X server such as GWSL):
# if it does not show, check that DISPLAY is set.
