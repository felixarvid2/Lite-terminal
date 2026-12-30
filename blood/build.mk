# Native Blood engine, sharing the Linux platform and renderer sources. Keep
# separate objects as LT_BLOOD changes the layout of Term and the Cell type.
LOCAL_BLOOD := $(abspath .deps/blood-0.0.27/blood)
BLOOD ?= $(if $(wildcard $(LOCAL_BLOOD)),$(LOCAL_BLOOD),blood)
BLOOD_CPU ?= generic
BLOOD_LIB := build/blood/liblightterm.a
BLOOD_ASAN := build/blood/liblightterm-asan.a
BLOOD_HEADER := build/blood/lightterm-blood.h
BLOOD_LAUNCHER := build/lightterm-blood
BLOOD_X := build/lightterm-blood-x11
BLOOD_WL := build/lightterm-blood-wayland
BLOOD_FLAGS := -DLT_BLOOD -Ibuild/blood
BLOOD_LIBS := -lm -pthread
BLOOD_SRC := $(subst src/term.c,src/term_blood.c,$(SRC))
BLOOD_OBJ := $(BLOOD_SRC:src/%.c=build/blood/%.o)
BLOOD_WL_OBJ := $(filter-out build/blood/main.o build/blood/ui.o build/blood/input.o,$(BLOOD_OBJ)) \
                $(patsubst build/wayland/%,build/blood/%,$(filter build/wayland/wl_%.o,$(WL_OBJ))) \
                $(filter %-protocol.o,$(WL_OBJ))
BLOOD_HEADERS := src/lightterm.h src/edition.h src/term_internal.h $(BLOOD_HEADER)
BLOOD_TEST_SRC := src/term_blood.c src/term_host.c src/emoji.c src/image.c src/config.c src/i18n.c

.PHONY: blood blood-x11 blood-wayland test-blood security-blood smoke-blood \
        smoke-blood-wayland security-blood-wayland bench-blood
blood: blood-x11 blood-wayland
blood-x11: $(BLOOD_LAUNCHER) $(BLOOD_X)
blood-wayland: $(BLOOD_LAUNCHER) $(BLOOD_WL)

build/blood:
	mkdir -p $@

$(BLOOD_LIB) $(BLOOD_HEADER) &: $(wildcard blood/*.blood) blood/build.mk | build/blood
	cd blood && BLOOD_CPU=$(BLOOD_CPU) $(BLOOD) build lightterm --offline \
		--emit staticlib --emit-header ../$(BLOOD_HEADER) --opt s -o ../$(BLOOD_LIB)
	@touch -c $(BLOOD_LIB) $(BLOOD_HEADER)

# Instrument the engine itself as well as the C adapter and test program.
$(BLOOD_ASAN): $(BLOOD_LIB)
	cd blood && BLOOD_CPU=$(BLOOD_CPU) $(BLOOD) build lightterm --offline \
		--emit staticlib --asan --opt 1 -o ../$@
	@touch -c $@

$(BLOOD_LAUNCHER): src/launcher.c src/edition.h | build
	$(CC) $(CFLAGS) $(LDFLAGS) -DLT_BLOOD -o $@ $<

build/blood/%.o: src/%.c $(BLOOD_HEADERS) src/ui.h | build/blood
	$(CC) $(CPPFLAGS) $(BLOOD_FLAGS) $(CFLAGS) -c $< -o $@

build/blood/wl_%.o: src/wayland/wl_%.c $(BLOOD_HEADERS) src/wayland/wl.h $(WL_PROTO_HDR) | build/blood
	$(CC) $(WL_CPPFLAGS) $(BLOOD_FLAGS) $(CFLAGS) -c $< -o $@

$(BLOOD_X): $(BLOOD_OBJ) $(BLOOD_LIB)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(BLOOD_OBJ) $(BLOOD_LIB) $(BLOOD_LIBS) $(LDLIBS)

$(BLOOD_WL): $(BLOOD_WL_OBJ) $(BLOOD_LIB)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(BLOOD_WL_OBJ) $(BLOOD_LIB) $(BLOOD_LIBS) $(WL_LDLIBS)

build/blood/test_config: tests/test_config.c src/config.c src/i18n.c $(BLOOD_HEADERS)
	$(CC) $(CPPFLAGS) $(BLOOD_FLAGS) -Isrc $(TEST_CFLAGS) -o $@ $< src/config.c src/i18n.c $(LDLIBS)

build/blood/test_term: tests/test_term.c $(BLOOD_TEST_SRC) $(BLOOD_HEADERS) $(BLOOD_LIB)
	$(CC) $(CPPFLAGS) $(BLOOD_FLAGS) -Isrc $(TEST_CFLAGS) -o $@ \
		$< $(BLOOD_TEST_SRC) $(BLOOD_LIB) $(BLOOD_LIBS) $(LDLIBS)

build/blood/test_security build/blood/fuzz_term: build/blood/%: tests/%.c $(BLOOD_TEST_SRC) $(BLOOD_HEADERS) $(BLOOD_ASAN)
	$(CC) $(CPPFLAGS) $(BLOOD_FLAGS) -Isrc $(TEST_CFLAGS) $(SAN_FLAGS) -o $@ \
		$< $(BLOOD_TEST_SRC) $(BLOOD_ASAN) $(BLOOD_LIBS) $(LDLIBS)

test-blood: blood build/blood/test_term build/blood/test_config
	cd blood && $(BLOOD) check && $(BLOOD) lint && $(BLOOD) test --engine native --release
	./build/blood/test_term
	./build/blood/test_config
	bash tests/blood-cli.sh $(abspath $(BLOOD_LAUNCHER)) $(VERSION)

security-blood: build/blood/test_security build/blood/fuzz_term
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 ./build/blood/test_security
	@for s in $(SECURITY_SEEDS); do \
		ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 ./build/blood/fuzz_term $(FUZZ_ITERS) $$s || exit 1; \
	done

build/blood/lightterm-asan: $(BLOOD_SRC) $(BLOOD_HEADERS) src/ui.h $(BLOOD_ASAN)
	$(CC) $(CPPFLAGS) $(BLOOD_FLAGS) $(TEST_CFLAGS) $(SAN_FLAGS) -o $@ \
		$(BLOOD_SRC) $(BLOOD_ASAN) $(BLOOD_LIBS) $(LDLIBS)

smoke-blood: $(BLOOD_X) build/blood/lightterm-asan
	BIN=$(abspath $(BLOOD_X)) ASAN_BIN=$(abspath build/blood/lightterm-asan) bash tests/smoke.sh

smoke-blood-wayland: $(BLOOD_WL) build/wl_harness
	EXPECTED_NAME="LightTerm Blood" BIN=$(abspath $(BLOOD_WL)) HARNESS=$(abspath build/wl_harness) bash tests/smoke-wayland.sh

security-blood-wayland: $(BLOOD_WL) build/wl_harness
	BIN=$(abspath $(BLOOD_WL)) HARNESS=$(abspath build/wl_harness) bash tests/security-wayland.sh

bench-blood: blood build/wl_harness
	bash benchmarks/bench.sh $(abspath $(BLOOD_X)) $(abspath $(BLOOD_WL))

.PHONY: blood-toolchain install-blood uninstall-blood
blood-toolchain:
	bash scripts/install-blood.sh

# The Blood package can be installed and removed alongside lightterm. In
# particular, avoid ownership conflicts with the original terminfo entries.
build/blood/lightterm-blood.ti: data/lightterm.ti | build/blood
	sed -e 's/lightterm-256color/lightterm-blood-256color/g' \
		-e 's/^lightterm|/lightterm-blood|/' -e 's/|LightTerm/|LightTerm Blood/' $< > $@

install-blood: blood build/blood/lightterm-blood.ti
	install -Dm755 $(BLOOD_LAUNCHER) $(DESTDIR)$(PREFIX)/bin/lightterm-blood
	install -Dm755 $(BLOOD_X) $(DESTDIR)$(PREFIX)/bin/lightterm-blood-x11
	install -Dm755 $(BLOOD_WL) $(DESTDIR)$(PREFIX)/bin/lightterm-blood-wayland
	install -Dm644 data/se.lightterm.LightTerm.Blood.desktop \
		$(DESTDIR)$(PREFIX)/share/applications/se.lightterm.LightTerm.Blood.desktop
	install -Dm644 data/lightterm-blood.svg \
		$(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/lightterm-blood.svg
	install -Dm644 data/lightterm-blood.1 $(DESTDIR)$(PREFIX)/share/man/man1/lightterm-blood.1
	install -Dm644 -t $(DESTDIR)$(PREFIX)/share/lightterm-blood data/lightterm-integration.*
	install -Dm644 -t $(DESTDIR)$(PREFIX)/share/doc/lightterm-blood/blood packaging/blood/*
	mkdir -p $(DESTDIR)$(PREFIX)/share/terminfo
	tic -x -o $(DESTDIR)$(PREFIX)/share/terminfo build/blood/lightterm-blood.ti

uninstall-blood:
	rm -f $(DESTDIR)$(PREFIX)/bin/lightterm-blood
	rm -f $(DESTDIR)$(PREFIX)/bin/lightterm-blood-x11
	rm -f $(DESTDIR)$(PREFIX)/bin/lightterm-blood-wayland
	rm -f $(DESTDIR)$(PREFIX)/share/applications/se.lightterm.LightTerm.Blood.desktop
	rm -f $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/lightterm-blood.svg
	rm -f $(DESTDIR)$(PREFIX)/share/man/man1/lightterm-blood.1
	rm -f $(addprefix $(DESTDIR)$(PREFIX)/share/lightterm-blood/,$(notdir $(wildcard data/lightterm-integration.*)))
	rm -f $(addprefix $(DESTDIR)$(PREFIX)/share/doc/lightterm-blood/blood/,$(notdir $(wildcard packaging/blood/*)))
	rm -f $(DESTDIR)$(PREFIX)/share/terminfo/l/lightterm-blood
	rm -f $(DESTDIR)$(PREFIX)/share/terminfo/l/lightterm-blood-256color


.PHONY: smoke-editions
smoke-editions: all blood-x11
	bash tests/editions.sh $(abspath $(LAUNCHER)) $(abspath $(BLOOD_LAUNCHER))
