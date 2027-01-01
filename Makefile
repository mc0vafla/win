WAYLAND_PROTOCOLS := $(shell pkg-config --variable=pkgdatadir wayland-protocols)
WAYLAND_SCANNER   := $(shell pkg-config --variable=wayland_scanner wayland-scanner)

WLROOTS_PKG := $(firstword $(foreach pkg,wlroots-0.20 wlroots-0.19 wlroots-0.18 wlroots-0.17 wlroots,$(if $(shell pkg-config --exists $(pkg) && echo yes),$(pkg))))

ifeq ($(WLROOTS_PKG),)
$(error wlroots dev package not found in pkg-config (checked wlroots-0.20..0.17, wlroots). Install libwlroots-dev / wlroots and check PKG_CONFIG_PATH)
endif

PNG_PKG := $(shell pkg-config --exists libpng && echo libpng)
PNG_CFLAGS := $(if $(PNG_PKG),-DHAVE_LIBPNG $(shell pkg-config --cflags $(PNG_PKG)),)
PNG_LIBS   := $(if $(PNG_PKG),$(shell pkg-config --libs $(PNG_PKG)),)

PANGO_PKG := $(shell pkg-config --exists pangocairo && echo pangocairo)
PANGO_CFLAGS := $(if $(PANGO_PKG),-DHAVE_PANGO $(shell pkg-config --cflags $(PANGO_PKG)),)
PANGO_LIBS   := $(if $(PANGO_PKG),$(shell pkg-config --libs $(PANGO_PKG)),)

PKGS := $(WLROOTS_PKG) wayland-server xkbcommon libinput
CFLAGS  := -Wall -Wextra -Werror=implicit-function-declaration -O2 -g -pthread -DWLR_USE_UNSTABLE -I. $(shell pkg-config --cflags $(PKGS)) $(PNG_CFLAGS) $(PANGO_CFLAGS)
LDLIBS  := -pthread -lm $(shell pkg-config --libs $(PKGS)) $(PNG_LIBS) $(PANGO_LIBS)

TARGET := win

all: $(TARGET)

xdg-shell-protocol.h:
	$(WAYLAND_SCANNER) server-header \
		$(WAYLAND_PROTOCOLS)/stable/xdg-shell/xdg-shell.xml $@

$(TARGET): main.c xdg-shell-protocol.h
	$(CC) $(CFLAGS) -o $@ main.c $(LDLIBS)

clean:
	rm -f $(TARGET) xdg-shell-protocol.h

.PHONY: all clean

