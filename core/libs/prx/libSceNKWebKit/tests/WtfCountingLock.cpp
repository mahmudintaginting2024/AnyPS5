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

using NKWebKit::WtfAbi::CountingLock;

constexpr std::uint32_t IsHeldBit = 1u;
constexpr std::uint32_t HasParkedBit = 2u;
constexpr std::uint32_t Mask = IsHeldBit | HasParkedBit;
constexpr std::uint32_t CountUnit = 4u;

void Check(bool condition, int line) {
    if (!condition) {
        std::fprintf(stderr, "WtfCountingLock check failed at line %d\n", line);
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

void LockWithFastPath(CountingLock& lock) {
    std::atomic_ref<std::uint32_t> word(lock.word);
    std::uint32_t expected = word.load(std::memory_order_relaxed) & ~Mask;
    if (!word.compare_exchange_weak(expected, (expected | IsHeldBit) + CountUnit, std::memory_order_acquire)) {
        _ZN3WTF12CountingLock8lockSlowEv(&lock);
    }
}

void UnlockWithFastPath(CountingLock& lock) {
    std::atomic_ref<std::uint32_t> word(lock.word);
    std::uint32_t expected = (word.load(std::memory_order_relaxed) & ~Mask) | IsHeldBit;
    if (!word.compare_exchange_weak(expected, expected & ~IsHeldBit, std::memory_order_release)) {
        _ZN3WTF12CountingLock10unlockSlowEv(&lock);
    }
}

void TestNullAndInvalidState() {
    Require(Throws<std::invalid_argument>([] { _ZN3WTF12CountingLock8lockSlowEv(nullptr); }));
    Require(Throws<std::invalid_argument>([] { _ZN3WTF12CountingLock10unlockSlowEv(nullptr); }));

    for (std::uint32_t invalid : {0u, 2u, 4u, 6u, 0x00010000u, 0x00010002u}) {
        CountingLock lock{invalid};
        Require(Throws<std::logic_error>([&] { _ZN3WTF12CountingLock10unlockSlowEv(&lock); }));
        Require(lock.word == invalid);
    }
}

void TestCountProgressionAndWrapAround() {
    CountingLock lock{0u};
    _ZN3WTF12CountingLock8lockSlowEv(&lock);
    Require(lock.word == 5u);
    _ZN3WTF12CountingLock10unlockSlowEv(&lock);
    Require(lock.word == 4u);

    _ZN3WTF12CountingLock8lockSlowEv(&lock);
    Require(lock.word == 9u);
    _ZN3WTF12CountingLock10unlockSlowEv(&lock);
    Require(lock.word == 8u);

    CountingLock highCount{0x12345600u};
    _ZN3WTF12CountingLock8lockSlowEv(&highCount);
    Require(highCount.word == 0x12345605u);
    _ZN3WTF12CountingLock10unlockSlowEv(&highCount);
    Require(highCount.word == 0x12345604u);

    CountingLock wrapping{0xFFFFFFFCu};
    _ZN3WTF12CountingLock8lockSlowEv(&wrapping);
    Require(wrapping.word == 1u);
    _ZN3WTF12CountingLock10unlockSlowEv(&wrapping);
    Require(wrapping.word == 0u);
}

void TestContendedParkingAndUnparking() {
    CountingLock lock{0u};
    int shared = 0;

    _ZN3WTF12CountingLock8lockSlowEv(&lock);
    Require(lock.word == 5u);

    std::atomic<bool> workerAcquired{false};
    std::thread worker([&] {
        _ZN3WTF12CountingLock8lockSlowEv(&lock);
        Require((std::atomic_ref<std::uint32_t>(lock.word).load(std::memory_order_relaxed) & IsHeldBit) != 0u);
        Require(shared == 41);
        shared = 42;
        workerAcquired.store(true, std::memory_order_release);
        _ZN3WTF12CountingLock10unlockSlowEv(&lock);
    });

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while ((std::atomic_ref<std::uint32_t>(lock.word).load(std::memory_order_acquire) & HasParkedBit) == 0u) {
        Require(std::chrono::steady_clock::now() < deadline);
        std::this_thread::yield();
    }
    Require(std::atomic_ref<std::uint32_t>(lock.word).load(std::memory_order_relaxed) == 7u);
    shared = 41;
    _ZN3WTF12CountingLock10unlockSlowEv(&lock);

    worker.join();
    Require(workerAcquired.load(std::memory_order_acquire));
    Require(shared == 42);
    Require((lock.word & Mask) == 0u);
    Require(lock.word >= 4u);
}

void TestContendedMutualExclusionAndOptimisticReads() {
    CountingLock lock{0u};
    std::atomic<int> first{0};
    std::atomic<int> second{0};
    std::atomic<bool> done{false};
    std::atomic<unsigned> validatedReads{0};

    constexpr int WriterCount = 4;
    constexpr int Iterations = 500;
    std::vector<std::thread> writers;
    writers.reserve(WriterCount);
    for (int i = 0; i < WriterCount; ++i) {
        writers.emplace_back([&, i] {
            for (int step = 0; step < Iterations; ++step) {
                if ((step + i) % 3 == 0) _ZN3WTF12CountingLock8lockSlowEv(&lock);
                else LockWithFastPath(lock);
                const int next = first.load(std::memory_order_relaxed) + 1;
                first.store(next, std::memory_order_relaxed);
                second.store(next, std::memory_order_relaxed);
                if ((step + i) % 3 == 0) _ZN3WTF12CountingLock10unlockSlowEv(&lock);
                else UnlockWithFastPath(lock);
            }
        });
    }

    std::vector<std::thread> readers;
    readers.reserve(2);
    for (int i = 0; i < 2; ++i) {
        readers.emplace_back([&] {
            std::atomic_ref<std::uint32_t> word(lock.word);
            while (!done.load(std::memory_order_acquire)) {
                const std::uint32_t before = word.load(std::memory_order_acquire);
                if (before & IsHeldBit) {
                    std::this_thread::yield();
                    continue;
                }
                const int a = first.load(std::memory_order_relaxed);
                const int b = second.load(std::memory_order_relaxed);
                std::atomic_thread_fence(std::memory_order_acquire);
                const std::uint32_t after = word.load(std::memory_order_relaxed);
                if ((before | Mask) == (after | Mask)) {
                    Require(a == b);
                    validatedReads.fetch_add(1, std::memory_order_relaxed);
                }
            }
        });
    }

    for (auto& writer : writers) writer.join();
    done.store(true, std::memory_order_release);
    for (auto& reader : readers) reader.join();

    Require(first.load(std::memory_order_relaxed) == WriterCount * Iterations);
    Require(second.load(std::memory_order_relaxed) == WriterCount * Iterations);
    Require((lock.word & Mask) == 0u);
    Require((lock.word >> 2) > 0u);
}

}

int main() {
    TestNullAndInvalidState();
    TestCountProgressionAndWrapAround();
    TestContendedParkingAndUnparking();
    TestContendedMutualExclusionAndOptimisticReads();
    std::puts("libSceNKWebKit WtfCountingLock tests passed");
    return 0;
}
