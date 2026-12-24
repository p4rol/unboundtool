# Security

## Reporting a vulnerability

Please report a vulnerability privately: on GitHub, open the repository's
Security tab and choose "Report a vulnerability". Do not open a public
issue for it. Say which version you used (`unboundtool -V`), what you did,
and what happened.

## Supported versions

Only the latest release gets security fixes.

## What unboundtool can do

unboundtool is not setuid. `hosts` and `check` work as any user that can
read the configuration file. `add`, `fix`, `import`, `remove` and `tidy`
change it, so they usually run as root with doas(1).

Each command limits itself with pledge(2) as it starts. No command can
open a network connection. Before a command reads the configuration file,
unveil(2) hides everything but the directory of that file:

- `hosts` and `check` can only read in that directory. `check` can also
  run `unbound-checkconf`.
- The commands that change the file can read and write in that directory.
  The only programs they can run are `unbound-checkconf` and `rcctl`.

A command that changes the file shows the change and asks first, unless
you give `-y`. It tests the new file with `unbound-checkconf`, and keeps
the old file as a backup. unboundtool never deletes a backup.
