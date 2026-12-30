#pragma once

// Pure snapshot extraction from ECS registry and GameState (Functional Core).

#include <pck/core/ecs/registry.hpp>
#include <pck/core/rules/game_rules.hpp>
#include <pck/core/snapshot/render_snapshot.hpp>

#include <cstdint>

namespace pck::core::snapshot
{

/// Builds an immutable RenderSnapshot from the current ECS world and GameState.
[[nodiscard]] RenderSnapshot buildRenderSnapshot( const ecs::Registry& registry, const rules::GameState& state,
                                                  std::uint64_t tickIndex );

} // namespace pck::core::snapshot
