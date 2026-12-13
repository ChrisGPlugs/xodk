// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// JSON documents (RFC 8259): parsed from text or a file, read and changed, written back compact or indented. The parser
// and writer are yyjson's (third_party/yyjson, MIT), inside libxodk under private names, so a title may link its own
// copy. The C API is <xodk/runtime/files/json.h>.
//
// Unlike ini::Document, a JSON document does not keep its text: saving writes it out anew, with the members in their
// order but the original spacing gone (JSON has no comments to keep). Integers keep all 64 bits (signed or unsigned),
// reals are doubles written in their shortest exact form, strings are UTF-8 and may hold NUL.
//
//     json::Document settings;
//     json::ParseError error;
//     if (json::Document::LoadFile("E:\\settings.json", {}, &settings, &error) == json::Result::SUCCESS) {
//         json::Value video = settings.GetRoot().GetMember("video");
//         int64_t width = video.GetMember("width").GetIntegerValue(640);
//         if (video.SetIntegerMember("width", width * 2) == json::Result::SUCCESS)
//             static_cast<void>(settings.SaveFile("E:\\settings.json", json::Formatting::INDENTED));
//     }
//
// A Value is a handle into its document: it stays valid while the document lives and the value is not removed or
// replaced. A missing value (a member that is not there, an element past the end) has type MISSING: reading it gives the
// fallback and changing it gives WRONG_TYPE, so lookups chain without checks. A Document is not shared between threads
// without a lock. Built for the PC as well, for the host tests.

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace xodk::runtime::files::json {

enum class Result : uint8_t {
    SUCCESS,
    FILE_NOT_FOUND,  // LoadFile: there is no file (or folder) at that path
    READ_FAILED,     // LoadFile: the file is there but could not be read
    WRITE_FAILED,    // SaveFile: the file could not be written; the old one is unchanged
    INVALID_NAME,    // SaveFile: the file's name is too long for FATX (42 characters)
    INVALID_JSON,    // the text is not JSON (ParseError says where)
    INVALID_VALUE,   // a real that is not a number or infinite, or a string that is not UTF-8: JSON cannot hold it
    OUT_OF_MEMORY,
    WRONG_TYPE,      // a member set on something that is not an object, an element on something that is not an array
};

[[nodiscard]] const char *DescribeResult(Result result);

enum class ValueType : uint8_t {
    MISSING,  // not there
    NULL_VALUE,
    BOOL,
    INTEGER,  // a number without a fraction or exponent that fits 64 bits
    REAL,
    STRING,
    ARRAY,
    OBJECT,
};

enum class Formatting : uint8_t {
    COMPACT,   // no spaces or line breaks
    INDENTED,  // a member or element per line, four spaces per level, a line break at the end
};

// What the parser accepts beyond RFC 8259, for files people edit by hand.
struct ParseOptions {
    bool allowComments = false;        // "//" and "/* */" comments
    bool allowTrailingCommas = false;  // a ',' after the last member or element
};

// Where and why parsing stopped.
struct ParseError {
    size_t line = 0;    // from 1
    size_t column = 0;  // from 1, in characters
    std::string reason;
};

class Document;

// The document's own state, private to json.cpp.
struct DocumentState;

// A value of a document's private tree, private to json.cpp.
struct ValueNode;

// A value inside a Document (above).
class Value {
public:
    // --- Reading

    [[nodiscard]] ValueType GetType() const;

    // An object's first member called name.
    [[nodiscard]] Value GetMember(std::string_view name) const;

    // An array's element at index.
    [[nodiscard]] Value GetElement(size_t index) const;

    // The value at a JSON Pointer (RFC 6901) from this one: "/video/width", "/titles/0"; "" is this value.
    [[nodiscard]] Value FindByPointer(std::string_view pointer) const;

    // An object's member count or an array's element count; 0 for other values.
    [[nodiscard]] size_t CountItems() const;

    // An object's member names, in order.
    [[nodiscard]] std::vector<std::string> ListMemberNames() const;

    // An object's member name at index (in order), or "" past the end.
    [[nodiscard]] std::string GetMemberNameAt(size_t index) const;

    // An object's member value at index (in order).
    [[nodiscard]] Value GetMemberValueAt(size_t index) const;

    // A string's text, or fallback for other values.
    [[nodiscard]] std::string GetStringValue(std::string_view fallback) const;

    // A true or false, or fallback for other values.
    [[nodiscard]] bool GetBoolValue(bool fallback) const;

    // An integer that fits int64_t, or fallback for other values.
    [[nodiscard]] int64_t GetIntegerValue(int64_t fallback) const;

    // An integer that fits uint64_t, or fallback for other values.
    [[nodiscard]] uint64_t GetUnsignedValue(uint64_t fallback) const;

    // A number (an integer converted to double), or fallback for other values.
    [[nodiscard]] double GetRealValue(double fallback) const;

    // --- Changing an object: a set member replaces every member of that name, keeping the first's place; a new member
    // goes at the end

    [[nodiscard]] Result SetStringMember(std::string_view name, std::string_view value);
    [[nodiscard]] Result SetBoolMember(std::string_view name, bool value);
    [[nodiscard]] Result SetIntegerMember(std::string_view name, int64_t value);
    [[nodiscard]] Result SetUnsignedMember(std::string_view name, uint64_t value);
    [[nodiscard]] Result SetRealMember(std::string_view name, double value);
    [[nodiscard]] Result SetNullMember(std::string_view name);

    // Sets the member to a new empty object or array and gives it (MISSING when it could not be set).
    [[nodiscard]] Value SetObjectMember(std::string_view name);
    [[nodiscard]] Value SetArrayMember(std::string_view name);

    // Removes every member called name. False when there was none.
    [[nodiscard]] bool RemoveMember(std::string_view name);

    // --- Changing an array: values are appended at the end

    [[nodiscard]] Result AppendString(std::string_view value);
    [[nodiscard]] Result AppendBool(bool value);
    [[nodiscard]] Result AppendInteger(int64_t value);
    [[nodiscard]] Result AppendUnsigned(uint64_t value);
    [[nodiscard]] Result AppendReal(double value);
    [[nodiscard]] Result AppendNull();

    // Appends a new empty object or array and gives it (MISSING when it could not be appended).
    [[nodiscard]] Value AppendObject();
    [[nodiscard]] Value AppendArray();

    // Removes the element at index. False when there is none.
    [[nodiscard]] bool RemoveElement(size_t index);

private:
    friend class Document;

    DocumentState *document = nullptr;
    ValueNode *node = nullptr;  // null for a missing value

    // Another value of the same document (missing when child is null).
    [[nodiscard]] Value MakeRelative(ValueNode *child) const;

    // Adds child as the member called name (an object) or appends it (an array); child null means memory ran out.
    [[nodiscard]] Result PutMember(std::string_view name, ValueNode *child);
    [[nodiscard]] Result AppendNode(ValueNode *child);
};

// A JSON document in memory: an empty document has a MISSING root.
class Document {
public:
    Document();
    ~Document();
    Document(Document &&other) noexcept;
    Document &operator=(Document &&other) noexcept;
    Document(const Document &) = delete;
    Document &operator=(const Document &) = delete;

    // --- Loading and saving

    // Parses text into document (an empty document when it fails); error, when not null, says where it failed.
    [[nodiscard]] static Result ParseText(std::string_view text, const ParseOptions &options, Document *document, ParseError *error);

    // Reads and parses the file at path, as ParseText.
    [[nodiscard]] static Result LoadFile(const char *path, const ParseOptions &options, Document *document, ParseError *error);

    // A new document whose root is an empty object, or an empty array (an empty document when memory ran out).
    [[nodiscard]] static Document CreateObjectDocument();
    [[nodiscard]] static Document CreateArrayDocument();

    // Writes the document as the file at path, through a temporary file renamed over it (safe_save.hpp).
    [[nodiscard]] Result SaveFile(const char *path, Formatting formatting) const;

    // Writes the document as text.
    [[nodiscard]] Result WriteText(Formatting formatting, std::string *text) const;

    // --- The values

    // The root value: MISSING in an empty document.
    [[nodiscard]] Value GetRoot() const;

private:
    struct FreeState {
        void operator()(DocumentState *state) const;
    };

    std::unique_ptr<DocumentState, FreeState> state;
};

}  // namespace xodk::runtime::files::json
