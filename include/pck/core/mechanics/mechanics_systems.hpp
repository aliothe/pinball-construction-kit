#pragma once

// Stateless deterministic ECS systems for interactive pinball mechanics (Functional Core).

#include <pck/core/ecs/scheduler.hpp>
#include <pck/core/physics/physics_system.hpp>

#include <span>

namespace pck::core::mechanics
{

/// Updates flipper angles toward target angles, syncs their CapsuleColliders, and performs
/// substepped flipper-ball collision with tangential surface velocity transfer (omega x r).
void stepFlippers( ecs::StepContext& ctx, bool flippersEnabled );

/// Updates plunger pull/release state, supports balls resting in the shooter lane, and
/// launches balls on release with velocity proportional to pull.
void stepPlunger( ecs::StepContext& ctx );

/// Processes physics contact records and spatial triggers (bumpers, slingshots, targets,
/// drop-target banks, rollovers, spinners, kickout saucers, drain zone) and decays timers.
void stepTableInteractions( ecs::StepContext& ctx, std::span<const physics::ContactRecord> contacts );

} // namespace pck::core::mechanics
