CC         ?= gcc
PKG_CONFIG ?= pkg-config

GTK_CFLAGS  := $(shell $(PKG_CONFIG) --cflags gtk+-3.0)
GTK_LIBS    := $(shell $(PKG_CONFIG) --libs gtk+-3.0)
ALSA_CFLAGS := $(shell $(PKG_CONFIG) --cflags alsa)
ALSA_LIBS   := $(shell $(PKG_CONFIG) --libs alsa)

CFLAGS ?= -O2
CFLAGS += -std=c11 -Wall -Wextra -pthread $(GTK_CFLAGS) $(ALSA_CFLAGS)
LDLIBS += $(GTK_LIBS) $(ALSA_LIBS) -lm -pthread

PREFIX ?= /usr/local
TARGET := violin
SRC    := src/main.c src/audio.c src/config.c
OBJ    := $(SRC:.c=.o)
HDR    := src/config.h src/audio.h

all: $(TARGET)

$(TARGET): $(OBJ)
	$(CC) $(CFLAGS) -o $@ $(OBJ) $(LDLIBS)

%.o: %.c $(HDR)
	$(CC) $(CFLAGS) -c $< -o $@

run: $(TARGET)
	./$(TARGET)

install: $(TARGET)
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 0755 $(TARGET) $(DESTDIR)$(PREFIX)/bin/$(TARGET)

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/$(TARGET)

clean:
	rm -f $(TARGET) $(OBJ)

.PHONY: all run install uninstall clean
