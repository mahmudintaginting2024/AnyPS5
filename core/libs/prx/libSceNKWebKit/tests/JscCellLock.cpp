#include "prx/libSceNKWebKit/include/JscCellLockExports.hpp"
#include "prx/libSceNKWebKit/include/WtfParkingLotExports.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {

using NKWebKit::JscAbi::JSCellLock;

constexpr std::uint8_t IsHeldBit = 0x40u;
constexpr std::uint8_t HasParkedBit = 0x80u;
constexpr std::uint8_t LockMask = IsHeldBit | HasParkedBit;
constexpr std::uint8_t IndexingMask = 0x3Fu;

void Check(bool condition, int line) {
    if (!condition) {
        std::fprintf(stderr, "JscCellLock check failed at line %d\n", line);
        std::abort();
    }
}

#define Require(condition) Check((condition), __LINE__)

template<typename Exception, typename Function>
bool Throws(Function function) {
    try {
        function();
    } catch (const Exception&) {
        return true;
    }
    return false;
}

void LockWithFastPath(JSCellLock& cell) {
    std::atomic_ref<std::uint8_t> word(cell.indexingTypeAndMisc);
    std::uint8_t expected = static_cast<std::uint8_t>(word.load(std::memory_order_relaxed) & ~LockMask);
    if (!word.compare_exchange_weak(expected, static_cast<std::uint8_t>(expected | IsHeldBit), std::memory_order_acquire)) {
        _ZN3JSC10JSCellLock8lockSlowEv(&cell);
    }
}

void UnlockWithFastPath(JSCellLock& cell) {
    std::atomic_ref<std::uint8_t> word(cell.indexingTypeAndMisc);
    std::uint8_t expected = static_cast<std::uint8_t>((word.load(std::memory_order_relaxed) & ~LockMask) | IsHeldBit);
    if (!word.compare_exchange_weak(expected, static_cast<std::uint8_t>(expected & ~IsHeldBit), std::memory_order_release)) {
        _ZN3JSC10JSCellLock10unlockSlowEv(&cell);
    }
}

void TestNullAndInvalidStates() {
    Require(Throws<std::invalid_argument>([] { _ZN3JSC10JSCellLock8lockSlowEv(nullptr); }));
    Require(Throws<std::invalid_argument>([] { _ZN3JSC10JSCellLock10unlockSlowEv(nullptr); }));

    for (std::uint8_t badByte : {std::uint8_t{0x00}, std::uint8_t{0x15}, std::uint8_t{0x3F}, std::uint8_t{0x80}, std::uint8_t{0xBF}}) {
        JSCellLock cell{0x11223344u, badByte, 0x55u, 0x66u, 0x77u};
        Require(Throws<std::logic_error>([&] { _ZN3JSC10JSCellLock10unlockSlowEv(&cell); }));
        Require(cell.structureId == 0x11223344u);
        Require(cell.indexingTypeAndMisc == badByte);
        Require(cell.type == 0x55u && cell.flags == 0x66u && cell.cellState == 0x77u);
    }
}

void TestBitPreservation() {
    for (std::uint8_t payload : {std::uint8_t{0x00}, std::uint8_t{0x01}, std::uint8_t{0x25}, std::uint8_t{0x3F}}) {
        JSCellLock cell{0xDEADBEEFu, payload, 0x12u, 0x34u, 0x56u};
        _ZN3JSC10JSCellLock8lockSlowEv(&cell);
        Require(cell.indexingTypeAndMisc == static_cast<std::uint8_t>(payload | IsHeldBit));
        Require(cell.structureId == 0xDEADBEEFu && cell.type == 0x12u && cell.flags == 0x34u && cell.cellState == 0x56u);

        _ZN3JSC10JSCellLock10unlockSlowEv(&cell);
        Require(cell.indexingTypeAndMisc == payload);
        Require(cell.structureId == 0xDEADBEEFu && cell.type == 0x12u && cell.flags == 0x34u && cell.cellState == 0x56u);
    }
}

void TestContendedParkingAndParkingLotAddress() {
    JSCellLock cell{0x01020304u, 0x25u, 0xAAu, 0xBBu, 0xCCu};
    int shared = 0;

    _ZN3JSC10JSCellLock8lockSlowEv(&cell);
    Require(cell.indexingTypeAndMisc == 0x65u);

    std::atomic<bool> workerDone{false};
    std::thread worker([&] {
        _ZN3JSC10JSCellLock8lockSlowEv(&cell);
        const std::uint8_t held = std::atomic_ref<std::uint8_t>(cell.indexingTypeAndMisc).load(std::memory_order_relaxed);
        Require((held & IsHeldBit) != 0u);
        Require((held & IndexingMask) == 0x25u);
        Require(shared == 99);
        shared = 100;
        workerDone.store(true, std::memory_order_release);
        _ZN3JSC10JSCellLock10unlockSlowEv(&cell);
    });

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while ((std::atomic_ref<std::uint8_t>(cell.indexingTypeAndMisc).load(std::memory_order_acquire) & HasParkedBit) == 0u) {
        Require(std::chrono::steady_clock::now() < deadline);
        std::this_thread::yield();
    }
    Require(std::atomic_ref<std::uint8_t>(cell.indexingTypeAndMisc).load(std::memory_order_relaxed) == 0xE5u);
    _ZN3WTF10ParkingLot9unparkAllEPKv(&cell.indexingTypeAndMisc);
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    Require(!workerDone.load(std::memory_order_acquire));

    shared = 99;
    _ZN3JSC10JSCellLock10unlockSlowEv(&cell);

    worker.join();
    Require(workerDone.load(std::memory_order_acquire));
    Require(shared == 100);
    Require(cell.indexingTypeAndMisc == 0x25u);
    Require(cell.structureId == 0x01020304u && cell.type == 0xAAu && cell.flags == 0xBBu && cell.cellState == 0xCCu);
}

void TestMultithreadedMutualExclusion() {
    JSCellLock cell{0xCAFEBABEu, 0x2Au, 0x11u, 0x22u, 0x33u};
    int counter = 0;

    constexpr int ThreadCount = 4;
    constexpr int Iterations = 500;
    std::vector<std::thread> threads;
    threads.reserve(ThreadCount);
    for (int i = 0; i < ThreadCount; ++i) {
        threads.emplace_back([&, i] {
            for (int step = 0; step < Iterations; ++step) {
                if ((step + i) % 3 == 0) _ZN3JSC10JSCellLock8lockSlowEv(&cell);
                else LockWithFastPath(cell);
                Require((std::atomic_ref<std::uint8_t>(cell.indexingTypeAndMisc).load(std::memory_order_relaxed) & IndexingMask) == 0x2Au);
                ++counter;
                if ((step + i) % 3 == 0) _ZN3JSC10JSCellLock10unlockSlowEv(&cell);
                else UnlockWithFastPath(cell);
            }
        });
    }

    for (auto& thread : threads) thread.join();
    Require(counter == ThreadCount * Iterations);
    Require(cell.indexingTypeAndMisc == 0x2Au);
    Require(cell.structureId == 0xCAFEBABEu && cell.type == 0x11u && cell.flags == 0x22u && cell.cellState == 0x33u);
}

}

int main() {
    TestNullAndInvalidStates();
    TestBitPreservation();
    TestContendedParkingAndParkingLotAddress();
    TestMultithreadedMutualExclusion();
    std::puts("libSceNKWebKit JscCellLock tests passed");
    return 0;
}
