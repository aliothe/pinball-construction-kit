#pragma once

// Deterministic ECS physics systems for 2D pinball simulation.

#include <pck/core/ecs/entity.hpp>
#include <pck/core/ecs/scheduler.hpp>
#include <pck/core/math/vec2.hpp>
#include <pck/core/physics/components.hpp>

#include <vector>

namespace pck::core::physics
{

struct ContactRecord
{
    ecs::Entity ball{};
    ecs::Entity collider{};
    math::Vec2 point{};
    math::Vec2 normal{};
    float impactSpeed{ 0.0F };

    [[nodiscard]] friend constexpr bool operator==( const ContactRecord&, const ContactRecord& ) noexcept = default;
};

/// Edge-triggers table nudges from `ctx.input`, applies impulses to active uncaptured balls,
/// decays `tiltHeat`, and emits `ecs::TiltEvent` warnings/lockouts.
void applyNudges( const ecs::StepContext& ctx, const TablePhysicsConfig& config, NudgeState& nudgeState );

/// Advances all active uncaptured balls by `ctx.dt` using `config.substeps` CCD substeps,
/// resolving static colliders, one-way gates, and ball-to-ball collisions.
void stepPhysics( ecs::StepContext& ctx, const TablePhysicsConfig& config );

/// Same as `stepPhysics(ctx, config)`, also appending resolved collider impacts to `outContacts`.
void stepPhysics( ecs::StepContext& ctx, const TablePhysicsConfig& config, std::vector<ContactRecord>& outContacts );

} // namespace pck::core::physics
