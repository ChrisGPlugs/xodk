// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of JSON documents (<xodk/runtime/files/json.h>): each function is one call into its C++ twin
// (docs/cpp_style.md section 8). A C document is the C++ one; a C value is the C++ Value's bits.

#include <bit>
#include <new>
#include <string>
#include <type_traits>
#include <xodk/runtime/files/json.h>
#include <xodk/runtime/files/json.hpp>
#include "runtime/files/c_text.hpp"

using namespace xodk::runtime::files;

// The C document handle is the C++ document (standard layout, no members of its own).
struct xodk_json_document : json::Document {};

static_assert(XODK_JSON_WRONG_TYPE == static_cast<int>(json::Result::WRONG_TYPE));
static_assert(XODK_JSON_VALUE_OBJECT == static_cast<int>(json::ValueType::OBJECT));
static_assert(XODK_JSON_INDENTED == static_cast<int>(json::Formatting::INDENTED));
static_assert(sizeof(xodk_json_value) == sizeof(json::Value) && std::is_trivially_copyable_v<json::Value>);

namespace {

xodk_json_result ToC(json::Result result)
{
    return static_cast<xodk_json_result>(result);
}

xodk_json_value ToC(json::Value value)
{
    return std::bit_cast<xodk_json_value>(value);
}

json::Value FromC(xodk_json_value value)
{
    return std::bit_cast<json::Value>(value);
}

json::ParseOptions OptionsOf(const xodk_json_parse_options *options)
{
    json::ParseOptions parseOptions;
    if (options != nullptr) {
        parseOptions.allowComments = options->allow_comments;
        parseOptions.allowTrailingCommas = options->allow_trailing_commas;
    }
    return parseOptions;
}

void CopyError(const json::ParseError &parseError, xodk_json_parse_error *error)
{
    if (error == nullptr)
        return;
    error->line = parseError.line;
    error->column = parseError.column;
    CopyText(parseError.reason, error->reason, sizeof(error->reason));
}

}  // namespace

extern "C" const char *xodk_json_describe_result(xodk_json_result result)
{
    return json::DescribeResult(static_cast<json::Result>(result));
}

extern "C" xodk_json_result xodk_json_parse_text(const char *text, size_t length, const xodk_json_parse_options *options, xodk_json_document **document,
                                                 xodk_json_parse_error *error)
{
    *document = new (std::nothrow) xodk_json_document();
    if (*document == nullptr)
        return XODK_JSON_OUT_OF_MEMORY;
    json::ParseError parseError;
    std::string_view whole(text != nullptr ? text : "", text != nullptr ? length : 0);
    json::Result result = json::Document::ParseText(whole, OptionsOf(options), *document, &parseError);
    CopyError(parseError, error);
    if (result != json::Result::SUCCESS) {
        delete *document;
        *document = nullptr;
    }
    return ToC(result);
}

extern "C" xodk_json_result xodk_json_load_file(const char *path, const xodk_json_parse_options *options, xodk_json_document **document,
                                                xodk_json_parse_error *error)
{
    *document = new (std::nothrow) xodk_json_document();
    if (*document == nullptr)
        return XODK_JSON_OUT_OF_MEMORY;
    json::ParseError parseError;
    json::Result result = json::Document::LoadFile(path, OptionsOf(options), *document, &parseError);
    CopyError(parseError, error);
    if (result != json::Result::SUCCESS) {
        delete *document;
        *document = nullptr;
    }
    return ToC(result);
}

extern "C" xodk_json_document *xodk_json_create_object_document(void)
{
    auto *document = new (std::nothrow) xodk_json_document();
    if (document != nullptr)
        static_cast<json::Document &>(*document) = json::Document::CreateObjectDocument();
    return document;
}

extern "C" xodk_json_document *xodk_json_create_array_document(void)
{
    auto *document = new (std::nothrow) xodk_json_document();
    if (document != nullptr)
        static_cast<json::Document &>(*document) = json::Document::CreateArrayDocument();
    return document;
}

extern "C" void xodk_json_free_document(xodk_json_document *document)
{
    delete document;
}

extern "C" xodk_json_result xodk_json_save_file(const xodk_json_document *document, const char *path, xodk_json_formatting formatting)
{
    return ToC(document->SaveFile(path, static_cast<json::Formatting>(formatting)));
}

extern "C" xodk_json_result xodk_json_write_text(const xodk_json_document *document, xodk_json_formatting formatting, char *buffer, size_t size, size_t *length)
{
    std::string text;
    json::Result result = document->WriteText(static_cast<json::Formatting>(formatting), &text);
    size_t copied = CopyText(text, buffer, size);
    if (length != nullptr)
        *length = copied;
    return ToC(result);
}

extern "C" xodk_json_value xodk_json_get_root(const xodk_json_document *document)
{
    return ToC(document->GetRoot());
}

extern "C" xodk_json_value_type xodk_json_get_type(xodk_json_value value)
{
    return static_cast<xodk_json_value_type>(FromC(value).GetType());
}

extern "C" xodk_json_value xodk_json_get_member(xodk_json_value value, const char *name)
{
    return ToC(FromC(value).GetMember(TextOf(name)));
}

extern "C" xodk_json_value xodk_json_get_element(xodk_json_value value, size_t index)
{
    return ToC(FromC(value).GetElement(index));
}

extern "C" xodk_json_value xodk_json_find_by_pointer(xodk_json_value value, const char *pointer)
{
    return ToC(FromC(value).FindByPointer(TextOf(pointer)));
}

extern "C" size_t xodk_json_count_items(xodk_json_value value)
{
    return FromC(value).CountItems();
}

extern "C" size_t xodk_json_get_member_name_at(xodk_json_value value, size_t index, char *buffer, size_t size)
{
    return CopyText(FromC(value).GetMemberNameAt(index), buffer, size);
}

extern "C" xodk_json_value xodk_json_get_member_value_at(xodk_json_value value, size_t index)
{
    return ToC(FromC(value).GetMemberValueAt(index));
}

extern "C" size_t xodk_json_get_string_value(xodk_json_value value, const char *fallback, char *buffer, size_t size)
{
    return CopyText(FromC(value).GetStringValue(TextOf(fallback)), buffer, size);
}

extern "C" bool xodk_json_get_bool_value(xodk_json_value value, bool fallback)
{
    return FromC(value).GetBoolValue(fallback);
}

extern "C" int64_t xodk_json_get_integer_value(xodk_json_value value, int64_t fallback)
{
    return FromC(value).GetIntegerValue(fallback);
}

extern "C" uint64_t xodk_json_get_unsigned_value(xodk_json_value value, uint64_t fallback)
{
    return FromC(value).GetUnsignedValue(fallback);
}

extern "C" double xodk_json_get_real_value(xodk_json_value value, double fallback)
{
    return FromC(value).GetRealValue(fallback);
}

extern "C" xodk_json_result xodk_json_set_string_member(xodk_json_value object, const char *name, const char *value)
{
    return ToC(FromC(object).SetStringMember(TextOf(name), TextOf(value)));
}

extern "C" xodk_json_result xodk_json_set_bool_member(xodk_json_value object, const char *name, bool value)
{
    return ToC(FromC(object).SetBoolMember(TextOf(name), value));
}

extern "C" xodk_json_result xodk_json_set_integer_member(xodk_json_value object, const char *name, int64_t value)
{
    return ToC(FromC(object).SetIntegerMember(TextOf(name), value));
}

extern "C" xodk_json_result xodk_json_set_unsigned_member(xodk_json_value object, const char *name, uint64_t value)
{
    return ToC(FromC(object).SetUnsignedMember(TextOf(name), value));
}

extern "C" xodk_json_result xodk_json_set_real_member(xodk_json_value object, const char *name, double value)
{
    return ToC(FromC(object).SetRealMember(TextOf(name), value));
}

extern "C" xodk_json_result xodk_json_set_null_member(xodk_json_value object, const char *name)
{
    return ToC(FromC(object).SetNullMember(TextOf(name)));
}

extern "C" xodk_json_value xodk_json_set_object_member(xodk_json_value object, const char *name)
{
    return ToC(FromC(object).SetObjectMember(TextOf(name)));
}

extern "C" xodk_json_value xodk_json_set_array_member(xodk_json_value object, const char *name)
{
    return ToC(FromC(object).SetArrayMember(TextOf(name)));
}

extern "C" bool xodk_json_remove_member(xodk_json_value object, const char *name)
{
    return FromC(object).RemoveMember(TextOf(name));
}

extern "C" xodk_json_result xodk_json_append_string(xodk_json_value array, const char *value)
{
    return ToC(FromC(array).AppendString(TextOf(value)));
}

extern "C" xodk_json_result xodk_json_append_bool(xodk_json_value array, bool value)
{
    return ToC(FromC(array).AppendBool(value));
}

extern "C" xodk_json_result xodk_json_append_integer(xodk_json_value array, int64_t value)
{
    return ToC(FromC(array).AppendInteger(value));
}

extern "C" xodk_json_result xodk_json_append_unsigned(xodk_json_value array, uint64_t value)
{
    return ToC(FromC(array).AppendUnsigned(value));
}

extern "C" xodk_json_result xodk_json_append_real(xodk_json_value array, double value)
{
    return ToC(FromC(array).AppendReal(value));
}

extern "C" xodk_json_result xodk_json_append_null(xodk_json_value array)
{
    return ToC(FromC(array).AppendNull());
}

extern "C" xodk_json_value xodk_json_append_object(xodk_json_value array)
{
    return ToC(FromC(array).AppendObject());
}

extern "C" xodk_json_value xodk_json_append_array(xodk_json_value array)
{
    return ToC(FromC(array).AppendArray());
}

extern "C" bool xodk_json_remove_element(xodk_json_value array, size_t index)
{
    return FromC(array).RemoveElement(index);
}
