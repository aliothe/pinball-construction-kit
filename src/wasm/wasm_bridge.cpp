// Thin Imperative Shell C ABI bridge exposing PinballEngine to WebAssembly / JS.

#include <pck/core/ecs/events.hpp>
#include <pck/core/ecs/scheduler.hpp>
#include <pck/core/pinball_engine.hpp>
#include <pck/core/snapshot/render_snapshot.hpp>
#include <pck/core/table/table_definition.hpp>

#include <array>
#include <charconv>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

namespace
{

constexpr float kFixedStepDt = 1.0F / 240.0F;
constexpr std::uint32_t kMaxStepsPerCall = 8U;

struct WasmEngineInstance
{
    pck::core::PinballEngine engine{};
    pck::core::ecs::InputSnapshot input{};
    float accumulator{ 0.0F };
    std::string lastError{};
    std::string cachedSnapshotJson{};
    std::string cachedAudioJson{};
};

std::unordered_map<std::uint32_t, std::unique_ptr<WasmEngineInstance>>& instanceRegistry()
{
    static std::unordered_map<std::uint32_t, std::unique_ptr<WasmEngineInstance>> instances;
    return instances;
}

std::uint32_t& nextHandleId() noexcept
{
    static std::uint32_t nextId = 1U;
    return nextId;
}

[[nodiscard]] WasmEngineInstance* findInstance( const std::uint32_t handle )
{
    auto& instances = instanceRegistry();
    const auto it = instances.find( handle );
    return it == instances.end() ? nullptr : it->second.get();
}

void appendJsonString( std::string& out, const std::string_view text )
{
    out.push_back( '"' );
    for( const char ch : text )
    {
        const auto uch = static_cast<unsigned char>( ch );
        switch( uch )
        {
        case '"':
            out.append( "\\\"" );
            break;
        case '\\':
            out.append( "\\\\" );
            break;
        case '\b':
            out.append( "\\b" );
            break;
        case '\f':
            out.append( "\\f" );
            break;
        case '\n':
            out.append( "\\n" );
            break;
        case '\r':
            out.append( "\\r" );
            break;
        case '\t':
            out.append( "\\t" );
            break;
        default:
            if( uch < 0x20U )
            {
                out.append( std::format( "\\u{:04x}", static_cast<unsigned int>( uch ) ) );
            }
            else
            {
                out.push_back( ch );
            }
            break;
        }
    }
    out.push_back( '"' );
}

void appendJsonFloat( std::string& out, const float value )
{
    if( !std::isfinite( value ) || value == 0.0F )
    {
        out.push_back( '0' );
        return;
    }
    std::array<char, 64> buf{};
    if( const auto [ptr, ec] = std::to_chars( buf.data(), buf.data() + buf.size(), static_cast<double>( value ) );
        ec == std::errc{} )
    {
        out.append( buf.data(), ptr );
    }
    else
    {
        out.push_back( '0' );
    }
}

void appendJsonUint( std::string& out, const std::uint64_t value )
{
    std::array<char, 32> buf{};
    if( const auto [ptr, ec] = std::to_chars( buf.data(), buf.data() + buf.size(), value ); ec == std::errc{} )
    {
        out.append( buf.data(), ptr );
    }
    else
    {
        out.push_back( '0' );
    }
}

void appendJsonBool( std::string& out, const bool value )
{
    out.append( value ? "true" : "false" );
}

void appendJsonVec2( std::string& out, const pck::core::math::Vec2 v )
{
    out.append( "{\"x\":" );
    appendJsonFloat( out, v.x );
    out.append( ",\"y\":" );
    appendJsonFloat( out, v.y );
    out.push_back( '}' );
}

[[nodiscard]] std::string_view phaseName( const pck::core::snapshot::GamePhase phase ) noexcept
{
    using pck::core::snapshot::GamePhase;
    switch( phase )
    {
    case GamePhase::Attract:
        return "Attract";
    case GamePhase::ReadyToLaunch:
        return "ReadyToLaunch";
    case GamePhase::BallInPlay:
        return "BallInPlay";
    case GamePhase::BallDrained:
        return "BallDrained";
    case GamePhase::GameOver:
        return "GameOver";
    }
    return "Attract";
}

[[nodiscard]] std::string_view flipperSideName( const pck::core::table::FlipperSide side ) noexcept
{
    return side == pck::core::table::FlipperSide::Left ? "Left" : "Right";
}

[[nodiscard]] std::string_view targetKindName( const pck::core::table::TargetKind kind ) noexcept
{
    return kind == pck::core::table::TargetKind::Standup ? "Standup" : "Drop";
}

template <typename Range, typename EmitFn> void appendJsonArray( std::string& out, const Range& items, EmitFn&& emit )
{
    out.push_back( '[' );
    bool first = true;
    for( const auto& item : items )
    {
        if( !first )
        {
            out.push_back( ',' );
        }
        first = false;
        emit( out, item );
    }
    out.push_back( ']' );
}

[[nodiscard]] std::string serializeRenderSnapshot( const pck::core::snapshot::RenderSnapshot& snap )
{
    std::string out;
    out.reserve( 4096U );

    out.append( "{\"tickIndex\":" );
    appendJsonUint( out, snap.tickIndex );
    out.append( ",\"elapsedSeconds\":" );
    appendJsonFloat( out, snap.elapsedSeconds );

    out.append( R"(,"hud":{"score":)" );
    appendJsonUint( out, snap.hud.score );
    out.append( ",\"highScore\":" );
    appendJsonUint( out, snap.hud.highScore );
    out.append( ",\"ballNumber\":" );
    appendJsonUint( out, snap.hud.ballNumber );
    out.append( ",\"ballsRemaining\":" );
    appendJsonUint( out, snap.hud.ballsRemaining );
    out.append( ",\"totalBalls\":" );
    appendJsonUint( out, snap.hud.totalBalls );
    out.append( ",\"multiplier\":" );
    appendJsonUint( out, snap.hud.multiplier );
    out.append( ",\"comboCount\":" );
    appendJsonUint( out, snap.hud.comboCount );
    out.append( ",\"activeBallCount\":" );
    appendJsonUint( out, snap.hud.activeBallCount );
    out.append( ",\"phase\":" );
    appendJsonString( out, phaseName( snap.hud.phase ) );
    out.append( ",\"ballSaveActive\":" );
    appendJsonBool( out, snap.hud.ballSaveActive );
    out.append( ",\"ballSaveRemainingSeconds\":" );
    appendJsonFloat( out, snap.hud.ballSaveRemainingSeconds );
    out.append( ",\"tilted\":" );
    appendJsonBool( out, snap.hud.tilted );
    out.append( ",\"tiltWarnings\":" );
    appendJsonUint( out, snap.hud.tiltWarnings );
    out.append( ",\"statusBanner\":" );
    appendJsonString( out, snap.hud.statusBanner );
    out.push_back( '}' );

    out.append( ",\"balls\":" );
    appendJsonArray( out, snap.balls,
                     []( std::string& buf, const auto& b )
                     {
                         buf.append( R"({"position":{"x":)" );
                         appendJsonFloat( buf, b.position.x );
                         buf.append( ",\"y\":" );
                         appendJsonFloat( buf, b.position.y );
                         buf.append( ",\"z\":" );
                         appendJsonFloat( buf, b.z );
                         buf.append( "},\"radius\":" );
                         appendJsonFloat( buf, b.radius );
                         buf.append( R"(,"velocity":{"x":)" );
                         appendJsonFloat( buf, b.velocity.x );
                         buf.append( ",\"y\":" );
                         appendJsonFloat( buf, b.velocity.y );
                         buf.append( ",\"vz\":" );
                         appendJsonFloat( buf, b.vz );
                         buf.append( "}}" );
                     } );

    out.append( ",\"flippers\":" );
    appendJsonArray( out, snap.flippers,
                     []( std::string& buf, const auto& f )
                     {
                         buf.append( "{\"id\":" );
                         appendJsonString( buf, f.id );
                         buf.append( ",\"side\":" );
                         appendJsonString( buf, flipperSideName( f.side ) );
                         buf.append( ",\"pivot\":" );
                         appendJsonVec2( buf, f.pivot );
                         buf.append( ",\"length\":" );
                         appendJsonFloat( buf, f.length );
                         buf.append( ",\"baseRadius\":" );
                         appendJsonFloat( buf, f.baseRadius );
                         buf.append( ",\"tipRadius\":" );
                         appendJsonFloat( buf, f.tipRadius );
                         buf.append( ",\"currentAngleRad\":" );
                         appendJsonFloat( buf, f.currentAngleRad );
                         buf.push_back( '}' );
                     } );

    out.append( ",\"plungers\":" );
    appendJsonArray( out, snap.plungers,
                     []( std::string& buf, const auto& p )
                     {
                         buf.append( "{\"id\":" );
                         appendJsonString( buf, p.id );
                         buf.append( ",\"position\":" );
                         appendJsonVec2( buf, p.position );
                         buf.append( ",\"width\":" );
                         appendJsonFloat( buf, p.width );
                         buf.append( ",\"height\":" );
                         appendJsonFloat( buf, p.height );
                         buf.append( ",\"pullRatio\":" );
                         appendJsonFloat( buf, p.pullRatio );
                         buf.push_back( '}' );
                     } );

    out.append( ",\"bumpers\":" );
    appendJsonArray( out, snap.bumpers,
                     []( std::string& buf, const auto& b )
                     {
                         buf.append( "{\"id\":" );
                         appendJsonString( buf, b.id );
                         buf.append( ",\"position\":" );
                         appendJsonVec2( buf, b.position );
                         buf.append( ",\"radius\":" );
                         appendJsonFloat( buf, b.radius );
                         buf.append( ",\"flashIntensity\":" );
                         appendJsonFloat( buf, b.flashIntensity );
                         buf.push_back( '}' );
                     } );

    out.append( ",\"slingshots\":" );
    appendJsonArray( out, snap.slingshots,
                     []( std::string& buf, const auto& s )
                     {
                         buf.append( "{\"id\":" );
                         appendJsonString( buf, s.id );
                         buf.append( ",\"flashIntensity\":" );
                         appendJsonFloat( buf, s.flashIntensity );
                         buf.push_back( '}' );
                     } );

    out.append( ",\"targets\":" );
    appendJsonArray( out, snap.targets,
                     []( std::string& buf, const auto& t )
                     {
                         buf.append( "{\"id\":" );
                         appendJsonString( buf, t.id );
                         buf.append( ",\"kind\":" );
                         appendJsonString( buf, targetKindName( t.kind ) );
                         buf.append( ",\"bankId\":" );
                         appendJsonString( buf, t.bankId );
                         buf.append( ",\"dropped\":" );
                         appendJsonBool( buf, t.dropped );
                         buf.append( ",\"flashIntensity\":" );
                         appendJsonFloat( buf, t.flashIntensity );
                         buf.push_back( '}' );
                     } );

    out.append( ",\"rollovers\":" );
    appendJsonArray( out, snap.rollovers,
                     []( std::string& buf, const auto& r )
                     {
                         buf.append( "{\"id\":" );
                         appendJsonString( buf, r.id );
                         buf.append( ",\"occupied\":" );
                         appendJsonBool( buf, r.occupied );
                         buf.append( ",\"flashIntensity\":" );
                         appendJsonFloat( buf, r.flashIntensity );
                         buf.push_back( '}' );
                     } );

    out.append( ",\"spinners\":" );
    appendJsonArray( out, snap.spinners,
                     []( std::string& buf, const auto& sp )
                     {
                         buf.append( "{\"id\":" );
                         appendJsonString( buf, sp.id );
                         buf.append( ",\"spinAngleRad\":" );
                         appendJsonFloat( buf, sp.spinAngleRad );
                         buf.append( ",\"spinVelocity\":" );
                         appendJsonFloat( buf, sp.spinVelocity );
                         buf.push_back( '}' );
                     } );

    out.append( ",\"saucers\":" );
    appendJsonArray( out, snap.saucers,
                     []( std::string& buf, const auto& sc )
                     {
                         buf.append( "{\"id\":" );
                         appendJsonString( buf, sc.id );
                         buf.append( ",\"hasBall\":" );
                         appendJsonBool( buf, sc.hasBall );
                         buf.append( ",\"flashIntensity\":" );
                         appendJsonFloat( buf, sc.flashIntensity );
                         buf.push_back( '}' );
                     } );

    out.append( ",\"lamps\":" );
    appendJsonArray( out, snap.lamps,
                     []( std::string& buf, const auto& l )
                     {
                         buf.append( "{\"id\":" );
                         appendJsonString( buf, l.id );
                         buf.append( ",\"position\":" );
                         appendJsonVec2( buf, l.position );
                         buf.append( ",\"radius\":" );
                         appendJsonFloat( buf, l.radius );
                         buf.append( ",\"color\":" );
                         appendJsonString( buf, l.color );
                         buf.append( ",\"groupTag\":" );
                         appendJsonString( buf, l.groupTag );
                         buf.append( ",\"intensity\":" );
                         appendJsonFloat( buf, l.intensity );
                         buf.push_back( '}' );
                     } );

    out.push_back( '}' );
    return out;
}

[[nodiscard]] std::string serializeAudioCues( const std::vector<pck::core::snapshot::AudioCue>& cues )
{
    std::string out;
    out.reserve( 256U );
    appendJsonArray( out, cues,
                     []( std::string& buf, const auto& cue )
                     {
                         buf.append( "{\"soundKey\":" );
                         appendJsonString( buf, cue.soundKey );
                         buf.append( ",\"volume\":" );
                         appendJsonFloat( buf, cue.volume );
                         buf.append( ",\"pitch\":" );
                         appendJsonFloat( buf, cue.pitch );
                         buf.push_back( '}' );
                     } );
    return out;
}

} // namespace

extern "C"
{

    std::uint32_t pck_engine_create()
    {
        auto instance = std::make_unique<WasmEngineInstance>();
        const std::uint32_t handle = nextHandleId()++;
        instanceRegistry().emplace( handle, std::move( instance ) );
        return handle;
    }

    void pck_engine_destroy( const std::uint32_t handle )
    {
        instanceRegistry().erase( handle );
    }

    int pck_engine_load_table_json( const std::uint32_t handle, const char* json )
    {
        auto* inst = findInstance( handle );
        if( inst == nullptr )
        {
            return 0;
        }
        if( json == nullptr )
        {
            inst->lastError = "null JSON pointer";
            return 0;
        }
        if( auto res = inst->engine.loadTableJson( std::string_view{ json } ); !res.has_value() )
        {
            inst->lastError = std::move( res.error() );
            return 0;
        }
        inst->accumulator = 0.0F;
        inst->input = pck::core::ecs::InputSnapshot{};
        inst->lastError.clear();
        return 1;
    }

    const char* pck_engine_last_error( const std::uint32_t handle )
    {
        const auto* inst = findInstance( handle );
        return inst == nullptr ? "invalid engine handle" : inst->lastError.c_str();
    }

    void pck_engine_start_game( const std::uint32_t handle )
    {
        if( auto* inst = findInstance( handle ) )
        {
            inst->accumulator = 0.0F;
            inst->engine.startGame();
        }
    }

    void pck_engine_reset_game( const std::uint32_t handle )
    {
        if( auto* inst = findInstance( handle ) )
        {
            inst->accumulator = 0.0F;
            inst->engine.resetGame();
        }
    }

    void pck_engine_set_input( const std::uint32_t handle, const int leftFlipperHeld, const int rightFlipperHeld,
                               const float plungerPull, const int plungerReleased, const int nudgeLeft,
                               const int nudgeRight, const int nudgeUp, const int startPressed,
                               const int restartPressed )
    {
        if( auto* inst = findInstance( handle ) )
        {
            inst->input.leftFlipperHeld = leftFlipperHeld != 0;
            inst->input.rightFlipperHeld = rightFlipperHeld != 0;
            inst->input.plungerPull = std::isfinite( plungerPull ) ? plungerPull : 0.0F;
            inst->input.plungerReleased = plungerReleased != 0;
            inst->input.nudgeLeft = nudgeLeft != 0;
            inst->input.nudgeRight = nudgeRight != 0;
            inst->input.nudgeUp = nudgeUp != 0;
            inst->input.startPressed = startPressed != 0;
            inst->input.restartPressed = restartPressed != 0;
        }
    }

    std::uint32_t pck_engine_step( const std::uint32_t handle, const float deltaSeconds )
    {
        auto* inst = findInstance( handle );
        if( inst == nullptr || !std::isfinite( deltaSeconds ) || deltaSeconds <= 0.0F )
        {
            return 0U;
        }
        const auto [steps, remainder] =
            pck::core::ecs::planFixedSteps( inst->accumulator, deltaSeconds, kFixedStepDt, kMaxStepsPerCall );
        inst->accumulator = remainder;
        for( std::uint32_t i = 0U; i < steps; ++i )
        {
            inst->engine.step( kFixedStepDt, inst->input );
            if( inst->input.plungerReleased )
            {
                inst->input.plungerReleased = false;
                inst->input.plungerPull = 0.0F;
            }
        }
        return steps;
    }

    const char* pck_engine_render_snapshot_json( const std::uint32_t handle )
    {
        auto* inst = findInstance( handle );
        if( inst == nullptr )
        {
            return "{}";
        }
        inst->cachedSnapshotJson = serializeRenderSnapshot( inst->engine.renderSnapshot() );
        return inst->cachedSnapshotJson.c_str();
    }

    const char* pck_engine_drain_audio_cues_json( const std::uint32_t handle )
    {
        auto* inst = findInstance( handle );
        if( inst == nullptr )
        {
            return "[]";
        }
        inst->cachedAudioJson = serializeAudioCues( inst->engine.drainAudioCues() );
        return inst->cachedAudioJson.c_str();
    }

} // extern "C"
