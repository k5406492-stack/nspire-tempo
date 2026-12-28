# Parts by others

Everything in this repository is Tempo's own (see [LICENSE](LICENSE)), except the letters in
`src/font.c` and the licence texts in `licenses/`. The ready-made programs also contain what is
marked below.

| Part | From | Licence | In the programs |
|---|---|---|---|
| The letters in `src/font.c`, drawn from the font Inter | [Inter](https://github.com/rsms/inter), © The Inter Project Authors | SIL Open Font License 1.1, full text in [licenses/INTER-OFL.txt](licenses/INTER-OFL.txt) | both |
| The world and renderer that the limit test draws | [Terrane](https://github.com/k5406492-stack/terrane), by the same author | MIT | `tempo_limit.tns` |
| `libndls`, `libsyscalls`, the start-up code and the program loader | the [Ndless](https://github.com/ndless-nspire/Ndless) SDK, commit `37d61aa`, where their source is | mostly the [Mozilla Public License 1.1](https://github.com/ndless-nspire/Ndless/blob/master/Mozilla-Public-License-v1.1.html); some files have their own notice | both |
| The C library | [newlib](https://sourceware.org/newlib/) 4.5.0 | BSD-style, full text in [licenses/COPYING.NEWLIB.txt](licenses/COPYING.NEWLIB.txt) | both |
| `libgcc` | [GCC](https://gcc.gnu.org/) 14.2 | GPL 3 with the [GCC Runtime Library Exception](https://www.gnu.org/licenses/gcc-exception-3.1.html) | both |

Ndless itself is not included: you need it on the calculator to run Tempo. None of the calculator's
own code is here either; Tempo only holds checksums to recognise it.
