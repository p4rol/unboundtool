# Changes

## 0.9.1 (2026-12-24)

unboundtool is free software under the ISC licence. Nothing that a command
prints, asks or writes changes.

- **`LICENSE`** holds the licence, and each source file starts with the
  same notice. `tests/test_licence.sh`, part of `make test`, checks it.
- The manual names the author.
- The examples and tests use made-up host names and addresses.

## 0.9.0 (2026-12-04)

Completions for the fish shell. Nothing that a command prints, asks or
writes changes.

- **`unboundtool.fish`** completes the commands and the options of each
  command, with a short description of each.
- After `hosts`, it completes each name but those of reverse records, with
  its record type and data. It leaves out the names already given.
- After `remove`, it completes only the names of A records written by
  hand, with the address of each. `remove` refuses imported names.
- `-z` completes the zones that have A records, and `hosts -t` the record
  types of the file, also after a comma, as in `-t A,`. `-f`, `-o` and the
  hosts file of `import` complete files.
- The names come from `unboundtool hosts -c`, on the file that `-f` gives,
  or `/var/unbound/etc/unbound.conf`. The completions read the command line
  as `getopt` does, so `-yf FILE` and `-fFILE` are read correctly, and
  nothing comes after the host of `remove`.
- They also work after `doas`. They need fish 3.7 or later.
- **`make install`** puts the file in
  `/usr/local/share/fish/vendor_completions.d`, where fish finds it.

Tests: `tests/test_fish.sh`, in `make test`, fails when a command or an
option of the program is not completed, or when the file's copy of a
`getopt` string differs from the program's. With fish installed, it also
checks the file with `fish --no-execute` and `fish_indent --check`, and
completes 31 command lines on a test `unbound.conf` and imported file.
fish's own `__fish_complete_list` is not used for `-t`: its `sed`
expression uses `\+`, which OpenBSD's `sed` does not take, so `-t A,P`
would give `A,PA`. `tests/test_docs.sh` now holds the descriptions in the
file to the retired words and UK spelling.

## 0.8.1 (2026-11-29)

`check` counts the records of each record type, on a line of its own:

```
Record types: 12 A, 12 PTR
24 records (22 imported), 1 local-zone: no problems found
```

- The new line comes just before the last line, which stays as it was.
  A script that reads the last line works as before.
- The counts are those of `hosts`, for every record of both files.
  A file without records gives `Record types: none`.

Tests: `tests/test_hosts.c` checks `hosts_count_all()` and
`hosts_types()`, which `check` uses. The fuzz harness checks that
`check` and `hosts` count the same records for any input. The `check`
CLI cases show the new line.

## 0.8.0 (2026-11-29)

`hosts` lists the records of some names, addresses or record types, and
counts the records of each record type.

- **Names and addresses.** `hosts pi 192.168.10.1` lists only the records
  of those hosts. A name, with or without its zone, gives its own records.
  It also gives the reverse and CNAME records that point to it. An IPv4
  address gives its A records and its reverse records. A name or address
  without a record gives a message, and `hosts` exits 1.
- **`-t types`** lists only the records of these record types, such as
  `-t A,PTR`. With `-t` alone, `hosts` exits 1 if it lists no record.
- **A last line counts the records** of each record type, such as
  `24 records (22 imported): 12 A, 12 PTR`. The CSV has no such line.
- **`-s`** shows only the counts, as a table with a Total row, or as CSV
  with `-c`.
- Before, `hosts` refused any argument. Now an argument is a name or an
  address, and an empty one is refused.

Tests: `tests/test_hosts.c` checks the record types `-t` reads, what a name
or an address matches, the filter, and the counts and how they print. The
fuzz harness `fuzz/fuzz_conf.c` checks that the counts add up for any input.
It also checks that the first record's name, address and record type each
keep it in the list. There are 19 new CLI cases, from `hosts-name` to
`hosts-summary-empty`, and `hosts-extra-argument` is gone.

## 0.7.4 (2026-11-24)

A shorter manual, in plain English. Nothing that a command prints, asks or
writes changes.

- **The manual says how to use each command**, in 1943 words of prose, not
  3485. Each sentence has at most 25 words. The rules behind each command,
  such as what `fix` asks and when, are now in `docs/development.md`.
- **EXIT STATUS** starts with OpenBSD's usual sentence, then gives the
  exceptions.

Tests: `tests/test_docs.sh` now reads the manual as `mandoc` shows it, with
`tests/man_prose.awk`. It checks the length of each sentence, the number of
words, the retired words and the spelling. On the old manual it finds 34
long sentences and 3485 words.

## 0.7.3 (2026-11-23)

Readability, closer to OpenBSD's style(9). Nothing that a command prints,
asks or writes changes.

- **80 columns.** No line of C is longer than 80 columns, with a tab to
  the next multiple of 8. Before, 71 lines were longer. Each command's
  help text is now a string at the top of its file.
- **Shorter functions.** The longest function, `cmd_import()`, had 397
  lines; now none has more than 81. Each command reads its options with
  `options()`, then calls one function for each step. `fix_build()`,
  `save_both()` and `tidy_run()` are split the same way.
- **Fewer parameters.** `save_both()` takes 5 parameters, not 9: the new
  text of the file of hosts and the place of its include are in
  `struct save_extra`. The function that removes the copies written by hand takes
  one struct, not 8 parameters, and is now `remove_copies()`.
- `struct imported_file`, `imported_file_free()` and `imported_why()` are
  in `src/imported.c`, with the rest of the code for the file of hosts.

Tests: `tests/test_style.sh`, run by `make test`, fails on a line longer
than 80 columns. Every CLI case passes without a change. On the real
files, `hosts`, `check`, `tidy -n`, `fix -n`, `import -n` and each `-h`
give the same output as 0.7.2.

## 0.7.2 (2026-11-23)

Hardening, closer to OpenBSD's own practice. Nothing changes for files
that were saved without trouble before.

- **An interrupt while saving** waits until the files are whole again.
  SIGHUP, SIGINT and SIGTERM are held from the test with
  `unbound-checkconf` to the rename, for one file and for the two files of
  `import`. They are also held while `rcctl reload unbound` runs and the
  old files go back if unbound does not reload. Before, a Ctrl-C there left
  temporary files, or the new files after a failed reload.
  `unbound-checkconf` and `rcctl` themselves still stop at once.
- **A path too long for its backup** is refused before any question:
  "FILE: the path is too long to keep a backup next to it; nothing was
  changed". This holds for the file `import` writes too. Before, a file
  name near `PATH_MAX` gave a backup whose name was cut short.
- **`hosts` and `check` see only the directory of the file** they read,
  with `unveil(2)`, from before they open it. They parse it while they may
  still read files, to find the file `import` wrote. An included file
  outside that directory is now reported as not read.
- **Growing arrays and texts** use one function each, `mem_grow()` on
  `reallocarray(3)` and `mem_room()`. Tidy's list of changes did not check
  for overflow, and the two texts could double past `SIZE_MAX`.
- **Numbers in answers** are read by one function, `text_number()`, with
  `strtonum(3)`. As before, only digits are taken: " 2" and "+2" are not.
- **Record lines** are proven to fit their buffers when the program is
  built. The two `strcat` calls in `import` are `strlcat`, checked.
- `src/compat.c` gives other systems `reallocarray`, `strlcat` and
  `strtonum`, for the tests and fuzzing done there.

Tests: `tests/test_mem.c`, `tests/test_paths.sh`, `tests/test_signal.sh`
and `tests/test_unveil.sh`, all run by `make test`. Each fails without its
change: a plain `realloc`, no overflow check in `mem_room()`, blanks and
signs in answers, no check of the backup name, signals not held in each of
the three places, and no `unveil`.

## 0.7.1 (2026-11-23)

The README is shorter, and the text people read follows the rules of
`docs/writing.md`. These rules come from ASD-STE100 (Simplified Technical
English), without its dictionary. dhcptool 0.8.1 has the same rules.

- **The README** starts with a table of the commands. Short examples
  follow, then the pipe from dhcptool and the install steps.
- **The developer detail** moved to `docs/development.md`: the tests, how
  the file is read, and the keyword table.
- **One word, one meaning.** `import` now asks "Remove NAME from FILE?" in
  place of "Take NAME out of FILE?", because it removes a host as `remove`
  does. The manual says "written by hand" in place of "hand-written".

Tests: `tests/test_docs.sh`, run by `make test`, checks the README's
sentences and steps, the retired words, the table of commands, named files,
links and UK spelling. Each check was confirmed to fail on a README or
string that breaks its rule.

## 0.7.0 (2026-11-23)

Each tool now knows one file. dhcptool knows dhcpd.conf; unboundtool knows
unbound.conf; they meet in a pipe, `dhcptool export hosts | doas
unboundtool import` (dhcptool 0.8.0), and unboundtool no longer reads
dhcpd.conf.

### Removed: what 0.6.0 added

The copy of dhcptool's reader (`src/dhcpconf.c`, `src/dhcp.c`), `-d` and
`-N`, `networks`, check's dhcpd.conf findings, fix's step adding dhcpd.conf
hosts to unbound.conf, add's dhcpd.conf hosts, default address and
refusals, remove's hint, and their tests and fuzz harness. The code is
0.5.0's again (commit 65686c7) before the changes below. dhcpd's hosts now
go in a file of their own instead of being written into the hand-kept
unbound.conf.

### New: unboundtool import

`doas unboundtool import [-DEny] [-f file] [-o file] [-z zone] [hosts]`
keeps the hosts listed as `hosts(5)` lines, from a file or standard input,
in `imported-hosts.conf` next to unbound.conf, which includes it with
`include-toplevel:` (a line added at its end the first time).

- Each host is an A record and a reverse record, as `add` writes them:
  names without a dot in the zone with the most A records (or `-z`), with
  the TTL most records of the zone have in either file. The TTL is taken
  from both files so that it does not change once the hosts have moved.
- Left out and listed: a name that is not a host name or not in the zone,
  and one unbound.conf gives another address or has as a CNAME. A host
  given twice is written once. An address has one reverse record, unless
  unbound.conf has one naming another host or no zone would answer it.
- The input is checked first: a line that is not an IPv4 address and one
  name (aliases included) stops it, and an empty list is refused unless
  `-E`, so a failed export never takes every host away. IPv6 lines are
  counted and left out. When the hosts come on standard input, the
  questions are asked on the terminal.
- The file is written whole, only when it changes. Its first line says
  import wrote it and its header holds a checksum of the rest: a file of
  that name import did not write is never replaced, and one changed since is
  replaced only after asking (never with `-y`).
- Hosts unbound.conf already has by hand at the same address are offered,
  one by one (default yes), to be taken out of it as `remove` takes a host;
  every other statement must stay as it was.
- Both new files are tested together with unbound-checkconf before either
  changes (unbound.conf in a test copy whose include names the new file),
  then backups are kept, the imported file is put in place first, and the
  reload offer puts both back if unbound does not reload.

### The other commands and the imported file

- The reader keeps `include:` and `include-toplevel:` lines (`c->incl`)
  instead of reporting them; `include-toplevel:` closes the open clause, as
  in unbound. The commands read the one file import wrote and report every
  other include as before, "not read".
- `check` and `hosts` read the imported records with unbound.conf's.
  check's findings across the two files name the file of each line
  (`imported-hosts.conf:6: pi.home.arpa A: the same record is on line 9 of
  unbound.conf`), it reports an imported file changed by hand, one included
  with `include:`, and the summary says how many records are imported.
  `hosts` adds an `Imported` column (and CSV field) when there are some.
- `add` and `remove` refuse names and addresses of the imported file, saying
  where to change them; `fix` and `tidy` leave it alone.

Tests: `tests/test_imported.c` (hosts lines, the plan, the file and its
checksum, merging, problem order), 35 CLI cases (`import-*`,
`check-imported*`, `check-include-plain`, `hosts-imported*`,
`add-imported-*`, `remove-imported*`, `tidy-imported`; `tests/run_cli.sh`
compares `imported-hosts.conf` and its backups too), `tests/test_checkconf.sh`
(import with the real unbound-checkconf: accepted, again with nothing to
change, a change, and a refused file leaving everything as it was), and
`fuzz/fuzz_import.c` with seeds in `fuzz/import-corpus/`. The TTL case
(`import-ttl-kept`) is the regression test for a second import rewriting
the file when unbound.conf's zone had no records left.

## 0.6.0 (2026-11-22)

unboundtool now reads dhcpd.conf too, to compare its hosts with the A
records: with the file unbound reads, `/etc/dhcpd.conf` if it is there;
`-d file` for another (with `-f`, only then), `-N` for none. It only reads
it. The reader is a copy of dhcptool's (`src/dhcpconf.c`, from dhcptool
fab36ff `src/conf.c`), cut down to hosts, subnets, ranges and option
addresses, with its tests (`tests/test_dhcpconf.c`) and seed inputs
(`fuzz/dhcpconf-corpus/`, replayed by `fuzz/replay_dhcpconf`). A host and an
A record are the same host when the record's name is the host's name, or
that name in the record's zone (`pi` is `pi.home.arpa`); only hosts fixed
at one IPv4 address are compared.

### check

- Problem: a host's address in a dynamic range of dhcpd.conf.
- Problem: a host with another address than dhcpd.conf fixes for it.
- Problem: a dhcpd.conf host fixed at a name in one of the file's zones
  that has no A record (dhcpd looks it up when it starts, and does not
  start without it).
- Note: a dhcpd.conf host that no A record has, saying whether `fix` adds
  it, or why not.
- Note: an address under another name than its dhcpd.conf host's.
- dhcpd.conf findings come after the others, with its name and lines; the
  last line says how many hosts were compared.

### fix

- New step after the copies: each dhcpd.conf host without an A record, by
  name or address, is asked about one by one (default: add it), in the zone
  `add` offers first, with the zone's usual TTL. The steps after it treat it
  as a host of the file: it gets its reverse record, a reverse record
  already there naming it stays, one naming another host takes its name.
- A host whose name has an A record at another address is left as it is,
  and listed (which file is wrong is the user's to say), as is one that
  cannot be added, with why.
- The records to add are kept beside the file's (`fix.rec`), so every step
  sees them; `fix_verify()` also checks the reverse record added with one.

### add

- The dhcpd.conf hosts `fix` would add are listed first and can be chosen
  by number.
- The address has a default: the one dhcpd.conf fixes for a host of that
  name, or else the first free address of the local networks (the first
  `networks` shows). With `-y`, it is taken.
- Refused: an address in a dynamic range, or one dhcpd.conf fixes for a
  host of another name.

### remove

- If dhcpd.conf has the host too, by name or address, it says so: it stays
  there, and `doas dhcptool remove` takes it out.

### New: unboundtool networks

`unboundtool networks [-cN] [-d dhcpd.conf] [-f file]`: for each network
`access-control` lets ask, and each other dhcpd.conf subnet (a /16 to a
/30), its size, the addresses named by A records, fixed in dhcpd.conf, in
its ranges, free, and fixed without a name; then its free addresses in runs
(`192.168.10.18-26, ...`). `-c` writes CSV.

Tests: `tests/test_dhcpconf.c` (dhcptool's, less what the copy leaves out,
and subnets), `tests/test_networks.c`, new cases in `tests/test_check.c` and
`tests/test_fix.c` (hosts added, an existing reverse record kept or renamed,
hosts left, a second run changing nothing), 14 CLI cases (`check-dhcpd*`,
`fix-dhcpd*`, `add-dhcpd*`, `remove-dhcpd-stays`, `networks-*`),
`tests/test_checkconf.sh` (a host added from dhcpd.conf passes
`unbound-checkconf`, and `check` then finds the files in step), and
`fuzz_conf` reads a dhcpd.conf after a `#dhcpd.conf` line of an input and
runs `check`, `fix` and `networks` with it.

## 0.5.0 (2026-11-22)

### New: unboundtool fix

`doas unboundtool fix [-Dnty] [-f file]` puts right the records `check`
finds wrong, where the file shows what is meant, and asks where it does not.
In order, each step on what the ones before left:

1. A record given twice keeps its first copy.
2. A name with several addresses: asked which stays (default: all). An
   address that goes takes the reverse records naming the host with it.
3. Reverse records against the A records at their address. One naming
   another host than the one there takes that host's name. Asked, default
   remove: one whose address no A record has (its host moved or went), and
   a second one beside one that names the host. Asked, default no change:
   which of several stays when none or more than one names a host there,
   and which of several hosts one should name. One naming a host outside
   every zone of the file is left as it is.
4. With `-t`: records take the TTL more than half of their zone has.
5. A host without a reverse record gets one, where `check` notes it, with
   the host's TTL: on the line after the A record, or among the reverse
   records if the ones that stay are kept apart. An address with several
   names: asked which (default: none).
6. With `-t`: the reverse records added count in their zones, and take the
   TTL most of the zone has, so one run is enough.

- Only host names are given to reverse records. A record is rewritten only
  where unbound reads it word by word (a comment after it stays); others
  are listed as left as they are.
- It lists each record that goes and why, each that changes (old and new),
  and each added and where, marking those that came from an answer, then
  what it leaves and how many problems `check` would still find, and asks.
  `-n` shows this with the default answers, without root (exit 1 if
  anything would change); `-y` takes the defaults and saves.
- The new file must read back without problems, keep every other statement
  in order, give no `check` problem on an added line and no more than
  before on a rewritten one (`fix_verify()`), and pass `unbound-checkconf`;
  it is then saved and unbound offered a reload as by `add`.

### check: new findings

- Problem: a record in a `local-zone` whose type ignores records (the
  `always_` types).
- Problem: a host given the network or broadcast address of a /8 to /30
  network that `access-control` lets ask.
- Note: a host without a reverse record, where one could go; it says
  whether `fix` adds one or asks which name it gives.
- Note: a host outside every network `access-control` lets ask.
- Note: an `interface` address that no A record has.
- The reader keeps the IPv4 networks of `access-control` lines with an
  allow action (not 127/8) and the IPv4 addresses of `interface` lines.

Tests: `tests/test_fix.c` (each step with default and other answers, whole
texts compared, `fix_verify()` on every run, a second run changing nothing),
14 CLI cases `fix-*`, new `check` tests, `fix` in `tests/test_checkconf.sh`
(a refused file stays; a fixed file passes `unbound-checkconf` and `check`,
and a second `fix` leaves it), and `fuzz_conf` runs `fix` with the default
answers on every clean input, with and without `-t`, and again on its
output. Found and fixed while writing them, each with a test that fails
without the fix: a new reverse record placed inside lines being removed
(the changes overlapped); the file taken to keep reverse records apart
because of one that was going; a kept reverse record left naming the wrong
host until a second run; `-t` leaving an old reverse record against the
new ones' TTL; a reverse record renamed to a name that is no host name;
and a rewritten record's own old problem taken for a new one.

## 0.4.0 (2026-11-22)

### New: unboundtool tidy

`doas unboundtool tidy [-Dny] [-f file]` lays unbound.conf out evenly,
changing nothing but blanks.

- Clause lines are not indented, other statements one level in. Records
  are one level deeper than the `local-zone` line they follow, and
  `local-zone` lines keep the level most of them have (in a typical file:
  none, with records 8 spaces in). One level is the indent most statements one level
  in already have; a tab if none.
- Indented comment lines follow the statements after the one above them;
  comments at the start of a line stay there. A line that goes on with a
  statement from the line before keeps its indent.
- In records unbound reads word by word (no quotes, `\`, `;` or brackets
  inside), the words are set one blank apart; blanks at line ends go.
- It lists the changed lines in groups and asks; `-n` only lists them
  (exit 1 if any), without root. The new text must differ only in blanks,
  read without problems and hold the same statements and records; it is
  saved as by `add`, and unbound need not reload.
- The statement fingerprint now reads such records word by word, as
  unbound does, so `remove` and `tidy` both see `"pi  10800 A ..."` and
  `"pi 10800 A ..."` as the same statement.

Tests: `tests/test_tidy.c` (including a record after another statement on
its line, which the first build left as it was), 10 CLI cases `tidy-*`,
tidy of a file unbound refuses in `tests/test_checkconf.sh`, and `fuzz_conf`
tidies every clean input twice. The real unbound.conf was only previewed
with `tidy -n`, not tidied.

## 0.3.0 (2026-11-22)

### New: unboundtool remove

`doas unboundtool remove [-Dy] [-f file] [name | address]` takes a host out:
its A record, copies of it, and the reverse records of its address that
name it.

- Without an argument it lists the hosts and asks which, by number, name
  (with or without the zone) or address; an answer that matches nothing is
  refused and asked again, and when several hosts match (one name with two
  addresses, or one address with two names) it asks which of them.
- A reverse record whose address has no A record for its host is listed and
  can be removed alone: the clean-up for what `check` reports.
- A record alone on its line goes with the line and a comment after it;
  the host's A record also takes the comment lines directly above it, and
  one of two blank lines it would leave together goes too. A record sharing
  its line with another statement goes alone.
- It shows the lines that go with their numbers, tells which records of the
  same name or CNAMEs pointing to it stay, and asks. The new file must hold
  every other statement unchanged and in order (the reader now keeps a
  fingerprint of every statement) and pass `unbound-checkconf`; it is saved
  and unbound offered a reload as by `add`.

Tests: `tests/test_remove.c`, 16 CLI cases `remove-*`,
`tests/test_checkconf.sh` removes from files unbound refuses and accepts
(add then remove gives the file back), and `fuzz_conf` removes the first
and last host of every clean input. `add` was live-tested on a real file,
with a reload, then put back.

## 0.2.0 (2026-11-22)

### New: unboundtool add

`doas unboundtool add [-Dy] [-f file] [-i address] [-n name] [-t ttl]
[-z zone]` adds a host: an A record and, by default, its reverse record
(`local-data-ptr`).

- It asks for the zone (when there is more than one for host names), the
  name (`nas` or `nas.home.arpa`), the IPv4 address and the TTL (default:
  what most records of the zone have; `-` for none), then whether to add
  the reverse record (default yes). Refused answers are asked again with the
  reason: names that are not host names, already in the file or belonging
  to a closer zone; addresses that are not for hosts or already have an A
  record; TTLs unbound would not read. Values given with options are checked
  the same way.
- When the address already has a reverse record, it says so and adds none.
- The A record goes among the zone's A records in address order, after a
  reverse record that follows its neighbour; the reverse record goes on the
  next line, or among the others when the file keeps them apart. The new
  lines take the indent of the record next to them.
- It shows the new lines with their numbers and asks. The new file must
  read back cleanly, give no `check` problem on the new lines and pass
  `unbound-checkconf`, run on it next to the old file; then the old one is
  kept as `FILE.YYYY-MM-DD-HHMMSS.bak` (never deleted) and the new one put in
  place with rename(2). Nobody may have changed the file meanwhile.
- For the file unbound reads, with unbound running, it offers
  `rcctl reload unbound` (default no). If unbound does not reload, the old
  file is put back and unbound restarted with it.
- `-y` takes the defaults (reverse record included) and saves without
  asking; the name and address are still asked unless given.

Also: a file that cannot be found is reported as such, not with the advice
to run as root (`add-missing-file`).

Tests: `tests/test_add.c`, 24 CLI cases `add-*` (the runner now checks the
changed file and its one backup), `tests/test_checkconf.sh` adds to files
unbound refuses and accepts, and `fuzz_conf` adds a host to every clean
input and checks the result.

## 0.1.0 (2026-11-22)

First release: two read-only commands for the local zones and records in
OpenBSD's `/var/unbound/etc/unbound.conf`.

- The reader follows unbound 1.26.1's lexer: keywords with a fixed number of
  values, which may be on later lines; quoted and unquoted values; `#`
  comments outside quotes. It keeps `local-zone`, `local-data` and
  `local-data-ptr` in `server:` clauses and reports, with line numbers, what
  it cannot read: unknown keywords, bad records, quoted values with no end,
  `include:` lines (not followed) and `local-data` outside `server:`.
  `src/keywords.c` is made from unbound's lexer by `tools/keywords.awk`.
- `unboundtool hosts [-ci] [-f file]` lists the records: names without
  their zone, reverse records by address, sorted by name or (`-i`) address;
  `-c` writes CSV with full names.
- `unboundtool check [-D] [-f file]` runs `unbound-checkconf` (skipped with
  `-D`), then reports zones and records given twice, names with two
  addresses, addresses under two names, reverse records that do not match
  their host or come twice for one address, records in no zone, and host
  names that are not valid; a TTL that differs from most of its zone is a
  note.

Tests: `tests/test_conf.c`, `tests/test_check.c`, 26 CLI cases,
`tests/test_size.sh`, `tests/test_checkconf.sh` (the real
`unbound-checkconf`), and `fuzz/fuzz_conf.c` replayed over the seed corpus.
All run on OpenBSD by `make test`; no sanitiser or libFuzzer runs (OpenBSD's
base clang has neither).
