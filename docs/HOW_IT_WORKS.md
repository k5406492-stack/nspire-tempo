# How Tempo works

Measured on one TI-Nspire CX II CAS with OS 6.4.0.74, December 2026, unless another source is named.

## The clock

| What | Fact |
|---|---|
| Speed | 24 MHz x M / D1 / (1 + D2). M is bits 24-29 of `0x90140030`, D1 bits 16-20 (always 2), D2 bits 20-23 of `0x90140020` (0). So one step of M is 12 MHz |
| Values | `0x21020303` is 396 MHz, `0x18020303` is 288 MHz |
| Memory | Its clock follows the processor's: 2 MB are read in 23.65 ms at 288 MHz and 17.21 ms at 396 |
| Memory timing | `0x90120074` is `0x44` at 288 MHz and `0x55` at 396, and goes with the speed; `0x9012001C` stays `0x502` |
| Applying a speed | Memory to sleep; write the register; write `0x10000100` to `0x90140020`; wait for interrupt 15; clear `0x90140024`; set the memory timing; wake memory. The code has to run from on-chip memory |
| Time | A step takes about 0.1 ms, the longest seen 91 us |
| Free timer | `0x900D0020` counts at 32768 Hz all the time |
| USB | The OS may set 288 MHz when a cable goes in, not every time. It can stay after the cable is out |

Never set D1 to 1: that doubles the speed.

The OS's idling code saves the clock register and puts it back, so a speed stays after Tempo is closed.

## What Tempo does for each change

1. Checks the model, the clock register's pattern, a checksum of the OS's clock code, the memory
   map and the screen's address. Anything unfamiliar: it writes nothing.
2. Copies 816 bytes of its own code to on-chip memory (`src/switch_arm.S`), turns interrupts off and
   goes a step at a time, with a time limit on each. What was in that memory is put back.
3. Times a loop against the 32768 Hz timer. That is the speed it shows.

## Safety rules

- No file is written above 396 MHz.
- Before a raise, the speed is written to a file and read back. It is taken out only after the speed
  has passed its test. A speed still there at the next start stopped the calculator: it is blocked.
- If memory changed, nothing more is written to a file, and Tempo asks for a reset.
- The slider ends at 396 MHz, because the OS would write files at whatever speed is left behind.
- Programs above 396 MHz are watched. Tempo stands in front of Ndless's handler for calls to the OS
  (`src/guard.c`): calls known to use memory only go on, and for any other the speed drops to 396
  first. It does this only with the Ndless whose handler it recognises.
- The guard also counts the time at each speed, for the summary: the free timer for the fractions, the
  calculator's clock for whole seconds.
- A shortcut can't change the speed: it only starts Tempo and names the program and the speed. So the
  marker, the test, the limit and the blocked speeds count there as they do in Tempo.
- For the moment of a change the main memory sleeps, so the screen shows its own memory.

## Shortcuts

Tempo holds a 5 KB program (`src/main_shortcut_nspire.c`), writes its own place, the program's and the
speed into a copy of it, and reads that back (`src/shortcut.c`). It never writes over a file that isn't
a shortcut, which it knows by its last 16 bytes. Started, that program calls Ndless's `nl_exec` for
Tempo with the two as arguments. It does so by the function's address: a call through Ndless's handler
would take one of the two places it has for calls inside calls, and the program needs both.

## The limit test

A test that fits in the processor's cache misses what games run into, as PocketSNES's author found.
So a round, about a second, has 2 MB of patterns, 1 MB of copies, 768 KB of generated code run eight
times, and nine pictures of Terrane's world with a checksum each. Every fourth round also checks the
measured speed and the OS's own memory.

On this calculator, over USB:

| Speed | Result |
|---|---|
| 408 to 480 MHz | each passed a minute, three times |
| 492 MHz | one wrong bit in memory after 2 seconds, both times it was tried |
| 456 MHz | passed 30 minutes |

It never froze; memory failed first. Hence "two steps below the highest pass".

## Terrane at each speed

Average of nine fixed views, drawing and showing them:

| MHz | 288 | 324 | 360 | 396 | 408 | 420 | 432 | 444 | 456 |
|---|---|---|---|---|---|---|---|---|---|
| Pictures a second | 20.7 | 23.3 | 26.0 | 28.6 | 29.3 | 30.3 | 31.1 | 32.0 | 32.8 |

## Not tested

Running above 396 MHz on battery, in heat or cold, or for longer than 30 minutes. Other calculators, OS
versions and Ndless versions. What it does to the chip or the battery over time.

## The calculator programs

`tempo.tns`, `tempo_396.tns` (the same code without the programs and their guard) and `tempo_limit.tns` are the ones to use. `make` also builds `tempo_probe` (a report on
the clock's registers, reads only), `tempo_trial` (the first careful changes, 288 to 396 MHz), and
`tempo_selftest` and `tempo_limitkeys` (the two programs with their keys read from a file).

## Thanks

Tempo's code is its own, written from facts found by these people:

- Zephray, the clock registers: https://www.zephray.me/post/on_the_way_to_overclock_nspire_cxii/
- gameblabla, PocketSNES for the Nspire, how a change is really applied on this OS, and why cached
  tests mislead: https://github.com/gameblabla/pocketsnes-nspire
- GigaZelensky, Nspire media player, the OS's switching routine and how to recognise it:
  https://github.com/GigaZelensky/Nspire-MediaPlayer-Ndless
- Eliam4510, Hakaru: https://github.com/Eliam4510/hakaru-ces
- NoverII, the first tool of this kind for the CX II: https://tiplanet.org/forum/archives_voir.php?id=2671594
- The people of TI-Planet who shared their calculators' limits: https://tiplanet.org/forum/viewtopic.php?f=15&t=24489
