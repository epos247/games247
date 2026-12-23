# games247 release notes

What's new in each release, newest first. The update prompt shows the sections for every
release newer than the installed one, and each GitHub release uses its own section as its
description.

Add a `## <version>` section (the tag without the `v`) before tagging a release. Each line
starting with `- ` is one note; keep them short and written for players.

## 4.0.0-beta.64
- Scraped media (covers, screenshots, videos, manuals and so on) is now shared through the FTP storage. What you scrape is uploaded in the background to a scraped_media folder on the FTP, and uploads that aren't finished when you quit carry on next time.
- When you highlight a game that's missing media, it's downloaded from the FTP if it's there. The scraper also looks on the FTP first and only gets the media from the website if it's not there.
- Scraping a single game from its metadata editor always uses the website and replaces the media on the FTP, so you can correct wrong media.
- Main menu > FTP storage has a switch for this (Share scraped media, on by default), and can upload or download all media in one go.

## 4.0.0-beta.63
- When a MAME game can't start because files are missing, the message now says which zip they belong in (for example gamecom.zip for Game.com games).
- System files that MAME needs for computers and consoles, such as gamecom.zip, are now kept in the bios folder instead of with the games, so they don't show up in the games list. Put them in the bios folder on your FTP storage and they're downloaded when a game needs them.

## 4.0.0-beta.62
- Atari 800, XL, XE and 5200, and Amstrad GX4000: the border crop now stays still. Before, the picture could keep zooming in and out while something moved through the border.

## 4.0.0-beta.61
- Atari 800, XL, XE and 5200: the border around the picture is now removed. Games that draw into the border are still shown in full.

## 4.0.0-beta.60
- Amstrad GX4000: the second fire button now works, on B (also X and RB). A is the first fire button.
- Amstrad GX4000: the border around the picture is now removed. Games that draw out to the edges are still shown in full.

## 4.0.0-beta.59
- Fixed Amstrad GX4000 cartridge games (.cpr, also zipped) not starting with Caprice32.

## 4.0.0-beta.58
- Fixed the joystick being held to the right in BBC Micro games on the MAME core. Other MAME games with an analogue stick should no longer be pulled to a corner either.
- MAME core games made for an upright monitor, such as Breakout, are no longer shown lying on their side.
- The CRT filter is a little softer on MAME core games whose pixels arrive doubled, such as BBC Micro games, so it looks closer to the other cores.

## 4.0.0-beta.57
- BBC Micro games on the MAME core: the D-pad now works as the joystick, and the analogue stick counts as centred when it's near the middle, so the joystick no longer drifts.
- BBC Micro games on the MAME core fill the screen without the cassette motor and caps/shift lock lights underneath.

## 4.0.0-beta.56
- Fixed games247 crashing as some copy-protected BBC Micro .fsd discs start on the MAME core (Arcadians, for one). The disc's unreadable tracks, which MAME can't load safely, are handed to it as blank tracks.

## 4.0.0-beta.55
- Fixed BBC Micro disc games on the MAME core freezing games247 after typing *CAT (Arcadians, for one). Discs now boot as on a real BBC, with SHIFT held as it starts, instead of *CAT and *EXEC !BOOT.

## 4.0.0-beta.54
- Fixed games247 crashing when a MAME core game starts after downloading the files it needs (such as bbcb.zip for BBC Micro games). A core that failed to load a game is now started again from a fresh copy.

## 4.0.0-beta.53
- MAME core games that need another MAME set (such as bbcb.zip for BBC Micro games) now also find it in the bios and mame folders, on this computer or in the FTP storage, and copy or download it next to the game.
- Games that were saved in the game list under their file name now show their full MAME name (Airwolf instead of airwolf). Names you've edited or scraped are kept.

## 4.0.0-beta.52
- BBC Micro tape games (.uef and .csw, also zipped) now show up and start with the MAME core, which loads them with *TAPE and CHAIN"". Tapes load at the real speed.
- BBC Micro .fsd discs (copy-protected originals) and .img discs, also zipped, start with the MAME core instead of saying they aren't compatible with b2. .ssd and .dsd discs still use b2.
- BBC Micro and Electron games in MAME software list sets (short names such as magicmus.zip) are listed by their full names (Magic Mushrooms), as arcade games are. Names you've edited or scraped are kept.
- The MAME core needs the BBC's system files (bbcb.zip, saa5050.zip and bbc_acorn8271.zip) in the bbcmicro roms folder.

## 4.0.0-beta.51
- Neo Geo games with Geolith check for the BIOS (aes.zip or neogeo.zip) before starting. A BIOS next to your games or in the FTP storage's bios folder is copied or downloaded, and with only neogeo.zip the game runs as the arcade machine. If none can be found, it says which file to add instead of failing to start.

## 4.0.0-beta.50
- GameCube and Wii: Dolphin's system files (fonts, game settings and more) are downloaded automatically before the first game, as RetroArch's system files downloader does. Without them some games could crash. PPSSPP, blueMSX, ScummVM, ECWolf and DirkSimple get theirs the same way.
- If games247 closes unexpectedly during a game, the log is now more likely to say why, including when a core closes it itself.

## 4.0.0-beta.49
- BBC Micro games start in the built-in player with the b2 core (no BIOS needed), instead of asking for standalone MAME.
- More systems run in the built-in player instead of a standalone emulator: Macintosh (Mini vMac), PICO-8 (Retro8), Windows 3.x and 9x (DOSBox-Pure) and Wii U (Cemu core).
- Adam, Archimedes, CoCo, Dragon 32, Tano Dragon, Electron, FM-7, Oric and TI-99 now use the MAME core in the built-in player. They need MAME's system files (for example oric1.zip) in the system's roms folder, as standalone MAME did. The standalone emulators are still there as alternatives.

## 4.0.0-beta.48
- Motion controls in the built-in player: tilt and gyro games such as WarioWare: Twisted!, Yoshi Topsy-Turvy and WarioWare Gold now get motion from a controller with a gyro (DualSense, DualShock 4, Switch Pro, Joy-Cons) or from a handheld PC's own motion sensors.
- Without any motion sensor, the right stick tilts and turns the console instead: left and right turn it like a steering wheel, up and down tip it forwards and back.

## 4.0.0-beta.47
- The menu music fades back in after you leave a game, instead of starting straight away.
- New setting, Hide light gun crosshairs (next to the VRR setting): light gun games start without a crosshair, handy on touch screens. MAME's own crosshair can't be turned off, but it hides itself when the gun isn't moving.
- If games247 closes unexpectedly, the log now says where, even after playing a game whose core (such as MAME) put its own crash handling in place.

## 4.0.0-beta.46
- Touch screens in the built-in player: tap the DS and 3DS bottom screen and the game gets the touch where your finger lands. The mouse works too, with its left button.
- Light gun games: tap the screen (or click) to fire at that spot; a tap outside the picture, or the right mouse button, reloads. Arcade gun games in MAME work straight away.
- New pause menu entry, Light gun, for consoles with a light gun (Master System, NES, SNES, Mega Drive, PlayStation and others): turn it on to plug the gun in. It's remembered for each game.

## 4.0.0-beta.45
- 22 new systems that run in the built-in player: Commodore PET (pet) and CBM-II (cbm2), Commander X16 (x16), Enterprise 64/128 (enterprise), Elektronika BK (bk), Galaksija (galaksija), Philips P2000T (p2000t), NUON (nuon), Epoch Cassette Vision (cassettevision), Mattel HyperScan (hyperscan), Bandai Playdia (playdia), GameTank (gametank), Aquaplus P/ECE (piece), Dingoo A320 (dingoo), Sega VMU (vmu), PocketStation (pocketstation), Tamagotchi (tamagotchi), TI-83 (ti83), CHIP-8 (chip8), MicroW8 (microw8), chiptune music (music) and CD+G karaoke (karaoke). The name in brackets is the roms folder.
- Some of the new systems need system files in the bios folder: X16 (x16/rom.bin), NUON (nuance/bios.cof, minibios.cof, minibiosX.cof), HyperScan, TI-83 (ti83se.rom, ti83plus.rom or ti83.rom) and PocketStation (pocketstation.bin).
- New menu music: Monty on the Run.

## 4.0.0-beta.44
- Commodore 128: a new system (roms folder c128) that runs games in the built-in player with the VICE x128 core, or in standalone VICE (x128.exe).

## 4.0.0-beta.43
- Nintendo Switch 2: games in .nup format now show in the switch2 game list and run with Lichii.

## 4.0.0-beta.42
- Switch and Switch 2: before a game starts in the built-in player, the keys and firmware are copied from the FTP storage's bios folder (bios/eden for Eden, bios/lichii for Lichii): keys/prod.keys, keys/title.keys and the firmware .nca files in nand/system/Contents/registered. Only files that are missing or have changed are downloaded.

## 4.0.0-beta.41
- FTP storage: games that are folders, such as PS3 games (Game.ps3), can now be removed from this computer with Remove from this computer. The whole folder is uploaded and checked first, and it downloads again when you play it.
- Mega-CD: the built-in player now finds the Mega-CD BIOS the game needs (bios_CD_U.bin, bios_CD_E.bin or bios_CD_J.bin). BIOS files under other names are copied to those names, and a missing one can be downloaded from the FTP storage's bios folder.

## 4.0.0-beta.40
- Less stutter from disk access in the built-in player: PlayStation, Saturn, PC Engine CD and PC-FX games now load the whole disc into memory when they start (a few seconds longer to start), so they don't read the disk while you play.
- The built-in player keeps more sound queued (about 130 ms), so short hold-ups no longer crackle or stutter, and it recovers straight away after a longer one.
- games247 runs at above normal priority while a game is playing, and its background work (FTP listing, cloud save uploads) runs at low priority so it can't hold the game up.

## 4.0.0-beta.39
- PlayStation 2: games now draw with Vulkan instead of OpenGL, so 2D graphics (menus, HUDs, sprites) that were missing on AMD graphics show again. PCs without Vulkan still use OpenGL.

## 4.0.0-beta.38
- New option for games on this computer that are also in FTP storage: game options > Remove from this computer. games247 checks the FTP server has the same file first. If it does, the local file is removed and the game stays in the list with its cloud symbol, downloaded again when played. If it doesn't, games247 offers to upload it to the FTP storage before removing it.
- MAME: arcade games that need other files, such as a BIOS (PlayChoice-10, Neo Geo) or their parent game, now download them from the same FTP storage folder when they're missing, then start.
- MAME: computers and consoles run through the MAME core (Apple II and others) can now load their games in the built-in player.

## 4.0.0-beta.37
- Nintendo Switch 2: a new system (roms folder switch2) that runs games in the built-in player with the Lichii core, taken from the FTP storage's cores folder (lichii_libretro.dll or lichii_libretro.dll.zip). Lichii needs your prod.keys in bios\lichii\keys, and firmware for most games.
- Nintendo Switch 2: when the Lichii core isn't in the FTP storage, or can't run the game, the game opens in standalone Lichii (Emulators\lichii\lichii.exe). "Lichii (Standalone)" can also be chosen as the emulator.

## 4.0.0-beta.36
- Nintendo Switch: games can run in the built-in player with the Eden core, taken from the FTP storage's cores folder (eden_libretro.dll or eden_libretro.dll.zip). Eden needs your prod.keys in bios\eden\keys, and firmware for most games.
- Nintendo Switch: when the Eden core isn't in the FTP storage, or can't run the game, the game opens in standalone Eden as before. "Eden (Standalone)" can still be chosen as the emulator.

## 4.0.0-beta.35
- Emulator cores can be kept in a "cores" folder in the FTP storage, next to the system folders, under their usual file name, as they are or zipped (for example eden_libretro.dll or eden_libretro.dll.zip). games247 downloads a core from there first, before libretro's servers, so cores that aren't on libretro's servers can be used. When the file there changes, games247 updates the core before the next game that uses it.

## 4.0.0-beta.34
- New option for VRR (FreeSync or G-Sync) displays: Other Settings > Variable refresh rate (VRR) for games. While a game runs in the built-in player, VSync is turned off and each game frame is shown exactly once, as soon as it's ready, so the display refreshes at the game's own rate (60, 50...) for smoother movement and quicker controls. Menus keep VSync. Leave it off on displays without VRR, where the picture would tear. FreeSync must be on in AMD Software.

## 4.0.0-beta.33
- PlayStation 3: games run in the built-in player with the RPCS3 core, downloaded the first time like other cores. Games can be disc folders (with PS3_DISC.SFB inside, for example "Game.ps3"), installed game folders, ISOs or .pkg files.
- PlayStation 3: the console's firmware (PS3UPDAT.PUP) is needed. If it isn't in the bios folder or the FTP storage's bios folder, games247 offers to download it from Sony (about 200 MB). The first game then takes a minute or two while the firmware is installed.
- PlayStation 3: the first time a game runs it is slow and stutters while RPCS3 prepares it; a note on the screen says so. There are no save states for PS3 games.
- BIOS files in folders inside the FTP storage's bios folder are now found up to three folders down, such as bios/pcsx2/bios/scph70004.bin for the PS2.

## 4.0.0-beta.32
- SNES: the border crop also crops black bars at the sides, as in Star Fox.

## 4.0.0-beta.31
- SNES: the border crop also works when the bars at the top and bottom are different heights, as on Street Fighter II's fighter select screen and fights. The log notes the bars it finds.

## 4.0.0-beta.30
- SNES: the black bars some games draw above and below the picture during play (Street Fighter II and other fighting games) are cropped and the picture is stretched taller to fill their space. It goes back to normal on screens that use the full height.

## 4.0.0-beta.29
- ZX Spectrum: each time a game starts you choose the machine to run it on: Spectrum +2 (the default), 128K or 48K. Tape games then ask for the loading speed as before.

## 4.0.0-beta.28
- Emulator cores update themselves. games247 checks the libretro build server for newer builds when it starts, and when you start a game whose core has one, it downloads the update first ("UPDATING EMULATOR ..."). Press B to skip the update; if the download fails, the game starts with the core you already have. Turn it off in Other Settings > Update emulator cores automatically.
- Xbox: leaving a game no longer waits 30 seconds for a save state, which the Xbox core can't make, and Xbox games no longer offer to resume from one.
- Xbox: black borders around the picture are cropped, as for N64, Saturn and PS2.
- When a core refuses to start a game, the message gives the core's reason. The Xbox core can only run one game until games247 is restarted.

## 4.0.0-beta.27
- Console game lists show one entry for the regional versions of a game, such as "Sonic the Hedgehog (E)", "(USA)" and "(J)". The list shows your region's version, and starting the game lets you choose another. Discs, betas, prototypes and demos stay separate entries. Turn it off in Other Settings > Show regional versions as one game.

## 4.0.0-beta.26
- Xbox: the screen no longer freezes on the loading screen when a game starts. The xemu core now draws with OpenGL; on Windows with AMD graphics its Vulkan renderer froze the whole games247 screen while the game ran behind it. Vulkan can still be chosen with `xemu_renderer = "vulkan"` in your own copy of xemu_libretro.opt in cores/options.

## 4.0.0-beta.25
- Xbox: the picture no longer stops on AMD graphics while the game carries on. The xemu core's Vulkan "fast paths", which break on AMD, are switched off.
- Cloud saves: when a game's state can't be saved, an older state file is no longer uploaded in its place.

## 4.0.0-beta.24
- Arcade game lists show each game once instead of every version of it. Starting a game with several versions on disk (World, USA, Japan...) asks which one to play. Switch it off with "Show arcade clones as one game" in the menu's Other Settings.

## 4.0.0-beta.23
- PlayStation 2 games run in games247 with the LRPS2 core. Put a PS2 BIOS from your own console in the bios folder (any name) or on the FTP storage; games247 finds it and offers to download it.
- PlayStation 2 games fill the screen: black borders are cropped automatically.
- Analog sticks: pushing a stick all the way up or left no longer flips it the other way in some games (Xbox 360).

## 4.0.0-beta.22
- Sega Saturn: games247 checks for the Saturn BIOS and offers to download it from the FTP storage's bios folder. BIOS files under any name are recognised.
- Sega Saturn games fill the screen: black borders around the picture are cropped automatically, as for the N64.

## 4.0.0-beta.21
- Xbox and Xbox 360: games247 no longer waits on the core's picture while the core is still drawing, which could freeze the game on a black screen and then close games247.
- If games247 ever closes unexpectedly, the log file says where it happened.

## 4.0.0-beta.20
- Game Boy games show the green of the original Game Boy screen instead of grey.
- PlayStation: games247 checks for the BIOS and offers to download it from the FTP storage's bios folder. BIOS files under any name are recognised.
- Xbox, Amiga, Atari ST and PlayStation: BIOS files on the FTP storage are found in folders inside the bios folder (such as bios/xemu) and straight after they're uploaded.

## 4.0.0-beta.19
- N64 and other 3D games: saving or loading a state no longer makes the picture disappear.

## 4.0.0-beta.18
- Original Xbox games run in games247 with the xemu core. Put your Xbox BIOS and MCPX boot ROM in the bios folder (any name) or on the FTP storage; the blank hard disk is downloaded for you.
- Xbox 360 games run in games247 with the Xenia Edge core (needs a Vulkan graphics card).
- The built-in player supports Vulkan cores.
- Save states and game saves sync between computers through the FTP storage.
- The update prompt shows what's new.
- Handhelds (Game Boy, Game Gear, Lynx and more) get an LCD screen filter with the colours and motion blur of the real screens. Switch it off in the pause menu.

## 4.0.0-beta.17
- Amstrad CPC games in zip files start automatically instead of stopping at BASIC.
- Atari ST: joypad buttons match the C64 and Amiga (A fire, B up, Y space, X autofire).
- Atari ST: the artificial floppy drive noise is off.

## 4.0.0-beta.16
- Atari ST: games247 checks for the TOS ROM and offers to download it from the FTP storage's bios folder.
- Amiga: X is the second fire button.

## 4.0.0-beta.15
- Amiga: choose the Amiga 1200, 600, 500+ or 500 when a game starts.
- Amiga: the Kickstart ROMs are checked and can be downloaded from the FTP storage.
- Amiga: C64-style joypad controls.

## 4.0.0-beta.14
- Amstrad CPC: C64-style controls, border cropping and a choice of fast or real-speed tape loading.

## 4.0.0-beta.13
- ZX Spectrum: C64-style controls and the border shows while a tape loads.
- Updates install with one press.

## 4.0.0-beta.12
- N64: black borders are cropped automatically.

## 4.0.0-beta.11
- FTP storage: the game list loads from a saved listing and is checked in the background, with retries and a cloud symbol for games not downloaded yet.

## 4.0.0-beta.10
- N64 on Windows: fixed graphics cores that need a particular OpenGL version.
