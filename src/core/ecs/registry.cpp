#include <pck/core/ecs/registry.hpp>
#include <ranges>

namespace pck::core::ecs
{

Entity Registry::createEntity()
{
    std::uint32_t index = 0U;
    if( !freeList_.empty() )
    {
        index = freeList_.back();
        freeList_.pop_back();
    }
    else
    {
        if( generations_.size() >= Entity::kInvalidIndex )
        {
            throw std::length_error( "Registry entity capacity exhausted" );
        }
        index = static_cast<std::uint32_t>( generations_.size() );
        generations_.push_back( 0U );
        alive_.push_back( false );
    }
    alive_[index] = true;
    ++aliveCount_;
    return Entity{ .index = index, .generation = generations_[index] };
}

bool Registry::destroyEntity( const Entity entity )
{
    if( !isAlive( entity ) )
    {
        return false;
    }
    for( const auto& componentPool : pools_ | std::views::values )
    {
        componentPool->remove( entity );
    }
    alive_[entity.index] = false;
    ++generations_[entity.index];
    freeList_.push_back( entity.index );
    --aliveCount_;
    return true;
}

bool Registry::isAlive( const Entity entity ) const noexcept
{
    return !entity.isNull() && entity.index < generations_.size() && alive_[entity.index] &&
           generations_[entity.index] == entity.generation;
}

void Registry::clear()
{
    for( const auto& componentPool : pools_ | std::views::values )
    {
        componentPool->clear();
    }
    freeList_.clear();
    // Push in descending order so the next creations reuse slots 0, 1, 2, ... deterministically.
    for( std::size_t i = generations_.size(); i-- > 0; )
    {
        if( alive_[i] )
        {
            alive_[i] = false;
            ++generations_[i];
        }
        freeList_.push_back( static_cast<std::uint32_t>( i ) );
    }
    aliveCount_ = 0;
}

} // namespace pck::core::ecs
