# LightTerm – bygg och installera
# Använd: make, make install, make uninstall, make clean

CC ?= cc
PKG_CONFIG ?= pkg-config
PREFIX ?= /usr/local
DESTDIR ?=
VERSION := 1.1.0
ARCH := $(shell dpkg --print-architecture 2>/dev/null || echo amd64)
DEB_VERSION := $(VERSION)-1
DEB_DIR := build/deb/lightterm_$(DEB_VERSION)_$(ARCH)
DEB_FILE := dist/lightterm_$(DEB_VERSION)_$(ARCH).deb

WARNINGS := -Wall -Wextra -Wshadow -Wstrict-prototypes -Wformat=2
CFLAGS ?= -Os
CFLAGS += $(WARNINGS) -std=c11 -D_GNU_SOURCE -ffunction-sections -fdata-sections -fno-asynchronous-unwind-tables -fno-unwind-tables
LDFLAGS += -Wl,--gc-sections -Wl,--as-needed -s
CPPFLAGS += $(shell $(PKG_CONFIG) --cflags x11 xft)
LDLIBS += $(shell $(PKG_CONFIG) --libs x11 xft) -lz

SRC := src/main.c src/config.c src/term.c src/ui.c src/input.c
OBJ := $(SRC:src/%.c=build/%.o)
BIN := build/lightterm

.PHONY: all install uninstall clean run deb

all: $(BIN)

build:
	mkdir -p build

build/%.o: src/%.c src/lightterm.h src/ui.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BIN): $(OBJ) | build
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(OBJ) $(LDLIBS)

install: $(BIN)
	install -Dm755 $(BIN) $(DESTDIR)$(PREFIX)/bin/lightterm
	install -Dm644 data/se.lightterm.LightTerm.desktop \
		$(DESTDIR)$(PREFIX)/share/applications/se.lightterm.LightTerm.desktop
	install -Dm644 data/lightterm.svg \
		$(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/lightterm.svg
	install -Dm644 data/lightterm.1 \
		$(DESTDIR)$(PREFIX)/share/man/man1/lightterm.1
	install -Dm644 data/lightterm-integration.bash \
		$(DESTDIR)$(PREFIX)/share/lightterm/lightterm-integration.bash
	install -Dm644 data/lightterm-integration.zsh \
		$(DESTDIR)$(PREFIX)/share/lightterm/lightterm-integration.zsh
	install -Dm644 data/lightterm-integration.fish \
		$(DESTDIR)$(PREFIX)/share/lightterm/lightterm-integration.fish

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/lightterm
	rm -f $(DESTDIR)$(PREFIX)/share/applications/se.lightterm.LightTerm.desktop
	rm -f $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/lightterm.svg
	rm -f $(DESTDIR)$(PREFIX)/share/man/man1/lightterm.1
	rm -f $(DESTDIR)$(PREFIX)/share/lightterm/lightterm-integration.bash
	rm -f $(DESTDIR)$(PREFIX)/share/lightterm/lightterm-integration.zsh
	rm -f $(DESTDIR)$(PREFIX)/share/lightterm/lightterm-integration.fish

deb: $(BIN)
	rm -rf $(DEB_DIR)
	mkdir -p $(DEB_DIR)/DEBIAN $(DEB_DIR)/usr/share/doc/lightterm dist
	$(MAKE) install DESTDIR=$(abspath $(DEB_DIR)) PREFIX=/usr
	gzip -9n $(DEB_DIR)/usr/share/man/man1/lightterm.1
	install -m644 packaging/debian/copyright $(DEB_DIR)/usr/share/doc/lightterm/copyright
	install -m644 README.md $(DEB_DIR)/usr/share/doc/lightterm/README.md
	gzip -9nc packaging/debian/changelog > $(DEB_DIR)/usr/share/doc/lightterm/changelog.Debian.gz
	chmod 644 $(DEB_DIR)/usr/share/doc/lightterm/changelog.Debian.gz
	(cd $(DEB_DIR) && find usr -type f -print0 | sort -z | xargs -0 md5sum > DEBIAN/md5sums)
	size=$$(du -sk $(DEB_DIR) | cut -f1); \
	sed -e 's/@VERSION@/$(DEB_VERSION)/' -e 's/@ARCH@/$(ARCH)/' -e "s/@SIZE@/$$size/" \
		packaging/debian/control.in > $(DEB_DIR)/DEBIAN/control
	dpkg-deb --build --root-owner-group $(DEB_DIR) $(DEB_FILE)
	@echo "Byggde $(DEB_FILE)"

run: $(BIN)
	./$(BIN)

clean:
	rm -rf build
	rm -rf dist
