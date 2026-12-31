#pragma once

// Minimal zero-dependency test framework.
// Usage: PCK_TEST_CASE( name ) { PCK_CHECK( ... ); }  and  int main() { return pck::test::runAll(); }

#include <cmath>
#include <exception>
#include <format>
#include <functional>
#include <iostream>
#include <iterator>
#include <source_location>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace pck::test
{

struct TestCase
{
    std::string_view name;
    std::function<void()> body;
};

// Thrown by PCK_REQUIRE to abort the current test case.
struct RequireFailure final : std::exception
{
    [[nodiscard]] const char* what() const noexcept override { return "requirement failed"; }
};

namespace detail
{

inline std::vector<TestCase>& registry()
{
    static std::vector<TestCase> tests;
    return tests;
}

inline int& currentFailures()
{
    static int failures = 0;
    return failures;
}

inline void reportFailure( std::string_view message, const std::source_location& loc )
{
    ++currentFailures();
    std::cerr << std::format( "{}:{}: FAILED: {}\n", loc.file_name(), loc.line(), message );
}

template <typename T> [[nodiscard]] decltype( auto ) decaySafe( const T& value ) noexcept
{
    if constexpr( std::is_array_v<T> && std::same_as<std::remove_extent_t<T>, char> )
    {
        return std::string_view{ std::data( value ) };
    }
    else
    {
        return value;
    }
}

template <typename T> std::string describe( const T& value )
{
    if constexpr( std::is_array_v<T> && std::same_as<std::remove_extent_t<T>, char> )
    {
        return std::string{ std::string_view{ std::data( value ) } };
    }
    else if constexpr( std::formattable<T, char> )
    {
        return std::format( "{}", value );
    }
    else
    {
        return "<unprintable>";
    }
}

struct Registrar
{
    Registrar( const std::string_view name, std::function<void()> body )
    {
        registry().push_back( TestCase{ .name = name, .body = std::move( body ) } );
    }
};

inline bool check( const bool ok, const std::string_view expr, const std::source_location& loc )
{
    if( !ok )
    {
        reportFailure( expr, loc );
    }
    return ok;
}

template <typename A, typename B>
bool checkEq( const A& a, const B& b, std::string_view expr, const std::source_location& loc )
{
    const bool ok = decaySafe( a ) == decaySafe( b );
    if( !ok )
    {
        reportFailure( std::format( "{} (lhs={}, rhs={})", expr, describe( a ), describe( b ) ), loc );
    }
    return ok;
}

inline bool checkNear( double a, double b, double eps, std::string_view expr, const std::source_location& loc )
{
    const bool ok = std::fabs( a - b ) <= eps;
    if( !ok )
    {
        reportFailure( std::format( "{} (lhs={}, rhs={}, eps={})", expr, a, b, eps ), loc );
    }
    return ok;
}

} // namespace detail

// Runs every registered test; returns 0 on success, 1 otherwise.
inline int runAll()
{
    int failedTests = 0;
    for( const auto& test : detail::registry() )
    {
        detail::currentFailures() = 0;
        try
        {
            test.body();
        }
        catch( const RequireFailure& ) // NOLINT(bugprone-empty-catch) -- failure already reported by PCK_REQUIRE
        {
            // Failure already reported.
        }
        catch( const std::exception& e )
        {
            detail::reportFailure( std::format( "unexpected exception: {}", e.what() ),
                                   std::source_location::current() );
        }
        const bool passed = detail::currentFailures() == 0;
        failedTests += passed ? 0 : 1;
        std::cout << std::format( "[{}] {}\n", passed ? "PASS" : "FAIL", test.name );
    }
    std::cout << std::format( "{} tests, {} failed\n", detail::registry().size(), failedTests );
    return failedTests == 0 ? 0 : 1;
}

} // namespace pck::test

// Macros are required here to capture expression text (ES.31 exception: stringification).
#define PCK_TEST_CONCAT_IMPL( a, b ) a##b
#define PCK_TEST_CONCAT( a, b ) PCK_TEST_CONCAT_IMPL( a, b )

#define PCK_TEST_CASE( name )                                                                                          \
    static void PCK_TEST_CONCAT( pckTestFn_, __LINE__ )();                                                             \
    static const ::pck::test::detail::Registrar PCK_TEST_CONCAT( pckTestReg_, __LINE__ ){                              \
        name, &PCK_TEST_CONCAT( pckTestFn_, __LINE__ ) };                                                              \
    static void PCK_TEST_CONCAT( pckTestFn_, __LINE__ )()

#define PCK_CHECK( expr )                                                                                              \
    static_cast<void>( ::pck::test::detail::check( static_cast<bool>( expr ), #expr, std::source_location::current() ) )

#define PCK_REQUIRE( expr )                                                                                            \
    do                                                                                                                 \
    {                                                                                                                  \
        if( !::pck::test::detail::check( static_cast<bool>( expr ), #expr, std::source_location::current() ) )         \
        {                                                                                                              \
            throw ::pck::test::RequireFailure{};                                                                       \
        }                                                                                                              \
    } while( false )

#define PCK_CHECK_EQ( a, b )                                                                                           \
    static_cast<void>( ::pck::test::detail::checkEq( ( a ), ( b ), #a " == " #b, std::source_location::current() ) )

#define PCK_CHECK_NEAR( a, b, eps )                                                                                    \
    static_cast<void>( ::pck::test::detail::checkNear( static_cast<double>( a ), static_cast<double>( b ),             \
                                                       static_cast<double>( eps ), #a " ~= " #b,                       \
                                                       std::source_location::current() ) )
