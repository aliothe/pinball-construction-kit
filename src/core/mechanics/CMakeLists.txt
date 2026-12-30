add_library( pck_mechanics STATIC
    table_builder.cpp
    mechanics_systems.cpp
)

target_link_libraries( pck_mechanics
    PUBLIC pck_headers pck_table pck_ecs pck_physics
    PRIVATE pck_warnings
)

pck_add_unit_test(
    NAME pck_mechanics_tests
    SOURCES "${PROJECT_SOURCE_DIR}/tests/mechanics_tests.cpp"
    LIBS pck_mechanics
)

if( TARGET pck_mechanics_tests )
    target_compile_definitions( pck_mechanics_tests PRIVATE
        PCK_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets"
    )
endif()
