add_library( pck_physics STATIC
    ccd.cpp
    physics_system.cpp
)

target_link_libraries( pck_physics
    PUBLIC pck_headers pck_ecs
    PRIVATE pck_warnings
)

pck_add_unit_test(
    NAME pck_physics_tests
    SOURCES "${PROJECT_SOURCE_DIR}/tests/physics_tests.cpp"
    LIBS pck_physics
)
