# libSceNKWebKit

## add Functional

- [WTF::CountingLock::lockSlow and unlockSlow](../../../core/libs/prx/libSceNKWebKit/src/WtfParkingLot.cpp) (libSceNKWebKit) - unverified on console. Null pointers throw `std::invalid_argument`; unlocking an unheld lock throws `std::logic_error` where WebKit faults or crashes. Follows pinned [CountingLock.h](https://github.com/WebKit/WebKit/blob/e12a212a531aeddc11259e8515671cf5188e038d/Source/WTF/wtf/CountingLock.h) and [LockAlgorithmInlines.h](https://github.com/WebKit/WebKit/blob/e12a212a531aeddc11259e8515671cf5188e038d/Source/WTF/wtf/LockAlgorithmInlines.h) on the 4-byte `uint32_t` lock word (held/parked bits, upper 30-bit wrapping count incremented by 4 on acquisition), using full 32-bit `Word` in `UnlockSlow` rather than narrowing to `uint8_t`. Closes when: compared with a console module.

## remove _ZN3WTF12CountingLock10unlockSlowEv

## remove _ZN3WTF12CountingLock8lockSlowEv
