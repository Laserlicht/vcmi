set(classicaitest_SRCS
		BattleDeciderTest.cpp
		CombatModelTest.cpp
		CombatPathTest.cpp
		SpellTest.cpp
)

add_executable(classicaitest ${classicaitest_SRCS})
target_link_libraries(classicaitest PRIVATE ClassicAICore gtest gtest_main)
target_include_directories(classicaitest PRIVATE ${GTestSrc}/include)

gtest_discover_tests(classicaitest)

vcmi_set_output_dir(classicaitest "")
