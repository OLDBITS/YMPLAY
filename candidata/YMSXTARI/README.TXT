YMSXTARI - .ym / .ymt / .mix player for MSX2 (PSG and OPL4/MoonSound)
=======================================================================
Files: YMSXTARI.COM (single executable). Version: shown on the player screen
next to the title and, with the build date and time, by "YMSXTARI /?".

REQUIREMENTS
- MSX2 or better with a memory mapper, MSX-DOS 2 or Nextor.
- The BROWSE (folder list) needs Nextor (it reads long file names from the
  directory sectors) and a FAT16 unit (512-byte sectors). On another unit the
  program says "FAT16 volume required.".
- TPA top (address 0006h) at D700h or higher, otherwise "TPA too small.".
- MoonSound (OPL4) is optional. It is only used when you ask for it with /O,
  except that the PSG tracks also send their digidrums to the OPL4 if one is
  present.

USAGE
  YMSXTARI                open the BROWSE in the current folder
  YMSXTARI file.ym        play that file directly (no BROWSE)
  YMSXTARI /O [file]      play everything through the OPL4
  YMSXTARI /?             help, with version and build date
  A switch may appear anywhere on the command line. F4 or ESC leaves to DOS.

FORMATS
  .YM  (YM2/YM3/YM3b/YM5/YM6, also LHA-packed)
       Without /O: played by the PSG (AY-3-8910). Digidrums go to the OPL4 when
       one is present.
       With /O: the whole song is played by the OPL4 (the PSG is imitated by
       OPL4 waves) and the PSG is silent. If no OPL4 is found it falls back to
       the PSG and prints "No OPL4 found: playing on the PSG".
  .YMT (YM-Tracker 1 and 2, 3 voices of samples) and
  .MIX (Digi-Mix, MIX1: mono 8-bit PCM blocks)
       These need the OPL4: without /O the program answers
       "... needs /O (OPL4)." and does not play them.
  The BROWSE lists files whose extension starts with YM or MI; a file of
  another format with such an extension is listed but then reports
  "Unsupported".

BROWSE
  Up/Down         move the cursor            Left/Right   page up / down
  ENTER on a folder   enter it               BS           go up one folder
  SPACE           mark/unmark the file (playlist) and move down
  F1 or ENTER on a file   play: the marked files in the order they were
                  marked, or only the file under the cursor if none is marked
  F2 (ALL)        mark all files of the visible window
  F3 (NONE)       clear the playlist
  BS at the root  list of drives (FAT16 only)
  F4 (QUIT)       leave to DOS (the playlist is not saved)

PLAYER
  SPACE (or A)    pause / resume        Left/Right  previous / next track
  S = SHF (shuffle)   R = REP (repeat the playlist)
  F4 or ESC       back to the BROWSE (also while a file is loading)
  A failing track shows its error for 3 s; if every track fails the list
  stops and returns to the BROWSE. A one-track playlist plays in a loop.

KNOWN LIMITS
- 700 entries per folder, 255 playlist items, 16 different folders in the
  playlist, displayed names cut at 30 characters, non-ASCII characters shown
  as '?'.
- MIX1: only mono PCM; time base is the video frame, so over a long song the
  timing can drift by about 0.1 percent (measured in openMSX: mean interval
  error 1.8 ms, maximum 7.4 ms on one file).
- The voice spectrum on the screen is blank for .YMT and .MIX.
- Tested in openMSX (CIEL Expert Turbo, MoonSound, Nextor). Playback on a real
  MSX has not been verified for every format; YMT/MIX1 only in openMSX. The sound itself is judged by ear.
