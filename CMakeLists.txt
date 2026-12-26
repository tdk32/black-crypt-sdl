cmake_minimum_required(VERSION 3.24)
project(black_crypt_sdl LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(MSVC)
  add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/W4> $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
endif()

option(BC_BUILD_GAME "Spiel mit SDL3 bauen" ON)

# Spiellogik und Datenformate: ohne SDL, damit sie automatisch testbar bleiben
add_library(bc_core STATIC src/formats/adf.cpp src/formats/ehb.cpp src/formats/fullscreen.cpp
    src/formats/graphics.cpp src/formats/hunk.cpp src/core/party.cpp src/core/creation.cpp src/core/music.cpp src/core/show.cpp src/core/canvas.cpp src/core/viewport.cpp
    src/core/screen.cpp src/core/transitions.cpp src/core/automap.cpp src/core/wizard_map.cpp src/core/panels.cpp src/core/colors.cpp src/core/messages.cpp src/core/menu.cpp
    src/core/random.cpp src/core/game_state.cpp src/core/events.cpp src/core/objects.cpp src/core/tick.cpp
    src/core/mapstore.cpp src/core/savegame.cpp src/core/actions.cpp src/core/characters.cpp src/core/controls.cpp src/core/controls_items.cpp src/core/controls_texts.cpp src/core/controls_map.cpp src/core/controls_camp.cpp src/core/controls_magic.cpp src/core/items.cpp src/core/monsters.cpp src/core/monster_ai.cpp src/core/combat.cpp src/core/spells.cpp src/core/sound.cpp src/core/mixer.cpp)
target_include_directories(bc_core PUBLIC src)

if(BC_BUILD_GAME)
  include(FetchContent)
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  FetchContent_Declare(SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG release-3.4.22
    GIT_SHALLOW TRUE
    FIND_PACKAGE_ARGS NAMES SDL3)
  FetchContent_MakeAvailable(SDL3)
  add_executable(black-crypt src/platform/main.cpp src/platform/window.cpp src/platform/game_files.cpp src/platform/settings.cpp src/platform/shell.cpp src/platform/game.cpp src/platform/audio.cpp)
  target_link_libraries(black-crypt PRIVATE bc_core SDL3::SDL3)
  # Fertiges SDL kommt als DLL und muss neben dem Spiel liegen; statisch gebaut ist nichts zu tun
  if(WIN32 AND TARGET SDL3::SDL3-shared)
    add_custom_command(TARGET black-crypt POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
      $<TARGET_FILE:SDL3::SDL3-shared> $<TARGET_FILE_DIR:black-crypt>)
  endif()
endif()

enable_testing()
add_executable(bc_tests tests/test_formats.cpp)
target_link_libraries(bc_tests PRIVATE bc_core)
add_test(NAME formats COMMAND bc_tests)

# Prueft die echten Spieldateien; wird uebersprungen, wenn sie fehlen
add_executable(bc_original_tests tests/test_original.cpp)
target_link_libraries(bc_original_tests PRIVATE bc_core)
add_test(NAME original COMMAND bc_original_tests "${CMAKE_SOURCE_DIR}/original/amiga" "${CMAKE_SOURCE_DIR}/original/adf")
set_tests_properties(original PROPERTIES SKIP_RETURN_CODE 77)

# Pruefspieler: geht durch alle Karten, siehe re/notes/durchspielen.md
add_executable(bc_playthrough tests/playthrough.cpp tests/outfit.cpp)
target_link_libraries(bc_playthrough PRIVATE bc_core)
# Aufgezeichnete Partie durch alle Karten; die Zustaende sind mit tools/verify_playthrough.py am Original geprueft
add_test(NAME orakel_playthrough COMMAND bc_playthrough "${CMAKE_SOURCE_DIR}/original/amiga" --check
         --from "${CMAKE_SOURCE_DIR}/re/captures/playthrough/tape" --states "${CMAKE_SOURCE_DIR}/re/captures/playthrough/states")
set_tests_properties(orakel_playthrough PROPERTIES SKIP_RETURN_CODE 77)

# Klang in eine Datei rechnen, fuer tools/compare_sound.py
add_executable(bc_sound_dump tests/sound_dump.cpp)
target_link_libraries(bc_sound_dump PRIVATE bc_core)

# Zeichenaufwand einer Ansicht, fuer tools/measure_draw.py
add_executable(bc_draw_work tests/draw_work.cpp)
target_link_libraries(bc_draw_work PRIVATE bc_core)

# Vergleich mit den Originalroutinen; wird uebersprungen, solange tools/oracle.py nicht gelaufen ist
add_executable(bc_oracle_tests tests/test_oracle.cpp)
target_link_libraries(bc_oracle_tests PRIVATE bc_core)
foreach(part random events tick saves menus sound creation show panels01 panels02 panels03 panels04 panels05 panels06 effects04 effects05 effects08 effects13
    clicks01 clicks02 clicks03 clicks04 clicks05 clicks06 clicks07 clicks08 clicks09 clicks10 clicks11 clicks12 clicks13
    views01 views02 views03 views04 views05 views06 views07 views08 views09
    views10 views11 views12 views13 rules01 rules02 rules03 rules04 rules05 rules06 rules07 rules08 rules09 rules10
    rules11 rules12 rules13 play01 play02 play03 play04 play05 play06 play07 play08 play09 play10 play11 play12 play13
    magic01 magic02 magic03 magic04 magic05 magic06 magic07 magic08 magic09 magic10 magic11 magic12 magic13
    fight01 fight02 fight03 fight04 fight05 fight06 fight07 fight08 fight09 fight10 fight11 fight12 fight13)
  add_test(NAME orakel_${part} COMMAND bc_oracle_tests "${CMAKE_SOURCE_DIR}/re/captures/oracle"
           "${CMAKE_SOURCE_DIR}/original/amiga" ${part})
  set_tests_properties(orakel_${part} PROPERTIES SKIP_RETURN_CODE 77)
endforeach()
