#pragma once

// Immutable plain-data domain types describing a pinball table asset (Functional Core).

#include <pck/core/math/vec2.hpp>
#include <pck/core/math/vec3.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace pck::core::table
{

inline constexpr std::uint32_t kMinSchemaVersion = 1U;
inline constexpr std::uint32_t kCurrentSchemaVersion = 2U;

struct Color
{
    std::uint8_t r{};
    std::uint8_t g{};
    std::uint8_t b{};
    std::uint8_t a{ 255U };

    [[nodiscard]] friend constexpr bool operator==( const Color&, const Color& ) noexcept = default;
};

struct CameraPreset
{
    float pitchDeg{ 48.0F };
    float yawDeg{ 0.0F };
    float distance{ 920.0F };
    float fovDeg{ 42.0F };
    bool followBall{ false };

    [[nodiscard]] friend constexpr bool operator==( const CameraPreset&, const CameraPreset& ) noexcept = default;
};

struct PlayfieldConfig
{
    float width{ 400.0F };
    float height{ 800.0F };
    float gravity{ 780.0F };
    float friction{ 0.015F };
    float ballRadius{ 10.0F };
    float ballMass{ 1.0F };
    float maxBallSpeed{ 1800.0F };
    float tiltWarningThreshold{ 2.0F };
    float tiltLockoutThreshold{ 3.5F };
    std::uint32_t ballsPerGame{ 3U };
    float ballSaveSeconds{ 10.0F };
    float playfieldDepth{ 32.0F };
    CameraPreset defaultCamera{};

    [[nodiscard]] friend constexpr bool operator==( const PlayfieldConfig&, const PlayfieldConfig& ) noexcept = default;
};

struct ThemeConfig
{
    Color backgroundColor{ .r = 14U, .g = 18U, .b = 32U, .a = 255U };
    Color primaryColor{ .r = 235U, .g = 75U, .b = 105U, .a = 255U };
    Color accentColor{ .r = 255U, .g = 205U, .b = 65U, .a = 255U };
    Color railColor{ .r = 180U, .g = 200U, .b = 225U, .a = 255U };
    Color textColor{ .r = 245U, .g = 248U, .b = 255U, .a = 255U };
    std::optional<std::string> backgroundAssetKey{};
    std::optional<std::string> spriteAtlasAssetKey{};

    [[nodiscard]] friend bool operator==( const ThemeConfig&, const ThemeConfig& ) = default;
};

struct WallDefinition
{
    std::string id{};
    bool closed{ false };
    std::vector<math::Vec2> polyline{};
    float restitution{ 0.5F };
    float friction{ 0.1F };
    std::optional<Color> color{};
    std::string spriteTag{};
    float z{ 0.0F };
    float height{ 28.0F };

    [[nodiscard]] friend bool operator==( const WallDefinition&, const WallDefinition& ) = default;
};

struct ArcWallDefinition
{
    std::string id{};
    math::Vec2 center{};
    float radius{};
    float startAngle{};
    float endAngle{};
    float restitution{ 0.5F };
    float friction{ 0.1F };
    float z{ 0.0F };
    float height{ 28.0F };

    [[nodiscard]] friend bool operator==( const ArcWallDefinition&, const ArcWallDefinition& ) = default;
};

struct OneWayGateDefinition
{
    std::string id{};
    math::Vec2 start{};
    math::Vec2 end{};
    math::Vec2 allowedDirection{};
    float z{ 0.0F };
    float height{ 28.0F };

    [[nodiscard]] friend bool operator==( const OneWayGateDefinition&, const OneWayGateDefinition& ) = default;
};

enum class FlipperSide : std::uint8_t
{
    Left,
    Right
};

struct FlipperDefinition
{
    std::string id{};
    FlipperSide side{ FlipperSide::Left };
    math::Vec2 pivot{};
    float length{};
    float baseRadius{};
    float tipRadius{};
    float restAngleRad{};
    float activeAngleRad{};
    float angularSpeedRadPerSec{};
    float restitution{ 0.6F };
    float z{ 0.0F };
    float height{ 22.0F };

    [[nodiscard]] friend bool operator==( const FlipperDefinition&, const FlipperDefinition& ) = default;
};

struct PlungerDefinition
{
    std::string id{};
    math::Vec2 position{};
    float width{};
    float height{};
    float maxPullDistance{};
    float maxLaunchSpeed{};
    math::Rect laneRect{};
    float z{ 0.0F };
    float zHeight{ 20.0F };

    [[nodiscard]] friend bool operator==( const PlungerDefinition&, const PlungerDefinition& ) = default;
};

struct BumperDefinition
{
    std::string id{};
    math::Vec2 position{};
    float radius{};
    float kickImpulse{};
    std::uint32_t points{};
    std::string soundKey{};
    std::string lampTag{};
    float z{ 0.0F };
    float height{ 26.0F };

    [[nodiscard]] friend bool operator==( const BumperDefinition&, const BumperDefinition& ) = default;
};

struct SlingshotDefinition
{
    std::string id{};
    math::Vec2 a{};
    math::Vec2 b{};
    math::Vec2 c{};
    std::uint8_t activeEdge{};
    float kickImpulse{};
    std::uint32_t points{};
    std::string soundKey{};
    std::string lampTag{};
    float z{ 0.0F };
    float height{ 24.0F };

    [[nodiscard]] friend bool operator==( const SlingshotDefinition&, const SlingshotDefinition& ) = default;
};

enum class TargetKind : std::uint8_t
{
    Standup,
    Drop
};

struct TargetDefinition
{
    std::string id{};
    math::Vec2 start{};
    math::Vec2 end{};
    TargetKind kind{ TargetKind::Standup };
    std::string bankId{};
    std::uint32_t points{};
    std::string soundKey{};
    std::string lampTag{};
    float z{ 0.0F };
    float height{ 24.0F };

    [[nodiscard]] friend bool operator==( const TargetDefinition&, const TargetDefinition& ) = default;
};

struct RolloverDefinition
{
    std::string id{};
    math::Vec2 position{};
    float radius{};
    std::uint32_t points{};
    std::string tag{};
    std::string soundKey{};
    std::string lampTag{};
    float z{ 0.0F };
    float height{ 4.0F };

    [[nodiscard]] friend bool operator==( const RolloverDefinition&, const RolloverDefinition& ) = default;
};

struct SpinnerDefinition
{
    std::string id{};
    math::Vec2 center{};
    float width{};
    float angleRad{};
    std::uint32_t pointsPerSpin{};
    std::string soundKey{};
    float z{ 0.0F };
    float height{ 28.0F };

    [[nodiscard]] friend bool operator==( const SpinnerDefinition&, const SpinnerDefinition& ) = default;
};

struct SaucerDefinition
{
    std::string id{};
    math::Vec2 position{};
    float radius{};
    float holdSeconds{};
    math::Vec2 ejectVelocity{};
    std::uint32_t points{};
    std::string soundKey{};
    std::string lampTag{};
    float z{ 0.0F };
    float height{ 18.0F };

    [[nodiscard]] friend bool operator==( const SaucerDefinition&, const SaucerDefinition& ) = default;
};

struct DrainDefinition
{
    math::Rect rect{};

    [[nodiscard]] friend constexpr bool operator==( const DrainDefinition&, const DrainDefinition& ) noexcept = default;
};

enum class LampMode : std::uint8_t
{
    Off,
    On,
    Blink,
    Pulse
};

struct LampDefinition
{
    std::string id{};
    math::Vec2 position{};
    float radius{};
    Color color{};
    std::string groupTag{};
    LampMode initialMode{ LampMode::Off };
    float z{ 0.0F };
    float height{ 4.0F };

    [[nodiscard]] friend bool operator==( const LampDefinition&, const LampDefinition& ) = default;
};

struct RampDefinition
{
    std::string id{};
    std::vector<math::Vec3> points{};
    float width{ 34.0F };
    float wallHeight{ 18.0F };
    float restitution{ 0.35F };
    float friction{ 0.04F };
    bool oneWay{ false };
    bool transparent{ true };
    std::string color{ "#38bdf8" };
    std::uint32_t pointsAwarded{ 500U };
    std::string soundKey{ "ramp" };
    std::string lampTag{};

    [[nodiscard]] friend bool operator==( const RampDefinition&, const RampDefinition& ) = default;
};

struct UpperPlayfieldDefinition
{
    std::string id{};
    math::Rect bounds{};
    float z{ 40.0F };
    float thickness{ 6.0F };
    bool transparent{ true };
    float opacity{ 0.35F };
    std::string color{ "#1e293b" };

    [[nodiscard]] friend bool operator==( const UpperPlayfieldDefinition&, const UpperPlayfieldDefinition& ) = default;
};

// Ordered map for deterministic serialization and value comparison.
using AudioAssetMap = std::map<std::string, std::string>;

struct ScoringRules
{
    float comboWindowSeconds{ 3.0F };
    std::uint32_t maxMultiplier{ 5U };
    std::uint32_t dropBankBonus{ 5000U };
    std::uint32_t extraBallScore{ 100000U };
    std::string multiballTriggerTag{};
    std::uint32_t multiballBallCount{ 2U };

    [[nodiscard]] friend bool operator==( const ScoringRules&, const ScoringRules& ) = default;
};

struct TableDefinition
{
    std::uint32_t schemaVersion{ kCurrentSchemaVersion };
    std::string id{};
    std::string name{};
    std::string author{};
    PlayfieldConfig playfield{};
    ThemeConfig theme{};
    std::vector<WallDefinition> walls{};
    std::vector<ArcWallDefinition> arcWalls{};
    std::vector<OneWayGateDefinition> oneWayGates{};
    std::vector<FlipperDefinition> flippers{};
    PlungerDefinition plunger{};
    std::vector<BumperDefinition> bumpers{};
    std::vector<SlingshotDefinition> slingshots{};
    std::vector<TargetDefinition> targets{};
    std::vector<RolloverDefinition> rollovers{};
    std::vector<SpinnerDefinition> spinners{};
    std::vector<SaucerDefinition> saucers{};
    DrainDefinition drain{};
    std::vector<LampDefinition> lamps{};
    AudioAssetMap audioAssets{};
    ScoringRules scoringRules{};
    std::vector<RampDefinition> ramps{};
    std::vector<UpperPlayfieldDefinition> upperPlayfields{};

    [[nodiscard]] friend bool operator==( const TableDefinition&, const TableDefinition& ) = default;
};

} // namespace pck::core::table
