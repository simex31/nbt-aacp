# HU Tool's USB SSH unlock: what NBT_SSH.BIN does

<!-- SPDX-License-Identifier: GPL-3.0-only -->

What the stick's `UPD12345.bin` (HU Tool's `NBT_SSH.BIN`; kdrcoding's [bmw-headunit-carplay](https://github.com/kdrcoding/bmw-headunit-carplay)
ships it with its author's permission, `notices/PERMISSION-hutool-nbt-ssh.txt`) actually does on the head unit, read
from the file itself (sha256 `7cb83e5524aa8921fa698e1cd21b4bac23c3110324196171866dfa1f6799d711`, unpacked with
Python's `tarfile`, 2026-12-29), not from either project's docs: neither names the file's internal layout.

## The file

A 10240-byte GNU tar archive, in BMW's own SWIP update-package format (see `src/srm/aa_service.h`), with 5 entries:

| Entry | Type | Size | Notes |
|---|---|---|---|
| `SWIP_000014AF_002_255_077.xml` | regular file | 0 | the update descriptor the NBT's software-update scan looks for by name; its content is unused |
| `SWIP_..xml/423/114` | symlink → `/var` | - | makes every path nested under it land at `/var/...` on the head unit |
| `.../opt/sys/libsrm.so` | ELF, GCC 4.4.2 | 4421 | the SRM plugin: runs `/bin/pfctl -d`, then `/bin/sshd -p 31` |
| `.../opt/sys/srm.cfg` | XML | 267 | the SRM start-up entry, points at `libsrm.so` |
| `.../opt/sys/empty.so` | regular file | 0 | unreferenced anywhere in the archive; see below |

Running the update in iDrive (Settings > Software update > Update software) extracts the archive; through the
symlink, that writes exactly these three files to `/var/opt/sys`:

- `libsrm.so`
- `srm.cfg`
- `empty.so`

The tar has no delete entries and touches no other path. If none of the three already existed, which is the normal
case, this is a plain create, not a replace of something else first.

## srm.cfg's content

```xml
<SRM-config><BaseSpec><ConnectSinkRetry>3</ConnectSinkRetry></BaseSpec><ToolSpec><ActionId>1</ActionId><Name>/../var/opt/sys/libsrm</Name><Version>Default</Version><SinkId>3</SinkId><Arg>0</Arg></ToolSpec><StartupSpec><ActionId>1</ActionId></StartupSpec></SRM-config>
```

This is `HUTOOL_CFG` in `installer/bimmerconnectlite_installer.py`. `StartupSpec` runs the `ToolSpec` at every boot;
the `ToolSpec` loads `libsrm.so`.

## libsrm.so

4421-byte ELF. Its only strings of interest: `/bin/pfctl -d`, `/bin/sshd -p 31`, and the SRM plugin entry points
(`plugin_cb_main`, `plugin_cb_set_start_delay`, `plugin_cb_set_callback_function`) that `srm.cfg` calls into. No
password or key is in the file, matching `notices/PERMISSION-hutool-nbt-ssh.txt`.

## empty.so

0 bytes. Searching the whole 10240-byte archive for every occurrence of "empty" finds exactly one: its own tar
filename. Nothing in `srm.cfg` or in `libsrm.so`'s strings refers to it; it is not wired to anything else in this
package. Why HU Tool includes it isn't documented anywhere found so far (its own README, its permission notice,
valinet's `docs/SRM.md`). Likely an unused placeholder from whatever generates these unlock files, not something to
assume is load-bearing; `installer/bimmerconnectlite_installer.py` deletes it along with `libsrm.so` on removal, same
as it has always done.

## What removal undoes, and what it doesn't

`--cli hutool-remove` deletes `srm.cfg` (or rewrites it minus HU Tool's `<ToolSpec>`, if another plugin's SRM entry
shares the file), then `libsrm.so` and `empty.so`. That removes:

- SSH on port 31
- the firewall-off (`pfctl -d`) at every boot

It does **not** touch `SYS_DEBUG`. If that was separately set to `1`, either through this same unlock's "make SSH
permanent" step or through the serial method in [SSH-ACCESS-SERIAL.md](SSH-ACCESS-SERIAL.md), SSH on port **22**
keeps working after `hutool-remove`: that is a head-unit system setting, not a file this package wrote, and removing
the unlock does not change it.

## Source

The file read is `unlock/NBT_SSH.BIN` from kdrcoding's `NBT-CarPlay-1.2.5-source.zip`, opened on the owner's own PC.
Its sha256 matches `notices/PERMISSION-hutool-nbt-ssh.txt`.
