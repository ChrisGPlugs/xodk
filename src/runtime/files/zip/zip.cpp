// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Zip archives (zip.hpp) on minizip (third_party/zlib/contrib/minizip/unzip.h and zip.h, their documentation in the
// headers). A Reader keeps minizip's handle and the entry list with each entry's place in the archive; a Writer writes
// through a safe_save::FileReplacement, which minizip reaches through the file functions below. Data moves through one
// 64 KB buffer per Reader or Writer.

#include "runtime/files/zip/zip.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <sys/stat.h>
#include <xodk/runtime/files/safe_save.hpp>
#include <unzip.h>
#include <zip.h>

namespace xodk::runtime::files::zip {

namespace {

// The buffer data moves through.
constexpr size_t BUFFER_BYTES = 64 * 1024;

// zip's flag for names in UTF-8 (APPNOTE.TXT 4.4.4, bit 11), and its encrypted flag (bit 0).
constexpr uLong UTF8_NAMES_FLAG = 1u << 11;
constexpr uLong ENCRYPTED_FLAG = 1u;

// zip's compression methods (APPNOTE.TXT 4.4.5).
constexpr uLong STORED_METHOD = 0;
constexpr uLong DEFLATED_METHOD = 8;

// The MS-DOS folder attribute, in a folder entry's external attributes.
constexpr uLong FOLDER_ATTRIBUTE = 0x10;

// Sizes from which an entry needs zip64's fields.
constexpr uint64_t ZIP64_SIZE = 0xFFFFFFFFu;

}  // namespace

const char *DescribeResult(Result result)
{
    switch (result) {
    case Result::SUCCESS:
        return "success";
    case Result::FILE_NOT_FOUND:
        return "the file is not there";
    case Result::READ_FAILED:
        return "a file could not be read";
    case Result::WRITE_FAILED:
        return "a file could not be written";
    case Result::INVALID_ARCHIVE:
        return "not a zip archive, or a damaged one";
    case Result::CHECKSUM_MISMATCH:
        return "an entry's data does not match its checksum";
    case Result::NAME_TOO_LONG:
        return "a name is longer than FATX allows";
    case Result::INVALID_PATH:
        return "a path leaves its folder or holds characters FATX cannot";
    case Result::UNSUPPORTED_METHOD:
        return "an entry is encrypted or compressed in a way zip support does not read";
    case Result::ENTRY_NOT_FOUND:
        return "no entry has that path";
    case Result::STOPPED:
        return "stopped by the receiver";
    }
    return "unknown result";
}

// --- Paths

namespace {

// Whether a character cannot be in a FATX name.
bool IsForbidden(char character)
{
    return static_cast<unsigned char>(character) < 0x20 || std::string_view("<>:\"|?*").find(character) != std::string_view::npos;
}

// An entry's path checked for extracting under a folder, as the relative path to write ('/' between folders); an
// absolute path, "..", a forbidden character or a name longer than longestName gives the result.
Result CheckExtractPath(const Entry &entry, size_t longestName, std::string *relative)
{
    relative->clear();
    std::string_view path = entry.path;
    if (path.empty() || path.front() == '/' || path.front() == '\\')
        return Result::INVALID_PATH;
    size_t start = 0;
    while (start < path.size()) {
        size_t end = path.find_first_of("/\\", start);
        if (end == std::string_view::npos)
            end = path.size();
        std::string_view part = path.substr(start, end - start);
        start = end + 1;
        if (part.empty() || part == ".")
            continue;
        if (part == "..")
            return Result::INVALID_PATH;
        if (std::any_of(part.begin(), part.end(), IsForbidden))
            return Result::INVALID_PATH;
        if (part.size() > longestName)
            return Result::NAME_TOO_LONG;
        if (!relative->empty())
            relative->push_back('/');
        relative->append(part);
    }
    return relative->empty() ? Result::INVALID_PATH : Result::SUCCESS;
}

// A path given to a Writer as the archive holds it: '/' between folders; absolute paths and ".." are refused.
Result MakeArchivePath(std::string_view given, bool folder, std::string *path)
{
    path->assign(given);
    std::replace(path->begin(), path->end(), '\\', '/');
    while (path->starts_with("./"))
        path->erase(0, 2);
    if (path->empty() || path->front() == '/' || path->find(':') != std::string::npos)
        return Result::INVALID_PATH;
    if (*path == ".." || path->starts_with("../") || path->find("/../") != std::string::npos || path->ends_with("/.."))
        return Result::INVALID_PATH;
    if (folder && path->back() != '/')
        path->push_back('/');
    return Result::SUCCESS;
}

// --- Progress

// Counts the work done for a ProgressFunction and calls it: after each piece of data and at the end of each file. With
// no function it only counts.
class ProgressCounter {
public:
    ProgressCounter(const ProgressFunction &function, size_t filesTotal, uint64_t bytesTotal) : function(function)
    {
        progress.filesTotal = filesTotal;
        progress.bytesTotal = bytesTotal;
    }

    // Counts count bytes of path's data; false when the function asks to stop.
    [[nodiscard]] bool AddBytes(std::string_view path, size_t count)
    {
        progress.bytesDone += count;
        return Report(path);
    }

    // Counts path's file as done; false when the function asks to stop.
    [[nodiscard]] bool FinishFile(std::string_view path)
    {
        progress.filesDone++;
        return Report(path);
    }

private:
    [[nodiscard]] bool Report(std::string_view path)
    {
        if (!function)
            return true;
        progress.currentPath = path;
        return function(progress);
    }

    const ProgressFunction &function;
    Progress progress;
};

}  // namespace

// --- Reading

struct ReaderState {
    unzFile archive = nullptr;
    std::vector<Entry> entries;
    std::vector<unz64_file_pos> positions;  // each entry's place, for unzGoToFilePos64
    std::vector<uLong> flags;               // each entry's general purpose flags
    std::vector<uLong> methods;             // each entry's compression method
    std::vector<std::byte> buffer = std::vector<std::byte>(BUFFER_BYTES);

    ~ReaderState()
    {
        if (archive != nullptr)
            unzClose(archive);
    }

    // The index of the entry at archivePath, or entries.size().
    [[nodiscard]] size_t FindEntry(std::string_view archivePath) const
    {
        size_t index = 0;
        while (index < entries.size() && entries[index].path != archivePath)
            index++;
        return index;
    }

    // Hands entry index's data to receiver piece by piece, then checks its CRC-32.
    [[nodiscard]] Result ReadEntry(size_t index, const std::function<bool(std::span<const std::byte>)> &receiver)
    {
        if ((flags[index] & ENCRYPTED_FLAG) != 0 || (methods[index] != STORED_METHOD && methods[index] != DEFLATED_METHOD))
            return Result::UNSUPPORTED_METHOD;
        if (unzGoToFilePos64(archive, &positions[index]) != UNZ_OK || unzOpenCurrentFile(archive) != UNZ_OK)
            return Result::INVALID_ARCHIVE;
        while (true) {
            int count = unzReadCurrentFile(archive, buffer.data(), static_cast<unsigned>(buffer.size()));
            if (count < 0) {
                unzCloseCurrentFile(archive);
                return Result::INVALID_ARCHIVE;
            }
            if (count == 0)
                break;
            if (!receiver(std::span<const std::byte>(buffer.data(), static_cast<size_t>(count)))) {
                unzCloseCurrentFile(archive);
                return Result::STOPPED;
            }
        }
        int closed = unzCloseCurrentFile(archive);
        if (closed == UNZ_CRCERROR)
            return Result::CHECKSUM_MISMATCH;
        return closed == UNZ_OK ? Result::SUCCESS : Result::INVALID_ARCHIVE;
    }

    // Extracts entry index to the file or folder destination; counter (or null) counts its data.
    [[nodiscard]] Result ExtractEntry(size_t index, const std::string &destination, ProgressCounter *counter = nullptr)
    {
        std::error_code error;
        if (entries[index].isFolder) {
            std::filesystem::create_directories(destination, error);
            return error ? Result::WRITE_FAILED : Result::SUCCESS;
        }
        safe_save::FileReplacement replacement;
        safe_save::Result begun = replacement.Begin(destination.c_str());
        if (begun != safe_save::Result::SUCCESS)
            return begun == safe_save::Result::NAME_TOO_LONG ? Result::NAME_TOO_LONG : Result::WRITE_FAILED;
        bool written = true;
        Result read = ReadEntry(index, [&](std::span<const std::byte> data) {
            written = replacement.Write(data) == safe_save::Result::SUCCESS;
            return written && (counter == nullptr || counter->AddBytes(entries[index].path, data.size()));
        });
        if (!written)
            return Result::WRITE_FAILED;
        if (read != Result::SUCCESS)
            return read;
        return replacement.Commit() == safe_save::Result::SUCCESS ? Result::SUCCESS : Result::WRITE_FAILED;
    }
};

Reader::Reader() = default;
Reader::~Reader() = default;
Reader::Reader(Reader &&other) noexcept = default;
Reader &Reader::operator=(Reader &&other) noexcept = default;

Result Reader::OpenFile(const char *path, Reader *reader)
{
    *reader = Reader();
    struct stat information{};
    if (stat(path, &information) != 0)
        return Result::FILE_NOT_FOUND;
    auto state = std::make_unique<ReaderState>();
    zlib_filefunc64_def functions;
    fill_fopen64_filefunc(&functions);
    state->archive = unzOpen2_64(path, &functions);
    if (state->archive == nullptr)
        return Result::INVALID_ARCHIVE;
    int status = unzGoToFirstFile(state->archive);
    while (status == UNZ_OK) {
        unz_file_info64 information64{};
        if (unzGetCurrentFileInfo64(state->archive, &information64, nullptr, 0, nullptr, 0, nullptr, 0) != UNZ_OK)
            return Result::INVALID_ARCHIVE;
        std::string name(information64.size_filename, '\0');
        if (unzGetCurrentFileInfo64(state->archive, &information64, name.data(), static_cast<uLong>(name.size()), nullptr, 0, nullptr, 0) != UNZ_OK)
            return Result::INVALID_ARCHIVE;
        unz64_file_pos position{};
        if (unzGetFilePos64(state->archive, &position) != UNZ_OK)
            return Result::INVALID_ARCHIVE;
        bool folder = !name.empty() && (name.back() == '/' || name.back() == '\\');
        state->entries.push_back(Entry{name, information64.uncompressed_size, information64.compressed_size,
                                       static_cast<uint32_t>(information64.crc), folder});
        state->positions.push_back(position);
        state->flags.push_back(information64.flag);
        state->methods.push_back(information64.compression_method);
        status = unzGoToNextFile(state->archive);
    }
    if (status != UNZ_END_OF_LIST_OF_FILE)
        return Result::INVALID_ARCHIVE;
    reader->state = std::move(state);
    return Result::SUCCESS;
}

const std::vector<Entry> &Reader::ListEntries() const
{
    static const std::vector<Entry> NO_ENTRIES;
    return state ? state->entries : NO_ENTRIES;
}

namespace {

// The files of entries and their bytes, the totals of a Reader's progress.
ProgressCounter CountEntries(const std::vector<Entry> &entries, const ProgressFunction &progress)
{
    size_t files = 0;
    uint64_t bytes = 0;
    for (const Entry &entry : entries) {
        if (entry.isFolder)
            continue;
        files++;
        bytes += entry.size;
    }
    return ProgressCounter(progress, files, bytes);
}

}  // namespace

Result Reader::CheckEntries(ExtractReport *report, const char *destinationFolder, const ProgressFunction &progress)
{
    *report = ExtractReport();
    if (!state)
        return Result::INVALID_ARCHIVE;
    ProgressCounter counter = CountEntries(state->entries, progress);
    size_t longestName = destinationFolder != nullptr ? safe_save::GetLongestNameCharacters(destinationFolder) : safe_save::FATX_NAME_CHARACTERS;
    Result first = Result::SUCCESS;
    for (size_t index = 0; index < state->entries.size(); index++) {
        std::string relative;
        const Entry &entry = state->entries[index];
        Result result = CheckExtractPath(entry, longestName, &relative);
        if (result == Result::SUCCESS && !entry.isFolder) {
            result = state->ReadEntry(index, [&](std::span<const std::byte> data) {
                return counter.AddBytes(entry.path, data.size());
            });
            if (result == Result::SUCCESS && !counter.FinishFile(entry.path))
                result = Result::STOPPED;
        }
        if (result == Result::STOPPED)
            return result;
        if (result == Result::SUCCESS)
            continue;
        report->problemPaths.push_back(state->entries[index].path);
        if (first == Result::SUCCESS)
            first = result;
    }
    return first;
}

Result Reader::ExtractEntry(std::string_view archivePath, const char *destination)
{
    if (!state)
        return Result::INVALID_ARCHIVE;
    size_t index = state->FindEntry(archivePath);
    if (index == state->entries.size())
        return Result::ENTRY_NOT_FOUND;
    return state->ExtractEntry(index, destination);
}

Result Reader::ExtractAll(const char *folder, ExtractReport *report, const ProgressFunction &progress)
{
    *report = ExtractReport();
    if (!state)
        return Result::INVALID_ARCHIVE;
    std::vector<std::string> relatives(state->entries.size());
    size_t longestName = safe_save::GetLongestNameCharacters(folder);
    Result first = Result::SUCCESS;
    for (size_t index = 0; index < state->entries.size(); index++) {
        Result result = CheckExtractPath(state->entries[index], longestName, &relatives[index]);
        if (result == Result::SUCCESS)
            continue;
        report->problemPaths.push_back(state->entries[index].path);
        if (first == Result::SUCCESS)
            first = result;
    }
    if (first != Result::SUCCESS)
        return first;
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    ProgressCounter counter = CountEntries(state->entries, progress);
    for (size_t index = 0; index < state->entries.size(); index++) {
        const Entry &entry = state->entries[index];
        std::filesystem::path target = std::filesystem::path(folder) / relatives[index];
        if (!entry.isFolder)
            std::filesystem::create_directories(target.parent_path(), error);
        Result result = state->ExtractEntry(index, target.string(), &counter);
        if (result == Result::SUCCESS && !entry.isFolder) {
            report->filesWritten++;
            if (!counter.FinishFile(entry.path))
                result = Result::STOPPED;
        }
        if (result == Result::STOPPED)
            return result;
        if (result != Result::SUCCESS) {
            report->problemPaths.push_back(entry.path);
            return result;
        }
    }
    return Result::SUCCESS;
}

Result Reader::ReadEntryInChunks(std::string_view archivePath, const std::function<bool(std::span<const std::byte>)> &receiver)
{
    if (!state)
        return Result::INVALID_ARCHIVE;
    size_t index = state->FindEntry(archivePath);
    if (index == state->entries.size())
        return Result::ENTRY_NOT_FOUND;
    return state->ReadEntry(index, receiver);
}

// --- Writing

namespace {

// minizip's file functions on the FileReplacement's temporary file (the opaque pointer); closing is Commit's.
voidpf ZCALLBACK OpenReplacement(voidpf opaque, const void *, int)
{
    return static_cast<safe_save::FileReplacement *>(opaque)->GetFile();
}

uLong ZCALLBACK ReadReplacement(voidpf, voidpf stream, void *buffer, uLong size)
{
    return static_cast<uLong>(std::fread(buffer, 1, size, static_cast<std::FILE *>(stream)));
}

uLong ZCALLBACK WriteReplacement(voidpf, voidpf stream, const void *buffer, uLong size)
{
    return static_cast<uLong>(std::fwrite(buffer, 1, size, static_cast<std::FILE *>(stream)));
}

ZPOS64_T ZCALLBACK TellReplacement(voidpf, voidpf stream)
{
    return static_cast<ZPOS64_T>(ftello(static_cast<std::FILE *>(stream)));
}

long ZCALLBACK SeekReplacement(voidpf, voidpf stream, ZPOS64_T offset, int origin)
{
    int whence = origin == ZLIB_FILEFUNC_SEEK_CUR ? SEEK_CUR : origin == ZLIB_FILEFUNC_SEEK_END ? SEEK_END : SEEK_SET;
    return fseeko(static_cast<std::FILE *>(stream), static_cast<off_t>(offset), whence) == 0 ? 0 : -1;
}

int ZCALLBACK CloseReplacement(voidpf, voidpf)
{
    return 0;
}

int ZCALLBACK TestReplacementError(voidpf, voidpf stream)
{
    return std::ferror(static_cast<std::FILE *>(stream));
}

// time as zip keeps it: an MS-DOS date and time in local time (APPNOTE.TXT 4.4.6), 1980 at the earliest.
uLong ToDosTime(std::time_t time)
{
    std::tm local{};
    localtime_r(&time, &local);
    int year = std::max(local.tm_year + 1900, 1980);
    return (static_cast<uLong>(year - 1980) << 25) | (static_cast<uLong>(local.tm_mon + 1) << 21) | (static_cast<uLong>(local.tm_mday) << 16) |
           (static_cast<uLong>(local.tm_hour) << 11) | (static_cast<uLong>(local.tm_min) << 5) | static_cast<uLong>(local.tm_sec / 2);
}

// zlib's level for each Compression.
int LevelOf(Compression compression)
{
    switch (compression) {
    case Compression::STORE:
        return 0;
    case Compression::FAST:
        return 1;
    case Compression::DEFAULT:
        return 6;
    case Compression::BEST:
        return 9;
    }
    return Z_DEFAULT_COMPRESSION;
}

// A file or folder AddFolder adds: where it is and its path in the archive.
struct FolderItem {
    std::string source;
    std::string archivePath;
    bool isFolder;
    uint64_t size;
};

// Lists sourceFolder's files and folders under prefix (archive form, ending in '/' or empty), depth first and in name
// order, so the same folder always makes the same archive; false when a folder cannot be read.
bool ListFolder(const std::string &sourceFolder, const std::string &prefix, std::vector<FolderItem> *items)
{
    std::error_code error;
    std::vector<std::filesystem::directory_entry> children;
    for (std::filesystem::directory_iterator iterator(sourceFolder, error), end; !error && iterator != end; iterator.increment(error))
        children.push_back(*iterator);
    if (error)
        return false;
    std::sort(children.begin(), children.end(), [](const std::filesystem::directory_entry &first, const std::filesystem::directory_entry &second) {
        return first.path().filename().string() < second.path().filename().string();
    });
    for (const std::filesystem::directory_entry &child : children) {
        std::string source = child.path().string();
        std::string name = prefix + child.path().filename().string();
        if (child.is_directory(error)) {
            items->push_back(FolderItem{source, name + "/", true, 0});
            if (!ListFolder(source, name + "/", items))
                return false;
        } else {
            uint64_t size = child.file_size(error);
            items->push_back(FolderItem{source, name, false, error ? 0 : size});
        }
    }
    return true;
}

}  // namespace

struct WriterState {
    safe_save::FileReplacement replacement;
    zipFile archive = nullptr;
    Compression compression = Compression::DEFAULT;
    std::vector<std::byte> buffer = std::vector<std::byte>(BUFFER_BYTES);

    ~WriterState()
    {
        // Unfinished: the replacement deletes the temporary file.
        if (archive != nullptr)
            zipClose(archive, nullptr);
    }

    // Starts an entry at path (archive form): stored when it is a folder or the compression is STORE, else deflated.
    [[nodiscard]] Result OpenEntry(const std::string &path, std::time_t time, uint64_t size, bool folder)
    {
        zip_fileinfo information{};
        information.dosDate = ToDosTime(time);
        information.external_fa = folder ? FOLDER_ATTRIBUTE : 0;
        bool stored = folder || compression == Compression::STORE;
        int method = stored ? 0 : Z_DEFLATED;
        int level = stored ? 0 : LevelOf(compression);
        int opened = zipOpenNewFileInZip4_64(archive, path.c_str(), &information, nullptr, 0, nullptr, 0, nullptr, method, level, 0, -MAX_WBITS,
                                             DEF_MEM_LEVEL, Z_DEFAULT_STRATEGY, nullptr, 0, 0, UTF8_NAMES_FLAG, size >= ZIP64_SIZE ? 1 : 0);
        return opened == ZIP_OK ? Result::SUCCESS : Result::WRITE_FAILED;
    }

    [[nodiscard]] Result WriteEntryData(std::span<const std::byte> data)
    {
        return zipWriteInFileInZip(archive, data.data(), static_cast<unsigned>(data.size())) == ZIP_OK ? Result::SUCCESS : Result::WRITE_FAILED;
    }

    [[nodiscard]] Result CloseEntry()
    {
        return zipCloseFileInZip(archive) == ZIP_OK ? Result::SUCCESS : Result::WRITE_FAILED;
    }

    // Adds the file at sourcePath as path (archive form), with its modification time; counter (or null) counts its data.
    [[nodiscard]] Result AddFileData(const char *sourcePath, const std::string &path, ProgressCounter *counter)
    {
        struct stat information{};
        if (stat(sourcePath, &information) != 0)
            return Result::FILE_NOT_FOUND;
        if (S_ISDIR(information.st_mode))
            return Result::READ_FAILED;
        std::FILE *source = std::fopen(sourcePath, "rb");
        if (source == nullptr)
            return Result::READ_FAILED;
        Result result = OpenEntry(path, information.st_mtime, static_cast<uint64_t>(information.st_size), false);
        while (result == Result::SUCCESS) {
            size_t count = std::fread(buffer.data(), 1, buffer.size(), source);
            if (count == 0) {
                result = std::ferror(source) != 0 ? Result::READ_FAILED : Result::SUCCESS;
                break;
            }
            result = WriteEntryData(std::span<const std::byte>(buffer.data(), count));
            if (result == Result::SUCCESS && counter != nullptr && !counter->AddBytes(path, count))
                result = Result::STOPPED;
        }
        std::fclose(source);
        Result closed = CloseEntry();
        return result != Result::SUCCESS ? result : closed;
    }
};

Writer::Writer() = default;
Writer::~Writer() = default;
Writer::Writer(Writer &&other) noexcept = default;
Writer &Writer::operator=(Writer &&other) noexcept = default;

Result Writer::CreateFile(const char *path, Writer *writer)
{
    *writer = Writer();
    auto state = std::make_unique<WriterState>();
    safe_save::Result begun = state->replacement.Begin(path);
    if (begun != safe_save::Result::SUCCESS)
        return begun == safe_save::Result::NAME_TOO_LONG ? Result::NAME_TOO_LONG : Result::WRITE_FAILED;
    zlib_filefunc64_def functions{OpenReplacement, ReadReplacement, WriteReplacement, TellReplacement, SeekReplacement,
                                  CloseReplacement, TestReplacementError, &state->replacement};
    state->archive = zipOpen2_64(path, APPEND_STATUS_CREATE, nullptr, &functions);
    if (state->archive == nullptr)
        return Result::WRITE_FAILED;
    writer->state = std::move(state);
    return Result::SUCCESS;
}

void Writer::SetCompression(Compression compression)
{
    if (state)
        state->compression = compression;
}

Result Writer::AddFile(const char *sourcePath, std::string_view archivePath)
{
    if (!state)
        return Result::WRITE_FAILED;
    std::string path;
    Result result = MakeArchivePath(archivePath, false, &path);
    if (result != Result::SUCCESS)
        return result;
    return state->AddFileData(sourcePath, path, nullptr);
}

Result Writer::AddFolder(const char *sourceFolder, std::string_view archiveFolder, const ProgressFunction &progress)
{
    if (!state)
        return Result::WRITE_FAILED;
    std::error_code error;
    if (!std::filesystem::is_directory(sourceFolder, error))
        return Result::FILE_NOT_FOUND;
    std::string prefix;
    if (!archiveFolder.empty()) {
        Result result = MakeArchivePath(archiveFolder, true, &prefix);
        if (result != Result::SUCCESS)
            return result;
    }
    std::vector<FolderItem> items;
    if (!prefix.empty())
        items.push_back(FolderItem{sourceFolder, prefix, true, 0});
    if (!ListFolder(sourceFolder, prefix, &items))
        return Result::READ_FAILED;
    size_t files = 0;
    uint64_t bytes = 0;
    for (const FolderItem &item : items) {
        files += item.isFolder ? 0 : 1;
        bytes += item.size;
    }
    ProgressCounter counter(progress, files, bytes);
    for (const FolderItem &item : items) {
        Result result = Result::SUCCESS;
        if (item.isFolder) {
            result = state->OpenEntry(item.archivePath, std::time(nullptr), 0, true);
            if (result == Result::SUCCESS)
                result = state->CloseEntry();
        } else {
            result = state->AddFileData(item.source.c_str(), item.archivePath, &counter);
            if (result == Result::SUCCESS && !counter.FinishFile(item.archivePath))
                result = Result::STOPPED;
        }
        if (result == Result::STOPPED)
            state.reset();
        if (result != Result::SUCCESS)
            return result;
    }
    return Result::SUCCESS;
}

Result Writer::AddBytes(std::string_view archivePath, std::span<const std::byte> data)
{
    if (!state)
        return Result::WRITE_FAILED;
    std::string path;
    Result result = MakeArchivePath(archivePath, false, &path);
    if (result == Result::SUCCESS)
        result = state->OpenEntry(path, std::time(nullptr), data.size(), false);
    if (result != Result::SUCCESS)
        return result;
    result = state->WriteEntryData(data);
    Result closed = state->CloseEntry();
    return result != Result::SUCCESS ? result : closed;
}

Result Writer::AddEmptyFolder(std::string_view archivePath)
{
    if (!state)
        return Result::WRITE_FAILED;
    std::string path;
    Result result = MakeArchivePath(archivePath, true, &path);
    if (result == Result::SUCCESS)
        result = state->OpenEntry(path, std::time(nullptr), 0, true);
    if (result != Result::SUCCESS)
        return result;
    return state->CloseEntry();
}

Result Writer::Finish()
{
    if (!state)
        return Result::WRITE_FAILED;
    int closed = zipClose(state->archive, nullptr);
    state->archive = nullptr;
    Result result = Result::WRITE_FAILED;
    if (closed == ZIP_OK && state->replacement.Commit() == safe_save::Result::SUCCESS)
        result = Result::SUCCESS;
    state.reset();
    return result;
}

}  // namespace xodk::runtime::files::zip
