#include "prx/libSceJsc/include/ApiBridgeExports.hpp"
#include "prx/libSceNKWebKit/include/JsonExports.hpp"
#include "prx/libSceNKWebKit/include/WtfExports.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>

#include "../src/WtfTextAbi.hpp"

namespace {

using Builder = NKWebKit::WtfAbi::StringBuilder;
using WtfString = NKWebKit::WtfAbi::String;
using JscView = Jsc::WtfAbi::StringView;

void Check(bool value, int line) {
    if (!value) {
        std::fprintf(stderr, "JscJsonEscapeString check failed at line %d\n", line);
        std::exit(1);
    }
}

#define Require(value) Check((value), __LINE__)

struct ScopedBuilder {
    Builder builder{};

    explicit ScopedBuilder(bool crashOnOverflow = true) {
        builder.shouldCrashOnOverflow = crashOnOverflow;
        builder.is8Bit = true;
    }

    ~ScopedBuilder() {
        NKWebKit::WtfAbi::Release(builder.buffer);
        builder.buffer = nullptr;
    }

    ScopedBuilder(const ScopedBuilder&) = delete;
    ScopedBuilder& operator=(const ScopedBuilder&) = delete;
};

void Escape(Builder& builder, JscView view) {
    _ZN3WTF8JSONImpl5Value12escapeStringERNS_13StringBuilderENS_10StringViewE(
        reinterpret_cast<Jsc::WtfAbi::StringBuilder*>(&builder), view);
}

void Escape8(Builder& builder, const void* data, unsigned length) {
    Escape(builder, JscView{data, length, true});
}

void Escape8(Builder& builder, const char* text) {
    Escape8(builder, text, static_cast<unsigned>(std::strlen(text)));
}

void Escape16(Builder& builder, const char16_t* data, unsigned length) {
    Escape(builder, JscView{data, length, false});
}

std::u16string Units(const NKWebKit::WtfAbi::StringImpl* impl, unsigned length) {
    std::u16string result;
    result.reserve(length);
    for (unsigned i = 0; i < length; ++i) {
        if (impl->hashAndFlags & 4) result += static_cast<const unsigned char*>(impl->data)[i];
        else result += static_cast<const char16_t*>(impl->data)[i];
    }
    return result;
}

std::u16string Contents(const Builder& builder) {
    if (builder.length == 0) return {};
    if (builder.string.impl) return Units(builder.string.impl, static_cast<unsigned>(builder.length));
    Require(builder.buffer != nullptr);
    return Units(builder.buffer, static_cast<unsigned>(builder.length));
}

template<typename Exception, typename Function>
bool Throws(Function function) {
    try {
        function();
    } catch (const Exception&) {
        return true;
    }
    return false;
}

void TestEmptyViews() {
    ScopedBuilder empty;
    Escape(empty.builder, JscView{nullptr, 0, true});
    Escape(empty.builder, JscView{nullptr, 0, false});
    Escape8(empty.builder, "ignored", 0);
    const char16_t wide[] = {u'x'};
    Escape16(empty.builder, wide, 0);
    Require(empty.builder.length == 0 && empty.builder.buffer == nullptr && empty.builder.string.impl == nullptr);

    ScopedBuilder existing;
    _ZN3WTF13StringBuilder16appendCharactersEPKhj(&existing.builder, reinterpret_cast<const unsigned char*>("keep"), 4);
    Escape(existing.builder, JscView{nullptr, 0, true});
    Require(Contents(existing.builder) == u"keep");
}

void TestPrintableAsciiAndShortEscapes() {
    ScopedBuilder plain;
    Escape8(plain.builder, " !#$%&'()*+,-./09:;=?@AZ[]^_`az{|}~");
    Require(Contents(plain.builder) == u" !#$%&'()*+,-./09:;=?@AZ[]^_`az{|}~");
    Require(plain.builder.is8Bit);

    ScopedBuilder escapes;
    Escape8(escapes.builder, "\b\f\n\r\t\\\"");
    Require(Contents(escapes.builder) == u"\\b\\f\\n\\r\\t\\\\\\\"");

    ScopedBuilder scriptTags;
    Escape8(scriptTags.builder, "<script>\"a/b\"</script>");
    Require(Contents(scriptTags.builder) == u"\\u003Cscript\\u003E\\\"a/b\\\"\\u003C/script\\u003E");
}

void TestControlsAndLatin1Bytes() {
    const unsigned char bytes[] = {0x00, 0x01, 0x07, 0x0B, 0x0E, 0x1B, 0x1F, 0x7F, 0x80, 0xA0, 0xE9, 0xFF};
    ScopedBuilder out;
    Escape8(out.builder, bytes, static_cast<unsigned>(sizeof(bytes)));
    Require(Contents(out.builder)
        == u"\\u0000\\u0001\\u0007\\u000B\\u000E\\u001B\\u001F\\u007F\\u0080\\u00A0\\u00E9\\u00FF");
}

void TestUtf16AndSurrogates() {
    const char16_t units[] = {
        u'A', 0x0000, u'<', u'>', u'"', u'\\', u'\n', 0x007F, 0x00FF,
        0x0100, 0x20AC, 0xABCD, 0xD83D, 0xDE00, 0xD800, 0xDC00, 0xFFFD, 0xFFFF
    };
    ScopedBuilder out;
    Escape16(out.builder, units, static_cast<unsigned>(sizeof(units) / sizeof(units[0])));
    Require(Contents(out.builder)
        == u"A\\u0000\\u003C\\u003E\\\"\\\\\\n\\u007F\\u00FF"
           u"\\u0100\\u20AC\\uABCD\\uD83D\\uDE00\\uD800\\uDC00\\uFFFD\\uFFFF");
}

void TestExistingBuildersAndOverflow() {
    ScopedBuilder widePrefix;
    const char16_t greek[] = {0x03B1, u':'};
    _ZN3WTF13StringBuilder16appendCharactersEPKDsj(&widePrefix.builder, greek, 2);
    Require(!widePrefix.builder.is8Bit);
    Escape8(widePrefix.builder, "<x>\n");
    Require(!widePrefix.builder.is8Bit);
    Require(Contents(widePrefix.builder) == std::u16string({0x03B1, u':'}) + u"\\u003Cx\\u003E\\n");

    ScopedBuilder reified;
    _ZN3WTF13StringBuilder16appendCharactersEPKhj(&reified.builder, reinterpret_cast<const unsigned char*>("pre:"), 4);
    _ZNK3WTF13StringBuilder11reifyStringEv(&reified.builder);
    Require(reified.builder.string.impl != nullptr);
    Escape8(reified.builder, "\"ok\"");
    Require(Contents(reified.builder) == u"pre:\\\"ok\\\"");

    ScopedBuilder overflowed(false);
    overflowed.builder.overflowed = true;
    Escape8(overflowed.builder, "ignored");
    Require(overflowed.builder.overflowed && overflowed.builder.length == 0);
}

void TestParityWithJsonValueWrite() {
    const char16_t sample[] = {u'h', u'i', u'\t', u'<', 0x20AC, 0xD83D, 0xDE00, u'"', 0x0000};
    constexpr unsigned sampleLength = static_cast<unsigned>(sizeof(sample) / sizeof(sample[0]));
    ScopedBuilder sourceBuilder;
    _ZN3WTF13StringBuilder16appendCharactersEPKDsj(&sourceBuilder.builder, sample, sampleLength);
    _ZNK3WTF13StringBuilder11reifyStringEv(&sourceBuilder.builder);
    auto value = _ZN3WTF8JSONImpl5Value6createERKNS_6StringE(sourceBuilder.builder.string);

    ScopedBuilder fromValue;
    value->vptr->writeJSON(value.Get(), fromValue.builder);

    ScopedBuilder fromEscape;
    _ZN3WTF13StringBuilder16appendCharactersEPKhj(&fromEscape.builder, reinterpret_cast<const unsigned char*>("\""), 1);
    Escape16(fromEscape.builder, sample, sampleLength);
    _ZN3WTF13StringBuilder16appendCharactersEPKhj(&fromEscape.builder, reinterpret_cast<const unsigned char*>("\""), 1);

    Require(Contents(fromEscape.builder) == Contents(fromValue.builder));
}

void TestInvalidArguments() {
    ScopedBuilder out;
    _ZN3WTF13StringBuilder16appendCharactersEPKhj(&out.builder, reinterpret_cast<const unsigned char*>("ok"), 2);
    Require(Throws<std::invalid_argument>([] {
        _ZN3WTF8JSONImpl5Value12escapeStringERNS_13StringBuilderENS_10StringViewE(nullptr, JscView{nullptr, 0, true});
    }));
    Require(Throws<std::invalid_argument>([&] { Escape(out.builder, JscView{nullptr, 1, true}); }));
    Require(Throws<std::invalid_argument>([&] { Escape(out.builder, JscView{nullptr, 1, false}); }));
    Require(Contents(out.builder) == u"ok");
}

}

int main() {
    TestEmptyViews();
    TestPrintableAsciiAndShortEscapes();
    TestControlsAndLatin1Bytes();
    TestUtf16AndSurrogates();
    TestExistingBuildersAndOverflow();
    TestParityWithJsonValueWrite();
    TestInvalidArguments();
    std::puts("libSceNKWebKit JscJsonEscapeString tests passed");
    return 0;
}
