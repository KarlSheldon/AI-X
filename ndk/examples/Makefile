NDK ?= /sys/NDK
NDK_GCC ?= ndk-gcc
FLEXCAT ?= FlexCat
CC ?= m68k-linux-gnu-gcc
ELF2HUNK ?= elf2hunk

POSIX_FLAGS ?=

.PHONY: all clean

all: 01_hello_hunk 02_datatypes_demo 03_flexcat 04_intuition_window 05_posix_amiga_hybrid 06_rtg_picasso96_demo 07_ahi_audio_demo 08_midi_camd_demo 09_scanner_demo 10_wb_surface_demo

01_hello_hunk: 01_hello_hunk.c
	$(NDK_GCC) --ndk=$(NDK) --cc=$(CC) --elf2hunk=$(ELF2HUNK) -o $@ $<

02_datatypes_demo: 02_datatypes_demo.c
	$(NDK_GCC) --ndk=$(NDK) --cc=$(CC) --elf2hunk=$(ELF2HUNK) -o $@ $<

03_flexcat:
	$(MAKE) -C 03_flexcat_locale NDK=$(NDK) NDK_GCC=$(NDK_GCC) FLEXCAT=$(FLEXCAT) CC=$(CC) ELF2HUNK=$(ELF2HUNK)

04_intuition_window: 04_intuition_window.c
	$(NDK_GCC) --ndk=$(NDK) --cc=$(CC) --elf2hunk=$(ELF2HUNK) -o $@ $<

05_posix_amiga_hybrid: 05_posix_amiga_hybrid.c
	$(NDK_GCC) --posix --ndk=$(NDK) --cc=$(CC) $(POSIX_FLAGS) -o $@ $<

06_rtg_picasso96_demo: 06_rtg_picasso96_demo.c
	$(NDK_GCC) --ndk=$(NDK) --cc=$(CC) --elf2hunk=$(ELF2HUNK) -o $@ $<

07_ahi_audio_demo: 07_ahi_audio_demo.c
	$(NDK_GCC) --ndk=$(NDK) --cc=$(CC) --elf2hunk=$(ELF2HUNK) -o $@ $<

08_midi_camd_demo: 08_midi_camd_demo.c
	$(NDK_GCC) --ndk=$(NDK) --cc=$(CC) --elf2hunk=$(ELF2HUNK) -o $@ $<

09_scanner_demo: 09_scanner_demo.c
	$(NDK_GCC) --ndk=$(NDK) --cc=$(CC) --elf2hunk=$(ELF2HUNK) -o $@ $<

10_wb_surface_demo: 10_wb_surface_demo.c
	$(NDK_GCC) --posix --ndk=$(NDK) --cc=$(CC) $(POSIX_FLAGS) -o $@ $<

clean:
	rm -f 01_hello_hunk 02_datatypes_demo 04_intuition_window 05_posix_amiga_hybrid 06_rtg_picasso96_demo 07_ahi_audio_demo 08_midi_camd_demo 09_scanner_demo 10_wb_surface_demo
	$(MAKE) -C 03_flexcat_locale clean
