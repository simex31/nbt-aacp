# SPDX-License-Identifier: GPL-3.0-only
"""HU Tool's USB SSH unlock in the installer: python installer/test_hutool_unlock.py

A stand-in head unit (no SSH) holds the files HU Tool's NBT-SSH stick puts into /var/opt/sys (srm.cfg, libsrm.so,
empty.so), or BimmerConnect Lite's own srm.cfg, or both, or kdrcoding's srm.cfg.off. Every command goes through the
installer's check (Nbt.run). Covers what the installer finds."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bimmerconnectlite_installer as m  # noqa: E402

FAILED = []
LIB = b'\x7fELF...plugin_cb_main\x00/bin/pfctl -d\x00/bin/sshd -p 31\x00'   # what HU Tool's libsrm.so holds
CFG = m.HUTOOL_CFG.encode()
LITE = (b'<SRM-config><BaseSpec><ConnectSinkRetry>3</ConnectSinkRetry></BaseSpec><EnvSpec><EnvSpecEntry><Process>'
        b'HmiMain3D</Process><Key>LD_PRELOAD</Key><Value>/var/opt/sys/libbimmerconnectlite_guard.so</Value>'
        b'</EnvSpecEntry></EnvSpec></SRM-config>\n')


def check(ok, what):
    print(('ok    ' if ok else 'FAIL  ') + what)
    if not ok:
        FAILED.append(what)


class Unit(m.Nbt):
    """The head unit's files in a dict; cat, cat >, chmod && mv, rm -f, test -e."""

    def __init__(self, files, port=22):   # no SSH
        self.log = lambda text: None
        self.root = ''
        self.dry_run = False
        self.files = dict(files)
        self.sent = []
        self.host, self.port = '169.254.199.99', port

    def execute(self, command, stdin, timeout, check):
        self.sent.append(command)
        q = command.split("'")
        if command.startswith('cat > '):
            self.files[q[1]] = bytes(stdin)
            return 0, b'', b''
        if command.startswith("cat '"):
            return (0, self.files[q[1]], b'') if q[1] in self.files else (1, b'', b'')
        if command.startswith('chmod') and ' mv ' in command:
            self.files[q[5]] = self.files.pop(q[3])
            return 0, b'', b''
        if command.startswith('rm -f '):
            for path in q[1::2]:
                self.files.pop(path, None)
            return 0, b'', b''
        if command.startswith("test -e '"):
            return (0 if q[1] in self.files else 1), b'', b''
        return 0, b'', b''


def state_of(files):
    return m.hutool_state(Unit(files))


def lines(files):
    out = []
    m.hutool_check(Unit(files), out.append)
    return out


HU = {m.SRM_CFG: CFG, m.HUTOOL_LIB: LIB, m.HUTOOL_EMPTY: b''}

# --- detection
check(len(CFG) == 267, "HU Tool's srm.cfg text is the 267 bytes its file holds")
s = state_of(HU)
check(s['active'] and s['found'] and s['files'] == [m.HUTOOL_LIB, m.HUTOOL_EMPTY], 'HU Tool unlock: found, active')
check(lines(HU) == [m.tr('hutool_active')], 'HU Tool unlock: the active line is shown')
s = state_of({})
check(not s['found'] and not s['active'] and lines({}) == [m.tr('hutool_none')], 'nothing of HU Tool: not found')
s = state_of({m.SRM_CFG: LITE})
check(not s['found'], "Lite's own srm.cfg alone: not HU Tool's")
s = state_of({m.SRM_CFG: LITE, m.HUTOOL_LIB: LIB, m.HUTOOL_EMPTY: b''})
check(s['found'] and not s['active'] and lines({m.SRM_CFG: LITE, m.HUTOOL_LIB: LIB, m.HUTOOL_EMPTY: b''}) ==
      [m.tr('hutool_leftover') % (m.HUTOOL_LIB + ', ' + m.HUTOOL_EMPTY)],
      "Lite's srm.cfg over HU Tool's (an SRM install): its files are shown as left over")
s = state_of({m.HUTOOL_CFG_OFF: CFG, m.HUTOOL_LIB: LIB, m.HUTOOL_EMPTY: b''})
check(s['switched_off'] and not s['active'] and s['found'], "kdrcoding's srm.cfg.off: switched off, found")
s = state_of({m.SRM_CFG: CFG.replace(b'libsrm', b'libother')})
check(not s['found'], 'another tool\'s srm.cfg entry: not HU Tool\'s')
s = state_of({m.HUTOOL_LIB: b'some other library', m.HUTOOL_EMPTY: b'not empty'})
check(not s['found'], 'a libsrm.so / empty.so that are not HU Tool\'s: not counted')
unit = Unit(HU)
m.hutool_check(unit, lambda t: None)
check(all(m.reads_only(c) for c in unit.sent), 'the check only reads (%d commands)' % len(unit.sent))

print('\n%d failed' % len(FAILED) if FAILED else '\nall passed')
sys.exit(1 if FAILED else 0)
