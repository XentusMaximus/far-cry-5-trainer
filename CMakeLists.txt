cmake_minimum_required(VERSION 3.20)
project(FarCry5Trainer LANGUAGES C CXX)

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Far Cry 5 is a 64-bit Windows game, so build this for Windows x64")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 _CRT_SECURE_NO_WARNINGS)
if(MINGW)
  add_link_options(-static -s)
endif()

set(IMGUI third_party/imgui)
set(MINHOOK third_party/minhook)

set(TRAINER
  src/dllmain.cpp
  src/game/capture.cpp src/game/dxbc.cpp src/game/fade.cpp src/game/log.cpp src/game/shaders.cpp
  src/menu/configs.cpp src/menu/crosshair.cpp src/menu/drawing.cpp src/menu/hitmarker.cpp src/menu/input.cpp src/menu/menu.cpp src/menu/preview.cpp src/menu/widgets.cpp
  src/cheats/camo.cpp src/cheats/cheats.cpp src/cheats/labels.cpp src/cheats/visuals.cpp
  ${IMGUI}/imgui.cpp ${IMGUI}/imgui_draw.cpp ${IMGUI}/imgui_tables.cpp ${IMGUI}/imgui_widgets.cpp
  ${IMGUI}/backends/imgui_impl_dx11.cpp ${IMGUI}/backends/imgui_impl_win32.cpp
  ${MINHOOK}/src/buffer.c ${MINHOOK}/src/hook.c ${MINHOOK}/src/trampoline.c ${MINHOOK}/src/hde/hde64.c)
# What reads and changes the game itself
set(INGAME
  src/game/entities.cpp src/game/hidden.cpp src/game/memory.cpp src/game/names.cpp
  src/cheats/aim.cpp src/cheats/bob.cpp src/cheats/classics.cpp src/cheats/damage.cpp src/cheats/grip.cpp src/cheats/moves.cpp src/cheats/projectiles.cpp src/cheats/reticle.cpp src/cheats/spin.cpp src/cheats/throws.cpp src/cheats/tracers.cpp src/cheats/view.cpp src/cheats/weapons.cpp)
add_library(FarCry5Trainer SHARED ${TRAINER} ${INGAME})
# The same trainer with made-up people, for the stand-in
add_library(FarCry5TrainerTest SHARED EXCLUDE_FROM_ALL ${TRAINER} tests/fake_entities.cpp)
target_compile_definitions(FarCry5TrainerTest PRIVATE FEW_IMAGES)
foreach(t FarCry5Trainer FarCry5TrainerTest)
  target_include_directories(${t} PRIVATE src ${IMGUI} ${MINHOOK}/include)
  target_link_libraries(${t} PRIVATE d3d11 dxgi d3dcompiler dwmapi gdi32 user32 psapi shell32)
  set_target_properties(${t} PROPERTIES PREFIX "")
endforeach()

add_executable(FarCry5Loader src/game/loader.cpp)
target_link_libraries(FarCry5Loader PRIVATE shell32)

# The stand-in for winmm.dll, which lets the game load the trainer by itself. Its forwarding is GCC assembly.
if(MINGW)
  add_library(winmm SHARED src/game/proxy.cpp src/game/winmm.def)
  set_target_properties(winmm PROPERTIES PREFIX "" IMPORT_PREFIX "proxy_")
endif()

add_executable(dx11_app EXCLUDE_FROM_ALL tests/dx11_app.cpp)
target_link_libraries(dx11_app PRIVATE d3d11 dxgi d3dcompiler user32)

add_executable(dxbc_test EXCLUDE_FROM_ALL tests/dxbc_test.cpp src/game/dxbc.cpp)
target_link_libraries(dxbc_test PRIVATE d3dcompiler)

add_executable(patch_test EXCLUDE_FROM_ALL tests/patch_test.cpp src/game/dxbc.cpp)
target_link_libraries(patch_test PRIVATE d3dcompiler)

add_executable(entities_test EXCLUDE_FROM_ALL tests/entities_test.cpp src/game/log.cpp)
target_include_directories(entities_test PRIVATE src)
target_link_libraries(entities_test PRIVATE psapi)

add_executable(configs_test EXCLUDE_FROM_ALL tests/configs_test.cpp src/game/dxbc.cpp src/game/fade.cpp src/game/log.cpp src/game/shaders.cpp src/menu/configs.cpp)
target_include_directories(configs_test PRIVATE src ${IMGUI})
target_link_libraries(configs_test PRIVATE d3d11 shell32)
