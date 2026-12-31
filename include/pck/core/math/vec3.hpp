#pragma once

// Pure, constexpr 3D math primitives (Functional Core: no I/O, no global state).

#include <pck/core/math/vec2.hpp>

#include <cmath>

namespace pck::core::math
{

struct Vec3
{
    float x{ 0.0F };
    float y{ 0.0F };
    float z{ 0.0F };

    [[nodiscard]] constexpr Vec2 xy() const noexcept { return { .x = x, .y = y }; }

    [[nodiscard]] friend constexpr Vec3 operator+( const Vec3 a, const Vec3 b ) noexcept
    {
        return { .x = a.x + b.x, .y = a.y + b.y, .z = a.z + b.z };
    }
    [[nodiscard]] friend constexpr Vec3 operator-( const Vec3 a, const Vec3 b ) noexcept
    {
        return { .x = a.x - b.x, .y = a.y - b.y, .z = a.z - b.z };
    }
    [[nodiscard]] friend constexpr Vec3 operator-( const Vec3 a ) noexcept
    {
        return { .x = -a.x, .y = -a.y, .z = -a.z };
    }
    [[nodiscard]] friend constexpr Vec3 operator*( const Vec3 a, const float s ) noexcept
    {
        return { .x = a.x * s, .y = a.y * s, .z = a.z * s };
    }
    [[nodiscard]] friend constexpr Vec3 operator*( const float s, const Vec3 a ) noexcept { return a * s; }
    [[nodiscard]] friend constexpr Vec3 operator/( const Vec3 a, const float s ) noexcept
    {
        return { .x = a.x / s, .y = a.y / s, .z = a.z / s };
    }

    constexpr Vec3& operator+=( const Vec3 o ) noexcept { return *this = *this + o; }
    constexpr Vec3& operator-=( const Vec3 o ) noexcept { return *this = *this - o; }
    constexpr Vec3& operator*=( const float s ) noexcept { return *this = *this * s; }
    constexpr Vec3& operator/=( const float s ) noexcept { return *this = *this / s; }

    [[nodiscard]] friend constexpr bool operator==( Vec3, Vec3 ) noexcept = default;
};

[[nodiscard]] constexpr float dot( const Vec3 a, const Vec3 b ) noexcept
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

[[nodiscard]] constexpr Vec3 cross( const Vec3 a, const Vec3 b ) noexcept
{
    return {
        .x = a.y * b.z - a.z * b.y,
        .y = a.z * b.x - a.x * b.z,
        .z = a.x * b.y - a.y * b.x,
    };
}

[[nodiscard]] constexpr float lengthSquared( const Vec3 v ) noexcept
{
    return dot( v, v );
}
[[nodiscard]] inline float length( const Vec3 v ) noexcept
{
    return std::sqrt( lengthSquared( v ) );
}

// Returns the unit vector of v, or the zero vector when v has zero length.
[[nodiscard]] inline Vec3 normalized( const Vec3 v ) noexcept
{
    const float len = length( v );
    return len > 0.0F ? v / len : Vec3{};
}

[[nodiscard]] constexpr float distanceSquared( const Vec3 a, const Vec3 b ) noexcept
{
    return lengthSquared( b - a );
}
[[nodiscard]] inline float distance( const Vec3 a, const Vec3 b ) noexcept
{
    return length( b - a );
}
[[nodiscard]] constexpr Vec3 lerp( const Vec3 a, const Vec3 b, const float t ) noexcept
{
    return a + ( b - a ) * t;
}

[[nodiscard]] constexpr bool approxEqual( const Vec3 a, const Vec3 b, const float epsilon = kDefaultEpsilon ) noexcept
{
    return approxEqual( a.x, b.x, epsilon ) && approxEqual( a.y, b.y, epsilon ) && approxEqual( a.z, b.z, epsilon );
}

} // namespace pck::core::math
