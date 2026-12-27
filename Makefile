PREFIX ?= /usr/local
PKGS = gtk+-wayland-3.0 gtk-layer-shell-0 wayland-client libpulse-mainloop-glib json-glib-1.0 gstreamer-app-1.0 gstreamer-pbutils-1.0
XML = $(shell pkg-config --variable=pkgdatadir wayland-protocols)/staging
PROTOCOLS = ext-image-copy-capture ext-image-capture-source ext-foreign-toplevel-list
GENERATED = $(PROTOCOLS:%=build/%.o)
HOST = $(patsubst native/%.cpp,build/%.o,$(wildcard native/*.cpp))
CPPFLAGS += -Ibuild $(shell pkg-config --cflags $(PKGS))
CXXFLAGS += -std=c++20 -Wall -Wextra -Wno-missing-field-initializers -O2 -MMD

all: build/glint

build:
	mkdir -p $@

build/core.h build/libcore.a &: core/package.blood $(wildcard core/src/*.blood) | build
	cd core && blood build glint --release --emit staticlib --emit-header ../build/core.h -o ../build/libcore.a

build/ids.h: core/src/glint.blood | build
	sed -nE 's/^priv const ([A-Z_]+): i32 = ([0-9]+)$$/constexpr int \1 = \2;/p' $< > $@

$(GENERATED): build/%.o: | build
	wayland-scanner client-header $(XML)/$*/$*-v1.xml build/$*.h
	wayland-scanner private-code $(XML)/$*/$*-v1.xml build/$*.c
	$(CC) $(CPPFLAGS) -c build/$*.c -o $@

$(HOST): build/%.o: native/%.cpp build/core.h build/ids.h $(GENERATED)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

build/glint: $(HOST) $(GENERATED) build/libcore.a
	$(CXX) $^ $(shell pkg-config --libs $(PKGS)) -pthread -ldl -o $@

check: all
	cd core && blood test --release
	build/glint --help

install: all
	install -Dm755 build/glint $(PREFIX)/bin/glint
	install -Dm644 data/io.github.glint.Recorder.desktop $(PREFIX)/share/applications/io.github.glint.Recorder.desktop
	install -Dm644 data/glint.svg $(PREFIX)/share/icons/hicolor/scalable/apps/glint.svg

-include $(HOST:.o=.d)
.PHONY: all check install
