#include "hud_memory_probe.h"

#include <atomic>
#include <cstdint>

#ifdef _WIN32
#include <windows.h>

constexpr uintptr_t kPageSize = 0x1000;

static std::atomic<int> probeFaults{0};

static int FilterProbeException(unsigned long code, EXCEPTION_POINTERS* exception) {
    if (code == STATUS_GUARD_PAGE_VIOLATION) {
        // The fault cleared the guard flag: put it back for its owner.
        void* page = (void*)exception->ExceptionRecord->ExceptionInformation[1];
        MEMORY_BASIC_INFORMATION info;
        DWORD previous = 0;
        if (VirtualQuery(page, &info, sizeof(info)) != 0) {
            VirtualProtect(page, 1, info.Protect | PAGE_GUARD, &previous);
        }
        return EXCEPTION_EXECUTE_HANDLER;
    }

    if (code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_IN_PAGE_ERROR) {
        return EXCEPTION_EXECUTE_HANDLER;
    }

    return EXCEPTION_CONTINUE_SEARCH;
}

bool HudProbeReadable(const void* address, size_t size) {
    uintptr_t start = (uintptr_t)address;
    uintptr_t end = start + (size > 0 ? size : 1);
    if (end < start) {
        return false;
    }

    __try {
        for (uintptr_t probe = start; probe < end; probe = (probe & ~(kPageSize - 1)) + kPageSize) {
            (void)*(volatile const uint8_t*)probe;
        }
        return true;
    } __except (FilterProbeException(GetExceptionCode(), GetExceptionInformation())) {
        probeFaults.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
}

#else

// Linux: IsReadableMemory probes with write() (memory.cpp), only the count is kept here.
static std::atomic<int> probeFaults{0};

void HudCountProbeFault() { probeFaults.fetch_add(1, std::memory_order_relaxed); }

#endif

int HudTakeProbeFaultCount() { return probeFaults.exchange(0, std::memory_order_relaxed); }
