/*
 * Copyright (C) 2015-2019 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 * Derived from Source/JavaScriptCore/runtime/JSCell.cpp@c55364d53f971f63a709976f168d932d558b8909
 * Derived from Source/JavaScriptCore/runtime/IndexingType.h@c55364d53f971f63a709976f168d932d558b8909
 * Derived from Source/WTF/wtf/LockAlgorithmInlines.h@c55364d53f971f63a709976f168d932d558b8909
 */

#include "prx/libSceNKWebKit/include/JscCellLockExports.hpp"
#include "prx/libSceNKWebKit/include/WtfParkingLotExports.hpp"

#include <atomic>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <thread>

namespace {

using NKWebKit::JscAbi::JSCellLock;
using NKWebKit::WtfAbi::BeforeSleepLambda;
using NKWebKit::WtfAbi::ParkResult;
using NKWebKit::WtfAbi::UnparkCallbackLambda;
using NKWebKit::WtfAbi::UnparkResult;
using NKWebKit::WtfAbi::ValidationLambda;

constexpr std::uint8_t IndexingTypeLockIsHeld = 0x40u;
constexpr std::uint8_t IndexingTypeLockHasParked = 0x80u;
constexpr std::uint8_t IndexingTypeLockMask = IndexingTypeLockIsHeld | IndexingTypeLockHasParked;
constexpr unsigned SpinLimit = 40;
constexpr std::intptr_t BargingOpportunity = 0;
constexpr std::intptr_t DirectHandoff = 1;
constexpr WTF::TimeWithDynamicClockType Infinity{std::numeric_limits<double>::infinity(), WTF::ClockType::Wall};

JSCellLock& Checked(JSCellLock* self, const char* caller) {
    if (!self) throw std::invalid_argument(std::string("JSC::") + caller + ": null pointer");
    return *self;
}

struct ParkValidationContext {
    std::uint8_t* word;
    std::uint8_t expected;
};

bool APS5_VABI ValidateWord(void* argument) {
    const auto* context = static_cast<const ParkValidationContext*>(argument);
    return std::atomic_ref<std::uint8_t>(*context->word).load() == context->expected;
}

void APS5_VABI NoOpBeforeSleep(void*) {}

std::intptr_t APS5_VABI HandleUnpark(void* argument, UnparkResult result) {
    auto* word = static_cast<std::uint8_t*>(argument);
    std::atomic_ref<std::uint8_t> lock(*word);
    if (result.didUnparkThread && result.timeToBeFair) return DirectHandoff;
    std::uint8_t value = lock.load();
    std::uint8_t newValue;
    do {
        newValue = static_cast<std::uint8_t>(value & ~IndexingTypeLockMask);
        if (result.mayHaveMoreThreads) newValue = static_cast<std::uint8_t>(newValue | IndexingTypeLockHasParked);
    } while (!lock.compare_exchange_weak(value, newValue));
    return BargingOpportunity;
}

}  // namespace

extern "C" {

void APS5_VABI _ZN3JSC10JSCellLock8lockSlowEv(JSCellLock* self) {
    std::uint8_t& word = Checked(self, "JSCellLock::lockSlow").indexingTypeAndMisc;
    std::atomic_ref<std::uint8_t> lock(word);
    unsigned spinCount = 0;
    for (;;) {
        std::uint8_t currentValue = lock.load();
        if (!(currentValue & IndexingTypeLockIsHeld)) {
            if (lock.compare_exchange_weak(currentValue, static_cast<std::uint8_t>(currentValue | IndexingTypeLockIsHeld))) return;
            continue;
        }
        if (!(currentValue & IndexingTypeLockHasParked) && spinCount < SpinLimit) {
            ++spinCount;
            std::this_thread::yield();
            continue;
        }
        if (!(currentValue & IndexingTypeLockHasParked)) {
            const auto newValue = static_cast<std::uint8_t>(currentValue | IndexingTypeLockHasParked);
            if (!lock.compare_exchange_weak(currentValue, newValue)) continue;
            currentValue = newValue;
        }
        ParkValidationContext context{&word, currentValue};
        const ValidationLambda validation{&ValidateWord, &context};
        const BeforeSleepLambda beforeSleep{&NoOpBeforeSleep, nullptr};
        const ParkResult parkResult = _ZN3WTF10ParkingLot21parkConditionallyImplEPKvRKNS_12ScopedLambdaIFbvEEERKNS3_IFvvEEERKNS_24TimeWithDynamicClockTypeE(
            &word, &validation, &beforeSleep, &Infinity);
        if (parkResult.wasUnparked && parkResult.token == DirectHandoff) {
            if (!(lock.load() & IndexingTypeLockIsHeld)) throw std::logic_error("JSC::JSCellLock: direct handoff of a lock that is not held");
            return;
        }
    }
}

void APS5_VABI _ZN3JSC10JSCellLock10unlockSlowEv(JSCellLock* self) {
    std::uint8_t& word = Checked(self, "JSCellLock::unlockSlow").indexingTypeAndMisc;
    std::atomic_ref<std::uint8_t> lock(word);
    for (;;) {
        std::uint8_t oldValue = lock.load();
        if ((oldValue & IndexingTypeLockMask) != IndexingTypeLockIsHeld
            && (oldValue & IndexingTypeLockMask) != IndexingTypeLockMask) {
            throw std::logic_error("JSC::JSCellLock: invalid value for lock");
        }
        if ((oldValue & IndexingTypeLockMask) == IndexingTypeLockIsHeld) {
            if (lock.compare_exchange_weak(oldValue, static_cast<std::uint8_t>(oldValue & ~IndexingTypeLockIsHeld))) return;
            continue;
        }
        const UnparkCallbackLambda callback{&HandleUnpark, &word};
        _ZN3WTF10ParkingLot13unparkOneImplEPKvRKNS_12ScopedLambdaIFlNS0_12UnparkResultEEEE(&word, &callback);
        return;
    }
}

}
