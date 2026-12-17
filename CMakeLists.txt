cmake_minimum_required (VERSION 3.15)

project(nedit-nm CXX)

add_executable(nedit-nm
	Error.h
	Expression.h
	Reader.cpp
	Reader.h
	main.cpp
	Parser.cpp
	Parser.h
	Statement.h
	Token.h
	Tokenizer.cpp
	Tokenizer.h
	Optimizer.cpp
	Optimizer.h
	CodeGenerator.cpp
	CodeGenerator.h
)

set_property(TARGET nedit-nm PROPERTY CXX_STANDARD 17)
set_property(TARGET nedit-nm PROPERTY CXX_EXTENSIONS OFF)

include(CTest)

if(BUILD_TESTING)
	add_executable(nedit-nm-parser-tests
		tests/ParserTests.cpp
		Parser.cpp
		Reader.cpp
		Tokenizer.cpp
	)
	target_include_directories(nedit-nm-parser-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
	set_property(TARGET nedit-nm-parser-tests PROPERTY CXX_STANDARD 17)
	set_property(TARGET nedit-nm-parser-tests PROPERTY CXX_EXTENSIONS OFF)
	add_test(NAME macro-parser-precedence COMMAND nedit-nm-parser-tests)

	add_test(
		NAME macro-bitwise-codegen
		COMMAND nedit-nm ${CMAKE_CURRENT_SOURCE_DIR}/tests/bitwise_operators.nm
	)
	set_tests_properties(macro-bitwise-codegen PROPERTIES
		PASS_REGULAR_EXPRESSION "BIT_AND;BIT_OR;ARRAY_BIT_AND_ASSIGN;ARRAY_BIT_OR_ASSIGN"
	)

	add_test(
		NAME macro-array-increment-codegen
		COMMAND nedit-nm ${CMAKE_CURRENT_SOURCE_DIR}/tests/bitwise_operators.nm
	)
	set_tests_properties(macro-array-increment-codegen PROPERTIES
		PASS_REGULAR_EXPRESSION "ARRAY_POSTINCR"
	)

	add_test(
		NAME macro-array-decrement-codegen
		COMMAND nedit-nm ${CMAKE_CURRENT_SOURCE_DIR}/tests/bitwise_operators.nm
	)
	set_tests_properties(macro-array-decrement-codegen PROPERTIES
		PASS_REGULAR_EXPRESSION "ARRAY_PREDECR"
	)

	add_test(
		NAME macro-function-codegen
		COMMAND nedit-nm ${CMAKE_CURRENT_SOURCE_DIR}/tests/functions_foreach.nm
	)
	set_tests_properties(macro-function-codegen PROPERTIES
		PASS_REGULAR_EXPRESSION "FUNCTION value"
	)

	add_test(
		NAME macro-foreach-codegen
		COMMAND nedit-nm ${CMAKE_CURRENT_SOURCE_DIR}/tests/functions_foreach.nm
	)
	set_tests_properties(macro-foreach-codegen PROPERTIES
		PASS_REGULAR_EXPRESSION "ITER_DONE"
	)

	add_test(
		NAME macro-foreach-array-target-codegen
		COMMAND nedit-nm ${CMAKE_CURRENT_SOURCE_DIR}/tests/functions_foreach.nm
	)
	set_tests_properties(macro-foreach-array-target-codegen PROPERTIES
		PASS_REGULAR_EXPRESSION "ARRAY_ASSIGN"
	)

	add_test(
		NAME macro-nested-array-codegen
		COMMAND nedit-nm ${CMAKE_CURRENT_SOURCE_DIR}/tests/functions_foreach.nm
	)
	set_tests_properties(macro-nested-array-codegen PROPERTIES
		PASS_REGULAR_EXPRESSION "ARRAY_REF"
	)
endif()
