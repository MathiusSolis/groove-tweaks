# GrooveTweaks: build with the i686 MinGW-w64 toolchain (Arch/CachyOS: pacman -S mingw-w64-gcc)
CC      = i686-w64-mingw32-gcc
CFLAGS  = -O2 -Wall -Wextra -masm=intel
LDFLAGS = -shared -s -static-libgcc

all: GrooveTweaks.asi

GrooveTweaks.asi: src/groovetweaks.c
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ src/groovetweaks.c

clean:
	rm -f GrooveTweaks.asi
