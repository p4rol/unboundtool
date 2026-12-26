# Development

How unboundtool is tested, how it reads the file, and how the keyword table
is made. The rules for the text people read are in [writing.md](writing.md).

## Make targets

| Command         | What it runs                                                              |
|-----------------|---------------------------------------------------------------------------|
| `make test`     | unit tests, CLI cases, size limit, `unbound-checkconf` tests, the fish completions, the document and style checks, the fuzz seeds |
| `make lint-man` | `mandoc -Tlint` on the manual                                             |
| `make fuzz`     | libFuzzer on each harness                                                 |
| `make keywords` | `src/keywords.c` from unbound's lexer (see below)                         |

`make test` runs on OpenBSD. `tests/test_checkconf.sh` needs
`/usr/sbin/unbound-checkconf` and skips itself without it. `make fuzz` needs
clang with libFuzzer, which OpenBSD's base clang does not have.

Every bug fix comes with a test that fails without it.

## Tests

- `tests/test_conf.c`: the reader: keywords and their values, clauses,
  includes, the statement fingerprints, merging the imported file.
- `tests/test_check.c`: each check, with a case that must find something
  and one that must not.
- `tests/test_add.c`, `tests/test_remove.c`, `tests/test_fix.c`,
  `tests/test_tidy.c`, `tests/test_imported.c`: each command's logic, every
  result read back.
- `tests/test_hosts.c`: the record types `-t` reads, what a name or an
  address matches, the counts by type, and the totals and summary.
- `tests/test_mem.c`: `mem_grow()` and `mem_room()`, which every growing
  array and text uses, `text_number()` for numbered answers, and the
  `reallocarray`, `strlcat` and `strtonum` that `src/compat.c` gives
  systems without them.
- `tests/test_size.sh`: the 256 MB read limit, with sparse files.
- `tests/test_paths.sh`: a file whose backup name would not fit in
  `PATH_MAX` is refused before any question.
- `tests/test_signal.sh`: SIGINT while `unbound-checkconf` or `rcctl` runs,
  for `tidy`, `import` and `remove`. `tests/sigparent.c` stands in for both
  in `tests/unboundtool-signal`, a build that names them and the file
  unbound reads in `CHECKCONF`, `SAVE_RCCTL` and `DEFAULT_CONF`. The save
  goes on to the end, or the old files go back.
- `tests/test_unveil.sh`: `hosts` and `check` see only the directory of the
  file; skipped where there is no `unveil(2)`.
- `tests/test_checkconf.sh`: the commands with the real `unbound-checkconf`.
  The CLI cases use `-D`, because its messages hold the time and the process
  ID.
- `tests/test_fish.sh`: `unboundtool.fish` against the program. Each
  command of `src/unboundtool.c` and each letter of its `getopt` string in
  `src/cmd_*.c` must be completed, and the file's copy of each `getopt`
  string (which its reader of the command line uses) must be the
  program's. Where fish is installed, fish must read the file, lay it out
  as `fish_indent` does, and complete 31 command lines on a test
  `unbound.conf` and imported file as expected: names for `hosts` (not
  those already given), only the A records written by hand for `remove`,
  zones for `-z`, record types for `-t` (also after a comma), files for
  `-f`, `-o` and `import`. Without fish, only the tables are checked.
- `tests/test_docs.sh`: the README, the manual and these documents against
  the code, with `tests/man_prose.awk` giving it the manual's prose
  (see [writing.md](writing.md#checks)).
- `tests/test_style.sh`: no line of C is longer than 80 columns, with
  tabs at every 8th column, as style(9) asks.
- `tests/test_licence.sh`: each C file, script, the fish completions,
  the manual and the makefile start with the notice in `LICENSE`.
- `tests/test_screenshots.sh`: the pictures in `docs/screenshots` match
  what the program prints now. `make screenshots` draws them again, with
  `tools/screenshots.sh` and `tools/term_svg.awk`, from the made-up
  `docs/screenshots/unbound.conf`, with the answers in
  `docs/screenshots/add.answers` and the list in `docs/screenshots/hosts.txt`;
  look at them before committing.
- `tests/cli/cases/*`: one directory per command line, with its input files
  and the expected output, errors, exit status and files written.
  `UPDATE=1 sh tests/run_cli.sh ./unboundtool` rewrites the expected files;
  review the diff before committing.

The fuzz harnesses, `fuzz/fuzz_conf.c` and `fuzz/fuzz_import.c`, say at
their top what they check for any input. `make test` replays the seeds in
`fuzz/conf-corpus/` and `fuzz/import-corpus/`.

## How a command is written

The longer commands, such as `src/cmd_import.c`, read their options into
a struct with `options()`. Then `cmd_import()` calls one function for each
step, and each step takes that struct. The logic that the unit tests call
is in the other files of `src/`, such as `src/imported.c`. A function
that needs many values takes a struct of them, such as
`struct save_extra`.

## OpenBSD's functions elsewhere

unboundtool uses `reallocarray(3)`, `strlcat(3)` and `strtonum(3)`.
`src/compat.h` renames them to the versions in `src/compat.c` on other
systems, for the tests and fuzzing done there; on OpenBSD both files are
empty. Include `compat.h` after the system headers.

## What the commands do, in detail

The manual says what each command does for the person using it. These are
the rules behind it, which the tests hold the code to.

**Zones for host names** are local-zones of type static, transparent,
typetransparent, deny, refuse, inform or inform_deny that are not reverse
zones. Reverse records of private addresses need no local-zone: unbound
answers for `168.192.in-addr.arpa` and the like by itself.

**add.** A name must be letters, digits and `-` between the dots; no record
may have it yet, and no closer local-zone may hold it. No A record may have
the address yet. The A record goes after the one with the next lower address
in its zone, and after the reverse record on the line below that one, if
there is one. The new lines are indented like the record next to them.
Before saving, the new file must read back without a problem, and `check`
must find no problem on the new lines.

**check.** A record in no zone makes unbound create a transparent zone for
it, which also sends other names in that zone on to the internet; records in
the zones unbound makes by itself count as in a zone. The zone types that
ignore records are always_nxdomain, always_transparent and the other
always_ types. The network and broadcast check covers the networks, a /8 to
a /30, that an access-control line lets ask. The note about a missing
reverse record is given only where the host is in a zone that gives out its
records, its name is a host name, its address is one a host may have (not in
0/8 or 127/8, nor 224 and above), and the reverse record would be in a zone
too. It says whether `fix` adds one, or asks which name it gives. The note
about the access-control lines needs such lines (with allow or another allow
action); the note about `interface:` addresses needs A records in the file.

**fix.** Each step works on what the steps before left. An address that goes
takes with it the reverse records that name the host. A reverse record that
names another host than the one A record at its address takes that host's
name. One whose address no A record has is asked about, by default removed;
so is a second reverse record for an address whose first one names its host.
Where an address has several reverse records and none, or more than one,
names a host there, `fix` asks which stays, by default all; the one kept
takes the host's name if there is one host. Where a reverse record names
none of several hosts at its address, it asks which it should name, by
default none. A reverse record naming a host outside every zone of the file
is left as it is. A new reverse record has the host's TTL and goes where
`add` would put it. Only host names are given to reverse records. A record
is rewritten only where unbound reads it word by word; its words are then
set one blank apart, and a comment after it stays. Before saving, the new
file must hold every other statement as it was and in its place, with no new
problem on an added line and no more than before on a changed one.

**hosts.** The zone shown is the closest local-zone above the name, or the
zone unbound makes by itself. In CSV, address is the IPv4 or IPv6 address of
an A, AAAA or reverse record, and imported is `yes` or `no`. A name matches
a record when it is the record's name, or its data in a reverse or CNAME
record. The name may leave out any zone of the file, or the zone unbound
makes by itself for it; case and a final dot do not count. `remove` leaves
out unbound's own zones here. An argument that reads as an IPv4 address is
an address, and matches the A and reverse records that hold it; AAAA
records are not matched by address. `-t` takes letters and digits, such as
`TYPE65534`, at most 16 types; a type no record has is no mistake by
itself. The counts go by type name, and count only the records listed. A
name or address with no record listed gives a message on standard error,
as does `-t` alone when nothing is listed; either makes `hosts` exit 1.

**import.** `#` starts a comment in the hosts. A line with aliases is a
mistake. A name that is not a host name, or not in the zone, is left out, and
so is one that is a CNAME in the configuration file; the line in each file
is given. A host given twice is written once. An address gets one reverse
record, for the first host with it, unless the configuration file has one
naming another host, or no zone would answer for it. The TTL is the one most
records of the zone have in either file, so that it does not change once the
hosts have moved to the imported file. The file's first line says that
import wrote it, and its header holds a checksum of the rest. The test with
`unbound-checkconf` runs on a copy of the configuration file that includes
the new imported file; both files must also be as they were read. `-o` is refused
when the configuration file already includes an imported file.

**remove.** A record alone on its line goes with the line and a comment after
it; the A record also takes the comment lines directly above it. Where that
would leave two blank lines together, one goes too. `remove` lists the
records of the same name, and the CNAME records pointing to it, that stay.
Every other statement must stay as it was and in its place.

**tidy.** Records are one level deeper than the local-zone line they follow,
and local-zone lines keep the level most of them have: not indented, or one
level in. A record after any other statement is one level in. An indented
comment line is indented like the statements after the one above it; a
comment at the start of its line stays there. A line that goes on with a
statement begun on the line before keeps its indent. In a record, there is no
blank inside the quotes at either end. A record with quotes, `\`, `;` or
brackets inside, such as most TXT records, is left as it is. The new file
must differ only in blanks, read without a problem, and hold the same
statements and records.

**Reading only.** On OpenBSD, `check` and `hosts` see only the directory of
the configuration file, with `unveil(2)`. The imported file is there too.

**Parts that cannot be read.** A record or zone that cannot be read, a word
that is not a keyword, a quoted value with no end on its line, an included
file other than the one import writes, and a local-data outside a server:
clause.

## How the file is read

As unbound does (`util/configlexer.lex`): each keyword takes a fixed number
of values, which may be on later lines, so a `local-zone` missing its type
swallows the next keyword, as in unbound. The keyword table,
`src/keywords.c`, is made from unbound 1.26.1's lexer by
`tools/keywords.awk`:

```
make keywords LEXER=/path/to/unbound/util/configlexer.lex VERSION=1.27.0
```

Of the included files only the one `import` writes is read, through its
`include-toplevel:` line; other `include:` lines are reported as not read.
Its records are merged after the file's own, and messages name the file
they are in. The local data of `view:` clauses is left out. Zones unbound
makes by itself, such as `home.arpa` and `168.192.in-addr.arpa`, count as
zones, unless the file turns them off.
