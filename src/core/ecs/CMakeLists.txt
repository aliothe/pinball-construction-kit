add_library( pck_ecs STATIC
    registry.cpp
    command_buffer.cpp
    scheduler.cpp )
target_link_libraries( pck_ecs PUBLIC pck_headers PRIVATE pck_warnings )

pck_add_unit_test( NAME pck_ecs_tests
    SOURCES "${PROJECT_SOURCE_DIR}/tests/ecs_tests.cpp"
    LIBS pck_ecs )
