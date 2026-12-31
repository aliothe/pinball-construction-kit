#include "test_framework.hpp"

#include <pck/core/math/vec2.hpp>
#include <pck/core/math/vec3.hpp>

namespace m = pck::core::math;

static_assert( m::dot( m::Vec2{ .x = 1.0F, .y = 2.0F }, m::Vec2{ .x = 3.0F, .y = 4.0F } ) == 11.0F );
static_assert( m::cross( m::Vec2{ .x = 1.0F, .y = 0.0F }, m::Vec2{ .x = 0.0F, .y = 1.0F } ) == 1.0F );
static_assert( m::Rect{ .min = { .x = 0.0F, .y = 0.0F }, .max = { .x = 2.0F, .y = 3.0F } }.contains( { .x = 1.0F,
                                                                                                       .y = 1.0F } ) );
static_assert( m::dot( m::Vec3{ .x = 1.0F, .y = 2.0F, .z = 3.0F }, m::Vec3{ .x = 4.0F, .y = -5.0F, .z = 6.0F } ) ==
               12.0F );
static_assert( m::cross( m::Vec3{ .x = 1.0F, .y = 0.0F, .z = 0.0F }, m::Vec3{ .x = 0.0F, .y = 1.0F, .z = 0.0F } ) ==
               m::Vec3{ .x = 0.0F, .y = 0.0F, .z = 1.0F } );
static_assert( m::Vec3{ .x = 1.0F, .y = 2.0F, .z = 3.0F }.xy() == m::Vec2{ .x = 1.0F, .y = 2.0F } );

PCK_TEST_CASE( "Vec2 arithmetic" )
{
    constexpr m::Vec2 a{ .x = 1.0F, .y = 2.0F };
    constexpr m::Vec2 b{ .x = 3.0F, .y = -4.0F };
    PCK_CHECK( a + b == ( m::Vec2{ .x = 4.0F, .y = -2.0F } ) );
    PCK_CHECK( a - b == ( m::Vec2{ .x = -2.0F, .y = 6.0F } ) );
    PCK_CHECK( -a == ( m::Vec2{ .x = -1.0F, .y = -2.0F } ) );
    PCK_CHECK( a * 2.0F == 2.0F * a );
    PCK_CHECK( b / 2.0F == ( m::Vec2{ .x = 1.5F, .y = -2.0F } ) );
    m::Vec2 c = a;
    c += b;
    c -= a;
    c *= 2.0F;
    c /= 4.0F;
    PCK_CHECK( c == ( m::Vec2{ .x = 1.5F, .y = -2.0F } ) );
}

PCK_TEST_CASE( "Vec2 products and lengths" )
{
    constexpr m::Vec2 v{ .x = 3.0F, .y = 4.0F };
    PCK_CHECK_EQ( m::lengthSquared( v ), 25.0F );
    PCK_CHECK_NEAR( m::length( v ), 5.0F, 1e-6F );
    const m::Vec2 n = m::normalized( v );
    PCK_CHECK_NEAR( m::length( n ), 1.0F, 1e-6F );
    PCK_CHECK( m::normalized( m::Vec2{} ) == m::Vec2{} );
    PCK_CHECK_NEAR( m::dot( v, m::perpendicular( v ) ), 0.0F, 1e-6F );
    PCK_CHECK_NEAR( m::distance( m::Vec2{}, v ), 5.0F, 1e-6F );
    PCK_CHECK_EQ( m::distanceSquared( m::Vec2{ .x = 1.0F, .y = 1.0F }, m::Vec2{ .x = 4.0F, .y = 5.0F } ), 25.0F );
}

PCK_TEST_CASE( "Vec2 rotation and lerp" )
{
    const m::Vec2 r = m::rotated( m::Vec2{ .x = 1.0F, .y = 0.0F }, m::kPi / 2.0F );
    PCK_CHECK( m::approxEqual( r, m::Vec2{ .x = 0.0F, .y = 1.0F } ) );
    constexpr m::Vec2 mid = m::lerp( m::Vec2{ .x = 0.0F, .y = 0.0F }, m::Vec2{ .x = 10.0F, .y = -10.0F }, 0.5F );
    PCK_CHECK( mid == ( m::Vec2{ .x = 5.0F, .y = -5.0F } ) );
}

PCK_TEST_CASE( "Rect and scalar helpers" )
{
    constexpr m::Rect rect{ .min = { .x = -1.0F, .y = -2.0F }, .max = { .x = 3.0F, .y = 4.0F } };
    PCK_CHECK_EQ( rect.width(), 4.0F );
    PCK_CHECK_EQ( rect.height(), 6.0F );
    PCK_CHECK( rect.contains( { .x = 0.0F, .y = 0.0F } ) );
    PCK_CHECK( rect.contains( { .x = 3.0F, .y = 4.0F } ) );
    PCK_CHECK( !rect.contains( { .x = 3.1F, .y = 0.0F } ) );
    PCK_CHECK_EQ( m::clamp( 5.0F, 0.0F, 1.0F ), 1.0F );
    PCK_CHECK_EQ( m::clamp( -5.0F, 0.0F, 1.0F ), 0.0F );
    PCK_CHECK_EQ( m::clamp( 0.25F, 0.0F, 1.0F ), 0.25F );
    PCK_CHECK( m::approxEqual( 1.0F, 1.000001F ) );
    PCK_CHECK( !m::approxEqual( 1.0F, 1.1F ) );
}

PCK_TEST_CASE( "Vec3 arithmetic, cross product, normalization, and lerp" )
{
    constexpr m::Vec3 a{ .x = 1.0F, .y = 2.0F, .z = 3.0F };
    constexpr m::Vec3 b{ .x = 4.0F, .y = -2.0F, .z = 1.0F };
    PCK_CHECK( a + b == ( m::Vec3{ .x = 5.0F, .y = 0.0F, .z = 4.0F } ) );
    PCK_CHECK( a - b == ( m::Vec3{ .x = -3.0F, .y = 4.0F, .z = 2.0F } ) );
    PCK_CHECK( -a == ( m::Vec3{ .x = -1.0F, .y = -2.0F, .z = -3.0F } ) );
    PCK_CHECK( a * 2.0F == 2.0F * a );
    PCK_CHECK( a / 2.0F == ( m::Vec3{ .x = 0.5F, .y = 1.0F, .z = 1.5F } ) );
    m::Vec3 c = a;
    c += b;
    c -= a;
    c *= 2.0F;
    c /= 2.0F;
    PCK_CHECK( c == b );

    PCK_CHECK_EQ( m::dot( a, b ), 3.0F );
    PCK_CHECK( m::cross( m::Vec3{ .x = 0.0F, .y = 1.0F, .z = 0.0F }, m::Vec3{ .x = 0.0F, .y = 0.0F, .z = 1.0F } ) ==
               ( m::Vec3{ .x = 1.0F, .y = 0.0F, .z = 0.0F } ) );
    constexpr m::Vec3 v{ .x = 0.0F, .y = 3.0F, .z = 4.0F };
    PCK_CHECK_EQ( m::lengthSquared( v ), 25.0F );
    PCK_CHECK_NEAR( m::length( v ), 5.0F, 1e-6F );
    PCK_CHECK( m::approxEqual( m::normalized( v ), m::Vec3{ .x = 0.0F, .y = 0.6F, .z = 0.8F } ) );
    PCK_CHECK( m::normalized( m::Vec3{} ) == m::Vec3{} );
    PCK_CHECK_NEAR( m::distance( m::Vec3{}, v ), 5.0F, 1e-6F );
    PCK_CHECK_EQ(
        m::distanceSquared( m::Vec3{ .x = 1.0F, .y = 1.0F, .z = 1.0F }, m::Vec3{ .x = 1.0F, .y = 4.0F, .z = 5.0F } ),
        25.0F );
    PCK_CHECK( m::lerp( m::Vec3{ .x = 0.0F, .y = 0.0F, .z = 0.0F }, m::Vec3{ .x = 10.0F, .y = 20.0F, .z = 30.0F },
                        0.25F ) == ( m::Vec3{ .x = 2.5F, .y = 5.0F, .z = 7.5F } ) );
}

int main()
{
    return pck::test::runAll();
}
