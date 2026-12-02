#pragma once
#ifndef LC_RHI_TEST_FAULTS
#error RHI fault hooks are available only in dedicated test builds
#endif

namespace lc { namespace rhi { namespace test {
enum class Fault { None, Begin, AfterBegin, QueuedReadback, Submit, IncompleteReadback };
void setFault(Fault fault);
unsigned callbackCount();
}}}
