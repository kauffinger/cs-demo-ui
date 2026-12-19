#pragma once

#include <cstddef>

// Not VirtualQuery: in CS2's address space it's slow, as it sizes the whole region.
bool HudProbeReadable(const void* address, size_t size);

#ifndef _WIN32
void HudCountProbeFault();
#endif

int HudTakeProbeFaultCount();
