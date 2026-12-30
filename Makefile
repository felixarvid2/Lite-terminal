# LightTerm – bygg och installera
# Använd: make, make install, make uninstall, make clean

CC ?= cc
PKG_CONFIG ?= pkg-config
PREFIX ?= /usr/local
DESTDIR ?=
VERSION := 3.1.0
ARCH := $(shell dpkg --print-architecture 2>/dev/null || echo amd64)
DEB_VERSION := $(VERSION)-1
DEB_SUFFIX := $(DEB_VERSION)_$(ARCH)
DEB_DIR = build/deb/$(DEB_NAME)_$(DEB_SUFFIX)
DEB_FILE = dist/$(DEB_NAME)_$(DEB_SUFFIX).deb
DEB_DOC = $(DEB_DIR)/usr/share/doc/$(DEB_NAME)

WARNINGS := -Wall -Wextra -Wshadow -Wstrict-prototypes -Wformat=2
CFLAGS ?= -Os
CFLAGS += $(WARNINGS) -std=c11 -D_GNU_SOURCE -ffunction-sections -fdata-sections -fno-asynchronous-unwind-tables -fno-unwind-tables
LDFLAGS += -Wl,--gc-sections -Wl,--as-needed -s
CPPFLAGS += $(shell $(PKG_CONFIG) --cflags x11 xft)
LDLIBS += $(shell $(PKG_CONFIG) --libs x11 xft) -lfontconfig -lz

SRC := src/main.c src/config.c src/i18n.c src/term.c src/term_host.c src/emoji.c src/image.c src/session.c src/ui.c src/input.c
OBJ := $(SRC:src/%.c=build/%.o)
BIN := build/lightterm-x11
LAUNCHER := build/lightterm

# Wayland-versionen (separat binär så att X11-bygget inte får Wayland-beroenden)
WL_PKGS := wayland-client xkbcommon cairo pangocairo fontconfig
WAYLAND_SCANNER ?= wayland-scanner
WAYLAND_PROTOCOLS_DIR ?= $(shell $(PKG_CONFIG) --variable=pkgdatadir wayland-protocols)
WL_PROTO_SRC := build/xdg-shell-protocol.c build/xdg-decoration-protocol.c \
                build/text-input-protocol.c build/primary-selection-protocol.c \
                build/viewporter-protocol.c build/fractional-scale-protocol.c
WL_PROTO_HDR := build/xdg-shell-client-protocol.h build/xdg-decoration-client-protocol.h \
                build/text-input-client-protocol.h build/primary-selection-client-protocol.h \
                build/viewporter-client-protocol.h build/fractional-scale-client-protocol.h
WL_SRC := src/wayland/wl_gfx.c src/wayland/wl_ui.c src/wayland/wl_main.c
WL_OBJ := build/wayland/wl_gfx.o build/wayland/wl_ui.o build/wayland/wl_input.o \
          build/wayland/wl_main.o build/wayland/xdg-shell-protocol.o \
          build/wayland/xdg-decoration-protocol.o \
          build/wayland/text-input-protocol.o build/wayland/primary-selection-protocol.o \
          build/wayland/viewporter-protocol.o build/wayland/fractional-scale-protocol.o \
          build/wayland/term.o build/wayland/term_host.o build/wayland/config.o build/wayland/i18n.o build/wayland/emoji.o build/wayland/image.o build/wayland/session.o
WL_BIN := build/lightterm-wayland
WL_CPPFLAGS := $(shell $(PKG_CONFIG) --cflags x11 $(WL_PKGS)) -Isrc -Isrc/wayland -Ibuild
WL_LDLIBS := $(shell $(PKG_CONFIG) --libs $(WL_PKGS)) -lz -lm

TEST_CFLAGS := $(WARNINGS) -std=c11 -D_GNU_SOURCE -g -O1
SAN_FLAGS := -fsanitize=address,undefined -fno-omit-frame-pointer -g -O1
FUZZ_ITERS ?= 3000

.PHONY: all install uninstall clean run deb deb-blood release-packages test asan fuzz security smoke bench wayland install-wayland wl-harness smoke-wayland security-wayland

all: $(LAUNCHER) $(BIN)

run: all
	./$(LAUNCHER)

build:
	mkdir -p build

build/term.o build/term_host.o build/test_term build/fuzz_term build/test_security build/lightterm-asan: src/term_internal.h

build/%.o: src/%.c src/lightterm.h src/edition.h src/ui.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BIN): $(OBJ) | build
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(OBJ) $(LDLIBS)

$(LAUNCHER): src/launcher.c src/lightterm.h src/edition.h | build
	$(CC) $(CFLAGS) -o $@ src/launcher.c

# Wayland-versionen
wayland: $(WL_BIN)

build/wayland:
	mkdir -p build/wayland

build/xdg-shell-client-protocol.h: $(WAYLAND_PROTOCOLS_DIR)/stable/xdg-shell/xdg-shell.xml | build
	$(WAYLAND_SCANNER) client-header $< $@

build/xdg-shell-protocol.c: $(WAYLAND_PROTOCOLS_DIR)/stable/xdg-shell/xdg-shell.xml | build
	$(WAYLAND_SCANNER) private-code $< $@

build/xdg-decoration-client-protocol.h: $(WAYLAND_PROTOCOLS_DIR)/unstable/xdg-decoration/xdg-decoration-unstable-v1.xml | build
	$(WAYLAND_SCANNER) client-header $< $@

build/xdg-decoration-protocol.c: $(WAYLAND_PROTOCOLS_DIR)/unstable/xdg-decoration/xdg-decoration-unstable-v1.xml | build
	$(WAYLAND_SCANNER) private-code $< $@

build/wayland/xdg-shell-protocol.o: build/xdg-shell-protocol.c build/xdg-shell-client-protocol.h | build/wayland
	$(CC) $(WL_CPPFLAGS) $(CFLAGS) -c $< -o $@

build/wayland/xdg-decoration-protocol.o: build/xdg-decoration-protocol.c build/xdg-decoration-client-protocol.h | build/wayland
	$(CC) $(WL_CPPFLAGS) $(CFLAGS) -c $< -o $@

# Fler protokoll: inmatningsmetod, primärval, viewporter och bråkdels-skalning
build/text-input-client-protocol.h: $(WAYLAND_PROTOCOLS_DIR)/unstable/text-input/text-input-unstable-v3.xml | build
	$(WAYLAND_SCANNER) client-header $< $@
build/text-input-protocol.c: $(WAYLAND_PROTOCOLS_DIR)/unstable/text-input/text-input-unstable-v3.xml | build
	$(WAYLAND_SCANNER) private-code $< $@
build/primary-selection-client-protocol.h: $(WAYLAND_PROTOCOLS_DIR)/unstable/primary-selection/primary-selection-unstable-v1.xml | build
	$(WAYLAND_SCANNER) client-header $< $@
build/primary-selection-protocol.c: $(WAYLAND_PROTOCOLS_DIR)/unstable/primary-selection/primary-selection-unstable-v1.xml | build
	$(WAYLAND_SCANNER) private-code $< $@
build/viewporter-client-protocol.h: $(WAYLAND_PROTOCOLS_DIR)/stable/viewporter/viewporter.xml | build
	$(WAYLAND_SCANNER) client-header $< $@
build/viewporter-protocol.c: $(WAYLAND_PROTOCOLS_DIR)/stable/viewporter/viewporter.xml | build
	$(WAYLAND_SCANNER) private-code $< $@
build/fractional-scale-client-protocol.h: $(WAYLAND_PROTOCOLS_DIR)/staging/fractional-scale/fractional-scale-v1.xml | build
	$(WAYLAND_SCANNER) client-header $< $@
build/fractional-scale-protocol.c: $(WAYLAND_PROTOCOLS_DIR)/staging/fractional-scale/fractional-scale-v1.xml | build
	$(WAYLAND_SCANNER) private-code $< $@

build/wayland/text-input-protocol.o: build/text-input-protocol.c build/text-input-client-protocol.h | build/wayland
	$(CC) $(WL_CPPFLAGS) $(CFLAGS) -c $< -o $@
build/wayland/primary-selection-protocol.o: build/primary-selection-protocol.c build/primary-selection-client-protocol.h | build/wayland
	$(CC) $(WL_CPPFLAGS) $(CFLAGS) -c $< -o $@
build/wayland/viewporter-protocol.o: build/viewporter-protocol.c build/viewporter-client-protocol.h | build/wayland
	$(CC) $(WL_CPPFLAGS) $(CFLAGS) -c $< -o $@
build/wayland/fractional-scale-protocol.o: build/fractional-scale-protocol.c build/fractional-scale-client-protocol.h | build/wayland
	$(CC) $(WL_CPPFLAGS) $(CFLAGS) -c $< -o $@

build/wayland/wl_%.o: src/wayland/wl_%.c src/lightterm.h src/edition.h src/wayland/wl.h $(WL_PROTO_HDR) | build/wayland
	$(CC) $(WL_CPPFLAGS) $(CFLAGS) -c $< -o $@

build/wayland/term.o build/wayland/term_host.o: build/wayland/%.o: src/%.c src/lightterm.h src/edition.h src/term_internal.h | build/wayland
	$(CC) $(WL_CPPFLAGS) $(CFLAGS) -c $< -o $@

build/wayland/config.o: src/config.c src/lightterm.h src/edition.h | build/wayland
	$(CC) $(WL_CPPFLAGS) $(CFLAGS) -c $< -o $@

build/wayland/i18n.o: src/i18n.c src/lightterm.h src/edition.h | build/wayland
	$(CC) $(WL_CPPFLAGS) $(CFLAGS) -c $< -o $@

build/wayland/emoji.o: src/emoji.c src/lightterm.h src/edition.h | build/wayland
	$(CC) $(WL_CPPFLAGS) $(CFLAGS) -c $< -o $@

build/wayland/image.o: src/image.c src/lightterm.h src/edition.h | build/wayland
	$(CC) $(WL_CPPFLAGS) $(CFLAGS) -c $< -o $@

build/wayland/session.o: src/session.c src/lightterm.h src/edition.h | build/wayland
	$(CC) $(WL_CPPFLAGS) $(CFLAGS) -c $< -o $@

$(WL_BIN): $(WL_OBJ) | build
	$(CC) $(CFLAGS) -Wl,--gc-sections -Wl,--as-needed -s -o $@ $(WL_OBJ) $(WL_LDLIBS)

# Wayland-bygge med AddressSanitizer och UBSan för röktestet
WL_ASAN := build/lightterm-wayland-asan
WL_ASAN_SRC := $(patsubst build/wayland/wl_%.o,src/wayland/wl_%.c,$(filter build/wayland/wl_%.o,$(WL_OBJ))) \
               $(patsubst build/wayland/%.o,src/%.c,$(filter-out build/wayland/wl_%.o %-protocol.o,$(WL_OBJ)))
$(WL_ASAN): $(WL_ASAN_SRC) $(WL_PROTO_SRC) $(WL_PROTO_HDR) src/lightterm.h src/edition.h src/term_internal.h src/wayland/wl.h | build
	$(CC) $(WL_CPPFLAGS) $(WARNINGS) -std=c11 -D_GNU_SOURCE $(SAN_FLAGS) -o $@ $(WL_ASAN_SRC) $(WL_PROTO_SRC) $(WL_LDLIBS)

install-wayland: $(WL_BIN) $(LAUNCHER) data/lightterm.ti
	install -Dm755 $(WL_BIN) $(DESTDIR)$(PREFIX)/bin/lightterm-backend-wayland
	install -Dm755 $(LAUNCHER) $(DESTDIR)$(PREFIX)/bin/lightterm-wayland
	install -Dm644 data/se.lightterm.LightTerm.wayland.desktop \
		$(DESTDIR)$(PREFIX)/share/applications/se.lightterm.LightTerm.wayland.desktop
	install -Dm644 data/lightterm.svg \
		$(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/lightterm.svg
	install -Dm644 data/lightterm-wayland.1 \
		$(DESTDIR)$(PREFIX)/share/man/man1/lightterm-wayland.1
	install -Dm644 data/lightterm-integration.bash \
		$(DESTDIR)$(PREFIX)/share/lightterm/lightterm-integration.bash
	install -Dm644 data/lightterm-integration.zsh \
		$(DESTDIR)$(PREFIX)/share/lightterm/lightterm-integration.zsh
	install -Dm644 data/lightterm-integration.fish \
		$(DESTDIR)$(PREFIX)/share/lightterm/lightterm-integration.fish
	install -Dm644 data/lightterm-integration.nu \
		$(DESTDIR)$(PREFIX)/share/lightterm/lightterm-integration.nu
	mkdir -p $(DESTDIR)$(PREFIX)/share/terminfo
	tic -x -o $(DESTDIR)$(PREFIX)/share/terminfo data/lightterm.ti

# Testkompositor för Wayland-versionen (används av smoke-wayland)
build/xdg-shell-server-protocol.h: $(WAYLAND_PROTOCOLS_DIR)/stable/xdg-shell/xdg-shell.xml | build
	$(WAYLAND_SCANNER) server-header $< $@

build/wayland/xdg-shell-server-protocol.o: build/xdg-shell-protocol.c build/xdg-shell-server-protocol.h | build/wayland
	$(CC) $(shell $(PKG_CONFIG) --cflags wayland-server) -Ibuild $(CFLAGS) -c $< -o $@

# Serverhuvuden för den falska kompositorn
build/text-input-server-protocol.h: $(WAYLAND_PROTOCOLS_DIR)/unstable/text-input/text-input-unstable-v3.xml | build
	$(WAYLAND_SCANNER) server-header $< $@
build/primary-selection-server-protocol.h: $(WAYLAND_PROTOCOLS_DIR)/unstable/primary-selection/primary-selection-unstable-v1.xml | build
	$(WAYLAND_SCANNER) server-header $< $@
build/viewporter-server-protocol.h: $(WAYLAND_PROTOCOLS_DIR)/stable/viewporter/viewporter.xml | build
	$(WAYLAND_SCANNER) server-header $< $@
build/fractional-scale-server-protocol.h: $(WAYLAND_PROTOCOLS_DIR)/staging/fractional-scale/fractional-scale-v1.xml | build
	$(WAYLAND_SCANNER) server-header $< $@

build/wl_harness: tests/wl_harness.c build/xdg-shell-server-protocol.h build/wayland/xdg-shell-server-protocol.o \
                  build/text-input-server-protocol.h build/primary-selection-server-protocol.h \
                  build/viewporter-server-protocol.h build/fractional-scale-server-protocol.h \
                  build/wayland/text-input-protocol.o build/wayland/primary-selection-protocol.o \
                  build/wayland/viewporter-protocol.o build/wayland/fractional-scale-protocol.o \
                  src/lightterm.h src/edition.h | build
	$(CC) $(shell $(PKG_CONFIG) --cflags wayland-server) -Ibuild -Itests $(WARNINGS) -std=c11 -D_GNU_SOURCE -g -O1 -o $@ tests/wl_harness.c \
		build/wayland/xdg-shell-server-protocol.o build/wayland/text-input-protocol.o \
		build/wayland/primary-selection-protocol.o build/wayland/viewporter-protocol.o \
		build/wayland/fractional-scale-protocol.o $(shell $(PKG_CONFIG) --libs wayland-server) -lrt

wl-harness: build/wl_harness

# Röktest för Wayland-versionen med falsk kompositor (kräver ingen skärm)
smoke-wayland: $(WL_BIN) $(WL_ASAN) build/wl_harness
	BIN=$(abspath $(WL_BIN)) ASAN_BIN=$(abspath $(WL_ASAN)) HARNESS=$(abspath build/wl_harness) bash tests/smoke-wayland.sh

# Säkerhetstester för Wayland-versionen med falsk kompositor
security-wayland: $(WL_BIN) build/wl_harness
	BIN=$(abspath $(WL_BIN)) HARNESS=$(abspath build/wl_harness) bash tests/security-wayland.sh

install: $(LAUNCHER) $(BIN) data/lightterm.ti
	install -Dm755 $(LAUNCHER) $(DESTDIR)$(PREFIX)/bin/lightterm
	install -Dm755 $(BIN) $(DESTDIR)$(PREFIX)/bin/lightterm-x11
	install -Dm755 $(LAUNCHER) $(DESTDIR)$(PREFIX)/bin/lightterm-wayland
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
	install -Dm644 data/lightterm-integration.nu \
		$(DESTDIR)$(PREFIX)/share/lightterm/lightterm-integration.nu
	mkdir -p $(DESTDIR)$(PREFIX)/share/terminfo
	tic -x -o $(DESTDIR)$(PREFIX)/share/terminfo data/lightterm.ti

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/lightterm
	rm -f $(DESTDIR)$(PREFIX)/bin/lightterm-x11
	rm -f $(DESTDIR)$(PREFIX)/bin/lightterm-backend-wayland
	rm -f $(DESTDIR)$(PREFIX)/bin/lightterm-wayland
	rm -f $(DESTDIR)$(PREFIX)/share/applications/se.lightterm.LightTerm.desktop
	rm -f $(DESTDIR)$(PREFIX)/share/applications/se.lightterm.LightTerm.wayland.desktop
	rm -f $(DESTDIR)$(PREFIX)/share/man/man1/lightterm-wayland.1
	rm -f $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/lightterm.svg
	rm -f $(DESTDIR)$(PREFIX)/share/man/man1/lightterm.1
	rm -f $(DESTDIR)$(PREFIX)/share/lightterm/lightterm-integration.bash
	rm -f $(DESTDIR)$(PREFIX)/share/lightterm/lightterm-integration.zsh
	rm -f $(DESTDIR)$(PREFIX)/share/lightterm/lightterm-integration.fish
	rm -f $(DESTDIR)$(PREFIX)/share/lightterm/lightterm-integration.nu
	rm -f $(DESTDIR)$(PREFIX)/share/terminfo/l/lightterm
	rm -f $(DESTDIR)$(PREFIX)/share/terminfo/l/lightterm-256color

deb: DEB_NAME := lightterm
deb: DEB_INSTALL := install install-wayland
deb: DEB_CONTROL := packaging/debian/control.in
deb: all wayland

deb-blood: DEB_NAME := lightterm-blood
deb-blood: DEB_INSTALL := install-blood
deb-blood: DEB_CONTROL := packaging/debian/blood-control.in
deb-blood: blood

deb deb-blood:
	rm -rf $(DEB_DIR)
	mkdir -p $(DEB_DIR)/DEBIAN $(DEB_DOC) dist
	+set -e; for target in $(DEB_INSTALL); do \
		$(MAKE) $$target DESTDIR=$(abspath $(DEB_DIR)) PREFIX=/usr; \
	done
	gzip -9n $(DEB_DIR)/usr/share/man/man1/*.1
	install -m644 packaging/debian/copyright README.md README.sv.md $(DEB_DOC)/
	gzip -9nc packaging/debian/changelog > $(DEB_DOC)/changelog.Debian.gz
	(cd $(DEB_DIR) && find usr -type f -print0 | sort -z | xargs -0 md5sum > DEBIAN/md5sums)
	size=$$(du -sk $(DEB_DIR) | cut -f1); \
	glibc=$$(LC_ALL=C objdump -T $(DEB_DIR)/usr/bin/* | sed -n 's/.*(GLIBC_\([0-9.]*\)).*/\1/p' | sort -Vu | tail -n 1); \
	test -n "$$glibc" && sed -e 's/@VERSION@/$(DEB_VERSION)/' -e 's/@ARCH@/$(ARCH)/' \
		-e "s/@GLIBC@/$$glibc/" -e "s/@SIZE@/$$size/" $(DEB_CONTROL) > $(DEB_DIR)/DEBIAN/control
	chmod -R u+rwX,go+rX $(DEB_DIR)
	dpkg-deb --build --root-owner-group $(DEB_DIR) $(DEB_FILE)
	@echo "Byggde $(DEB_FILE)"

release-packages: deb deb-blood
	cd dist && sha256sum lightterm_$(DEB_SUFFIX).deb lightterm-blood_$(DEB_SUFFIX).deb > SHA256SUMS
	bash tests/deb.sh $(VERSION) $(DEB_SUFFIX)

# Enhetstester för terminalkärna, inställningar och översättning
test: build/test_term build/test_config build/test_session $(LAUNCHER)
	./build/test_term
	./build/test_config
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 ./build/test_session
	bash tests/launcher.sh $(abspath $(LAUNCHER))

build/test_term: tests/test_term.c src/term.c src/term_host.c src/emoji.c src/image.c src/config.c src/i18n.c src/lightterm.h src/edition.h | build
	$(CC) $(CPPFLAGS) -Isrc $(TEST_CFLAGS) -o $@ tests/test_term.c src/term.c src/term_host.c src/emoji.c src/image.c src/config.c src/i18n.c $(LDLIBS)

build/test_config: tests/test_config.c src/config.c src/i18n.c src/lightterm.h src/edition.h | build
	$(CC) $(CPPFLAGS) -Isrc $(TEST_CFLAGS) -o $@ tests/test_config.c src/config.c src/i18n.c $(LDLIBS)

build/test_session: tests/test_session.c src/session.c src/lightterm.h src/edition.h | build
	$(CC) $(CPPFLAGS) -Isrc $(WARNINGS) -std=c11 -D_GNU_SOURCE $(SAN_FLAGS) -o $@ tests/test_session.c src/session.c

# Bygge med AddressSanitizer, LeakSanitizer och UBSan
asan: build/lightterm-asan
build/lightterm-asan: $(SRC) src/lightterm.h src/edition.h src/ui.h | build
	$(CC) $(CPPFLAGS) $(WARNINGS) -std=c11 -D_GNU_SOURCE $(SAN_FLAGS) -o $@ $(SRC) $(LDLIBS)

# Röktest under Xvfb (hoppar över om Xvfb eller xdotool saknas)
smoke: $(BIN) build/lightterm-asan
	BIN=$(abspath $(BIN)) ASAN_BIN=$(abspath build/lightterm-asan) bash tests/smoke.sh

# Fuzzning av terminaltolken med sanitizers
fuzz: build/fuzz_term
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 ./build/fuzz_term $(FUZZ_ITERS)
build/fuzz_term: tests/fuzz_term.c src/term.c src/term_host.c src/image.c src/config.c src/i18n.c src/lightterm.h src/edition.h | build
	$(CC) $(CPPFLAGS) -Isrc $(WARNINGS) -std=c11 -D_GNU_SOURCE $(SAN_FLAGS) -o $@ tests/fuzz_term.c src/term.c src/term_host.c src/image.c src/config.c src/i18n.c $(LDLIBS)

# Säkerhetstester med sanitizers: fientlig utdata, config och flera fuzzfrön
SECURITY_SEEDS ?= 1 7 42 1337 65535
security: build/test_security build/fuzz_term
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 ./build/test_security
	@for s in $(SECURITY_SEEDS); do \
		ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 ./build/fuzz_term $(FUZZ_ITERS) $$s || exit 1; \
	done
build/test_security: tests/test_security.c src/term.c src/term_host.c src/image.c src/config.c src/i18n.c src/lightterm.h src/edition.h | build
	$(CC) $(CPPFLAGS) -Isrc $(WARNINGS) -std=c11 -D_GNU_SOURCE $(SAN_FLAGS) -o $@ tests/test_security.c src/term.c src/term_host.c src/image.c src/config.c src/i18n.c $(LDLIBS)

# Prestandamätning under Xvfb
bench: $(BIN)
	bash benchmarks/bench.sh $(abspath $(BIN))

clean:
	rm -rf build
	rm -rf dist

include blood/build.mk
