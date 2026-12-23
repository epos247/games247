//  SPDX-License-Identifier: MIT
//
//  games247
//  GuiLibretroPlayer.h
//
//  Full-screen built-in game player. Runs a libretro core inside games247 and handles
//  video, audio, input and frame pacing.
//
//  Pause menu: Escape on the keyboard, or press View + Menu (Back + Start) together on a
//  controller. The menu has Resume, Save state, Load state, Screen (fit, stretch or pixel
//  perfect), CRT filter, Light gun, Restart game and Quit game. Screen and CRT filter are
//  remembered.
//
//  Touch screen and mouse: cores that read a pointer (the DS and 3DS touch screens) get
//  touches where they land on the game's picture, and the mouse with its left button. Light
//  gun games aim where the screen is touched or the mouse points and fire on the touch or left
//  button; a touch off the picture (or the right button) reloads. The Light gun entry, shown
//  for cores that offer a light gun controller, plugs it into the port the system uses (the
//  second port for NES, SNES and Mega Drive) and is remembered for each game.
//
//  Load choice: a core's option file can ask for a choice before some games start, such as
//  the tape loading speed for ZX Spectrum and Amstrad CPC tapes:
//    games247_load_choice_option = "<core option>"     the option the choice sets
//    games247_load_choice_values = "a|b"               its value for each choice
//    games247_load_choice_labels = "A|B"               the choices, the first one selected
//    games247_load_choice_extensions = "tap|tzx"       the games it's for (also inside a zip)
//    games247_load_choice_title = "Title"              the heading above the choices
//  A second choice, asked first, can be set up the same way with games247_machine_choice_*
//  lines, such as the ZX Spectrum model. A choice without _extensions is asked for every game.
//  The core is only loaded once the choices have been made, so the options are in place from
//  the start.
//
//  System ROMs: before an Amiga or Atari ST game starts, the Kickstart ROM for its model (see
//  AmigaKickstart.h) or the TOS ROM (see AtariTos.h) is looked for in the bios folder. If it's
//  missing and the FTP storage has a bios folder with such files, the player offers to
//  download them. Otherwise an Amiga game starts with AROS, the free Kickstart replacement
//  built into the core, and a popup says which file to add; an Atari ST game doesn't start, as
//  Hatari has no TOS of its own.
//

#ifndef GAMES247_GUI_LIBRETRO_PLAYER_H
#define GAMES247_GUI_LIBRETRO_PLAYER_H

#include "GuiComponent.h"
#include "CloudSaves.h"
#include "HttpReq.h"
#include "components/TextComponent.h"
#include "libretro/LibretroCore.h"
#include "libretro/BorderCrop.h"
#include "libretro/PixelDoubling.h"
#include "resources/TextureResource.h"

#include <SDL2/SDL.h>

#include <array>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

class FileData;

class GuiLibretroPlayer : public GuiComponent
{
public:
    // Loads the core and game and opens the player. Returns false (with error set) if the
    // core can't run in the built-in player, so the caller can launch RetroArch instead. A game
    // that can't start for want of a system ROM opens a player that just says so and closes.
    // contentArgument (optional) is handed to the core instead of the game file, such as the
    // MAME command line in a launch command (see LibretroCore::setContentArgument()).
    static bool launch(const std::string& corePath,
                       const std::string& romPath,
                       FileData* game,
                       std::string& error,
                       const std::string& contentArgument = "");

    ~GuiLibretroPlayer();

    bool input(InputConfig* config, Input input) override;
    void update(int deltaTime) override;
    void render(const glm::mat4& parentTrans) override;
    std::vector<HelpPrompt> getHelpPrompts() override { return {}; }

private:
    GuiLibretroPlayer();

    bool start(const std::string& corePath, const std::string& romPath, std::string& error);
    void runFrames();
    void updateInput();
    void queueAudio();

    // Pause menu.
    void openMenu();
    void closeMenu();
    void menuInput(InputConfig* config, Input input);
    void activateMenuItem();
    void releaseAllInput();
    void renderGame(const glm::mat4& trans);
    void updateMenuLabels();
    void changeScreenOption(int item, int direction);
    void createTexture();
    void renderMenu(const glm::mat4& trans);
    // Builds the pause menu's entries (the light gun entry only for cores with one).
    void buildMenu();
    // The pause menu row of an entry, or -1 when it isn't shown.
    int menuRow(int item) const;

    // Touch screen and mouse, for cores that read a pointer, mouse or light gun (see
    // LibretroCore::PointerInput). The events are watched as SDL takes them in.
    static int pointerEventWatch(void* userdata, SDL_Event* event);
    void handlePointerEvent(const SDL_Event& event);
    void updatePointerInput();
    // games247: tilt and gyro for the core, from a controller's gyro, the device's own motion
    // sensors (a handheld PC, read through Windows), or failing that, the right stick.
    void updateMotionInput();
    void closeMotionSensors();
    // A place in the window (0 to 1 across it) in the core's screen coordinates. The touch is
    // offscreen when it's outside the game's picture.
    LibretroCore::Touch windowToCore(float x, float y);
    // Light gun mode (pause menu): plugs the core's light gun in, remembered for each game.
    void setLightgunMode(bool on, bool remember);
    void chooseLightgun();
    // Draws a menu panel: the title and entries, with the selected entry highlighted.
    void renderPanel(const glm::mat4& trans,
                     const std::shared_ptr<TextComponent>& title,
                     const std::vector<std::shared_ptr<TextComponent>>& items,
                     int selection);
    // Makes the title and entries of a menu panel, centred on the screen.
    void buildPanel(const std::string& title,
                    const std::vector<std::string>& labels,
                    std::shared_ptr<TextComponent>& titleComponent,
                    std::vector<std::shared_ptr<TextComponent>>& items);

    // The folder the cores look in for BIOS files.
    static std::string biosDirectory();
    // Adds the bios folder to the ROM path of a MAME command line, for the machine's own
    // files (gamecom.zip).
    std::string addBiosRomPath(const std::string& contentArgument);
    // MAME looks in the bios folder, so files it's missing are saved there.
    bool mSetsInBiosFolder {false};

    // Steps before the core is loaded: the load choice and the system ROM (see the top of this
    // file). Each step either shows a panel and returns true, or is done; if the game can't
    // start, mPreStartError says why.
    enum class PreStart {
        NONE,
        LOAD_CHOICE,
        FTP_CHECK,
        ROM_OFFER,
        DOWNLOADING,
        HDD_DOWNLOAD,
        CLOUD_CHECK,
        CLOUD_CHOICE,
        CLOUD_DOWNLOAD,
        // The PS3 system software: offered from Sony, downloading, and installing (the core
        // installs it when it starts, so this panel only stays up while that happens).
        FIRMWARE_OFFER,
        FIRMWARE_DOWNLOAD,
        FIRMWARE_INSTALL,
        // MAME parent and BIOS sets the game needs, downloaded from FTP storage after the
        // core said they were missing.
        SET_DOWNLOAD,
        // The Switch cores' keys and firmware, copied from the FTP storage's bios folder.
        SWITCH_SYNC
    };
    bool nextPreStartStep();
    // Runs the steps still to do, then starts the game if none of them shows a panel.
    void continuePreStart();
    void startPending();
    void choiceInput(InputConfig* config, Input input);
    void showPanel(PreStart step,
                   const std::string& title,
                   const std::vector<std::string>& labels);
    // The system ROM check, and its download from FTP storage.
    enum class SystemRom { NONE, AMIGA_KICKSTART, ATARI_TOS, XBOX_BIOS, PSX_BIOS, PS2_BIOS, SATURN_BIOS, MEGACD_BIOS,
                           PS3_FIRMWARE, NEOGEO_BIOS };
    std::string systemRomName() const;
    // Copies ROMs found under other names, then returns the files still missing.
    std::vector<std::string> missingSystemRoms() const;
    // What happens without the ROM: AROS for the Amiga, mPreStartError for the Atari ST, and
    // for the Xbox the blank hard disk image is downloaded if that's all that's missing.
    // Returns true if that shows a panel.
    bool noSystemRom(const std::vector<std::string>& missing);
    // Lists the FTP storage's bios folder (live, not the saved listing) for missing ROMs.
    void startFtpCheck(const std::vector<std::string>& missing);
    void finishFtpCheck();
    void startRomDownload();
    void finishRomDownload();
    PreStart mPreStart {PreStart::NONE};
    std::string mPreStartError;
    // The choices still to ask, in order (see the top of this file).
    struct LoadChoice {
        std::string option;
        std::vector<std::string> values;
        std::vector<std::string> labels;
        std::string title;
    };
    std::vector<LoadChoice> mLoadChoices;
    SystemRom mSystemRom {SystemRom::NONE};
    bool mSystemRomPending {false};
    int mChoiceSelection {0};
    // The load choice being asked.
    LoadChoice mLoadChoice;
    std::shared_ptr<TextComponent> mChoiceTitle;
    std::vector<std::shared_ptr<TextComponent>> mChoiceItems;
    std::string mPendingCorePath;
    std::string mPendingRomPath;
    std::string mAmigaModel;
    // Geolith's geolith_system_type and geolith_cd_system_type options (empty for the defaults).
    std::string mNeoGeoType;
    std::string mNeoGeoCdType;
    // From the FTP check: the missing files, every file in the server's bios folder (with
    // its folder inside it, if any), and that folder's name on the server.
    std::vector<std::string> mMissingRoms;
    std::vector<std::string> mFtpFiles;
    std::string mFtpBiosFolder;
    // Paths inside the server's bios folder.
    std::vector<std::string> mRomDownloads;
    std::thread mDownloadThread;
    std::atomic<bool> mDownloadCancel {false};
    std::atomic<bool> mDownloadDone {false};
    std::atomic<int> mDownloadIndex {0};
    int mShownDownloadIndex {-1};
    std::string mDownloadError;
    // The MAME sets (see SET_DOWNLOAD): their server file names, addresses and local paths.
    // Returns false if none of the missing sets are on the server.
    bool startSetDownload();
    void finishSetDownload();
    std::vector<std::string> mSetFiles;
    std::vector<std::string> mSetURLs;
    std::vector<std::string> mSetPaths;
    bool mSetsDownloaded {false};
    // The Switch cores' folder in the bios folder (eden or lichii, see SwitchFiles), and
    // whether it has been copied from FTP storage yet.
    std::string mSwitchFolder;
    bool mSwitchSynced {false};
    void startSwitchSync();
    void finishSwitchSync();
    std::atomic<long long> mSwitchDone {0};
    std::atomic<long long> mSwitchTotal {0};
    std::atomic<int> mSwitchFile {0};
    std::atomic<int> mSwitchFiles {0};
    // The Xbox's blank hard disk image, downloaded from xemu's GitHub releases.
    std::unique_ptr<HttpReq> mHddRequest;
    // games247: the core's system files zip being downloaded with mHddRequest (Dolphin.zip
    // and the like, see CoreManager::systemFilesFor), or "" for the Xbox hard disk.
    std::string mSystemFilesZip;
    bool mSystemFilesChecked {false};
    void finishHddDownload();
    // The PS3 system software from Sony's update server.
    void startFirmwareDownload();
    void finishFirmwareDownload();
    std::atomic<long long> mFirmwareDownloaded {0};
    std::atomic<long long> mFirmwareTotal {0};
    bool mFirmwareInstallShown {false};
    int mFirmwareInstallFrames {0};

    // Cloud saves (see CloudSaves.h). Checked once the game is loaded, before its first frame.
    void beginCloudSaves();
    void finishCloudStep();
    void resumeFromCloudState();
    // Starts (or continues) running the game after a cloud save step.
    void runGame();
    std::string mRomPath;

    // Handhelds get an LCD filter instead of the CRT one (see lcd.glsl).
    void setUpScreenType();
    bool filterOn() const;
    void addGhosting(const std::vector<uint8_t>& frame, unsigned int width, unsigned int height);
    bool mHandheld {false};
    // Renderer::ShaderFlags LCD_* colour profile for the console's screen.
    unsigned int mLcdFlags {0};
    // Older LCDs were slow to change, so moving things left a faint trail. Some games rely
    // on it, flickering sprites on alternate frames to make them look see-through.
    bool mLcdGhosting {false};
    std::vector<uint8_t> mGhostFrame;
    unsigned int mGhostWidth {0};
    unsigned int mGhostHeight {0};
    // The MAME core repeats pixels for some machines, which the CRT filter handles badly.
    PixelDoubling mPixelDoubling;
    bool mUndoPixelDoubling {false};

    std::string mCloudSystem;
    std::thread mCloudThread;
    std::atomic<bool> mCloudCancel {false};
    std::atomic<bool> mCloudDone {false};
    bool mCloudOk {false};
    std::string mCloudError;
    CloudSaves::CheckResult mCloudResult;
    // Save and upload when the game is quit: only after a successful check, so an
    // unreachable server can't lead to an older save replacing a newer one there.
    bool mCloudUpload {false};
    // The game has run at least one frame.
    bool mGameRan {false};
    // True once the player is on screen (it can be deleted before that if the game can't
    // start).
    bool mShown {false};
    // Finds the part of the latest frame that isn't black border, see mAutoCrop.
    void updateAutoCrop();

    // games247: N64 and Saturn games often draw inside a black border that differs from game
    // to game.
    // When this is on, edges that have stayed black since the game started are cropped off.
    // The area kept only ever grows, so the picture never cuts into anything the game has
    // drawn.
    bool mAutoCrop {false};
    // False for cores whose save states hang (xemu on OpenGL waits 30 seconds, then fails).
    bool mCanSaveStates {true};
    int mCropFrameWidth {0};
    int mCropFrameHeight {0};
    // What the game has drawn so far: left/top inclusive, right/bottom exclusive.
    int mContentLeft {0};
    int mContentTop {0};
    int mContentRight {0};
    int mContentBottom {0};
    int mCropCheckCounter {0};

    // games247: SNES games like Street Fighter II and Star Fox draw black bars around the
    // picture during play, but not on their title and menu screens. When this is on, black rows
    // and columns at each edge (each cropped on its own, up to a quarter of the height or
    // width) are cropped once they've been there for a second, and the crop eases back out as
    // soon as the game draws into them. All-dark frames (fades) are ignored.
    bool mLetterboxCrop {false};
    void updateLetterboxCrop();
    // The edges, in the order of the arrays below.
    enum LetterboxEdge { TOP, BOTTOM, LEFT, RIGHT };
    // Rows or columns cropped off each edge: aimed for, and shown (easing towards it).
    int mLetterbox[4] {};
    float mLetterboxShown[4] {};
    // A larger crop seen, and in how many checks in a row.
    int mLetterboxCandidate[4] {};
    int mLetterboxSeen {0};
    int mLetterboxFrameWidth {0};
    int mLetterboxFrameHeight {0};
    // When the bars measured were last logged.
    unsigned int mLetterboxLogTime {0};

    // games247: a fixed crop to the middle of the frame (games247_crop_size = "256x192" in
    // the core's option file), for computers whose border is the same in every game. With
    // games247_border_while_loading = "enabled", the border slides back in while it's busy
    // (the coloured stripes of a tape loading) and out again once it has been still for a
    // couple of seconds.
    int mFixedCropWidth {0};
    int mFixedCropHeight {0};
    // Where the crop starts; -1 centres it ("WxH+X+Y" sets these).
    int mFixedCropX {-1};
    int mFixedCropY {-1};
    // With games247_crop_follow = "enabled", it opens where the game keeps a picture in the
    // border, for machines whose games can draw out to the edges. "vertical" does that for
    // the top and bottom only, always cropping the sides.
    BorderCrop mBorderCrop;
    bool mBorderWhileLoading {false};
    // 0: cropped, 1: the whole frame.
    float mBorderAmount {0.0f};
    Uint32 mBorderBusyTime {0};
    bool mBorderBusySeen {false};
    void checkBorderBusy();

    std::unique_ptr<LibretroCore> mCore;
    std::shared_ptr<TextureResource> mTexture;
    bool mTextureEmpty {true};
    FileData* mGame;

    SDL_AudioDeviceID mAudioDevice;
    size_t mAudioBytesPerFrame;

    Uint64 mLastTime;
    double mTimeAccumulator;
    // Variable refresh rate (the "VariableRefreshRate" setting): with VSync off, the player
    // waits until each game frame is due and runs exactly one, so every frame is shown once
    // and a VRR display refreshes at the game's own rate. mNextFrameTime is when the next
    // one is due (performance counter).
    bool mVrr {false};
    Uint64 mNextFrameTime {0};
    // Waits until mNextFrameTime, then moves it on by one frame (made longer or shorter by
    // speed, the audio buffer's nudge).
    void waitForNextFrame(double speed);

    bool isScancodeDown(SDL_Scancode scancode) const;

    // Controller buttons held, per input device, as RETRO_DEVICE_ID_JOYPAD_* bitmasks.
    // "Latched" holds presses not yet seen by the core, so quick taps aren't lost.
    std::map<int, uint16_t> mControllerState;
    std::map<int, uint16_t> mControllerLatched;
    std::map<int, int> mDevicePorts;

    // Keyboard state from key events, indexed by SDL scancode.
    std::array<bool, SDL_NUM_SCANCODES> mKeysHeld;
    std::array<bool, SDL_NUM_SCANCODES> mKeysLatched;
    std::vector<bool> mPreviousKeys;
    // BBC Micro discs on the MAME core boot the way a real BBC does, with SHIFT held as it
    // starts (SHIFT+BREAK): SHIFT is held while this counts down from the second frame.
    // Typing *CAT instead can hang MAME on discs whose title holds control codes.
    int mBootShiftFrames;
    // MAME's BBC Micro analogue joystick (-analogue acornjoy) only follows a stick, so the D-pad
    // pushes the stick all the way, and a stick near its centre counts as centred, since the
    // joystick doesn't spring back by itself.
    bool mDpadAsStick;

    bool mCloseRequested;

    bool mPaused {false};
    int mMenuSelection {0};
    // The pause menu's entries (MenuItem values), in the order shown.
    std::vector<int> mMenuOrder;

    struct Finger {
        SDL_FingerID id;
        float x;
        float y;
        Uint32 downTime;
        bool up;
    };
    std::mutex mPointerMutex;
    std::vector<Finger> mFingers;
    bool mMouseSeen {false};
    float mMouseX {0.0f};
    float mMouseY {0.0f};
    int mMouseDeltaX {0};
    int mMouseDeltaY {0};
    unsigned int mMouseHeld {0};
    unsigned int mMouseLatched {0};
    std::array<Uint32, 3> mMouseDownTime {};
    bool mPointerWatch {false};

    // Motion (see updateMotionInput).
    bool mMotionStarted {false};
    bool mSensorSubsystem {false};
    SDL_Sensor* mDeviceAccel {nullptr};
    SDL_Sensor* mDeviceGyro {nullptr};
    int mMotionController {-1}; // Instance ID of the controller whose gyro is in use.
    std::string mMotionSource;
    uint64_t mMotionTicks {0};
    float mStickRoll {0.0f};
    float mStickPitch {0.0f};
    int mMotionReadings {0};
    uint64_t mMotionLogAt {0};
    LibretroCore::Touch mLastGun {0, 0, true};
    // Where the game's picture was last drawn, and the part of the core's frame it shows.
    float mPictureX {0.0f};
    float mPictureY {0.0f};
    float mPictureWidth {0.0f};
    float mPictureHeight {0.0f};
    float mPictureU0 {0.0f};
    float mPictureV0 {0.0f};
    float mPictureU1 {1.0f};
    float mPictureV1 {1.0f};
    // Light gun mode: the core's light gun types, the one used, and whether it's plugged in.
    // mLightgunAuto is for cores whose own option already uses touch and the mouse as a gun.
    std::vector<LibretroCore::LightgunType> mLightgunTypes;
    int mLightgunChoice {-1};
    bool mLightgunOn {false};
    bool mLightgunAuto {false};
    std::vector<std::shared_ptr<TextComponent>> mMenuItems;
    std::shared_ptr<TextComponent> mMenuTitle;
    std::string mStatePath;
    bool mInputUnblocked {false};
    Uint64 mStatsStart {0};
    int mStatsFrames {0};
};

#endif // GAMES247_GUI_LIBRETRO_PLAYER_H
