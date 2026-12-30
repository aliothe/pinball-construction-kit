# Strict warning and sanitizer configuration exposed through interface targets.
include_guard( GLOBAL )

function( pck_configure_warnings TARGET )
    target_compile_features( ${TARGET} INTERFACE cxx_std_23 )
    if( MSVC )
        target_compile_options( ${TARGET} INTERFACE /W4 /WX /permissive- /utf-8 )
    else()
        target_compile_options( ${TARGET} INTERFACE
            -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror )
    endif()
    if( PCK_ENABLE_SANITIZERS AND NOT MSVC AND NOT EMSCRIPTEN )
        target_compile_options( ${TARGET} INTERFACE
            -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all )
        target_link_options( ${TARGET} INTERFACE -fsanitize=address,undefined )
    endif()
endfunction()
