// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of INI documents (<xodk/runtime/files/ini.h>): each function is one call into its C++ twin
// (docs/cpp_style.md section 8). A C document is the C++ one.

#include <new>
#include <string>
#include <vector>
#include <xodk/runtime/files/ini.h>
#include <xodk/runtime/files/ini.hpp>
#include "runtime/files/c_text.hpp"

using namespace xodk::runtime::files;

// The C document handle is the C++ document (standard layout, no members of its own).
struct xodk_ini_document : ini::Document {};

static_assert(XODK_INI_INVALID_VALUE == static_cast<int>(ini::Result::INVALID_VALUE));

namespace {

xodk_ini_result ToC(ini::Result result)
{
    return static_cast<xodk_ini_result>(result);
}

}  // namespace

extern "C" const char *xodk_ini_describe_result(xodk_ini_result result)
{
    return ini::DescribeResult(static_cast<ini::Result>(result));
}

extern "C" xodk_ini_document *xodk_ini_parse_text(const char *text, size_t length)
{
    auto *document = new (std::nothrow) xodk_ini_document();
    if (document != nullptr)
        static_cast<ini::Document &>(*document) = ini::Document::ParseText(std::string_view(text != nullptr ? text : "", text != nullptr ? length : 0));
    return document;
}

extern "C" xodk_ini_result xodk_ini_load_file(const char *path, xodk_ini_document **document)
{
    *document = new (std::nothrow) xodk_ini_document();
    if (*document == nullptr)
        return XODK_INI_READ_FAILED;
    ini::Result result = ini::Document::LoadFile(path, *document);
    if (result != ini::Result::SUCCESS) {
        delete *document;
        *document = nullptr;
    }
    return ToC(result);
}

extern "C" void xodk_ini_free_document(xodk_ini_document *document)
{
    delete document;
}

extern "C" xodk_ini_result xodk_ini_save_file(const xodk_ini_document *document, const char *path)
{
    return ToC(document->SaveFile(path));
}

extern "C" size_t xodk_ini_write_text(const xodk_ini_document *document, char *buffer, size_t size)
{
    return CopyText(document->WriteText(), buffer, size);
}

extern "C" size_t xodk_ini_count_section_names(const xodk_ini_document *document)
{
    return document->ListSectionNames().size();
}

extern "C" size_t xodk_ini_get_section_name(const xodk_ini_document *document, size_t index, char *buffer, size_t size)
{
    std::vector<std::string> names = document->ListSectionNames();
    return CopyText(index < names.size() ? std::string_view(names[index]) : std::string_view(), buffer, size);
}

extern "C" bool xodk_ini_has_section(const xodk_ini_document *document, const char *section)
{
    return document->HasSection(TextOf(section));
}

extern "C" xodk_ini_result xodk_ini_add_section(xodk_ini_document *document, const char *section)
{
    return ToC(document->AddSection(TextOf(section)));
}

extern "C" bool xodk_ini_remove_section(xodk_ini_document *document, const char *section)
{
    return document->RemoveSection(TextOf(section));
}

extern "C" xodk_ini_result xodk_ini_replace_section_keys(xodk_ini_document *document, const char *section, const xodk_ini_setting *settings, size_t count)
{
    std::vector<ini::Setting> copied;
    for (size_t index = 0; index < count; index++)
        copied.push_back(ini::Setting{std::string(TextOf(settings[index].key)), std::string(TextOf(settings[index].value))});
    return ToC(document->ReplaceSectionKeys(TextOf(section), copied));
}

extern "C" size_t xodk_ini_count_key_names(const xodk_ini_document *document, const char *section)
{
    return document->ListKeyNames(TextOf(section)).size();
}

extern "C" size_t xodk_ini_get_key_name(const xodk_ini_document *document, const char *section, size_t index, char *buffer, size_t size)
{
    std::vector<std::string> names = document->ListKeyNames(TextOf(section));
    return CopyText(index < names.size() ? std::string_view(names[index]) : std::string_view(), buffer, size);
}

extern "C" bool xodk_ini_has_key(const xodk_ini_document *document, const char *section, const char *key)
{
    return document->HasKey(TextOf(section), TextOf(key));
}

extern "C" xodk_ini_result xodk_ini_add_key(xodk_ini_document *document, const char *section, const char *key, const char *value)
{
    return ToC(document->AddKey(TextOf(section), TextOf(key), TextOf(value)));
}

extern "C" bool xodk_ini_remove_key(xodk_ini_document *document, const char *section, const char *key)
{
    return document->RemoveKey(TextOf(section), TextOf(key));
}

extern "C" bool xodk_ini_get_value(const xodk_ini_document *document, const char *section, const char *key, char *buffer, size_t size, size_t *length)
{
    std::optional<std::string> value = document->GetValue(TextOf(section), TextOf(key));
    size_t copied = CopyText(value ? std::string_view(*value) : std::string_view(), buffer, size);
    if (length != nullptr)
        *length = copied;
    return value.has_value();
}

extern "C" size_t xodk_ini_count_values(const xodk_ini_document *document, const char *section, const char *key)
{
    return document->GetAllValues(TextOf(section), TextOf(key)).size();
}

extern "C" size_t xodk_ini_get_value_at(const xodk_ini_document *document, const char *section, const char *key, size_t index, char *buffer, size_t size)
{
    std::vector<std::string> values = document->GetAllValues(TextOf(section), TextOf(key));
    return CopyText(index < values.size() ? std::string_view(values[index]) : std::string_view(), buffer, size);
}

extern "C" size_t xodk_ini_get_string_value(const xodk_ini_document *document, const char *section, const char *key, const char *fallback, char *buffer,
                                            size_t size)
{
    return CopyText(document->GetStringValue(TextOf(section), TextOf(key), TextOf(fallback)), buffer, size);
}

extern "C" bool xodk_ini_get_bool_value(const xodk_ini_document *document, const char *section, const char *key, bool fallback)
{
    return document->GetBoolValue(TextOf(section), TextOf(key), fallback);
}

extern "C" int64_t xodk_ini_get_integer_value(const xodk_ini_document *document, const char *section, const char *key, int64_t fallback)
{
    return document->GetIntegerValue(TextOf(section), TextOf(key), fallback);
}

extern "C" xodk_ini_result xodk_ini_set_value(xodk_ini_document *document, const char *section, const char *key, const char *value)
{
    return ToC(document->SetValue(TextOf(section), TextOf(key), TextOf(value)));
}

extern "C" xodk_ini_result xodk_ini_set_bool_value(xodk_ini_document *document, const char *section, const char *key, bool value)
{
    return ToC(document->SetBoolValue(TextOf(section), TextOf(key), value));
}

extern "C" xodk_ini_result xodk_ini_set_integer_value(xodk_ini_document *document, const char *section, const char *key, int64_t value)
{
    return ToC(document->SetIntegerValue(TextOf(section), TextOf(key), value));
}
