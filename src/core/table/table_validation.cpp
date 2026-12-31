#include <pck/core/table/table_serialization.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <set>
#include <string>
#include <string_view>

namespace pck::core::table
{

namespace
{

constexpr float kMinTriangleAreaTwice = 1.0e-3F;
constexpr float kMinSegmentLengthSq = 1.0e-6F;

[[nodiscard]] bool isFinite( const float v ) noexcept
{
    return std::isfinite( v );
}

[[nodiscard]] bool isFinite( const math::Vec2 v ) noexcept
{
    return isFinite( v.x ) && isFinite( v.y );
}

[[nodiscard]] bool isFinite( const math::Vec3 v ) noexcept
{
    return isFinite( v.x ) && isFinite( v.y ) && isFinite( v.z );
}

[[nodiscard]] bool isBlank( std::string_view text ) noexcept
{
    return std::ranges::all_of( text, []( const unsigned char ch )
                                { return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n'; } );
}

[[nodiscard]] bool isInsideBounds( const math::Vec2 p, const PlayfieldConfig& pf ) noexcept
{
    return isFinite( p ) && p.x >= 0.0F && p.x <= pf.width && p.y >= 0.0F && p.y <= pf.height;
}

[[nodiscard]] bool isInsideBounds( const math::Rect& r, const PlayfieldConfig& pf ) noexcept
{
    return isInsideBounds( r.min, pf ) && isInsideBounds( r.max, pf );
}

void addIssue( std::vector<ValidationIssue>& issues, std::string path, std::string message )
{
    issues.push_back( ValidationIssue{ .path = std::move( path ), .message = std::move( message ) } );
}

void checkPositiveFinite( std::vector<ValidationIssue>& issues, const float value, std::string path,
                          std::string_view label )
{
    if( !isFinite( value ) || value <= 0.0F )
    {
        addIssue( issues, std::move( path ), std::format( "{} must be finite and > 0", label ) );
    }
}

void checkNonNegativeFinite( std::vector<ValidationIssue>& issues, const float value, std::string path,
                             std::string_view label )
{
    if( !isFinite( value ) || value < 0.0F )
    {
        addIssue( issues, std::move( path ), std::format( "{} must be finite and >= 0", label ) );
    }
}

void checkUnitInterval( std::vector<ValidationIssue>& issues, const float value, std::string path,
                        std::string_view label )
{
    if( !isFinite( value ) || value < 0.0F || value > 1.0F )
    {
        addIssue( issues, std::move( path ), std::format( "{} must be in [0, 1]", label ) );
    }
}

void checkNonEmptyId( std::vector<ValidationIssue>& issues, std::set<std::string, std::less<>>& seenIds,
                      std::string_view id, std::string path )
{
    if( isBlank( id ) )
    {
        addIssue( issues, std::move( path ), "id must be non-empty" );
        return;
    }
    if( !seenIds.emplace( id ).second )
    {
        addIssue( issues, std::move( path ), std::format( "duplicate id '{}'", id ) );
    }
}

void checkElevation( std::vector<ValidationIssue>& issues, const float z, const float height,
                     const std::string& basePath )
{
    checkNonNegativeFinite( issues, z, basePath + ".z", "z" );
    checkPositiveFinite( issues, height, basePath + ".height", "height" );
}

void checkPointInPlayfield( std::vector<ValidationIssue>& issues, math::Vec2 pt, const PlayfieldConfig& pf,
                            const bool validPf, std::string path )
{
    if( !isFinite( pt ) )
    {
        addIssue( issues, std::move( path ), "point coordinates must be finite" );
        return;
    }
    if( validPf && !isInsideBounds( pt, pf ) )
    {
        addIssue( issues, std::move( path ),
                  std::format( "point ({}, {}) is outside playfield bounds [0, {}] x [0, {}]", pt.x, pt.y, pf.width,
                               pf.height ) );
    }
}

void checkCircleInPlayfield( std::vector<ValidationIssue>& issues, math::Vec2 center, float radius,
                             const PlayfieldConfig& pf, const bool validPf, const std::string& basePath )
{
    checkPointInPlayfield( issues, center, pf, validPf, basePath + ".position" );
    checkPositiveFinite( issues, radius, basePath + ".radius", "radius" );
    if( validPf && isFinite( center ) && isFinite( radius ) && radius > 0.0F )
    {
        if( center.x - radius < 0.0F || center.x + radius > pf.width || center.y - radius < 0.0F ||
            center.y + radius > pf.height )
        {
            addIssue( issues, basePath + ".position",
                      std::format( "circle at ({}, {}) with radius {} extends outside playfield bounds", center.x,
                                   center.y, radius ) );
        }
    }
}

} // namespace

std::expected<void, std::vector<ValidationIssue>> validateTableDefinition( const TableDefinition& table )
{
    std::vector<ValidationIssue> issues;

    if( table.schemaVersion < kMinSchemaVersion || table.schemaVersion > kCurrentSchemaVersion )
    {
        addIssue( issues, "schemaVersion",
                  std::format( "unsupported schemaVersion {}; expected [{}, {}]", table.schemaVersion,
                               kMinSchemaVersion, kCurrentSchemaVersion ) );
    }
    if( isBlank( table.id ) )
    {
        addIssue( issues, "id", "table id must be non-empty" );
    }
    if( isBlank( table.name ) )
    {
        addIssue( issues, "name", "table name must be non-empty" );
    }

    const auto& pf = table.playfield;
    checkPositiveFinite( issues, pf.width, "playfield.width", "playfield width" );
    checkPositiveFinite( issues, pf.height, "playfield.height", "playfield height" );
    checkPositiveFinite( issues, pf.gravity, "playfield.gravity", "gravity" );
    checkNonNegativeFinite( issues, pf.friction, "playfield.friction", "friction" );
    checkPositiveFinite( issues, pf.ballRadius, "playfield.ballRadius", "ballRadius" );
    checkPositiveFinite( issues, pf.ballMass, "playfield.ballMass", "ballMass" );
    checkPositiveFinite( issues, pf.maxBallSpeed, "playfield.maxBallSpeed", "maxBallSpeed" );
    checkPositiveFinite( issues, pf.tiltWarningThreshold, "playfield.tiltWarningThreshold", "tiltWarningThreshold" );
    checkPositiveFinite( issues, pf.tiltLockoutThreshold, "playfield.tiltLockoutThreshold", "tiltLockoutThreshold" );
    if( isFinite( pf.tiltWarningThreshold ) && isFinite( pf.tiltLockoutThreshold ) &&
        pf.tiltLockoutThreshold < pf.tiltWarningThreshold )
    {
        addIssue( issues, "playfield.tiltLockoutThreshold", "tiltLockoutThreshold must be >= tiltWarningThreshold" );
    }
    if( pf.ballsPerGame == 0U )
    {
        addIssue( issues, "playfield.ballsPerGame", "ballsPerGame must be >= 1" );
    }
    checkNonNegativeFinite( issues, pf.ballSaveSeconds, "playfield.ballSaveSeconds", "ballSaveSeconds" );
    checkPositiveFinite( issues, pf.playfieldDepth, "playfield.playfieldDepth", "playfieldDepth" );
    if( !isFinite( pf.defaultCamera.pitchDeg ) || pf.defaultCamera.pitchDeg < 0.0F ||
        pf.defaultCamera.pitchDeg > 89.0F )
    {
        addIssue( issues, "playfield.defaultCamera.pitchDeg", "pitchDeg must be finite and in [0, 89]" );
    }
    if( !isFinite( pf.defaultCamera.yawDeg ) )
    {
        addIssue( issues, "playfield.defaultCamera.yawDeg", "yawDeg must be finite" );
    }
    checkPositiveFinite( issues, pf.defaultCamera.distance, "playfield.defaultCamera.distance", "distance" );
    if( !isFinite( pf.defaultCamera.fovDeg ) || pf.defaultCamera.fovDeg < 15.0F || pf.defaultCamera.fovDeg > 110.0F )
    {
        addIssue( issues, "playfield.defaultCamera.fovDeg", "fovDeg must be finite and in [15, 110]" );
    }

    const bool validPf = isFinite( pf.width ) && pf.width > 0.0F && isFinite( pf.height ) && pf.height > 0.0F;
    if( validPf && isFinite( pf.ballRadius ) && pf.ballRadius > 0.0F &&
        2.0F * pf.ballRadius >= std::min( pf.width, pf.height ) )
    {
        addIssue( issues, "playfield.ballRadius", "ball diameter must be smaller than playfield dimensions" );
    }

    // Drain zone
    if( const auto& drainRect = table.drain.rect; !isFinite( drainRect.min ) || !isFinite( drainRect.max ) )
    {
        addIssue( issues, "drain.rect", "drain rect coordinates must be finite" );
    }
    else if( drainRect.width() <= 0.0F || drainRect.height() <= 0.0F )
    {
        addIssue( issues, "drain.rect", "drain rect must have positive width and height" );
    }
    else if( validPf && !isInsideBounds( drainRect, pf ) )
    {
        addIssue( issues, "drain.rect", "drain rect extends outside playfield bounds" );
    }

    // Plunger / shooter lane
    {
        const auto& [id, position, width, height, maxPullDistance, maxLaunchSpeed, laneRect, z, zHeight] =
            table.plunger;
        if( isBlank( id ) )
        {
            addIssue( issues, "plunger.id", "plunger id must be non-empty" );
        }
        checkPointInPlayfield( issues, position, pf, validPf, "plunger.position" );
        checkPositiveFinite( issues, width, "plunger.width", "plunger width" );
        checkPositiveFinite( issues, height, "plunger.height", "plunger height" );
        checkPositiveFinite( issues, maxPullDistance, "plunger.maxPullDistance", "maxPullDistance" );
        checkPositiveFinite( issues, maxLaunchSpeed, "plunger.maxLaunchSpeed", "maxLaunchSpeed" );
        checkNonNegativeFinite( issues, z, "plunger.z", "z" );
        checkPositiveFinite( issues, zHeight, "plunger.zHeight", "zHeight" );
        if( !isFinite( laneRect.min ) || !isFinite( laneRect.max ) )
        {
            addIssue( issues, "plunger.laneRect", "plunger laneRect coordinates must be finite" );
        }
        else if( laneRect.width() <= 0.0F || laneRect.height() <= 0.0F )
        {
            addIssue( issues, "plunger.laneRect", "plunger laneRect must have positive width and height" );
        }
        else
        {
            if( validPf && !isInsideBounds( laneRect, pf ) )
            {
                addIssue( issues, "plunger.laneRect", "plunger laneRect extends outside playfield bounds" );
            }
            if( isFinite( pf.ballRadius ) && pf.ballRadius > 0.0F && laneRect.width() < 2.0F * pf.ballRadius )
            {
                addIssue( issues, "plunger.laneRect", "plunger laneRect width must accommodate ball diameter" );
            }
        }

        // Walls
        if( table.walls.empty() )
        {
            addIssue( issues, "walls", "table must define at least one wall" );
        }
        std::set<std::string, std::less<>> wallIds;
        for( std::size_t i = 0; i < table.walls.size(); ++i )
        {
            const auto& wall = table.walls[i];
            const std::string base = std::format( "walls[{}]", i );
            checkNonEmptyId( issues, wallIds, wall.id, base + ".id" );
            if( const std::size_t minPoints = wall.closed ? 3U : 2U; wall.polyline.size() < minPoints )
            {
                addIssue( issues, base + ".polyline",
                          std::format( "wall polyline requires at least {} points", minPoints ) );
            }
            for( std::size_t j = 0; j < wall.polyline.size(); ++j )
            {
                checkPointInPlayfield( issues, wall.polyline[j], pf, validPf,
                                       std::format( "{}.polyline[{}]", base, j ) );
            }
            checkUnitInterval( issues, wall.restitution, base + ".restitution", "restitution" );
            checkNonNegativeFinite( issues, wall.friction, base + ".friction", "friction" );
            checkElevation( issues, wall.z, wall.height, base );
        }
    }
    // Arc walls
    std::set<std::string, std::less<>> arcIds;
    for( std::size_t i = 0; i < table.arcWalls.size(); ++i )
    {
        const auto& [id, center, radius, startAngle, endAngle, restitution, friction, z, height] = table.arcWalls[i];
        const std::string base = std::format( "arcWalls[{}]", i );
        checkNonEmptyId( issues, arcIds, id, base + ".id" );
        if( !isFinite( center ) )
        {
            addIssue( issues, base + ".center", "arc center must be finite" );
        }
        checkPositiveFinite( issues, radius, base + ".radius", "radius" );
        if( !isFinite( startAngle ) || !isFinite( endAngle ) || startAngle == endAngle )
        {
            addIssue( issues, base + ".startAngle", "arc startAngle and endAngle must be finite and distinct" );
        }
        else if( validPf && isFinite( center ) && isFinite( radius ) && radius > 0.0F )
        {
            const auto pointAt = [&]( const float angle ) noexcept -> math::Vec2
            { return { .x = center.x + std::cos( angle ) * radius, .y = center.y + std::sin( angle ) * radius }; };
            bool outOfBounds =
                !isInsideBounds( pointAt( startAngle ), pf ) || !isInsideBounds( pointAt( endAngle ), pf );
            if( !outOfBounds )
            {
                const float lo = std::min( startAngle, endAngle );
                const float hi = std::max( startAngle, endAngle );
                constexpr float kTwoPi = 2.0F * math::kPi;
                constexpr std::array kCardinalAngles{ 0.0F, 0.5F * math::kPi, math::kPi, 1.5F * math::kPi };
                for( const float cardinal : kCardinalAngles )
                {
                    const float k = std::ceil( ( lo - cardinal ) / kTwoPi );
                    if( const float theta = cardinal + k * kTwoPi;
                        theta <= hi && !isInsideBounds( pointAt( theta ), pf ) )
                    {
                        outOfBounds = true;
                        break;
                    }
                }
            }
            if( outOfBounds )
            {
                addIssue( issues, base, "arc wall extends outside playfield bounds" );
            }
        }
        checkUnitInterval( issues, restitution, base + ".restitution", "restitution" );
        checkNonNegativeFinite( issues, friction, base + ".friction", "friction" );
        checkElevation( issues, z, height, base );
    }

    // One-way gates
    std::set<std::string, std::less<>> gateIds;
    for( std::size_t i = 0; i < table.oneWayGates.size(); ++i )
    {
        const auto& [id, start, end, allowedDirection, z, height] = table.oneWayGates[i];
        const std::string base = std::format( "oneWayGates[{}]", i );
        checkNonEmptyId( issues, gateIds, id, base + ".id" );
        checkPointInPlayfield( issues, start, pf, validPf, base + ".start" );
        checkPointInPlayfield( issues, end, pf, validPf, base + ".end" );
        if( isFinite( start ) && isFinite( end ) && math::distanceSquared( start, end ) <= kMinSegmentLengthSq )
        {
            addIssue( issues, base + ".end", "one-way gate start and end must be distinct" );
        }
        if( !isFinite( allowedDirection ) || math::lengthSquared( allowedDirection ) <= kMinSegmentLengthSq )
        {
            addIssue( issues, base + ".allowedDirection", "allowedDirection must be a finite non-zero vector" );
        }
        checkElevation( issues, z, height, base );
    }

    // Flippers
    if( table.flippers.empty() )
    {
        addIssue( issues, "flippers", "table must define at least one flipper" );
    }
    std::set<std::string, std::less<>> flipperIds;
    for( std::size_t i = 0; i < table.flippers.size(); ++i )
    {
        const auto& f = table.flippers[i];
        const std::string base = std::format( "flippers[{}]", i );
        checkNonEmptyId( issues, flipperIds, f.id, base + ".id" );
        checkPointInPlayfield( issues, f.pivot, pf, validPf, base + ".pivot" );
        checkPositiveFinite( issues, f.length, base + ".length", "length" );
        checkPositiveFinite( issues, f.baseRadius, base + ".baseRadius", "baseRadius" );
        checkPositiveFinite( issues, f.tipRadius, base + ".tipRadius", "tipRadius" );
        checkPositiveFinite( issues, f.angularSpeedRadPerSec, base + ".angularSpeedRadPerSec",
                             "angularSpeedRadPerSec" );
        checkUnitInterval( issues, f.restitution, base + ".restitution", "restitution" );
        if( !isFinite( f.restAngleRad ) || !isFinite( f.activeAngleRad ) || f.restAngleRad == f.activeAngleRad )
        {
            addIssue( issues, base + ".activeAngleRad", "restAngleRad and activeAngleRad must be finite and distinct" );
        }
        else if( validPf && isFinite( f.pivot ) && isFinite( f.length ) && f.length > 0.0F )
        {
            const math::Vec2 restTip{ .x = f.pivot.x + std::cos( f.restAngleRad ) * f.length,
                                      .y = f.pivot.y + std::sin( f.restAngleRad ) * f.length };
            const math::Vec2 activeTip{ .x = f.pivot.x + std::cos( f.activeAngleRad ) * f.length,
                                        .y = f.pivot.y + std::sin( f.activeAngleRad ) * f.length };
            if( !isInsideBounds( restTip, pf ) )
            {
                addIssue( issues, base + ".restAngleRad", "flipper rest tip extends outside playfield bounds" );
            }
            if( !isInsideBounds( activeTip, pf ) )
            {
                addIssue( issues, base + ".activeAngleRad", "flipper active tip extends outside playfield bounds" );
            }
        }
        checkElevation( issues, f.z, f.height, base );
    }

    // Bumpers
    std::set<std::string, std::less<>> bumperIds;
    for( std::size_t i = 0; i < table.bumpers.size(); ++i )
    {
        const auto& b = table.bumpers[i];
        const std::string base = std::format( "bumpers[{}]", i );
        checkNonEmptyId( issues, bumperIds, b.id, base + ".id" );
        checkCircleInPlayfield( issues, b.position, b.radius, pf, validPf, base );
        checkPositiveFinite( issues, b.kickImpulse, base + ".kickImpulse", "kickImpulse" );
        checkElevation( issues, b.z, b.height, base );
    }

    // Slingshots
    std::set<std::string, std::less<>> slingshotIds;
    for( std::size_t i = 0; i < table.slingshots.size(); ++i )
    {
        const auto& s = table.slingshots[i];
        const std::string base = std::format( "slingshots[{}]", i );
        checkNonEmptyId( issues, slingshotIds, s.id, base + ".id" );
        checkPointInPlayfield( issues, s.a, pf, validPf, base + ".a" );
        checkPointInPlayfield( issues, s.b, pf, validPf, base + ".b" );
        checkPointInPlayfield( issues, s.c, pf, validPf, base + ".c" );
        if( isFinite( s.a ) && isFinite( s.b ) && isFinite( s.c ) &&
            math::absf( math::cross( s.b - s.a, s.c - s.a ) ) <= kMinTriangleAreaTwice )
        {
            addIssue( issues, base, "slingshot vertices must form a non-degenerate triangle" );
        }
        if( s.activeEdge > 2U )
        {
            addIssue( issues, base + ".activeEdge", "slingshot activeEdge must be 0, 1, or 2" );
        }
        checkPositiveFinite( issues, s.kickImpulse, base + ".kickImpulse", "kickImpulse" );
        checkElevation( issues, s.z, s.height, base );
    }

    // Targets
    std::set<std::string, std::less<>> targetIds;
    for( std::size_t i = 0; i < table.targets.size(); ++i )
    {
        const auto& t = table.targets[i];
        const std::string base = std::format( "targets[{}]", i );
        checkNonEmptyId( issues, targetIds, t.id, base + ".id" );
        checkPointInPlayfield( issues, t.start, pf, validPf, base + ".start" );
        checkPointInPlayfield( issues, t.end, pf, validPf, base + ".end" );
        if( isFinite( t.start ) && isFinite( t.end ) && math::distanceSquared( t.start, t.end ) <= kMinSegmentLengthSq )
        {
            addIssue( issues, base + ".end", "target start and end must be distinct" );
        }
        if( t.kind == TargetKind::Drop && isBlank( t.bankId ) )
        {
            addIssue( issues, base + ".bankId", "drop target must specify a non-empty bankId" );
        }
        checkElevation( issues, t.z, t.height, base );
    }

    // Rollovers
    std::set<std::string, std::less<>> rolloverIds;
    for( std::size_t i = 0; i < table.rollovers.size(); ++i )
    {
        const auto& r = table.rollovers[i];
        const std::string base = std::format( "rollovers[{}]", i );
        checkNonEmptyId( issues, rolloverIds, r.id, base + ".id" );
        checkCircleInPlayfield( issues, r.position, r.radius, pf, validPf, base );
        checkElevation( issues, r.z, r.height, base );
    }

    // Spinners
    std::set<std::string, std::less<>> spinnerIds;
    for( std::size_t i = 0; i < table.spinners.size(); ++i )
    {
        const auto& sp = table.spinners[i];
        const std::string base = std::format( "spinners[{}]", i );
        checkNonEmptyId( issues, spinnerIds, sp.id, base + ".id" );
        checkPointInPlayfield( issues, sp.center, pf, validPf, base + ".center" );
        checkPositiveFinite( issues, sp.width, base + ".width", "width" );
        if( !isFinite( sp.angleRad ) )
        {
            addIssue( issues, base + ".angleRad", "spinner angleRad must be finite" );
        }
        checkElevation( issues, sp.z, sp.height, base );
    }

    // Saucers
    std::set<std::string, std::less<>> saucerIds;
    for( std::size_t i = 0; i < table.saucers.size(); ++i )
    {
        const auto& sc = table.saucers[i];
        const std::string base = std::format( "saucers[{}]", i );
        checkNonEmptyId( issues, saucerIds, sc.id, base + ".id" );
        checkCircleInPlayfield( issues, sc.position, sc.radius, pf, validPf, base );
        checkNonNegativeFinite( issues, sc.holdSeconds, base + ".holdSeconds", "holdSeconds" );
        if( !isFinite( sc.ejectVelocity ) )
        {
            addIssue( issues, base + ".ejectVelocity", "ejectVelocity must be finite" );
        }
        checkElevation( issues, sc.z, sc.height, base );
    }

    // Lamps
    std::set<std::string, std::less<>> lampIds;
    for( std::size_t i = 0; i < table.lamps.size(); ++i )
    {
        const auto& l = table.lamps[i];
        const std::string base = std::format( "lamps[{}]", i );
        checkNonEmptyId( issues, lampIds, l.id, base + ".id" );
        checkCircleInPlayfield( issues, l.position, l.radius, pf, validPf, base );
        checkElevation( issues, l.z, l.height, base );
    }

    // Ramps
    std::set<std::string, std::less<>> rampIds;
    for( std::size_t i = 0; i < table.ramps.size(); ++i )
    {
        const auto& ramp = table.ramps[i];
        const std::string base = std::format( "ramps[{}]", i );
        checkNonEmptyId( issues, rampIds, ramp.id, base + ".id" );
        if( ramp.points.size() < 2U )
        {
            addIssue( issues, base + ".points", "ramp requires at least 2 points" );
        }
        for( std::size_t j = 0; j < ramp.points.size(); ++j )
        {
            const auto& pt = ramp.points[j];
            const std::string ptPath = std::format( "{}.points[{}]", base, j );
            if( !isFinite( pt ) )
            {
                addIssue( issues, ptPath, "ramp point coordinates must be finite" );
            }
            else
            {
                checkPointInPlayfield( issues, pt.xy(), pf, validPf, ptPath );
                checkNonNegativeFinite( issues, pt.z, ptPath + ".z", "z" );
            }
            if( j > 0U && isFinite( pt ) && isFinite( ramp.points[j - 1U] ) &&
                math::distanceSquared( ramp.points[j - 1U].xy(), pt.xy() ) <= kMinSegmentLengthSq )
            {
                addIssue( issues, ptPath, "ramp cannot have zero-length consecutive XY segments" );
            }
        }
        checkPositiveFinite( issues, ramp.width, base + ".width", "width" );
        if( isFinite( ramp.width ) && isFinite( pf.ballRadius ) && pf.ballRadius > 0.0F &&
            ramp.width <= 2.0F * pf.ballRadius )
        {
            addIssue( issues, base + ".width", "ramp width must be > 2 * ballRadius" );
        }
        checkPositiveFinite( issues, ramp.wallHeight, base + ".wallHeight", "wallHeight" );
        checkUnitInterval( issues, ramp.restitution, base + ".restitution", "restitution" );
        checkNonNegativeFinite( issues, ramp.friction, base + ".friction", "friction" );
    }

    // Upper playfields
    std::set<std::string, std::less<>> upperIds;
    for( std::size_t i = 0; i < table.upperPlayfields.size(); ++i )
    {
        const auto& up = table.upperPlayfields[i];
        const std::string base = std::format( "upperPlayfields[{}]", i );
        checkNonEmptyId( issues, upperIds, up.id, base + ".id" );
        if( !isFinite( up.bounds.min ) || !isFinite( up.bounds.max ) )
        {
            addIssue( issues, base + ".bounds", "upper playfield bounds must be finite" );
        }
        else if( up.bounds.width() <= 0.0F || up.bounds.height() <= 0.0F )
        {
            addIssue( issues, base + ".bounds", "upper playfield bounds must have positive width and height" );
        }
        else if( validPf && !isInsideBounds( up.bounds, pf ) )
        {
            addIssue( issues, base + ".bounds", "upper playfield bounds extend outside playfield bounds" );
        }
        checkPositiveFinite( issues, up.z, base + ".z", "z" );
        checkPositiveFinite( issues, up.thickness, base + ".thickness", "thickness" );
        checkUnitInterval( issues, up.opacity, base + ".opacity", "opacity" );
    }

    // Scoring rules
    checkNonNegativeFinite( issues, table.scoringRules.comboWindowSeconds, "scoringRules.comboWindowSeconds",
                            "comboWindowSeconds" );
    if( table.scoringRules.maxMultiplier == 0U )
    {
        addIssue( issues, "scoringRules.maxMultiplier", "maxMultiplier must be >= 1" );
    }
    if( table.scoringRules.multiballBallCount == 0U )
    {
        addIssue( issues, "scoringRules.multiballBallCount", "multiballBallCount must be >= 1" );
    }

    if( !issues.empty() )
    {
        return std::unexpected( std::move( issues ) );
    }
    return {};
}

} // namespace pck::core::table
