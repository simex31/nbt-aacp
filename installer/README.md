# BimmerConnect Lite installer

Installs CarPlay and Android Auto on an original BMW NBT (QNX, coded with REMOTE_HMI and TERMINALUI active).
Afterwards **holding BACK** on any iDrive screen opens **BimmerConnect Lite**, and so does its row in iDrive's **Multimedia** menu. The installer only needs SSH access to the NBT: IP address and root password. The password
is not stored anywhere. Its window is in German or English, following the computer's language.

## First: SSH access

The stock NBT does not accept SSH logins, so SSH has to be unlocked once:

- with **FeatureInstaller**. It can take several attempts, and the last step sometimes reports errors although SSH
  works: test the connection afterwards, e.g. `ssh root@169.254.199.99`;
- or yourself through the debug serial port: [../docs/SSH-ACCESS-SERIAL.md](../docs/SSH-ACCESS-SERIAL.md).

The root password is given in this forum thread (about the NBT Evo in the Toyota Supra):
[SSH access guide (supramkv.com)](https://www.supramkv.com/threads/ssh-access-guide-supra-nbtevo-headunit.24190/).

Unlocking SSH changes the head unit's configuration. Like everything here, you do it at your own risk.

## Use

1. Start the installer:
   - Windows: unpack the ZIP and run `BimmerConnectLite-Installer.exe` in its folder (keep its files beside it)
   - macOS: `BimmerConnectLite-Installer.app`; the first time open it with right-click → Open (the app is not signed).
2. Choose **USB stick** or **Network cable (SSH)**. **Advanced** shows the slot (the one not in use by default, or A/B) and, for
   SSH, the host address, the port and the user, if you ever need them.
   - USB: plug the stick in, it's found by itself (or browse to a folder), and click **Write USB update** (writes `UPD12345.BIN`).
     A stick that isn't FAT32 is formatted, after a question that names it. Then plug the stick into the car and
     start **Settings > Software update** in iDrive. The error it reports is expected: the file isn't signed by BMW, and iDrive only
     checks that after unpacking it. **Uninstall** in USB mode writes an uninstall-only `UPD12345.BIN` to the same target.
   - SSH: connect the laptop to the car with the ENET cable, ignition on. **Car** shows by itself whether the car is there (the NBT
     usually answers at `169.254.199.99`, found by itself). Enter the root **Password** and click **Install / Update**; the port
     (22, 31 or 8000) and the user are found by themselves.
   - In iDrive, **Settings > System > Uninstall** asks for confirmation and queues the same uninstall request before
     rebooting the head unit (removed on the next start).
   The head unit needs `REMOTE_HMI` and `TERMINAL_UI` coded: BimmerConnect Lite has no SRM install that works around
   them (valinet's nbt-aacp has one).
3. Restart the head unit: click **Reboot head unit** (ENET cable and ignition on, no SSH needed; after an SSH install the
   installer asks by itself) or hold the power button for about 30 s.
4. Plug in the phone: it comes up by itself at the first connection after the car starts; later hold BACK.

The line under the buttons says what was done and what comes next; **Show log** has every step.

**Update:** run the installer of the new release the same way; settings are kept. The installer stages the update
and the boot service applies it before the plugin loads on the next start. **Uninstall** (SSH or USB) queues the same
uninstall request; the next start removes the installed folders; `/var/opt/sys` (and an `srm.cfg` of another tool there)
is left as it is. **Save diagnostic logs** downloads the logs as a zip, e.g. for a bug report.

**HU Tool's USB SSH unlock:** **Check HU Tool unlock** (`--cli hutool-check`) shows whether the head unit still has
the start-up entry that HU Tool's NBT-SSH stick (UPD12345.bin) put into `/var/opt/sys`: `srm.cfg`, `libsrm.so` and
`empty.so`, which turn the firewall off and start SSH on port 31 at every start. Install and update show it
too. What the unlock file itself contains, and why: [docs/HUTOOL-UNLOCK.md](../docs/HUTOOL-UNLOCK.md).
**Remove HU Tool unlock** (`--cli hutool-remove`) takes it off after a yes: it deletes HU Tool's `srm.cfg`, then
`libsrm.so` and `empty.so` (and kdrcoding's `srm.cfg.off`). SSH on port 31 ends with the next start. The question says whether SSH on
port 22 answers; if it does not, the head unit has no SSH after that start, and only HU Tool's stick brings it back. An
`srm.cfg` holding anything the installer does not know is left as it is, and nothing is changed.

**SRM plugin files:** **Check SRM plugin files** (`--cli srm-check`) shows whether an iDrive plugin was installed
through SRM: BimmerConnect Lite's own SRM install from before 2026-12-25 (`libbimmerconnectlite_guard.so`, its hooks,
its line in `srm.cfg`) or valinet's nbt-aacp (`libnbt_aa_guard.so`, its old global hook, its line in `srm.cfg`). It
warns when `srm.cfg` preloads a guard that is missing, which can stop iDrive from starting. It also lists every entry in
`srm.cfg` by name, in its order: start-up plugins (`ToolSpec`, the library `<Name>.so`), environment entries such as an
`LD_PRELOAD` (each library it loads, and whether that file is there) and any other element by its tag. Known ones are
labelled (HU Tool's unlock, BimmerConnect Lite's old SRM install, valinet's), every other one UNKNOWN, so it shows whether
anything else uses SRM; it only reads. **Remove SRM plugin files**
(`--cli srm-remove`) takes them off after a yes: `srm.cfg` first (deleted, or written again with HU Tool's line when
that is in it too), then the guards and hooks. Removing valinet's files stops valinet's build from starting if it is
still installed (the question says so); BimmerConnect Lite does not install next to it anyway. The hooks in valinet's
own slot folders stay (nothing loads them without the guard; its uninstall removes them). Likewise **Remove HU Tool
unlock** keeps a plugin's line in `srm.cfg` and takes out only HU Tool's.
Street names, phone names and numbers, device addresses, the Wi-Fi name and the VIN are removed from it where the
installer knows them (`privacy.txt` in the zip lists the places); still look through the zip before you post it.

## Slots and the USB stick

The NBT keeps two complete versions, **slot A** and **slot B**. An install goes into the slot that is not running, so
the version you had stays next to it; the **Slot** field (`--slot a` / `--slot b` on the command line) chooses one,
e.g. to keep a version you trust in A and try new ones in B. The new slot is used from the next start of iDrive.
iDrive's **Settings > System > About** shows the version in each slot and which one is in use, and switches to the other one
with **Reboot and use slot B** (or A).

A newly installed slot whose start did not run 2 minutes (iDrive or the head unit went down) is taken for broken and
not started again: the other slot is started instead, or nothing when that one is empty or broken too. About shows
it. Choosing a slot again (About, installing into it) gives it another try. Reboots through the page, the installer
and `nbt_reset` do not count; resetting the head unit by hand within 2 minutes of iDrive's start does. Once a slot has
run 2 minutes, this check is over for that version: later short starts (the car woken by a door and asleep again)
do not count. Installing into the slot starts the check again.

If iDrive does not come up properly, a **USB stick** (FAT32) switches this project off without a laptop: put a file
named `disable_bimmerconnectlite.txt` at its root (its content does not matter; Windows Explorer, when it hides extensions, shows it
as `disable_bimmerconnectlite`), plug the stick into the car's USB port and restart iDrive. While the stick is in, nothing of this
project is loaded (no page, no service), whatever else is set. The stick is only looked at, never written to. Take it
out and restart: everything is as before. Not tried in the car yet: whether the NBT has mounted the stick
(`/fs/usb0`) by the time iDrive loads the plugin.

## What is written to the NBT

| Folder | Content |
|---|---|
| `/var/opt/hmi/data/rw/BimmerConnectLiteRT/` | Settings files, CarPlay pairing (`carplay/`), `logs/`, `snapshots/`, the slot file `slot`, and the two slots `slot-a/` and `slot-b/`: each a complete version (the iDrive plugin and its pages, `boot.sh`, the programs, the certificates) |
| `/var/opt/hmi/data/rw/Plugins/BimmerConnectLite/` | The small loader iDrive loads, which loads the plugin of a slot, and its manifest |
| `/var/opt/hmi/data/rw/BimmerConnectLiteUpdate/` | transient staged package + request applied by the boot service on the next start, then removed |

Every SSH file is written as `.tmp` first, read back, compared byte by byte and only then renamed. Installs are
staged under `BimmerConnectLiteUpdate/` and the `request` file is written last, so a lost connection or interrupted USB
extraction is never applied; on the next start, the boot service swaps the target slot as a whole, leaving the other
slot untouched as fallback, and swaps the loader and manifest together. No other system file is changed. In memory only,
gone at the next reboot: the loader's link `/fs/ram3/bcl-slot` to the running slot; at every boot `boot.sh` links the CarPlay call library as the car's
hands-free engine's `/opt/speech/lib/liba2i_client.so` (process manager link, docs/CARPLAY.md; only with "Maintain
Bluetooth" ticked in iDrive's Advanced settings, unticked by default since 2026-12-03), and the service keeps
its state in `/fs/ram3` and `/dev/shmem`. After **Uninstall**, reboot the head unit: the hands-free engine keeps the
library loaded until then (it only passes the car's audio through while no CarPlay call runs).

## Without the app (Windows, macOS, Linux)

```
pip3 install "paramiko>=3.4,<4"
python3 bimmerconnectlite_installer.py
python3 bimmerconnectlite_installer.py --cli install [--slot a|b]
python3 bimmerconnectlite_installer.py --cli install --method usb --drive E:\ --slot a [--format]
python3 bimmerconnectlite_installer.py --cli uninstall --method usb --drive E: [--format]
python3 bimmerconnectlite_installer.py --cli reboot --method usb
```

The first line installs paramiko (version 4 no longer supports the NBT's old `ssh-rsa`), the second opens the window,
the third installs from the terminal (`--slot a` / `--slot b` the slot);
`--cli reboot` reboots the head unit (over SSH via `nbt_reset`, clearing the running slot's `unproven` mark; with `--method usb`,
without a password, or when `nbt_reset` is not installed yet, by a direct HSFZ UDS 11 01 reset over ENET). The `payload/` folder
must be next to the script.

## For developers

- `python installer/make_payload.py [version]` collects the build's files into `installer/payload/`, with
  `manifest.json` (SHA-256 per file): `slot/` the files of a slot (target `{slot}/<name>`), `plugin/` the loader and
  the manifest, `rt/` the files both slots share. The folder is not checked in.
- The package version, which the installer writes into the slot (`version`) and Settings > System > About shows, is named as
  the GitHub builds name it: `2026.12.07.17-b345a1ff` there (UTC date, run number, 8 characters of the commit),
  `2026.12.07-b345a1ff` from a build here; then `+CLEAN` when the working tree had no change and the commit is on
  GitHub, else `+DIRTY` (modified or new files, or commits not pushed yet). `make_payload.py` without a version
  makes it so; `build_all.py` makes it before it builds.
- `installer/build_windows.ps1` builds the Windows folder with its .exe, `installer/build_mac.sh` the app on a Mac.
- For tests in a QNX VM there are hidden options `--key <ssh-key>` and `--root <test folder>`, which install below a
  test folder instead of the system.
