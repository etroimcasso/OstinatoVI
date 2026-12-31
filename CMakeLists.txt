cmake_minimum_required(VERSION 3.28)

# ---------------------------------------------------------------------------
# Release by default: a shipped artifact is never left in the toolchain's empty
# build-type state. Set before project() so it takes on single-config generators.
# ---------------------------------------------------------------------------
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING
        "Build type (Release by default)" FORCE)
    message(STATUS "ostinato-vi: CMAKE_BUILD_TYPE defaulted to Release.")
endif()

project(ostinato-vi
    VERSION 0.0.1
    DESCRIPTION "Final Fantasy VI — modern C++ port on the Polyrhythm engine"
    LANGUAGES CXX)

# ---------------------------------------------------------------------------
# Compiler floor (C++20; matches the engine's stated minimums). A too-old
# compiler fails at configure with a clear message, not mid-build.
# ---------------------------------------------------------------------------
set(_ostinato_id  "${CMAKE_CXX_COMPILER_ID}")
set(_ostinato_ver "${CMAKE_CXX_COMPILER_VERSION}")
if(_ostinato_id STREQUAL "GNU" AND _ostinato_ver VERSION_LESS 13)
    message(FATAL_ERROR "ostinato-vi requires GCC 13+ (found ${_ostinato_ver}).")
elseif(_ostinato_id STREQUAL "Clang" AND _ostinato_ver VERSION_LESS 16)
    message(FATAL_ERROR "ostinato-vi requires Clang 16+ (found ${_ostinato_ver}).")
elseif(_ostinato_id STREQUAL "AppleClang" AND _ostinato_ver VERSION_LESS 15)
    message(FATAL_ERROR "ostinato-vi requires AppleClang 15+ / Xcode 15+ (found ${_ostinato_ver}).")
elseif(_ostinato_id STREQUAL "MSVC" AND _ostinato_ver VERSION_LESS 19.38)
    message(FATAL_ERROR "ostinato-vi requires MSVC 19.38+ / VS 2022 17.8+ (found ${_ostinato_ver}).")
endif()

enable_testing()

# ---------------------------------------------------------------------------
# The Polyrhythm engine, consumed as a source subproject. Its own tests/examples
# default OFF when it is not the top-level project, so nothing extra is fetched.
# ---------------------------------------------------------------------------
add_subdirectory(engine)

# ---------------------------------------------------------------------------
# Warning flags — applied PRIVATE to port targets only. The engine builds under
# its own warning regime. No -Werror yet.
# ---------------------------------------------------------------------------
if(MSVC)
    set(_ostinato_warn /W4)
else()
    set(_ostinato_warn -Wall -Wextra -Wpedantic)
endif()

# The port's library and the cartridge's link each other, so CMake names both twice on a link line, which GNU ld
# needs. Apple's linker resolves archives in any order and notes the second naming; the note is left out.
if(APPLE)
    add_link_options(LINKER:-no_warn_duplicate_libraries)
endif()

# ---------------------------------------------------------------------------
# Port library: all port code lives here so the binary and the tests build
# against it without duplicating a main(). Links the engine PUBLIC so both
# consumers see retropp:: transitively.
# ---------------------------------------------------------------------------
add_library(ostinato-vi-lib STATIC
    src/ostinato.cpp
    src/assets/asset_root.cpp
    src/assets/cartridge.cpp
    src/assets/cartridge_routines.cpp
    src/assets/first_start.cpp
    src/assets/rom_reader.cpp
    src/assets/tile_planes.cpp
    src/battle/action_queue.cpp
    src/battle/actions.cpp
    src/battle/ai.cpp
    src/battle/ai_conditions.cpp
    src/battle/ai_targets.cpp
    src/battle/attack.cpp
    src/battle/attacker_effects.cpp
    src/battle/automatic_actions.cpp
    src/battle/battle_clock.cpp
    src/battle/battle_end.cpp
    src/battle/battle_hooks.cpp
    src/battle/battle_inventory.cpp
    src/battle/battle_layout.cpp
    src/battle/battle_loop.cpp
    src/battle/battle_rng.cpp
    src/battle/battle_script.cpp
    src/battle/battle_sim.cpp
    src/battle/battle_start.cpp
    src/battle/command_executor.cpp
    src/battle/command_menu.cpp
    src/battle/commands.cpp
    src/battle/damage.cpp
    src/battle/first_slot_sheet_tiles.cpp
    src/battle/item_attack.cpp
    src/battle/item_menu_writes.cpp
    src/battle/items_obtained.cpp
    src/battle/leveling.cpp
    src/battle/links.cpp
    src/battle/max_boost.cpp
    src/battle/morph.cpp
    src/battle/party_looks.cpp
    src/battle/party_setup.cpp
    src/battle/past_a_table.cpp
    src/battle/past_the_records.cpp
    src/battle/player_intake.cpp
    src/battle/presentation.cpp
    src/battle/record_index.cpp
    src/battle/rewards.cpp
    src/battle/shown_battle.cpp
    src/battle/spell_learning.cpp
    src/battle/spell_lists.cpp
    src/battle/status.cpp
    src/battle/system_commands.cpp
    src/battle/target_effects.cpp
    src/battle/targeting.cpp
    src/data/ai_scripts.cpp
    src/data/attack_animations.cpp
    src/data/attack_properties.cpp
    src/data/battle_commands.cpp
    src/data/battle_magic_points.cpp
    src/data/battle_tables.cpp
    src/data/blitz_codes.cpp
    src/data/character.cpp
    src/data/dance_properties.cpp
    src/data/esper_properties.cpp
    src/data/colosseum_wagers.cpp
    src/data/encounters.cpp
    src/data/event_triggers.cpp
    src/data/formations.cpp
    src/data/item_properties.cpp
    src/data/level_up.cpp
    src/data/map_animations.cpp
    src/data/map_properties.cpp
    src/data/map_triggers.cpp
    src/data/menu_orders.cpp
    src/data/metamorph.cpp
    src/data/monster_align.cpp
    src/data/monster_sprites.cpp
    src/data/monster_attacks.cpp
    src/data/monster_items.cpp
    src/data/monster_properties.cpp
    src/data/monster_special_anim.cpp
    src/data/npc_properties.cpp
    src/data/rng_table.cpp
    src/data/rom_regions.cpp
    src/data/shop_properties.cpp
    src/data/text_codec.cpp
    src/data/text_corpus.cpp
    src/data/text_metadata.cpp
    src/data/text_offsets.cpp
    src/data/train_ride.cpp
    src/data/trig_tables.cpp
    src/data/world_anim.cpp
    src/data/world_cutscenes.cpp
    src/data/battle_backgrounds.cpp
    src/data/battle_background_art.cpp
    src/data/battle_gfx_tables.cpp
    src/data/char_ai.cpp
    src/data/character_battle_sheet.cpp
    src/data/damage_numerals.cpp
    src/data/monster_image.cpp
    src/data/world_map.cpp
    src/data/world_tiles.cpp
    src/game/character_record.cpp
    src/game/configuration.cpp
    src/game/spell_progress_place.cpp
    src/render/battle/battle_background.cpp
    src/render/battle/battle_message.cpp
    src/render/battle/battle_placement.cpp
    src/render/battle/character_sprite.cpp
    src/render/battle/damage_numbers.cpp
    src/render/battle/hud_text.cpp
    src/render/battle/hud_windows.cpp
    src/render/battle/menu_window.cpp
    src/render/battle/monster_death_fade.cpp
    src/render/battle/monster_name_list.cpp
    src/render/battle/monster_sprite.cpp
    src/render/battle/party_status.cpp
    src/render/color_gradient.cpp
    src/render/screen_border.cpp
    src/render/sprite_layer.cpp
    src/render/tile_layer.cpp
    src/render/text/dialog_cursor.cpp
    src/render/text/dialog_text.cpp
    src/render/text/dialog_wipe.cpp
    src/render/text/glyph.cpp
    src/render/text/map_title.cpp
    src/render/window/dialog_window.cpp
    src/render/window/window_clip.cpp
    src/render/window/window_shading.cpp
    src/render/window/window_squash.cpp
    src/text/dialog.cpp
    src/text/dialog_window.cpp
    src/text/font.cpp
    src/text/small_font.cpp
    src/text/window_art.cpp)
# src/ is on the public include path for the data-layer headers
# ("data/character.h", "data/rng_table.h") consumed by the tests.
target_include_directories(ostinato-vi-lib PUBLIC include src)
target_compile_features(ostinato-vi-lib PUBLIC cxx_std_20)
target_compile_options(ostinato-vi-lib PRIVATE ${_ostinato_warn})
target_link_libraries(ostinato-vi-lib PUBLIC retropp::engine ostinato-cartridge)

# The cartridge's battle program as the game knows it: the cells it reads and writes, the addresses of its
# routines, the machine hosting the cartridge with its routines bound and its escapes, a battle run on the
# field's stack, the frame its interrupt pushes, the graphics program's answers and frames for a battle run on
# it, where its monster scripts' steps lie, a battle's state laid into its cells, and what a battle leaves there
# read back, its scripts among it. It reads the port's
# battle state, and the port's library links it, so each links the other; both are static.
add_library(ostinato-cartridge STATIC
    src/cartridge/battle.cpp
    src/cartridge/battle_run.cpp
    src/cartridge/battle_first_step.cpp
    src/cartridge/battle_opening.cpp
    src/cartridge/battle_scripts.cpp
    src/cartridge/frame/field_stack.cpp
    src/cartridge/frame/interrupt_frame.cpp
    src/cartridge/machine.cpp
    src/cartridge/machine_cells.cpp
    src/cartridge/past_a_table.cpp
    src/cartridge/cells/cell_writers.cpp
    src/cartridge/cells/landing_reads.cpp
    src/cartridge/read/looks.cpp
    src/cartridge/read/params.cpp
    src/cartridge/read/past_the_records.cpp
    src/cartridge/read/monster_names.cpp
    src/cartridge/read/records.cpp
    src/cartridge/read/requests.cpp
    src/cartridge/read/script.cpp
    src/cartridge/read/script_attack.cpp
    src/cartridge/read/script_monsters.cpp
    src/cartridge/read/script_party.cpp
    src/cartridge/read/script_text.cpp
    src/cartridge/read/shown_battle.cpp
    src/cartridge/read/shown_party.cpp
    src/cartridge/read/write_back.cpp
    src/cartridge/lay/attack.cpp
    src/cartridge/lay/ai_commands.cpp
    src/cartridge/lay/ai_run.cpp
    src/cartridge/lay/ai_targets.cpp
    src/cartridge/lay/attacker_effects.cpp
    src/cartridge/lay/battle_state.cpp
    src/cartridge/lay/bytes.cpp
    src/cartridge/lay/damage.cpp
    src/cartridge/lay/ending.cpp
    src/cartridge/lay/party.cpp
    src/cartridge/lay/past_the_records.cpp
    src/cartridge/lay/rewards.cpp
    src/cartridge/lay/script_places.cpp
    src/cartridge/lay/start.cpp
    src/cartridge/lay/state_actions.cpp
    src/cartridge/lay/state_battle.cpp
    src/cartridge/lay/state_battlers.cpp
    src/cartridge/lay/state_layer.cpp
    src/cartridge/lay/state_menus.cpp
    src/cartridge/lay/status.cpp
    src/cartridge/lay/target_effects.cpp)
target_include_directories(ostinato-cartridge PUBLIC include src)
target_compile_features(ostinato-cartridge PUBLIC cxx_std_20)
target_compile_options(ostinato-cartridge PRIVATE ${_ostinato_warn})
target_link_libraries(ostinato-cartridge PUBLIC retropp::engine ostinato-vi-lib)

# ---------------------------------------------------------------------------
# The game binary: publishes its identity, installs a cartridge (--install-rom, or the first-start
# flow), prints the port name and engine version and exits.
# ---------------------------------------------------------------------------
add_executable(ostinato-vi src/main.cpp)
target_compile_features(ostinato-vi PRIVATE cxx_std_20)
target_compile_options(ostinato-vi PRIVATE ${_ostinato_warn})
target_link_libraries(ostinato-vi PRIVATE ostinato-vi-lib)
# A binary still sitting inside the checkout reads and writes the cartridge there instead of the
# per-user directory. Baked on the game target only: a test binary has no asset root of its own.
target_compile_definitions(ostinato-vi PRIVATE
    OSTINATO_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")

# Lean shipped binary: dead-strip unreferenced code at link, strip symbols on Release.
if(APPLE)
    target_link_options(ostinato-vi PRIVATE -Wl,-dead_strip)
elseif(_ostinato_id MATCHES "GNU|Clang")
    target_compile_options(ostinato-vi PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(ostinato-vi PRIVATE -Wl,--gc-sections)
elseif(MSVC)
    target_compile_options(ostinato-vi PRIVATE /Gy)
    target_link_options(ostinato-vi PRIVATE /OPT:REF /OPT:ICF)
endif()

if(NOT MSVC AND CMAKE_BUILD_TYPE STREQUAL "Release")
    add_custom_command(TARGET ostinato-vi POST_BUILD
        COMMAND "${CMAKE_STRIP}" -x "$<TARGET_FILE:ostinato-vi>"
        COMMENT "ostinato-vi: stripping symbols from the Release binary"
        VERBATIM)
endif()

# ---------------------------------------------------------------------------
# Developer previews: one small program per piece of the picture, each showing it running on the
# installed cartridge, in a window or captured to files. Tools, not the game — nothing here ships, and each reads the
# cartridge the same way the game does.
# ---------------------------------------------------------------------------

# ostinato-preview-dialog <index>: one field dialog message, typed by the text engine.
add_executable(ostinato-preview-dialog
    tools/previews/dialog/main.cpp
    tools/previews/dialog/dialog_preview.cpp)
target_compile_features(ostinato-preview-dialog PRIVATE cxx_std_20)
target_compile_options(ostinato-preview-dialog PRIVATE ${_ostinato_warn})
target_link_libraries(ostinato-preview-dialog PRIVATE ostinato-vi-lib)
target_compile_definitions(ostinato-preview-dialog PRIVATE
    OSTINATO_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")

# ostinato-preview-battle <formation>...: each battle fought to its end by a scripted player — the
# background, the monsters, the party, the windows, the numerals and the messages — from the
# installed cartridge.
add_executable(ostinato-preview-battle
    tools/previews/battle/main.cpp
    tools/previews/battle/battle_preview.cpp)
target_compile_features(ostinato-preview-battle PRIVATE cxx_std_20)
target_compile_options(ostinato-preview-battle PRIVATE ${_ostinato_warn})
target_link_libraries(ostinato-preview-battle PRIVATE ostinato-vi-lib)
target_compile_definitions(ostinato-preview-battle PRIVATE
    OSTINATO_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")

# ostinato-frames <rom> <directory> [--record frames|durations|both] [--battles] [--gameloaded]
# [--fieldmenu]: the cartridge run on the engine's SNES machine, driven from the pad, recording its
# frames 1:1, the spans' durations, or both, between the moments the named triggers mark — a battle,
# a saved game's load, the field's menu — the reference the previews are measured against.
add_executable(ostinato-frames tools/frames/main.cpp)
target_compile_features(ostinato-frames PRIVATE cxx_std_20)
target_compile_options(ostinato-frames PRIVATE ${_ostinato_warn})
target_link_libraries(ostinato-frames PRIVATE retropp::engine)

# The damage oracle's port side: the scenarios the oracle runs, the port's answer to each, the
# comparisons, the seeded draws, the reports and the trace's parsers. Nothing in it names the
# engine's machine, so it builds without one. Its include root is tools/damage-trace/src.
add_library(ostinato-battle-scenarios STATIC
    tools/damage-trace/src/scenarios/ai/ai_commands.cpp
    tools/damage-trace/src/scenarios/ai/ai_run.cpp
    tools/damage-trace/src/scenarios/ai/ai_targets.cpp
    tools/damage-trace/src/scenarios/ai/own_actions.cpp
    tools/damage-trace/src/scenarios/battle/battle_cells.cpp
    tools/damage-trace/src/scenarios/battle/battle_draw.cpp
    tools/damage-trace/src/scenarios/battle/cells_not_compared.cpp
    tools/damage-trace/src/scenarios/battle/commands.cpp
    tools/damage-trace/src/scenarios/battle/stance.cpp
    tools/damage-trace/src/scenarios/battle/equipment_change.cpp
    tools/damage-trace/src/scenarios/battle/intake.cpp
    tools/damage-trace/src/scenarios/battle/played.cpp
    tools/damage-trace/src/scenarios/battle/presentation_model.cpp
    tools/damage-trace/src/scenarios/battle/recording.cpp
    tools/damage-trace/src/scenarios/battle/records.cpp
    tools/damage-trace/src/scenarios/battle/script_shown.cpp
    tools/damage-trace/src/scenarios/battle/start.cpp
    tools/damage-trace/src/scenarios/battle/start_draw.cpp
    tools/damage-trace/src/scenarios/battle/whole_battle.cpp
    tools/damage-trace/src/scenarios/common/draws.cpp
    tools/damage-trace/src/scenarios/common/report_text.cpp
    tools/damage-trace/src/scenarios/damage/attack.cpp
    tools/damage-trace/src/scenarios/damage/cover.cpp
    tools/damage-trace/src/scenarios/damage/damage.cpp
    tools/damage-trace/src/scenarios/ending/ending.cpp
    tools/damage-trace/src/scenarios/ending/records.cpp
    tools/damage-trace/src/scenarios/ending/rewards.cpp
    tools/damage-trace/src/scenarios/status/attacker_effects.cpp
    tools/damage-trace/src/scenarios/status/status.cpp
    tools/damage-trace/src/scenarios/status/target_effects.cpp
    tools/damage-trace/src/trace/trace_parse.cpp
    tools/damage-trace/src/trace/whole_parse.cpp)
target_compile_features(ostinato-battle-scenarios PUBLIC cxx_std_20)
target_compile_options(ostinato-battle-scenarios PRIVATE ${_ostinato_warn})
# The AI's scenarios turn a script's steps into the bytes the cartridge reads with the tests' encoder.
target_include_directories(ostinato-battle-scenarios
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/tools/damage-trace/src
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-battle-scenarios PUBLIC ostinato-vi-lib)

# The damage oracle's cartridge side: DamageOracle, which hosts the cartridge on the engine's SNES
# machine and runs its battle routines over a scenario, the trace of those routines as the game runs
# them, and a machine's state written and restored.
add_library(ostinato-damage-oracle STATIC
    tools/damage-trace/src/machine/machine_state.cpp
    tools/damage-trace/src/oracle/ai/ai_commands.cpp
    tools/damage-trace/src/oracle/ai/ai_replay.cpp
    tools/damage-trace/src/oracle/ai/ai_run.cpp
    tools/damage-trace/src/oracle/ai/ai_targets.cpp
    tools/damage-trace/src/oracle/ai/own_actions.cpp
    tools/damage-trace/src/oracle/battle/battle_check.cpp
    tools/damage-trace/src/oracle/battle/battle_state.cpp
    tools/damage-trace/src/oracle/battle/commands.cpp
    tools/damage-trace/src/oracle/battle/stance.cpp
    tools/damage-trace/src/oracle/battle/equipment_change.cpp
    tools/damage-trace/src/oracle/battle/field_stack.cpp
    tools/damage-trace/src/oracle/battle/looks.cpp
    tools/damage-trace/src/oracle/battle/measured_start.cpp
    tools/damage-trace/src/oracle/battle/shown_party.cpp
    tools/damage-trace/src/oracle/battle/past_the_records.cpp
    tools/damage-trace/src/oracle/battle/recording.cpp
    tools/damage-trace/src/oracle/battle/intake.cpp
    tools/damage-trace/src/oracle/battle/start.cpp
    tools/damage-trace/src/oracle/battle/start_check.cpp
    tools/damage-trace/src/oracle/battle/whole_battle.cpp
    tools/damage-trace/src/oracle/cell_access.cpp
    tools/damage-trace/src/oracle/damage/attack.cpp
    tools/damage-trace/src/oracle/damage/cover.cpp
    tools/damage-trace/src/oracle/damage/damage.cpp
    tools/damage-trace/src/oracle/ending/ending.cpp
    tools/damage-trace/src/oracle/ending/records.cpp
    tools/damage-trace/src/oracle/ending/rewards.cpp
    tools/damage-trace/src/oracle/lay_forwards.cpp
    tools/damage-trace/src/oracle/machine.cpp
    tools/damage-trace/src/oracle/replay.cpp
    tools/damage-trace/src/oracle/status/attacker_effects.cpp
    tools/damage-trace/src/oracle/status/effects_replay.cpp
    tools/damage-trace/src/oracle/status/status.cpp
    tools/damage-trace/src/oracle/status/target_effects.cpp
    tools/damage-trace/src/trace/trace_log.cpp)
target_compile_features(ostinato-damage-oracle PUBLIC cxx_std_20)
target_compile_options(ostinato-damage-oracle PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-damage-oracle PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
# The input scripts the measured battles' starts are played by (oracle/battle/measured_start.h).
target_compile_definitions(ostinato-damage-oracle
    PRIVATE OSTINATO_DAMAGE_TRACE_INPUTS="${CMAKE_CURRENT_SOURCE_DIR}/tools/damage-trace/inputs")
target_link_libraries(ostinato-damage-oracle PUBLIC ostinato-battle-scenarios)

# ostinato-damage-trace: the cartridge run on the engine's SNES machine with escapes and watches on its
# battle routines — damage, statuses, special effects, espers, AI and a battle's end — logging every
# call as the game is played; the same with no window; a scripted run to a battle; or those routines
# isolated and run over seeded scenarios and recordings against the port. Its README lists every
# mode.
add_executable(ostinato-damage-trace
    tools/damage-trace/src/tool/animation_log.cpp
    tools/damage-trace/src/tool/cell_log.cpp
    tools/damage-trace/src/tool/check.cpp
    tools/damage-trace/src/tool/main.cpp
    tools/damage-trace/src/tool/pictures.cpp
    tools/damage-trace/src/tool/seam_log.cpp
    tools/damage-trace/src/tool/starting_state.cpp
    tools/damage-trace/src/tool/whole_log.cpp)
target_compile_features(ostinato-damage-trace PRIVATE cxx_std_20)
target_compile_options(ostinato-damage-trace PRIVATE ${_ostinato_warn})
target_link_libraries(ostinato-damage-trace PRIVATE ostinato-damage-oracle)

# ---------------------------------------------------------------------------
# Tests: GoogleTest (fetched — the engine does not provide it to consumers).
#
# The battle binaries that link ostinato-damage-oracle hold two kinds of test: hand checks under
# tests/, which ask the cartridge beside the port, and tests under tests/oracle/, which ask only the
# cartridge. Every build builds both; OSTINATO_CARTRIDGE_CHECKS chooses, when the tests run, how much
# of the cartridge a run asks (tests/with_cartridge.h).
# ---------------------------------------------------------------------------
include(FetchContent)
set(gtest_force_shared_crt ON  CACHE BOOL "" FORCE)  # match MSVC runtime
set(INSTALL_GTEST          OFF CACHE BOOL "" FORCE)  # no install pollution
FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        v1.17.0)
FetchContent_MakeAvailable(googletest)

add_executable(ostinato-vi-tests tests/test_smoke.cpp)
target_compile_features(ostinato-vi-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-tests PRIVATE ${_ostinato_warn})
target_link_libraries(ostinato-vi-tests PRIVATE ostinato-vi-lib GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(ostinato-vi-tests)

# Foundation-data tests: the generated enum surface + the hand-written version
# axis / packed wrappers. Own test binary so the smoke baseline stays frozen.
# tests/ is on the include path for the generated fixture.
add_executable(ostinato-vi-enum-tests tests/test_enums.cpp)
target_compile_features(ostinato-vi-enum-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-enum-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-enum-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-enum-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-enum-tests)

# Data-table tests: character base stats (char_prop) + the RNG table, each
# full-corpus tested against its generated fixture. Own binary so the
# smoke and enum baselines stay frozen.
add_executable(ostinato-vi-data-tests
    tests/test_character_base.cpp
    tests/test_rng_table.cpp)
target_compile_features(ostinato-vi-data-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-data-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-data-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-data-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-data-tests)

# Spell/esper-data tests: attack properties (magic_prop EN), per-battle
# magic points, dance attacks, esper properties, and natural magic — each
# full-corpus tested against its generated fixture. Own binary so the
# smoke, enum, and data-table baselines stay frozen. (Natural magic is a
# header-only surface — two tables, no accessor — so it adds no library
# source.)
add_executable(ostinato-vi-spell-tests
    tests/test_attack_properties.cpp
    tests/test_battle_magic_points.cpp
    tests/test_dance_properties.cpp
    tests/test_esper_properties.cpp
    tests/test_natural_magic.cpp)
target_compile_features(ostinato-vi-spell-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-spell-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-spell-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-spell-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-spell-tests)

# Item-data tests: item properties (item_prop EN), shop properties
# (shop_prop), and colosseum wagers (ColosseumProp) — each full-corpus tested
# against its generated fixture. Own binary so the smoke, enum, data-table,
# and spell/esper baselines stay frozen.
add_executable(ostinato-vi-item-tests
    tests/test_colosseum_wagers.cpp
    tests/test_item_properties.cpp
    tests/test_shop_properties.cpp)
target_compile_features(ostinato-vi-item-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-item-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-item-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-item-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-item-tests)

# Monster-data tests: monster properties (monster_prop), the metamorph
# pack + rate tables, and the six satellite tables (steal/drop items, rage,
# sketch, control, special-attack animation, vertical alignment), each
# full-corpus tested against its generated fixture. Own binary so the smoke,
# enum, data-table, spell/esper, and item baselines stay frozen.
add_executable(ostinato-vi-monster-tests
    tests/test_monster_properties.cpp
    tests/test_monster_sprites.cpp
    tests/test_monster_tables.cpp)
target_compile_features(ostinato-vi-monster-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-monster-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-monster-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-monster-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-monster-tests)

# Formation-data tests: battle_monsters (formations), battle_prop (aux), and
# cond_battle (conditional substitutions) — each full-corpus tested against
# its generated fixture, plus the builder/accessor round-trips. Own binary so
# the smoke, enum, data-table, spell/esper, item, and monster baselines stay
# frozen.
add_executable(ostinato-vi-formation-tests
    tests/test_formation_data.cpp)
target_compile_features(ostinato-vi-formation-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-formation-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-formation-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-formation-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-formation-tests)

# Encounter-data tests: the field-encounter family — rand/event battle groups,
# the world/sub group-index and rate tables, and the five inline
# field/battle.asm tables — each full-corpus tested against its generated
# fixture, plus the sector/map accessors. Own binary so the smoke, enum,
# data-table, spell/esper, item, monster, and formation baselines stay frozen.
add_executable(ostinato-vi-encounter-tests
    tests/test_encounter_data.cpp)
target_compile_features(ostinato-vi-encounter-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-encounter-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-encounter-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-encounter-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-encounter-tests)

# Battle-command tests: BattleCmdProp + the command-domain satellite tables
# (membership masks, command-id lists, per-command delay/targeting-init
# mappings, and the relic/attack pair tables) — each full-corpus tested against
# its generated fixture, plus the command accessors and the GetBitPtr-order
# membership checks. Own binary so the other baselines stay frozen.
add_executable(ostinato-vi-command-tests
    tests/test_battle_commands.cpp)
target_compile_features(ostinato-vi-command-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-command-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-command-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-command-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-command-tests)

# The battle formula-support and mapping tables (probability ladders, equipment
# evade boosts, the final-battle chain, dance/background pairing, AI script
# command sizes, throw/slot outcomes, spell order) plus the character level
# progression cluster — each full-corpus tested against its generated fixture,
# including both version curves of the MP table. Own binary so the other
# baselines stay frozen.
add_executable(ostinato-vi-formula-tests
    tests/test_battle_formula_tables.cpp)
target_compile_features(ostinato-vi-formula-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-formula-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-formula-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-formula-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-formula-tests)

# Attack/animation-data tests: the btlgfx data layer — AttackAnimProp,
# AttackGfxProp, the shared weapon/monster attack-animation record,
# ItemJumpThrowAnim, ItemAnimPtrs, and MonsterOverlap — each full-corpus tested
# against its generated fixture, plus the typed-wrapper round-trips. Own binary
# so the other baselines stay frozen.
add_executable(ostinato-vi-anim-tests
    tests/test_attack_animations.cpp)
target_compile_features(ostinato-vi-anim-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-anim-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-anim-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-anim-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-anim-tests)

# Text-corpus tests: the TextClass structural metadata table + the TextCorpus
# runtime loader (the filesystem seam, the seam-free buffer path, the
# fixed-length name accessors round-tripped against the real cartridge bytes,
# and DTE expansion). The real-corpus tests read the cartridge FF6_VANILLA_ROM
# names, and fail naming the path when it cannot be read. Own binary so the
# other baselines stay frozen.
add_executable(ostinato-vi-text-tests
    tests/test_text_corpus.cpp
    tests/test_text_offsets.cpp
    tests/test_text_codec.cpp)
target_compile_features(ostinato-vi-text-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-text-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-text-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-text-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-text-tests)

# Map-metadata tests: the 415-row MapProperties record + parallax + initial-NPC
# switches (test_map_properties), and the palette / bg1-bg2 stream / bg3
# animation tables (test_map_animations). Full-corpus memcmp against the
# parser-emitted fixtures plus packed-group decode hand-traces. Own binary so the
# other baselines stay frozen.
add_executable(ostinato-vi-map-tests
    tests/test_map_properties.cpp
    tests/test_map_animations.cpp
    tests/test_map_triggers.cpp)
target_compile_features(ostinato-vi-map-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-map-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-map-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-map-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-map-tests)

# Event-data tests: the event-trigger family — per-map event triggers, their
# per-map offset table, and the per-map startup events — each full-corpus
# memcmp'd against the ROM-assembled fixture, plus the EventScriptRef round-trip,
# the per-map slice accessors, and the kEventReturnScript pin. Adds the NPC
# properties table — the 2,193 nine-byte records over their per-map offset table,
# full-corpus memcmp'd against the ROM-assembled fixture plus the three builder
# round-trips, variant discrimination, and accessor decode traces. Own binary so
# the other baselines stay frozen.
add_executable(ostinato-vi-event-tests
    tests/test_event_triggers.cpp
    tests/test_npc_properties.cpp)
target_compile_features(ostinato-vi-event-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-event-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-event-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-event-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-event-tests)

# ROM-ingestion tests: the region table and ROM identity (full-corpus against
# their generated fixtures), the cartridge route (recognition, refusal, and the
# install round-trip), and the first-start decision driven with fakes. The tests
# that need a real cartridge find one via FF6_VANILLA_ROM and fail naming the
# path when it cannot be read. Own binary so the other baselines stay frozen.
add_executable(ostinato-vi-rom-tests
    tests/test_cartridge.cpp
    tests/test_first_start.cpp
    tests/test_rom_regions.cpp)
target_compile_features(ostinato-vi-rom-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-rom-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-rom-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-rom-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-rom-tests)

# World-map data tests: the story-gated tilemap modification system (the chunk
# list and its per-world offset table), the seven vehicle event references, and
# the world sine table — each full-corpus memcmp'd against the ROM-assembled
# fixture, plus the EventBitRef / WorldTilePatchRef round-trips, the per-world
# slice accessors, and the sine/cosine angle reduction. The Magitek train ride's
# steering curves, tunnel arrangements and airship camera move, and the world
# set-piece tables, are compared to their fixtures the same way. Own binary so
# the other baselines stay frozen.
add_executable(ostinato-vi-world-tests
    tests/test_train_ride.cpp
    tests/test_world_anim.cpp
    tests/test_world_cutscenes.cpp
    tests/test_world_map.cpp
    tests/test_world_tiles.cpp)
target_compile_features(ostinato-vi-world-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-world-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-world-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-world-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-world-tests)

# Battle background tests: all 56 BattleBGProp records full-corpus memcmp'd
# against the ROM-assembled fixture, plus the packed graphics/palette slot
# decodes, the $FF-versus-0 distinction the loaders draw, and the named-builder
# round-trips. Own binary so the other baselines stay frozen.
add_executable(ostinato-vi-background-tests
    tests/test_battle_backgrounds.cpp
    tests/test_char_ai.cpp)
target_compile_features(ostinato-vi-background-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-background-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-background-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-background-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-background-tests)

# The remaining small tables: the blitz input sequences and the masks their
# inputs accept, and the battle graphics trig tables — each compared in full
# against the ROM-assembled fixture, plus the traced values, the builders and
# the formula checks. Own binary so the other baselines stay frozen.
add_executable(ostinato-vi-misc-tests
    tests/test_blitz_codes.cpp
    tests/test_game_limits.cpp
    tests/test_menu_orders.cpp
    tests/test_trig_tables.cpp)
target_compile_features(ostinato-vi-misc-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-misc-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-misc-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-misc-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-misc-tests)

# The monster AI scripts as data: every script's steps turned back into bytes and compared with the
# cartridge over the whole script block, the table against its fixture, scripts traced by hand from
# the script source, and what no script holds; and where the cartridge keeps each step, worked out of
# its pointer table. Own binary so the other baselines stay frozen.
add_executable(ostinato-vi-ai-scripts-tests
    tests/test_ai_scripts.cpp
    tests/test_script_places.cpp)
target_compile_features(ostinato-vi-ai-scripts-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-ai-scripts-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-ai-scripts-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-ai-scripts-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-ai-scripts-tests)

# The field dialog text engine: every control code's frame cost, the word wrap, the splices,
# the choice cursor, the page wipe and the map title, driven frame by frame over hand-built
# messages — then every English message in the cartridge run to its end with the real font
# widths. The font's widths, glyph artwork and choice arrow as the cartridge holds them, the
# sheets built from them, and the rendering components read back from what they return. Own
# binary so the other baselines stay frozen.
add_executable(ostinato-vi-text-engine-tests
    tests/test_dialog.cpp
    tests/test_dialog_components.cpp
    tests/test_dialog_preview.cpp
    tests/test_font.cpp
    tools/previews/dialog/dialog_preview.cpp)
target_compile_features(ostinato-vi-text-engine-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-text-engine-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-text-engine-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/previews/dialog)
target_link_libraries(ostinato-vi-text-engine-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-text-engine-tests)

# The field dialog window: its open and close frame by frame, the text-only form, the map-title
# box, and where the text sits inside the box, checked against the whole English script; the box's
# tile formation and shading tables against the cartridge's bytes; the wallpaper art and colors as
# the cartridge holds them; and the box's components read back from what they return. Own binary so
# the other baselines stay frozen.
add_executable(ostinato-vi-dialog-window-tests
    tests/test_dialog_window.cpp
    tests/test_window_art.cpp
    tests/test_window_components.cpp)
target_compile_features(ostinato-vi-dialog-window-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-dialog-window-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-dialog-window-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-dialog-window-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-dialog-window-tests)

# The battle's picture: the tables that place and time it, every row against the cartridge's
# bytes in both builds; the cartridge's decompressor placed and run, and every background, monster
# and party sprite sheet decoded from the cartridge through it; where the battlers stand and the
# order they are drawn in; the battle components read back from what they return; the color
# gradient read back from its regions; the colors the battle's windows draw in; the presentation
# played script by script; and the preview's battles fought to their end. Own binary so the other
# baselines stay frozen.
add_executable(ostinato-vi-battle-preview-tests
    tests/test_battle_background_art.cpp
    tests/test_battle_components.cpp
    tests/test_battle_gfx_tables.cpp
    tests/test_battle_hud_components.cpp
    tests/test_battle_presentation.cpp
    tests/test_battle_preview.cpp
    tests/test_battle_window_colors.cpp
    tests/test_cartridge_routines.cpp
    tests/test_character_battle_sheet.cpp
    tests/test_color_gradient.cpp
    tests/test_first_slot_sheet_tiles.cpp
    tests/test_monster_image.cpp
    tests/test_small_font.cpp
    tests/test_tile_planes.cpp
    tools/previews/battle/battle_preview.cpp)
target_compile_features(ostinato-vi-battle-preview-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-battle-preview-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-battle-preview-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/previews/battle)
target_link_libraries(ostinato-vi-battle-preview-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-battle-preview-tests)

# The battle core: the battle slots and sets, the ATB gauge and the battle's random numbers; battle
# time update by update — the two-frame gate, the ATB rate, the gauges, the advance waits and the
# sixteen timer jobs; the lines battlers wait in and the actions they hold; and the battle loop
# step by step — the order it serves the lines in, a battler's turn, counterattacks, what follows
# each action, and the battle's end; a battle's start from a formation and the party, the player's
# commands as they come in, what the game keeps, a character record as the bytes the game keeps it
# in, a whole battle run from a frame tick, and what a graphics call of the cartridge's battle program asks of
# the presentation. Own binary so the other baselines stay frozen.
add_executable(ostinato-vi-battle-core-tests
    tests/test_action_queue.cpp
    tests/test_battle_clock.cpp
    tests/test_battle_loop.cpp
    tests/test_battle_sim.cpp
    tests/test_battle_start.cpp
    tests/test_battle_state.cpp
    tests/test_cartridge_requests.cpp
    tests/test_cell_writers.cpp
    tests/test_character_record_bytes.cpp
    tests/test_configuration.cpp
    tests/test_field_equipment_effects.cpp
    tests/test_item_menu_writes.cpp
    tests/test_item_record_bits.cpp
    tests/test_party_setup.cpp
    tests/test_past_a_table.cpp
    tests/test_player_intake.cpp
    tests/test_record_index.cpp
    tests/test_refresh_places.cpp
    tests/test_shown_party.cpp
    tests/test_spell_lists.cpp)
target_compile_features(ostinato-vi-battle-core-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-battle-core-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-battle-core-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-battle-core-tests PRIVATE ostinato-vi-lib GTest::gtest_main)
gtest_discover_tests(ostinato-vi-battle-core-tests)

# The battle commands: the targeting byte read and every way an attack is aimed, the hit check,
# the attack frame and the battle's own actions (and both whole against the cartridge's own, on the
# damage oracle), every
# command the player can choose and the attack an item makes, the command menu, the battle script
# builder, the executor that runs them, and the battle's layout — where each battler stands, which
# way it faces and how it turns to a target. Own binary so the other baselines stay frozen.
add_executable(ostinato-vi-battle-commands-tests
    tests/test_attack_frame.cpp
    tests/test_attack_oracle.cpp
    tests/oracle/test_attack_oracle.cpp
    tests/test_automatic_actions.cpp
    tests/test_battle_layout.cpp
    tests/test_battle_script.cpp
    tests/test_command_battle.cpp
    tests/test_command_menu.cpp
    tests/test_commands.cpp
    tests/test_hit_check.cpp
    tests/test_item_attack.cpp
    tests/test_own_actions_oracle.cpp
    tests/oracle/test_own_actions_oracle.cpp
    tests/test_system_commands.cpp
    tests/test_targeting.cpp)
target_compile_features(ostinato-vi-battle-commands-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-battle-commands-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-battle-commands-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-battle-commands-tests PRIVATE ostinato-damage-oracle GTest::gtest_main)
gtest_discover_tests(ostinato-vi-battle-commands-tests)

# The damage formulas: an attack's base damage, the relic bonus, the multiplier and the damage to one
# target, each worked out by hand from the original and checked against the cartridge's own
# routines, isolated and run on the hosted cartridge over the same battle
# (tools/damage-trace/src/oracle/damage_oracle.h). Own binary so the other baselines stay frozen.
add_executable(ostinato-vi-battle-damage-tests
    tests/test_apply_damage.cpp
    tests/oracle/test_apply_damage.cpp
    tests/test_damage_formulas.cpp
    tests/oracle/test_damage_formulas.cpp
    tests/oracle/test_damage_oracle.cpp
    tests/test_reflected_attack.cpp
    tests/oracle/test_reflected_attack.cpp
    tests/test_target_damage.cpp
    tests/oracle/test_target_damage.cpp
    tests/oracle/test_trace_replay.cpp)
target_compile_features(ostinato-vi-battle-damage-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-battle-damage-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-battle-damage-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_compile_definitions(ostinato-vi-battle-damage-tests PRIVATE
    OSTINATO_DAMAGE_TRACE_RECORDINGS="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/damage-trace")
target_link_libraries(ostinato-vi-battle-damage-tests PRIVATE ostinato-damage-oracle GTest::gtest_main)
gtest_discover_tests(ostinato-vi-battle-damage-tests)

# The battle's statuses: an attack's statuses on each target it hits and every battler's waiting
# statuses taking effect, each worked out by hand from the original and checked against the
# cartridge's own routines, run on the hosted cartridge over the same battle
# (tools/damage-trace/src/oracle/damage_oracle.h). Own binary so the other baselines stay frozen.
add_executable(ostinato-vi-battle-status-tests
    tests/oracle/test_cell_writes.cpp
    tests/test_near_fatal.cpp
    tests/test_status_changes.cpp
    tests/oracle/test_status_changes.cpp
    tests/test_status_effect.cpp
    tests/oracle/test_status_effect.cpp
    tests/test_status_oracle.cpp
    tests/oracle/test_status_oracle.cpp
    tests/test_status_start.cpp
    tests/oracle/test_trace_state.cpp)
target_compile_features(ostinato-vi-battle-status-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-battle-status-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-battle-status-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_compile_definitions(ostinato-vi-battle-status-tests PRIVATE
    OSTINATO_DAMAGE_TRACE_RECORDINGS="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/damage-trace")
target_link_libraries(ostinato-vi-battle-status-tests PRIVATE ostinato-damage-oracle GTest::gtest_main)
gtest_discover_tests(ostinato-vi-battle-status-tests)

# The special effects: what an attack's effect does to the attack and its attacker before the hit
# check and to each target it hits, and a controller's menu of its monster's attacks, each worked out
# by hand from the original and checked against the cartridge's own routine, run on the hosted
# cartridge over the same battle (tools/damage-trace/src/oracle/damage_oracle.h); the links between
# battlers let go, and Morph's meter, each worked out by hand from the original. Own binary so the
# other baselines stay frozen.
add_executable(ostinato-vi-battle-effects-tests
    tests/test_attacker_effects.cpp
    tests/test_control_menu.cpp
    tests/test_cover_and_params.cpp
    tests/oracle/test_cover_and_params.cpp
    tests/test_effects_oracle.cpp
    tests/oracle/test_effects_oracle.cpp
    tests/test_links.cpp
    tests/test_morph.cpp
    tests/test_target_effects.cpp
    tests/oracle/test_target_effects.cpp)
target_compile_features(ostinato-vi-battle-effects-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-battle-effects-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-battle-effects-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(ostinato-vi-battle-effects-tests PRIVATE ostinato-damage-oracle GTest::gtest_main)
gtest_discover_tests(ostinato-vi-battle-effects-tests)

# The espers at a battle's end: the spells an equipped esper teaches learned further, and a
# character's level-up with the esper's bonus, each worked out by hand from the original and checked
# against the cartridge's own routines, run on the hosted cartridge over the same records
# (tools/damage-trace/src/oracle/damage_oracle.h). Own binary so the other baselines stay frozen.
add_executable(ostinato-vi-battle-espers-tests
    tests/test_espers_oracle.cpp
    tests/oracle/test_espers_oracle.cpp
    tests/test_leveling.cpp
    tests/test_spell_learning.cpp)
target_compile_features(ostinato-vi-battle-espers-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-battle-espers-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-battle-espers-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_compile_definitions(ostinato-vi-battle-espers-tests PRIVATE
    OSTINATO_DAMAGE_TRACE_RECORDINGS="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/damage-trace")
target_link_libraries(ostinato-vi-battle-espers-tests PRIVATE ostinato-damage-oracle GTest::gtest_main)
gtest_discover_tests(ostinato-vi-battle-espers-tests)

# Monster AI: who a script aims at, what it tests, how a turn and a counterattack read it and the
# three commands only a script queues, each worked out by hand from the original and checked against
# the cartridge's own routines, run on the hosted cartridge over the same battle
# (tools/damage-trace/src/oracle/damage_oracle.h); the script wired into the battle; and the AI's
# calls in the recorded fights replayed. Own binary so the other baselines stay frozen.
add_executable(ostinato-vi-battle-ai-tests
    tests/test_ai_commands.cpp
    tests/test_ai_conditions.cpp
    tests/oracle/test_ai_oracle.cpp
    tests/test_ai_run.cpp
    tests/test_ai_run_oracle.cpp
    tests/oracle/test_ai_run_oracle.cpp
    tests/test_ai_targets.cpp
    tests/test_ai_trace.cpp
    tests/oracle/test_ai_trace.cpp)
target_compile_features(ostinato-vi-battle-ai-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-battle-ai-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-battle-ai-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_compile_definitions(ostinato-vi-battle-ai-tests PRIVATE
    OSTINATO_DAMAGE_TRACE_RECORDINGS="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/damage-trace")
target_link_libraries(ostinato-vi-battle-ai-tests PRIVATE ostinato-damage-oracle GTest::gtest_main)
gtest_discover_tests(ostinato-vi-battle-ai-tests)

# What a won battle gives the party: experience and gold, the levels reached, the abilities and
# spells learned, the lores, the dance, the Morph supply and the rages, each worked out by hand from
# the original and checked against the cartridge's own routines, run on the hosted cartridge over the
# same party (tools/damage-trace/src/oracle/damage_oracle.h), and the cartridge's own battle ends,
# traced and recorded, replayed against the port. Own binary so the other baselines stay frozen.
add_executable(ostinato-vi-battle-rewards-tests
    tests/test_rewards.cpp
    tests/test_rewards_oracle.cpp
    tests/oracle/test_rewards_oracle.cpp
    tests/test_items_obtained.cpp
    tests/test_battle_end.cpp
    tests/test_battle_end_oracle.cpp
    tests/oracle/test_battle_end_oracle.cpp
    tests/oracle/test_rewards_trace.cpp)
target_compile_features(ostinato-vi-battle-rewards-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-battle-rewards-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-battle-rewards-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_compile_definitions(ostinato-vi-battle-rewards-tests PRIVATE
    OSTINATO_DAMAGE_TRACE_RECORDINGS="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/damage-trace")
target_link_libraries(ostinato-vi-battle-rewards-tests PRIVATE ostinato-damage-oracle GTest::gtest_main)
gtest_discover_tests(ostinato-vi-battle-rewards-tests)

# The battle whole: the cartridge's battle program called as the field calls it, its start compared with
# the port's at the loop's first frame wait (tools/damage-trace/src/oracle/damage_oracle.h). Own binary
# so the other baselines stay frozen.
add_executable(ostinato-vi-battle-whole-tests
    tests/test_cartridge_battle.cpp
    tests/test_cartridge_result.cpp
    tests/test_cartridge_shown_battle.cpp
    tests/oracle/test_battle_played_oracle.cpp
    tests/oracle/test_battle_recordings.cpp
    tests/oracle/test_battle_scripts_oracle.cpp
    tests/oracle/test_battle_start_oracle.cpp
    tests/oracle/test_commands_oracle.cpp
    tests/oracle/test_battle_whole_oracle.cpp
    tests/oracle/test_equipment_change_oracle.cpp
    tests/oracle/test_intake_oracle.cpp
    tests/oracle/test_interrupt_frame.cpp
    tests/oracle/test_handed_to_the_cartridge_oracle.cpp
    tests/oracle/test_pincer_sides.cpp
    tests/oracle/test_random_pick_oracle.cpp
    tests/oracle/test_stance_oracle.cpp)
target_compile_features(ostinato-vi-battle-whole-tests PRIVATE cxx_std_20)
target_compile_options(ostinato-vi-battle-whole-tests PRIVATE ${_ostinato_warn})
target_include_directories(ostinato-vi-battle-whole-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
# The routine traces and the whole fights the tests replay (tools/damage-trace/README.md § Replaying).
target_compile_definitions(ostinato-vi-battle-whole-tests PRIVATE
    OSTINATO_DAMAGE_TRACE_RECORDINGS="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/damage-trace"
    OSTINATO_BATTLE_RECORDINGS="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/battles")
target_link_libraries(ostinato-vi-battle-whole-tests PRIVATE ostinato-damage-oracle GTest::gtest_main)
gtest_discover_tests(ostinato-vi-battle-whole-tests)

# The damage trace run as a test: its brief check, up to 20 drawn scenarios through every routine it
# traces (2 whole battles), passing on the tool's exit code (cmake/run_damage_trace_check.cmake). It
# runs in every run of the tests, a brief one included.
add_test(NAME DamageTraceTool.ChecksEveryRoutineBriefly
    COMMAND ${CMAKE_COMMAND}
        -DTOOL=$<TARGET_FILE:ostinato-damage-trace>
        -DDIRECTORY=${CMAKE_CURRENT_BINARY_DIR}/damage-trace-check
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/run_damage_trace_check.cmake)
