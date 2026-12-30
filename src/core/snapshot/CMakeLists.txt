add_library( pck_snapshot STATIC
    snapshot_builder.cpp
    pinball_engine.cpp
)

target_link_libraries( pck_snapshot
    PUBLIC pck_headers pck_table pck_ecs pck_physics pck_mechanics pck_rules
    PRIVATE pck_warnings
)

pck_add_unit_test(
    NAME pck_rules_snapshot_tests
    SOURCES "${PROJECT_SOURCE_DIR}/tests/rules_snapshot_tests.cpp"
    LIBS pck_snapshot
)

if( TARGET pck_rules_snapshot_tests )
    target_compile_definitions( pck_rules_snapshot_tests PRIVATE
        PCK_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets"
    )
endif()
