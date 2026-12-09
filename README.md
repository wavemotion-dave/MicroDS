![image](./png/micro-ds.png)

# MicroDS
A Tandy MC-10 Micro Color Computer emulator for the DS/DSi/XL/LL

The Tandy MC-10 computer was produced starting in 1983 and discontinued only a year later. With only 4K of RAM (plus a 16K RAM expansion available), it was designed
to compete with entry-level machines of the era. It had the same Video Display Graphics (VDG) chip of the Tandy CoCo line and a similar (but not exact) CPU, it is
often looked at as the 'little brother' (sadly, sometimes the 'red-headed step-child') of the CoCo 1/2.  The machine found itself a bit too underpowered in a world
where more capable machines were coming down in prices quickly. It's unknown how many of these little machines were sold, but it is unlikely there are more than
250,000 of these floating about.

![image](./png/splash.png)

# Donations Welcome (but never required!)

These hobby emulators have been a labor of love. An embarassing amount of development time has gone into it as I've strived to provide an enjoyable retro experience on the DS handheld. It's free to use and always will be, however if you feel inclined to buy me a virtual coffee for the effort, that would be beyond amazing!

[<img src="https://github.com/user-attachments/assets/ab67686c-2168-46a3-b39f-77b5f5fef5d0">](https://ko-fi.com/wavemotiondave)

Features :
-----------------------
* Tandy MicroColor Computer MC-10 emulation with solid MC6803 CPU core.
* 4K Internal RAM + 16K External Expansion RAM for 20K total (+128 byte CPU RAM).
* Optional 8K Internal RAM to allow rendering of CG6/RG6 video modes.
* Optional memory expansion to 32K in machine configuration.
* Optional emulation of the MCX-128 peripheral with MCXBASIC 2.1
* Optional emulation of the MCX32-SD peripheral with MCXBASIC 3.1 and SD file support.
* Optional Alice 4K emulation with RAM expansion (total of 20K RAM) and loading of .k7 files.
* Cassette (.C10) support for loading games and programs. For the MCX32-SD, loading .BIN and .BAS is also allowed.
* Save/Load Game State (one slot).
* Favorites system - press SELECT when viewing game titles to mark as Like (yellow heart) or Love (red heart).
* CPU Speed overclock up to 130% to speed up some of the older BASIC programs.
* LCD Screen Swap (press and hold L+R+X during gameplay).
* LCD Screen snapshot - (press and hold L+R+Y during gameplay and the .png file will be written to the SD card).
* Virtual keyboard stylized to the MC-10 with the ability to map any keyboard key to DS buttons.
* Full speed, full sound and full frame-rate even on older hardware.

Copyright :
-----------------------
MicroDS is Copyright (c) 2025-2026 Dave Bernazzani (wavemotion-dave)

This is a derivative work of Dragon 32 Emu Copyright (c) 2018 Eyal Abraham (eyalabraham)
which can be found on github:

https://github.com/eyalabraham/dragon32-emu

The dragon32-emu graciously allows modification and use via the lenient MIT Licence.

As far as I'm concerned: as long as there is no commercial use (i.e. no profit is made),
copying and distribution of this emulator, it's source code and associated readme files,
with or without modification, are permitted in any medium without royalty provided this
copyright notice is used and wavemotion-dave and eyalabraham are thanked profusely.

Royalty Free Music for the opening jingle provided by Anvish Parker

lzav compression (for save states) is Copyright (c) 2023-2025 Aleksey
Vaneev and used by permission of the generous MIT license.

The MicroDS emulator is offered as-is, without any warranty.

Credits :
-----------------------
I'd like to thank Mike Tinnes for his efforts on the MC-10 Javascript emulator (https://github.com/mtinnes/mc-10)
which I used a sort of reference point when I couldn't find the details I needed in the official documentation.

And also Eyal Abraham (eyalabraham) for his work on the dragon-emu which was a nice clean codebase to start with
so I didn't have to re-invent the wheel for the core.

MCX32-SD support was decoded brilliantly by phiber1 and is documented here: https://github.com/phiber1/vmc10-linux/blob/main/docs/MCX32-SD_protocol.md

And lastly to Jim Gerrie and Greg Dionne - pillars of the MC-10 community who were kind enough to help me
through some thorny issues with my emulation.

BIOS/BASIC Files Needed :
-----------------------

You will need the MICROBASIC ROM which must be named either MC10.BIN or MC10.ROM (CRC32 of 11fda97e -- same file, just
different naming conventions) and it must be placed in the same directory as the emulator or else /roms/bios

Optionally you can include ALICE4K.ROM (CRC32 of f876abe9) for Alice 4K emulation. This will allow you to load .k7 tape files.

MCX-128 and MCX32-SD Files:
-----------------------

The MCX-128 was an add-on expansion for the MC-10 released in 2015 by Darren Atkinson.

The MCX32-SD was an add-on expansion for the MC-10 released in 2020 by Darren Atkinson.

For MCX-128: the 16K ROM binary file named "mcx128.bin" needs to be included in the same /roms/BIOS directory. You can find this file buried on the MCX Wares blog.
The MCX-128 uses the selected VIDEO MEM setting for its internal RAM window: 4K maps $4000-$4FFF as internal RAM, while 8K maps $4000-$5FFF.

For MCX32-SD: the 128K MCX32-SD binary file named "mcx32-sd.bin" needs to be included in the same /roms/BIOS directory. As this file is not easy to come
by, you can simply drop the unzipped (57K) "MCXBASIC 3.1" installer file directly from the designer's MCX Wares website: https://mcxwares.blogspot.com/

The next time you run the Micro-DS emulator, it will unpack that "MCXBASIC 3.1" file in /roms/BIOS into the proper 128K binary: mcx32-sd.bin

The MCX-128 and MCX32-SD design, hardware, firmware and MCX BASIC are the work of Darren Atkinson and those copyrights remain his. Do not distribute those files.

Loading Games :
-----------------------
This MC-10 emulator supports .C10 cassette files and .k7 tape files (if ALICE 4K emulation enabled). Pick these files and press START to load them.
These are the most popular format to find on the web for the MC-10 or Alice 4K machines.

If you have the MCX32-SD expansion installed, you also can directly load .BIN and .BAS files. Simply pick those files and press START to load them once the BASIC prompt is available.

![image](./png/mainmenu.png)

Standard MC-10 Games/Programs come in two main varieties: BASIC and Machine Language. Each requires a different LOAD command in MICROBASIC.
The emulator tries to take a 'best guess' as to what kind of program is being loaded and is generally 95% accurate... but you
can override this on a per-game configuration basis.

Loading a machine code language program vs a BASIC program:

```
CLOADM
EXEC

CLOAD
RUN
```

You can press the START button to automatically issue the load command once you've gotten to the main MICROBASIC screen:

![image](./png/emuscreen.png)

If the game does not automatically run, you can try pressing the SELECT button to issue the RUN command directly.

Configuration Options :
-----------------------
MicroDS includes global options (applied to the emulator as a whole and all games) and game-specific options (applied to just the one game file that was loaded).

By default, the emulated machine is an MC-10 with the 16K RAM expansion (so 20K RAM total) which, while not the "stock 4K machine" is a very common configuration out in the wild.

These are the various machines available for emulation:

- MC-10 with 20K RAM (4K Internal and 16K Expansion). The RAM covers $4000 to $8FFF (IO after that)
- MC-10 with 32K RAM (Ken Willmott Mod) with RAM contiguous from $4000 to $BFF0 (IO after that)
- ALICE with 20K RAM (4K Internal and 16K Expansion) - Same as the MC-10 version above.
- MCX-128 with 128K RAM (two banks of 64K with the ability to have the video memory in a separate bank)
- MCX32-SD with 32K RAM (non-continuous with ~8K under $2000 and another 24K from $5000-$AFFF)
 
In addition, you can set the internal RAM from 4K to 8K to allow for more complex graphic modes... in which case the MCX32-SD would cover from $6000 up.

The emulator tries to guess what files might need the MCX-128 or MCX32-SD expansions but newer homebrews won't automatically detect correctly - be sure to set the right machine for the game you are trying to play.


Key Mapping Options :
-----------------------
Each game can individually configure any of the 10 DS buttons (D-PAD, ABXY, L/R) to a single keyboard button. The default is for the D-PAD
and Button A to replicate the Cursors (AWSX) but you can configure as you like. Pressing the X button on this screen will toggle between some preset defaults for common key
maps - such as WASD.

The START key is special - it will issue the one of the various LOAD commands to save typing.
The SELECT key is special - it issues the *RUN* command to MICROBASIC to save typing.

Keyboards :
-----------------------
The emulator supports a virtual touch-screen version of the MC-10 keyboard. Note that due to the limitations of the DS touch-screen where only one key can be
pressed at a time, the SHIFT and CONTROL keys works like a temporary toggle. Press it and then the next key you press will be SHIFT-ed or CONTROL-ed.

![image](./png/kbd.png)

Screenshot and Screen Swap:
-----------------------
Pressing and holding the L/R shoulder buttons plus X will exchange the top and bottom screens. However, only the bottom screen is touch-sensitive so you would still need to press on the bottom screen to make the touch screen work.

Pressing and holding the L/R shoulder buttons plus Y will create a screen snapshot of the game screen. It will be time/date stamped and written to the SD card in the same directory as the game file.

MCX-128 and MCXBASIC:
-----------------------
MCX-128 emulation is available with the 16K MCX.BIN external ROM (2.1 from Darren Atkinson released in 2011). For any game that needs it, go into configuration for that game and select the machine type of "MCX-128".

![image](./png/mcx.png)

The more useful menu item here is (1) MCX BASIC which provides the extended BASIC command set with the 32K memory model and is generally well supported by this emulation. 
The MCX BASIC - LARGE model and programs using the MCX RAM banks are supported by swapping the full P0 and P1 RAM windows and all four MCX ROM-map modes are supported. This is somewhat slow but there was no need to hamper the otherwise fast emulation for the one or two games that need this banking.

MCX32-SD:
---------
MCX32-SD mode emulates the SD-card controller registers and MCX BASIC file commands. The directory containing the selected game acts as the card root. It supports `.BAS`, `.BIN`, `.ARY`, `.SCR`, `.DAT`, and `.C10`/`.K7` cassette-format files; BASIC and cassette files are converted as needed. File sizes on the SD are limited to 64K. WAV files are not supported. Flash writes are not supported.

![image](./png/mcx32-sd.png)

Known Issues and Limitations:
-----------------------
* Frames are drawn in their entirety on the VSYNC meaning that any demos that utilize split-screen techniques will not run correctly. Very few things will try to do this - but the very recent Planet Zorp does and will not run properly.
* Cassette (.C10 and .K7) files are read-only. No write-back is supported. MCX32-SD supports normal read/write of files backed to the SD card.

Compile Instructions :
-----------------------
gcc (Ubuntu 11.3.0-1ubuntu1~22.04) 11.3.0
libnds 1.8.2-1
I use Ubuntu and the Pacman repositories (devkitpro-pacman version 6.0.1-7).  I'm told it should also build under
Windows but I've never done it and don't know how.

If you've got the nds libraries above setup correctly it should be a matter of typing:
* _make clean_
* _make_

To build the emulator. The output of this is ColecoDS.nds with a version as set in the MAKEFILE.
I use the following standard environment variables that are SET on Ubuntu:
* DEVKITARM=/opt/devkitpro/devkitARM
* DEVKITPPC=/opt/devkitpro/devkitPPC
* DEVKITPRO=/opt/devkitpro

To create the soundbank.bin and soundbank.h (sound effects) file in the data directory:

mmutil -osoundbank.bin -hsoundbank.h -d *.wav

And then move the soundbank.h file to the arm9/sources directory

Versions :
-----------------------
V1.3a: 09-Dec-2026 by wavemotion-dave
* MCX32-SD memory relocation of BASIC vars at $4200-$43FF now supported - Star Raiders should load and run.
* Improved rendering speed of all VDG modes to help compensate for the increased memory complexity.
* Minor refactors and cleanup as time permitted.

V1.3: 06-Dec-2026 by wavemotion-dave
* New progress bar on tape load (small red bar under the tape as games load).
* Improved MC-10 beeper audio quality. Timestamp toggles per scanline and box-filter to fix jitter and polarity glitches.
* Improved use of icons for save state / SD card read and write.
* Improved VDG output for improved accuracy and optimized for speed.
* Use of NWRAM for MCX-128 memory swaps on DSi for improved performance.
* Tweaks to MCX memory areas allowed for writing for more accurate emulation.
* General cleanup, commenting and refactoring for clarity as time allowed.

V1.2: 04-Dec-2026 by wavemotion-dave
* Added support for the MCX32-SD expansion. See readme.md for details on use.
* Improved banking (RAM and ROM) handling for MCX-128 for more accurate emulation.
* Fixed timer/counter bug that could lead to a rare freeze on some games.
* Added Favorites System - use the SELECT key to mark games as Like (yellow heart) vs Love (red heart).
* Improved Cassette loading animation.
* Improved audio sample rate for slightly cleaner sound.
* Other minor cleanups and tweaks to the icon system as time permitted.

V1.1: 06-Aug-2026 by wavemotion-dave
* Improved keyboard graphic to sharpen the text.
* Added DS true-sync to 60Hz for a reasonably tear-free experience.
* Minor cleanup and commenting as time permitted.

V1.0: 24-Aug-2025 by wavemotion-dave
* Added Alice 4K emulation mode.
* Added tape STOP and REWIND options.
* Fixed Save/Load state for > 20K configurations.
* Cleanup across the board for the 1.0 release.
* 1.0a hotfix for AlphaNumeric background (it's not black, it's a very dark green!)

V0.9: 21-Aug-2025 by wavemotion-dave
* Implemented all undocumented 6803 CPU opcodes.
* Added partial MCX support for MCXBASIC 2.1
* Improved timer handling and implemented proper timer counter latching.
* Cleanup and commenting across the board as time permitted.

V0.8: 17-Aug-2025 by wavemotion-dave
* Fix for SG6 graphics when character index is > 128
* A subset of 'common' 6803 undocumented instructions added.
* START issues CLOAD/CLOADM and SELECT issues the RUN command.
* Cleanup of configuration and key map handling.
* Removed partial MCX support until a better plan can be had.

V0.7: 15-Aug-2025 - First public beta.
