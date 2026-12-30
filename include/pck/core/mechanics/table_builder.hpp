#pragma once

// Deterministic TableDefinition-to-ECS world builder (Functional Core).

#include <pck/core/ecs/entity.hpp>
#include <pck/core/ecs/registry.hpp>
#include <pck/core/math/vec2.hpp>
#include <pck/core/mechanics/components.hpp>
#include <pck/core/table/table_definition.hpp>

namespace pck::core::mechanics
{

/// Populates `registry` with all static geometry, interactive mechanics, lamps, and drain zone
/// defined by `table` in deterministic order.
[[nodiscard]] TableWorldHandle buildWorldFromTable( const table::TableDefinition& table, ecs::Registry& registry );

/// Spawns a pinball entity with Transform2D, Velocity2D, Ball, and PhysicsMaterial components.
[[nodiscard]] ecs::Entity spawnBall( ecs::Registry& registry, math::Vec2 position, float radius, float mass,
                                     math::Vec2 velocity = {} );

} // namespace pck::core::mechanics
