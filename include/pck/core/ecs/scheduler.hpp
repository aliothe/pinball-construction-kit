#pragma once

// Deterministic phase scheduler and fixed-timestep planning.

#include <pck/core/ecs/command_buffer.hpp>
#include <pck/core/ecs/events.hpp>
#include <pck/core/ecs/registry.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace pck::core::ecs
{

enum class Phase : std::uint8_t
{
    Input,
    Simulation,
    Physics,
    Rules,
    Animation,
    Snapshot,
};

inline constexpr std::array kPhaseOrder{ Phase::Input,  Phase::Simulation, Phase::Physics,
                                         Phase::Rules,  Phase::Animation,  Phase::Snapshot };

/// Everything a system may touch during one tick. Not owning; valid only during the call.
struct StepContext
{
    float dt;
    const InputSnapshot& input;
    Registry& registry;
    CommandBuffer& commands;
    EventQueue& events;
    std::uint64_t tickIndex;
};

using System = std::function<void( StepContext& )>;

/// Runs systems in phase order (registration order within a phase) and flushes the
/// CommandBuffer after every phase. Uses no clocks, RNG or OS services.
class Schedule
{
public:
    void addSystem( Phase phase, std::string name, System system );

    /// Executes one fixed tick. Throws std::invalid_argument when `dt` is not positive.
    /// The event queue is not cleared; the caller drains it between ticks.
    void step( Registry& registry, CommandBuffer& commands, EventQueue& events, const InputSnapshot& input,
               float dt );

    [[nodiscard]] std::uint64_t tickIndex() const noexcept { return tickIndex_; }
    [[nodiscard]] std::vector<std::string_view> systemNames( Phase phase ) const;

private:
    struct Entry
    {
        std::string name;
        System system;
    };

    std::array<std::vector<Entry>, kPhaseOrder.size()> phases_;
    std::uint64_t tickIndex_{ 0 };
};

/// Result of splitting accumulated frame time into fixed ticks.
struct FixedStepPlan
{
    std::uint32_t steps{ 0 };
    float remainder{ 0.0F };
};

/// Adds `frameDelta` to `accumulator` and returns how many `fixedDt` ticks to run (at most
/// `maxSteps`). Backlog beyond `maxSteps` is discarded to avoid a runaway catch-up loop.
[[nodiscard]] constexpr FixedStepPlan planFixedSteps(const float accumulator, const float frameDelta, const float fixedDt,
                                                      const std::uint32_t maxSteps ) noexcept
{
    float acc = accumulator + ( frameDelta > 0.0F ? frameDelta : 0.0F );
    if( fixedDt <= 0.0F )
    {
        return { .steps = 0U, .remainder = acc };
    }
    std::uint32_t steps = 0;
    while( acc >= fixedDt && steps < maxSteps )
    {
        acc -= fixedDt;
        ++steps;
    }
    return { .steps = steps, .remainder = acc >= fixedDt ? 0.0F : acc };
}

} // namespace pck::core::ecs
