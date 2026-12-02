#pragma once

namespace lc { namespace viewer { namespace detail {
constexpr unsigned GlNoError=0, GlInvalidEnum=0x0500, GlewOk=0;
enum class GlewBoundary { Ok, PriorError, InitFailure, ProbeError };
// Only call with an owned current context; no other GL call may intervene.
// Errors observed before initialization fail explicitly, even GlInvalidEnum.
template<class Initialize, class GetError>
GlewBoundary checkedGlew(Initialize initialize, GetError getError) {
    if (getError()!=GlNoError) return GlewBoundary::PriorError;
    if (initialize()!=GlewOk) return GlewBoundary::InitFailure;
    const auto first=getError(), second=getError();
    return (first==GlNoError || first==GlInvalidEnum) && second==GlNoError
        ? GlewBoundary::Ok : GlewBoundary::ProbeError;
}
}}}
