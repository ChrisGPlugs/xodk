// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Files power cut test: whether an INI and a JSON file saved with xodk::runtime::files (src/runtime/files/safe_save/safe_save.cpp:
// a temporary file, flushed to the disk with fsync, renamed over the old one) are on the disk when the power goes right
// after the save. run_power_cut.py puts this title in a folder of its own with round.ini beside it (the round's token and
// the PC's address), starts it, and cuts the power as soon as the title says over UDP that it saved; after the next boot
// it reads the files back. The title saves state.ini and state.json with the token, and control.txt, the same size, with
// fwrite and fclose alone (no flush), to compare with. It also archives its folder's two saved files into state.zip
// (zip::Writer, saved the same way), checks the archive and extracts it into a folder, comparing the files. Each check
// prints "files_power_cut: PASS ...", "FAIL ..." or "INFO ..." to the debug output; the UDP line is
// "files_power_cut: saved TOKEN passed P failed F".

#include <arpa/inet.h>
#include <chrono>
#include <cstdio>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <xodk.hpp>

#include "test_status.hpp"

namespace ini = xodk::runtime::files::ini;
namespace json = xodk::runtime::files::json;
namespace zip = xodk::runtime::files::zip;
namespace safe_save = xodk::runtime::files::safe_save;
namespace status = tests::status;

namespace {

// Lines in each file: enough that a file spans several clusters (about 40 KB).
constexpr int LINE_COUNT = 600;

int passed = 0;
int failed = 0;

void Check(bool good, const char *check, const std::string &detail = {})
{
    if (good)
        passed++;
    else
        failed++;
    status::Report(good ? status::Verdict::PASS : status::Verdict::FAIL, "files_power_cut: %s %s%s%s\n", good ? "PASS" : "FAIL", check,
                   detail.empty() ? "" : ": ", detail.c_str());
}

bool Exists(const char *path)
{
    struct stat information{};
    return stat(path, &information) == 0;
}

// The line every file repeats: the token, and the line's number so a torn file shows where.
std::string LineText(const std::string &token, int number)
{
    return token + " line " + std::to_string(number) + " of " + std::to_string(LINE_COUNT);
}

void SaveIni(const std::string &token)
{
    ini::Document document;
    ini::Result result = document.SetValue("round", "token", token);
    for (int number = 0; number < LINE_COUNT && result == ini::Result::SUCCESS; number++)
        result = document.SetValue("lines", "line" + std::to_string(number), LineText(token, number));
    Check(result == ini::Result::SUCCESS, "the INI document is built", ini::DescribeResult(result));
    result = document.SaveFile("D:\\state.ini");
    Check(result == ini::Result::SUCCESS, "state.ini saved", ini::DescribeResult(result));
    Check(!Exists(safe_save::MakeTemporaryPath("D:\\state.ini").c_str()), "no temporary file of state.ini is left");
    ini::Document loaded;
    Check(ini::Document::LoadFile("D:\\state.ini", &loaded) == ini::Result::SUCCESS && loaded.WriteText() == document.WriteText(),
          "state.ini reads back the same");
}

void SaveJson(const std::string &token)
{
    json::Document document = json::Document::CreateObjectDocument();
    json::Result result = document.GetRoot().SetStringMember("token", token);
    json::Value lines = document.GetRoot().SetArrayMember("lines");
    for (int number = 0; number < LINE_COUNT && result == json::Result::SUCCESS; number++)
        result = lines.AppendString(LineText(token, number));
    Check(result == json::Result::SUCCESS, "the JSON document is built", json::DescribeResult(result));
    result = document.SaveFile("D:\\state.json", json::Formatting::INDENTED);
    Check(result == json::Result::SUCCESS, "state.json saved", json::DescribeResult(result));
    Check(!Exists(safe_save::MakeTemporaryPath("D:\\state.json").c_str()), "no temporary file of state.json is left");
    json::Document loaded;
    json::ParseError error;
    Check(json::Document::LoadFile("D:\\state.json", {}, &loaded, &error) == json::Result::SUCCESS &&
              loaded.GetRoot().GetMember("token").GetStringValue("") == token,
          "state.json reads back", error.reason);
}

std::string ReadWhole(const char *path)
{
    std::string contents;
    return xodk::runtime::files::safe_save::ReadFileContents(path, &contents) == xodk::runtime::files::safe_save::Result::SUCCESS ? contents : "";
}

// Archives state.ini and state.json into state.zip, checks it and extracts it into D:\unzipped, on the console's own
// file system and C runtime (folders, seeking, local time).
void SaveZip()
{
    zip::Writer writer;
    zip::Result result = zip::Writer::CreateFile("D:\\state.zip", &writer);
    if (result == zip::Result::SUCCESS)
        result = writer.AddFile("D:\\state.ini", "saved/state.ini");
    if (result == zip::Result::SUCCESS)
        result = writer.AddFile("D:\\state.json", "saved/state.json");
    if (result == zip::Result::SUCCESS)
        result = writer.AddEmptyFolder("empty");
    if (result == zip::Result::SUCCESS)
        result = writer.Finish();
    Check(result == zip::Result::SUCCESS, "state.zip saved", zip::DescribeResult(result));
    Check(!Exists(safe_save::MakeTemporaryPath("D:\\state.zip").c_str()), "no temporary file of state.zip is left");
    zip::Reader reader;
    zip::ExtractReport report;
    result = zip::Reader::OpenFile("D:\\state.zip", &reader);
    if (result == zip::Result::SUCCESS)
        result = reader.CheckEntries(&report);
    Check(result == zip::Result::SUCCESS && reader.ListEntries().size() == 3, "state.zip checks", zip::DescribeResult(result));
    result = reader.ExtractAll("D:\\unzipped", &report);
    Check(result == zip::Result::SUCCESS && report.filesWritten == 2, "state.zip extracts", zip::DescribeResult(result));
    Check(ReadWhole("D:\\unzipped\\saved\\state.ini") == ReadWhole("D:\\state.ini") &&
              ReadWhole("D:\\unzipped\\saved\\state.json") == ReadWhole("D:\\state.json") && Exists("D:\\unzipped\\empty"),
          "the extracted files are the saved ones");
}

// The same lines written as plain text with fwrite and fclose, nothing flushed.
void SaveControl(const std::string &token)
{
    std::FILE *file = std::fopen("D:\\control.txt", "wb");
    bool written = file != nullptr;
    for (int number = 0; number < LINE_COUNT && written; number++) {
        std::string line = LineText(token, number) + "\n";
        written = std::fwrite(line.data(), 1, line.size(), file) == line.size();
    }
    written = file != nullptr && std::fclose(file) == 0 && written;
    Check(written, "control.txt written without a flush");
}

// fsync on an open file flushes it (FlushFileBuffers) and succeeds.
void CheckFsync()
{
    std::FILE *file = std::fopen("D:\\fsync_probe.txt", "wb");
    bool synced = file != nullptr && std::fputs("probe\n", file) >= 0 && std::fflush(file) == 0 && fsync(fileno(file)) == 0;
    if (file != nullptr)
        std::fclose(file);
    std::remove("D:\\fsync_probe.txt");
    Check(synced, "fsync on a file succeeds");
}

// Tells the PC the files are saved, a few times in case one datagram is lost.
void TellPc(const std::string &address, int port, const std::string &token)
{
    int socket = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (socket < 0) {
        status::Report(status::Verdict::FAIL, "files_power_cut: FAIL no UDP socket\n");
        return;
    }
    sockaddr_in remote{};
    remote.sin_family = AF_INET;
    remote.sin_port = htons(static_cast<uint16_t>(port));
    inet_pton(AF_INET, address.c_str(), &remote.sin_addr);
    std::string line = "files_power_cut: saved " + token + " passed " + std::to_string(passed) + " failed " + std::to_string(failed);
    for (int attempt = 0; attempt < 5; attempt++) {
        sendto(socket, line.data(), line.size(), 0, reinterpret_cast<const sockaddr *>(&remote), sizeof(remote));
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    close(socket);
}

}  // namespace

int main()
{
    status::Start("files_power_cut", 2);
    ini::Document round;
    if (ini::Document::LoadFile("D:\\round.ini", &round) != ini::Result::SUCCESS) {
        status::Report(status::Verdict::FAIL, "files_power_cut: FAIL no round.ini beside the title\n");
        status::Finish();
        while (true)
            std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    std::string token = round.GetStringValue("", "token", "none");
    status::Begin("saving with the token %s", token.c_str());
    CheckFsync();
    SaveIni(token);
    SaveJson(token);
    SaveZip();
    SaveControl(token);
    status::Begin("telling the PC");
    TellPc(round.GetStringValue("", "pc_address", ""), static_cast<int>(round.GetIntegerValue("", "pc_port", 0)), token);
    status::Finish();
    // The PC cuts the power now.
    while (true)
        std::this_thread::sleep_for(std::chrono::seconds(1));
}
