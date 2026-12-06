# Files: safe saves, INI, JSON and zip

`xodk/runtime/files/` writes files so a power cut never leaves half of one, reads and writes the two formats titles keep
settings in, and reads and writes zip archives.

## Safe saves: `xodk::runtime::files::safe_save`

`ReplaceFileContents` writes the new contents to a temporary file beside the old one (`xodk_` and 8 hex digits, `.tmp`),
flushes it to the disk, then renames it over the old one: the file is the old one or the new one, never half of each. Use it for saves, settings, high
scores: anything a title must not lose. The INI and JSON documents below save this way too.

```cpp
namespace safe_save = xodk::runtime::files::safe_save;

std::vector<std::byte> profile = SerializeProfile();
safe_save::Result saved = safe_save::ReplaceFileContents((folder + "profile.bin").c_str(), profile);
if (saved != safe_save::Result::SUCCESS)
    std::printf("profile not saved: %s\n", safe_save::DescribeResult(saved));
```

- A file's name must fit its drive: 42 characters on FATX, 255 on exFAT (`NAME_TOO_LONG` otherwise;
  `GetLongestNameCharacters` says which).
- `ReadFileContents` reads a whole file into a `std::string` or a `std::vector<std::byte>`.
- A power cut during a save can leave the temporary file beside the old one: the next save of that file overwrites it
  (`MakeTemporaryPath` names it).
- `FileReplacement` does the same for data written in pieces (`Begin`, `Write`, `Commit`), when it is too big to hold in
  memory at once.

## INI: `xodk::runtime::files::ini`

For files people also edit by hand (OXOS's own settings are INI files). A file loaded and saved unchanged is the same
bytes; an edit changes only the lines it touches. Comments, blank lines, order, unknown keys, CRLF or LF and a byte order
mark all stay.

```cpp
namespace ini = xodk::runtime::files::ini;

ini::Document settings;
ini::Result loaded = ini::Document::LoadFile("E:\\MyTitle\\settings.ini", &settings);
if (loaded == ini::Result::SUCCESS || loaded == ini::Result::FILE_NOT_FOUND) {
    bool music = settings.GetBoolValue("audio", "music", true);
    int64_t volume = settings.GetIntegerValue("audio", "volume", 80);
    ini::Result result = settings.SetIntegerValue("audio", "volume", volume - 10);
    if (result == ini::Result::SUCCESS)
        result = settings.SaveFile("E:\\MyTitle\\settings.ini");
    if (result != ini::Result::SUCCESS)
        std::printf("settings not saved: %s\n", ini::DescribeResult(result));
}
```

| Line | Means |
|---|---|
| `[section]` | starts a section; keys before the first one are the top section, `""` |
| `key = value` | the value is everything after the first `=`, trimmed: `launch = D:\a.xbe >> E:\b.xbe` is one value |
| `enabled = yes ; note` | `;` after a space or tab starts a comment; `a;b` is a value |
| `; comment`, `# comment` | a comment line |

- Names ignore case and the spaces around them.
- A key may appear more than once: `GetAllValues` reads each.
- Booleans read `yes/no`, `true/false`, `on/off`, `1/0`; `SetBoolValue` writes `yes`/`no`.
- Integers read decimal or `0x` hexadecimal, with a sign.
- `SetValue` keeps the line's spacing and comment. A new key goes after its section's last key, a new section at the end.
- Values that would not read back the same (a line break, `;` after a space, spaces at either end) give `INVALID_VALUE`.

## JSON: `xodk::runtime::files::json`

RFC 8259 JSON on yyjson. Saving writes the document out anew: member order stays, formatting and comments do not.

```cpp
namespace json = xodk::runtime::files::json;

json::Document settings;
json::ParseError error;
if (json::Document::LoadFile("E:\\MyTitle\\settings.json", {}, &settings, &error) != json::Result::SUCCESS)
    settings = json::Document::CreateObjectDocument();
json::Value video = settings.GetRoot().GetMember("video");
int64_t width = video.GetMember("width").GetIntegerValue(640);
std::string mode = settings.GetRoot().FindByPointer("/video/modes/0").GetStringValue("480p");
json::Result result = settings.GetRoot().SetObjectMember("audio").SetBoolMember("music", true);
if (result == json::Result::SUCCESS)
    result = settings.SaveFile("E:\\MyTitle\\settings.json", json::Formatting::INDENTED);
```

- A `Value` is a handle into its document. A missing one reads as the fallback, so lookups chain without checks.
- `ParseOptions` accepts `//` and `/* */` comments and trailing commas, for hand-edited files.
- A parse error gives the line, column and reason.
- Integers keep 64 bits, signed or unsigned. Reals are doubles written in their shortest exact form.
- Setting a member replaces every member of that name, in the first one's place.

## Zip: `xodk::runtime::files::zip`

Zip archives with deflated or stored entries, on zlib's minizip. Data streams through a 64 KB buffer, so a big archive
never sits in memory whole.

```cpp
namespace zip = xodk::runtime::files::zip;

zip::Reader update;
zip::ExtractReport report;
zip::Result result = zip::Reader::OpenFile("E:\\MyTitle\\update.zip", &update);
if (result == zip::Result::SUCCESS)
    result = update.CheckEntries(&report);           // every checksum and name, before anything is written
if (result == zip::Result::SUCCESS)
    result = update.ExtractAll("E:\\MyTitle\\data", &report);

zip::Writer backup;
result = zip::Writer::CreateFile("E:\\MyTitle\\backup.zip", &backup);
if (result == zip::Result::SUCCESS)
    result = backup.AddFolder("E:\\MyTitle\\data", "data");
if (result == zip::Result::SUCCESS)
    result = backup.Finish();                        // without Finish, the old backup.zip stays
```

- Paths inside an archive use `/`; a folder's entry ends in `/`. Folders, empty ones too, come back on extraction.
- Every extracted file is checked against its CRC-32 before it replaces an old file, and is saved as safe saves are.
- `ExtractAll` writes nothing when a path leaves the folder (`..`, an absolute path), holds characters FATX cannot hold
  (`INVALID_PATH`), or has a name longer than the drive takes, 42 on FATX and 255 on exFAT (`NAME_TOO_LONG`); the report
  lists every such path. `CheckEntries(&report, folder)` checks names for that folder's drive, without a folder as on FATX.
- A whole folder still cannot change in one step: a power cut in the middle of `ExtractAll` leaves some files old and
  some new. Keep a backup archive for anything that must be restorable.
- `SetCompression` picks how files added afterwards are packed: `STORE` (kept as they are, the fastest), `FAST`,
  `DEFAULT` or `BEST` (zlib levels 0, 1, 6, 9). Use `STORE` or `FAST` for data that is compressed already (video, packed
  images): deflating it again costs time on the console and saves almost nothing.
- `CheckEntries`, `ExtractAll` and `AddFolder` take a progress function (`zip::Progress`: files and bytes done and
  total, the current path), called every 64 KB and after each file. Returning false stops the call (`STOPPED`); a
  stopped `AddFolder` abandons the archive, and the old file stays.
- Encrypted entries and methods other than stored and deflate are refused (`UNSUPPORTED_METHOD`).
- `ReadEntryInChunks` hands an entry's data to your function in pieces, for reading without a file.

## C

`<xodk/runtime/files/safe_save.h>`, `ini.h`, `json.h` and `zip.h`: the same calls as `xodk_safe_save_*`, `xodk_ini_*`,
`xodk_json_*` and `xodk_zip_*`. Text comes back in your
buffer, cut to fit with a closing NUL, and the call returns its whole length, as `snprintf` does.
