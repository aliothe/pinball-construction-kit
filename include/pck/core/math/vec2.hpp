#pragma once

// Pure, constexpr 2D math primitives (Functional Core: no I/O, no global state).

#include <cmath>
#include <numbers>

namespace pck::core::math
{

inline constexpr float kPi = std::numbers::pi_v<float>;
inline constexpr float kDefaultEpsilon = 1.0e-5F;

[[nodiscard]] constexpr float clamp( const float value, const float lo, const float hi ) noexcept
{
    if( value < lo )
    {
        return lo;
    }
    return hi < value ? hi : value;
}

[[nodiscard]] constexpr float absf( const float value ) noexcept
{
    return value < 0.0F ? -value : value;
}

[[nodiscard]] constexpr bool approxEqual( const float a, const float b, const float epsilon = kDefaultEpsilon ) noexcept
{
    return absf( a - b ) <= epsilon;
}

struct Vec2
{
    float x{};
    float y{};

    [[nodiscard]] friend constexpr Vec2 operator+( const Vec2 a, const Vec2 b ) noexcept
    {
        return { .x = a.x + b.x, .y = a.y + b.y };
    }
    [[nodiscard]] friend constexpr Vec2 operator-( const Vec2 a, const Vec2 b ) noexcept
    {
        return { .x = a.x - b.x, .y = a.y - b.y };
    }
    [[nodiscard]] friend constexpr Vec2 operator-( const Vec2 a ) noexcept { return { .x = -a.x, .y = -a.y }; }
    [[nodiscard]] friend constexpr Vec2 operator*( const Vec2 a, const float s ) noexcept
    {
        return { .x = a.x * s, .y = a.y * s };
    }
    [[nodiscard]] friend constexpr Vec2 operator*( const float s, const Vec2 a ) noexcept { return a * s; }
    [[nodiscard]] friend constexpr Vec2 operator/( const Vec2 a, const float s ) noexcept
    {
        return { .x = a.x / s, .y = a.y / s };
    }

    constexpr Vec2& operator+=( const Vec2 o ) noexcept { return *this = *this + o; }
    constexpr Vec2& operator-=( const Vec2 o ) noexcept { return *this = *this - o; }
    constexpr Vec2& operator*=( const float s ) noexcept { return *this = *this * s; }
    constexpr Vec2& operator/=( const float s ) noexcept { return *this = *this / s; }

    [[nodiscard]] friend constexpr bool operator==( Vec2, Vec2 ) noexcept = default;
};

[[nodiscard]] constexpr float dot( const Vec2 a, const Vec2 b ) noexcept
{
    return a.x * b.x + a.y * b.y;
}
[[nodiscard]] constexpr float cross( const Vec2 a, const Vec2 b ) noexcept
{
    return a.x * b.y - a.y * b.x;
}
[[nodiscard]] constexpr float lengthSquared( const Vec2 v ) noexcept
{
    return dot( v, v );
}
[[nodiscard]] inline float length( const Vec2 v ) noexcept
{
    return std::sqrt( lengthSquared( v ) );
}

// Returns the unit vector of v, or the zero vector when v has zero length.
[[nodiscard]] inline Vec2 normalized( const Vec2 v ) noexcept
{
    const float len = length( v );
    return len > 0.0F ? v / len : Vec2{};
}

// Counter-clockwise perpendicular.
[[nodiscard]] constexpr Vec2 perpendicular( const Vec2 v ) noexcept
{
    return { .x = -v.y, .y = v.x };
}

// Rotates v counter-clockwise by radians.
[[nodiscard]] inline Vec2 rotated( const Vec2 v, const float radians ) noexcept
{
    const float c = std::cos( radians );
    const float s = std::sin( radians );
    return { .x = v.x * c - v.y * s, .y = v.x * s + v.y * c };
}

[[nodiscard]] constexpr float distanceSquared( const Vec2 a, const Vec2 b ) noexcept
{
    return lengthSquared( b - a );
}
[[nodiscard]] inline float distance( const Vec2 a, const Vec2 b ) noexcept
{
    return length( b - a );
}
[[nodiscard]] constexpr Vec2 lerp( const Vec2 a, const Vec2 b, const float t ) noexcept
{
    return a + ( b - a ) * t;
}

[[nodiscard]] constexpr bool approxEqual( const Vec2 a, const Vec2 b, const float epsilon = kDefaultEpsilon ) noexcept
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
    [[nodiscard]] constexpr bool contains( const Vec2 p ) const noexcept
    {
        return p.x >= min.x && p.x <= max.x && p.y >= min.y && p.y <= max.y;
    }

    [[nodiscard]] friend constexpr bool operator==( const Rect&, const Rect& ) noexcept = default;
};

} // namespace pck::core::math
