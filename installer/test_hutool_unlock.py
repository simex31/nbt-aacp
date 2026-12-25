# SPDX-License-Identifier: GPL-3.0-only
"""HU Tool's USB SSH unlock in the installer: python installer/test_hutool_unlock.py

A stand-in head unit (no SSH) holds the files HU Tool's NBT-SSH stick puts into /var/opt/sys (srm.cfg, libsrm.so,
empty.so), or another tool's srm.cfg (valinet's), or both, or kdrcoding's srm.cfg.off. BimmerConnect Lite writes no
srm.cfg of its own. Every command goes through the
installer's check (Nbt.run). Covers what the installer finds and how it takes the unlock off, and the same for an SRM
install of a plugin (BimmerConnect Lite's from before 2026-12-25, valinet's), alone and in one srm.cfg with HU Tool's."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bimmerconnectlite_installer as m  # noqa: E402

FAILED = []
LIB = b'\x7fELF...plugin_cb_main\x00/bin/pfctl -d\x00/bin/sshd -p 31\x00'   # what HU Tool's libsrm.so holds
CFG = m.HUTOOL_CFG.encode()
OTHER = (b'<SRM-config><BaseSpec><ConnectSinkRetry>3</ConnectSinkRetry></BaseSpec><EnvSpec><EnvSpecEntry><Process>'
         b'HmiMain3D</Process><Key>LD_PRELOAD</Key><Value>/var/opt/sys/libnbt_aa_guard.so</Value>'
         b'</EnvSpecEntry></EnvSpec></SRM-config>\n')   # valinet's SRM install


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
s = state_of({m.SRM_CFG: OTHER})
check(not s['found'], "another tool's srm.cfg alone: not HU Tool's")
s = state_of({m.SRM_CFG: OTHER, m.HUTOOL_LIB: LIB, m.HUTOOL_EMPTY: b''})
check(s['found'] and not s['active'] and lines({m.SRM_CFG: OTHER, m.HUTOOL_LIB: LIB, m.HUTOOL_EMPTY: b''}) ==
      [m.tr('hutool_leftover') % (m.HUTOOL_LIB + ', ' + m.HUTOOL_EMPTY)],
      "another srm.cfg over HU Tool's: its files are shown as left over")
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
both[m.SRM_PLUGINS['lite']['guard']] = b'guard'
unit, asked, done, err = remove(both)
check(done and unit.files.get(m.SRM_CFG) == m.srm_cfg_of(['lite']) and m.HUTOOL_LIB not in unit.files
      and m.HUTOOL_EMPTY not in unit.files and m.SRM_PLUGINS['lite']['guard'] in unit.files,
      "srm.cfg with HU Tool's entry and Lite's SRM preload: written again with the preload alone, its guard stays")
check(m.tr('srm_cfg_kept') % m.SRM_PART_NAMES['lite'] in asked[0], 'the question says what srm.cfg keeps')

GUARD = '/var/opt/sys/libnbt_aa_guard.so'
over = {m.SRM_CFG: OTHER, GUARD: b'guard', m.HUTOOL_LIB: LIB, m.HUTOOL_EMPTY: b''}
unit, asked, done, err = remove(over)
check(done and unit.files.get(m.SRM_CFG) == OTHER and set(unit.files) == {m.SRM_CFG, GUARD},
      "another tool's srm.cfg over HU Tool's: srm.cfg untouched, the two left-over files removed")
check(not any(m.SRM_CFG + "'" in c and c.startswith(('rm', 'cat >')) for c in unit.sent),
      "another tool's srm.cfg not written or removed")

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
check(err == m.tr('srm_cfg_unknown') and unit.files == odd and not asked,
      "srm.cfg with another tool's entry next to HU Tool's: refused before asking, nothing changed")
odd = dict(HU)
odd[m.SRM_CFG] = CFG.replace(b'<Arg>0</Arg>', b'<Arg>1</Arg>')
unit, asked, done, err = remove(odd)
check(err == m.tr('srm_cfg_unknown') and unit.files == odd, 'an entry for libsrm in another form: refused, nothing changed')
odd = dict(off)
odd[m.HUTOOL_CFG_OFF] = CFG + b'<x/>'
unit, asked, done, err = remove(odd)
check(err == m.tr('srm_cfg_unknown') and unit.files == odd, 'srm.cfg.off with more in it: refused, nothing changed')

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

# --- SRM plugin installs
# srm.cfg as the two installers wrote it (Lite's make_payload.py before 28418d6, valinet's main 399b590)
LITE_CFG = (b'<SRM-config><BaseSpec><ConnectSinkRetry>3</ConnectSinkRetry></BaseSpec><EnvSpec><EnvSpecEntry><Process>'
            b'HmiMain3D</Process><Key>LD_PRELOAD</Key><Value>/var/opt/sys/libbimmerconnectlite_guard.so</Value>'
            b'</EnvSpecEntry></EnvSpec></SRM-config>\n')
VALINET_CFG = OTHER
L, V = m.SRM_PLUGINS['lite'], m.SRM_PLUGINS['valinet']
check(m.srm_cfg_of(['lite']) == LITE_CFG and m.srm_cfg_of(['valinet']) == VALINET_CFG and m.srm_cfg_of(['hutool']) == CFG,
      "srm.cfg texts: Lite's, valinet's and HU Tool's as their installers write them")
check(m.srm_parts(LITE_CFG) == ['lite'] and m.srm_parts(CFG) == ['hutool'] and m.srm_parts(b'<x/>') is None,
      'srm.cfg read as its entries, or None for anything else')
LITE_FILES = {L['guard']: b'guard', L['hooks'][1]: b'hook', L['hooks'][2]: b'hook', m.RT_DIR + '/srm-mode': b'2\n',
              m.RT_DIR + '/slot-a/libBimmerConnectLiteMain.so': b'plugin', m.RT_DIR + '/settings': b'keep'}


def srm_remove(files, answer=True):
    unit = Unit(files)
    asked, out = [], []
    try:
        done = m.srm_plugin_remove(unit, out.append, '', lambda q: asked.append(q) or answer)
        return unit, asked, done, None, out
    except m.InstallError as exc:
        return unit, asked, False, str(exc), out


lite = dict(LITE_FILES, **{m.SRM_CFG: LITE_CFG})
out = []
st = m.srm_plugin_check(Unit(lite), out.append)
check(list(st['owners']) == ['lite'] and st['owners']['lite']['named'] and len(st['owners']['lite']['files']) == 4,
      "Lite's old SRM install: found, srm.cfg loads it, guard, two slot hooks and srm-mode")
check(out and m.SRM_PART_NAMES['lite'] in out[0] and m.tr('srm_starts') in out[0], 'the check line names it')
unit, asked, done, err, out = srm_remove(lite)
check(done and set(unit.files) == {m.RT_DIR + '/slot-a/libBimmerConnectLiteMain.so', m.RT_DIR + '/settings'},
      "Lite's old SRM install removed: srm.cfg, guard, hooks, srm-mode; the plugin and settings stay")
order = [c for c in unit.sent if c.startswith('rm -f')]
check(order and m.SRM_CFG in order[0] and L['guard'] in order[1], 'srm.cfg goes first, then the guard it named')
check(m.tr('srm_ask_valinet') not in asked[0], "no valinet warning for Lite's files")

unit, asked, done, err, out = srm_remove(lite, answer=False)
check(not done and unit.files == lite and not any(c.startswith(('rm', 'cat >')) for c in unit.sent),
      'srm remove, no: nothing changed')

val = {m.SRM_CFG: VALINET_CFG, V['guard']: b'guard', V['hooks'][0]: b'old global hook',
       '/var/opt/hmi/data/rw/NbtAndroidAutoRT/slot-a/libnbt_aa_hook.so': b'its hook'}
unit, asked, done, err, out = srm_remove(val)
check(done and set(unit.files) == {'/var/opt/hmi/data/rw/NbtAndroidAutoRT/slot-a/libnbt_aa_hook.so'},
      "valinet's SRM install: srm.cfg, guard and global hook removed, its own slot folder left alone")
check(m.tr('srm_ask_valinet') in asked[0], "the question says valinet's build then no longer starts")

mixed = dict(HU, **LITE_FILES)
mixed[m.SRM_CFG] = m.srm_cfg_of(['hutool', 'lite'])
unit, asked, done, err, out = srm_remove(mixed)
check(done and unit.files.get(m.SRM_CFG) == CFG and unit.files.get(m.HUTOOL_LIB) == LIB and m.HUTOOL_EMPTY in unit.files
      and L['guard'] not in unit.files, "HU Tool + Lite in one srm.cfg: Lite's part goes, HU Tool's srm.cfg stays as its own")
check(m.tr('srm_cfg_kept') % m.SRM_PART_NAMES['hutool'] in asked[0], 'the question says srm.cfg keeps HU Tool')

mixed = dict(HU, **{V['guard']: b'guard'})
mixed[m.SRM_CFG] = m.srm_cfg_of(['valinet', 'hutool']).replace(b'><', b'>\n<')
unit, asked, done, err, out = srm_remove(mixed)
check(done and unit.files.get(m.SRM_CFG) == CFG and V['guard'] not in unit.files and m.HUTOOL_LIB in unit.files,
      'valinet first, HU Tool after it, on several lines: HU Tool kept')

both = dict(LITE_FILES, **{V['guard']: b'guard', m.SRM_CFG: m.srm_cfg_of(['lite', 'valinet'])})
unit, asked, done, err, out = srm_remove(both)
check(done and m.SRM_CFG not in unit.files and V['guard'] not in unit.files and L['guard'] not in unit.files,
      'Lite and valinet in one srm.cfg: both go, srm.cfg deleted')

odd = dict(lite)
odd[m.SRM_CFG] = LITE_CFG.replace(b'</SRM-config>', b'<EnvSpec><EnvSpecEntry><Process>x</Process></EnvSpecEntry></EnvSpec>'
                                  b'</SRM-config>')
unit, asked, done, err, out = srm_remove(odd)
check(err == m.tr('srm_cfg_unknown') and unit.files == odd and not asked, 'an unknown entry next to it: refused, nothing changed')
odd = dict(lite)
odd[m.SRM_CFG] = LITE_CFG.replace(b'libbimmerconnectlite_guard.so', b'libx.so:/var/opt/sys/libbimmerconnectlite_guard.so')
unit, asked, done, err, out = srm_remove(odd)
check(err == m.tr('srm_cfg_unknown') and unit.files == odd, 'the guard named in another form: refused, nothing changed')

missing = {m.SRM_CFG: VALINET_CFG}
out = []
m.srm_plugin_check(Unit(missing), out.append)
check(any(m.tr('srm_missing_guard') % V['guard'] == line for line in out), 'srm.cfg preloading a missing guard: warned')
unit, asked, done, err, out = srm_remove(missing)
check(done and not unit.files, 'srm.cfg preloading a missing guard: srm.cfg removed')

left = {m.SRM_CFG: CFG, L['guard']: b'guard', L['hooks'][0]: b'old global hook'}
unit, asked, done, err, out = srm_remove(left)
check(done and unit.files == {m.SRM_CFG: CFG}, "leftovers only, HU Tool's srm.cfg: srm.cfg untouched, leftovers removed")

unit, asked, done, err, out = srm_remove({m.SRM_CFG: CFG})
check(not done and not asked and not err and unit.files == {m.SRM_CFG: CFG}, 'no SRM plugin: nothing asked, nothing changed')

# the check lists every srm.cfg entry, known or not, and the libraries it loads (reads only)
FOO = '/var/opt/sys/libfoo.so'
UNKNOWN_CFG = OTHER.replace(V['guard'].encode(), FOO.encode())
unknown = {m.SRM_CFG: UNKNOWN_CFG, FOO: b'x'}
out = []
unit = Unit(unknown)
st = m.srm_plugin_check(unit, out.append)
check(not st['found'] and st['unknown'] == 1, 'only an unknown preload: no known install, one unknown entry')
check(m.tr('srm_none') not in out and out[0] == m.tr('srm_none_known') % 1, 'never "none found" next to an unknown entry')
check(any('HmiMain3D: LD_PRELOAD=' + FOO in line and m.tr('srm_unknown').upper() in line and
          m.tr('srm_file') % (FOO, m.tr('srm_there')) in line for line in out), 'the unknown preload listed by name, its file there')
check(all(m.reads_only(c) for c in unit.sent) and unit.files == unknown, 'the check only reads, nothing changed')
unit, asked, done, err, out = srm_remove(unknown)
check(not done and not asked and unit.files == unknown, 'only an unknown entry: remove asks nothing, changes nothing')

mix = m.HUTOOL_CFG.replace('</SRM-config>', '<ToolSpec><ActionId>2</ActionId><Name>/../var/opt/sys/libbar</Name>'
                                    '</ToolSpec>' + m._env_entry(V['guard']) + '<Foo>1</Foo></SRM-config>').encode()
mixfiles = dict(HU, **{m.SRM_CFG: mix, V['guard']: b'guard'})
out = []
unit = Unit(mixfiles)
st = m.srm_plugin_check(unit, out.append)
names = [e['owner'] for e in st['entries']]
check(names == ['hutool', None, 'valinet', None] and st['unknown'] == 2,
      'mixed srm.cfg: HU Tool, an unknown tool, valinet, an unknown element, in order')
check(any(m.tr('srm_tool') % '/../var/opt/sys/libbar' in line and m.tr('srm_gone') in line for line in out),
      "the unknown start-up plugin named, its missing library shown")
check(any(m.tr('srm_other') % 'Foo' in line for line in out), 'an element the installer does not know is named by its tag')
check(any(line.startswith('  1. ' + m.SRM_PART_NAMES['hutool']) for line in out) and
      any(line.startswith('  3. ' + m.SRM_PART_NAMES['valinet']) for line in out), 'the known ones labelled')
check(all(m.reads_only(c) for c in unit.sent) and unit.files == mixfiles, 'mixed: the check only reads, nothing changed')
unit, asked, done, err, out = srm_remove(mixfiles)
check(err == m.tr('srm_cfg_unknown') and unit.files == mixfiles, 'mixed with unknown entries: remove refused, nothing changed')

out = []
m.srm_plugin_check(Unit({m.SRM_CFG: b'not xml'}), out.append)
check(out[0] == m.tr('srm_none_known') % 1 and out[1] == m.tr('srm_cfg_unreadable') % 7, 'unreadable srm.cfg: shown as unknown')
out = []
st = m.srm_plugin_check(Unit({m.SRM_CFG: OTHER.replace(V['guard'].encode(), b"/tmp/a'b.so")}), out.append)
check(st['entries'][0]['files'] == [("/tmp/a'b.so", None)], 'a path with a quote is not looked up')
out = []
m.srm_plugin_check(Unit({}), out.append)
check(out == [m.tr('srm_none'), m.tr('srm_cfg_none')], 'no srm.cfg: none found, and srm.cfg not there')

for files in (lite, val, mixed, both, left):
    unit, asked, done, err, out = srm_remove(files)
    check(all(m.refused(c) is None for c in unit.sent), 'every command passed the check (%d)' % len(unit.sent))
check(m.refused("rm -f '/var/opt/sys/libother_guard.so'") is not None, 'another guard in /var/opt/sys stays refused')

print('\n%d failed' % len(FAILED) if FAILED else '\nall passed')
sys.exit(1 if FAILED else 0)
