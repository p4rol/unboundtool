# Copyright (c) 2026 p4rol
#
# Permission to use, copy, modify, and distribute this software for any
# purpose with or without fee is hereby granted, provided that the above
# copyright notice and this permission notice appear in all copies.
#
# THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
# WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
# MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
# ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
# WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
# ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
# OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
#
# unboundtool: works with BSD make and GNU make.

PROG=		unboundtool
PREFIX?=	/usr/local
BINDIR?=	$(PREFIX)/bin
MANDIR?=	$(PREFIX)/man
FISHDIR?=	$(PREFIX)/share/fish/vendor_completions.d

CC?=		cc
CFLAGS?=	-O2 -g
WARNFLAGS=	-std=c11 -Wall -Wextra -Wpedantic -Wshadow -Wpointer-arith \
		-Wcast-qual -Wstrict-prototypes -Wmissing-prototypes \
		-Wformat=2 -Werror
ALL_CFLAGS=	$(WARNFLAGS) $(CFLAGS) -Isrc

SRCS=		src/unboundtool.c src/cmd_add.c src/cmd_check.c \
		src/cmd_fix.c src/cmd_hosts.c src/cmd_import.c \
		src/cmd_remove.c src/cmd_tidy.c src/add.c src/check.c \
		src/compat.c src/conf.c src/fix.c src/hosts.c src/imported.c \
		src/keywords.c src/mem.c src/remove.c src/save.c src/text.c \
		src/tidy.c
LIBSRCS=	src/add.c src/check.c src/compat.c src/conf.c src/fix.c \
		src/hosts.c src/imported.c src/keywords.c src/mem.c \
		src/remove.c src/text.c src/tidy.c
HDRS=		src/add.h src/check.h src/compat.h src/conf.h src/fix.h \
		src/hosts.h src/imported.h src/keywords.h src/mem.h \
		src/remove.h src/save.h src/text.h src/tidy.h \
		src/unboundtool.h

# Fuzzing needs clang with libFuzzer: make fuzz [FUZZ_TIME=seconds]
FUZZ_CC?=	clang
FUZZ_FLAGS=	-g -O1 -fsanitize=fuzzer,address,undefined \
		-fno-sanitize-recover=all
FUZZ_TIME?=	60
FUZZERS=	fuzz/fuzz_conf fuzz/fuzz_import
REPLAYERS=	fuzz/replay_conf fuzz/replay_import

# src/keywords.c from unbound's lexer: make keywords LEXER=path VERSION=x.y.z
LEXER?=		configlexer.lex
VERSION?=	unknown

all: $(PROG)

$(PROG): $(SRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ $(SRCS)

tests/test_conf: tests/test_conf.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/test_conf.c $(LIBSRCS)

tests/test_check: tests/test_check.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/test_check.c $(LIBSRCS)

tests/test_add: tests/test_add.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/test_add.c $(LIBSRCS)

tests/test_remove: tests/test_remove.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/test_remove.c $(LIBSRCS)

tests/test_tidy: tests/test_tidy.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/test_tidy.c $(LIBSRCS)

tests/test_fix: tests/test_fix.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/test_fix.c $(LIBSRCS)

tests/test_imported: tests/test_imported.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/test_imported.c $(LIBSRCS)

tests/test_hosts: tests/test_hosts.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/test_hosts.c $(LIBSRCS)

tests/test_mem: tests/test_mem.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/test_mem.c $(LIBSRCS)

# unboundtool with tests/sigparent in place of unbound-checkconf and rcctl,
# for tests/test_signal.sh.
SIGNAL_PATHS=	-DCHECKCONF='"tests/sigparent"' -DSAVE_RCCTL='"tests/sigparent"' \
		-DDEFAULT_CONF='"tests/signal-work/unbound.conf"'

tests/unboundtool-signal: $(SRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(SIGNAL_PATHS) $(LDFLAGS) -o $@ $(SRCS)

tests/sigparent: tests/sigparent.c
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ tests/sigparent.c

# The fuzz harnesses, run over the seed inputs without libFuzzer.
fuzz/replay_conf: fuzz/fuzz_conf.c fuzz/replay.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ fuzz/fuzz_conf.c fuzz/replay.c $(LIBSRCS)

fuzz/replay_import: fuzz/fuzz_import.c fuzz/replay.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ fuzz/fuzz_import.c fuzz/replay.c $(LIBSRCS)

TESTS=		tests/test_conf tests/test_check tests/test_add \
		tests/test_remove tests/test_tidy tests/test_fix \
		tests/test_imported tests/test_hosts tests/test_mem \
		tests/unboundtool-signal \
		tests/sigparent

test: $(PROG) $(TESTS) $(REPLAYERS)
	./tests/test_conf
	./tests/test_check
	./tests/test_add
	./tests/test_remove
	./tests/test_tidy
	./tests/test_fix
	./tests/test_imported
	./tests/test_hosts
	./tests/test_mem
	sh tests/run_cli.sh ./$(PROG)
	sh tests/test_size.sh ./$(PROG)
	sh tests/test_checkconf.sh ./$(PROG)
	sh tests/test_paths.sh ./$(PROG)
	sh tests/test_unveil.sh ./$(PROG)
	sh tests/test_signal.sh
	sh tests/test_fish.sh ./$(PROG)
	sh tests/test_screenshots.sh ./$(PROG)
	sh tests/test_docs.sh
	sh tests/test_style.sh
	sh tests/test_licence.sh .
	./fuzz/replay_conf fuzz/conf-corpus/*
	./fuzz/replay_import fuzz/import-corpus/*

fuzz/fuzz_conf: fuzz/fuzz_conf.c $(LIBSRCS) $(HDRS)
	$(FUZZ_CC) $(WARNFLAGS) $(FUZZ_FLAGS) -Isrc -o $@ fuzz/fuzz_conf.c $(LIBSRCS)

fuzz/fuzz_import: fuzz/fuzz_import.c $(LIBSRCS) $(HDRS)
	$(FUZZ_CC) $(WARNFLAGS) $(FUZZ_FLAGS) -Isrc -o $@ fuzz/fuzz_import.c $(LIBSRCS)

fuzz: $(FUZZERS)
	mkdir -p fuzz/work/conf fuzz/work/import
	./fuzz/fuzz_conf -max_total_time=$(FUZZ_TIME) -dict=fuzz/conf.dict \
	    -artifact_prefix=fuzz/work/ fuzz/work/conf fuzz/conf-corpus
	./fuzz/fuzz_import -max_total_time=$(FUZZ_TIME) \
	    -artifact_prefix=fuzz/work/ fuzz/work/import fuzz/import-corpus

keywords:
	LC_ALL=C awk -v version=$(VERSION) -f tools/keywords.awk $(LEXER) \
	    > src/keywords.c.new
	mv src/keywords.c.new src/keywords.c

lint-man:
	mandoc -Tlint -Wstyle unboundtool.1

install: $(PROG)
	install -d $(DESTDIR)$(BINDIR) $(DESTDIR)$(MANDIR)/man1 \
	    $(DESTDIR)$(FISHDIR)
	install -m 555 $(PROG) $(DESTDIR)$(BINDIR)/$(PROG)
	install -m 444 unboundtool.1 $(DESTDIR)$(MANDIR)/man1/unboundtool.1
	install -m 444 unboundtool.fish $(DESTDIR)$(FISHDIR)/unboundtool.fish

# The README's pictures, drawn from the program's own output.
screenshots: $(PROG)
	sh tools/screenshots.sh ./$(PROG) docs/screenshots

clean:
	rm -f $(PROG) $(TESTS) $(REPLAYERS) $(FUZZERS)

.PHONY: all test fuzz keywords lint-man install screenshots clean
