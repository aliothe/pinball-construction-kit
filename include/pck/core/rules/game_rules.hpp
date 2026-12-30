#pragma once

// Game rules, scoring, ball-save, multiball, tilt, and lamp animation (Functional Core).

#include <pck/core/ecs/registry.hpp>
#include <pck/core/ecs/scheduler.hpp>
#include <pck/core/mechanics/components.hpp>
#include <pck/core/physics/components.hpp>
#include <pck/core/snapshot/render_snapshot.hpp>
#include <pck/core/table/table_definition.hpp>

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

namespace pck::core::rules
{

enum class LampPattern : std::uint8_t
{
    Off,
    Solid,
    Blink,
    Pulse,
    Chase,
};

struct GameState
{
    snapshot::GamePhase phase{ snapshot::GamePhase::Attract };
    std::uint64_t score{ 0U };
    std::uint64_t highScore{ 0U };
    std::uint32_t ballNumber{ 0U };
    std::uint32_t ballsRemaining{ 0U };
    std::uint32_t totalBalls{ 3U };
    std::uint32_t multiplier{ 1U };
    std::uint32_t comboCount{ 0U };
    float comboTimer{ 0.0F };
    float ballSaveTimer{ 0.0F };
    bool ballSaveArmed{ false };
    bool extraBallAwarded{ false };
    bool multiballActive{ false };
    std::uint32_t tiltWarnings{ 0U };
    bool tilted{ false };
    float drainPauseTimer{ 0.0F };
    float elapsedSeconds{ 0.0F };
    std::string statusBanner{ "PRESS START" };
    float statusBannerTimer{ 0.0F };
    std::map<std::string, std::uint32_t> dropBankCompletions{};

    [[nodiscard]] friend bool operator==( const GameState&, const GameState& ) = default;
};

/// Transitions `state` to ReadyToLaunch, resets per-game counters, clears active balls,
/// resets targets/flippers/nudges, and spawns the first ball in the shooter lane.
void startNewGame( const table::TableDefinition& table, const mechanics::TableWorldHandle& world,
                   ecs::Registry& registry, GameState& state, physics::NudgeState& nudgeState );

/// Resets `state` to Attract while preserving `state.highScore`.
void resetToAttract( const table::TableDefinition& table, const mechanics::TableWorldHandle& world,
                     ecs::Registry& registry, GameState& state, physics::NudgeState& nudgeState );

/// Advances game rules, scoring, combos, multipliers, extra ball, multiball, tilt, and ball lifecycle.
void stepRules(const ecs::StepContext& ctx, const table::TableDefinition& table, const mechanics::TableWorldHandle& world,
                GameState& state, physics::NudgeState& nudgeState );

/// Pure deterministic lamp intensity evaluation for a given pattern, phase, and hit-flash timer.
[[nodiscard]] float evaluateLampIntensity( LampPattern pattern, float elapsedSeconds, std::size_t lampIndex,
                                           float flashTimer ) noexcept;

/// Updates all Lamp entities in `registry` deterministically based on `state` and `dt`.
void updateLamps( ecs::Registry& registry, const GameState& state, float dt );

} // namespace pck::core::rules
