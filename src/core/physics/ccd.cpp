#include <pck/core/physics/ccd.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace pck::core::physics
{

namespace
{

constexpr float kEps = 1.0e-6F;
constexpr float kEpsSq = 1.0e-12F;
constexpr float kTwoPi = 2.0F * math::kPi;

[[nodiscard]] bool isFiniteVec( const math::Vec2 v ) noexcept
{
    return std::isfinite( v.x ) && std::isfinite( v.y );
}

[[nodiscard]] math::Vec2 fallbackNormalFromDelta( const math::Vec2 delta ) noexcept
{
    if( const float lenSq = math::lengthSquared( delta ); lenSq > kEpsSq )
    {
        return -delta / std::sqrt( lenSq );
    }
    return { .x = 0.0F, .y = -1.0F };
}

[[nodiscard]] bool angleWithinArc( const float angle, const float startAngle, const float endAngle ) noexcept
{
    const float lo = std::min( startAngle, endAngle );
    const float hi = std::max( startAngle, endAngle );
    const float span = hi - lo;
    if( span >= kTwoPi - 1.0e-5F )
    {
        return true;
    }
    float wrapped = std::fmod( angle - lo, kTwoPi );
    if( wrapped < 0.0F )
    {
        wrapped += kTwoPi;
    }
    return wrapped <= span + 1.0e-5F || kTwoPi - wrapped <= 1.0e-5F;
}

void pickEarlierHit( std::optional<SweepHit>& best, const std::optional<SweepHit>& candidate ) noexcept
{
    if( !candidate.has_value() )
    {
        return;
    }
    if( !best.has_value() || candidate->toi < best->toi ||
        ( candidate->toi == best->toi && candidate->penetration > best->penetration ) )
    {
        best = candidate;
    }
}

} // namespace

std::optional<SweepHit> sweepCircleVsCircle( const math::Vec2 startPos, const math::Vec2 delta, const float radius,
                                             const math::Vec2 center, const float otherRadius ) noexcept
{
    if( !isFiniteVec( startPos ) || !isFiniteVec( delta ) || !isFiniteVec( center ) || !std::isfinite( radius ) ||
        !std::isfinite( otherRadius ) )
    {
        return std::nullopt;
    }
    const float rSelf = std::max( 0.0F, radius );
    const float rOther = std::max( 0.0F, otherRadius );
    const float combinedR = rSelf + rOther;
    if( combinedR <= 0.0F )
    {
        return std::nullopt;
    }

    const math::Vec2 m = startPos - center;
    const float distSq = math::lengthSquared( m );
    const float combinedRSq = combinedR * combinedR;

    if( distSq <= combinedRSq )
    {
        const float dist = std::sqrt( distSq );
        const math::Vec2 normal = dist > kEps ? m / dist : fallbackNormalFromDelta( delta );
        const float penetration = std::max( 0.0F, combinedR - dist );
        if( penetration <= kEps && math::dot( delta, normal ) >= 0.0F )
        {
            return std::nullopt;
        }
        return SweepHit{ .toi = 0.0F, .point = center + normal * rOther, .normal = normal, .penetration = penetration };
    }

    const float a = math::lengthSquared( delta );
    if( a <= kEpsSq )
    {
        return std::nullopt;
    }
    const float b = math::dot( m, delta );
    if( b >= 0.0F )
    {
        return std::nullopt;
    }
    const float c = distSq - combinedRSq;
    const float disc = b * b - a * c;
    if( disc < 0.0F )
    {
        return std::nullopt;
    }
    const float t = ( -b - std::sqrt( disc ) ) / a;
    if( t < 0.0F || t > 1.0F )
    {
        return std::nullopt;
    }
    const math::Vec2 hitCenter = startPos + delta * t;
    const math::Vec2 diff = hitCenter - center;
    const float hitDist = math::length( diff );
    const math::Vec2 normal = hitDist > kEps ? diff / hitDist : fallbackNormalFromDelta( delta );
    return SweepHit{ .toi = t, .point = center + normal * rOther, .normal = normal, .penetration = 0.0F };
}

std::optional<SweepHit> sweepCircleVsSegment( const math::Vec2 startPos, const math::Vec2 delta, const float radius,
                                              const math::Vec2 a, const math::Vec2 b ) noexcept
{
    if( !isFiniteVec( startPos ) || !isFiniteVec( delta ) || !isFiniteVec( a ) || !isFiniteVec( b ) ||
        !std::isfinite( radius ) )
    {
        return std::nullopt;
    }
    const float r = std::max( 0.0F, radius );
    const math::Vec2 seg = b - a;
    const float segLenSq = math::lengthSquared( seg );
    if( segLenSq <= kEpsSq )
    {
        return sweepCircleVsCircle( startPos, delta, r, a, 0.0F );
    }

    const float segLen = std::sqrt( segLenSq );
    const math::Vec2 segDir = seg / segLen;
    const math::Vec2 segNormal = math::perpendicular( segDir );

    // Initial overlap against closest point on segment ab.
    const float u = math::clamp( math::dot( startPos - a, seg ) / segLenSq, 0.0F, 1.0F );
    const math::Vec2 closest = a + seg * u;
    const math::Vec2 diff = startPos - closest;
    if( const float distSq = math::lengthSquared( diff ); distSq <= r * r )
    {
        const float dist = std::sqrt( distSq );
        math::Vec2 normal = segNormal;
        if( dist > kEps )
        {
            normal = diff / dist;
        }
        else if( math::dot( delta, segNormal ) > 0.0F )
        {
            normal = -segNormal;
        }
        if( const float penetration = std::max( 0.0F, r - dist );
            penetration > kEps || math::dot( delta, normal ) < 0.0F )
        {
            return SweepHit{ .toi = 0.0F, .point = closest, .normal = normal, .penetration = penetration };
        }
        return std::nullopt;
    }

    std::optional<SweepHit> best;

    // Swept line slab hit for projections strictly along segment interior.
    const float d0 = math::dot( startPos - a, segNormal );
    const float dn = math::dot( delta, segNormal );
    if( const float side = d0 >= 0.0F ? 1.0F : -1.0F; side * d0 >= r - kEps && side * dn < -1.0e-9F )
    {
        if( const float tLine = ( side * r - d0 ) / dn; tLine >= 0.0F && tLine <= 1.0F )
        {
            const math::Vec2 hitCenter = startPos + delta * tLine;
            if( const float proj = math::dot( hitCenter - a, segDir ); proj >= 0.0F && proj <= segLen )
            {
                best = SweepHit{
                    .toi = tLine, .point = a + segDir * proj, .normal = segNormal * side, .penetration = 0.0F };
            }
        }
    }

    // Swept endpoint caps.
    pickEarlierHit( best, sweepCircleVsCircle( startPos, delta, r, a, 0.0F ) );
    pickEarlierHit( best, sweepCircleVsCircle( startPos, delta, r, b, 0.0F ) );

    return best;
}

std::optional<SweepHit> sweepCircleVsCapsule( math::Vec2 startPos, math::Vec2 delta, float radius,
                                              const CapsuleCollider& capsule ) noexcept
{
    if( !isFiniteVec( startPos ) || !isFiniteVec( delta ) || !isFiniteVec( capsule.start ) ||
        !isFiniteVec( capsule.end ) || !std::isfinite( radius ) || !std::isfinite( capsule.startRadius ) ||
        !std::isfinite( capsule.endRadius ) )
    {
        return std::nullopt;
    }

    const float r = std::max( 0.0F, radius );
    const float rA = std::max( 0.0F, capsule.startRadius );
    const float rB = std::max( 0.0F, capsule.endRadius );
    const math::Vec2 a = capsule.start;
    const math::Vec2 b = capsule.end;
    const math::Vec2 ab = b - a;
    const float abLenSq = math::lengthSquared( ab );

    if( abLenSq <= kEpsSq )
    {
        return sweepCircleVsCircle( startPos, delta, r, a, std::max( rA, rB ) );
    }

    const float len = std::sqrt( abLenSq );
    const float dr = rA - rB;
    if( std::abs( dr ) >= len - 1.0e-5F )
    {
        return rA >= rB ? sweepCircleVsCircle( startPos, delta, r, a, rA )
                        : sweepCircleVsCircle( startPos, delta, r, b, rB );
    }

    const math::Vec2 u = ab / len;
    const math::Vec2 v = math::perpendicular( u );
    const float sinAlpha = dr / len;
    const float cosAlpha = std::sqrt( std::max( 0.0F, 1.0F - sinAlpha * sinAlpha ) );
    const float edgeLen = len * cosAlpha;

    struct SideGeom
    {
        math::Vec2 normal{};
        math::Vec2 pA{};
        math::Vec2 eDir{};
        float d0{};
        float proj0{};
    };

    const auto makeSide = [&]( const float sign ) noexcept -> SideGeom
    {
        const math::Vec2 n = u * sinAlpha + v * ( sign * cosAlpha );
        const math::Vec2 pA = a + n * rA;
        const math::Vec2 pB = b + n * rB;
        const math::Vec2 eDir = ( pB - pA ) / edgeLen;
        return SideGeom{ .normal = n,
                         .pA = pA,
                         .eDir = eDir,
                         .d0 = math::dot( startPos - pA, n ),
                         .proj0 = math::dot( startPos - pA, eDir ) };
    };

    const std::array sides{ makeSide( 1.0F ), makeSide( -1.0F ) };

    // Exact 3-region Voronoi SDF check in capsule-local (px, py) coordinates.
    const math::Vec2 diffA = startPos - a;
    const float distA = math::length( diffA );
    const float dA = distA - rA;

    const math::Vec2 diffB = startPos - b;
    const float distB = math::length( diffB );
    const float dB = distB - rB;

    const float px = math::dot( diffA, u );
    const float pySigned = math::dot( diffA, v );
    const float py = std::abs( pySigned );
    const float k = px * cosAlpha - py * sinAlpha;

    const auto circleFeature = [&]( const math::Vec2 c, const math::Vec2 diff, const float dist,
                                    const float cr ) noexcept -> std::pair<math::Vec2, math::Vec2>
    {
        const math::Vec2 n = dist > kEps ? diff / dist : fallbackNormalFromDelta( delta );
        return { c + n * cr, n };
    };

    float signedDist = 0.0F;
    math::Vec2 bestNormal{};
    math::Vec2 bestPoint{};

    if( k < 0.0F )
    {
        const auto [pt, n] = circleFeature( a, diffA, distA, rA );
        signedDist = dA;
        bestPoint = pt;
        bestNormal = n;
    }
    else if( k > edgeLen )
    {
        const auto [pt, n] = circleFeature( b, diffB, distB, rB );
        signedDist = dB;
        bestPoint = pt;
        bestNormal = n;
    }
    else
    {
        const SideGeom* chosenSide = pySigned >= 0.0F ? sides.data() : &sides[1];
        if( py < kEps && math::dot( delta, sides[1].normal ) < math::dot( delta, sides[0].normal ) )
        {
            chosenSide = &sides[1];
        }
        signedDist = chosenSide->d0;
        bestPoint = chosenSide->pA + chosenSide->eDir * k;
        bestNormal = chosenSide->normal;
    }

    if( signedDist < r )
    {
        if( const float penetration = std::max( 0.0F, r - signedDist );
            penetration > kEps || math::dot( delta, bestNormal ) < 0.0F )
        {
            return SweepHit{ .toi = 0.0F, .point = bestPoint, .normal = bestNormal, .penetration = penetration };
        }
        return std::nullopt;
    }

    std::optional<SweepHit> best;
    for( const auto& side : sides )
    {
        if( const float dn = math::dot( delta, side.normal ); side.d0 >= r - kEps && dn < -1.0e-9F )
        {
            if( const float t = ( r - side.d0 ) / dn; t >= 0.0F && t <= 1.0F )
            {
                const math::Vec2 hitCenter = startPos + delta * t;
                if( const float proj = math::dot( hitCenter - side.pA, side.eDir ); proj >= 0.0F && proj <= edgeLen )
                {
                    pickEarlierHit( best, SweepHit{ .toi = t,
                                                    .point = side.pA + side.eDir * proj,
                                                    .normal = side.normal,
                                                    .penetration = 0.0F } );
                }
            }
        }
    }

    pickEarlierHit( best, sweepCircleVsCircle( startPos, delta, r, a, rA ) );
    pickEarlierHit( best, sweepCircleVsCircle( startPos, delta, r, b, rB ) );

    return best;
}

std::optional<SweepHit> sweepCircleVsArc( const math::Vec2 startPos, const math::Vec2 delta, const float radius,
                                          const ArcCollider& arc ) noexcept
{
    if( !isFiniteVec( startPos ) || !isFiniteVec( delta ) || !isFiniteVec( arc.center ) || !std::isfinite( radius ) ||
        !std::isfinite( arc.radius ) || !std::isfinite( arc.startAngleRad ) || !std::isfinite( arc.endAngleRad ) )
    {
        return std::nullopt;
    }
    const float r = std::max( 0.0F, radius );
    const float rArc = arc.radius;
    if( rArc <= 0.0F )
    {
        return sweepCircleVsCircle( startPos, delta, r, arc.center, 0.0F );
    }

    const math::Vec2 m = startPos - arc.center;
    const float dist = math::length( m );

    const float a = math::lengthSquared( delta );

    // Initial overlap with the arc curve itself.
    if( dist > kEps )
    {
        if( const float angle = std::atan2( m.y, m.x );
            angleWithinArc( angle, arc.startAngleRad, arc.endAngleRad ) && std::abs( dist - rArc ) <= r )
        {
            const math::Vec2 radial = m / dist;
            const math::Vec2 normal = dist >= rArc ? radial : -radial;
            const float penetration = std::max( 0.0F, r - std::abs( dist - rArc ) );
            const float vn = math::dot( delta, normal );
            if( const bool tangentOnInner = dist < rArc && vn <= kEps && a > kEpsSq;
                penetration > kEps || vn < 0.0F || tangentOnInner )
            {
                return SweepHit{
                    .toi = 0.0F, .point = arc.center + radial * rArc, .normal = normal, .penetration = penetration };
            }
        }
    }

    std::optional<SweepHit> best;

    if( a > kEpsSq )
    {
        const float b = math::dot( m, delta );
        const float distSq = math::lengthSquared( m );

        // Outer hit: circle approaches R_arc + r from outside.
        const float rOuter = rArc + r;
        if( const float cOuter = distSq - rOuter * rOuter; cOuter > 0.0F && b < 0.0F )
        {
            if( const float disc = b * b - a * cOuter; disc >= 0.0F )
            {
                if( const float t = ( -b - std::sqrt( disc ) ) / a; t >= 0.0F && t <= 1.0F )
                {
                    const math::Vec2 hitPos = startPos + delta * t;
                    const math::Vec2 radialVec = hitPos - arc.center;
                    if( const float angle = std::atan2( radialVec.y, radialVec.x );
                        angleWithinArc( angle, arc.startAngleRad, arc.endAngleRad ) )
                    {
                        const math::Vec2 normal = math::normalized( radialVec );
                        pickEarlierHit( best, SweepHit{ .toi = t,
                                                        .point = arc.center + normal * rArc,
                                                        .normal = normal,
                                                        .penetration = 0.0F } );
                    }
                }
            }
        }

        // Inner hit: circle inside R_arc - r hits concave inner side of arc.
        if( rArc > r + kEps )
        {
            const float rInner = rArc - r;
            if( const float cInner = distSq - rInner * rInner; cInner <= 0.0F )
            {
                if( const float disc = b * b - a * cInner; disc >= 0.0F )
                {
                    if( const float t = ( -b + std::sqrt( disc ) ) / a; t >= 0.0F && t <= 1.0F )
                    {
                        const math::Vec2 hitPos = startPos + delta * t;
                        const math::Vec2 radialVec = hitPos - arc.center;
                        if( const float angle = std::atan2( radialVec.y, radialVec.x );
                            angleWithinArc( angle, arc.startAngleRad, arc.endAngleRad ) )
                        {
                            const math::Vec2 radial = math::normalized( radialVec );
                            pickEarlierHit( best, SweepHit{ .toi = t,
                                                            .point = arc.center + radial * rArc,
                                                            .normal = -radial,
                                                            .penetration = 0.0F } );
                        }
                    }
                }
            }
        }
    }

    // Arc endpoints.
    const math::Vec2 pStart{ .x = arc.center.x + std::cos( arc.startAngleRad ) * rArc,
                             .y = arc.center.y + std::sin( arc.startAngleRad ) * rArc };
    const math::Vec2 pEnd{ .x = arc.center.x + std::cos( arc.endAngleRad ) * rArc,
                           .y = arc.center.y + std::sin( arc.endAngleRad ) * rArc };
    pickEarlierHit( best, sweepCircleVsCircle( startPos, delta, r, pStart, 0.0F ) );
    pickEarlierHit( best, sweepCircleVsCircle( startPos, delta, r, pEnd, 0.0F ) );

    return best;
}

std::optional<SweepHit> sweepCircleVsMovingCircle( const math::Vec2 posA, const math::Vec2 deltaA, const float radiusA,
                                                   const math::Vec2 posB, const math::Vec2 deltaB,
                                                   const float radiusB ) noexcept
{
    if( !isFiniteVec( posA ) || !isFiniteVec( deltaA ) || !isFiniteVec( posB ) || !isFiniteVec( deltaB ) ||
        !std::isfinite( radiusA ) || !std::isfinite( radiusB ) )
    {
        return std::nullopt;
    }
    const math::Vec2 relDelta = deltaA - deltaB;
    auto hit = sweepCircleVsCircle( posA, relDelta, radiusA, posB, radiusB );
    if( !hit.has_value() )
    {
        return std::nullopt;
    }
    const math::Vec2 hitA = posA + deltaA * hit->toi;
    const math::Vec2 hitB = posB + deltaB * hit->toi;
    const math::Vec2 diff = hitA - hitB;
    const float dist = math::length( diff );
    const math::Vec2 normal = dist > kEps ? diff / dist : fallbackNormalFromDelta( relDelta );
    hit->normal = normal;
    hit->point = hitB + normal * std::max( 0.0F, radiusB );
    return hit;
}

} // namespace pck::core::physics
