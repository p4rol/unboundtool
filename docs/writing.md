# Writing

The rules for the text people read: the README, the manual, the help and the
messages. They are taken from ASD-STE100 (Simplified Technical English): its
writing rules, not its dictionary. In place of the dictionary, unboundtool
has the glossary below. `tests/test_docs.sh` holds the text to the rules, as
[Checks](#checks) says. dhcptool has the same rules.

## Where the rules apply

| Rule                                   | README | Manual | Help and messages | CHANGELOG   |
|----------------------------------------|--------|--------|-------------------|-------------|
| One word, one meaning                  | yes    | yes    | yes               | new entries |
| One instruction per step, as a command | yes    | yes    |                   |             |
| Steps of at most 20 words              | yes    |        |                   |             |
| Sentences of at most 25 words          | yes    | yes    | later             | new entries |
| At most three nouns in a row           | yes    | yes    | yes               | new entries |

The descriptions in `unboundtool.fish`, which fish shows beside each
completion, count as help.
The manual has no numbered steps, and at most 2000 words of prose. It says
what each command does and how to use it; how the code works is in
[development.md](development.md). The messages keep to the word rules now.
Their sentences are shortened as they are rewritten.
The rules do not apply to the documents in `docs/`, code comments,
identifiers or test names, where precision comes first. Old CHANGELOG
entries stay as they were written.

## The rules

- **One word, one meaning.** Each term in the [glossary](#glossary) has one
  meaning, and each meaning has one term. A new term goes into the glossary
  in the same change. A word that was given up goes into
  [Retired words](#retired-words).
- **Steps.** A numbered step gives one instruction, as a command ("Run
  `make`."), in at most 20 words. A condition comes first ("If unbound does
  not reload, ...").
- **Sentences.** A sentence has at most 25 words. Split at "and", "so" or ";"
  when the parts are separate facts.
- **Nouns.** At most three nouns in a row.
- **Voice.** Say who does what: "`add` keeps the old file", not "the old
  file is kept".
- **Spelling.** UK spelling in everything people read. Names that cannot
  change, such as `include-toplevel:`, stay as they are.

## Glossary

| Term               | Meaning                                                                       |
|--------------------|-------------------------------------------------------------------------------|
| configuration file | The file unbound reads, `/var/unbound/etc/unbound.conf` unless `-f` names another. |
| imported file      | The file `import` writes, `imported-hosts.conf`, which the configuration file includes. |
| record             | A `local-data` or `local-data-ptr` statement.                                 |
| A record           | A record that gives a name its IPv4 address.                                  |
| reverse record     | A record that gives an address its name: `local-data-ptr`, or `local-data` of type PTR. PTR is the name of the type only. |
| record type        | The type of a record, such as A, PTR or CNAME: the column Type of `hosts`. A zone's type, such as static, is not a record type. |
| host               | A name with its A record, and the reverse record of its address.             |
| zone               | A `local-zone`, or one unbound makes by itself, such as `home.arpa`.          |
| TTL                | The seconds a record may be kept by those who ask. Without one, unbound uses 3600. |
| problem            | A mistake that `check` reports. `check` exits 1.                              |
| note               | Something `check` reports that is not a mistake, but may need a look.         |
| backup             | The old file, kept as `unbound.conf.YYYY-MM-DD-HHMMSS.bak`.                   |
| reload             | `rcctl reload unbound`. unbound reads its files when it starts or reloads.    |
| by hand            | Written by a person, not by `import`.                                         |
| completion         | A word that the fish shell offers when you press Tab: a command, an option, a name, a zone or a file. |

## Retired words

Matched without regard to case, in the README, the manual and the code's
string literals. Comments, identifiers and the documents in `docs/` may
keep them.

| Retired        | Use                 | Why                                          |
|----------------|---------------------|----------------------------------------------|
| `take out`     | remove              | A second word for what `remove` does.        |
| `taken out`    | removed             | As `take out`.                               |
| `takes out`    | removes             | As `take out`.                               |
| `hand-written` | written by hand     | A second form of "by hand".                  |

## Checks

`tests/test_docs.sh`, which `make test` runs, checks that:

- the README's sentences have at most 25 words, and its numbered steps are
  one sentence of at most 20 words (`tests/sentence_check.awk`, given the
  README's prose by `tests/md_prose.awk`);
- the manual's sentences have at most 25 words, and its prose at most 2000
  words (`tests/sentence_check.awk`, given the prose of the manual as
  `mandoc` shows it by `tests/man_prose.awk`);
- the retired words above stay out of the README, the manual, the code's
  string literals and the descriptions in `unboundtool.fish`, with the
  manual read as `mandoc` shows it, so that a phrase split over two lines
  of its source still counts;
- every command of the program is in the README's table of commands;
- the files the README and these documents name exist, and their links work;
- the README, the manual and `unboundtool.fish` use UK spelling;
- the limit in this document is the limit the check uses.
