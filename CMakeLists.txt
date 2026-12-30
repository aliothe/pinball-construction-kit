cmake_minimum_required( VERSION 3.25 )
project( PinballConstructionKit VERSION 0.1.0 LANGUAGES CXX )

option( PCK_ENABLE_SANITIZERS "Enable ASan and UBSan" OFF )
option( PCK_BUILD_TESTS "Build unit tests" ON )
option( PCK_BUILD_WASM "Build the WebAssembly module" OFF )

set( CMAKE_CXX_EXTENSIONS OFF )
list( APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake" )
include( CompilerWarnings )

# --- Interface targets -------------------------------------------------------
add_library( pck_warnings INTERFACE )
pck_configure_warnings( pck_warnings )

add_library( pck_headers INTERFACE )
target_include_directories( pck_headers INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include" )
target_compile_features( pck_headers INTERFACE cxx_std_23 )

# --- Test helper -------------------------------------------------------------
if( PCK_BUILD_TESTS )
    enable_testing()
    add_library( pck_test_framework INTERFACE )
    target_include_directories( pck_test_framework INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/tests" )
    target_link_libraries( pck_test_framework INTERFACE pck_headers )
endif()

# pck_add_unit_test( NAME <name> SOURCES <src...> [LIBS <lib...>] )
function( pck_add_unit_test )
    if( NOT PCK_BUILD_TESTS )
        return()
    endif()
    cmake_parse_arguments( PARSE_ARGV 0 ARG "" "NAME" "SOURCES;LIBS" )
    if( NOT ARG_NAME OR NOT ARG_SOURCES )
        message( FATAL_ERROR "pck_add_unit_test requires NAME and SOURCES" )
    endif()
    add_executable( ${ARG_NAME} ${ARG_SOURCES} )
    target_link_libraries( ${ARG_NAME} PRIVATE pck_warnings pck_test_framework ${ARG_LIBS} )
    add_test( NAME ${ARG_NAME} COMMAND ${ARG_NAME} )
endfunction()

# --- Core modules (optional, added by later tasks) ----------------------------
add_library( pck_core INTERFACE )
target_link_libraries( pck_core INTERFACE pck_headers )

foreach( pck_module IN ITEMS table ecs physics mechanics rules snapshot )
    if( EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/core/${pck_module}/CMakeLists.txt" )
        add_subdirectory( src/core/${pck_module} )
    endif()
    if( TARGET pck_${pck_module} )
        target_link_libraries( pck_core INTERFACE pck_${pck_module} )
    endif()
endforeach()

# --- Tests -------------------------------------------------------------------
pck_add_unit_test( NAME pck_smoke_tests SOURCES tests/smoke_tests.cpp LIBS pck_core )

# --- WebAssembly -------------------------------------------------------------
if( PCK_BUILD_WASM OR EMSCRIPTEN )
    if( EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/wasm/CMakeLists.txt" )
        add_subdirectory( src/wasm )
    else()
        add_executable( pck_wasm src/wasm/wasm_entry.cpp )
        target_link_libraries( pck_wasm PRIVATE pck_core pck_warnings )
        set_target_properties( pck_wasm PROPERTIES SUFFIX ".js" )
        target_link_options( pck_wasm PRIVATE
            -sMODULARIZE=1 -sEXPORT_ES6=1 -sENVIRONMENT=web,node
            -sEXPORT_NAME=createPckModule -sALLOW_MEMORY_GROWTH=1
            "-sEXPORTED_FUNCTIONS=['_main','_pck_vec2_length']" )
    endif()
endif()
