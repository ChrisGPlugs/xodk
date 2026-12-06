// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of zip archives (<xodk/runtime/files/zip.h>): each function is one call into its C++ twin
// (docs/cpp_style.md section 8). A C reader or writer is the C++ one.

#include <new>
#include <span>
#include <string>
#include <xodk/runtime/files/zip.h>
#include <xodk/runtime/files/zip.hpp>
#include "runtime/files/c_text.hpp"

using namespace xodk::runtime::files;

// The C handles are the C++ objects (standard layout, no members of their own).
struct xodk_zip_reader : zip::Reader {};
struct xodk_zip_writer : zip::Writer {};

static_assert(XODK_ZIP_STOPPED == static_cast<int>(zip::Result::STOPPED));
static_assert(XODK_ZIP_BEST == static_cast<int>(zip::Compression::BEST));

namespace {

xodk_zip_result ToC(zip::Result result)
{
    return static_cast<xodk_zip_result>(result);
}

void CopyReport(const zip::ExtractReport &extractReport, xodk_zip_extract_report *report)
{
    if (report == nullptr)
        return;
    report->files_written = extractReport.filesWritten;
    report->problem_count = extractReport.problemPaths.size();
    CopyText(extractReport.problemPaths.empty() ? std::string_view() : std::string_view(extractReport.problemPaths.front()),
             report->first_problem_path, sizeof(report->first_problem_path));
}

// A C progress function as a C++ one (empty for NULL).
zip::ProgressFunction ProgressOf(xodk_zip_progress_function progress, void *context)
{
    if (progress == nullptr)
        return {};
    return [progress, context](const zip::Progress &current) {
        std::string path(current.currentPath);
        xodk_zip_progress converted{current.filesDone, current.filesTotal, current.bytesDone, current.bytesTotal, path.c_str()};
        return progress(&converted, context);
    };
}

}  // namespace

extern "C" const char *xodk_zip_describe_result(xodk_zip_result result)
{
    return zip::DescribeResult(static_cast<zip::Result>(result));
}

extern "C" xodk_zip_result xodk_zip_open_file(const char *path, xodk_zip_reader **reader)
{
    *reader = new (std::nothrow) xodk_zip_reader();
    if (*reader == nullptr)
        return XODK_ZIP_READ_FAILED;
    zip::Result result = zip::Reader::OpenFile(path, *reader);
    if (result != zip::Result::SUCCESS) {
        delete *reader;
        *reader = nullptr;
    }
    return ToC(result);
}

extern "C" void xodk_zip_free_reader(xodk_zip_reader *reader)
{
    delete reader;
}

extern "C" size_t xodk_zip_count_entries(const xodk_zip_reader *reader)
{
    return reader->ListEntries().size();
}

extern "C" bool xodk_zip_get_entry(const xodk_zip_reader *reader, size_t index, xodk_zip_entry *entry)
{
    const std::vector<zip::Entry> &entries = reader->ListEntries();
    if (index >= entries.size())
        return false;
    *entry = xodk_zip_entry{entries[index].size, entries[index].compressedSize, entries[index].checksum, entries[index].isFolder};
    return true;
}

extern "C" size_t xodk_zip_get_entry_path(const xodk_zip_reader *reader, size_t index, char *buffer, size_t size)
{
    const std::vector<zip::Entry> &entries = reader->ListEntries();
    return CopyText(index < entries.size() ? std::string_view(entries[index].path) : std::string_view(), buffer, size);
}

extern "C" xodk_zip_result xodk_zip_check_entries(xodk_zip_reader *reader, xodk_zip_extract_report *report, const char *destination_folder,
                                                  xodk_zip_progress_function progress, void *context)
{
    zip::ExtractReport extractReport;
    zip::Result result = reader->CheckEntries(&extractReport, destination_folder, ProgressOf(progress, context));
    CopyReport(extractReport, report);
    return ToC(result);
}

extern "C" xodk_zip_result xodk_zip_extract_entry(xodk_zip_reader *reader, const char *archive_path, const char *destination)
{
    return ToC(reader->ExtractEntry(TextOf(archive_path), destination));
}

extern "C" xodk_zip_result xodk_zip_extract_all(xodk_zip_reader *reader, const char *folder, xodk_zip_extract_report *report,
                                                xodk_zip_progress_function progress, void *context)
{
    zip::ExtractReport extractReport;
    zip::Result result = reader->ExtractAll(folder, &extractReport, ProgressOf(progress, context));
    CopyReport(extractReport, report);
    return ToC(result);
}

extern "C" xodk_zip_result xodk_zip_read_entry_in_chunks(xodk_zip_reader *reader, const char *archive_path, xodk_zip_receiver receiver, void *context)
{
    return ToC(reader->ReadEntryInChunks(TextOf(archive_path), [&](std::span<const std::byte> data) {
        return receiver(data.data(), data.size(), context);
    }));
}

extern "C" xodk_zip_result xodk_zip_create_file(const char *path, xodk_zip_writer **writer)
{
    *writer = new (std::nothrow) xodk_zip_writer();
    if (*writer == nullptr)
        return XODK_ZIP_WRITE_FAILED;
    zip::Result result = zip::Writer::CreateFile(path, *writer);
    if (result != zip::Result::SUCCESS) {
        delete *writer;
        *writer = nullptr;
    }
    return ToC(result);
}

extern "C" void xodk_zip_free_writer(xodk_zip_writer *writer)
{
    delete writer;
}

extern "C" xodk_zip_result xodk_zip_add_file(xodk_zip_writer *writer, const char *source_path, const char *archive_path)
{
    return ToC(writer->AddFile(source_path, TextOf(archive_path)));
}

extern "C" void xodk_zip_set_compression(xodk_zip_writer *writer, xodk_zip_compression compression)
{
    writer->SetCompression(static_cast<zip::Compression>(compression));
}

extern "C" xodk_zip_result xodk_zip_add_folder(xodk_zip_writer *writer, const char *source_folder, const char *archive_folder,
                                               xodk_zip_progress_function progress, void *context)
{
    return ToC(writer->AddFolder(source_folder, TextOf(archive_folder), ProgressOf(progress, context)));
}

extern "C" xodk_zip_result xodk_zip_add_bytes(xodk_zip_writer *writer, const char *archive_path, const void *data, size_t size)
{
    return ToC(writer->AddBytes(TextOf(archive_path), std::span<const std::byte>(static_cast<const std::byte *>(data), size)));
}

extern "C" xodk_zip_result xodk_zip_add_empty_folder(xodk_zip_writer *writer, const char *archive_path)
{
    return ToC(writer->AddEmptyFolder(TextOf(archive_path)));
}

extern "C" xodk_zip_result xodk_zip_finish(xodk_zip_writer *writer)
{
    return ToC(writer->Finish());
}
