//  SPDX-License-Identifier: MIT
//
//  games247
//  GuiLibretroPlayer.cpp
//
//  Full-screen built-in game player. Runs a libretro core inside games247.
//

#include "guis/GuiLibretroPlayer.h"

#include "FileData.h"
#include "SystemData.h"
#include "InputConfig.h"
#include "Log.h"
#include "MusicManager.h"
#include "components/BackgroundComponent.h"
#include "Settings.h"
#include "FtpStorage.h"
#include "Window.h"
#include "libretro/AmigaKickstart.h"
#include "libretro/AtariTos.h"
#include "libretro/Ps2Bios.h"
#include "libretro/Ps3Firmware.h"
#include "libretro/PsxBios.h"
#include "libretro/MegaCdBios.h"
#include "libretro/SaturnBios.h"
#include "libretro/NeoGeoBios.h"
#include "libretro/FsdDisc.h"
#include "libretro/SwitchFiles.h"
#include "libretro/XboxBios.h"
#include "libretro/CoreManager.h"
#include "renderers/Renderer.h"
#include "resources/Font.h"
#include "utils/LocalizationUtil.h"
#include "utils/FileSystemUtil.h"
#include "utils/PlatformUtil.h"
#include "utils/StringUtil.h"
#include "views/ViewController.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>

namespace
{
    // Frames of sound kept queued (see runFrames() and queueAudio()).
    constexpr size_t AUDIO_CUSHION_FRAMES {8};
    // Pause menu entries, in order.
    enum MenuItem {
        MENU_RESUME,
        MENU_SAVE_STATE,
        MENU_LOAD_STATE,
        MENU_SCREEN,
        MENU_CRT_FILTER,
        MENU_LIGHTGUN,
        MENU_RESTART,
        MENU_QUIT
    };

    const std::vector<std::string> screenModes {"fit", "stretch", "pixelperfect"};

    // A tap shorter than this still holds the trigger or button down this long, so games that
    // look for it over a few frames (light gun games check for the flash) see it.
    constexpr Uint32 MIN_PRESS_MS {100};

    // Systems whose light gun goes in the second controller port.
    bool lightgunInSecondPort(const std::string& system)
    {
        static const std::vector<std::string> systems {
            "nes",      "famicom",   "fds",      "snes",       "snesna",    "sfc",
            "satellaview", "sufami", "genesis",  "megadrive",  "megadrivejp", "megacd",
            "megacdjp", "segacd",    "sega32x",  "sega32xjp",  "sega32xna"};
        return std::find(systems.cbegin(), systems.cend(), system) != systems.cend();
    }

    // The games light gun mode was left on for, one game file per line.
#if defined(_WIN64)
    std::wstring lightgunListPath()
    {
        return Utils::String::stringToWideString(Utils::FileSystem::getAppDataDirectory() +
                                                 "/lightgun_games.txt");
    }
#else
    std::string lightgunListPath()
    {
        return Utils::FileSystem::getAppDataDirectory() + "/lightgun_games.txt";
    }
#endif

    std::string screenModeLabel(const std::string& mode)
    {
        if (mode == "stretch")
            return _("STRETCH TO SCREEN");
        if (mode == "pixelperfect")
            return _("PIXEL PERFECT");
        return _("FIT TO SCREEN");
    }

    // Maps a libretro RETROK_* key code to an SDL scancode.
    SDL_Scancode retrokToScancode(unsigned int key)
    {
        if (key > 0 && key < 128)
            return SDL_GetScancodeFromKey(static_cast<SDL_Keycode>(key));
        if (key == RETROK_KP0)
            return SDL_SCANCODE_KP_0;
        if (key >= RETROK_KP1 && key <= RETROK_KP9)
            return static_cast<SDL_Scancode>(SDL_SCANCODE_KP_1 + (key - RETROK_KP1));
        if (key >= RETROK_F1 && key <= RETROK_F12)
            return static_cast<SDL_Scancode>(SDL_SCANCODE_F1 + (key - RETROK_F1));
        if (key >= RETROK_F13 && key <= RETROK_F15)
            return static_cast<SDL_Scancode>(SDL_SCANCODE_F13 + (key - RETROK_F13));

        switch (key) {
            case RETROK_KP_PERIOD: return SDL_SCANCODE_KP_PERIOD;
            case RETROK_KP_DIVIDE: return SDL_SCANCODE_KP_DIVIDE;
            case RETROK_KP_MULTIPLY: return SDL_SCANCODE_KP_MULTIPLY;
            case RETROK_KP_MINUS: return SDL_SCANCODE_KP_MINUS;
            case RETROK_KP_PLUS: return SDL_SCANCODE_KP_PLUS;
            case RETROK_KP_ENTER: return SDL_SCANCODE_KP_ENTER;
            case RETROK_KP_EQUALS: return SDL_SCANCODE_KP_EQUALS;
            case RETROK_UP: return SDL_SCANCODE_UP;
            case RETROK_DOWN: return SDL_SCANCODE_DOWN;
            case RETROK_RIGHT: return SDL_SCANCODE_RIGHT;
            case RETROK_LEFT: return SDL_SCANCODE_LEFT;
            case RETROK_INSERT: return SDL_SCANCODE_INSERT;
            case RETROK_HOME: return SDL_SCANCODE_HOME;
            case RETROK_END: return SDL_SCANCODE_END;
            case RETROK_PAGEUP: return SDL_SCANCODE_PAGEUP;
            case RETROK_PAGEDOWN: return SDL_SCANCODE_PAGEDOWN;
            case RETROK_NUMLOCK: return SDL_SCANCODE_NUMLOCKCLEAR;
            case RETROK_CAPSLOCK: return SDL_SCANCODE_CAPSLOCK;
            case RETROK_SCROLLOCK: return SDL_SCANCODE_SCROLLLOCK;
            case RETROK_RSHIFT: return SDL_SCANCODE_RSHIFT;
            case RETROK_LSHIFT: return SDL_SCANCODE_LSHIFT;
            case RETROK_RCTRL: return SDL_SCANCODE_RCTRL;
            case RETROK_LCTRL: return SDL_SCANCODE_LCTRL;
            case RETROK_RALT: return SDL_SCANCODE_RALT;
            case RETROK_LALT: return SDL_SCANCODE_LALT;
            case RETROK_RMETA:
            case RETROK_RSUPER: return SDL_SCANCODE_RGUI;
            case RETROK_LMETA:
            case RETROK_LSUPER: return SDL_SCANCODE_LGUI;
            case RETROK_MENU: return SDL_SCANCODE_APPLICATION;
            case RETROK_PRINT: return SDL_SCANCODE_PRINTSCREEN;
            case RETROK_BREAK: return SDL_SCANCODE_PAUSE;
            default: return SDL_SCANCODE_UNKNOWN;
        }
    }

    // games247 controller mapping names -> RetroPad buttons. games247's "a" is the bottom face
    // button, which is the RetroPad's B (SNES layout).
    int retroPadButton(const std::string& name)
    {
        if (name == "a") return RETRO_DEVICE_ID_JOYPAD_B;
        if (name == "b") return RETRO_DEVICE_ID_JOYPAD_A;
        if (name == "x") return RETRO_DEVICE_ID_JOYPAD_Y;
        if (name == "y") return RETRO_DEVICE_ID_JOYPAD_X;
        if (name == "back") return RETRO_DEVICE_ID_JOYPAD_SELECT;
        if (name == "start") return RETRO_DEVICE_ID_JOYPAD_START;
        if (name == "leftshoulder") return RETRO_DEVICE_ID_JOYPAD_L;
        if (name == "rightshoulder") return RETRO_DEVICE_ID_JOYPAD_R;
        if (name == "lefttrigger") return RETRO_DEVICE_ID_JOYPAD_L2;
        if (name == "righttrigger") return RETRO_DEVICE_ID_JOYPAD_R2;
        if (name == "leftthumbstickclick") return RETRO_DEVICE_ID_JOYPAD_L3;
        if (name == "rightthumbstickclick") return RETRO_DEVICE_ID_JOYPAD_R3;
        if (name == "up" || name == "leftanalogup") return RETRO_DEVICE_ID_JOYPAD_UP;
        if (name == "down" || name == "leftanalogdown") return RETRO_DEVICE_ID_JOYPAD_DOWN;
        if (name == "left" || name == "leftanalogleft") return RETRO_DEVICE_ID_JOYPAD_LEFT;
        if (name == "right" || name == "leftanalogright") return RETRO_DEVICE_ID_JOYPAD_RIGHT;
        return -1;
    }

    // Keyboard -> RetroPad, using RetroArch's default keyboard layout.
    template <typename KeyDown> uint16_t keyboardPadState(KeyDown keyDown)
    {
        uint16_t state {0};
        auto set = [&](SDL_Scancode scancode, int button) {
            if (keyDown(scancode))
                state |= static_cast<uint16_t>(1 << button);
        };
        set(SDL_SCANCODE_UP, RETRO_DEVICE_ID_JOYPAD_UP);
        set(SDL_SCANCODE_DOWN, RETRO_DEVICE_ID_JOYPAD_DOWN);
        set(SDL_SCANCODE_LEFT, RETRO_DEVICE_ID_JOYPAD_LEFT);
        set(SDL_SCANCODE_RIGHT, RETRO_DEVICE_ID_JOYPAD_RIGHT);
        set(SDL_SCANCODE_X, RETRO_DEVICE_ID_JOYPAD_A);
        set(SDL_SCANCODE_Z, RETRO_DEVICE_ID_JOYPAD_B);
        set(SDL_SCANCODE_S, RETRO_DEVICE_ID_JOYPAD_X);
        set(SDL_SCANCODE_A, RETRO_DEVICE_ID_JOYPAD_Y);
        set(SDL_SCANCODE_Q, RETRO_DEVICE_ID_JOYPAD_L);
        set(SDL_SCANCODE_W, RETRO_DEVICE_ID_JOYPAD_R);
        set(SDL_SCANCODE_RETURN, RETRO_DEVICE_ID_JOYPAD_START);
        set(SDL_SCANCODE_RSHIFT, RETRO_DEVICE_ID_JOYPAD_SELECT);
        return state;
    }

    uint16_t currentKeyModifiers()
    {
        const SDL_Keymod mod {SDL_GetModState()};
        uint16_t result {0};
        if (mod & KMOD_SHIFT)
            result |= RETROKMOD_SHIFT;
        if (mod & KMOD_CTRL)
            result |= RETROKMOD_CTRL;
        if (mod & KMOD_ALT)
            result |= RETROKMOD_ALT;
        if (mod & KMOD_GUI)
            result |= RETROKMOD_META;
        return result;
    }

    // The file names in a zip file, read from its central directory. Empty if it isn't a zip
    // file or can't be read.
    std::vector<std::string> zipFileNames(const std::string& path)
    {
        std::vector<std::string> names;
        std::ifstream file {path, std::ios::binary};
        if (!file)
            return names;
        file.seekg(0, std::ios::end);
        const std::streamoff fileSize {file.tellg()};
        // The end record is 22 bytes plus a comment of up to 65535 bytes.
        const std::streamoff tailSize {std::min<std::streamoff>(fileSize, 22 + 65535)};
        if (tailSize < 22)
            return names;
        std::vector<unsigned char> tail(static_cast<size_t>(tailSize));
        file.seekg(fileSize - tailSize);
        file.read(reinterpret_cast<char*>(tail.data()), tailSize);
        if (!file)
            return names;

        auto read16 = [](const unsigned char* p) { return static_cast<uint32_t>(p[0] | p[1] << 8); };
        auto read32 = [](const unsigned char* p) {
            return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 |
                   static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[3]) << 24;
        };

        for (std::streamoff i {tailSize - 22}; i >= 0; --i) {
            const unsigned char* end {&tail[static_cast<size_t>(i)]};
            if (read32(end) != 0x06054b50)
                continue;
            const uint32_t count {read16(end + 10)};
            const uint32_t offset {read32(end + 16)};
            file.clear();
            file.seekg(offset);
            for (uint32_t entry {0}; entry < count && entry < 10000; ++entry) {
                unsigned char header[46];
                if (!file.read(reinterpret_cast<char*>(header), sizeof(header)) ||
                    read32(header) != 0x02014b50)
                    break;
                std::string name(read16(header + 28), '\0');
                if (!file.read(name.data(), static_cast<std::streamsize>(name.size())))
                    break;
                names.emplace_back(name);
                file.seekg(read16(header + 30) + read16(header + 32), std::ios::cur);
            }
            break;
        }
        return names;
    }

    // True if the game's extension is one of these, or it's a zip holding such a file.
    // The parts of a file's path on the FTP server: the bios folder, then the file's path
    // inside it ("xemu/mcpx_1.0.bin" gives the xemu folder and the file).
    std::vector<std::string> serverPath(const std::string& biosFolder, const std::string& file)
    {
        std::vector<std::string> parts {biosFolder.empty() ? std::string {"bios"} : biosFolder};
        for (const std::string& part : Utils::String::delimitedStringToVector(file, "/")) {
            if (!part.empty())
                parts.emplace_back(part);
        }
        return parts;
    }

    bool hasExtension(const std::string& path, const std::vector<std::string>& extensions)
    {
        auto matches = [&extensions](const std::string& fileName) {
            const std::string extension {
                Utils::String::toLower(Utils::FileSystem::getExtension(fileName))};
            return extension.size() > 1 &&
                   std::find(extensions.cbegin(), extensions.cend(), extension.substr(1)) !=
                       extensions.cend();
        };
        if (matches(path))
            return true;
        if (Utils::String::toLower(Utils::FileSystem::getExtension(path)) != ".zip")
            return false;
        const std::vector<std::string> names {zipFileNames(path)};
        return std::any_of(names.cbegin(), names.cend(), matches);
    }
} // namespace

bool GuiLibretroPlayer::launch(const std::string& corePath,
                               const std::string& romPath,
                               FileData* game,
                               std::string& error,
                               const std::string& contentArgument)
{
    GuiLibretroPlayer* player {new GuiLibretroPlayer()};
    player->mGame = game;
    // BBC Micro .fsd discs go to MAME as a copy it can load safely (see FsdDisc.h).
    player->mCore->setContentArgument(player->addBiosRomPath(
        Utils::String::toLower(contentArgument).rfind("bbc", 0) == 0 ?
            FsdDisc::safeContentArgument(contentArgument) :
            contentArgument));
    {
        const std::string argument {Utils::String::toLower(contentArgument)};
        if (argument.rfind("bbc", 0) == 0 && argument.find("-flop1") != std::string::npos &&
            argument.find("-autoboot_command") == std::string::npos)
            player->mBootShiftFrames = 101;
        if (argument.find("-analogue acornjoy") != std::string::npos) {
            player->mDpadAsStick = true;
            // The core also steers analogue sticks with the light gun, which rests in the
            // bottom right corner, so the joystick would be held there.
            player->mCore->setOptionOverride("mame_lightgun_mode", "none");
        }
    }
    player->mPendingCorePath = corePath;
    player->mPendingRomPath = romPath;

    // A choice to make before the game starts, such as the tape loading speed.
    const std::map<std::string, std::string> options {LibretroCore::readOptionFiles(corePath)};
    auto option = [&options](const std::string& key) {
        const auto it = options.find(key);
        return it == options.end() ? std::string {} : it->second;
    };
    for (const std::string prefix : {"games247_machine_choice", "games247_load_choice"}) {
        LoadChoice choice;
        choice.option = option(prefix + "_option");
        choice.values = Utils::String::delimitedStringToVector(option(prefix + "_values"), "|");
        choice.labels = Utils::String::delimitedStringToVector(option(prefix + "_labels"), "|");
        choice.title = option(prefix + "_title");
        const std::vector<std::string> extensions {Utils::String::delimitedStringToVector(
            Utils::String::toLower(option(prefix + "_extensions")), "|")};
        if (!choice.option.empty() && choice.values.size() >= 2 &&
            choice.labels.size() == choice.values.size() &&
            (extensions.empty() || hasExtension(romPath, extensions)))
            player->mLoadChoices.emplace_back(choice);
    }

    if (AmigaKickstart::isAmigaCore(corePath))
        player->mSystemRom = SystemRom::AMIGA_KICKSTART;
    else if (AtariTos::isAtariCore(corePath))
        player->mSystemRom = SystemRom::ATARI_TOS;
    else if (XboxBios::isXboxCore(corePath))
        player->mSystemRom = SystemRom::XBOX_BIOS;
    else if (PsxBios::isPsxCore(corePath))
        player->mSystemRom = SystemRom::PSX_BIOS;
    else if (Ps2Bios::isPs2Core(corePath))
        player->mSystemRom = SystemRom::PS2_BIOS;
    else if (SaturnBios::isSaturnCore(corePath))
        player->mSystemRom = SystemRom::SATURN_BIOS;
    else if (MegaCdBios::isMegaCdGame(corePath, romPath))
        player->mSystemRom = SystemRom::MEGACD_BIOS;
    else if (Ps3Firmware::isPs3Core(corePath))
        player->mSystemRom = SystemRom::PS3_FIRMWARE;
    else if (NeoGeoBios::isGeolithCore(corePath))
        player->mSystemRom = SystemRom::NEOGEO_BIOS;
    player->mSystemRomPending = player->mSystemRom != SystemRom::NONE;
    player->mSwitchFolder = SwitchFiles::folderFor(corePath);
#if !defined(__APPLE__)
    // LRPS2's OpenGL renderer leaves out 2D graphics (sprites, menus, HUDs) on some drivers,
    // AMD's especially, so it gets Vulkan when the computer has it, like RetroArch's default.
    if (player->mSystemRom == SystemRom::PS2_BIOS)
        player->mCore->setPreferVulkan(true);
#endif
    player->mAmigaModel = option("puae_model");
    player->mNeoGeoType = option("geolith_system_type");
    player->mNeoGeoCdType = option("geolith_cd_system_type");
#if defined(__APPLE__)
    // macOS only has OpenGL 4.1 and RPCS3's OpenGL renderer needs 4.5.
    if (player->mSystemRom == SystemRom::PS3_FIRMWARE)
        player->mCore->setOptionOverride("rpcs3_renderer", "vulkan");
#endif

    // Without a panel to show, the game starts straight away, so a core that can't run it
    // can still fall back to RetroArch.
    if (!player->nextPreStartStep()) {
        // A missing system ROM isn't something RetroArch could fix, so the player opens and
        // says what's wrong (see update()) rather than falling back to it.
        if (player->mPreStartError.empty()) {
            if (player->start(corePath, romPath, error)) {
                player->beginCloudSaves();
            }
            else if (!player->startSetDownload()) {
                delete player;
                return false;
            }
        }
    }
    ViewController::getInstance()->stopViewVideos();
    Window::getInstance()->setFullscreenGui(true);
    Window::getInstance()->pushGui(player);
    player->mShown = true;
    Utils::Platform::setGamePriority(true);
    return true;
}

std::string GuiLibretroPlayer::addBiosRomPath(const std::string& contentArgument)
{
    const std::string option {"-rompath \""};
    const size_t start {contentArgument.find(option)};
    if (start == std::string::npos)
        return contentArgument;
    const size_t end {contentArgument.find('"', start + option.size())};
    if (end == std::string::npos)
        return contentArgument;
    mSetsInBiosFolder = true;
    std::string argument {contentArgument};
    argument.insert(end, ";" + Utils::FileSystem::getPreferredPath(biosDirectory()));
    return argument;
}

std::string GuiLibretroPlayer::biosDirectory()
{
    // Reuse RetroArch's BIOS folder when it exists, so BIOS files only need to be set up once.
    std::string directory {Utils::FileSystem::getHomePath() +
                           "/Library/Application Support/RetroArch/system"};
    if (!Utils::FileSystem::isDirectory(directory)) {
        directory = Utils::FileSystem::getAppDataDirectory() + "/bios";
        Utils::FileSystem::createDirectory(directory);
    }
    return directory;
}

bool GuiLibretroPlayer::nextPreStartStep()
{
    // System files the core needs from the libretro build server, such as Dolphin's Sys
    // folder for GameCube and Wii games. Without them Dolphin runs with missing fonts and
    // settings, which can crash some games.
    if (!mSystemFilesChecked) {
        mSystemFilesChecked = true;
        const CoreManager::SystemFiles files {CoreManager::systemFilesFor(
            Utils::FileSystem::getStem(mPendingCorePath))};
        if (!files.zip.empty() &&
            !Utils::FileSystem::exists(biosDirectory() + "/" + files.marker)) {
            const std::string url {CoreManager::systemFilesURL(files.zip)};
            LOG(LogInfo) << "GuiLibretroPlayer: " << files.marker << " isn't in "
                         << biosDirectory() << ", downloading " << url;
            mSystemFilesZip = files.zip;
            mHddRequest = std::make_unique<HttpReq>(url, false);
            showPanel(PreStart::HDD_DOWNLOAD, _("CORE SYSTEM FILES"), {_("DOWNLOADING...")});
            return true;
        }
    }

    if (!mLoadChoices.empty()) {
        mLoadChoice = mLoadChoices.front();
        mLoadChoices.erase(mLoadChoices.begin());
        const std::string title {mLoadChoice.title.empty() ? _("LOADING") : mLoadChoice.title};
        showPanel(PreStart::LOAD_CHOICE, title, mLoadChoice.labels);
        LOG(LogInfo) << "GuiLibretroPlayer: asking for " << mLoadChoice.option
                     << " before starting";
        return true;
    }

    if (mSystemRomPending) {
        mSystemRomPending = false;
        const std::vector<std::string> missing {missingSystemRoms()};
        if (missing.empty()) {
            LOG(LogInfo) << "GuiLibretroPlayer: " << systemRomName() << " found";
        }
        else {
            LOG(LogWarning) << "GuiLibretroPlayer: " << systemRomName() << " "
                            << Utils::String::vectorToDelimitedString(missing, ", ")
                            << " isn't in " << biosDirectory();
            if (!FtpStorage::isEnabled())
                return noSystemRom(missing);
            startFtpCheck(missing);
            return true;
        }
    }

    // The Switch cores' keys and firmware from the FTP storage's bios folder.
    if (!mSwitchFolder.empty() && !mSwitchSynced && FtpStorage::isEnabled()) {
        mSwitchSynced = true;
        startSwitchSync();
        return true;
    }

    // RPCS3 installs the PS3 system software the first time it starts, which takes a minute
    // or two with nothing on the screen, so this says what's happening meanwhile.
    if (mSystemRom == SystemRom::PS3_FIRMWARE && !mFirmwareInstallShown &&
        Ps3Firmware::needsInstall(biosDirectory())) {
        mFirmwareInstallShown = true;
        mFirmwareInstallFrames = 0;
        LOG(LogInfo) << "GuiLibretroPlayer: the core will install "
                     << Ps3Firmware::findPup(biosDirectory());
        showPanel(PreStart::FIRMWARE_INSTALL, _("INSTALLING FIRMWARE"),
                  {_("THIS TAKES A MINUTE OR TWO")});
        return true;
    }
    return false;
}

void GuiLibretroPlayer::startFtpCheck(const std::vector<std::string>& missing)
{
    mMissingRoms = missing;
    mFtpFiles.clear();
    mFtpBiosFolder.clear();
    mDownloadError.clear();
    mDownloadDone = false;
    mDownloadCancel = false;
    showPanel(PreStart::FTP_CHECK, "MISSING " + systemRomName(),
              {_("CHECKING FTP STORAGE...")});
    mDownloadThread = std::thread([this]() {
        std::string error;
        if (!FtpStorage::listBiosFolder(FtpStorage::accountFromSettings(), mFtpFiles,
                                        mFtpBiosFolder, error, &mDownloadCancel))
            mDownloadError = error;
        mDownloadDone = true;
    });
}

void GuiLibretroPlayer::finishFtpCheck()
{
    if (mDownloadThread.joinable())
        mDownloadThread.join();
    if (!mDownloadError.empty() && mDownloadError != "cancelled") {
        LOG(LogWarning) << "GuiLibretroPlayer: couldn't check the FTP storage's bios folder: "
                        << mDownloadError;
        Window::getInstance()->queueInfoPopup(
            Utils::String::format(_("COULDN'T CHECK THE FTP STORAGE: %s"),
                                  Utils::String::toUpper(mDownloadError).c_str()),
            5000);
    }
    mDownloadError.clear();

    const std::string bios {biosDirectory()};
    mRomDownloads = mSystemRom == SystemRom::AMIGA_KICKSTART ?
                        AmigaKickstart::ftpCandidates(bios, mFtpFiles) :
                    mSystemRom == SystemRom::XBOX_BIOS ? XboxBios::ftpCandidates(bios, mFtpFiles) :
                    mSystemRom == SystemRom::PSX_BIOS  ? PsxBios::ftpCandidates(bios, mFtpFiles) :
                    mSystemRom == SystemRom::PS2_BIOS  ? Ps2Bios::ftpCandidates(bios, mFtpFiles) :
                    mSystemRom == SystemRom::SATURN_BIOS ?
                                                         SaturnBios::ftpCandidates(bios, mFtpFiles) :
                    mSystemRom == SystemRom::MEGACD_BIOS ?
                                                         MegaCdBios::ftpCandidates(bios, mFtpFiles) :
                    mSystemRom == SystemRom::PS3_FIRMWARE ?
                                                         Ps3Firmware::ftpCandidates(bios, mFtpFiles) :
                    mSystemRom == SystemRom::NEOGEO_BIOS ?
                                                         NeoGeoBios::ftpCandidates(bios, mFtpFiles) :
                                                         AtariTos::ftpCandidates(bios, mFtpFiles);
    if (mRomDownloads.empty()) {
        LOG(LogInfo) << "GuiLibretroPlayer: no " << systemRomName()
                     << " files among the " << mFtpFiles.size()
                     << " file(s) in the FTP storage's bios folder: "
                     << Utils::String::vectorToDelimitedString(mFtpFiles, ", ");
        mPreStart = PreStart::NONE;
        if (noSystemRom(mMissingRoms))
            return;
        continuePreStart();
        return;
    }
    LOG(LogInfo) << "GuiLibretroPlayer: found "
                 << Utils::String::vectorToDelimitedString(mRomDownloads, ", ")
                 << " in the FTP storage's bios folder";
    showPanel(PreStart::ROM_OFFER, "MISSING " + systemRomName(),
              {_("DOWNLOAD FROM FTP STORAGE"),
               mSystemRom == SystemRom::AMIGA_KICKSTART ? _("START WITH AROS") :
               mSystemRom == SystemRom::PSX_BIOS        ? _("START WITH OPENBIOS") :
                                                          _("CANCEL")});
}

void GuiLibretroPlayer::continuePreStart()
{
    mPreStart = PreStart::NONE;
    // With mPreStartError set, update() says why and closes the player.
    if (!nextPreStartStep() && mPreStartError.empty())
        startPending();
}

void GuiLibretroPlayer::startPending()
{
    mPreStart = PreStart::NONE;
    std::string error;
    if (!start(mPendingCorePath, mPendingRomPath, error)) {
        if (startSetDownload())
            return;
        LOG(LogError) << "GuiLibretroPlayer: couldn't start the game: " << error;
        Window::getInstance()->queueInfoPopup(
            Utils::String::format(_("COULDN'T START THE GAME: %s"),
                                  Utils::String::toUpper(error).c_str()),
            6000);
        mCloseRequested = true;
        return;
    }
    // The button that made the last choice mustn't reach the game.
    releaseAllInput();
    beginCloudSaves();
}

void GuiLibretroPlayer::beginCloudSaves()
{
    if (!CloudSaves::isEnabled() || mGame == nullptr || mGame->getSystem() == nullptr)
        return;
    // The system's folder name, as used for its games on the FTP server.
    mCloudSystem =
        Utils::FileSystem::getFileName(mGame->getSystem()->getSystemEnvData()->mStartPath);
    if (mCloudSystem.empty())
        return;
    mCloudDone = false;
    mCloudCancel = false;
    mCloudThread = std::thread([this] {
        mCloudOk = CloudSaves::check(mCloudSystem, mRomPath, mStatePath, mCloudResult,
                                     mCloudError, mCloudCancel);
        mCloudDone = true;
    });
    showPanel(PreStart::CLOUD_CHECK, _("CLOUD SAVES"), {_("CHECKING...")});
}

void GuiLibretroPlayer::finishCloudStep()
{
    if (mCloudThread.joinable())
        mCloudThread.join();
    Window* window {Window::getInstance()};

    if (mPreStart == PreStart::CLOUD_CHECK) {
        if (!mCloudOk) {
            if (mCloudError != "cancelled") {
                LOG(LogWarning) << "GuiLibretroPlayer: couldn't check cloud saves: "
                                << mCloudError;
                window->queueInfoPopup(
                    Utils::String::format(_("CLOUD SAVES: %s"),
                                          Utils::String::toUpper(mCloudError).c_str()),
                    4000);
            }
            runGame();
            return;
        }
        mCloudUpload = true;
        if (!mCloudResult.downloadedSaveRAM.empty()) {
            if (mCore->replaceSaveRAM(mCloudResult.downloadedSaveRAM))
                window->queueInfoPopup(_("GAME SAVE LOADED FROM THE CLOUD"), 3000);
            Utils::FileSystem::removeFile(mCloudResult.downloadedSaveRAM);
        }
        if (mCloudResult.hasState && mCanSaveStates) {
            showPanel(PreStart::CLOUD_CHOICE, _("CLOUD SAVE"),
                      {_("RESUME FROM CLOUD SAVE"), _("START NEW GAME")});
            return;
        }
        runGame();
        return;
    }

    // PreStart::CLOUD_DOWNLOAD
    if (!mCloudOk) {
        LOG(LogWarning) << "GuiLibretroPlayer: couldn't download the cloud save: " << mCloudError;
        window->queueInfoPopup(
            Utils::String::format(_("COULDN'T DOWNLOAD THE CLOUD SAVE: %s"),
                                  Utils::String::toUpper(mCloudError).c_str()),
            5000);
        // Don't let this computer's older save replace the one on the server.
        mCloudUpload = false;
        runGame();
        return;
    }
    resumeFromCloudState();
}

void GuiLibretroPlayer::resumeFromCloudState()
{
    if (mCore->loadState(mStatePath)) {
        LOG(LogInfo) << "GuiLibretroPlayer: resumed from the cloud save";
        Window::getInstance()->queueInfoPopup(_("RESUMED FROM CLOUD SAVE"), 2500);
    }
    else {
        Window::getInstance()->queueInfoPopup(_("COULDN'T LOAD THE CLOUD SAVE"), 4000);
    }
    runGame();
}

void GuiLibretroPlayer::runGame()
{
    mPreStart = PreStart::NONE;
    releaseAllInput();
    // No catching up on the time spent in the panel.
    mLastTime = SDL_GetPerformanceCounter();
    mTimeAccumulator = 1.0 / mCore->getFPS();
}

void GuiLibretroPlayer::showPanel(PreStart step,
                                  const std::string& title,
                                  const std::vector<std::string>& labels)
{
    std::vector<std::string> upperLabels;
    for (const std::string& label : labels)
        upperLabels.emplace_back(Utils::String::toUpper(label));
    buildPanel(Utils::String::toUpper(title), upperLabels, mChoiceTitle, mChoiceItems);
    mChoiceSelection = 0;
    mPreStart = step;
}

std::string GuiLibretroPlayer::systemRomName() const
{
    return mSystemRom == SystemRom::AMIGA_KICKSTART ? "KICKSTART" :
           mSystemRom == SystemRom::XBOX_BIOS       ? "XBOX BIOS" :
           mSystemRom == SystemRom::PSX_BIOS        ? "PS1 BIOS" :
           mSystemRom == SystemRom::PS2_BIOS        ? "PS2 BIOS" :
           mSystemRom == SystemRom::SATURN_BIOS     ? "SATURN BIOS" :
           mSystemRom == SystemRom::MEGACD_BIOS     ? "MEGA-CD BIOS" :
           mSystemRom == SystemRom::PS3_FIRMWARE    ? "PS3 FIRMWARE" :
           mSystemRom == SystemRom::NEOGEO_BIOS     ? "NEO GEO BIOS" :
                                                      "TOS";
}

std::vector<std::string> GuiLibretroPlayer::missingSystemRoms() const
{
    const std::string bios {biosDirectory()};
    if (mSystemRom == SystemRom::AMIGA_KICKSTART) {
        AmigaKickstart::identifyRoms(bios);
        return AmigaKickstart::missingFiles(bios,
                                            AmigaKickstart::modelFor(mPendingRomPath, mAmigaModel));
    }
    if (mSystemRom == SystemRom::XBOX_BIOS) {
        XboxBios::identifyRoms(bios);
        return XboxBios::missingFiles(bios);
    }
    if (mSystemRom == SystemRom::PSX_BIOS) {
        PsxBios::identifyRoms(bios);
        return PsxBios::missingFiles(bios, mPendingRomPath);
    }
    if (mSystemRom == SystemRom::PS2_BIOS) {
        Ps2Bios::identifyRoms(bios);
        return Ps2Bios::missingFiles(bios);
    }
    if (mSystemRom == SystemRom::PS3_FIRMWARE)
        return Ps3Firmware::missingFiles(bios);
    if (mSystemRom == SystemRom::SATURN_BIOS) {
        SaturnBios::identifyRoms(bios);
        return SaturnBios::missingFiles(bios, mPendingRomPath);
    }
    if (mSystemRom == SystemRom::MEGACD_BIOS) {
        MegaCdBios::identifyRoms(bios);
        return MegaCdBios::missingFiles(bios, mPendingRomPath);
    }
    if (mSystemRom == SystemRom::NEOGEO_BIOS) {
        NeoGeoBios::identifyRoms(bios, mPendingRomPath);
        return NeoGeoBios::missingFiles(bios, mPendingRomPath, mNeoGeoType, mNeoGeoCdType);
    }
    AtariTos::identifyRoms(bios);
    return AtariTos::missingFiles(bios);
}

bool GuiLibretroPlayer::noSystemRom(const std::vector<std::string>& missing)
{
    if (mSystemRom == SystemRom::AMIGA_KICKSTART) {
        // The core has a free Kickstart replacement, which runs many games.
        mCore->setOptionOverride("puae_kickstart", "aros");
        Window::getInstance()->queueInfoPopup(
            Utils::String::format(_("NO KICKSTART %s, USING AROS (SOME GAMES NEED THE REAL ONE). "
                                    "ADD IT TO %s"),
                                  Utils::String::vectorToDelimitedString(missing, ", ").c_str(),
                                  biosDirectory().c_str()),
            10000);
        return false;
    }
    if (mSystemRom == SystemRom::PSX_BIOS) {
        // Beetle PSX has the free OpenBIOS built in, which runs many games.
        Window::getInstance()->queueInfoPopup(
            Utils::String::format(_("NO PLAYSTATION BIOS (%s), USING OPENBIOS (SOME GAMES NEED THE "
                                    "REAL ONE). ADD IT TO %s"),
                                  Utils::String::vectorToDelimitedString(missing, " OR ").c_str(),
                                  biosDirectory().c_str()),
            10000);
        return false;
    }
    if (mSystemRom == SystemRom::PS2_BIOS) {
        // LRPS2 has no BIOS of its own to fall back on.
        mPreStartError = Utils::String::format(
            _("the PlayStation 2 needs a BIOS from your own console: put it in %s or in a bios "
              "folder on the FTP storage"),
            biosDirectory().c_str());
        return false;
    }
    if (mSystemRom == SystemRom::SATURN_BIOS) {
        // Beetle Saturn has no BIOS of its own to fall back on.
        mPreStartError = Utils::String::format(
            _("the Saturn needs its BIOS (%s): put it in %s or in a bios folder on the FTP "
              "storage"),
            Utils::String::vectorToDelimitedString(missing, " or ").c_str(),
            biosDirectory().c_str());
        return false;
    }
    if (mSystemRom == SystemRom::MEGACD_BIOS) {
        // The cores have no BIOS of their own to fall back on.
        mPreStartError = Utils::String::format(
            _("Mega-CD games need the Mega-CD BIOS (%s): put it in %s or in a bios folder on "
              "the FTP storage"),
            Utils::String::vectorToDelimitedString(missing, " or ").c_str(),
            biosDirectory().c_str());
        return false;
    }
    if (mSystemRom == SystemRom::NEOGEO_BIOS) {
        // Geolith has no BIOS of its own to fall back on.
        mPreStartError = Utils::String::format(
            _("Geolith needs the Neo Geo BIOS (%s): put it in %s or in a bios folder on the FTP "
              "storage, or play the game with FinalBurn Neo"),
            Utils::String::vectorToDelimitedString(missing, " or ").c_str(),
            biosDirectory().c_str());
        return false;
    }
    if (mSystemRom == SystemRom::PS3_FIRMWARE) {
        // Sony gives the system software away, so it can be downloaded from them.
        showPanel(PreStart::FIRMWARE_OFFER, _("PS3 FIRMWARE"),
                  {_("DOWNLOAD FROM SONY (200 MB)"), _("CANCEL")});
        return true;
    }
    if (mSystemRom == SystemRom::XBOX_BIOS) {
        // A blank hard disk image is free to download; the boot ROM and BIOS aren't.
        if (missing.size() == 1 && missing.front() == XboxBios::HDD_FILE) {
            LOG(LogInfo) << "GuiLibretroPlayer: downloading the blank Xbox hard disk image "
                         << XboxBios::HDD_IMAGE_URL;
            mHddRequest = std::make_unique<HttpReq>(XboxBios::HDD_IMAGE_URL, false);
            showPanel(PreStart::HDD_DOWNLOAD, _("XBOX HARD DISK"), {_("DOWNLOADING...")});
            return true;
        }
        std::vector<std::string> roms;
        for (const std::string& file : missing) {
            if (file != XboxBios::HDD_FILE)
                roms.emplace_back(file);
        }
        mPreStartError = Utils::String::format(
            _("the Xbox needs %s from your own Xbox: put them in %s or in a bios folder on the "
              "FTP storage"),
            Utils::String::vectorToDelimitedString(roms, " and ").c_str(),
            XboxBios::xemuDirectory(biosDirectory()).c_str());
        return false;
    }
    // Hatari can't start without a TOS.
    mPreStartError = Utils::String::format(
        _("the Atari ST needs a TOS ROM: put tos.img in %s or in a bios folder on the FTP "
          "storage"),
        biosDirectory().c_str());
    return false;
}

void GuiLibretroPlayer::finishHddDownload()
{
    const HttpReq::Status status {mHddRequest->status()};
    if (!mSystemFilesZip.empty()) {
        // The core's system files. If they can't be had, the game is started anyway: most
        // run without them.
        const std::string zip {mSystemFilesZip};
        mSystemFilesZip.clear();
        if (status != HttpReq::REQ_SUCCESS) {
            LOG(LogWarning) << "GuiLibretroPlayer: couldn't download " << zip << ": "
                            << mHddRequest->getErrorMsg() << ", starting without it";
            mHddRequest.reset();
            continuePreStart();
            return;
        }
        Utils::FileSystem::createDirectory(biosDirectory());
        const std::string zipPath {biosDirectory() + "/" + zip};
        {
            const std::string content {mHddRequest->getContent()};
#if defined(_WIN64)
            std::ofstream file {Utils::String::stringToWideString(zipPath).c_str(),
                                std::ios::binary | std::ios::trunc};
#else
            std::ofstream file {zipPath, std::ios::binary | std::ios::trunc};
#endif
            file.write(content.data(), static_cast<std::streamsize>(content.size()));
        }
        mHddRequest.reset();
        const int result {CoreManager::extractArchive(zipPath, biosDirectory())};
        Utils::FileSystem::removeFile(zipPath);
        if (result != 0) {
            LOG(LogWarning) << "GuiLibretroPlayer: couldn't unpack " << zip
                            << ", starting without it";
        }
        else {
            LOG(LogInfo) << "GuiLibretroPlayer: " << zip << " installed in " << biosDirectory();
            Window::getInstance()->queueInfoPopup(_("CORE SYSTEM FILES DOWNLOADED"), 4000);
        }
        continuePreStart();
        return;
    }
    if (status != HttpReq::REQ_SUCCESS) {
        mPreStartError = Utils::String::format(
            _("couldn't download the Xbox hard disk image: %s"),
            mHddRequest->getErrorMsg().c_str());
        mHddRequest.reset();
        mPreStart = PreStart::NONE;
        return;
    }
    const std::string xemu {XboxBios::xemuDirectory(biosDirectory())};
    const std::string zipPath {xemu + "/xbox_hdd.qcow2.zip"};
    {
        const std::string content {mHddRequest->getContent()};
#if defined(_WIN64)
        std::ofstream file {Utils::String::stringToWideString(zipPath).c_str(),
                            std::ios::binary | std::ios::trunc};
#else
        std::ofstream file {zipPath, std::ios::binary | std::ios::trunc};
#endif
        file.write(content.data(), static_cast<std::streamsize>(content.size()));
    }
    mHddRequest.reset();
    const int result {CoreManager::extractArchive(zipPath, xemu)};
    Utils::FileSystem::removeFile(zipPath);
    if (result != 0 || !XboxBios::missingFiles(biosDirectory()).empty()) {
        mPreStartError = _("couldn't unpack the Xbox hard disk image");
        mPreStart = PreStart::NONE;
        return;
    }
    LOG(LogInfo) << "GuiLibretroPlayer: blank Xbox hard disk image installed in " << xemu;
    Window::getInstance()->queueInfoPopup(_("BLANK XBOX HARD DISK IMAGE DOWNLOADED"), 4000);
    continuePreStart();
}

void GuiLibretroPlayer::startFirmwareDownload()
{
    showPanel(PreStart::FIRMWARE_DOWNLOAD, _("DOWNLOADING FIRMWARE"),
              {_("CONNECTING...")});
    mDownloadDone = false;
    mDownloadCancel = false;
    mDownloadError.clear();
    mFirmwareDownloaded = 0;
    mFirmwareTotal = 0;
    const std::string bios {biosDirectory()};
    LOG(LogInfo) << "GuiLibretroPlayer: downloading the PS3 system software from Sony";
    mDownloadThread = std::thread([this, bios]() {
        std::string error;
        if (!Ps3Firmware::downloadFromSony(bios, mFirmwareDownloaded, mFirmwareTotal,
                                           mDownloadCancel, error))
            mDownloadError = error;
        mDownloadDone = true;
    });
}

void GuiLibretroPlayer::finishFirmwareDownload()
{
    if (mDownloadThread.joinable())
        mDownloadThread.join();
    mPreStart = PreStart::NONE;
    if (mDownloadCancel) {
        LOG(LogInfo) << "GuiLibretroPlayer: PS3 system software download cancelled, game not "
                        "started";
        mCloseRequested = true;
        return;
    }
    if (!mDownloadError.empty()) {
        mPreStartError = Utils::String::format(
            _("couldn't download the PS3 system software: %s"), mDownloadError.c_str());
        return;
    }
    Window::getInstance()->queueInfoPopup(_("PS3 FIRMWARE DOWNLOADED"), 4000);
    continuePreStart();
}

void GuiLibretroPlayer::startRomDownload()
{
    showPanel(PreStart::DOWNLOADING, "DOWNLOADING " + systemRomName(), {""});
    mShownDownloadIndex = -1;
    mDownloadDone = false;
    mDownloadCancel = false;
    mDownloadIndex = 0;
    mDownloadError.clear();
    const std::string bios {biosDirectory()};
    mDownloadThread = std::thread([this, bios]() {
        const FtpStorage::Account account {FtpStorage::accountFromSettings()};
        for (size_t i {0}; i < mRomDownloads.size() && !mDownloadCancel; ++i) {
            mDownloadIndex = static_cast<int>(i);
            const std::string& file {mRomDownloads[i]};
            // Files in a folder inside the server's bios folder (such as xemu) are saved
            // straight in the local bios folder; the system's ROM check finds them there.
            const std::string localPath {bios + "/" + Utils::FileSystem::getFileName(file)};
            const std::string partPath {localPath + ".part"};
            std::string error;
            const bool succeeded {FtpStorage::download(
                account,
                FtpStorage::buildURL(account, serverPath(mFtpBiosFolder, file), false), partPath,
                [this](long long, long long) { return !mDownloadCancel; }, error)};
            // renameFile() returns true when it fails.
            if (!succeeded || Utils::FileSystem::renameFile(partPath, localPath, true)) {
                Utils::FileSystem::removeFile(partPath);
                if (mDownloadError.empty())
                    mDownloadError = file + ": " + (succeeded ? "couldn't save it" : error);
            }
        }
        mDownloadDone = true;
    });
}

void GuiLibretroPlayer::startSwitchSync()
{
    LOG(LogInfo) << "GuiLibretroPlayer: checking the FTP storage's bios/" << mSwitchFolder
                 << " folder for keys and firmware";
    showPanel(PreStart::SWITCH_SYNC, _("SWITCH KEYS AND FIRMWARE"),
              {_("CHECKING FTP STORAGE...")});
    mDownloadDone = false;
    mDownloadCancel = false;
    mDownloadError.clear();
    mSwitchDone = 0;
    mSwitchTotal = 0;
    mSwitchFile = 0;
    mSwitchFiles = 0;
    mDownloadThread = std::thread([this]() {
        const FtpStorage::Account account {FtpStorage::accountFromSettings()};
        std::vector<SwitchFiles::Download> downloads;
        std::string error;
        if (!SwitchFiles::plan(account, biosDirectory(), mSwitchFolder, downloads, error,
                               &mDownloadCancel)) {
            mDownloadError = error;
            mDownloadDone = true;
            return;
        }
        long long total {0};
        for (const SwitchFiles::Download& download : downloads)
            total += std::max(0LL, download.size);
        mSwitchTotal = total;
        mSwitchFiles = static_cast<int>(downloads.size());
        long long done {0};
        for (size_t i {0}; i < downloads.size() && !mDownloadCancel; ++i) {
            const SwitchFiles::Download& download {downloads[i]};
            mSwitchFile = static_cast<int>(i) + 1;
            const std::string partPath {download.localPath + ".part"};
            const long long before {done};
            const bool succeeded {FtpStorage::download(
                account, download.url, partPath,
                [this, before](long long downloaded, long long) {
                    mSwitchDone = before + downloaded;
                    return !mDownloadCancel;
                },
                error)};
            // renameFile() returns true when it fails.
            if (!succeeded || Utils::FileSystem::renameFile(partPath, download.localPath, true)) {
                Utils::FileSystem::removeFile(partPath);
                mDownloadError = download.name + ": " + (succeeded ? "couldn't save it" : error);
                break;
            }
            done += std::max(0LL, download.size);
            mSwitchDone = done;
        }
        if (!downloads.empty() && mDownloadError.empty() && !mDownloadCancel)
            LOG(LogInfo) << "GuiLibretroPlayer: downloaded " << downloads.size()
                         << " Switch key and firmware file(s) from FTP storage";
        mDownloadDone = true;
    });
}

void GuiLibretroPlayer::finishSwitchSync()
{
    if (mDownloadThread.joinable())
        mDownloadThread.join();
    if (mDownloadCancel) {
        LOG(LogInfo) << "GuiLibretroPlayer: download cancelled, game not started";
        mCloseRequested = true;
        return;
    }
    if (!mDownloadError.empty()) {
        // The files already on this computer may be enough, so the game still starts.
        LOG(LogWarning) << "GuiLibretroPlayer: couldn't copy the Switch keys and firmware "
                           "from FTP storage: "
                        << mDownloadError;
        Window::getInstance()->queueInfoPopup(
            Utils::String::format(_("COULDN'T DOWNLOAD THE SWITCH KEYS AND FIRMWARE: %s"),
                                  Utils::String::toUpper(mDownloadError).c_str()),
            6000);
        mDownloadError.clear();
    }
    continuePreStart();
}

bool GuiLibretroPlayer::startSetDownload()
{
    // Only once, so sets that still don't satisfy the core can't cause a loop.
    if (mSetsDownloaded || !FtpStorage::isEnabled() || mCore->getMissingSets().empty())
        return false;
    mSetsDownloaded = true;

    // The sets are looked for in the game's own folder, then the bios and mame folders (a
    // computer such as the BBC Micro needs MAME's set for the machine, bbcb.zip, which may be
    // with the arcade sets), locally and on the server. A computer's or console's set goes in
    // the bios folder, where it isn't listed as a game (see addBiosRomPath()). An arcade
    // game's go in its own folder, where MAME looks for them.
    const std::string romFolder {Utils::FileSystem::getParent(mPendingRomPath)};
    const std::string setFolder {mSetsInBiosFolder ? biosDirectory() : romFolder};
    const std::string folderName {Utils::FileSystem::getFileName(romFolder)};
    const std::string gameSet {
        Utils::String::toLower(Utils::FileSystem::getStem(mPendingRomPath))};
    std::vector<std::string> folders {folderName};
    for (const std::string other : {"bios", "mame"}) {
        if (Utils::String::toLower(folderName) != other)
            folders.emplace_back(other);
    }
    const std::vector<std::string> localFolders {
        biosDirectory(), Utils::FileSystem::getParent(romFolder) + "/mame"};

    mSetFiles.clear();
    mSetURLs.clear();
    mSetPaths.clear();
    std::vector<std::string> copied;
    for (const std::string& set : mCore->getMissingSets()) {
        const std::string name {Utils::String::toLower(set)};
        if (name == gameSet)
            continue;
        auto isSetFile = [&name](const std::string& file) {
            const std::string lower {Utils::String::toLower(file)};
            return lower == name + ".zip" || lower == name + ".7z";
        };
        // A copy on this computer first.
        bool found {false};
        for (const std::string& folder : localFolders) {
            if (found || !Utils::FileSystem::isDirectory(folder))
                continue;
            for (const std::string& path : Utils::FileSystem::getDirContent(folder)) {
                const std::string file {Utils::FileSystem::getFileName(path)};
                if (!isSetFile(file) || FtpStorage::getInstance().isRemoteGame(path))
                    continue;
                const std::string localPath {setFolder + "/" + file};
                found = true;
                // copyFile() returns true when it fails.
                if (!Utils::FileSystem::exists(localPath) &&
                    !Utils::FileSystem::copyFile(path, localPath, false))
                    copied.emplace_back(file);
                break;
            }
        }
        for (const std::string& folder : folders) {
            if (found)
                break;
            const std::vector<std::string>* serverFiles {
                FtpStorage::getInstance().getFiles(folder)};
            if (serverFiles == nullptr)
                continue;
            for (const std::string& path : *serverFiles) {
                const std::string file {Utils::FileSystem::getFileName(path)};
                if (!isSetFile(file))
                    continue;
                found = true;
                const std::string localPath {setFolder + "/" + file};
                if (!Utils::FileSystem::exists(localPath)) {
                    mSetFiles.emplace_back(file);
                    mSetURLs.emplace_back(FtpStorage::getInstance().getFileURL(folder, path));
                    mSetPaths.emplace_back(localPath);
                }
                break;
            }
        }
    }
    if (!copied.empty()) {
        LOG(LogInfo) << "GuiLibretroPlayer: copied "
                     << Utils::String::vectorToDelimitedString(copied, ", ") << " to " << setFolder;
    }
    if (mSetFiles.empty()) {
        if (!copied.empty()) {
            LOG(LogInfo) << "GuiLibretroPlayer: starting the game again with the copied sets";
            startPending();
            return true;
        }
        LOG(LogInfo) << "GuiLibretroPlayer: the missing sets ("
                     << Utils::String::vectorToDelimitedString(mCore->getMissingSets(), ", ")
                     << ") aren't in the FTP storage's "
                     << Utils::String::vectorToDelimitedString(folders, ", ")
                     << " folders or this computer's bios and mame folders";
        return false;
    }
    LOG(LogInfo) << "GuiLibretroPlayer: downloading "
                 << Utils::String::vectorToDelimitedString(mSetFiles, ", ")
                 << " from FTP storage, which the game needs";

    showPanel(PreStart::SET_DOWNLOAD, _("DOWNLOADING FILES THE GAME NEEDS"), {""});
    mRomDownloads = mSetFiles;
    mShownDownloadIndex = -1;
    mDownloadDone = false;
    mDownloadCancel = false;
    mDownloadIndex = 0;
    mDownloadError.clear();
    mDownloadThread = std::thread([this]() {
        const FtpStorage::Account account {FtpStorage::accountFromSettings()};
        for (size_t i {0}; i < mSetFiles.size() && !mDownloadCancel; ++i) {
            mDownloadIndex = static_cast<int>(i);
            const std::string partPath {mSetPaths[i] + ".part"};
            std::string error;
            const bool succeeded {FtpStorage::download(
                account, mSetURLs[i], partPath,
                [this](long long, long long) { return !mDownloadCancel; }, error)};
            // renameFile() returns true when it fails.
            if (!succeeded || Utils::FileSystem::renameFile(partPath, mSetPaths[i], true)) {
                Utils::FileSystem::removeFile(partPath);
                if (mDownloadError.empty())
                    mDownloadError = mSetFiles[i] + ": " + (succeeded ? "couldn't save it" : error);
            }
        }
        mDownloadDone = true;
    });
    return true;
}

void GuiLibretroPlayer::finishSetDownload()
{
    if (mDownloadThread.joinable())
        mDownloadThread.join();
    for (const std::string& path : mSetPaths) {
        if (Utils::FileSystem::exists(path))
            FtpStorage::getInstance().forgetRemoteGame(path);
    }
    if (mDownloadCancel) {
        LOG(LogInfo) << "GuiLibretroPlayer: download cancelled, game not started";
        mCloseRequested = true;
        return;
    }
    if (!mDownloadError.empty()) {
        LOG(LogError) << "GuiLibretroPlayer: couldn't download " << mDownloadError;
        Window::getInstance()->queueInfoPopup(
            Utils::String::format(_("COULDN'T DOWNLOAD %s"),
                                  Utils::String::toUpper(mDownloadError).c_str()),
            6000);
        mCloseRequested = true;
        return;
    }
    LOG(LogInfo) << "GuiLibretroPlayer: downloaded the sets, starting the game again";
    startPending();
}

void GuiLibretroPlayer::finishRomDownload()
{
    if (mDownloadThread.joinable())
        mDownloadThread.join();
    if (mDownloadCancel) {
        LOG(LogInfo) << "GuiLibretroPlayer: " << systemRomName()
                     << " download cancelled, game not started";
        mCloseRequested = true;
        return;
    }
    if (!mDownloadError.empty()) {
        LOG(LogError) << "GuiLibretroPlayer: couldn't download " << mDownloadError;
        Window::getInstance()->queueInfoPopup(
            Utils::String::format(_("COULDN'T DOWNLOAD %s"),
                                  Utils::String::toUpper(mDownloadError).c_str()),
            6000);
    }
    const std::vector<std::string> missing {missingSystemRoms()};
    if (missing.empty()) {
        LOG(LogInfo) << "GuiLibretroPlayer: " << systemRomName() << " downloaded from FTP storage";
        Window::getInstance()->queueInfoPopup(
            systemRomName() + _(" DOWNLOADED FROM FTP STORAGE"), 4000);
    }
    else if (noSystemRom(missing)) {
        return;
    }
    continuePreStart();
}

void GuiLibretroPlayer::buildPanel(const std::string& title,
                                   const std::vector<std::string>& labels,
                                   std::shared_ptr<TextComponent>& titleComponent,
                                   std::vector<std::shared_ptr<TextComponent>>& items)
{
    const std::shared_ptr<Font> font {Font::get(FONT_SIZE_MEDIUM)};
    const float rowHeight {font->getHeight(1.6f)};
    const float panelHeight {rowHeight * static_cast<float>(labels.size() + 2)};
    const float top {(mSize.y - panelHeight) / 2.0f};
    titleComponent = std::make_shared<TextComponent>(
        title, Font::get(FONT_SIZE_LARGE * 0.72f, FONT_PATH_TITLE), mMenuColorTitle,
        ALIGN_CENTER, ALIGN_CENTER, glm::ivec2 {0, 0});
    titleComponent->setSize(mSize.x * 0.4f, rowHeight * 1.5f);
    titleComponent->setPosition(mSize.x * 0.3f, top + rowHeight * 0.25f);
    items.clear();
    for (size_t i {0}; i < labels.size(); ++i) {
        auto item = std::make_shared<TextComponent>(labels[i], font, mMenuColorPrimary,
                                                    ALIGN_CENTER, ALIGN_CENTER, glm::ivec2 {0, 0});
        item->setSize(mSize.x * 0.4f, rowHeight);
        item->setPosition(mSize.x * 0.3f, top + rowHeight * (static_cast<float>(i) + 1.75f));
        items.push_back(item);
    }
}

void GuiLibretroPlayer::choiceInput(InputConfig* config, Input input)
{
    if (input.value == 0)
        return;
    const bool back {config->isMappedTo("b", input) ||
                     (config->getDeviceId() == DEVICE_KEYBOARD && input.id == SDLK_ESCAPE)};
    if (mPreStart == PreStart::HDD_DOWNLOAD) {
        if (back) {
            LOG(LogInfo) << "GuiLibretroPlayer: download cancelled, game not started";
            mHddRequest.reset();
            mSystemFilesZip.clear();
            mCloseRequested = true;
        }
        return;
    }
    if (mPreStart == PreStart::CLOUD_CHECK) {
        // Play without cloud saves this time.
        if (back && !mCloudCancel) {
            mCloudCancel = true;
            mChoiceItems.front()->setText(_("SKIPPING..."));
        }
        return;
    }
    if (mPreStart == PreStart::CLOUD_DOWNLOAD)
        return;
    if (mPreStart == PreStart::FTP_CHECK) {
        // Stop checking and go on as if the files weren't there.
        if (back && !mDownloadCancel) {
            mDownloadCancel = true;
            mChoiceItems.front()->setText(_("SKIPPING..."));
        }
        return;
    }
    if (mPreStart == PreStart::FIRMWARE_INSTALL)
        return;
    if (mPreStart == PreStart::DOWNLOADING || mPreStart == PreStart::FIRMWARE_DOWNLOAD ||
        mPreStart == PreStart::SET_DOWNLOAD || mPreStart == PreStart::SWITCH_SYNC) {
        if (back && !mDownloadCancel) {
            mDownloadCancel = true;
            mChoiceItems.front()->setText(_("CANCELLING..."));
        }
        return;
    }

    const int count {static_cast<int>(mChoiceItems.size())};
    if (config->isMappedLike("up", input) || config->isMappedLike("left", input)) {
        mChoiceSelection = (mChoiceSelection + count - 1) % count;
    }
    else if (config->isMappedLike("down", input) || config->isMappedLike("right", input)) {
        mChoiceSelection = (mChoiceSelection + 1) % count;
    }
    else if (config->isMappedTo("a", input)) {
        if (mPreStart == PreStart::CLOUD_CHOICE) {
            if (mChoiceSelection != 0) {
                LOG(LogInfo) << "GuiLibretroPlayer: starting a new game, not the cloud save";
                runGame();
            }
            else if (mCloudResult.stateNeedsDownload) {
                mCloudDone = false;
                mCloudThread = std::thread([this] {
                    mCloudOk = CloudSaves::downloadState(mCloudSystem, mRomPath, mStatePath,
                                                         mCloudError);
                    mCloudDone = true;
                });
                showPanel(PreStart::CLOUD_DOWNLOAD, _("CLOUD SAVE"), {_("DOWNLOADING...")});
            }
            else {
                resumeFromCloudState();
            }
        }
        else if (mPreStart == PreStart::LOAD_CHOICE) {
            const std::string& value {
                mLoadChoice.values[static_cast<size_t>(mChoiceSelection)]};
            mCore->setOptionOverride(mLoadChoice.option, value);
            LOG(LogInfo) << "GuiLibretroPlayer: " << mLoadChoice.option << " set to " << value;
            if (mLoadChoice.option == "puae_model")
                mAmigaModel = value;
            continuePreStart();
        }
        else if (mPreStart == PreStart::FIRMWARE_OFFER) {
            if (mChoiceSelection == 0) {
                startFirmwareDownload();
            }
            else {
                LOG(LogInfo) << "GuiLibretroPlayer: game not started";
                mCloseRequested = true;
            }
        }
        else if (mChoiceSelection == 0) {
            startRomDownload();
        }
        else if (mSystemRom == SystemRom::AMIGA_KICKSTART ||
                 mSystemRom == SystemRom::PSX_BIOS) {
            noSystemRom(missingSystemRoms());
            continuePreStart();
        }
        else {
            LOG(LogInfo) << "GuiLibretroPlayer: game not started";
            mCloseRequested = true;
        }
    }
    else if (back) {
        LOG(LogInfo) << "GuiLibretroPlayer: game not started";
        mCloseRequested = true;
    }
}

GuiLibretroPlayer::GuiLibretroPlayer()
    : mCore {std::make_unique<LibretroCore>()}
    , mGame {nullptr}
    , mAudioDevice {0}
    , mAudioBytesPerFrame {0}
    , mLastTime {0}
    , mTimeAccumulator {0.0}
    , mPreviousKeys(RETROK_LAST, false)
    , mBootShiftFrames {0}
    , mDpadAsStick {false}
    , mCloseRequested {false}
{
    // No menu music while a game is on screen.
    MusicManager::getInstance().pause();

    Renderer* renderer {Renderer::getInstance()};
    setSize(renderer->getScreenWidth(), renderer->getScreenHeight());
    mKeysHeld.fill(false);
    mKeysLatched.fill(false);

    buildMenu();
}

void GuiLibretroPlayer::buildMenu()
{
    // Pause menu: a centred panel with a title and the entries.
    // Screen, filter and light gun labels are filled in by updateMenuLabels().
    mMenuOrder = {MENU_RESUME, MENU_SAVE_STATE, MENU_LOAD_STATE, MENU_SCREEN, MENU_CRT_FILTER};
    if (!mLightgunTypes.empty() || mLightgunAuto)
        mMenuOrder.push_back(MENU_LIGHTGUN);
    mMenuOrder.push_back(MENU_RESTART);
    mMenuOrder.push_back(MENU_QUIT);
    std::vector<std::string> labels;
    for (const int item : mMenuOrder) {
        switch (item) {
            case MENU_RESUME:
                labels.emplace_back(_("RESUME"));
                break;
            case MENU_SAVE_STATE:
                labels.emplace_back(_("SAVE STATE"));
                break;
            case MENU_LOAD_STATE:
                labels.emplace_back(_("LOAD STATE"));
                break;
            case MENU_RESTART:
                labels.emplace_back(_("RESTART GAME"));
                break;
            case MENU_QUIT:
                labels.emplace_back(_("QUIT GAME"));
                break;
            default:
                labels.emplace_back("");
                break;
        }
    }
    buildPanel(_("PAUSED"), labels, mMenuTitle, mMenuItems);
    mMenuSelection = 0;
    updateMenuLabels();
}

int GuiLibretroPlayer::menuRow(int item) const
{
    for (size_t row {0}; row < mMenuOrder.size(); ++row) {
        if (mMenuOrder[row] == item)
            return static_cast<int>(row);
    }
    return -1;
}

void GuiLibretroPlayer::updateMenuLabels()
{
    const std::string mode {Settings::getInstance()->getString("PlayerScreenMode")};
    mMenuItems[menuRow(MENU_SCREEN)]->setText(
        Utils::String::format(_("SCREEN: %s"), screenModeLabel(mode).c_str()));
    const int filterRow {menuRow(MENU_CRT_FILTER)};
    if (mHandheld)
        mMenuItems[filterRow]->setText(filterOn() ? _("LCD FILTER: ON") : _("LCD FILTER: OFF"));
    else
        mMenuItems[filterRow]->setText(filterOn() ? _("CRT FILTER: ON") : _("CRT FILTER: OFF"));
    const int gunRow {menuRow(MENU_LIGHTGUN)};
    if (gunRow >= 0) {
        if (mLightgunTypes.empty())
            mMenuItems[gunRow]->setText(_("LIGHT GUN: AUTOMATIC"));
        else
            mMenuItems[gunRow]->setText(mLightgunOn ? _("LIGHT GUN: ON") : _("LIGHT GUN: OFF"));
    }
}

void GuiLibretroPlayer::setUpScreenType()
{
    const std::string system {mGame != nullptr && mGame->getSystem() != nullptr ?
                                  mGame->getSystem()->getName() :
                                  ""};
    // Handhelds with an LCD screen, and which of them were slow enough to leave trails.
    // (The Super Game Boy, sgb, draws on a TV, so it isn't one.)
    static const std::vector<std::string> ghosting {
        "gb",       "gbc",         "gba",        "gamegear",        "atarilynx", "ngp",
        "ngpc",     "wonderswan",  "wonderswancolor", "pokemini",   "supervision", "gamate",
        "gmaster",  "megaduck",    "gamecom"};
    static const std::vector<std::string> sharp {"nds", "n3ds", "psp", "psvita", "ngage",
                                                 "gameandwatch", "lcdgames"};
    mLcdGhosting = std::find(ghosting.cbegin(), ghosting.cend(), system) != ghosting.cend();
    mHandheld = mLcdGhosting || std::find(sharp.cbegin(), sharp.cend(), system) != sharp.cend();
    if (system == "gba")
        mLcdFlags = Renderer::ShaderFlags::LCD_GBA;
    else if (system == "gbc")
        mLcdFlags = Renderer::ShaderFlags::LCD_GBC;
    else if (system == "nds")
        mLcdFlags = Renderer::ShaderFlags::LCD_NDS;
    else if (system == "gamegear" || system == "atarilynx" || system == "ngpc" ||
             system == "wonderswancolor")
        mLcdFlags = Renderer::ShaderFlags::LCD_PASSIVE;
    else if (system == "gb" || system == "ngp" || system == "wonderswan" ||
             system == "pokemini" || system == "supervision" || system == "gamate" ||
             system == "gmaster" || system == "megaduck" || system == "gamecom" ||
             system == "gameandwatch" || system == "lcdgames")
        mLcdFlags = Renderer::ShaderFlags::LCD_MONO;
    else
        mLcdFlags = 0;
    if (mHandheld) {
        LOG(LogInfo) << "GuiLibretroPlayer: " << system << " is a handheld, LCD filter "
                     << (filterOn() ? "on" : "off");
    }
    updateMenuLabels();
}

bool GuiLibretroPlayer::filterOn() const
{
    return Settings::getInstance()->getBool(mHandheld ? "PlayerLCDFilter" : "PlayerCRTFilter");
}

void GuiLibretroPlayer::addGhosting(const std::vector<uint8_t>& frame,
                                    unsigned int width,
                                    unsigned int height)
{
    // Each pixel moves 60% of the way to its new colour per frame, like a slow LCD.
    if (mGhostWidth != width || mGhostHeight != height || mGhostFrame.size() != frame.size()) {
        mGhostFrame = frame;
        mGhostWidth = width;
        mGhostHeight = height;
        return;
    }
    for (size_t i {0}; i < frame.size(); ++i) {
        const int previous {mGhostFrame[i]};
        const int target {frame[i]};
        mGhostFrame[i] = static_cast<uint8_t>(target + (previous - target) * 2 / 5);
    }
}

void GuiLibretroPlayer::createTexture()
{
    // Pixel perfect without the CRT filter wants hard pixel edges; everything else looks better
    // smoothed (the CRT filter does its own sampling).
    const bool sharp {Settings::getInstance()->getString("PlayerScreenMode") == "pixelperfect" &&
                      !filterOn()};
    mTexture = TextureResource::get("", false, false, !sharp, false);
    mTextureEmpty = true;
}

void GuiLibretroPlayer::changeScreenOption(int item, int direction)
{
    Settings* settings {Settings::getInstance()};
    if (item == MENU_SCREEN) {
        const std::string mode {settings->getString("PlayerScreenMode")};
        int index {0};
        for (size_t i {0}; i < screenModes.size(); ++i) {
            if (screenModes[i] == mode)
                index = static_cast<int>(i);
        }
        const int count {static_cast<int>(screenModes.size())};
        index = (index + direction + count) % count;
        settings->setString("PlayerScreenMode", screenModes[static_cast<size_t>(index)]);
    }
    else {
        const std::string key {mHandheld ? "PlayerLCDFilter" : "PlayerCRTFilter"};
        settings->setBool(key, !settings->getBool(key));
    }
    settings->saveFile();
    createTexture();
    updateMenuLabels();
}

bool GuiLibretroPlayer::isScancodeDown(SDL_Scancode scancode) const
{
    if (scancode <= SDL_SCANCODE_UNKNOWN || scancode >= SDL_NUM_SCANCODES)
        return false;
    return mKeysHeld[scancode] || mKeysLatched[scancode];
}

GuiLibretroPlayer::~GuiLibretroPlayer()
{
    if (mPointerWatch) {
        SDL_DelEventWatch(pointerEventWatch, this);
        mPointerWatch = false;
    }
    closeMotionSensors();
    if (mShown)
        Utils::Platform::setGamePriority(false);
    MusicManager::getInstance().resume();

    if (mDownloadThread.joinable()) {
        mDownloadCancel = true;
        mDownloadThread.join();
    }

    if (mAudioDevice != 0) {
        SDL_CloseAudioDevice(mAudioDevice);
        mAudioDevice = 0;
    }
    if (mCloudThread.joinable()) {
        mCloudCancel = true;
        mCloudThread.join();
    }
    if (mCore && mCore->isLoaded()) {
        // Cloud saves: save where the game was left, so it can be resumed on any computer.
        const bool upload {mCloudUpload && mGameRan};
        bool stateSaved {false};
        if (upload && mCanSaveStates) {
            stateSaved = mCore->saveState(mStatePath);
            if (!stateSaved) {
                LOG(LogInfo) << "GuiLibretroPlayer: this core can't save states";
            }
        }
        mCore->unload();
        LOG(LogInfo) << "GuiLibretroPlayer: closed built-in player";
        // The game save is written while unloading, so this comes after. A state file left
        // from an earlier time isn't uploaded when this one couldn't be saved: it would take
        // the game back to then on the other computers.
        if (upload)
            CloudSaves::queueUpload(mCloudSystem, mRomPath, stateSaved ? mStatePath : "",
                                    mCore->getSaveRAMPath());
    }
    // Back to the VSync setting for the menus.
    if (mVrr)
        Renderer::getInstance()->setSwapInterval();
    if (mShown) {
        Window::getInstance()->setFullscreenGui(false);
        ViewController::getInstance()->startViewVideos();
        Window::getInstance()->normalizeNextUpdate();
    }
}

bool GuiLibretroPlayer::start(const std::string& corePath,
                              const std::string& romPath,
                              std::string& error)
{
    const std::string appData {Utils::FileSystem::getAppDataDirectory()};
    const std::string systemDirectory {biosDirectory()};
    const std::string saveDirectory {appData + "/saves"};
    if (mSystemRom == SystemRom::NEOGEO_BIOS) {
        // Only the other system's BIOS is there (such as MAME's neogeo.zip without aes.zip),
        // so the game runs on that system.
        const std::string type {
            NeoGeoBios::systemTypeOverride(systemDirectory, romPath, mNeoGeoType)};
        if (!type.empty()) {
            LOG(LogInfo) << "GuiLibretroPlayer: using the Neo Geo system type \"" << type
                         << "\" for the BIOS that's there";
            mCore->setOptionOverride("geolith_system_type", type);
        }
    }
    // GX4000 and CPC Plus cartridges only run on the Plus machine, which Caprice32 doesn't
    // choose by itself.
    if (Utils::String::toLower(Utils::FileSystem::getFileName(corePath)).rfind("cap32", 0) == 0 &&
        hasExtension(romPath, {"cpr"})) {
        LOG(LogInfo) << "GuiLibretroPlayer: the game is a cartridge, using the CPC 6128+";
        mCore->setOptionOverride("cap32_model", "6128+");
        // Plus games can draw out to the edges, where the crop for CPC games would cut them.
        mCore->setOptionOverride("games247_crop_follow", "enabled");
        // The GX4000's controller has two fire buttons and the console has no keyboard, so B
        // and X are fire 2 rather than up and the keyboard controls. Not if the user has
        // chosen something else for them.
        const std::map<std::string, std::string> options {
            LibretroCore::readOptionFiles(corePath)};
        for (const auto& [key, cpcValue] : std::map<std::string, std::string> {
                 {"games247_button_a", "up"}, {"games247_button_y", "next_controller"}}) {
            const auto it = options.find(key);
            if (it != options.cend() && it->second == cpcValue)
                mCore->setOptionOverride(key, "b");
        }
    }
    Utils::FileSystem::createDirectory(saveDirectory);

    mStatePath = saveDirectory + "/" + Utils::FileSystem::getStem(romPath) + ".state";
    mRomPath = romPath;
    setUpScreenType();

    mCore->keyboardQuery = [this](unsigned int retrok) {
        return isScancodeDown(retrokToScancode(retrok));
    };
    // No light gun crosshairs, if that's set. Each core has its own option for it.
    if (Settings::getInstance()->getBool("PlayerHideCrosshairs")) {
        struct NoCrosshair {
            const char* core; // Start of the core's file name.
            const char* option;
            const char* value;
        };
        static const NoCrosshair noCrosshairs[] {
            {"fceumm", "fceumm_show_crosshair", "disabled"},
            {"nestopia", "nestopia_show_crosshair", "disabled"},
            {"snes9x", "snes9x_superscope_crosshair", "0"},
            {"snes9x", "snes9x_justifier1_crosshair", "0"},
            {"snes9x", "snes9x_justifier2_crosshair", "0"},
            {"genesis_plus_gx", "genesis_plus_gx_gun_cursor", "disabled"},
            {"mednafen_psx_hw", "beetle_psx_hw_gun_cursor", "off"},
            {"mednafen_psx_libretro", "beetle_psx_gun_cursor", "off"},
            {"mednafen_saturn", "beetle_saturn_virtuagun_crosshair", "Off"},
            {"flycast", "reicast_lightgun1_crosshair", "disabled"},
            {"flycast", "reicast_lightgun2_crosshair", "disabled"},
            {"flycast", "reicast_lightgun3_crosshair", "disabled"},
            {"flycast", "reicast_lightgun4_crosshair", "disabled"},
            {"fbneo", "fbneo-lightgun-crosshair-emulation", "always hide"},
            {"mame2003_plus", "mame2003-plus_crosshair_enabled", "disabled"}};
        const std::string coreFile {
            Utils::String::toLower(Utils::FileSystem::getFileName(corePath))};
        for (const NoCrosshair& entry : noCrosshairs) {
            if (coreFile.rfind(entry.core, 0) == 0)
                mCore->setOptionOverride(entry.option, entry.value);
        }
    }
    if (!mCore->load(corePath, romPath, systemDirectory, saveDirectory, error))
        return false;

    // Crop black borders automatically for N64, Saturn, PS2 and Xbox cores.
    const std::string coreFile {Utils::String::toLower(Utils::FileSystem::getFileName(corePath))};
    mAutoCrop = coreFile.find("mupen64plus") != std::string::npos ||
                coreFile.find("parallel_n64") != std::string::npos ||
                coreFile.find("mednafen_saturn") != std::string::npos ||
                coreFile.find("kronos") != std::string::npos ||
                coreFile.find("yabause") != std::string::npos ||
                coreFile.find("yabasanshiro") != std::string::npos ||
                coreFile.find("pcsx2") != std::string::npos ||
                coreFile.find("xemu") != std::string::npos;
    // MAME cores (mame_libretro, mame2003_plus_libretro and so on).
    mUndoPixelDoubling = coreFile.rfind("mame", 0) == 0;
    // The MAME core steers analogue sticks with the light gun too. Until it's aimed, it points
    // at the middle of the screen instead of off it, which would push the stick to a corner.
    if (coreFile.rfind("mame_", 0) == 0)
        mLastGun = {0, 0, false};
    // Bars above and below the picture that come and go, for SNES cores.
    mLetterboxCrop = coreFile.rfind("snes9x", 0) == 0 || coreFile.rfind("bsnes", 0) == 0 ||
                     coreFile.rfind("mesen-s", 0) == 0;
    // xemu's save states wait 30 seconds for its machine and then fail on OpenGL.
    // RPCS3 has no save states.
    mCanSaveStates = !XboxBios::isXboxCore(corePath) && !Ps3Firmware::isPs3Core(corePath);

    // A fixed crop, and the border shown while loading, from the core's option file.
    // "256x192" crops to the middle of the frame, "640x200+64+41" to a given position.
    const std::string cropSize {mCore->getOption("games247_crop_size")};
    int cropX {-1};
    int cropY {-1};
    if (std::sscanf(cropSize.c_str(), "%dx%d+%d+%d", &mFixedCropWidth, &mFixedCropHeight, &cropX,
                    &cropY) >= 2) {
        mFixedCropX = cropX;
        mFixedCropY = cropY;
    }
    else {
        mFixedCropWidth = 0;
        mFixedCropHeight = 0;
    }
    const std::string cropFollow {mCore->getOption("games247_crop_follow")};
    if (mFixedCropWidth > 0 && mFixedCropHeight > 0 && mFixedCropX >= 0 && mFixedCropY >= 0 &&
        (cropFollow == "enabled" || cropFollow == "vertical")) {
        mBorderCrop.setScreen(mFixedCropWidth, mFixedCropHeight, mFixedCropX, mFixedCropY,
                              cropFollow == "vertical");
        mFixedCropWidth = 0;
        mFixedCropHeight = 0;
    }
    mBorderWhileLoading = mFixedCropWidth > 0 && mFixedCropHeight > 0 &&
                          mCore->getOption("games247_border_while_loading") == "enabled";

    // Touch screen, mouse and light gun.
    // Only once, as a game that's started again (after downloading missing files) comes here
    // again, and a second watch would outlive the player.
    if (!mPointerWatch) {
        SDL_AddEventWatch(pointerEventWatch, this);
        mPointerWatch = true;
    }
    chooseLightgun();

    // Open our own audio output at the core's sample rate. SDL converts it to the device format.
    SDL_AudioSpec wanted {};
    SDL_AudioSpec obtained {};
    wanted.freq = static_cast<int>(std::lround(mCore->getSampleRate()));
    wanted.format = AUDIO_S16SYS;
    wanted.channels = 2;
    wanted.samples = 512;
    mAudioDevice = SDL_OpenAudioDevice(nullptr, 0, &wanted, &obtained, 0);
    if (mAudioDevice == 0) {
        LOG(LogWarning) << "GuiLibretroPlayer: no audio output (" << SDL_GetError() << ")";
    }
    else {
        mAudioBytesPerFrame = static_cast<size_t>(mCore->getSampleRate() / mCore->getFPS()) * 4;
        SDL_PauseAudioDevice(mAudioDevice, 0);
    }

    createTexture();
    mLastTime = SDL_GetPerformanceCounter();
    mTimeAccumulator = 1.0 / mCore->getFPS();

    mVrr = Settings::getInstance()->getBool("VariableRefreshRate");
    if (mVrr) {
        // With VSync on, the picture would wait for the display's own refresh (for example
        // 144 Hz) and a 60 fps game would show its frames for 2 or 3 refreshes in turn.
        SDL_GL_SetSwapInterval(0);
        mNextFrameTime = SDL_GetPerformanceCounter();
        LOG(LogInfo) << "GuiLibretroPlayer: variable refresh rate: VSync off, one picture per "
                        "game frame at "
                     << mCore->getFPS() << " fps";
    }
    return true;
}

bool GuiLibretroPlayer::input(InputConfig* config, Input input)
{
    if (mPreStart != PreStart::NONE) {
        choiceInput(config, input);
        return true;
    }
    if (mPaused) {
        menuInput(config, input);
        return true;
    }

    if (config->getDeviceId() == DEVICE_KEYBOARD) {
        if (input.id == SDLK_ESCAPE && input.value != 0) {
            openMenu();
            return true;
        }
        const SDL_Scancode scancode {SDL_GetScancodeFromKey(input.id)};
        if (scancode > SDL_SCANCODE_UNKNOWN && scancode < SDL_NUM_SCANCODES) {
            mKeysHeld[scancode] = input.value != 0;
            // Latch presses so a tap shorter than one frame still reaches the core.
            if (input.value != 0)
                mKeysLatched[scancode] = true;
        }
        return true;
    }

    uint16_t& state {mControllerState[input.device]};
    uint16_t& latched {mControllerLatched[input.device]};
    for (const std::string& name : config->getMappedTo(input)) {
        const std::string lowerName {Utils::String::toLower(name)};
        const int button {retroPadButton(lowerName)};
        if (button < 0)
            continue;
        // Cores with analog input get the left stick as a stick, not as the D-pad.
        if (mCore->usesAnalog() && lowerName.rfind("leftanalog", 0) == 0) {
            state &= static_cast<uint16_t>(~(1 << button));
            continue;
        }
        if (input.value != 0) {
            state |= static_cast<uint16_t>(1 << button);
            latched |= static_cast<uint16_t>(1 << button);
        }
        else {
            state &= static_cast<uint16_t>(~(1 << button));
        }
    }

    if (mDevicePorts.find(input.device) == mDevicePorts.end()) {
        const int port {static_cast<int>(mDevicePorts.size())};
        mDevicePorts[input.device] = port;
        LOG(LogInfo) << "GuiLibretroPlayer: controller " << input.device << " is player "
                     << port + 1;
    }

    // View + Menu (Back + Start) together opens the pause menu.
    constexpr uint16_t menuCombo {(1 << RETRO_DEVICE_ID_JOYPAD_SELECT) |
                                  (1 << RETRO_DEVICE_ID_JOYPAD_START)};
    if ((state & menuCombo) == menuCombo)
        openMenu();

    return true;
}

void GuiLibretroPlayer::releaseAllInput()
{
    mKeysHeld.fill(false);
    mKeysLatched.fill(false);
    {
        // Taps on the menu mustn't reach the game either.
        std::lock_guard<std::mutex> lock {mPointerMutex};
        mFingers.clear();
        mMouseHeld = 0;
        mMouseLatched = 0;
        mMouseDeltaX = 0;
        mMouseDeltaY = 0;
    }
    for (auto& [device, state] : mControllerState)
        state = 0;
    for (auto& [device, latched] : mControllerLatched)
        latched = 0;
}

void GuiLibretroPlayer::openMenu()
{
    mPaused = true;
    mMenuSelection = 0;
    releaseAllInput();
    if (mAudioDevice != 0) {
        SDL_PauseAudioDevice(mAudioDevice, 1);
        SDL_ClearQueuedAudio(mAudioDevice);
    }
    LOG(LogDebug) << "GuiLibretroPlayer: paused";
}

void GuiLibretroPlayer::closeMenu()
{
    mPaused = false;
    // Buttons used in the menu mustn't reach the game.
    releaseAllInput();
    mLastTime = SDL_GetPerformanceCounter();
    mNextFrameTime = mLastTime;
    mTimeAccumulator = 1.0 / mCore->getFPS();
    if (mAudioDevice != 0)
        SDL_PauseAudioDevice(mAudioDevice, 0);
    LOG(LogDebug) << "GuiLibretroPlayer: resumed";
}

void GuiLibretroPlayer::menuInput(InputConfig* config, Input input)
{
    if (input.value == 0)
        return;

    const int itemCount {static_cast<int>(mMenuItems.size())};
    if (config->isMappedLike("up", input)) {
        mMenuSelection = (mMenuSelection + itemCount - 1) % itemCount;
    }
    else if (config->isMappedLike("down", input)) {
        mMenuSelection = (mMenuSelection + 1) % itemCount;
    }
    else if ((mMenuOrder[mMenuSelection] == MENU_SCREEN ||
              mMenuOrder[mMenuSelection] == MENU_CRT_FILTER) &&
             (config->isMappedLike("left", input) || config->isMappedLike("right", input))) {
        changeScreenOption(mMenuOrder[mMenuSelection],
                           config->isMappedLike("left", input) ? -1 : 1);
    }
    else if (mMenuOrder[mMenuSelection] == MENU_LIGHTGUN && !mLightgunTypes.empty() &&
             (config->isMappedLike("left", input) || config->isMappedLike("right", input))) {
        setLightgunMode(!mLightgunOn, true);
    }
    else if (config->isMappedTo("a", input)) {
        activateMenuItem();
    }
    else if (config->isMappedTo("b", input) ||
             (config->getDeviceId() == DEVICE_KEYBOARD && input.id == SDLK_ESCAPE)) {
        closeMenu();
    }
}

void GuiLibretroPlayer::activateMenuItem()
{
    Window* window {Window::getInstance()};
    const int item {mMenuOrder[mMenuSelection]};
    switch (item) {
        case MENU_SCREEN:
        case MENU_CRT_FILTER: {
            // Stay in the menu so the change can be seen behind it.
            changeScreenOption(item, 1);
            return;
        }
        case MENU_LIGHTGUN: {
            if (mLightgunTypes.empty())
                window->queueInfoPopup(_("THIS CORE ALREADY AIMS ITS LIGHT GUN WITH TOUCH AND "
                                         "THE MOUSE"),
                                       3000);
            else
                setLightgunMode(!mLightgunOn, true);
            return;
        }
        case MENU_SAVE_STATE: {
            window->queueInfoPopup(mCanSaveStates && mCore->saveState(mStatePath) ?
                                       _("STATE SAVED") :
                                       _("THIS GAME CAN'T SAVE STATES"),
                                   2500);
            break;
        }
        case MENU_LOAD_STATE: {
            if (!Utils::FileSystem::exists(mStatePath))
                window->queueInfoPopup(_("NO SAVED STATE FOR THIS GAME YET"), 2500);
            else if (mCore->loadState(mStatePath))
                window->queueInfoPopup(_("STATE LOADED"), 2500);
            else
                window->queueInfoPopup(_("COULDN'T LOAD THE SAVED STATE"), 2500);
            break;
        }
        case MENU_RESTART: {
            mCore->reset();
            break;
        }
        case MENU_QUIT: {
            mCloseRequested = true;
            return;
        }
        default:
            break;
    }
    closeMenu();
}

void GuiLibretroPlayer::updateInput()
{
    mCore->padState.fill(0);
    for (const auto& [device, state] : mControllerState) {
        const auto portIt = mDevicePorts.find(device);
        const int port {portIt == mDevicePorts.end() ? 0 : portIt->second};
        if (port < LibretroCore::MAX_PORTS)
            mCore->padState[port] |= state | mControllerLatched[device];
    }
    // Analog sticks, read straight from each controller. A port with several controllers
    // uses whichever stick is pushed furthest.
    for (auto& port : mCore->analogState)
        port.fill(0);
    for (const auto& [device, port] : mDevicePorts) {
        if (port >= LibretroCore::MAX_PORTS)
            continue;
        SDL_GameController* controller {SDL_GameControllerFromInstanceID(device)};
        if (controller == nullptr)
            continue;
        const SDL_GameControllerAxis axes[] {SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY,
                                             SDL_CONTROLLER_AXIS_RIGHTX,
                                             SDL_CONTROLLER_AXIS_RIGHTY};
        for (int i {0}; i < 4; ++i) {
            // -32768 (a stick pushed all the way up or left) is kept to -32767: cores that
            // flip an axis (Xbox games count up as positive) would otherwise get -32768 back,
            // which is all the way the other way.
            const int16_t value {static_cast<int16_t>(
                std::max<int>(SDL_GameControllerGetAxis(controller, axes[i]), -32767))};
            int16_t& current {mCore->analogState[static_cast<size_t>(port)][i]};
            if (std::abs(value) > std::abs(current))
                current = value;
        }
    }

    mCore->padState[0] |=
        keyboardPadState([this](SDL_Scancode scancode) { return isScancodeDown(scancode); });

    if (mDpadAsStick) {
        for (size_t port {0}; port < mCore->analogState.size(); ++port) {
            std::array<int16_t, 4>& stick {mCore->analogState[port]};
            for (int16_t& axis : stick) {
                if (std::abs(axis) < 8000)
                    axis = 0;
            }
            const uint16_t pad {mCore->padState[port]};
            if (pad & (1 << RETRO_DEVICE_ID_JOYPAD_LEFT))
                stick[0] = -32767;
            else if (pad & (1 << RETRO_DEVICE_ID_JOYPAD_RIGHT))
                stick[0] = 32767;
            if (pad & (1 << RETRO_DEVICE_ID_JOYPAD_UP))
                stick[1] = -32767;
            else if (pad & (1 << RETRO_DEVICE_ID_JOYPAD_DOWN))
                stick[1] = 32767;
        }
    }

    updatePointerInput();
    updateMotionInput();

    // Button layouts from the core's option file (see LibretroCore::applyButtonMap).
    const std::string controllerType {mCore->applyButtonMap()};
    if (!controllerType.empty())
        Window::getInstance()->queueInfoPopup(Utils::String::toUpper(controllerType), 2000);

    // Send key presses and releases to cores that use a keyboard callback (computers).
    const uint16_t modifiers {currentKeyModifiers()};
    for (unsigned int key {1}; key < RETROK_LAST; ++key) {
        const bool down {isScancodeDown(retrokToScancode(key)) ||
                         (key == RETROK_LSHIFT && mBootShiftFrames > 0 &&
                          mBootShiftFrames <= 100)};
        if (down != mPreviousKeys[key]) {
            mPreviousKeys[key] = down;
            const uint32_t character {key < 128 ? key : 0};
            mCore->keyboardEvent(down, key, character, modifiers);
        }
    }
    if (mBootShiftFrames > 0)
        --mBootShiftFrames;
}

void GuiLibretroPlayer::updateMotionInput()
{
    if (!mCore->wantsMotion())
        return;

    const uint64_t now {SDL_GetTicks64()};
    const float seconds {mMotionTicks == 0 ? 0.0f :
                                             std::min(0.1f, (now - mMotionTicks) / 1000.0f)};
    mMotionTicks = now;

    if (!mMotionStarted) {
        mMotionStarted = true;
        // The device's own sensors: on Windows, SDL reads the Windows sensor API, which is how
        // a handheld PC such as the Legion Go reports its accelerometer and gyro.
        if (SDL_InitSubSystem(SDL_INIT_SENSOR) == 0) {
            mSensorSubsystem = true;
            const int count {SDL_NumSensors()};
            LOG(LogInfo) << "GuiLibretroPlayer: motion: " << count << " device sensor"
                         << (count == 1 ? "" : "s") << " found";
            for (int i {0}; i < count; ++i) {
                const SDL_SensorType type {SDL_SensorGetDeviceType(i)};
                const char* name {SDL_SensorGetDeviceName(i)};
                LOG(LogInfo) << "GuiLibretroPlayer: motion: device sensor " << i << ": \""
                             << (name ? name : "") << "\" type " << type;
                if (type == SDL_SENSOR_ACCEL && mDeviceAccel == nullptr)
                    mDeviceAccel = SDL_SensorOpen(i);
                else if (type == SDL_SENSOR_GYRO && mDeviceGyro == nullptr)
                    mDeviceGyro = SDL_SensorOpen(i);
            }
        }
        else {
            LOG(LogInfo) << "GuiLibretroPlayer: motion: no device sensors (" << SDL_GetError()
                         << ")";
        }
    }

    float accel[3] {0.0f, 0.0f, 1.0f};
    float gyro[3] {0.0f, 0.0f, 0.0f};
    std::string source;

    // 1. A player 1 controller with a gyro (DualShock 4, DualSense, Switch Pro, Joy-Cons).
    //    SDL gives these in the libretro frame already: X right, Y up, Z towards the player,
    //    with acceleration in m/s^2.
    SDL_GameController* motionController {nullptr};
    for (const auto& [device, port] : mDevicePorts) {
        if (port != 0)
            continue;
        SDL_GameController* controller {SDL_GameControllerFromInstanceID(device)};
        if (controller == nullptr || !SDL_GameControllerHasSensor(controller, SDL_SENSOR_GYRO))
            continue;
        if (!SDL_GameControllerIsSensorEnabled(controller, SDL_SENSOR_GYRO)) {
            SDL_GameControllerSetSensorEnabled(controller, SDL_SENSOR_GYRO, SDL_TRUE);
            if (SDL_GameControllerHasSensor(controller, SDL_SENSOR_ACCEL))
                SDL_GameControllerSetSensorEnabled(controller, SDL_SENSOR_ACCEL, SDL_TRUE);
        }
        motionController = controller;
        if (device != mMotionController) {
            mMotionController = device;
            const char* name {SDL_GameControllerName(controller)};
            source = std::string {"controller gyro ("} + (name ? name : "unknown") + ")";
        }
        else {
            source = mMotionSource;
        }
        break;
    }
    if (motionController != nullptr) {
        float values[3] {};
        if (SDL_GameControllerGetSensorData(motionController, SDL_SENSOR_GYRO, values, 3) == 0)
            std::copy(values, values + 3, gyro);
        if (SDL_GameControllerIsSensorEnabled(motionController, SDL_SENSOR_ACCEL) &&
            SDL_GameControllerGetSensorData(motionController, SDL_SENSOR_ACCEL, values, 3) == 0) {
            for (int i {0}; i < 3; ++i)
                accel[i] = values[i] / SDL_STANDARD_GRAVITY;
        }
    }
    // 2. The device's own motion sensors.
    else if (mDeviceGyro != nullptr || mDeviceAccel != nullptr) {
        mMotionController = -1;
        source = std::string {"device "} + (mDeviceGyro ? "gyro" : "") +
                 (mDeviceGyro && mDeviceAccel ? " and " : "") +
                 (mDeviceAccel ? "accelerometer" : "");
        float values[3] {};
        if (mDeviceGyro != nullptr && SDL_SensorGetData(mDeviceGyro, values, 3) == 0)
            std::copy(values, values + 3, gyro);
        if (mDeviceAccel != nullptr && SDL_SensorGetData(mDeviceAccel, values, 3) == 0) {
            // Windows reports gravity itself (lying face up reads Z = -1 g), where libretro
            // wants the opposite, the push that holds the device up (Z = +1 g).
#if defined(_WIN64)
            const float sign {-1.0f};
#else
            const float sign {1.0f};
#endif
            for (int i {0}; i < 3; ++i)
                accel[i] = sign * values[i] / SDL_STANDARD_GRAVITY;
        }
    }
    // 3. No motion sensors: the right stick tilts and turns the console. Left and right roll
    //    it like a steering wheel (up to a quarter turn), up and down tip it forwards and back.
    else {
        mMotionController = -1;
        source = "right stick";
        const float stickX {mCore->analogState[0][2] / 32767.0f};
        const float stickY {mCore->analogState[0][3] / 32767.0f};
        const auto deadzone = [](float value) {
            const float magnitude {std::abs(value)};
            if (magnitude < 0.15f)
                return 0.0f;
            return std::copysign((magnitude - 0.15f) / 0.85f, value);
        };
        // Roll: positive turns the top of the screen to the right (clockwise).
        const float roll {deadzone(stickX) * 1.5707963f};
        // Pitch: positive tips the top of the screen away from the player.
        const float pitch {-deadzone(stickY) * 0.7853982f};
        if (seconds > 0.0f) {
            // Counter-clockwise is positive: clockwise roll turns negatively about Z, and the
            // top tipping away turns negatively about X.
            gyro[2] = -(roll - mStickRoll) / seconds;
            gyro[0] = -(pitch - mStickPitch) / seconds;
        }
        mStickRoll = roll;
        mStickPitch = pitch;
        // Tilt as for a console held flat: rolling right lowers the right edge, so the push
        // holding it up leans left (negative X); tipping the top away leans it towards the
        // bottom (negative Y).
        accel[0] = -std::sin(roll);
        accel[1] = -std::sin(pitch);
        accel[2] = std::cos(roll) * std::cos(pitch);
    }

    if (source != mMotionSource) {
        mMotionSource = source;
        mMotionReadings = 0;
        mMotionLogAt = now + 2000;
        LOG(LogInfo) << "GuiLibretroPlayer: motion from the " << source;
    }
    // A few readings in the log, to check which way the axes point on new hardware.
    if (source != "right stick" && mMotionReadings < 3 && now >= mMotionLogAt) {
        ++mMotionReadings;
        mMotionLogAt = now + 2000;
        LOG(LogInfo) << "GuiLibretroPlayer: motion reading: accel " << accel[0] << ", "
                     << accel[1] << ", " << accel[2] << " g, gyro " << gyro[0] << ", "
                     << gyro[1] << ", " << gyro[2] << " rad/s";
    }

    for (int i {0}; i < 3; ++i) {
        mCore->motion.accel[i] = accel[i];
        mCore->motion.gyro[i] = gyro[i];
    }
}

void GuiLibretroPlayer::closeMotionSensors()
{
    if (mDeviceAccel != nullptr)
        SDL_SensorClose(mDeviceAccel);
    if (mDeviceGyro != nullptr)
        SDL_SensorClose(mDeviceGyro);
    mDeviceAccel = nullptr;
    mDeviceGyro = nullptr;
    if (mSensorSubsystem)
        SDL_QuitSubSystem(SDL_INIT_SENSOR);
    mSensorSubsystem = false;
    // Controller gyros are left on: SDL turns them off when the controller is closed, and
    // another game may want them again.
}

int GuiLibretroPlayer::pointerEventWatch(void* userdata, SDL_Event* event)
{
    if (userdata != nullptr && event != nullptr)
        static_cast<GuiLibretroPlayer*>(userdata)->handlePointerEvent(*event);
    return 0;
}

void GuiLibretroPlayer::handlePointerEvent(const SDL_Event& event)
{
    // Where the mouse is, from 0 to 1 across the window.
    const auto mousePosition = [this](int x, int y) {
        int width {0};
        int height {0};
        SDL_GetWindowSize(Renderer::getInstance()->getSDLWindow(), &width, &height);
        if (width > 0 && height > 0) {
            mMouseX = static_cast<float>(x) / static_cast<float>(width);
            mMouseY = static_cast<float>(y) / static_cast<float>(height);
            mMouseSeen = true;
        }
    };
    const auto buttonBit = [](Uint8 button) -> int {
        if (button == SDL_BUTTON_LEFT)
            return 0;
        if (button == SDL_BUTTON_RIGHT)
            return 1;
        if (button == SDL_BUTTON_MIDDLE)
            return 2;
        return -1;
    };

    std::lock_guard<std::mutex> lock {mPointerMutex};
    switch (event.type) {
        case SDL_FINGERDOWN: {
            // Touches made up from the mouse are left to the mouse.
            if (event.tfinger.touchId == SDL_MOUSE_TOUCHID)
                break;
            mFingers.push_back(
                {event.tfinger.fingerId, event.tfinger.x, event.tfinger.y, SDL_GetTicks(), false});
            break;
        }
        case SDL_FINGERMOTION:
        case SDL_FINGERUP: {
            for (Finger& finger : mFingers) {
                if (finger.id == event.tfinger.fingerId && !finger.up) {
                    finger.x = event.tfinger.x;
                    finger.y = event.tfinger.y;
                    finger.up = event.type == SDL_FINGERUP;
                    break;
                }
            }
            break;
        }
        // Mouse events SDL makes up from touches are left out: the touches count already.
        case SDL_MOUSEMOTION: {
            if (event.motion.which == SDL_TOUCH_MOUSEID)
                break;
            mousePosition(event.motion.x, event.motion.y);
            mMouseDeltaX += event.motion.xrel;
            mMouseDeltaY += event.motion.yrel;
            break;
        }
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP: {
            if (event.button.which == SDL_TOUCH_MOUSEID)
                break;
            const int bit {buttonBit(event.button.button)};
            if (bit < 0)
                break;
            mousePosition(event.button.x, event.button.y);
            if (event.type == SDL_MOUSEBUTTONDOWN) {
                mMouseHeld |= 1u << bit;
                mMouseLatched |= 1u << bit;
                mMouseDownTime[static_cast<size_t>(bit)] = SDL_GetTicks();
            }
            else {
                mMouseHeld &= ~(1u << bit);
            }
            break;
        }
        default:
            break;
    }
}

LibretroCore::Touch GuiLibretroPlayer::windowToCore(float x, float y)
{
    LibretroCore::Touch touch {0, 0, true};
    if (mPictureWidth <= 0.0f || mPictureHeight <= 0.0f)
        return touch;
    // From the window to the screen games247 draws on, which can be rotated or smaller than
    // the window: through the viewport and back through the projection.
    Renderer* renderer {Renderer::getInstance()};
    const Renderer::Rect& viewport {renderer->getViewport()};
    if (viewport.w <= 0 || viewport.h <= 0)
        return touch;
    const float pixelX {x * static_cast<float>(renderer->getWindowWidth())};
    const float pixelY {y * static_cast<float>(renderer->getWindowHeight())};
    const glm::vec4 clip {(pixelX - static_cast<float>(viewport.x)) /
                                  static_cast<float>(viewport.w) * 2.0f -
                              1.0f,
                          1.0f - (pixelY - static_cast<float>(viewport.y)) /
                                     static_cast<float>(viewport.h) * 2.0f,
                          0.0f, 1.0f};
    const glm::vec4 screen {glm::inverse(renderer->getProjectionMatrix()) * clip};
    // The player's own position (it's placed by its centre).
    const glm::vec4 local {glm::inverse(getTransform()) * screen};

    // Then across the picture, and to the part of the core's frame it shows.
    const float pictureX {(local.x - mPictureX) / mPictureWidth};
    const float pictureY {(local.y - mPictureY) / mPictureHeight};
    touch.offscreen = pictureX < 0.0f || pictureX > 1.0f || pictureY < 0.0f || pictureY > 1.0f;
    const float frameX {mPictureU0 + std::clamp(pictureX, 0.0f, 1.0f) * (mPictureU1 - mPictureU0)};
    const float frameY {mPictureV0 + std::clamp(pictureY, 0.0f, 1.0f) * (mPictureV1 - mPictureV0)};
    touch.x = static_cast<int16_t>(std::lround((frameX * 2.0f - 1.0f) * 32767.0f));
    touch.y = static_cast<int16_t>(std::lround((frameY * 2.0f - 1.0f) * 32767.0f));
    return touch;
}

void GuiLibretroPlayer::updatePointerInput()
{
    LibretroCore::PointerInput& input {mCore->pointer};
    const Uint32 now {SDL_GetTicks()};
    {
        std::lock_guard<std::mutex> lock {mPointerMutex};
        // A lifted finger stays down until it has been down long enough.
        mFingers.erase(std::remove_if(mFingers.begin(), mFingers.end(),
                                      [now](const Finger& finger) {
                                          return finger.up && now - finger.downTime >= MIN_PRESS_MS;
                                      }),
                       mFingers.end());
        input.touches.clear();
        for (const Finger& finger : mFingers)
            input.touches.push_back(windowToCore(finger.x, finger.y));

        for (size_t bit {0}; bit < 3; ++bit) {
            if ((mMouseHeld & (1u << bit)) == 0 && now - mMouseDownTime[bit] >= MIN_PRESS_MS)
                mMouseLatched &= ~(1u << bit);
        }
        input.mouseSeen = mMouseSeen;
        input.mouseButtons = mMouseHeld | mMouseLatched;
        input.mouseDeltaX = mMouseDeltaX;
        input.mouseDeltaY = mMouseDeltaY;
        mMouseDeltaX = 0;
        mMouseDeltaY = 0;
        if (mMouseSeen)
            input.mouse = windowToCore(mMouseX, mMouseY);
    }

    // The light gun follows the first finger, or else the mouse. A shot off the picture is a
    // reload, as with a real light gun.
    input.gunTrigger = false;
    input.gunReload = false;
    if (!input.touches.empty()) {
        mLastGun = input.touches.front();
        input.gunTrigger = true;
        input.gunReload = mLastGun.offscreen;
    }
    else if (input.mouseSeen) {
        mLastGun = input.mouse;
        input.gunTrigger = (input.mouseButtons & 1) != 0;
        input.gunReload = (input.mouseButtons & 2) != 0 || (input.gunTrigger && mLastGun.offscreen);
    }
    input.gun = mLastGun;
}

void GuiLibretroPlayer::chooseLightgun()
{
    mLightgunTypes = mCore->lightgunTypes();
    mLightgunChoice = -1;
    mLightgunOn = false;
    mLightgunAuto = false;
    if (mLightgunTypes.empty()) {
        // Arcade cores that use touch and the mouse as a light gun through their own option.
        for (const char* option : {"mame_lightgun_mode", "mame2003-plus_xy_device",
                                   "mame2003_xy_device", "mame2010_xy_device",
                                   "mame2015_lightgun_mode", "mame2016_lightgun_mode"}) {
            if (mCore->getOption(option) == "lightgun")
                mLightgunAuto = true;
        }
        buildMenu();
        return;
    }

    // The port the system's light gun goes in, and a gun rather than a Justifier (made for
    // a few games only) or a second player's gun.
    const std::string system {mGame != nullptr && mGame->getSystem() != nullptr ?
                                  mGame->getSystem()->getName() :
                                  ""};
    const int port {lightgunInSecondPort(system) ? 1 : 0};
    const auto commonGun = [](const LibretroCore::LightgunType& type) {
        const std::string name {Utils::String::toLower(type.name)};
        return name.find("justifier") == std::string::npos &&
               name.find("2p") == std::string::npos;
    };
    for (int pass {0}; pass < 4 && mLightgunChoice < 0; ++pass) {
        for (size_t i {0}; i < mLightgunTypes.size(); ++i) {
            const auto& type {mLightgunTypes[i]};
            const bool portOk {pass >= 2 || type.port == port};
            const bool gunOk {pass % 2 == 1 || commonGun(type)};
            if (portOk && gunOk) {
                mLightgunChoice = static_cast<int>(i);
                break;
            }
        }
    }

    // On if it was left on for this game.
    std::ifstream list {lightgunListPath()};
    std::string line;
    bool on {false};
    while (std::getline(list, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line == mRomPath)
            on = true;
    }
    buildMenu();
    if (on)
        setLightgunMode(true, false);
}

void GuiLibretroPlayer::setLightgunMode(bool on, bool remember)
{
    if (mLightgunChoice < 0)
        return;
    mLightgunOn = on;
    mCore->setLightgun(on ? &mLightgunTypes[static_cast<size_t>(mLightgunChoice)] : nullptr);
    updateMenuLabels();
    if (remember) {
        std::vector<std::string> games;
        {
            std::ifstream list {lightgunListPath()};
            std::string line;
            while (std::getline(list, line)) {
                if (!line.empty() && line.back() == '\r')
                    line.pop_back();
                if (!line.empty() && line != mRomPath)
                    games.emplace_back(line);
            }
        }
        if (on)
            games.emplace_back(mRomPath);
        std::ofstream list {lightgunListPath(),
                            std::ios::trunc};
        for (const std::string& game : games)
            list << game << "\n";
        Window::getInstance()->queueInfoPopup(
            on ? Utils::String::format(_("LIGHT GUN ON: %s, AIM WITH TOUCH OR THE MOUSE"),
                                       Utils::String::toUpper(
                                           mLightgunTypes[static_cast<size_t>(mLightgunChoice)]
                                               .name)
                                           .c_str()) :
                 _("LIGHT GUN OFF"),
            3000);
    }
}

void GuiLibretroPlayer::queueAudio()
{
    const std::vector<int16_t>& audio {mCore->getAudio()};
    // When the sound has run dry (at the start, or after a hold-up such as a slow disk read),
    // put half the cushion back as silence straight away, rather than waiting the many
    // seconds the speed nudge in runFrames() would take to build it up again.
    if (mAudioDevice != 0 && !audio.empty() && mAudioBytesPerFrame > 0 &&
        SDL_GetQueuedAudioSize(mAudioDevice) < mAudioBytesPerFrame) {
        const std::vector<uint8_t> silence(mAudioBytesPerFrame * AUDIO_CUSHION_FRAMES / 2, 0);
        SDL_QueueAudio(mAudioDevice, silence.data(), static_cast<Uint32>(silence.size()));
    }
    if (mAudioDevice != 0 && !audio.empty())
        SDL_QueueAudio(mAudioDevice, audio.data(),
                       static_cast<Uint32>(audio.size() * sizeof(int16_t)));
    mCore->clearAudio();
}

void GuiLibretroPlayer::runFrames()
{
    mGameRan = true;
    const Uint64 now {SDL_GetPerformanceCounter()};
    double elapsed {static_cast<double>(now - mLastTime) /
                    static_cast<double>(SDL_GetPerformanceFrequency())};
    mLastTime = now;
    elapsed = std::min(elapsed, 0.25);

    const double frameTime {1.0 / mCore->getFPS()};

    // 1.0 is the core's own speed.
    double speed {1.0};
    if (mAudioDevice != 0 && mAudioBytesPerFrame > 0) {
        // Keep about eight frames of audio queued (about 130 ms at 60 fps), enough to ride
        // out a short hold-up such as a slow disk read. Nudge the emulation speed by up to
        // 0.5% to stay there, which avoids crackles without audible pitch changes.
        const double queuedFrames {static_cast<double>(SDL_GetQueuedAudioSize(mAudioDevice)) /
                                   static_cast<double>(mAudioBytesPerFrame)};
        const double targetFrames {static_cast<double>(AUDIO_CUSHION_FRAMES)};
        if (queuedFrames > targetFrames * 4.0) {
            SDL_ClearQueuedAudio(mAudioDevice);
        }
        else {
            const double error {std::clamp((targetFrames - queuedFrames) / targetFrames, -1.0, 1.0)};
            speed = 1.0 + error * 0.005;
        }
    }
    elapsed *= speed;

    int framesRun {0};
    if (mVrr) {
        // One frame each time round the main loop, which then shows it straight away. The
        // controls are read after the wait, as close to the picture as possible.
        waitForNextFrame(speed);
        mTimeAccumulator = frameTime;
    }
    else {
        mTimeAccumulator += elapsed;
    }
    while (mTimeAccumulator >= frameTime && framesRun < 3) {
        updateInput();
        mCore->runFrame();
        queueAudio();
        // The core has now seen every latched press once.
        mKeysLatched.fill(false);
        for (auto& [device, latched] : mControllerLatched)
            latched = 0;
        mTimeAccumulator -= frameTime;
        ++framesRun;
    }
    // If we fell far behind (for example after a stall), don't try to catch up.
    if (mTimeAccumulator > frameTime * 3.0)
        mTimeAccumulator = 0.0;

    // Debug statistics every 5 seconds: actual emulation speed and audio buffer level.
    mStatsFrames += framesRun;
    if (mStatsStart == 0)
        mStatsStart = now;
    const double statsSeconds {static_cast<double>(now - mStatsStart) /
                               static_cast<double>(SDL_GetPerformanceFrequency())};
    if (statsSeconds >= 5.0) {
        const double queuedMs {mAudioDevice == 0 ?
                                   0.0 :
                                   SDL_GetQueuedAudioSize(mAudioDevice) /
                                       (mCore->getSampleRate() * 4.0) * 1000.0};
        // In the normal log too when the game runs slow.
        const double fps {mStatsFrames / statsSeconds};
        if (fps < mCore->getFPS() * 0.9) {
            LOG(LogInfo) << "GuiLibretroPlayer: running slow, " << fps << " fps (target "
                         << mCore->getFPS() << "), audio queued " << queuedMs << " ms";
        }
        else {
            LOG(LogDebug) << "GuiLibretroPlayer: " << fps << " fps (target " << mCore->getFPS()
                          << "), audio queued " << queuedMs << " ms";
        }
        mStatsFrames = 0;
        mStatsStart = now;
    }
}

void GuiLibretroPlayer::waitForNextFrame(double speed)
{
    const double frequency {static_cast<double>(SDL_GetPerformanceFrequency())};
    const Uint64 frameTicks {static_cast<Uint64>(frequency / (mCore->getFPS() * speed))};
    Uint64 now {SDL_GetPerformanceCounter()};
    // Far behind (a stall, or a game slower than its frame rate): start again from now
    // rather than running frames back to back to catch up.
    if (now > mNextFrameTime + frameTicks * 3)
        mNextFrameTime = now;
    // Sleep until about 2 ms before, as sleeps can overshoot by a millisecond or so, then
    // wait the rest out exactly.
    const Uint64 margin {static_cast<Uint64>(frequency * 0.002)};
    while (mNextFrameTime > now + margin) {
        const Uint32 sleepMs {static_cast<Uint32>(
            static_cast<double>(mNextFrameTime - now - margin) * 1000.0 / frequency)};
        SDL_Delay(std::max<Uint32>(sleepMs, 1));
        now = SDL_GetPerformanceCounter();
    }
    while (SDL_GetPerformanceCounter() < mNextFrameTime) {
    }
    mNextFrameTime += frameTicks;
}

void GuiLibretroPlayer::update(int /*deltaTime*/)
{
    if (mCloseRequested) {
        delete this;
        return;
    }
    // The game can't start (no system ROM). Said here rather than when launching, as starting
    // a game clears the popups.
    if (!mPreStartError.empty() && mPreStart == PreStart::NONE) {
        LOG(LogError) << "GuiLibretroPlayer: " << mPreStartError;
        Window::getInstance()->queueInfoPopup(Utils::String::toUpper(mPreStartError), 10000);
        Window::getInstance()->setBlockInput(false);
        delete this;
        return;
    }
    // games247 blocks input during the launch animation and normally unblocks it when an
    // external emulator exits. The built-in player is still running, so unblock it here.
    if (!mInputUnblocked) {
        Window::getInstance()->setBlockInput(false);
        mInputUnblocked = true;
    }
    if (mPreStart == PreStart::CLOUD_CHECK || mPreStart == PreStart::CLOUD_DOWNLOAD) {
        if (mCloudDone)
            finishCloudStep();
        return;
    }
    if (mPreStart == PreStart::HDD_DOWNLOAD) {
        if (mHddRequest != nullptr && mHddRequest->status() != HttpReq::REQ_IN_PROGRESS)
            finishHddDownload();
        return;
    }
    if (mPreStart == PreStart::FTP_CHECK) {
        if (mDownloadDone)
            finishFtpCheck();
        return;
    }
    if (mPreStart == PreStart::FIRMWARE_DOWNLOAD) {
        if (mDownloadDone) {
            finishFirmwareDownload();
        }
        else if (!mDownloadCancel && mFirmwareTotal > 0) {
            const long long total {mFirmwareTotal};
            const long long done {mFirmwareDownloaded};
            mChoiceItems.front()->setText(Utils::String::format(
                _("%i OF %i MB  (%i%%)"), static_cast<int>(done / 1000000),
                static_cast<int>(total / 1000000), static_cast<int>(done * 100 / total)));
        }
        return;
    }
    if (mPreStart == PreStart::FIRMWARE_INSTALL) {
        // A few frames so the panel is on the screen before the core starts installing.
        if (++mFirmwareInstallFrames >= 3)
            continuePreStart();
        return;
    }
    if (mPreStart == PreStart::SWITCH_SYNC) {
        if (mDownloadDone) {
            finishSwitchSync();
        }
        else if (mSwitchFiles > 0 && !mDownloadCancel) {
            const long long total {mSwitchTotal};
            const long long done {mSwitchDone};
            mChoiceItems.front()->setText(Utils::String::format(
                _("FILE %i OF %i  %i%%"), static_cast<int>(mSwitchFile),
                static_cast<int>(mSwitchFiles),
                total > 0 ? static_cast<int>(done * 100 / total) : 0));
        }
        return;
    }
    if (mPreStart == PreStart::DOWNLOADING || mPreStart == PreStart::SET_DOWNLOAD) {
        if (mDownloadDone) {
            if (mPreStart == PreStart::SET_DOWNLOAD)
                finishSetDownload();
            else
                finishRomDownload();
        }
        else if (mDownloadIndex != mShownDownloadIndex && !mDownloadCancel) {
            mShownDownloadIndex = mDownloadIndex;
            mChoiceItems.front()->setText(Utils::String::format(
                _("%s  (%i OF %i)"),
                Utils::String::toUpper(
                    mRomDownloads[static_cast<size_t>(mShownDownloadIndex)])
                    .c_str(),
                mShownDownloadIndex + 1, static_cast<int>(mRomDownloads.size())));
        }
        return;
    }
    if (mPreStart != PreStart::NONE || mPaused) {
        // With VSync off the menus would otherwise be drawn as fast as the computer can.
        if (mVrr && mPaused)
            waitForNextFrame(1.0);
        return;
    }
    runFrames();
}

void GuiLibretroPlayer::render(const glm::mat4& parentTrans)
{
    Renderer* renderer {Renderer::getInstance()};
    const glm::mat4 trans {parentTrans * getTransform()};
    renderer->setMatrix(trans);
    renderer->drawRect(0.0f, 0.0f, mSize.x, mSize.y, 0x000000FF, 0x000000FF);

    if (mPreStart != PreStart::NONE) {
        renderPanel(trans, mChoiceTitle, mChoiceItems,
                    mPreStart == PreStart::DOWNLOADING || mPreStart == PreStart::HDD_DOWNLOAD ||
                            mPreStart == PreStart::SET_DOWNLOAD ||
                            mPreStart == PreStart::SWITCH_SYNC ||
                            mPreStart == PreStart::FTP_CHECK ||
                            mPreStart == PreStart::CLOUD_CHECK ||
                            mPreStart == PreStart::CLOUD_DOWNLOAD ||
                            mPreStart == PreStart::FIRMWARE_DOWNLOAD ||
                            mPreStart == PreStart::FIRMWARE_INSTALL ?
                        -1 :
                        mChoiceSelection);
        return;
    }

    if ((mCore->hasNewFrame() || mTextureEmpty) && !mCore->getFrameBGRA().empty()) {
        if (mLcdGhosting && filterOn()) {
            addGhosting(mCore->getFrameBGRA(), mCore->getFrameWidth(), mCore->getFrameHeight());
            mTexture->initFromPixels(mGhostFrame.data(), mCore->getFrameWidth(),
                                     mCore->getFrameHeight());
        }
        else if (mUndoPixelDoubling && !mHandheld && filterOn() &&
                 mPixelDoubling.process(mCore->getFrameBGRA(), mCore->getFrameWidth(),
                                        mCore->getFrameHeight())) {
            mTexture->initFromPixels(mPixelDoubling.pixels().data(), mPixelDoubling.width(),
                                     mPixelDoubling.height());
        }
        else {
            mTexture->initFromPixels(mCore->getFrameBGRA().data(), mCore->getFrameWidth(),
                                     mCore->getFrameHeight());
        }
        mCore->clearNewFrame();
        mTextureEmpty = false;
        // Looking at every few frames is enough to follow the game.
        if (mAutoCrop && ++mCropCheckCounter % 6 == 0)
            updateAutoCrop();
        if (mLetterboxCrop && ++mCropCheckCounter % 6 == 0)
            updateLetterboxCrop();
        if (mBorderWhileLoading)
            checkBorderBusy();
        mBorderCrop.update(mCore->getFrameBGRA(), static_cast<int>(mCore->getFrameWidth()),
                           static_cast<int>(mCore->getFrameHeight()));
    }
    if (mCore->getFrameWidth() > 0 && mCore->getFrameHeight() > 0)
        renderGame(trans);
    if (mPaused)
        renderMenu(trans);
}

void GuiLibretroPlayer::updateAutoCrop()
{
    const int width {static_cast<int>(mCore->getFrameWidth())};
    const int height {static_cast<int>(mCore->getFrameHeight())};
    const std::vector<uint8_t>& pixels {mCore->getFrameBGRA()};
    if (width <= 0 || height <= 0 || pixels.size() < static_cast<size_t>(width * height * 4))
        return;

    // A new resolution starts again with nothing drawn.
    if (width != mCropFrameWidth || height != mCropFrameHeight) {
        mCropFrameWidth = width;
        mCropFrameHeight = height;
        mContentLeft = width;
        mContentTop = height;
        mContentRight = 0;
        mContentBottom = 0;
    }

    // Near-black counts as border, as some games' borders aren't quite black.
    const auto isDrawn = [&pixels, width](int x, int y) {
        const uint8_t* pixel {&pixels[(static_cast<size_t>(y) * width + x) * 4]};
        return std::max({pixel[0], pixel[1], pixel[2]}) > 24;
    };

    int top {-1};
    int bottom {-1};
    int left {width};
    int right {0};
    for (int y {0}; y < height; ++y) {
        int first {-1};
        for (int x {0}; x < std::min(left, width); ++x) {
            if (isDrawn(x, y)) {
                first = x;
                break;
            }
        }
        // Only the part to the right of what's already known needs looking at.
        int last {-1};
        for (int x {width - 1}; x >= std::max(right, 0); --x) {
            if (isDrawn(x, y)) {
                last = x;
                break;
            }
        }
        if (first == -1 && last == -1) {
            // The row may still be drawn between left and right.
            bool drawn {false};
            for (int x {left}; x < right && !drawn; ++x)
                drawn = isDrawn(x, y);
            if (!drawn)
                continue;
        }
        if (first != -1)
            left = std::min(left, first);
        if (last != -1)
            right = std::max(right, last + 1);
        if (top == -1)
            top = y;
        bottom = y + 1;
    }
    // A black frame (a fade, a loading screen) says nothing about the border.
    if (top == -1 || right <= left)
        return;

    mContentLeft = std::min(mContentLeft, left);
    mContentTop = std::min(mContentTop, top);
    mContentRight = std::max(mContentRight, right);
    mContentBottom = std::max(mContentBottom, bottom);
}

void GuiLibretroPlayer::updateLetterboxCrop()
{
    const int width {static_cast<int>(mCore->getFrameWidth())};
    const int height {static_cast<int>(mCore->getFrameHeight())};
    const std::vector<uint8_t>& pixels {mCore->getFrameBGRA()};
    if (width <= 0 || height <= 0 || pixels.size() < static_cast<size_t>(width * height * 4))
        return;
    // A new resolution starts again uncropped.
    if (width != mLetterboxFrameWidth || height != mLetterboxFrameHeight) {
        mLetterboxFrameWidth = width;
        mLetterboxFrameHeight = height;
        for (int edge {0}; edge < 4; ++edge) {
            mLetterbox[edge] = 0;
            mLetterboxShown[edge] = 0.0f;
            mLetterboxCandidate[edge] = 0;
        }
        mLetterboxSeen = 0;
    }

    // Near-black counts as border, as some games' borders aren't quite black.
    const auto drawn = [&pixels, width](int x, int y) {
        const uint8_t* pixel {&pixels[(static_cast<size_t>(y) * width + x) * 4]};
        return std::max({pixel[0], pixel[1], pixel[2]}) > 24;
    };
    const auto rowDrawn = [&drawn, width](int y) {
        for (int x {0}; x < width; ++x) {
            if (drawn(x, y))
                return true;
        }
        return false;
    };
    int bars[4] {};
    while (bars[TOP] < height && !rowDrawn(bars[TOP]))
        ++bars[TOP];
    // An all-dark frame (a fade, a black screen) says nothing about the bars.
    if (bars[TOP] >= height)
        return;
    while (bars[BOTTOM] < height && !rowDrawn(height - 1 - bars[BOTTOM]))
        ++bars[BOTTOM];
    // The columns, between the black rows.
    const int firstRow {bars[TOP]};
    const int lastRow {height - 1 - bars[BOTTOM]};
    const auto columnDrawn = [&drawn, firstRow, lastRow](int x) {
        for (int y {firstRow}; y <= lastRow; ++y) {
            if (drawn(x, y))
                return true;
        }
        return false;
    };
    while (bars[LEFT] < width && !columnDrawn(bars[LEFT]))
        ++bars[LEFT];
    while (bars[RIGHT] < width && !columnDrawn(width - 1 - bars[RIGHT]))
        ++bars[RIGHT];

    // Each edge on its own: 8 black rows or columns or more, and at most a quarter of the
    // height or width.
    int candidates[4] {};
    for (int edge {0}; edge < 4; ++edge) {
        const int limit {(edge == TOP || edge == BOTTOM ? height : width) / 4};
        candidates[edge] = bars[edge] >= 8 ? std::min(bars[edge], limit) : 0;
    }

    const unsigned int now {SDL_GetTicks()};
    if ((bars[TOP] >= 8 || bars[BOTTOM] >= 8 || bars[LEFT] >= 8 || bars[RIGHT] >= 8) &&
        now - mLetterboxLogTime > 5000) {
        mLetterboxLogTime = now;
        LOG(LogInfo) << "GuiLibretroPlayer: black edges top " << bars[TOP] << ", bottom "
                     << bars[BOTTOM] << ", left " << bars[LEFT] << ", right " << bars[RIGHT]
                     << " of " << width << "x" << height << ", cropping " << mLetterbox[TOP]
                     << ", " << mLetterbox[BOTTOM] << ", " << mLetterbox[LEFT] << ", "
                     << mLetterbox[RIGHT];
    }

    // The game draws into cropped rows or columns: show them straight away.
    bool shrunk {false};
    bool grows {false};
    bool same {true};
    for (int edge {0}; edge < 4; ++edge) {
        if (candidates[edge] < mLetterbox[edge]) {
            mLetterbox[edge] = candidates[edge];
            shrunk = true;
        }
        if (candidates[edge] > mLetterbox[edge])
            grows = true;
        if (std::abs(candidates[edge] - mLetterboxCandidate[edge]) > 2)
            same = false;
    }
    if (shrunk)
        mLetterboxSeen = 0;

    // Crop more only once the edges have stayed black for a second (ten checks of every sixth
    // frame).
    if (!grows) {
        mLetterboxSeen = 0;
    }
    else if (same) {
        if (++mLetterboxSeen >= 10) {
            for (int edge {0}; edge < 4; ++edge) {
                mLetterbox[edge] = std::max(
                    mLetterbox[edge], std::min(candidates[edge], mLetterboxCandidate[edge]));
            }
            mLetterboxSeen = 0;
        }
    }
    else {
        for (int edge {0}; edge < 4; ++edge)
            mLetterboxCandidate[edge] = candidates[edge];
        mLetterboxSeen = 1;
    }
}

void GuiLibretroPlayer::checkBorderBusy()
{
    const int width {static_cast<int>(mCore->getFrameWidth())};
    const int height {static_cast<int>(mCore->getFrameHeight())};
    const std::vector<uint8_t>& pixels {mCore->getFrameBGRA()};
    const int borderWidth {mFixedCropX >= 0 ? mFixedCropX : (width - mFixedCropWidth) / 2};
    if (borderWidth < 4 || pixels.size() < static_cast<size_t>(width * height * 4))
        return;

    // Loading stripes run across the whole border, so count the colour changes down the
    // middle of the left border. A still border has none.
    const int x {borderWidth / 2};
    int changes {0};
    const uint8_t* previous {&pixels[static_cast<size_t>(x) * 4]};
    for (int y {1}; y < height; ++y) {
        const uint8_t* pixel {&pixels[(static_cast<size_t>(y) * width + x) * 4]};
        if (pixel[0] != previous[0] || pixel[1] != previous[1] || pixel[2] != previous[2])
            ++changes;
        previous = pixel;
    }
    if (changes >= 8) {
        mBorderBusyTime = SDL_GetTicks();
        mBorderBusySeen = true;
    }
}

void GuiLibretroPlayer::renderGame(const glm::mat4& trans)
{
    Renderer* renderer {Renderer::getInstance()};
    renderer->setMatrix(trans);

    // The part of the frame to show, in texture coordinates.
    float u0 {0.0f};
    float v0 {0.0f};
    float u1 {1.0f};
    float v1 {1.0f};
    float shownHeight {static_cast<float>(mCore->getFrameHeight())};
    float aspect {mCore->getAspectRatio()};
    const int frameWidth {static_cast<int>(mCore->getFrameWidth())};
    const int frameHeight {static_cast<int>(mCore->getFrameHeight())};
    if (mFixedCropWidth > 0 && mFixedCropHeight > 0 && frameWidth > mFixedCropWidth &&
        frameHeight > mFixedCropHeight) {
        // Slide the border in while it's busy, and out two seconds after it's gone still.
        if (mBorderWhileLoading) {
            const bool busy {mBorderBusySeen && SDL_GetTicks() - mBorderBusyTime < 2000};
            const float step {1.0f / 24.0f};
            mBorderAmount = busy ? std::min(1.0f, mBorderAmount + step) :
                                   std::max(0.0f, mBorderAmount - step);
        }
        const float fw {static_cast<float>(frameWidth)};
        const float fh {static_cast<float>(frameHeight)};
        const float cropX {mFixedCropX >= 0 ?
                               static_cast<float>(mFixedCropX) :
                               (fw - static_cast<float>(mFixedCropWidth)) / 2.0f};
        const float cropY {mFixedCropY >= 0 ?
                               static_cast<float>(mFixedCropY) :
                               (fh - static_cast<float>(mFixedCropHeight)) / 2.0f};
        const float cropU0 {cropX / fw};
        const float cropV0 {cropY / fh};
        const float cropU1 {std::min(1.0f, (cropX + static_cast<float>(mFixedCropWidth)) / fw)};
        const float cropV1 {std::min(1.0f, (cropY + static_cast<float>(mFixedCropHeight)) / fh)};
        // Ease in and out.
        const float amount {mBorderAmount * mBorderAmount * (3.0f - 2.0f * mBorderAmount)};
        u0 = cropU0 * (1.0f - amount);
        u1 = cropU1 + (1.0f - cropU1) * amount;
        v0 = cropV0 * (1.0f - amount);
        v1 = cropV1 + (1.0f - cropV1) * amount;
        shownHeight = static_cast<float>(frameHeight) * (v1 - v0);
        aspect *= (u1 - u0) / (v1 - v0);
    }
    if (mBorderCrop.isFor(frameWidth, frameHeight)) {
        mBorderCrop.ease();
        const float fw {static_cast<float>(frameWidth)};
        const float fh {static_cast<float>(frameHeight)};
        u0 = mBorderCrop.shown(BorderCrop::LEFT) / fw;
        u1 = 1.0f - mBorderCrop.shown(BorderCrop::RIGHT) / fw;
        v0 = mBorderCrop.shown(BorderCrop::TOP) / fh;
        v1 = 1.0f - mBorderCrop.shown(BorderCrop::BOTTOM) / fh;
        shownHeight = fh * (v1 - v0);
        aspect *= (u1 - u0) / (v1 - v0);
    }
    if (mAutoCrop && mCropFrameWidth == static_cast<int>(mCore->getFrameWidth()) &&
        mCropFrameHeight == static_cast<int>(mCore->getFrameHeight()) &&
        mContentRight > mContentLeft && mContentBottom > mContentTop) {
        const float frameWidth {static_cast<float>(mCropFrameWidth)};
        const float frameHeight {static_cast<float>(mCropFrameHeight)};
        const float keptWidth {static_cast<float>(mContentRight - mContentLeft)};
        const float keptHeight {static_cast<float>(mContentBottom - mContentTop)};
        // Only crop when the game fills most of the frame. Early on, while only a small logo
        // has been drawn, cropping would zoom right in on it.
        if (keptWidth >= frameWidth * 0.7f) {
            u0 = static_cast<float>(mContentLeft) / frameWidth;
            u1 = static_cast<float>(mContentRight) / frameWidth;
        }
        if (keptHeight >= frameHeight * 0.7f) {
            v0 = static_cast<float>(mContentTop) / frameHeight;
            v1 = static_cast<float>(mContentBottom) / frameHeight;
            shownHeight = keptHeight;
        }
        // Each frame pixel keeps its shape, so the picture's shape follows the crop.
        aspect *= (u1 - u0) / (v1 - v0);
    }

    if (mLetterboxCrop && mLetterboxFrameWidth == frameWidth &&
        mLetterboxFrameHeight == frameHeight && frameWidth > 0 && frameHeight > 0) {
        // Ease towards the crop aimed for: in a quarter of a second or so.
        bool cropped {false};
        for (int edge {0}; edge < 4; ++edge) {
            float& shown {mLetterboxShown[edge]};
            const float target {static_cast<float>(mLetterbox[edge])};
            shown += (target - shown) * 0.15f;
            if (std::abs(target - shown) < 0.05f)
                shown = target;
            cropped = cropped || shown > 0.0f;
        }
        if (cropped) {
            const float fw {static_cast<float>(frameWidth)};
            const float fh {static_cast<float>(frameHeight)};
            u0 = mLetterboxShown[LEFT] / fw;
            u1 = 1.0f - mLetterboxShown[RIGHT] / fw;
            v0 = mLetterboxShown[TOP] / fh;
            v1 = 1.0f - mLetterboxShown[BOTTOM] / fh;
            shownHeight = fh - mLetterboxShown[TOP] - mLetterboxShown[BOTTOM];
            // The aspect ratio stays as it was, so the picture is stretched to fill the space
            // the bars took rather than zoomed in.
        }
    }

    const std::string mode {Settings::getInstance()->getString("PlayerScreenMode")};
    float width {mSize.x};
    float height {mSize.y};
    if (mode != "stretch") {
        // Fit the picture to the screen, keeping the core's aspect ratio.
        height = mSize.x / aspect;
        if (height > mSize.y) {
            height = mSize.y;
            width = mSize.y * aspect;
        }
    }
    if (mode == "pixelperfect" && shownHeight <= mSize.y) {
        // The largest whole-number multiple of the game's height that fits, so every game
        // pixel is the same size. The width follows the aspect ratio.
        const float frameHeight {shownHeight};
        const float scale {std::max(1.0f, std::floor(mSize.y / frameHeight))};
        height = frameHeight * scale;
        width = std::min(mSize.x, std::round(height * aspect));
    }
    const float x {std::round((mSize.x - width) / 2.0f)};
    const float y {std::round((mSize.y - height) / 2.0f)};
    width = std::round(width);
    height = std::round(height);
    // Kept for touch and the mouse (see windowToCore()).
    mPictureX = x;
    mPictureY = y;
    mPictureWidth = width;
    mPictureHeight = height;
    mPictureU0 = u0;
    mPictureV0 = v0;
    mPictureU1 = u1;
    mPictureV1 = v1;

    Renderer::Vertex vertices[4];
    // clang-format off
    vertices[0] = {{x,         y         }, {u0, v0}, 0xFFFFFFFF};
    vertices[1] = {{x,         y + height}, {u0, v1}, 0xFFFFFFFF};
    vertices[2] = {{x + width, y         }, {u1, v0}, 0xFFFFFFFF};
    vertices[3] = {{x + width, y + height}, {u1, v1}, 0xFFFFFFFF};
    // clang-format on
    if (filterOn()) {
        vertices->shaders = mHandheld ? Renderer::Shader::LCD : Renderer::Shader::CRT;
        if (mHandheld)
            vertices->shaderFlags = mLcdFlags;
    }

    mTexture->bind(0);
    renderer->drawTriangleStrips(&vertices[0], 4, Renderer::BlendFactor::SRC_ALPHA,
                                 Renderer::BlendFactor::ONE_MINUS_SRC_ALPHA);
}

void GuiLibretroPlayer::renderMenu(const glm::mat4& trans)
{
    Renderer* renderer {Renderer::getInstance()};
    renderer->setMatrix(trans);
    // Dim the paused game behind the menu.
    renderer->drawRect(0.0f, 0.0f, mSize.x, mSize.y, 0x000000A0, 0x000000A0);
    renderPanel(trans, mMenuTitle, mMenuItems, mMenuSelection);
}

void GuiLibretroPlayer::renderPanel(const glm::mat4& trans,
                                    const std::shared_ptr<TextComponent>& title,
                                    const std::vector<std::shared_ptr<TextComponent>>& items,
                                    int selection)
{
    Renderer* renderer {Renderer::getInstance()};
    renderer->setMatrix(trans);
    const float rowHeight {items.front()->getSize().y};
    const float panelTop {title->getPosition().y - rowHeight * 0.25f};
    const float panelHeight {rowHeight * static_cast<float>(items.size() + 2)};
    BackgroundComponent::renderNeonPanel(renderer, trans, mSize.x * 0.3f, panelTop, mSize.x * 0.4f,
                                         panelHeight, 20.0f * renderer->getScreenResolutionModifier(),
                                         mMenuColorFrame, 1.0f);

    if (selection >= 0) {
        const auto& selected = items[static_cast<size_t>(selection)];
        renderer->drawRect(mSize.x * 0.32f, selected->getPosition().y, mSize.x * 0.36f, rowHeight,
                           mMenuColorSelector, mMenuColorSelectorEnd, true);
        renderer->drawRect(mSize.x * 0.32f, selected->getPosition().y,
                           4.0f * renderer->getScreenResolutionModifier(), rowHeight,
                           mMenuColorNeonEdgeStart, mMenuColorNeonEdgeStart);
    }

    title->render(trans);
    for (size_t i {0}; i < items.size(); ++i) {
        items[i]->setColor(static_cast<int>(i) == selection ? 0xFFFFFFFF : mMenuColorPrimary);
        items[i]->render(trans);
    }
}
