#pragma once

// Sparse-set component storage and the entity registry.
// Thread safety: none; a Registry must be confined to one thread at a time.

#include <pck/core/ecs/entity.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace pck::core::ecs
{

namespace detail
{

/// Type-erased pool interface used only for Registry-owned storage (I.25, C.67, C.127).
class IComponentPool
{
  public:
    IComponentPool() = default;
    virtual ~IComponentPool() = default;
    IComponentPool( const IComponentPool& ) = delete;
    IComponentPool& operator=( const IComponentPool& ) = delete;
    IComponentPool( IComponentPool&& ) = delete;
    IComponentPool& operator=( IComponentPool&& ) = delete;

    virtual bool remove( Entity entity ) = 0;
    virtual void clear() noexcept = 0;
};

} // namespace detail

/// Contiguous sparse-set storage: dense component and entity arrays with a sparse index map.
template <typename T> class ComponentPool final : public detail::IComponentPool
{
  public:
    static_assert( std::is_move_assignable_v<T> && std::is_move_constructible_v<T> );

    /// Adds or replaces the component of `entity`; returns a reference valid until the next structural change.
    template <typename... Args> T& emplace( const Entity entity, Args&&... args )
    {
        if( T* existing = tryGet( entity ) )
        {
            *existing = T{ std::forward<Args>( args )... };
            return *existing;
        }
        if( entity.index >= sparse_.size() )
        {
            sparse_.resize( static_cast<std::size_t>( entity.index ) + 1U, kAbsent );
        }
        sparse_[entity.index] = static_cast<std::uint32_t>( dense_.size() );
        entities_.push_back( entity );
        dense_.push_back( T{ std::forward<Args>( args )... } );
        return dense_.back();
    }

    [[nodiscard]] bool has( const Entity entity ) const noexcept { return find( entity ) != kAbsent; }

    [[nodiscard]] T* tryGet( const Entity entity ) noexcept
    {
        const std::uint32_t pos = find( entity );
        return pos == kAbsent ? nullptr : &dense_[pos];
    }

    [[nodiscard]] const T* tryGet( const Entity entity ) const noexcept
    {
        const std::uint32_t pos = find( entity );
        return pos == kAbsent ? nullptr : &dense_[pos];
    }

    /// Removes the component with swap-and-pop; returns false when absent.
    bool remove( const Entity entity ) override
    {
        const std::uint32_t pos = find( entity );
        if( pos == kAbsent )
        {
            return false;
        }
        const auto last = static_cast<std::uint32_t>( dense_.size() - 1U );
        if( pos != last )
        {
            dense_[pos] = std::move( dense_[last] );
            entities_[pos] = entities_[last];
            sparse_[entities_[pos].index] = pos;
        }
        dense_.pop_back();
        entities_.pop_back();
        sparse_[entity.index] = kAbsent;
        return true;
    }

    void clear() noexcept override
    {
        dense_.clear();
        entities_.clear();
        sparse_.clear();
    }

    [[nodiscard]] std::size_t size() const noexcept { return dense_.size(); }
    [[nodiscard]] std::span<const Entity> entities() const noexcept { return entities_; }
    [[nodiscard]] std::span<T> components() noexcept { return dense_; }
    [[nodiscard]] std::span<const T> components() const noexcept { return dense_; }

  private:
    static constexpr std::uint32_t kAbsent = Entity::kInvalidIndex;

    [[nodiscard]] std::uint32_t find( const Entity entity ) const noexcept
    {
        if( entity.isNull() || entity.index >= sparse_.size() )
        {
            return kAbsent;
        }
        const std::uint32_t pos = sparse_[entity.index];
        return pos == kAbsent || entities_[pos] != entity ? kAbsent : pos;
    }

    std::vector<T> dense_;
    std::vector<Entity> entities_;
    std::vector<std::uint32_t> sparse_;
};

template <typename RegistryT, typename... Ts> class View;

/// Owns entities and their component pools. Slots are recycled LIFO for deterministic handles.
class Registry
{
  public:
    [[nodiscard]] Entity createEntity();

    /// Destroys `entity` and all its components; returns false for stale or null handles.
    bool destroyEntity( Entity entity );

    [[nodiscard]] bool isAlive( Entity entity ) const noexcept;

    /// Destroys every entity; previously issued handles become stale.
    void clear();

    [[nodiscard]] std::size_t aliveCount() const noexcept { return aliveCount_; }

    /// Adds or replaces a component. Throws std::invalid_argument when `entity` is not alive.
    template <typename T, typename... Args> T& emplace( Entity entity, Args&&... args )
    {
        if( !isAlive( entity ) )
        {
            throw std::invalid_argument( "Registry::emplace on a dead entity" );
        }
        return pool<T>().emplace( entity, std::forward<Args>( args )... );
    }

    /// Returns the component. Throws std::out_of_range when absent.
    template <typename T, typename Self> [[nodiscard]] auto& get( this Self& self, Entity entity )
    {
        auto* component = self.template tryGet<T>( entity );
        if( component == nullptr )
        {
            throw std::out_of_range( "Registry::get on a missing component" );
        }
        return *component;
    }

    /// Returns a pointer to the component, or nullptr when absent or the handle is stale.
    template <typename T, typename Self> [[nodiscard]] auto* tryGet( this Self& self, Entity entity ) noexcept
    {
        auto* found = self.template findPool<T>();
        using Result = decltype( found->tryGet( entity ) );
        return found == nullptr ? Result{ nullptr } : found->tryGet( entity );
    }

    template <typename T> [[nodiscard]] bool has( const Entity entity ) const noexcept
    {
        return tryGet<T>( entity ) != nullptr;
    }

    /// Removes the component; returns false when absent.
    template <typename T> bool remove( Entity entity )
    {
        auto* found = findPool<T>();
        return found != nullptr && found->remove( entity );
    }

    /// Calls `fn( Entity, Ts&... )` (or `const Ts&...` on a const Registry) for every entity
    /// owning all `Ts`, in the dense order of the first type's pool. Do not change structure
    /// inside `fn`; queue such changes in a CommandBuffer instead.
    template <typename... Ts, typename Self, typename F>
    void each( this Self& self, F&& fn ) // NOLINT(cppcoreguidelines-missing-std-forward) -- invoked per entity in loop
    {
        static_assert( sizeof...( Ts ) > 0, "each requires at least one component type" );
        const auto pools = std::make_tuple( self.template findPool<Ts>()... );
        if( const bool allPresent = std::apply( []( const auto*... p ) { return ( ( p != nullptr ) && ... ); }, pools );
            !allPresent )
        {
            return;
        }
        const auto* lead = std::get<0>( pools );
        for( std::size_t i = 0; i < lead->size(); ++i )
        {
            const Entity entity = lead->entities()[i];
            std::apply(
                [&]( auto*... p )
                {
                    if( ( p->has( entity ) && ... ) )
                    {
                        std::invoke( fn, entity, *p->tryGet( entity )... );
                    }
                },
                pools );
        }
    }

    template <typename... Ts> [[nodiscard]] View<Registry, Ts...> view() noexcept;

    template <typename... Ts> [[nodiscard]] View<const Registry, Ts...> view() const noexcept;

  private:
    template <typename T> ComponentPool<T>& pool()
    {
        auto& slot = pools_[std::type_index( typeid( T ) )];
        if( !slot )
        {
            slot = std::make_unique<ComponentPool<T>>();
        }
        return static_cast<ComponentPool<T>&>( *slot );
    }

    template <typename T> [[nodiscard]] ComponentPool<T>* findPool() noexcept
    {
        const auto it = pools_.find( std::type_index( typeid( T ) ) );
        return it == pools_.end() ? nullptr : static_cast<ComponentPool<T>*>( it->second.get() );
    }

    template <typename T> [[nodiscard]] const ComponentPool<T>* findPool() const noexcept
    {
        const auto it = pools_.find( std::type_index( typeid( T ) ) );
        return it == pools_.end() ? nullptr : static_cast<const ComponentPool<T>*>( it->second.get() );
    }

    std::vector<std::uint32_t> generations_;
    std::vector<bool> alive_;
    std::vector<std::uint32_t> freeList_;
    std::size_t aliveCount_{ 0 };
    std::unordered_map<std::type_index, std::unique_ptr<detail::IComponentPool>> pools_;
};

/// Non-owning view over entities owning all `Ts`. `RegistryT` is `Registry` or `const Registry`.
template <typename RegistryT, typename... Ts> class View
{
  public:
    explicit View( RegistryT& registry ) noexcept : registry_{ &registry } {}

    template <typename F> void each( F&& fn ) const { registry_->template each<Ts...>( std::forward<F>( fn ) ); }

    [[nodiscard]] std::vector<Entity> entities() const
    {
        std::vector<Entity> result;
        registry_->template each<Ts...>( [&result]( const Entity e, const auto&... ) { result.push_back( e ); } );
        return result;
    }

  private:
    RegistryT* registry_;
};

template <typename... Ts> View<Registry, Ts...> Registry::view() noexcept
{
    return View<Registry, Ts...>{ *this };
}

template <typename... Ts> View<const Registry, Ts...> Registry::view() const noexcept
{
    return View<const Registry, Ts...>{ *this };
}

} // namespace pck::core::ecs
