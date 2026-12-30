#pragma once

// Plain-data ECS components for interactive pinball mechanics (Functional Core).

#include <pck/core/ecs/entity.hpp>
#include <pck/core/math/vec2.hpp>
#include <pck/core/physics/components.hpp>
#include <pck/core/table/table_definition.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace pck::core::mechanics
{

struct Flipper
{
    std::string id{};
    table::FlipperSide side{ table::FlipperSide::Left };
    math::Vec2 pivot{};
    float length{};
    float baseRadius{};
    float tipRadius{};
    float restAngleRad{};
    float activeAngleRad{};
    float angularSpeedRadPerSec{};
    float currentAngleRad{};
    float prevAngleRad{};
    float angularVelocityRadPerSec{ 0.0F };
    float restitution{ 0.6F };
    bool inputEnabled{ true };
    float z{ 0.0F };
    float height{ 22.0F };

    [[nodiscard]] friend bool operator==( const Flipper&, const Flipper& ) = default;
};

struct Plunger
{
    std::string id{};
    math::Vec2 position{};
    float width{};
    float height{};
    float maxPullDistance{};
    float maxLaunchSpeed{};
    math::Rect laneRect{};
    float currentPull{ 0.0F };
    bool wasReleased{ false };
    float z{ 0.0F };
    float zHeight{ 20.0F };

    [[nodiscard]] friend bool operator==( const Plunger&, const Plunger& ) = default;
};

struct PopBumper
{
    std::string id{};
    math::Vec2 position{};
    float radius{};
    float kickImpulse{};
    std::uint32_t points{};
    std::string soundKey{};
    std::string lampTag{};
    float flashTimer{ 0.0F };
    float cooldownTimer{ 0.0F };
    float z{ 0.0F };
    float height{ 26.0F };

    [[nodiscard]] friend bool operator==( const PopBumper&, const PopBumper& ) = default;
};

struct Slingshot
{
    std::string id{};
    math::Vec2 a{};
    math::Vec2 b{};
    math::Vec2 c{};
    std::uint32_t activeEdge{ 0U };
    float kickImpulse{};
    std::uint32_t points{};
    std::string soundKey{};
    std::string lampTag{};
    float flashTimer{ 0.0F };
    float cooldownTimer{ 0.0F };
    float z{ 0.0F };
    float height{ 24.0F };

    [[nodiscard]] friend bool operator==( const Slingshot&, const Slingshot& ) = default;
};

/// Links each triangle-edge SegmentCollider entity back to its owning Slingshot entity.
struct SlingshotEdge
{
    ecs::Entity slingshotEntity{ ecs::kNullEntity };
    std::uint32_t edgeIndex{ 0U };
    bool isActiveEdge{ false };

    [[nodiscard]] friend constexpr bool operator==( const SlingshotEdge&, const SlingshotEdge& ) noexcept = default;
};

struct Target
{
    std::string id{};
    math::Vec2 start{};
    math::Vec2 end{};
    table::TargetKind kind{ table::TargetKind::Standup };
    std::string bankId{};
    std::uint32_t points{};
    std::string soundKey{};
    std::string lampTag{};
    bool dropped{ false };
    float flashTimer{ 0.0F };
    float cooldownTimer{ 0.0F };
    float z{ 0.0F };
    float height{ 24.0F };

    [[nodiscard]] friend bool operator==( const Target&, const Target& ) = default;
};

struct DropTargetBank
{
    std::string bankId{};
    std::vector<ecs::Entity> targets{};
    float resetDelaySeconds{ 0.6F };
    float resetTimer{ 0.0F };
    bool pendingReset{ false };
    std::uint32_t completions{ 0U };

    [[nodiscard]] friend bool operator==( const DropTargetBank&, const DropTargetBank& ) = default;
};

struct RolloverSwitch
{
    std::string id{};
    math::Vec2 position{};
    float radius{};
    std::uint32_t points{};
    std::string tag{};
    std::string soundKey{};
    std::string lampTag{};
    bool occupied{ false };
    float flashTimer{ 0.0F };
    float z{ 0.0F };
    float height{ 4.0F };

    [[nodiscard]] friend bool operator==( const RolloverSwitch&, const RolloverSwitch& ) = default;
};

struct Spinner
{
    std::string id{};
    math::Vec2 center{};
    float width{};
    float angleRad{};
    float spinAngleRad{ 0.0F };
    float spinVelocity{ 0.0F };
    float spinAccumulator{ 0.0F };
    std::uint32_t pointsPerSpin{};
    std::string soundKey{};
    float z{ 0.0F };
    float height{ 28.0F };

    [[nodiscard]] friend bool operator==( const Spinner&, const Spinner& ) = default;
};

struct KickoutSaucer
{
    std::string id{};
    math::Vec2 position{};
    float radius{};
    float holdSeconds{};
    math::Vec2 ejectVelocity{};
    std::uint32_t points{};
    std::string soundKey{};
    std::string lampTag{};
    ecs::Entity capturedBall{ ecs::kNullEntity };
    float holdTimer{ 0.0F };
    float cooldownTimer{ 0.0F };
    float flashTimer{ 0.0F };
    float z{ 0.0F };
    float height{ 18.0F };

    [[nodiscard]] friend bool operator==( const KickoutSaucer&, const KickoutSaucer& ) = default;
};

struct DrainZone
{
    math::Rect rect{};
    float z{ 0.0F };
    float height{ 32.0F };

    [[nodiscard]] friend constexpr bool operator==( const DrainZone&, const DrainZone& ) noexcept = default;
};

struct Lamp
{
    std::string id{};
    math::Vec2 position{};
    float radius{};
    std::string color{};
    std::string groupTag{};
    table::LampMode mode{ table::LampMode::Off };
    float intensity{ 0.0F };
    float flashTimer{ 0.0F };
    float z{ 0.0F };
    float height{ 4.0F };

    [[nodiscard]] friend bool operator==( const Lamp&, const Lamp& ) = default;
};

struct RampSensor
{
    std::string id{};
    std::string soundKey{};
    std::string lampTag{};
    std::uint32_t pointsAwarded{ 500U };
    float flashTimer{ 0.0F };
    std::vector<ecs::Entity> activeBalls{};

    [[nodiscard]] friend bool operator==( const RampSensor&, const RampSensor& ) = default;
};

struct TableWorldHandle
{
    physics::TablePhysicsConfig physicsConfig{};
    math::Vec2 ballSpawnPosition{};
    float ballRadius{ 10.0F };
    float ballMass{ 1.0F };
    std::vector<ecs::Entity> wallEntities{};
    std::vector<ecs::Entity> arcWallEntities{};
    std::vector<ecs::Entity> gateEntities{};
    std::vector<ecs::Entity> flipperEntities{};
    ecs::Entity plungerEntity{ ecs::kNullEntity };
    std::vector<ecs::Entity> bumperEntities{};
    std::vector<ecs::Entity> slingshotEntities{};
    std::vector<ecs::Entity> slingshotEdgeEntities{};
    std::vector<ecs::Entity> targetEntities{};
    std::vector<ecs::Entity> dropBankEntities{};
    std::vector<ecs::Entity> rolloverEntities{};
    std::vector<ecs::Entity> spinnerEntities{};
    std::vector<ecs::Entity> saucerEntities{};
    ecs::Entity drainEntity{ ecs::kNullEntity };
    std::vector<ecs::Entity> lampEntities{};
    std::vector<ecs::Entity> rampEntities{};
    std::vector<ecs::Entity> upperPlayfieldEntities{};
};

} // namespace pck::core::mechanics
