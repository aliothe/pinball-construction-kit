// Minimal Emscripten entry point (Imperative Shell) proving the core links into WASM.

#include <pck/core/math/vec2.hpp>

#include <cstdio>

extern "C"
{

// Exported to JavaScript: length of the vector (x, y).
float pck_vec2_length( float x, float y )
{
    return pck::core::math::length( pck::core::math::Vec2{ x, y } );
}

}

int main()
{
    std::puts( "pck_wasm ready" );
    return 0;
}
