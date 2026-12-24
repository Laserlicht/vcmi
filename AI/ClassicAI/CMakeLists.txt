# Rules of the computer opponent, free of game headers so that its tests build without libvcmi
set(classicAICore_SRCS
		core/kingdom/Army.cpp
		core/kingdom/Economy.cpp
		core/kingdom/Grail.cpp
		core/kingdom/SkillValue.cpp
		core/kingdom/Targeting.cpp
		core/ArtifactValue.cpp
		core/CombatModel.cpp
		core/CombatPath.cpp
		core/CreatureSpells.cpp
		core/Hex.cpp
		core/LookAhead.cpp
		core/Machines.cpp
		core/Melee.cpp
		core/Shooter.cpp
		core/Spells.cpp
		core/SpellWorth.cpp
		core/ThreatMap.cpp
)

set(classicAICore_HEADERS
		core/kingdom/Army.h
		core/kingdom/Economy.h
		core/kingdom/Grail.h
		core/kingdom/SkillValue.h
		core/kingdom/Targeting.h
		core/ArtifactValue.h
		core/Battle.h
		core/BattleDecider.h
		core/CombatModel.h
		core/CombatPath.h
		core/CreatureSpells.h
		core/Hex.h
		core/Random.h
		core/Spells.h
		core/SpellWorth.h
)

assign_source_group(${classicAICore_SRCS} ${classicAICore_HEADERS})

add_library(ClassicAICore OBJECT ${classicAICore_SRCS} ${classicAICore_HEADERS})
target_include_directories(ClassicAICore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

set(classicAI_SRCS
		adapter/ArtifactReader.cpp
		adapter/BattleReader.cpp
		adapter/ClassicBattleAI.cpp
		adapter/SpellReader.cpp
		adapter/adventure/Routes.cpp
		adapter/adventure/ClassicAdventureAI.cpp
		adapter/adventure/Equipment.cpp
		adapter/adventure/Explorer.cpp
		adapter/adventure/Kingdom.cpp
		adapter/adventure/Objects.cpp
		adapter/adventure/Puzzle.cpp
		adapter/adventure/Recruiting.cpp
		adapter/adventure/Values.cpp
)

set(classicAI_HEADERS
		StdInc.h

		adapter/ArtifactReader.h
		adapter/BattleReader.h
		adapter/ClassicBattleAI.h
		adapter/SpellReader.h
		adapter/adventure/AiState.h
		adapter/adventure/Routes.h
		adapter/adventure/ClassicAdventureAI.h
		adapter/adventure/Equipment.h
		adapter/adventure/Explorer.h
		adapter/adventure/Kingdom.h
		adapter/adventure/Objects.h
		adapter/adventure/Puzzle.h
		adapter/adventure/Recruiting.h
		adapter/adventure/Values.h
)

assign_source_group(${classicAI_SRCS} ${classicAI_HEADERS})

add_library(ClassicAI OBJECT ${classicAI_SRCS} ${classicAI_HEADERS})
target_compile_definitions(ClassicAI PRIVATE VCMI_DLL=1)

target_include_directories(ClassicAI PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ClassicAI PRIVATE vcmiMain ClassicAICore)

vcmi_set_output_dir(ClassicAI "AI")
enable_pch(ClassicAI)
