cmake_minimum_required(VERSION 3.20)
project(alisa3 VERSION 1.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug)
endif()

# SDL 3: the system's copy if there is one. Without it (many Linux
# distributions don't package SDL 3 yet) it is downloaded and built with the
# game, the same release the Windows build uses. -DALISA3_FETCH_SDL=OFF
# turns the download off; -DALISA3_FETCH_SDL=FORCE always uses it.
set(ALISA3_FETCH_SDL ON CACHE STRING "Download SDL 3 when it is not installed (ON, OFF or FORCE)")
if(NOT ALISA3_FETCH_SDL STREQUAL "FORCE")
    find_package(SDL3 CONFIG QUIET)
endif()
if(NOT SDL3_FOUND)
    if(ALISA3_FETCH_SDL STREQUAL "OFF")
        message(FATAL_ERROR "SDL 3 not found. Install it (see README), or configure with -DALISA3_FETCH_SDL=ON.")
    endif()
    message(STATUS "SDL 3 not installed: downloading and building release-3.4.20 with the game")
    include(FetchContent)
    FetchContent_Declare(SDL3
        GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
        GIT_TAG        release-3.4.20
        GIT_SHALLOW    TRUE)
    set(SDL_SHARED ON CACHE BOOL "" FORCE)
    set(SDL_STATIC OFF CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(SDL3)
    # find the downloaded libSDL3 next to the executable
    set(CMAKE_BUILD_RPATH "$ORIGIN")
    set(CMAKE_INSTALL_RPATH "$ORIGIN")
endif()

# Hardware layer: knows about the Mega Drive, nothing about the game.
add_library(alisa3runtime STATIC
    runtime/audio.c
    runtime/bus.c
    runtime/coro.c
    runtime/input.c
    runtime/psg.c
    runtime/rom.c
    runtime/sram.c
    runtime/vdp.c
    runtime/ym2612.c
    runtime/z80.c
)
target_include_directories(alisa3runtime PUBLIC runtime)
target_link_libraries(alisa3runtime PUBLIC SDL3::SDL3)
if(UNIX AND NOT APPLE)
    target_link_libraries(alisa3runtime PUBLIC m)   # pow, sin...: a separate library on Linux
endif()

# The port itself.
add_executable(alisa3
    src/main.c
    src/game/cutscene.c
    src/game/dialogue.c
    src/game/events.c
    src/game/events_gen3.c
    src/game/fieldview.c
    src/game/font.c
    src/game/game.c
    src/game/map.c
    src/game/laya.c
    src/game/maps.c
    src/game/marriage.c
    src/game/menu.c
    src/game/monitor.c
    src/game/darkforce.c
    src/game/store.c
    src/game/obj_world.c
    src/game/battle.c
    src/game/battle_objs.c
    src/game/battle_tech.c
    src/game/gameover.c
    src/game/nemesis.c
    src/game/obj_castle.c
    src/game/obj_chest.c
    src/game/obj_gen2.c
    src/game/obj_map.c
    src/game/obj_npc.c
    src/game/obj_opening.c
    src/game/obj_scene.c
    src/game/obj_palette.c
    src/game/objects.c
    src/game/palette.c
    src/game/party.c
    src/game/rando.c
    src/game/roster.c
    src/game/routines.c
    src/game/save.c
    src/game/scene.c
    src/game/screen_gamesel.c
    src/game/screen_intro.c
    src/game/screen_maingame.c
    src/game/screen_sega.c
    src/game/screen_title.c
    src/game/text.c
    src/game/tweaks.c
    src/game/objective.c
    src/game/window.c
    src/game/wren.c
    src/game/shuttle.c
    src/game/space.c
    src/game/sound.c
    src/game/vblank.c
    src/game/vdp_util.c
    src/ui/display.c
    src/ui/f1menu.c
    src/ui/overlay.c
    src/ui/settings.c
)
target_include_directories(alisa3 PRIVATE src src/game src/data)
target_compile_definitions(alisa3 PRIVATE ALISA3_VERSION="${PROJECT_VERSION}")
target_link_libraries(alisa3 PRIVATE alisa3runtime)
if(NOT WIN32 AND TARGET SDL3-shared)
    # a downloaded SDL: put its library next to the executable
    add_custom_command(TARGET alisa3 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:SDL3-shared> $<TARGET_SONAME_FILE:SDL3-shared> $<TARGET_FILE_DIR:alisa3>)
endif()

if(MSVC)
    target_compile_options(alisa3runtime PRIVATE /W4)
    target_compile_options(alisa3 PRIVATE /W4)
else()
    target_compile_options(alisa3runtime PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(alisa3 PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Copy SDL3's DLL next to the executable on Windows so it runs from build/.
# MSYS2's SDL3 also needs its own libiconv-2.dll: without it, Windows may
# pick up an incompatible copy from elsewhere on PATH and file names stop
# converting correctly (the ROM is then "not found").
if(WIN32)
    add_custom_command(TARGET alisa3 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:SDL3::SDL3> $<TARGET_FILE_DIR:alisa3>)
    get_target_property(_sdl_dll SDL3::SDL3 IMPORTED_LOCATION)
    if(NOT _sdl_dll)
        get_target_property(_sdl_dll SDL3::SDL3 IMPORTED_LOCATION_RELEASE)
    endif()
    if(_sdl_dll)
        get_filename_component(_sdl_dir "${_sdl_dll}" DIRECTORY)
        foreach(_dep libiconv-2.dll)
            if(EXISTS "${_sdl_dir}/${_dep}")
                add_custom_command(TARGET alisa3 POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                            "${_sdl_dir}/${_dep}" $<TARGET_FILE_DIR:alisa3>)
            endif()
        endforeach()
    endif()
endif()
