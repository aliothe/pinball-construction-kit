add_library( pck_rules STATIC
    game_rules.cpp
)

target_link_libraries( pck_rules
    PUBLIC pck_headers pck_table pck_ecs pck_physics pck_mechanics
    PRIVATE pck_warnings
)
