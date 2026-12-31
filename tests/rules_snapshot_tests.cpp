#include "test_framework.hpp"

#include <pck/core/ecs/events.hpp>
#include <pck/core/mechanics/components.hpp>
#include <pck/core/mechanics/table_builder.hpp>
#include <pck/core/physics/components.hpp>
#include <pck/core/pinball_engine.hpp>
#include <pck/core/rules/game_rules.hpp>
#include <pck/core/snapshot/render_snapshot.hpp>
#include <pck/core/table/table_serialization.hpp>

#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace ecs = pck::core::ecs;
namespace mech = pck::core::mechanics;
namespace phys = pck::core::physics;
namespace rules = pck::core::rules;
namespace snap = pck::core::snapshot;
namespace tbl = pck::core::table;
using pck::core::PinballEngine;
using pck::core::math::Vec2;

namespace
{

[[nodiscard]] std::string readTextFile( const std::filesystem::path& path )
{
    std::ifstream in( path, std::ios::in | std::ios::binary );
    PCK_REQUIRE( in.is_open() );
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

[[nodiscard]] std::string loadClassicStarterJson()
{
    return readTextFile( std::filesystem::path{ PCK_ASSETS_DIR } / "tables" / "classic_starter.json" );
}

[[nodiscard]] tbl::TableDefinition loadClassicStarterDef()
{
    const auto parsed = tbl::parseTableDefinition( loadClassicStarterJson() );
    PCK_REQUIRE( parsed.has_value() );
    return *parsed;
}

void launchCurrentBall( PinballEngine& engine, const float dt = 1.0F / 120.0F )
{
    for( int i = 0; i < 6; ++i )
    {
        ecs::InputSnapshot in{};
        in.plungerPull = 0.95F;
        engine.step( dt, in );
    }
    ecs::InputSnapshot release{};
    release.plungerPull = 0.95F;
    release.plungerReleased = true;
    engine.step( dt, release );
}

} // namespace

PCK_TEST_CASE( "loadTableJson preserves prior valid state on invalid JSON" )
{
    PinballEngine engine;
    const auto ok = engine.loadTableJson( loadClassicStarterJson() );
    PCK_REQUIRE( ok.has_value() );
    PCK_REQUIRE( engine.loadedTable() != nullptr );
    PCK_CHECK_EQ( engine.loadedTable()->id, std::string{ "classic_starter" } );
    PCK_CHECK( engine.gameState().phase == snap::GamePhase::Attract );

    const auto badJson = engine.loadTableJson( "{ not valid json" );
    PCK_CHECK( !badJson.has_value() );
    PCK_REQUIRE( engine.loadedTable() != nullptr );
    PCK_CHECK_EQ( engine.loadedTable()->id, std::string{ "classic_starter" } );

    const auto badSchema = engine.loadTableJson( R"({"schemaVersion": 99, "id": "bad"})" );
    PCK_CHECK( !badSchema.has_value() );
    PCK_CHECK_EQ( engine.loadedTable()->id, std::string{ "classic_starter" } );
}

PCK_TEST_CASE( "full PinballEngine lifecycle from Attract to GameOver and reset preserves highScore" )
{
    PinballEngine engine;
    auto table = loadClassicStarterDef();
    table.playfield.ballsPerGame = 2U;
    table.playfield.ballSaveSeconds = 1.0F;
    PCK_REQUIRE( engine.loadTable( table ).has_value() );
    PCK_CHECK( engine.renderSnapshot().hud.phase == snap::GamePhase::Attract );

    engine.startGame();
    PCK_CHECK( engine.renderSnapshot().hud.phase == snap::GamePhase::ReadyToLaunch );
    PCK_CHECK_EQ( engine.renderSnapshot().hud.ballNumber, 1U );
    PCK_CHECK_EQ( engine.renderSnapshot().hud.ballsRemaining, 2U );
    PCK_CHECK_EQ( engine.renderSnapshot().balls.size(), std::size_t{ 1 } );

    constexpr float kDt = 1.0F / 60.0F;
    launchCurrentBall( engine, kDt );
    PCK_CHECK( engine.renderSnapshot().hud.phase == snap::GamePhase::BallInPlay );
    PCK_CHECK( engine.renderSnapshot().hud.ballSaveActive );

    const auto cues = engine.drainAudioCues();
    PCK_CHECK( !cues.empty() );
    PCK_CHECK( engine.drainAudioCues().empty() );

    // Play until ball scores and verify resetGame() preserves highScore.
    auto drainTable = loadClassicStarterDef();
    drainTable.playfield.ballsPerGame = 1U;
    drainTable.playfield.ballSaveSeconds = 0.0F;
    drainTable.rollovers.push_back( tbl::RolloverDefinition{
        .id = "orbit_score_sensor",
        .position = { .x = 200.0F, .y = 30.0F },
        .radius = 25.0F,
        .points = 500U,
        .tag = "orbit",
        .soundKey = "rollover_blip",
        .lampTag = "lane_a",
    } );
    PCK_REQUIRE( engine.loadTable( drainTable ).has_value() );
    engine.startGame();
    launchCurrentBall( engine, kDt );
    PCK_CHECK( engine.renderSnapshot().hud.phase == snap::GamePhase::BallInPlay );

    for( int i = 0; i < 180; ++i )
    {
        engine.step( kDt, ecs::InputSnapshot{} );
    }
    const std::uint64_t scored = engine.renderSnapshot().hud.score;
    PCK_CHECK( scored > 0U );
    PCK_CHECK_EQ( engine.renderSnapshot().hud.highScore, scored );

    engine.resetGame();
    PCK_CHECK( engine.renderSnapshot().hud.phase == snap::GamePhase::Attract );
    PCK_CHECK_EQ( engine.renderSnapshot().hud.ballsRemaining, 0U );
    PCK_CHECK_EQ( engine.renderSnapshot().hud.score, std::uint64_t{ 0 } );
    PCK_CHECK_EQ( engine.renderSnapshot().hud.highScore, scored );
}

PCK_TEST_CASE( "scoring, combos, multiplier, extra ball, multiball, ball-save, tilt, and GameOver rules" )
{
    auto table = loadClassicStarterDef();
    table.playfield.ballsPerGame = 2U;
    table.playfield.ballSaveSeconds = 5.0F;
    table.scoringRules.comboWindowSeconds = 2.0F;
    table.scoringRules.maxMultiplier = 4U;
    table.scoringRules.extraBallScore = 400U;
    table.scoringRules.multiballTriggerTag = "saucer_ready";
    table.scoringRules.multiballBallCount = 2U;

    ecs::Registry registry;
    ecs::CommandBuffer commands;
    ecs::EventQueue events;
    const mech::TableWorldHandle world = mech::buildWorldFromTable( table, registry );
    rules::GameState state{};
    phys::NudgeState nudgeState{};

    rules::startNewGame( table, world, registry, state, nudgeState );
    PCK_CHECK( state.phase == snap::GamePhase::ReadyToLaunch );
    PCK_CHECK_EQ( state.ballsRemaining, 2U );

    // Launch ball.
    events.push( ecs::BallLaunchedEvent{ .ball = ecs::kNullEntity, .speed = 1200.0F } );
    {
        ecs::InputSnapshot in{};
        ecs::StepContext ctx{
            .dt = 0.02F, .input = in, .registry = registry, .commands = commands, .events = events, .tickIndex = 0U };
        rules::stepRules( ctx, table, world, state, nudgeState );
        events.clear();
    }
    PCK_CHECK( state.phase == snap::GamePhase::BallInPlay );
    PCK_CHECK( state.ballSaveTimer > 0.0F );

    // Hit bumper 3 times within combo window -> multiplier climbs 1 -> 2 -> 3, crosses extraBallScore (400).
    for( int hit = 0; hit < 3; ++hit )
    {
        events.push( ecs::BumperHitEvent{ .ball = ecs::kNullEntity, .bumper = world.bumperEntities[0] } );
        ecs::InputSnapshot in{};
        ecs::StepContext ctx{ .dt = 0.1F,
                              .input = in,
                              .registry = registry,
                              .commands = commands,
                              .events = events,
                              .tickIndex = static_cast<std::uint64_t>( hit + 1 ) };
        rules::stepRules( ctx, table, world, state, nudgeState );
        events.clear();
    }
    // 100*1 + 100*2 + 100*3 = 600 >= 400 -> extraBallAwarded!
    PCK_CHECK_EQ( state.score, std::uint64_t{ 600 } );
    PCK_CHECK_EQ( state.multiplier, 3U );
    PCK_CHECK_EQ( state.comboCount, 3U );
    PCK_CHECK( state.extraBallAwarded );
    PCK_CHECK_EQ( state.ballsRemaining, 3U );

    // Trigger multiball via saucer capture (lampTag == "saucer_ready").
    events.push( ecs::SaucerEvent{ .ball = ecs::kNullEntity, .saucer = world.saucerEntities[0], .ejected = false } );
    {
        ecs::InputSnapshot in{};
        ecs::StepContext ctx{
            .dt = 0.1F, .input = in, .registry = registry, .commands = commands, .events = events, .tickIndex = 4U };
        rules::stepRules( ctx, table, world, state, nudgeState );
        events.clear();
    }
    PCK_CHECK( state.multiballActive );
    int activeBalls = 0;
    registry.each<phys::Ball>(
        [&]( ecs::Entity, const phys::Ball& b )
        {
            if( b.active )
            {
                ++activeBalls;
            }
        } );
    PCK_CHECK_EQ( activeBalls, 2 );

    // Expire combo window -> multiplier resets to 1.
    {
        ecs::InputSnapshot in{};
        ecs::StepContext ctx{
            .dt = 2.5F, .input = in, .registry = registry, .commands = commands, .events = events, .tickIndex = 5U };
        rules::stepRules( ctx, table, world, state, nudgeState );
        events.clear();
    }
    PCK_CHECK_EQ( state.comboCount, 0U );
    PCK_CHECK_EQ( state.multiplier, 1U );

    // Tilt warning & lockout: flippers disabled and scoring suppressed.
    events.push( ecs::TiltEvent{ false } );
    events.push( ecs::TiltEvent{ true } );
    {
        ecs::InputSnapshot in{};
        ecs::StepContext ctx{
            .dt = 0.05F, .input = in, .registry = registry, .commands = commands, .events = events, .tickIndex = 6U };
        rules::stepRules( ctx, table, world, state, nudgeState );
        events.clear();
    }
    PCK_CHECK_EQ( state.tiltWarnings, 1U );
    PCK_CHECK( state.tilted );
    for( const ecs::Entity fEnt : world.flipperEntities )
    {
        PCK_CHECK( !registry.get<mech::Flipper>( fEnt ).inputEnabled );
    }
    const std::uint64_t scoreBeforeTiltedHit = state.score;
    events.push( ecs::BumperHitEvent{ .ball = ecs::kNullEntity, .bumper = world.bumperEntities[0] } );
    {
        ecs::InputSnapshot in{};
        ecs::StepContext ctx{
            .dt = 0.05F, .input = in, .registry = registry, .commands = commands, .events = events, .tickIndex = 7U };
        rules::stepRules( ctx, table, world, state, nudgeState );
        events.clear();
    }
    PCK_CHECK_EQ( state.score, scoreBeforeTiltedHit );

    // Drain all balls while tilted (ballSave should NOT rescue when tilted!) -> advances to ball 2.
    registry.each<phys::Ball>( [&]( ecs::Entity, phys::Ball& b ) { b.active = false; } );
    events.push( ecs::BallDrainedEvent{ ecs::kNullEntity } );
    {
        ecs::InputSnapshot in{};
        ecs::StepContext ctx{
            .dt = 0.05F, .input = in, .registry = registry, .commands = commands, .events = events, .tickIndex = 8U };
        rules::stepRules( ctx, table, world, state, nudgeState );
        events.clear();
    }
    PCK_CHECK( state.phase == snap::GamePhase::BallDrained );
    PCK_CHECK_EQ( state.ballNumber, 2U );
    PCK_CHECK_EQ( state.ballsRemaining, 2U );

    // Finish drain pause -> ReadyToLaunch with tilt cleared and flippers re-enabled.
    {
        ecs::InputSnapshot in{};
        ecs::StepContext ctx{
            .dt = 0.7F, .input = in, .registry = registry, .commands = commands, .events = events, .tickIndex = 9U };
        rules::stepRules( ctx, table, world, state, nudgeState );
        events.clear();
    }
    PCK_CHECK( state.phase == snap::GamePhase::ReadyToLaunch );
    PCK_CHECK( !state.tilted );
    PCK_CHECK( registry.get<mech::Flipper>( world.flipperEntities[0] ).inputEnabled );

    // Ball-save test: launch ball 2, then drain immediately -> BALL SAVED!
    events.push( ecs::BallLaunchedEvent{ .ball = ecs::kNullEntity, .speed = 1200.0F } );
    {
        ecs::InputSnapshot in{};
        ecs::StepContext ctx{
            .dt = 0.05F, .input = in, .registry = registry, .commands = commands, .events = events, .tickIndex = 10U };
        rules::stepRules( ctx, table, world, state, nudgeState );
        events.clear();
    }
    registry.each<phys::Ball>( [&]( ecs::Entity, phys::Ball& b ) { b.active = false; } );
    events.push( ecs::BallDrainedEvent{ ecs::kNullEntity } );
    {
        ecs::InputSnapshot in{};
        ecs::StepContext ctx{
            .dt = 0.05F, .input = in, .registry = registry, .commands = commands, .events = events, .tickIndex = 11U };
        rules::stepRules( ctx, table, world, state, nudgeState );
        events.clear();
    }
    PCK_CHECK( state.phase == snap::GamePhase::ReadyToLaunch );
    PCK_CHECK_EQ( state.ballsRemaining, 2U );
    PCK_CHECK_EQ( state.statusBanner, std::string{ "BALL SAVED!" } );
    PCK_CHECK_EQ( state.ballSaveTimer, 0.0F );
    PCK_CHECK( !state.ballSaveArmed );

    // Regression: re-launching the saved ball must NOT re-arm ballSave; immediate drain advances to ball 3.
    events.push( ecs::BallLaunchedEvent{ .ball = ecs::kNullEntity, .speed = 1200.0F } );
    {
        ecs::InputSnapshot in{};
        ecs::StepContext ctx{
            .dt = 0.05F, .input = in, .registry = registry, .commands = commands, .events = events, .tickIndex = 12U };
        rules::stepRules( ctx, table, world, state, nudgeState );
        events.clear();
    }
    PCK_CHECK_EQ( state.ballSaveTimer, 0.0F );
    registry.each<phys::Ball>( [&]( ecs::Entity, phys::Ball& b ) { b.active = false; } );
    events.push( ecs::BallDrainedEvent{ ecs::kNullEntity } );
    {
        ecs::InputSnapshot in{};
        ecs::StepContext ctx{
            .dt = 0.05F, .input = in, .registry = registry, .commands = commands, .events = events, .tickIndex = 13U };
        rules::stepRules( ctx, table, world, state, nudgeState );
        events.clear();
    }
    PCK_CHECK( state.phase == snap::GamePhase::BallDrained );
    PCK_CHECK_EQ( state.ballNumber, 3U );
    PCK_CHECK_EQ( state.ballsRemaining, 1U );

    // Drain final ball (ball 3) -> GameOver.
    {
        ecs::InputSnapshot in{};
        ecs::StepContext ctx{
            .dt = 0.7F, .input = in, .registry = registry, .commands = commands, .events = events, .tickIndex = 14U };
        rules::stepRules( ctx, table, world, state, nudgeState );
        events.clear();
    }
    PCK_CHECK( state.phase == snap::GamePhase::ReadyToLaunch );
    PCK_CHECK( state.ballSaveArmed );
    events.push( ecs::BallLaunchedEvent{ .ball = ecs::kNullEntity, .speed = 1200.0F } );
    {
        ecs::InputSnapshot in{};
        ecs::StepContext ctx{
            .dt = 0.05F, .input = in, .registry = registry, .commands = commands, .events = events, .tickIndex = 15U };
        rules::stepRules( ctx, table, world, state, nudgeState );
        events.clear();
    }
    PCK_CHECK( state.ballSaveTimer > 0.0F );
    {
        ecs::InputSnapshot in{};
        ecs::StepContext ctx{
            .dt = 6.0F, .input = in, .registry = registry, .commands = commands, .events = events, .tickIndex = 16U };
        rules::stepRules( ctx, table, world, state, nudgeState );
        events.clear();
    }
    registry.each<phys::Ball>( [&]( ecs::Entity, phys::Ball& ball ) { ball.active = false; } );
    events.push( ecs::BallDrainedEvent{ ecs::kNullEntity } );
    {
        ecs::InputSnapshot in{};
        ecs::StepContext ctx{
            .dt = 0.7F, .input = in, .registry = registry, .commands = commands, .events = events, .tickIndex = 17U };
        rules::stepRules( ctx, table, world, state, nudgeState );
        events.clear();
    }
    PCK_CHECK( state.phase == snap::GamePhase::GameOver );
    PCK_CHECK_EQ( state.ballsRemaining, 0U );
    PCK_CHECK( state.highScore >= state.score );
}

PCK_TEST_CASE( "lamp animation patterns and snapshot completeness" )
{
    PCK_CHECK_EQ( rules::evaluateLampIntensity( rules::LampPattern::Off, 1.0F, 0U, 0.0F ), 0.0F );
    PCK_CHECK_EQ( rules::evaluateLampIntensity( rules::LampPattern::Solid, 1.0F, 0U, 0.0F ), 1.0F );
    PCK_CHECK_EQ( rules::evaluateLampIntensity( rules::LampPattern::Off, 1.0F, 0U, 0.1F ), 1.0F );
    PCK_CHECK_EQ( rules::evaluateLampIntensity( rules::LampPattern::Blink, 0.1F, 0U, 0.0F ), 1.0F );
    PCK_CHECK_EQ( rules::evaluateLampIntensity( rules::LampPattern::Blink, 0.45F, 0U, 0.0F ), 0.1F );
    const float p0 = rules::evaluateLampIntensity( rules::LampPattern::Pulse, 0.0F, 0U, 0.0F );
    const float p1 = rules::evaluateLampIntensity( rules::LampPattern::Pulse, 0.314F, 0U, 0.0F );
    PCK_CHECK( p1 > p0 );
    const float c0 = rules::evaluateLampIntensity( rules::LampPattern::Chase, 0.0F, 0U, 0.0F );
    const float c1 = rules::evaluateLampIntensity( rules::LampPattern::Chase, 0.0F, 1U, 0.0F );
    PCK_CHECK( c0 != c1 );

    PinballEngine engine;
    const auto table = loadClassicStarterDef();
    PCK_REQUIRE( engine.loadTable( table ).has_value() );
    engine.startGame();
    launchCurrentBall( engine );
    engine.step( 1.0F / 60.0F, ecs::InputSnapshot{} );

    const auto& snap = engine.renderSnapshot();
    PCK_CHECK_EQ( snap.flippers.size(), table.flippers.size() );
    PCK_CHECK_EQ( snap.plungers.size(), std::size_t{ 1 } );
    PCK_CHECK_EQ( snap.bumpers.size(), table.bumpers.size() );
    PCK_CHECK_EQ( snap.slingshots.size(), table.slingshots.size() );
    PCK_CHECK_EQ( snap.targets.size(), table.targets.size() );
    PCK_CHECK_EQ( snap.rollovers.size(), table.rollovers.size() );
    PCK_CHECK_EQ( snap.spinners.size(), table.spinners.size() );
    PCK_CHECK_EQ( snap.saucers.size(), table.saucers.size() );
    PCK_CHECK_EQ( snap.lamps.size(), table.lamps.size() );
    PCK_REQUIRE( !snap.balls.empty() );
    PCK_CHECK( snap.balls[0].z >= 0.0F );
    PCK_CHECK_NEAR( snap.flippers[0].height, table.flippers[0].height, 1e-5F );
    PCK_CHECK_NEAR( snap.bumpers[0].height, table.bumpers[0].height, 1e-5F );
    PCK_CHECK_NEAR( snap.targets[0].height, table.targets[0].height, 1e-5F );
    PCK_CHECK_NEAR( snap.lamps[0].height, table.lamps[0].height, 1e-5F );
}

PCK_TEST_CASE( "PinballEngine replays identically bit-for-bit given identical inputs" )
{
    const std::string json = loadClassicStarterJson();
    PinballEngine a;
    PinballEngine b;
    PCK_REQUIRE( a.loadTableJson( json ).has_value() );
    PCK_REQUIRE( b.loadTableJson( json ).has_value() );
    a.startGame();
    b.startGame();

    std::vector<ecs::InputSnapshot> inputs( 300 );
    for( std::size_t i = 0U; i < inputs.size(); ++i )
    {
        if( i < 15U )
        {
            inputs[i].plungerPull = 0.9F;
        }
        else if( i == 15U )
        {
            inputs[i].plungerPull = 0.9F;
            inputs[i].plungerReleased = true;
        }
        inputs[i].leftFlipperHeld = i % 40U < 12U;
        inputs[i].rightFlipperHeld = ( i + 20U ) % 40U < 12U;
        inputs[i].nudgeUp = i == 120U;
    }

    constexpr float kDt = 1.0F / 120.0F;
    for( const auto& in : inputs )
    {
        a.step( kDt, in );
        b.step( kDt, in );
    }

    const auto& sa = a.renderSnapshot();
    const auto& sb = b.renderSnapshot();
    PCK_CHECK_EQ( sa.tickIndex, sb.tickIndex );
    PCK_CHECK( sa == sb );
    PCK_REQUIRE( sa.balls.size() == sb.balls.size() && !sa.balls.empty() );
    PCK_CHECK_EQ( std::bit_cast<std::uint64_t>( sa.balls[0].position ),
                  std::bit_cast<std::uint64_t>( sb.balls[0].position ) );
    PCK_CHECK_EQ( std::bit_cast<std::uint64_t>( sa.balls[0].velocity ),
                  std::bit_cast<std::uint64_t>( sb.balls[0].velocity ) );
}

PCK_TEST_CASE( "ramp traversal awards points with multiplier and is suppressed on tilt" )
{
    auto table = loadClassicStarterDef();
    table.scoringRules.comboWindowSeconds = 3.0F;
    table.scoringRules.maxMultiplier = 4U;
    table.scoringRules.multiballTriggerTag.clear();

    ecs::Registry registry;
    ecs::CommandBuffer commands;
    ecs::EventQueue events;
    const mech::TableWorldHandle world = mech::buildWorldFromTable( table, registry );
    PCK_REQUIRE( !world.rampEntities.empty() );
    const ecs::Entity rampEnt = world.rampEntities[0];
    const auto& rampSensor = registry.get<mech::RampSensor>( rampEnt );
    const std::uint64_t expectedBase = rampSensor.pointsAwarded;
    PCK_REQUIRE( expectedBase > 0U );

    rules::GameState state{};
    phys::NudgeState nudgeState{};
    rules::startNewGame( table, world, registry, state, nudgeState );

    events.push( ecs::BallLaunchedEvent{ .ball = ecs::kNullEntity, .speed = 1200.0F } );
    {
        ecs::InputSnapshot in{};
        ecs::StepContext ctx{
            .dt = 0.02F, .input = in, .registry = registry, .commands = commands, .events = events, .tickIndex = 0U };
        rules::stepRules( ctx, table, world, state, nudgeState );
        events.clear();
    }

    // First ramp entry -> 1x base points, multiplier advances on second entry -> 2x base points.
    events.push( ecs::RolloverEvent{ .ball = ecs::kNullEntity, .rollover = rampEnt } );
    {
        ecs::InputSnapshot in{};
        ecs::StepContext ctx{
            .dt = 0.05F, .input = in, .registry = registry, .commands = commands, .events = events, .tickIndex = 1U };
        rules::stepRules( ctx, table, world, state, nudgeState );
        events.clear();
    }
    PCK_CHECK_EQ( state.score, expectedBase );
    PCK_CHECK_EQ( state.multiplier, 1U );

    events.push( ecs::RolloverEvent{ .ball = ecs::kNullEntity, .rollover = rampEnt } );
    {
        ecs::InputSnapshot in{};
        ecs::StepContext ctx{
            .dt = 0.05F, .input = in, .registry = registry, .commands = commands, .events = events, .tickIndex = 2U };
        rules::stepRules( ctx, table, world, state, nudgeState );
        events.clear();
    }
    PCK_CHECK_EQ( state.multiplier, 2U );
    PCK_CHECK_EQ( state.score, expectedBase + expectedBase * 2U );

    // Tilt lockout suppresses ramp scoring.
    events.push( ecs::TiltEvent{ .lockout = true } );
    events.push( ecs::RolloverEvent{ .ball = ecs::kNullEntity, .rollover = rampEnt } );
    {
        ecs::InputSnapshot in{};
        ecs::StepContext ctx{
            .dt = 0.05F, .input = in, .registry = registry, .commands = commands, .events = events, .tickIndex = 3U };
        rules::stepRules( ctx, table, world, state, nudgeState );
        events.clear();
    }
    PCK_CHECK( state.tilted );
    PCK_CHECK_EQ( state.score, expectedBase + expectedBase * 2U );
}

int main()
{
    return pck::test::runAll();
}
