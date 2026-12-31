#pragma once

// Top-level deterministic PinballEngine facade (Functional Core: zero I/O, zero OS/Emscripten types).

#include <pck/core/ecs/events.hpp>
#include <pck/core/rules/game_rules.hpp>
#include <pck/core/snapshot/render_snapshot.hpp>
#include <pck/core/table/table_definition.hpp>
#include <pck/core/table/table_serialization.hpp>

#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace pck::core
{

/// Deterministic pinball simulation engine driving ECS phases, rules, and snapshot export.
class PinballEngine
{
  public:
    PinballEngine();
    ~PinballEngine();
    PinballEngine( PinballEngine&& ) noexcept;
    PinballEngine& operator=( PinballEngine&& ) noexcept;
    PinballEngine( const PinballEngine& ) = delete;
    PinballEngine& operator=( const PinballEngine& ) = delete;

    // The following methods are intentionally non-const: they mutate logical engine state
    // stored behind Pimpl (std::unique_ptr does not propagate const).

    /// Validates and loads `table`. On validation failure, leaves prior engine state untouched.
    [[nodiscard]] std::expected<void, std::vector<table::ValidationIssue>>
    loadTable( table::TableDefinition table ); // NOLINT(readability-make-member-function-const)

    /// Parses, validates, and loads a JSON table definition. Preserves prior state on error.
    [[nodiscard]] std::expected<void, std::string>
    loadTableJson( std::string_view json ); // NOLINT(readability-make-member-function-const)

    /// Starts a new game (Attract/GameOver -> ReadyToLaunch) on the currently loaded table.
    void startGame(); // NOLINT(readability-make-member-function-const)

    /// Resets the current table back to Attract mode while preserving highScore.
    void resetGame(); // NOLINT(readability-make-member-function-const)

    /// Advances the simulation by one fixed timestep `dt` using `input`.
    void step( float dt, const ecs::InputSnapshot& input ); // NOLINT(readability-make-member-function-const)

    [[nodiscard]] const snapshot::RenderSnapshot& renderSnapshot() const noexcept;
    [[nodiscard]] std::vector<snapshot::AudioCue> drainAudioCues(); // NOLINT(readability-make-member-function-const)
    [[nodiscard]] const table::TableDefinition* loadedTable() const noexcept;
    [[nodiscard]] const rules::GameState& gameState() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace pck::core
