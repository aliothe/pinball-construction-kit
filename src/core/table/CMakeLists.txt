add_library( pck_table STATIC
    json.cpp
    table_serialization.cpp
    table_validation.cpp
)

target_link_libraries( pck_table
    PUBLIC pck_headers
    PRIVATE pck_warnings
)

pck_add_unit_test(
    NAME pck_table_tests
    SOURCES "${PROJECT_SOURCE_DIR}/tests/table_tests.cpp"
    LIBS pck_table
)

if( TARGET pck_table_tests )
    target_compile_definitions( pck_table_tests PRIVATE
        PCK_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets"
    )
endif()
