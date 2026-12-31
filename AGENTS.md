# AGENTS.md — Modern Greenfield C++ Guidelines

## 1. Core Philosophy & Standards
- **Language Standard:** Target modern C++ (C++20 minimum; C++23 features encouraged where supported by the toolchain).
- **C++ Core Guidelines:** Adhere strictly to the [C++ Core Guidelines](https://github.com/isocpp/CppCoreGuidelines). When choosing between multiple approaches, prefer the guideline-compliant option and cite the relevant rule ID (e.g., `R.1`, `I.2`, `C.41`, `ES.23`) when explaining design decisions or reviews.
- **Zero Warnings:** Code must compile cleanly with warnings treated as errors (`-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror` on GCC/Clang, or `/W4 /WX` on MSVC).
- **No Unsolicited Changes:** Do not run `git commit`, `git push`, `git pull`, or modify CI/CD pipelines unless explicitly instructed.

---

## 2. Architecture: Functional Core, Imperative Shell
Separate pure computation from side effects at the module and namespace level:

- **Functional Core (`core/` or `domain/`):**
  - Write pure, deterministic functions and value types that transform inputs into outputs with zero I/O, no filesystem/network access, no clocks/RNG calls, and no global mutable state.
  - Favor immutable inputs (`const T&`, `std::span<const T>`, `std::string_view`) and return values directly (relying on RVO/move semantics) rather than mutating out-parameters (`F.20`).
  - Core logic must be trivially unit-testable without mocks, stubs, or test harnesses.
- **Imperative Shell (`io/`, `app/`, `adapters/`):**
  - Push all side effects—file I/O, sockets, databases, CLI parsing, wall-clock time, logging, and OS calls—to the thin outer boundary.
  - The shell gathers raw data, passes plain immutable values into the Functional Core, receives computed decisions/commands, and executes the resulting side effects.
  - Never leak third-party I/O, serialization, or OS types into the Functional Core.

---

## 3. First-Class Object-Oriented Boundaries
Keep object boundaries explicit, cohesive, and invariant-preserving:

- **Enforce Class Invariants (`C.2`, `C.41`):** Constructors must establish a valid invariant, and every public member function must preserve it. Avoid two-phase initialization (`init()` methods).
- **Encapsulation (`C.9`, `C.134`):** Keep data members `private` in classes with invariants. Expose behavior, not raw state—avoid gratuitous getter/setter pairs that turn a class into a passive bag of mutable data.
- **Passive Data (`C.1`, `C.2`):** If a type has no invariant and members can vary independently, make it a plain `struct` with public fields (ideal for DTOs and Functional Core inputs/outputs).
- **Resource Safety (RAII - `R.1`, `E.6`):** Bind every resource (memory, file descriptors, locks, handles) to a scoped object whose destructor releases it deterministically. Follow the **Rule of Zero (`C.20`)** by default; if custom resource management is unavoidable, follow the **Rule of Five (`C.21`)** and isolate it in a single-purpose wrapper class.
- **Explicit Boundaries:** Mark single-argument constructors and conversion operators `explicit` (`C.46`, `C.164`). Keep headers self-contained with minimal includes; prefer forward declarations and Pimpl where ABI stability or compile times matter.

---

## 4. Composition Over Inheritance
- **Default to Composition:** Build complex behavior by combining small, focused value types, free functions, and member objects rather than extending base classes.
- **Static Polymorphism First:** Use C++20 `concept`s, templates, and `std::variant` + `std::visit` for closed sets of types instead of heap-allocated class hierarchies and `virtual` dispatch.
- **When Inheritance Is Allowed:**
  - Use public inheritance *only* for true `is-a` behavioral substitution at a dynamic runtime boundary (e.g., plugin interfaces or imperative-shell adapters).
  - Interface base classes (`I.25`) must be pure abstract, have no data members, delete copy/move operations (`C.67`), and declare a `public: virtual ~Interface() = default;` (`C.35`, `C.127`).
  - Mark concrete leaf overrides `final` and every overriding function `override` (`C.128`).
  - Never use implementation inheritance to share helper code.


## 4.5. Game Architecture: Entity Component System (ECS)
When building game or simulation subsystems, use ECS as the primary architectural pattern instead of deep `GameObject` / `Actor` inheritance hierarchies.

- **Entities (`Entity`):**
  - Treat entities as lightweight, opaque identifiers (e.g., generational IDs / handles)—never base classes, never smart pointers, and never containers of behavior.
- **Components (Pure Data):**
  - Keep components small, cohesive, plain `struct` types with public data and no behavior (`C.1`, `C.2`).
  - Favor trivially copyable, cache-friendly layouts (contiguous storage / SoA or archetype tables) over heap-allocated objects and pointer chasing.
  - Keep components focused on a single concern (e.g., `Transform`, `Velocity`, `Health`, `Collider`) so entities are assembled purely through composition.
  - Never put rendering handles, OS resources, or non-deterministic side effects inside simulation components unless isolated to a shell/adapter layer.
- **Systems (Behavior & Functional Core Integration):**
  - Express gameplay and simulation logic as stateless systems operating over queried component views/spans.
  - **Deterministic Tick:** Pass fixed timestep (`dt`) and immutable external inputs (e.g., `InputSnapshot`) explicitly into systems—never read wall-clock time, global singletons, or raw OS input inside simulation systems.
  - **Explicit Read/Write Access:** Declare component mutability clearly in system signatures (e.g., `const Position&` read-only vs. `Velocity&` read-write) to prevent accidental aliasing and keep parallel scheduling safe.
  - **No Structural Mutation Mid-Iteration:** Queue entity creation, destruction, and component add/remove operations via a command buffer (deferred structural changes) applied at explicit sync points between system phases.
- **Functional Core vs. Imperative Shell in ECS:**
  - **Core:** Simulation systems, physics, AI decisions, and game rules run deterministically against ECS component data and emit events/commands.
  - **Shell:** Input polling, windowing, audio playback, rendering submission, networking, and asset I/O live at the edges, translating external state into ECS components/events and reading snapshots out to render/emit effects.
- **Boundary Discipline:**
  - Keep game-domain invariants inside explicit validation functions or transition systems rather than hiding them inside component setters.
  - Use explicit system phase ordering (e.g., `Input -> Simulation -> Physics -> Animation -> Audio/RenderSnapshot`) so data flow is readable from the schedule itself.

---

## 5. Modern C++ Coding Rules
- **Memory & Ownership:**
  - No raw `new` or `delete` in application or domain code (`R.11`).
  - Use value semantics by default. When dynamic lifetime is required, express ownership explicitly with `std::unique_ptr` (`R.20`) or, rarely, `std::shared_ptr` (`R.21`).
  - Borrow non-owning references using `T*` (nullable, non-owning), `T&` (non-null, non-owning), `std::span<T>` (contiguous views), or `std::string_view` (read-only strings).
- **Error Handling:**
  - Prefer `std::expected<T, E>` (C++23) for expected, recoverable failures—especially across Functional Core / Imperative Shell boundaries—so error paths remain explicit in the type system.
  - Reserve exceptions for truly exceptional, unrecoverable contract violations or deep constructor failures where returning an expected value is impractical. Never silently swallow errors.
- **Const & Correctness:**
  - Default variables, member functions, and parameters to `const` and `constexpr` where applicable (`Con.1`–`Con.5`).
  - Use `[[nodiscard]]` on pure functions, factory functions, and error-returning types (`std::expected`).
  - Prefer `enum class` over unscoped `enum` (`Enum.3`).
- **Safety & Bounds:**
  - Use `<ranges>`, standard algorithms, and range-based `for` loops instead of raw index loops where readability improves (`ES.71`).
  - Avoid C-style casts (`ES.48`), C-style arrays (`SL.con.1`), raw `printf` (use `std::format`/`std::print`), and preprocessor macros for constants or functions (`ES.30`, `ES.31`).
- **Modern C++20/23 Idioms & Hygiene:**
  - Use **C++20 designated initializers** for aggregate struct construction (e.g., `Vec2{ .x = 1.0F, .y = 2.0F }`).
  - Narrow single-use condition variables with **C++17 `if`-init statements** (e.g., `if( const float distSq = ...; distSq <= r * r )`).
  - Prefer **`constexpr` over `const`** for compile-time evaluable values, structs, and pure helper calls.
  - Mark unmodified **by-value parameters `const`** in function definitions and inline bodies.
  - Prefer **C++23 `<ranges>` algorithms** (such as `std::ranges::contains`), **structured bindings**, and unambiguous **CTAD** (`const std::array sides{ ... };`).
  - Keep **`#include`s minimal** (no unused headers), omit **redundant outer parentheses** in boolean expressions/ternaries, and avoid **dead initializers** when every branch assigns before read.
  - Keep logically mutating Pimpl methods non-`const` (with a brief comment explaining logical state mutation) even though `std::unique_ptr<Impl>` does not propagate `const`.

---

## 6. Build, Verification & Tooling
- **Build System:** Use modern target-based CMake (`target_include_directories`, `target_compile_features`, `target_link_libraries`). Never use global `include_directories` or `add_compile_options`.
- **Static Analysis & Sanitizers:**
  - Keep code clean under `clang-tidy` (enforcing `cppcoreguidelines-*`, `modernize-*`, `bugprone-*`, `performance-*`, and `readability-*`).
  - Run tests with AddressSanitizer and UndefinedBehaviorSanitizer (`-fsanitize=address,undefined`) enabled in debug/CI builds.
- **Testing:**
  - Pure Functional Core code gets fast, deterministic property/unit tests with zero mocking.
  - Imperative Shell adapters get focused integration tests verifying boundary contracts.
- **Before Finishing Any Task:**
  1. Format all created/modified C++ files with `clang-format -i` using the repository `.clang-format` config.
  2. Ensure the project configures and builds cleanly with zero warnings.
  3. Run `clang-tidy` on all created/modified C++ files using the `native-debug` `compile_commands.json` (`CMAKE_EXPORT_COMPILE_COMMANDS=ON`) and resolve all warnings.
  4. Run the relevant unit/integration test targets.
  5. Report the exact files changed, tests/checks run, and any remaining assumptions or trade-offs.
