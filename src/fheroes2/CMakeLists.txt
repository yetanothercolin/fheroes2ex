###########################################################################
#   fheroes2: https://github.com/ihhub/fheroes2                           #
#   Copyright (C) 2022 - 2025                                             #
#                                                                         #
#   This program is free software; you can redistribute it and/or modify  #
#   it under the terms of the GNU General Public License as published by  #
#   the Free Software Foundation; either version 2 of the License, or     #
#   (at your option) any later version.                                   #
#                                                                         #
#   This program is distributed in the hope that it will be useful,       #
#   but WITHOUT ANY WARRANTY; without even the implied warranty of        #
#   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         #
#   GNU General Public License for more details.                          #
#                                                                         #
#   You should have received a copy of the GNU General Public License     #
#   along with this program; if not, write to the                         #
#   Free Software Foundation, Inc.,                                       #
#   59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.             #
###########################################################################

file(GLOB_RECURSE FHEROES2_SOURCES CONFIGURE_DEPENDS *.cpp)
list(REMOVE_ITEM FHEROES2_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/game/fheroes2.cpp)

add_compile_options("$<$<COMPILE_LANG_AND_ID:C,AppleClang,Clang,GNU>:${GNU_CC_WARN_OPTS}>")
add_compile_options("$<$<COMPILE_LANG_AND_ID:CXX,AppleClang,Clang,GNU>:${GNU_CXX_WARN_OPTS}>")
add_compile_options("$<$<OR:$<COMPILE_LANG_AND_ID:C,MSVC>,$<COMPILE_LANG_AND_ID:CXX,MSVC>>:${MSVC_CC_WARN_OPTS}>")

add_library(fheroes2_game OBJECT ${FHEROES2_SOURCES})

# Embedded artwork also works without SDL_image or loose files beside the executable.
# The generated header is checked in for non-CMake builds and environments without Python.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    file(GLOB FHEROES2EX_ART_INPUTS CONFIGURE_DEPENDS
        ${PROJECT_SOURCE_DIR}/files/images/artifacts/portraits/*.png
        ${PROJECT_SOURCE_DIR}/files/images/artifacts/adventure_map/*.png
        ${PROJECT_SOURCE_DIR}/files/images/spells/book/*.png
        ${PROJECT_SOURCE_DIR}/files/images/spells/indicators/*.png
        ${PROJECT_SOURCE_DIR}/files/images/skills/large/*.png
        ${PROJECT_SOURCE_DIR}/files/images/skills/compact/*.png)
    set(FHEROES2EX_ART_HEADER ${CMAKE_CURRENT_SOURCE_DIR}/resource/artifact_art_data.h)
    add_custom_command(OUTPUT ${FHEROES2EX_ART_HEADER}
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/script/assets/pack_artifact_art.py
        DEPENDS ${FHEROES2EX_ART_INPUTS} ${PROJECT_SOURCE_DIR}/files/images/artifacts/manifest.json
                ${PROJECT_SOURCE_DIR}/files/images/spells/manifest.json ${PROJECT_SOURCE_DIR}/files/images/skills/manifest.json
                ${PROJECT_SOURCE_DIR}/script/assets/pack_artifact_art.py
        VERBATIM)
    add_custom_target(fheroes2ex_artwork DEPENDS ${FHEROES2EX_ART_HEADER})
    add_dependencies(fheroes2_game fheroes2ex_artwork)
    if(BUILD_TESTING)
        add_test(NAME artifact_art_sources COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/script/assets/pack_artifact_art.py --check)
    endif()
endif()


if(MACOS_APP_BUNDLE)
	set(FHEROES2_ICON ${CMAKE_CURRENT_SOURCE_DIR}/../resources/fheroes2.icns)
	set_source_files_properties(${FHEROES2_ICON} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)

	add_executable(fheroes2 MACOSX_BUNDLE ${FHEROES2_ICON} game/fheroes2.cpp ${TRANSLATION_DATA})

	target_compile_definitions(
		fheroes2
		PRIVATE
		$<$<CONFIG:Debug>:WITH_DEBUG>
		$<$<BOOL:${MACOS_APP_BUNDLE}>:MACOS_APP_BUNDLE>
		)

	target_link_libraries(fheroes2 "-framework CoreFoundation")

	set_target_properties(fheroes2 PROPERTIES MACOSX_BUNDLE_BUNDLE_NAME ${CMAKE_PROJECT_NAME})
	set_target_properties(fheroes2 PROPERTIES MACOSX_BUNDLE_BUNDLE_VERSION ${CMAKE_PROJECT_VERSION})
	set_target_properties(fheroes2 PROPERTIES MACOSX_BUNDLE_EXECUTABLE_NAME fheroes2ex)
	set_target_properties(fheroes2 PROPERTIES MACOSX_BUNDLE_GUI_IDENTIFIER org.fheroes2.${CMAKE_PROJECT_NAME})
	set_target_properties(fheroes2 PROPERTIES MACOSX_BUNDLE_ICON_FILE fheroes2.icns)
	set_target_properties(fheroes2 PROPERTIES MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/../resources/Info.plist.in)
	set_target_properties(fheroes2 PROPERTIES MACOSX_BUNDLE_SHORT_VERSION_STRING ${CMAKE_PROJECT_VERSION})
else(MACOS_APP_BUNDLE)
	cmake_path(
		ABSOLUTE_PATH FHEROES2_DATA
		BASE_DIRECTORY ${CMAKE_INSTALL_PREFIX}
		NORMALIZE
		OUTPUT_VARIABLE FHEROES2_DATA_ABSOLUTE
		)

	add_executable(
		fheroes2
		game/fheroes2.cpp
		${CMAKE_CURRENT_SOURCE_DIR}/../resources/fheroes2.manifest
		${CMAKE_CURRENT_SOURCE_DIR}/../resources/fheroes2.rc
		)

	target_compile_definitions(
		fheroes2
		PRIVATE
		# MSVC: suppress deprecation warnings
		$<$<OR:$<COMPILE_LANG_AND_ID:C,MSVC>,$<COMPILE_LANG_AND_ID:CXX,MSVC>>:_CRT_SECURE_NO_WARNINGS>
		$<$<CONFIG:Debug>:WITH_DEBUG>
		FHEROES2_DATA=${FHEROES2_DATA_ABSOLUTE}
		)

	# Copy executable to root of the project.
	add_custom_command(
		TARGET fheroes2 POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy
		$<TARGET_FILE:fheroes2>
		${PROJECT_SOURCE_DIR}/$<TARGET_FILE_NAME:fheroes2>
		)

	install(TARGETS fheroes2 DESTINATION ${CMAKE_INSTALL_BINDIR})
endif(MACOS_APP_BUNDLE)

set_target_properties(fheroes2 PROPERTIES OUTPUT_NAME fheroes2ex)

target_compile_definitions(
	fheroes2_game
	PUBLIC
	$<$<CONFIG:Debug>:WITH_DEBUG>
	$<$<BOOL:${MACOS_APP_BUNDLE}>:MACOS_APP_BUNDLE>
	$<$<NOT:$<BOOL:${MACOS_APP_BUNDLE}>>:FHEROES2_DATA=${FHEROES2_DATA_ABSOLUTE}>
	$<$<CXX_COMPILER_ID:MSVC>:_CRT_SECURE_NO_WARNINGS>
	)

target_include_directories(
	fheroes2_game
	PUBLIC
	agg
	ai
	army
	audio
	battle
	campaign
	castle
	dialog
	editor
	game
	gui
	h2d
	heroes
	image
	kingdom
	maps
	monster
	resource
	spell
	system
	world
	)

target_link_libraries(
	fheroes2
	fheroes2_game
	${USE_SDL_VERSION}::${USE_SDL_VERSION}main
	)

target_link_libraries(fheroes2_game PUBLIC engine)
if(MACOS_APP_BUNDLE)
	target_link_libraries(fheroes2_game PUBLIC "-framework CoreFoundation")
endif()

if(BUILD_TESTING)
	add_executable(fheroes2ex_spell_sources_tests ${PROJECT_SOURCE_DIR}/tests/spell_sources_test.cpp)
	target_link_libraries(fheroes2ex_spell_sources_tests PRIVATE fheroes2_game)
	target_compile_definitions(fheroes2ex_spell_sources_tests PRIVATE FHEROES2EX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
	add_test(NAME spell_sources COMMAND fheroes2ex_spell_sources_tests)
	set_tests_properties(spell_sources PROPERTIES TIMEOUT 30)
	add_executable(fheroes2ex_combat_skills_tests ${PROJECT_SOURCE_DIR}/tests/combat_skills_test.cpp)
	target_link_libraries(fheroes2ex_combat_skills_tests PRIVATE fheroes2_game)
	target_compile_definitions(fheroes2ex_combat_skills_tests PRIVATE FHEROES2EX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
	add_test(NAME combat_skills COMMAND fheroes2ex_combat_skills_tests)
	set_tests_properties(combat_skills PROPERTIES TIMEOUT 30)
	add_executable(fheroes2ex_combat_skills_ui_tests ${PROJECT_SOURCE_DIR}/tests/combat_skills_ui_test.cpp)
	target_link_libraries(fheroes2ex_combat_skills_ui_tests PRIVATE fheroes2_game)
	target_compile_definitions(fheroes2ex_combat_skills_ui_tests PRIVATE FHEROES2EX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
	add_test(NAME combat_skills_ui COMMAND fheroes2ex_combat_skills_ui_tests)
	set_tests_properties(combat_skills_ui PROPERTIES TIMEOUT 20 SKIP_RETURN_CODE 77)
	add_executable(fheroes2ex_solmyr_tests ${PROJECT_SOURCE_DIR}/tests/solmyr_test.cpp)
	target_link_libraries(fheroes2ex_solmyr_tests PRIVATE fheroes2_game)
	add_test(NAME solmyr COMMAND fheroes2ex_solmyr_tests)
	set_tests_properties(solmyr PROPERTIES TIMEOUT 30)
	add_executable(fheroes2ex_ai_army_consolidation_tests ${PROJECT_SOURCE_DIR}/tests/ai_army_consolidation_test.cpp)
	target_link_libraries(fheroes2ex_ai_army_consolidation_tests PRIVATE fheroes2_game)
	target_compile_definitions(fheroes2ex_ai_army_consolidation_tests PRIVATE FHEROES2EX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
	add_test(NAME ai_army_consolidation COMMAND fheroes2ex_ai_army_consolidation_tests)
	set_tests_properties(ai_army_consolidation PROPERTIES TIMEOUT 30)
	add_executable(fheroes2ex_ultimate_swords_tests ${PROJECT_SOURCE_DIR}/tests/ultimate_swords_test.cpp)
	target_link_libraries(fheroes2ex_ultimate_swords_tests PRIVATE fheroes2_game)
	target_compile_definitions(fheroes2ex_ultimate_swords_tests PRIVATE FHEROES2EX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
	add_test(NAME ultimate_swords COMMAND fheroes2ex_ultimate_swords_tests)
	set_tests_properties(ultimate_swords PROPERTIES TIMEOUT 30)
	add_executable(fheroes2ex_building_trade_tests ${PROJECT_SOURCE_DIR}/tests/building_trade_test.cpp)
	target_link_libraries(fheroes2ex_building_trade_tests PRIVATE fheroes2_game)
	target_compile_definitions(fheroes2ex_building_trade_tests PRIVATE FHEROES2EX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
	add_test(NAME building_trade COMMAND fheroes2ex_building_trade_tests)
	set_tests_properties(building_trade PROPERTIES TIMEOUT 30)
	add_executable(fheroes2ex_building_trade_ui_tests ${PROJECT_SOURCE_DIR}/tests/building_trade_ui_test.cpp)
	target_link_libraries(fheroes2ex_building_trade_ui_tests PRIVATE fheroes2_game)
	target_compile_definitions(fheroes2ex_building_trade_ui_tests PRIVATE FHEROES2EX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
	add_test(NAME building_trade_ui COMMAND fheroes2ex_building_trade_ui_tests)
	set_tests_properties(building_trade_ui PROPERTIES TIMEOUT 20 SKIP_RETURN_CODE 77)
	add_executable(fheroes2ex_town_navigation_ui_tests ${PROJECT_SOURCE_DIR}/tests/town_navigation_ui_test.cpp)
	target_link_libraries(fheroes2ex_town_navigation_ui_tests PRIVATE fheroes2_game)
	target_compile_definitions(fheroes2ex_town_navigation_ui_tests PRIVATE FHEROES2EX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
	add_test(NAME town_navigation_ui COMMAND fheroes2ex_town_navigation_ui_tests)
	set_tests_properties(town_navigation_ui PROPERTIES TIMEOUT 30 SKIP_RETURN_CODE 77)

	add_executable(fheroes2ex_rules_tests ${PROJECT_SOURCE_DIR}/tests/scenario_rules_test.cpp)
	target_link_libraries(fheroes2ex_rules_tests PRIVATE fheroes2_game)
	target_compile_definitions(fheroes2ex_rules_tests PRIVATE FHEROES2EX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
	add_test(NAME scenario_rules COMMAND fheroes2ex_rules_tests)
	set_tests_properties(scenario_rules PROPERTIES TIMEOUT 30)

    add_executable(fheroes2ex_wasting_animation_tests ${PROJECT_SOURCE_DIR}/tests/wasting_animation_test.cpp)
    target_link_libraries(fheroes2ex_wasting_animation_tests PRIVATE fheroes2_game)
    target_compile_definitions(fheroes2ex_wasting_animation_tests PRIVATE FHEROES2EX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME wasting_animation COMMAND fheroes2ex_wasting_animation_tests)
    set_tests_properties(wasting_animation PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)

    add_executable(fheroes2ex_virtual_keyboard_tests ${PROJECT_SOURCE_DIR}/tests/virtual_keyboard_test.cpp)
    target_link_libraries(fheroes2ex_virtual_keyboard_tests PRIVATE fheroes2_game)
    target_compile_definitions(fheroes2ex_virtual_keyboard_tests PRIVATE FHEROES2EX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME virtual_keyboard COMMAND fheroes2ex_virtual_keyboard_tests)
    set_tests_properties(virtual_keyboard PROPERTIES TIMEOUT 30 SKIP_RETURN_CODE 77)

    add_executable(fheroes2ex_artifact_tests ${PROJECT_SOURCE_DIR}/tests/combination_artifacts_test.cpp)
    target_link_libraries(fheroes2ex_artifact_tests PRIVATE fheroes2_game)
    add_test(NAME combination_artifacts COMMAND fheroes2ex_artifact_tests)
    set_tests_properties(combination_artifacts PROPERTIES TIMEOUT 30)

    add_executable(fheroes2ex_map_loading_tests ${PROJECT_SOURCE_DIR}/tests/map_loading_test.cpp)
    target_link_libraries(fheroes2ex_map_loading_tests PRIVATE fheroes2_game)
    target_compile_definitions(fheroes2ex_map_loading_tests PRIVATE FHEROES2EX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME map_loading COMMAND fheroes2ex_map_loading_tests)
    set_tests_properties(map_loading PROPERTIES TIMEOUT 60)

    add_executable(fheroes2ex_save_browser_tests ${PROJECT_SOURCE_DIR}/tests/save_browser_test.cpp)
    target_link_libraries(fheroes2ex_save_browser_tests PRIVATE fheroes2_game)
    target_compile_definitions(fheroes2ex_save_browser_tests PRIVATE FHEROES2EX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME save_browser COMMAND fheroes2ex_save_browser_tests)
    set_tests_properties(save_browser PROPERTIES TIMEOUT 60)

    add_executable(fheroes2ex_save_browser_ui_tests ${PROJECT_SOURCE_DIR}/tests/save_browser_ui_test.cpp)
    target_link_libraries(fheroes2ex_save_browser_ui_tests PRIVATE fheroes2_game)
    target_compile_definitions(fheroes2ex_save_browser_ui_tests PRIVATE FHEROES2EX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME save_browser_ui COMMAND fheroes2ex_save_browser_ui_tests)
    set_tests_properties(save_browser_ui PROPERTIES TIMEOUT 30 SKIP_RETURN_CODE 77)

    add_executable(fheroes2ex_modular_abilities_tests ${PROJECT_SOURCE_DIR}/tests/modular_abilities_test.cpp)
    target_link_libraries(fheroes2ex_modular_abilities_tests PRIVATE fheroes2_game)
    target_compile_definitions(fheroes2ex_modular_abilities_tests PRIVATE FHEROES2EX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME modular_abilities COMMAND fheroes2ex_modular_abilities_tests)
    set_tests_properties(modular_abilities PROPERTIES TIMEOUT 30)

    add_executable(fheroes2ex_eagle_eye_tests ${PROJECT_SOURCE_DIR}/tests/eagle_eye_test.cpp)
    target_link_libraries(fheroes2ex_eagle_eye_tests PRIVATE fheroes2_game)
    add_test(NAME eagle_eye COMMAND fheroes2ex_eagle_eye_tests)
    set_tests_properties(eagle_eye PROPERTIES TIMEOUT 30)

    add_executable(fheroes2ex_divination_tests ${PROJECT_SOURCE_DIR}/tests/divination_test.cpp)
    target_link_libraries(fheroes2ex_divination_tests PRIVATE fheroes2_game)
    target_compile_definitions(fheroes2ex_divination_tests PRIVATE FHEROES2EX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME divination COMMAND fheroes2ex_divination_tests)
    set_tests_properties(divination PROPERTIES TIMEOUT 30)

    add_executable(fheroes2ex_ruleset_import_tests ${PROJECT_SOURCE_DIR}/tests/ruleset_imports_test.cpp)
    target_link_libraries(fheroes2ex_ruleset_import_tests PRIVATE fheroes2_game)
    target_compile_definitions(fheroes2ex_ruleset_import_tests PRIVATE FHEROES2EX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME ruleset_imports COMMAND fheroes2ex_ruleset_import_tests)
    set_tests_properties(ruleset_imports PROPERTIES TIMEOUT 30)

    add_executable(fheroes2ex_hero_class_tests ${PROJECT_SOURCE_DIR}/tests/hero_classes_test.cpp)
    target_link_libraries(fheroes2ex_hero_class_tests PRIVATE fheroes2_game)
    target_compile_definitions(fheroes2ex_hero_class_tests PRIVATE FHEROES2EX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME hero_classes COMMAND fheroes2ex_hero_class_tests)
    set_tests_properties(hero_classes PROPERTIES TIMEOUT 30)

    add_executable(fheroes2ex_ai_recruitment_tests ${PROJECT_SOURCE_DIR}/tests/ai_recruitment_test.cpp)
    target_link_libraries(fheroes2ex_ai_recruitment_tests PRIVATE fheroes2_game)
    target_compile_definitions(fheroes2ex_ai_recruitment_tests PRIVATE FHEROES2EX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME ai_recruitment COMMAND fheroes2ex_ai_recruitment_tests)
    set_tests_properties(ai_recruitment PROPERTIES TIMEOUT 30)

    add_executable(fheroes2ex_adventure_spells_tests ${PROJECT_SOURCE_DIR}/tests/adventure_spells_test.cpp)
    target_link_libraries(fheroes2ex_adventure_spells_tests PRIVATE fheroes2_game)
    target_compile_definitions(fheroes2ex_adventure_spells_tests PRIVATE FHEROES2EX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME adventure_spells COMMAND fheroes2ex_adventure_spells_tests)
    set_tests_properties(adventure_spells PROPERTIES TIMEOUT 60)
endif()
