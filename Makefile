# Tempo. Run on Linux or in Ubuntu (WSL) with the Ndless SDK on PATH.
#   make            build/tempo.tns (the app), its self-test, the probe and the trial
#   tools/test.sh   the tests on the simulator
#   tools/check_switch.sh     the trial's real machine code, checked in qemu
#   tools/check_readonly.sh   the proof that the probe writes no registers
WARN = -Wall -Wextra -Werror -std=gnu11
HDRS = $(wildcard src/*.h sim/*.h)
PROBE = src/decode.c src/probe.c src/hw_read_nspire.c src/main_probe_nspire.c

TRIAL = src/decode.c src/change.c src/trial.c src/probe.c src/hw_read_nspire.c src/hw_switch_nspire.c src/main_trial_nspire.c

APP = src/decode.c src/change.c src/probe.c src/hw_read_nspire.c src/hw_switch_nspire.c src/paint.c src/font.c src/app.c src/screens.c src/parts.c \
  src/guard.c src/hw_guard_nspire.c src/shortcut.c src/held.c

all: build/tempo.tns build/tempo_396.tns build/tempo_limit.tns build/tempo_limitkeys.tns build/tempo_selftest.tns build/tempo_probe.tns build/tempo_trial.tns

# the program that Tempo writes as a shortcut (src/shortcut.h); its last line is how it is recognized
SHORT = main_shortcut_nspire hw_guard_nspire guard decode change hw_read_nspire hw_switch_nspire
build/short/%.o: src/%.c $(HDRS)
	@mkdir -p $(@D)
	nspire-gcc $(WARN) -Os -marm -ffunction-sections -fdata-sections -c $< -o $@
build/shortcut.elf: $(SHORT:%=build/short/%.o) build/nspire/switch_arm.o build/nspire/guard_arm.o
	nspire-ld $^ -o $@ -Wl,--gc-sections
build/shortcut.tns: build/shortcut.elf
	genzehn --input $< --output $@.zehn --name "Tempo shortcut" --author "Tempo" --version 1 --240x320-support true --uses-lcd-blit false
	make-prg $@.zehn $@
	rm $@.zehn
	printf '\nTempo shortcut\n' >> $@
build/shortcut_data.h: build/shortcut.tns
	python3 -c "import sys; b = open(sys.argv[1], 'rb').read(); print('static const uint8_t SHORTCUT_FILE[%d] = {%s};' % (len(b), ','.join(map(str, b))))" $< > $@

build/nspire/main_app_nspire.o: src/main_app_nspire.c build/shortcut_data.h $(HDRS)
	@mkdir -p $(@D)
	nspire-gcc $(WARN) -O2 -marm -Ibuild -c $< -o $@
build/nspire/main_selftest_nspire.o: src/main_app_nspire.c build/shortcut_data.h $(HDRS)
	@mkdir -p $(@D)
	nspire-gcc $(WARN) -O2 -marm -Ibuild -DTEMPO_SCRIPT -c $< -o $@
build/tempo.elf: $(APP:src/%.c=build/nspire/%.o) build/nspire/main_app_nspire.o build/nspire/switch_arm.o build/nspire/guard_arm.o
	nspire-ld $^ -o $@ -Wl,--gc-sections
build/tempo_selftest.elf: $(APP:src/%.c=build/nspire/%.o) build/nspire/main_selftest_nspire.o build/nspire/switch_arm.o build/nspire/guard_arm.o
	nspire-ld $^ -o $@ -Wl,--gc-sections
# normal speed at once: Tempo without the programs and their guard
build/nspire/main_396_nspire.o: src/main_app_nspire.c $(HDRS)
	@mkdir -p $(@D)
	nspire-gcc $(WARN) -O2 -marm -DTEMPO_FIX -c $< -o $@
build/tempo_396.elf: $(patsubst src/%.c,build/nspire/%.o,$(filter-out %guard.c %guard_nspire.c %shortcut.c %held.c,$(APP))) build/nspire/main_396_nspire.o build/nspire/switch_arm.o
	nspire-ld $^ -o $@ -Wl,--gc-sections
build/tempo.tns build/tempo_selftest.tns build/tempo_396.tns: %.tns: %.elf
	genzehn --input $< --output $@.zehn --name "Tempo" --author "Tempo" --version 1 --240x320-support true --uses-lcd-blit true
	make-prg $@.zehn $@
	rm $@.zehn

# the stability test, with Terrane's world and renderer in it: compiled from its own sources, into
# this folder. It has to be Terrane 2.3.1 or 2.3.2: later ones have more parts
TERRANE = assets draw world worldgen render player game gamelog ticker save savefile title title_art items bag ui icons \
  daytime water animals foes pause far light lamps still hand chips you chests village turn skins shapes sprites furnace \
  drops growth weather arrows spark textures creatures
TERRANE_SRC ?= ../terrane/src
LIMIT = decode change probe hw_read_nspire hw_switch_nspire paint font stress scenes limit limit_screen parts main_limit_nspire
build/terrane/%.o: $(TERRANE_SRC)/%.c $(wildcard $(TERRANE_SRC)/*.h)
	@mkdir -p $(@D)
	nspire-gcc -std=c11 -O2 -marm -DTERRANE_BUILD='"tempo"' -c $< -o $@
build/nspire/scenes.o: src/scenes.c $(HDRS) $(wildcard $(TERRANE_SRC)/*.h)
	@mkdir -p $(@D)
	nspire-gcc $(WARN) -O2 -marm -I$(TERRANE_SRC) -c $< -o $@
build/tempo_limit.elf: $(LIMIT:%=build/nspire/%.o) build/nspire/switch_arm.o $(TERRANE:%=build/terrane/%.o)
	nspire-ld $^ -o $@ -Wl,--gc-sections
build/tempo_limitkeys.elf: $(filter-out build/nspire/main_limit_nspire.o,$(LIMIT:%=build/nspire/%.o)) build/nspire/main_limitkeys_nspire.o build/nspire/switch_arm.o $(TERRANE:%=build/terrane/%.o)
	nspire-ld $^ -o $@ -Wl,--gc-sections
build/nspire/main_limitkeys_nspire.o: src/main_limit_nspire.c $(HDRS)
	@mkdir -p $(@D)
	nspire-gcc $(WARN) -O2 -marm -DLIMIT_KEYS -c $< -o $@
build/tempo_limit.tns build/tempo_limitkeys.tns: %.tns: %.elf
	genzehn --input $< --output $@.zehn --name "Tempo limit" --author "Tempo" --version 1 --240x320-support true --uses-lcd-blit true
	make-prg $@.zehn $@
	rm $@.zehn

build/terrane_arm/%.o: $(TERRANE_SRC)/%.c $(wildcard $(TERRANE_SRC)/*.h)
	@mkdir -p $(@D)
	arm-linux-gnueabi-gcc -std=gnu11 -O2 -marm -mcpu=arm926ej-s -DTERRANE_BUILD='"tempo"' -c $< -o $@
build/stress_arm: tests/stress_arm.c src/stress.c src/scenes.c src/stress.h $(TERRANE:%=build/terrane_arm/%.o)
	arm-linux-gnueabi-gcc $(WARN) -O2 -marm -mcpu=arm926ej-s -static -I$(TERRANE_SRC) -Wl,--wrap=malloc,--wrap=free,--wrap=calloc,--wrap=realloc $(filter %.c %.o,$^) -o $@

build/nspire/%.o: src/%.c $(HDRS)
	@mkdir -p $(@D)
	nspire-gcc $(WARN) -O2 -marm -c $< -o $@
build/nspire/switch_arm.o build/nspire/guard_arm.o: build/nspire/%.o: src/%.S
	@mkdir -p $(@D)
	nspire-gcc -c $< -o $@
build/tempo_trial.elf: $(TRIAL:src/%.c=build/nspire/%.o) build/nspire/switch_arm.o
	nspire-ld $^ -o $@ -Wl,--gc-sections
build/tempo_trial.tns: build/tempo_trial.elf
	genzehn --input $< --output $@.zehn --name "Tempo trial" --author "Tempo" --version 1 --240x320-support true --uses-lcd-blit false
	make-prg $@.zehn $@
	rm $@.zehn

build/tempo_probe.elf: $(PROBE:src/%.c=build/nspire/%.o)
	nspire-ld $^ -o $@ -Wl,--gc-sections
build/tempo_probe.tns: build/tempo_probe.elf
	genzehn --input $< --output $@.zehn --name "Tempo probe" --author "Tempo" --version 1 --240x320-support true --uses-lcd-blit false
	make-prg $@.zehn $@
	rm $@.zehn

# the bytes that run on-chip, as the tests' interpreter and qemu get them
build/switch_arm.bin: src/switch_arm.S
	@mkdir -p $(@D)
	arm-none-eabi-gcc -c $< -o build/switch_arm.o
	arm-none-eabi-objcopy -O binary -j .text.tempo_switch build/switch_arm.o $@

SIM = sim/sim.c sim/switch_ref.c sim/arm.c src/decode.c src/change.c src/probe.c src/trial.c
build/test_clock: tests/test_clock.c $(SIM) $(HDRS) build/switch_arm.bin
	gcc $(WARN) -Wno-clobbered -O2 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined $(filter %.c,$^) -o $@

build/test_guard: tests/test_guard.c $(SIM) src/guard.c $(HDRS) build/switch_arm.bin
	gcc $(WARN) -Wno-clobbered -O2 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined $(filter %.c,$^) -o $@

build/lib/tempo.c: tools/make_library.py lib/front.c lib/tempo.h $(HDRS) src/decode.c src/change.c src/hw_read_nspire.c src/hw_switch_nspire.c src/switch_arm.S
	python3 tools/make_library.py
build/test_lib: tests/test_lib.c $(SIM) build/lib/tempo.c lib/tempo.h $(HDRS) build/switch_arm.bin
	gcc $(WARN) -Wno-clobbered -O2 -g -DTEMPO_HW=SIM_ARM_HW -fsanitize=address,undefined -fno-sanitize-recover=undefined $(filter %.c,$^) -o $@

build/test_both: tests/test_both.c $(SIM) src/guard.c build/lib/tempo.c lib/tempo.h $(HDRS) build/switch_arm.bin
	gcc $(WARN) -Wno-clobbered -O2 -g -DTEMPO_HW=SIM_ARM_HW -fsanitize=address,undefined -fno-sanitize-recover=undefined $(filter %.c,$^) -o $@

build/test_app: tests/test_app.c $(SIM) src/guard.c src/app.c src/screens.c src/parts.c src/paint.c src/font.c src/shortcut.c src/held.c $(HDRS) build/switch_arm.bin build/shortcut.tns
	gcc $(WARN) -Wno-clobbered -O2 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined $(filter %.c,$^) -o $@

build/test_limit: tests/test_limit.c $(SIM) src/limit.c src/limit_screen.c src/parts.c src/paint.c src/font.c src/stress.c $(HDRS) build/switch_arm.bin
	gcc $(WARN) -Wno-clobbered -O2 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined $(filter %.c,$^) -o $@

clean:
	rm -rf build
.PHONY: all clean
