// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// JSON documents (json.hpp) on yyjson (third_party/yyjson/src/yyjson.h, its documentation in the header): a document
// is a yyjson mutable document, parsed with yyjson's reader into its immutable form and copied into the mutable one;
// a Value's node is a yyjson_mut_val. Strings and names are copied into the document, so callers' buffers need not
// live on.

#include "runtime/files/json/json.hpp"

#include <cmath>
#include <cstdlib>
#include <xodk/runtime/files/safe_save.hpp>
#include <yyjson.h>

namespace xodk::runtime::files::json {

struct DocumentState {
    yyjson_mut_doc *document = nullptr;
};

namespace {

// UTF-8's byte order mark, which yyjson's reader does not take: skipped.
constexpr std::string_view BYTE_ORDER_MARK = "\xEF\xBB\xBF";

yyjson_mut_val *ToYyjson(ValueNode *node)
{
    return reinterpret_cast<yyjson_mut_val *>(node);
}

ValueNode *FromYyjson(yyjson_mut_val *value)
{
    return reinterpret_cast<ValueNode *>(value);
}

}  // namespace

const char *DescribeResult(Result result)
{
    switch (result) {
    case Result::SUCCESS:
        return "success";
    case Result::FILE_NOT_FOUND:
        return "the file is not there";
    case Result::READ_FAILED:
        return "the file could not be read";
    case Result::WRITE_FAILED:
        return "the file could not be written";
    case Result::INVALID_NAME:
        return "the file's name is too long";
    case Result::INVALID_JSON:
        return "the text is not JSON";
    case Result::INVALID_VALUE:
        return "JSON cannot hold the value";
    case Result::OUT_OF_MEMORY:
        return "out of memory";
    case Result::WRONG_TYPE:
        return "the value is of the wrong type";
    }
    return "unknown result";
}

// --- Documents

Document::Document() = default;
Document::~Document() = default;
Document::Document(Document &&other) noexcept = default;
Document &Document::operator=(Document &&other) noexcept = default;

void Document::FreeState::operator()(DocumentState *state) const
{
    yyjson_mut_doc_free(state->document);
    delete state;
}

Result Document::ParseText(std::string_view text, const ParseOptions &options, Document *document, ParseError *error)
{
    *document = Document();
    if (error != nullptr)
        *error = ParseError();
    if (text.starts_with(BYTE_ORDER_MARK))
        text.remove_prefix(BYTE_ORDER_MARK.size());
    yyjson_read_flag flags = 0;
    if (options.allowComments)
        flags |= YYJSON_READ_ALLOW_COMMENTS;
    if (options.allowTrailingCommas)
        flags |= YYJSON_READ_ALLOW_TRAILING_COMMAS;
    yyjson_read_err readError{};
    // Without YYJSON_READ_INSITU the reader does not write to the text.
    yyjson_doc *parsed = yyjson_read_opts(const_cast<char *>(text.data()), text.size(), flags, nullptr, &readError);
    if (parsed == nullptr) {
        if (readError.code == YYJSON_READ_ERROR_MEMORY_ALLOCATION)
            return Result::OUT_OF_MEMORY;
        if (error != nullptr) {
            error->reason = readError.msg != nullptr ? readError.msg : "not JSON";
            size_t character = 0;
            if (!yyjson_locate_pos(text.data(), text.size(), readError.pos, &error->line, &error->column, &character)) {
                error->line = 1;
                error->column = 1;
            }
        }
        return Result::INVALID_JSON;
    }
    yyjson_mut_doc *copy = yyjson_doc_mut_copy(parsed, nullptr);
    yyjson_doc_free(parsed);
    if (copy == nullptr)
        return Result::OUT_OF_MEMORY;
    document->state.reset(new DocumentState{copy});
    return Result::SUCCESS;
}

Result Document::LoadFile(const char *path, const ParseOptions &options, Document *document, ParseError *error)
{
    *document = Document();
    std::string text;
    safe_save::Result status = safe_save::ReadFileContents(path, &text);
    if (status == safe_save::Result::FILE_NOT_FOUND)
        return Result::FILE_NOT_FOUND;
    if (status != safe_save::Result::SUCCESS)
        return Result::READ_FAILED;
    return ParseText(text, options, document, error);
}

namespace {

// A new document whose root is an empty object (or array), or an empty one when memory ran out.
std::unique_ptr<DocumentState> CreateState(bool object)
{
    yyjson_mut_doc *created = yyjson_mut_doc_new(nullptr);
    if (created == nullptr)
        return nullptr;
    yyjson_mut_val *root = object ? yyjson_mut_obj(created) : yyjson_mut_arr(created);
    if (root == nullptr) {
        yyjson_mut_doc_free(created);
        return nullptr;
    }
    yyjson_mut_doc_set_root(created, root);
    return std::unique_ptr<DocumentState>(new DocumentState{created});
}

}  // namespace

Document Document::CreateObjectDocument()
{
    Document document;
    document.state.reset(CreateState(true).release());
    return document;
}

Document Document::CreateArrayDocument()
{
    Document document;
    document.state.reset(CreateState(false).release());
    return document;
}

Result Document::WriteText(Formatting formatting, std::string *text) const
{
    text->clear();
    if (!state)
        return Result::SUCCESS;
    yyjson_write_flag flags = formatting == Formatting::INDENTED ? YYJSON_WRITE_PRETTY | YYJSON_WRITE_NEWLINE_AT_END : 0;
    yyjson_write_err writeError{};
    size_t length = 0;
    char *written = yyjson_mut_write_opts(state->document, flags, nullptr, &length, &writeError);
    if (written == nullptr) {
        if (writeError.code == YYJSON_WRITE_ERROR_NAN_OR_INF || writeError.code == YYJSON_WRITE_ERROR_INVALID_STRING)
            return Result::INVALID_VALUE;
        return Result::OUT_OF_MEMORY;
    }
    text->assign(written, length);
    std::free(written);
    return Result::SUCCESS;
}

Result Document::SaveFile(const char *path, Formatting formatting) const
{
    std::string text;
    Result result = WriteText(formatting, &text);
    if (result != Result::SUCCESS)
        return result;
    safe_save::Result status = safe_save::ReplaceFileContents(path, text);
    if (status == safe_save::Result::NAME_TOO_LONG)
        return Result::INVALID_NAME;
    return status == safe_save::Result::SUCCESS ? Result::SUCCESS : Result::WRITE_FAILED;
}

Value Document::GetRoot() const
{
    Value root;
    if (!state)
        return root;
    root.document = state.get();
    root.node = FromYyjson(yyjson_mut_doc_get_root(state->document));
    return root;
}

// --- Reading values

Value Value::MakeRelative(ValueNode *child) const
{
    Value relative;
    if (child == nullptr)
        return relative;
    relative.document = document;
    relative.node = child;
    return relative;
}

ValueType Value::GetType() const
{
    yyjson_mut_val *value = ToYyjson(node);
    if (value == nullptr)
        return ValueType::MISSING;
    switch (yyjson_mut_get_type(value)) {
    case YYJSON_TYPE_NULL:
        return ValueType::NULL_VALUE;
    case YYJSON_TYPE_BOOL:
        return ValueType::BOOL;
    case YYJSON_TYPE_NUM:
        return yyjson_mut_get_subtype(value) == YYJSON_SUBTYPE_REAL ? ValueType::REAL : ValueType::INTEGER;
    case YYJSON_TYPE_STR:
        return ValueType::STRING;
    case YYJSON_TYPE_ARR:
        return ValueType::ARRAY;
    case YYJSON_TYPE_OBJ:
        return ValueType::OBJECT;
    default:
        return ValueType::MISSING;
    }
}

Value Value::GetMember(std::string_view name) const
{
    return MakeRelative(FromYyjson(yyjson_mut_obj_getn(ToYyjson(node), name.data(), name.size())));
}

Value Value::GetElement(size_t index) const
{
    return MakeRelative(FromYyjson(yyjson_mut_arr_get(ToYyjson(node), index)));
}

Value Value::FindByPointer(std::string_view pointer) const
{
    if (pointer.empty())
        return *this;
    return MakeRelative(FromYyjson(yyjson_mut_ptr_getn(ToYyjson(node), pointer.data(), pointer.size())));
}

size_t Value::CountItems() const
{
    yyjson_mut_val *value = ToYyjson(node);
    if (!yyjson_mut_is_arr(value) && !yyjson_mut_is_obj(value))
        return 0;
    return yyjson_mut_get_len(value);
}

std::vector<std::string> Value::ListMemberNames() const
{
    std::vector<std::string> names;
    yyjson_mut_obj_iter iterator;
    if (!yyjson_mut_obj_iter_init(ToYyjson(node), &iterator))
        return names;
    while (yyjson_mut_val *key = yyjson_mut_obj_iter_next(&iterator))
        names.emplace_back(yyjson_mut_get_str(key), yyjson_mut_get_len(key));
    return names;
}

namespace {

// An object's key node at index, in order, or null.
yyjson_mut_val *FindKeyAt(yyjson_mut_val *object, size_t index)
{
    yyjson_mut_obj_iter iterator;
    if (!yyjson_mut_obj_iter_init(object, &iterator))
        return nullptr;
    yyjson_mut_val *key = nullptr;
    for (size_t position = 0; (key = yyjson_mut_obj_iter_next(&iterator)) != nullptr; position++) {
        if (position == index)
            return key;
    }
    return nullptr;
}

}  // namespace

std::string Value::GetMemberNameAt(size_t index) const
{
    yyjson_mut_val *key = FindKeyAt(ToYyjson(node), index);
    return key == nullptr ? std::string() : std::string(yyjson_mut_get_str(key), yyjson_mut_get_len(key));
}

Value Value::GetMemberValueAt(size_t index) const
{
    yyjson_mut_val *key = FindKeyAt(ToYyjson(node), index);
    return key == nullptr ? Value() : MakeRelative(FromYyjson(yyjson_mut_obj_iter_get_val(key)));
}

std::string Value::GetStringValue(std::string_view fallback) const
{
    yyjson_mut_val *value = ToYyjson(node);
    if (!yyjson_mut_is_str(value))
        return std::string(fallback);
    return std::string(yyjson_mut_get_str(value), yyjson_mut_get_len(value));
}

bool Value::GetBoolValue(bool fallback) const
{
    yyjson_mut_val *value = ToYyjson(node);
    return yyjson_mut_is_bool(value) ? yyjson_mut_get_bool(value) : fallback;
}

int64_t Value::GetIntegerValue(int64_t fallback) const
{
    yyjson_mut_val *value = ToYyjson(node);
    if (yyjson_mut_is_sint(value))
        return yyjson_mut_get_sint(value);
    if (yyjson_mut_is_uint(value) && yyjson_mut_get_uint(value) <= static_cast<uint64_t>(INT64_MAX))
        return static_cast<int64_t>(yyjson_mut_get_uint(value));
    return fallback;
}

uint64_t Value::GetUnsignedValue(uint64_t fallback) const
{
    yyjson_mut_val *value = ToYyjson(node);
    if (yyjson_mut_is_uint(value))
        return yyjson_mut_get_uint(value);
    if (yyjson_mut_is_sint(value) && yyjson_mut_get_sint(value) >= 0)
        return static_cast<uint64_t>(yyjson_mut_get_sint(value));
    return fallback;
}

double Value::GetRealValue(double fallback) const
{
    yyjson_mut_val *value = ToYyjson(node);
    return yyjson_mut_is_num(value) ? yyjson_mut_get_num(value) : fallback;
}

// --- Changing objects

Result Value::PutMember(std::string_view name, ValueNode *child)
{
    if (child == nullptr)
        return Result::OUT_OF_MEMORY;
    yyjson_mut_val *key = yyjson_mut_strncpy(document->document, name.data(), name.size());
    if (key == nullptr)
        return Result::OUT_OF_MEMORY;
    return yyjson_mut_obj_put(ToYyjson(node), key, ToYyjson(child)) ? Result::SUCCESS : Result::OUT_OF_MEMORY;
}

Result Value::SetStringMember(std::string_view name, std::string_view value)
{
    if (!yyjson_mut_is_obj(ToYyjson(node)))
        return Result::WRONG_TYPE;
    return PutMember(name, FromYyjson(yyjson_mut_strncpy(document->document, value.data(), value.size())));
}

Result Value::SetBoolMember(std::string_view name, bool value)
{
    if (!yyjson_mut_is_obj(ToYyjson(node)))
        return Result::WRONG_TYPE;
    return PutMember(name, FromYyjson(yyjson_mut_bool(document->document, value)));
}

Result Value::SetIntegerMember(std::string_view name, int64_t value)
{
    if (!yyjson_mut_is_obj(ToYyjson(node)))
        return Result::WRONG_TYPE;
    return PutMember(name, FromYyjson(yyjson_mut_sint(document->document, value)));
}

Result Value::SetUnsignedMember(std::string_view name, uint64_t value)
{
    if (!yyjson_mut_is_obj(ToYyjson(node)))
        return Result::WRONG_TYPE;
    return PutMember(name, FromYyjson(yyjson_mut_uint(document->document, value)));
}

Result Value::SetRealMember(std::string_view name, double value)
{
    if (!yyjson_mut_is_obj(ToYyjson(node)))
        return Result::WRONG_TYPE;
    if (!std::isfinite(value))
        return Result::INVALID_VALUE;
    return PutMember(name, FromYyjson(yyjson_mut_real(document->document, value)));
}

Result Value::SetNullMember(std::string_view name)
{
    if (!yyjson_mut_is_obj(ToYyjson(node)))
        return Result::WRONG_TYPE;
    return PutMember(name, FromYyjson(yyjson_mut_null(document->document)));
}

Value Value::SetObjectMember(std::string_view name)
{
    if (!yyjson_mut_is_obj(ToYyjson(node)))
        return Value();
    ValueNode *child = FromYyjson(yyjson_mut_obj(document->document));
    return PutMember(name, child) == Result::SUCCESS ? MakeRelative(child) : Value();
}

Value Value::SetArrayMember(std::string_view name)
{
    if (!yyjson_mut_is_obj(ToYyjson(node)))
        return Value();
    ValueNode *child = FromYyjson(yyjson_mut_arr(document->document));
    return PutMember(name, child) == Result::SUCCESS ? MakeRelative(child) : Value();
}

bool Value::RemoveMember(std::string_view name)
{
    return yyjson_mut_obj_remove_keyn(ToYyjson(node), name.data(), name.size()) != nullptr;
}

// --- Changing arrays

Result Value::AppendNode(ValueNode *child)
{
    if (child == nullptr)
        return Result::OUT_OF_MEMORY;
    return yyjson_mut_arr_append(ToYyjson(node), ToYyjson(child)) ? Result::SUCCESS : Result::OUT_OF_MEMORY;
}

Result Value::AppendString(std::string_view value)
{
    if (!yyjson_mut_is_arr(ToYyjson(node)))
        return Result::WRONG_TYPE;
    return AppendNode(FromYyjson(yyjson_mut_strncpy(document->document, value.data(), value.size())));
}

Result Value::AppendBool(bool value)
{
    if (!yyjson_mut_is_arr(ToYyjson(node)))
        return Result::WRONG_TYPE;
    return AppendNode(FromYyjson(yyjson_mut_bool(document->document, value)));
}

Result Value::AppendInteger(int64_t value)
{
    if (!yyjson_mut_is_arr(ToYyjson(node)))
        return Result::WRONG_TYPE;
    return AppendNode(FromYyjson(yyjson_mut_sint(document->document, value)));
}

Result Value::AppendUnsigned(uint64_t value)
{
    if (!yyjson_mut_is_arr(ToYyjson(node)))
        return Result::WRONG_TYPE;
    return AppendNode(FromYyjson(yyjson_mut_uint(document->document, value)));
}

Result Value::AppendReal(double value)
{
    if (!yyjson_mut_is_arr(ToYyjson(node)))
        return Result::WRONG_TYPE;
    if (!std::isfinite(value))
        return Result::INVALID_VALUE;
    return AppendNode(FromYyjson(yyjson_mut_real(document->document, value)));
}

Result Value::AppendNull()
{
    if (!yyjson_mut_is_arr(ToYyjson(node)))
        return Result::WRONG_TYPE;
    return AppendNode(FromYyjson(yyjson_mut_null(document->document)));
}

Value Value::AppendObject()
{
    if (!yyjson_mut_is_arr(ToYyjson(node)))
        return Value();
    ValueNode *child = FromYyjson(yyjson_mut_obj(document->document));
    return AppendNode(child) == Result::SUCCESS ? MakeRelative(child) : Value();
}

Value Value::AppendArray()
{
    if (!yyjson_mut_is_arr(ToYyjson(node)))
        return Value();
    ValueNode *child = FromYyjson(yyjson_mut_arr(document->document));
    return AppendNode(child) == Result::SUCCESS ? MakeRelative(child) : Value();
}

bool Value::RemoveElement(size_t index)
{
    return yyjson_mut_arr_remove(ToYyjson(node), index) != nullptr;
}

}  // namespace xodk::runtime::files::json
