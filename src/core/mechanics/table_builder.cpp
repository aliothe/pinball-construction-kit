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
    const math::Vec2 dir{ std::cos( flipper.currentAngleRad ), std::sin( flipper.currentAngleRad ) };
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
        .gravity = { 0.0F, table.playfield.gravity },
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
    handle.ballSpawnPosition = math::Vec2{ table.plunger.position.x, spawnY };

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
    for( const auto& arc : table.arcWalls )
    {
        const ecs::Entity entity = registry.createEntity();
        registry.emplace<physics::ArcCollider>( entity, arc.center, arc.radius, arc.startAngle, arc.endAngle, true,
                                              arc.z, arc.z + arc.height );
        registry.emplace<physics::PhysicsMaterial>( entity, arc.restitution, arc.friction, 0.0F );
        registry.emplace<physics::ColliderTag>( entity, arc.id, std::string{} );
        handle.arcWallEntities.push_back( entity );
    }

    // One-way gates.
    for( const auto& gate : table.oneWayGates )
    {
        const ecs::Entity entity = registry.createEntity();
        registry.emplace<physics::OneWayGate>( entity, gate.start, gate.end, gate.allowedDirection, true, gate.z,
                                             gate.z + gate.height );
        registry.emplace<physics::PhysicsMaterial>( entity, 0.35F, 0.05F, 0.0F );
        registry.emplace<physics::ColliderTag>( entity, gate.id, std::string{} );
        handle.gateEntities.push_back( entity );
    }

    // Flippers.
    for( const auto& def : table.flippers )
    {
        const ecs::Entity entity = registry.createEntity();
        Flipper flipper{
            .id = def.id,
            .side = def.side,
            .pivot = def.pivot,
            .length = def.length,
            .baseRadius = def.baseRadius,
            .tipRadius = def.tipRadius,
            .restAngleRad = def.restAngleRad,
            .activeAngleRad = def.activeAngleRad,
            .angularSpeedRadPerSec = def.angularSpeedRadPerSec,
            .currentAngleRad = def.restAngleRad,
            .prevAngleRad = def.restAngleRad,
            .angularVelocityRadPerSec = 0.0F,
            .restitution = def.restitution,
            .inputEnabled = true,
            .z = def.z,
            .height = def.height,
        };
        auto cap = makeFlipperCapsule( flipper );
        cap.zMin = def.z;
        cap.zMax = def.z + def.height;
        registry.emplace<physics::CapsuleCollider>( entity, cap );
        registry.emplace<physics::PhysicsMaterial>( entity, def.restitution, 0.05F, 0.0F );
        registry.emplace<physics::ColliderTag>( entity, def.id, std::string{ "flipper_up" } );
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
            entity, math::Vec2{ plunger.laneRect.min.x, restTopY }, math::Vec2{ plunger.laneRect.max.x, restTopY },
            true, table.plunger.z, table.plunger.z + table.plunger.zHeight );
        registry.emplace<physics::PhysicsMaterial>( entity, 0.1F, 0.2F, 0.0F );
        registry.emplace<physics::ColliderTag>( entity, table.plunger.id, std::string{ "plunger_launch" } );
        registry.emplace<Plunger>( entity, std::move( plunger ) );
        handle.plungerEntity = entity;
    }

    // Pop bumpers.
    for( const auto& def : table.bumpers )
    {
        const ecs::Entity entity = registry.createEntity();
        registry.emplace<physics::CircleCollider>( entity, def.position, def.radius, true, def.z, def.z + def.height );
        registry.emplace<physics::PhysicsMaterial>( entity, 0.85F, 0.02F, 0.0F );
        registry.emplace<physics::ColliderTag>( entity, def.id, def.soundKey );
        registry.emplace<PopBumper>( entity, PopBumper{
                                                 .id = def.id,
                                                 .position = def.position,
                                                 .radius = def.radius,
                                                 .kickImpulse = def.kickImpulse,
                                                 .points = def.points,
                                                 .soundKey = def.soundKey,
                                                 .lampTag = def.lampTag,
                                                 .z = def.z,
                                                 .height = def.height,
                                             } );
        handle.bumperEntities.push_back( entity );
    }

    // Slingshots (parent entity + 3 edge SegmentCollider entities).
    for( const auto& def : table.slingshots )
    {
        const ecs::Entity parent = registry.createEntity();
        registry.emplace<Slingshot>( parent, Slingshot{
                                                 .id = def.id,
                                                 .a = def.a,
                                                 .b = def.b,
                                                 .c = def.c,
                                                 .activeEdge = static_cast<std::uint32_t>( def.activeEdge ),
                                                 .kickImpulse = def.kickImpulse,
                                                 .points = def.points,
                                                 .soundKey = def.soundKey,
                                                 .lampTag = def.lampTag,
                                                 .z = def.z,
                                                 .height = def.height,
                                             } );
        handle.slingshotEntities.push_back( parent );

        const std::array<std::pair<math::Vec2, math::Vec2>, 3> edges{
            std::pair{ def.a, def.b },
            std::pair{ def.b, def.c },
            std::pair{ def.c, def.a },
        };
        for( std::uint32_t edgeIdx = 0U; edgeIdx < 3U; ++edgeIdx )
        {
            const bool isActive = ( edgeIdx == static_cast<std::uint32_t>( def.activeEdge ) );
            const ecs::Entity edgeEntity = registry.createEntity();
            registry.emplace<physics::SegmentCollider>( edgeEntity, edges[edgeIdx].first, edges[edgeIdx].second, true,
                                                        def.z, def.z + def.height );
            registry.emplace<physics::PhysicsMaterial>( edgeEntity, isActive ? 0.65F : 0.4F, 0.05F, 0.0F );
            registry.emplace<physics::ColliderTag>( edgeEntity, def.id, def.soundKey );
            registry.emplace<SlingshotEdge>( edgeEntity, parent, edgeIdx, isActive );
            handle.slingshotEdgeEntities.push_back( edgeEntity );
        }
    }

    // Targets + Drop target banks.
    std::map<std::string, std::vector<ecs::Entity>> dropBanks;
    for( const auto& def : table.targets )
    {
        const ecs::Entity entity = registry.createEntity();
        registry.emplace<physics::SegmentCollider>( entity, def.start, def.end, true, def.z, def.z + def.height );
        registry.emplace<physics::PhysicsMaterial>( entity, 0.45F, 0.05F, 0.0F );
        registry.emplace<physics::ColliderTag>( entity, def.id, def.soundKey );
        registry.emplace<Target>( entity, Target{
                                              .id = def.id,
                                              .start = def.start,
                                              .end = def.end,
                                              .kind = def.kind,
                                              .bankId = def.bankId,
                                              .points = def.points,
                                              .soundKey = def.soundKey,
                                              .lampTag = def.lampTag,
                                              .z = def.z,
                                              .height = def.height,
                                          } );
        handle.targetEntities.push_back( entity );
        if( def.kind == table::TargetKind::Drop && !def.bankId.empty() )
        {
            dropBanks[def.bankId].push_back( entity );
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
    for( const auto& def : table.rollovers )
    {
        const ecs::Entity entity = registry.createEntity();
        registry.emplace<RolloverSwitch>( entity, RolloverSwitch{
                                                      .id = def.id,
                                                      .position = def.position,
                                                      .radius = def.radius,
                                                      .points = def.points,
                                                      .tag = def.tag,
                                                      .soundKey = def.soundKey,
                                                      .lampTag = def.lampTag,
                                                      .z = def.z,
                                                      .height = def.height,
                                                  } );
        handle.rolloverEntities.push_back( entity );
    }

    // Spinners.
    for( const auto& def : table.spinners )
    {
        const ecs::Entity entity = registry.createEntity();
        registry.emplace<Spinner>( entity, Spinner{
                                               .id = def.id,
                                               .center = def.center,
                                               .width = def.width,
                                               .angleRad = def.angleRad,
                                               .pointsPerSpin = def.pointsPerSpin,
                                               .soundKey = def.soundKey,
                                               .z = def.z,
                                               .height = def.height,
                                           } );
        handle.spinnerEntities.push_back( entity );
    }

    // Kickout saucers.
    for( const auto& def : table.saucers )
    {
        const ecs::Entity entity = registry.createEntity();
        registry.emplace<KickoutSaucer>( entity, KickoutSaucer{
                                                     .id = def.id,
                                                     .position = def.position,
                                                     .radius = def.radius,
                                                     .holdSeconds = def.holdSeconds,
                                                     .ejectVelocity = def.ejectVelocity,
                                                     .points = def.points,
                                                     .soundKey = def.soundKey,
                                                     .lampTag = def.lampTag,
                                                     .z = def.z,
                                                     .height = def.height,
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
    for( const auto& def : table.lamps )
    {
        const ecs::Entity entity = registry.createEntity();
        const float initialIntensity = def.initialMode == table::LampMode::Off ? 0.0F : 1.0F;
        registry.emplace<Lamp>( entity, Lamp{
                                            .id = def.id,
                                            .position = def.position,
                                            .radius = def.radius,
                                            .color = formatColorHex( def.color ),
                                            .groupTag = def.groupTag,
                                            .mode = def.initialMode,
                                            .intensity = initialIntensity,
                                            .z = def.z,
                                            .height = def.height,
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
