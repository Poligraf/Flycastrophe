FLYCASTROPHE (DREAMCAST, NAOMI, ATOMISWAVE) FOR THE PANDORY DX
==============================================================
Flycastrophe is the emulator Flycast with speed changes from Deadcast and its
own: https://github.com/Helaas/Flycastrophe. It trades some accuracy for speed.
This is a program of its own for the cabinet, for one or two players.
No games or BIOS files are included.

THIS IS A TEST VERSION. Of the arcade games only Dolphin Blue was tried.

INSTALL
1. Copy the folders "pandory" and "roms_pandory" to the root of your card.
2. BIOS: put your own files in  pandory/flycastrophe/data/
      dc_boot.bin    2 MB (or dc_bios.bin, the same file)
      dc_flash.bin   128 KB
      naomi.zip, awbios.zip   for Naomi and Atomiswave games
      (not needed when the game's own .zip has the BIOS files inside)
3. Games: put them in  pandory/flycastrophe/games/  (folders in it are
   searched too)
      .chd    one file, the smallest
      .cue .gdi   with their other files, each game in a folder of its own
      .cdi    not tested
      .zip    Naomi and Atomiswave, with the names MAME uses
4. Start "flycastrophe" from the scripts list and choose a game.
The first start of a big Naomi or Atomiswave game unpacks it once to
pandory/flycastrophe/data/ (Dolphin Blue: 90 MB), so that it does not fill the
box's memory. The .rom files there can be deleted; they are made again.
If Reicast is on the same card, its games and BIOS files are found too.

CONTROLS (both players)
  Stick           the pad and the analog stick together (see JOYSTICK IS)
  A B C D E F     A  B  X  Y  L  R        BUTTONS: NORMAL
                  X  Y  L  A  B  R                 FIGHTING
                  R  L  A  B  X  Y                 DRIVING (gas, brake)
                  buttons 1 to 6 of the machine in arcade games
  Start           Start; in arcade games it puts a coin in first
  1 + 2 together  the menu
  Start + D       quit (hold Start, press button 4; player 2: Start + N)
In the list and the menu: stick to move, A or Start chooses, B goes back.
The Start keys act a tenth of a second late, so that pressing both opens the
menu without starting the game first. Select opens the menu too, if your
cabinet has it.

THE MENU (1 + 2)
  VOLUME          the emulator's own level; the cabinet's knob comes on top
  BUTTONS         the three layouts above
  JOYSTICK IS     PAD AND STICK, PAD, ANALOG STICK
  FRAME SKIP      AUTO leaves out pictures when the game falls behind
  SHADOWS         OFF is faster in games that use them
  TRANSPARENCY    FAST or EXACT
  KEEP FULL SPEED on: a game that is too heavy for the box gets a slower
                  console processor while it lasts, never below 80 percent
  SHOW SPEED      percent of the real speed, pictures a second
  DISC            only for games with several discs: choose the disc with left
                  and right, A puts it in. The game sees the lid open and close;
                  some go to the Dreamcast's own menu then: choose Play there.
                  Name the files alike: "Shenmue (Disc 1)", "Shenmue (Disc 2)"
  BACK TO THE GAME LIST, QUIT
These are kept for each game. BACK TO THE GAME LIST and QUIT save the console's
settings: end that way, not by switching off.

FILES IT MAKES IN pandory/flycastrophe/
  flycastrophe.log    the log of the last start. If something is wrong or slow,
                      send it. An empty file named "nolog" stops it.
  data/               memory cards (your saves), settings, *.blocks (translated
                      code; may be deleted)

SWITCHES, in a text file named "switches" beside the program, one a line, each
with "export " in front, for example: export PANDORY_FRAMESKIP=0
  PANDORY_DIRECT=0          each picture through a texture first, as Flycast does
  FLYCASTROPHE_PERF=0       no speed lines in the log
  PANDORY_FRAMESKIP=0       draws every picture (1 some, 2 the usual)
  PANDORY_GAMES=<folder>    another folder with games

LICENCE
GNU GPL version 2 (LICENSE.txt). The source is this version of Flycastrophe
with the changes of flycastrophe-pandory.patch, which belongs to this package:
keep them together when you pass it on. Third parties: licenses/.
Dreamcast, Naomi and Atomiswave belong to their owners; this is not theirs.
Built with GCC 13.3 for ARMv7 against the cabinet's SDL 2.0.7.
