#include "json.hpp"

#include <pck/core/table/table_serialization.hpp>

#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace pck::core::table
{

namespace
{

using detail::JsonArray;
using detail::JsonObject;
using detail::JsonValue;

template <typename T> using ParseResult = std::expected<T, TableParseError>;

[[nodiscard]] std::unexpected<TableParseError> failAt( const JsonValue& node, std::string path, std::string message )
{
    return std::unexpected( TableParseError{
        .message = std::move( message ), .line = node.line, .column = node.column, .path = std::move( path ) } );
}

[[nodiscard]] ParseResult<const JsonObject*> expectObject( const JsonValue& node, const std::string_view path )
{
    const auto* obj = std::get_if<JsonObject>( &node.value );
    if( obj == nullptr )
    {
        return failAt( node, std::string( path ), "expected JSON object" );
    }
    return obj;
}

[[nodiscard]] ParseResult<const JsonArray*> expectArray( const JsonValue& node, const std::string_view path )
{
    const auto* arr = std::get_if<JsonArray>( &node.value );
    if( arr == nullptr )
    {
        return failAt( node, std::string( path ), "expected JSON array" );
    }
    return arr;
}

[[nodiscard]] ParseResult<const JsonValue*> requireField( const JsonValue& objNode, std::string_view key,
                                                          std::string_view parentPath )
{
    const JsonValue* field = objNode.findField( key );
    if( field == nullptr )
    {
        return failAt( objNode, std::format( "{}.{}", parentPath, key ),
                       std::format( "missing required field '{}'", key ) );
    }
    return field;
}

[[nodiscard]] ParseResult<std::string> parseString( const JsonValue& node, const std::string_view path )
{
    const auto* s = std::get_if<std::string>( &node.value );
    if( s == nullptr )
    {
        return failAt( node, std::string( path ), "expected string" );
    }
    return *s;
}

[[nodiscard]] ParseResult<bool> parseBool( const JsonValue& node, const std::string_view path )
{
    const auto* b = std::get_if<bool>( &node.value );
    if( b == nullptr )
    {
        return failAt( node, std::string( path ), "expected boolean" );
    }
    return *b;
}

[[nodiscard]] ParseResult<float> parseFloat( const JsonValue& node, const std::string_view path )
{
    const auto* d = std::get_if<double>( &node.value );
    if( d == nullptr )
    {
        return failAt( node, std::string( path ), "expected number" );
    }
    const auto f = static_cast<float>( *d );
    if( !std::isfinite( f ) )
    {
        return failAt( node, std::string( path ), "number overflows finite float range" );
    }
    return f;
}

[[nodiscard]] ParseResult<std::uint32_t> parseUint32( const JsonValue& node, const std::string_view path )
{
    const auto* d = std::get_if<double>( &node.value );
    if( d == nullptr )
    {
        return failAt( node, std::string( path ), "expected unsigned integer" );
    }
    if( !std::isfinite( *d ) || *d < 0.0 || *d > static_cast<double>( std::numeric_limits<std::uint32_t>::max() ) ||
        std::floor( *d ) != *d )
    {
        return failAt( node, std::string( path ), "expected non-negative integer within uint32 range" );
    }
    return static_cast<std::uint32_t>( *d );
}

[[nodiscard]] ParseResult<std::uint8_t> parseUint8( const JsonValue& node, const std::string_view path )
{
    auto val = parseUint32( node, path );
    if( !val )
    {
        return std::unexpected( std::move( val.error() ) );
    }
    if( *val > 255U )
    {
        return failAt( node, std::string( path ), "expected integer in [0, 255]" );
    }
    return static_cast<std::uint8_t>( *val );
}

[[nodiscard]] std::optional<std::uint8_t> parseHexByte( const char hi, const char lo ) noexcept
{
    auto hexVal = []( const char ch ) -> std::optional<std::uint8_t>
    {
        if( ch >= '0' && ch <= '9' )
        {
            return static_cast<std::uint8_t>( ch - '0' );
        }
        if( ch >= 'a' && ch <= 'f' )
        {
            return static_cast<std::uint8_t>( ch - 'a' + 10 );
        }
        if( ch >= 'A' && ch <= 'F' )
        {
            return static_cast<std::uint8_t>( ch - 'A' + 10 );
        }
        return std::nullopt;
    };
    const auto h = hexVal( hi );
    const auto l = hexVal( lo );
    if( !h || !l )
    {
        return std::nullopt;
    }
    return static_cast<std::uint8_t>( ( *h << 4U ) | *l );
}

[[nodiscard]] ParseResult<Color> parseColor( const JsonValue& node, const std::string_view path )
{
    if( const auto* str = std::get_if<std::string>( &node.value ) )
    {
        if( str->empty() || ( *str )[0] != '#' || ( str->size() != 7U && str->size() != 9U ) )
        {
            return failAt( node, std::string( path ), "expected color hex string '#RRGGBB' or '#RRGGBBAA'" );
        }
        const auto r = parseHexByte( ( *str )[1], ( *str )[2] );
        const auto g = parseHexByte( ( *str )[3], ( *str )[4] );
        const auto b = parseHexByte( ( *str )[5], ( *str )[6] );
        std::optional a = std::uint8_t{ 255U };
        if( str->size() == 9U )
        {
            a = parseHexByte( ( *str )[7], ( *str )[8] );
        }
        if( !r || !g || !b || !a )
        {
            return failAt( node, std::string( path ), "invalid hex digits in color string" );
        }
        return Color{ .r = *r, .g = *g, .b = *b, .a = *a };
    }
    return failAt( node, std::string( path ), "expected color hex string '#RRGGBB' or '#RRGGBBAA'" );
}

[[nodiscard]] ParseResult<math::Vec2> parseVec2( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    auto fx = requireField( node, "x", path );
    if( !fx )
    {
        return std::unexpected( std::move( fx.error() ) );
    }
    auto fy = requireField( node, "y", path );
    if( !fy )
    {
        return std::unexpected( std::move( fy.error() ) );
    }
    auto x = parseFloat( **fx, std::format( "{}.x", path ) );
    if( !x )
    {
        return std::unexpected( std::move( x.error() ) );
    }
    auto y = parseFloat( **fy, std::format( "{}.y", path ) );
    if( !y )
    {
        return std::unexpected( std::move( y.error() ) );
    }
    return math::Vec2{ .x = *x, .y = *y };
}

[[nodiscard]] ParseResult<math::Rect> parseRect( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    auto fMin = requireField( node, "min", path );
    if( !fMin )
    {
        return std::unexpected( std::move( fMin.error() ) );
    }
    auto fMax = requireField( node, "max", path );
    if( !fMax )
    {
        return std::unexpected( std::move( fMax.error() ) );
    }
    auto minPt = parseVec2( **fMin, std::format( "{}.min", path ) );
    if( !minPt )
    {
        return std::unexpected( std::move( minPt.error() ) );
    }
    auto maxPt = parseVec2( **fMax, std::format( "{}.max", path ) );
    if( !maxPt )
    {
        return std::unexpected( std::move( maxPt.error() ) );
    }
    return math::Rect{ .min = *minPt, .max = *maxPt };
}

template <typename T, typename ParserFn>
[[nodiscard]] ParseResult<T> parseRequiredField( const JsonValue& objNode, std::string_view key,
                                                 std::string_view parentPath, ParserFn&& parser )
{
    auto f = requireField( objNode, key, parentPath );
    if( !f )
    {
        return std::unexpected( std::move( f.error() ) );
    }
    return std::forward<ParserFn>( parser )( **f, std::format( "{}.{}", parentPath, key ) );
}

template <typename T, typename ParserFn>
[[nodiscard]] ParseResult<T> parseOptionalField( const JsonValue& objNode, std::string_view key,
                                                 std::string_view parentPath, T defaultValue, ParserFn&& parser )
{
    const JsonValue* f = objNode.findField( key );
    if( f == nullptr || f->isNull() )
    {
        return defaultValue;
    }
    return std::forward<ParserFn>( parser )( *f, std::format( "{}.{}", parentPath, key ) );
}

[[nodiscard]] ParseResult<math::Vec3> parseVec3( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    auto fx = requireField( node, "x", path );
    if( !fx )
    {
        return std::unexpected( std::move( fx.error() ) );
    }
    auto fy = requireField( node, "y", path );
    if( !fy )
    {
        return std::unexpected( std::move( fy.error() ) );
    }
    auto x = parseFloat( **fx, std::format( "{}.x", path ) );
    if( !x )
    {
        return std::unexpected( std::move( x.error() ) );
    }
    auto y = parseFloat( **fy, std::format( "{}.y", path ) );
    if( !y )
    {
        return std::unexpected( std::move( y.error() ) );
    }
    auto z = parseOptionalField<float>( node, "z", path, 0.0F, parseFloat );
    if( !z )
    {
        return std::unexpected( std::move( z.error() ) );
    }
    return math::Vec3{ .x = *x, .y = *y, .z = *z };
}

[[nodiscard]] ParseResult<CameraPreset> parseCameraPreset( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    CameraPreset cam{};
    auto pitch = parseOptionalField<float>( node, "pitchDeg", path, cam.pitchDeg, parseFloat );
    if( !pitch )
    {
        return std::unexpected( std::move( pitch.error() ) );
    }
    cam.pitchDeg = *pitch;

    auto yaw = parseOptionalField<float>( node, "yawDeg", path, cam.yawDeg, parseFloat );
    if( !yaw )
    {
        return std::unexpected( std::move( yaw.error() ) );
    }
    cam.yawDeg = *yaw;

    auto dist = parseOptionalField<float>( node, "distance", path, cam.distance, parseFloat );
    if( !dist )
    {
        return std::unexpected( std::move( dist.error() ) );
    }
    cam.distance = *dist;

    auto fov = parseOptionalField<float>( node, "fovDeg", path, cam.fovDeg, parseFloat );
    if( !fov )
    {
        return std::unexpected( std::move( fov.error() ) );
    }
    cam.fovDeg = *fov;

    auto follow = parseOptionalField<bool>( node, "followBall", path, cam.followBall, parseBool );
    if( !follow )
    {
        return std::unexpected( std::move( follow.error() ) );
    }
    cam.followBall = *follow;

    return cam;
}

[[nodiscard]] ParseResult<PlayfieldConfig> parsePlayfield( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    PlayfieldConfig pf{};
    auto width = parseRequiredField<float>( node, "width", path, parseFloat );
    if( !width )
    {
        return std::unexpected( std::move( width.error() ) );
    }
    pf.width = *width;

    auto height = parseRequiredField<float>( node, "height", path, parseFloat );
    if( !height )
    {
        return std::unexpected( std::move( height.error() ) );
    }
    pf.height = *height;

    auto gravity = parseRequiredField<float>( node, "gravity", path, parseFloat );
    if( !gravity )
    {
        return std::unexpected( std::move( gravity.error() ) );
    }
    pf.gravity = *gravity;

    auto friction = parseOptionalField<float>( node, "friction", path, pf.friction, parseFloat );
    if( !friction )
    {
        return std::unexpected( std::move( friction.error() ) );
    }
    pf.friction = *friction;

    auto ballRadius = parseRequiredField<float>( node, "ballRadius", path, parseFloat );
    if( !ballRadius )
    {
        return std::unexpected( std::move( ballRadius.error() ) );
    }
    pf.ballRadius = *ballRadius;

    auto ballMass = parseOptionalField<float>( node, "ballMass", path, pf.ballMass, parseFloat );
    if( !ballMass )
    {
        return std::unexpected( std::move( ballMass.error() ) );
    }
    pf.ballMass = *ballMass;

    auto maxBallSpeed = parseOptionalField<float>( node, "maxBallSpeed", path, pf.maxBallSpeed, parseFloat );
    if( !maxBallSpeed )
    {
        return std::unexpected( std::move( maxBallSpeed.error() ) );
    }
    pf.maxBallSpeed = *maxBallSpeed;

    auto tiltWarn =
        parseOptionalField<float>( node, "tiltWarningThreshold", path, pf.tiltWarningThreshold, parseFloat );
    if( !tiltWarn )
    {
        return std::unexpected( std::move( tiltWarn.error() ) );
    }
    pf.tiltWarningThreshold = *tiltWarn;

    auto tiltLock =
        parseOptionalField<float>( node, "tiltLockoutThreshold", path, pf.tiltLockoutThreshold, parseFloat );
    if( !tiltLock )
    {
        return std::unexpected( std::move( tiltLock.error() ) );
    }
    pf.tiltLockoutThreshold = *tiltLock;

    auto balls = parseOptionalField<std::uint32_t>( node, "ballsPerGame", path, pf.ballsPerGame, parseUint32 );
    if( !balls )
    {
        return std::unexpected( std::move( balls.error() ) );
    }
    pf.ballsPerGame = *balls;

    auto ballSave = parseOptionalField<float>( node, "ballSaveSeconds", path, pf.ballSaveSeconds, parseFloat );
    if( !ballSave )
    {
        return std::unexpected( std::move( ballSave.error() ) );
    }
    pf.ballSaveSeconds = *ballSave;

    auto depth = parseOptionalField<float>( node, "playfieldDepth", path, pf.playfieldDepth, parseFloat );
    if( !depth )
    {
        return std::unexpected( std::move( depth.error() ) );
    }
    pf.playfieldDepth = *depth;

    auto cam = parseOptionalField<CameraPreset>( node, "defaultCamera", path, pf.defaultCamera, parseCameraPreset );
    if( !cam )
    {
        return std::unexpected( std::move( cam.error() ) );
    }
    pf.defaultCamera = *cam;

    return pf;
}

[[nodiscard]] ParseResult<ThemeConfig> parseTheme( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    ThemeConfig theme{};
    auto bg = parseRequiredField<Color>( node, "backgroundColor", path, parseColor );
    if( !bg )
    {
        return std::unexpected( std::move( bg.error() ) );
    }
    theme.backgroundColor = *bg;

    auto prim = parseRequiredField<Color>( node, "primaryColor", path, parseColor );
    if( !prim )
    {
        return std::unexpected( std::move( prim.error() ) );
    }
    theme.primaryColor = *prim;

    auto acc = parseRequiredField<Color>( node, "accentColor", path, parseColor );
    if( !acc )
    {
        return std::unexpected( std::move( acc.error() ) );
    }
    theme.accentColor = *acc;

    auto rail = parseRequiredField<Color>( node, "railColor", path, parseColor );
    if( !rail )
    {
        return std::unexpected( std::move( rail.error() ) );
    }
    theme.railColor = *rail;

    auto text = parseRequiredField<Color>( node, "textColor", path, parseColor );
    if( !text )
    {
        return std::unexpected( std::move( text.error() ) );
    }
    theme.textColor = *text;

    if( const JsonValue* bgAsset = node.findField( "backgroundAssetKey" ); bgAsset != nullptr && !bgAsset->isNull() )
    {
        auto s = parseString( *bgAsset, std::format( "{}.backgroundAssetKey", path ) );
        if( !s )
        {
            return std::unexpected( std::move( s.error() ) );
        }
        theme.backgroundAssetKey = std::move( *s );
    }

    if( const JsonValue* atlas = node.findField( "spriteAtlasAssetKey" ); atlas != nullptr && !atlas->isNull() )
    {
        auto s = parseString( *atlas, std::format( "{}.spriteAtlasAssetKey", path ) );
        if( !s )
        {
            return std::unexpected( std::move( s.error() ) );
        }
        theme.spriteAtlasAssetKey = std::move( *s );
    }

    return theme;
}

[[nodiscard]] ParseResult<WallDefinition> parseWall( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    WallDefinition w{};
    auto id = parseRequiredField<std::string>( node, "id", path, parseString );
    if( !id )
    {
        return std::unexpected( std::move( id.error() ) );
    }
    w.id = std::move( *id );

    auto closed = parseOptionalField<bool>( node, "closed", path, false, parseBool );
    if( !closed )
    {
        return std::unexpected( std::move( closed.error() ) );
    }
    w.closed = *closed;

    auto polyField = requireField( node, "polyline", path );
    if( !polyField )
    {
        return std::unexpected( std::move( polyField.error() ) );
    }
    const std::string polyPath = std::format( "{}.polyline", path );
    auto arr = expectArray( **polyField, polyPath );
    if( !arr )
    {
        return std::unexpected( std::move( arr.error() ) );
    }
    w.polyline.reserve( ( *arr )->size() );
    for( std::size_t i = 0; i < ( *arr )->size(); ++i )
    {
        auto pt = parseVec2( ( **arr )[i], std::format( "{}[{}]", polyPath, i ) );
        if( !pt )
        {
            return std::unexpected( std::move( pt.error() ) );
        }
        w.polyline.push_back( *pt );
    }

    auto rest = parseOptionalField<float>( node, "restitution", path, w.restitution, parseFloat );
    if( !rest )
    {
        return std::unexpected( std::move( rest.error() ) );
    }
    w.restitution = *rest;

    auto fric = parseOptionalField<float>( node, "friction", path, w.friction, parseFloat );
    if( !fric )
    {
        return std::unexpected( std::move( fric.error() ) );
    }
    w.friction = *fric;

    if( const JsonValue* c = node.findField( "color" ); c != nullptr && !c->isNull() )
    {
        auto col = parseColor( *c, std::format( "{}.color", path ) );
        if( !col )
        {
            return std::unexpected( std::move( col.error() ) );
        }
        w.color = *col;
    }

    auto tag = parseOptionalField<std::string>( node, "spriteTag", path, std::string{}, parseString );
    if( !tag )
    {
        return std::unexpected( std::move( tag.error() ) );
    }
    w.spriteTag = std::move( *tag );

    auto z = parseOptionalField<float>( node, "z", path, w.z, parseFloat );
    if( !z )
    {
        return std::unexpected( std::move( z.error() ) );
    }
    w.z = *z;

    auto h = parseOptionalField<float>( node, "height", path, w.height, parseFloat );
    if( !h )
    {
        return std::unexpected( std::move( h.error() ) );
    }
    w.height = *h;

    return w;
}

[[nodiscard]] ParseResult<ArcWallDefinition> parseArcWall( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    ArcWallDefinition a{};
    auto id = parseRequiredField<std::string>( node, "id", path, parseString );
    if( !id )
    {
        return std::unexpected( std::move( id.error() ) );
    }
    a.id = std::move( *id );

    auto center = parseRequiredField<math::Vec2>( node, "center", path, parseVec2 );
    if( !center )
    {
        return std::unexpected( std::move( center.error() ) );
    }
    a.center = *center;

    auto radius = parseRequiredField<float>( node, "radius", path, parseFloat );
    if( !radius )
    {
        return std::unexpected( std::move( radius.error() ) );
    }
    a.radius = *radius;

    auto startAngle = parseRequiredField<float>( node, "startAngle", path, parseFloat );
    if( !startAngle )
    {
        return std::unexpected( std::move( startAngle.error() ) );
    }
    a.startAngle = *startAngle;

    auto endAngle = parseRequiredField<float>( node, "endAngle", path, parseFloat );
    if( !endAngle )
    {
        return std::unexpected( std::move( endAngle.error() ) );
    }
    a.endAngle = *endAngle;

    auto rest = parseOptionalField<float>( node, "restitution", path, a.restitution, parseFloat );
    if( !rest )
    {
        return std::unexpected( std::move( rest.error() ) );
    }
    a.restitution = *rest;

    auto fric = parseOptionalField<float>( node, "friction", path, a.friction, parseFloat );
    if( !fric )
    {
        return std::unexpected( std::move( fric.error() ) );
    }
    a.friction = *fric;

    auto z = parseOptionalField<float>( node, "z", path, a.z, parseFloat );
    if( !z )
    {
        return std::unexpected( std::move( z.error() ) );
    }
    a.z = *z;

    auto h = parseOptionalField<float>( node, "height", path, a.height, parseFloat );
    if( !h )
    {
        return std::unexpected( std::move( h.error() ) );
    }
    a.height = *h;

    return a;
}

[[nodiscard]] ParseResult<OneWayGateDefinition> parseOneWayGate( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    OneWayGateDefinition g{};
    auto id = parseRequiredField<std::string>( node, "id", path, parseString );
    if( !id )
    {
        return std::unexpected( std::move( id.error() ) );
    }
    g.id = std::move( *id );

    auto start = parseRequiredField<math::Vec2>( node, "start", path, parseVec2 );
    if( !start )
    {
        return std::unexpected( std::move( start.error() ) );
    }
    g.start = *start;

    auto end = parseRequiredField<math::Vec2>( node, "end", path, parseVec2 );
    if( !end )
    {
        return std::unexpected( std::move( end.error() ) );
    }
    g.end = *end;

    auto dir = parseRequiredField<math::Vec2>( node, "allowedDirection", path, parseVec2 );
    if( !dir )
    {
        return std::unexpected( std::move( dir.error() ) );
    }
    g.allowedDirection = *dir;

    auto z = parseOptionalField<float>( node, "z", path, g.z, parseFloat );
    if( !z )
    {
        return std::unexpected( std::move( z.error() ) );
    }
    g.z = *z;

    auto h = parseOptionalField<float>( node, "height", path, g.height, parseFloat );
    if( !h )
    {
        return std::unexpected( std::move( h.error() ) );
    }
    g.height = *h;

    return g;
}

[[nodiscard]] ParseResult<FlipperSide> parseFlipperSide( const JsonValue& node, const std::string_view path )
{
    auto s = parseString( node, path );
    if( !s )
    {
        return std::unexpected( std::move( s.error() ) );
    }
    if( *s == "left" )
    {
        return FlipperSide::Left;
    }
    if( *s == "right" )
    {
        return FlipperSide::Right;
    }
    return failAt( node, std::string( path ),
                   std::format( "invalid flipper side '{}'; expected 'left' or 'right'", *s ) );
}

[[nodiscard]] ParseResult<FlipperDefinition> parseFlipper( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    FlipperDefinition f{};
    auto id = parseRequiredField<std::string>( node, "id", path, parseString );
    if( !id )
    {
        return std::unexpected( std::move( id.error() ) );
    }
    f.id = std::move( *id );

    auto side = parseRequiredField<FlipperSide>( node, "side", path, parseFlipperSide );
    if( !side )
    {
        return std::unexpected( std::move( side.error() ) );
    }
    f.side = *side;

    auto pivot = parseRequiredField<math::Vec2>( node, "pivot", path, parseVec2 );
    if( !pivot )
    {
        return std::unexpected( std::move( pivot.error() ) );
    }
    f.pivot = *pivot;

    auto length = parseRequiredField<float>( node, "length", path, parseFloat );
    if( !length )
    {
        return std::unexpected( std::move( length.error() ) );
    }
    f.length = *length;

    auto baseR = parseRequiredField<float>( node, "baseRadius", path, parseFloat );
    if( !baseR )
    {
        return std::unexpected( std::move( baseR.error() ) );
    }
    f.baseRadius = *baseR;

    auto tipR = parseRequiredField<float>( node, "tipRadius", path, parseFloat );
    if( !tipR )
    {
        return std::unexpected( std::move( tipR.error() ) );
    }
    f.tipRadius = *tipR;

    auto restAngle = parseRequiredField<float>( node, "restAngleRad", path, parseFloat );
    if( !restAngle )
    {
        return std::unexpected( std::move( restAngle.error() ) );
    }
    f.restAngleRad = *restAngle;

    auto activeAngle = parseRequiredField<float>( node, "activeAngleRad", path, parseFloat );
    if( !activeAngle )
    {
        return std::unexpected( std::move( activeAngle.error() ) );
    }
    f.activeAngleRad = *activeAngle;

    auto speed = parseRequiredField<float>( node, "angularSpeedRadPerSec", path, parseFloat );
    if( !speed )
    {
        return std::unexpected( std::move( speed.error() ) );
    }
    f.angularSpeedRadPerSec = *speed;

    auto rest = parseOptionalField<float>( node, "restitution", path, f.restitution, parseFloat );
    if( !rest )
    {
        return std::unexpected( std::move( rest.error() ) );
    }
    f.restitution = *rest;

    auto z = parseOptionalField<float>( node, "z", path, f.z, parseFloat );
    if( !z )
    {
        return std::unexpected( std::move( z.error() ) );
    }
    f.z = *z;

    auto h = parseOptionalField<float>( node, "height", path, f.height, parseFloat );
    if( !h )
    {
        return std::unexpected( std::move( h.error() ) );
    }
    f.height = *h;

    return f;
}

[[nodiscard]] ParseResult<PlungerDefinition> parsePlunger( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    PlungerDefinition p{};
    auto id = parseRequiredField<std::string>( node, "id", path, parseString );
    if( !id )
    {
        return std::unexpected( std::move( id.error() ) );
    }
    p.id = std::move( *id );

    auto pos = parseRequiredField<math::Vec2>( node, "position", path, parseVec2 );
    if( !pos )
    {
        return std::unexpected( std::move( pos.error() ) );
    }
    p.position = *pos;

    auto w = parseRequiredField<float>( node, "width", path, parseFloat );
    if( !w )
    {
        return std::unexpected( std::move( w.error() ) );
    }
    p.width = *w;

    auto h = parseRequiredField<float>( node, "height", path, parseFloat );
    if( !h )
    {
        return std::unexpected( std::move( h.error() ) );
    }
    p.height = *h;

    auto pull = parseRequiredField<float>( node, "maxPullDistance", path, parseFloat );
    if( !pull )
    {
        return std::unexpected( std::move( pull.error() ) );
    }
    p.maxPullDistance = *pull;

    auto launch = parseRequiredField<float>( node, "maxLaunchSpeed", path, parseFloat );
    if( !launch )
    {
        return std::unexpected( std::move( launch.error() ) );
    }
    p.maxLaunchSpeed = *launch;

    auto lane = parseRequiredField<math::Rect>( node, "laneRect", path, parseRect );
    if( !lane )
    {
        return std::unexpected( std::move( lane.error() ) );
    }
    p.laneRect = *lane;

    auto z = parseOptionalField<float>( node, "z", path, p.z, parseFloat );
    if( !z )
    {
        return std::unexpected( std::move( z.error() ) );
    }
    p.z = *z;

    auto zh = parseOptionalField<float>( node, "zHeight", path, p.zHeight, parseFloat );
    if( !zh )
    {
        return std::unexpected( std::move( zh.error() ) );
    }
    p.zHeight = *zh;

    return p;
}

[[nodiscard]] ParseResult<BumperDefinition> parseBumper( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    BumperDefinition b{};
    auto id = parseRequiredField<std::string>( node, "id", path, parseString );
    if( !id )
    {
        return std::unexpected( std::move( id.error() ) );
    }
    b.id = std::move( *id );

    auto pos = parseRequiredField<math::Vec2>( node, "position", path, parseVec2 );
    if( !pos )
    {
        return std::unexpected( std::move( pos.error() ) );
    }
    b.position = *pos;

    auto radius = parseRequiredField<float>( node, "radius", path, parseFloat );
    if( !radius )
    {
        return std::unexpected( std::move( radius.error() ) );
    }
    b.radius = *radius;

    auto kick = parseRequiredField<float>( node, "kickImpulse", path, parseFloat );
    if( !kick )
    {
        return std::unexpected( std::move( kick.error() ) );
    }
    b.kickImpulse = *kick;

    auto pts = parseRequiredField<std::uint32_t>( node, "points", path, parseUint32 );
    if( !pts )
    {
        return std::unexpected( std::move( pts.error() ) );
    }
    b.points = *pts;

    auto sound = parseOptionalField<std::string>( node, "soundKey", path, std::string{}, parseString );
    if( !sound )
    {
        return std::unexpected( std::move( sound.error() ) );
    }
    b.soundKey = std::move( *sound );

    auto lamp = parseOptionalField<std::string>( node, "lampTag", path, std::string{}, parseString );
    if( !lamp )
    {
        return std::unexpected( std::move( lamp.error() ) );
    }
    b.lampTag = std::move( *lamp );

    auto z = parseOptionalField<float>( node, "z", path, b.z, parseFloat );
    if( !z )
    {
        return std::unexpected( std::move( z.error() ) );
    }
    b.z = *z;

    auto h = parseOptionalField<float>( node, "height", path, b.height, parseFloat );
    if( !h )
    {
        return std::unexpected( std::move( h.error() ) );
    }
    b.height = *h;

    return b;
}

[[nodiscard]] ParseResult<SlingshotDefinition> parseSlingshot( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    SlingshotDefinition s{};
    auto id = parseRequiredField<std::string>( node, "id", path, parseString );
    if( !id )
    {
        return std::unexpected( std::move( id.error() ) );
    }
    s.id = std::move( *id );

    auto va = parseRequiredField<math::Vec2>( node, "a", path, parseVec2 );
    if( !va )
    {
        return std::unexpected( std::move( va.error() ) );
    }
    s.a = *va;

    auto vb = parseRequiredField<math::Vec2>( node, "b", path, parseVec2 );
    if( !vb )
    {
        return std::unexpected( std::move( vb.error() ) );
    }
    s.b = *vb;

    auto vc = parseRequiredField<math::Vec2>( node, "c", path, parseVec2 );
    if( !vc )
    {
        return std::unexpected( std::move( vc.error() ) );
    }
    s.c = *vc;

    auto edge = parseRequiredField<std::uint8_t>( node, "activeEdge", path, parseUint8 );
    if( !edge )
    {
        return std::unexpected( std::move( edge.error() ) );
    }
    s.activeEdge = *edge;

    auto kick = parseRequiredField<float>( node, "kickImpulse", path, parseFloat );
    if( !kick )
    {
        return std::unexpected( std::move( kick.error() ) );
    }
    s.kickImpulse = *kick;

    auto pts = parseRequiredField<std::uint32_t>( node, "points", path, parseUint32 );
    if( !pts )
    {
        return std::unexpected( std::move( pts.error() ) );
    }
    s.points = *pts;

    auto sound = parseOptionalField<std::string>( node, "soundKey", path, std::string{}, parseString );
    if( !sound )
    {
        return std::unexpected( std::move( sound.error() ) );
    }
    s.soundKey = std::move( *sound );

    auto lamp = parseOptionalField<std::string>( node, "lampTag", path, std::string{}, parseString );
    if( !lamp )
    {
        return std::unexpected( std::move( lamp.error() ) );
    }
    s.lampTag = std::move( *lamp );

    auto z = parseOptionalField<float>( node, "z", path, s.z, parseFloat );
    if( !z )
    {
        return std::unexpected( std::move( z.error() ) );
    }
    s.z = *z;

    auto h = parseOptionalField<float>( node, "height", path, s.height, parseFloat );
    if( !h )
    {
        return std::unexpected( std::move( h.error() ) );
    }
    s.height = *h;

    return s;
}

[[nodiscard]] ParseResult<TargetKind> parseTargetKind( const JsonValue& node, const std::string_view path )
{
    auto s = parseString( node, path );
    if( !s )
    {
        return std::unexpected( std::move( s.error() ) );
    }
    if( *s == "standup" )
    {
        return TargetKind::Standup;
    }
    if( *s == "drop" )
    {
        return TargetKind::Drop;
    }
    return failAt( node, std::string( path ),
                   std::format( "invalid target kind '{}'; expected 'standup' or 'drop'", *s ) );
}

[[nodiscard]] ParseResult<TargetDefinition> parseTarget( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    TargetDefinition t{};
    auto id = parseRequiredField<std::string>( node, "id", path, parseString );
    if( !id )
    {
        return std::unexpected( std::move( id.error() ) );
    }
    t.id = std::move( *id );

    auto start = parseRequiredField<math::Vec2>( node, "start", path, parseVec2 );
    if( !start )
    {
        return std::unexpected( std::move( start.error() ) );
    }
    t.start = *start;

    auto end = parseRequiredField<math::Vec2>( node, "end", path, parseVec2 );
    if( !end )
    {
        return std::unexpected( std::move( end.error() ) );
    }
    t.end = *end;

    auto kind = parseRequiredField<TargetKind>( node, "kind", path, parseTargetKind );
    if( !kind )
    {
        return std::unexpected( std::move( kind.error() ) );
    }
    t.kind = *kind;

    auto bank = parseOptionalField<std::string>( node, "bankId", path, std::string{}, parseString );
    if( !bank )
    {
        return std::unexpected( std::move( bank.error() ) );
    }
    t.bankId = std::move( *bank );

    auto pts = parseRequiredField<std::uint32_t>( node, "points", path, parseUint32 );
    if( !pts )
    {
        return std::unexpected( std::move( pts.error() ) );
    }
    t.points = *pts;

    auto sound = parseOptionalField<std::string>( node, "soundKey", path, std::string{}, parseString );
    if( !sound )
    {
        return std::unexpected( std::move( sound.error() ) );
    }
    t.soundKey = std::move( *sound );

    auto lamp = parseOptionalField<std::string>( node, "lampTag", path, std::string{}, parseString );
    if( !lamp )
    {
        return std::unexpected( std::move( lamp.error() ) );
    }
    t.lampTag = std::move( *lamp );

    auto z = parseOptionalField<float>( node, "z", path, t.z, parseFloat );
    if( !z )
    {
        return std::unexpected( std::move( z.error() ) );
    }
    t.z = *z;

    auto h = parseOptionalField<float>( node, "height", path, t.height, parseFloat );
    if( !h )
    {
        return std::unexpected( std::move( h.error() ) );
    }
    t.height = *h;

    return t;
}

[[nodiscard]] ParseResult<RolloverDefinition> parseRollover( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    RolloverDefinition r{};
    auto id = parseRequiredField<std::string>( node, "id", path, parseString );
    if( !id )
    {
        return std::unexpected( std::move( id.error() ) );
    }
    r.id = std::move( *id );

    auto pos = parseRequiredField<math::Vec2>( node, "position", path, parseVec2 );
    if( !pos )
    {
        return std::unexpected( std::move( pos.error() ) );
    }
    r.position = *pos;

    auto radius = parseRequiredField<float>( node, "radius", path, parseFloat );
    if( !radius )
    {
        return std::unexpected( std::move( radius.error() ) );
    }
    r.radius = *radius;

    auto pts = parseRequiredField<std::uint32_t>( node, "points", path, parseUint32 );
    if( !pts )
    {
        return std::unexpected( std::move( pts.error() ) );
    }
    r.points = *pts;

    auto tag = parseOptionalField<std::string>( node, "tag", path, std::string{}, parseString );
    if( !tag )
    {
        return std::unexpected( std::move( tag.error() ) );
    }
    r.tag = std::move( *tag );

    auto sound = parseOptionalField<std::string>( node, "soundKey", path, std::string{}, parseString );
    if( !sound )
    {
        return std::unexpected( std::move( sound.error() ) );
    }
    r.soundKey = std::move( *sound );

    auto lamp = parseOptionalField<std::string>( node, "lampTag", path, std::string{}, parseString );
    if( !lamp )
    {
        return std::unexpected( std::move( lamp.error() ) );
    }
    r.lampTag = std::move( *lamp );

    auto z = parseOptionalField<float>( node, "z", path, r.z, parseFloat );
    if( !z )
    {
        return std::unexpected( std::move( z.error() ) );
    }
    r.z = *z;

    auto h = parseOptionalField<float>( node, "height", path, r.height, parseFloat );
    if( !h )
    {
        return std::unexpected( std::move( h.error() ) );
    }
    r.height = *h;

    return r;
}

[[nodiscard]] ParseResult<SpinnerDefinition> parseSpinner( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    SpinnerDefinition sp{};
    auto id = parseRequiredField<std::string>( node, "id", path, parseString );
    if( !id )
    {
        return std::unexpected( std::move( id.error() ) );
    }
    sp.id = std::move( *id );

    auto center = parseRequiredField<math::Vec2>( node, "center", path, parseVec2 );
    if( !center )
    {
        return std::unexpected( std::move( center.error() ) );
    }
    sp.center = *center;

    auto width = parseRequiredField<float>( node, "width", path, parseFloat );
    if( !width )
    {
        return std::unexpected( std::move( width.error() ) );
    }
    sp.width = *width;

    auto angle = parseRequiredField<float>( node, "angleRad", path, parseFloat );
    if( !angle )
    {
        return std::unexpected( std::move( angle.error() ) );
    }
    sp.angleRad = *angle;

    auto pts = parseRequiredField<std::uint32_t>( node, "pointsPerSpin", path, parseUint32 );
    if( !pts )
    {
        return std::unexpected( std::move( pts.error() ) );
    }
    sp.pointsPerSpin = *pts;

    auto sound = parseOptionalField<std::string>( node, "soundKey", path, std::string{}, parseString );
    if( !sound )
    {
        return std::unexpected( std::move( sound.error() ) );
    }
    sp.soundKey = std::move( *sound );

    auto z = parseOptionalField<float>( node, "z", path, sp.z, parseFloat );
    if( !z )
    {
        return std::unexpected( std::move( z.error() ) );
    }
    sp.z = *z;

    auto h = parseOptionalField<float>( node, "height", path, sp.height, parseFloat );
    if( !h )
    {
        return std::unexpected( std::move( h.error() ) );
    }
    sp.height = *h;

    return sp;
}

[[nodiscard]] ParseResult<SaucerDefinition> parseSaucer( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    SaucerDefinition sc{};
    auto id = parseRequiredField<std::string>( node, "id", path, parseString );
    if( !id )
    {
        return std::unexpected( std::move( id.error() ) );
    }
    sc.id = std::move( *id );

    auto pos = parseRequiredField<math::Vec2>( node, "position", path, parseVec2 );
    if( !pos )
    {
        return std::unexpected( std::move( pos.error() ) );
    }
    sc.position = *pos;

    auto radius = parseRequiredField<float>( node, "radius", path, parseFloat );
    if( !radius )
    {
        return std::unexpected( std::move( radius.error() ) );
    }
    sc.radius = *radius;

    auto hold = parseRequiredField<float>( node, "holdSeconds", path, parseFloat );
    if( !hold )
    {
        return std::unexpected( std::move( hold.error() ) );
    }
    sc.holdSeconds = *hold;

    auto eject = parseRequiredField<math::Vec2>( node, "ejectVelocity", path, parseVec2 );
    if( !eject )
    {
        return std::unexpected( std::move( eject.error() ) );
    }
    sc.ejectVelocity = *eject;

    auto pts = parseRequiredField<std::uint32_t>( node, "points", path, parseUint32 );
    if( !pts )
    {
        return std::unexpected( std::move( pts.error() ) );
    }
    sc.points = *pts;

    auto sound = parseOptionalField<std::string>( node, "soundKey", path, std::string{}, parseString );
    if( !sound )
    {
        return std::unexpected( std::move( sound.error() ) );
    }
    sc.soundKey = std::move( *sound );

    auto lamp = parseOptionalField<std::string>( node, "lampTag", path, std::string{}, parseString );
    if( !lamp )
    {
        return std::unexpected( std::move( lamp.error() ) );
    }
    sc.lampTag = std::move( *lamp );

    auto z = parseOptionalField<float>( node, "z", path, sc.z, parseFloat );
    if( !z )
    {
        return std::unexpected( std::move( z.error() ) );
    }
    sc.z = *z;

    auto h = parseOptionalField<float>( node, "height", path, sc.height, parseFloat );
    if( !h )
    {
        return std::unexpected( std::move( h.error() ) );
    }
    sc.height = *h;

    return sc;
}

[[nodiscard]] ParseResult<DrainDefinition> parseDrain( const JsonValue& node, const std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    auto r = parseRequiredField<math::Rect>( node, "rect", path, parseRect );
    if( !r )
    {
        return std::unexpected( std::move( r.error() ) );
    }
    return DrainDefinition{ *r };
}

[[nodiscard]] ParseResult<LampMode> parseLampMode( const JsonValue& node, const std::string_view path )
{
    auto s = parseString( node, path );
    if( !s )
    {
        return std::unexpected( std::move( s.error() ) );
    }
    if( *s == "off" )
    {
        return LampMode::Off;
    }
    if( *s == "on" )
    {
        return LampMode::On;
    }
    if( *s == "blink" )
    {
        return LampMode::Blink;
    }
    if( *s == "pulse" )
    {
        return LampMode::Pulse;
    }
    return failAt( node, std::string( path ),
                   std::format( "invalid lamp mode '{}'; expected 'off', 'on', 'blink', or 'pulse'", *s ) );
}

[[nodiscard]] ParseResult<LampDefinition> parseLamp( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    LampDefinition l{};
    auto id = parseRequiredField<std::string>( node, "id", path, parseString );
    if( !id )
    {
        return std::unexpected( std::move( id.error() ) );
    }
    l.id = std::move( *id );

    auto pos = parseRequiredField<math::Vec2>( node, "position", path, parseVec2 );
    if( !pos )
    {
        return std::unexpected( std::move( pos.error() ) );
    }
    l.position = *pos;

    auto radius = parseRequiredField<float>( node, "radius", path, parseFloat );
    if( !radius )
    {
        return std::unexpected( std::move( radius.error() ) );
    }
    l.radius = *radius;

    auto color = parseRequiredField<Color>( node, "color", path, parseColor );
    if( !color )
    {
        return std::unexpected( std::move( color.error() ) );
    }
    l.color = *color;

    auto group = parseOptionalField<std::string>( node, "groupTag", path, std::string{}, parseString );
    if( !group )
    {
        return std::unexpected( std::move( group.error() ) );
    }
    l.groupTag = std::move( *group );

    auto mode = parseOptionalField<LampMode>( node, "initialMode", path, LampMode::Off, parseLampMode );
    if( !mode )
    {
        return std::unexpected( std::move( mode.error() ) );
    }
    l.initialMode = *mode;

    auto z = parseOptionalField<float>( node, "z", path, l.z, parseFloat );
    if( !z )
    {
        return std::unexpected( std::move( z.error() ) );
    }
    l.z = *z;

    auto h = parseOptionalField<float>( node, "height", path, l.height, parseFloat );
    if( !h )
    {
        return std::unexpected( std::move( h.error() ) );
    }
    l.height = *h;

    return l;
}

[[nodiscard]] ParseResult<RampDefinition> parseRamp( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    RampDefinition r{};
    auto id = parseRequiredField<std::string>( node, "id", path, parseString );
    if( !id )
    {
        return std::unexpected( std::move( id.error() ) );
    }
    r.id = std::move( *id );

    auto ptsField = requireField( node, "points", path );
    if( !ptsField )
    {
        return std::unexpected( std::move( ptsField.error() ) );
    }
    const std::string ptsPath = std::format( "{}.points", path );
    auto arr = expectArray( **ptsField, ptsPath );
    if( !arr )
    {
        return std::unexpected( std::move( arr.error() ) );
    }
    r.points.reserve( ( *arr )->size() );
    for( std::size_t i = 0; i < ( *arr )->size(); ++i )
    {
        auto pt = parseVec3( ( **arr )[i], std::format( "{}[{}]", ptsPath, i ) );
        if( !pt )
        {
            return std::unexpected( std::move( pt.error() ) );
        }
        r.points.push_back( *pt );
    }

    auto width = parseOptionalField<float>( node, "width", path, r.width, parseFloat );
    if( !width )
    {
        return std::unexpected( std::move( width.error() ) );
    }
    r.width = *width;

    auto wallHeight = parseOptionalField<float>( node, "wallHeight", path, r.wallHeight, parseFloat );
    if( !wallHeight )
    {
        return std::unexpected( std::move( wallHeight.error() ) );
    }
    r.wallHeight = *wallHeight;

    auto rest = parseOptionalField<float>( node, "restitution", path, r.restitution, parseFloat );
    if( !rest )
    {
        return std::unexpected( std::move( rest.error() ) );
    }
    r.restitution = *rest;

    auto fric = parseOptionalField<float>( node, "friction", path, r.friction, parseFloat );
    if( !fric )
    {
        return std::unexpected( std::move( fric.error() ) );
    }
    r.friction = *fric;

    auto oneWay = parseOptionalField<bool>( node, "oneWay", path, r.oneWay, parseBool );
    if( !oneWay )
    {
        return std::unexpected( std::move( oneWay.error() ) );
    }
    r.oneWay = *oneWay;

    auto transparent = parseOptionalField<bool>( node, "transparent", path, r.transparent, parseBool );
    if( !transparent )
    {
        return std::unexpected( std::move( transparent.error() ) );
    }
    r.transparent = *transparent;

    auto color = parseOptionalField<std::string>( node, "color", path, r.color, parseString );
    if( !color )
    {
        return std::unexpected( std::move( color.error() ) );
    }
    r.color = std::move( *color );

    auto ptsAwarded = parseOptionalField<std::uint32_t>( node, "pointsAwarded", path, r.pointsAwarded, parseUint32 );
    if( !ptsAwarded )
    {
        return std::unexpected( std::move( ptsAwarded.error() ) );
    }
    r.pointsAwarded = *ptsAwarded;

    auto sound = parseOptionalField<std::string>( node, "soundKey", path, r.soundKey, parseString );
    if( !sound )
    {
        return std::unexpected( std::move( sound.error() ) );
    }
    r.soundKey = std::move( *sound );

    auto lamp = parseOptionalField<std::string>( node, "lampTag", path, r.lampTag, parseString );
    if( !lamp )
    {
        return std::unexpected( std::move( lamp.error() ) );
    }
    r.lampTag = std::move( *lamp );

    return r;
}

[[nodiscard]] ParseResult<UpperPlayfieldDefinition> parseUpperPlayfield( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    UpperPlayfieldDefinition u{};
    auto id = parseRequiredField<std::string>( node, "id", path, parseString );
    if( !id )
    {
        return std::unexpected( std::move( id.error() ) );
    }
    u.id = std::move( *id );

    auto bounds = parseRequiredField<math::Rect>( node, "bounds", path, parseRect );
    if( !bounds )
    {
        return std::unexpected( std::move( bounds.error() ) );
    }
    u.bounds = *bounds;

    auto z = parseOptionalField<float>( node, "z", path, u.z, parseFloat );
    if( !z )
    {
        return std::unexpected( std::move( z.error() ) );
    }
    u.z = *z;

    auto thickness = parseOptionalField<float>( node, "thickness", path, u.thickness, parseFloat );
    if( !thickness )
    {
        return std::unexpected( std::move( thickness.error() ) );
    }
    u.thickness = *thickness;

    auto transparent = parseOptionalField<bool>( node, "transparent", path, u.transparent, parseBool );
    if( !transparent )
    {
        return std::unexpected( std::move( transparent.error() ) );
    }
    u.transparent = *transparent;

    auto opacity = parseOptionalField<float>( node, "opacity", path, u.opacity, parseFloat );
    if( !opacity )
    {
        return std::unexpected( std::move( opacity.error() ) );
    }
    u.opacity = *opacity;

    auto color = parseOptionalField<std::string>( node, "color", path, u.color, parseString );
    if( !color )
    {
        return std::unexpected( std::move( color.error() ) );
    }
    u.color = std::move( *color );

    return u;
}

[[nodiscard]] ParseResult<AudioAssetMap> parseAudioAssets( const JsonValue& node, std::string_view path )
{
    auto obj = expectObject( node, path );
    if( !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    AudioAssetMap map;
    for( const auto& [key, val] : **obj )
    {
        auto assetKey = parseString( val, std::format( "{}.{}", path, key ) );
        if( !assetKey )
        {
            return std::unexpected( std::move( assetKey.error() ) );
        }
        map.emplace( key, std::move( *assetKey ) );
    }
    return map;
}

[[nodiscard]] ParseResult<ScoringRules> parseScoringRules( const JsonValue& node, std::string_view path )
{
    if( auto obj = expectObject( node, path ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }
    ScoringRules rules{};
    auto combo = parseOptionalField<float>( node, "comboWindowSeconds", path, rules.comboWindowSeconds, parseFloat );
    if( !combo )
    {
        return std::unexpected( std::move( combo.error() ) );
    }
    rules.comboWindowSeconds = *combo;

    auto maxMult = parseOptionalField<std::uint32_t>( node, "maxMultiplier", path, rules.maxMultiplier, parseUint32 );
    if( !maxMult )
    {
        return std::unexpected( std::move( maxMult.error() ) );
    }
    rules.maxMultiplier = *maxMult;

    auto dropBonus = parseOptionalField<std::uint32_t>( node, "dropBankBonus", path, rules.dropBankBonus, parseUint32 );
    if( !dropBonus )
    {
        return std::unexpected( std::move( dropBonus.error() ) );
    }
    rules.dropBankBonus = *dropBonus;

    auto extraBall =
        parseOptionalField<std::uint32_t>( node, "extraBallScore", path, rules.extraBallScore, parseUint32 );
    if( !extraBall )
    {
        return std::unexpected( std::move( extraBall.error() ) );
    }
    rules.extraBallScore = *extraBall;

    auto trigger = parseOptionalField<std::string>( node, "multiballTriggerTag", path, std::string{}, parseString );
    if( !trigger )
    {
        return std::unexpected( std::move( trigger.error() ) );
    }
    rules.multiballTriggerTag = std::move( *trigger );

    auto mbCount =
        parseOptionalField<std::uint32_t>( node, "multiballBallCount", path, rules.multiballBallCount, parseUint32 );
    if( !mbCount )
    {
        return std::unexpected( std::move( mbCount.error() ) );
    }
    rules.multiballBallCount = *mbCount;

    return rules;
}

template <typename T, typename ElemParser>
[[nodiscard]] ParseResult<std::vector<T>> parseOptionalArray( const JsonValue& objNode, std::string_view key,
                                                              std::string_view parentPath,
                                                              const ElemParser& elemParser )
{
    std::vector<T> result;
    const JsonValue* f = objNode.findField( key );
    if( f == nullptr || f->isNull() )
    {
        return result;
    }
    const std::string arrayPath = std::format( "{}.{}", parentPath, key );
    auto arr = expectArray( *f, arrayPath );
    if( !arr )
    {
        return std::unexpected( std::move( arr.error() ) );
    }
    result.reserve( ( *arr )->size() );
    for( std::size_t i = 0; i < ( *arr )->size(); ++i )
    {
        auto elem = elemParser( ( **arr )[i], std::format( "{}[{}]", arrayPath, i ) );
        if( !elem )
        {
            return std::unexpected( std::move( elem.error() ) );
        }
        result.push_back( std::move( *elem ) );
    }
    return result;
}

template <typename T, typename ElemParser>
[[nodiscard]] ParseResult<std::vector<T>> parseRequiredArray( const JsonValue& objNode, std::string_view key,
                                                              std::string_view parentPath,
                                                              const ElemParser& elemParser )
{
    auto f = requireField( objNode, key, parentPath );
    if( !f )
    {
        return std::unexpected( std::move( f.error() ) );
    }
    const std::string arrayPath = std::format( "{}.{}", parentPath, key );
    auto arr = expectArray( **f, arrayPath );
    if( !arr )
    {
        return std::unexpected( std::move( arr.error() ) );
    }
    std::vector<T> result;
    result.reserve( ( *arr )->size() );
    for( std::size_t i = 0; i < ( *arr )->size(); ++i )
    {
        auto elem = elemParser( ( **arr )[i], std::format( "{}[{}]", arrayPath, i ) );
        if( !elem )
        {
            return std::unexpected( std::move( elem.error() ) );
        }
        result.push_back( std::move( *elem ) );
    }
    return result;
}

// --- Serialization helpers ---------------------------------------------------

[[nodiscard]] JsonValue makeNumber( double v ) noexcept
{
    return JsonValue{ .value = v, .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue makeString( std::string s )
{
    return JsonValue{ .value = std::move( s ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue makeBool( bool b ) noexcept
{
    return JsonValue{ .value = b, .line = 1U, .column = 1U };
}

[[nodiscard]] std::string formatColorHex( Color c )
{
    if( c.a == 255U )
    {
        return std::format( "#{:02X}{:02X}{:02X}", c.r, c.g, c.b );
    }
    return std::format( "#{:02X}{:02X}{:02X}{:02X}", c.r, c.g, c.b, c.a );
}

[[nodiscard]] JsonValue toJson( const math::Vec2 v )
{
    JsonObject obj;
    obj.emplace_back( "x", makeNumber( v.x ) );
    obj.emplace_back( "y", makeNumber( v.y ) );
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const math::Vec3 v )
{
    JsonObject obj;
    obj.emplace_back( "x", makeNumber( v.x ) );
    obj.emplace_back( "y", makeNumber( v.y ) );
    obj.emplace_back( "z", makeNumber( v.z ) );
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const math::Rect& r )
{
    JsonObject obj;
    obj.emplace_back( "min", toJson( r.min ) );
    obj.emplace_back( "max", toJson( r.max ) );
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const CameraPreset& cam )
{
    JsonObject obj;
    obj.emplace_back( "pitchDeg", makeNumber( cam.pitchDeg ) );
    obj.emplace_back( "yawDeg", makeNumber( cam.yawDeg ) );
    obj.emplace_back( "distance", makeNumber( cam.distance ) );
    obj.emplace_back( "fovDeg", makeNumber( cam.fovDeg ) );
    obj.emplace_back( "followBall", makeBool( cam.followBall ) );
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const PlayfieldConfig& pf )
{
    JsonObject obj;
    obj.emplace_back( "width", makeNumber( pf.width ) );
    obj.emplace_back( "height", makeNumber( pf.height ) );
    obj.emplace_back( "gravity", makeNumber( pf.gravity ) );
    obj.emplace_back( "friction", makeNumber( pf.friction ) );
    obj.emplace_back( "ballRadius", makeNumber( pf.ballRadius ) );
    obj.emplace_back( "ballMass", makeNumber( pf.ballMass ) );
    obj.emplace_back( "maxBallSpeed", makeNumber( pf.maxBallSpeed ) );
    obj.emplace_back( "tiltWarningThreshold", makeNumber( pf.tiltWarningThreshold ) );
    obj.emplace_back( "tiltLockoutThreshold", makeNumber( pf.tiltLockoutThreshold ) );
    obj.emplace_back( "ballsPerGame", makeNumber( static_cast<double>( pf.ballsPerGame ) ) );
    obj.emplace_back( "ballSaveSeconds", makeNumber( pf.ballSaveSeconds ) );
    obj.emplace_back( "playfieldDepth", makeNumber( pf.playfieldDepth ) );
    obj.emplace_back( "defaultCamera", toJson( pf.defaultCamera ) );
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const ThemeConfig& t )
{
    JsonObject obj;
    obj.emplace_back( "backgroundColor", makeString( formatColorHex( t.backgroundColor ) ) );
    obj.emplace_back( "primaryColor", makeString( formatColorHex( t.primaryColor ) ) );
    obj.emplace_back( "accentColor", makeString( formatColorHex( t.accentColor ) ) );
    obj.emplace_back( "railColor", makeString( formatColorHex( t.railColor ) ) );
    obj.emplace_back( "textColor", makeString( formatColorHex( t.textColor ) ) );
    if( t.backgroundAssetKey )
    {
        obj.emplace_back( "backgroundAssetKey", makeString( *t.backgroundAssetKey ) );
    }
    if( t.spriteAtlasAssetKey )
    {
        obj.emplace_back( "spriteAtlasAssetKey", makeString( *t.spriteAtlasAssetKey ) );
    }
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const WallDefinition& w )
{
    JsonObject obj;
    obj.emplace_back( "id", makeString( w.id ) );
    obj.emplace_back( "closed", makeBool( w.closed ) );
    JsonArray pts;
    pts.reserve( w.polyline.size() );
    for( const auto& pt : w.polyline )
    {
        pts.push_back( toJson( pt ) );
    }
    obj.emplace_back( "polyline", JsonValue{ .value = std::move( pts ), .line = 1U, .column = 1U } );
    obj.emplace_back( "restitution", makeNumber( w.restitution ) );
    obj.emplace_back( "friction", makeNumber( w.friction ) );
    if( w.color )
    {
        obj.emplace_back( "color", makeString( formatColorHex( *w.color ) ) );
    }
    if( !w.spriteTag.empty() )
    {
        obj.emplace_back( "spriteTag", makeString( w.spriteTag ) );
    }
    obj.emplace_back( "z", makeNumber( w.z ) );
    obj.emplace_back( "height", makeNumber( w.height ) );
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const ArcWallDefinition& a )
{
    JsonObject obj;
    obj.emplace_back( "id", makeString( a.id ) );
    obj.emplace_back( "center", toJson( a.center ) );
    obj.emplace_back( "radius", makeNumber( a.radius ) );
    obj.emplace_back( "startAngle", makeNumber( a.startAngle ) );
    obj.emplace_back( "endAngle", makeNumber( a.endAngle ) );
    obj.emplace_back( "restitution", makeNumber( a.restitution ) );
    obj.emplace_back( "friction", makeNumber( a.friction ) );
    obj.emplace_back( "z", makeNumber( a.z ) );
    obj.emplace_back( "height", makeNumber( a.height ) );
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const OneWayGateDefinition& g )
{
    JsonObject obj;
    obj.emplace_back( "id", makeString( g.id ) );
    obj.emplace_back( "start", toJson( g.start ) );
    obj.emplace_back( "end", toJson( g.end ) );
    obj.emplace_back( "allowedDirection", toJson( g.allowedDirection ) );
    obj.emplace_back( "z", makeNumber( g.z ) );
    obj.emplace_back( "height", makeNumber( g.height ) );
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const FlipperDefinition& f )
{
    JsonObject obj;
    obj.emplace_back( "id", makeString( f.id ) );
    obj.emplace_back( "side", makeString( f.side == FlipperSide::Left ? "left" : "right" ) );
    obj.emplace_back( "pivot", toJson( f.pivot ) );
    obj.emplace_back( "length", makeNumber( f.length ) );
    obj.emplace_back( "baseRadius", makeNumber( f.baseRadius ) );
    obj.emplace_back( "tipRadius", makeNumber( f.tipRadius ) );
    obj.emplace_back( "restAngleRad", makeNumber( f.restAngleRad ) );
    obj.emplace_back( "activeAngleRad", makeNumber( f.activeAngleRad ) );
    obj.emplace_back( "angularSpeedRadPerSec", makeNumber( f.angularSpeedRadPerSec ) );
    obj.emplace_back( "restitution", makeNumber( f.restitution ) );
    obj.emplace_back( "z", makeNumber( f.z ) );
    obj.emplace_back( "height", makeNumber( f.height ) );
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const PlungerDefinition& p )
{
    JsonObject obj;
    obj.emplace_back( "id", makeString( p.id ) );
    obj.emplace_back( "position", toJson( p.position ) );
    obj.emplace_back( "width", makeNumber( p.width ) );
    obj.emplace_back( "height", makeNumber( p.height ) );
    obj.emplace_back( "maxPullDistance", makeNumber( p.maxPullDistance ) );
    obj.emplace_back( "maxLaunchSpeed", makeNumber( p.maxLaunchSpeed ) );
    obj.emplace_back( "laneRect", toJson( p.laneRect ) );
    obj.emplace_back( "z", makeNumber( p.z ) );
    obj.emplace_back( "zHeight", makeNumber( p.zHeight ) );
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const BumperDefinition& b )
{
    JsonObject obj;
    obj.emplace_back( "id", makeString( b.id ) );
    obj.emplace_back( "position", toJson( b.position ) );
    obj.emplace_back( "radius", makeNumber( b.radius ) );
    obj.emplace_back( "kickImpulse", makeNumber( b.kickImpulse ) );
    obj.emplace_back( "points", makeNumber( static_cast<double>( b.points ) ) );
    if( !b.soundKey.empty() )
    {
        obj.emplace_back( "soundKey", makeString( b.soundKey ) );
    }
    if( !b.lampTag.empty() )
    {
        obj.emplace_back( "lampTag", makeString( b.lampTag ) );
    }
    obj.emplace_back( "z", makeNumber( b.z ) );
    obj.emplace_back( "height", makeNumber( b.height ) );
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const SlingshotDefinition& s )
{
    JsonObject obj;
    obj.emplace_back( "id", makeString( s.id ) );
    obj.emplace_back( "a", toJson( s.a ) );
    obj.emplace_back( "b", toJson( s.b ) );
    obj.emplace_back( "c", toJson( s.c ) );
    obj.emplace_back( "activeEdge", makeNumber( static_cast<double>( s.activeEdge ) ) );
    obj.emplace_back( "kickImpulse", makeNumber( s.kickImpulse ) );
    obj.emplace_back( "points", makeNumber( static_cast<double>( s.points ) ) );
    if( !s.soundKey.empty() )
    {
        obj.emplace_back( "soundKey", makeString( s.soundKey ) );
    }
    if( !s.lampTag.empty() )
    {
        obj.emplace_back( "lampTag", makeString( s.lampTag ) );
    }
    obj.emplace_back( "z", makeNumber( s.z ) );
    obj.emplace_back( "height", makeNumber( s.height ) );
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const TargetDefinition& t )
{
    JsonObject obj;
    obj.emplace_back( "id", makeString( t.id ) );
    obj.emplace_back( "start", toJson( t.start ) );
    obj.emplace_back( "end", toJson( t.end ) );
    obj.emplace_back( "kind", makeString( t.kind == TargetKind::Standup ? "standup" : "drop" ) );
    if( !t.bankId.empty() )
    {
        obj.emplace_back( "bankId", makeString( t.bankId ) );
    }
    obj.emplace_back( "points", makeNumber( static_cast<double>( t.points ) ) );
    if( !t.soundKey.empty() )
    {
        obj.emplace_back( "soundKey", makeString( t.soundKey ) );
    }
    if( !t.lampTag.empty() )
    {
        obj.emplace_back( "lampTag", makeString( t.lampTag ) );
    }
    obj.emplace_back( "z", makeNumber( t.z ) );
    obj.emplace_back( "height", makeNumber( t.height ) );
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const RolloverDefinition& r )
{
    JsonObject obj;
    obj.emplace_back( "id", makeString( r.id ) );
    obj.emplace_back( "position", toJson( r.position ) );
    obj.emplace_back( "radius", makeNumber( r.radius ) );
    obj.emplace_back( "points", makeNumber( static_cast<double>( r.points ) ) );
    if( !r.tag.empty() )
    {
        obj.emplace_back( "tag", makeString( r.tag ) );
    }
    if( !r.soundKey.empty() )
    {
        obj.emplace_back( "soundKey", makeString( r.soundKey ) );
    }
    if( !r.lampTag.empty() )
    {
        obj.emplace_back( "lampTag", makeString( r.lampTag ) );
    }
    obj.emplace_back( "z", makeNumber( r.z ) );
    obj.emplace_back( "height", makeNumber( r.height ) );
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const SpinnerDefinition& sp )
{
    JsonObject obj;
    obj.emplace_back( "id", makeString( sp.id ) );
    obj.emplace_back( "center", toJson( sp.center ) );
    obj.emplace_back( "width", makeNumber( sp.width ) );
    obj.emplace_back( "angleRad", makeNumber( sp.angleRad ) );
    obj.emplace_back( "pointsPerSpin", makeNumber( static_cast<double>( sp.pointsPerSpin ) ) );
    if( !sp.soundKey.empty() )
    {
        obj.emplace_back( "soundKey", makeString( sp.soundKey ) );
    }
    obj.emplace_back( "z", makeNumber( sp.z ) );
    obj.emplace_back( "height", makeNumber( sp.height ) );
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const SaucerDefinition& sc )
{
    JsonObject obj;
    obj.emplace_back( "id", makeString( sc.id ) );
    obj.emplace_back( "position", toJson( sc.position ) );
    obj.emplace_back( "radius", makeNumber( sc.radius ) );
    obj.emplace_back( "holdSeconds", makeNumber( sc.holdSeconds ) );
    obj.emplace_back( "ejectVelocity", toJson( sc.ejectVelocity ) );
    obj.emplace_back( "points", makeNumber( static_cast<double>( sc.points ) ) );
    if( !sc.soundKey.empty() )
    {
        obj.emplace_back( "soundKey", makeString( sc.soundKey ) );
    }
    if( !sc.lampTag.empty() )
    {
        obj.emplace_back( "lampTag", makeString( sc.lampTag ) );
    }
    obj.emplace_back( "z", makeNumber( sc.z ) );
    obj.emplace_back( "height", makeNumber( sc.height ) );
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const DrainDefinition& d )
{
    JsonObject obj;
    obj.emplace_back( "rect", toJson( d.rect ) );
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] std::string_view lampModeString( const LampMode mode ) noexcept
{
    switch( mode )
    {
    case LampMode::Off:
        return "off";
    case LampMode::On:
        return "on";
    case LampMode::Blink:
        return "blink";
    case LampMode::Pulse:
        return "pulse";
    }
    return "off";
}

[[nodiscard]] JsonValue toJson( const LampDefinition& l )
{
    JsonObject obj;
    obj.emplace_back( "id", makeString( l.id ) );
    obj.emplace_back( "position", toJson( l.position ) );
    obj.emplace_back( "radius", makeNumber( l.radius ) );
    obj.emplace_back( "color", makeString( formatColorHex( l.color ) ) );
    if( !l.groupTag.empty() )
    {
        obj.emplace_back( "groupTag", makeString( l.groupTag ) );
    }
    obj.emplace_back( "initialMode", makeString( std::string( lampModeString( l.initialMode ) ) ) );
    obj.emplace_back( "z", makeNumber( l.z ) );
    obj.emplace_back( "height", makeNumber( l.height ) );
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const RampDefinition& r )
{
    JsonObject obj;
    obj.emplace_back( "id", makeString( r.id ) );
    JsonArray pts;
    pts.reserve( r.points.size() );
    for( const auto& pt : r.points )
    {
        pts.push_back( toJson( pt ) );
    }
    obj.emplace_back( "points", JsonValue{ .value = std::move( pts ), .line = 1U, .column = 1U } );
    obj.emplace_back( "width", makeNumber( r.width ) );
    obj.emplace_back( "wallHeight", makeNumber( r.wallHeight ) );
    obj.emplace_back( "restitution", makeNumber( r.restitution ) );
    obj.emplace_back( "friction", makeNumber( r.friction ) );
    obj.emplace_back( "oneWay", makeBool( r.oneWay ) );
    obj.emplace_back( "transparent", makeBool( r.transparent ) );
    obj.emplace_back( "color", makeString( r.color ) );
    obj.emplace_back( "pointsAwarded", makeNumber( static_cast<double>( r.pointsAwarded ) ) );
    if( !r.soundKey.empty() )
    {
        obj.emplace_back( "soundKey", makeString( r.soundKey ) );
    }
    if( !r.lampTag.empty() )
    {
        obj.emplace_back( "lampTag", makeString( r.lampTag ) );
    }
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const UpperPlayfieldDefinition& u )
{
    JsonObject obj;
    obj.emplace_back( "id", makeString( u.id ) );
    obj.emplace_back( "bounds", toJson( u.bounds ) );
    obj.emplace_back( "z", makeNumber( u.z ) );
    obj.emplace_back( "thickness", makeNumber( u.thickness ) );
    obj.emplace_back( "transparent", makeBool( u.transparent ) );
    obj.emplace_back( "opacity", makeNumber( u.opacity ) );
    obj.emplace_back( "color", makeString( u.color ) );
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const AudioAssetMap& assets )
{
    JsonObject obj;
    for( const auto& [eventKey, assetKey] : assets )
    {
        obj.emplace_back( eventKey, makeString( assetKey ) );
    }
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

[[nodiscard]] JsonValue toJson( const ScoringRules& rules )
{
    JsonObject obj;
    obj.emplace_back( "comboWindowSeconds", makeNumber( rules.comboWindowSeconds ) );
    obj.emplace_back( "maxMultiplier", makeNumber( static_cast<double>( rules.maxMultiplier ) ) );
    obj.emplace_back( "dropBankBonus", makeNumber( static_cast<double>( rules.dropBankBonus ) ) );
    obj.emplace_back( "extraBallScore", makeNumber( static_cast<double>( rules.extraBallScore ) ) );
    if( !rules.multiballTriggerTag.empty() )
    {
        obj.emplace_back( "multiballTriggerTag", makeString( rules.multiballTriggerTag ) );
    }
    obj.emplace_back( "multiballBallCount", makeNumber( static_cast<double>( rules.multiballBallCount ) ) );
    return JsonValue{ .value = std::move( obj ), .line = 1U, .column = 1U };
}

template <typename T> [[nodiscard]] JsonValue toJsonArray( const std::vector<T>& items )
{
    JsonArray arr;
    arr.reserve( items.size() );
    for( const auto& item : items )
    {
        arr.push_back( toJson( item ) );
    }
    return JsonValue{ .value = std::move( arr ), .line = 1U, .column = 1U };
}

} // namespace

std::expected<TableDefinition, TableParseError> parseTableDefinition( std::string_view json )
{
    auto parsed = detail::parseJson( json );
    if( !parsed )
    {
        return std::unexpected( TableParseError{ .message = std::move( parsed.error() ).message,
                                                 .line = parsed.error().line,
                                                 .column = parsed.error().column,
                                                 .path = "$" } );
    }

    const JsonValue& root = *parsed;
    if( auto obj = expectObject( root, "$" ); !obj )
    {
        return std::unexpected( std::move( obj.error() ) );
    }

    TableDefinition table{};

    auto version = parseRequiredField<std::uint32_t>( root, "schemaVersion", "$", parseUint32 );
    if( !version )
    {
        return std::unexpected( std::move( version.error() ) );
    }
    table.schemaVersion = *version;

    auto id = parseRequiredField<std::string>( root, "id", "$", parseString );
    if( !id )
    {
        return std::unexpected( std::move( id.error() ) );
    }
    table.id = std::move( *id );

    auto name = parseRequiredField<std::string>( root, "name", "$", parseString );
    if( !name )
    {
        return std::unexpected( std::move( name.error() ) );
    }
    table.name = std::move( *name );

    auto author = parseOptionalField<std::string>( root, "author", "$", std::string{}, parseString );
    if( !author )
    {
        return std::unexpected( std::move( author.error() ) );
    }
    table.author = std::move( *author );

    auto pf = parseRequiredField<PlayfieldConfig>( root, "playfield", "$", parsePlayfield );
    if( !pf )
    {
        return std::unexpected( std::move( pf.error() ) );
    }
    table.playfield = *pf;

    auto theme = parseRequiredField<ThemeConfig>( root, "theme", "$", parseTheme );
    if( !theme )
    {
        return std::unexpected( std::move( theme.error() ) );
    }
    table.theme = std::move( *theme );

    auto walls = parseRequiredArray<WallDefinition>( root, "walls", "$", parseWall );
    if( !walls )
    {
        return std::unexpected( std::move( walls.error() ) );
    }
    table.walls = std::move( *walls );

    auto arcWalls = parseOptionalArray<ArcWallDefinition>( root, "arcWalls", "$", parseArcWall );
    if( !arcWalls )
    {
        return std::unexpected( std::move( arcWalls.error() ) );
    }
    table.arcWalls = std::move( *arcWalls );

    auto gates = parseOptionalArray<OneWayGateDefinition>( root, "oneWayGates", "$", parseOneWayGate );
    if( !gates )
    {
        return std::unexpected( std::move( gates.error() ) );
    }
    table.oneWayGates = std::move( *gates );

    auto flippers = parseRequiredArray<FlipperDefinition>( root, "flippers", "$", parseFlipper );
    if( !flippers )
    {
        return std::unexpected( std::move( flippers.error() ) );
    }
    table.flippers = std::move( *flippers );

    auto plunger = parseRequiredField<PlungerDefinition>( root, "plunger", "$", parsePlunger );
    if( !plunger )
    {
        return std::unexpected( std::move( plunger.error() ) );
    }
    table.plunger = std::move( *plunger );

    auto bumpers = parseOptionalArray<BumperDefinition>( root, "bumpers", "$", parseBumper );
    if( !bumpers )
    {
        return std::unexpected( std::move( bumpers.error() ) );
    }
    table.bumpers = std::move( *bumpers );

    auto slingshots = parseOptionalArray<SlingshotDefinition>( root, "slingshots", "$", parseSlingshot );
    if( !slingshots )
    {
        return std::unexpected( std::move( slingshots.error() ) );
    }
    table.slingshots = std::move( *slingshots );

    auto targets = parseOptionalArray<TargetDefinition>( root, "targets", "$", parseTarget );
    if( !targets )
    {
        return std::unexpected( std::move( targets.error() ) );
    }
    table.targets = std::move( *targets );

    auto rollovers = parseOptionalArray<RolloverDefinition>( root, "rollovers", "$", parseRollover );
    if( !rollovers )
    {
        return std::unexpected( std::move( rollovers.error() ) );
    }
    table.rollovers = std::move( *rollovers );

    auto spinners = parseOptionalArray<SpinnerDefinition>( root, "spinners", "$", parseSpinner );
    if( !spinners )
    {
        return std::unexpected( std::move( spinners.error() ) );
    }
    table.spinners = std::move( *spinners );

    auto saucers = parseOptionalArray<SaucerDefinition>( root, "saucers", "$", parseSaucer );
    if( !saucers )
    {
        return std::unexpected( std::move( saucers.error() ) );
    }
    table.saucers = std::move( *saucers );

    auto drain = parseRequiredField<DrainDefinition>( root, "drain", "$", parseDrain );
    if( !drain )
    {
        return std::unexpected( std::move( drain.error() ) );
    }
    table.drain = *drain;

    auto lamps = parseOptionalArray<LampDefinition>( root, "lamps", "$", parseLamp );
    if( !lamps )
    {
        return std::unexpected( std::move( lamps.error() ) );
    }
    table.lamps = std::move( *lamps );

    auto audioAssets = parseOptionalField<AudioAssetMap>( root, "audioAssets", "$", AudioAssetMap{}, parseAudioAssets );
    if( !audioAssets )
    {
        return std::unexpected( std::move( audioAssets.error() ) );
    }
    table.audioAssets = std::move( *audioAssets );

    auto scoringRules =
        parseOptionalField<ScoringRules>( root, "scoringRules", "$", ScoringRules{}, parseScoringRules );
    if( !scoringRules )
    {
        return std::unexpected( std::move( scoringRules.error() ) );
    }
    table.scoringRules = std::move( *scoringRules );

    auto ramps = parseOptionalArray<RampDefinition>( root, "ramps", "$", parseRamp );
    if( !ramps )
    {
        return std::unexpected( std::move( ramps.error() ) );
    }
    table.ramps = std::move( *ramps );

    auto upperPlayfields =
        parseOptionalArray<UpperPlayfieldDefinition>( root, "upperPlayfields", "$", parseUpperPlayfield );
    if( !upperPlayfields )
    {
        return std::unexpected( std::move( upperPlayfields.error() ) );
    }
    table.upperPlayfields = std::move( *upperPlayfields );

    return table;
}

std::string serializeTableDefinition( const TableDefinition& table )
{
    JsonObject root;
    root.emplace_back( "schemaVersion", makeNumber( static_cast<double>( table.schemaVersion ) ) );
    root.emplace_back( "id", makeString( table.id ) );
    root.emplace_back( "name", makeString( table.name ) );
    if( !table.author.empty() )
    {
        root.emplace_back( "author", makeString( table.author ) );
    }
    root.emplace_back( "playfield", toJson( table.playfield ) );
    root.emplace_back( "theme", toJson( table.theme ) );
    root.emplace_back( "walls", toJsonArray( table.walls ) );
    root.emplace_back( "arcWalls", toJsonArray( table.arcWalls ) );
    root.emplace_back( "oneWayGates", toJsonArray( table.oneWayGates ) );
    root.emplace_back( "flippers", toJsonArray( table.flippers ) );
    root.emplace_back( "plunger", toJson( table.plunger ) );
    root.emplace_back( "bumpers", toJsonArray( table.bumpers ) );
    root.emplace_back( "slingshots", toJsonArray( table.slingshots ) );
    root.emplace_back( "targets", toJsonArray( table.targets ) );
    root.emplace_back( "rollovers", toJsonArray( table.rollovers ) );
    root.emplace_back( "spinners", toJsonArray( table.spinners ) );
    root.emplace_back( "saucers", toJsonArray( table.saucers ) );
    root.emplace_back( "drain", toJson( table.drain ) );
    root.emplace_back( "lamps", toJsonArray( table.lamps ) );
    root.emplace_back( "audioAssets", toJson( table.audioAssets ) );
    root.emplace_back( "scoringRules", toJson( table.scoringRules ) );
    root.emplace_back( "ramps", toJsonArray( table.ramps ) );
    root.emplace_back( "upperPlayfields", toJsonArray( table.upperPlayfields ) );

    return detail::serializeJson( JsonValue{ .value = std::move( root ), .line = 1U, .column = 1U }, 2 );
}

} // namespace pck::core::table
