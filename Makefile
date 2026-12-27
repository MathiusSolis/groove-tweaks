# GrooveTweaks: build with the i686 MinGW-w64 toolchain (Arch/CachyOS: pacman -S mingw-w64-gcc)
CC      = i686-w64-mingw32-gcc
CFLAGS  = -O2 -Wall -Wextra
LDFLAGS = -shared -s -static-libgcc

all: GrooveTweaks.asi

.PHONY: all dist clean

GrooveTweaks.asi: src/groovetweaks.c
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ src/groovetweaks.c

VERSION = 1.0

dist: GrooveTweaks.asi
	rm -rf dist && mkdir -p dist
	python3 -m zipfile -c dist/GrooveTweaks-$(VERSION).zip GrooveTweaks.asi GrooveTweaks.ini README.md README.es.md LICENSE

clean:
	rm -rf GrooveTweaks.asi dist
