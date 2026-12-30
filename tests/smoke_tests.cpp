#include "test_framework.hpp"

#include <pck/core/math/vec2.hpp>
#include <pck/core/math/vec3.hpp>

namespace m = pck::core::math;

static_assert( m::dot( m::Vec2{ 1.0F, 2.0F }, m::Vec2{ 3.0F, 4.0F } ) == 11.0F );
static_assert( m::cross( m::Vec2{ 1.0F, 0.0F }, m::Vec2{ 0.0F, 1.0F } ) == 1.0F );
static_assert( m::Rect{ { 0.0F, 0.0F }, { 2.0F, 3.0F } }.contains( { 1.0F, 1.0F } ) );
static_assert( m::dot( m::Vec3{ 1.0F, 2.0F, 3.0F }, m::Vec3{ 4.0F, -5.0F, 6.0F } ) == 12.0F );
static_assert( m::cross( m::Vec3{ 1.0F, 0.0F, 0.0F }, m::Vec3{ 0.0F, 1.0F, 0.0F } ) == m::Vec3{ 0.0F, 0.0F, 1.0F } );
static_assert( m::Vec3{ 1.0F, 2.0F, 3.0F }.xy() == m::Vec2{ 1.0F, 2.0F } );

PCK_TEST_CASE( "Vec2 arithmetic" )
{
    const m::Vec2 a{ 1.0F, 2.0F };
    const m::Vec2 b{ 3.0F, -4.0F };
    PCK_CHECK( ( a + b ) == ( m::Vec2{ 4.0F, -2.0F } ) );
    PCK_CHECK( ( a - b ) == ( m::Vec2{ -2.0F, 6.0F } ) );
    PCK_CHECK( ( -a ) == ( m::Vec2{ -1.0F, -2.0F } ) );
    PCK_CHECK( ( a * 2.0F ) == ( 2.0F * a ) );
    PCK_CHECK( ( b / 2.0F ) == ( m::Vec2{ 1.5F, -2.0F } ) );
    m::Vec2 c = a;
    c += b;
    c -= a;
    c *= 2.0F;
    c /= 4.0F;
    PCK_CHECK( c == ( m::Vec2{ 1.5F, -2.0F } ) );
}

PCK_TEST_CASE( "Vec2 products and lengths" )
{
    const m::Vec2 v{ 3.0F, 4.0F };
    PCK_CHECK_EQ( m::lengthSquared( v ), 25.0F );
    PCK_CHECK_NEAR( m::length( v ), 5.0F, 1e-6F );
    const m::Vec2 n = m::normalized( v );
    PCK_CHECK_NEAR( m::length( n ), 1.0F, 1e-6F );
    PCK_CHECK( m::normalized( m::Vec2{} ) == m::Vec2{} );
    PCK_CHECK_NEAR( m::dot( v, m::perpendicular( v ) ), 0.0F, 1e-6F );
    PCK_CHECK_NEAR( m::distance( m::Vec2{}, v ), 5.0F, 1e-6F );
    PCK_CHECK_EQ( m::distanceSquared( m::Vec2{ 1.0F, 1.0F }, m::Vec2{ 4.0F, 5.0F } ), 25.0F );
}

PCK_TEST_CASE( "Vec2 rotation and lerp" )
{
    const m::Vec2 r = m::rotated( m::Vec2{ 1.0F, 0.0F }, m::kPi / 2.0F );
    PCK_CHECK( m::approxEqual( r, m::Vec2{ 0.0F, 1.0F } ) );
    const m::Vec2 mid = m::lerp( m::Vec2{ 0.0F, 0.0F }, m::Vec2{ 10.0F, -10.0F }, 0.5F );
    PCK_CHECK( mid == ( m::Vec2{ 5.0F, -5.0F } ) );
}

PCK_TEST_CASE( "Rect and scalar helpers" )
{
    const m::Rect rect{ { -1.0F, -2.0F }, { 3.0F, 4.0F } };
    PCK_CHECK_EQ( rect.width(), 4.0F );
    PCK_CHECK_EQ( rect.height(), 6.0F );
    PCK_CHECK( rect.contains( { 0.0F, 0.0F } ) );
    PCK_CHECK( rect.contains( { 3.0F, 4.0F } ) );
    PCK_CHECK( !rect.contains( { 3.1F, 0.0F } ) );
    PCK_CHECK_EQ( m::clamp( 5.0F, 0.0F, 1.0F ), 1.0F );
    PCK_CHECK_EQ( m::clamp( -5.0F, 0.0F, 1.0F ), 0.0F );
    PCK_CHECK_EQ( m::clamp( 0.25F, 0.0F, 1.0F ), 0.25F );
    PCK_CHECK( m::approxEqual( 1.0F, 1.000001F ) );
    PCK_CHECK( !m::approxEqual( 1.0F, 1.1F ) );
}

PCK_TEST_CASE( "Vec3 arithmetic, cross product, normalization, and lerp" )
{
    const m::Vec3 a{ 1.0F, 2.0F, 3.0F };
    const m::Vec3 b{ 4.0F, -2.0F, 1.0F };
    PCK_CHECK( ( a + b ) == ( m::Vec3{ 5.0F, 0.0F, 4.0F } ) );
    PCK_CHECK( ( a - b ) == ( m::Vec3{ -3.0F, 4.0F, 2.0F } ) );
    PCK_CHECK( ( -a ) == ( m::Vec3{ -1.0F, -2.0F, -3.0F } ) );
    PCK_CHECK( ( a * 2.0F ) == ( 2.0F * a ) );
    PCK_CHECK( ( a / 2.0F ) == ( m::Vec3{ 0.5F, 1.0F, 1.5F } ) );
    m::Vec3 c = a;
    c += b;
    c -= a;
    c *= 2.0F;
    c /= 2.0F;
    PCK_CHECK( c == b );

    PCK_CHECK_EQ( m::dot( a, b ), 3.0F );
    PCK_CHECK( m::cross( m::Vec3{ 0.0F, 1.0F, 0.0F }, m::Vec3{ 0.0F, 0.0F, 1.0F } ) ==
               ( m::Vec3{ 1.0F, 0.0F, 0.0F } ) );
    const m::Vec3 v{ 0.0F, 3.0F, 4.0F };
    PCK_CHECK_EQ( m::lengthSquared( v ), 25.0F );
    PCK_CHECK_NEAR( m::length( v ), 5.0F, 1e-6F );
    PCK_CHECK( m::approxEqual( m::normalized( v ), m::Vec3{ 0.0F, 0.6F, 0.8F } ) );
    PCK_CHECK( m::normalized( m::Vec3{} ) == m::Vec3{} );
    PCK_CHECK_NEAR( m::distance( m::Vec3{}, v ), 5.0F, 1e-6F );
    PCK_CHECK_EQ( m::distanceSquared( m::Vec3{ 1.0F, 1.0F, 1.0F }, m::Vec3{ 1.0F, 4.0F, 5.0F } ), 25.0F );
    PCK_CHECK( m::lerp( m::Vec3{ 0.0F, 0.0F, 0.0F }, m::Vec3{ 10.0F, 20.0F, 30.0F }, 0.25F ) ==
               ( m::Vec3{ 2.5F, 5.0F, 7.5F } ) );
}

int main()
{
    return pck::test::runAll();
}
