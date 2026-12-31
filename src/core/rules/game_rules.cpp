#include <pck/core/rules/game_rules.hpp>

#include <pck/core/ecs/events.hpp>
#include <pck/core/math/vec2.hpp>
#include <pck/core/mechanics/table_builder.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <variant>
#include <vector>

namespace pck::core::rules
{

namespace
{

constexpr float kTwoPi = 2.0F * math::kPi;

void resetPlayfieldEntities( ecs::Registry& registry )
{
    std::vector<ecs::Entity> ballsToDestroy;
    registry.each<physics::Ball>( [&]( const ecs::Entity entity, const physics::Ball& )
                                  { ballsToDestroy.push_back( entity ); } );
    for( const ecs::Entity ball : ballsToDestroy )
    {
        registry.destroyEntity( ball );
    }

    registry.each<mechanics::Flipper>(
        [&]( ecs::Entity, mechanics::Flipper& flipper )
        {
            flipper.inputEnabled = true;
            flipper.currentAngleRad = flipper.restAngleRad;
            flipper.prevAngleRad = flipper.restAngleRad;
            flipper.angularVelocityRadPerSec = 0.0F;
        } );

    registry.each<mechanics::Plunger>(
        [&]( ecs::Entity, mechanics::Plunger& plunger )
        {
            plunger.currentPull = 0.0F;
            plunger.wasReleased = false;
        } );

    registry.each<mechanics::Target, physics::SegmentCollider>(
        [&]( ecs::Entity, mechanics::Target& target, physics::SegmentCollider& seg )
        {
            target.dropped = false;
            target.flashTimer = 0.0F;
            target.cooldownTimer = 0.0F;
            seg.enabled = true;
        } );

    registry.each<mechanics::DropTargetBank>(
        [&]( ecs::Entity, mechanics::DropTargetBank& bank )
        {
            bank.pendingReset = false;
            bank.resetTimer = 0.0F;
            bank.completions = 0U;
        } );

    registry.each<mechanics::KickoutSaucer>(
        [&]( ecs::Entity, mechanics::KickoutSaucer& saucer )
        {
            saucer.capturedBall = ecs::kNullEntity;
            saucer.holdTimer = 0.0F;
            saucer.cooldownTimer = 0.0F;
            saucer.flashTimer = 0.0F;
        } );

    registry.each<mechanics::RolloverSwitch>(
        [&]( ecs::Entity, mechanics::RolloverSwitch& rollover )
        {
            rollover.occupied = false;
            rollover.flashTimer = 0.0F;
        } );

    registry.each<mechanics::Spinner>(
        [&]( ecs::Entity, mechanics::Spinner& spinner )
        {
            spinner.spinAngleRad = 0.0F;
            spinner.spinVelocity = 0.0F;
            spinner.spinAccumulator = 0.0F;
        } );
}

void setFlippersEnabled( ecs::Registry& registry, const bool enabled )
{
    registry.each<mechanics::Flipper>( [&]( ecs::Entity, mechanics::Flipper& flipper )
                                       { flipper.inputEnabled = enabled; } );
}

[[nodiscard]] std::uint32_t countActiveBalls( const ecs::Registry& registry )
{
    std::uint32_t count = 0U;
    registry.each<physics::Ball>(
        [&]( ecs::Entity, const physics::Ball& ball )
        {
            if( ball.active )
            {
                ++count;
            }
        } );
    return count;
}

void awardPoints( const ecs::StepContext& ctx, const table::TableDefinition& table, GameState& state,
                  const ecs::Entity source, const std::uint64_t basePoints, const bool advanceCombo )
{
    if( state.tilted || basePoints == 0U )
    {
        return;
    }

    if( advanceCombo )
    {
        state.comboCount = state.comboTimer > 0.0F ? state.comboCount + 1U : 1U;
        state.comboTimer = std::max( 0.0F, table.scoringRules.comboWindowSeconds );
        const std::uint32_t maxMult = std::max( 1U, table.scoringRules.maxMultiplier );
        state.multiplier = std::min( maxMult, std::max( 1U, state.comboCount ) );
    }

    const std::uint64_t awarded = basePoints * static_cast<std::uint64_t>( std::max( 1U, state.multiplier ) );
    state.score += awarded;
    state.highScore = std::max( state.highScore, state.score );
    ctx.events.push( ecs::ScoreEvent{ .source = source, .points = static_cast<std::int64_t>( awarded ) } );

    if( table.scoringRules.extraBallScore > 0U && !state.extraBallAwarded &&
        state.score >= table.scoringRules.extraBallScore )
    {
        state.extraBallAwarded = true;
        ++state.ballsRemaining;
        state.statusBanner = "EXTRA BALL!";
        state.statusBannerTimer = 2.5F;
    }
}

void maybeTriggerMultiball( const table::TableDefinition& table, const mechanics::TableWorldHandle& world,
                            ecs::Registry& registry, GameState& state, const std::string_view tag )
{
    if( state.tilted || tag.empty() || table.scoringRules.multiballTriggerTag.empty() ||
        tag != table.scoringRules.multiballTriggerTag || state.multiballActive )
    {
        return;
    }

    const std::uint32_t desired = std::max( 1U, table.scoringRules.multiballBallCount );
    const std::uint32_t current = countActiveBalls( registry );
    if( current >= desired )
    {
        return;
    }

    const float launchSpeed = table.plunger.maxLaunchSpeed > 0.0F ? table.plunger.maxLaunchSpeed * 0.9F : 1200.0F;
    const std::uint32_t toSpawn = desired - current;
    for( std::uint32_t i = 0U; i < toSpawn; ++i )
    {
        const math::Vec2 offset{ .x = 0.0F, .y = -static_cast<float>( i ) * ( world.ballRadius * 2.2F ) };
        static_cast<void>( mechanics::spawnBall( registry, world.ballSpawnPosition + offset, world.ballRadius,
                                                 world.ballMass, math::Vec2{ .x = 0.0F, .y = -launchSpeed } ) );
    }

    state.multiballActive = true;
    state.statusBanner = "MULTIBALL!";
    state.statusBannerTimer = 2.5F;
}

[[nodiscard]] LampPattern toLampPattern( const table::LampMode mode ) noexcept
{
    switch( mode )
    {
    case table::LampMode::Off:
        return LampPattern::Off;
    case table::LampMode::On:
        return LampPattern::Solid;
    case table::LampMode::Blink:
        return LampPattern::Blink;
    case table::LampMode::Pulse:
        return LampPattern::Pulse;
    }
    return LampPattern::Off;
}

} // namespace

void startNewGame( const table::TableDefinition& table, const mechanics::TableWorldHandle& world,
                   ecs::Registry& registry, GameState& state, physics::NudgeState& nudgeState )
{
    const std::uint64_t preservedHighScore = std::max( state.highScore, state.score );
    resetPlayfieldEntities( registry );
    nudgeState = physics::NudgeState{};

    const std::uint32_t balls = std::max( 1U, table.playfield.ballsPerGame );
    state = GameState{
        .phase = snapshot::GamePhase::ReadyToLaunch,
        .score = 0U,
        .highScore = preservedHighScore,
        .ballNumber = 1U,
        .ballsRemaining = balls,
        .totalBalls = balls,
        .multiplier = 1U,
        .comboCount = 0U,
        .comboTimer = 0.0F,
        .ballSaveTimer = 0.0F,
        .ballSaveArmed = true,
        .extraBallAwarded = false,
        .multiballActive = false,
        .tiltWarnings = 0U,
        .tilted = false,
        .drainPauseTimer = 0.0F,
        .elapsedSeconds = state.elapsedSeconds,
        .statusBanner = "BALL 1 - LAUNCH",
        .statusBannerTimer = 2.0F,
        .dropBankCompletions = {},
    };

    static_cast<void>( mechanics::spawnBall( registry, world.ballSpawnPosition, world.ballRadius, world.ballMass ) );
}

void resetToAttract( const table::TableDefinition& table, const mechanics::TableWorldHandle& /*world*/,
                     ecs::Registry& registry, GameState& state, physics::NudgeState& nudgeState )
{
    const std::uint64_t preservedHighScore = std::max( state.highScore, state.score );
    resetPlayfieldEntities( registry );
    nudgeState = physics::NudgeState{};

    state = GameState{
        .phase = snapshot::GamePhase::Attract,
        .score = 0U,
        .highScore = preservedHighScore,
        .ballNumber = 0U,
        .ballsRemaining = 0U,
        .totalBalls = std::max( 1U, table.playfield.ballsPerGame ),
        .multiplier = 1U,
        .comboCount = 0U,
        .comboTimer = 0.0F,
        .ballSaveTimer = 0.0F,
        .ballSaveArmed = false,
        .extraBallAwarded = false,
        .multiballActive = false,
        .tiltWarnings = 0U,
        .tilted = false,
        .drainPauseTimer = 0.0F,
        .elapsedSeconds = state.elapsedSeconds,
        .statusBanner = "PRESS START",
        .statusBannerTimer = 0.0F,
        .dropBankCompletions = {},
    };
}

void stepRules( const ecs::StepContext& ctx, const table::TableDefinition& table,
                const mechanics::TableWorldHandle& world, GameState& state, physics::NudgeState& nudgeState )
{
    const float dt = ctx.dt > 0.0F && std::isfinite( ctx.dt ) ? ctx.dt : 0.0F;
    state.elapsedSeconds += dt;

    if( state.statusBannerTimer > 0.0F )
    {
        state.statusBannerTimer = std::max( 0.0F, state.statusBannerTimer - dt );
        if( state.statusBannerTimer == 0.0F && state.phase == snapshot::GamePhase::BallInPlay )
        {
            state.statusBanner.clear();
        }
    }

    if( state.phase == snapshot::GamePhase::Attract || state.phase == snapshot::GamePhase::GameOver )
    {
        return;
    }

    if( state.phase == snapshot::GamePhase::BallDrained )
    {
        state.drainPauseTimer = std::max( 0.0F, state.drainPauseTimer - dt );
        if( state.drainPauseTimer == 0.0F )
        {
            nudgeState = physics::NudgeState{};
            state.tilted = false;
            state.tiltWarnings = 0U;
            state.multiplier = 1U;
            state.comboCount = 0U;
            state.comboTimer = 0.0F;
            state.ballSaveTimer = 0.0F;
            state.ballSaveArmed = true;
            state.multiballActive = false;
            setFlippersEnabled( ctx.registry, true );

            static_cast<void>(
                mechanics::spawnBall( ctx.registry, world.ballSpawnPosition, world.ballRadius, world.ballMass ) );
            state.phase = snapshot::GamePhase::ReadyToLaunch;
            state.statusBanner = "BALL " + std::to_string( state.ballNumber ) + " - LAUNCH";
            state.statusBannerTimer = 2.0F;
        }
        return;
    }

    if( state.phase == snapshot::GamePhase::BallInPlay )
    {
        if( state.ballSaveTimer > 0.0F )
        {
            state.ballSaveTimer = std::max( 0.0F, state.ballSaveTimer - dt );
        }
        if( state.comboTimer > 0.0F )
        {
            state.comboTimer = std::max( 0.0F, state.comboTimer - dt );
            if( state.comboTimer == 0.0F )
            {
                state.comboCount = 0U;
                state.multiplier = 1U;
            }
        }
    }

    // Snapshot current events so newly emitted ScoreEvent / AudioCueEvent entries do not invalidate iteration.
    const std::vector incoming( ctx.events.events().begin(), ctx.events.events().end() );
    bool sawBallDrained = false;

    for( const auto& simEvent : incoming )
    {
        if( std::holds_alternative<ecs::BallLaunchedEvent>( simEvent ) )
        {
            if( state.phase == snapshot::GamePhase::ReadyToLaunch )
            {
                state.phase = snapshot::GamePhase::BallInPlay;
                if( state.ballSaveArmed )
                {
                    state.ballSaveTimer = std::max( 0.0F, table.playfield.ballSaveSeconds );
                    state.ballSaveArmed = false;
                }
                state.statusBanner = "BALL " + std::to_string( state.ballNumber );
                state.statusBannerTimer = 1.5F;
            }
            continue;
        }

        if( const auto* bumperEv = std::get_if<ecs::BumperHitEvent>( &simEvent ) )
        {
            if( const auto* bumper = ctx.registry.tryGet<mechanics::PopBumper>( bumperEv->bumper ) )
            {
                awardPoints( ctx, table, state, bumperEv->bumper, bumper->points, true );
                maybeTriggerMultiball( table, world, ctx.registry, state, bumper->lampTag );
            }
            continue;
        }

        if( const auto* slingEv = std::get_if<ecs::SlingshotHitEvent>( &simEvent ) )
        {
            if( const auto* sling = ctx.registry.tryGet<mechanics::Slingshot>( slingEv->slingshot ) )
            {
                awardPoints( ctx, table, state, slingEv->slingshot, sling->points, true );
                maybeTriggerMultiball( table, world, ctx.registry, state, sling->lampTag );
            }
            continue;
        }

        if( const auto* targetEv = std::get_if<ecs::TargetHitEvent>( &simEvent ) )
        {
            if( const auto* target = ctx.registry.tryGet<mechanics::Target>( targetEv->target ) )
            {
                awardPoints( ctx, table, state, targetEv->target, target->points, true );
                maybeTriggerMultiball( table, world, ctx.registry, state, target->lampTag );
                maybeTriggerMultiball( table, world, ctx.registry, state, target->bankId );
            }
            continue;
        }

        if( const auto* rolloverEv = std::get_if<ecs::RolloverEvent>( &simEvent ) )
        {
            if( const auto* rollover = ctx.registry.tryGet<mechanics::RolloverSwitch>( rolloverEv->rollover ) )
            {
                awardPoints( ctx, table, state, rolloverEv->rollover, rollover->points, true );
                maybeTriggerMultiball( table, world, ctx.registry, state, rollover->tag );
                maybeTriggerMultiball( table, world, ctx.registry, state, rollover->lampTag );
            }
            else if( const auto* ramp = ctx.registry.tryGet<mechanics::RampSensor>( rolloverEv->rollover ) )
            {
                awardPoints( ctx, table, state, rolloverEv->rollover, ramp->pointsAwarded, true );
                maybeTriggerMultiball( table, world, ctx.registry, state, ramp->lampTag );
            }
            continue;
        }

        if( const auto* spinnerEv = std::get_if<ecs::SpinnerEvent>( &simEvent ) )
        {
            if( const auto* spinner = ctx.registry.tryGet<mechanics::Spinner>( spinnerEv->spinner ) )
            {
                const std::uint64_t pts = static_cast<std::uint64_t>( spinner->pointsPerSpin ) *
                                          static_cast<std::uint64_t>( spinnerEv->spins );
                awardPoints( ctx, table, state, spinnerEv->spinner, pts, true );
            }
            continue;
        }

        if( const auto* saucerEv = std::get_if<ecs::SaucerEvent>( &simEvent ) )
        {
            if( !saucerEv->ejected )
            {
                if( const auto* saucer = ctx.registry.tryGet<mechanics::KickoutSaucer>( saucerEv->saucer ) )
                {
                    awardPoints( ctx, table, state, saucerEv->saucer, saucer->points, true );
                    maybeTriggerMultiball( table, world, ctx.registry, state, saucer->lampTag );
                }
            }
            continue;
        }

        if( const auto* tiltEv = std::get_if<ecs::TiltEvent>( &simEvent ) )
        {
            if( tiltEv->lockout )
            {
                state.tilted = true;
                state.statusBanner = "TILT!";
                state.statusBannerTimer = 3.0F;
                setFlippersEnabled( ctx.registry, false );
            }
            else
            {
                ++state.tiltWarnings;
                state.statusBanner = "TILT WARNING";
                state.statusBannerTimer = 2.0F;
            }
            ctx.events.push( ecs::AudioCueEvent{ .soundKey = "tilt_warning", .volume = 1.0F } );
            continue;
        }

        if( std::holds_alternative<ecs::BallDrainedEvent>( simEvent ) )
        {
            sawBallDrained = true;
        }
    }

    // Check drop-target bank completions.
    ctx.registry.each<mechanics::DropTargetBank>(
        [&]( const ecs::Entity bankEntity, const mechanics::DropTargetBank& bank )
        {
            if( auto& recorded = state.dropBankCompletions[bank.bankId]; bank.completions > recorded )
            {
                const std::uint32_t newlyCompleted = bank.completions - recorded;
                recorded = bank.completions;
                if( !state.tilted )
                {
                    const std::uint64_t bonus =
                        static_cast<std::uint64_t>( table.scoringRules.dropBankBonus ) * newlyCompleted;
                    awardPoints( ctx, table, state, bankEntity, bonus, false );
                    state.statusBanner = "DROP BANK BONUS!";
                    state.statusBannerTimer = 2.0F;
                    ctx.events.push( ecs::AudioCueEvent{ .soundKey = "drop_bank_clear", .volume = 1.0F } );
                    maybeTriggerMultiball( table, world, ctx.registry, state, bank.bankId );
                }
            }
        } );

    if( sawBallDrained )
    {
        const std::uint32_t remainingBallsInPlay = countActiveBalls( ctx.registry );
        if( remainingBallsInPlay <= 1U )
        {
            state.multiballActive = false;
        }

        if( remainingBallsInPlay == 0U )
        {
            if( state.ballSaveTimer > 0.0F && !state.tilted )
            {
                state.ballSaveTimer = 0.0F;
                state.ballSaveArmed = false;
                static_cast<void>(
                    mechanics::spawnBall( ctx.registry, world.ballSpawnPosition, world.ballRadius, world.ballMass ) );
                state.phase = snapshot::GamePhase::ReadyToLaunch;
                state.statusBanner = "BALL SAVED!";
                state.statusBannerTimer = 2.0F;
                ctx.events.push( ecs::AudioCueEvent{ .soundKey = "ball_drain", .volume = 0.6F } );
            }
            else if( state.ballsRemaining > 1U )
            {
                --state.ballsRemaining;
                ++state.ballNumber;
                state.phase = snapshot::GamePhase::BallDrained;
                state.drainPauseTimer = 0.6F;
                state.statusBanner = "BALL DRAINED";
                state.statusBannerTimer = 0.6F;
                ctx.events.push( ecs::AudioCueEvent{ .soundKey = "ball_drain", .volume = 1.0F } );
            }
            else
            {
                state.ballsRemaining = 0U;
                state.highScore = std::max( state.highScore, state.score );
                state.tilted = false;
                state.phase = snapshot::GamePhase::GameOver;
                state.statusBanner = "GAME OVER";
                state.statusBannerTimer = 0.0F;
                ctx.events.push( ecs::AudioCueEvent{ .soundKey = "ball_drain", .volume = 1.0F } );
            }
        }
    }
}

float evaluateLampIntensity( const LampPattern pattern, const float elapsedSeconds, const std::size_t lampIndex,
                             const float flashTimer ) noexcept
{
    float base = 0.0F;
    switch( pattern )
    {
    case LampPattern::Off:
        base = 0.0F;
        break;
    case LampPattern::Solid:
        base = 1.0F;
        break;
    case LampPattern::Blink:
        base = std::fmod( std::max( 0.0F, elapsedSeconds ), 0.6F ) < 0.3F ? 1.0F : 0.1F;
        break;
    case LampPattern::Pulse:
        base = 0.5F + 0.5F * std::sin( std::fmod( std::max( 0.0F, elapsedSeconds ) * 5.0F, kTwoPi ) );
        break;
    case LampPattern::Chase:
    {
        const float phase =
            std::fmod( std::max( 0.0F, elapsedSeconds ) * 6.0F + static_cast<float>( lampIndex ) * 0.7F, kTwoPi );
        base = 0.15F + 0.85F * std::max( 0.0F, std::sin( phase ) );
        break;
    }
    }

    if( flashTimer > 0.0F )
    {
        return 1.0F;
    }
    return math::clamp( base, 0.0F, 1.0F );
}

void updateLamps( ecs::Registry& registry, const GameState& state, float /*dt*/ )
{
    std::size_t index = 0U;
    registry.each<mechanics::Lamp>(
        [&]( ecs::Entity, mechanics::Lamp& lamp )
        {
            LampPattern pattern = toLampPattern( lamp.mode );

            if( state.phase == snapshot::GamePhase::Attract || state.multiballActive )
            {
                pattern = LampPattern::Chase;
            }
            else if( lamp.groupTag == "ball_save" )
            {
                if( state.ballSaveTimer <= 0.0F )
                {
                    pattern = LampPattern::Off;
                }
                else if( state.ballSaveTimer < 3.0F )
                {
                    pattern = LampPattern::Blink;
                }
                else
                {
                    pattern = LampPattern::Solid;
                }
            }
            else if( lamp.groupTag == "multiplier" )
            {
                pattern = state.multiplier > 1U ? LampPattern::Solid : LampPattern::Off;
            }

            lamp.intensity = evaluateLampIntensity( pattern, state.elapsedSeconds, index, lamp.flashTimer );
            ++index;
        } );
}

} // namespace pck::core::rules
