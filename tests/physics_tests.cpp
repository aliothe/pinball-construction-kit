#include "test_framework.hpp"

#include <pck/core/ecs/command_buffer.hpp>
#include <pck/core/ecs/events.hpp>
#include <pck/core/ecs/registry.hpp>
#include <pck/core/ecs/scheduler.hpp>
#include <pck/core/physics/ccd.hpp>
#include <pck/core/physics/components.hpp>
#include <pck/core/physics/physics_system.hpp>

#include <cmath>
#include <vector>

namespace ecs = pck::core::ecs;
namespace math = pck::core::math;
namespace phys = pck::core::physics;

namespace
{

ecs::Entity spawnBall( ecs::Registry& reg, math::Vec2 pos, math::Vec2 vel, float radius = 10.0F, float mass = 1.0F )
{
    const ecs::Entity e = reg.createEntity();
    reg.emplace<phys::Transform2D>( e, pos, 0.0F );
    reg.emplace<phys::Velocity2D>( e, vel, 0.0F );
    reg.emplace<phys::Ball>( e, radius, mass, true, false );
    return e;
}

} // namespace

PCK_TEST_CASE( "Sloped gravity accelerates ball and resting ball stays stable without jitter or sinking" )
{
    ecs::Registry reg;
    ecs::CommandBuffer cmds;
    ecs::EventQueue events;

    const ecs::Entity floor = reg.createEntity();
    reg.emplace<phys::SegmentCollider>( floor, math::Vec2{ .x = 0.0F, .y = 500.0F },
                                        math::Vec2{ .x = 400.0F, .y = 500.0F }, true );
    reg.emplace<phys::PhysicsMaterial>( floor, 0.5F, 0.05F, 0.0F );

    const ecs::Entity ball = spawnBall( reg, { .x = 200.0F, .y = 480.0F }, { .x = 0.0F, .y = 0.0F }, 10.0F );

    phys::TablePhysicsConfig cfg{};
    cfg.gravity = { .x = 0.0F, .y = 980.0F };
    cfg.rollingDrag = 0.0F;
    cfg.substeps = 4U;

    constexpr ecs::InputSnapshot input{};
    constexpr float dt = 1.0F / 60.0F;

    // Step until settled on the floor.
    for( std::uint64_t tick = 0U; tick < 180U; ++tick )
    {
        events.clear();
        ecs::StepContext ctx{
            .dt = dt, .input = input, .registry = reg, .commands = cmds, .events = events, .tickIndex = tick };
        phys::stepPhysics( ctx, cfg );
    }

    const float settledY = reg.get<phys::Transform2D>( ball ).position.y;
    PCK_CHECK_NEAR( settledY, 490.0F, 0.05F );
    PCK_CHECK_NEAR( reg.get<phys::Velocity2D>( ball ).linear.y, 0.0F, 0.5F );

    // Verify zero jitter / sinking over 60 more ticks.
    for( std::uint64_t tick = 180U; tick < 240U; ++tick )
    {
        events.clear();
        ecs::StepContext ctx{
            .dt = dt, .input = input, .registry = reg, .commands = cmds, .events = events, .tickIndex = tick };
        phys::stepPhysics( ctx, cfg );
        PCK_CHECK_NEAR( reg.get<phys::Transform2D>( ball ).position.y, 490.0F, 0.05F );
    }

    // Sloped wall at y=650..690: ball starting in contact rolls smoothly down both left->right and right->left.
    for( const bool rightToLeft : { false, true } )
    {
        ecs::Registry sReg;
        ecs::CommandBuffer sCmds;
        ecs::EventQueue sEvents;
        const ecs::Entity rampWall = sReg.createEntity();
        if( rightToLeft )
        {
            sReg.emplace<phys::SegmentCollider>( rampWall, math::Vec2{ .x = 318.0F, .y = 650.0F },
                                                 math::Vec2{ .x = 238.0F, .y = 690.0F }, true );
        }
        else
        {
            sReg.emplace<phys::SegmentCollider>( rampWall, math::Vec2{ .x = 42.0F, .y = 650.0F },
                                                 math::Vec2{ .x = 122.0F, .y = 690.0F }, true );
        }
        sReg.emplace<phys::PhysicsMaterial>( rampWall, 0.4F, 0.05F, 0.0F );

        const math::Vec2 startPos =
            rightToLeft ? math::Vec2{ .x = 298.0F, .y = 650.0F } : math::Vec2{ .x = 62.0F, .y = 650.0F };
        const ecs::Entity sBall = spawnBall( sReg, startPos, { .x = 0.0F, .y = 0.0F }, 10.0F );
        for( std::uint64_t tick = 0U; tick < 120U; ++tick )
        {
            ecs::StepContext ctx{ .dt = 1.0F / 240.0F,
                                  .input = input,
                                  .registry = sReg,
                                  .commands = sCmds,
                                  .events = sEvents,
                                  .tickIndex = tick };
            phys::stepPhysics( ctx, cfg );
        }
        const auto endPos = sReg.get<phys::Transform2D>( sBall ).position;
        if( rightToLeft )
        {
            PCK_CHECK( endPos.x < startPos.x - 40.0F );
        }
        else
        {
            PCK_CHECK( endPos.x > startPos.x + 40.0F );
        }
        PCK_CHECK( endPos.y > startPos.y + 20.0F );
    }
}

PCK_TEST_CASE( "High-speed ball does not tunnel through segment wall, arc curve, or tapered capsule" )
{
    // Segment wall anti-tunneling
    {
        ecs::Registry reg;
        ecs::CommandBuffer cmds;
        ecs::EventQueue events;

        const ecs::Entity wall = reg.createEntity();
        reg.emplace<phys::SegmentCollider>( wall, math::Vec2{ .x = 0.0F, .y = 200.0F },
                                            math::Vec2{ .x = 400.0F, .y = 200.0F }, true );
        reg.emplace<phys::PhysicsMaterial>( wall, 0.8F, 0.0F, 0.0F );

        phys::TablePhysicsConfig cfg{};
        cfg.gravity = { .x = 0.0F, .y = 0.0F };
        cfg.rollingDrag = 0.0F;
        cfg.maxBallSpeed = 2400.0F;
        cfg.substeps = 1U; // Even with 1 substep, CCD must prevent tunneling!

        const ecs::Entity ball = spawnBall( reg, { .x = 200.0F, .y = 185.0F }, { .x = 0.0F, .y = 2400.0F }, 10.0F );
        constexpr ecs::InputSnapshot input{};
        ecs::StepContext ctx{
            .dt = 1.0F / 60.0F, .input = input, .registry = reg, .commands = cmds, .events = events, .tickIndex = 0U };
        phys::stepPhysics( ctx, cfg );

        const auto& tf = reg.get<phys::Transform2D>( ball );
        const auto& vel = reg.get<phys::Velocity2D>( ball );
        PCK_CHECK( tf.position.y < 190.1F );
        PCK_CHECK( vel.linear.y < 0.0F );
    }

    // Arc curve anti-tunneling (concave inner arch)
    {
        ecs::Registry reg;
        ecs::CommandBuffer cmds;
        ecs::EventQueue events;

        const ecs::Entity arch = reg.createEntity();
        reg.emplace<phys::ArcCollider>( arch, math::Vec2{ .x = 200.0F, .y = 200.0F }, 200.0F, math::kPi,
                                        2.0F * math::kPi, true );
        reg.emplace<phys::PhysicsMaterial>( arch, 0.7F, 0.0F, 0.0F );

        phys::TablePhysicsConfig cfg{};
        cfg.gravity = { .x = 0.0F, .y = 0.0F };
        cfg.rollingDrag = 0.0F;
        cfg.maxBallSpeed = 2400.0F;
        cfg.substeps = 1U;

        const ecs::Entity ball = spawnBall( reg, { .x = 200.0F, .y = 25.0F }, { .x = 0.0F, .y = -2400.0F }, 10.0F );
        constexpr ecs::InputSnapshot input{};
        ecs::StepContext ctx{
            .dt = 1.0F / 60.0F, .input = input, .registry = reg, .commands = cmds, .events = events, .tickIndex = 0U };
        phys::stepPhysics( ctx, cfg );

        const auto& tf = reg.get<phys::Transform2D>( ball );
        const float distFromCenter = math::distance( tf.position, math::Vec2{ .x = 200.0F, .y = 200.0F } );
        PCK_CHECK( distFromCenter <= 190.1F );
        PCK_CHECK( reg.get<phys::Velocity2D>( ball ).linear.y > 0.0F );
    }

    // Tapered capsule anti-tunneling
    {
        ecs::Registry reg;
        ecs::CommandBuffer cmds;
        ecs::EventQueue events;

        const ecs::Entity flipper = reg.createEntity();
        reg.emplace<phys::CapsuleCollider>( flipper, math::Vec2{ .x = 100.0F, .y = 300.0F },
                                            math::Vec2{ .x = 200.0F, .y = 300.0F }, 10.0F, 4.0F, true );
        reg.emplace<phys::PhysicsMaterial>( flipper, 0.9F, 0.0F, 0.0F );

        phys::TablePhysicsConfig cfg{};
        cfg.gravity = { .x = 0.0F, .y = 0.0F };
        cfg.rollingDrag = 0.0F;
        cfg.maxBallSpeed = 2400.0F;
        cfg.substeps = 1U;

        const ecs::Entity ball = spawnBall( reg, { .x = 150.0F, .y = 275.0F }, { .x = 0.0F, .y = 2400.0F }, 10.0F );
        constexpr ecs::InputSnapshot input{};
        ecs::StepContext ctx{
            .dt = 1.0F / 60.0F, .input = input, .registry = reg, .commands = cmds, .events = events, .tickIndex = 0U };
        phys::stepPhysics( ctx, cfg );

        PCK_CHECK( reg.get<phys::Transform2D>( ball ).position.y < 295.0F );
        PCK_CHECK( reg.get<phys::Velocity2D>( ball ).linear.y < 0.0F );
    }
}

PCK_TEST_CASE( "Restitution bounce accuracy and maxBallSpeed cap invariants" )
{
    ecs::Registry reg;
    ecs::CommandBuffer cmds;
    ecs::EventQueue events;

    const ecs::Entity wall = reg.createEntity();
    reg.emplace<phys::SegmentCollider>( wall, math::Vec2{ .x = 0.0F, .y = 300.0F },
                                        math::Vec2{ .x = 400.0F, .y = 300.0F }, true );
    reg.emplace<phys::PhysicsMaterial>( wall, 0.6F, 0.0F, 5000.0F ); // Large kick to test speed cap.

    const ecs::Entity quietWall = reg.createEntity();
    reg.emplace<phys::SegmentCollider>( quietWall, math::Vec2{ .x = 0.0F, .y = 100.0F },
                                        math::Vec2{ .x = 400.0F, .y = 100.0F }, true );
    reg.emplace<phys::PhysicsMaterial>( quietWall, 0.6F, 0.0F, 0.0F );

    phys::TablePhysicsConfig cfg{};
    cfg.gravity = { .x = 0.0F, .y = 0.0F };
    cfg.rollingDrag = 0.0F;
    cfg.maxBallSpeed = 1200.0F;
    cfg.substeps = 4U;

    const ecs::Entity ballA = spawnBall( reg, { .x = 150.0F, .y = 120.0F }, { .x = 0.0F, .y = -400.0F }, 10.0F );
    const ecs::Entity ballB = spawnBall( reg, { .x = 250.0F, .y = 285.0F }, { .x = 0.0F, .y = 500.0F }, 10.0F );

    std::vector<phys::ContactRecord> contacts;
    constexpr ecs::InputSnapshot input{};
    for( std::uint64_t tick = 0U; tick < 5U; ++tick )
    {
        ecs::StepContext ctx{ .dt = 1.0F / 60.0F,
                              .input = input,
                              .registry = reg,
                              .commands = cmds,
                              .events = events,
                              .tickIndex = tick };
        phys::stepPhysics( ctx, cfg, contacts );
    }

    // ballA bounced off quietWall with restitution 0.6 -> +240
    PCK_CHECK_NEAR( reg.get<phys::Velocity2D>( ballA ).linear.y, 240.0F, 1.0e-3F );

    // ballB hit wall with huge kickImpulse, clamped strictly to maxBallSpeed
    PCK_CHECK_NEAR( math::length( reg.get<phys::Velocity2D>( ballB ).linear ), cfg.maxBallSpeed, 1.0e-3F );
    PCK_CHECK( !contacts.empty() );
    PCK_CHECK( !events.empty() );
}

PCK_TEST_CASE( "Ball-to-ball head-on and oblique elastic collisions conserve momentum and energy" )
{
    // Head-on equal mass
    {
        ecs::Registry reg;
        ecs::CommandBuffer cmds;
        ecs::EventQueue events;

        const ecs::Entity a = spawnBall( reg, { .x = 100.0F, .y = 200.0F }, { .x = 600.0F, .y = 0.0F }, 10.0F, 1.0F );
        const ecs::Entity b = spawnBall( reg, { .x = 140.0F, .y = 200.0F }, { .x = -200.0F, .y = 0.0F }, 10.0F, 1.0F );

        phys::TablePhysicsConfig cfg{};
        cfg.gravity = { .x = 0.0F, .y = 0.0F };
        cfg.rollingDrag = 0.0F;
        cfg.substeps = 4U;

        const math::Vec2 pBefore = reg.get<phys::Velocity2D>( a ).linear + reg.get<phys::Velocity2D>( b ).linear;
        const float keBefore = 0.5F * ( math::lengthSquared( reg.get<phys::Velocity2D>( a ).linear ) +
                                        math::lengthSquared( reg.get<phys::Velocity2D>( b ).linear ) );

        constexpr ecs::InputSnapshot input{};
        for( std::uint64_t tick = 0U; tick < 5U; ++tick )
        {
            ecs::StepContext ctx{ .dt = 1.0F / 60.0F,
                                  .input = input,
                                  .registry = reg,
                                  .commands = cmds,
                                  .events = events,
                                  .tickIndex = tick };
            phys::stepPhysics( ctx, cfg );
        }

        const auto vA = reg.get<phys::Velocity2D>( a ).linear;
        const auto vB = reg.get<phys::Velocity2D>( b ).linear;
        PCK_CHECK_NEAR( vA.x, -200.0F, 1.0e-2F );
        PCK_CHECK_NEAR( vB.x, 600.0F, 1.0e-2F );

        const math::Vec2 pAfter = vA + vB;
        const float keAfter = 0.5F * ( math::lengthSquared( vA ) + math::lengthSquared( vB ) );
        PCK_CHECK_NEAR( pAfter.x, pBefore.x, 1.0e-2F );
        PCK_CHECK_NEAR( pAfter.y, pBefore.y, 1.0e-2F );
        PCK_CHECK_NEAR( keAfter, keBefore, 1.0F );
    }

    // Oblique unequal mass collision
    {
        ecs::Registry reg;
        ecs::CommandBuffer cmds;
        ecs::EventQueue events;

        const ecs::Entity a = spawnBall( reg, { .x = 100.0F, .y = 190.0F }, { .x = 500.0F, .y = 0.0F }, 10.0F, 2.0F );
        const ecs::Entity b = spawnBall( reg, { .x = 140.0F, .y = 200.0F }, { .x = 0.0F, .y = 0.0F }, 10.0F, 1.0F );

        phys::TablePhysicsConfig cfg{};
        cfg.gravity = { .x = 0.0F, .y = 0.0F };
        cfg.rollingDrag = 0.0F;
        cfg.substeps = 4U;

        const math::Vec2 pBefore =
            2.0F * reg.get<phys::Velocity2D>( a ).linear + 1.0F * reg.get<phys::Velocity2D>( b ).linear;
        const float keBefore = 0.5F * ( 2.0F * math::lengthSquared( reg.get<phys::Velocity2D>( a ).linear ) +
                                        1.0F * math::lengthSquared( reg.get<phys::Velocity2D>( b ).linear ) );

        constexpr ecs::InputSnapshot input{};
        for( std::uint64_t tick = 0U; tick < 8U; ++tick )
        {
            ecs::StepContext ctx{ .dt = 1.0F / 60.0F,
                                  .input = input,
                                  .registry = reg,
                                  .commands = cmds,
                                  .events = events,
                                  .tickIndex = tick };
            phys::stepPhysics( ctx, cfg );
        }

        const auto vA = reg.get<phys::Velocity2D>( a ).linear;
        const auto vB = reg.get<phys::Velocity2D>( b ).linear;
        PCK_CHECK( std::abs( vB.y ) > 10.0F ); // Oblique deflection occurred.

        const math::Vec2 pAfter = 2.0F * vA + 1.0F * vB;
        const float keAfter = 0.5F * ( 2.0F * math::lengthSquared( vA ) + 1.0F * math::lengthSquared( vB ) );
        PCK_CHECK_NEAR( pAfter.x, pBefore.x, 1.0e-1F );
        PCK_CHECK_NEAR( pAfter.y, pBefore.y, 1.0e-1F );
        PCK_CHECK_NEAR( keAfter, keBefore, 10.0F );
    }
}

PCK_TEST_CASE( "One-way gate permits allowed direction and reflects reverse re-entry" )
{
    ecs::Registry reg;
    ecs::CommandBuffer cmds;
    ecs::EventQueue events;

    const ecs::Entity gate = reg.createEntity();
    reg.emplace<phys::OneWayGate>( gate, math::Vec2{ .x = 360.0F, .y = 80.0F }, math::Vec2{ .x = 360.0F, .y = 180.0F },
                                   math::Vec2{ .x = -1.0F, .y = 0.0F }, true );
    reg.emplace<phys::PhysicsMaterial>( gate, 0.8F, 0.0F, 0.0F );

    phys::TablePhysicsConfig cfg{};
    cfg.gravity = { .x = 0.0F, .y = 0.0F };
    cfg.rollingDrag = 0.0F;
    cfg.substeps = 4U;

    const ecs::Entity ball = spawnBall( reg, { .x = 380.0F, .y = 130.0F }, { .x = -600.0F, .y = 0.0F }, 10.0F );
    constexpr ecs::InputSnapshot input{};

    // Pass from shooter lane (x=380) left through gate (x=360) into main playfield.
    for( std::uint64_t tick = 0U; tick < 6U; ++tick )
    {
        ecs::StepContext ctx{ .dt = 1.0F / 60.0F,
                              .input = input,
                              .registry = reg,
                              .commands = cmds,
                              .events = events,
                              .tickIndex = tick };
        phys::stepPhysics( ctx, cfg );
    }
    PCK_CHECK( reg.get<phys::Transform2D>( ball ).position.x < 340.0F );
    PCK_CHECK_NEAR( reg.get<phys::Velocity2D>( ball ).linear.x, -600.0F, 1.0e-3F );

    // Reverse velocity back toward gate from left side -> must be blocked and reflected!
    reg.get<phys::Velocity2D>( ball ).linear = { .x = 600.0F, .y = 0.0F };
    for( std::uint64_t tick = 6U; tick < 15U; ++tick )
    {
        ecs::StepContext ctx{ .dt = 1.0F / 60.0F,
                              .input = input,
                              .registry = reg,
                              .commands = cmds,
                              .events = events,
                              .tickIndex = tick };
        phys::stepPhysics( ctx, cfg );
    }
    PCK_CHECK( reg.get<phys::Transform2D>( ball ).position.x < 350.1F );
    PCK_CHECK( reg.get<phys::Velocity2D>( ball ).linear.x < 0.0F );
}

PCK_TEST_CASE( "Tapered capsule Voronoi corner overlap and concave inner-arc tangent/chord CCD" )
{
    // Tapered capsule corner overlap repro (classic_starter flipper geometry)
    {
        constexpr phys::CapsuleCollider flipper{ .start = { .x = 0.0F, .y = 0.0F },
                                                 .end = { .x = 52.0F, .y = 0.0F },
                                                 .startRadius = 9.0F,
                                                 .endRadius = 5.0F,
                                                 .enabled = true };
        if( const auto hit =
                phys::sweepCircleVsCapsule( { .x = 50.9F, .y = -15.05F }, { .x = -25.0F, .y = 4.0F }, 10.0F, flipper );
            hit.has_value() )
        {
            PCK_CHECK_NEAR( hit->toi, 0.0F, 1.0e-6F );
            PCK_CHECK( hit->penetration > 0.0F );
            PCK_CHECK( hit->normal.y < -0.9F );
        }
        else
        {
            PCK_REQUIRE( false );
        }
    }

    // Concave inner-arc tangent sweep at rInner (dist == rArc - r, dot(delta, normal) == 0)
    {
        constexpr phys::ArcCollider arch{ .center = { .x = 200.0F, .y = 200.0F },
                                          .radius = 200.0F,
                                          .startAngleRad = math::kPi,
                                          .endAngleRad = 2.0F * math::kPi,
                                          .enabled = true };
        // Start touching top inner boundary (200, 10) with r=10 (rInner = 190), moving purely tangentially (+X).
        if( const auto tangentHit =
                phys::sweepCircleVsArc( { .x = 200.0F, .y = 10.0F }, { .x = 40.0F, .y = 0.0F }, 10.0F, arch );
            tangentHit.has_value() )
        {
            PCK_CHECK_NEAR( tangentHit->toi, 0.0F, 1.0e-6F );
            PCK_CHECK( tangentHit->normal.y > 0.9F );
        }
        else
        {
            PCK_REQUIRE( false );
        }

        // Start touching top inner boundary (200, 10) moving steeply inward across a chord to hit lower-right arc.
        // Circle center (200, 200), rInner = 190. From (200, 10), m = (0, -190).
        // Moving (+190, +190) reaches (390, 200) on the inner circle at t = 1.0 (angle = 0 == 2*pi).
        if( const auto chordHit =
                phys::sweepCircleVsArc( { .x = 200.0F, .y = 10.0F }, { .x = 200.0F, .y = 200.0F }, 10.0F, arch );
            chordHit.has_value() )
        {
            PCK_CHECK( chordHit->toi > 0.5F && chordHit->toi <= 1.0F );
            PCK_CHECK( chordHit->normal.x < -0.5F );
        }
        else
        {
            PCK_REQUIRE( false );
        }
    }
}

PCK_TEST_CASE( "Nudge impulses edge-trigger, emit tilt warning and lockout, and decay over time" )
{
    ecs::Registry reg;
    ecs::CommandBuffer cmds;
    ecs::EventQueue events;

    const ecs::Entity ball = spawnBall( reg, { .x = 200.0F, .y = 400.0F }, { .x = 0.0F, .y = 0.0F }, 10.0F );

    phys::TablePhysicsConfig cfg{};
    cfg.nudgeImpulse = 200.0F;
    cfg.nudgeTiltStep = 1.0F;
    cfg.nudgeDecayPerSec = 0.5F;
    cfg.tiltWarningThreshold = 1.5F;
    cfg.tiltLockoutThreshold = 2.4F;

    phys::NudgeState state{};
    constexpr float dt = 1.0F / 60.0F;

    // 1st nudge (rising edge) -> impulse applied, below warning threshold.
    ecs::InputSnapshot in1{};
    in1.nudgeLeft = true;
    {
        ecs::StepContext ctx{
            .dt = dt, .input = in1, .registry = reg, .commands = cmds, .events = events, .tickIndex = 0U };
        phys::applyNudges( ctx, cfg, state );
    }
    PCK_CHECK_NEAR( reg.get<phys::Velocity2D>( ball ).linear.x, -200.0F, 1.0e-3F );
    PCK_CHECK_EQ( state.warningsIssued, 0U );
    PCK_CHECK( !state.tilted );
    PCK_CHECK( events.empty() );

    // Holding nudgeLeft on next tick must NOT re-trigger!
    {
        ecs::StepContext ctx{
            .dt = dt, .input = in1, .registry = reg, .commands = cmds, .events = events, .tickIndex = 1U };
        phys::applyNudges( ctx, cfg, state );
    }
    PCK_CHECK_NEAR( reg.get<phys::Velocity2D>( ball ).linear.x, -200.0F, 1.0e-3F );

    // 2nd nudge (nudgeRight) -> triggers TiltEvent{ false } warning.
    ecs::InputSnapshot in2{};
    in2.nudgeRight = true;
    {
        ecs::StepContext ctx{
            .dt = dt, .input = in2, .registry = reg, .commands = cmds, .events = events, .tickIndex = 2U };
        phys::applyNudges( ctx, cfg, state );
    }
    PCK_CHECK_NEAR( reg.get<phys::Velocity2D>( ball ).linear.x, 0.0F, 1.0e-3F );
    PCK_CHECK_EQ( state.warningsIssued, 1U );
    PCK_CHECK( !state.tilted );
    PCK_REQUIRE( events.size() == 1U );
    const auto* warnEvt = std::get_if<ecs::TiltEvent>( events.events().data() );
    PCK_REQUIRE( warnEvt != nullptr );
    PCK_CHECK( !warnEvt->lockout );

    // 3rd nudge (nudgeUp) -> triggers TiltEvent{ true } lockout.
    events.clear();
    ecs::InputSnapshot in3{};
    in3.nudgeUp = true;
    {
        ecs::StepContext ctx{
            .dt = dt, .input = in3, .registry = reg, .commands = cmds, .events = events, .tickIndex = 3U };
        phys::applyNudges( ctx, cfg, state );
    }
    PCK_CHECK( state.tilted );
    PCK_REQUIRE( events.size() == 1U );
    const auto* lockEvt = std::get_if<ecs::TiltEvent>( events.events().data() );
    PCK_REQUIRE( lockEvt != nullptr );
    PCK_CHECK( lockEvt->lockout );

    // Subsequent nudges while tilted must NOT move the ball, while tiltHeat decays over time.
    const float heatAfterLock = state.tiltHeat;
    const auto velAfterLock = reg.get<phys::Velocity2D>( ball ).linear;
    ecs::InputSnapshot in4{};
    in4.nudgeLeft = true;
    {
        ecs::StepContext ctx{
            .dt = 1.0F, .input = in4, .registry = reg, .commands = cmds, .events = events, .tickIndex = 4U };
        phys::applyNudges( ctx, cfg, state );
    }
    PCK_CHECK( reg.get<phys::Velocity2D>( ball ).linear == velAfterLock );
    PCK_CHECK( state.tiltHeat < heatAfterLock );
}

PCK_TEST_CASE( "Ramp traversal climbs over lower walls, exits cleanly, and settles under vertical gravity" )
{
    ecs::Registry reg;
    ecs::CommandBuffer cmds;
    ecs::EventQueue events;

    // Angled ramp from (200, 300, z=0) climbing to (200, 100, z=44).
    const ecs::Entity ramp = reg.createEntity();
    reg.emplace<phys::RampSurface>(
        ramp, std::string{ "test_ramp" },
        std::vector<math::Vec3>{ { .x = 200.0F, .y = 300.0F, .z = 0.0F }, { .x = 200.0F, .y = 100.0F, .z = 44.0F } },
        34.0F, 18.0F, 0.35F, 0.0F, false, true );

    // Lower wall crossing directly under the upper part of the ramp at y=130, z in [0, 28].
    const ecs::Entity lowerWall = reg.createEntity();
    reg.emplace<phys::SegmentCollider>( lowerWall, math::Vec2{ .x = 100.0F, .y = 130.0F },
                                        math::Vec2{ .x = 300.0F, .y = 130.0F }, true, 0.0F, 28.0F );
    reg.emplace<phys::PhysicsMaterial>( lowerWall, 0.8F, 0.0F, 0.0F );

    const ecs::Entity ball = spawnBall( reg, { .x = 200.0F, .y = 290.0F }, { .x = 0.0F, .y = -900.0F }, 10.0F );

    phys::TablePhysicsConfig cfg{};
    cfg.gravity = { .x = 0.0F, .y = 0.0F };
    cfg.rollingDrag = 0.0F;
    cfg.substeps = 4U;
    cfg.gravityZ = -1800.0F;
    cfg.floorRestitution = 0.0F;

    constexpr ecs::InputSnapshot input{};
    constexpr float dt = 1.0F / 60.0F;

    float peakZ = 0.0F;
    bool crossedOverWall = false;
    for( std::uint64_t tick = 0U; tick < 60U; ++tick )
    {
        ecs::StepContext ctx{
            .dt = dt, .input = input, .registry = reg, .commands = cmds, .events = events, .tickIndex = tick };
        phys::stepPhysics( ctx, cfg );
        const auto& tf = reg.get<phys::Transform2D>( ball );
        const auto& b = reg.get<phys::Ball>( ball );
        peakZ = std::max( peakZ, b.z );
        if( tf.position.y < 100.0F )
        {
            crossedOverWall = true;
        }
    }

    PCK_CHECK( events.empty() ); // Zero collisions with lowerWall while elevated on ramp!
    PCK_CHECK( crossedOverWall );
    PCK_CHECK( peakZ >= 42.0F );
    PCK_CHECK( reg.get<phys::Ball>( ball ).activeRamp.isNull() );
    PCK_CHECK_NEAR( reg.get<phys::Ball>( ball ).z, 0.0F, 1.0e-3F );
    PCK_CHECK_NEAR( reg.get<phys::Ball>( ball ).vz, 0.0F, 1.0e-3F );
}

PCK_TEST_CASE( "Slow ball rolls back down upward ramp and low ball passes underneath elevated ramp" )
{
    // Slow ball decelerates under slope gravity and rolls back down
    {
        ecs::Registry reg;
        ecs::CommandBuffer cmds;
        ecs::EventQueue events;

        const ecs::Entity ramp = reg.createEntity();
        reg.emplace<phys::RampSurface>( ramp, std::string{ "steep_ramp" },
                                        std::vector<math::Vec3>{ { .x = 200.0F, .y = 400.0F, .z = 0.0F },
                                                                 { .x = 200.0F, .y = 200.0F, .z = 60.0F } },
                                        34.0F, 18.0F, 0.35F, 0.0F, false, true );

        const ecs::Entity ball = spawnBall( reg, { .x = 200.0F, .y = 390.0F }, { .x = 0.0F, .y = -250.0F }, 10.0F );

        phys::TablePhysicsConfig cfg{};
        cfg.gravity = { .x = 0.0F, .y = 0.0F };
        cfg.rollingDrag = 0.0F;
        cfg.gravityZ = -1800.0F;

        constexpr ecs::InputSnapshot input{};
        for( std::uint64_t tick = 0U; tick < 90U; ++tick )
        {
            ecs::StepContext ctx{ .dt = 1.0F / 60.0F,
                                  .input = input,
                                  .registry = reg,
                                  .commands = cmds,
                                  .events = events,
                                  .tickIndex = tick };
            phys::stepPhysics( ctx, cfg );
        }

        PCK_CHECK( reg.get<phys::Velocity2D>( ball ).linear.y > 0.0F );
        PCK_CHECK( reg.get<phys::Transform2D>( ball ).position.y > 400.0F );
        PCK_CHECK( reg.get<phys::Ball>( ball ).activeRamp.isNull() );
    }

    // Ball at z=0 passes directly underneath elevated ramp (z=44) without attaching
    {
        ecs::Registry reg;
        ecs::CommandBuffer cmds;
        ecs::EventQueue events;

        const ecs::Entity ramp = reg.createEntity();
        reg.emplace<phys::RampSurface>( ramp, std::string{ "bridge_ramp" },
                                        std::vector<math::Vec3>{ { .x = 100.0F, .y = 200.0F, .z = 44.0F },
                                                                 { .x = 300.0F, .y = 200.0F, .z = 44.0F } },
                                        34.0F, 18.0F, 0.35F, 0.0F, false, true );

        const ecs::Entity ball = spawnBall( reg, { .x = 200.0F, .y = 240.0F }, { .x = 0.0F, .y = -400.0F }, 10.0F );

        phys::TablePhysicsConfig cfg{};
        cfg.gravity = { .x = 0.0F, .y = 0.0F };
        cfg.rollingDrag = 0.0F;

        constexpr ecs::InputSnapshot input{};
        for( std::uint64_t tick = 0U; tick < 15U; ++tick )
        {
            ecs::StepContext ctx{ .dt = 1.0F / 60.0F,
                                  .input = input,
                                  .registry = reg,
                                  .commands = cmds,
                                  .events = events,
                                  .tickIndex = tick };
            phys::stepPhysics( ctx, cfg );
        }

        PCK_CHECK( reg.get<phys::Ball>( ball ).activeRamp.isNull() );
        PCK_CHECK_NEAR( reg.get<phys::Ball>( ball ).z, 0.0F, 1.0e-5F );
        PCK_CHECK( reg.get<phys::Transform2D>( ball ).position.y < 160.0F );
    }
}

PCK_TEST_CASE( "UpperDeckSurface supports elevated ball and vertically separated balls pass without colliding" )
{
    ecs::Registry reg;
    ecs::CommandBuffer cmds;
    ecs::EventQueue events;

    const ecs::Entity deck = reg.createEntity();
    reg.emplace<phys::UpperDeckSurface>(
        deck, std::string{ "mini_deck" },
        math::Rect{ .min = { .x = 100.0F, .y = 100.0F }, .max = { .x = 300.0F, .y = 300.0F } }, 40.0F, 6.0F, true );

    const ecs::Entity upperBall = spawnBall( reg, { .x = 150.0F, .y = 200.0F }, { .x = 400.0F, .y = 0.0F }, 10.0F );
    reg.get<phys::Ball>( upperBall ).z = 42.0F;

    const ecs::Entity lowerBall = spawnBall( reg, { .x = 250.0F, .y = 200.0F }, { .x = -400.0F, .y = 0.0F }, 10.0F );
    reg.get<phys::Ball>( lowerBall ).z = 0.0F;

    phys::TablePhysicsConfig cfg{};
    cfg.gravity = { .x = 0.0F, .y = 0.0F };
    cfg.rollingDrag = 0.0F;
    cfg.gravityZ = -1800.0F;
    cfg.floorRestitution = 0.0F;

    constexpr ecs::InputSnapshot input{};
    for( std::uint64_t tick = 0U; tick < 15U; ++tick )
    {
        ecs::StepContext ctx{ .dt = 1.0F / 60.0F,
                              .input = input,
                              .registry = reg,
                              .commands = cmds,
                              .events = events,
                              .tickIndex = tick };
        phys::stepPhysics( ctx, cfg );
    }

    // Balls passed through each other's XY coordinates without colliding!
    PCK_CHECK_NEAR( reg.get<phys::Velocity2D>( upperBall ).linear.x, 400.0F, 1.0e-3F );
    PCK_CHECK_NEAR( reg.get<phys::Velocity2D>( lowerBall ).linear.x, -400.0F, 1.0e-3F );
    PCK_CHECK( reg.get<phys::Transform2D>( upperBall ).position.x > 240.0F );
    PCK_CHECK( reg.get<phys::Transform2D>( lowerBall ).position.x < 160.0F );
    // Upper ball settled onto deck at z = 40.0
    PCK_CHECK_NEAR( reg.get<phys::Ball>( upperBall ).z, 40.0F, 1.0e-3F );
    PCK_CHECK_NEAR( reg.get<phys::Ball>( lowerBall ).z, 0.0F, 1.0e-3F );
}

PCK_TEST_CASE( "Ramp does not attach early before entrance and guides smoothly around curved skyway_ramp" )
{
    ecs::Registry reg;
    ecs::CommandBuffer cmds;
    ecs::EventQueue events;

    // 7-point curved skyway_ramp matching classic_starter.json
    const ecs::Entity ramp = reg.createEntity();
    reg.emplace<phys::RampSurface>( ramp, std::string{ "skyway_ramp" },
                                    std::vector<math::Vec3>{ { .x = 64.0F, .y = 240.0F, .z = 0.0F },
                                                             { .x = 85.0F, .y = 175.0F, .z = 18.0F },
                                                             { .x = 155.0F, .y = 165.0F, .z = 36.0F },
                                                             { .x = 245.0F, .y = 195.0F, .z = 44.0F },
                                                             { .x = 310.0F, .y = 280.0F, .z = 40.0F },
                                                             { .x = 326.0F, .y = 400.0F, .z = 28.0F },
                                                             { .x = 304.0F, .y = 515.0F, .z = 12.0F } },
                                    34.0F, 18.0F, 0.35F, 0.04F, false, true );

    // Start 60+ units in front of the ramp entrance (64, 240) aimed toward it along segment 0 direction.
    const math::Vec2 seg0Dir = math::normalized( math::Vec2{ .x = 85.0F - 64.0F, .y = 175.0F - 240.0F } );
    const math::Vec2 startPos = math::Vec2{ .x = 64.0F, .y = 240.0F } - seg0Dir * 60.0F;
    const ecs::Entity ball = spawnBall( reg, startPos, seg0Dir * 950.0F, 10.0F );

    phys::TablePhysicsConfig cfg{};
    cfg.gravity = { .x = 0.0F, .y = 200.0F };
    cfg.rollingDrag = 0.01F;
    cfg.gravityZ = -1800.0F;

    constexpr ecs::InputSnapshot input{};
    constexpr float dt = 1.0F / 60.0F;

    // On first tick (still >40 units from entrance), ball must NOT attach or teleport!
    {
        ecs::StepContext ctx{
            .dt = dt, .input = input, .registry = reg, .commands = cmds, .events = events, .tickIndex = 0U };
        phys::stepPhysics( ctx, cfg );
        PCK_CHECK( reg.get<phys::Ball>( ball ).activeRamp.isNull() );
        PCK_CHECK( reg.get<phys::Transform2D>( ball ).position.y > 260.0F );
    }

    bool attached = false;
    bool exitedAtEnd = false;
    float peakZ = 0.0F;
    for( std::uint64_t tick = 1U; tick < 120U; ++tick )
    {
        ecs::StepContext ctx{
            .dt = dt, .input = input, .registry = reg, .commands = cmds, .events = events, .tickIndex = tick };
        phys::stepPhysics( ctx, cfg );
        const auto& b = reg.get<phys::Ball>( ball );
        const auto& tf = reg.get<phys::Transform2D>( ball );
        if( !b.activeRamp.isNull() )
        {
            attached = true;
            peakZ = std::max( peakZ, b.z );
        }
        else if( attached && tf.position.y > 515.0F )
        {
            exitedAtEnd = true;
            break;
        }
    }

    PCK_CHECK( attached );
    PCK_CHECK( peakZ >= 42.0F );
    PCK_CHECK( exitedAtEnd );
}

int main()
{
    return pck::test::runAll();
}
