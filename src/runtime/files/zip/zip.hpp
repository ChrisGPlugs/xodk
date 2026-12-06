// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Zip archives read and written (PKWARE's APPNOTE.TXT): deflate or stored entries, folders kept, zip64 for big ones. The
// reading and writing are zlib's minizip (third_party/zlib/contrib/minizip, zlib licence), inside libxodk under
// private names. Everything streams through a fixed buffer, so a big archive is never in memory whole. The C API is
// <xodk/runtime/files/zip.h>.
//
// Paths inside an archive use '/' between folders ("apps/xodk_dash.xbe"); a folder's entry ends in '/'. A path given to
// a Writer may use '\' too.
//
// Extracting checks each entry's CRC-32 before its file replaces an old one, and every file is written as safe_save
// writes (a temporary file, flushed, renamed over the old one). A whole folder cannot change in one step, though: a
// power cut in the middle of ExtractAll leaves some files new and some old. ExtractAll checks every name before it
// writes anything, and CheckEntries reads every entry's data first, so a damaged or unsuitable archive never starts a
// half update.
//
//     zip::Reader update;
//     zip::ExtractReport report;
//     zip::Result result = zip::Reader::OpenFile("E:\\update.zip", &update);
//     if (result == zip::Result::SUCCESS)
//         result = update.CheckEntries(&report);
//     if (result == zip::Result::SUCCESS)
//         result = update.ExtractAll("C:\\Apps\\MyApp", &report);
//
//     zip::Writer backup;
//     result = zip::Writer::CreateFile("E:\\backup.zip", &backup);
//     backup.SetCompression(zip::Compression::FAST);
//     if (result == zip::Result::SUCCESS) {
//         result = backup.AddFolder("C:\\Apps\\MyApp", "MyApp", [](const zip::Progress &progress) {
//             DrawProgressBar(progress.bytesDone, progress.bytesTotal);
//             return true;
//         });
//     }
//     if (result == zip::Result::SUCCESS)
//         result = backup.Finish();
//
// A Reader or Writer is not shared between threads without a lock. Built for the PC as well, for the host tests.

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace xodk::runtime::files::zip {

enum class Result : uint8_t {
    SUCCESS,
    FILE_NOT_FOUND,      // the archive, or a file or folder to add, is not there
    READ_FAILED,         // a file could not be read
    WRITE_FAILED,        // a file could not be written (the old one is unchanged)
    INVALID_ARCHIVE,     // not a zip archive, or a damaged one
    CHECKSUM_MISMATCH,   // an entry's data does not match its CRC-32
    NAME_TOO_LONG,       // a part of a path is longer than its drive takes (FATX 42, exFAT 255)
    INVALID_PATH,        // a path that leaves the folder ("..", absolute) or holds characters FATX cannot (<>:"|?* and controls)
    UNSUPPORTED_METHOD,  // an encrypted entry, or one compressed with something other than deflate
    ENTRY_NOT_FOUND,     // no entry has that path
    STOPPED,             // a receiver or progress function asked to stop
};

[[nodiscard]] const char *DescribeResult(Result result);

// An entry of an archive.
struct Entry {
    std::string path;         // as in the archive: '/' between folders, a folder's ending in '/'
    uint64_t size = 0;        // its data's size once extracted
    uint64_t compressedSize = 0;
    uint32_t checksum = 0;    // CRC-32 of its data
    bool isFolder = false;
};

// What CheckEntries or ExtractAll did, and the paths that stopped them.
struct ExtractReport {
    size_t filesWritten = 0;
    std::vector<std::string> problemPaths;  // entries whose path or data gave the result
};

// How far a long call (CheckEntries, ExtractAll, AddFolder) is, for a progress bar. The totals are known before the
// work starts (from the archive's list, or a first pass over the folder).
struct Progress {
    size_t filesDone = 0;
    size_t filesTotal = 0;
    uint64_t bytesDone = 0;
    uint64_t bytesTotal = 0;
    std::string_view currentPath;  // the entry or file being worked on; valid during the call only
};

// Called as the work goes: for every 64 KB and at the end of each file. Returning false stops the call (STOPPED).
using ProgressFunction = std::function<bool(const Progress &progress)>;

// How a Writer compresses the files it adds: zlib's levels 0, 1, 6 and 9. STORE keeps the data as it is (method 0,
// with its CRC-32, as every zip tool reads it): the fastest, and the right one for data that is compressed already
// (video, packed images). FAST costs little time and still shrinks text and code.
enum class Compression : uint8_t {
    STORE,
    FAST,
    DEFAULT,
    BEST,
};

// The private state of a Reader or Writer (zip.cpp).
struct ReaderState;
struct WriterState;

// An archive opened for reading.
class Reader {
public:
    Reader();
    ~Reader();
    Reader(Reader &&other) noexcept;
    Reader &operator=(Reader &&other) noexcept;

    // Opens the archive at path and reads its list of entries.
    [[nodiscard]] static Result OpenFile(const char *path, Reader *reader);

    // The entries, in the archive's order.
    [[nodiscard]] const std::vector<Entry> &ListEntries() const;

    // Reads every entry's data and checks it against its CRC-32, and checks every path as ExtractAll into
    // destinationFolder does (null: as on FATX, the strictest); writes nothing. The first problem gives the result;
    // report lists the paths with it. progress (or empty) follows the reading.
    [[nodiscard]] Result CheckEntries(ExtractReport *report, const char *destinationFolder = nullptr, const ProgressFunction &progress = {});

    // Extracts one entry's data to the file destination (its folder must exist), checked against its CRC-32 before it
    // replaces the file.
    [[nodiscard]] Result ExtractEntry(std::string_view archivePath, const char *destination);

    // Extracts every entry under folder ("C:\\Apps\\MyApp"), making folders as needed. Every path is checked first:
    // when one is too long for folder's drive or invalid, nothing is written and report lists them all. progress (or
    // empty) follows the extraction; stopped (STOPPED), the files extracted so far stay.
    [[nodiscard]] Result ExtractAll(const char *folder, ExtractReport *report, const ProgressFunction &progress = {});

    // Hands an entry's data to receiver in pieces (up to 64 KB each), then checks its CRC-32; receiver returns false to
    // stop (STOPPED).
    [[nodiscard]] Result ReadEntryInChunks(std::string_view archivePath, const std::function<bool(std::span<const std::byte>)> &receiver);

private:
    std::unique_ptr<ReaderState> state;
};

// An archive being written: to a temporary file renamed over path by Finish (safe_save::FileReplacement). Entries are
// deflated.
class Writer {
public:
    Writer();
    ~Writer();
    Writer(Writer &&other) noexcept;
    Writer &operator=(Writer &&other) noexcept;

    // Starts the archive at path.
    [[nodiscard]] static Result CreateFile(const char *path, Writer *writer);

    // How the files added from now on are compressed; DEFAULT until it is called.
    void SetCompression(Compression compression);

    // Adds the file at sourcePath as archivePath, with its modification time.
    [[nodiscard]] Result AddFile(const char *sourcePath, std::string_view archivePath);

    // Adds the folder at sourceFolder and everything in it under archiveFolder ("" for the archive's top), empty
    // folders included. progress (or empty) follows it, with totals from a first pass over the folder; stopped
    // (STOPPED), the writer is abandoned as without Finish: its temporary file is deleted and path stays as it was.
    [[nodiscard]] Result AddFolder(const char *sourceFolder, std::string_view archiveFolder, const ProgressFunction &progress = {});

    // Adds data as archivePath, with the current time.
    [[nodiscard]] Result AddBytes(std::string_view archivePath, std::span<const std::byte> data);

    // Adds an empty folder entry.
    [[nodiscard]] Result AddEmptyFolder(std::string_view archivePath);

    // Writes the archive's central directory, flushes the file and renames it over path. Without Finish the destructor
    // deletes the temporary file and path stays as it was.
    [[nodiscard]] Result Finish();

private:
    std::unique_ptr<WriterState> state;
};

}  // namespace xodk::runtime::files::zip
