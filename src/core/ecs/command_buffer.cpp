#include <pck/core/ecs/command_buffer.hpp>

namespace pck::core::ecs
{

PendingEntity CommandBuffer::createEntity()
{
    const PendingEntity pending{ .slot = pendingCount_++ };
    // Creation commands carry no payload; flush() handles them via the created list.
    commands_.emplace_back();
    return pending;
}

void CommandBuffer::destroyEntity( const EntityRef target )
{
    commands_.emplace_back( [target]( Registry& registry, const std::span<const Entity> created )
                            { registry.destroyEntity( resolve( target, created ) ); } );
}

std::vector<Entity> CommandBuffer::flush( Registry& registry )
{
    const auto commands = std::exchange( commands_, {} );
    pendingCount_ = 0;
    std::vector<Entity> created;
    for( const auto& command : commands )
    {
        if( !command )
        {
            created.push_back( registry.createEntity() );
        }
        else
        {
            command( registry, created );
        }
    }
    return created;
}

Entity CommandBuffer::resolve( const EntityRef target, const std::span<const Entity> created ) noexcept
{
    if( const auto* pending = std::get_if<PendingEntity>( &target ) )
    {
        return pending->slot < created.size() ? created[pending->slot] : kNullEntity;
    }
    return std::get<Entity>( target );
}

} // namespace pck::core::ecs
