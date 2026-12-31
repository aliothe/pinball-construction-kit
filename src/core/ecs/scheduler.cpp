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
    phases_.at( static_cast<std::size_t>( phase ) )
        .push_back( Entry{ .name = std::move( name ), .system = std::move( system ) } );
}

void Schedule::step( Registry& registry, CommandBuffer& commands, EventQueue& events, const InputSnapshot& input,
                     const float dt )
{
    if( !( dt > 0.0F ) )
    {
        throw std::invalid_argument( "Schedule::step requires a positive dt" );
    }
    StepContext context{ .dt = dt,
                         .input = input,
                         .registry = registry,
                         .commands = commands,
                         .events = events,
                         .tickIndex = tickIndex_ };
    for( const Phase phase : kPhaseOrder )
    {
        for( auto& [name, system] : phases_[static_cast<std::size_t>( phase )] )
        {
            system( context );
        }
        commands.flush( registry );
    }
    ++tickIndex_;
}

std::vector<std::string_view> Schedule::systemNames( Phase phase ) const
{
    std::vector<std::string_view> names;
    for( const auto& [name, system] : phases_.at( static_cast<std::size_t>( phase ) ) )
    {
        names.emplace_back( name );
    }
    return names;
}

} // namespace pck::core::ecs
