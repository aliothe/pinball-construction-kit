#pragma once

// Pure 2D continuous collision detection (CCD) sweep queries.

#include <pck/core/math/vec2.hpp>
#include <pck/core/physics/components.hpp>

#include <optional>

namespace pck::core::physics
{

struct SweepHit
{
    float toi{ 1.0F };
    math::Vec2 point{};
    math::Vec2 normal{};
    float penetration{ 0.0F };

    [[nodiscard]] friend constexpr bool operator==( const SweepHit&, const SweepHit& ) noexcept = default;
};

[[nodiscard]] std::optional<SweepHit> sweepCircleVsSegment( math::Vec2 startPos, math::Vec2 delta, float radius,
                                                            math::Vec2 a, math::Vec2 b ) noexcept;

[[nodiscard]] std::optional<SweepHit> sweepCircleVsCircle( math::Vec2 startPos, math::Vec2 delta, float radius,
                                                           math::Vec2 center, float otherRadius ) noexcept;

[[nodiscard]] std::optional<SweepHit> sweepCircleVsCapsule( math::Vec2 startPos, math::Vec2 delta, float radius,
                                                            const CapsuleCollider& capsule ) noexcept;

[[nodiscard]] std::optional<SweepHit> sweepCircleVsArc( math::Vec2 startPos, math::Vec2 delta, float radius,
                                                        const ArcCollider& arc ) noexcept;

[[nodiscard]] std::optional<SweepHit> sweepCircleVsMovingCircle( math::Vec2 posA, math::Vec2 deltaA, float radiusA,
                                                                 math::Vec2 posB, math::Vec2 deltaB,
                                                                 float radiusB ) noexcept;

} // namespace pck::core::physics
