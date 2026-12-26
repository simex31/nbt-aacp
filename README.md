# BimmerConnect Lite

Wired CarPlay and Android Auto for the original BMW NBT (iDrive 4, F-series, 2013–2016). Plug the phone into the car's
USB port and it shows up on the iDrive screen, with sound through the car's speakers and the iDrive controller to drive
it.

<img src="docs/images/carplay-on-nbt.jpg" width="700" alt="CarPlay on the BMW NBT screen">

## The idea

The NBT is a 2013 head unit with a slow Atom processor and very little spare memory, and every extra program running
next to iDrive is one more thing that can crash it or slow it down. BimmerConnect Lite takes the full project
([valinet/nbt-aacp](https://github.com/valinet/nbt-aacp), itself built on
[JayJay3071/nbt-android-auto](https://github.com/JayJay3071/nbt-android-auto)) and keeps only what a wired phone needs:

- **USB only.** No wireless CarPlay or Android Auto, no Wi-Fi stick or Wi-Fi module drivers, no bridge board, no
  Bluetooth hand-off for wireless.
- **Fewer programs.** No web server, no SSH server of its own (the NBT's own SSH is enough to install), no old Cinemo
  picture path, no Waze or speed sign readers, no test tools in the package.
- **Coded install only.** iDrive loads it as a normal plugin with REMOTE_HMI and TERMINAL_UI coded. There is no SRM
  install that patches iDrive in memory to run without them. Install, update and uninstall write nothing to
  `/var/opt/sys`; only the installer's two remove buttons (HU Tool's USB SSH unlock, an old SRM install) change it, after a yes.
- **Smaller and lighter.** The programs ship without symbol tables, CarPlay frames are converted and decrypted in place
  instead of copied, and diagnostics only run when you turn on persistent logging.
- **Same experience on the cable.** The phone sees the same car as before: CarPlay's identification and sound are byte
  for byte what the full build sends over USB, and paired iPhones don't have to pair again.

Every change against valinet's `next` has a dated line in [CHANGELOG-wired.md](CHANGELOG-wired.md).

## Features

| | |
|---|---|
| **Phones** | Any Android phone (Android Auto) and any iPhone (CarPlay), over USB |
| **Picture** | Full screen, up to 60 fps, decoded by the NBT's video chip |
| **iDrive controller** | Controls the phone. Hold <kbd>BACK</kbd> to switch to it, <kbd>MENU</kbd> to go back to iDrive |
| **Steering wheel** | Skip and pause tracks; hold the voice button for Siri or Google Assistant |
| **Instrument cluster** | Turn arrows, distance and street from Apple Maps or Google Maps, in the 6WA and 6WB clusters and on some head-up displays ([docs/CLUSTER-GUIDANCE.md](docs/CLUSTER-GUIDANCE.md)) |
| **Sound** | Music, navigation and calls through the car's speakers. CarPlay music reaches the amplifier unchanged |
| **Calls** | CarPlay calls go through the car's own call audio; a call pauses the music and resumes it afterwards |
| **Night mode** | Dark maps with the headlights on |
| **Reversing** | Steps aside for the camera and parking view |
| **Reconnecting** | Comes back by itself after unplugging the phone or restarting the car |

## Install

> [!CAUTION]
> Only for the original NBT (iDrive 4). **Not** for CIC (iDrive 3), NBT Evo (iDrive 5 and 6) or EntryNav.
>
> **Check your unit:** <kbd>MENU</kbd> → Navigation → <kbd>OPTION</kbd> → scroll to the bottom → **Navigation system
> version**. The map name has to contain **NEXT** (for example `Road Map EUROPE EAST NEXT 2025`). In coding tools the
> unit shows up as **HU_NBT**.

> [!WARNING]
> Experimental software that modifies the head unit. It may cause an inoperable head unit, unexpected restarts or loss
> of other functions. Read the [disclaimer](#disclaimer-and-limitation-of-liability) first.

**You need:**

- An original NBT with **REMOTE_HMI** and **TERMINAL_UI** turned on in the HU_NBT coding (E-Sys or any coding tool).
- **SSH root access** to the NBT, unlocked once (for example with FeatureInstaller and a feature code, or through the
  debug serial port: [docs/SSH-ACCESS-SERIAL.md](docs/SSH-ACCESS-SERIAL.md)).
- A laptop with an **ENET cable** to the OBD port. The NBT is normally at `169.254.199.99`, SSH on port `22` (port `31`
  if you unlocked it with HU Tool).
- A good USB **data** cable, straight into the NBT's own USB port.

**Steps:**

1. Get the installer from [Releases](../../releases) (the `.exe` on Windows, the `-python.zip` elsewhere:
   [how to run it](installer/README.md#without-the-app-windows-macos-linux)), or build it yourself (see
   [Building](#building)).
2. Connect the laptop, turn the ignition on, and make sure the battery is well charged.
3. Run the installer: enter the NBT's root password, leave the rest as it is, and click **Install / Update**. It's done
   when the last line says **Done. Now restart iDrive …**. If it stops while copying, click **Install / Update** again;
   it carries on where it stopped.
4. Click **Reboot head unit**. On the first start a new version checks itself for **2 minutes**, with a red box
   counting down at the bottom of the screen. Don't switch off or reboot until it turns green: a version that crashes
   during the check is never started again, so the unit can't get stuck in a boot loop.
5. Plug in the phone, hold <kbd>BACK</kbd>, press <kbd>OPTION</kbd> → **Settings** → **Connections** → **Wired (uses
   USB)** and tick your phone. Without the tick the phone stays with iDrive.
6. Wait for the phone's screen. The first connection can take up to **3 minutes** (the NBT makes its keys once, and an
   iPhone asks you to **Trust** the car). After that it usually connects in 10–30 seconds.

**Updating:** run the new installer the same way; your settings stay. **Removing:** click **Uninstall**, then restart
the head unit.

**Turning it off:** a USB stick with an empty file `disable_bimmerconnectlite.txt` at its root: while it is plugged
in, BimmerConnect Lite starts nothing and iDrive runs as if it were not installed. Restart the head unit with the stick
in to use it, and take it out to turn BimmerConnect Lite on again.

**valinet's nbt-aacp:** only one of the two can be on the head unit. BimmerConnect Lite's installer refuses while
valinet's (or the older wired-only build) is installed. valinet's installer does not check for BimmerConnect Lite, so
uninstall BimmerConnect Lite first before you install valinet's.

**Safety net:** a new version proves itself during its first 2 minutes after the reboot. If iDrive or the head unit
crashes in that time, that version is not started again, and the other slot or plain iDrive runs instead.

## Usage

Open it from <kbd>MENU</kbd> → **Multimedia** → **BimmerConnect Lite** (the row takes the place of BMW's Online Entertainment row), or hold <kbd>BACK</kbd> on any iDrive
screen. It also opens by itself the first time a phone connects after the car starts.

| Button | On an iDrive screen | While BimmerConnect Lite is open |
|---|---|---|
| <kbd>BACK</kbd>, hold | Opens BimmerConnect Lite | Goes back to the iDrive screen you came from |
| <kbd>BACK</kbd>, short press | Back, as usual | Back inside the phone |
| <kbd>MENU</kbd>, <kbd>MEDIA</kbd>, <kbd>COM</kbd>, <kbd>NAV</kbd> | As usual | Go to that iDrive screen; the phone keeps running |
| <kbd>OPTION</kbd> | As usual | Opens the option panel with **Settings** |
| Controller: turn, tilt, push | As usual | Moves around the phone's screen |

### Settings

Open BimmerConnect Lite, press <kbd>OPTION</kbd> and choose **Settings**. Options marked **\*** take effect after a
reboot (**System** > **Reboot**).

| Option | What it does | Default |
|---|---|---|
| Connections > Wired (uses USB) | A tick for each phone to use. **Manage USB devices** forgets phones. | |
| Connections > Bring session to front | When it opens by itself: Never, Only at startup or Always. | Only at startup |
| Connections > Keep phone connected \* | Automatic: CarPlay calls go through CarPlay. Always: calls stay on the car's Bluetooth. | Automatic |

<details>
<summary><b>Show all other options</b></summary>

**Display**

| Option | What it does | Default |
|---|---|---|
| Layout | Full screen, Split screen (a narrower picture that leaves room for iDrive's split screen) or MINI (leaves the round display's edges free). From the next connection. | Full screen |
| Driver side | Which side the CarPlay dock and the Android Auto bar sit on. Automatic means left-hand drive for now, as the car's own side isn't read yet. From the next connection. | Automatic |
| Suggested Appearance | Light or dark maps. Automatic follows the headlights. | Automatic |
| Overlay | A box with trip data, vehicle data or both over the picture; **Show overlay on the left side**. | None |

**Sound**

| Option | What it does | Default |
|---|---|---|
| Listen to CarPlay / Android Auto | Switches the car's sound to the phone and starts playing. Greyed out without a phone. | – |
| Audio gain | Makes the phone's music and navigation louder or quieter than other sources, −24 to +24 dB. You hear it as you turn the controller. Calls aren't affected. | 0 dB |
| Show volume changes | How the volume shows on the picture when you change it: Regular (the car's own bar), Compact (a small bar at the top) or Disabled. | Regular |
| Playback method \* | Which of the car's sources plays the phone's sound: Automatic (F3, Online Entertainment) or Legacy (F6). Try Legacy only if CarPlay / Android Auto plays no music in your car (see [Troubleshooting](#troubleshooting)). | Automatic |
| Resume playback when session starts | When the phone connects, the car switches to its sound and starts playing. | On |
| Always resume playback when displaying the image | If the phone was playing when you went to iDrive, coming back switches the sound back to the phone and carries on. | Off |
| Restore audio source when session ends | When the phone disconnects, the car goes back to the source you had before (radio, Bluetooth, …). | On |
| Mute audio when announcing navigation | Off: the music gets quieter during a navigation prompt. On: the music is muted. | Off |

**Interaction**

| Option | What it does | Default |
|---|---|---|
| Hold BACK button to open BimmerConnect Lite | Holding <kbd>BACK</kbd> on any iDrive screen opens it. Off: <kbd>BACK</kbd> works only as in normal iDrive. | On |
| Hold steering wheel voice button for Siri / Gemini | Off: it stays BMW voice control. | On |
| Use controller touchpad in CarPlay / Android Auto | For a controller with a touch surface on top: swipe up or down to turn, left or right to tilt, double tap to push. | Off |
| Forward controller buttons when a session is running | <kbd>MEDIA</kbd>, <kbd>TEL</kbd>, <kbd>NAV</kbd> and a long press of the controller open the phone's music, phone, navigation app or home screen instead of iDrive's. During CarPlay, <kbd>TEL</kbd> stays with iDrive while a phone is connected to iDrive over Bluetooth. | None |
| BMW app should | What the car icon in CarPlay / Android Auto does: Send BACK, Send MENU, Shortcut 8 or Do nothing. | Send BACK |

**Navigation**

| Option | What it does | Default |
|---|---|---|
| Show directions in cluster / HUD | Turn arrows, distance and street from the phone's navigation in the instrument cluster and the head-up display ([docs/CLUSTER-GUIDANCE.md](docs/CLUSTER-GUIDANCE.md)). | On |
| Mute audio when announcing navigation | The same option as in Sound. | Off |
| Offer CarPlay / Android Auto data from vehicle's GPS \* | The phone's maps take the car's position instead of the phone's GPS. CarPlay also gets the car's speed and, where the car gives wheel and yaw data, a position in tunnels ([details](docs/CARPLAY.md#the-cars-gps)). | Off |
| Dead reckoning | CarPlay only: what was learned of your car's wheels and turns for tunnels, where there is no GPS. **Reset dead reckoning learning** starts again. Greyed out without the option above. | |

**System**

| Option | What it does | Default |
|---|---|---|
| Developer Options > Logging > Enable persistent logging \* | Keeps the logs after a restart, for bug reports (up to 20 MB). On this branch it also starts the graphics hang recorder and the state copies. With it off, only a small log of the last iDrive screens (lum.log, up to 32 KB) is kept on flash. | Off |
| Developer Options > Logging > Turn off all logs \* | No logs at all, in RAM or on flash, except the two the service reads to tell an Android phone and the start log the installer reads the version from. Wins over persistent logging, which is greyed out while it is ticked. | Off |
| Developer Options > Decode picture in software \* | Decodes the picture with the NBT's processor instead of its video chip. | Off |
| Developer Options > Limit display rate to 30 FPS \* | Asks the phone for 30 frames per second instead of up to 60. | Off |
| Developer Options > Android Auto DPI | Size of Android Auto's text and icons, 100 to 200. Changing it reconnects the phone. | 150 |
| Developer Options > Phone button shows Favourites first | The steering wheel's <kbd>PHONE</kbd> button shows the iPhone's favourites first in the instrument cluster. Greyed out with Keep phone connected: Always. | Off |
| Developer Options > Bypass AU/HK app speed-lock \* | Australian and Hong Kong cars: the picture also shows outside Park. Only for cars with that lock. | Off |
| Reset | Puts every option back to its default (asks first). Phones have to be ticked again. | |
| Reboot | Restarts the NBT (asks first). | |
| About | The version in each slot, and a button to reboot into the other one. | |
| Uninstall | Removes BimmerConnect Lite (asks first) and reboots; the boot service takes it off at the next start. | |

</details>

## Troubleshooting

- **No BimmerConnect Lite in Multimedia, and holding <kbd>BACK</kbd> does nothing.** Check that REMOTE_HMI and
  TERMINAL_UI are coded, that you restarted the head unit after installing, and that the 2-minute check wasn't cut
  short. If it still doesn't show, run **Install / Update** again.
- **It's in Multimedia, but holding <kbd>BACK</kbd> does nothing.** Tick **Hold BACK button to open BimmerConnect
  Lite** in Settings > Interaction.
- **The phone is plugged in, but nothing starts.** Tick it in Settings > Connections > Wired (uses USB).
- **CarPlay keeps connecting and disconnecting, or the Trust prompt disappears.** Almost always the cable, a dirty port
  or not enough power. Use a good data cable straight into the NBT's port, without adapters.
- **No turn arrows in the cluster.** Apple Maps and Google Maps send them; Waze doesn't. Check Navigation > **Show
  directions in cluster / HUD**. `/fs/ram3/nbt-cluster.log` says which cluster was found (`[cluster] detected …`);
  cluster and head-up display options are in [docs/CLUSTER-GUIDANCE.md](docs/CLUSTER-GUIDANCE.md).
- **No music, but calls and navigation prompts work.** Set Sound > **Playback method** to Legacy and reboot.
- **It doesn't come back after reversing.** Hold <kbd>BACK</kbd> to open it again.

### Installer messages

<details>
<summary><b>Show all messages</b></summary>

When the installer stops with a line starting with **Error:**, nothing breaks: the version you already had keeps
running and the half-copied one is never started. Fix what the table says and click **Install / Update** again.

| Message | What it means | What to do |
|---|---|---|
| `No connection to …` | The laptop can't reach the NBT at that address. | Check the ENET cable and that the ignition is on. If the address is right, try again: after a restart the NBT sometimes uses another `169.254.x.x` address for a while. |
| `Login failed` | The NBT answered but didn't accept the user or password. | Check the root password. If you never unlocked SSH on this unit, do that first (see [Install](#install)). |
| `This is not a QNX head unit` | Something answered at that address, but it isn't a head unit. | Check the IP address. |
| `Unsupported head unit: … not found` | It's a head unit, but parts of the original NBT software are missing. | This isn't an original NBT (for example an NBT Evo), so it can't be installed. |
| `The HMI data directory is read-only` | The folder the installer writes to can't be written right now. | Restart the head unit and try again. If it stays, send a bug report. |
| `warning DSI library` or `warning DisplayManager` | A part that the controller or the picture uses wasn't found. The install carries on. | Nothing yet. If the controller or the picture doesn't work afterwards, send a bug report. |
| `valinet's nbt-aacp (or the old wired-only build) is on this head unit` | The other build is installed. Both would start at boot and fight over the phone, the controller and the picture. Nothing was written. | Uninstall it with its own installer, restart the head unit, then install BimmerConnect Lite. |
| `warning another Android Auto solution (NbtAad) is installed` | Another Android Auto add-on is already on the unit. | Don't use both at once. |
| `Payload missing` | The installer can't find its own files. | Unzip the whole download again. For the Python version, keep the `payload` folder next to the script. |
| `Payload damaged` | A file in the download doesn't match its checksum. | Download the installer again. |
| `The package is from before the slots` | An old package. | Download the current release. |
| `Read-back mismatch` | A copied file read back from the NBT doesn't match what was sent. | Click **Install / Update** again. It carries on where it stopped and skips the files that are already fine. |
| `Command failed` | A command on the NBT returned an error. | Click **Install / Update** again. |
| `Timeout` | A command on the NBT didn't finish within 2 minutes. | Click **Install / Update** again. |
| `Refused, nothing of it sent to the head unit` | The installer's own safety check stopped a command that would have touched something outside its two folders. Nothing was sent. | Send a bug report; trying again won't help. |
| `paramiko is missing` | Python version only: a library it needs isn't installed. | Run `pip3 install "paramiko>=3.4,<4"`. |
| `only offers ssh-rsa host keys` | Python version only: paramiko 4 can't talk to the NBT's older SSH keys. | Run `pip3 install "paramiko>=3.4,<4"`. |

If the same error keeps coming back, click **Save diagnostic logs** and attach the zip to a
[issue](../../issues).

</details>

## Reporting problems

Click **Save diagnostic logs** in the installer and attach the zip to an [issue](../../issues), with your car, NBT
version and phone. For logs that survive a restart, turn on Settings > System > Developer Options > Logging > **Enable
persistent logging** first.

## Building

Everything builds with one command and the QNX SDP 6.5.0 toolchain:

```
python scripts/build_all.py
```

Add `--install` to put it on the car and reboot the head unit. More in [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md),
[docs/WORKFLOW.md](docs/WORKFLOW.md) and [src/README.md](src/README.md) (which program comes from which files).

**Documentation:** [docs/CARPLAY.md](docs/CARPLAY.md) (wired CarPlay: USB, iAP2, AirPlay) ·
[docs/DECODER.md](docs/DECODER.md) (picture and hardware decoding) ·
[docs/CLUSTER-GUIDANCE.md](docs/CLUSTER-GUIDANCE.md) and [docs/CLUSTER-LISTS.md](docs/CLUSTER-LISTS.md) (instrument
cluster and head-up display) · [docs/FORK-CHANGES.md](docs/FORK-CHANGES.md) (controller, steering wheel, audio
sources) · [CHANGELOG-wired.md](CHANGELOG-wired.md) (this branch) · [CHANGELOG.md](CHANGELOG.md) (upstream releases).

## Credits and license

BimmerConnect Lite is maintained by [simex31](https://github.com/simex31). It stands entirely on other people's work:

- **JayJay3071**, for the original project that started it all:
  [JayJay3071/nbt-android-auto](https://github.com/JayJay3071/nbt-android-auto).
- **valinet**, for [nbt-aacp](https://github.com/valinet/nbt-aacp): CarPlay, the picture decoder, the iDrive page and
  most of what this build runs.
- **nanaisu**, for the Android Auto protocol core and parts of the controller code: NBT-AAD
  ([Sq00ky/Supra-iDrive6-Android-Auto](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)).
- [xcertplay](https://github.com/shilapi/xcertplay), whose route the CarPlay USB connection follows.
- Everyone who tested in their car and shared findings upstream, among them Snaggly (Legacy playback method),
  Tobias-vdp-mlm, superfun2k26, PCichowczyc and fskop123-lab (head-up displays), Metsavend (F11 colour head-up display,
  6WA lane arrows, street names, the car's GPS for Android Auto), SFGtoha (F15 head-up display layout) and peppearci
  (MINI screen).

Licensed under the [PolyForm Noncommercial License 1.0.0](LICENSE): free for private and other noncommercial use,
**no commercial use**. CarPlay (`nbt_carplay`), the decoder (`nbt_decoder`) and the other files listed in
[NOTICE.md](NOTICE.md#gplv3-parts) are licensed under the [GNU GPL version 3](LICENSE-GPL-3.0.txt). Third-party
notices (Mbed TLS, FFmpeg, lwIP, Monocypher): [NOTICE.md](NOTICE.md).

Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)

## Disclaimer and limitation of liability

**Unofficial, experimental project.** This is an independent, non-commercial hobby project. It is not affiliated
with, authorised by, sponsored by or endorsed by BMW AG, Harman, Apple Inc. or Google LLC. BMW, iDrive, CarPlay and
Android Auto are trademarks of their respective owners. References to these names identify the systems with which the
project is intended to interact and do not imply official approval.

For the purposes of this notice, "Software" includes the project's source code, binaries, installers, scripts,
configuration files and accompanying documentation.

**No warranty.** To the maximum extent permitted by applicable law, the Software is provided "AS IS" and "AS AVAILABLE",
without warranties or conditions of any kind, whether express, implied or statutory, including merchantability, fitness
for a particular purpose and non-infringement. No assurance is given that the Software is error-free, secure, reliable
or compatible with any particular vehicle, head unit, firmware version, phone or other equipment, or that it will remain
compatible after updates.

**Installation and use at your own risk.** Obtaining root access and installing, updating, configuring or removing the
Software may modify the head unit beyond its original configuration. These modifications may cause instability, crashes,
loss of functionality, data loss, security vulnerabilities or permanent damage, including an inoperable ("bricked") head
unit. They may also interfere with other vehicle functions, including the reversing camera, park distance control,
displays and audible alerts.

Diagnosis, recovery, reprogramming, repair or replacement may require specialist assistance and involve substantial
costs. Modifications may also affect manufacturer warranty coverage or eligibility for manufacturer-supported service,
subject to applicable law and the relevant warranty terms.

You are responsible for deciding whether to install and use the Software and for taking appropriate precautions for your
particular setup, including backups where available. Installation and use are at your own risk to the extent permitted
by applicable law.

**Limitation of liability.** Subject to the mandatory legal protections below and to the maximum extent permitted by
applicable law, the authors, maintainers, contributors and copyright holders of this project and its upstream components
shall not be liable to you for any claim, damage, loss or expense arising out of or relating to the Software, its
installation, updating, configuration, removal, use or inability to be used, or reliance on its documentation.

This limitation includes direct, indirect, incidental, special and consequential losses; damage to a vehicle, head unit,
phone or other property; diagnosis, recovery, repair, replacement, reprogramming and towing costs; loss of use; and loss
or corruption of data. It applies regardless of the legal basis of the claim, including contract, tort (including
negligence) or otherwise, even if the possibility of such damage has been advised.

**Safety guidance.** Perform installation, updates, configuration and initial testing only while the vehicle is safely
parked. Camera images, displays and parking alerts may be unavailable, delayed or incorrect. Never rely solely on them:
check your surroundings directly and use appropriate precautions when manoeuvring. Do not operate your phone or
configure the Software while driving. If a modification affects safe vehicle operation, have the problem addressed
before driving.

**Legal compliance and third-party terms.** You are responsible for ensuring that your installation and use comply with
applicable laws and any third-party terms that apply to you. This notice does not grant permission to use third-party
proprietary software, services or trademarks beyond the rights otherwise available to you.

**No commitment to support.** Unless required by applicable law or expressly agreed in writing, no author, maintainer or
contributor undertakes to provide support, maintenance, security fixes, bug fixes, updates or continued compatibility.

**Mandatory legal protections.** Nothing in this notice excludes or limits liability for fraud or intentional
misconduct, or any other liability that cannot lawfully be excluded or limited. This includes liability for gross
negligence or death or personal injury where applicable law prohibits its exclusion or limitation. Nothing in this
notice waives any non-waivable statutory rights.

**Applicable licences.** The Software and its components remain subject to their respective licences and third-party
notices. This notice supplements those licences; it does not replace them or impose additional restrictions on the
rights they grant. If there is a conflict, the applicable licence governs the relevant component.
