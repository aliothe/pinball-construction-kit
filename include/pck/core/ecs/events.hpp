#pragma once

// Immutable per-tick input and typed simulation events (plain data).

#include <pck/core/ecs/entity.hpp>
#include <pck/core/math/vec2.hpp>

#include <cstdint>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace pck::core::ecs
{

/// Player input sampled once per fixed tick by the shell.
struct InputSnapshot
{
    bool leftFlipperHeld{ false };
    bool rightFlipperHeld{ false };
    float plungerPull{ 0.0F }; ///< Normalized pull in [0, 1].
    bool plungerReleased{ false };
    bool nudgeLeft{ false };
    bool nudgeRight{ false };
    bool nudgeUp{ false };
    bool startPressed{ false };
    bool restartPressed{ false };

    [[nodiscard]] friend bool operator==( const InputSnapshot&, const InputSnapshot& ) = default;
};

struct WallHitEvent
{
    Entity ball{};
    Entity wall{};
    math::Vec2 point{};
    float impactSpeed{ 0.0F };
};

struct FlipperHitEvent
{
    Entity ball{};
    Entity flipper{};
    math::Vec2 point{};
    float impactSpeed{ 0.0F };
};

struct BumperHitEvent
{
    Entity ball{};
    Entity bumper{};
};

struct SlingshotHitEvent
{
    Entity ball{};
    Entity slingshot{};
};

struct TargetHitEvent
{
    Entity ball{};
    Entity target{};
    bool dropped{ false };
};

struct RolloverEvent
{
    Entity ball{};
    Entity rollover{};
};

struct SpinnerEvent
{
    Entity spinner{};
    std::uint32_t spins{ 0 };
};

struct SaucerEvent
{
    Entity ball{};
    Entity saucer{};
    bool ejected{ false };
};

struct BallLaunchedEvent
{
    Entity ball{};
    float speed{ 0.0F };
};

struct BallDrainedEvent
{
    Entity ball{};
};

struct TiltEvent
{
    bool lockout{ false }; ///< False for a warning, true for a tilt lockout.
};

struct ScoreEvent
{
    Entity source{};
    std::int64_t points{ 0 };
};

struct AudioCueEvent
{
    std::string soundKey;
    float volume{ 1.0F };
};

using SimEvent = std::variant<WallHitEvent, FlipperHitEvent, BumperHitEvent, SlingshotHitEvent, TargetHitEvent,
                              RolloverEvent, SpinnerEvent, SaucerEvent, BallLaunchedEvent, BallDrainedEvent, TiltEvent,
                              ScoreEvent, AudioCueEvent>;

/// Ordered per-tick event list; the shell drains and clears it.
class EventQueue
{
public:
    void push( SimEvent event ) { events_.push_back( std::move( event ) ); }
    [[nodiscard]] std::span<const SimEvent> events() const noexcept { return events_; }
    [[nodiscard]] std::size_t size() const noexcept { return events_.size(); }
    [[nodiscard]] bool empty() const noexcept { return events_.empty(); }
    void clear() noexcept { events_.clear(); }

private:
    std::vector<SimEvent> events_;
};

} // namespace pck::core::ecs
