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
