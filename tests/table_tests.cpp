#include "test_framework.hpp"

#include <pck/core/table/table_definition.hpp>
#include <pck/core/table/table_serialization.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

namespace tbl = pck::core::table;

namespace
{

[[nodiscard]] std::string readTextFile( const std::filesystem::path& path )
{
    std::ifstream in( path, std::ios::in | std::ios::binary );
    PCK_REQUIRE( in.is_open() );
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

[[nodiscard]] tbl::TableDefinition makeMinimalValidTable()
{
    tbl::TableDefinition table{};
    table.schemaVersion = tbl::kCurrentSchemaVersion;
    table.id = "minimal_test";
    table.name = "Minimal Test Table";
    table.author = "Unit Test";
    table.playfield = tbl::PlayfieldConfig{
        .width = 400.0F,
        .height = 800.0F,
        .gravity = 780.0F,
        .friction = 0.02F,
        .ballRadius = 10.0F,
        .ballMass = 1.0F,
        .maxBallSpeed = 1600.0F,
        .tiltWarningThreshold = 2.0F,
        .tiltLockoutThreshold = 3.5F,
        .ballsPerGame = 3U,
        .ballSaveSeconds = 8.0F,
    };
    table.theme = tbl::ThemeConfig{
        .backgroundColor = { .r = 10U, .g = 20U, .b = 30U, .a = 255U },
        .primaryColor = { .r = 240U, .g = 60U, .b = 90U, .a = 255U },
        .accentColor = { .r = 255U, .g = 200U, .b = 40U, .a = 255U },
        .railColor = { .r = 190U, .g = 200U, .b = 220U, .a = 255U },
        .textColor = { .r = 255U, .g = 255U, .b = 255U, .a = 255U },
        .backgroundAssetKey = std::nullopt,
        .spriteAtlasAssetKey = std::nullopt,
    };
    table.walls.push_back( tbl::WallDefinition{
        .id = "left_wall",
        .closed = false,
        .polyline = { { .x = 10.0F, .y = 50.0F }, { .x = 10.0F, .y = 750.0F } },
        .restitution = 0.5F,
        .friction = 0.1F,
        .color = tbl::Color{ .r = 100U, .g = 150U, .b = 200U, .a = 200U },
        .spriteTag = "rail",
    } );
    table.flippers.push_back( tbl::FlipperDefinition{
        .id = "left_flipper",
        .side = tbl::FlipperSide::Left,
        .pivot = { .x = 120.0F, .y = 700.0F },
        .length = 50.0F,
        .baseRadius = 8.0F,
        .tipRadius = 4.0F,
        .restAngleRad = 0.45F,
        .activeAngleRad = -0.50F,
        .angularSpeedRadPerSec = 16.0F,
        .restitution = 0.6F,
    } );
    table.plunger = tbl::PlungerDefinition{
        .id = "shooter",
        .position = { .x = 380.0F, .y = 740.0F },
        .width = 24.0F,
        .height = 36.0F,
        .maxPullDistance = 55.0F,
        .maxLaunchSpeed = 1500.0F,
        .laneRect = {.min = { .x = 362.0F, .y = 180.0F }, .max = { .x = 398.0F, .y = 775.0F }},
    };
    table.drain = tbl::DrainDefinition{
        .rect = {.min = { .x = 130.0F, .y = 765.0F }, .max = { .x = 230.0F, .y = 795.0F }},
    };
    return table;
}

[[nodiscard]] bool hasIssueAt( const std::vector<tbl::ValidationIssue>& issues, const std::string_view path )
{
    for( const auto& issue : issues )
    {
        if( issue.path == path )
        {
            return true;
        }
    }
    return false;
}

} // namespace

PCK_TEST_CASE( "Classic starter asset parses, validates, and contains all element types" )
{
    const std::filesystem::path assetPath =
        std::filesystem::path{ PCK_ASSETS_DIR } / "tables" / "classic_starter.json";
    const std::string json = readTextFile( assetPath );

    const auto parsed = tbl::parseTableDefinition( json );
    if( !parsed )
    {
        PCK_CHECK_EQ( parsed.error().message, "" );
    }
    PCK_REQUIRE( parsed.has_value() );

    const auto validated = tbl::validateTableDefinition( *parsed );
    if( !validated )
    {
        for( const auto& issue : validated.error() )
        {
            PCK_CHECK_EQ( issue.path + ": " + issue.message, "" );
        }
    }
    PCK_REQUIRE( validated.has_value() );

    PCK_CHECK_EQ( parsed->schemaVersion, tbl::kCurrentSchemaVersion );
    PCK_CHECK_EQ( parsed->id, "classic_starter" );
    PCK_CHECK_EQ( parsed->playfield.playfieldDepth, 32.0F );
    PCK_CHECK_EQ( parsed->playfield.defaultCamera.pitchDeg, 48.0F );
    PCK_CHECK_EQ( parsed->playfield.defaultCamera.distance, 920.0F );
    PCK_CHECK( !parsed->walls.empty() );
    PCK_CHECK( !parsed->arcWalls.empty() );
    PCK_CHECK( !parsed->oneWayGates.empty() );
    PCK_CHECK_EQ( parsed->flippers.size(), 2U );
    PCK_CHECK_EQ( parsed->bumpers.size(), 3U );
    PCK_CHECK_EQ( parsed->slingshots.size(), 2U );
    PCK_CHECK_EQ( parsed->targets.size(), 5U );
    PCK_CHECK_EQ( parsed->rollovers.size(), 3U );
    PCK_CHECK_EQ( parsed->spinners.size(), 1U );
    PCK_CHECK_EQ( parsed->saucers.size(), 1U );
    PCK_CHECK_EQ( parsed->lamps.size(), 8U );
    PCK_CHECK_EQ( parsed->ramps.size(), 1U );
    PCK_CHECK_EQ( parsed->ramps[0].id, "skyway_ramp" );
    PCK_CHECK_EQ( parsed->ramps[0].points.size(), 7U );
    PCK_CHECK( !parsed->audioAssets.empty() );
    PCK_CHECK_EQ( parsed->scoringRules.multiballTriggerTag, "saucer_ready" );
}

PCK_TEST_CASE( "Round-trip serialization preserves fields and passes validation" )
{
    const std::filesystem::path assetPath =
        std::filesystem::path{ PCK_ASSETS_DIR } / "tables" / "classic_starter.json";
    const auto original = tbl::parseTableDefinition( readTextFile( assetPath ) );
    PCK_REQUIRE( original.has_value() );

    const std::string serialized = tbl::serializeTableDefinition( *original );
    const auto reparsed = tbl::parseTableDefinition( serialized );
    PCK_REQUIRE( reparsed.has_value() );
    PCK_CHECK( *reparsed == *original );
    PCK_CHECK( tbl::validateTableDefinition( *reparsed ).has_value() );

    const tbl::TableDefinition minimal = makeMinimalValidTable();
    const std::string minJson = tbl::serializeTableDefinition( minimal );
    const auto reparsedMinimal = tbl::parseTableDefinition( minJson );
    PCK_REQUIRE( reparsedMinimal.has_value() );
    PCK_CHECK( *reparsedMinimal == minimal );
    PCK_CHECK( tbl::validateTableDefinition( *reparsedMinimal ).has_value() );
}

PCK_TEST_CASE( "Inline JSON with string escapes and unicode decodes cleanly" )
{
    tbl::TableDefinition table = makeMinimalValidTable();
    table.name = "Neon \"Starlight\"\nTable\t\xC3\xA9";
    const std::string json = tbl::serializeTableDefinition( table );
    const auto parsed = tbl::parseTableDefinition( json );
    PCK_REQUIRE( parsed.has_value() );
    PCK_CHECK_EQ( parsed->name, table.name );

    const std::string unicodeEscaped = R"({
      "schemaVersion": 1,
      "id": "uni",
      "name": "Caf\u00e9 \uD83C\uDFB0",
      "playfield": { "width": 400, "height": 800, "gravity": 700, "ballRadius": 10 },
      "theme": {
        "backgroundColor": "#112233",
        "primaryColor": "#445566",
        "accentColor": "#778899",
        "railColor": "#AABBCC",
        "textColor": "#FFFFFF"
      },
      "walls": [
        { "id": "w1", "polyline": [ { "x": 0, "y": 0 }, { "x": 0, "y": 800 } ] }
      ],
      "flippers": [
        {
          "id": "f1",
          "side": "left",
          "pivot": { "x": 120, "y": 700 },
          "length": 50,
          "baseRadius": 8,
          "tipRadius": 4,
          "restAngleRad": 0.4,
          "activeAngleRad": -0.5,
          "angularSpeedRadPerSec": 15
        }
      ],
      "plunger": {
        "id": "p1",
        "position": { "x": 380, "y": 740 },
        "width": 20,
        "height": 30,
        "maxPullDistance": 50,
        "maxLaunchSpeed": 1200,
        "laneRect": { "min": { "x": 360, "y": 200 }, "max": { "x": 400, "y": 780 } }
      },
      "drain": { "rect": { "min": { "x": 100, "y": 760 }, "max": { "x": 260, "y": 795 } } }
    })";
    const auto uniParsed = tbl::parseTableDefinition( unicodeEscaped );
    PCK_REQUIRE( uniParsed.has_value() );
    PCK_CHECK_EQ( uniParsed->name, "Caf\xC3\xA9 \xF0\x9F\x8E\xB0" );
    PCK_CHECK( tbl::validateTableDefinition( *uniParsed ).has_value() );
}

PCK_TEST_CASE( "Malformed JSON produces line and column errors" )
{
    {
        const auto res = tbl::parseTableDefinition( "" );
        PCK_REQUIRE( !res.has_value() );
    }
    {
        const std::string badSyntax = "{\n  \"schemaVersion\": 1,\n  \"id\": \"a\",\n  \"broken\": [1, 2, ]\n}";
        const auto res = tbl::parseTableDefinition( badSyntax );
        PCK_REQUIRE( !res.has_value() );
        PCK_CHECK_EQ( res.error().line, 4U );
    }
    {
        const std::string badEscape = R"({ "schemaVersion": 1, "id": "bad\q" })";
        const auto res = tbl::parseTableDefinition( badEscape );
        PCK_REQUIRE( !res.has_value() );
        PCK_CHECK_EQ( res.error().line, 1U );
    }
    {
        const std::string badNumber = R"({ "schemaVersion": 01 })";
        const auto res = tbl::parseTableDefinition( badNumber );
        PCK_REQUIRE( !res.has_value() );
    }
    {
        const std::string trailing = R"({ "schemaVersion": 1 } extra)";
        const auto res = tbl::parseTableDefinition( trailing );
        PCK_REQUIRE( !res.has_value() );
    }
    {
        const std::string loneSurrogate = R"({ "id": "\uD800" })";
        const auto res = tbl::parseTableDefinition( loneSurrogate );
        PCK_REQUIRE( !res.has_value() );
    }
}

PCK_TEST_CASE( "Missing required fields and wrong types report structured parse errors" )
{
    const std::string missingFlippers = R"({
      "schemaVersion": 1,
      "id": "no_flippers",
      "name": "No Flippers",
      "playfield": { "width": 400, "height": 800, "gravity": 780, "ballRadius": 10 },
      "theme": {
        "backgroundColor": "#000000",
        "primaryColor": "#111111",
        "accentColor": "#222222",
        "railColor": "#333333",
        "textColor": "#FFFFFF"
      },
      "walls": []
    })";
    const auto res1 = tbl::parseTableDefinition( missingFlippers );
    PCK_REQUIRE( !res1.has_value() );
    PCK_CHECK_EQ( res1.error().path, "$.flippers" );

    const std::string badColor = R"({
      "schemaVersion": 1,
      "id": "bad_color",
      "name": "Bad Color",
      "playfield": { "width": 400, "height": 800, "gravity": 780, "ballRadius": 10 },
      "theme": {
        "backgroundColor": "not_a_hex_color",
        "primaryColor": "#111111",
        "accentColor": "#222222",
        "railColor": "#333333",
        "textColor": "#FFFFFF"
      },
      "walls": [],
      "flippers": [],
      "plunger": {
        "id": "p", "position": {"x": 380, "y": 700}, "width": 20, "height": 20,
        "maxPullDistance": 40, "maxLaunchSpeed": 1000,
        "laneRect": { "min": {"x": 360, "y": 200}, "max": {"x": 400, "y": 780} }
      },
      "drain": { "rect": { "min": {"x": 100, "y": 760}, "max": {"x": 200, "y": 790} } }
    })";
    const auto res2 = tbl::parseTableDefinition( badColor );
    PCK_REQUIRE( !res2.has_value() );
    PCK_CHECK_EQ( res2.error().path, "$.theme.backgroundColor" );
}

PCK_TEST_CASE( "Validator rejects wrong schemaVersion, out-of-bounds coordinates, and invalid mechanics" )
{
    // Wrong schemaVersion (both from JSON and C++ struct)
    {
        auto table = makeMinimalValidTable();
        table.schemaVersion = 99U;
        const auto json = tbl::serializeTableDefinition( table );
        const auto parsed = tbl::parseTableDefinition( json );
        PCK_REQUIRE( parsed.has_value() );
        const auto valid = tbl::validateTableDefinition( *parsed );
        PCK_REQUIRE( !valid.has_value() );
        PCK_CHECK( hasIssueAt( valid.error(), "schemaVersion" ) );
    }

    // Out-of-bounds wall, bumper, flipper, drain, and invalid dimensions
    {
        auto table = makeMinimalValidTable();
        table.id.clear();
        table.playfield.ballRadius = -5.0F;
        table.walls[0].polyline[1] = { .x = 450.0F, .y = 900.0F };
        table.flippers[0].length = 0.0F;
        table.flippers[0].activeAngleRad = table.flippers[0].restAngleRad;
        table.plunger.maxLaunchSpeed = -10.0F;
        table.plunger.laneRect = {.min = { .x = 390.0F, .y = 700.0F }, .max = { .x = 420.0F, .y = 780.0F }};
        table.drain.rect = {.min = { .x = 200.0F, .y = 790.0F }, .max = { .x = 150.0F, .y = 780.0F }};
        table.bumpers.push_back( tbl::BumperDefinition{
            .id = "bad_bumper",
            .position = { .x = 5.0F, .y = 50.0F },
            .radius = 20.0F,
            .kickImpulse = 0.0F,
            .points = 100U,
        } );
        table.slingshots.push_back( tbl::SlingshotDefinition{
            .id = "bad_sling",
            .a = { .x = 50.0F, .y = 500.0F },
            .b = { .x = 100.0F, .y = 500.0F },
            .c = { .x = 150.0F, .y = 500.0F },
            .activeEdge = 4U,
            .kickImpulse = 200.0F,
            .points = 50U,
        } );
        table.targets.push_back( tbl::TargetDefinition{
            .id = "bad_drop",
            .start = { .x = 50.0F, .y = 300.0F },
            .end = { .x = 50.0F, .y = 320.0F },
            .kind = tbl::TargetKind::Drop,
            .bankId = "",
            .points = 200U,
        } );

        const auto valid = tbl::validateTableDefinition( table );
        PCK_REQUIRE( !valid.has_value() );
        PCK_CHECK( hasIssueAt( valid.error(), "id" ) );
        PCK_CHECK( hasIssueAt( valid.error(), "playfield.ballRadius" ) );
        PCK_CHECK( hasIssueAt( valid.error(), "walls[0].polyline[1]" ) );
        PCK_CHECK( hasIssueAt( valid.error(), "flippers[0].length" ) );
        PCK_CHECK( hasIssueAt( valid.error(), "flippers[0].activeAngleRad" ) );
        PCK_CHECK( hasIssueAt( valid.error(), "plunger.maxLaunchSpeed" ) );
        PCK_CHECK( hasIssueAt( valid.error(), "plunger.laneRect" ) );
        PCK_CHECK( hasIssueAt( valid.error(), "drain.rect" ) );
        PCK_CHECK( hasIssueAt( valid.error(), "bumpers[0].position" ) );
        PCK_CHECK( hasIssueAt( valid.error(), "bumpers[0].kickImpulse" ) );
        PCK_CHECK( hasIssueAt( valid.error(), "slingshots[0]" ) );
        PCK_CHECK( hasIssueAt( valid.error(), "slingshots[0].activeEdge" ) );
        PCK_CHECK( hasIssueAt( valid.error(), "targets[0].bankId" ) );
    }

    // Empty flippers and duplicate IDs
    {
        auto table = makeMinimalValidTable();
        const auto dup = table.flippers[0];
        table.flippers.push_back( dup );
        const auto validDup = tbl::validateTableDefinition( table );
        PCK_REQUIRE( !validDup.has_value() );
        PCK_CHECK( hasIssueAt( validDup.error(), "flippers[1].id" ) );

        table.flippers.clear();
        const auto validEmpty = tbl::validateTableDefinition( table );
        PCK_REQUIRE( !validEmpty.has_value() );
        PCK_CHECK( hasIssueAt( validEmpty.error(), "flippers" ) );
    }
}

PCK_TEST_CASE( "Schema v1 backward compatibility and v2 ramps, upperPlayfields, and camera round-trip" )
{
    // v1 JSON omitting v2 fields must parse with defaults and pass validation.
    const std::string v1Json = R"({
      "schemaVersion": 1,
      "id": "legacy_v1",
      "name": "Legacy V1 Table",
      "playfield": { "width": 400, "height": 800, "gravity": 780, "ballRadius": 10 },
      "theme": {
        "backgroundColor": "#112233",
        "primaryColor": "#445566",
        "accentColor": "#778899",
        "railColor": "#AABBCC",
        "textColor": "#FFFFFF"
      },
      "walls": [
        { "id": "w1", "polyline": [ { "x": 10, "y": 50 }, { "x": 10, "y": 750 } ] }
      ],
      "flippers": [
        {
          "id": "f1",
          "side": "left",
          "pivot": { "x": 120, "y": 700 },
          "length": 50,
          "baseRadius": 8,
          "tipRadius": 4,
          "restAngleRad": 0.45,
          "activeAngleRad": -0.5,
          "angularSpeedRadPerSec": 16
        }
      ],
      "plunger": {
        "id": "p1",
        "position": { "x": 380, "y": 740 },
        "width": 24,
        "height": 36,
        "maxPullDistance": 55,
        "maxLaunchSpeed": 1500,
        "laneRect": { "min": { "x": 362, "y": 180 }, "max": { "x": 398, "y": 775 } }
      },
      "drain": { "rect": { "min": { "x": 130, "y": 765 }, "max": { "x": 230, "y": 795 } } }
    })";
    const auto v1Parsed = tbl::parseTableDefinition( v1Json );
    PCK_REQUIRE( v1Parsed.has_value() );
    PCK_CHECK_EQ( v1Parsed->schemaVersion, 1U );
    PCK_CHECK_EQ( v1Parsed->playfield.playfieldDepth, 32.0F );
    PCK_CHECK_EQ( v1Parsed->playfield.defaultCamera.pitchDeg, 48.0F );
    PCK_CHECK_EQ( v1Parsed->walls[0].height, 28.0F );
    PCK_CHECK_EQ( v1Parsed->flippers[0].height, 22.0F );
    PCK_CHECK_EQ( v1Parsed->plunger.zHeight, 20.0F );
    PCK_CHECK( tbl::validateTableDefinition( *v1Parsed ).has_value() );

    // v2 table with ramps, upper playfield, and custom camera round-trips cleanly.
    auto v2 = makeMinimalValidTable();
    v2.playfield.playfieldDepth = 40.0F;
    v2.playfield.defaultCamera = tbl::CameraPreset{
        .pitchDeg = 55.0F,
        .yawDeg = -6.0F,
        .distance = 860.0F,
        .fovDeg = 46.0F,
        .followBall = true,
    };
    v2.ramps.push_back( tbl::RampDefinition{
        .id = "upper_ramp",
        .points = { { .x = 80.0F, .y = 220.0F, .z = 0.0F }, { .x = 180.0F, .y = 160.0F, .z = 36.0F }, { .x = 300.0F, .y = 480.0F, .z = 14.0F } },
        .width = 36.0F,
        .wallHeight = 20.0F,
        .restitution = 0.4F,
        .friction = 0.03F,
        .oneWay = true,
        .transparent = true,
        .color = "#38bdf8",
        .pointsAwarded = 750U,
        .soundKey = "ramp",
        .lampTag = "ramp_lit",
    } );
    v2.upperPlayfields.push_back( tbl::UpperPlayfieldDefinition{
        .id = "mini_pf",
        .bounds = {.min = { .x = 60.0F, .y = 120.0F }, .max = { .x = 260.0F, .y = 320.0F }},
        .z = 42.0F,
        .thickness = 6.0F,
        .transparent = true,
        .opacity = 0.4F,
        .color = "#1e293b",
    } );

    const std::string v2Json = tbl::serializeTableDefinition( v2 );
    const auto v2Reparsed = tbl::parseTableDefinition( v2Json );
    PCK_REQUIRE( v2Reparsed.has_value() );
    PCK_CHECK( *v2Reparsed == v2 );
    PCK_CHECK( tbl::validateTableDefinition( *v2Reparsed ).has_value() );
}

PCK_TEST_CASE( "Validator rejects invalid v2 ramps, Z elevations, camera presets, and upper playfields" )
{
    auto table = makeMinimalValidTable();
    table.playfield.playfieldDepth = 0.0F;
    table.playfield.defaultCamera.pitchDeg = 90.0F;
    table.playfield.defaultCamera.fovDeg = 120.0F;
    table.playfield.defaultCamera.distance = -10.0F;
    table.walls[0].z = -2.0F;
    table.walls[0].height = 0.0F;
    table.plunger.zHeight = 0.0F;
    table.ramps.push_back( tbl::RampDefinition{
        .id = "bad_ramp",
        .points = { { .x = 100.0F, .y = 200.0F, .z = -1.0F }, { .x = 100.0F, .y = 200.0F, .z = 20.0F } },
        .width = 18.0F, // <= 2 * ballRadius (20)
        .wallHeight = 0.0F,
        .restitution = 1.5F,
        .friction = -0.1F,
    } );
    table.upperPlayfields.push_back( tbl::UpperPlayfieldDefinition{
        .id = "bad_upper",
        .bounds = {.min = { .x = 350.0F, .y = 100.0F }, .max = { .x = 450.0F, .y = 300.0F }}, // outside width=400
        .z = 0.0F,
        .thickness = -1.0F,
        .opacity = 1.2F,
    } );

    const auto valid = tbl::validateTableDefinition( table );
    PCK_REQUIRE( !valid.has_value() );
    PCK_CHECK( hasIssueAt( valid.error(), "playfield.playfieldDepth" ) );
    PCK_CHECK( hasIssueAt( valid.error(), "playfield.defaultCamera.pitchDeg" ) );
    PCK_CHECK( hasIssueAt( valid.error(), "playfield.defaultCamera.fovDeg" ) );
    PCK_CHECK( hasIssueAt( valid.error(), "playfield.defaultCamera.distance" ) );
    PCK_CHECK( hasIssueAt( valid.error(), "walls[0].z" ) );
    PCK_CHECK( hasIssueAt( valid.error(), "walls[0].height" ) );
    PCK_CHECK( hasIssueAt( valid.error(), "plunger.zHeight" ) );
    PCK_CHECK( hasIssueAt( valid.error(), "ramps[0].points[0].z" ) );
    PCK_CHECK( hasIssueAt( valid.error(), "ramps[0].points[1]" ) );
    PCK_CHECK( hasIssueAt( valid.error(), "ramps[0].width" ) );
    PCK_CHECK( hasIssueAt( valid.error(), "ramps[0].wallHeight" ) );
    PCK_CHECK( hasIssueAt( valid.error(), "ramps[0].restitution" ) );
    PCK_CHECK( hasIssueAt( valid.error(), "ramps[0].friction" ) );
    PCK_CHECK( hasIssueAt( valid.error(), "upperPlayfields[0].bounds" ) );
    PCK_CHECK( hasIssueAt( valid.error(), "upperPlayfields[0].z" ) );
    PCK_CHECK( hasIssueAt( valid.error(), "upperPlayfields[0].thickness" ) );
    PCK_CHECK( hasIssueAt( valid.error(), "upperPlayfields[0].opacity" ) );
}

int main()
{
    return pck::test::runAll();
}
