#include "json.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <memory>
#include <system_error>

namespace pck::core::table::detail
{

namespace
{

constexpr std::size_t kMaxNestingDepth = 128U;

[[nodiscard]] bool isHexDigit( const char ch ) noexcept
{
    return ( ch >= '0' && ch <= '9' ) || ( ch >= 'a' && ch <= 'f' ) || ( ch >= 'A' && ch <= 'F' );
}

[[nodiscard]] std::uint32_t hexDigitValue( const char ch ) noexcept
{
    if( ch >= '0' && ch <= '9' )
    {
        return static_cast<std::uint32_t>( ch - '0' );
    }
    if( ch >= 'a' && ch <= 'f' )
    {
        return static_cast<std::uint32_t>( ch - 'a' + 10 );
    }
    return static_cast<std::uint32_t>( ch - 'A' + 10 );
}

void appendUtf8( std::string& out, const std::uint32_t codePoint )
{
    if( codePoint <= 0x7FU )
    {
        out.push_back( static_cast<char>( codePoint ) );
    }
    else if( codePoint <= 0x7FFU )
    {
        out.push_back( static_cast<char>( 0xC0U | ( codePoint >> 6U ) ) );
        out.push_back( static_cast<char>( 0x80U | ( codePoint & 0x3FU ) ) );
    }
    else if( codePoint <= 0xFFFFU )
    {
        out.push_back( static_cast<char>( 0xE0U | ( codePoint >> 12U ) ) );
        out.push_back( static_cast<char>( 0x80U | ( ( codePoint >> 6U ) & 0x3FU ) ) );
        out.push_back( static_cast<char>( 0x80U | ( codePoint & 0x3FU ) ) );
    }
    else
    {
        out.push_back( static_cast<char>( 0xF0U | ( codePoint >> 18U ) ) );
        out.push_back( static_cast<char>( 0x80U | ( ( codePoint >> 12U ) & 0x3FU ) ) );
        out.push_back( static_cast<char>( 0x80U | ( ( codePoint >> 6U ) & 0x3FU ) ) );
        out.push_back( static_cast<char>( 0x80U | ( codePoint & 0x3FU ) ) );
    }
}

class JsonParser final
{
  public:
    explicit JsonParser( const std::string_view input ) noexcept : input_( input ) {}

    [[nodiscard]] std::expected<JsonValue, JsonParseError> parse()
    {
        skipWhitespace();
        if( atEnd() )
        {
            return makeError( "empty JSON input" );
        }
        auto root = parseValue( 0U );
        if( !root )
        {
            return std::unexpected( std::move( root.error() ) );
        }
        skipWhitespace();
        if( !atEnd() )
        {
            return makeError( "unexpected trailing characters after JSON root value" );
        }
        return root;
    }

  private:
    [[nodiscard]] bool atEnd() const noexcept { return pos_ >= input_.size(); }
    [[nodiscard]] char peek() const noexcept { return input_[pos_]; }

    char advance() noexcept
    {
        const char ch = input_[pos_++];
        if( ch == '\n' )
        {
            ++line_;
            column_ = 1U;
        }
        else
        {
            ++column_;
        }
        return ch;
    }

    void skipWhitespace() noexcept
    {
        while( !atEnd() )
        {
            if( const char ch = peek(); ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' )
            {
                advance();
            }
            else
            {
                break;
            }
        }
    }

    [[nodiscard]] std::unexpected<JsonParseError> makeError( std::string message ) const
    {
        return std::unexpected( JsonParseError{ .message = std::move( message ), .line = line_, .column = column_ } );
    }

    [[nodiscard]] std::expected<JsonValue, JsonParseError> parseValue( const std::size_t depth )
    {
        if( depth > kMaxNestingDepth )
        {
            return makeError( "maximum JSON nesting depth exceeded" );
        }
        skipWhitespace();
        if( atEnd() )
        {
            return makeError( "unexpected end of input while expecting a value" );
        }

        const std::size_t startLine = line_;
        const std::size_t startCol = column_;
        const char ch = peek();

        if( ch == '{' )
        {
            return parseObject( depth, startLine, startCol );
        }
        if( ch == '[' )
        {
            return parseArray( depth, startLine, startCol );
        }
        if( ch == '"' )
        {
            auto str = parseString();
            if( !str )
            {
                return std::unexpected( std::move( str.error() ) );
            }
            return JsonValue{ .value = std::move( *str ), .line = startLine, .column = startCol };
        }
        if( ch == 't' )
        {
            return parseLiteral( "true", true, startLine, startCol );
        }
        if( ch == 'f' )
        {
            return parseLiteral( "false", false, startLine, startCol );
        }
        if( ch == 'n' )
        {
            return parseLiteral( "null", nullptr, startLine, startCol );
        }
        if( ch == '-' || ( ch >= '0' && ch <= '9' ) )
        {
            return parseNumber( startLine, startCol );
        }

        return makeError( std::format( "unexpected character '{}'", ch ) );
    }

    template <typename T>
    [[nodiscard]] std::expected<JsonValue, JsonParseError>
    parseLiteral( std::string_view literal, T val, const std::size_t startLine, const std::size_t startCol )
    {
        for( const char expected : literal )
        {
            if( atEnd() || advance() != expected )
            {
                return makeError( std::format( "invalid literal, expected '{}'", literal ) );
            }
        }
        return JsonValue{ val, startLine, startCol };
    }

    [[nodiscard]] std::expected<std::uint32_t, JsonParseError> parseHexQuad()
    {
        std::uint32_t code = 0U;
        for( int i = 0; i < 4; ++i )
        {
            if( atEnd() )
            {
                return makeError( "unterminated unicode escape sequence" );
            }
            const char ch = advance();
            if( !isHexDigit( ch ) )
            {
                return makeError( "invalid hex digit in unicode escape sequence" );
            }
            code = ( code << 4U ) | hexDigitValue( ch );
        }
        return code;
    }

    [[nodiscard]] std::expected<std::string, JsonParseError> parseString()
    {
        if( atEnd() || advance() != '"' )
        {
            return makeError( "expected '\"' to start string" );
        }

        std::string result;
        while( !atEnd() )
        {
            const char ch = advance();
            if( ch == '"' )
            {
                return result;
            }
            if( static_cast<unsigned char>( ch ) < 0x20U )
            {
                return makeError( "unescaped control character inside string literal" );
            }
            if( ch != '\\' )
            {
                result.push_back( ch );
                continue;
            }
            if( atEnd() )
            {
                return makeError( "unterminated escape sequence in string literal" );
            }

            switch( const char esc = advance() )
            {
            case '"':
                result.push_back( '"' );
                break;
            case '\\':
                result.push_back( '\\' );
                break;
            case '/':
                result.push_back( '/' );
                break;
            case 'b':
                result.push_back( '\b' );
                break;
            case 'f':
                result.push_back( '\f' );
                break;
            case 'n':
                result.push_back( '\n' );
                break;
            case 'r':
                result.push_back( '\r' );
                break;
            case 't':
                result.push_back( '\t' );
                break;
            case 'u':
            {
                const auto first = parseHexQuad();
                if( !first )
                {
                    return std::unexpected( first.error() );
                }
                std::uint32_t codePoint = *first;
                if( codePoint >= 0xD800U && codePoint <= 0xDBFFU )
                {
                    if( atEnd() || advance() != '\\' || atEnd() || advance() != 'u' )
                    {
                        return makeError( "high UTF-16 surrogate must be followed by low surrogate" );
                    }
                    const auto second = parseHexQuad();
                    if( !second )
                    {
                        return std::unexpected( second.error() );
                    }
                    if( *second < 0xDC00U || *second > 0xDFFFU )
                    {
                        return makeError( "invalid low UTF-16 surrogate value" );
                    }
                    codePoint = 0x10000U + ( ( codePoint - 0xD800U ) << 10U ) + ( *second - 0xDC00U );
                }
                else if( codePoint >= 0xDC00U && codePoint <= 0xDFFFU )
                {
                    return makeError( "unexpected lone low UTF-16 surrogate" );
                }
                appendUtf8( result, codePoint );
                break;
            }
            default:
                return makeError( std::format( "invalid string escape '\\{}'", esc ) );
            }
        }

        return makeError( "unterminated string literal" );
    }

    [[nodiscard]] std::expected<JsonValue, JsonParseError> parseNumber( const std::size_t startLine,
                                                                        const std::size_t startCol )
    {
        const std::size_t startPos = pos_;
        if( peek() == '-' )
        {
            advance();
        }
        if( atEnd() )
        {
            return makeError( "invalid number: expected digits after '-'" );
        }
        if( peek() == '0' )
        {
            advance();
            if( !atEnd() && peek() >= '0' && peek() <= '9' )
            {
                return makeError( "invalid number: leading zeros are not permitted" );
            }
        }
        else if( peek() >= '1' && peek() <= '9' )
        {
            while( !atEnd() && peek() >= '0' && peek() <= '9' )
            {
                advance();
            }
        }
        else
        {
            return makeError( "invalid number format" );
        }

        if( !atEnd() && peek() == '.' )
        {
            advance();
            if( atEnd() || peek() < '0' || peek() > '9' )
            {
                return makeError( "invalid number: expected digit after decimal point" );
            }
            while( !atEnd() && peek() >= '0' && peek() <= '9' )
            {
                advance();
            }
        }

        if( !atEnd() && ( peek() == 'e' || peek() == 'E' ) )
        {
            advance();
            if( !atEnd() && ( peek() == '+' || peek() == '-' ) )
            {
                advance();
            }
            if( atEnd() || peek() < '0' || peek() > '9' )
            {
                return makeError( "invalid number: expected digit in exponent" );
            }
            while( !atEnd() && peek() >= '0' && peek() <= '9' )
            {
                advance();
            }
        }

        const std::string_view token = input_.substr( startPos, pos_ - startPos );
        double number = 0.0;
#if defined( __cpp_lib_to_chars ) && __cpp_lib_to_chars >= 201611L && !defined( __EMSCRIPTEN__ )
        if( const auto [ptr, ec] =
                std::from_chars( std::to_address( token.begin() ), std::to_address( token.end() ), number );
            ec != std::errc{} || ptr != std::to_address( token.end() ) || !std::isfinite( number ) )
        {
            return makeError( std::format( "number '{}' is out of finite double range", token ) );
        }
#else
        const std::string copy( token );
        char* endPtr = nullptr;
        number = std::strtod( copy.c_str(), &endPtr );
        if( endPtr != copy.c_str() + copy.size() || !std::isfinite( number ) )
        {
            return makeError( std::format( "number '{}' is out of finite double range", token ) );
        }
#endif
        return JsonValue{ .value = number, .line = startLine, .column = startCol };
    }

    [[nodiscard]] std::expected<JsonValue, JsonParseError>
    parseArray( const std::size_t depth, const std::size_t startLine, const std::size_t startCol )
    {
        advance(); // '['
        JsonArray elements;
        skipWhitespace();
        if( !atEnd() && peek() == ']' )
        {
            advance();
            return JsonValue{ .value = std::move( elements ), .line = startLine, .column = startCol };
        }

        while( true )
        {
            auto elem = parseValue( depth + 1U );
            if( !elem )
            {
                return std::unexpected( std::move( elem.error() ) );
            }
            elements.push_back( std::move( *elem ) );
            skipWhitespace();
            if( atEnd() )
            {
                return makeError( "unterminated array" );
            }
            const char sep = advance();
            if( sep == ']' )
            {
                return JsonValue{ .value = std::move( elements ), .line = startLine, .column = startCol };
            }
            if( sep != ',' )
            {
                return makeError( "expected ',' or ']' in array" );
            }
        }
    }

    [[nodiscard]] std::expected<JsonValue, JsonParseError>
    parseObject( const std::size_t depth, const std::size_t startLine, const std::size_t startCol )
    {
        advance(); // '{'
        JsonObject members;
        skipWhitespace();
        if( !atEnd() && peek() == '}' )
        {
            advance();
            return JsonValue{ .value = std::move( members ), .line = startLine, .column = startCol };
        }

        while( true )
        {
            skipWhitespace();
            if( atEnd() || peek() != '"' )
            {
                return makeError( "expected string key in object" );
            }
            const std::size_t keyLine = line_;
            const std::size_t keyCol = column_;
            auto key = parseString();
            if( !key )
            {
                return std::unexpected( std::move( key.error() ) );
            }
            for( const auto& [existingKey, existingVal] : members )
            {
                static_cast<void>( existingVal );
                if( existingKey == *key )
                {
                    return std::unexpected( JsonParseError{ .message = std::format( "duplicate object key '{}'", *key ),
                                                            .line = keyLine,
                                                            .column = keyCol } );
                }
            }

            skipWhitespace();
            if( atEnd() || advance() != ':' )
            {
                return makeError( "expected ':' after object key" );
            }

            auto val = parseValue( depth + 1U );
            if( !val )
            {
                return std::unexpected( std::move( val.error() ) );
            }
            members.emplace_back( std::move( *key ), std::move( *val ) );

            skipWhitespace();
            if( atEnd() )
            {
                return makeError( "unterminated object" );
            }
            const char sep = advance();
            if( sep == '}' )
            {
                return JsonValue{ .value = std::move( members ), .line = startLine, .column = startCol };
            }
            if( sep != ',' )
            {
                return makeError( "expected ',' or '}' in object" );
            }
        }
    }

    std::string_view input_;
    std::size_t pos_{ 0U };
    std::size_t line_{ 1U };
    std::size_t column_{ 1U };
};

void appendEscapedString( std::string& out, const std::string_view text )
{
    out.push_back( '"' );
    for( const char ch : text )
    {
        switch( const auto uch = static_cast<unsigned char>( ch ) )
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
                out.push_back( static_cast<char>( uch ) );
            }
            break;
        }
    }
    out.push_back( '"' );
}

void appendNumber( std::string& out, const double value )
{
    if( !std::isfinite( value ) || value == 0.0 )
    {
        out.push_back( '0' );
        return;
    }
    std::array<char, 64> buffer{};
    if( const auto [ptr, ec] = std::to_chars( buffer.data(), std::to_address( buffer.end() ), value );
        ec == std::errc{} )
    {
        out.append( buffer.data(), ptr );
    }
    else
    {
        out.append( "0" );
    }
}

void appendIndent( std::string& out, const std::size_t depth, const std::size_t indentSpaces )
{
    if( depth > 0U && indentSpaces > 0U )
    {
        out.append( depth * indentSpaces, ' ' );
    }
}

void serializeValue( std::string& out, const JsonValue& node, const std::size_t depth, const std::size_t indentSpaces )
{
    if( node.isNull() )
    {
        out.append( "null" );
        return;
    }
    if( const auto* b = std::get_if<bool>( &node.value ) )
    {
        out.append( *b ? "true" : "false" );
        return;
    }
    if( const auto* num = std::get_if<double>( &node.value ) )
    {
        appendNumber( out, *num );
        return;
    }
    if( const auto* str = std::get_if<std::string>( &node.value ) )
    {
        appendEscapedString( out, *str );
        return;
    }
    if( const auto* arr = std::get_if<JsonArray>( &node.value ) )
    {
        if( arr->empty() )
        {
            out.append( "[]" );
            return;
        }
        out.push_back( '[' );
        for( std::size_t i = 0; i < arr->size(); ++i )
        {
            if( i > 0U )
            {
                out.push_back( ',' );
            }
            if( indentSpaces > 0U )
            {
                out.push_back( '\n' );
                appendIndent( out, depth + 1U, indentSpaces );
            }
            serializeValue( out, ( *arr )[i], depth + 1U, indentSpaces );
        }
        if( indentSpaces > 0U )
        {
            out.push_back( '\n' );
            appendIndent( out, depth, indentSpaces );
        }
        out.push_back( ']' );
        return;
    }
    if( const auto* obj = std::get_if<JsonObject>( &node.value ) )
    {
        if( obj->empty() )
        {
            out.append( "{}" );
            return;
        }
        out.push_back( '{' );
        for( std::size_t i = 0; i < obj->size(); ++i )
        {
            if( i > 0U )
            {
                out.push_back( ',' );
            }
            if( indentSpaces > 0U )
            {
                out.push_back( '\n' );
                appendIndent( out, depth + 1U, indentSpaces );
            }
            appendEscapedString( out, ( *obj )[i].first );
            out.append( indentSpaces > 0U ? ": " : ":" );
            serializeValue( out, ( *obj )[i].second, depth + 1U, indentSpaces );
        }
        if( indentSpaces > 0U )
        {
            out.push_back( '\n' );
            appendIndent( out, depth, indentSpaces );
        }
        out.push_back( '}' );
    }
}

} // namespace

const JsonValue* JsonValue::findField( const std::string_view key ) const noexcept
{
    const auto* obj = std::get_if<JsonObject>( &value );
    if( obj == nullptr )
    {
        return nullptr;
    }
    for( const auto& [fieldKey, fieldVal] : *obj )
    {
        if( fieldKey == key )
        {
            return &fieldVal;
        }
    }
    return nullptr;
}

std::expected<JsonValue, JsonParseError> parseJson( const std::string_view input )
{
    JsonParser parser{ input };
    return parser.parse();
}

std::string serializeJson( const JsonValue& root, const int indentSpaces )
{
    std::string out;
    const std::size_t spaces = indentSpaces > 0 ? static_cast<std::size_t>( indentSpaces ) : 0U;
    serializeValue( out, root, 0U, spaces );
    if( spaces > 0U )
    {
        out.push_back( '\n' );
    }
    return out;
}

} // namespace pck::core::table::detail
