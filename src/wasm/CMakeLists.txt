add_executable( pck_wasm
    wasm_entry.cpp
    wasm_bridge.cpp
)

target_link_libraries( pck_wasm PRIVATE pck_core pck_warnings )

set_target_properties( pck_wasm PROPERTIES
    SUFFIX ".js"
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
)

target_link_options( pck_wasm PRIVATE
    -sMODULARIZE=1
    -sEXPORT_ES6=1
    -sENVIRONMENT=web,node
    -sEXPORT_NAME=createPckModule
    -sALLOW_MEMORY_GROWTH=1
    "-sEXPORTED_RUNTIME_METHODS=['ccall','cwrap','UTF8ToString','stringToUTF8','lengthBytesUTF8']"
    "-sEXPORTED_FUNCTIONS=['_main','_malloc','_free','_pck_vec2_length','_pck_engine_create','_pck_engine_destroy','_pck_engine_load_table_json','_pck_engine_last_error','_pck_engine_start_game','_pck_engine_reset_game','_pck_engine_set_input','_pck_engine_step','_pck_engine_render_snapshot_json','_pck_engine_drain_audio_cues_json']"
)
