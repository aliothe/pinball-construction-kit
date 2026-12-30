#pragma once

// Pure, constexpr 2D math primitives (Functional Core: no I/O, no global state).

#include <cmath>

namespace pck::core::math
{

inline constexpr float kPi = 3.14159265358979323846F;
inline constexpr float kDefaultEpsilon = 1.0e-5F;

[[nodiscard]] constexpr float clamp( float value, float lo, float hi ) noexcept
{
    return value < lo ? lo : ( hi < value ? hi : value );
}

[[nodiscard]] constexpr float absf( float value ) noexcept
{
    return value < 0.0F ? -value : value;
}

[[nodiscard]] constexpr bool approxEqual( float a, float b, float epsilon = kDefaultEpsilon ) noexcept
{
    return absf( a - b ) <= epsilon;
}

struct Vec2
{
    float x{};
    float y{};

    [[nodiscard]] friend constexpr Vec2 operator+( Vec2 a, Vec2 b ) noexcept { return { a.x + b.x, a.y + b.y }; }
    [[nodiscard]] friend constexpr Vec2 operator-( Vec2 a, Vec2 b ) noexcept { return { a.x - b.x, a.y - b.y }; }
    [[nodiscard]] friend constexpr Vec2 operator-( Vec2 a ) noexcept { return { -a.x, -a.y }; }
    [[nodiscard]] friend constexpr Vec2 operator*( Vec2 a, float s ) noexcept { return { a.x * s, a.y * s }; }
    [[nodiscard]] friend constexpr Vec2 operator*( float s, Vec2 a ) noexcept { return a * s; }
    [[nodiscard]] friend constexpr Vec2 operator/( Vec2 a, float s ) noexcept { return { a.x / s, a.y / s }; }

    constexpr Vec2& operator+=( Vec2 o ) noexcept { return *this = *this + o; }
    constexpr Vec2& operator-=( Vec2 o ) noexcept { return *this = *this - o; }
    constexpr Vec2& operator*=( float s ) noexcept { return *this = *this * s; }
    constexpr Vec2& operator/=( float s ) noexcept { return *this = *this / s; }

    [[nodiscard]] friend constexpr bool operator==( Vec2, Vec2 ) noexcept = default;
};

[[nodiscard]] constexpr float dot( Vec2 a, Vec2 b ) noexcept { return a.x * b.x + a.y * b.y; }
[[nodiscard]] constexpr float cross( Vec2 a, Vec2 b ) noexcept { return a.x * b.y - a.y * b.x; }
[[nodiscard]] constexpr float lengthSquared( Vec2 v ) noexcept { return dot( v, v ); }
[[nodiscard]] inline float length( Vec2 v ) noexcept { return std::sqrt( lengthSquared( v ) ); }

// Returns the unit vector of v, or the zero vector when v has zero length.
[[nodiscard]] inline Vec2 normalized( Vec2 v ) noexcept
{
    const float len = length( v );
    return len > 0.0F ? v / len : Vec2{};
}

// Counter-clockwise perpendicular.
[[nodiscard]] constexpr Vec2 perpendicular( Vec2 v ) noexcept { return { -v.y, v.x }; }

// Rotates v counter-clockwise by radians.
[[nodiscard]] inline Vec2 rotated( Vec2 v, float radians ) noexcept
{
    const float c = std::cos( radians );
    const float s = std::sin( radians );
    return { v.x * c - v.y * s, v.x * s + v.y * c };
}

[[nodiscard]] constexpr float distanceSquared( Vec2 a, Vec2 b ) noexcept { return lengthSquared( b - a ); }
[[nodiscard]] inline float distance( Vec2 a, Vec2 b ) noexcept { return length( b - a ); }
[[nodiscard]] constexpr Vec2 lerp( Vec2 a, Vec2 b, float t ) noexcept { return a + ( b - a ) * t; }

[[nodiscard]] constexpr bool approxEqual( Vec2 a, Vec2 b, float epsilon = kDefaultEpsilon ) noexcept
{
    return approxEqual( a.x, b.x, epsilon ) && approxEqual( a.y, b.y, epsilon );
}

// Axis-aligned rectangle; passive data, callers keep min <= max.
struct Rect
{
    Vec2 min{};
    Vec2 max{};

    [[nodiscard]] constexpr float width() const noexcept { return max.x - min.x; }
    [[nodiscard]] constexpr float height() const noexcept { return max.y - min.y; }
    [[nodiscard]] constexpr bool contains( Vec2 p ) const noexcept
    {
        return p.x >= min.x && p.x <= max.x && p.y >= min.y && p.y <= max.y;
    }

    [[nodiscard]] friend constexpr bool operator==( const Rect&, const Rect& ) noexcept = default;
};

} // namespace pck::core::math
