# Dumps: `apipp export` and `apipp import`

```
apipp [--config FILE] export FILE [--force]
apipp [--config FILE] import FILE
```

`export` writes the whole database to one file; `import` brings such a file
into a database. A dump is for backups, for moving a database to another
server, and for sharing one: it does not depend on MySQL (the format knows
tables of typed values, not SQL), and an import keeps what the database has.

## export

Every table of the schema, in creation order (a table after the ones its
foreign keys name), read in one consistent snapshot: a `start` running
meanwhile does not make the dump inconsistent. The file is written as
`FILE.part` (only its owner can read it on Linux) and renamed when complete;
an existing `FILE` is only replaced with `--force`. A dump holds player names
and everything else in the database: treat it like the database.

The test database (2.1 million rows, 80,000 replays) took 15 s and 117 MB.

## import

The database must be at this build's schema (`apipp upgrade` first), and no
`start` may run on it (the same lock; a `start` begun meanwhile is refused).
The dump may come from an older schema: its tables and columns are matched
by name. A dump from a newer schema is refused (import it with a newer
apipp). Tables and columns this schema does not have are skipped, with a
warning.

What it does, table by table (the rules of the seeding commands):

| Table | Rule |
|---|---|
| any table | a row is added when the database has none with its primary key; a row it has is kept as it is |
| `metadata` | the database's own keys are not taken: `schema_version`, `created_at`, `upgraded_at_*`, `pipeline_pid`, `pipeline_started_at`, `import_*`, `last_import_*`. Others (cursors, the server figures) only where the database has no value |
| `players` | a new player as in the dump; a known player's name by `seed players`' rule: the stored name prevails, a different name in the dump becomes an alias, a cut name is completed (docs/fixtures.md) |
| `aliases` | ids differ between databases: an alias is added unless the player has one with that name |
| `*_scores` | a known run without a server score (`og_score`) takes the dump's; nothing else of a known run changes |
| rows whose player or board is missing | skipped (the foreign keys) |

Then: orphan replays whose userlevel came in the dump are stored; failed
replays that the dump holds leave `failed_replays`; newly blacklisted
players' boards and every board with new runs are re-ranked. Runs with a
replay but no simulation are left for `start` (it simulates them while
idle) or `apipp scores simulate`; the import says how many.

The report shows, per table, the rows in the dump, added, kept, completed
(a name, an alias, a server score) and skipped. `metadata` keeps
`last_import_at` and `last_import_source`. An import that stops half way
(a lost connection, Ctrl+C) can be run again: what it added is kept, the
rest comes; it leaves `import_unfinished` behind, and the next import says
so (its boards may need `apipp scores refresh`).

Importing a dump into an empty database gives the same database: checked
on the test database (every table's checksum the same, ranks included), and
from a Linux export on MySQL 8.0 into a Windows import on MySQL 9.7 (each
table's rows and the CRC-32 of every value the same). A second import of the
same dump adds nothing.

## The format (version 1)

All integers little-endian. Varints are unsigned LEB128 (7 bits a byte, low
first). A string is a varint length, then its bytes.

```
"APIPPDMP"                 8 bytes
format version             u32 (1)
blocks, until the end block:
  type                     u8
  stored length            u32 (the bytes after this 13-byte head)
  length unpacked          u32
  CRC-32 of the unpacked   u32 (zlib's)
  bytes                    zlib-packed
```

| Block | Type | Unpacked |
|---|---|---|
| header | 1 | varint n, then n pairs of strings (key, value). The first block |
| table | 2 | string name; varint n; n columns: string name, u8 type, u8 flags (1 nullable, 2 part of the primary key), string the source's own type (`int unsigned`: information only) |
| rows | 3 | varint n; n rows of the last table's columns in order: a nullable column's value starts with u8 1 (present) or 0 (NULL: nothing follows) |
| table end | 4 | varint: the table's rows (a reader checks the count) |
| end | 5 | varint tables, varint rows |

Value types:

| Type | Code | Stored as |
|---|---|---|
| int | 1 | zigzag varint (signed 64-bit) |
| uint | 2 | varint (unsigned 64-bit) |
| text | 3 | string, UTF-8 |
| bytes | 4 | string, as they are |
| datetime | 5 | string `YYYY-MM-DD HH:MM:SS`, UTC |
| decimal | 6 | string, the number as text |

Header keys written: `format`, `apipp_version`, `schema_version`,
`created_at` (UTC), `source_engine` (`MySQL 9.7.0`), `database`, `tables`.

Rows blocks are about 1 MiB unpacked (more when one row is larger).

**Compatibility.** Readers skip block types and header keys they do not
know, and importers skip tables and columns they have no use for, so later
versions can add blocks, keys, tables and columns without a new format
version. A change a version 1 reader would misread (a new value type, a
different encoding) needs format version 2; version 1 readers refuse it.
The schema version in the header says which tables and columns to expect;
when a schema renames or changes a column, `import` must map the older
dumps' to the new one (none so far: schemas 2 to 5 added tables, and let
`aliases.replaced_at` be NULL).
