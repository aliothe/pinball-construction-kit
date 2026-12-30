#pragma once

// Internal zero-dependency JSON AST, parser, and serializer for pck_table.

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace pck::core::table::detail
{

struct JsonValue;

using JsonArray = std::vector<JsonValue>;
using JsonObject = std::vector<std::pair<std::string, JsonValue>>;

struct JsonValue
{
    using Storage = std::variant<std::nullptr_t, bool, double, std::string, JsonArray, JsonObject>;

    Storage value{ nullptr };
    std::size_t line{ 1U };
    std::size_t column{ 1U };

    [[nodiscard]] bool isNull() const noexcept { return std::holds_alternative<std::nullptr_t>( value ); }
    [[nodiscard]] bool isBool() const noexcept { return std::holds_alternative<bool>( value ); }
    [[nodiscard]] bool isNumber() const noexcept { return std::holds_alternative<double>( value ); }
    [[nodiscard]] bool isString() const noexcept { return std::holds_alternative<std::string>( value ); }
    [[nodiscard]] bool isArray() const noexcept { return std::holds_alternative<JsonArray>( value ); }
    [[nodiscard]] bool isObject() const noexcept { return std::holds_alternative<JsonObject>( value ); }

    [[nodiscard]] const JsonValue* findField( std::string_view key ) const noexcept;
};

struct JsonParseError
{
    std::string message{};
    std::size_t line{ 1U };
    std::size_t column{ 1U };
};

[[nodiscard]] std::expected<JsonValue, JsonParseError> parseJson( std::string_view input );

[[nodiscard]] std::string serializeJson( const JsonValue& root, int indentSpaces = 2 );

} // namespace pck::core::table::detail
