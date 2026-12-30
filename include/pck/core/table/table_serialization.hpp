#pragma once

// Pure Functional Core JSON parser, schema validator, and serializer for TableDefinition.

#include <pck/core/table/table_definition.hpp>

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace pck::core::table
{

struct TableParseError
{
    std::string message{};
    std::size_t line{ 1U };
    std::size_t column{ 1U };
    std::string path{};

    [[nodiscard]] friend bool operator==( const TableParseError&, const TableParseError& ) = default;
};

struct ValidationIssue
{
    std::string path{};
    std::string message{};

    [[nodiscard]] friend bool operator==( const ValidationIssue&, const ValidationIssue& ) = default;
};

[[nodiscard]] std::expected<TableDefinition, TableParseError> parseTableDefinition( std::string_view json );

[[nodiscard]] std::expected<void, std::vector<ValidationIssue>> validateTableDefinition( const TableDefinition& table );

[[nodiscard]] std::string serializeTableDefinition( const TableDefinition& table );

} // namespace pck::core::table
