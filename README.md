# Tempo

Set the processor speed of a TI-Nspire CX II, and give each program a speed of its own. It runs on
[Ndless](https://github.com/ndless-nspire/Ndless).

| | |
|---|---|
| ![The speed screen](docs/speed.png) | ![Programs, each with its speed](docs/programs.png) |
| ![288 and 396 MHz compared](docs/compare.png) | ![How a program went](docs/summary.png) |
| ![The limit test](docs/limit.png) | ![The history](docs/history.png) |

(Pictures from the PC build, which draws the same screens, with made-up results.)

**Tested on one calculator only: a TI-Nspire CX II CAS with OS 6.4.0.74 and Ndless r2022.** With any
other OS version Tempo shows the speed and changes nothing. It isn't for the older CX.

## What it does

- **Full speed over USB.** With a cable in, the calculator often drops from 396 to 288 MHz, and stays
  there. Tempo puts it back to 396, its normal speed: 37% more, with no overclocking at all.
- **288 to 396 MHz for everything**, in steps of 12. The speed stays when you leave Tempo.
- **Up to 456 MHz for the programs you choose**, once the limit test has shown what your calculator
  can take. 396 MHz is back when the program ends.
- **One press.** `tempo_396` sets 396 MHz, says so and closes: open it after plugging in.
- **It measures.** The number on the dial is timed, not read from a setting.
  It can also show what 396 MHz gives you over 288, by doing the same work at both.
- **Shortcuts.** A small file beside a program that starts it at the speed you chose, in one press.
- **It tells how a program went:** how long it ran, how much of that at the speed you chose.
- **It remembers what went wrong.** A speed that stops the calculator is blocked the next time.

On the calculator it was made with, the game [Terrane](https://github.com/k5406492-stack/terrane)
drew 20.7 pictures a second at 288 MHz, 28.6 at 396 and 32.8 at 456.

## Before you go above 396 MHz

Up to 396 MHz is what the calculator does by itself. **Above that is overclocking, at your own risk:**

- The calculator can freeze. Then you need its reset button, and to start Ndless again. Work that
  wasn't saved is lost.
- Memory can make mistakes, which could damage files. Tempo goes down to 396 MHz whenever a program
  uses a file, but keep a backup of your documents.
- Every calculator has its own limit. That another one runs at 456 MHz says nothing about yours.
- Nobody knows what years of it do to the chip. It was only tested with the USB cable in, at room
  temperature, for 30 minutes at a time.

## Installing

1. Download `tempo.tns`, `tempo_396.tns` and `tempo_limit.tns` from the [latest release](../../releases/latest).
2. Send them to **the same folder** on the calculator, one of their own such as `tempo`, for example
   with the TI-Nspire software. They keep their notes there.
3. Open `tempo`. If the calculator says the format isn't supported, start Ndless first.

## Using it

**Speed:** left and right choose, Enter sets. The dial shows the speed now, the dot the one you chose, and the
number at the top right is Tempo's version.

**Programs** (P): up and down choose a program, left and right its speed, Enter runs it. Tempo has to
start the program for its speed to count. It lists every Ndless program it finds, up to 60: the five
you started last come first, then the others by name. A letter goes to the next name that starts with
it. When the program ends, Tempo shows how long it ran, and for a speed above 396 how much of the time it had that
speed and how often it went down to 396 for files.

**Shortcuts and hiding** (Menu, in the programs):

- **Make a shortcut** writes a file such as `terrane_456` in the program's own folder. Open that file and
  the program runs at 456 MHz; when it ends, 396 is back and you are in the documents again. Only if
  something went wrong is there a message to read. The speed of a shortcut stays what it was when you made
  it: for another speed, make another one. A program started that way doesn't move up in the list. The
  file is 5 KB, and you can delete or move it like any document.
- **Hide it** takes a program off the list. Nothing is deleted. **Show the hidden ones** brings them back
  into view, and there each can be shown again.

A shortcut needs Tempo and the program where they were when it was made. If you move one of them, make
the shortcut again.

**Compare** (C): draws the same picture and copies the same memory for half a second each, at 288 and at
396 MHz, and shows both. Afterwards the speed is what it was.

**History** (H): the last 40 changes, and how they went. Up and down go through them.

**tempo_396** does one thing: 396 MHz, checked, in a few seconds. It closes by itself. The calculator
can slow down again the next time a cable goes in; then open it again.

**Del** allows a blocked speed again. **Esc** goes back. Tempo closes by itself after three minutes
without a key, and keeps the speeds you chose for programs.

### Finding your calculator's limit

Save your work, then open `tempo_limit` and press Enter for each step. It tries 408 MHz for a minute,
then 420, and so on to 480. At each speed it fills and copies memory, runs a lot of code and draws
scenes from Terrane, and compares everything with the answers from 396 MHz.

- **Esc**, held, stops a test.
- **If it freezes or finds a mistake**, press the reset button, start Ndless and open `tempo_limit`
  again. It knows which speed failed, and the search is over.
- **Programs may then go up to two steps (24 MHz) below the highest speed that passed**, and never
  above 456.
- **L** runs that speed for 30 minutes, which tells you much more than one minute does.

## If something doesn't work

| It says | What it means |
|---|---|
| the OS's clock code is not one we know | Another OS version. Tempo can't change the speed there. |
| This Ndless isn't the one Tempo knows | Speeds can be set, but Tempo can't run programs. |
| ... is blocked | The calculator stopped or made a mistake at that speed. Del allows it again. |
| ... isn't where it was | The program was moved, renamed or deleted since the shortcut was made. Make a new one. |
| Tempo isn't where it was when this shortcut was made | The same for Tempo itself. |
| This calculator isn't tested for ... | A shortcut faster than the limit test allows here. Run `tempo_limit`. |
| Memory changed, or it is stuck | Press the reset button and save nothing first. |

A program that Tempo runs keeps 396 MHz while it reads or writes files, so saving takes a little longer.

## For programmers

`tools/make_library.py` writes three files to `build/lib`. Linked into your own program, they put a
calculator that USB has slowed down back at 396 MHz and keep it there. They never go above 396:
see [lib/tempo.h](lib/tempo.h).

### Building it

On Linux, or Ubuntu under WSL, with the [Ndless SDK](https://github.com/ndless-nspire/Ndless) on your
`PATH`, `gcc`, `make`, `python3`, `gcc-arm-linux-gnueabi` and `qemu-user`:

```
# beside this folder: the limit test draws its scenes. Later versions have more parts and don't fit
git clone --branch v2.3.1 https://github.com/k5406492-stack/terrane
make                    # build/tempo.tns, tempo_396.tns, tempo_limit.tns and a few for testing
bash tools/check_all.sh # every check on the PC, about a minute
```

The checks run Tempo on a simulator of the calculator's clock: freezes at every moment, files cut
off at every byte, the cable going in in the middle of a change. They run the real machine code too,
and make sure that versions broken on purpose are noticed.

[docs/HOW_IT_WORKS.md](docs/HOW_IT_WORKS.md) has the registers, the safety rules, the measurements
and the people whose findings this builds on.

## Licence

Tempo is under the [MIT licence](LICENSE). The ready-made programs also contain a font and parts of
the Ndless SDK and the C library, under their own licences: see [THIRD_PARTY.md](THIRD_PARTY.md).

Tempo is not made, approved or supported by Texas Instruments.
