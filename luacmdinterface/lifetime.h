#pragma once
#include <utility>
#include <type_traits>

namespace lc { namespace cli {
// Cleanup closures are allocation-free and run once in reverse acquisition order.
template<class F> class ScopeExit {
    static_assert(std::is_nothrow_move_constructible<F>::value, "Cleanup must move without throwing");
public:
    explicit ScopeExit(F action) : action_(std::move(action)) {}
    ScopeExit(const ScopeExit&)=delete;
    ScopeExit& operator=(const ScopeExit&)=delete;
    ScopeExit(ScopeExit&& other) noexcept : action_(std::move(other.action_)), active_(other.active_) { other.active_=false; }
    ~ScopeExit() { if (active_) action_(); }
private:
    F action_;
    bool active_=true;
};
template<class F> ScopeExit<F> onScopeExit(F action) { return ScopeExit<F>(std::move(action)); }
}}
