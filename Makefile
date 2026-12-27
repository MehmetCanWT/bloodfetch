PREFIX  ?= $(HOME)/.local
BINDIR  := $(PREFIX)/bin
BLOOD   ?= $(shell command -v blood 2>/dev/null || echo $(HOME)/.blood/bin/blood)
CC      ?= clang
CFLAGS  := -Wall -Wextra -Wpedantic -Wconversion -Wshadow -fsyntax-only -I/usr/include/webp
VERSION := 1.2.0
BINARY  := bloodfetch

.PHONY: all build release check test lint install uninstall clean dist

all: release

build:
	$(BLOOD) build -o $(BINARY)

release:
	BLOOD_CPU=native $(BLOOD) build --release --opt 3 --lto thin -o $(BINARY)

check:
	$(CC) $(CFLAGS) c/sysinfo.c c/media.c
	$(BLOOD) check --all-errors

test:
	$(BLOOD) test

lint:
	$(BLOOD) lint --dead --entry bloodfetch.main

install: release
	install -d "$(BINDIR)"
	install -m 755 "$(BINARY)" "$(BINDIR)/$(BINARY)"
	install -Dm644 docs/bloodfetch.1 "$(PREFIX)/share/man/man1/bloodfetch.1"

uninstall:
	rm -f "$(BINDIR)/$(BINARY)" "$(PREFIX)/share/man/man1/bloodfetch.1"

clean:
	rm -rf "$(BINARY)" dist

dist: release
	mkdir -p dist
	tar -czf "dist/$(BINARY)-$(VERSION)-linux-$$(uname -m).tar.gz" "$(BINARY)" README.md LICENSE CHANGELOG.md install.sh docs/bloodfetch.1
	cd dist && sha256sum "$(BINARY)-$(VERSION)-linux-$$(uname -m).tar.gz" > SHA256SUMS.txt
