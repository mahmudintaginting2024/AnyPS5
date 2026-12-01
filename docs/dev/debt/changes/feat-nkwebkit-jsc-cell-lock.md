# libSceNKWebKit

## add Functional

- [JSC::JSCellLock::lockSlow and unlockSlow](../../../core/libs/prx/libSceNKWebKit/src/JscCellLock.cpp) (libSceNKWebKit) - unverified on console. Null pointers throw `std::invalid_argument`; unlocking an unheld cell throws `std::logic_error` where WebKit faults or crashes. Follows pinned [JSCell.cpp](https://github.com/WebKit/WebKit/blob/c55364d53f971f63a709976f168d932d558b8909/Source/JavaScriptCore/runtime/JSCell.cpp#L300-L310) and [IndexingType.h](https://github.com/WebKit/WebKit/blob/c55364d53f971f63a709976f168d932d558b8909/Source/JavaScriptCore/runtime/IndexingType.h) (unchanged in PS5 11.x): locks bit `0x40` and parks via bit `0x80` on `m_indexingTypeAndMisc` (offset 4 of the 8-byte `JSCell`) through `WTF::ParkingLot`, preserving the lower 6 indexing bits and adjacent fields. Closes when: compared with a console module.

## remove _ZN3JSC10JSCellLock10unlockSlowEv

## remove _ZN3JSC10JSCellLock8lockSlowEv
