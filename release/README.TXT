YMPLAY - release of 2026-11-02
==============================
YMPLAY2.COM   current production: V3.4. Plays .ym files (ST-Sound format) on the MSX2 internal PSG.
YMPLAY2.R05   previous V3.2 | .R04 V3.0 | .R03 V2.4 | .R02 V2.3 | YMPLAY.R01 = V1 (YM6 only, uncompressed, up to ~40 KB, runs on DOS 1).

USAGE:   YMPLAY2 file.ym [/N] [/C] [/S] [/50|/60]      (any key stops)
  /N      turn effects off (SID, Sinus-SID, digidrum): useful to compare by ear
  /S      also show the full banner, Frames/Video and Effects (hidden by default)
  /C      after unpacking, check the CRC16 of the LHA header (slow)
  /50 /60 force the video frequency (by default it is read from the VDP)
REQUIREMENTS: MSX2 with MSX-DOS 2 or Nextor with a mapper; internal PSG (ports A0h/A1h); VDP at 98h/99h.

FORMATS:  YM3, YM3b, YM5 and YM6 (uncompressed or LHA lh5, header level 0), interleaved.
  Coverage measured on the test corpus (8157 LHA files): interleaved YM5+YM6 7505 + YM3/YM3b 475 = 97.8%.
  Does not play: YM2, MIX, YMT, non-interleaved YM5/YM6, songs with more than 65535 frames.
  YM3/YM3b: the format carries no clock or frame rate; the program assumes 2 MHz and 50 Hz.

EFFECTS (Atari ST):
  SID voice and Sinus-SID: APPROXIMATED (correct pitch; the timbre is simplified).
  Digidrum: plays the samples (4 or 8 bits converted to PSG volume), with gaps of ~17% of the sample time
  (a 50 Hz hiss); on songs with digidrums the program runs with interrupts off.
  Sync-Buzzer (6 files in the corpus): silent.

MEASURED PERFORMANCE (openMSX, Sanyo + Nextor): unpacks at ~8 KB/s (a 75 KB file takes ~10 s before playing); the per-frame work
  costs ~2.5-3.3 ms (13-16% of the CPU at 50 frames/s); song time follows the real VDP rate (49.9 frames/s on an NTSC 59.92 Hz).
NOT MEASURED: real MSX (digidrum timing assumes 1 M1 wait state per instruction, as in openMSX).
Full record of decisions and measurements: ..\AJUSTES.TXT (Y00 onwards; in Portuguese).
