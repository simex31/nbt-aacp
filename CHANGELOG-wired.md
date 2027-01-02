# Changelog of the wired-only branch

The `wired-only` branch is valinet's `next` (from commit 5702da4, 2026-12-24) with every wireless part taken out, for
the most stable USB-only build of CarPlay and Android Auto. Every change on this branch gets a dated line here, in the
same commit. Upstream's own history stays in [CHANGELOG.md](CHANGELOG.md).

## 2026-12-24

- Branch started from valinet `next` at 5702da4.
- Removed all wireless CarPlay and Android Auto. Gone: `nbt_wifi` (USB Wi-Fi sticks and the head unit's own Wi-Fi
  module, the rtwn / rtw88 drivers and the Realtek firmware), `nbt_iapgate`, `nbt_btlink`, the Radxa bridge board
  (`radxa/`), `nbt_carplay --wireless` / `--wireless-local` (iAP2 over Bluetooth, the AirPlay iAP2 tunnel, mDNS, the web
  page relay, the AAC (FAAD2) and Opus (libopus) audio paths, the Bluetooth wait), `oneplus_native --wireless-local`
  (`aa_wifi.c`, `aa_wifi_tcp.c`), native_service's wireless loop, the Settings > Connections > Wireless page (plugin, web
  page, menu XML), the wireless lines of boot.sh, the installer payload's wireless files, the build's wireless programs
  and libraries, the wireless docs and their tests.
- Wired CarPlay keeps the same car identity (name and AirPlay device ID from the VIN and the head unit's Bluetooth
  address), so paired iPhones do not pair again. `vin7.h` and `bt_address.h` moved to `src/carplay/`; nbt_carplay now
  keeps the VIN copy (`wifi.vin7`, name unchanged) that nbt_wifi used to write.
- Wired iAP2 identification, AirPlay `/info` and the LPCM audio are byte for byte what `next` sends over the cable
  (host tests: iAP2 golden sums unchanged, `/info` identical, the audio WAV identical). Non-LPCM audio formats are
  refused instead of decoded.
- Kept on purpose: nbt_knob's Bluetooth handling (shared with "Keep phone connected"; its wireless wait path is
  dormant, as nothing creates its file any more), lwIP's IPv4 options, the TLS leniency and USB handling for Android
  Auto adapters plugged into the USB port (to the head unit they are a phone on the cable), and "Reset" removing an older install's wireless ticks.
- New host test `src/carplay/test_audio_stream_host.c` (wired LPCM stream, TEARDOWN closes it in time) replaces the
  wireless audio-loss test.
- Removed the Waze readers for the cluster. CarPlay no longer asks the iPhone for a second screen (AltScreen), so the
  iPhone sends one video stream and nbt_carplay no longer decodes Waze's turn card on the head unit's CPU or links
  FFmpeg (`cp_alt.c`, `cp_alt_card.h`, `cp_alt_tpl.h`, `cp_alt_pub.h` and their tests gone). nbt_decoder's speed sign
  reader never starts, nbt_carplay no longer asks for its key frames, and Navigation > "Show speed limit" is gone. Apple
  Maps and Google Maps still send their turns to the cluster over iAP2; Waze gives the cluster nothing now.
- Removed native_service's old experimental video modes: `shadow.path` (nbt_live_file), `wal.args` (nbt_wal_present,
  which crashed the car once), `gate.mode` and the PNG frames (native_frames). None of those programs is built or
  installed any more; a leftover file can no longer start one.
- Removed the old Cinemo picture path: `fifo_http`, `decode_runner` and `nbt_hwvideo` are no longer built, shipped or
  copied at boot, boot.sh no longer copies BMW's NmeCmdLine and its Cinemo files into RAM or writes `hw.mode` and
  `res720`, and `decoder.off` is gone. nbt_decoder is the only picture path (CarPlay already needed it); without it
  native_service now says so in its log and starts no sessions. The installer no longer requires Cinemo's player.
- The diagnostics now run only with Developer Options > Logging > "Enable persistent logging" on: the graphics hang
  recorder (`gpu-watch.sh`, a system log reader for the whole drive) and boot.sh's loop that looked at the session
  state every 5 s and, at each change, scanned the system log and copied logs to flash. With Logging off the logs stay
  in RAM, where the installer's "save logs" still takes them; after a sudden restart they are gone.
- The installer payload no longer ships the read-only test tool `nbt_hmi_peek`, and boot.sh no longer has the
  `trace-most` (nbt_knob's MOST trace at boot) and `trace-cluster` hooks. The tools stay in the repository for
  development; nothing of them runs in the car.
- nbt_knob no longer has the Bluetooth wait for wireless CarPlay (`btWaitIfNeeded`, the `nbt-cp-bt-wait` file it
  checked twice in every pass of its main loop, the `/dev/IAP1` reclaim and its extra connects). Nothing wrote that
  file on this branch. The 1 min hold at the start (Keep phone connected on Automatic, after a drive that ended in
  CarPlay) stays as it was.
- No web server and no SSH of ours any more: `nbt_remote` (iDrive in the browser, settings, logs, live view, terminal,
  web updates) with its web files, `web-server.sh`, the shipped `dropbear` and `sftp-server`, and Developer Options'
  "Enable web interface on port 8000" and "Enable SSH and SFTP on port 8000" are gone, and boot.sh starts none of
  them. The web page's microphone and sound copies in CarPlay and Android Auto (`mic_tap.h`, `sound_tap.h`) went with
  it. Installing and debugging use the car's own SSH, as before. A new host test (`src/idrive/test_settings_host.cpp`)
  checks the settings list against the menu, which the web server's test used to cover.
- nbt_knob no longer looks for the web page's steering wheel keys (`/fs/ram3/nbt-aa-wheel`, checked in every pass of
  its main loop) and no longer writes the cluster list's copy for the web page's live view (`/fs/ram3/nbt-cluster-list`,
  at each list, move or close). The cluster lists now always close with the HMI's, as they did when no web page was
  used. nbt_cluster's scene file stays: the emulator's guidance feed compares builds with it.
- CarPlay's picture: the iPhone's frames (4-byte NAL lengths) are turned into Annex B in place, with no copy into a
  second buffer, and each frame goes to nbt_decoder in one write together with its delimiter (two writes before). The
  second buffer, twice the largest frame, is only made for other NAL lengths, which the iPhone does not send. The bytes
  nbt_decoder gets are the same (`test_annexb_host.c` compares both conversions on 20,000 frames).
- CarPlay's picture: each frame is decrypted where it arrived, so the third frame-sized buffer is gone too. Together
  with the line above, cp_screen keeps one buffer of the largest frame instead of four of its size. The AirPlay host
  test still gets exactly the bytes it sent.
- Dead code out: cp_usb.c's NCM lookup for the bridge board (`find_ncm`, called by nothing) and nbt_devices.h's
  Bluetooth tick helpers for the wireless page (`nbt_bt_hex`, `nbt_bt_hex6`, `nbt_bt_on`, `nbt_bt_any`), with their
  host checks. "Reset" still removes an older install's `bt` folder.
- The package's programs are built without their symbol tables (`build_qnx.py`, `strip_programs`): libraries keep
  only what loading them needs (`--strip-unneeded`), programs lose all symbols. The code that runs is the same. The
  unstripped programs stay in the build's `unstripped/` folder for reading a crash's addresses.
- `nbt_carplay_probe` is gone: the test tool from CarPlay's first steps (never in the package), about 2,000 lines that
  repeated cp_lockdown.c's connection code. nbt_carplay does all it did.
- The speed sign reader is gone from nbt_decoder (about 4,000 lines with its headers, `nbt_sli.h`, `nbt_screen_nav.h`,
  `nbt_sn_readback.h`, and their tests): its thread, its surface readback (`NVVAVideoSurfaceGetBits`) and the lock that
  readback needed around every call into the car's video library, the marked key frames, and the once-a-second check
  of `decoder.snreadback-off`. The camera files and CarPlay's keep-alive moved to `nbt_decoder_shared.h`. nbt_cluster
  no longer reads the sign file and looks at `decoder.speedlimit` only while its demo runs; its demo still draws signs.
- CarPlay's car icon: when the last of BMW's logo files is there but shorter than its 8-byte header, nbt_carplay no
  longer goes on with the previous file's size and reads past its list of file names for the log line (undefined
  behaviour, found by clang's analyzer); it takes the car's icon as missing, as it does with no file. A variable and a
  parameter left over from the AltScreen are tidied, so cp_airplay.c compiles without warnings.
- nbt_carplay's stop flag, which its signal handler sets, is a `volatile sig_atomic_t` as the C standard asks for such
  a flag (it was a `volatile int`, the same size on the car). The host tests' copies follow.
- cp_usb.c: `usb_open` starts with no device (`dev = 0`). A stop that came before its attach loop's first try left
  the variable unset and then read it (undefined behaviour, found by clang's analyzer); now it just finds no iPhone.
- nbt_cluster's test-only C05 probe (`bmpProbe`, never in a drive) sends the low byte of the picture's width and
  height in its one-byte fields on purpose now (`kW8`, `kH8`): the same bytes as before (305 went as 0x31), without the
  compiler's overflow warning. The cluster's host stream test gives byte-identical output.
- The signal handlers of nbt_knob, nbt_cluster and nbt_key have C linkage (`extern "C"`), as the C++ standard before
  C++17 asks of a function given to `signal()`. They still only set the stop flag; nothing changes at runtime.
- cp_net_lwip.c: an IPv4 peer's address (`from_sockaddr`) is copied into a `sockaddr_in` instead of being read through
  a cast pointer, which broke C's strict aliasing rule. **If this causes trouble:** wired CarPlay uses IPv6 only, so
  this code should never run. If it ever does and goes wrong, IPv4 peers show the wrong address or port in
  nbt_carplay's log, and replies to them get lost. A failed connection to the iPhone on the cable points elsewhere.
  Revert the commit "copy the IPv4 socket address instead of casting" to undo it. Host-checked: a mapped IPv4 address
  and port come out right, and the NCM test (IPv6 neighbour discovery, 2 MB over TCP, UDP) passes.
- CarPlay's car icon: the size check of BMW's logo file can no longer wrap round. A header with a huge row length made
  `8 + stride * h` overflow to a small number, so the check passed and the logo was read far outside its buffer while
  building the car's info for the iPhone. The check is now `stride <= (n - 8) / h`; a good logo file passes as before.
- cp_audio.c: when an audio stream's thread can't be started, its WAV dump file (only with `--audio-dump` or the call-
  dump flag) is closed too, not left open.
- cp_airplay.c: the 64 hex digits of our AirPlay identity and of each paired iPhone's key are read by one helper
  (`unhex32`) instead of two copies of the same loop, and a damaged state file is now caught: a character that isn't a
  hex digit used to leave an unset value in the key (undefined behaviour). A damaged pairing line is skipped; a
  damaged identity is made anew (the iPhone pairs again, as it would have to with a broken key).
- cp_audio.c: a test that an array's address is not null (always true) is dropped, so cp_audio.c compiles without
  warnings. Nothing changes at runtime.
- CarPlay: code left from the wireless modes with no caller is removed (about 150 lines): `airplay_sessions`,
  `airplay_open`, `airplay_active`, `airplay_pairing_id` and `airplay_features` with the two counters they read,
  `screen_last_message` with the time it kept for each screen message, and `net_addr_v4`, `net_addr_get_v4`,
  `net_set_ttl` and `net_tcp_connect` in both network layers. Host-checked: the AirPlay test (byte-exact dumps) and
  the NCM test pass.
- nbt_decoder: `display_sync` (its one caller was the speed sign reader) and a volume-popup flag that was written but
  never read are removed, so a full compile has no unused-function warning. Two comments now say what is true: the no-
  op video locks are safe because the car's video library queues every call to its own thread (not because there is
  one caller at a time), and `nbt_decoder_shared.h` says cp_screen.c only writes the keep-alive.
- nbt_knob, nbt_cluster and nbt_key: the C-linkage signal handlers are now `static` and outside the unnamed namespace.
  Inside it, `extern "C"` still made a global `onSignal` (the earlier change's comment said the code was the same; the
  symbol was not). Three small fixes in the same files: a shape item starts with all its fields set (`Item it =
  Item()`, the compiler warned that a fill's unused line field was read unset), `mixArgb`'s two `if`s are on two lines
  (misleading-indentation warning), and nbt_knob's test option `--send` stops at a bad hex byte instead of sending an
  unset one. The cluster's host stream test passes (56 checks).
- native_service's log limit (`log_limit`) no longer runs without end when the logs together pass the limit but the
  biggest is under 32 KB. It then tried to cut below the 16 KB it keeps at the top, read back what it had just written
  and grew the file until the disk was full (host check: 30 logs of 20 KB grew one to 3.5 GB in 3 s; now it leaves
  them as they are). An unused helper, `drain`, is removed. The RAM log host test passes.
- The package is no longer made without nbt_decoder: when a build (`build_all.py`) could not build it, for example
  because FFmpeg failed, `make_payload.py` now stops with a message instead of making a package that starts no session
  (on this branch nbt_decoder is the only picture path, and boot.sh starts CarPlay and Android Auto only with it). CI
  already checked this.
- Script tidies: the strip step reads only the first 4 bytes of each program to see whether it is an ELF file (it read
  whole files); restart.sh no longer looks for the logs and process of `nbt_hwvideo`, which this branch doesn't have;
  an unused import (`build_all.py`) and an unneeded `nonlocal` (installer) are gone, so pyflakes is clean.
- The iDrive page's texts no longer carry three left from the wireless modes (237 "Wireless", 243 "use wirelessly
  with", 245 "Manage Bluetooth devices", in both languages): no page and no plugin code uses them.
- README.md rewritten as AA/CP Lite, maintained by simex31: what the wired-only build is and why (USB only, fewer
  programs, smaller and lighter), a shorter install, usage, settings and troubleshooting, the installer messages,
  building, and credits to JayJay3071 (the original project), valinet (nbt-aacp), nanaisu (NBT-AAD), xcertplay and the
  testers. The upstream compatibility tables and the wireless credits are left out; the licence, the required notice
  and the disclaimer are unchanged.
- oneplus_native: when an Android Auto session can't start (the session or one of its threads fails), the car sound
  output and the microphone are stopped before it returns, as at a normal end. Their threads hold the session, which
  goes away on return, so they could touch freed memory until the program exited. This needs the QNX build:
  aa_video_capture.cpp uses NBT-AAD, which is fetched at build time, so it can't be compiled here.
- nbt_decoder: a start code at the very first byte of the picture stream is found even when the first read brings only
  one or two bytes. The search started again at byte 1, so a 3-byte start code (00 00 01) at byte 0 was missed and
  nothing was shown until the next key frame. The phones' 4-byte start codes were found either way. Compile-checked;
  finding the same start code twice is harmless.
- cp_lockdown.c: when CarPlay pairing (`pair`) fails part way (a lockdown request or the iPhone's public key), its
  connection to the iPhone's lockdown service is closed, as on success. It was left half open on the USB link until
  nbt_carplay ended. Compile-checked; the host tests pass as before.
- The boot service's folder move (`aa_svc_move_contents`, run in HmiMain3D's preload at boot) stops with an error when
  an entry it moved is still there because deleting it failed. It used to find the same entry again and copy it again
  for ever, which would hang iDrive's start (host check: with a failing delete the old code never returned; now it
  returns an error). The boot service host test passes.
- Cherry-picked from valinet's next (fb43b9e, ghreyy59, 2026-12-24): behind iDrive's popups (Comfort / Sport and the
  way back) nbt_decoder hands pictures to the car on an even beat of 17 ms (`BEHIND_BEAT_MS`), a new picture or the
  last one again, about 59 a second. Pictures plus repeats came at 62 a second where the display does 60, so the
  window server's queue filled up, a hand-over blocked up to 77 ms and the popup jerked (valinet's car log). Its one
  conflict was the removed `display_sync` next to it; the change itself is as upstream. Upstream says host-tested, not
  tried in a car.
- Renamed to BimmerConnect Lite, so it and valinet's nbt-aacp can both be installed on one head unit without sharing
  anything on disk. On the car: the settings and slots folder `NbtAndroidAutoRT` is now `BimmerConnectLiteRT`, the
  update folder `BimmerConnectLiteUpdate`, the iDrive plug-in `Plugins/BimmerConnectLite` (`libBimmerConnectLite.so`,
  `libBimmerConnectLiteMain.so`, `BimmerConnectLite.xml`, its text and picture zips), the boot hook's libraries
  `libbimmerconnectlite_guard.so` and `libbimmerconnectlite_hook.so`, and the USB stick file that turns it off
  `disable_bimmerconnectlite.txt`. The installer is `BimmerConnectLite-Installer` and its window says BimmerConnect
  Lite Installer. The name lives in `scripts/product.py`: `python3 scripts/product.py "New Name"` renames everything
  again. Not renamed: the program names (nbt_carplay, nbt_decoder, ...), the files in RAM (`/fs/ram3/nbt-aa-*`), and
  BMW's `srm.cfg` and `UPD12345.BIN`, whose names the head unit sets. A car that has the wired-only build under the
  old name keeps it as a separate install: uninstall it with the installer it came with. Host tests unchanged.
- The About page and the README name BimmerConnect Lite: the About page says it is by simex31, based on nbt-aacp by
  Valentin Radu, and links to github.com/simex31/nbt-aacp (it said "© 2026 Valentin Radu. All rights reserved." and
  linked valinet's repo; the licence and NOTICE.md keep every copyright as before). `scripts/product.py` now keeps
  each file's line endings when it renames.
- Branch `bimmerconnect-lite` started from wired-only at ffae5b3 (owner 2026-12-24: wired-only stays as it was before
  the rename). The rename and the About page lines above are on this branch only. New: Settings > System > About has
  **Turn off BimmerConnect Lite**. It asks first; Yes writes `BimmerConnectLiteRT/disabled` and reboots, as Reboot
  does. From then on the loader and the boot hook load nothing, so iDrive runs as if it were not installed. Running
  the installer again (Install / Update) or deleting that file turns it back on. A USB stick with
  `disable_bimmerconnectlite.txt` at its root does the same while it is in. Host-checked: the menu file parses and its
  ids stay unique, the texts build, the settings test passes, and the plug-in compiles here with no new errors (the
  rest needs QNX headers).
- README: how to turn BimmerConnect Lite off (About page, USB stick file), that it can be installed next to valinet's
  nbt-aacp with only one running at a time, and the 2-minute safety net of a new version.
- The installer checks again that the head unit is an original NBT before it writes anything, as valinet's next does:
  BMW's Cinemo player (`/opt/mm/bin/NmeCmdLine` and `cinemo_classes.xml`) must be there. The wired-only branch had
  dropped these two required checks with the Cinemo picture path, which left only the HMI folder as the test, so an
  NBT Evo or another QNX unit with that folder could have been written to. No program of ours uses Cinemo; the files
  are only looked for.
- BimmerConnect Lite is no longer installed next to valinet's nbt-aacp (owner 2026-12-24: both would start at boot and
  fight over the phone's USB link, the iDrive controller, the audio source and the one video stream, and share
  `srm.cfg`). The installer stops before writing anything when it finds valinet's folder (`NbtAndroidAutoRT`), plug-
  in, update folder or boot hook, or an `srm.cfg` that loads valinet's hook, and says to uninstall that one first. The
  wired-only build before the rename has the same names, so it counts too. The boot service refuses a staged install
  (from a USB stick) the same way, so nothing is written there either. Host-checked: the boot service test has a new
  case (56 checks, 0 failed), and the installer's check passes a clean unit and refuses both an old folder and an old
  `srm.cfg`.
- The About page's **Turn off BimmerConnect Lite** is gone again (owner 2026-12-24: with the installer refusing to
  install next to valinet's build it is not needed, and simpler is better). The USB stick file
  `disable_bimmerconnectlite.txt` stays the way to start the head unit without BimmerConnect Lite, and the `disabled`
  file in its folder still works the same.
- README: turning BimmerConnect Lite off is the USB stick file; only one of it and valinet's nbt-aacp can be
  installed, BimmerConnect Lite's installer refuses while valinet's is there, and valinet's installer does not check,
  so uninstall BimmerConnect Lite before installing valinet's. The installer messages list has the new refusal.
- USB stick install next to valinet's nbt-aacp: BMW's updater unpacks the whole `UPD12345.BIN` before our boot service
  runs, so a refused install had already put our loader (`Plugins/BimmerConnectLite`) and, with SRM, our guard and an
  `srm.cfg` preloading it instead of valinet's guard on the head unit. The boot service now takes those back when
  BimmerConnect Lite was never installed there: it removes our loader, our guard and the staged package, and writes
  `srm.cfg` back as valinet's installer writes it (or removes it when valinet's has no SRM guard). From the next start
  the head unit runs only valinet's again. Host-checked: a new boot service case (63 checks, 0 failed), and the USB
  package's contents (install, SRM install, uninstall) have the renamed paths.
- Rename finished: the old project's short names are gone from our own code. RAM files /fs/ram3/nbt-aa-* are now
  /fs/ram3/bcl-* (shorter than before, so no buffer can overflow), build macros and environment variables NBT_AA_* are
  BCL_*, C names nbt_aa_* are bcl_*, the installer is installer/bimmerconnectlite_installer.py, the scripts are
  scripts/bcl-boot.sh, bcl-restart.sh, Update-BclPackage.ps1 and Upload-BclTest.ps1, the logs zip is
  BimmerConnectLite-logs-<time>.zip, the FAT32 label is BCL, the CI artifact is BimmerConnectLite-<run>, NOTICE names
  BimmerConnect Lite (its Required Notice unchanged). scripts/product.py now renames these short forms too (bcl comes
  from the name's capitals). Kept on purpose: valinet's paths for the refusal, the program names (they name the NBT),
  what the phone sees (iAP2 and AOA identity strings), NBT-AAD credits and patches, and links and discussion numbers
  on valinet's and simex31's GitHub. Host tests as before (45 of 57, the same environment-only failures), boot service
  63 checks 0 failed, the same compile results for all 42 changed C/C++ files, and a host-built USB package (install,
  SRM, uninstall) carries only the new names.
- The installer's safety-net test (installer/test_installer_guard.py) passes again: its stand-in head unit answered
  every grep with found, so since the refusal next to valinet's build (0d9c920) it took a missing srm.cfg for
  valinet's and the install stopped before any command was checked. The stand-in now answers grep with not found. The
  installer itself is unchanged.
- Removed valinet's GitHub settings from this fork (owner 2026-12-24): .github/FUNDING.yml (his PayPal donate link)
  and the discussion forms in .github/DISCUSSION_TEMPLATE (bug reports, ideas, compatibility reports, linking to his
  discussions). No code changed.
- iDrive shows the product's name (owner 2026-12-24): the Multimedia row (in place of BMW's Online Entertainment row),
  the app's entry and the page's title now read "BimmerConnect Lite" in every language, also while an iPhone or an
  Android phone is connected (texts 1, 57 and 58; they read "CarPlay / Android Auto", "Apple CarPlay" and "Android
  Auto" before). Also renamed: "Hold BACK button to open BimmerConnect Lite", "Uninstall BimmerConnect Lite?" (text
  301, DE "BimmerConnect Lite entfernen?"), the installer's closing line and the README and installer README lines
  about the menu. CarPlay and Android Auto stay where they name the phone's protocol ("Listen to ...", "Use ... over
  USB with:", the controller touchpad, the car's GPS, the status lines). The name is 18 characters, shorter than the
  22 before, so it fits wherever the old one did, and scripts/product.py renames it with the rest.
- Texts 57 and 58 are "Apple CarPlay" and "Android Auto" again in all 10 languages (owner 2026-12-24: they stay the
  two phones' names; 96c8d91 had made them "BimmerConnect Lite"). In the code they are the page's title and the
  Multimedia row while an iPhone or an Android phone is connected; with no phone both read text 1, "BimmerConnect
  Lite". Checked every visible text changed on this branch since the rename began: only text 1 (the name with no
  phone), 145 to 147 (About) and 301 ("Uninstall BimmerConnect Lite?"), and the XML's app entry, "Hold BACK button to
  open BimmerConnect Lite" and the uninstall question; each names the app itself.
- Android Auto's media state, its now-playing titles for the cluster and its voice session work again: the rename
  (e21c51d) had left the NBT-AAD patches (patches/nbt-aad-*.patch) writing /fs/ram3/nbt-aa-media, nbt-aa-nowplaying
  and nbt-aa-voice while nbt_knob, aa_media_out and native_service read the bcl- names, so with Android Auto
  play/pause and resume went wrong, the cluster's track list stayed empty and the other source was not muted for the
  Assistant. The patches now write bcl-media, bcl-nowplaying and bcl-voice (and BCL_VIDEO_ACK_FORCE_MS); upstream's
  own context lines are unchanged. Checked by preparing the NBT-AAD core as scripts/build_all.py does: all ten patches
  apply and the session writes only bcl- files. Found by a review of the whole branch.
- A refused USB install next to valinet's SRM install keeps our guard (/var/opt/sys/libbimmerconnectlite_guard.so)
  while srm.cfg may still preload it: the boot service now removes the guard only once srm.cfg is gone or no longer
  names it. Before, a failed srm.cfg rewrite (for example /var full) or an unreadable srm.cfg left srm.cfg preloading
  a deleted library, and iDrive would not start. The guard that stays refuses again at the next start. Two new boot
  service cases (68 checks, 0 failed).
- Installer texts name the product: "Really remove BimmerConnect Lite from the NBT?" (was "Android Auto"), the log
  line "stopping the BimmerConnect Lite service" and the file's description. scripts/product.py: its description
  matches what it skips (the changelogs and docs/history whole), it keeps its own replacements when it writes the new
  NAME, and it now also renames the patches.
- CarPlay's arrows in the cluster and HUD no longer stop after the 64th turn and the lanes after the 16th junction,
  and no false or old arrows show between turns and between routes (valinet's e497dd9 and b693515 by ghreyy59). Host
  test: CarPlay route guidance 90 checks, all passed.
- The cluster's arrow is drawn again 3 s after the car's network comes back (ignition off for a moment with a route
  on); before, it stayed away until the route ended (valinet's a3f12f5 and 143d5af by ghreyy59). Host test: cluster
  stream 56 checks, 0 failed.
- Save diagnostic logs takes every session's CarPlay, decoder and capture log from this start, not only the newest two
  of each, so the session that went wrong is in the zip (the installer part of valinet's c00a408 by ghreyy59; its Wi-
  Fi log part is wireless-only and left out).
- Phone and USB device names in Chinese, Cyrillic and other scripts show properly in Connections > Wired (uses USB)
  and Manage USB devices instead of "??": the list cells are iDrive's wide strings now (UTF-16), as are the Forward
  buttons and choice lists (valinet's c473c78 by ghreyy59, its wired part; its Wireless list is not on this branch).
  valinet tested it in the emulator only. Host test: devices 17 checks, 0 failed.
- Shorter left and right swipes on the controller's touchpad count too: the threshold is 600 units instead of 900
  (valinet's a3cb109 by ghreyy59). Host test: touchpad checks pass.
- docs/DEVELOPMENT.md: the rename had also changed the name of JayJay's release file (NBT-AndroidAuto-
  Python-2026.11.28.zip), which holds the three pem files the build needs, so its link and the tar line pointed to a
  file that doesn't exist. Restored.
- Removed two debug options (owner 2026-12-24): Display > Overlay > "Show frame rate" (decoder.showfps: nbt_decoder's
  frame rate box, its drawing, its counters and its place next to the navigation bar) and Developer Options > "Hide
  image" (decoder.debuginteraction: kept the picture hidden while the session ran). About 200 lines out of
  nbt_decoder; settings_poll and post_picture lose the arguments only the frame rate box used. Their files stay in
  Reset's list, so Reset still deletes them after an older install. CAR_INPUTS.md's navigation bar width steps now use
  the trip box, which sits 33 px into the bar on purpose. Host tests 45 of 57 as before; nbt_decoder and the plug-in
  show the same compiler messages as before (host stubs).
- Removed ten old scripts that nothing in the repository uses (owner 2026-12-24): the November manual installers car-
  aa-autostart-install.sh, car-aa-entry-install.sh and car-aa-update-install.sh (they wrote paths of the early test
  builds; run by mistake they would leave stray files on the head unit), the one-off car checks car-center-ram-
  test.sh, car-inspect-res-cluster.sh, car-inspect-res-cluster2.sh, car-review-collect.sh and nbt-cluster-trace.sh,
  Initialize-QnxTrust.ps1 (the build VM's first host key) and test_aa_tls_inspection.py (not run by CI). docs/history
  still mentions some of them as history.
- Removed the 500 mA limit (owner 2026-12-24): Connections > Wired (uses USB) > "Limit supplied power for connected
  device" (carplay.500ma) is gone, and nbt_carplay always tells the iPhone it may draw 1000 mA, as by default before.
  The option was for iPhones that left USB right after the 1000 mA offer on some cars (JayJay #157, #162, #35).
  carplay.500ma stays in Reset's list, so Reset still deletes it after an older install. Host tests 45 of 57 as
  before, cp_iap2.c compiles here with no message, the menu file parses and the texts build.

## 2026-12-25

- Build fix (audit 2026-12-25, owner: fix all 8): the boot service's refusal next to valinet's build (aa_service.h,
  aa_svc_refused_next_to_other) searched srm.cfg with strstr, which the loader is not allowed to import (build_qnx.py
  LOADER_IMPORTS), so check_loader() stopped every QNX build. It now uses a small search of its own (aa_svc_holds,
  strlen and strncmp, both on the list). New host check scripts/check_loader_imports.py builds the loader with the
  host's gcc -nostdlib and compares its imports with LOADER_IMPORTS: it fails on the old code (strstr) and passes now.
  Boot service host test (test_aa_service_host, 68 checks) passes.
- scripts/car-dev-leftovers.sh (the developer's clean-state test, not used by the installer) also lists and parks
  rw/BimmerConnectLite* (BimmerConnectLiteRT, BimmerConnectLiteUpdate): since the rename its Nbt* pattern found only
  valinet's or an older build's folders, so "park" left Lite's slots on the head unit. Restore needs no change, it
  moves back whatever was parked.
- Removed scripts/car-aa-entry-remove.sh (owner 2026-12-25): a November developer script that deleted
  Plugins/BimmerConnectLite by hand, past the boot service, and left the slots, the update folder and with SRM srm.cfg
  and the guard behind. Nothing used it; the installer's Uninstall does it properly. Only docs/history still names it,
  as history.
- settings.hpp: the six settings removed on this branch (decoder.showfps, decoder.debuginteraction,
  decoder.speedlimit, carplay.500ma, web-server, ssh-server) are no longer live flags (kFlagFps, kFlagDebug,
  kFlagSpeed, kFlag500mA, kFlagWebServer, kFlagSshServer) but entries of kOldFlags, the list of settings that nothing
  reads any more; flagWrite loses decoder.speedlimit's special case. Reset deletes exactly the same files as before
  (checked: the same set of names). The settings and devices host tests pass; the plug-in shows the same compiler
  messages as before.
- Installer: dropped SRM_HOOK_LEGACY, the removal of a global hook at /var/opt/sys/libbimmerconnectlite_hook.so. In
  valinet's installer it cleaned up an old location (libnbt_aa_hook.so); for BimmerConnect Lite the rename made it a
  path no version ever wrote (the hook has always been in the slots). Its rm after the SRM files and its entry in the
  command check are gone. The boot service keeps its own two harmless unlinks of that path (aa_service.h).
  test_installer_guard.py: all passed; pyflakes clean.
- docs/CAR_INPUTS.md (cp-navbar-width, aa-navbar-width): the steps that measure CarPlay's dock and Android Auto's rail
  with the trip box now fit right-hand-drive cars too. The box goes next to the bar only when it is on the bar's side
  (nbt_decoder.c, panel_geometry), so "Show overlay on the left side" is ticked in a left-hand-drive car and left
  unticked in a right-hand-drive car; the steps of 2026-12-24 said to tick it in every car.
- Docs no longer describe removed parts as if they were in this build: CLUSTER-GUIDANCE.md (the Waze reader on
  CarPlay's AltScreen and the speed sign read off Waze's map: now one paragraph each, that Lite has neither and that
  only nbt_cluster's demo still draws signs), CARPLAY.md (Waze's arrows in the replay note; the keep-alive's header is
  nbt_decoder_shared.h, not nbt_sn_readback.h), CAR_INPUTS.md (the bridge board and wireless steps in bt-own-id,
  jitter-values, session-steps and persistent-logging), DEVELOPMENT.md (the emulator's Waze turn card and AltScreen;
  the loader row names scripts/check_loader_imports.py), ANDROID-AUTO.md (test_decoder_deadline.c is gone) and
  experiments/README.md (nbt_hwvideo is valinet's, not ours). docs/history and FORK-CHANGES.md stay as history.
- Text 303 "(no entries)", the line of an empty device list, gets its German: "(keine Eintraege)", spelt without
  umlauts like the other German texts. German cars showed the English line (valinet's has the same gap). Every text
  now has both languages; the texts build.
- The installer shows whether HU Tool's USB SSH unlock is on the head unit (Boris): the start-up entry its NBT-SSH
  stick puts into /var/opt/sys (srm.cfg naming libsrm, libsrm.so with "pfctl -d" and "sshd -p 31", the empty empty.so;
  checked against the stick file kdrcoding ships). New button Check HU Tool unlock and --cli hutool-check; install and
  update print the same line, and an install with SRM says that it replaces HU Tool's srm.cfg (SSH on
  port 31 then stops from the next start). Reads only. Test: installer/test_hutool_unlock.py (also in CI).
- The installer can take HU Tool's USB SSH unlock off the head unit (Boris): new button Remove HU Tool unlock and
  --cli hutool-remove. It first reads what is there and asks, saying what it deletes, that SSH on port 31 is gone
  after the next start, and whether SSH on port 22 answers (if not: no SSH at all after that start, only HU Tool's
  stick brings it back). On a yes srm.cfg goes first (deleted when it holds HU Tool's entry alone; written again as
  Lite's own when Lite's SRM guard entry is in it too, so the guard stays named), then libsrm.so, empty.so and
  kdrcoding's srm.cfg.off; it stops at the first step the head unit does not take. An srm.cfg or srm.cfg.off with
  anything else in it is refused before asking, and nothing is changed; libsrm.so and empty.so go only when they are
  HU Tool's. The command check allows these three HU Tool paths, nothing else in /var/opt/sys. Tests in
  installer/test_hutool_unlock.py (Lite's guard in srm.cfg, Lite's srm.cfg over HU Tool's, srm.cfg.off, unknown
  entries, port 31 with and without port 22, a stuck rm, the dry run).
- No SRM install any more (Boris: this is lite, no workarounds): BimmerConnect Lite installs only as a normal plugin,
  with REMOTE_HMI and TERMINAL_UI coded. Gone: the SRM guard (src/srm/aa_guard.c) and the slot hook (aa_hook.c) that
  patched HmiMain3D in memory to run without that coding, the plugin's direct attach (src/idrive/srm_direct.hpp),
  their offline resolver test, the installer's Install with SRM checkbox and --srm, the payload's guard, hook and
  srm.cfg, the build of the two libraries, build_all's --hook and the emulator's preload, docs/SRM.md; the loader and
  About no longer look for /fs/ram3/bcl-srm. About 2,900 lines less. Every safety net stays, as all of them are in the
  loader's coded path too: the stick and disabled file, the unproven mark and the fallback slot, the 2-minute proof,
  the boot service's install, update and uninstall, the refusal next to valinet's build (it still recognises valinet's
  guard and srm.cfg, read only). The boot service and the installer no longer write or delete anything in /var/opt/sys (only the HU Tool removal, after its yes): before, an uninstall deleted srm.cfg whatever it held, which would have removed HU Tool's SSH unlock.
  No cleanup of an earlier Lite SRM install: no Lite build was known to run on a car yet. The HU Tool removal now deletes
  srm.cfg only when it is exactly HU Tool's entry (no Lite line to keep), and the warning before an SRM install is
  gone with the SRM install.
- The installer finds and cleans up SRM installs of an iDrive plugin (Boris), next to the HU Tool unlock: Check SRM
  plugin files / --cli srm-check shows BimmerConnect Lite's own SRM install from before 28418d6 (guard, global and
  slot hooks, srm-mode, its srm.cfg line) and valinet's (libnbt_aa_guard.so, its old global hook, its srm.cfg line),
  and warns when srm.cfg preloads a guard that is missing. Remove SRM plugin files / --cli srm-remove asks first (for
  valinet's files it says that valinet's build then no longer starts, and that Lite does not install next to it
  anyway) and takes srm.cfg first: deleted, or written again with HU Tool's line alone when that is in it too, read
  back; then the guards and hooks. srm.cfg is now read as its known entries (HU Tool's, Lite's, valinet's) in any
  order and layout; anything else in it stops both removals and changes nothing. The HU Tool removal likewise keeps a
  plugin's line in srm.cfg. valinet's own slot hooks stay. Install and update print both lines. The two pairs of
  buttons sit on a second row. Tests in installer/test_hutool_unlock.py (56 checks: Lite's, valinet's, mixed with HU
  Tool in either order, both plugins, unknown entries, a missing guard, leftovers).
- Shorter German labels on the installer's second row (HU Tool pruefen / entfernen, SRM-Plugin pruefen / entfernen):
  the four buttons did not fit the window's width in German.
- GitHub build: runs only by hand for now (Actions > build > Run workflow), a push no longer builds or publishes. The
  push trigger and its paths filter stay in build.yml as a commented-out block: re-enable it once local.7z and the
  VM_ARCHIVE_URL and RES_7Z_PASSWORD secrets are set. docs/DEVELOPMENT.md says the same.
- Cluster and HUD: the speed limit sign and alert badge drawing is gone (its setting left the menu earlier today, and
  its only source, the Waze picture reader, went with the wired-only branch): nbt_cluster no longer reads
  decoder.speedlimit, its demo and the 6WA tune file have no sign or alert, and the emulator's nav_feed takes no speed
  sign lines. The cluster's output for the phone's guidance is byte for byte the same as before in all 8 layouts of
  test_cluster_stream_host. aa_service.h: an outdated comment from the SRM install is gone.
- Installer: Check SRM plugin files now lists every entry in srm.cfg by name, in its order (start-up plugins,
  environment entries such as an LD_PRELOAD with each library it loads and whether that file is there, any other
  element by its tag). Known ones are labelled HU Tool, Lite's old SRM install or valinet; everything else is marked
  UNKNOWN, and the check no longer says none found while srm.cfg holds unknown entries. It only reads; tests for an
  srm.cfg with only an unknown entry, a mixed one and an unreadable one.
- native_service: with no phone plugged in, it looks for one every 2 s instead of every second once nothing has been
  there for 10 s (each look runs the usb tool in a shell, for most of a drive without a phone). In the first 10 s it
  still looks every second, so a phone that comes back after a USB reset or a short unplug is found as before; a newly
  plugged phone is found up to 1 s later.
- CarPlay network: lwIP's TCP timer every 50 ms instead of 250, from valinet/nbt-aacp a121178 (ghreyy59): a lost
  segment goes out again after 0.3 s instead of 1.5 s (then 0.9, 2.1, 4.5, 9.3 s), so one lost packet over the cable
  no longer stalls CarPlay for 1.5 s. Only the lwipopts.h line is taken; the commit's resend counter for the log and
  its Wi-Fi test are not.
- Boot: the 1 s pause before nbt_cluster starts only follows when an old copy was running and had to be stopped (a
  restart of the service); at boot, when none runs, the cluster program starts 1 s sooner.
- Developer Options > Logging: new checkbox "Turn off all logs *" (logs-off in the package), from simex31's valinet PR
  205. From the next start every program's log goes to /dev/null (native_service keeps switch.log and query.log, which
  it reads), native.log, nbt-cluster.log, the plugin's logs (bcl-plugin.log, lum.log, nbt_keygen's and nbt_reset's
  output) and natp's audio shim log stop; no persistent logging and no gpu-watch. Logs off wins: "Enable persistent
  logging" is greyed out while it is ticked. boot.log stays (the installer reads the version) and starts over past
  2000 lines; the audio shim log starts over past 64 KB. Save diagnostic logs says when logging was off for that
  start. Host-tested (test_ram_logs_host), menu XML parses, not built with qcc or tried on a car.
- native_service: the plugin's log and boot.log are cut again when the RAM disk is more than half full. The rename
  made them bcl-plugin.log and bcl-boot.log, but the cap still looked only for names starting nbt-, so they could grow
  without a limit; now both prefixes, 2 MB each. Found while adding Turn off all logs; host test added.
- native_service: every log in RAM is capped at 256 KB, from simex31's valinet PR 205. Looked at every 5 s: a log past
  it keeps its first line (what wrote it), a line saying how much was cut, and its newest 64 KB from a line start, so
  the end of a fault stays. That covers the runtime directory's logs, nbt-cluster.log and bcl-plugin.log; the writers
  append, so they go on at the new end. A line written in the moment of the cut can be lost. The overall limit (when
  the RAM disk is half full) stays as the backstop, and the persistent logs folder is not cut. Host-tested
  (test_ram_logs_host).
- native_service: in RAM only the newest 3 session logs of each kind stay (carplay-, capture-, nbt_decoder-, decoder-,
  hwvideo-), from simex31's valinet PR 205. Before a session's log is opened, the oldest of its kind go by their last
  change; until now up to 20 of a kind stayed until the service ended, so a phone that failed over and over left one
  every few seconds. The persistent logs folder keeps its own. Save diagnostic logs still takes every session log
  there is in RAM. Two sessions that end in the same second can't be told apart by age. Host-tested
  (test_ram_logs_host).
- Audio write failures are logged the first 5 times in a row, then every 500th with the count (CarPlay's cp_audio and
  Android Auto's aa_media_out), from simex31's valinet PR 205. Until now one line every 20 ms while io-amp refused, up
  to about 10 MB an hour. When writes work again one line says after how many failures. The 20 ms wait after a failure
  is the same. Syntax-checked with host gcc and g++, not built with qcc or tried on a car.
- nbt_decoder: FFmpeg's own messages are errors only, the first 50 and then every 1000th with the count, and none with
  Turn off all logs, from simex31's valinet PR 205. Until now FFmpeg printed every decoding error of a broken stream,
  one a picture. FFmpeg's warnings no longer show at all. Syntax-checked with host gcc against FFmpeg's headers, not
  built with qcc or tried on a car.
- native_service: the 256 KB cap and the overall limit now work on the same files, as one design (simex31's PR 205 cap
  with ghreyy59's half-full limit as its backstop). The cap covers every nbt- and bcl- log in /fs/ram3 (also bcl-
  boot.log, nbt-keygen.log, nbt-reboot.log, the audio shim's), not only the cluster and plugin logs, and no longer
  cuts switch.log and query.log, which native_service reads to tell an Android phone. With every log at most 256 KB
  and 3 sessions of a kind, ours stay well under the overall limit, which now only cuts if a writer outruns the 5 s;
  both only shorten, so they never undo each other. Host-tested (test_ram_logs_host).
- Android Auto sound: the gain limiter's state comes to rest, and the writer keeps its pace with a slow mix, from
  valinet/nbt-aacp 07fe5fa (zikson). After Audio gain had been above 0 dB, the limiter's envelopes (and the crossover in
  silence above 0 dB) decayed into the double's subnormal range and stayed there, a microcode assist on x87 in every
  frame, and about 30 s later the main writer fell behind the phone for good: stutter. A state below 1e-20 is now 0
  (an envelope below 16000 does nothing, so the sound is byte for byte the same), and the next package is timed from
  GetBuffer, before the mix. Applied without changes. Host tests: test_aa_audio_host 18 of 18 (3 of them failed
  before), all others as before. Not built with qcc or tried on a car.
- This file gets a 2026-12-25 heading: the entries from the loader's strstr fix on are from that day.
- CarPlay sound: the gain limiter's state comes to rest, from valinet/nbt-aacp be971d1 (zikson). cp_audio.c has the
  same limiter as Android Auto and the same fault: about 29 s after Audio gain was above 0 dB its envelopes (and the
  crossover in silence above 0 dB, within half a second) sat in the double's subnormal range, so every frame cost a
  microcode assist on x87 (about 600 ns a frame instead of 20 in an x87 host build). A state below 1e-20 is now 0; the
  sound is sample for sample the same. Applied without changes; new host test test_audio_gain_host 11 of 11 (10 of
  them failed before), all others as before. Not built with qcc or tried on a car.
- CarPlay on a 12 Mbit/s (full-speed) USB link: every block now ends for the iPhone, from valinet/nbt-aacp 2ef4fac
  (ghreyy59). On such a link the packets are 64 bytes, not 512, and a block of whole packets with no short packet at
  the end never reached the iPhone: in valinet's discussion 228 that was the last answer of the pairing, and the iPhone
  closed the connection 10 s later. The NCM sender now pads on the link's own packet size (cp_ncm.c, told by
  nbt_carplay.c), and the USB multiplexor sends a frame of whole packets as two (cp_lockdown.c). Adapted: the
  nbt_carplay.c change goes into the wired-only start, and cp_usb.c takes 512 if a pipe ever reports a packet size of 0,
  so neither sender can divide by 0 (before, 512 was fixed). Host tests: the new test_mux_host passes (31 of the 64-byte
  and 3 of the 512-byte frames had no end on the old code), test_ncm_host (now on a 64-byte link) passes, built
  against lwIP 2.2.1 and Mbed TLS 3.6.7; all others as before. Not built with qcc or tried on a car.
- CarPlay sound: Siri and the navigation voice each get their own queue, from valinet/nbt-aacp cd7326c (ghreyy59).
  Stream 100's non-media sound (Siri, alerts) and stream 101 (the navigation's prompts) went into one queue, packet by
  packet, so Siri stuttered over an open navigation stream and stayed about 1.3 s late (valinet's discussion 235); both
  streams come over the cable too. Now "voice" is a queue of its own, added to the prompts in the mix and counted for
  the prompt output. Adapted: only the file's header comment conflicted (it describes the wired-only streams). Costs a
  second 3 s queue, about 576 KB more RAM in nbt_carplay. Host tests: test_audio_rate_host 38 of 38 (the Siri check
  failed on the old code), all others as before. Not built with qcc or tried on a car.
- CarPlay always has square corners, and the Developer Options row "Rounded corners in CarPlay" is gone (owner
  2026-12-25). It was off by default, so nothing changes unless it was ticked. carplay.rounded is now in Reset's list
  of old files, so Reset still deletes a leftover one. docs/CARPLAY.md updated. Menu XML parses; nbt_carplay's files
  syntax-checked with host gcc.
- Navigation: "Offer CarPlay / Android Auto data from vehicle's GPS *" shows the * (applies after a reboot) in its
  label, as the Developer Options rows do; boot.sh reads car-gps-on only at the start. The checkbox texts are English
  in the menu file, as all of them. Menu XML parses; not seen on a screen, so whether the longer label fits the row is
  not checked.
- README settings table checked against the code: Driver side's Automatic means left-hand drive for now (nothing reads
  the car's side yet); Always resume playback is off by default; during CarPlay TEL stays with iDrive while a phone is
  connected over Bluetooth; Dead reckoning is CarPlay only; with persistent logging off only lum.log (up to 32 KB) is
  kept on flash; new rows for Turn off all logs and Uninstall; the Rounded corners row is gone with the option.
- Reverse on a car without a camera: the picture no longer goes black for 1 s at every R. The plugin reads BMW's own
  coding (no camera, no rear view, no parking display: coding_row.hpp) and then writes /fs/ram3/bcl-no-reverse-view,
  which nbt_decoder looks at when reverse is engaged; not known means as before. The parking assistant still hides the
  picture. From valinet/nbt-aacp 983b103 and its fix fc1b5bb (ghreyy59): only the car's own coding counts, not a stack
  address or iDrive's zeros for an uncoded block. Host test test_coding_row_host; not built with qcc or tried on a
  car.
- Side view and night vision opened over CarPlay or Android Auto close again at their button or the speed's off, and
  iDrive goes back to our page. iDrive closes such a display only while it is the active application, and over our
  page it never made it that; the plugin now sets it as the display opens and gives the one from before back when it
  closes (iDrive's own state manager, lum_probe.hpp decodePage / typeField; not this software: left as it is, as
  before). From valinet/nbt-aacp 8b241e0 (ghreyy59, issue 230). Beside our own camera handling (cameraDisplayOpening
  still hides the picture first). Host test test_lum_probe_host; not built with qcc or tried on a car.
- Cluster, in a CarPlay call: turning the roller brings the call's list (Hang up) back, as a push already did; iDrive
  also got the turn and showed its own track list, now ours goes over it. From valinet/nbt-aacp 991de96 (ghreyy59;
  dontpannic88, discussion 40). Not built with qcc or tried on a car.
- Restart guard (owner 2026-12-25: "auto-disable after 3 reboots"), JayJay3071's guard from his nbt-android-auto boot.sh
  (GitHub #82), in bcl-boot.sh right after the disabled check, before the shim's link. A start of the head unit counts
  once a phone is there (/fs/ram3/bcl-state phone=1) and is forgotten when the head unit is still up 3 minutes later;
  after 3 such starts in a row that start goes without the service (iDrive and the plugin run as without a phone), the
  count starts again and the next start tries again. Nothing is switched off for good, as in JayJay's car-tested
  version: a door that only wakes the head unit for a moment (car 2026-12-10, aa_loader.c) must never turn
  BimmerConnect Lite off. It covers a restart soon after a phone starts its session (#82); a crash much later in a
  drive (more than 3 minutes after the phone) is not counted. Files: $P/boot.guard (the count), $P/boot.guard.log (one
  line per start without the service), /fs/ram3/bcl-guard (this start: ok / blocked; no .log, so the RAM log limits
  leave it alone). Save logs now takes boot.guard and boot.guard.log too. Host-tested with dash in a stand-in folder:
  three starts killed within 3 minutes of a phone block the fourth, a start that runs 3 minutes resets the count, a
  service restart in the same start is not counted again, a bad count reads as 0. Not tried on a car.
- The loader loads nothing while valinet's nbt-aacp is installed (owner 2026-12-25), also when it was installed after
  BimmerConnect Lite: until now only the install was refused next to it, and valinet's installer does not check for us,
  so iDrive loaded both plugins and their two nbt_decoders fought over window 1024 (docs/DECODER.md). aa_loader.c
  create(), right after the stick and disabled checks: with Plugins/NbtAndroidAuto/NbtAndroidAuto.manifest there (the
  file iDrive loads valinet's plugin by; also the old wired-only build's), nothing of ours is loaded and bcl-slot-info
  says running=disabled; valinet's runs alone. Uninstalling valinet's brings ours back at the next start. Not counted:
  valinet's leftover /var/opt/sys guard (its uninstall can leave it, and Lite would stay off for good) and valinet's
  SRM form (that would need srm.cfg read at every start). Loader import check passes (no new import); not built with
  qcc or tried on a car.
- The disable stick is looked for first (owner 2026-12-25): in aa_loader.c create() the stick check now comes before
  the boot service (aa_service_process), so a staged install or uninstall that would hang or crash iDrive's start can
  be stopped with the stick too; it then waits for the first start without the stick. The disabled file stays after
  the boot service, as before: an install or uninstall staged while BimmerConnect Lite is turned off must still run
  (the install removes "disabled"). Same in valinet's next before: the staged request ran first. Loader import check
  passes; not built with qcc or tried on a car.
- Two small guards (owner 2026-12-25). cp_usb.c: a USB out pipe that reports a packet size below 8 counts as 512 (was:
  only 0), so a broken device reporting 1 cannot make cp_lockdown.c's split of a frame of whole packets recurse for
  ever; no real bulk pipe is smaller than 8 (8 to 64 at full speed, 512 at high speed), so nothing changes for a real
  iPhone. aa_entry_plugin.cpp (valinet 8b241e0's side view and night vision fix): the open over our page sets the
  active application only when there is one to give back at the close (g_appBefore no longer -1); before, a first open
  seen while iDrive still reported a park display could later restore application -1. The assignment of g_appBefore
  moves one line up so a first open counts. In that case the display behaves as before the pick. Host tests:
  test_mux_host passes; the plugin's host syntax check gives the same QNX-only errors as before. Not built with qcc or
  tried on a car.
- native_service at boot reads the system log for "MARKER HMIReady" once a second instead of twice (owner 2026-12-25):
  each read starts a shell, sloginfo and grep and goes through the whole system log, in the busiest part of iDrive's
  boot (about 7 of the usual 14 reads saved, from the service's start at about 19 s to HMIReady at about 26 s). The loop
  keeps its 500 ms and the iPhone's look in it its 2 s (polls). Cost: HMIReady is seen up to 0.5 s later, so a phone
  plugged in at boot starts up to 0.5 s later (an iPhone's USB part already runs during the wait). Syntax-checked with
  host gcc; not built with qcc or tried on a car.
- Dead code and docs (owner 2026-12-25). aa_entry_plugin.cpp: the web page's park display button is gone from iDrive's
  activateMacroApplication hook (kPdcToggle /fs/ram3/bcl-pdc-toggle, fromWeb, g_pdcManual, the "suppressing C22
  close while web PDC is open" branch, web= in two log lines). Its writer went with the web server (077374b), so
  fromWeb was always false and g_pdcManual never true: what the hook does is unchanged, it only no longer tries to
  delete that file at every park display open and close. /fs/ram3/bcl-request stays (experiments/wal-overlay and
  hwvideo-bringup still read it). Docs: README no longer suggests "Limit supplied power" (gone since 50cadf8), names
  the checkbox "Hold BACK button to open BimmerConnect Lite" as the menu has it, and says that only the installer's
  two remove buttons change /var/opt/sys, after a yes; docs/FORK-CHANGES.md marks the rounded corners and 500 mA rows
  as removed; docs/CAR-SAFETY.md names the RAM files bcl-* (with the few nbt-* kept) and the log limit for both. The
  plugin's host syntax check gives the same QNX-only errors as before; not built with qcc or tried on a car.
- nbt_cluster writes its scene file only when asked (owner 2026-12-25): /fs/ram3/nbt-cluster-scene (the JSON of what
  went to the cluster) was built and written up to 10 times a second during guidance for the web page's Live view,
  which went with the web server (077374b). Now it is written only while /fs/ram3/nbt-cluster-scene.on exists; nothing
  in the car creates it, so in the car no JSON is built and nothing is written (one access() at most every 100 ms
  while the scene changes, instead of the JSON, the write and the rename). The emulator's scripted guidance
  (scripts/emulator/nav_feed.c, NBT_EMULATOR_FEED) creates the switch at its start, before its first step, and keeps
  working as before: the scene is still recorded all the time, so the first write after the switch shows everything
  drawn. Host tests (test_cluster_stream_host and the other cluster tests) pass; nav_feed.c syntax-checked with host
  gcc; not built with qcc, run in the emulator or tried on a car.

## 2026-12-26

- Cluster in a CarPlay call: iDrive's lists are asked for from device 2010 up (was 2020), as the HMI sits at 201E /
  201F in some cars, where a turn while it rang left iDrive's music list over Accept / Reject. From valinet/nbt-aacp
  e96f699 (ghreyy59).
- Android Auto on early NBT software (001_007_033): the phone is no longer refused because the AOAP programs to block
  aren't there at all (ENOENT counts like a blocked path). From valinet/nbt-aacp f9c662a (ghreyy59).
- Controller and cluster on early 2012/2013 units: the MOST server is asked for version 4.3 instead of 4.4, which
  early software doesn't have (a 4.3 client gets any 4.x server of the same major). From valinet/nbt-aacp b518eee
  (ghreyy59).
- Night mode stays when the ignition goes off: the car switches the headlights off with it, so the phone turned white
  at night with the driver still in the car. The phones now read /fs/ram3/bcl-night, which the plugin writes from the
  headlights but takes an off only after 2 s with the ignition on (nightPoll); nbt_cluster still reads the lights
  themselves (bcl-headlights). From valinet/nbt-aacp e062bb6 (ghreyy59).
- Save diagnostic logs: the processes overview also has the CPU time of every thread (pidin ttimes). From valinet/nbt-
  aacp 95d6b0d (ghreyy59).
- Less CPU: nbt_knob reads /fs/ram3 again only when its time stamp changed (or after 1 s), instead of 50 times a
  second, which kept the car's RAM disk driver at about 3 % CPU, with a phone or not. native_service rewrites bcl-
  state only when its text changed (else only its time), and the plugin writes the trip data in place, so neither
  changes /fs/ram3 every few hundred ms. From valinet/nbt-aacp 11e955f (ghreyy59). Not car-tested here.
- Trip data and lists go to the cluster's own MOST address: it is 0102 in some F25 / F26 (0101 is another device
  there), taken from the cluster's own E0/00 status messages; 0101 until one comes. From valinet/nbt-aacp 5ba7702
  (ghreyy59; found by T3GGS, discussion 287).
- Android Auto with the car's GPS: the car's heading is read with nbt_carplay's rules (0..255 counter-clockwise until
  another way of counting fits the way driven clearly better, the way driven itself when none fits; reverse from the
  plugin's bcl-vehicle) instead of taking the number as degrees, which was up to 105 degrees off. From valinet/nbt-
  aacp 4e5c001 (zikson, PR 291).
- The car's heading rules live in one file, aa_heading.h, for both CarPlay (cp_location.c includes it) and Android
  Auto; results unchanged over 224000 made-up drives (upstream's check). From valinet/nbt-aacp 16138d2 (zikson, PR
  291). Host test test_aa_heading_host (117 checks) passes.
- Cluster: nbt_cluster finds the 6WA layout and the HUD size by itself (five cases from the discussions, each
  simulated in test_cluster_stream_host); guidance-active is now on by itself on every plain 6WA, and the new package
  file guidance-active-off keeps it away. From valinet/nbt-aacp e6ebd24 and its docs c5f8a4c (logisk, PR 304). Not
  car-tested.
- Cluster: the 6WAs are told apart by their function list (an answer ending in C00..C07 means the colour layout, taken
  at once), the HUD's size only from the cluster itself, and a 6WB stays a 6WB unless cluster-6wa is set. From
  valinet/nbt-aacp 70fe923 and its docs be66fd4 (logisk, PR 304).
- Cluster: BMW's distance bar is drawn at the HUD's size too (without hud-6wa-05 it showed 0x16, with it the bar was
  gone), and the size found by itself is 0.66,58,45, which fits an F34, an F82 and two F32s; an empty hud-6wa-05 file
  stays 0.63,60,51. From valinet/nbt-aacp d8bf414 and its docs 6497f35 (logisk, PR 304).
- Cluster: a 6WA whose function list says plain keeps the plain layout after a few refusals, and the new package file
  cluster-f15-hud-off keeps the plain layout whatever the list says (cluster-f15-hud still wins over it). From
  valinet/nbt-aacp d121475 and its docs 4a91c97 (logisk, PR 304).
- Cluster: nbt_cluster uses the MOST address that answers (0102 in some F25 / F26, where 0101 refuses everything with
  no such block, which no longer counts as a refused layout) and keeps BMW's route signal. From valinet/nbt-aacp
  fd4daef and its docs 94cb047 (logisk, PR 304). Left out of PR 304: 6fff4b9, which moves the speed sign and alert
  this branch doesn't draw.
- native_service: when the state file didn't fit on a full RAM disk it is written again at the next report (it was
  never written again), and nbt_knob reads the flags again in full after its own changes (flagsChanged). The wireless
  part of the commit (cp_iap2) is left out. From valinet/nbt-aacp d0a9b9f (ghreyy59).
- Android Auto on a still screen keeps its picture, from valinet/nbt-aacp 1c2f0136 (Eduard Krajčír, PR 318). The phone
  sends no frames while nothing moves (TEL's phone list), and nbt_decoder hid its window 5 s after the last picture, so
  iDrive's empty page stayed (car log, F36, valinet discussion 316). aa_video_capture now writes CP_ALIVE once a second,
  as nbt_carplay does, while data keeps coming from the phone; a phone that is gone still loses its window after 8 s at
  most. Adapted: CP_ALIVE and the new alive_due() live in nbt_picture_stale.h as in valinet, and nbt_decoder_shared.h
  (Lite's home for CP_ALIVE since the speed sign reader went) includes it; nbt_sn_readback.h stays deleted. This entry
  also gives the file its 2026-12-26 heading, for these picks and the 15 before them. Host tests:
  test_picture_stale_host 11 of 11; aa_video_capture.cpp not compiled here (QNX headers). Not tried on a car.
- Android Auto's still-screen keep-alive only for the phone's last picture and only to nbt_decoder, from valinet/nbt-aacp
  fef3eee2 (Eduard Krajčír, the review of PR 318). Back from iDrive, or after dropped frames, the old picture could stay
  for as long as the phone kept sending data; the keep-alive now waits for its next frame (LiveQueue.current, live_away).
  With decoder.off the stock player reads the FIFO, and none is written there: native_service sets BCL_DECODER=1 in
  decoder mode (NBT_AA_DECODER in valinet, renamed as Lite's other variables). Host tests: test_picture_stale_host 11 of
  11; aa_video_capture.cpp and nbt_native_service.c not compiled here (QNX headers). Not tried on a car.
- Reject in the cluster's call list ends a CarPlay call, from valinet/nbt-aacp eb41e178 (ghreyy59, valinet discussion
  40). iAP2's EndCall (0x415c) takes the action as parameter 0 and the call's UUID as parameter 1; we sent them the other
  way round and the iPhone rang on. Clean pick. Host tests: the CarPlay host tests (run with all of them before the push);
  cp_iap2.c checked for syntax. Not tried on a car.
- The volume popup no longer leaves a hole in the trip box under it, from valinet/nbt-aacp 0d0f8957 (willytheazn). When
  the popup moved or went it wrote transparent pixels over its whole rectangle, its round corners too, so the trip box
  under it lost those parts until its next redraw, and the stability notice could end up under it. Now only its own
  pixels are laid on (vol_blit), the box's covered part is put back when it moves or goes (vol_wipe, vol_restore), and the
  notice is put on top again. Adapted: valinet's frame rate box is not on this branch (removed 2026-12-24), so its
  restore and its two test cases are left out; a stub libavutil/log.h added for the test (Lite's FFmpeg log calls, PR
  205). Host tests: new test_volume_host 26 of 26 with sanitizers. Not tried on a car.
- nbt_decoder: the volume popup's redraw under the stability notice uses vol_blit too, from valinet/nbt-aacp 058bdbee
  (willytheazn): the same loop, now in one place, no change in what is drawn. Clean pick. Host tests: test_volume_host
  26 of 26. Not tried on a car.
- Installer: "Format as FAT32" takes sticks over 32 GB (up to 2 TB) on Windows 11 24H2 and later (build 26100), with
  format.com, from valinet/nbt-aacp db10c557 (Rainer Tok). Before, any stick over 32 GB was refused; it still is on older
  Windows, and a format.com that refuses says to use a smaller stick or another formatter. Adapted: the volume label stays
  BCL. Which Windows build first formats FAT32 over 32 GB is valinet's claim, not checked here; where it is wrong the
  format fails with that message and nothing else changes. Tests: installer tests (run before the push). Not tried on
  Windows here.
- Installer: a cable pulled out during an action gives one message that says what to do (check the cable and the
  ignition, start the same action again), from valinet/nbt-aacp 1c98b0b0 (Nagaraaa). Before it showed "Error:
  TimeoutError:" or "SSH session not active" and a traceback on the command line, and a last command cut off counted as
  done, so uninstall said "removed" and "Save diagnostic logs" said "saved". A command that runs past its time limit
  now gives the same message. Clean pick; the reboot keeps its own channel and is not affected. Tests:
  test_installer_guard all passed (its new cut-cable cases too), test_hutool_unlock all passed.
- Installer: "Save diagnostic logs" removes personal data from the zip, from valinet/nbt-aacp d656bf7a (Nagaraaa; the
  idea and first rules from Kammelleon's 32909da). Street names, phone names and numbers, device addresses (the maker's
  first three bytes stay), the Wi-Fi name, positions, pairing ids and the VIN are replaced on the PC while saving, and
  privacy.txt in the zip lists the places; the head unit's files stay as they are, and text inside hex dumps is not
  found. Adapted: Lite's zip has no media.txt, so that part is left out and the test counts 5 places instead of 6; Lite's
  "logging was off" note stays. Tests: test_installer_guard all passed (its new scrub and zip cases too),
  test_hutool_unlock all passed.
- Android Auto's frame log is cut to the first 30 and every 300th on channels 0, 8 and 10 too, from valinet/nbt-aacp
  0934d10f (willytheazn, PR 183): those channels' frames filled native.log as the media channels' did. Clean pick (the
  session overlay, scripts/aa_session_overlay.py). Checked: the overlay and all ten patches/nbt-aad-*.patch still apply
  to NBT-AAD at the pinned 41975f2, as build_all.py does them; not compiled here (QNX). Not tried on a car.
- Cluster: a retrofitted 6WB in a car coded for a 6WA gets the arrows in the 6WA's areas by itself, from valinet/nbt-aacp
  3abc3332 (ghreyy59, valinet discussions 156 and 301). iDrive's navigation goes by the coding (KOMBI_AUFLOESUNG) and never
  asks the cluster: the plugin reads that value with the camera ones (reverseViewLocked is now codingLocked, still at
  most once a try and only until it is known) and writes /fs/ram3/bcl-kombi-6wa (nbt-aa-kombi-6wa in valinet); 12 s after
  the start nbt_cluster then works as with cluster-6wa, unless a head-up display answered or cluster-6wa / a forced type
  is set. Adapted: Lite's bcl- names. Host tests: the cluster host tests (run with all of them before the push); plugin
  syntax check against the stub headers. Not tried on a car.
- Developer Options > "Bypass AU/HK app speed-lock *", off by default, from valinet/nbt-aacp 8d411ed1 (Rainer Tok,
  valinet discussion 320). Australian and Hong Kong (and Taiwan) head units show a plugin's picture only in Park; ticked
  (the file speedlock-exempt) and after a restart, the plugin registers itself under the name SecurityMenu, which iDrive
  exempts from that lock (CSpecialAppsHelper::getPreventSpeedLock), and looks for its own ids under that name too.
  Nothing ticks it by itself, and "Reset" takes it off. Adapted: Lite's app name (BimmerConnectLite) and flag lists; the
  XML ids 4530 to 4532 were free here. valinet reports it driven in one Australian F15; not tried here. It is only for cars
  with that lock: elsewhere leave it off. Host tests: test_settings_host 38 of 38
  against BimmerConnectLite.xml; plugin syntax check: same 51 lines (QNX-only) as before.
- The speed-lock box is read once, when the plugin starts, from valinet/nbt-aacp 89ed1e4f (ghreyy59): the name the
  plugin took at that start (g_securityMenu) is the one it looks for later, so ticking the box while running no longer
  makes it look under a name it did not register. README's settings table gains the row. Adapted: valinet's other docs
  (SETTINGS.md, COMPATIBILITY.md) are not on this branch. Plugin syntax check: same 51 lines as before. Not tried on a
  car.
- From one camera display to the next (rear view, side view, rear view again) the way back to our page is kept, from
  valinet/nbt-aacp 45b4cad8 (ghreyy59; found by harryberlin, valinet discussion 230, F11). iDrive goes on naming the
  page before, so the side view over the rear view saved no return of its own, and the last close left iDrive's page.
  preserveParkReturn() now keeps the first saved return for any camera display while one counts as on, not only for the
  park display opened again. This is the side camera commit that does not touch the video stream; valinet's four that
  close and reopen the stream for the side cameras (037be7f9, a9333cdf, 178fab21, 2ae1536f) are not taken. Host tests:
  test_pdc_state_host 44 of 44, its two new cases too. Not tried on a car.
- Front side cameras over CarPlay or Android Auto stay on, from valinet/nbt-aacp 037be7f9 (ghreyy59; Selberg666;
  PCichowczyc worked out the close and reopen in an F11, valinet discussion 120). They went grey after about half a second
  while a phone was connected: with our video stream open beside theirs, even hidden, BMW's window server draws at 60 a
  second, reads the camera's frame number as standing still and gives the camera up. Now the plugin writes 100 into
  /fs/ram3/bcl-pdc when iDrive opens them, and nbt_decoder closes its stream, only once the window server says BMW's own
  stream is closed (closing beside it resets the head unit), in BMW's order (stream flush, buffers, stream, close); the
  next key frame after our page is back opens a new one, with CVideo+0x5c cleared after the second VideoOpen. decoder.bgvideo
  keeps the old behaviour. Adapted: PDC_SIDE in nbt_decoder_shared.h, Lite's bcl- names, the speed sign reader's parts left
  out. On the test branch bimmerconnect-lite-sidecam only. Host tests: test_volume_host (which compiles nbt_decoder.c)
  26 of 26; the plugin and the decoder's car paths not compiled here (QNX). Not tried in a car on this branch.
- The side cameras' gap is not missed, from valinet/nbt-aacp a9333cdf (ghreyy59; logisk, valinet discussion 120): the car's
  own PDCStatus in the same file cancelled the wait, and with no phone connected the decoder went back to sleep in open()
  and slept through the gap. Adapted: its reset of g_au_mark left out (the speed sign reader's mark, not on this branch).
  On the test branch only. Host tests: nbt_decoder.c compiles on the host through test_volume_host, 26 of 26. Not tried in
  a car on this branch.
- No black screen after a very short press of the side cameras, from valinet/nbt-aacp 178fab21 (ghreyy59; owner's F10 in
  valinet's notes, 26 December 2026: 18 s of black): the decoder had given its stream back, but the page was away too
  short for the phone's side to ask for a key frame. nbt_decoder now leaves /fs/ram3/bcl-native/decoder.key (nbt-aa-native
  in valinet) when it gives the stream back, and cp_screen and aa_video_capture ask for a key frame when they find it.
  valinet reports four presses in the F10 with this, not grey. On the test branch only. Host tests: test_volume_host 26
  of 26 (compiles nbt_decoder.c), cp_screen.c syntax checked; aa_video_capture.cpp not compiled here. Not tried in a car
  on this branch.
- Side cameras: no stream of ours is set up beside theirs, from valinet/nbt-aacp 2ae1536f (ghreyy59): a phone that
  connected while they were open, or its key frame just as they opened again, got one and they went grey. It now waits
  until they are closed and asks for a new key frame then. Clean pick. valinet's newest commit on this; not tried in any
  car yet. On the test branch only. Host tests: test_volume_host 26 of 26 (compiles nbt_decoder.c).

## 2026-12-27

- Cluster guide: a retrofitted 6WB needs two codings, from valinet/nbt-aacp 5f2184ab (logisk; Ayhan5818's F02, valinet
  discussion 301): HU_NBT 3000 KOMBI_AUFLOESUNG active in the head unit and KOMBI 3000 NAVI_NBT_ENABLE "NBT display" in the
  cluster, and no cluster-6wa file. Docs only (docs/CLUSTER-GUIDANCE.md), clean pick.
- Cluster guide: a retrofitted 6WB that answers for a head-up display without having one needs the file cluster-6wa,
  from valinet/nbt-aacp e1c5e532 (logisk; 5yjd48s9v2-commits' F11, valinet discussion 156, and Ayhan5818's car, 301). Docs
  only, clean pick after 5f2184ab (406c8dc2, next, makes that case automatic).
- Cluster: a retrofitted 6WB that answers for a head-up display without having one gets its arrows by itself too, from
  valinet/nbt-aacp 406c8dc2 (ghreyy59, valinet discussions 156 and 301). Such a cluster (KOMBI 3000 NAVI_NBT_ENABLE off)
  answers for the HUD's terminal 82/02 with the same size as for its own 82/00; a real HUD names another. With that, and
  /fs/ram3/bcl-kombi-6wa from the plugin, nbt_cluster switches to the 6WA areas as for a car without a HUD; a HUD set in
  hud.on is left alone. Clean pick. Host tests: test_cluster_detect_host 64 of 64, test_cluster_stream_host 287 of 287.
  Not tried in a car.
- The speed lock of Australian, Hong Kong and Taiwan head units leaves our app alone by itself, with nothing to set, from
  valinet/nbt-aacp f7df102d (ghreyy59; first done by Metsavend, valinet #321). While iDrive takes an app in, it asks BMW's
  CSpecialAppsHelper::getPreventSpeedLock whether to leave it out of the lock (yes only for BMW's own SecurityMenu); at the
  plugin's start speedLockHook() finds that helper and answers yes for BimmerConnectLite too (NbtAndroidAuto in valinet),
  and destroy() puts BMW's table back. It replaces the Developer Options box "Bypass AU/HK app speed-lock" of
  2026-12-26 (8d411ed1, 89ed1e4f): the box, its flag, its XML ids 4530-4532, the SecurityMenu name and the README row are
  gone, and "Reset" removes an old speedlock-exempt file. It now runs at every start on every car; where no such helper or
  object is found it only logs "speed lock: ... left alone". Hand-ported (Lite's names, flag list and XML). Host tests:
  test_settings_host 36 of 36; plugin syntax check unchanged apart from one more of the 32-bit vtable casts the file
  already has. valinet's own status: host only (the hour driven in an F15 was with the old box). Not tried in a car.
- Host test only: test_loc_feed_host no longer fails when the clock's milliseconds end in 444, from valinet/nbt-aacp
  505d577b (ghreyy59). Clean pick. Host tests: test_loc_feed_host passes (with all host tests before the push).
- Phone music on the normal playback method with 2013 NBT software (B13185A, B13322A), from valinet/nbt-aacp f564d09d
  (ghreyy59, valinet #348). Source f3's input input_multich_0 has 8 channels; BMW's 2014 software plays channels 0 / 1, the
  2013 software plays from channel 2 on, and we sent zeros there, so only Legacy (F6) had sound. Now aa_media_out and
  cp_audio fill 0 / 1 and 2 / 3 with the stereo mix and set the stereo, 44.1 kHz layout with the first write, as BMW's
  own player does. This changes the sound path on every car, 2014 and later too. Adapted: Lite's bcl- names, no web page
  copy of the sound in cp_audio; the AA-AUDIO-PLAN section it extends is not on this branch. Host tests:
  test_aa_audio_host 20 of 20, test_audio_rate_host 40 of 40. valinet's status: host, not heard in a 2013 car yet. Not
  tried in a car here.
- Side view and night vision: our page no longer comes up over the rear camera, from valinet/nbt-aacp ff7a88db (ghreyy59;
  harryberlin's F11, valinet discussion 230). When iDrive brought our page back itself after a camera display opened over
  its menu, the side view stayed iDrive's active application, and the car's second "side view off" closed it again once
  the rear camera was open, leaving our page in front of the camera for about 6 s. The plugin now marks every camera
  display as it opens (g_appMs), hands the active application back once our page is in front after it, and starts from
  iDrive's own "none" (0) in place of -1. Adapted: Lite keeps its check that iDrive's getter was found (b29433f). On the
  test branch only. Host: plugin syntax check unchanged; no host test covers this path. Not tried in a car.
- Side view and night vision: NAV, MEDIA, TEL and a long BACK work again after leaving them with MENU, from
  valinet/nbt-aacp 0b78c521 (ghreyy59; harryberlin's F11, valinet discussion 293). Neither display says it is over when
  the driver presses MENU, so every button was dropped until our page came up another way. A redirected button or a long
  BACK now ends the side view or night vision (g_sideOnly, buttonEndsCamera in pdc_state.hpp), never the rear camera's
  display. Clean pick after ff7a88db. On the test branch only. Host tests: test_pdc_state_host 46 of 46; plugin syntax
  check unchanged. Not tried in a car.
- The side camera work above (037be7f9, a9333cdf, 178fab21, 2ae1536f, ff7a88db, 0b78c521), until now on the test branch
  bimmerconnect-lite-sidecam only, is now on bimmerconnect-lite too (owner 2026-12-27: valinet ships all of it in its
  pre-releases 166 and 174). The build from before it stays as tag lite-pre-sidecam (463a5e5). Not tried in a car with
  Lite yet.

## 2026-12-29

- 17 fixes from valinet/nbt-aacp main: e71c8a5a, 1a19709d, d1770b79, 83d60b3c, 8d2f8902, 0133f0db, 585736d8, ec83d582,
  229b4766, 5525b776, d41e8f66, 8d2c9e88, edc7f70e, cbe8541b, c55dbf47, 32014d32 and 112328bd. Decoder: buffers kept
  until a late VideoStreamCreate is through; the car's stream stays at 60 fps with the 30 fps setting; side camera
  return about half a second sooner. 2012 software: focus after the parking display, one look for online entertainment.
  Roller and cluster left to iDrive during the car's calls; no overlay menu with another audio source; lane row on again
  at every draw; 6WA arrow at the HUD's size from the start; 6WB Vietnamese street names. CarPlay navigation voice no
  longer falls behind. PHONE button: no black blink, iDrive's telephone page off at once during a CarPlay call. A traffic
  announcement pauses the phone. Mbed TLS with the big GCM table. Adapted: Lite's bcl- names, no web copy of the cluster
  list. Host tests and the QNX build pass as before; not tried in a car.
- More from valinet/nbt-aacp main, ported by hand: CarPlay sound (be9de35b, 51a10c0e: the prompt output at the mix's
  rate, music copied instead of mixed when nothing else plays, the link's first playback state no pause; its Wi-Fi parts
  are left out), Android Auto's next turn waits for its distance (a44dbe3d with a362aa54), 6WA cluster (21db60d4,
  9bbe9b20, ae2bd61d, 680a26e0, c1dbe4c8), side cameras and MENU (8cc1e24e, cca17473, 4df72eea, 8d3cd746), USB reads
  16 bytes at a time (bfd26ac7; nv_copy is now src/carplay/nv_copy.h), and iDrive reads its rules again when another
  plug-in came first (the re-read of 6cc5944b). Host tests and the QNX build pass; not tried in a car.
- One volume bar in the phone's own style (1301bb99, 9e506add, d592d9fa, 0bb13c3b): Android Auto's look (light in the
  car's day) with Android Auto, a white pill that fills up with the percentage in it with CarPlay. The setting "Show
  volume changes" and its Regular and Disabled choices are gone. Host tests pass; not tried in a car.
- The page shown without a phone looks like iDrive's own (eed5bc03, f2142b0f, aa7d77a8, 8c54de12, ebaf4c92, f4693113,
  cd8b9759, and the rest of 6cc5944b): title and text where iDrive's lists have them, the clock stays, two short hints,
  pushing left goes to the Multimedia list, and the page is whole with a second plug-in in the car. Host tests and the
  QNX build pass; not tried in a car.
- The CarPlay / Android Auto entry is in Multimedia with 2012 software too, not at the end of Settings (b63d1b44).
  Host tests and the QNX build pass; not tried in a car.

## 2027-01-01

- No blank screen after iDrive's call page: showing our window again wakes the decoder's display thread (2752c98a).
- MODE on the steering wheel over our page changes the sound and stays on CarPlay or Android Auto (88d85882).
- BMW's own map sleeps while our page covers the screen, less CPU (7fad8fce).
- BMW's own map sleeps while our page covers the screen, less CPU (7fad8fce).
- Our page hangs under the main menu, not the Multimedia list; OPTION shows only our Settings (a678d338).
- 6WB cluster: line colours sent as a start too, roundabouts have their right colours (019f784c).
- Android Auto: music alone is copied instead of mixed, less CPU (0ee5a95c).
- Android Auto: the step to 44.1 kHz takes a block of frames at once, less CPU (2c8337b2).
- Android Auto: no mixing while nothing plays (1b401139).
- NAV, MEDIA and TEL over the rear camera, set to go to the phone, bring it up (13733815).
- The decoder takes only as many video surfaces as the video needs, 12 to 20 (7225d78c).
- The decoder does not wait for a surface that isn't there and adds more when the phone wants more references
  (4f1a7fff).
- 6WB cluster: the big arrow has the right colour after a change of driving mode (8407aed8).
- MODE to the radio with our list open in the cluster leaves the radio's list alone (d11c9740).
- MEDIA from our page leaves it through iDrive's list, so nothing of our page stays over it (b4385cf3).
- MEDIA: the picture comes back if our page stays in front after all (0ad648be).
- A first install cut off in its first start goes on again from the same stick (once), and our restart waits for the
  flash (1d6c02b1, 01e6d7f4).
- Two iPhones on the cable are two phones, each by its own USB serial number; a phone keeps its tick and entry when
  the serial number comes late or not at once (314afecd, 51e44d07, 8335a3a7).
- Android phone that BMW's own pre-boot USB handlers hold ("busy"): those handlers are ended and the switch retried,
  up to 3 times (ea3e2154).
- CarPlay guidance: a route starts with its first turn, no distance without an arrow before it (68b0248e).
- Android Auto: no "SEQUENCE JUMP" log line for every record with ChaCha20 (dca3b71b).
- Android Auto: the phone is offered ChaCha20 alone (less CPU than AES on this processor); a phone that refuses gets
  the usual ciphers, remembered per phone (1725a3fd).
- Android Auto's USB and accessory code is compiled with -O2, less CPU (834f2be3).
- Android Auto's sound code is compiled with -O2 and SSE2, less CPU (212477a5).
- Roller: a call ends on cars with sources that always stand, quick turns count their steps, iDrive's list no longer
  stays over ours (27c9796f).
- iDrive's popup closing is not taken as coming back to CarPlay: a radio picked with MODE stays on (31679f49).
- nbt_knob --trace only listens: it no longer stops CarPlay's music or presses keys a second time (d8845634).
- A call that ends leaves CarPlay in front; iDrive only comes back when the ring took you off it (c077b149).
- BACK out of a camera brings CarPlay back again (201f8538).
- CarPlay: a short BACK on its home screen no longer opens iDrive (f44ed1f7).
- A page opened after the rear camera stays, unless the driver left it by then (588d7d37).
- CarPlay: MENU goes to the Dashboard with one press and stays there (78ee884d).
- The first turn after MENU goes the way it was turned, no jumps of many steps back (4ec4dd9f).
- MENU: a next track or a call right after it no longer gets in its way (6da5c16c).
- Clusters that refuse transmission type 0 (F25 X3, F10 5.7 inch) get arrows and texts: type 4, texts in UTF-16, BMW's
  distance bar (7f44d959).
- Clusters on transmission type 4: the distance bar gets its scale, no empty frame (6819aaf4).
- Our street comes back when BMW's navigation wrote over it (7fadc289).
- 6WB cluster: one refusal no longer puts it on transmission type 4 (1f389b13).
- 6WB: the cluster is asked how big the top line's field is, instead of taking the F10's (ada293c5).
- Cluster: a letter and its combining accent go as one letter, "ć" is no longer "c?" (54c05dcb).
- 2012 software: the entry in Multimedia, our page back after parking without a camera, main menu at the start
  (fe3c8a10).
- 2012 software, parking display without a camera: iDrive stays when you chose it before (7b195629).
- Our page has the Multimedia icon again, not the one of the page before (1f0cd1d2).
- A USB phone that is there but not ticked: the status page says so and where to tick it (c5dd1586).
- Installer: says after an install that the restart switches to the new version's slot (dcc9c41a).
- Installer logs: no "not running yet" note for the version that runs, after an update stick was left in (20c60dbf).
- The iPhone's play queue as a song list in the cluster: turn or push the roller, push a song to play it (79f66123).
- Cluster: the track list closes 5 s after the last action; the song list keeps its 10 s (1ea281cf).
- Song list: the play queue is asked for again when it goes missing, e.g. another playlist or back from an audiobook
  (f8a12336).
- While CarPlay plays, iDrive draws no list of its own over ours in the cluster (163f14e6).
- Song list: up to 500 songs of the queue, 200 before (39448296).
- Song list: two quick pushes on the song playing start it over (060a1467).
- Song list: it is there from the first song of a new playlist on (e68c52f6).
- The check against iDrive's second cluster list skips address copies and gives up after three tries where it isn't
  found (a745d049).
- The track list no longer shows the old song's title right after a skip (54fb6e73).
- The closed track list gets each new title, so it opens with the song playing (91b81463).
- The closed track list's title is not sent during a call on the car's telephone (6b4becf8).
- Basic (low) cluster: the line format for the roller's lists (50f53ece).
- Basic (low) cluster (KOMBI low): the roller's lists show as one line on it (f1775761).
- Basic cluster: the trip data's answers keep the normal cluster lists; room for the extra message route (2354905d).
- Basic cluster: a cluster answering at 0102 is a normal 6WA/6WB, not a basic one (a5a1555b).
- Basic cluster: the line gets an icon by the list's kind (dfcd9180).
- Basic cluster: the line holds at most 25 characters (95ad0fa9).
- Basic cluster: after next / previous the line goes back to the title (1664ddea).
- Basic cluster: a skip while paused no longer ends the skip early (a7d91596).
- MODE back to CarPlay / Android Auto: one line in the cluster names it for 3 s, as iDrive sends none of its own
  (d0004f5a).
- The CarPlay cluster line goes away when MODE moves on and iDrive sends no list (1cb49156).
- The CarPlay cluster line comes at once when MODE is back on it (ad47da27).
- Settings > Navigation: how loud the music stays during a navigation prompt, 0-100 % (default 25 %) (e64d7d84).
- MENU can open the phone's home screen (Settings > Interaction > Forward controller buttons, off by default)
  (09dba462).
- Settings cleanup: every option once. All button options are in one list (Interaction > Controller and steering wheel
  buttons), the prompt settings are under Sound, the overlay is one push less, its side and Android Auto DPI are under
  Display; "Phone button shows Favourites first" is gone (1a51add1).
- Basic cluster (KOMBI low): the track title line is not refreshed with the full cluster's list messages, and after a
  key the line is drawn again once, as upstream does (valinet ad47da27).

## 2027-01-02

- Removed the trip / vehicle overlay: the box nbt_decoder drew over the picture (with its short-term average speed),
  Settings > Display "Overlay" and "Show overlay on the left side", the cluster's overlay menu on a long push of the
  roller, nbt_knob's trip computer polling and the plugin's trip data file. It had nothing to do with CarPlay or Android
  Auto. The volume popup and the stability notice stay, and a long push still switches between recent calls and
  favourites while one of them is up. nbt_knob still learns the cluster's address from its FBlock E0/00 status.
  "Reset values" removes the old setting files. Host test of the volume popup updated (164 checks pass on Windows, without sanitizers);
  test_overlay_menu_source_host.cpp is now test_list_source_host.cpp. Not tried in a car.
- Installer (valinet 4c56f296 and its port detection): an empty port or user is found, the first of ports 22, 31 and
  8000 that answers, `admin` on a found port 8000, otherwise `root`. New host test
  `installer/test_installer_ssh_user.py`.
- Installer: "Save diagnostic logs" takes native_service's switch.log (valinet e9e3727c).
- Installer for Windows: a folder with the .exe and its files, in a ZIP, instead of one .exe, which virus scanners may
  take for malware (valinet f623ed30, e49ccb40).
- Installer redesign, ported from valinet's (3a3370f7, 544576fc's look superseded by 4d67a4be, 610a9c4a, 25e97286,
  ad843045, 8cf6a181, 100907c3): USB stick comes first, found when plugged in, formatted only after a question when it
  isn't FAT32 (a stick without a file system shows no "0 GB" any more, and Browse also asks before formatting). The
  Method dropdown is gone: **USB stick** / **Network cable (SSH)** buttons switch the window, and a single **Advanced**
  checkbox shows the slot, and for SSH the host address, the port and the user. The window shows whether the car
  answers on the ENET cable, by itself; after an SSH install or uninstall it offers the restart. A status line says
  what was done and what comes next, with every step under a **Show log** checkbox instead of an always-open box. `perform()`
  now carries out the action for the window and the command line alike (`--cli reboot --method usb` also works from the
  terminal). **Not ported:** valinet's SSH open/close over ENET (3ebfc81b, 610a9c4a's ssh module) — a separate feature,
  left for later; without it, the window shows only whether the car is reachable (by its gateway, or by an SSH port
  answering when the gateway itself stays silent), not whether SSH is open or closed, and the password is still typed
  in by hand. HU Tool's unlock and SRM plugin check/remove (Lite-specific, not upstream) keep their own buttons, shown
  for the network way, with the same two-step "ask, then remove after a yes" flow as before. Host test
  `test_installer_ssh_user.py` and the hutool/SRM tests still pass; the window was smoke-tested on this PC (no real
  car or USB stick), not in a car. Not tried: the gateway-silent SSH fallback and the reboot-after-install prompt
  against a real head unit.
- Installer redesign: a second-opinion review of that port found and fixed a few more things: the "Car" status polling
  could, in a narrow window, show a stale SSH-reachable result after switching to USB mode or changing the NBT's IP
  address by hand; choosing `--method usb` with an SSH-only action (`hutool-check`, `srm-check`, ...) now fails with a
  clear "enter the password first" message instead of a confusing SSH-login error; the "Please wait" status no longer
  gets stuck after HU Tool/SRM's ask-then-remove flow finds nothing to remove, after the user says no to the removal
  question, or if the head unit's state changes between the question and the removal. Two new host tests cover the
  `--method usb` rejection and the IP-address case. Not a functional change to any install/uninstall/reboot path.
- A batch of small fixes from the gap left since the fork, all picked from valinet's current main: the first picture
  can be closed too without a crash (e845fcd2); with Resume playback off, the iPhone no longer grabs the sound by
  itself on every connection, which used to cut off the radio — it now takes it only once the driver starts something
  on the phone (91992512); a NAV or PHONE screen with the ignition off gets its picture back instead of staying blank,
  `KeyWatch`/`Checker`'s leave-key check factored into `leaveKey()` and `stillInFront()` (b0e9e7a5); a call ending no
  longer stays "active" just because of connections that were already in the source table before the call started
  (samcastello-png's F11: 014, 08d, 013, 120 are always there); only a connection new since before the call now holds
  it open, `nbt_knob.cpp`'s `onSource()` (ba7d80a2, its wireless/Bluetooth AAW part out of scope here); two boundary
  tests for the navigation-prompt duck at 0% and 100%, AA and CarPlay sides (5e6aa287);
  `aps show -v` (BMW's own CPU budgets) added next to `pidin ttimes` in the saved diagnostic logs' overview.txt
  (aee325c9). Evaluated and **not ported**, with reasons: two Bluetooth log-persistence commits (308acd47, 94fa753f)
  touch `nbt_btlink`/`aa_bt.c`, which don't exist in this wired-only branch; the CarPlay Annex B in-place-convert
  optimization (4ac256cd) is already done here, independently, as 083ef1b1 and cd740c12; the cluster colour-HUD
  sign/alert badge fix (6fff4b96) is speed-sign-reader code, already removed whole by 6bbc7c53; an OPTION-page revert
  (9d1e2d4d) is superseded by the later upstream rewrite already ported as 6f554903; a "play queue in the cluster"
  commit (3e3d2b7f) duplicates a feature already ported as 9c821e24/7b2288cd; switching the installer off PyInstaller
  (128e240f) was itself reverted by valinet a day later (e49ccb40); the remote web login fix (f5c25ef0) has no remote
  feature here to fix; and the BMW media-table diagnostic added to the saved logs (d1a7fe1a) is left out, same as
  d656bf7a's media.txt redaction earlier on this branch — this branch's zip still has no media.txt. Host tests:
  `test_list_source_host.cpp` adapted for the call-end fix, `test_aa_audio_host.cpp` and `test_audio_rate_host.c` gain
  the duck boundary checks, `installer/test_installer_guard.py` gains `aps`'s guard cases; all pass, along with the
  rest of the installer and `src/` host test suite, and `scripts/build_all.py`'s QNX build shows no new warnings.
  Nothing here is tried against a real head unit.
- Installer redesign: a second, independent review of 7f790917 found the "Car" status window's race fix had moved
  `check_number`'s increment before the early return for a busy/USB/quiet-window cable, instead of after it as
  upstream has it; every 2 s poll then invalidated any probe already in flight, so once a probe (the gateway wait,
  or an SSH port check after it) ran longer than the 2 s poll interval, its result was always discarded and the
  status stuck on "Checking ...". Restored upstream's order. Also widened `car_status()`'s `except OSError` to
  `except (OSError, ValueError)`, since a malformed address (e.g. a typo'd IP) can raise `UnicodeError` from the
  socket/IDNA code, which is a `ValueError` subclass, and left the same "Checking ..." stuck for the same reason.
  No automated test for `check_car()`/`look()` themselves (they're closures inside `run_gui()`, untested here as
  `run_gui()` always has been); verified by reading the upstream diff and by running `run_gui()` with `car_status`
  stubbed to a slow probe, before and after.
