#include "test_framework.hpp"

#include <pck/core/ecs/command_buffer.hpp>
#include <pck/core/ecs/events.hpp>
#include <pck/core/ecs/registry.hpp>
#include <pck/core/ecs/scheduler.hpp>
#include <pck/core/mechanics/components.hpp>
#include <pck/core/mechanics/mechanics_systems.hpp>
#include <pck/core/mechanics/table_builder.hpp>
#include <pck/core/physics/components.hpp>
#include <pck/core/physics/physics_system.hpp>
#include <pck/core/table/table_serialization.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

namespace mech = pck::core::mechanics;
namespace phys = pck::core::physics;
namespace ecs = pck::core::ecs;
namespace tbl = pck::core::table;
namespace math = pck::core::math;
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

[[nodiscard]] tbl::TableDefinition loadClassicStarter()
{
    const std::filesystem::path path = std::filesystem::path{ PCK_ASSETS_DIR } / "tables" / "classic_starter.json";
    const auto parsed = tbl::parseTableDefinition( readTextFile( path ) );
    PCK_REQUIRE( parsed.has_value() );
    return *parsed;
}

} // namespace

PCK_TEST_CASE( "buildWorldFromTable populates classic_starter entities accurately" )
{
    const auto table = loadClassicStarter();
    ecs::Registry registry;
    const mech::TableWorldHandle world = mech::buildWorldFromTable( table, registry );

    PCK_CHECK_EQ( world.wallEntities.size(), std::size_t{ 15 } );
    PCK_CHECK_EQ( world.arcWallEntities.size(), table.arcWalls.size() );
    PCK_CHECK_EQ( world.gateEntities.size(), table.oneWayGates.size() );
    PCK_CHECK_EQ( world.flipperEntities.size(), table.flippers.size() );
    PCK_CHECK( !world.plungerEntity.isNull() );
    PCK_CHECK_EQ( world.bumperEntities.size(), table.bumpers.size() );
    PCK_CHECK_EQ( world.slingshotEntities.size(), table.slingshots.size() );
    PCK_CHECK_EQ( world.slingshotEdgeEntities.size(), table.slingshots.size() * 3U );
    PCK_CHECK_EQ( world.targetEntities.size(), table.targets.size() );
    PCK_CHECK_EQ( world.dropBankEntities.size(), std::size_t{ 1 } );
    PCK_CHECK_EQ( world.rolloverEntities.size(), table.rollovers.size() );
    PCK_CHECK_EQ( world.spinnerEntities.size(), table.spinners.size() );
    PCK_CHECK_EQ( world.saucerEntities.size(), table.saucers.size() );
    PCK_CHECK( !world.drainEntity.isNull() );
    PCK_CHECK_EQ( world.lampEntities.size(), table.lamps.size() );
    PCK_CHECK_EQ( world.rampEntities.size(), table.ramps.size() );
    PCK_REQUIRE( !world.rampEntities.empty() );
    PCK_CHECK_EQ( registry.get<phys::RampSurface>( world.rampEntities[0] ).id, std::string{ "skyway_ramp" } );
    PCK_CHECK_EQ( registry.get<mech::RampSensor>( world.rampEntities[0] ).id, std::string{ "skyway_ramp" } );

    const auto& plunger = registry.get<mech::Plunger>( world.plungerEntity );
    PCK_CHECK( plunger.laneRect.contains( world.ballSpawnPosition ) );
    const auto& bank = registry.get<mech::DropTargetBank>( world.dropBankEntities[0] );
    PCK_CHECK_EQ( bank.bankId, std::string{ "alpha" } );
    PCK_CHECK_EQ( bank.targets.size(), std::size_t{ 3 } );
}

PCK_TEST_CASE( "plunger launches ball up shooter lane past one-way gate onto playfield" )
{
    const auto table = loadClassicStarter();
    ecs::Registry registry;
    ecs::CommandBuffer commands;
    ecs::EventQueue events;
    const mech::TableWorldHandle world = mech::buildWorldFromTable( table, registry );
    const ecs::Entity ball = mech::spawnBall( registry, world.ballSpawnPosition, world.ballRadius, world.ballMass );

    constexpr float kDt = 1.0F / 120.0F;
    // Pull plunger for a few ticks.
    for( int i = 0; i < 10; ++i )
    {
        ecs::InputSnapshot input{};
        input.plungerPull = 0.95F;
        ecs::StepContext ctx{ .dt = kDt,
                              .input = input,
                              .registry = registry,
                              .commands = commands,
                              .events = events,
                              .tickIndex = static_cast<std::uint64_t>( i ) };
        mech::stepPlunger( ctx );
        phys::stepPhysics( ctx, world.physicsConfig );
        commands.flush( registry );
    }
    PCK_CHECK( registry.get<phys::Transform2D>( ball ).position.y > world.ballSpawnPosition.y );

    // Release plunger.
    bool sawLaunch = false;
    {
        ecs::InputSnapshot input{};
        input.plungerPull = 0.95F;
        input.plungerReleased = true;
        ecs::StepContext ctx{
            .dt = kDt, .input = input, .registry = registry, .commands = commands, .events = events, .tickIndex = 10U };
        mech::stepPlunger( ctx );
        phys::stepPhysics( ctx, world.physicsConfig );
        commands.flush( registry );
    }
    for( const auto& ev : events.events() )
    {
        if( std::holds_alternative<ecs::BallLaunchedEvent>( ev ) )
        {
            sawLaunch = true;
        }
    }
    PCK_CHECK( sawLaunch );

    // Simulate until ball crosses shooter gate (x < 350) onto the playfield.
    bool enteredPlayfield = false;
    for( int i = 11; i < 240; ++i )
    {
        ecs::InputSnapshot input{};
        ecs::StepContext ctx{ .dt = kDt,
                              .input = input,
                              .registry = registry,
                              .commands = commands,
                              .events = events,
                              .tickIndex = static_cast<std::uint64_t>( i ) };
        mech::stepPlunger( ctx );
        phys::stepPhysics( ctx, world.physicsConfig );
        commands.flush( registry );
        if( registry.get<phys::Transform2D>( ball ).position.x < 345.0F )
        {
            enteredPlayfield = true;
            break;
        }
    }
    PCK_CHECK( enteredPlayfield );
}

PCK_TEST_CASE( "flipper imparts higher speed near tip than base and does not tunnel" )
{
    auto makeScenario = []( float xOffsetFromPivot )
    {
        ecs::Registry registry;
        ecs::CommandBuffer commands;
        ecs::EventQueue events;

        const ecs::Entity flipperEnt = registry.createEntity();
        const mech::Flipper flipper{
            .id = "left",
            .side = tbl::FlipperSide::Left,
            .pivot = { .x = 100.0F, .y = 500.0F },
            .length = 60.0F,
            .baseRadius = 9.0F,
            .tipRadius = 5.0F,
            .restAngleRad = 0.4F,
            .activeAngleRad = -0.5F,
            .angularSpeedRadPerSec = 18.0F,
            .currentAngleRad = 0.4F,
            .prevAngleRad = 0.4F,
            .restitution = 0.65F,
        };
        registry.emplace<mech::Flipper>( flipperEnt, flipper );
        registry.emplace<phys::CapsuleCollider>( flipperEnt, Vec2{ .x = 100.0F, .y = 500.0F },
                                                 Vec2{ .x = 155.0F, .y = 523.0F }, 9.0F, 5.0F, true );

        const float yOnRest = 500.0F + std::tan( 0.4F ) * xOffsetFromPivot - 16.0F;
        const ecs::Entity ball =
            mech::spawnBall( registry, Vec2{ .x = 100.0F + xOffsetFromPivot, .y = yOnRest }, 10.0F, 1.0F );

        phys::TablePhysicsConfig cfg{};
        cfg.gravity = { .x = 0.0F, .y = 780.0F };

        float maxUpwardSpeed = 0.0F;
        bool sawFlipperHit = false;
        constexpr float kDt = 1.0F / 120.0F;
        for( int i = 0; i < 15; ++i )
        {
            ecs::InputSnapshot input{};
            input.leftFlipperHeld = true;
            ecs::StepContext ctx{ .dt = kDt,
                                  .input = input,
                                  .registry = registry,
                                  .commands = commands,
                                  .events = events,
                                  .tickIndex = static_cast<std::uint64_t>( i ) };
            mech::stepFlippers( ctx, true );
            phys::stepPhysics( ctx, cfg );
            commands.flush( registry );

            const auto& vel = registry.get<phys::Velocity2D>( ball ).linear;
            if( vel.y < 0.0F )
            {
                maxUpwardSpeed = std::max( maxUpwardSpeed, -vel.y );
            }
            const auto& pos = registry.get<phys::Transform2D>( ball ).position;
            PCK_CHECK( pos.y < 515.0F );
        }
        for( const auto& ev : events.events() )
        {
            if( std::holds_alternative<ecs::FlipperHitEvent>( ev ) )
            {
                sawFlipperHit = true;
            }
        }
        PCK_CHECK( sawFlipperHit );
        return maxUpwardSpeed;
    };

    const float baseSpeed = makeScenario( 15.0F );
    const float tipSpeed = makeScenario( 50.0F );
    PCK_CHECK( baseSpeed > 150.0F );
    PCK_CHECK( tipSpeed > baseSpeed * 1.8F );
}

PCK_TEST_CASE( "pop bumper and slingshot apply kick impulses and emit events" )
{
    const auto table = loadClassicStarter();
    ecs::Registry registry;
    ecs::CommandBuffer commands;
    ecs::EventQueue events;
    const mech::TableWorldHandle world = mech::buildWorldFromTable( table, registry );

    const auto& bumper = registry.get<mech::PopBumper>( world.bumperEntities[0] );
    const ecs::Entity ball1 =
        mech::spawnBall( registry, bumper.position + Vec2{ .x = 0.0F, .y = -( bumper.radius + 12.0F ) }, 10.0F, 1.0F,
                         Vec2{ .x = 0.0F, .y = 320.0F } );

    const auto& sling = registry.get<mech::Slingshot>( world.slingshotEntities[0] );
    const Vec2 edgeMid = ( sling.a + sling.b ) * 0.5F;
    const ecs::Entity ball2 = mech::spawnBall( registry, edgeMid + Vec2{ .x = 14.0F, .y = -6.0F }, 10.0F, 1.0F,
                                               Vec2{ .x = -320.0F, .y = 120.0F } );

    bool sawBumperHit = false;
    bool sawSlingshotHit = false;
    constexpr float kDt = 1.0F / 120.0F;
    for( int i = 0; i < 12; ++i )
    {
        ecs::InputSnapshot input{};
        std::vector<phys::ContactRecord> contacts;
        ecs::StepContext ctx{ .dt = kDt,
                              .input = input,
                              .registry = registry,
                              .commands = commands,
                              .events = events,
                              .tickIndex = static_cast<std::uint64_t>( i ) };
        phys::stepPhysics( ctx, world.physicsConfig, contacts );
        mech::stepTableInteractions( ctx, contacts );
        commands.flush( registry );
    }

    for( const auto& ev : events.events() )
    {
        if( std::holds_alternative<ecs::BumperHitEvent>( ev ) )
        {
            sawBumperHit = true;
        }
        if( std::holds_alternative<ecs::SlingshotHitEvent>( ev ) )
        {
            sawSlingshotHit = true;
        }
    }
    PCK_CHECK( sawBumperHit );
    PCK_CHECK( sawSlingshotHit );
    PCK_CHECK( registry.get<phys::Velocity2D>( ball1 ).linear.y < -200.0F );
    PCK_CHECK( registry.get<phys::Velocity2D>( ball2 ).linear.x > 150.0F );
}

PCK_TEST_CASE( "drop target bank tracks drops, disables colliders, and resets after delay" )
{
    const auto table = loadClassicStarter();
    ecs::Registry registry;
    ecs::CommandBuffer commands;
    ecs::EventQueue events;
    const mech::TableWorldHandle world = mech::buildWorldFromTable( table, registry );

    const ecs::Entity bankEnt = world.dropBankEntities[0];
    const auto targetEntities = registry.get<mech::DropTargetBank>( bankEnt ).targets;
    PCK_REQUIRE( targetEntities.size() == 3U );

    const ecs::Entity dummyBall = mech::spawnBall( registry, Vec2{ .x = 200.0F, .y = 400.0F }, 10.0F, 1.0F );
    constexpr float kDt = 0.05F;
    for( std::size_t idx = 0U; idx < targetEntities.size(); ++idx )
    {
        const auto& t = registry.get<mech::Target>( targetEntities[idx] );
        const std::vector contacts{
            phys::ContactRecord{ .ball = dummyBall,
                                 .collider = targetEntities[idx],
                                 .point = ( t.start + t.end ) * 0.5F,
                                 .normal = { .x = 1.0F, .y = 0.0F },
                                 .impactSpeed = 200.0F },
        };
        ecs::InputSnapshot input{};
        ecs::StepContext ctx{
            .dt = kDt, .input = input, .registry = registry, .commands = commands, .events = events, .tickIndex = idx };
        mech::stepTableInteractions( ctx, contacts );
        PCK_CHECK( registry.get<mech::Target>( targetEntities[idx] ).dropped );
        PCK_CHECK( !registry.get<phys::SegmentCollider>( targetEntities[idx] ).enabled );
    }

    const auto& bank = registry.get<mech::DropTargetBank>( bankEnt );
    PCK_CHECK( bank.pendingReset );
    PCK_CHECK_EQ( bank.completions, 1U );

    // Advance past resetDelaySeconds (0.6s).
    for( int i = 0; i < 15; ++i )
    {
        ecs::InputSnapshot input{};
        ecs::StepContext ctx{ .dt = kDt,
                              .input = input,
                              .registry = registry,
                              .commands = commands,
                              .events = events,
                              .tickIndex = static_cast<std::uint64_t>( i + 10 ) };
        mech::stepTableInteractions( ctx, {} );
    }
    PCK_CHECK( !registry.get<mech::DropTargetBank>( bankEnt ).pendingReset );
    for( const ecs::Entity tEnt : targetEntities )
    {
        PCK_CHECK( !registry.get<mech::Target>( tEnt ).dropped );
        PCK_CHECK( registry.get<phys::SegmentCollider>( tEnt ).enabled );
    }
}

PCK_TEST_CASE( "rollover, spinner, saucer capture-hold-eject, and drain behave deterministically" )
{
    const auto table = loadClassicStarter();
    ecs::Registry registry;
    ecs::CommandBuffer commands;
    ecs::EventQueue events;
    const mech::TableWorldHandle world = mech::buildWorldFromTable( table, registry );

    // 1. Rollover rising edge.
    const auto& rollover = registry.get<mech::RolloverSwitch>( world.rolloverEntities[0] );
    const ecs::Entity ball = mech::spawnBall( registry, rollover.position, 10.0F, 1.0F );
    constexpr float kDt = 0.05F;
    for( int i = 0; i < 3; ++i )
    {
        ecs::InputSnapshot input{};
        ecs::StepContext ctx{ .dt = kDt,
                              .input = input,
                              .registry = registry,
                              .commands = commands,
                              .events = events,
                              .tickIndex = static_cast<std::uint64_t>( i ) };
        mech::stepTableInteractions( ctx, {} );
    }
    int rolloverEvents = 0;
    for( const auto& ev : events.events() )
    {
        if( std::holds_alternative<ecs::RolloverEvent>( ev ) )
        {
            ++rolloverEvents;
        }
    }
    PCK_CHECK_EQ( rolloverEvents, 1 );

    // Leave and re-enter rollover -> fires second time.
    registry.get<phys::Transform2D>( ball ).position = Vec2{ .x = 200.0F, .y = 500.0F };
    {
        ecs::InputSnapshot input{};
        ecs::StepContext ctx{
            .dt = kDt, .input = input, .registry = registry, .commands = commands, .events = events, .tickIndex = 3U };
        mech::stepTableInteractions( ctx, {} );
    }
    registry.get<phys::Transform2D>( ball ).position = rollover.position;
    {
        ecs::InputSnapshot input{};
        ecs::StepContext ctx{
            .dt = kDt, .input = input, .registry = registry, .commands = commands, .events = events, .tickIndex = 4U };
        mech::stepTableInteractions( ctx, {} );
    }
    rolloverEvents = 0;
    for( const auto& ev : events.events() )
    {
        if( std::holds_alternative<ecs::RolloverEvent>( ev ) )
        {
            ++rolloverEvents;
        }
    }
    PCK_CHECK_EQ( rolloverEvents, 2 );

    // 2. Spinner crossing.
    events.clear();
    const auto& spinner = registry.get<mech::Spinner>( world.spinnerEntities[0] );
    registry.get<phys::Transform2D>( ball ).position = spinner.center + Vec2{ .x = 0.0F, .y = -10.0F };
    registry.get<phys::Velocity2D>( ball ).linear = Vec2{ .x = 0.0F, .y = -700.0F };
    for( int i = 0; i < 10; ++i )
    {
        ecs::InputSnapshot input{};
        ecs::StepContext ctx{ .dt = 0.02F,
                              .input = input,
                              .registry = registry,
                              .commands = commands,
                              .events = events,
                              .tickIndex = static_cast<std::uint64_t>( i + 10 ) };
        mech::stepTableInteractions( ctx, {} );
        registry.get<phys::Transform2D>( ball ).position = Vec2{ .x = 200.0F, .y = 500.0F };
        registry.get<phys::Velocity2D>( ball ).linear = {};
    }
    bool sawSpinner = false;
    for( const auto& ev : events.events() )
    {
        if( std::holds_alternative<ecs::SpinnerEvent>( ev ) )
        {
            sawSpinner = true;
        }
    }
    PCK_CHECK( sawSpinner );

    // 3. Kickout saucer capture -> hold -> eject.
    events.clear();
    const auto& saucer = registry.get<mech::KickoutSaucer>( world.saucerEntities[0] );
    registry.get<phys::Transform2D>( ball ).position = saucer.position;
    registry.get<phys::Velocity2D>( ball ).linear = Vec2{ .x = 50.0F, .y = 50.0F };
    bool sawCaptured = false;
    bool sawEjected = false;
    for( int i = 0; i < 30; ++i )
    {
        ecs::InputSnapshot input{};
        std::vector<phys::ContactRecord> contacts;
        ecs::StepContext ctx{ .dt = 0.05F,
                              .input = input,
                              .registry = registry,
                              .commands = commands,
                              .events = events,
                              .tickIndex = static_cast<std::uint64_t>( i + 30 ) };
        phys::stepPhysics( ctx, world.physicsConfig, contacts );
        mech::stepTableInteractions( ctx, contacts );
        if( i == 1 )
        {
            PCK_CHECK( registry.get<phys::Ball>( ball ).captured );
        }
        if( !registry.get<phys::Ball>( ball ).captured && i > 10 )
        {
            break;
        }
    }
    for( const auto& ev : events.events() )
    {
        if( const auto* se = std::get_if<ecs::SaucerEvent>( &ev ) )
        {
            sawCaptured = sawCaptured || !se->ejected;
            sawEjected = sawEjected || se->ejected;
        }
    }
    PCK_CHECK( sawCaptured );
    PCK_CHECK( sawEjected );
    PCK_CHECK( !registry.get<phys::Ball>( ball ).captured );
    PCK_CHECK( registry.get<phys::Velocity2D>( ball ).linear == saucer.ejectVelocity );

    // 4. Drain zone.
    events.clear();
    const auto& drain = registry.get<mech::DrainZone>( world.drainEntity );
    registry.get<phys::Transform2D>( ball ).position = ( drain.rect.min + drain.rect.max ) * 0.5F;
    {
        ecs::InputSnapshot input{};
        ecs::StepContext ctx{ .dt = 0.02F,
                              .input = input,
                              .registry = registry,
                              .commands = commands,
                              .events = events,
                              .tickIndex = 99U };
        mech::stepTableInteractions( ctx, {} );
        commands.flush( registry );
    }
    PCK_CHECK( !registry.isAlive( ball ) );
    bool sawDrained = false;
    for( const auto& ev : events.events() )
    {
        if( std::holds_alternative<ecs::BallDrainedEvent>( ev ) )
        {
            sawDrained = true;
        }
    }
    PCK_CHECK( sawDrained );
}

PCK_TEST_CASE( "passive-side slingshot corner hit does not kick and flippersEnabled=false returns flipper" )
{
    const auto table = loadClassicStarter();
    ecs::Registry registry;
    ecs::CommandBuffer commands;
    ecs::EventQueue events;
    const mech::TableWorldHandle world = mech::buildWorldFromTable( table, registry );

    // Ball approaching vertex a=(68,555) of sling_left from the passive left inlane side.
    const auto& sling = registry.get<mech::Slingshot>( world.slingshotEntities[0] );
    const ecs::Entity ball = mech::spawnBall( registry, sling.a + Vec2{ .x = -12.0F, .y = 0.0F }, 10.0F, 1.0F,
                                              Vec2{ .x = 260.0F, .y = 60.0F } );

    constexpr float kDt = 1.0F / 120.0F;
    for( int i = 0; i < 6; ++i )
    {
        ecs::InputSnapshot input{};
        std::vector<phys::ContactRecord> contacts;
        ecs::StepContext ctx{ .dt = kDt,
                              .input = input,
                              .registry = registry,
                              .commands = commands,
                              .events = events,
                              .tickIndex = static_cast<std::uint64_t>( i ) };
        phys::stepPhysics( ctx, world.physicsConfig, contacts );
        mech::stepTableInteractions( ctx, contacts );
        commands.flush( registry );
    }

    bool sawSlingshotHit = false;
    for( const auto& ev : events.events() )
    {
        if( std::holds_alternative<ecs::SlingshotHitEvent>( ev ) )
        {
            sawSlingshotHit = true;
        }
    }
    PCK_CHECK( !sawSlingshotHit );
    PCK_CHECK( registry.get<phys::Transform2D>( ball ).position.x < sling.a.x );

    // Flipper actuation with flippersEnabled=false returns a raised flipper to restAngleRad.
    const ecs::Entity leftFlipperEnt = world.flipperEntities[0];
    auto& flipper = registry.get<mech::Flipper>( leftFlipperEnt );
    flipper.currentAngleRad = flipper.activeAngleRad;
    flipper.prevAngleRad = flipper.activeAngleRad;
    for( int i = 0; i < 20; ++i )
    {
        ecs::InputSnapshot input{};
        input.leftFlipperHeld = true;
        ecs::StepContext ctx{ .dt = 0.01F,
                              .input = input,
                              .registry = registry,
                              .commands = commands,
                              .events = events,
                              .tickIndex = static_cast<std::uint64_t>( i + 10 ) };
        mech::stepFlippers( ctx, false );
    }
    PCK_CHECK_NEAR( registry.get<mech::Flipper>( leftFlipperEnt ).currentAngleRad, flipper.restAngleRad, 1e-4F );
}

PCK_TEST_CASE( "elevated ball skips lower mechanics and ramp sensor fires once per traversal" )
{
    const auto table = loadClassicStarter();
    ecs::Registry registry;
    ecs::CommandBuffer commands;
    ecs::EventQueue events;
    const mech::TableWorldHandle world = mech::buildWorldFromTable( table, registry );

    const auto& rollover = registry.get<mech::RolloverSwitch>( world.rolloverEntities[0] );
    const ecs::Entity ball = mech::spawnBall( registry, rollover.position, 10.0F, 1.0F );
    registry.get<phys::Ball>( ball ).z = 44.0F;

    {
        ecs::InputSnapshot input{};
        ecs::StepContext ctx{ .dt = 0.02F,
                              .input = input,
                              .registry = registry,
                              .commands = commands,
                              .events = events,
                              .tickIndex = 0U };
        mech::stepTableInteractions( ctx, {} );
        commands.flush( registry );
    }
    PCK_CHECK( !registry.get<mech::RolloverSwitch>( world.rolloverEntities[0] ).occupied );

    // Elevated ball above left flipper does not collide when flipper actuates.
    const auto& leftFlipper = registry.get<mech::Flipper>( world.flipperEntities[0] );
    registry.get<phys::Transform2D>( ball ).position = leftFlipper.pivot + Vec2{ .x = 35.0F, .y = 0.0F };
    for( int i = 0; i < 8; ++i )
    {
        ecs::InputSnapshot input{};
        input.leftFlipperHeld = true;
        ecs::StepContext ctx{ .dt = 0.01F,
                              .input = input,
                              .registry = registry,
                              .commands = commands,
                              .events = events,
                              .tickIndex = static_cast<std::uint64_t>( i + 1 ) };
        mech::stepFlippers( ctx, true );
    }

    // Elevated ball over drain zone is not drained.
    const auto& drain = registry.get<mech::DrainZone>( world.drainEntity );
    registry.get<phys::Transform2D>( ball ).position = ( drain.rect.min + drain.rect.max ) * 0.5F;
    {
        ecs::InputSnapshot input{};
        ecs::StepContext ctx{ .dt = 0.02F,
                              .input = input,
                              .registry = registry,
                              .commands = commands,
                              .events = events,
                              .tickIndex = 10U };
        mech::stepTableInteractions( ctx, {} );
        commands.flush( registry );
    }
    PCK_CHECK( registry.isAlive( ball ) );

    for( const auto& ev : events.events() )
    {
        PCK_CHECK( !std::holds_alternative<ecs::RolloverEvent>( ev ) );
        PCK_CHECK( !std::holds_alternative<ecs::FlipperHitEvent>( ev ) );
        PCK_CHECK( !std::holds_alternative<ecs::BallDrainedEvent>( ev ) );
    }

    // RampSensor fires once on ramp entry across multiple riding ticks, then re-arms on exit.
    events.clear();
    const ecs::Entity rampEnt = world.rampEntities[0];
    registry.get<phys::Ball>( ball ).activeRamp = rampEnt;
    for( int i = 0; i < 4; ++i )
    {
        ecs::InputSnapshot input{};
        ecs::StepContext ctx{ .dt = 0.02F,
                              .input = input,
                              .registry = registry,
                              .commands = commands,
                              .events = events,
                              .tickIndex = static_cast<std::uint64_t>( i + 20 ) };
        mech::stepTableInteractions( ctx, {} );
    }
    int rampAudioCount = 0;
    int rampRolloverCount = 0;
    int rawScoreCount = 0;
    for( const auto& ev : events.events() )
    {
        if( const auto* audio = std::get_if<ecs::AudioCueEvent>( &ev ) )
        {
            if( audio->soundKey == "ramp" )
            {
                ++rampAudioCount;
            }
        }
        if( const auto* rolloverEv = std::get_if<ecs::RolloverEvent>( &ev ) )
        {
            if( rolloverEv->rollover == rampEnt )
            {
                ++rampRolloverCount;
            }
        }
        if( std::holds_alternative<ecs::ScoreEvent>( ev ) )
        {
            ++rawScoreCount;
        }
    }
    PCK_CHECK_EQ( rampAudioCount, 1 );
    PCK_CHECK_EQ( rampRolloverCount, 1 );
    PCK_CHECK_EQ( rawScoreCount, 0 );

    // Detach and re-enter -> fires a second time.
    registry.get<phys::Ball>( ball ).activeRamp = ecs::kNullEntity;
    {
        ecs::InputSnapshot input{};
        ecs::StepContext ctx{ .dt = 0.02F,
                              .input = input,
                              .registry = registry,
                              .commands = commands,
                              .events = events,
                              .tickIndex = 30U };
        mech::stepTableInteractions( ctx, {} );
    }
    registry.get<phys::Ball>( ball ).activeRamp = rampEnt;
    {
        ecs::InputSnapshot input{};
        ecs::StepContext ctx{ .dt = 0.02F,
                              .input = input,
                              .registry = registry,
                              .commands = commands,
                              .events = events,
                              .tickIndex = 31U };
        mech::stepTableInteractions( ctx, {} );
    }
    rampAudioCount = 0;
    rampRolloverCount = 0;
    for( const auto& ev : events.events() )
    {
        if( const auto* audio = std::get_if<ecs::AudioCueEvent>( &ev ) )
        {
            if( audio->soundKey == "ramp" )
            {
                ++rampAudioCount;
            }
        }
        if( const auto* rolloverEv = std::get_if<ecs::RolloverEvent>( &ev ) )
        {
            if( rolloverEv->rollover == rampEnt )
            {
                ++rampRolloverCount;
            }
        }
    }
    PCK_CHECK_EQ( rampAudioCount, 2 );
    PCK_CHECK_EQ( rampRolloverCount, 2 );
}

PCK_TEST_CASE( "cradled ball rolls down flipper and off tip after releasing flipper" )
{
    const auto table = loadClassicStarter();

    const auto testFlipperSide = [&]( const bool testLeft )
    {
        ecs::Registry registry;
        ecs::CommandBuffer commands;
        ecs::EventQueue events;
        const mech::TableWorldHandle world = mech::buildWorldFromTable( table, registry );

        const auto& leftFlipper = registry.get<mech::Flipper>( world.flipperEntities[0] );
        const auto& rightFlipper = registry.get<mech::Flipper>( world.flipperEntities[1] );
        const auto& targetFlipper = testLeft ? leftFlipper : rightFlipper;

        // Spawn ball on the inlane guide just above the flipper so it rolls into the held flipper cradle.
        const Vec2 spawnPos = testLeft ? Vec2{ .x = 62.0F, .y = 650.0F } : Vec2{ .x = 298.0F, .y = 650.0F };
        const ecs::Entity ball =
            mech::spawnBall( registry, spawnPos, table.playfield.ballRadius, table.playfield.ballMass, Vec2{} );

        constexpr float kDt = 1.0F / 240.0F;
        // Phase 1: Hold flipper UP for 1.5s (360 ticks) so ball settles/cradles in the flipper pocket.
        for( int i = 0; i < 360; ++i )
        {
            ecs::InputSnapshot input{};
            input.leftFlipperHeld = testLeft;
            input.rightFlipperHeld = !testLeft;
            ecs::StepContext ctx{ .dt = kDt,
                                  .input = input,
                                  .registry = registry,
                                  .commands = commands,
                                  .events = events,
                                  .tickIndex = static_cast<std::uint64_t>( i ) };
            mech::stepFlippers( ctx, true );
            phys::stepPhysics( ctx, world.physicsConfig );
            commands.flush( registry );
        }

        const Vec2 cradledPos = registry.get<phys::Transform2D>( ball ).position;
        PCK_CHECK( cradledPos.y > 650.0F && cradledPos.y < 720.0F );
        PCK_CHECK( math::length( registry.get<phys::Velocity2D>( ball ).linear ) < 25.0F );

        // Verify cradling remains stable while flipper stays held for another 0.5s.
        for( int i = 360; i < 480; ++i )
        {
            ecs::InputSnapshot input{};
            input.leftFlipperHeld = testLeft;
            input.rightFlipperHeld = !testLeft;
            ecs::StepContext ctx{ .dt = kDt,
                                  .input = input,
                                  .registry = registry,
                                  .commands = commands,
                                  .events = events,
                                  .tickIndex = static_cast<std::uint64_t>( i ) };
            mech::stepFlippers( ctx, true );
            phys::stepPhysics( ctx, world.physicsConfig );
            commands.flush( registry );
        }
        const Vec2 stillCradledPos = registry.get<phys::Transform2D>( ball ).position;
        PCK_CHECK( math::distance( stillCradledPos, cradledPos ) < 5.0F );

        // Phase 2: Release flipper and step 1.5s (360 ticks); ball must roll down and off the flipper tip.
        for( int i = 480; i < 840; ++i )
        {
            ecs::InputSnapshot input{};
            ecs::StepContext ctx{ .dt = kDt,
                                  .input = input,
                                  .registry = registry,
                                  .commands = commands,
                                  .events = events,
                                  .tickIndex = static_cast<std::uint64_t>( i ) };
            mech::stepFlippers( ctx, true );
            phys::stepPhysics( ctx, world.physicsConfig );
            commands.flush( registry );
        }

        const Vec2 afterReleasePos = registry.get<phys::Transform2D>( ball ).position;
        if( testLeft )
        {
            PCK_CHECK( afterReleasePos.x > targetFlipper.pivot.x + targetFlipper.length * 0.8F );
        }
        else
        {
            PCK_CHECK( afterReleasePos.x < targetFlipper.pivot.x - targetFlipper.length * 0.8F );
        }
        PCK_CHECK( afterReleasePos.y > targetFlipper.pivot.y + 30.0F );
    };

    testFlipperSide( true );
    testFlipperSide( false );

    // Also verify releasing briefly from cradle onto blade then flicking shoots cleanly up the playfield.
    {
        ecs::Registry registry;
        ecs::CommandBuffer commands;
        ecs::EventQueue events;
        const mech::TableWorldHandle world = mech::buildWorldFromTable( table, registry );
        const ecs::Entity ball = mech::spawnBall( registry, Vec2{ .x = 62.0F, .y = 650.0F }, table.playfield.ballRadius,
                                                  table.playfield.ballMass, Vec2{} );

        constexpr float kDt = 1.0F / 240.0F;
        for( int i = 0; i < 360; ++i )
        {
            ecs::InputSnapshot input{};
            input.leftFlipperHeld = true;
            ecs::StepContext ctx{ .dt = kDt,
                                  .input = input,
                                  .registry = registry,
                                  .commands = commands,
                                  .events = events,
                                  .tickIndex = static_cast<std::uint64_t>( i ) };
            mech::stepFlippers( ctx, true );
            phys::stepPhysics( ctx, world.physicsConfig );
            commands.flush( registry );
        }
        // Release for 0.25s (60 ticks) so ball rolls out onto the flipper blade, then flick UP.
        for( int i = 360; i < 420; ++i )
        {
            ecs::InputSnapshot input{};
            ecs::StepContext ctx{ .dt = kDt,
                                  .input = input,
                                  .registry = registry,
                                  .commands = commands,
                                  .events = events,
                                  .tickIndex = static_cast<std::uint64_t>( i ) };
            mech::stepFlippers( ctx, true );
            phys::stepPhysics( ctx, world.physicsConfig );
            commands.flush( registry );
        }
        float minVelY = 0.0F;
        for( int i = 420; i < 464; ++i )
        {
            ecs::InputSnapshot input{};
            input.leftFlipperHeld = true;
            ecs::StepContext ctx{ .dt = kDt,
                                  .input = input,
                                  .registry = registry,
                                  .commands = commands,
                                  .events = events,
                                  .tickIndex = static_cast<std::uint64_t>( i ) };
            mech::stepFlippers( ctx, true );
            phys::stepPhysics( ctx, world.physicsConfig );
            commands.flush( registry );
            minVelY = std::min( minVelY, registry.get<phys::Velocity2D>( ball ).linear.y );
        }
        PCK_CHECK( minVelY < -300.0F );
        PCK_CHECK( registry.get<phys::Transform2D>( ball ).position.y < 640.0F );
    }
}

int main()
{
    return pck::test::runAll();
}
