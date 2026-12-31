#pragma once

// Generational, opaque entity handle (Functional Core value type).

#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>

namespace pck::core::ecs
{

/// Opaque entity identifier: a slot index plus a generation that invalidates stale handles.
struct Entity
{
    static constexpr std::uint32_t kInvalidIndex = std::numeric_limits<std::uint32_t>::max();

    std::uint32_t index{ kInvalidIndex };
    std::uint32_t generation{ 0 };

    [[nodiscard]] constexpr bool isNull() const noexcept { return index == kInvalidIndex; }

    [[nodiscard]] friend constexpr bool operator==( Entity, Entity ) noexcept = default;
    [[nodiscard]] friend constexpr auto operator<=>( Entity, Entity ) noexcept = default;
};

inline constexpr Entity kNullEntity{};

} // namespace pck::core::ecs

template <> struct std::hash<pck::core::ecs::Entity>
{
    [[nodiscard]] std::size_t operator()( const pck::core::ecs::Entity e ) const noexcept
    {
        const std::uint64_t packed = ( static_cast<std::uint64_t>( e.generation ) << 32U ) | e.index;
        return std::hash<std::uint64_t>{}( packed );
    }
};
