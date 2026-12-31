#include <pck/core/physics/physics_system.hpp>

#include <pck/core/physics/ccd.hpp>

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace pck::core::physics
{

namespace
{

constexpr int kMaxBouncesPerSubstep = 4;
constexpr float kMinEventImpactSpeed = 1.0F;
constexpr float kPositionSlop = 1.0e-3F;
constexpr float kFloorBounceStopSpeed = 45.0F;

[[nodiscard]] math::Vec2 clampSpeed( const math::Vec2 v, const float maxSpeed ) noexcept
{
    if( maxSpeed <= 0.0F )
    {
        return {};
    }
    if( const float speedSq = math::lengthSquared( v ); speedSq > maxSpeed * maxSpeed )
    {
        return v * ( maxSpeed / std::sqrt( speedSq ) );
    }
    return v;
}

struct BallEntry
{
    ecs::Entity entity{};
    Transform2D* transform{};
    Velocity2D* velocity{};
    Ball* ball{};
    PhysicsMaterial material{ .restitution = 0.95F, .friction = 0.02F, .kickImpulse = 0.0F };
};

struct RampProjection
{
    std::size_t segIdx{ 0U };
    float t{ 0.0F };
    float distSq{ 0.0F };
    float rampZ{ 0.0F };
    float dzOverDs{ 0.0F };
    math::Vec2 closestXY{};
    math::Vec2 tangentXY{};
};

[[nodiscard]] std::optional<RampProjection> projectOntoRamp( const math::Vec2 pos, const RampSurface& ramp ) noexcept
{
    if( ramp.points.size() < 2U )
    {
        return std::nullopt;
    }
    std::optional<RampProjection> best;
    for( std::size_t i = 0U; i + 1U < ramp.points.size(); ++i )
    {
        const math::Vec2 p0 = ramp.points[i].xy();
        const math::Vec2 p1 = ramp.points[i + 1U].xy();
        const math::Vec2 seg = p1 - p0;
        const float segLenSq = math::lengthSquared( seg );
        if( segLenSq <= 1.0e-8F )
        {
            continue;
        }
        const float segLen = std::sqrt( segLenSq );
        const math::Vec2 tangent = seg / segLen;
        const float t = math::clamp( math::dot( pos - p0, seg ) / segLenSq, 0.0F, 1.0F );
        const math::Vec2 closest = p0 + seg * t;
        const math::Vec2 diff = pos - closest;
        if( const float distSq = math::lengthSquared( diff ); !best.has_value() || distSq < best->distSq )
        {
            best = RampProjection{
                .segIdx = i,
                .t = t,
                .distSq = distSq,
                .rampZ = std::lerp( ramp.points[i].z, ramp.points[i + 1U].z, t ),
                .dzOverDs = ( ramp.points[i + 1U].z - ramp.points[i].z ) / segLen,
                .closestXY = closest,
                .tangentXY = tangent,
            };
        }
    }
    return best;
}

[[nodiscard]] float resolveFloorBounce( const float vz, const float restitution ) noexcept
{
    if( vz >= 0.0F )
    {
        return vz;
    }
    const float bounce = -vz * math::clamp( restitution, 0.0F, 1.0F );
    return bounce < kFloorBounceStopSpeed ? 0.0F : bounce;
}

struct StaticColliderCandidate
{
    ecs::Entity entity{};
    SweepHit hit{};
    PhysicsMaterial material{};
};

[[nodiscard]] PhysicsMaterial lookupMaterial( const ecs::Registry& registry, const ecs::Entity entity ) noexcept
{
    if( const auto* mat = registry.tryGet<PhysicsMaterial>( entity ) )
    {
        return *mat;
    }
    return PhysicsMaterial{};
}

[[nodiscard]] std::optional<StaticColliderCandidate> findEarliestStaticHit( const ecs::Registry& registry,
                                                                            const math::Vec2 pos,
                                                                            const math::Vec2 delta,
                                                                            const math::Vec2 vel, const Ball& ball )
{
    std::optional<StaticColliderCandidate> best;
    const auto consider = [&]( const ecs::Entity entity, const std::optional<SweepHit>& hit )
    {
        if( !hit.has_value() )
        {
            return;
        }
        if( !best.has_value() || hit->toi < best->hit.toi ||
            ( hit->toi == best->hit.toi && hit->penetration > best->hit.penetration ) )
        {
            best = StaticColliderCandidate{
                .entity = entity, .hit = *hit, .material = lookupMaterial( registry, entity ) };
        }
    };

    registry.each<SegmentCollider>(
        [&]( const ecs::Entity entity, const SegmentCollider& seg )
        {
            if( seg.enabled && spansOverlapZ( ball.z, ball.radius, seg.zMin, seg.zMax ) )
            {
                consider( entity, sweepCircleVsSegment( pos, delta, ball.radius, seg.start, seg.end ) );
            }
        } );

    registry.each<CircleCollider>(
        [&]( const ecs::Entity entity, const CircleCollider& circle )
        {
            if( circle.enabled && spansOverlapZ( ball.z, ball.radius, circle.zMin, circle.zMax ) )
            {
                consider( entity, sweepCircleVsCircle( pos, delta, ball.radius, circle.center, circle.radius ) );
            }
        } );

    registry.each<CapsuleCollider>(
        [&]( const ecs::Entity entity, const CapsuleCollider& capsule )
        {
            if( capsule.enabled && spansOverlapZ( ball.z, ball.radius, capsule.zMin, capsule.zMax ) )
            {
                consider( entity, sweepCircleVsCapsule( pos, delta, ball.radius, capsule ) );
            }
        } );

    registry.each<ArcCollider>(
        [&]( const ecs::Entity entity, const ArcCollider& arc )
        {
            if( arc.enabled && spansOverlapZ( ball.z, ball.radius, arc.zMin, arc.zMax ) )
            {
                consider( entity, sweepCircleVsArc( pos, delta, ball.radius, arc ) );
            }
        } );

    registry.each<OneWayGate>(
        [&]( const ecs::Entity entity, const OneWayGate& gate )
        {
            if( !gate.enabled || !spansOverlapZ( ball.z, ball.radius, gate.zMin, gate.zMax ) )
            {
                return;
            }
            const math::Vec2 allowedDir = math::normalized( gate.allowedDirection );
            if( math::lengthSquared( allowedDir ) <= 1.0e-12F )
            {
                return;
            }
            if( math::dot( vel, allowedDir ) >= 0.0F )
            {
                return;
            }
            if( const auto hit = sweepCircleVsSegment( pos, delta, ball.radius, gate.start, gate.end );
                hit.has_value() && math::dot( hit->normal, allowedDir ) > 0.0F )
            {
                consider( entity, hit );
            }
        } );

    return best;
}

void resolveStaticContact( const BallEntry& entry, const StaticColliderCandidate& candidate,
                           const TablePhysicsConfig& config, const float subDt, ecs::EventQueue& events,
                           std::vector<ContactRecord>* outContacts )
{
    const SweepHit& hit = candidate.hit;
    entry.transform->position += hit.normal * ( hit.penetration + kPositionSlop );

    const float vn = math::dot( entry.velocity->linear, hit.normal );
    if( vn >= 0.0F )
    {
        return;
    }

    const float impactSpeed = -vn;
    const float restitutionThreshold = 2.5F * math::length( config.gravity ) * subDt;
    const float e =
        impactSpeed > restitutionThreshold ? math::clamp( candidate.material.restitution, 0.0F, 1.0F ) : 0.0F;

    const float jNormal = ( 1.0F + e ) * impactSpeed;
    const math::Vec2 tangentVel = entry.velocity->linear - hit.normal * vn;
    if( const float tangentSpeed = math::length( tangentVel );
        tangentSpeed > 1.0e-6F && candidate.material.friction > 0.0F )
    {
        const float frictionDrop = std::min( tangentSpeed, candidate.material.friction * jNormal );
        entry.velocity->linear -= tangentVel / tangentSpeed * frictionDrop;
    }

    entry.velocity->linear += hit.normal * jNormal;
    if( candidate.material.kickImpulse > 0.0F )
    {
        entry.velocity->linear += hit.normal * candidate.material.kickImpulse;
    }
    entry.velocity->linear = clampSpeed( entry.velocity->linear, config.maxBallSpeed );

    if( impactSpeed > kMinEventImpactSpeed )
    {
        events.push( ecs::WallHitEvent{
            .ball = entry.entity, .wall = candidate.entity, .point = hit.point, .impactSpeed = impactSpeed } );
        if( outContacts != nullptr )
        {
            outContacts->push_back( ContactRecord{ .ball = entry.entity,
                                                   .collider = candidate.entity,
                                                   .point = hit.point,
                                                   .normal = hit.normal,
                                                   .impactSpeed = impactSpeed } );
        }
    }
}

void resolveBallPair( const BallEntry& a, const BallEntry& b, const SweepHit& hit, const float maxBallSpeed ) noexcept
{
    const float massA = std::max( 1.0e-4F, a.ball->mass );
    const float massB = std::max( 1.0e-4F, b.ball->mass );
    const float invMassA = 1.0F / massA;
    const float invMassB = 1.0F / massB;
    const float invMassSum = invMassA + invMassB;

    if( hit.penetration > 0.0F )
    {
        const float totalCorr = hit.penetration + kPositionSlop;
        a.transform->position += hit.normal * ( totalCorr * ( invMassA / invMassSum ) );
        b.transform->position -= hit.normal * ( totalCorr * ( invMassB / invMassSum ) );
    }

    const math::Vec2 relVel = a.velocity->linear - b.velocity->linear;
    const float vn = math::dot( relVel, hit.normal );
    if( vn >= 0.0F )
    {
        return;
    }

    const float restitution = math::clamp( std::min( a.material.restitution, b.material.restitution ), 0.0F, 1.0F );
    const float j = -( 1.0F + restitution ) * vn / invMassSum;

    a.velocity->linear = clampSpeed( a.velocity->linear + hit.normal * ( j * invMassA ), maxBallSpeed );
    b.velocity->linear = clampSpeed( b.velocity->linear - hit.normal * ( j * invMassB ), maxBallSpeed );
}

void stepPhysicsImpl( ecs::StepContext& ctx, const TablePhysicsConfig& config, std::vector<ContactRecord>* outContacts )
{
    if( ctx.dt <= 0.0F || !std::isfinite( ctx.dt ) )
    {
        return;
    }

    std::vector<BallEntry> balls;
    ctx.registry.each<Transform2D, Velocity2D, Ball>(
        [&]( const ecs::Entity entity, Transform2D& tf, Velocity2D& vel, Ball& ball )
        {
            if( !ball.active || ball.captured )
            {
                return;
            }
            BallEntry entry{ .entity = entity,
                             .transform = &tf,
                             .velocity = &vel,
                             .ball = &ball,
                             .material =
                                 PhysicsMaterial{ .restitution = 1.0F, .friction = 0.0F, .kickImpulse = 0.0F } };
            if( const auto* mat = ctx.registry.tryGet<PhysicsMaterial>( entity ) )
            {
                entry.material = *mat;
            }
            balls.push_back( entry );
        } );

    if( balls.empty() )
    {
        return;
    }

    const std::uint32_t substeps = std::max( 1U, config.substeps );
    const float subDt = ctx.dt / static_cast<float>( substeps );
    const float dragFactor = std::max( 0.0F, 1.0F - std::max( 0.0F, config.rollingDrag ) * subDt );

    for( std::uint32_t step = 0U; step < substeps; ++step )
    {
        // Integrate external forces, ramp traversal, vertical Z gravity, and record start positions.
        std::vector<math::Vec2> startPositions( balls.size() );
        for( std::size_t i = 0; i < balls.size(); ++i )
        {
            BallEntry& entry = balls[i];
            startPositions[i] = entry.transform->position;

            // Ramp attachment check when ball is not currently riding a ramp.
            if( entry.ball->activeRamp.isNull() )
            {
                ecs::Entity bestRamp = ecs::kNullEntity;
                float bestDistSq = 0.0F;
                ctx.registry.each<RampSurface>(
                    [&]( const ecs::Entity rampEntity, const RampSurface& ramp )
                    {
                        if( !ramp.enabled || ramp.points.size() < 2U )
                        {
                            return;
                        }
                        const auto proj = projectOntoRamp( entry.transform->position, ramp );
                        if( !proj.has_value() )
                        {
                            return;
                        }
                        if( const float entryHalfWidth =
                                std::max( 0.0F, 0.5F * ramp.width - entry.ball->radius * 0.25F );
                            proj->distSq > entryHalfWidth * entryHalfWidth )
                        {
                            return;
                        }
                        if( entry.ball->z < proj->rampZ - 8.0F || entry.ball->z > proj->rampZ + ramp.wallHeight )
                        {
                            return;
                        }
                        const std::size_t lastSeg = ramp.points.size() - 2U;
                        const float vAlong = math::dot( entry.velocity->linear, proj->tangentXY );
                        if( proj->segIdx == 0U && proj->t <= 0.0F && vAlong <= 0.0F )
                        {
                            return;
                        }
                        if( proj->segIdx == lastSeg && proj->t >= 1.0F && ( ramp.oneWay || vAlong >= 0.0F ) )
                        {
                            return;
                        }
                        if( ramp.oneWay && proj->segIdx == lastSeg && proj->t >= 0.85F && vAlong < 0.0F )
                        {
                            return;
                        }
                        if( bestRamp.isNull() || proj->distSq < bestDistSq )
                        {
                            bestRamp = rampEntity;
                            bestDistSq = proj->distSq;
                        }
                    } );
                entry.ball->activeRamp = bestRamp;
            }

            // Ramp traversal or free/deck vertical Z integration.
            bool onRamp = false;
            if( !entry.ball->activeRamp.isNull() )
            {
                if( const auto* ramp = ctx.registry.tryGet<RampSurface>( entry.ball->activeRamp );
                    ramp == nullptr || !ramp->enabled || ramp->points.size() < 2U )
                {
                    entry.ball->activeRamp = ecs::kNullEntity;
                }
                else
                {
                    if( const auto proj = projectOntoRamp( entry.transform->position, *ramp ); !proj.has_value() )
                    {
                        entry.ball->activeRamp = ecs::kNullEntity;
                    }
                    else
                    {
                        const std::size_t lastSeg = ramp->points.size() - 2U;
                        const float vAlong = math::dot( entry.velocity->linear, proj->tangentXY );
                        const float dist = std::sqrt( proj->distSq );
                        const bool pastStart = proj->segIdx == 0U && proj->t <= 0.0F && vAlong < 0.0F;
                        const bool pastEnd = proj->segIdx == lastSeg && proj->t >= 1.0F && vAlong > 0.0F;
                        if( const bool outsideWidth = dist > 0.5F * ramp->width + entry.ball->radius;
                            pastStart || pastEnd || outsideWidth )
                        {
                            entry.ball->activeRamp = ecs::kNullEntity;
                        }
                        else
                        {
                            onRamp = true;
                            if( const float maxLat = std::max( 0.0F, 0.5F * ramp->width - entry.ball->radius );
                                dist > maxLat && dist > 1.0e-5F )
                            {
                                const math::Vec2 railNormal = ( entry.transform->position - proj->closestXY ) / dist;
                                entry.transform->position = proj->closestXY + railNormal * maxLat;
                                if( const float vOut = math::dot( entry.velocity->linear, railNormal ); vOut > 0.0F )
                                {
                                    const float rBounce = 1.0F + math::clamp( ramp->restitution, 0.0F, 1.0F );
                                    entry.velocity->linear -= railNormal * ( rBounce * vOut );
                                }
                            }

                            const float slopeDenom = 1.0F + proj->dzOverDs * proj->dzOverDs;
                            const float aSlope = config.gravityZ * ( proj->dzOverDs / slopeDenom );
                            entry.velocity->linear += ( config.gravity + proj->tangentXY * aSlope ) * subDt;
                            const float rampDrag =
                                std::max( 0.0F, 1.0F - std::max( 0.0F, config.rollingDrag + ramp->friction ) * subDt );
                            entry.velocity->linear *= rampDrag;
                            entry.velocity->linear = clampSpeed( entry.velocity->linear, config.maxBallSpeed );

                            entry.ball->z = proj->rampZ;
                            entry.ball->vz = math::dot( entry.velocity->linear, proj->tangentXY ) * proj->dzOverDs;
                        }
                    }
                }
            }

            if( !onRamp )
            {
                entry.velocity->linear += config.gravity * subDt;
                entry.velocity->linear *= dragFactor;
                entry.velocity->linear = clampSpeed( entry.velocity->linear, config.maxBallSpeed );

                const float prevZ = entry.ball->z;
                entry.ball->vz += config.gravityZ * subDt;
                entry.ball->z += entry.ball->vz * subDt;

                ctx.registry.each<UpperDeckSurface>(
                    [&]( ecs::Entity, const UpperDeckSurface& deck )
                    {
                        if( !deck.enabled || !deck.bounds.contains( entry.transform->position ) )
                        {
                            return;
                        }
                        if( prevZ >= deck.z - 2.0F && entry.ball->z <= deck.z )
                        {
                            entry.ball->z = deck.z;
                            entry.ball->vz = resolveFloorBounce( entry.ball->vz, config.floorRestitution );
                        }
                    } );

                if( entry.ball->z <= 0.0F )
                {
                    entry.ball->z = 0.0F;
                    entry.ball->vz = resolveFloorBounce( entry.ball->vz, config.floorRestitution );
                }
            }
        }

        // Resolve static collider CCD for each ball (Z-filtered).
        for( auto& entry : balls )
        {
            float remaining = 1.0F;
            for( int iter = 0; iter < kMaxBouncesPerSubstep && remaining > 1.0e-5F; ++iter )
            {
                const math::Vec2 delta = entry.velocity->linear * ( subDt * remaining );
                const auto hit = findEarliestStaticHit( ctx.registry, entry.transform->position, delta,
                                                        entry.velocity->linear, *entry.ball );
                if( !hit.has_value() )
                {
                    entry.transform->position += delta;
                    break;
                }
                entry.transform->position += delta * hit->hit.toi;
                resolveStaticContact( entry, *hit, config, subDt, ctx.events, outContacts );
                remaining *= 1.0F - hit->hit.toi;
            }
        }

        // Resolve 3D ball-to-ball CCD and overlaps using start -> end displacements across the substep.
        for( std::size_t i = 0; i < balls.size(); ++i )
        {
            for( std::size_t j = i + 1U; j < balls.size(); ++j )
            {
                const float centerZA = balls[i].ball->z + balls[i].ball->radius;
                const float centerZB = balls[j].ball->z + balls[j].ball->radius;
                const float combinedR = balls[i].ball->radius + balls[j].ball->radius;
                if( std::abs( centerZA - centerZB ) >= combinedR )
                {
                    continue;
                }
                const math::Vec2 posA0 = startPositions[i];
                const math::Vec2 posB0 = startPositions[j];
                const math::Vec2 deltaA = balls[i].transform->position - posA0;
                const math::Vec2 deltaB = balls[j].transform->position - posB0;
                const auto hit = sweepCircleVsMovingCircle( posA0, deltaA, balls[i].ball->radius, posB0, deltaB,
                                                            balls[j].ball->radius );
                if( !hit.has_value() )
                {
                    continue;
                }
                if( hit->toi > 0.0F )
                {
                    balls[i].transform->position = posA0 + deltaA * hit->toi;
                    balls[j].transform->position = posB0 + deltaB * hit->toi;
                    resolveBallPair( balls[i], balls[j], *hit, config.maxBallSpeed );
                    const float rem = 1.0F - hit->toi;
                    balls[i].transform->position += balls[i].velocity->linear * ( subDt * rem );
                    balls[j].transform->position += balls[j].velocity->linear * ( subDt * rem );
                }
                else
                {
                    SweepHit currentHit = *hit;
                    const math::Vec2 diff = balls[i].transform->position - balls[j].transform->position;
                    if( const float dist = math::length( diff ); dist < combinedR )
                    {
                        currentHit.normal = dist > 1.0e-6F ? diff / dist : hit->normal;
                        currentHit.penetration = combinedR - dist;
                    }
                    else
                    {
                        currentHit.penetration = 0.0F;
                    }
                    resolveBallPair( balls[i], balls[j], currentHit, config.maxBallSpeed );
                }
            }
        }
    }
}

} // namespace

void applyNudges( const ecs::StepContext& ctx, const TablePhysicsConfig& config, NudgeState& nudgeState )
{
    if( ctx.dt > 0.0F && std::isfinite( ctx.dt ) && config.nudgeDecayPerSec > 0.0F )
    {
        nudgeState.tiltHeat = std::max( 0.0F, nudgeState.tiltHeat - config.nudgeDecayPerSec * ctx.dt );
    }

    const bool leftEdge = ctx.input.nudgeLeft && !nudgeState.prevNudgeLeft;
    const bool rightEdge = ctx.input.nudgeRight && !nudgeState.prevNudgeRight;
    const bool upEdge = ctx.input.nudgeUp && !nudgeState.prevNudgeUp;

    nudgeState.prevNudgeLeft = ctx.input.nudgeLeft;
    nudgeState.prevNudgeRight = ctx.input.nudgeRight;
    nudgeState.prevNudgeUp = ctx.input.nudgeUp;

    if( nudgeState.tilted )
    {
        return;
    }

    math::Vec2 impulseDir{};
    if( leftEdge )
    {
        impulseDir.x -= 1.0F;
    }
    if( rightEdge )
    {
        impulseDir.x += 1.0F;
    }
    if( upEdge )
    {
        impulseDir.y -= 1.0F;
    }

    if( const bool triggered = leftEdge || rightEdge || upEdge; !triggered )
    {
        return;
    }

    if( const math::Vec2 impulse = math::normalized( impulseDir ) * config.nudgeImpulse;
        math::lengthSquared( impulse ) > 0.0F )
    {
        ctx.registry.each<Velocity2D, Ball>(
            [&]( ecs::Entity, Velocity2D& vel, const Ball& ball )
            {
                if( ball.active && !ball.captured )
                {
                    vel.linear = clampSpeed( vel.linear + impulse, config.maxBallSpeed );
                }
            } );
    }

    nudgeState.tiltHeat += config.nudgeTiltStep;
    if( nudgeState.tiltHeat >= config.tiltLockoutThreshold )
    {
        nudgeState.tilted = true;
        ctx.events.push( ecs::TiltEvent{ true } );
    }
    else if( nudgeState.tiltHeat >= config.tiltWarningThreshold )
    {
        ++nudgeState.warningsIssued;
        ctx.events.push( ecs::TiltEvent{ false } );
    }
}

void stepPhysics( ecs::StepContext& ctx, const TablePhysicsConfig& config )
{
    stepPhysicsImpl( ctx, config, nullptr );
}

void stepPhysics( ecs::StepContext& ctx, const TablePhysicsConfig& config, std::vector<ContactRecord>& outContacts )
{
    stepPhysicsImpl( ctx, config, &outContacts );
}

} // namespace pck::core::physics
