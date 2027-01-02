#!/usr/bin/env python3
"""BimmerConnect Lite installer.

Installs the BimmerConnect Lite package (service + iDrive's "BimmerConnect Lite" page, opened by holding BACK) on a
BMW NBT head unit either over SSH or by writing a generated USB SWIP update file (for a slot A/B). The head unit needs
REMOTE_HMI and TERMINAL_UI coded (README); there is no SRM install. In SSH mode the user enters the head unit's IP
address and root password; nothing is stored on the computer. In USB mode the installer builds the SWIP tar from its bundled payload and writes it to a USB drive or
folder; the SWIP extractor on the head unit writes it to /var.

What it changes on the head unit (and nothing else):
  /var/opt/hmi/data/rw/BimmerConnectLiteRT/        settings, vid.dpi, logs/, snapshots/, the slot file, and the
                                                two slots slot-a/ and slot-b/: each a complete version (the real
                                                plugin, its XML and texts, boot.sh, the programs, the certificates)
  /var/opt/hmi/data/rw/Plugins/BimmerConnectLite/  the loader libBimmerConnectLite.so and the manifest: iDrive loads the
                                                loader, which loads the plugin of a slot (src/idrive/aa_loader.c)
Installs and uninstalls are staged under /var/opt/hmi/data/rw/BimmerConnectLiteUpdate/ with a request file
(`install a|b` or `uninstall`), applied on the next start by the boot service (src/srm/aa_service.h) in the loader
libBimmerConnectLite.so. The service swaps the whole chosen slot (the other stays as fallback), swaps
Plugins/BimmerConnectLite, and moves shared files into place. Uninstall is a request too: the service removes the
plugin folders and staging before the plugin loads. /var/opt/sys (srm.cfg) is only ever read, except when the user
removes HU Tool's USB SSH unlock (hutool-remove).
The slot's "unproven"/"proven" 2-minute proof then works as before. Every SSH file is written as <name>.tmp, read
back and compared, and renamed; USB updates are written atomically with SHA-256 read-back.

GUI:  python3 bimmerconnectlite_installer.py
CLI:  python3 bimmerconnectlite_installer.py --cli install|uninstall|logs|reboot|hutool-check|hutool-remove|srm-check|srm-remove
          [--method ssh|usb] [--host 169.254.199.99] [--slot a|b] [--drive E:|folder] [--format] [--dry-run]
Needs: Python 3.8+ with tkinter (GUI) and paramiko (pip install paramiko) for SSH mode. The release builds bundle both.
The window and the command line both go through perform().
"""
import argparse
import ctypes
import getpass
import hashlib
import io
import json
import locale
import os
import posixpath
import queue
import re
import shlex
import socket
import struct
import subprocess
import sys
import tarfile
import threading
import time
import zipfile
from pathlib import Path

try:
    import paramiko
except ImportError:  # shown nicely by the GUI / CLI below
    paramiko = None

APP_NAME = 'BimmerConnect Lite Installer'
DEFAULT_HOST = '169.254.199.99'
RT_DIR = '/var/opt/hmi/data/rw/BimmerConnectLiteRT'
PLUGIN_DIR = '/var/opt/hmi/data/rw/Plugins/BimmerConnectLite'
SLOT_FILE = RT_DIR + '/slot'                    # "a" / "b": the slot the loader starts
SLOT_INFO = '/fs/ram3/bcl-slot-info'         # the loader, this boot: running=a|b|none|disabled
LOGS_OFF = '/fs/ram3/bcl-logs-off'             # boot.sh, this start: "Turn off all logs" (logs-off in the package)
SLOT_LINK = '/fs/ram3/bcl-slot'              # the loader's link to the running slot
NATIVE_DIR = '/fs/ram3/bcl-native'           # native_service's folder in RAM: its programs' logs of this boot
SLOT_MARK = 'unproven'
SLOT_PROVEN = 'proven'                          # the plugin, after the slot's first 2 minutes: no mark from then on
SRM_DIR = '/var/opt/sys'
SRM_CFG = SRM_DIR + '/srm.cfg'
# valinet's nbt-aacp (and the wired-only build before the rename) under their own names: literal, product.py leaves them
OTHER_INSTALL = ('/var/opt/hmi/data/rw/NbtAndroidAutoRT', '/var/opt/hmi/data/rw/Plugins/NbtAndroidAuto',
                 '/var/opt/sys/libnbt_aa_guard.so', '/var/opt/hmi/data/rw/NbtAndroidAutoUpdate')
# HU Tool's NBT-SSH unlock (HU Tool: Patching > NBT-SSH > Generate; the stick file UPD12345.bin), as its file unpacks
# (kdrcoding/bmw-headunit-carplay unlock/NBT_SSH.BIN, sha256 7cb83e55..., read 2026-12-25): a SWIP tar whose link
# 423/114 -> /var puts three files into /var/opt/sys: libsrm.so (4421 bytes, an SRM start-up plugin that runs
# "/bin/pfctl -d" and "/bin/sshd -p 31"), srm.cfg (267 bytes, below: SRM loads libsrm at every start) and empty.so
# (0 bytes). kdrcoding's "BMW online fix" moves srm.cfg to srm.cfg.off (same text). Found by the same test as
# kdrcoding's (sshopen.rs unlock_entry): srm.cfg names /../var/opt/sys/libsrm.
HUTOOL_LIB = SRM_DIR + '/libsrm.so'
HUTOOL_EMPTY = SRM_DIR + '/empty.so'
HUTOOL_CFG_OFF = SRM_DIR + '/srm.cfg.off'
HUTOOL_FILES = (HUTOOL_LIB, HUTOOL_EMPTY, HUTOOL_CFG_OFF)
HUTOOL_ENTRY = '/../var/opt/sys/libsrm<'
HUTOOL_TOOLSPEC = ('<ToolSpec><ActionId>1</ActionId><Name>/../var/opt/sys/libsrm</Name><Version>Default</Version>'
                   '<SinkId>3</SinkId><Arg>0</Arg></ToolSpec><StartupSpec><ActionId>1</ActionId></StartupSpec>')
SRM_CFG_HEAD = '<SRM-config><BaseSpec><ConnectSinkRetry>3</ConnectSinkRetry></BaseSpec>'
SRM_CFG_TAIL = '</SRM-config>'
HUTOOL_CFG = SRM_CFG_HEAD + HUTOOL_TOOLSPEC + SRM_CFG_TAIL
# An iDrive plugin installed through SRM: srm.cfg's EnvSpec puts a guard into HmiMain3D's LD_PRELOAD, which loads a hook
# from the plugin's slot. BimmerConnect Lite's until 2026-12-25 (git history before 28418d6: installer/make_payload.py
# SRM_CFG_TEXT, src/srm/aa_service.h) and valinet's nbt-aacp (its main 399b590: the same files under its names). The
# hooks in valinet's own slots (NbtAndroidAutoRT/slot-<x>/libnbt_aa_hook.so) are its files and stay: without the guard
# nothing loads them, and its own uninstall removes them.
SRM_PLUGINS = {
    'lite': {'guard': SRM_DIR + '/libbimmerconnectlite_guard.so',
             'hooks': (SRM_DIR + '/libbimmerconnectlite_hook.so', RT_DIR + '/slot-a/libbimmerconnectlite_hook.so',
                       RT_DIR + '/slot-b/libbimmerconnectlite_hook.so'),
             'extra': (RT_DIR + '/srm-mode',)},
    'valinet': {'guard': SRM_DIR + '/libnbt_aa_guard.so', 'hooks': (SRM_DIR + '/libnbt_aa_hook.so',)},
}


def _env_entry(guard):
    return ('<EnvSpec><EnvSpecEntry><Process>HmiMain3D</Process><Key>LD_PRELOAD</Key><Value>%s</Value></EnvSpecEntry>'
            '</EnvSpec>' % guard)


# the start-up entries srm.cfg can hold that the installer knows, in the order they are looked for
SRM_PARTS = {'hutool': HUTOOL_TOOLSPEC, 'lite': _env_entry(SRM_PLUGINS['lite']['guard']),
             'valinet': _env_entry(SRM_PLUGINS['valinet']['guard'])}
SRM_PART_NAMES = {'hutool': "HU Tool's SSH unlock", 'lite': "BimmerConnect Lite's old SRM install",
                  'valinet': "valinet's nbt-aacp (SRM)"}
UPDATE_DIR = '/var/opt/hmi/data/rw/BimmerConnectLiteUpdate'   # staged package + request for the boot service
USB_BIN = 'UPD12345.BIN'                        # BMW NBT Settings > Software update looks for UPD*.BIN
USB_BIN_LEGACY = ('NBT_AACP.BIN', 'NBT_AACP_SRM.BIN', 'NBT_AACP_UNINSTALL.BIN')
SWIP_PREFIX = 'SWIP_000014AF_002_255_077.xml'
SWIP_IDENT = '423/114'
SWIP_LINK_TARGET = '/var'
SWIP_MTIME = 1735689600  # 2025-01-01 00:00:00 UTC, as UPD12345.BIN
DRIVE_REMOVABLE = 2
FAT32 = 'FAT32'
SIZE_MIN = 1024 * 1024

# --------------------------------------------------------------------------------------------------------------------
# The safety net (user 2026-12-07, after the slot cleanup ran rm -rf on <slot>/. and <slot>/..): every command is
# checked before it is sent. A command that changes files may name only paths inside our two folders (and the
# loader's two RAM files); no '.' or '..' in a path, no wildcards, no variables, a relative path only after a cd into
# our folders; slay only for our own programs. Anything else is refused and nothing of that command reaches the head
# unit. The dry run (--dry-run) sends only the commands that read (READS) and prints the others.
# Also refused (2026-12-11; each of these got through before, test_installer_guard.py): a program the installer does
# not run (reboot, dd, ... were not looked at, only the programs in CHANGES and slay were), a command substitution
# (` or $( outside single quotes), a quoted operator ('&&' is a word to the shell, a separator to shlex: it hid
# "rm -rf '<ours>/x' '&&' cat /opt" as cat), an operator shlex returns as one run (');' and '&&(' hid the rm after them
# among the words before them; '>|' and '&>' write to a file), a slay naming any program not ours (only the last name
# was looked at); a cd counts only for what follows it with && (cd x || rm y, (cd x); rm y run rm elsewhere).
CHANGES = {'rm', 'rmdir', 'mv', 'cp', 'touch', 'mkdir', 'chmod', 'ln'}
READS = {'uname', 'test', 'ls', 'cksum', 'cat', 'pidin', 'grep', 'sed', 'true', 'sloginfo', 'tail', 'aps'}
OTHERS = {'cd', 'echo', 'slay'}                 # the only other programs the installer runs (checked below)
OUR_PROGRAMS = {'native_service', 'nbt_cluster', 'nbt_remote'}   # nbt_remote: an older package's web server
SEPARATORS = {'&&', '||', ';', '(', ')', '|', '&'}
OPERATOR_CHARS = '();<>|&'                      # shlex's punctuation_chars


def simple_commands(command):
    """[(words, redirect targets, the separator after it)] of a shell command line, split at && || ; ( ) | &.
    ValueError for an operator the check does not know."""
    lex = shlex.shlex(command, posix=True, punctuation_chars=True)
    lex.whitespace_split = True
    result, words, targets, redirect = [], [], [], None
    for token in list(lex) + [';']:
        if token in SEPARATORS:
            if words or targets:
                result.append((words, targets, token))
            words, targets = [], []
        elif token in ('>', '>>', '>&'):
            redirect = token
        elif redirect:
            if not (redirect == '>&' and (token.isdigit() or token == '-')):   # 2>&1: a descriptor, no file
                targets.append(token)
            redirect = None
        elif token and all(c in OPERATOR_CHARS for c in token):
            raise ValueError('a shell operator the check does not follow: %s' % token)
        else:
            words.append(token)
    return result


def live_syntax(command):
    """A command substitution (` or $( outside single quotes) or a quoted operator in command, or None."""
    state, start, i = None, 0, 0
    while i < len(command):
        c = command[i]
        if state != "'" and c == '\\':
            i += 2
            continue
        if state != "'" and (c == '`' or command.startswith('$(', i)):
            return 'a command substitution'
        if c in '\'"' and state in (None, c):
            if state and command[start:i] and all(p in OPERATOR_CHARS for p in command[start:i]):
                return 'a quoted shell operator: %s' % command[start - 1:i + 1]
            state, start = (None if state else c), i + 1
        i += 1
    return None


def refused(command, root=''):
    """Why command must not be sent, or None."""
    allowed = [RT_DIR, PLUGIN_DIR, UPDATE_DIR, SLOT_LINK, SLOT_INFO] + (
        [root + RT_DIR, root + PLUGIN_DIR, root + UPDATE_DIR] if root else [])
    allowed_files = set()
    srm_plugin_files = tuple(p for info in SRM_PLUGINS.values() for p in (info['guard'],) + info['hooks']
                             if p.startswith(SRM_DIR + '/'))
    for path in (SRM_CFG,) + HUTOOL_FILES + srm_plugin_files:   # only their removals (hutool-, srm-remove) write them
        for prefix in (('', root) if root else ('',)):
            allowed_files.add(prefix + path)
            allowed_files.add(prefix + path + '.tmp')
    problem = live_syntax(command)
    if problem:
        return problem
    try:
        commands = simple_commands(command)
    except ValueError as exc:
        return 'cannot read the command (%s)' % exc
    cwd = None

    def outside(path):
        if any(c in path for c in '*?[$`~'):
            return 'a wildcard or variable in %s' % path
        if not path.startswith('/'):
            if cwd is None:
                return 'a relative path without a cd into our folders: %s' % path
            path = cwd + '/' + path
        if any(part in ('.', '..') for part in path.split('/')):
            return "'.' or '..' in %s" % path
        path = posixpath.normpath(path)
        if path in allowed_files:
            return None
        if not any(path == a or path.startswith(a + '/') for a in allowed):
            return 'outside our folders: %s' % path
        return None

    last = '&&'
    for words, targets, after in commands:
        if last != '&&':
            cwd = None                             # a cd holds only for what follows it with &&
        last = after
        while words and '=' in words[0] and not words[0].startswith('/'):
            words = words[1:]                      # VAR=value before the program
        for target in targets:
            if target == '/dev/null':
                continue
            problem = outside(target)
            if problem:
                return 'writes ' + problem
        if not words:
            continue
        verb, args = posixpath.basename(words[0]), [w for w in words[1:] if not w.startswith('-')]
        if verb not in CHANGES | READS | OTHERS:
            return 'a program the installer does not run: %s' % verb
        if verb == 'aps' and words[1:] != ['show', '-v']:
            return 'aps is only for showing: %s' % ' '.join(words)
        if verb == 'cd':
            problem = outside(args[0]) if args else 'cd without a folder'
            if problem:
                return problem
            cwd = posixpath.normpath(args[0] if args[0].startswith('/') else (cwd or '') + '/' + args[0])
        elif verb in CHANGES:
            if verb == 'chmod':
                args = args[1:]                    # the mode
            if not args:
                return '%s without a path' % verb
            for arg in args:
                if arg == '2':                     # the 2 of 2>/dev/null
                    continue
                problem = outside(arg)
                if problem:
                    return '%s: %s' % (verb, problem)
        elif verb == 'slay':
            names = [w for i, w in enumerate(words[1:], 1) if not w.startswith('-') and words[i - 1] != '-s']
            if not names or any(n not in OUR_PROGRAMS for n in names):
                return 'slay of a program that is not ours: %s' % ' '.join(words)
    return None


def reads_only(command):
    """True when every part of command only reads (the dry run sends these)."""
    try:
        commands = simple_commands(command)
    except ValueError:
        return False
    for words, targets, _ in commands:
        if any(t not in ('/dev/null',) for t in targets):
            return False
        if words and posixpath.basename(words[0]) not in READS:
            return False
    return True


def payload_dir():
    base = Path(getattr(sys, '_MEIPASS', Path(__file__).resolve().parent))
    return base / 'payload'


# --------------------------------------------------------------------------------------------------------------------
# texts
def _is_german():
    names = [os.environ.get(k, '') for k in ('LC_ALL', 'LC_MESSAGES', 'LANG')]
    try:
        names.append(locale.getlocale()[0] or '')
    except ValueError:
        pass
    if sys.platform == 'win32':
        try:
            import ctypes
            if ctypes.windll.kernel32.GetUserDefaultUILanguage() & 0x3ff == 0x07:
                return True
        except Exception:
            pass
    return any(n.lower().startswith(('de', 'german')) for n in names)


GERMAN = _is_german()
T = {
    'intro_usb': ('USB-Stick einstecken und "USB-Update schreiben" klicken. SSH ist dafuer nicht noetig.',
                  'Plug in a USB stick and click "Write USB update". This way needs no SSH.'),
    'intro_ssh': ('Laptop per Ethernet (ENET) mit dem Auto verbinden, Zuendung an, root-Passwort eingeben.',
                  'Connect the laptop to the car via Ethernet (ENET), ignition on, and enter the root password.'),
    'method_usb': ('USB-Stick', 'USB stick'),
    'method_ssh': ('Netzwerkkabel (SSH)', 'Network cable (SSH)'),
    'drive': ('USB-Stick oder Ordner', 'USB drive or folder'),
    'browse': ('Durchsuchen ...', 'Browse ...'),
    'host': ('IP-Adresse des NBT', 'NBT IP address'),
    'port': ('Port', 'Port'),
    'port_auto': ('automatisch', 'automatic'),
    'user': ('Benutzer', 'User'),
    'slot': ('Slot', 'Slot'),
    'slot_auto': ('der nicht laufende (Standard)', 'the one not running (default)'),
    'more': ('Erweitert', 'Advanced'),
    'password': ('Passwort', 'Password'),
    'usb_write': ('USB-Update schreiben', 'Write USB update'),
    'install': ('Installieren / Aktualisieren', 'Install / Update'),
    'uninstall': ('Deinstallieren', 'Uninstall'),
    'logs': ('Diagnose-Logs speichern', 'Save diagnostic logs'),
    'reboot': ('Head Unit neu starten', 'Reboot head unit'),
    'car': ('Auto', 'Car'),
    'checking': ('wird geprueft ...', 'checking ...'),
    'car_found': ('verbunden', 'connected'),
    'car_none': ('nicht gefunden. ENET-Kabel eingesteckt, Zuendung an?', 'not found. ENET cable plugged in, ignition on?'),
    'car_log': ('Auto verbunden: Gateway %s', 'Car connected: gateway %s'),
    'car_log_ssh': ('Auto verbunden (SSH auf %s:%d)', 'Car connected (SSH on %s:%d)'),
    'details': ('Protokoll zeigen', 'Show log'),
    'ask_reboot': ('Fertig. Head Unit jetzt neu starten?', 'Done. Restart the head unit now?'),
    'need_password': ('Zuerst das root-Passwort der Head Unit eingeben.', "Enter the head unit's root password first."),
    'confirm_uninstall': ('BimmerConnect Lite wirklich vom NBT entfernen?', 'Really remove BimmerConnect Lite from the NBT?'),
    'confirm_reboot': ('Head Unit wirklich neu starten? Das ENET-Kabel muss stecken und die Zuendung an sein.',
                       'Really reboot the head unit? It needs the ENET cable and the ignition on.'),
    'done_install': ('Fertig. Jetzt das iDrive neu starten (Knopf "Head Unit neu starten" oder Ein/Aus-Knopf ca. 30 s '
                     'halten). Der Neustart wechselt auf den Slot mit der neuen Version. Danach: BACK gedrueckt halten '
                     'oeffnet BimmerConnect Lite.',
                     'Done. Now restart iDrive (the "Reboot head unit" button, or hold the power button for about '
                     '30 s). The restart switches to the slot with the new version. Then: hold BACK to open '
                     'BimmerConnect Lite.'),
    'done_uninstall': ('Deinstallation vorgemerkt. Nach dem naechsten iDrive-Neustart ist alles weg.',
                       'Uninstall queued. Everything is gone after the next iDrive restart.'),
    'done_uninstall_now': ('Entfernt. Jetzt das iDrive neu starten.', 'Removed. Now restart iDrive.'),
    'busy': ('Bitte warten ...', 'Please wait ...'),
    'rebooting': ('Starte die Head Unit neu (nbt_reset) ...', 'Rebooting the head unit (nbt_reset) ...'),
    'reboot_no_bin': ('nbt_reset ist auf der Head Unit noch nicht installiert, versuche direkten Reset ueber ENET ...',
                      'nbt_reset is not installed on the head unit yet, trying direct reset over ENET ...'),
    'gateway_searching': ('Suche das Gateway des Autos (HSFZ) ...', 'Searching for the car\'s gateway (HSFZ) ...'),
    'gateway_found': ('Gateway gefunden: %s', 'Gateway found: %s'),
    'gateway_none': ('Kein Gateway gefunden: ENET-Kabel und Zuendung pruefen, oder Passwort fuer SSH eingeben.',
                     'No gateway found: check the ENET cable and ignition, or enter the SSH password.'),
    'reboot_via_gateway': ('Sende den Reset ueber das Gateway %s (direkt vom Laptop) ...',
                           'Sending the reset through the gateway %s (directly from the laptop) ...'),
    'rebooted': ('Die Head Unit startet neu.', 'The head unit is rebooting.'),
    'no_paramiko': ('Das Python-Paket "paramiko" fehlt: pip install paramiko',
                    'The Python package "paramiko" is missing: pip install paramiko'),
    'error': ('Fehler', 'Error'),
    'lost': ('Die Head Unit antwortet nicht mehr (%s). Kabel und Zuendung pruefen, dann denselben Vorgang noch einmal '
             'starten. Eine nur teilweise installierte Version wird nicht gestartet.',
             'The head unit no longer answers (%s). Check the cable and the ignition, then start the same action again. '
             'A version that is only partly installed is not started.'),
    'slot_target': ('Installiere in Slot %s (laeuft gerade: %s)', 'Installing into slot %s (running now: %s)'),
    'slot_none': ('keiner', 'none'),
    'slot_done': ('Slot %s ist komplett und wird ab dem naechsten Start verwendet.',
                  'Slot %s is complete and is used from the next start on.'),
    'slot_staged_auto': ('Paket vorgemerkt (Slot: der nicht laufende); wird beim naechsten Start installiert.',
                         'Update staged (slot not in use); applied on the next start.'),
    'slot_staged': ('Paket fuer Slot %s vorgemerkt; wird beim naechsten Start installiert.',
                    'Update staged for slot %s; applied on the next start.'),
    'logs_pending': ('Achtung: Version %s ist installiert, laeuft aber noch nicht, diese Logs sind von der alten. Erst '
                     'die Head Unit neu starten (Knopf "Head Unit neu starten"), dann die Logs erneut speichern.',
                     'Note: version %s is installed but not running yet, so these logs are of the old one. Reboot the '
                     'head unit first (the "Reboot head unit" button), then save the logs again.'),
    'logs_off': ('Logging war bei diesem Start aus ("Turn off all logs" in Entwickleroptionen > Logging): es gibt nur '
                 'boot.log, den Status und das Systemlog. Zum Aufzeichnen abwaehlen und neu starten.',
                 'Logging was off for this start ("Turn off all logs" in Developer Options > Logging): there are only boot.log, '
                 'the state and the system log. Untick it and restart to record logs.'),
    'privacy_done': ('Persoenliche Daten entfernt: %d Stellen, siehe privacy.txt im Zip. Bitte das Zip vor dem '
                     'Veroeffentlichen trotzdem durchsehen.',
                     'Personal data removed: %d places, see privacy.txt in the zip. Please still look through the zip '
                     'before posting it.'),
    'old_payload': ('Das Paket ist von vor den Slots (2026-12-06): mit make_payload.py neu bauen.',
                    'The package is from before the slots (2026-12-06): rebuild it with make_payload.py.'),
    'other_install': ('valinets nbt-aacp (oder der alte Wired-only-Build) ist auf dem Geraet: zuerst mit dessen eigenem '
                      'Installer deinstallieren, das Geraet neu starten, dann BimmerConnect Lite installieren. Nichts '
                      'wurde geschrieben.',
                      "valinet's nbt-aacp (or the old wired-only build) is on this head unit: uninstall it with its own "
                      'installer first, restart the head unit, then install BimmerConnect Lite. Nothing was written.'),
    'hutool_none': ('HU-Tool-USB-SSH-Freischaltung: nicht gefunden.', "HU Tool's USB SSH unlock: not found."),
    'hutool_active': ('HU-Tool-USB-SSH-Freischaltung: aktiv. Bei jedem Start schaltet sie die Firewall ab und startet SSH '
                      'auf Port 31 (/var/opt/sys/srm.cfg, libsrm.so, empty.so).',
                      "HU Tool's USB SSH unlock: active. At every start it turns the firewall off and starts SSH on port "
                      '31 (/var/opt/sys/srm.cfg, libsrm.so, empty.so).'),
    'hutool_off': ('HU-Tool-USB-SSH-Freischaltung: abgeschaltet (srm.cfg.off), ihre Dateien sind noch da.',
                   "HU Tool's USB SSH unlock: switched off (srm.cfg.off), its files are still there."),
    'hutool_leftover': ('HU-Tool-USB-SSH-Freischaltung: startet nicht mehr (srm.cfg nennt sie nicht), Reste: %s',
                        "HU Tool's USB SSH unlock: no longer starts (srm.cfg does not name it), left over: %s"),
    'hutool': ('HU Tool pruefen', 'Check HU Tool unlock'),
    'hutool_check': ('HU Tool pruefen', 'Check HU Tool unlock'),
    'hutool_remove': ('HU Tool entfernen', 'Remove HU Tool unlock'),
    'hutool_ask': ('HU-Tools USB-SSH-Freischaltung entfernen? Geloescht wird: %s\n\nSSH auf Port 31 ist nach dem '
                   'naechsten Start der Head Unit weg.%s',
                   "Remove HU Tool's USB SSH unlock? This deletes: %s\n\nSSH on port 31 is gone after the next start "
                   'of the head unit.%s'),
    'hutool_port22': (' SSH auf Port 22 antwortet und bleibt.', ' SSH on port 22 answers and stays.'),
    'hutool_no_ssh': ('\n\nACHTUNG: Port 22 antwortet nicht. Nach dem naechsten Start hat diese Head Unit dann gar kein SSH '
                      'mehr. Zurueck nur mit dem HU-Tool-Stick (iDrive: Einstellungen > Software-Update).',
                      '\n\nWARNING: port 22 does not answer. After the next start this head unit then has no SSH at all. '
                      "The way back is HU Tool's stick again (iDrive: Settings > Software update)."),
    'srm_cfg_unknown': ('srm.cfg (oder srm.cfg.off) enthaelt etwas, das der Installer nicht kennt. Nichts wurde geaendert.',
                        'srm.cfg (or srm.cfg.off) holds something the installer does not know. Nothing was changed.'),
    'srm_cfg_kept': (' srm.cfg wird neu geschrieben und behaelt: %s.', ' srm.cfg is written again and keeps: %s.'),
    'srm_check': ('SRM-Plugin pruefen', 'Check SRM plugin files'),
    'srm_remove': ('SRM-Plugin entfernen', 'Remove SRM plugin files'),
    'srm_none': ('SRM-Plugin-Installation: keine gefunden.', 'SRM plugin install: none found.'),
    'srm_none_known': ('SRM-Plugin-Installation: keine bekannte, aber unbekannte Eintraege in srm.cfg: %d (Liste mit '
                       '"SRM-Plugin pruefen").', 'SRM plugin install: none of the known ones, but unknown entries in srm.cfg: '
                       '%d (listed by "Check SRM plugin files").'),
    'srm_cfg_none': ('srm.cfg: nicht vorhanden, SRM startet nichts davon.', 'srm.cfg: not there, SRM starts nothing from it.'),
    'srm_cfg_unreadable': ('srm.cfg: %d Bytes, die der Installer nicht als SRM-Eintraege lesen kann (unbekannt).',
                           'srm.cfg: %d bytes the installer cannot read as SRM entries (unknown).'),
    'srm_cfg_empty': ('srm.cfg: keine Eintraege.', 'srm.cfg: no entries.'),
    'srm_cfg_entries': ('srm.cfg, Eintraege: %d', 'srm.cfg, entries: %d'),
    'srm_unknown': ('unbekannt', 'unknown'),
    'srm_tool': ('Start-Plugin %s', 'start-up plugin %s'),
    'srm_env': ('%s: %s=%s', '%s: %s=%s'),
    'srm_other': ('Eintrag <%s>', 'entry <%s>'),
    'srm_file': ('%s: %s', '%s: %s'),
    'srm_there': ('da', 'there'),
    'srm_gone': ('fehlt', 'missing'),
    'srm_unchecked': ('nicht geprueft', 'not checked'),
    'srm_found': ('SRM-Plugin-Installation: %s, %s. Dateien: %s', 'SRM plugin install: %s, %s. Files: %s'),
    'srm_starts': ('srm.cfg laedt sie bei jedem Start', 'srm.cfg loads it at every start'),
    'srm_not_named': ('srm.cfg nennt sie nicht (Reste)', 'srm.cfg does not name it (leftovers)'),
    'srm_missing_guard': ('ACHTUNG: srm.cfg laedt %s, die Datei fehlt. Das kann iDrive am Start hindern; Entfernen behebt '
                          'das.', 'WARNING: srm.cfg preloads %s, which is missing. That can stop iDrive from starting; '
                          'removing fixes it.'),
    'srm_ask': ('SRM-Plugin-Dateien entfernen? Geloescht wird: %s\n\nAb dem naechsten Start laedt SRM kein Plugin mehr.',
                'Remove the SRM plugin files? This deletes: %s\n\nFrom the next start SRM loads no plugin.'),
    'srm_ask_valinet': ('\n\nDabei sind die SRM-Dateien von valinets nbt-aacp: ist es noch installiert, startet es danach '
                        'nicht mehr. BimmerConnect Lite installiert sich ohnehin nicht neben valinets Build.',
                        "\n\nThis includes valinet's nbt-aacp SRM files: if it is still installed, it no longer starts "
                        "after that. BimmerConnect Lite does not install next to valinet's build anyway."),
    'srm_removed': ('SRM-Plugin-Dateien entfernt. Gilt ab dem naechsten Start (Knopf "Head Unit neu starten").',
                    'SRM plugin files removed. This takes effect at the next start (the "Reboot head unit" button).'),
    'hutool_cancelled': ('Abgebrochen, nichts wurde geaendert.', 'Cancelled, nothing was changed.'),
    'hutool_changed': ('Die Head Unit hat sich seit der Frage geaendert: bitte erneut entfernen. Nichts wurde geaendert.',
                       'The head unit changed since the question: remove again. Nothing was changed.'),
    'hutool_removed': ('HU-Tool-Freischaltung entfernt. SSH auf Port 31 endet mit dem naechsten Start (Knopf "Head Unit '
                       'neu starten").',
                       "HU Tool's unlock removed. SSH on port 31 ends with the next start (the \"Reboot head unit\" "
                       'button).'),
    'usb_need_target': ('Bitte USB-Laufwerk oder Ordner waehlen.', 'Choose a USB drive or folder.'),
    'confirm_format': ('%s\n\nDer Stick ist nicht FAT32, das braucht die Head Unit. Jetzt formatieren? ALLE Daten darauf '
                       'werden geloescht.',
                       '%s\n\nThis stick is not FAT32, which the head unit needs. Format it now? ALL DATA on it will be '
                       'erased.'),
    'usb_done': ('Fertig. Im Auto: Stick einstecken, MENU > Einstellungen > Software-Update (die Fehlermeldung danach ist '
                 'normal), Stick abziehen und die Head Unit neu starten.',
                 'Done. In the car: plug in the stick, MENU > Settings > Software update (the error message after it is '
                 'normal), take the stick out and restart the head unit.'),
}


def tr(key):
    return T[key][0 if GERMAN else 1]


class InstallError(Exception):
    pass


# --------------------------------------------------------------------------------------------------------------------
# SSH access (exec channels only: the NBT's sshd has no reliable SFTP)
class Nbt:
    def __init__(self, host, port, user, password=None, key_file=None, log=print, dry_run=False):
        self.log = log
        self.host, self.port = host, port
        self.root = ''          # install / uninstall / save_logs set it (a test directory below which they work)
        self.dry_run = dry_run
        self.client = paramiko.SSHClient()
        # Lay users cannot verify host keys; the link is a direct cable to the car. The fingerprint is logged.
        self.client.set_missing_host_key_policy(paramiko.AutoAddPolicy())
        try:
            pkey = paramiko.RSAKey.from_private_key_file(key_file) if key_file else None
            self.client.connect(host, port=port, username=user, password=password, pkey=pkey,
                                disabled_algorithms={'pubkeys': ['rsa-sha2-512', 'rsa-sha2-256']} if pkey else None,
                                look_for_keys=False, allow_agent=False, timeout=20, banner_timeout=60,
                                auth_timeout=60)
        except paramiko.AuthenticationException:
            raise InstallError('Login failed: wrong user or password.' if not GERMAN else
                               'Anmeldung fehlgeschlagen: Benutzer oder Passwort falsch.')
        except paramiko.SSHException as exc:
            if 'host key' in str(exc).lower():
                raise InstallError('The NBT only offers ssh-rsa host keys, which paramiko %s no longer supports. '
                                   'Use paramiko 3.x: pip install "paramiko>=3.4,<4"' % paramiko.__version__)
            raise InstallError('SSH error: %s' % exc)
        except (socket.timeout, EOFError, OSError) as exc:
            raise InstallError(('No connection to %s:%d (%s). Cable, IP address and ignition?' if not GERMAN else
                                'Keine Verbindung zu %s:%d (%s). Kabel, IP-Adresse und Zuendung pruefen.')
                               % (host, port, str(exc) or type(exc).__name__))
        key = self.client.get_transport().get_remote_server_key()
        self.log('SSH %s@%s:%d  host key %s %s' % (user, host, port, key.get_name(),
                                                   hashlib.sha256(key.asbytes()).hexdigest()[:32]))
        self.client.get_transport().set_keepalive(15)

    def close(self):
        self.client.close()

    def run(self, command, stdin=b'', timeout=120, check=True):
        problem = refused(command, self.root)
        if problem:
            raise InstallError('Refused, nothing of it sent to the head unit (%s): %s' % (problem, command))
        if self.dry_run and not reads_only(command):
            self.log('  dry run, not sent: %s' % command)
            return 0, b'', b''
        try:
            return self.execute(command, stdin, timeout, check)
        except (paramiko.SSHException, EOFError, OSError) as exc:
            raise InstallError(tr('lost') % (str(exc) or type(exc).__name__))

    def execute(self, command, stdin, timeout, check):
        """The command over an exec channel (only through run, which checks it first)."""
        channel = self.client.get_transport().open_session(timeout=20)
        channel.settimeout(timeout)
        channel.exec_command(command)
        if stdin:
            view = memoryview(stdin)
            for offset in range(0, len(view), 32768):
                channel.sendall(view[offset:offset + 32768])
        channel.shutdown_write()
        out, err = bytearray(), bytearray()
        deadline = time.monotonic() + timeout
        while True:
            while channel.recv_ready():
                out.extend(channel.recv(65536))
            while channel.recv_stderr_ready():
                err.extend(channel.recv_stderr(65536))
            # done at EOF, not at the exit status: OpenSSH sends that as soon as the command exits, ahead of output
            # still in its buffer (session.c, session_exit_message), so a 1 MB read-back came back short whenever
            # the link was slower than the head unit (against a local OpenSSH behind 100 Mbit: every time)
            if (channel.eof_received or channel.closed) and channel.exit_status_ready() \
                    and not channel.recv_ready() and not channel.recv_stderr_ready():
                break
            if time.monotonic() > deadline:
                channel.close()
                raise socket.timeout('timeout: ' + command)
            time.sleep(0.02)
        code = channel.recv_exit_status()
        channel.close()
        if code == -1:
            # no exit status: the connection may be gone (paramiko closes the channels just before it says so). Also with
            # check=False: uninstall said "removed" and "Save diagnostic logs" "saved" when their last command was cut off
            self.client.get_transport().join(1)
            if not self.client.get_transport().is_active():
                raise EOFError('connection closed')
        if check and code != 0:
            raise InstallError('Command failed (%d): %s\n%s' % (code, command, (err or out).decode('utf-8', 'replace')))
        return code, bytes(out), bytes(err)

    def put(self, data, target, mode):
        """Write data to target atomically: target.tmp, read back, compare, chmod, rename."""
        tmp = target + '.tmp'
        if self.dry_run:
            problem = refused("cat > '%s'" % tmp, self.root)
            if problem:
                raise InstallError('Refused (%s): %s' % (problem, target))
            self.log('  dry run, not written: %s (%d bytes)' % (target, len(data)))
            return
        self.run("cat > '%s'" % tmp, stdin=data)
        _, back, _ = self.run("cat '%s'" % tmp)
        if back != data:
            self.run("rm -f '%s'" % tmp, check=False)
            raise InstallError('Read-back mismatch: %s (%d of %d bytes back)' % (target, len(back), len(data)))
        self.run("chmod %s '%s' && mv '%s' '%s'" % (mode, tmp, tmp, target))


# --------------------------------------------------------------------------------------------------------------------
def _crc_table():
    table = []
    for i in range(256):
        c = i << 24
        for _ in range(8):
            c = ((c << 1) ^ 0x04C11DB7) if c & 0x80000000 else (c << 1)
        table.append(c & 0xFFFFFFFF)
    return table


_CRC_TABLE = _crc_table()


def posix_cksum(data):
    """The POSIX cksum CRC (what `cksum` prints first): CRC-32/CKSUM over the data and its length."""
    crc = 0
    for b in data:
        crc = ((crc << 8) & 0xFFFFFFFF) ^ _CRC_TABLE[((crc >> 24) ^ b) & 0xFF]
    n = len(data)
    while n:
        crc = ((crc << 8) & 0xFFFFFFFF) ^ _CRC_TABLE[((crc >> 24) ^ (n & 0xFF)) & 0xFF]
        n >>= 8
    return (~crc) & 0xFFFFFFFF


def installed_sums(nbt, targets):
    """{target: (crc, size)} of the files already on the head unit, from one `cksum` call. Empty when the head unit has
    no cksum or its output is not the POSIX form: then every file is written, as before."""
    code, out, _ = nbt.run('cksum ' + ' '.join("'%s'" % t for t in targets) + ' 2>/dev/null', check=False)
    sums = {}
    for line in out.decode('utf-8', 'replace').splitlines():
        parts = line.split(None, 2)
        if len(parts) == 3 and parts[0].isdigit() and parts[1].isdigit():
            sums[parts[2]] = (int(parts[0]), int(parts[1]))
    return sums


def load_manifest():
    directory = payload_dir()
    manifest_path = directory / 'manifest.json'
    if not manifest_path.exists():
        raise InstallError('Payload missing: ' + str(manifest_path))
    manifest = json.loads(manifest_path.read_text(encoding='utf-8'))
    for entry in manifest['files']:
        data = (directory / entry['source']).read_bytes()
        if hashlib.sha256(data).hexdigest() != entry['sha256']:
            raise InstallError('Payload damaged: ' + entry['source'])
        entry['data'] = data
    return manifest


# --------------------------------------------------------------------------------------------------------------------
# USB SWIP updates: build the tar from the same payload and write it to a USB drive or folder
def staged_entries(manifest, slot):
    """[(path under UPDATE_DIR, mode string, bytes)] for the boot service (slot/plugin/rt)."""
    if slot not in ('a', 'b', 'auto'):
        raise InstallError('Install needs slot A, B or auto.')
    entries = []
    for entry in manifest['files']:
        target, mode, data = entry['target'], entry['mode'], entry['data']
        if target.startswith('{slot}/'):
            rel = 'slot/' + target[len('{slot}/'):]
        elif target.startswith(PLUGIN_DIR + '/'):
            rel = 'plugin/' + target[len(PLUGIN_DIR) + 1:]
        elif target.startswith(RT_DIR + '/'):
            rel = 'rt/' + target[len(RT_DIR) + 1:]
        else:
            raise InstallError('payload target not supported by the boot service: ' + target)
        entries.append((rel, mode, data))
    entries.append(('slot/version', '644', ('%s\n' % manifest.get('version', '?')).encode('ascii')))
    return entries


def bootstrap_entries(manifest):
    """[(absolute target under /var, mode string, bytes)] written directly so the service can run next boot."""
    plugin = [e for e in manifest['files'] if e['target'].startswith(PLUGIN_DIR + '/')]
    if not any(e['target'].endswith('/libBimmerConnectLite.so') for e in plugin) or \
       not any(e['target'].endswith('/BimmerConnectLite.manifest') for e in plugin):
        raise InstallError('payload is missing the loader or its manifest')
    return [(e['target'], e['mode'], e['data']) for e in plugin]


def build_swip_update(manifest, slot=None, action='install'):
    """The SWIP tar: staged files under BimmerConnectLiteUpdate, bootstrap files, request last."""
    slot, files, request = slot or 'auto', [], 'uninstall\n'
    if action == 'install':
        files = [(UPDATE_DIR + '/' + rel, mode, data) for rel, mode, data in staged_entries(manifest, slot)]
        files += bootstrap_entries(manifest)
        request = 'install %s\n' % slot
    files.append((UPDATE_DIR + '/request', '644', request.encode('ascii')))
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode='w', format=tarfile.GNU_FORMAT) as tar:
        def add(name, mode, data=b'', link=''):
            info = tarfile.TarInfo(name)
            info.type, info.linkname = tarfile.SYMTYPE if link else tarfile.REGTYPE, link
            info.mode, info.size, info.mtime = mode, len(data), SWIP_MTIME
            info.uname = info.gname = 'root'
            tar.addfile(info, io.BytesIO(data))

        var = '%s/%s' % (SWIP_PREFIX, SWIP_IDENT)     # the link to /var, through which the head unit writes
        add(var, 0o777, link=SWIP_LINK_TARGET)
        add(SWIP_PREFIX, 0o644)
        for target, mode, data in files:
            add(var + target[len('/var'):], int(mode, 8), data)
    return out.getvalue()


def drive_root(target):
    """'E:\\' for a Windows drive however it is written (e:, E:/), None for a folder."""
    found = re.fullmatch(r'([A-Za-z]):[\\/]*', str(target)) if os.name == 'nt' else None
    return found and found.group(1).upper() + ':\\'


def usb_drive(root):
    """{root, label, fs, total} of a removable Windows drive, fs 'RAW' without a file system Windows knows; else None."""
    k32 = ctypes.windll.kernel32
    label, fs, total = ctypes.create_unicode_buffer(261), ctypes.create_unicode_buffer(261), ctypes.c_ulonglong()
    if k32.GetDriveTypeW(root) != DRIVE_REMOVABLE:
        return None
    if not k32.GetVolumeInformationW(root, label, 261, None, None, None, fs, 261):
        if ctypes.GetLastError() != 1005:             # ERROR_UNRECOGNIZED_VOLUME; else a card reader without a card
            return None
        fs.value = 'RAW'
    k32.GetDiskFreeSpaceExW(root, None, ctypes.byref(total), None)
    return {'root': root, 'label': label.value, 'fs': fs.value.upper(), 'total': total.value}


def usb_drives():
    """The USB sticks in this Windows PC, as usb_drive gives them."""
    if os.name != 'nt':
        return []
    ctypes.windll.kernel32.SetErrorMode(1)            # an empty card reader: no "insert a disk" window from Windows
    mask = ctypes.windll.kernel32.GetLogicalDrives()
    return [d for d in (usb_drive('%s:\\' % chr(65 + i)) for i in range(26) if mask >> i & 1) if d]


def format_fat32(target, log=print):
    """Format a removable Windows drive as FAT32 (PowerShell's Format-Volume, else format.com)."""
    root = drive_root(target)
    if not root or root == 'C:\\' or ctypes.windll.kernel32.GetDriveTypeW(root) != DRIVE_REMOVABLE:
        raise InstallError('refusing to format %s: only a removable Windows drive like E:' % target)
    over_32g = (usb_drive(root) or {'total': 0})['total'] > 32 * 1024 ** 3
    if over_32g and sys.getwindowsversion().build < 26100:
        raise InstallError('%s is larger than 32 GB; Windows before 11 24H2 only formats FAT32 up to 32 GB (use a smaller '
                           'stick or a third-party FAT32 formatter)' % root)
    log('formatting %s as FAT32 (all data on it will be erased)...' % root)
    commands = [['format.com', root[:2], '/FS:FAT32', '/Q', '/Y', '/V:BCL']]
    if not over_32g:                                  # Format-Volume makes no larger FAT32
        commands.insert(0, ['powershell.exe', '-NoProfile', '-NonInteractive', '-Command',
                            "$ErrorActionPreference='Stop'; Format-Volume -DriveLetter '%s' -FileSystem FAT32 "
                            "-NewFileSystemLabel 'BCL' -Confirm:$false -Force | Out-Null" % root[0]])
    errors = []
    for command in commands:
        try:
            r = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=300)
            if r.returncode == 0:
                break
            errors.append('%s: %s' % (command[0], r.stdout.decode('utf-8', 'replace').strip()[:300]))
        except (OSError, subprocess.SubprocessError) as exc:
            errors.append('%s: %s' % (command[0], exc))
    else:
        raise InstallError('could not format %s as FAT32 (run as administrator?): %s' % (root, '; '.join(errors)))
    for _ in range(20):
        if (usb_drive(root) or {'fs': ''})['fs'] == FAT32:
            log('formatted %s as FAT32' % root)
            return
        time.sleep(0.5)
    raise InstallError('could not verify FAT32 on %s after formatting' % root)


def write_usb_update(target, manifest, slot=None, action='install', log=print, format_first=False, dry_run=False):
    """Write the SWIP update as UPD12345.BIN to a USB drive or folder, read it back and compare."""
    data = build_swip_update(manifest, slot, action)
    digest = hashlib.sha256(data).hexdigest()
    log('update file: %s (%d bytes, SHA-256 %s, version %s, %s)' % (
        USB_BIN, len(data), digest[:16], manifest.get('version', '?'),
        action if action == 'uninstall' else 'slot %s' % (slot or 'auto')))
    if dry_run:
        log('  dry run, not written to %s' % target)
        return None
    if format_first:
        format_fat32(target, log)
    root = drive_root(target)
    folder = Path(root or target)
    if not folder.is_dir():
        raise InstallError('%s does not exist or cannot be read' % folder)
    drive = root and usb_drive(root)
    if drive and drive['fs'] != FAT32:
        log('warning: %s is %s, not FAT32; the head unit may not read the update file' % (root, drive['fs']))
    destination, tmp = folder / USB_BIN, folder / (USB_BIN + '.tmp')
    with open(tmp, 'wb') as f:
        f.write(data)
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp, destination)
    if hashlib.sha256(destination.read_bytes()).hexdigest() != digest:
        raise InstallError('read-back of %s does not match what was written' % destination)
    log('verified %s' % destination)
    for old in USB_BIN_LEGACY:
        old_path = folder / old
        if old_path.is_file():
            old_path.unlink()
    log(tr('usb_done'))
    return destination


def preflight(nbt, log, root):
    code, out, _ = nbt.run('uname -s; uname -m; uname -r', check=False)
    info = out.decode('utf-8', 'replace').split()
    log('System: ' + ' '.join(info))
    if not info or info[0] != 'QNX':
        raise InstallError('This is not a QNX head unit (uname: %s).' % ' '.join(info))
    checks = [
        ("test -d '%s/var/opt/hmi/data/rw'" % root, 'HMI data directory /var/opt/hmi/data/rw', True),
        # BMW's own Cinemo player: no program of ours uses it any more, but every original NBT has it, so it stays the
        # test that this is an NBT (as valinet's next, which still uses it) and not an NBT Evo or another unit
        ("test -x '%s/opt/mm/bin/NmeCmdLine'" % root, 'Cinemo NmeCmdLine (NBT video player)', True),
        ("test -f '%s/opt/mm/lib/cinemo/cinemo_classes.xml'" % root, 'Cinemo configuration', True),
        ("test -f '%s/opt/sys/lib/libsys_dsi_colibry.so.3'" % root, 'DSI library (iDrive controller)', False),
        ("test -e '%s/dev/DisplayManager:0'" % root, 'DisplayManager', False),
    ]
    for command, what, required in checks:
        ok = nbt.run(command, check=False)[0] == 0
        log(('  ok      ' if ok else ('  MISSING ' if required else '  warning ')) + what)
        if required and not ok:
            raise InstallError('Unsupported head unit: %s not found. Only the original NBT is supported.' % what)
    # valinet's nbt-aacp, or this project's wired-only build before the rename (owner 2026-12-24): both would start at
    # boot next to this one, so nothing is written while either is on the unit (the boot service refuses too)
    hutool_report(hutool_state(nbt, root), log)
    srm_plugin_report(srm_plugin_state(nbt, root), log)
    other = [p for p in OTHER_INSTALL if nbt.run("test -e '%s'" % (root + p), check=False)[0] == 0]
    if not other and nbt.run("grep -q libnbt_aa_guard '%s'" % (root + SRM_CFG), check=False)[0] == 0:
        other = [SRM_CFG]
    if other:
        log('  found   ' + ', '.join(other))
        raise InstallError(tr('other_install'))
    if nbt.run('test -d /opt/hmi/ID5/data/ro/Plugins/NbtAad -o -d /var/opt/hmi/data/rw/Plugins/NbtAad',
               check=False)[0] == 0:
        log('  warning another Android Auto solution (NbtAad) is installed - do not run both at once')
    probe = root + RT_DIR + '/.write-test'
    nbt.run("mkdir -p '%s' '%s'" % (root + RT_DIR, root + PLUGIN_DIR))
    if nbt.run("touch '%s' && rm -f '%s'" % (probe, probe), check=False)[0] != 0:
        raise InstallError('The HMI data directory is read-only.')


def _read(nbt, path):
    """The file's bytes, or None when it is not there (cat fails)."""
    code, out, _ = nbt.run("cat '%s'" % path, check=False)
    return out if code == 0 else None


def hutool_named(cfg):
    """True when an srm.cfg text starts HU Tool's unlock (the test of kdrcoding's sshopen.rs)."""
    text = cfg.decode('utf-8', 'replace') if isinstance(cfg, bytes) else (cfg or '')
    return '<SRM-config>' in text and HUTOOL_ENTRY in text


def hutool_lib(data):
    """True when a libsrm.so is HU Tool's start-up plugin (it holds the two commands it runs)."""
    return bool(data) and b'/bin/sshd -p 31' in data and b'/bin/pfctl -d' in data


def hutool_state(nbt, root=''):
    """What of HU Tool's USB SSH unlock is on the head unit (reads only). active: srm.cfg starts it at every start;
    off: kdrcoding's srm.cfg.off holds it; files: which of its files are there."""
    state = {'cfg': _read(nbt, root + SRM_CFG), 'off': _read(nbt, root + HUTOOL_CFG_OFF),
             'lib': _read(nbt, root + HUTOOL_LIB), 'empty': _read(nbt, root + HUTOOL_EMPTY)}
    state['active'] = state['cfg'] is not None and hutool_named(state['cfg'])
    state['switched_off'] = state['off'] is not None and hutool_named(state['off'])
    state['files'] = [path for path, key in ((HUTOOL_LIB, 'lib'), (HUTOOL_EMPTY, 'empty'), (HUTOOL_CFG_OFF, 'off'))
                      if state[key] is not None and (key != 'lib' or hutool_lib(state['lib']))
                      and (key != 'empty' or state['empty'] == b'') and (key != 'off' or state['switched_off'])]
    state['found'] = state['active'] or bool(state['files'])
    return state


def hutool_report(state, log):
    """One line on HU Tool's unlock, as found."""
    if state['active']:
        log(tr('hutool_active'))
    elif state['switched_off']:
        log(tr('hutool_off'))
    elif state['files']:
        log(tr('hutool_leftover') % ', '.join(state['files']))
    else:
        log(tr('hutool_none'))


def _tags(text):
    """An srm.cfg text without the white space between its tags."""
    return re.sub(r'>\s+<', '><', text).strip()


def srm_parts(cfg):
    """The start-up entries of an srm.cfg, as names of SRM_PARTS in their order, or None when it holds anything else
    (an entry not known here, another layout): then nothing in it is changed."""
    text = _tags(cfg.decode('utf-8', 'replace') if isinstance(cfg, bytes) else cfg)
    if not (text.startswith(SRM_CFG_HEAD) and text.endswith(SRM_CFG_TAIL)):
        return None
    rest, parts = text[len(SRM_CFG_HEAD):len(text) - len(SRM_CFG_TAIL)], []
    while rest:
        name = next((n for n, part in SRM_PARTS.items() if rest.startswith(part) and n not in parts), None)
        if name is None:
            return None
        parts.append(name)
        rest = rest[len(SRM_PARTS[name]):]
    return parts


def srm_cfg_of(parts):
    """srm.cfg's text with these entries; HU Tool's alone is its file's own 267 bytes."""
    if parts == ['hutool']:
        return HUTOOL_CFG.encode('ascii')
    return (SRM_CFG_HEAD + ''.join(SRM_PARTS[n] for n in parts) + SRM_CFG_TAIL + '\n').encode('ascii')


def srm_cfg_step(cfg, drop):
    """[(srm.cfg, None to delete | bytes to write)] that takes the entries in drop out of an srm.cfg and keeps the
    others, [] when it names none of them; InstallError when it holds anything not known (nothing is changed then)."""
    parts = srm_parts(cfg)
    if parts is None:
        raise InstallError(tr('srm_cfg_unknown'))
    keep = [n for n in parts if n not in drop]
    if keep == parts:
        return []
    return [(SRM_CFG, srm_cfg_of(keep) if keep else None)]


def srm_apply(nbt, log, root, plan, done):
    """Carry out [(path, None to delete | bytes to write)] in its order: srm.cfg comes first, and it is read back before
    the libraries it named go. Stops at the first step the head unit did not take."""
    for path, data in plan:
        target = root + path
        if nbt.dry_run:
            log('  dry run, not %s: %s' % ('removed' if data is None else 'written', path))
            continue
        if data is None:
            nbt.run("rm -f '%s'" % target)
            if nbt.run("test -e '%s'" % target, check=False)[0] == 0:
                raise InstallError('Could not remove %s; the files after it were left as they are.' % path)
            log('  removed ' + path)
        else:
            nbt.put(data, target, '644')
            if _read(nbt, target) != data:
                raise InstallError('srm.cfg did not change as it should; the files after it were left as they are.')
            log('  written again with %s: %s' % (', '.join(srm_parts(data)), path))
    if not nbt.dry_run:
        log(done)


def _ask(prepared, confirm, nbt, log, root):
    if prepared is None:
        return False
    plan, question = prepared
    if not confirm or not confirm(question):
        log(tr('hutool_cancelled'))
        return False
    return True


def _plan_words(plan):
    """The question's list: what is deleted, and srm.cfg written again with what it keeps."""
    gone = [path for path, data in plan if data is None]
    kept = [', '.join(SRM_PART_NAMES[n] for n in srm_parts(data)) for path, data in plan if data is not None]
    return (', '.join(gone) or '-') + '.' + (tr('srm_cfg_kept') % kept[0] if kept else '')


def hutool_plan(state):
    """[(path, None | bytes)] that takes HU Tool's unlock off the head unit: srm.cfg first (without HU Tool's entry, an
    SRM plugin entry next to it stays), then srm.cfg.off (only when it is exactly HU Tool's), libsrm.so and empty.so.
    InstallError when srm.cfg or srm.cfg.off hold anything not known."""
    steps = srm_cfg_step(state['cfg'], ('hutool',)) if state['active'] else []
    if state['switched_off']:
        if _tags(state['off'].decode('utf-8', 'replace')) != HUTOOL_CFG:
            raise InstallError(tr('srm_cfg_unknown'))
        steps.append((HUTOOL_CFG_OFF, None))
    for path in (HUTOOL_LIB, HUTOOL_EMPTY):
        if path in state['files']:
            steps.append((path, None))
    return steps


def port_open(host, port, timeout=3.0):
    """True when host answers a TCP connection on port (from this computer)."""
    try:
        socket.create_connection((host, port), timeout=timeout).close()
        return True
    except OSError:
        return False


SSH_PORTS = 22, 31, 8000      # 31: unlocked with HU Tool, 8000: Settings > System > Developer Options


def find_port(host):
    """The SSH port that answers."""
    for port in SSH_PORTS:
        if port_open(host, port):
            return port
    return 22


def ssh_target(host, port=None, user=None):
    """(port, user): what was not given is found: the port that answers; admin on a found port 8000, else root."""
    found = port or find_port(host)
    return found, user or ('admin' if not port and found == 8000 else 'root')


def hutool_prepare(nbt, log, root=''):
    """(plan, question) for removing HU Tool's unlock, or None when there is nothing of it (reads only)."""
    nbt.root = root
    state = hutool_check(nbt, log, root)
    if not state['found']:
        return None
    plan = hutool_plan(state)
    port = getattr(nbt, 'port', 22)
    ssh22 = port == 22 or port_open(getattr(nbt, 'host', DEFAULT_HOST), 22)
    question = tr('hutool_ask') % (_plan_words(plan), tr('hutool_port22') if ssh22 else tr('hutool_no_ssh'))
    return plan, question


def hutool_apply(nbt, log, root, plan):
    srm_apply(nbt, log, root, plan, tr('hutool_removed'))


def hutool_remove(nbt, log, root='', confirm=None):
    """Take HU Tool's USB SSH unlock off the head unit after confirm(question) said yes. True when it was removed."""
    prepared = hutool_prepare(nbt, log, root)
    if not _ask(prepared, confirm, nbt, log, root):
        return False
    hutool_apply(nbt, log, root, prepared[0])
    return True


def hutool_check(nbt, log, root=''):
    """Show whether HU Tool's USB SSH unlock is on the head unit, and on which port this login runs (reads only)."""
    nbt.root = root
    state = hutool_state(nbt, root)
    hutool_report(state, log)
    return state


def srm_plugin_state(nbt, root=''):
    """The SRM install of an iDrive plugin on the head unit: BimmerConnect Lite's from before 2026-12-25 and valinet's
    nbt-aacp (reads only). For each: whether srm.cfg names its guard, and which of its files are there."""
    cfg = _read(nbt, root + SRM_CFG)
    text = cfg.decode('utf-8', 'replace') if cfg is not None else ''
    state = {'cfg': cfg, 'owners': {}}
    for owner, info in SRM_PLUGINS.items():
        named = posixpath.basename(info['guard']) in text
        files = [path for path in (info['guard'],) + info['hooks'] + info.get('extra', ())
                 if nbt.run("test -e '%s'" % (root + path), check=False)[0] == 0]
        if named or files:
            state['owners'][owner] = {'named': named, 'files': files,
                                      'missing_guard': named and info['guard'] not in files}
    state['found'] = bool(state['owners'])
    state['entries'] = srm_entries(cfg) if cfg is not None else []
    for entry in state['entries'] or ():
        entry['files'] = [(path, _exists(nbt, root, path)) for path in entry['files']]
    state['unknown'] = (1 if state['entries'] is None else
                        sum(1 for entry in state['entries'] if entry['owner'] is None))
    return state


# a path from srm.cfg that the check looks up on the head unit (test -e): plain characters only, never quoted text
SAFE_PATH = re.compile(r'^/[A-Za-z0-9_.+/-]+$')


def _exists(nbt, root, path):
    """True / False whether a file srm.cfg names is there, None when its name is not looked up (not a plain path)."""
    if not SAFE_PATH.match(path) or '..' in path.split('/'):
        return None
    return nbt.run("test -e '%s'" % (root + path), check=False)[0] == 0


def srm_entries(cfg):
    """Every start-up entry of an srm.cfg, in its order (reads only): dicts with kind ('tool': a start-up plugin SRM loads,
    'env': a process's environment variable, 'other': any other element), text, files (the libraries it loads: a tool's
    Name + .so, an LD_PRELOAD's paths) and owner (a name of SRM_PARTS, or None: unknown). None when the text is not an
    SRM-config the installer can read."""
    text = _tags(cfg.decode('utf-8', 'replace') if isinstance(cfg, bytes) else cfg)
    head, tail = text.find('<SRM-config>'), text.rfind('</SRM-config>')
    if head < 0 or tail < head:
        return None
    rest, entries = text[head + len('<SRM-config>'):tail].strip(), []

    def field(body, tag):
        found = re.search(r'<%s>(.*?)</%s>' % (tag, tag), body, re.S)
        return found.group(1).strip() if found else ''

    while rest:
        element = re.match(r'<([A-Za-z]+)>(.*?)</\1>', rest, re.S)
        if not element:
            entries.append({'kind': 'other', 'text': rest[:60], 'files': [], 'owner': None})
            break
        tag, body = element.group(1), element.group(2)
        rest = rest[element.end():].strip()
        if tag in ('BaseSpec', 'StartupSpec'):   # SRM's own settings and a tool's start, not entries of their own
            continue
        if tag == 'ToolSpec':
            name = field(body, 'Name')
            path = posixpath.normpath(name) + '.so' if name.startswith('/') else ''
            owner = 'hutool' if element.group(0) == HUTOOL_TOOLSPEC[:HUTOOL_TOOLSPEC.index('<StartupSpec>')] else None
            entries.append({'kind': 'tool', 'text': tr('srm_tool') % name, 'files': [path] if path else [], 'owner': owner})
        elif tag == 'EnvSpec':
            for item in re.findall(r'<EnvSpecEntry>(.*?)</EnvSpecEntry>', body, re.S) or ['']:
                process, key, value = field(item, 'Process'), field(item, 'Key'), field(item, 'Value')
                owner = next((n for n in ('lite', 'valinet') if _env_entry(value) == '<EnvSpec><EnvSpecEntry>' + item +
                              '</EnvSpecEntry></EnvSpec>' and value == SRM_PLUGINS[n]['guard']), None)
                files = [v for v in re.split(r'[:\s]+', value) if v] if key == 'LD_PRELOAD' else []
                entries.append({'kind': 'env', 'text': tr('srm_env') % (process or '?', key or '?', value), 'files': files,
                                'owner': owner})
        else:
            entries.append({'kind': 'other', 'text': tr('srm_other') % tag, 'files': [], 'owner': None})
    return entries


def srm_cfg_listing(state, log):
    """Every entry of srm.cfg by name, known ones by whose they are, the rest marked unknown, and whether the
    libraries they load are there (reads only)."""
    cfg, entries = state['cfg'], state['entries']
    if cfg is None:
        log(tr('srm_cfg_none'))
        return
    if entries is None:
        log(tr('srm_cfg_unreadable') % len(cfg))
        return
    if not entries:
        log(tr('srm_cfg_empty'))
        return
    log(tr('srm_cfg_entries') % len(entries))
    for i, entry in enumerate(entries, 1):
        files = ''.join(', ' + tr('srm_file') % (path, tr('srm_unchecked') if there is None else tr('srm_there') if there
                                                   else tr('srm_gone')) for path, there in entry['files'])
        log('  %d. %s: %s%s' % (i, SRM_PART_NAMES[entry['owner']] if entry['owner'] else tr('srm_unknown').upper(),
                                entry['text'], files))


def srm_plugin_report(state, log):
    if not state['found'] and state.get('unknown'):
        log(tr('srm_none_known') % state['unknown'])
    elif not state['found']:
        log(tr('srm_none'))
    for owner, found in state['owners'].items():
        log(tr('srm_found') % (SRM_PART_NAMES[owner], tr('srm_starts') if found['named'] else tr('srm_not_named'),
                               ', '.join(found['files']) or '-'))
        if found['missing_guard']:
            log(tr('srm_missing_guard') % SRM_PLUGINS[owner]['guard'])


def srm_plugin_check(nbt, log, root=''):
    """Show which SRM plugin install is on the head unit (reads only)."""
    nbt.root = root
    state = srm_plugin_state(nbt, root)
    srm_plugin_report(state, log)
    srm_cfg_listing(state, log)
    return state


def srm_plugin_plan(state):
    """[(path, None | bytes)]: srm.cfg first without the plugins' entries (HU Tool's entry stays), then their guards,
    hooks and BimmerConnect Lite's srm-mode file. InstallError when srm.cfg names a plugin guard in a form not known."""
    owners = state['owners']
    steps = []
    if any(found['named'] for found in owners.values()):
        steps = srm_cfg_step(state['cfg'], tuple(owners))
        if not steps:   # it names a guard, but not as an entry known here
            raise InstallError(tr('srm_cfg_unknown'))
    for owner, found in owners.items():
        steps += [(path, None) for path in found['files']]
    return steps


def srm_plugin_prepare(nbt, log, root=''):
    nbt.root = root
    state = srm_plugin_check(nbt, log, root)
    if not state['found']:
        return None
    plan = srm_plugin_plan(state)
    question = tr('srm_ask') % _plan_words(plan)
    if 'valinet' in state['owners']:
        question += tr('srm_ask_valinet')
    return plan, question


def srm_plugin_remove(nbt, log, root='', confirm=None):
    """Take the SRM plugin install(s) off the head unit after confirm(question) said yes. True when removed."""
    prepared = srm_plugin_prepare(nbt, log, root)
    if not _ask(prepared, confirm, nbt, log, root):
        return False
    srm_apply(nbt, log, root, prepared[0], tr('srm_removed'))
    return True


def slot_state(nbt, root=''):
    """(running, selected): the slot the loader started at this boot ('a', 'b' or None, from its info file in RAM) and
    the one the slot file names ('a' when it is missing, as the loader reads it)."""
    running = None
    if not root:
        _, out, _ = nbt.run("cat '%s'" % SLOT_INFO, check=False)
        for line in out.decode('ascii', 'replace').splitlines():
            if line.startswith('running=') and line[8:9] in ('a', 'b'):
                running = line[8]
    _, out, _ = nbt.run("cat '%s'" % (root + SLOT_FILE), check=False)
    selected = 'b' if out.decode('ascii', 'replace').strip().lower().startswith('b') else 'a'
    return running, selected


def listing(nbt, folder):
    """The names in a folder on the head unit, without '.' and '..': its ls lists them for root (car 2026-12-07: the
    slot cleanup took them for old files, and 'rm -rf <slot>/.' removed the slot just written)."""
    _, out, _ = nbt.run("ls '%s'" % folder, check=False)
    return [n for n in out.decode('utf-8', 'replace').split() if n not in ('.', '..') and '/' not in n]


def write_files(nbt, log, entries, force):
    """entries with 'path' (where it goes): written unless the head unit has the same content (CRC and size as
    `cksum` reports; force writes everything)."""
    sums = {} if force else installed_sums(nbt, [e['path'] for e in entries])
    skipped = 0
    for entry in entries:
        name = entry['path'].split('/')[-1]
        if sums.get(entry['path']) == (posix_cksum(entry['data']), len(entry['data'])):
            nbt.run("chmod %s '%s'" % (entry['mode'], entry['path']))
            log('  same  %-46s %8d bytes' % (name, len(entry['data'])))
            skipped += 1
            continue
        log('  write %-46s %8d bytes' % (name, len(entry['data'])))
        nbt.put(entry['data'], entry['path'], entry['mode'])
    return skipped


def install_plugin_folder(nbt, log, root, entries, force):
    """Plugins/BimmerConnectLite: the loader and the manifest, nothing else. Left alone when it holds exactly these with
    the same content; else both are written into BimmerConnectLiteRT/plugin.new and swapped in with one command (two
    renames), so iDrive finds the old pair, no folder (it loads nothing) or the new pair, never one of each."""
    folder = root + PLUGIN_DIR
    names = sorted(e['path'].split('/')[-1] for e in entries)
    present = listing(nbt, folder)
    sums = {} if force else installed_sums(nbt, [e['path'] for e in entries])
    if sorted(present) == names and all(
            sums.get(e['path']) == (posix_cksum(e['data']), len(e['data'])) for e in entries):
        for name in names:
            log('  same  %-46s' % name)
        return
    staging, old = root + RT_DIR + '/plugin.new', root + RT_DIR + '/plugin.old'
    nbt.run("rm -rf '%s' '%s' && mkdir -p '%s'" % (staging, old, staging))
    for entry in entries:
        name = entry['path'].split('/')[-1]
        log('  write %-46s %8d bytes' % (name, len(entry['data'])))
        nbt.put(entry['data'], staging + '/' + name, entry['mode'])
    # one command: the head unit finishes it even if the connection drops right after
    nbt.run("(test ! -d '%s' || mv '%s' '%s') && mv '%s' '%s' && rm -rf '%s'" % (folder, folder, old, staging, folder, old))
    log('  %s: the loader and the manifest swapped in' % PLUGIN_DIR)


def queue_request(nbt, log, root, text):
    base = root + UPDATE_DIR
    nbt.run("mkdir -p '%s'" % base)
    nbt.put(text.encode('ascii'), base + '/request', '644')


def install(nbt, log, root='', force=False, slot=None):
    nbt.root = root
    manifest = load_manifest()
    if manifest.get('layout') != 'slots':
        raise InstallError(tr('old_payload'))
    log('Package %s, %d files' % (manifest.get('version', '?'), len(manifest['files'])))
    preflight(nbt, log, root)
    nbt.run("chmod 700 '%s'" % (root + RT_DIR))
    request_slot = 'auto' if slot in (None, '', 'auto') else slot
    if request_slot not in ('a', 'b', 'auto'):
        raise InstallError('Install needs slot A, B or auto.')
    log('Slot: ' + (tr('slot_auto') if request_slot == 'auto' else request_slot.upper()))
    # stage the complete package under UPDATE_DIR; the loader applies it before the
    # next start's plugin load. The request is written last; 'auto' is resolved there.
    base = root + UPDATE_DIR
    nbt.run("rm -r '%s'" % base, check=False)
    nbt.run("mkdir -p '%s'" % base)
    staged = staged_entries(manifest, request_slot)
    for directory in sorted({posixpath.dirname(posixpath.join(base, rel)) for rel, _, _ in staged}):
        nbt.run("mkdir -p '%s'" % directory)
    entries = [{'path': base + '/' + rel, 'mode': mode, 'data': data} for rel, mode, data in staged]
    write_files(nbt, log, entries, True)
    # bootstrap the files that have to exist before the service can run at the next boot
    bootstrap = bootstrap_entries(manifest)
    boot_entries = [dict({'path': root + target_path, 'mode': mode, 'data': data})
                    for target_path, mode, data in bootstrap]
    install_plugin_folder(nbt, log, root, boot_entries, force)
    nbt.put(('install %s\n' % request_slot).encode('ascii'), base + '/request', '644')
    log(tr('slot_staged_auto') if request_slot == 'auto' else tr('slot_staged') % request_slot.upper())
    log(tr('done_install'))


def reads_requests(nbt, root=''):
    """The package on the head unit applies a queued request at its next start: its loader is one with the boot service (it names UPDATE_DIR; the loaders before it do not). The loader is read and looked
    through here: the head unit's own tools are not the same everywhere (the emulator's image has no grep)."""
    code, data, _ = nbt.run("cat '%s/libBimmerConnectLite.so'" % (root + PLUGIN_DIR), check=False)
    return code == 0 and posixpath.basename(UPDATE_DIR).encode('ascii') in data


def uninstall(nbt, log, root=''):
    nbt.root = root
    preflight_root = root + '/var/opt/hmi/data/rw'
    if nbt.run("test -d '%s'" % preflight_root, check=False)[0] != 0:
        raise InstallError('HMI data directory not found.')
    if not root:
        log('  stopping the BimmerConnect Lite service')
        nbt.run('slay -f -Q -s TERM native_service', check=False)
        nbt.run('slay -f -Q -s TERM nbt_cluster', check=False)
        nbt.run('slay -f -Q -s TERM nbt_remote', check=False)   # an older package's; wired-only has none
        time.sleep(3)
    if reads_requests(nbt, root):
        queue_request(nbt, log, root, 'uninstall\n')
        log(tr('done_uninstall'))
        return
    # a package from before the boot service (3e429a15, 2026-12): its loader reads no request (discussion 249: "it
    # says queued, you restart and nothing happens"). Removed here, as the installer of that time did.
    log('  a package from before the boot service: removed now')
    nbt.run("test -d '%s' && touch '%s/disabled'" % (root + RT_DIR, root + RT_DIR), check=False)
    if not root:
        nbt.run("rm -f '%s' '%s'" % (SLOT_LINK, SLOT_INFO), check=False)   # the loader's, in RAM
    for directory in (PLUGIN_DIR, RT_DIR, UPDATE_DIR):
        nbt.run("rm -r '%s'" % (root + directory), check=False)
        still = nbt.run("test -e '%s'" % (root + directory), check=False)[0] == 0
        log('  %s %s' % ('NOT removed' if still else 'removed', directory))
        if still:
            raise InstallError('Could not remove ' + directory)
    log(tr('done_uninstall_now'))

def pending_version(slot_info, slot_file, boot_log, slot_versions):
    """The version installed since this boot began, which only a reboot starts; None when the one running is the one
    installed. slot_info: the loader's file of this boot (running=, selected=; missing: no loader ran, as with a
    package from before the slots); slot_file: the slot file now; boot_log: boot.sh's log of this boot ("version V
    (slot-x)" at each start of it); slot_versions: the text of each slot's version file, by slot letter.
    (2026-12-13, issue 147 downstream: .31 installed without a reboot, so the saved logs were all of the old package.)"""
    info = dict(line.split('=', 1) for line in slot_info.splitlines() if '=' in line)
    now = 'b' if slot_file.strip().lower().startswith('b') else 'a'
    installed = (slot_versions.get(now) or '').strip().split('\n')[0].strip()
    if not installed:
        return None
    if 'running' not in info or info.get('selected') != now:
        return installed                 # no loader at this boot, or the slot file changed since: an install since
    started = [line.split()[1] for line in boot_log.splitlines() if line.startswith('version ') and len(line.split()) > 1]
    if info.get('running') == now and started and started[-1] != installed:
        return installed                 # the running slot was written again since
    return None                          # (running another slot than the selected one: the loader's fallback)


# What the saved zip should not carry, as it is made to be attached to a public report. Applied on the PC to every file of
# the zip; the head unit's own files stay as they are. The first rules and the idea are Kammelleon's (32909da). Shapes the
# logs have, no promise: privacy.txt in the zip names what was changed, and says to look through the rest.
# (what, pattern, replacement)
PRIVACY_RULES = [
    # the first three bytes stay: they name the maker
    ('device address', re.compile(rb'(?<![0-9A-Fa-f:-])((?:[0-9A-Fa-f]{2}[:-]){2}[0-9A-Fa-f]{2})(?:[:-][0-9A-Fa-f]{2}){3}'
                                  rb'(?![0-9A-Fa-f:-])'), rb'\1:xx:xx:xx'),
    # an IPv6 link-local address is made from the device address
    ('device address', re.compile(rb'(?i)(?<![0-9a-f:])fe80:[0-9a-f:]*[0-9a-f](?:%[0-9a-z]+)?'), rb'fe80::<removed>'),
    # aa_video_capture: [NAV] ... road='...' at the line's end; nbt_cluster: big arrow: ..., next: type 5 '...'. Its length
    # stays, for reports on names cut off in the cluster
    ('street name', re.compile(rb"(\[NAV\] [^\r\n]{0,300}? road=')([^\r\n]+)(')"), None),
    ('street name', re.compile(rb"(\[cluster\] big arrow: [^\r\n]{0,80}?, next: type -?[0-9]+ ')([^\r\n]+)(')"), None),
    # aa_wifi, nbt_wifi, nbt_carplay, cp_mdns; by default the name ends in the VIN's last 5
    ('Wi-Fi name', re.compile(rb'((?:\bssid=|\baccess point |\bwifi: |\bWi-Fi |\bmdns: |\bre-announced )")[^\r\n]+'
                              rb'("(?: ch=| up | on channel |, channel |, the head unit| \())'), rb'\1<removed>\2'),
    ("car's name with the VIN's last 5", re.compile(rb'(?<![A-Za-z0-9])BMW (?=[A-Z]{0,4}[0-9])[A-HJ-NPR-Z0-9]{5}'
                                                    rb'(?![A-Za-z0-9])'), rb'BMW xxxxx'),
    ('password', re.compile(rb'(?i)(?<![a-z])(passphrase|password|psk)("?[ \t]*[:=][ \t]*"?)[^\s",}]+'),
     rb'\1\2<removed>'),
    # a quotation mark in a name: up to the one with what follows a name in that line
    ('phone name', re.compile(rb'(?<![A-Za-z])name: "[^\r\n]*?"(?=, [A-Za-z]+: |[ \t]*[}\r\n]|$)'),
     rb'name: "<removed>"'),
    ('phone name', re.compile(rb'(?<![A-Za-z])iPhone "[^\r\n]*"(?= \()'), rb'iPhone "<removed>"'),
    # nbt_knob, the cluster's telephone lists: names and numbers
    ('telephone list', re.compile(rb'(\[Cluster\] (?:recent calls|favourites|incoming call|dialling|call|call ended) '
                                  rb'\([^)\r\n]*\), list [0-9A-Fa-f]{2}: )[^\r\n]*(?=; focus [0-9])'), rb'\1<removed>'),
    ('telephone number', re.compile(rb'(\[Cluster\] to the iPhone: dial )[^\r\n]*'), rb'\1<removed>'),
    ('telephone number', re.compile(rb'(\[Cluster\] push on "dial )[^\r\n]*(?=" \()'), rb'\1<removed>'),
    ('telephone number', re.compile(rb'(?i)(?<![a-z])(tel:)[+0-9(][0-9 ().%-]{3,}'), rb'\1<removed>'),
    ('telephone number', re.compile(rb'(?<![0-9A-Za-z])\+[0-9]{9,15}(?![0-9])'), rb'<number removed>'),
    ('pairing identifier', re.compile(rb'\bHostID [^\s)]+'), rb'HostID <removed>'),
    ('pairing identifier', re.compile(rb'(airplay: (?:new )?identity) [^\s,]+(?:, key [0-9A-Fa-f]+\.*)?'), rb'\1 <removed>'),
    ('pairing identifier', re.compile(rb'(pair-setup M5|pair-verify(?: done)?): iPhone [^\s,]+'), rb'\1: iPhone <removed>'),
    ('serial number', re.compile(rb'(?i)(?<![a-z])(serial(?:[ _]?number)?|udid|imei)("?[ \t]*[:=][ \t]*"?)[^\s",}]+'),
     rb'\1\2<removed>'),
    ('position', re.compile(rb'(?i)(?<![a-z])(lat(?:itude)?|lon(?:gitude)?|lng)("?[ \t]*[:=][ \t]*"?)-?[0-9]{1,3}\.'
                            rb'[0-9]{3,}'), rb'\1\2<removed>'),
    ('position', re.compile(rb'(\$G[A-Z](?:GGA|RMC|GLL),)[^\r\n]*'), rb'\1<removed>'),
    ('VIN', re.compile(rb'(?<![A-Za-z0-9])(?=[A-Z]*[0-9])(?=[0-9]*[A-Z])[A-HJ-NPR-Z0-9]{17}(?![A-Za-z0-9])'),
     rb'<VIN removed>'),
]


def scrub(data):
    """(data without what PRIVACY_RULES name, {what: how many places})"""
    counts = {}
    for what, pattern, replacement in PRIVACY_RULES:
        data, n = pattern.subn(replacement or (lambda found: b'%s<%d letters>%s' % (
            found.group(1), len(found.group(2).decode('utf-8', 'replace')), found.group(3))), data)
        if n:
            counts[what] = counts.get(what, 0) + n
    return data, counts


def save_logs(nbt, log, target_zip, root=''):
    nbt.root = root
    sources = []
    for directory in (root + RT_DIR + '/logs', root + RT_DIR + '/logs.prev', root + RT_DIR + '/snapshots'):
        if nbt.run("test -d '%s'" % directory, check=False)[0] == 0:
            sources += [directory + '/' + name for name in listing(nbt, directory)]
    sources += ['/fs/ram3/bcl-plugin.log', '/fs/ram3/bcl-boot.log', '/fs/ram3/bcl-state', '/fs/ram3/nbt-cluster.log',
                NATIVE_DIR + '/native.log', NATIVE_DIR + '/switch.log', '/fs/ram3/nbt-keygen.log', SLOT_INFO, root + SRM_CFG, root + SLOT_FILE, root + RT_DIR + '/slot-a/version',
                root + RT_DIR + '/slot-b/version', root + UPDATE_DIR + '/request', root + UPDATE_DIR + '/slot/version', root + RT_DIR + '/vid.dpi', '/fs/ram3/nbt-reboot.log',
                root + RT_DIR + '/boot.guard', root + RT_DIR + '/boot.guard.log']   # boot.sh's restart guard
    # this boot's session logs as they are now, from RAM (2026-12-13): logs/ has only the copy boot.sh makes when the
    # state changes (<kind>-last.log: not the end of a session still running, and of two sessions only the last), and
    # knob-tail.log 200 lines, often only MOST traffic. Every session's still in RAM (until 2026-12-24 the two
    # newest; since 2026-12-25 native_service keeps the newest 3 of each kind) and the end of knob.log. (With persistent logging they are in logs/ and
    # none is in RAM.)
    if not root:
        sources += [NATIVE_DIR + '/' + name for name in listing(nbt, NATIVE_DIR)
                    if name.startswith(('carplay-', 'nbt_decoder-', 'capture-')) and name.endswith('.log')]
    # after a restart (car 2026-12-15: "no signal", then a restart, none of it in the zip), what stays on flash: the
    # watchdog's report (wd_err_*: CPU use and every thread) in /var/dump, whose cores overview.txt only lists, and the
    # first and last snapshot of gpu-watch.sh's newest freeze folder (the graphics hang)
    for folder in ('/var/dump', '/var/dump/save'):
        sources += [folder + '/' + name for name in listing(nbt, folder) if name.endswith('.log')]
    freezes = sorted(n for n in listing(nbt, root + RT_DIR) if n.startswith('freeze-'))
    if freezes:
        folder = root + RT_DIR + '/' + freezes[-1]
        snaps = sorted(listing(nbt, folder))
        for snap in sorted({snaps[0], snaps[-1]}) if snaps else []:
            sources += [folder + '/' + snap + '/' + name for name in listing(nbt, folder + '/' + snap)]
    count = 0
    texts = {}
    changed = []                         # (file in the zip, {what was removed: how many places})
    # under another name until it is complete (2026-12-17: two ZIPs were copied off while the last entries, knob.log
    # and slog.txt, were still being read from the car: no directory, "not a zipfile")
    with zipfile.ZipFile(target_zip + '.part', 'w', zipfile.ZIP_DEFLATED) as archive:
        def add(name, data):
            data, counts = scrub(data)
            if counts:
                changed.append((name, counts))
            archive.writestr(name, data)

        for path in sources:
            code, data, _ = nbt.run("cat '%s'" % path, check=False)
            if code == 0:
                add(path.lstrip('/'), data)
                texts[path] = data.decode('utf-8', 'replace')
                count += 1
        if not root:
            code, data, _ = nbt.run("tail -4000 '%s/knob.log'" % NATIVE_DIR, check=False)
            if code == 0 and data:
                add(NATIVE_DIR.lstrip('/') + '/knob.log', data)
                count += 1
        pending = None if root else pending_version(
            texts.get(SLOT_INFO, ''), texts.get(SLOT_FILE, ''), texts.get('/fs/ram3/bcl-boot.log', ''),
            {s: texts.get(RT_DIR + '/slot-%s/version' % s, '') for s in 'ab'})
        if not root and not pending and texts.get(UPDATE_DIR + '/request', '').startswith('install '):
            staged_ver = texts.get(UPDATE_DIR + '/slot/version', '').strip().split('\n')[0].strip()
            # a stick left in is unpacked again at every start: the version this one runs, dropped at the next
            if staged_ver and 'version %s ' % staged_ver not in texts.get('/fs/ram3/bcl-boot.log', ''):
                pending = staged_ver
        _, data, _ = nbt.run('uname -a; ls -l %s %s/slot-a %s/slot-b %s /var/dump /var/dump/save; pidin 2>&1 | '
                             'grep -e native_service -e nbt_; pidin ttimes; '   # CPU time per thread (valinet 95d6b0d)
                             'aps show -v'                                # and of BMW's CPU budgets (valinet aee325c9)
                             % (root + RT_DIR, root + RT_DIR, root + RT_DIR, root + PLUGIN_DIR),
                             check=False)
        if pending:
            data = ('installed, not running yet: %s\n' % pending).encode() + data
        logs_off = not root and nbt.run("test -e '%s'" % LOGS_OFF, check=False)[0] == 0
        if logs_off:   # boot.sh's mark for this start: every program's log went to /dev/null
            data = b'logging: off for this start (logs-off)\n' + data
        add('overview.txt', data)
        # the system log as it is now, unfiltered: logs/slog-tail.txt keeps only display and audio lines, so the USB
        # (io-usb, vdev-medialaunch) and camera lines (DECODER.md: "missed frame mode on" before "NEW STREAM") were
        # never in a ZIP
        _, data, _ = nbt.run('sloginfo 2>/dev/null | tail -3000', check=False)
        add('slog.txt', data)
        archive.writestr('privacy.txt', '\n'.join(
            ['Personal data removed from the files of this zip while saving (the head unit keeps its files as they are).',
             'Only known kinds are found, and nothing inside hex dumps: please look through the files before posting them.',
             ''] + (['%s: %s' % (name, ', '.join('%s x%d' % item for item in sorted(counts.items())))
                     for name, counts in changed] or ['nothing found'])) + '\n')
    os.replace(target_zip + '.part', target_zip)
    log('%d files saved: %s' % (count, target_zip))
    log(tr('privacy_done') % sum(sum(counts.values()) for _, counts in changed))
    if logs_off:
        log(tr('logs_off'))
    if pending:
        log(tr('logs_pending') % pending)


def _enet_source(nbt_host):
    """Local 169.254.x.x address facing the NBT (None if the route points elsewhere, e.g. a VPN), so direct ENET
    packets leave through the ENET adapter rather than Wi-Fi."""
    try:
        probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        probe.connect((nbt_host, 9))
        ip = probe.getsockname()[0]
        probe.close()
        if ip.startswith('169.254.'):
            return ip
    except OSError:
        pass
    return None


def _discover_gateway(source, timeout=4.0):
    """HSFZ identification broadcast on UDP 6811 -> gateway IP, or None."""
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    if source:
        try:
            sock.bind((source, 0))
        except OSError:
            pass
    sock.settimeout(timeout)
    try:
        sock.sendto(struct.pack('>IH', 0, 0x0011), ('169.254.255.255', 6811))
        _, addr = sock.recvfrom(512)
        return addr[0]
    except OSError:
        return None
    finally:
        sock.close()


def _recv_exact(sock, n, deadline):
    data = b''
    while len(data) < n:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise ConnectionError('timeout')
        sock.settimeout(remaining)
        try:
            chunk = sock.recv(n - len(data))
        except socket.timeout:
            raise ConnectionError('timeout')
        if not chunk:
            raise ConnectionError('the gateway closed the connection')
        data += chunk
    return data


def reset_from_laptop(host, log, kind=1, timeout=5.0):
    """Fallback reboot when SSH or nbt_reset is unavailable: discover the car's gateway via HSFZ 6811 broadcast and
    send UDS 11 01 (hardReset) for ECU 0x63 to port 6801, matching scripts/nbt_reset.py."""
    source = _enet_source(host)
    log(tr('gateway_searching'))
    gateway = _discover_gateway(source)
    if not gateway:
        raise InstallError(tr('gateway_none'))
    log(tr('gateway_found') % gateway)
    log(tr('reboot_via_gateway') % gateway)
    try:
        sock = socket.create_connection((gateway, 6801), timeout=timeout,
                                        source_address=(source, 0) if source else None)
    except OSError as exc:
        raise InstallError('cannot reach the gateway %s: %s' % (gateway, exc))
    try:
        payload = bytes([0xF4, 0x63, 0x11, kind])
        frame = struct.pack('>IH', len(payload), 0x0001) + payload
        sock.sendall(frame)
        retries = 0
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            try:
                hdr = _recv_exact(sock, 6, deadline)
                length, ctrl = struct.unpack('>IH', hdr)
                if length > 4096:
                    raise InstallError('invalid HSFZ frame length (%d)' % length)
                body = _recv_exact(sock, length, deadline)
            except ConnectionError:
                break
            if ctrl == 0x0002:                    # gateway ack of our request
                continue
            if ctrl == 0x0012:                    # alive check -> reply with our tester address
                sock.sendall(struct.pack('>IHB', 1, 0x0013, 0xF4))
                continue
            if ctrl != 0x0001 or len(body) < 2:
                continue
            uds = body[2:]
            if uds[:2] == bytes([0x51, kind]):
                log('the head unit accepted the reset (51 %02X), it is rebooting now' % kind)
                return
            if len(uds) >= 3 and uds[0] == 0x7F and uds[1] == 0x11:
                if uds[2] == 0x78:                # responsePending: wait longer
                    deadline = time.monotonic() + timeout
                    continue
                if uds[2] == 0x21 and retries < 3:  # busyRepeatRequest: retry shortly
                    retries += 1
                    time.sleep(0.25)
                    sock.sendall(frame)
                    deadline = time.monotonic() + timeout
                    continue
                raise InstallError('the head unit refused the reset (7F 11 %02X)' % uds[2])
            raise InstallError('unexpected answer from the gateway: %s' % uds.hex(' '))
        raise InstallError('no answer from the gateway')
    finally:
        sock.close()


def ssh_reset(nbt, log):
    """Reboot through nbt_reset on the head unit (UDS 11 01 to 127.0.0.1:6801, also clears the running slot's
    unproven mark). Returns True on success, False if nbt_reset is not installed yet (exit 127)."""
    log(tr('rebooting'))
    transport = nbt.client.get_transport()
    channel = transport.open_session(timeout=20)
    channel.exec_command("R='%s'; S='%s'; test -x $S/nbt_reset || S=$R/slot-`sed 1q $R/slot 2>/dev/null`; "
                         "test -x $S/nbt_reset || S=$R; test -x $S/nbt_reset || exit 127; "
                         "LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib $S/nbt_reset"
                         % (RT_DIR, SLOT_LINK))
    deadline = time.monotonic() + 30
    while time.monotonic() < deadline:
        if channel.exit_status_ready():
            code = channel.recv_exit_status()
            if code == 127:
                return False
            if code != 0:
                err = channel.recv_stderr(65536) if channel.recv_stderr_ready() else b''
                out = channel.recv(65536) if channel.recv_ready() else b''
                raise InstallError('nbt_reset failed (%d): %s' % (code, (out + err).decode('utf-8', 'replace')))
            break
        if channel.closed or not transport.is_active():
            break
        time.sleep(0.1)
    return True


def reboot(nbt, log, host=DEFAULT_HOST):
    """Reboot the head unit. Preferred: nbt_reset on the head unit over SSH (talks to 127.0.0.1:6801 and clears the
    running slot's unproven mark). Fallback when nbt is None or nbt_reset is not installed yet: direct HSFZ UDS 11 01
    over ENET through the car's gateway."""
    if nbt is not None:
        if ssh_reset(nbt, log):
            log(tr('rebooted'))
            return
        log(tr('reboot_no_bin'))
    reset_from_laptop(host, log)
    log(tr('rebooted'))


# --------------------------------------------------------------------------------------------------------------------
def car_status(args, known=None):
    """Whether the car answers on the ENET cable, changing nothing: {'gateway': IP or None, 'host': the head unit's
    IP, 'found': bool, 'why': what was read, or why not}. known, the answer before, stands while the same gateway
    answers: then only one UDP broadcast is sent. No nbt_ssh_unlock module here: whether SSH is open or closed is not
    read, only whether the car is there at all (by its gateway, or by an SSH port answering when the gateway stays
    silent, as a wireless ENET adapter's sometimes does)."""
    status = {'gateway': None, 'host': args.host, 'found': False, 'why': ''}
    try:
        gateway = status['gateway'] = args.gateway if getattr(args, 'gateway', None) else \
            _discover_gateway(_enet_source(args.host))
        if gateway:
            if known and known['found'] and known['gateway'] == gateway and known['host'] == args.host:
                return known
            status.update(found=True, why=tr('car_log') % gateway)
            return status
        # the gateway can stay silent while the head unit still answers SSH directly (discussion 501)
        port = args.port or next((p for p in SSH_PORTS if port_open(args.host, p, timeout=1.0)), None)
        if port and port_open(args.host, port, timeout=1.0):
            status.update(found=True, why=tr('car_log_ssh') % (args.host, port))
    except (OSError, ValueError) as exc:     # ValueError: a malformed address (e.g. a bad IPv4/IDNA host string)
        status['why'] = str(exc)
    return status


def perform(args, log):
    """The action named in args.cli, for the window and the command line alike."""
    if args.method == 'usb' and args.cli in ('install', 'uninstall'):
        if not args.drive:
            raise InstallError(tr('usb_need_target'))
        return {'path': write_usb_update(args.drive, load_manifest(), args.slot, args.cli, log, args.format,
                                         args.dry_run)}
    if args.method == 'usb' and args.cli != 'reboot':
        raise InstallError(tr('need_password'))
    if args.cli == 'reboot' and args.dry_run:
        log('  dry run, no reboot')
        return
    if args.cli == 'reboot' and (args.method == 'usb' or paramiko is None or not (args.password or args.key)):
        reboot(None, log, args.host)                  # over the ENET cable, without SSH
        return
    if paramiko is None:
        raise InstallError(tr('no_paramiko'))
    port, user = ssh_target(args.host, args.port, args.user)
    nbt = Nbt(args.host, port, user, args.password or None, args.key, log, args.dry_run)
    try:
        if args.dry_run:
            log('DRY RUN: only commands that read are sent; everything else is printed')
        if args.cli == 'logs':
            return save_logs(nbt, log, args.output or 'BimmerConnectLite-logs-%s.zip' % time.strftime('%Y%m%d-%H%M%S'),
                             args.root)
        if args.cli == 'install':
            return install(nbt, log, args.root, args.force, args.slot)
        if args.cli == 'uninstall':
            return uninstall(nbt, log, args.root)
        if args.cli == 'hutool-check':
            return hutool_check(nbt, log, args.root)
        if args.cli == 'hutool-remove':
            def confirm(question):
                print('\n' + question + '\n')
                return input('yes / no: ').strip().lower() in ('yes', 'ja')
            return hutool_remove(nbt, log, args.root, confirm)
        if args.cli == 'hutool-ask':                  # the window: read-only, (plan, question) or None
            return hutool_prepare(nbt, log, args.root)
        if args.cli == 'hutool-apply':                # the window, after the user said yes to hutool-ask's question
            prepared = hutool_prepare(nbt, log, args.root)
            if not prepared or prepared[1] != args.question:
                return log(tr('hutool_changed'))
            return hutool_apply(nbt, log, args.root, prepared[0])
        if args.cli == 'srm-check':
            return srm_plugin_check(nbt, log, args.root)
        if args.cli == 'srm-remove':
            def confirm(question):
                print('\n' + question + '\n')
                return input('yes / no: ').strip().lower() in ('yes', 'ja')
            return srm_plugin_remove(nbt, log, args.root, confirm)
        if args.cli == 'srm-ask':
            return srm_plugin_prepare(nbt, log, args.root)
        if args.cli == 'srm-apply':
            prepared = srm_plugin_prepare(nbt, log, args.root)
            if not prepared or prepared[1] != args.question:
                return log(tr('hutool_changed'))
            return srm_apply(nbt, log, args.root, prepared[0], tr('srm_removed'))
        return reboot(nbt, log, args.host)
    finally:
        nbt.close()

def run_gui(args):
    import tkinter as tk
    from tkinter import filedialog, messagebox, scrolledtext, ttk

    WHITE, TEXT, GREY, GREEN, RED = '#ffffff', '#1d1d1b', '#6b6b66', '#1e7b34', '#b3261e'
    if os.name == 'nt':
        try:                        # else Windows stretches the window at 125 or 150 %: blurred, and too tall for a laptop
            ctypes.windll.shcore.SetProcessDpiAwareness(1)
        except (AttributeError, OSError):
            pass
    window = tk.Tk()
    window.title(APP_NAME)
    window.resizable(False, False)
    style = ttk.Style(window)                         # the system's own look
    if style.theme_use() == 'default':                # Linux has none
        style.theme_use('clam')
    style.configure('.', background=WHITE, font=('Segoe UI', 10))
    style.configure('Main.TButton', padding='6p 5p', font=('Segoe UI', 11, 'bold'))
    body = ttk.Frame(window, padding='16p 12p')
    body.pack()
    body.columnconfigure(0, minsize='96p')
    body.columnconfigure(1, weight=1)
    ttk.Frame(body, width='400p').grid(row=99, columnspan=3)      # the width stays, whatever the texts say

    slots, first_host = {tr('slot_auto'): 'auto', 'A': 'a', 'B': 'b'}, args.host
    fields = {key: tk.StringVar(value=value) for key, value in (
        ('method', args.method), ('drive', args.drive or ''), ('host', args.host), ('password', ''),
        ('slot', {v: k for k, v in slots.items()}[args.slot or 'auto']), ('port', args.port or tr('port_auto')),
        ('user', args.user or ''))}
    details = tk.BooleanVar()
    drives, car, car_logged, working, check_number, quiet_until = {}, None, None, False, 0, 0
    messages = queue.Queue()                          # from the threads: a line for the log, or a function to call
    cable = threading.Lock()                          # one at a time talks to the car
    rows, buttons = [], {}

    def usb():
        return fields['method'].get() == 'usb'

    def row(when, *cells):
        """The next row, there while when() is true; its last cell takes the columns that are left of 3."""
        for column, cell in enumerate(cells):
            cell.grid(row=len(rows), column=column, columnspan=4 - len(cells) if cell is cells[-1] else 1, sticky='ew',
                      pady='3p', padx=('8p' if column else 0, 0))
        rows.append((when, cells))

    def field(key, when, *button):
        if key in ('drive', 'slot'):
            cell = ttk.Combobox(body, textvariable=fields[key], values=list(slots) if key == 'slot' else [], state='readonly')
        else:
            cell = ttk.Entry(body, textvariable=fields[key], show='*' if key == 'password' else '')
        row(when, ttk.Label(body, text=tr(key)), cell, *button)
        return cell

    def side_by_side(*names):
        frame = ttk.Frame(body)
        for name in names:
            buttons[name] = ttk.Button(frame, text=tr(name.replace('-', '_')), command=lambda name=name: click(name))
            buttons[name].pack(side='left', expand=True, fill='x', padx=(0 if name == names[0] else '6p', 0))
        return frame

    def show():
        """Only the rows of use now, and nothing to click while something runs."""
        for when, cells in rows:
            for cell in cells:
                cell.grid() if when() else cell.grid_remove()
        for name, button in buttons.items():
            off = working or name == 'logs' and usb() or name in ('hutool-check', 'hutool-remove', 'srm-check',
                                                                   'srm-remove') and usb()
            button.state(['disabled' if off else '!disabled'])
        buttons['install'].configure(text=tr('usb_write' if usb() else 'install'))

    def say(text, colour=GREY):
        result.configure(text=text, foreground=colour)

    def write(text, *tag):
        output.configure(state='normal')
        output.insert('end', text + '\n', *tag)
        output.see('end')
        output.configure(state='disabled')

    def pump():
        window.after(50, pump)
        while not messages.empty():
            item = messages.get()
            item() if callable(item) else write(item)

    def background(task, then):
        """then(task()), with task beside the window: the window never waits for the car or a stick."""
        def run():
            value = task()
            messages.put(lambda: then(value))
        threading.Thread(target=run, daemon=True).start()

    def chosen():
        say(tr('intro_' + fields['method'].get()))
        check_car(fresh=True)

    def look():
        """Every 2 s: is the car still there; a stick plugged in now is chosen by itself, the chosen one stays."""
        def update(sticks):
            nonlocal drives
            size = lambda d: '%.0f GB, ' % (d['total'] / 1e9) if d['total'] else ''      # none for a stick without a file system
            found = {'%s  %s  (%s%s)' % (d['root'], d['label'], size(d), d['fs']): d for d in sticks}
            chosen = fields['drive'].get()
            if found != drives:
                drive_box.configure(values=list(found))
                if chosen in drives or not chosen:
                    root = drives.get(chosen, {}).get('root')
                    fields['drive'].set(next((k for k, d in found.items() if d['root'] == root), next(iter(found), '')))
                drives = found
            window.after(2000, look)
        check_car()
        background(lambda: list(drives.values()) if working else usb_drives(), update)

    def check_car(fresh=False):
        """Is the car there. fresh: the head unit is read again; else, once known, only the gateway is asked."""
        nonlocal check_number
        if fresh:
            show_car(None)
        if usb() or working or time.monotonic() < quiet_until or cable.locked() and not fresh:
            return
        check_number += 1
        number, job, known = check_number, job_args('car'), car

        def read():
            with cable:
                return car_status(job, known)
        background(read, lambda status: show_car(status) if number == check_number else None)

    def show_car(status):
        """status: from car_status, None while it is being read."""
        nonlocal car, car_logged
        if status and status == car:
            return
        car = status
        if car and car != car_logged:
            write('%s  %s' % (time.strftime('%H:%M:%S'), car['why'] if car['found'] else
                              tr('car') + ' ' + (car['why'] or tr('car_none'))))
            car_logged = car
        if car and fields['host'].get() == args.host:    # not one typed in: the NBT sometimes takes another after a restart,
            args.host = car['host'] if car['found'] else first_host   # and has another behind a wireless adapter than on the cable
            fields['host'].set(args.host)
        if not car:
            text, colour = tr('checking'), GREY
        elif car['found']:
            text, colour = tr('car_found'), GREEN
        else:
            text, colour = car['why'] or tr('car_none'), RED
        car_text.configure(text='\u25cf ' + text[0].upper() + text[1:], foreground=colour)
        show()

    def job_args(action, **extra):
        values = {key: var.get().strip() if key != 'password' else var.get() for key, var in fields.items()}
        values.update(cli=action, slot=slots[values['slot']], format=False,
                      port=int(values['port']) if values['port'].isdecimal() else None)
        return argparse.Namespace(**{**vars(args), **values, **extra})

    def title_of(action):
        """The button text an action started from, even when it is really 'x-ask' or 'x-apply'."""
        base = action
        for suffix in ('-ask', '-apply'):
            if base.endswith(suffix):
                base = base[:-len(suffix)] + '-remove'
        return buttons[base].cget('text') if base in buttons else action

    def click(action):
        extra = {}
        if not usb() and action != 'reboot' and not (fields['password'].get() or args.key):
            password.focus_set()
            return say(tr('need_password'), RED)
        question = 'confirm_' + action.replace('-', '_')
        if question in T and not messagebox.askyesno(APP_NAME, tr(question)):
            return
        if action == 'logs':
            extra['output'] = filedialog.asksaveasfilename(
                defaultextension='.zip', initialfile='BimmerConnectLite-logs-%s.zip' % time.strftime('%Y%m%d-%H%M%S'))
            if not extra['output']:
                return
        if action == 'reboot' and not (fields['password'].get() or args.key):
            extra['password'] = None                  # over the ENET cable, which needs no SSH
        if action in ('hutool-remove', 'srm-remove'):
            start(action[:-len('remove')] + 'ask')
            return
        start(action, **extra)

    def start(action, **extra):
        nonlocal working
        job = job_args(action, **extra)
        stick = next((k for k, d in drives.items() if job.drive == k or drive_root(job.drive) == d['root']), None)
        if stick:                                     # from the list, or the same one with Browse
            job.drive = drives[stick]['root']
            if usb() and action in ('install', 'uninstall') and drives[stick]['fs'] != FAT32:
                job.format = messagebox.askyesno(APP_NAME, tr('confirm_format') % stick, icon='warning', default='no')
                if not job.format:
                    return
        title = title_of(action)
        write('\n%s  %s' % (time.strftime('%H:%M:%S'), title), 'head')
        say('%s: %s' % (title, tr('busy')), TEXT)
        working = True
        show()
        bar.start()

        def work():
            lines = ['']

            def line(text):
                lines.append(text)
                messages.put(text)
            try:
                with cable:
                    return True, perform(job, line), lines    # the last line says what was done and what comes next
            except InstallError as exc:
                return False, None, [str(exc)]
            except Exception as exc:                  # unexpected: show it instead of dying silently
                return False, None, ['%s: %s' % (type(exc).__name__, exc)]
        background(work, lambda outcome: finished(job, *outcome))

    def finished(job, done, value, lines):
        nonlocal working, quiet_until
        working = False
        bar.stop()
        if job.cli in ('hutool-ask', 'srm-ask'):
            if not done:
                return say('%s: %s' % (tr('error'), lines[-1]), RED)
            if value is None:
                return say(lines[-1], GREEN)
            return ask(value, 'hutool-apply' if job.cli == 'hutool-ask' else 'srm-apply')
        if done and job.cli in ('hutool-apply', 'srm-apply') and value is None:
            say(lines[-1], RED)                        # the state changed since the question was asked: nothing removed
        elif done:
            say(lines[-1], GREEN)
        else:
            say('%s: %s' % (tr('error'), lines[-1]), RED)
            write('%s: %s' % (tr('error'), lines[-1]), 'bad')
        if done and job.cli == 'reboot':
            quiet_until = time.monotonic() + 30       # it answers for a moment longer, then not until it is up
        check_car(fresh=True)
        if done and job.method == 'ssh' and job.cli in ('install', 'uninstall') and \
                messagebox.askyesno(APP_NAME, tr('ask_reboot')):
            start('reboot')

    def ask(prepared, apply_action):
        """prepared: (plan, question) from hutool-ask / srm-ask, or None when there was nothing to remove."""
        if not prepared:
            return
        if messagebox.askyesno(APP_NAME, prepared[1], icon='warning', default='no'):
            start(apply_action, question=prepared[1])
        else:
            write(tr('hutool_cancelled'))
            say(tr('hutool_cancelled'), GREEN)

    ways = ttk.Frame(body)
    for way in ('usb', 'ssh'):
        ttk.Radiobutton(ways, text=tr('method_' + way), variable=fields['method'], value=way,
                        command=chosen).pack(side='left', padx=(0, '16p'))
    row(lambda: True, ways)
    drive_box = field('drive', usb, ttk.Button(body, text=tr('browse'), command=lambda: fields['drive'].set(
        filedialog.askdirectory() or fields['drive'].get())))
    car_text = ttk.Label(body, wraplength='290p')
    row(lambda: not usb(), ttk.Label(body, text=tr('car')), car_text)
    password = field('password', lambda: not usb())
    more = tk.BooleanVar()
    row(lambda: True, ttk.Checkbutton(body, text=tr('more'), variable=more, command=show))
    field('slot', more.get)
    for key in ('host', 'port', 'user'):
        field(key, lambda: more.get() and not usb())
    buttons['install'] = ttk.Button(body, style='Main.TButton', default='active', command=lambda: click('install'))
    row(lambda: True, buttons['install'])
    row(lambda: True, side_by_side('uninstall', 'logs', 'reboot'))
    row(lambda: not usb(), side_by_side('hutool-check', 'hutool-remove', 'srm-check', 'srm-remove'))
    result, bar = ttk.Label(body, wraplength='400p'), ttk.Progressbar(body, mode='indeterminate')
    row(lambda: True, result)
    row(lambda: True, ttk.Checkbutton(body, text=tr('details'), variable=details, command=show), bar)
    rows.append((lambda: working, [bar]))
    output = scrolledtext.ScrolledText(body, state='disabled', wrap='word', font=('Consolas', 9), height=14, width=1,
                                       relief='flat', bg='#f6f6f4', fg=GREY)
    output.tag_configure('head', foreground=TEXT, font=('Consolas', 9, 'bold'))
    output.tag_configure('bad', foreground=RED)
    row(details.get, output)

    chosen()
    try:
        window.title('%s  %s' % (window.title(), json.loads(
            (payload_dir() / 'manifest.json').read_text(encoding='utf-8')).get('version', '?')))
    except Exception as exc:
        say('%s: %s' % (tr('error'), exc), RED)
    if paramiko is None:
        write(tr('no_paramiko'))
    look()
    pump()
    window.mainloop()


def main():
    parser = argparse.ArgumentParser(description=APP_NAME)
    parser.add_argument('--cli', choices=['install', 'uninstall', 'logs', 'reboot', 'hutool-check', 'hutool-remove',
                                          'srm-check', 'srm-remove'],
                        help="run without a window (hutool-check: is HU Tool's USB SSH unlock on the head unit? "
                             'hutool-remove: take it off, after a yes; srm-check / srm-remove: the same for an SRM '
                             'install of a plugin, BimmerConnect Lite\'s old one or valinet\'s)')
    parser.add_argument('--host', default=DEFAULT_HOST)
    parser.add_argument('--port', type=int, help='SSH port (default: the first of 22, 31 and 8000 that answers)')
    parser.add_argument('--user', help='SSH user (default: admin on a found port 8000, otherwise root)')
    parser.add_argument('--output', help='logs: target zip file')
    parser.add_argument('--force', action='store_true', help='install: write every file, also the unchanged ones')
    parser.add_argument('--dry-run', action='store_true',
                        help='send only the commands that read; print the ones that would change something')
    parser.add_argument('--method', choices=['ssh', 'usb'],
                        help='ssh (head unit, default with --cli) or usb (write a SWIP update to --drive; reboot without SSH)')
    parser.add_argument('--slot', type=str.lower, choices=['a', 'b', 'auto'],
                        help='install: slot A, B or auto (the one not in use/default)')
    parser.add_argument('--drive',
                        help='USB method: target drive root (E:) or folder to receive the generated update file')
    parser.add_argument('--format', action='store_true',
                        help='USB method: format the target drive as FAT32 first (erases it)')
    # development only: key login and installing below a test directory (e.g. in a QNX build VM)
    parser.add_argument('--key', help=argparse.SUPPRESS)
    parser.add_argument('--root', default='', help=argparse.SUPPRESS)
    args = parser.parse_args()
    args.password = None
    if not args.cli:
        args.method = args.method or 'usb'
        run_gui(args)
        return
    if args.cli == 'logs' or not args.method:
        args.method = 'ssh'
    try:
        if args.method == 'ssh' and paramiko and not args.key and not (args.cli == 'reboot' and args.dry_run):
            args.port, args.user = ssh_target(args.host, args.port, args.user)
            args.password = getpass.getpass('%s %s@%s: ' % (tr('password'), args.user, args.host))
        perform(args, print)
    except InstallError as exc:
        sys.exit('%s: %s' % (tr('error'), exc))


if __name__ == '__main__':
    main()
