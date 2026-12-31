#include <pck/core/snapshot/snapshot_builder.hpp>

#include <pck/core/mechanics/components.hpp>
#include <pck/core/physics/components.hpp>

#include <algorithm>

namespace pck::core::snapshot
{

namespace
{

[[nodiscard]] float flashIntensityFromTimer( const float timer ) noexcept
{
    return timer > 0.0F ? std::min( 1.0F, timer / 0.18F ) : 0.0F;
}

} // namespace

RenderSnapshot buildRenderSnapshot( const ecs::Registry& registry, const rules::GameState& state,
                                    const std::uint64_t tickIndex )
{
    RenderSnapshot snap{};
    snap.tickIndex = tickIndex;
    snap.elapsedSeconds = state.elapsedSeconds;

    registry.each<physics::Transform2D, physics::Velocity2D, physics::Ball>(
        [&]( ecs::Entity, const physics::Transform2D& tf, const physics::Velocity2D& vel, const physics::Ball& ball )
        {
            if( !ball.active )
            {
                return;
            }
            snap.balls.push_back( BallSnapshot{
                .position = tf.position,
                .radius = ball.radius,
                .velocity = vel.linear,
                .z = ball.z,
                .vz = ball.vz,
            } );
        } );

    registry.each<mechanics::Flipper>(
        [&]( ecs::Entity, const mechanics::Flipper& f )
        {
            snap.flippers.push_back( FlipperSnapshot{
                .id = f.id,
                .side = f.side,
                .pivot = f.pivot,
                .length = f.length,
                .baseRadius = f.baseRadius,
                .tipRadius = f.tipRadius,
                .currentAngleRad = f.currentAngleRad,
                .z = f.z,
                .height = f.height,
            } );
        } );

    registry.each<mechanics::Plunger>(
        [&]( ecs::Entity, const mechanics::Plunger& p )
        {
            snap.plungers.push_back( PlungerSnapshot{
                .id = p.id,
                .position = p.position,
                .width = p.width,
                .height = p.height,
                .pullRatio = p.currentPull,
            } );
        } );

    registry.each<mechanics::PopBumper>(
        [&]( ecs::Entity, const mechanics::PopBumper& b )
        {
            snap.bumpers.push_back( BumperSnapshot{
                .id = b.id,
                .position = b.position,
                .radius = b.radius,
                .flashIntensity = flashIntensityFromTimer( b.flashTimer ),
                .z = b.z,
                .height = b.height,
            } );
        } );

    registry.each<mechanics::Slingshot>(
        [&]( ecs::Entity, const mechanics::Slingshot& s )
        {
            snap.slingshots.push_back( SlingshotSnapshot{
                .id = s.id,
                .flashIntensity = flashIntensityFromTimer( s.flashTimer ),
            } );
        } );

    registry.each<mechanics::Target>(
        [&]( ecs::Entity, const mechanics::Target& t )
        {
            snap.targets.push_back( TargetSnapshot{
                .id = t.id,
                .kind = t.kind,
                .bankId = t.bankId,
                .dropped = t.dropped,
                .flashIntensity = flashIntensityFromTimer( t.flashTimer ),
                .z = t.z,
                .height = t.height,
            } );
        } );

    registry.each<mechanics::RolloverSwitch>(
        [&]( ecs::Entity, const mechanics::RolloverSwitch& r )
        {
            snap.rollovers.push_back( RolloverSnapshot{
                .id = r.id,
                .occupied = r.occupied,
                .flashIntensity = flashIntensityFromTimer( r.flashTimer ),
            } );
        } );

    registry.each<mechanics::Spinner>(
        [&]( ecs::Entity, const mechanics::Spinner& s )
        {
            snap.spinners.push_back( SpinnerSnapshot{
                .id = s.id,
                .spinAngleRad = s.spinAngleRad,
                .spinVelocity = s.spinVelocity,
            } );
        } );

    registry.each<mechanics::KickoutSaucer>(
        [&]( ecs::Entity, const mechanics::KickoutSaucer& s )
        {
            snap.saucers.push_back( SaucerSnapshot{
                .id = s.id,
                .hasBall = !s.capturedBall.isNull(),
                .flashIntensity = flashIntensityFromTimer( s.flashTimer ),
            } );
        } );

    registry.each<mechanics::Lamp>(
        [&]( ecs::Entity, const mechanics::Lamp& l )
        {
            snap.lamps.push_back( LampSnapshot{
                .id = l.id,
                .position = l.position,
                .radius = l.radius,
                .color = l.color,
                .groupTag = l.groupTag,
                .intensity = l.intensity,
                .z = l.z,
                .height = l.height,
            } );
        } );

    snap.hud = HudSnapshot{
        .score = state.score,
        .highScore = state.highScore,
        .ballNumber = state.ballNumber,
        .ballsRemaining = state.ballsRemaining,
        .totalBalls = state.totalBalls,
        .multiplier = state.multiplier,
        .comboCount = state.comboCount,
        .activeBallCount = static_cast<std::uint32_t>( snap.balls.size() ),
        .phase = state.phase,
        .ballSaveActive = state.ballSaveTimer > 0.0F,
        .ballSaveRemainingSeconds = state.ballSaveTimer,
        .tilted = state.tilted,
        .tiltWarnings = state.tiltWarnings,
        .statusBanner = state.statusBanner,
    };

    return snap;
}

} // namespace pck::core::snapshot
