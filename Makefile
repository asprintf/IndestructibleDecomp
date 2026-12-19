# MT6260A BROM reconstruction -- shortcuts for the scripts in tools/ and tests/.
#
#   make                 build out/recon.elf (ADS 1.2 when found, else arm-none-eabi-gcc; no ROM needed)
#   make test            build and run the differential tests against the ROM
#   make test-gcc        the same with gcc forced
#   make match           compare the C with the ROM per function (needs ADS 1.2)
#   make match-asm       byte check of the assembly files
#   make match-lib       byte check of the C library area (needs the ADS 1.2 library, $(ADS12_LIB))
#   make rom             link the full byte-identical 65,536-byte ROM to $(OUT)/brom.bin (needs ADS 1.2)
#   make progress        regenerate the badges, charts, checklist and history
#   make clean
#
# Variables: ROM (your own dump, default brom.bin), PYTHON (with unicorn), BROM_CC (ads|gcc),
# ONLY=label,... and JOBS=n are passed on to tests/difftest.py.

ROM     ?= brom.bin
PYTHON  ?= python3
OUT     ?= out

.PHONY: all build rom test test-gcc match match-asm match-lib progress clean check-rom

all: build

build:
	python3 tools/build.py $(OUT)

rom:
	mkdir -p $(OUT)
	python3 tools/link_rom.py $(if $(wildcard $(ROM)),$(ROM)) --out $(OUT)/brom.bin

check-rom:
	@test -f "$(ROM)" || { echo "no ROM dump at $(ROM): use make ... ROM=path/to/your/brom.bin"; exit 1; }

test: check-rom
	PYTHON=$(PYTHON) tests/run.sh $(ROM)

test-gcc: check-rom
	BROM_CC=gcc PYTHON=$(PYTHON) tests/run.sh $(ROM)

match: check-rom
	python3 tools/match_c.py $(ROM)

match-asm: check-rom
	tests/match_asm.sh $(ROM)

match-lib: check-rom
	python3 tools/match_lib.py $(ROM)

progress:
	python3 tools/progress.py --checklist CHECKLIST.md
	python3 tools/progress_history.py

clean:
	rm -rf $(OUT)
