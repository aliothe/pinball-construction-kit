#pragma once

// Plain-data ECS components for 2D pinball physics (Functional Core).

#include <pck/core/ecs/entity.hpp>
#include <pck/core/math/vec2.hpp>
#include <pck/core/math/vec3.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace pck::core::physics
{

/// Returns true when a ball occupying `[ballZ, ballZ + 2 * ballRadius]` overlaps `[zMin, zMax]`.
[[nodiscard]] constexpr bool spansOverlapZ(const float ballZ, const float ballRadius, const float zMin, const float zMax ) noexcept
{
    return ballZ < zMax && ballZ + 2.0F * ballRadius > zMin;
}

struct Transform2D
{
    math::Vec2 position{};
    float rotationRad{ 0.0F };

    [[nodiscard]] friend constexpr bool operator==( const Transform2D&, const Transform2D& ) noexcept = default;
};

struct Velocity2D
{
    math::Vec2 linear{};
    float angularRadPerSec{ 0.0F };

    [[nodiscard]] friend constexpr bool operator==( const Velocity2D&, const Velocity2D& ) noexcept = default;
};

struct Ball
{
    float radius{ 10.0F };
    float mass{ 1.0F };
    bool active{ true };
    bool captured{ false };
    float z{ 0.0F };
    float vz{ 0.0F };
    ecs::Entity activeRamp{ ecs::kNullEntity };

    [[nodiscard]] friend constexpr bool operator==( const Ball&, const Ball& ) noexcept = default;
};

struct PhysicsMaterial
{
    float restitution{ 0.5F };
    float friction{ 0.05F };
    float kickImpulse{ 0.0F };

    [[nodiscard]] friend constexpr bool operator==( const PhysicsMaterial&,
                                                    const PhysicsMaterial& ) noexcept = default;
};

struct ColliderTag
{
    std::string id{};
    std::string soundKey{};

    [[nodiscard]] friend bool operator==( const ColliderTag&, const ColliderTag& ) = default;
};

struct CircleCollider
{
    math::Vec2 center{};
    float radius{};
    bool enabled{ true };
    float zMin{ 0.0F };
    float zMax{ 30.0F };

    [[nodiscard]] friend constexpr bool operator==( const CircleCollider&, const CircleCollider& ) noexcept = default;
};

struct SegmentCollider
{
    math::Vec2 start{};
    math::Vec2 end{};
    bool enabled{ true };
    float zMin{ 0.0F };
    float zMax{ 30.0F };

    [[nodiscard]] friend constexpr bool operator==( const SegmentCollider&,
                                                    const SegmentCollider& ) noexcept = default;
};

struct ArcCollider
{
    math::Vec2 center{};
    float radius{};
    float startAngleRad{};
    float endAngleRad{};
    bool enabled{ true };
    float zMin{ 0.0F };
    float zMax{ 30.0F };

    [[nodiscard]] friend constexpr bool operator==( const ArcCollider&, const ArcCollider& ) noexcept = default;
};

struct CapsuleCollider
{
    math::Vec2 start{};
    math::Vec2 end{};
    float startRadius{};
    float endRadius{};
    bool enabled{ true };
    float zMin{ 0.0F };
    float zMax{ 30.0F };

    [[nodiscard]] friend constexpr bool operator==( const CapsuleCollider&,
                                                    const CapsuleCollider& ) noexcept = default;
};

struct OneWayGate
{
    math::Vec2 start{};
    math::Vec2 end{};
    math::Vec2 allowedDirection{};
    bool enabled{ true };
    float zMin{ 0.0F };
    float zMax{ 30.0F };

    [[nodiscard]] friend constexpr bool operator==( const OneWayGate&, const OneWayGate& ) noexcept = default;
};

struct RampSurface
{
    std::string id{};
    std::vector<math::Vec3> points{};
    float width{ 34.0F };
    float wallHeight{ 18.0F };
    float restitution{ 0.35F };
    float friction{ 0.04F };
    bool oneWay{ false };
    bool enabled{ true };

    [[nodiscard]] friend bool operator==( const RampSurface&, const RampSurface& ) = default;
};

struct UpperDeckSurface
{
    std::string id{};
    math::Rect bounds{};
    float z{ 40.0F };
    float thickness{ 6.0F };
    bool enabled{ true };

    [[nodiscard]] friend bool operator==( const UpperDeckSurface&, const UpperDeckSurface& ) = default;
};

struct TablePhysicsConfig
{
    math::Vec2 gravity{ .x = 0.0F, .y = 980.0F };
    float rollingDrag{ 0.08F };
    float maxBallSpeed{ 2400.0F };
    std::uint32_t substeps{ 4U };
    float nudgeImpulse{ 220.0F };
    float nudgeTiltStep{ 1.0F };
    float nudgeDecayPerSec{ 0.45F };
    float tiltWarningThreshold{ 2.0F };
    float tiltLockoutThreshold{ 3.0F };
    float gravityZ{ -1800.0F };
    float floorRestitution{ 0.25F };

    [[nodiscard]] friend constexpr bool operator==( const TablePhysicsConfig&,
                                                    const TablePhysicsConfig& ) noexcept = default;
};

struct NudgeState
{
    float tiltHeat{ 0.0F };
    std::uint32_t warningsIssued{ 0U };
    bool tilted{ false };
    bool prevNudgeLeft{ false };
    bool prevNudgeRight{ false };
    bool prevNudgeUp{ false };

    [[nodiscard]] friend constexpr bool operator==( const NudgeState&, const NudgeState& ) noexcept = default;
};

} // namespace pck::core::physics
