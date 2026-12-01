# libSceJsc

## add Functional

- [WTF::JSONImpl::Value::escapeString](../../../core/libs/prx/libSceJsc/src/ApiBridge.cpp) (libSceJsc) - not compared with a console module; the console WTF version is unverified. `StringBuilder` storage lives only in libSceNKWebKit, which registers the escaping helper at load on the 40-byte `StringBuilder` layout both libraries model; unregistered, a call throws `NotImplemented_nid_no_patch`. Escaping follows pinned [JSONValues.cpp](https://github.com/WebKit/WebKit/blob/c55364d53f971f63a709976f168d932d558b8909/Source/WTF/wtf/JSONValues.cpp#L528-L566): `\b`, `\f`, `\n`, `\r`, `\t`, `\\` and `\"` use short escapes, printable ASCII other than `<` and `>` is appended verbatim, and controls, `<`, `>`, code units from 127 and UTF-16 surrogates emit uppercase `\uXXXX` sequences one code unit at a time. A null builder or a view with nonzero length and null characters throws `std::invalid_argument`; an overflowed builder is left unchanged. Closes when: compared with a console module.

## remove _ZN3WTF8JSONImpl5Value12escapeStringERNS_13StringBuilderENS_10StringViewE
