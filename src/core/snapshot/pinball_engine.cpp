#include <pck/core/pinball_engine.hpp>

#include <pck/core/ecs/command_buffer.hpp>
#include <pck/core/ecs/registry.hpp>
#include <pck/core/ecs/scheduler.hpp>
#include <pck/core/mechanics/components.hpp>
#include <pck/core/mechanics/mechanics_systems.hpp>
#include <pck/core/mechanics/table_builder.hpp>
#include <pck/core/physics/components.hpp>
#include <pck/core/physics/physics_system.hpp>
#include <pck/core/snapshot/snapshot_builder.hpp>

#include <cmath>
#include <format>
#include <optional>
#include <variant>

namespace pck::core
{

struct PinballEngine::Impl
{
    std::optional<table::TableDefinition> loadedTable{};
    mechanics::TableWorldHandle world{};
    ecs::Registry registry{};
    ecs::CommandBuffer commands{};
    ecs::EventQueue events{};
    ecs::Schedule schedule{};
    rules::GameState gameState{};
    physics::NudgeState nudgeState{};
    std::vector<physics::ContactRecord> stepContacts{};
    snapshot::RenderSnapshot renderSnapshot{};
    std::vector<snapshot::AudioCue> pendingAudioCues{};
    bool prevStartPressed{ false };
    bool prevRestartPressed{ false };

    Impl() { rebuildSchedule(); }

    void rebuildSchedule()
    {
        schedule = ecs::Schedule{};
        schedule.addSystem( ecs::Phase::Input, "engine-input",
                            [this]( const ecs::StepContext& ctx )
                            {
                                if( !loadedTable.has_value() )
                                {
                                    return;
                                }
                                const bool restartEdge = ctx.input.restartPressed && !prevRestartPressed;
                                const bool startEdge = ctx.input.startPressed && !prevStartPressed;
                                prevRestartPressed = ctx.input.restartPressed;
                                prevStartPressed = ctx.input.startPressed;

                                if( restartEdge )
                                {
                                    rules::resetToAttract( *loadedTable, world, ctx.registry, gameState, nudgeState );
                                    pendingAudioCues.clear();
                                }
                                else if( startEdge && ( gameState.phase == snapshot::GamePhase::Attract ||
                                                        gameState.phase == snapshot::GamePhase::GameOver ) )
                                {
                                    rules::startNewGame( *loadedTable, world, ctx.registry, gameState, nudgeState );
                                }
                            } );

        schedule.addSystem( ecs::Phase::Simulation, "engine-simulation",
                            [this]( const ecs::StepContext& ctx )
                            {
                                if( !loadedTable.has_value() )
                                {
                                    return;
                                }
                                if( gameState.phase == snapshot::GamePhase::BallInPlay )
                                {
                                    physics::applyNudges( ctx, world.physicsConfig, nudgeState );
                                }
                                const bool flippersActive = !gameState.tilted && !nudgeState.tilted &&
                                                            ( gameState.phase == snapshot::GamePhase::ReadyToLaunch ||
                                                              gameState.phase == snapshot::GamePhase::BallInPlay );
                                mechanics::stepFlippers( ctx, flippersActive );
                                if( gameState.phase == snapshot::GamePhase::ReadyToLaunch ||
                                    gameState.phase == snapshot::GamePhase::BallInPlay )
                                {
                                    mechanics::stepPlunger( ctx );
                                }
                            } );

        schedule.addSystem( ecs::Phase::Physics, "engine-physics",
                            [this]( ecs::StepContext& ctx )
                            {
                                if( !loadedTable.has_value() )
                                {
                                    return;
                                }
                                stepContacts.clear();
                                physics::stepPhysics( ctx, world.physicsConfig, stepContacts );
                                mechanics::stepTableInteractions( ctx, stepContacts );
                            } );

        schedule.addSystem( ecs::Phase::Rules, "engine-rules",
                            [this]( const ecs::StepContext& ctx )
                            {
                                if( !loadedTable.has_value() )
                                {
                                    return;
                                }
                                rules::stepRules( ctx, *loadedTable, world, gameState, nudgeState );
                            } );

        schedule.addSystem( ecs::Phase::Animation, "engine-animation",
                            [this]( const ecs::StepContext& ctx )
                            {
                                if( !loadedTable.has_value() )
                                {
                                    return;
                                }
                                rules::updateLamps( ctx.registry, gameState, ctx.dt );
                            } );

        schedule.addSystem( ecs::Phase::Snapshot, "engine-snapshot",
                            [this]( const ecs::StepContext& ctx )
                            {
                                for( const auto& ev : ctx.events.events() )
                                {
                                    if( const auto* audio = std::get_if<ecs::AudioCueEvent>( &ev ) )
                                    {
                                        if( !audio->soundKey.empty() )
                                        {
                                            pendingAudioCues.push_back( snapshot::AudioCue{
                                                .soundKey = audio->soundKey, .volume = audio->volume, .pitch = 1.0F } );
                                        }
                                    }
                                }
                                ctx.events.clear();
                                renderSnapshot =
                                    snapshot::buildRenderSnapshot( ctx.registry, gameState, ctx.tickIndex + 1U );
                            } );
    }

    void refreshSnapshot()
    {
        renderSnapshot = snapshot::buildRenderSnapshot( registry, gameState, schedule.tickIndex() );
    }
};

PinballEngine::PinballEngine() : impl_( std::make_unique<Impl>() ) {}
PinballEngine::~PinballEngine() = default;
PinballEngine::PinballEngine( PinballEngine&& ) noexcept = default;
PinballEngine& PinballEngine::operator=( PinballEngine&& ) noexcept = default;

// Intentionally non-const: mutates logical engine state behind Pimpl (std::unique_ptr does not propagate const).
std::expected<void, std::vector<table::ValidationIssue>>
PinballEngine::loadTable( table::TableDefinition table ) // NOLINT(readability-make-member-function-const)
{
    if( auto valid = table::validateTableDefinition( table ); !valid.has_value() )
    {
        return std::unexpected( std::move( valid.error() ) );
    }

    ecs::Registry newRegistry;
    mechanics::TableWorldHandle newWorld = mechanics::buildWorldFromTable( table, newRegistry );
    rules::GameState newGameState{};
    physics::NudgeState newNudgeState{};
    rules::resetToAttract( table, newWorld, newRegistry, newGameState, newNudgeState );
    rules::updateLamps( newRegistry, newGameState, 0.0F );

    impl_->loadedTable = std::move( table );
    impl_->world = std::move( newWorld );
    impl_->registry = std::move( newRegistry );
    impl_->commands = ecs::CommandBuffer{};
    impl_->events.clear();
    impl_->rebuildSchedule();
    impl_->gameState = std::move( newGameState );
    impl_->nudgeState = newNudgeState;
    impl_->stepContacts.clear();
    impl_->pendingAudioCues.clear();
    impl_->prevStartPressed = false;
    impl_->prevRestartPressed = false;
    impl_->refreshSnapshot();
    return {};
}

// Intentionally non-const: mutates logical engine state behind Pimpl (std::unique_ptr does not propagate const).
std::expected<void, std::string>
PinballEngine::loadTableJson( const std::string_view json ) // NOLINT(readability-make-member-function-const)
{
    auto parsed = table::parseTableDefinition( json );
    if( !parsed.has_value() )
    {
        const auto& [message, line, column, path] = parsed.error();
        return std::unexpected( std::format( "JSON parse error at {}:{}{}: {}", line, column,
                                             path.empty() ? std::string{} : " (" + path + ")", message ) );
    }

    if( auto loaded = loadTable( std::move( *parsed ) ); !loaded.has_value() )
    {
        std::string combined = "Table validation failed:";
        for( const auto& [path, message] : loaded.error() )
        {
            combined += std::format( "\n- {}: {}", path, message );
        }
        return std::unexpected( std::move( combined ) );
    }
    return {};
}

// Intentionally non-const: mutates logical engine state behind Pimpl (std::unique_ptr does not propagate const).
void PinballEngine::startGame() // NOLINT(readability-make-member-function-const)
{
    if( !impl_->loadedTable.has_value() )
    {
        return;
    }
    rules::startNewGame( *impl_->loadedTable, impl_->world, impl_->registry, impl_->gameState, impl_->nudgeState );
    rules::updateLamps( impl_->registry, impl_->gameState, 0.0F );
    impl_->pendingAudioCues.clear();
    impl_->refreshSnapshot();
}

// Intentionally non-const: mutates logical engine state behind Pimpl (std::unique_ptr does not propagate const).
void PinballEngine::resetGame() // NOLINT(readability-make-member-function-const)
{
    if( !impl_->loadedTable.has_value() )
    {
        return;
    }
    rules::resetToAttract( *impl_->loadedTable, impl_->world, impl_->registry, impl_->gameState, impl_->nudgeState );
    rules::updateLamps( impl_->registry, impl_->gameState, 0.0F );
    impl_->pendingAudioCues.clear();
    impl_->refreshSnapshot();
}

// Intentionally non-const: mutates logical engine state behind Pimpl (std::unique_ptr does not propagate const).
void PinballEngine::step( const float dt,
                          const ecs::InputSnapshot& input ) // NOLINT(readability-make-member-function-const)
{
    if( !impl_->loadedTable.has_value() || !( dt > 0.0F ) || !std::isfinite( dt ) )
    {
        return;
    }
    impl_->schedule.step( impl_->registry, impl_->commands, impl_->events, input, dt );
}

const snapshot::RenderSnapshot& PinballEngine::renderSnapshot() const noexcept
{
    return impl_->renderSnapshot;
}

// Intentionally non-const: mutates logical engine state behind Pimpl (std::unique_ptr does not propagate const).
std::vector<snapshot::AudioCue> PinballEngine::drainAudioCues() // NOLINT(readability-make-member-function-const)
{
    auto drained = std::move( impl_->pendingAudioCues );
    impl_->pendingAudioCues.clear();
    return drained;
}

const table::TableDefinition* PinballEngine::loadedTable() const noexcept
{
    return impl_->loadedTable.has_value() ? &*impl_->loadedTable : nullptr;
}

const rules::GameState& PinballEngine::gameState() const noexcept
{
    return impl_->gameState;
}

} // namespace pck::core
