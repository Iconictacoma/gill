cmake_minimum_required(VERSION 3.20)
project(g2m VERSION 0.3.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_executable(g2m src/main.cpp src/lexer.cpp src/parser.cpp src/ir.cpp)
target_include_directories(g2m PRIVATE include)
if(MSVC)
 target_compile_options(g2m PRIVATE /W4 /permissive-)
else()
 target_compile_options(g2m PRIVATE -Wall -Wextra -Wpedantic)
endif()
enable_testing()
add_test(NAME g2m_hello COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/hello.gill)
add_test(NAME g2m_no_module COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/no_module.gill -c ${CMAKE_CURRENT_BINARY_DIR}/no_module_test)
add_test(NAME g2m_primitive_types COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/primitive_types.gill -c ${CMAKE_CURRENT_BINARY_DIR}/primitive_types_test)

add_test(NAME g2m_main_i32 COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/main_i32.gill -c ${CMAKE_CURRENT_BINARY_DIR}/main_i32_test)
add_test(NAME g2m_main_int COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/main_int.gill -c ${CMAKE_CURRENT_BINARY_DIR}/main_int_test)

add_test(NAME g2m_functions_control COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/functions_control.gill -c ${CMAKE_CURRENT_BINARY_DIR}/functions_control_test)

add_test(NAME g2m_format_argv COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/format_argv.gill -c ${CMAKE_CURRENT_BINARY_DIR}/format_argv_test)
add_test(NAME g2m_main_zstring COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/main_zstring.gill -c ${CMAKE_CURRENT_BINARY_DIR}/main_zstring_test)

add_test(NAME g2m_platform_env COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/platform_env.gill -c ${CMAKE_CURRENT_BINARY_DIR}/platform_env_test)
add_test(NAME g2m_stdin_search COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/stdin_search.gill -c ${CMAKE_CURRENT_BINARY_DIR}/stdin_search_test)
add_test(NAME g2m_io_basics COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/io_basics.gill -c ${CMAKE_CURRENT_BINARY_DIR}/io_basics_test)
add_test(NAME g2m_format_features COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/format_features.gill -c ${CMAKE_CURRENT_BINARY_DIR}/format_features_test)

add_test(NAME g2m_module_resolution
    COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/module_resolution/main.gill
            -c ${CMAKE_CURRENT_BINARY_DIR}/module_resolution_test)
add_test(NAME g2m_module_include
    COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/module_include/main.gill
            -I ${CMAKE_CURRENT_SOURCE_DIR}/examples/module_include_lib
            -c ${CMAKE_CURRENT_BINARY_DIR}/module_include_test)

add_test(NAME g2m_module_cycle
    COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/module_cycle/main.gill
            -c ${CMAKE_CURRENT_BINARY_DIR}/module_cycle_test)
add_test(NAME g2m_unresolved_module
    COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/module_errors/unresolved.gill
            -c ${CMAKE_CURRENT_BINARY_DIR}/unresolved_module_test)
set_tests_properties(g2m_unresolved_module PROPERTIES WILL_FAIL TRUE)
add_test(NAME g2m_mismatched_module
    COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/module_errors/mismatch.gill
            -c ${CMAKE_CURRENT_BINARY_DIR}/mismatched_module_test)
set_tests_properties(g2m_mismatched_module PROPERTIES WILL_FAIL TRUE)

add_test(NAME g2m_public_function_visibility
    COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/visibility/public/main.gill
            -c ${CMAKE_CURRENT_BINARY_DIR}/visibility_public_test)
add_test(NAME g2m_private_same_module_visibility
    COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/visibility/local/main.gill
            -c ${CMAKE_CURRENT_BINARY_DIR}/visibility_local_test)
add_test(NAME g2m_private_cross_module_rejected
    COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/visibility/private/main.gill
            -c ${CMAKE_CURRENT_BINARY_DIR}/visibility_private_test)
set_tests_properties(g2m_private_cross_module_rejected PROPERTIES WILL_FAIL TRUE)

add_test(NAME g2m_type_error_initializer
    COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/type_errors/initializer.gill
            -c ${CMAKE_CURRENT_BINARY_DIR}/type_error_initializer)
set_tests_properties(g2m_type_error_initializer PROPERTIES WILL_FAIL TRUE)
add_test(NAME g2m_type_error_return
    COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/type_errors/return.gill
            -c ${CMAKE_CURRENT_BINARY_DIR}/type_error_return)
set_tests_properties(g2m_type_error_return PROPERTIES WILL_FAIL TRUE)

add_test(NAME g2m_type_system_features
    COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/type_system_features.gill
            -c ${CMAKE_CURRENT_BINARY_DIR}/type_system_features)
foreach(case bad_cast bad_deref bad_index bad_argument_type bad_argument_count)
    add_test(NAME g2m_type_error_${case}
        COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/type_errors/${case}.gill
                -c ${CMAKE_CURRENT_BINARY_DIR}/type_error_${case})
    set_tests_properties(g2m_type_error_${case} PROPERTIES WILL_FAIL TRUE)
endforeach()

foreach(case bad_array_element bad_array_index_type)
    add_test(NAME g2m_type_error_${case}
        COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/type_errors/${case}.gill
                -c ${CMAKE_CURRENT_BINARY_DIR}/type_error_${case})
    set_tests_properties(g2m_type_error_${case} PROPERTIES WILL_FAIL TRUE)
endforeach()


# Exercise argument passing and output paths containing spaces on every host.
add_test(NAME g2m_output_path_with_spaces
    COMMAND g2m ${CMAKE_CURRENT_SOURCE_DIR}/examples/hello.gill
            -c "${CMAKE_CURRENT_BINARY_DIR}/g2m path test/hello app")
