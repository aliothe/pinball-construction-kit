#include <pck/core/mechanics/table_builder.hpp>

#include <pck/core/physics/components.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <map>

namespace pck::core::mechanics
{

namespace
{

[[nodiscard]] std::string formatColorHex( table::Color c )
{
    if( c.a == 255U )
    {
        return std::format( "#{:02X}{:02X}{:02X}", c.r, c.g, c.b );
    }
    return std::format( "#{:02X}{:02X}{:02X}{:02X}", c.r, c.g, c.b, c.a );
}

[[nodiscard]] physics::CapsuleCollider makeFlipperCapsule( const Flipper& flipper ) noexcept
{
    const math::Vec2 dir{ .x = std::cos( flipper.currentAngleRad ), .y = std::sin( flipper.currentAngleRad ) };
    return physics::CapsuleCollider{
        .start = flipper.pivot,
        .end = flipper.pivot + dir * flipper.length,
        .startRadius = flipper.baseRadius,
        .endRadius = flipper.tipRadius,
        .enabled = true,
    };
}

[[nodiscard]] float plungerRestTopY( const table::PlungerDefinition& plunger ) noexcept
{
    return plunger.position.y - plunger.height * 0.5F;
}

} // namespace

ecs::Entity spawnBall( ecs::Registry& registry, math::Vec2 position, float radius, float mass, math::Vec2 velocity )
{
    const ecs::Entity entity = registry.createEntity();
    registry.emplace<physics::Transform2D>( entity, position, 0.0F );
    registry.emplace<physics::Velocity2D>( entity, velocity, 0.0F );
    registry.emplace<physics::Ball>( entity, radius, mass, true, false );
    registry.emplace<physics::PhysicsMaterial>( entity, 0.95F, 0.02F, 0.0F );
    return entity;
}

TableWorldHandle buildWorldFromTable( const table::TableDefinition& table, ecs::Registry& registry )
{
    TableWorldHandle handle{};
    handle.ballRadius = table.playfield.ballRadius;
    handle.ballMass = table.playfield.ballMass;
    handle.physicsConfig = physics::TablePhysicsConfig{
        .gravity = { .x = 0.0F, .y = table.playfield.gravity },
        .rollingDrag = table.playfield.friction,
        .maxBallSpeed = table.playfield.maxBallSpeed,
        .substeps = 4U,
        .nudgeImpulse = 220.0F,
        .nudgeTiltStep = 1.0F,
        .nudgeDecayPerSec = 0.45F,
        .tiltWarningThreshold = table.playfield.tiltWarningThreshold,
        .tiltLockoutThreshold = table.playfield.tiltLockoutThreshold,
    };

    const float restTopY = plungerRestTopY( table.plunger );
    const float spawnY =
        math::clamp( restTopY - table.playfield.ballRadius - 1.0F,
                     table.plunger.laneRect.min.y + table.playfield.ballRadius + 1.0F,
                     table.plunger.laneRect.max.y - table.playfield.ballRadius );
    handle.ballSpawnPosition = math::Vec2{ .x = table.plunger.position.x, .y = spawnY };

    // Static polyline walls.
    for( const auto& wall : table.walls )
    {
        if( wall.polyline.size() < 2U )
        {
            continue;
        }
        const std::size_t segmentCount = wall.closed && wall.polyline.size() >= 3U ? wall.polyline.size()
                                                                                   : wall.polyline.size() - 1U;
        for( std::size_t i = 0U; i < segmentCount; ++i )
        {
            const math::Vec2 a = wall.polyline[i];
            const math::Vec2 b = wall.polyline[( i + 1U ) % wall.polyline.size()];
            const ecs::Entity entity = registry.createEntity();
            registry.emplace<physics::SegmentCollider>( entity, a, b, true, wall.z, wall.z + wall.height );
            registry.emplace<physics::PhysicsMaterial>( entity, wall.restitution, wall.friction, 0.0F );
            registry.emplace<physics::ColliderTag>( entity, wall.id, std::string{} );
            handle.wallEntities.push_back( entity );
        }
    }

    // Arc walls.
    for( const auto&[id, center, radius, startAngle, endAngle, restitution, friction, z, height] : table.arcWalls )
    {
        const ecs::Entity entity = registry.createEntity();
        registry.emplace<physics::ArcCollider>( entity, center, radius, startAngle, endAngle, true,
                                              z, z + height );
        registry.emplace<physics::PhysicsMaterial>( entity, restitution, friction, 0.0F );
        registry.emplace<physics::ColliderTag>( entity, id, std::string{} );
        handle.arcWallEntities.push_back( entity );
    }

    // One-way gates.
    for( const auto&[id, start, end, allowedDirection, z, height] : table.oneWayGates )
    {
        const ecs::Entity entity = registry.createEntity();
        registry.emplace<physics::OneWayGate>( entity, start, end, allowedDirection, true, z,
                                             z + height );
        registry.emplace<physics::PhysicsMaterial>( entity, 0.35F, 0.05F, 0.0F );
        registry.emplace<physics::ColliderTag>( entity, id, std::string{} );
        handle.gateEntities.push_back( entity );
    }

    // Flippers.
    for( const auto&[id, side, pivot, length, baseRadius, tipRadius, restAngleRad, activeAngleRad, angularSpeedRadPerSec, restitution, z, height] : table.flippers )
    {
        const ecs::Entity entity = registry.createEntity();
        Flipper flipper{
            .id = id,
            .side = side,
            .pivot = pivot,
            .length = length,
            .baseRadius = baseRadius,
            .tipRadius = tipRadius,
            .restAngleRad = restAngleRad,
            .activeAngleRad = activeAngleRad,
            .angularSpeedRadPerSec = angularSpeedRadPerSec,
            .currentAngleRad = restAngleRad,
            .prevAngleRad = restAngleRad,
            .angularVelocityRadPerSec = 0.0F,
            .restitution = restitution,
            .inputEnabled = true,
            .z = z,
            .height = height,
        };
        auto cap = makeFlipperCapsule( flipper );
        cap.zMin = z;
        cap.zMax = z + height;
        registry.emplace<physics::CapsuleCollider>( entity, cap );
        registry.emplace<physics::PhysicsMaterial>( entity, restitution, 0.05F, 0.0F );
        registry.emplace<physics::ColliderTag>( entity, id, std::string{ "flipper_up" } );
        registry.emplace<Flipper>( entity, std::move( flipper ) );
        handle.flipperEntities.push_back( entity );
    }

    // Plunger.
    {
        const ecs::Entity entity = registry.createEntity();
        Plunger plunger{
            .id = table.plunger.id,
            .position = table.plunger.position,
            .width = table.plunger.width,
            .height = table.plunger.height,
            .maxPullDistance = table.plunger.maxPullDistance,
            .maxLaunchSpeed = table.plunger.maxLaunchSpeed,
            .laneRect = table.plunger.laneRect,
            .currentPull = 0.0F,
            .wasReleased = false,
            .z = table.plunger.z,
            .zHeight = table.plunger.zHeight,
        };
        registry.emplace<physics::SegmentCollider>(
            entity, math::Vec2{ .x = plunger.laneRect.min.x, .y = restTopY }, math::Vec2{ .x = plunger.laneRect.max.x, .y = restTopY },
            true, table.plunger.z, table.plunger.z + table.plunger.zHeight );
        registry.emplace<physics::PhysicsMaterial>( entity, 0.1F, 0.2F, 0.0F );
        registry.emplace<physics::ColliderTag>( entity, table.plunger.id, std::string{ "plunger_launch" } );
        registry.emplace<Plunger>( entity, std::move( plunger ) );
        handle.plungerEntity = entity;
    }

    // Pop bumpers.
    for( const auto&[id, position, radius, kickImpulse, points, soundKey, lampTag, z, height] : table.bumpers )
    {
        const ecs::Entity entity = registry.createEntity();
        registry.emplace<physics::CircleCollider>( entity, position, radius, true, z, z + height );
        registry.emplace<physics::PhysicsMaterial>( entity, 0.85F, 0.02F, 0.0F );
        registry.emplace<physics::ColliderTag>( entity, id, soundKey );
        registry.emplace<PopBumper>( entity, PopBumper{
                                                 .id = id,
                                                 .position = position,
                                                 .radius = radius,
                                                 .kickImpulse = kickImpulse,
                                                 .points = points,
                                                 .soundKey = soundKey,
                                                 .lampTag = lampTag,
                                                 .z = z,
                                                 .height = height,
                                             } );
        handle.bumperEntities.push_back( entity );
    }

    // Slingshots (parent entity + 3 edge SegmentCollider entities).
    for( const auto&[id, a, b, c, activeEdge, kickImpulse, points, soundKey, lampTag, z, height] : table.slingshots )
    {
        const ecs::Entity parent = registry.createEntity();
        registry.emplace<Slingshot>( parent, Slingshot{
                                                 .id = id,
                                                 .a = a,
                                                 .b = b,
                                                 .c = c,
                                                 .activeEdge = static_cast<std::uint32_t>( activeEdge ),
                                                 .kickImpulse = kickImpulse,
                                                 .points = points,
                                                 .soundKey = soundKey,
                                                 .lampTag = lampTag,
                                                 .z = z,
                                                 .height = height,
                                             } );
        handle.slingshotEntities.push_back( parent );

        const std::array edges{
            std::pair{ a, b },
            std::pair{ b, c },
            std::pair{ c, a },
        };
        for( std::uint32_t edgeIdx = 0U; edgeIdx < 3U; ++edgeIdx )
        {
            const bool isActive = edgeIdx == static_cast<std::uint32_t>( activeEdge );
            const ecs::Entity edgeEntity = registry.createEntity();
            registry.emplace<physics::SegmentCollider>( edgeEntity, edges[edgeIdx].first, edges[edgeIdx].second, true,
                                                        z, z + height );
            registry.emplace<physics::PhysicsMaterial>( edgeEntity, isActive ? 0.65F : 0.4F, 0.05F, 0.0F );
            registry.emplace<physics::ColliderTag>( edgeEntity, id, soundKey );
            registry.emplace<SlingshotEdge>( edgeEntity, parent, edgeIdx, isActive );
            handle.slingshotEdgeEntities.push_back( edgeEntity );
        }
    }

    // Targets + Drop target banks.
    std::map<std::string, std::vector<ecs::Entity>> dropBanks;
    for( const auto&[id, start, end, kind, bankId, points, soundKey, lampTag, z, height] : table.targets )
    {
        const ecs::Entity entity = registry.createEntity();
        registry.emplace<physics::SegmentCollider>( entity, start, end, true, z, z + height );
        registry.emplace<physics::PhysicsMaterial>( entity, 0.45F, 0.05F, 0.0F );
        registry.emplace<physics::ColliderTag>( entity, id, soundKey );
        registry.emplace<Target>( entity, Target{
                                              .id = id,
                                              .start = start,
                                              .end = end,
                                              .kind = kind,
                                              .bankId = bankId,
                                              .points = points,
                                              .soundKey = soundKey,
                                              .lampTag = lampTag,
                                              .z = z,
                                              .height = height,
                                          } );
        handle.targetEntities.push_back( entity );
        if( kind == table::TargetKind::Drop && !bankId.empty() )
        {
            dropBanks[bankId].push_back( entity );
        }
    }

    for( auto& [bankId, targetList] : dropBanks )
    {
        const ecs::Entity bankEntity = registry.createEntity();
        registry.emplace<DropTargetBank>( bankEntity, DropTargetBank{
                                                          .bankId = bankId,
                                                          .targets = std::move( targetList ),
                                                      } );
        handle.dropBankEntities.push_back( bankEntity );
    }

    // Rollover switches.
    for( const auto&[id, position, radius, points, tag, soundKey, lampTag, z, height] : table.rollovers )
    {
        const ecs::Entity entity = registry.createEntity();
        registry.emplace<RolloverSwitch>( entity, RolloverSwitch{
                                                      .id = id,
                                                      .position = position,
                                                      .radius = radius,
                                                      .points = points,
                                                      .tag = tag,
                                                      .soundKey = soundKey,
                                                      .lampTag = lampTag,
                                                      .z = z,
                                                      .height = height,
                                                  } );
        handle.rolloverEntities.push_back( entity );
    }

    // Spinners.
    for( const auto&[id, center, width, angleRad, pointsPerSpin, soundKey, z, height] : table.spinners )
    {
        const ecs::Entity entity = registry.createEntity();
        registry.emplace<Spinner>( entity, Spinner{
                                               .id = id,
                                               .center = center,
                                               .width = width,
                                               .angleRad = angleRad,
                                               .pointsPerSpin = pointsPerSpin,
                                               .soundKey = soundKey,
                                               .z = z,
                                               .height = height,
                                           } );
        handle.spinnerEntities.push_back( entity );
    }

    // Kickout saucers.
    for( const auto&[id, position, radius, holdSeconds, ejectVelocity, points, soundKey, lampTag, z, height] : table.saucers )
    {
        const ecs::Entity entity = registry.createEntity();
        registry.emplace<KickoutSaucer>( entity, KickoutSaucer{
                                                     .id = id,
                                                     .position = position,
                                                     .radius = radius,
                                                     .holdSeconds = holdSeconds,
                                                     .ejectVelocity = ejectVelocity,
                                                     .points = points,
                                                     .soundKey = soundKey,
                                                     .lampTag = lampTag,
                                                     .z = z,
                                                     .height = height,
                                                 } );
        handle.saucerEntities.push_back( entity );
    }

    // Drain zone.
    {
        const ecs::Entity entity = registry.createEntity();
        registry.emplace<DrainZone>( entity, table.drain.rect, 0.0F, table.playfield.playfieldDepth );
        handle.drainEntity = entity;
    }

    // Lamps.
    for( const auto&[id, position, radius, color, groupTag, initialMode, z, height] : table.lamps )
    {
        const ecs::Entity entity = registry.createEntity();
        const float initialIntensity = initialMode == table::LampMode::Off ? 0.0F : 1.0F;
        registry.emplace<Lamp>( entity, Lamp{
                                            .id = id,
                                            .position = position,
                                            .radius = radius,
                                            .color = formatColorHex( color ),
                                            .groupTag = groupTag,
                                            .mode = initialMode,
                                            .intensity = initialIntensity,
                                            .z = z,
                                            .height = height,
                                        } );
        handle.lampEntities.push_back( entity );
    }

    // Ramps.
    for( const auto& def : table.ramps )
    {
        const ecs::Entity entity = registry.createEntity();
        registry.emplace<physics::RampSurface>( entity, physics::RampSurface{
                                                            .id = def.id,
                                                            .points = def.points,
                                                            .width = def.width,
                                                            .wallHeight = def.wallHeight,
                                                            .restitution = def.restitution,
                                                            .friction = def.friction,
                                                            .oneWay = def.oneWay,
                                                            .enabled = true,
                                                        } );
        registry.emplace<RampSensor>( entity, RampSensor{
                                                  .id = def.id,
                                                  .soundKey = def.soundKey,
                                                  .lampTag = def.lampTag,
                                                  .pointsAwarded = def.pointsAwarded,
                                              } );
        handle.rampEntities.push_back( entity );
    }

    // Upper playfields.
    for( const auto& def : table.upperPlayfields )
    {
        const ecs::Entity entity = registry.createEntity();
        registry.emplace<physics::UpperDeckSurface>( entity, physics::UpperDeckSurface{
                                                                 .id = def.id,
                                                                 .bounds = def.bounds,
                                                                 .z = def.z,
                                                                 .thickness = def.thickness,
                                                                 .enabled = true,
                                                             } );
        handle.upperPlayfieldEntities.push_back( entity );
    }

    return handle;
}

} // namespace pck::core::mechanics
