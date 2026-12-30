#include <pck/core/ecs/scheduler.hpp>

#include <stdexcept>
#include <utility>

namespace pck::core::ecs
{

void Schedule::addSystem( Phase phase, std::string name, System system )
{
    if( !system )
    {
        throw std::invalid_argument( "Schedule::addSystem requires a callable system" );
    }
    phases_.at( static_cast<std::size_t>( phase ) ).push_back( Entry{ std::move( name ), std::move( system ) } );
}

void Schedule::step( Registry& registry, CommandBuffer& commands, EventQueue& events, const InputSnapshot& input,
                     float dt )
{
    if( !( dt > 0.0F ) )
    {
        throw std::invalid_argument( "Schedule::step requires a positive dt" );
    }
    StepContext context{ dt, input, registry, commands, events, tickIndex_ };
    for( const Phase phase : kPhaseOrder )
    {
        for( auto& entry : phases_[static_cast<std::size_t>( phase )] )
        {
            entry.system( context );
        }
        commands.flush( registry );
    }
    ++tickIndex_;
}

std::vector<std::string_view> Schedule::systemNames( Phase phase ) const
{
    std::vector<std::string_view> names;
    for( const auto& entry : phases_.at( static_cast<std::size_t>( phase ) ) )
    {
        names.emplace_back( entry.name );
    }
    return names;
}

} // namespace pck::core::ecs
