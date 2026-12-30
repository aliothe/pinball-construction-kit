#pragma once

// Immutable render and audio snapshot types for shells (WASM/Canvas/Audio) (Functional Core).

#include <pck/core/math/vec2.hpp>
#include <pck/core/table/table_definition.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace pck::core::snapshot
{

enum class GamePhase : std::uint8_t
{
    Attract,
    ReadyToLaunch,
    BallInPlay,
    BallDrained,
    GameOver,
};

struct BallSnapshot
{
    math::Vec2 position{};
    float radius{};
    math::Vec2 velocity{};
    float z{ 0.0F };
    float vz{ 0.0F };

    [[nodiscard]] friend constexpr bool operator==( const BallSnapshot&, const BallSnapshot& ) noexcept = default;
};

struct FlipperSnapshot
{
    std::string id{};
    table::FlipperSide side{ table::FlipperSide::Left };
    math::Vec2 pivot{};
    float length{};
    float baseRadius{};
    float tipRadius{};
    float currentAngleRad{};
    float z{ 0.0F };
    float height{ 22.0F };

    [[nodiscard]] friend bool operator==( const FlipperSnapshot&, const FlipperSnapshot& ) = default;
};

struct PlungerSnapshot
{
    std::string id{};
    math::Vec2 position{};
    float width{};
    float height{};
    float pullRatio{ 0.0F };

    [[nodiscard]] friend bool operator==( const PlungerSnapshot&, const PlungerSnapshot& ) = default;
};

struct BumperSnapshot
{
    std::string id{};
    math::Vec2 position{};
    float radius{};
    float flashIntensity{ 0.0F };
    float z{ 0.0F };
    float height{ 26.0F };

    [[nodiscard]] friend bool operator==( const BumperSnapshot&, const BumperSnapshot& ) = default;
};

struct SlingshotSnapshot
{
    std::string id{};
    float flashIntensity{ 0.0F };

    [[nodiscard]] friend bool operator==( const SlingshotSnapshot&, const SlingshotSnapshot& ) = default;
};

struct TargetSnapshot
{
    std::string id{};
    table::TargetKind kind{ table::TargetKind::Standup };
    std::string bankId{};
    bool dropped{ false };
    float flashIntensity{ 0.0F };
    float z{ 0.0F };
    float height{ 24.0F };

    [[nodiscard]] friend bool operator==( const TargetSnapshot&, const TargetSnapshot& ) = default;
};

struct RolloverSnapshot
{
    std::string id{};
    bool occupied{ false };
    float flashIntensity{ 0.0F };

    [[nodiscard]] friend bool operator==( const RolloverSnapshot&, const RolloverSnapshot& ) = default;
};

struct SpinnerSnapshot
{
    std::string id{};
    float spinAngleRad{ 0.0F };
    float spinVelocity{ 0.0F };

    [[nodiscard]] friend bool operator==( const SpinnerSnapshot&, const SpinnerSnapshot& ) = default;
};

struct SaucerSnapshot
{
    std::string id{};
    bool hasBall{ false };
    float flashIntensity{ 0.0F };

    [[nodiscard]] friend bool operator==( const SaucerSnapshot&, const SaucerSnapshot& ) = default;
};

struct LampSnapshot
{
    std::string id{};
    math::Vec2 position{};
    float radius{};
    std::string color{};
    std::string groupTag{};
    float intensity{ 0.0F };
    float z{ 0.0F };
    float height{ 4.0F };

    [[nodiscard]] friend bool operator==( const LampSnapshot&, const LampSnapshot& ) = default;
};

struct HudSnapshot
{
    std::uint64_t score{ 0U };
    std::uint64_t highScore{ 0U };
    std::uint32_t ballNumber{ 0U };
    std::uint32_t ballsRemaining{ 0U };
    std::uint32_t totalBalls{ 0U };
    std::uint32_t multiplier{ 1U };
    std::uint32_t comboCount{ 0U };
    std::uint32_t activeBallCount{ 0U };
    GamePhase phase{ GamePhase::Attract };
    bool ballSaveActive{ false };
    float ballSaveRemainingSeconds{ 0.0F };
    bool tilted{ false };
    std::uint32_t tiltWarnings{ 0U };
    std::string statusBanner{};

    [[nodiscard]] friend bool operator==( const HudSnapshot&, const HudSnapshot& ) = default;
};

struct AudioCue
{
    std::string soundKey{};
    float volume{ 1.0F };
    float pitch{ 1.0F };

    [[nodiscard]] friend bool operator==( const AudioCue&, const AudioCue& ) = default;
};

struct RenderSnapshot
{
    std::uint64_t tickIndex{ 0U };
    float elapsedSeconds{ 0.0F };
    HudSnapshot hud{};
    std::vector<BallSnapshot> balls{};
    std::vector<FlipperSnapshot> flippers{};
    std::vector<PlungerSnapshot> plungers{};
    std::vector<BumperSnapshot> bumpers{};
    std::vector<SlingshotSnapshot> slingshots{};
    std::vector<TargetSnapshot> targets{};
    std::vector<RolloverSnapshot> rollovers{};
    std::vector<SpinnerSnapshot> spinners{};
    std::vector<SaucerSnapshot> saucers{};
    std::vector<LampSnapshot> lamps{};

    [[nodiscard]] friend bool operator==( const RenderSnapshot&, const RenderSnapshot& ) = default;
};

} // namespace pck::core::snapshot
