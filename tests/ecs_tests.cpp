#include "test_framework.hpp"

#include <pck/core/ecs/command_buffer.hpp>
#include <pck/core/ecs/entity.hpp>
#include <pck/core/ecs/events.hpp>
#include <pck/core/ecs/registry.hpp>
#include <pck/core/ecs/scheduler.hpp>

#include <bit>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <variant>
#include <vector>

namespace ecs = pck::core::ecs;
using pck::core::math::Vec2;

namespace
{

struct Position
{
    Vec2 value{};
};

struct Velocity
{
    Vec2 value{};
};

struct Tag
{
    int id{ 0 };
};

} // namespace

static_assert( ecs::kNullEntity.isNull() );
static_assert( ecs::Entity{ .index = 1, .generation = 0 } < ecs::Entity{ .index = 1, .generation = 1 } );

PCK_TEST_CASE( "entities recycle slots with new generations" )
{
    ecs::Registry registry;
    const ecs::Entity a = registry.createEntity();
    const ecs::Entity b = registry.createEntity();
    PCK_CHECK( a != b );
    PCK_CHECK( registry.isAlive( a ) );
    PCK_CHECK_EQ( registry.aliveCount(), std::size_t{ 2 } );
    PCK_CHECK( registry.destroyEntity( a ) );
    PCK_CHECK( !registry.isAlive( a ) );
    PCK_CHECK( !registry.destroyEntity( a ) );
    const ecs::Entity c = registry.createEntity();
    PCK_CHECK_EQ( c.index, a.index );
    PCK_CHECK_EQ( c.generation, a.generation + 1U );
    PCK_CHECK( !registry.isAlive( a ) );
    PCK_CHECK( !registry.isAlive( ecs::kNullEntity ) );
    const std::unordered_set set{ a, b, c };
    PCK_CHECK_EQ( set.size(), std::size_t{ 3 } );
}

PCK_TEST_CASE( "stale handles never reach recycled components" )
{
    ecs::Registry registry;
    const ecs::Entity a = registry.createEntity();
    registry.emplace<Tag>( a, 7 );
    registry.destroyEntity( a );
    const ecs::Entity reused = registry.createEntity();
    registry.emplace<Tag>( reused, 9 );
    PCK_CHECK( registry.tryGet<Tag>( a ) == nullptr );
    PCK_CHECK( !registry.has<Tag>( a ) );
    PCK_CHECK_EQ( registry.get<Tag>( reused ).id, 9 );
    bool threw = false;
    try
    {
        registry.emplace<Tag>( a, 1 );
    }
    catch( const std::invalid_argument& )
    {
        threw = true;
    }
    PCK_CHECK( threw );
}

PCK_TEST_CASE( "component pool swap-and-pop keeps mappings intact" )
{
    ecs::Registry registry;
    std::vector<ecs::Entity> entities;
    for( int i = 0; i < 5; ++i )
    {
        entities.push_back( registry.createEntity() );
        registry.emplace<Tag>( entities.back(), i );
    }
    PCK_CHECK( registry.remove<Tag>( entities[1] ) );
    PCK_CHECK( !registry.remove<Tag>( entities[1] ) );
    PCK_CHECK( !registry.has<Tag>( entities[1] ) );
    for( int i : { 0, 2, 3, 4 } )
    {
        PCK_REQUIRE( registry.has<Tag>( entities[static_cast<std::size_t>( i )] ) );
        PCK_CHECK_EQ( registry.get<Tag>( entities[static_cast<std::size_t>( i )] ).id, i );
    }
    registry.get<Tag>( entities[4] ).id = 40;
    const ecs::Registry& constRegistry = registry;
    PCK_CHECK_EQ( constRegistry.get<Tag>( entities[4] ).id, 40 );
    PCK_CHECK( constRegistry.tryGet<Velocity>( entities[0] ) == nullptr );
    bool threw = false;
    try
    {
        static_cast<void>( constRegistry.get<Tag>( entities[1] ) );
    }
    catch( const std::out_of_range& )
    {
        threw = true;
    }
    PCK_CHECK( threw );
}

PCK_TEST_CASE( "multi-component views iterate matching entities" )
{
    ecs::Registry registry;
    const ecs::Entity moving = registry.createEntity();
    const ecs::Entity still = registry.createEntity();
    const ecs::Entity moving2 = registry.createEntity();
    registry.emplace<Position>( moving, Vec2{ .x = 0.0F, .y = 0.0F } );
    registry.emplace<Velocity>( moving, Vec2{ .x = 1.0F, .y = 2.0F } );
    registry.emplace<Position>( still, Vec2{ .x = 5.0F, .y = 5.0F } );
    registry.emplace<Position>( moving2, Vec2{ .x = 1.0F, .y = 1.0F } );
    registry.emplace<Velocity>( moving2, Vec2{ .x = -1.0F, .y = 0.0F } );

    registry.each<Position, Velocity>( []( ecs::Entity, Position& p, const Velocity& v ) { p.value += v.value; } );
    PCK_CHECK( registry.get<Position>( moving ).value == ( Vec2{ .x = 1.0F, .y = 2.0F } ) );
    PCK_CHECK( registry.get<Position>( still ).value == ( Vec2{ .x = 5.0F, .y = 5.0F } ) );
    PCK_CHECK( registry.get<Position>( moving2 ).value == ( Vec2{ .x = 0.0F, .y = 1.0F } ) );

    const ecs::Registry& constRegistry = registry;
    int visited = 0;
    constRegistry.view<Position, Velocity>().each( [&visited]( ecs::Entity, const Position&, const Velocity& )
                                                   { ++visited; } );
    PCK_CHECK_EQ( visited, 2 );
    const auto matched = constRegistry.view<Position, Velocity>().entities();
    PCK_REQUIRE( matched.size() == 2U );
    PCK_CHECK( matched[0] == moving );
    PCK_CHECK( matched[1] == moving2 );
    PCK_CHECK( constRegistry.view<Tag>().entities().empty() );
}

PCK_TEST_CASE( "command buffer defers structural changes until flush" )
{
    ecs::Registry registry;
    std::vector<ecs::Entity> initial;
    for( int i = 0; i < 4; ++i )
    {
        initial.push_back( registry.createEntity() );
        registry.emplace<Tag>( initial.back(), i );
    }
    ecs::CommandBuffer commands;
    registry.each<Tag>(
        [&commands]( ecs::Entity e, const Tag& tag )
        {
            if( tag.id % 2 == 0 )
            {
                commands.destroyEntity( e );
            }
            else
            {
                const ecs::PendingEntity child = commands.createEntity();
                commands.emplaceComponent( child, Tag{ .id = tag.id * 10 } );
                commands.emplaceComponent( child, Position{ Vec2{ .x = 1.0F, .y = 1.0F } } );
                commands.removeComponent<Tag>( e );
            }
        } );
    PCK_CHECK_EQ( registry.aliveCount(), std::size_t{ 4 } );
    PCK_CHECK_EQ( commands.size(), std::size_t{ 10 } );
    const auto created = commands.flush( registry );
    PCK_CHECK( commands.empty() );
    PCK_REQUIRE( created.size() == 2U );
    PCK_CHECK_EQ( registry.aliveCount(), std::size_t{ 4 } );
    PCK_CHECK( !registry.isAlive( initial[0] ) );
    PCK_CHECK( !registry.has<Tag>( initial[1] ) );
    PCK_CHECK_EQ( registry.get<Tag>( created[0] ).id, 10 );
    PCK_CHECK_EQ( registry.get<Tag>( created[1] ).id, 30 );
    PCK_CHECK( registry.has<Position>( created[1] ) );

    // Commands against an entity destroyed earlier in the same flush are skipped.
    commands.destroyEntity( created[0] );
    commands.emplaceComponent( created[0], Tag{ 99 } );
    static_cast<void>( commands.flush( registry ) );
    PCK_CHECK( !registry.isAlive( created[0] ) );
}

PCK_TEST_CASE( "schedule runs phases in order and flushes between phases" )
{
    ecs::Registry registry;
    ecs::CommandBuffer commands;
    ecs::EventQueue events;
    ecs::Schedule schedule;
    std::vector<std::string> trace;
    // Registered out of order on purpose.
    schedule.addSystem( ecs::Phase::Snapshot, "snapshot",
                        [&trace]( ecs::StepContext& ) { trace.emplace_back( "snapshot" ); } );
    schedule.addSystem( ecs::Phase::Physics, "physics",
                        [&trace]( ecs::StepContext& ) { trace.emplace_back( "physics" ); } );
    schedule.addSystem( ecs::Phase::Input, "input",
                        [&trace]( const ecs::StepContext& ctx )
                        {
                            trace.emplace_back( "input" );
                            const auto e = ctx.commands.createEntity();
                            ctx.commands.emplaceComponent( e, Tag{ 1 } );
                        } );
    schedule.addSystem( ecs::Phase::Simulation, "simulation",
                        [&trace]( const ecs::StepContext& ctx )
                        {
                            trace.emplace_back( "simulation" );
                            int seen = 0;
                            ctx.registry.each<Tag>( [&seen]( ecs::Entity, const Tag& ) { ++seen; } );
                            trace.emplace_back( "seen=" + std::to_string( seen ) );
                        } );
    schedule.addSystem( ecs::Phase::Animation, "animation",
                        [&trace]( ecs::StepContext& ) { trace.emplace_back( "animation" ); } );
    schedule.addSystem( ecs::Phase::Rules, "rules",
                        [&trace]( const ecs::StepContext& ctx )
                        {
                            trace.emplace_back( "rules" );
                            ctx.events.push( ecs::ScoreEvent{ .source = ecs::kNullEntity, .points = 100 } );
                        } );
    constexpr ecs::InputSnapshot input{};
    schedule.step( registry, commands, events, input, 1.0F / 120.0F );
    const std::vector<std::string> expected{ "input", "simulation", "seen=1",  "physics",
                                             "rules", "animation",  "snapshot" };
    PCK_CHECK( trace == expected );
    PCK_CHECK_EQ( schedule.tickIndex(), std::uint64_t{ 1 } );
    PCK_REQUIRE( events.size() == 1U );
    PCK_CHECK( std::holds_alternative<ecs::ScoreEvent>( events.events()[0] ) );
    PCK_CHECK_EQ( schedule.systemNames( ecs::Phase::Rules ).size(), std::size_t{ 1 } );
}

namespace
{

struct Ball
{
    Vec2 position{};
    Vec2 velocity{};
};

struct Trace
{
    std::vector<Ball> balls;
    std::size_t events{ 0 };
    std::uint64_t ticks{ 0 };
};

Trace runSimulation( const std::vector<ecs::InputSnapshot>& inputs )
{
    ecs::Registry registry;
    ecs::CommandBuffer commands;
    ecs::EventQueue events;
    ecs::Schedule schedule;
    std::size_t totalEvents = 0;

    schedule.addSystem( ecs::Phase::Input, "spawn",
                        []( const ecs::StepContext& ctx )
                        {
                            if( ctx.input.plungerReleased )
                            {
                                const auto ball = ctx.commands.createEntity();
                                ctx.commands.emplaceComponent(
                                    ball, Ball{ .position = Vec2{ .x = 380.0F, .y = 700.0F },
                                                .velocity = Vec2{ .x = 0.0F, .y = -900.0F * ctx.input.plungerPull } } );
                            }
                        } );
    schedule.addSystem( ecs::Phase::Physics, "integrate",
                        []( ecs::StepContext& ctx )
                        {
                            const float nudge = ctx.input.nudgeLeft ? -5.0F : 0.0F;
                            ctx.registry.each<Ball>(
                                [&ctx, nudge]( ecs::Entity e, Ball& b )
                                {
                                    b.velocity += Vec2{ .x = nudge, .y = 400.0F } * ctx.dt;
                                    b.position += b.velocity * ctx.dt;
                                    if( b.position.y > 800.0F )
                                    {
                                        ctx.events.push( ecs::BallDrainedEvent{ e } );
                                        ctx.commands.destroyEntity( e );
                                    }
                                } );
                        } );
    schedule.addSystem( ecs::Phase::Snapshot, "drain-events",
                        [&totalEvents]( const ecs::StepContext& ctx )
                        {
                            totalEvents += ctx.events.size();
                            ctx.events.clear();
                        } );

    for( const auto& input : inputs )
    {
        schedule.step( registry, commands, events, input, 1.0F / 240.0F );
    }
    Trace trace;
    registry.each<Ball>( [&trace]( ecs::Entity, const Ball& b ) { trace.balls.push_back( b ); } );
    trace.events = totalEvents;
    trace.ticks = schedule.tickIndex();
    return trace;
}

bool bitIdentical( const Trace& a, const Trace& b )
{
    if( a.balls.size() != b.balls.size() || a.events != b.events || a.ticks != b.ticks )
    {
        return false;
    }
    for( std::size_t i = 0; i < a.balls.size(); ++i )
    {
        if( std::bit_cast<std::uint64_t>( a.balls[i].position ) !=
                std::bit_cast<std::uint64_t>( b.balls[i].position ) ||
            std::bit_cast<std::uint64_t>( a.balls[i].velocity ) != std::bit_cast<std::uint64_t>( b.balls[i].velocity ) )
        {
            return false;
        }
    }
    return true;
}

} // namespace

PCK_TEST_CASE( "identical inputs replay bit-for-bit" )
{
    std::vector<ecs::InputSnapshot> inputs( 2000 );
    for( std::size_t i = 0; i < inputs.size(); ++i )
    {
        inputs[i].plungerReleased = i % 150 == 0;
        inputs[i].plungerPull = static_cast<float>( i % 7 ) / 6.0F;
        inputs[i].nudgeLeft = i % 97 < 3;
    }
    const Trace first = runSimulation( inputs );
    const Trace second = runSimulation( inputs );
    PCK_CHECK( !first.balls.empty() );
    PCK_CHECK( first.events > 0U );
    PCK_CHECK_EQ( first.ticks, std::uint64_t{ 2000 } );
    PCK_CHECK( bitIdentical( first, second ) );
}

PCK_TEST_CASE( "fixed step planning caps catch-up" )
{
    constexpr auto plan = ecs::planFixedSteps( 0.0F, 0.035F, 0.01F, 8U );
    static_assert( plan.steps == 3U );
    PCK_CHECK_NEAR( plan.remainder, 0.005F, 1e-6F );
    constexpr auto capped = ecs::planFixedSteps( 0.0F, 1.0F, 0.01F, 4U );
    PCK_CHECK_EQ( capped.steps, 4U );
    PCK_CHECK_EQ( capped.remainder, 0.0F );
    PCK_CHECK_EQ( ecs::planFixedSteps( 0.0F, 1.0F, 0.0F, 4U ).steps, 0U );
}

PCK_TEST_CASE( "registry clear invalidates all handles" )
{
    ecs::Registry registry;
    const auto a = registry.createEntity();
    const auto b = registry.createEntity();
    registry.emplace<Tag>( a, 1 );
    registry.clear();
    PCK_CHECK( !registry.isAlive( a ) );
    PCK_CHECK( !registry.isAlive( b ) );
    PCK_CHECK_EQ( registry.aliveCount(), std::size_t{ 0 } );
    const auto c = registry.createEntity();
    PCK_CHECK_EQ( c.index, 0U );
    PCK_CHECK( !registry.has<Tag>( c ) );
}

int main()
{
    return pck::test::runAll();
}
