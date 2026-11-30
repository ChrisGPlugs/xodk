// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The SDL libraries' tests: SDL_image saving and loading every built-in format, SDL_mixer playing WAV and Ogg Vorbis
// through SDL's audio, SDL_net resolving names and talking to itself over the loopback, and SDL's storage writing,
// reading and listing a save in E:\UDATA as the dashboard keeps it, and the bundled zlib, libpng and libjpeg with the
// MSVC CRT's <io.h> and <direct.h> as ports use them. Each check prints PASS or FAIL to the debug output
// ("sdl_libraries: PASS ..."), and the status screen (tests/common/test_status.hpp) shows the progress; a check that
// needs the network prints SKIP when there is none.

#include <SDL3/SDL.h>
#include <SDL3/SDL_image.h>
#include <SDL3/SDL_mixer.h>
#include <SDL3/SDL_net.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <direct.h>
#include <format>
#include <io.h>
#include <optional>
#include <xodk.hpp>
#include <png.h>
#include <string>
#include <sys/stat.h>
#include <vector>
#include <zlib.h>
// libjpeg's header needs FILE from <cstdio> first.
#include <jpeglib.h>

#include "test_status.hpp"

namespace status = tests::status;

namespace {

namespace saves = xodk::console::saves;

int failures = 0;

void Report(const char *verdict, const std::string &check, const std::string &detail)
{
    status::Verdict shown = status::Verdict::INFO;
    if (std::strcmp(verdict, "PASS") == 0)
        shown = status::Verdict::PASS;
    else if (std::strcmp(verdict, "FAIL") == 0)
        shown = status::Verdict::FAIL;
    else if (std::strcmp(verdict, "SKIP") == 0)
        shown = status::Verdict::SKIP;
    status::Report(shown, "sdl_libraries: %s %s %s\n", verdict, check.c_str(), detail.c_str());
}

void Check(bool passed, const std::string &check, const std::string &detail)
{
    if (!passed)
        failures++;
    Report(passed ? "PASS" : "FAIL", check, detail);
}

// --- Images

// The test image: 8 x 8, red top left, green top right, blue bottom left, white bottom right (make_test_data.py).
constexpr int IMAGE_SIZE = 8;
constexpr std::array<std::array<uint8_t, 3>, 4> QUARTER_COLOURS = {{{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 255}}};

constexpr unsigned char QOI_IMAGE[] = {
#embed "data/test.qoi"
};
constexpr unsigned char SVG_IMAGE[] = {
#embed "data/test.svg"
};
constexpr unsigned char XPM_IMAGE[] = {
#embed "data/test.xpm"
};
constexpr unsigned char PCX_IMAGE[] = {
#embed "data/test.pcx"
};
constexpr unsigned char LBM_IMAGE[] = {
#embed "data/test.lbm"
};
constexpr unsigned char PNM_IMAGE[] = {
#embed "data/test.ppm"
};
constexpr unsigned char XCF_IMAGE[] = {
#embed "data/test.xcf"
};
constexpr unsigned char XV_IMAGE[] = {
#embed "data/test.xv"
};

// A format SDL_image only loads, from its embedded file, how far its colours may be off (XV keeps 3:3:2 bits), and
// whether the loaded image is wider (SDL_image's LBM loader rounds the width up to 16 pixels).
struct LoadedFormat {
    const char *type;
    const unsigned char *data;
    size_t size;
    int tolerance;
    bool widthRoundedTo16;
};

// A format SDL_image saves and loads, and how far its colours may be off (JPEG is lossy).
struct SavedFormat {
    const char *type;
    int tolerance;
};

int QuarterOf(int x, int y)
{
    return (x >= IMAGE_SIZE / 2 ? 1 : 0) + (y >= IMAGE_SIZE / 2 ? 2 : 0);
}

SDL_Surface *CreateTestImage()
{
    SDL_Surface *image = SDL_CreateSurface(IMAGE_SIZE, IMAGE_SIZE, SDL_PIXELFORMAT_RGBA32);
    if (image == nullptr)
        return nullptr;
    for (int y = 0; y < IMAGE_SIZE; y++) {
        for (int x = 0; x < IMAGE_SIZE; x++) {
            const std::array<uint8_t, 3> &colour = QUARTER_COLOURS[QuarterOf(x, y)];
            SDL_WriteSurfacePixel(image, x, y, colour[0], colour[1], colour[2], 255);
        }
    }
    return image;
}

// Whether the middle of each quarter of image has the quarter's colour, within tolerance; detail says what was found.
// expectedWidth is IMAGE_SIZE, or more for a loader that pads the rows.
bool MatchesTestImage(SDL_Surface *image, int tolerance, std::string *detail, int expectedWidth = IMAGE_SIZE)
{
    if (image->w != expectedWidth || image->h != IMAGE_SIZE) {
        *detail = std::format("size {}x{}", image->w, image->h);
        return false;
    }
    constexpr std::array<std::array<int, 2>, 4> SAMPLES = {{{1, 1}, {6, 1}, {1, 6}, {6, 6}}};
    for (const std::array<int, 2> &sample : SAMPLES) {
        uint8_t red = 0;
        uint8_t green = 0;
        uint8_t blue = 0;
        uint8_t alpha = 0;
        SDL_ReadSurfacePixel(image, sample[0], sample[1], &red, &green, &blue, &alpha);
        const std::array<uint8_t, 3> &expected = QUARTER_COLOURS[QuarterOf(sample[0], sample[1])];
        bool close = std::abs(red - expected[0]) <= tolerance && std::abs(green - expected[1]) <= tolerance
                     && std::abs(blue - expected[2]) <= tolerance;
        if (!close) {
            *detail = std::format("pixel ({},{}) is {},{},{}", sample[0], sample[1], red, green, blue);
            return false;
        }
    }
    *detail = std::format("{}x{}, colours match", image->w, image->h);
    return true;
}

void CheckImage(SDL_Surface *loaded, const std::string &check, int tolerance, int expectedWidth = IMAGE_SIZE)
{
    if (loaded == nullptr) {
        Check(false, check, SDL_GetError());
        return;
    }
    std::string detail;
    bool matches = MatchesTestImage(loaded, tolerance, &detail, expectedWidth);
    SDL_DestroySurface(loaded);
    Check(matches, check, detail);
}

void TestSavedFormats(SDL_Surface *image)
{
    constexpr SavedFormat FORMATS[] = {{"png", 0}, {"jpg", 40}, {"bmp", 0}, {"tga", 0}, {"gif", 0}, {"ico", 0}, {"cur", 0}};
    for (const SavedFormat &format : FORMATS) {
        std::string check = std::format("image save+load {}", format.type);
        SDL_IOStream *memory = SDL_IOFromDynamicMem();
        if (!IMG_SaveTyped_IO(image, memory, false, format.type)) {
            Check(false, check, std::format("save: {}", SDL_GetError()));
            SDL_CloseIO(memory);
            continue;
        }
        Sint64 bytes = SDL_GetIOSize(memory);
        SDL_SeekIO(memory, 0, SDL_IO_SEEK_SET);
        SDL_Surface *loaded = IMG_LoadTyped_IO(memory, true, format.type);
        std::printf("sdl_libraries: %s is %lld bytes\n", format.type, static_cast<long long>(bytes));
        CheckImage(loaded, check, format.tolerance);
    }

    // ANI holds animations: one frame of the test image.
    SDL_Surface *frames[] = {image};
    int delays[] = {100};
    IMG_Animation animation{IMAGE_SIZE, IMAGE_SIZE, 1, frames, delays};
    SDL_IOStream *memory = SDL_IOFromDynamicMem();
    if (!IMG_SaveAnimationTyped_IO(&animation, memory, false, "ani")) {
        Check(false, "image save+load ani", std::format("save: {}", SDL_GetError()));
        SDL_CloseIO(memory);
        return;
    }
    SDL_SeekIO(memory, 0, SDL_IO_SEEK_SET);
    IMG_Animation *loaded = IMG_LoadAnimationTyped_IO(memory, true, "ani");
    if (loaded == nullptr || loaded->count != 1) {
        Check(false, "image save+load ani", loaded == nullptr ? SDL_GetError() : "wrong frame count");
        IMG_FreeAnimation(loaded);
        return;
    }
    std::string detail;
    bool matches = MatchesTestImage(loaded->frames[0], 0, &detail);
    IMG_FreeAnimation(loaded);
    Check(matches, "image save+load ani", detail);
}

void TestLoadedFormats()
{
    const LoadedFormat FORMATS[] = {
        {"qoi", QOI_IMAGE, sizeof(QOI_IMAGE), 0, false}, {"svg", SVG_IMAGE, sizeof(SVG_IMAGE), 8, false},
        {"xpm", XPM_IMAGE, sizeof(XPM_IMAGE), 0, false}, {"pcx", PCX_IMAGE, sizeof(PCX_IMAGE), 0, false},
        {"lbm", LBM_IMAGE, sizeof(LBM_IMAGE), 0, true},  {"pnm", PNM_IMAGE, sizeof(PNM_IMAGE), 0, false},
        {"xcf", XCF_IMAGE, sizeof(XCF_IMAGE), 0, false}, {"xv", XV_IMAGE, sizeof(XV_IMAGE), 70, false},
    };
    for (const LoadedFormat &format : FORMATS) {
        SDL_IOStream *file = SDL_IOFromConstMem(format.data, format.size);
        int expectedWidth = format.widthRoundedTo16 ? 16 : IMAGE_SIZE;
        CheckImage(IMG_LoadTyped_IO(file, true, format.type), std::format("image load {}", format.type), format.tolerance, expectedWidth);
    }
}

void TestImages()
{
    SDL_Surface *image = CreateTestImage();
    if (image == nullptr) {
        Check(false, "image create", SDL_GetError());
        return;
    }
    TestSavedFormats(image);
    TestLoadedFormats();
    SDL_DestroySurface(image);
}

// --- Audio

constexpr unsigned char WAV_SOUND[] = {
#embed "data/tone.wav"
};
constexpr unsigned char OGG_SOUND[] = {
#embed "data/tone.ogg"
};

// Plays the sound for a second: PASS when it loads, plays, and its track has moved on by then.
void PlaySound(MIX_Mixer *mixer, const char *name, const unsigned char *data, size_t size)
{
    std::string check = std::format("mixer play {}", name);
    MIX_Audio *audio = MIX_LoadAudio_IO(mixer, SDL_IOFromConstMem(data, size), true, true);
    if (audio == nullptr) {
        Check(false, check, std::format("load: {}", SDL_GetError()));
        return;
    }
    const char *decoder = SDL_GetStringProperty(MIX_GetAudioProperties(audio), MIX_PROP_AUDIO_DECODER_STRING, "?");
    MIX_Track *track = MIX_CreateTrack(mixer);
    bool started = track != nullptr && MIX_SetTrackAudio(track, audio) && MIX_PlayTrack(track, 0);
    bool playing = started && MIX_TrackPlaying(track);
    SDL_Delay(1000);
    Sint64 position = started ? MIX_GetTrackPlaybackPosition(track) : -1;
    Check(playing && position > 0, check, std::format("decoder {}, playing {}, {} frames played in 1 s", decoder, playing, position));
    MIX_DestroyTrack(track);
    MIX_DestroyAudio(audio);
}

void TestMixer()
{
    if (!MIX_Init()) {
        Check(false, "mixer init", SDL_GetError());
        return;
    }
    std::string decoders;
    for (int index = 0; index < MIX_GetNumAudioDecoders(); index++)
        decoders += std::format("{} ", MIX_GetAudioDecoder(index));
    std::printf("sdl_libraries: mixer decoders: %s\n", decoders.c_str());
    MIX_Mixer *mixer = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
    if (mixer == nullptr) {
        Check(false, "mixer open device", SDL_GetError());
        MIX_Quit();
        return;
    }
    PlaySound(mixer, "wav", WAV_SOUND, sizeof(WAV_SOUND));
    PlaySound(mixer, "ogg", OGG_SOUND, sizeof(OGG_SOUND));
    MIX_DestroyMixer(mixer);
    MIX_Quit();
}

// --- Network

constexpr Uint16 LOOPBACK_PORT = 47123;
constexpr Sint32 NETWORK_TIMEOUT_MS = 5000;
constexpr const char LOOPBACK_MESSAGE[] = "hello over the loopback";

// Resolves name; the address (referenced) or null.
NET_Address *Resolve(const char *name, const char *expected)
{
    std::string check = std::format("net resolve {}", name);
    NET_Address *address = NET_ResolveHostname(name);
    if (address == nullptr || NET_WaitUntilResolved(address, NETWORK_TIMEOUT_MS) != NET_SUCCESS) {
        Check(false, check, SDL_GetError());
        NET_UnrefAddress(address);
        return nullptr;
    }
    const char *text = NET_GetAddressString(address);
    Check(text != nullptr && std::string(text) == expected, check, text != nullptr ? text : "no text");
    return address;
}

// Accepts the connection on server while client connects; the accepted socket or null.
NET_StreamSocket *AcceptLoopback(NET_Server *server, NET_StreamSocket *client)
{
    NET_StreamSocket *accepted = nullptr;
    Uint64 deadline = SDL_GetTicks() + NETWORK_TIMEOUT_MS;
    while (accepted == nullptr && SDL_GetTicks() < deadline) {
        if (!NET_AcceptClient(server, &accepted))
            return nullptr;
        if (accepted == nullptr)
            NET_WaitUntilConnected(client, 10);
    }
    return accepted;
}

void TestLoopback(NET_Address *loopback)
{
    NET_Server *server = NET_CreateServer(nullptr, LOOPBACK_PORT, 0);
    if (server == nullptr) {
        Check(false, "net server", SDL_GetError());
        return;
    }
    Check(true, "net server", std::format("listening on port {}", LOOPBACK_PORT));
    NET_StreamSocket *client = NET_CreateClient(loopback, LOOPBACK_PORT, 0);
    NET_StreamSocket *accepted = client != nullptr ? AcceptLoopback(server, client) : nullptr;
    bool connected = accepted != nullptr && NET_WaitUntilConnected(client, NETWORK_TIMEOUT_MS) == NET_SUCCESS;
    Check(connected, "net connect loopback", connected ? "connected and accepted" : SDL_GetError());
    if (connected) {
        bool written = NET_WriteToStreamSocket(client, LOOPBACK_MESSAGE, sizeof(LOOPBACK_MESSAGE));
        char received[sizeof(LOOPBACK_MESSAGE)] = {};
        int total = 0;
        Uint64 deadline = SDL_GetTicks() + NETWORK_TIMEOUT_MS;
        while (written && total < static_cast<int>(sizeof(received)) && SDL_GetTicks() < deadline) {
            int count = NET_ReadFromStreamSocket(accepted, received + total, sizeof(received) - total);
            if (count < 0)
                break;
            total += count;
            if (count == 0)
                SDL_Delay(10);
        }
        bool same = total == static_cast<int>(sizeof(received)) && std::string(received) == LOOPBACK_MESSAGE;
        Check(same, "net send+receive loopback", std::format("{} of {} bytes", total, sizeof(received)));
    }
    NET_DestroyStreamSocket(accepted);
    NET_DestroyStreamSocket(client);
    NET_DestroyServer(server);
}

void TestNetwork()
{
    if (!NET_Init()) {
        Report("SKIP", "net", std::format("no network in this runner: {}", SDL_GetError()));
        return;
    }
    Check(true, "net init", "network started");
    int count = 0;
    NET_Address **locals = NET_GetLocalAddresses(&count);
    std::string listed;
    for (int index = 0; index < count; index++)
        listed += std::format("{} ", NET_GetAddressString(locals[index]));
    NET_FreeLocalAddresses(locals);
    Check(count > 0, "net local addresses", listed);
    NET_Address *numeric = Resolve("127.0.0.1", "127.0.0.1");
    NET_UnrefAddress(numeric);
    NET_Address *loopback = Resolve("localhost", "127.0.0.1");
    if (loopback != nullptr)
        TestLoopback(loopback);
    NET_UnrefAddress(loopback);
    NET_Quit();
}

// --- Storage

constexpr const char *SAVE_NAME = "SDL libraries";
constexpr const char *SAVE_FILE = "slot1.bin";
constexpr const char *SAVE_FOLDER = "levels";
constexpr Uint64 STORAGE_TIMEOUT_MS = 5000;

// The file's bytes, or nothing when it cannot be read.
std::optional<std::vector<uint8_t>> ReadWholeFile(const std::string &path)
{
    std::FILE *file = std::fopen(path.c_str(), "rb");
    if (file == nullptr)
        return std::nullopt;
    std::vector<uint8_t> bytes;
    uint8_t buffer[256];
    size_t count = 0;
    while ((count = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
        bytes.insert(bytes.end(), buffer, buffer + count);
    std::fclose(file);
    return bytes;
}

// The bytes of a .xbx file holding "key=value" (ASCII here): UTF-16LE with a byte order mark.
std::vector<uint8_t> ExpectedMetaFile(const std::string &line)
{
    std::vector<uint8_t> bytes = {0xFF, 0xFE};
    for (char character : line + "\r\n") {
        bytes.push_back(static_cast<uint8_t>(character));
        bytes.push_back(0);
    }
    return bytes;
}

bool WaitUntilReady(SDL_Storage *storage)
{
    Uint64 deadline = SDL_GetTicks() + STORAGE_TIMEOUT_MS;
    while (!SDL_StorageReady(storage) && SDL_GetTicks() < deadline)
        SDL_Delay(10);
    return SDL_StorageReady(storage);
}

SDL_EnumerationResult SDLCALL CollectName(void *names, const char *, const char *name)
{
    static_cast<std::vector<std::string> *>(names)->push_back(name);
    return SDL_ENUM_CONTINUE;
}

void TestLayout()
{
    std::string titleFolder = std::format("E:\\UDATA\\{:08x}\\", xodk::title::GetTitleId());
    std::string saveFolder = titleFolder + SAVE_NAME + "\\";
    char *prefPath = SDL_GetPrefPath("XODK", SAVE_NAME);
    Check(prefPath != nullptr && saveFolder == prefPath, "storage pref path", prefPath != nullptr ? prefPath : SDL_GetError());
    SDL_free(prefPath);

    std::u16string titleName = xodk::title::GetTitleName();
    std::string asciiName(titleName.begin(), titleName.end());
    Check(ReadWholeFile(titleFolder + "TitleMeta.xbx") == ExpectedMetaFile("TitleName=" + asciiName), "storage TitleMeta.xbx",
          titleFolder + "TitleMeta.xbx: TitleName=" + asciiName);
    Check(ReadWholeFile(saveFolder + "SaveMeta.xbx") == ExpectedMetaFile(std::string("Name=") + SAVE_NAME), "storage SaveMeta.xbx",
          saveFolder + "SaveMeta.xbx: Name=" + SAVE_NAME);

    std::vector<saves::Save> found;
    saves::SaveResult listed = saves::ListSaves(&found);
    bool hasSave = std::ranges::any_of(found, [](const saves::Save &save) {
        return save.name == SAVE_NAME;
    });
    Check(listed == saves::SaveResult::SUCCESS && hasSave, "storage list saves",
          std::format("{} save(s): {}", found.size(), saves::DescribeSaveResult(listed)));
}

void TestUserStorage()
{
    SDL_Storage *storage = SDL_OpenUserStorage("XODK", SAVE_NAME, 0);
    if (storage == nullptr || !WaitUntilReady(storage)) {
        Check(false, "storage open user", SDL_GetError());
        SDL_CloseStorage(storage);
        return;
    }
    constexpr char CONTENTS[] = "level 3, 1200 points";
    bool written = SDL_WriteStorageFile(storage, SAVE_FILE, CONTENTS, sizeof(CONTENTS));
    Check(written, "storage write", written ? std::format("{} bytes to {}", sizeof(CONTENTS), SAVE_FILE) : SDL_GetError());
    Uint64 size = 0;
    char readBack[sizeof(CONTENTS)] = {};
    bool read = SDL_GetStorageFileSize(storage, SAVE_FILE, &size) && size == sizeof(CONTENTS)
                && SDL_ReadStorageFile(storage, SAVE_FILE, readBack, sizeof(readBack));
    Check(read && std::string(readBack) == CONTENTS, "storage read", read ? readBack : SDL_GetError());
    bool madeFolder = SDL_CreateStorageDirectory(storage, SAVE_FOLDER);
    std::vector<std::string> names;
    bool enumerated = SDL_EnumerateStorageDirectory(storage, nullptr, CollectName, &names);
    auto has = [&names](const char *name) {
        return std::ranges::find(names, name) != names.end();
    };
    std::string listing;
    for (const std::string &name : names)
        listing += name + " ";
    Check(madeFolder && enumerated && has(SAVE_FILE) && has(SAVE_FOLDER) && has("SaveMeta.xbx"), "storage enumerate", listing);
    SDL_CloseStorage(storage);
}

void TestTitleStorage()
{
    SDL_Storage *storage = SDL_OpenTitleStorage(nullptr, 0);
    if (storage == nullptr || !WaitUntilReady(storage)) {
        Check(false, "storage open title", SDL_GetError());
        SDL_CloseStorage(storage);
        return;
    }
    // The title's own XBE is on D:: default.xbe from a disc, NAME.xbe when netboot installed it, so any XBE counts.
    int count = 0;
    char **names = SDL_GlobStorageDirectory(storage, nullptr, "*.xbe", SDL_GLOB_CASEINSENSITIVE, &count);
    SDL_PathInfo info{};
    bool found = names != nullptr && count > 0 && SDL_GetStoragePathInfo(storage, names[0], &info) && info.type == SDL_PATHTYPE_FILE;
    Check(found, "storage title XBE", found ? std::format("{}, {} bytes", names[0], info.size) : SDL_GetError());
    SDL_free(names);
    SDL_CloseStorage(storage);
}

// A full path on another drive than the current directory's (E:, with D:\ current) is taken as it is: by SDL's file
// storage, and by fopen, _open and stat on the file the storage wrote.
void TestAbsoluteDrivePaths()
{
    constexpr char CONTENTS[] = "written through a full E: path";
    constexpr const char *FILE_NAME = "absolute.txt";
    std::string titleFolder = std::format("E:\\UDATA\\{:08x}\\", xodk::title::GetTitleId());
    char current[64] = {};
    bool onD = _getcwd(current, sizeof(current)) != nullptr && (current[0] == 'D' || current[0] == 'd');
    SDL_Storage *storage = SDL_OpenFileStorage(titleFolder.c_str());
    bool written = storage != nullptr && WaitUntilReady(storage) && SDL_WriteStorageFile(storage, FILE_NAME, CONTENTS, sizeof(CONTENTS));
    Uint64 size = 0;
    bool sized = written && SDL_GetStorageFileSize(storage, FILE_NAME, &size) && size == sizeof(CONTENTS);
    Check(onD && sized, "storage absolute drive path",
          std::format("SDL_OpenFileStorage({}) from {}: {}", titleFolder, current, sized ? "written" : SDL_GetError()));

    std::string fullPath = titleFolder + FILE_NAME;
    std::optional<std::vector<uint8_t>> fromFile = ReadWholeFile(fullPath);
    bool readBack = fromFile && fromFile->size() == sizeof(CONTENTS) && std::memcmp(fromFile->data(), CONTENTS, sizeof(CONTENTS)) == 0;
    struct stat information{};
    bool statted = stat(fullPath.c_str(), &information) == 0 && information.st_size == static_cast<off_t>(sizeof(CONTENTS));
    int descriptor = _open(fullPath.c_str(), _O_RDONLY | _O_BINARY);
    char first = 0;
    bool opened = descriptor >= 0 && _read(descriptor, &first, 1) == 1 && _close(descriptor) == 0 && first == CONTENTS[0];
    Check(readBack && statted && opened, "storage absolute drive path in the C runtime",
          std::format("{}: fopen {}, stat {}, _open {}", fullPath, readBack, statted, opened));
    if (storage != nullptr)
        SDL_RemoveStoragePath(storage, FILE_NAME);
    SDL_CloseStorage(storage);
}

void TestStorage()
{
    TestUserStorage();
    TestLayout();
    TestTitleStorage();
    TestAbsoluteDrivePaths();
}

// --- The bundled libraries and the MSVC CRT's file headers (sdk/docs/porting.md)

void TestZlib(const std::string &folder)
{
    std::string text;
    for (int line = 0; line < 64; line++)
        text += std::format("line {} of the text zlib compresses\n", line);
    std::vector<Bytef> packed(compressBound(static_cast<uLong>(text.size())));
    uLongf packedBytes = static_cast<uLongf>(packed.size());
    int packResult = compress2(packed.data(), &packedBytes, reinterpret_cast<const Bytef *>(text.data()), static_cast<uLong>(text.size()), 9);
    std::string unpacked(text.size(), '\0');
    uLongf unpackedBytes = static_cast<uLongf>(unpacked.size());
    int unpackResult = uncompress(reinterpret_cast<Bytef *>(unpacked.data()), &unpackedBytes, packed.data(), packedBytes);
    Check(std::strcmp(zlibVersion(), ZLIB_VERSION) == 0 && packResult == Z_OK && unpackResult == Z_OK && unpacked == text, "zlib compress2 and uncompress",
          std::format("zlib {}, {} bytes in {}", zlibVersion(), text.size(), packedBytes));

    std::string path = folder + "bundled.gz";
    gzFile written = gzopen(path.c_str(), "wb");
    bool wrote = written != nullptr && gzputs(written, "XODK gzip line\n") > 0 && gzclose(written) == Z_OK;
    char line[32] = {};
    gzFile reading = gzopen(path.c_str(), "rb");
    bool readBack = reading != nullptr && gzgets(reading, line, sizeof(line)) != nullptr && gzclose(reading) == Z_OK;
    bool removed = _access(path.c_str(), 0) == 0 && _unlink(path.c_str()) == 0;
    Check(wrote && readBack && std::strcmp(line, "XODK gzip line\n") == 0 && removed, "zlib gzopen, gzputs, gzgets", path);
}

void TestLibpng()
{
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop info = png != nullptr ? png_create_info_struct(png) : nullptr;
    bool made = png != nullptr && info != nullptr;
    png_destroy_write_struct(&png, &info);
    Check(made && png_access_version_number() == PNG_LIBPNG_VER, "libpng write structures", PNG_LIBPNG_VER_STRING);
}

void TestLibjpeg()
{
    // An 8 x 8 grey image to JPEG in memory and back.
    constexpr int SIDE = 8;
    constexpr int GREY = 128;
    std::array<JSAMPLE, SIDE * SIDE * 3> pixels;
    pixels.fill(GREY);
    jpeg_compress_struct compressor{};
    jpeg_error_mgr compressErrors{};
    compressor.err = jpeg_std_error(&compressErrors);
    jpeg_create_compress(&compressor);
    unsigned char *jpeg = nullptr;
    unsigned long jpegBytes = 0;
    jpeg_mem_dest(&compressor, &jpeg, &jpegBytes);
    compressor.image_width = SIDE;
    compressor.image_height = SIDE;
    compressor.input_components = 3;
    compressor.in_color_space = JCS_RGB;
    jpeg_set_defaults(&compressor);
    jpeg_start_compress(&compressor, TRUE);
    while (compressor.next_scanline < compressor.image_height) {
        JSAMPROW row = pixels.data() + compressor.next_scanline * SIDE * 3;
        jpeg_write_scanlines(&compressor, &row, 1);
    }
    jpeg_finish_compress(&compressor);
    jpeg_destroy_compress(&compressor);

    jpeg_decompress_struct decompressor{};
    jpeg_error_mgr decompressErrors{};
    decompressor.err = jpeg_std_error(&decompressErrors);
    jpeg_create_decompress(&decompressor);
    jpeg_mem_src(&decompressor, jpeg, jpegBytes);
    bool header = jpeg_read_header(&decompressor, TRUE) == JPEG_HEADER_OK;
    jpeg_start_decompress(&decompressor);
    std::array<JSAMPLE, SIDE * 3> decoded{};
    JSAMPROW row = decoded.data();
    int rows = 0;
    while (decompressor.output_scanline < decompressor.output_height) {
        jpeg_read_scanlines(&decompressor, &row, 1);
        rows++;
    }
    bool sized = decompressor.output_width == SIDE && rows == SIDE;
    jpeg_finish_decompress(&decompressor);
    jpeg_destroy_decompress(&decompressor);
    std::free(jpeg);
    bool grey = std::abs(decoded[0] - GREY) <= 4;
    Check(header && sized && grey, "libjpeg compress and decompress in memory", std::format("{} bytes, first texel {}", jpegBytes, decoded[0]));
}

void TestCrtFileHeaders()
{
    char folder[64] = {};
    bool current = _getcwd(folder, sizeof(folder)) != nullptr;
    int descriptor = _open("D:\\default.xbe", _O_RDONLY | _O_BINARY);
    char magic[4] = {};
    bool magicRead = descriptor >= 0 && _read(descriptor, magic, sizeof(magic)) == 4 && _close(descriptor) == 0;
    Check(current && magicRead && std::memcmp(magic, "XBEH", 4) == 0, "<io.h> and <direct.h>", std::format("current folder {}", folder));
}

void TestBundledLibraries()
{
    TestZlib(std::format("E:\\UDATA\\{:08x}\\", xodk::title::GetTitleId()));
    TestLibpng();
    TestLibjpeg();
    TestCrtFileHeaders();
}

}  // namespace

int main()
{
    std::printf("sdl_libraries: starting, title ID %08x\n", xodk::title::GetTitleId());
    status::Start("sdl_libraries", 5);
    if (!SDL_Init(SDL_INIT_AUDIO)) {
        Check(false, "SDL init", SDL_GetError());
    } else {
        status::Begin("images");
        TestImages();
        status::Begin("mixer");
        TestMixer();
        status::Begin("storage");
        TestStorage();
        status::Begin("bundled libraries");
        TestBundledLibraries();
        status::Begin("network");
        TestNetwork();
        SDL_Quit();
    }
    std::printf("sdl_libraries: done, %d failed\n", failures);
    status::Finish();
    while (true)
        SDL_Delay(1000);
}
