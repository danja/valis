// tests/ops/KnobReloadTest.cpp
//
// A knob keeps what was dialled in when the circuit is read again, unless the circuit's text gives it a new value.

#include "valis/KnobReload.h"

#include <cassert>
#include <cstdio>

int main()
{
    const auto after = [](const valis::KnobState& before, const char* node, const char* port, double declared)
    { return valis::knobAfterReload(before, node, port, declared); };
    const valis::KnobState dialled{"urn:c#tape", "feedback", 0.5, 0.8};

    assert(after(dialled, "urn:c#tape", "feedback", 0.5) == 0.8);      // the same text: a new sample rate, or an edit elsewhere
    assert(after(dialled, "urn:c#tape", "feedback", 0.3) == 0.3);      // the text was changed
    assert(after(dialled, "urn:c#tape", "time", 0.5) == 0.5);          // the slot moves another port now
    assert(after(dialled, "urn:d#tape", "feedback", 0.5) == 0.5);      // or belongs to another circuit
    assert(after({}, "urn:c#tape", "feedback", 0.25) == 0.25);         // it was not bound before
    std::printf("KnobReloadTest passed\n");
    return 0;
}
