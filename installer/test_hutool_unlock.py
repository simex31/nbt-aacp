# SPDX-License-Identifier: GPL-3.0-only
"""HU Tool's USB SSH unlock in the installer: python installer/test_hutool_unlock.py

A stand-in head unit (no SSH) holds the files HU Tool's NBT-SSH stick puts into /var/opt/sys (srm.cfg, libsrm.so,
empty.so), or BimmerConnect Lite's own srm.cfg, or both, or kdrcoding's srm.cfg.off. Every command goes through the
installer's check (Nbt.run). Covers what the installer finds and how it takes the unlock off."""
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

# --- removal
import make_payload  # noqa: E402
check(m.SRM_CFG_LITE == make_payload.SRM_CFG_TEXT and LITE == m.SRM_CFG_LITE.encode(),
      "the installer's copy of Lite's srm.cfg is make_payload.py's")


def remove(files, port=22, answer=True, ssh22=True):
    unit = Unit(files, port)
    asked = []
    m.port_open = lambda host, p, timeout=3.0: ssh22
    out = []
    try:
        done = m.hutool_remove(unit, out.append, '', lambda q: asked.append(q) or answer)
        return unit, asked, done, None
    except m.InstallError as exc:
        return unit, asked, False, str(exc)


unit, asked, done, err = remove(HU)
check(done and not err and not any(p in unit.files for p in (m.SRM_CFG, m.HUTOOL_LIB, m.HUTOOL_EMPTY)),
      'HU Tool alone: srm.cfg, libsrm.so and empty.so removed')
check(len(asked) == 1 and 'port 31' in asked[0] and m.tr('hutool_port22') in asked[0], 'asked once, port 31 goes, 22 stays')
order = [c for c in unit.sent if c.startswith('rm -f')]
check(order and m.SRM_CFG in order[0], 'srm.cfg goes first (never names a libsrm.so that is gone)')

unit, asked, done, err = remove(HU, answer=False)
check(not done and unit.files == HU and not any(c.startswith(('rm', 'cat >', 'chmod')) for c in unit.sent),
      'no: nothing changed, nothing written')

both = dict(HU)
both[m.SRM_CFG] = m.HUTOOL_CFG.replace('</SRM-config>', '<EnvSpec><EnvSpecEntry><Process>HmiMain3D</Process><Key>'
                                       'LD_PRELOAD</Key><Value>/var/opt/sys/libbimmerconnectlite_guard.so</Value>'
                                       '</EnvSpecEntry></EnvSpec></SRM-config>\n').encode()
both[m.SRM_GUARD] = b'guard'
unit, asked, done, err = remove(both)
check(done and unit.files.get(m.SRM_CFG) == LITE and m.SRM_GUARD in unit.files
      and m.HUTOOL_LIB not in unit.files and m.HUTOOL_EMPTY not in unit.files,
      "srm.cfg with HU Tool's entry and Lite's guard: written again as Lite's alone, the guard stays named")
check(m.tr('hutool_keeps_lite') in asked[0] and m.SRM_CFG not in asked[0].split('.')[0],
      'the question says srm.cfg is kept for Lite, and does not list it as deleted')

over = {m.SRM_CFG: LITE, m.SRM_GUARD: b'guard', m.HUTOOL_LIB: LIB, m.HUTOOL_EMPTY: b''}
unit, asked, done, err = remove(over)
check(done and unit.files.get(m.SRM_CFG) == LITE and set(unit.files) == {m.SRM_CFG, m.SRM_GUARD},
      "Lite's srm.cfg over HU Tool's: srm.cfg untouched, the two left-over files removed")
check(not any(m.SRM_CFG + "'" in c and c.startswith(('rm', 'cat >')) for c in unit.sent), "Lite's srm.cfg not written")

off = {m.HUTOOL_CFG_OFF: CFG, m.HUTOOL_LIB: LIB, m.HUTOOL_EMPTY: b''}
unit, asked, done, err = remove(off)
check(done and not unit.files, "kdrcoding's srm.cfg.off: it and both files removed")

spaced = dict(HU)
spaced[m.SRM_CFG] = m.HUTOOL_CFG.replace('><', '>\n  <').encode() + b'\r\n'
unit, asked, done, err = remove(spaced)
check(done and m.SRM_CFG not in unit.files, 'the same entry laid out on several lines: recognized')

odd = dict(HU)
odd[m.SRM_CFG] = m.HUTOOL_CFG.replace('</SRM-config>', '<EnvSpec><EnvSpecEntry><Process>x</Process></EnvSpecEntry>'
                                      '</EnvSpec></SRM-config>').encode()
unit, asked, done, err = remove(odd)
check(err == m.tr('hutool_unknown') and unit.files == odd and not asked,
      "srm.cfg with another tool's entry next to HU Tool's: refused before asking, nothing changed")
odd = dict(HU)
odd[m.SRM_CFG] = CFG.replace(b'<Arg>0</Arg>', b'<Arg>1</Arg>')
unit, asked, done, err = remove(odd)
check(err == m.tr('hutool_unknown') and unit.files == odd, 'an entry for libsrm in another form: refused, nothing changed')
odd = dict(off)
odd[m.HUTOOL_CFG_OFF] = CFG + b'<x/>'
unit, asked, done, err = remove(odd)
check(err == m.tr('hutool_unknown') and unit.files == odd, 'srm.cfg.off with more in it: refused, nothing changed')

unit, asked, done, err = remove(HU, port=31, ssh22=False)
check(done and m.tr('hutool_no_ssh') in asked[0], 'on port 31 with port 22 closed: the question says SSH is then gone')
unit, asked, done, err = remove(HU, port=31, ssh22=True)
check(done and m.tr('hutool_port22') in asked[0], 'on port 31 with port 22 answering: the question says 22 stays')

unit, asked, done, err = remove({})
check(not done and not asked and not err, 'nothing of HU Tool: nothing asked, nothing changed')


class Stuck(Unit):
    """rm does not take srm.cfg (a read-only file system, say)."""

    def execute(self, command, stdin, timeout, check):
        if command.startswith('rm -f ') and m.SRM_CFG + "'" in command:
            self.sent.append(command)
            return 0, b'', b''
        return Unit.execute(self, command, stdin, timeout, check)


stuck = Stuck(HU)
m.port_open = lambda host, p, timeout=3.0: True
try:
    m.hutool_remove(stuck, lambda t: None, '', lambda q: True)
    check(False, 'srm.cfg not removed: stopped')
except m.InstallError:
    check(stuck.files == HU, 'srm.cfg not removed: stopped before libsrm.so and empty.so')
dry = Unit(HU)
dry.dry_run = True
check(m.hutool_remove(dry, lambda t: None, '', lambda q: True) is True and dry.files == HU
      and not any(c.startswith(('rm', 'cat >')) for c in dry.sent), 'dry run: nothing changed')
check(all(m.refused(c) is None for c in unit.sent + stuck.sent), 'every command passed the installer\'s check')
check(m.refused("rm -f '/var/opt/sys/other.so'") is not None, 'other files in /var/opt/sys stay refused')

print('\n%d failed' % len(FAILED) if FAILED else '\nall passed')
sys.exit(1 if FAILED else 0)
