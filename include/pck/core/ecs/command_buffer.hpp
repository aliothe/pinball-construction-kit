#pragma once

// Deferred structural mutations applied at explicit sync points.

#include <pck/core/ecs/registry.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

namespace pck::core::ecs
{

/// Placeholder for an entity queued by CommandBuffer::createEntity, resolved on flush.
struct PendingEntity
{
    std::uint32_t slot{ 0 };

    [[nodiscard]] friend constexpr bool operator==( PendingEntity, PendingEntity ) noexcept = default;
};

/// Target of a deferred command: an existing entity or one created earlier in the same buffer.
using EntityRef = std::variant<Entity, PendingEntity>;

/// Records structural changes and replays them in insertion order on flush().
/// Commands targeting entities that are dead at flush time are skipped.
class CommandBuffer
{
  public:
    [[nodiscard]] PendingEntity createEntity();

    void destroyEntity( EntityRef target );

    template <typename T> void emplaceComponent( EntityRef target, T component )
    {
        commands_.emplace_back(
            [target, value = std::move( component )]( Registry& registry,
                                                      const std::span<const Entity> created ) mutable
            {
                if( const Entity entity = resolve( target, created ); registry.isAlive( entity ) )
                {
                    registry.emplace<T>( entity, std::move( value ) );
                }
            } );
    }

    template <typename T> void removeComponent( EntityRef target )
    {
        commands_.emplace_back( [target]( Registry& registry, const std::span<const Entity> created )
                                { registry.remove<T>( resolve( target, created ) ); } );
    }

    /// Applies all commands in order, clears the buffer, and returns the created entities by slot.
    std::vector<Entity> flush( Registry& registry );

    [[nodiscard]] bool empty() const noexcept { return commands_.empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return commands_.size(); }

  private:
    using Command = std::function<void( Registry&, std::span<const Entity> )>;

    [[nodiscard]] static Entity resolve( EntityRef target, std::span<const Entity> created ) noexcept;

    std::vector<Command> commands_;
    std::uint32_t pendingCount_{ 0 };
};

} // namespace pck::core::ecs
