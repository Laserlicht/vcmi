set(classicaitest_SRCS
		BattleDeciderTest.cpp
		CombatModelTest.cpp
		CombatPathTest.cpp
		KingdomTest.cpp
		QuickBattleTest.cpp
		# the model is free of game types and is compiled here to be tested without libvcmi
		${CMAKE_SOURCE_DIR}/lib/battle/QuickBattle.cpp
		SpellTest.cpp
)

add_executable(classicaitest ${classicaitest_SRCS})
target_link_libraries(classicaitest PRIVATE ClassicAICore gtest gtest_main)
# the stub has to win over the precompiled header of the AI
target_include_directories(classicaitest BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/stub)
target_include_directories(classicaitest PRIVATE ${GTestSrc}/include)

gtest_discover_tests(classicaitest)

vcmi_set_output_dir(classicaitest "")
