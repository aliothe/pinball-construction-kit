#include <pck/core/mechanics/mechanics_systems.hpp>

#include <pck/core/ecs/events.hpp>
#include <pck/core/math/vec2.hpp>
#include <pck/core/mechanics/components.hpp>
#include <pck/core/physics/ccd.hpp>
#include <pck/core/physics/components.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace pck::core::mechanics
{

namespace
{

constexpr float kDefaultFlashDuration = 0.18F;
constexpr float kDefaultBumperCooldown = 0.05F;
constexpr float kDefaultSlingshotCooldown = 0.06F;
constexpr float kDefaultTargetCooldown = 0.08F;
constexpr float kDefaultSaucerCooldown = 0.45F;
constexpr float kSpinnerDampingPerSec = 3.5F;
constexpr float kMinSpinnerVelocity = 0.5F;
constexpr float kFlipperSubstepMaxAngle = 0.03F;
constexpr int kMaxFlipperSubsteps = 16;

[[nodiscard]] physics::CapsuleCollider capsuleAtAngle( const Flipper& flipper, const float angleRad ) noexcept
{
    const math::Vec2 dir{ .x = std::cos( angleRad ), .y = std::sin( angleRad ) };
    return physics::CapsuleCollider{
        .start = flipper.pivot,
        .end = flipper.pivot + dir * flipper.length,
        .startRadius = flipper.baseRadius,
        .endRadius = flipper.tipRadius,
        .enabled = true,
    };
}

void triggerLampFlash( ecs::Registry& registry, const std::string& lampTag, const float duration )
{
    if( lampTag.empty() )
    {
        return;
    }
    registry.each<Lamp>(
        [&]( ecs::Entity, Lamp& lamp )
        {
            if( lamp.groupTag == lampTag )
            {
                lamp.flashTimer = std::max( lamp.flashTimer, duration );
            }
        } );
}

[[nodiscard]] math::Vec2 slingshotOutwardNormal( const Slingshot& sling, const std::uint32_t edgeIndex ) noexcept
{
    const std::array verts{ sling.a, sling.b, sling.c };
    const math::Vec2 p0 = verts[edgeIndex % 3U];
    const math::Vec2 p1 = verts[( edgeIndex + 1U ) % 3U];
    const math::Vec2 p2 = verts[( edgeIndex + 2U ) % 3U];

    math::Vec2 normal = math::normalized( math::perpendicular( p1 - p0 ) );
    if( math::dot( normal, p2 - p0 ) > 0.0F )
    {
        normal = -normal;
    }
    return normal;
}

void decayTimers( ecs::Registry& registry, const float dt )
{
    if( !( dt > 0.0F ) )
    {
        return;
    }

    registry.each<PopBumper>(
        [&]( ecs::Entity, PopBumper& bumper )
        {
            bumper.flashTimer = std::max( 0.0F, bumper.flashTimer - dt );
            bumper.cooldownTimer = std::max( 0.0F, bumper.cooldownTimer - dt );
        } );

    registry.each<Slingshot>(
        [&]( ecs::Entity, Slingshot& sling )
        {
            sling.flashTimer = std::max( 0.0F, sling.flashTimer - dt );
            sling.cooldownTimer = std::max( 0.0F, sling.cooldownTimer - dt );
        } );

    registry.each<Target>(
        [&]( ecs::Entity, Target& target )
        {
            target.flashTimer = std::max( 0.0F, target.flashTimer - dt );
            target.cooldownTimer = std::max( 0.0F, target.cooldownTimer - dt );
        } );

    registry.each<RolloverSwitch>( [&]( ecs::Entity, RolloverSwitch& rollover )
                                   { rollover.flashTimer = std::max( 0.0F, rollover.flashTimer - dt ); } );

    registry.each<KickoutSaucer>(
        [&]( ecs::Entity, KickoutSaucer& saucer )
        {
            saucer.cooldownTimer = std::max( 0.0F, saucer.cooldownTimer - dt );
            saucer.flashTimer = std::max( 0.0F, saucer.flashTimer - dt );
        } );

    registry.each<Lamp>( [&]( ecs::Entity, Lamp& lamp ) { lamp.flashTimer = std::max( 0.0F, lamp.flashTimer - dt ); } );

    registry.each<RampSensor>( [&]( ecs::Entity, RampSensor& sensor )
                               { sensor.flashTimer = std::max( 0.0F, sensor.flashTimer - dt ); } );

    registry.each<DropTargetBank>(
        [&]( ecs::Entity, DropTargetBank& bank )
        {
            if( !bank.pendingReset )
            {
                return;
            }
            bank.resetTimer -= dt;
            if( bank.resetTimer <= 0.0F )
            {
                bank.resetTimer = 0.0F;
                bank.pendingReset = false;
                for( const ecs::Entity targetEntity : bank.targets )
                {
                    if( auto* target = registry.tryGet<Target>( targetEntity ) )
                    {
                        target->dropped = false;
                        target->cooldownTimer = 0.0F;
                    }
                    if( auto* seg = registry.tryGet<physics::SegmentCollider>( targetEntity ) )
                    {
                        seg->enabled = true;
                    }
                }
            }
        } );
}

void processContacts( const ecs::StepContext& ctx, const std::span<const physics::ContactRecord> contacts )
{
    for( const auto& contact : contacts )
    {
        if( !ctx.registry.isAlive( contact.ball ) || !ctx.registry.isAlive( contact.collider ) )
        {
            continue;
        }
        const auto* ball = ctx.registry.tryGet<physics::Ball>( contact.ball );
        const auto* ballTf = ctx.registry.tryGet<physics::Transform2D>( contact.ball );
        auto* ballVel = ctx.registry.tryGet<physics::Velocity2D>( contact.ball );
        if( ball == nullptr || ballTf == nullptr || ballVel == nullptr || !ball->active || ball->captured )
        {
            continue;
        }

        if( auto* bumper = ctx.registry.tryGet<PopBumper>( contact.collider ) )
        {
            if( bumper->cooldownTimer <= 0.0F )
            {
                math::Vec2 radial = math::normalized( ballTf->position - bumper->position );
                if( math::lengthSquared( radial ) <= 1.0e-8F )
                {
                    radial = math::lengthSquared( contact.normal ) > 1.0e-8F ? math::normalized( contact.normal )
                                                                             : math::Vec2{ .x = 0.0F, .y = -1.0F };
                }
                ballVel->linear += radial * bumper->kickImpulse;
                bumper->cooldownTimer = kDefaultBumperCooldown;
                bumper->flashTimer = kDefaultFlashDuration;
                triggerLampFlash( ctx.registry, bumper->lampTag, kDefaultFlashDuration );
                ctx.events.push( ecs::BumperHitEvent{ .ball = contact.ball, .bumper = contact.collider } );
                if( !bumper->soundKey.empty() )
                {
                    ctx.events.push( ecs::AudioCueEvent{ .soundKey = bumper->soundKey, .volume = 1.0F } );
                }
            }
            continue;
        }

        if( const auto* edge = ctx.registry.tryGet<SlingshotEdge>( contact.collider ) )
        {
            if( auto* sling = ctx.registry.tryGet<Slingshot>( edge->slingshotEntity ) )
            {
                if( edge->isActiveEdge && sling->cooldownTimer <= 0.0F )
                {
                    if( const math::Vec2 outward = slingshotOutwardNormal( *sling, edge->edgeIndex );
                        math::dot( contact.normal, outward ) > 0.25F )
                    {
                        ballVel->linear += outward * sling->kickImpulse;
                        sling->cooldownTimer = kDefaultSlingshotCooldown;
                        sling->flashTimer = kDefaultFlashDuration;
                        triggerLampFlash( ctx.registry, sling->lampTag, kDefaultFlashDuration );
                        ctx.events.push(
                            ecs::SlingshotHitEvent{ .ball = contact.ball, .slingshot = edge->slingshotEntity } );
                        if( !sling->soundKey.empty() )
                        {
                            ctx.events.push( ecs::AudioCueEvent{ .soundKey = sling->soundKey, .volume = 1.0F } );
                        }
                    }
                }
            }
            continue;
        }

        if( auto* target = ctx.registry.tryGet<Target>( contact.collider ) )
        {
            if( !target->dropped && target->cooldownTimer <= 0.0F )
            {
                target->flashTimer = kDefaultFlashDuration;
                target->cooldownTimer = kDefaultTargetCooldown;
                if( target->kind == table::TargetKind::Drop )
                {
                    target->dropped = true;
                    if( auto* seg = ctx.registry.tryGet<physics::SegmentCollider>( contact.collider ) )
                    {
                        seg->enabled = false;
                    }
                }
                triggerLampFlash( ctx.registry, target->lampTag, kDefaultFlashDuration );
                ctx.events.push( ecs::TargetHitEvent{
                    .ball = contact.ball, .target = contact.collider, .dropped = target->dropped } );
                if( !target->soundKey.empty() )
                {
                    ctx.events.push( ecs::AudioCueEvent{ .soundKey = target->soundKey, .volume = 1.0F } );
                }

                if( target->dropped && !target->bankId.empty() )
                {
                    ctx.registry.each<DropTargetBank>(
                        [&]( ecs::Entity, DropTargetBank& bank )
                        {
                            if( bank.bankId != target->bankId || bank.pendingReset || bank.targets.empty() )
                            {
                                return;
                            }
                            const bool allDropped =
                                std::ranges::all_of( bank.targets,
                                                     [&]( const ecs::Entity targetEnt )
                                                     {
                                                         const auto* bankTarget =
                                                             ctx.registry.tryGet<Target>( targetEnt );
                                                         return bankTarget != nullptr && bankTarget->dropped;
                                                     } );
                            if( allDropped )
                            {
                                bank.pendingReset = true;
                                bank.resetTimer = bank.resetDelaySeconds;
                                ++bank.completions;
                            }
                        } );
                }
            }
        }
    }
}

void processRollovers( const ecs::StepContext& ctx )
{
    ctx.registry.each<RolloverSwitch>(
        [&]( const ecs::Entity rolloverEntity, RolloverSwitch& rollover )
        {
            ecs::Entity triggeringBall = ecs::kNullEntity;
            ctx.registry.each<physics::Transform2D, physics::Ball>(
                [&]( const ecs::Entity ballEntity, const physics::Transform2D& tf, const physics::Ball& ball )
                {
                    if( !ball.active || ball.captured || !triggeringBall.isNull() )
                    {
                        return;
                    }
                    if( !physics::spansOverlapZ( ball.z, ball.radius, rollover.z, rollover.z + rollover.height ) )
                    {
                        return;
                    }
                    if( const float triggerR = rollover.radius + ball.radius;
                        math::distanceSquared( tf.position, rollover.position ) <= triggerR * triggerR )
                    {
                        triggeringBall = ballEntity;
                    }
                } );

            const bool nowOccupied = !triggeringBall.isNull();
            if( nowOccupied && !rollover.occupied )
            {
                rollover.flashTimer = kDefaultFlashDuration;
                triggerLampFlash( ctx.registry, rollover.lampTag, kDefaultFlashDuration );
                ctx.events.push( ecs::RolloverEvent{ .ball = triggeringBall, .rollover = rolloverEntity } );
                if( !rollover.soundKey.empty() )
                {
                    ctx.events.push( ecs::AudioCueEvent{ .soundKey = rollover.soundKey, .volume = 1.0F } );
                }
            }
            rollover.occupied = nowOccupied;
        } );
}

void processSpinners( const ecs::StepContext& ctx )
{
    ctx.registry.each<Spinner>(
        [&]( const ecs::Entity spinnerEntity, Spinner& spinner )
        {
            const math::Vec2 barDir{ .x = std::cos( spinner.angleRad ), .y = std::sin( spinner.angleRad ) };
            const math::Vec2 barNormal = math::perpendicular( barDir );
            const float halfWidth = 0.5F * spinner.width;

            if( ctx.dt > 0.0F )
            {
                ctx.registry.each<physics::Transform2D, physics::Velocity2D, physics::Ball>(
                    [&]( ecs::Entity, const physics::Transform2D& tf, const physics::Velocity2D& vel,
                         const physics::Ball& ball )
                    {
                        if( !ball.active || ball.captured ||
                            !physics::spansOverlapZ( ball.z, ball.radius, spinner.z, spinner.z + spinner.height ) )
                        {
                            return;
                        }
                        const math::Vec2 prevPos = tf.position - vel.linear * ctx.dt;
                        const float dPrev = math::dot( prevPos - spinner.center, barNormal );
                        const float dCurr = math::dot( tf.position - spinner.center, barNormal );
                        const bool crossed = ( dPrev < 0.0F && dCurr >= 0.0F ) || ( dPrev > 0.0F && dCurr <= 0.0F );
                        if( !crossed )
                        {
                            return;
                        }
                        if( const float lateral = std::abs( math::dot( tf.position - spinner.center, barDir ) );
                            lateral <= halfWidth + ball.radius )
                        {
                            if( const float normalSpeed = std::abs( math::dot( vel.linear, barNormal ) );
                                normalSpeed > 10.0F )
                            {
                                spinner.spinVelocity = std::max( spinner.spinVelocity, normalSpeed * 0.12F );
                            }
                        }
                    } );

                spinner.spinAngleRad += spinner.spinVelocity * ctx.dt;
                spinner.spinAccumulator += std::abs( spinner.spinVelocity ) * ctx.dt;

                std::uint32_t halfTurns = 0U;
                while( spinner.spinAccumulator >= math::kPi )
                {
                    spinner.spinAccumulator -= math::kPi;
                    ++halfTurns;
                }
                if( halfTurns > 0U )
                {
                    ctx.events.push( ecs::SpinnerEvent{ .spinner = spinnerEntity, .spins = halfTurns } );
                    if( !spinner.soundKey.empty() )
                    {
                        ctx.events.push( ecs::AudioCueEvent{ .soundKey = spinner.soundKey, .volume = 1.0F } );
                    }
                }

                spinner.spinVelocity *= std::max( 0.0F, 1.0F - kSpinnerDampingPerSec * ctx.dt );
                if( std::abs( spinner.spinVelocity ) < kMinSpinnerVelocity )
                {
                    spinner.spinVelocity = 0.0F;
                }
            }
        } );
}

void processSaucers( const ecs::StepContext& ctx )
{
    ctx.registry.each<KickoutSaucer>(
        [&]( const ecs::Entity saucerEntity, KickoutSaucer& saucer )
        {
            if( !saucer.capturedBall.isNull() )
            {
                if( !ctx.registry.isAlive( saucer.capturedBall ) )
                {
                    saucer.capturedBall = ecs::kNullEntity;
                    saucer.holdTimer = 0.0F;
                    return;
                }
                auto* ball = ctx.registry.tryGet<physics::Ball>( saucer.capturedBall );
                auto* tf = ctx.registry.tryGet<physics::Transform2D>( saucer.capturedBall );
                auto* vel = ctx.registry.tryGet<physics::Velocity2D>( saucer.capturedBall );
                if( ball == nullptr || tf == nullptr || vel == nullptr || !ball->active )
                {
                    saucer.capturedBall = ecs::kNullEntity;
                    saucer.holdTimer = 0.0F;
                    return;
                }

                tf->position = saucer.position;
                vel->linear = {};
                ball->z = saucer.z;
                ball->vz = 0.0F;
                ball->captured = true;
                saucer.holdTimer -= ctx.dt;

                if( saucer.holdTimer <= 0.0F )
                {
                    const ecs::Entity ejectedBall = saucer.capturedBall;
                    saucer.capturedBall = ecs::kNullEntity;
                    saucer.holdTimer = 0.0F;
                    saucer.cooldownTimer = kDefaultSaucerCooldown;
                    saucer.flashTimer = kDefaultFlashDuration;
                    ball->captured = false;
                    vel->linear = saucer.ejectVelocity;
                    triggerLampFlash( ctx.registry, saucer.lampTag, kDefaultFlashDuration );
                    ctx.events.push( ecs::SaucerEvent{ .ball = ejectedBall, .saucer = saucerEntity, .ejected = true } );
                    if( !saucer.soundKey.empty() )
                    {
                        ctx.events.push( ecs::AudioCueEvent{ .soundKey = saucer.soundKey, .volume = 1.0F } );
                    }
                }
                return;
            }

            if( saucer.cooldownTimer > 0.0F )
            {
                return;
            }

            const float captureRSq = saucer.radius * saucer.radius;
            ctx.registry.each<physics::Transform2D, physics::Velocity2D, physics::Ball>(
                [&]( const ecs::Entity ballEntity, physics::Transform2D& tf, physics::Velocity2D& vel,
                     physics::Ball& ball )
                {
                    if( !saucer.capturedBall.isNull() || !ball.active || ball.captured ||
                        !physics::spansOverlapZ( ball.z, ball.radius, saucer.z, saucer.z + saucer.height ) )
                    {
                        return;
                    }
                    if( math::distanceSquared( tf.position, saucer.position ) <= captureRSq )
                    {
                        saucer.capturedBall = ballEntity;
                        saucer.holdTimer = saucer.holdSeconds;
                        saucer.flashTimer = kDefaultFlashDuration;
                        ball.captured = true;
                        tf.position = saucer.position;
                        vel.linear = {};
                        ball.z = saucer.z;
                        ball.vz = 0.0F;
                        triggerLampFlash( ctx.registry, saucer.lampTag, kDefaultFlashDuration );
                        ctx.events.push(
                            ecs::SaucerEvent{ .ball = ballEntity, .saucer = saucerEntity, .ejected = false } );
                    }
                } );
        } );
}

void processDrains( const ecs::StepContext& ctx )
{
    ctx.registry.each<DrainZone>(
        [&]( ecs::Entity, const DrainZone& drain )
        {
            ctx.registry.each<physics::Transform2D, physics::Velocity2D, physics::Ball>(
                [&]( ecs::Entity ballEntity, const physics::Transform2D& tf, physics::Velocity2D& vel,
                     physics::Ball& ball )
                {
                    if( !ball.active || ball.captured ||
                        !physics::spansOverlapZ( ball.z, ball.radius, drain.z, drain.z + drain.height ) )
                    {
                        return;
                    }
                    const bool pastDrainFloor = tf.position.y > drain.rect.max.y && tf.position.x >= drain.rect.min.x &&
                                                tf.position.x <= drain.rect.max.x;
                    if( drain.rect.contains( tf.position ) || pastDrainFloor )
                    {
                        ball.active = false;
                        vel.linear = {};
                        ctx.commands.destroyEntity( ballEntity );
                        ctx.events.push( ecs::BallDrainedEvent{ ballEntity } );
                    }
                } );
        } );
}

void processRampSensors( const ecs::StepContext& ctx )
{
    ctx.registry.each<RampSensor>(
        [&]( const ecs::Entity rampEntity, RampSensor& sensor )
        {
            std::erase_if( sensor.activeBalls,
                           [&]( const ecs::Entity trackedBall )
                           {
                               if( !ctx.registry.isAlive( trackedBall ) )
                               {
                                   return true;
                               }
                               const auto* ball = ctx.registry.tryGet<physics::Ball>( trackedBall );
                               return ball == nullptr || !ball->active || ball->activeRamp != rampEntity;
                           } );

            ctx.registry.each<physics::Ball>(
                [&]( const ecs::Entity ballEntity, const physics::Ball& ball )
                {
                    if( !ball.active || ball.captured || ball.activeRamp != rampEntity )
                    {
                        return;
                    }
                    if( std::ranges::find( sensor.activeBalls, ballEntity ) != sensor.activeBalls.end() )
                    {
                        return;
                    }
                    sensor.activeBalls.push_back( ballEntity );
                    sensor.flashTimer = kDefaultFlashDuration;
                    triggerLampFlash( ctx.registry, sensor.lampTag, kDefaultFlashDuration );
                    ctx.events.push( ecs::RolloverEvent{ .ball = ballEntity, .rollover = rampEntity } );
                    if( !sensor.soundKey.empty() )
                    {
                        ctx.events.push( ecs::AudioCueEvent{ .soundKey = sensor.soundKey, .volume = 1.0F } );
                    }
                } );
        } );
}

} // namespace

void stepFlippers( const ecs::StepContext& ctx, const bool flippersEnabled )
{
    if( !( ctx.dt > 0.0F ) || !std::isfinite( ctx.dt ) )
    {
        return;
    }

    ctx.registry.each<Flipper, physics::CapsuleCollider>(
        [&]( const ecs::Entity flipperEntity, Flipper& flipper, physics::CapsuleCollider& capsule )
        {
            flipper.prevAngleRad = flipper.currentAngleRad;
            const bool pressed =
                flippersEnabled && flipper.inputEnabled &&
                ( flipper.side == table::FlipperSide::Left ? ctx.input.leftFlipperHeld : ctx.input.rightFlipperHeld );
            const float targetAngle = pressed ? flipper.activeAngleRad : flipper.restAngleRad;
            const float diff = targetAngle - flipper.currentAngleRad;
            if( const float maxStep = std::max( 0.0F, flipper.angularSpeedRadPerSec ) * ctx.dt;
                std::abs( diff ) <= maxStep )
            {
                flipper.currentAngleRad = targetAngle;
            }
            else
            {
                flipper.currentAngleRad += diff > 0.0F ? maxStep : -maxStep;
            }
            flipper.angularVelocityRadPerSec = ( flipper.currentAngleRad - flipper.prevAngleRad ) / ctx.dt;
            capsule = capsuleAtAngle( flipper, flipper.currentAngleRad );
            capsule.zMin = flipper.z;
            capsule.zMax = flipper.z + flipper.height;

            const float deltaAngle = flipper.currentAngleRad - flipper.prevAngleRad;
            const float restitution = math::clamp( flipper.restitution, 0.0F, 1.0F );

            if( std::abs( deltaAngle ) > 1.0e-6F )
            {
                const int substeps =
                    std::clamp( static_cast<int>( std::ceil( std::abs( deltaAngle ) / kFlipperSubstepMaxAngle ) ), 1,
                                kMaxFlipperSubsteps );

                ctx.registry.each<physics::Transform2D, physics::Velocity2D, physics::Ball>(
                    [&]( const ecs::Entity ballEntity, physics::Transform2D& tf, physics::Velocity2D& vel,
                         const physics::Ball& ball )
                    {
                        if( !ball.active || ball.captured ||
                            !physics::spansOverlapZ( ball.z, ball.radius, flipper.z, flipper.z + flipper.height ) )
                        {
                            return;
                        }
                        bool hitThisTick = false;
                        float maxImpactSpeed = 0.0F;
                        math::Vec2 hitPoint{};

                        for( int s = 1; s <= substeps; ++s )
                        {
                            const float frac = static_cast<float>( s ) / static_cast<float>( substeps );
                            const physics::CapsuleCollider subCap =
                                capsuleAtAngle( flipper, flipper.prevAngleRad + deltaAngle * frac );
                            const auto hit =
                                physics::sweepCircleVsCapsule( tf.position, math::Vec2{}, ball.radius, subCap );
                            if( !hit.has_value() )
                            {
                                continue;
                            }
                            tf.position += hit->normal * ( hit->penetration + 1.0e-3F );
                            const math::Vec2 rVec = hit->point - flipper.pivot;
                            const math::Vec2 vSurface = flipper.angularVelocityRadPerSec * math::perpendicular( rVec );
                            if( const float vn = math::dot( vel.linear - vSurface, hit->normal ); vn < 0.0F )
                            {
                                maxImpactSpeed = std::max( maxImpactSpeed, -vn );
                                vel.linear -= hit->normal * ( ( 1.0F + restitution ) * vn );
                                hitThisTick = true;
                                hitPoint = hit->point;
                            }
                        }

                        if( !hitThisTick )
                        {
                            const auto sweepHit =
                                physics::sweepCircleVsCapsule( tf.position, vel.linear * ctx.dt, ball.radius, capsule );
                            if( sweepHit.has_value() )
                            {
                                const math::Vec2 rVec = sweepHit->point - flipper.pivot;
                                const math::Vec2 vSurface =
                                    flipper.angularVelocityRadPerSec * math::perpendicular( rVec );
                                if( const float vn = math::dot( vel.linear - vSurface, sweepHit->normal ); vn < 0.0F )
                                {
                                    maxImpactSpeed = -vn;
                                    vel.linear -= sweepHit->normal * ( ( 1.0F + restitution ) * vn );
                                    hitThisTick = true;
                                    hitPoint = sweepHit->point;
                                }
                            }
                        }

                        if( hitThisTick )
                        {
                            ctx.events.push( ecs::FlipperHitEvent{ .ball = ballEntity,
                                                                   .flipper = flipperEntity,
                                                                   .point = hitPoint,
                                                                   .impactSpeed = maxImpactSpeed } );
                        }
                    } );
            }
            else
            {
                ctx.registry.each<physics::Transform2D, physics::Velocity2D, physics::Ball>(
                    [&]( const ecs::Entity ballEntity, physics::Transform2D& tf, physics::Velocity2D& vel,
                         const physics::Ball& ball )
                    {
                        if( !ball.active || ball.captured ||
                            !physics::spansOverlapZ( ball.z, ball.radius, flipper.z, flipper.z + flipper.height ) )
                        {
                            return;
                        }
                        const auto hit =
                            physics::sweepCircleVsCapsule( tf.position, math::Vec2{}, ball.radius, capsule );
                        if( !hit.has_value() || hit->penetration <= 1.0e-4F )
                        {
                            return;
                        }
                        tf.position += hit->normal * hit->penetration;
                        if( const float vn = math::dot( vel.linear, hit->normal ); vn < -1.0F )
                        {
                            vel.linear -= hit->normal * ( ( 1.0F + restitution ) * vn );
                            ctx.events.push( ecs::FlipperHitEvent{ .ball = ballEntity,
                                                                   .flipper = flipperEntity,
                                                                   .point = hit->point,
                                                                   .impactSpeed = -vn } );
                        }
                    } );
            }
        } );
}

void stepPlunger( const ecs::StepContext& ctx )
{
    ctx.registry.each<Plunger>(
        [&]( const ecs::Entity plungerEntity, Plunger& plunger )
        {
            const float restTopY = plunger.position.y - plunger.height * 0.5F;
            const float prevPull = plunger.currentPull;
            const float prevTipY = std::min( restTopY + prevPull * plunger.maxPullDistance, plunger.laneRect.max.y );

            const float inputPull = math::clamp( ctx.input.plungerPull, 0.0F, 1.0F );
            const bool pullDropped = prevPull > 0.05F && inputPull < prevPull - 0.1F && inputPull <= 0.05F;
            const bool released =
                ( ctx.input.plungerReleased && ( prevPull > 0.0F || inputPull > 0.0F ) ) || pullDropped;

            plunger.wasReleased = released;

            if( released )
            {
                const float launchPull = ctx.input.plungerReleased ? std::max( prevPull, inputPull ) : prevPull;
                const float launchSpeed = math::clamp( launchPull, 0.0F, 1.0F ) * plunger.maxLaunchSpeed;
                plunger.currentPull = 0.0F;

                if( auto* seg = ctx.registry.tryGet<physics::SegmentCollider>( plungerEntity ) )
                {
                    seg->start = { .x = plunger.laneRect.min.x, .y = restTopY };
                    seg->end = { .x = plunger.laneRect.max.x, .y = restTopY };
                }

                ctx.registry.each<physics::Transform2D, physics::Velocity2D, physics::Ball>(
                    [&]( const ecs::Entity ballEntity, physics::Transform2D& tf, physics::Velocity2D& vel,
                         const physics::Ball& ball )
                    {
                        if( !ball.active || ball.captured || !plunger.laneRect.contains( tf.position ) ||
                            !physics::spansOverlapZ( ball.z, ball.radius, plunger.z, plunger.z + plunger.zHeight ) )
                        {
                            return;
                        }
                        if( tf.position.y >= restTopY - ball.radius - 12.0F )
                        {
                            tf.position.y = std::min( tf.position.y, restTopY - ball.radius - 0.5F );
                            vel.linear = { .x = 0.0F, .y = -launchSpeed };
                            ctx.events.push( ecs::BallLaunchedEvent{ .ball = ballEntity, .speed = launchSpeed } );
                            ctx.events.push( ecs::AudioCueEvent{ .soundKey = "plunger_launch", .volume = 1.0F } );
                        }
                    } );
                return;
            }

            plunger.currentPull = inputPull;
            const float newTipY =
                std::min( restTopY + plunger.currentPull * plunger.maxPullDistance, plunger.laneRect.max.y );

            if( auto* seg = ctx.registry.tryGet<physics::SegmentCollider>( plungerEntity ) )
            {
                seg->start = { .x = plunger.laneRect.min.x, .y = newTipY };
                seg->end = { .x = plunger.laneRect.max.x, .y = newTipY };
            }

            ctx.registry.each<physics::Transform2D, physics::Velocity2D, physics::Ball>(
                [&]( ecs::Entity, physics::Transform2D& tf, physics::Velocity2D& vel, const physics::Ball& ball )
                {
                    if( !ball.active || ball.captured || !plunger.laneRect.contains( tf.position ) ||
                        !physics::spansOverlapZ( ball.z, ball.radius, plunger.z, plunger.z + plunger.zHeight ) )
                    {
                        return;
                    }
                    const float prevSupportY = prevTipY - ball.radius;
                    const float newSupportY = newTipY - ball.radius;
                    const bool wasRestingOnPlunger = tf.position.y >= prevSupportY - 4.0F && vel.linear.y >= -5.0F;
                    if( wasRestingOnPlunger || tf.position.y > newSupportY )
                    {
                        tf.position.y = newSupportY;
                        vel.linear.y = std::min( vel.linear.y, 0.0F );
                    }
                } );
        } );
}

void stepTableInteractions( const ecs::StepContext& ctx, const std::span<const physics::ContactRecord> contacts )
{
    decayTimers( ctx.registry, ctx.dt );
    processContacts( ctx, contacts );
    processRollovers( ctx );
    processSpinners( ctx );
    processSaucers( ctx );
    processRampSensors( ctx );
    processDrains( ctx );
}

} // namespace pck::core::mechanics
