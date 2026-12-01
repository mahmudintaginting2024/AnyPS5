#pragma once

#include "SceTypes.hpp"

#include <cstddef>
#include <cstdint>

namespace NKWebKit::JscAbi {

struct JSCellLock {
    std::uint32_t structureId;
    std::uint8_t indexingTypeAndMisc;
    std::uint8_t type;
    std::uint8_t flags;
    std::uint8_t cellState;
};

static_assert(sizeof(JSCellLock) == 8);
static_assert(offsetof(JSCellLock, structureId) == 0);
static_assert(offsetof(JSCellLock, indexingTypeAndMisc) == 4);
static_assert(offsetof(JSCellLock, type) == 5);
static_assert(offsetof(JSCellLock, flags) == 6);
static_assert(offsetof(JSCellLock, cellState) == 7);

}  // namespace NKWebKit::JscAbi

extern "C" {

void APS5_VABI _ZN3JSC10JSCellLock8lockSlowEv(NKWebKit::JscAbi::JSCellLock* self);
void APS5_VABI _ZN3JSC10JSCellLock10unlockSlowEv(NKWebKit::JscAbi::JSCellLock* self);

}
