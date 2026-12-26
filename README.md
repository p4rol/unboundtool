# unboundtool

unboundtool adds, lists, checks, fixes and removes the names that OpenBSD's
`unbound(8)` answers for itself. These are the `local-zone`, `local-data`
and `local-data-ptr` statements in `/var/unbound/etc/unbound.conf`. It is the
companion of [dhcptool](https://github.com/p4rol/dhcptool).

A command that changes the file keeps the old one as
`unbound.conf.YYYY-MM-DD-HHMMSS.bak`. unboundtool never deletes these
backups. The manual, `unboundtool(1)`, gives every option and rule.

## Screenshots

These pictures show unboundtool on a made-up home network. `hosts` lists
the records, and `check` finds one problem and three notes. `fix -n` shows
the reverse record that `fix` would add. `add` asks for a new host, shows
where its records go, and asks before it saves. `import -n` shows what a
list of hosts would change, and changes nothing.

![unboundtool hosts lists the records of the network](docs/screenshots/hosts.svg)

![unboundtool check finds one problem and three notes](docs/screenshots/check.svg)

![unboundtool fix -n shows the reverse record it would add](docs/screenshots/fix.svg)

![unboundtool add asks for a new host and adds it](docs/screenshots/add.svg)

![unboundtool import -n shows what a list of hosts would change](docs/screenshots/import.svg)

## Commands

| Command  | What it does                                                               | Changes the file |
|----------|----------------------------------------------------------------------------|------------------|
| `add`    | Adds a host: its A record and its reverse record. It asks for each value.  | yes              |
| `check`  | Runs `unbound-checkconf`, then finds mistakes that unbound does not report. | no               |
| `fix`    | Puts right what `check` finds. It asks when the file does not show what is meant. | yes      |
| `hosts`  | Lists the records, or those of some names, addresses or record types, and counts them. | no |
| `import` | Keeps a list of hosts, such as dhcpd's, in a file of their own.           | yes              |
| `remove` | Removes a host, with its reverse records and the comments above it.        | yes              |
| `tidy`   | Indents the file evenly. Only blanks change.                               | yes              |

Before a command saves the file:

- It shows the change and asks.
- It reads the new file back, which must have no new problems.
- `fix`, `import`, `remove` and `tidy` also check that no other statement
  changed.
- It tests the new file with `unbound-checkconf`.
- It keeps the old file as a backup.

`add`, `fix`, `import` and `remove` then offer to reload unbound. If unbound
does not reload, they put the old file back.

## Examples

`add` puts the new records among those of their zone, in address order:

```
$ doas unboundtool add
Host name (in home.arpa): nas
IP address: 192.168.10.52
TTL in seconds (- for none: unbound then uses 3600) [10800]:
Also add the reverse record (local-data-ptr)? [Y/n]:

It goes in local-zone home.arpa (line 9), after router.home.arpa (line 30):

    31  local-data: "nas.home.arpa 10800 A 192.168.10.52"
    32  local-data-ptr: "192.168.10.52 10800 nas.home.arpa"

Add them to /var/unbound/etc/unbound.conf? [y/N]: y
...
Reload it now with rcctl reload unbound? [y/N]: y
unbound(ok)
unbound answers for nas.home.arpa now.
```

`check` gives one line for each problem or note. A note is not a mistake,
but may need a look:

```
$ unboundtool check
/var/unbound/etc/unbound.conf:10: note: firewall.home.arpa (192.168.10.1) has no reverse record: unboundtool fix adds one
...
Record types: 12 A
12 records, 1 local-zone: no problems found, and 12 notes
```

`hosts -i` lists the records by address:

```
$ unboundtool hosts -i
Name          Type  Data                TTL    Zone
firewall      A     192.168.10.1        10800  home.arpa
192.168.10.1  PTR   firewall.home.arpa  10800  168.192.in-addr.arpa
pi            A     192.168.10.2        10800  home.arpa
192.168.10.2  PTR   pi.home.arpa        10800  168.192.in-addr.arpa
...
```

Give `hosts` a name or an address to see only its records. A last line
counts the records of each record type:

```
$ unboundtool hosts pi
Name          Type  Data          TTL    Zone                  Imported
pi            A     192.168.10.2  10800  home.arpa             yes
192.168.10.2  PTR   pi.home.arpa  10800  168.192.in-addr.arpa  yes

2 records (2 imported): 1 A, 1 PTR
```

`hosts -s` gives only the counts, and `-t` limits the list to some record
types, such as `-t A,PTR`:

```
$ unboundtool hosts -s
Type    Records  Imported
A            12        11
PTR          12        11
Total        24        22
```

## With dhcptool

unboundtool knows unbound and nothing about DHCP. dhcptool knows DHCP and
nothing about DNS. A pipe joins them:

```
$ dhcptool export hosts | doas unboundtool import
11 hosts from standard input.
Names without a dot go in home.arpa, with TTL 10800.

/var/unbound/etc/imported-hosts.conf is new: 11 hosts.
  + 192.168.10.2     pi.home.arpa
  ...
Write /var/unbound/etc/imported-hosts.conf and change /var/unbound/etc/unbound.conf? [y/N]: y
```

`import` writes the hosts to `/var/unbound/etc/imported-hosts.conf`, with an
A record and a reverse record for each. The first time, it adds an
`include-toplevel:` line to the end of `unbound.conf`.

Nobody edits the imported file by hand. Each `import` writes it again from
the list alone, and only when the list changed. The other parts of
`unbound.conf` stay as you wrote them.

Some rules keep the two files safe:

- If `unbound.conf` already has a host by hand, `import` asks whether to
  remove it there.
- If a name in `unbound.conf` has another address, `import` leaves the host
  out and says why.
- `import` refuses an empty list unless you give `-E`. A failed export then
  cannot remove every host.
- `import -n` shows what would change, and needs no root.

`check` and `hosts` read the imported records too. `add` and `remove` refuse
the names and addresses that the imported file holds.

## Build and install

1. Run `make`.
2. Run `make test`.
3. Run `doas make install`.

The program goes in `/usr/local/bin` and the manual in `/usr/local/man`.
The completions for the fish shell go in
`/usr/local/share/fish/vendor_completions.d`. With them, Tab in fish completes
the commands, the options, the names and the zones, also after `doas`.
unboundtool is tested on OpenBSD 8.0. `make test` runs on OpenBSD, and needs
`/usr/sbin/unbound-checkconf` for its `unbound-checkconf` tests.

## Development

`make test` runs the unit tests, the CLI cases, the `unbound-checkconf`
tests, the fish completions, the document checks and the fuzz inputs. `make lint-man` checks the
manual. Every bug fix comes with a test that fails without it.

[docs/development.md](docs/development.md) describes the tests, how
unboundtool reads the file, and the keyword table.
[docs/writing.md](docs/writing.md) gives the rules for the text that people
read. [CHANGELOG.md](CHANGELOG.md) lists the changes in each release.

## Plans

- `answers`: ask unbound for every name and address in the files, and
  compare its answers with the files.
- `tidy` writes all records in one way: the final dot, the class, the TTL
  and the quotes.

## Bugs

Report bugs in [GitHub Issues](https://github.com/p4rol/unboundtool/issues).
Report a vulnerability privately, as [SECURITY.md](SECURITY.md) describes.

## Licence

unboundtool is free software under the ISC licence, the licence OpenBSD
prefers for new code: see [LICENSE](LICENSE). Each source file has the
same notice, and `make test` checks that it does.
