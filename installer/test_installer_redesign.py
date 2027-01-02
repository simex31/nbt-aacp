"""The USB-first installer redesign, ported from valinet (3a3370f7, 4d67a4be, 610a9c4a, 25e97286, ad843045,
8cf6a181), adapted without the SSH open/close feature (3ebfc81b, not ported): python installer/test_installer_redesign.py

No real head unit, USB stick or window: drive_root, format_fat32's refusals, write_usb_update's dry run, perform()'s
routing between USB and SSH and its hutool/srm ask-then-apply steps, and car_status's gateway/SSH-fallback logic are
each tested against mocked ctypes/socket/SSH helpers.
"""
import argparse
import unittest
from unittest.mock import patch

import bimmerconnectlite_installer as m


class DriveRootTest(unittest.TestCase):
    def test_forms(self):
        with patch.object(m.os, 'name', 'nt'):
            for given in ('E:', 'e:', 'E:\\', 'E:/'):
                self.assertEqual(m.drive_root(given), 'E:\\')
            self.assertIsNone(m.drive_root('E:\\some\\folder'))
            self.assertIsNone(m.drive_root('not a drive'))

    def test_not_windows(self):
        with patch.object(m.os, 'name', 'posix'):
            self.assertIsNone(m.drive_root('E:'))


class FormatFat32Test(unittest.TestCase):
    def test_refuses_non_drive(self):
        with self.assertRaises(m.InstallError):
            m.format_fat32('some/folder')

    def test_refuses_c(self):
        with patch.object(m.os, 'name', 'nt'):
            with self.assertRaises(m.InstallError) as cm:
                m.format_fat32('C:\\')
            self.assertIn('C:\\', str(cm.exception))

    def test_refuses_fixed_disk(self):
        with patch.object(m.os, 'name', 'nt'), \
                patch.object(m.ctypes.windll.kernel32, 'GetDriveTypeW', return_value=3):   # DRIVE_FIXED
            with self.assertRaises(m.InstallError):
                m.format_fat32('E:\\')


class WriteUsbUpdateTest(unittest.TestCase):
    MANIFEST = {'version': '1.2.3', 'layout': 'slots', 'files': [
        {'target': m.PLUGIN_DIR + '/libBimmerConnectLite.so', 'mode': '755', 'data': b'x'},
        {'target': m.PLUGIN_DIR + '/BimmerConnectLite.manifest', 'mode': '644', 'data': b'y'},
    ]}

    def test_dry_run_writes_nothing(self):
        lines = []
        result = m.write_usb_update('E:\\', self.MANIFEST, 'a', 'install', lines.append, dry_run=True)
        self.assertIsNone(result)
        self.assertTrue(any('dry run' in line for line in lines))
        self.assertTrue(any('UPD12345.BIN' in line and 'slot a' in line for line in lines))

    def test_dry_run_uninstall(self):
        lines = []
        m.write_usb_update('E:\\', self.MANIFEST, None, 'uninstall', lines.append, dry_run=True)
        self.assertTrue(any('uninstall' in line for line in lines))

    def test_missing_folder_raises(self):
        with self.assertRaises(m.InstallError):
            m.write_usb_update('Z:\\this-does-not-exist\\', self.MANIFEST, 'a', 'install', lambda t: None)


class PerformRoutingTest(unittest.TestCase):
    def args(self, **over):
        base = dict(cli='install', method='usb', host=m.DEFAULT_HOST, port=None, user=None, password=None,
                    key=None, output=None, force=False, dry_run=False, slot=None, drive=None, format=False, root='')
        base.update(over)
        return argparse.Namespace(**base)

    def test_usb_install_needs_drive(self):
        with self.assertRaises(m.InstallError):
            m.perform(self.args(drive=None), print)

    def test_usb_install_calls_write_usb_update(self):
        with patch.object(m, 'load_manifest', return_value={'version': '1'}), \
                patch.object(m, 'write_usb_update', return_value='E:\\UPD12345.BIN') as write:
            result = m.perform(self.args(drive='E:\\', slot='a'), print)
        write.assert_called_once()
        self.assertEqual(write.call_args.args[0], 'E:\\')
        self.assertEqual(write.call_args.args[2], 'a')
        self.assertEqual(write.call_args.args[3], 'install')
        self.assertEqual(result, {'path': 'E:\\UPD12345.BIN'})

    def test_reboot_dry_run_does_nothing(self):
        with patch.object(m, 'reboot') as reboot, patch.object(m, 'Nbt') as nbt:
            m.perform(self.args(cli='reboot', method='ssh', dry_run=True), print)
        reboot.assert_not_called()
        nbt.assert_not_called()

    def test_reboot_usb_method_skips_ssh(self):
        with patch.object(m, 'reboot') as reboot, patch.object(m, 'Nbt') as nbt:
            m.perform(self.args(cli='reboot', method='usb'), print)
        reboot.assert_called_once()
        self.assertIsNone(reboot.call_args.args[0])   # no Nbt: direct ENET reset
        nbt.assert_not_called()

    def test_reboot_no_password_skips_ssh(self):
        with patch.object(m, 'reboot') as reboot, patch.object(m, 'Nbt') as nbt:
            m.perform(self.args(cli='reboot', method='ssh', password=''), print)
        reboot.assert_called_once()
        self.assertIsNone(reboot.call_args.args[0])
        nbt.assert_not_called()

    def test_reboot_with_password_uses_ssh(self):
        with patch.object(m, 'reboot') as reboot, patch.object(m, 'Nbt') as nbt, \
                patch.object(m, 'ssh_target', return_value=(22, 'root')):
            m.perform(self.args(cli='reboot', method='ssh', password='secret'), print)
        nbt.assert_called_once()
        reboot.assert_called_once()
        self.assertIs(reboot.call_args.args[0], nbt.return_value)

    def test_hutool_apply_reverifies_question(self):
        lines = []
        with patch.object(m, 'Nbt'), patch.object(m, 'ssh_target', return_value=(22, 'root')), \
                patch.object(m, 'hutool_prepare', return_value=(['plan'], 'a different question now')):
            m.perform(self.args(cli='hutool-apply', method='ssh', password='secret', question='the old question'),
                     lines.append)
        self.assertIn(m.tr('hutool_changed'), lines)

    def test_hutool_apply_matches_question(self):
        lines = []
        with patch.object(m, 'Nbt'), patch.object(m, 'ssh_target', return_value=(22, 'root')), \
                patch.object(m, 'hutool_prepare', return_value=(['plan'], 'same question')), \
                patch.object(m, 'hutool_apply') as apply_:
            m.perform(self.args(cli='hutool-apply', method='ssh', password='secret', question='same question'),
                     lines.append)
        apply_.assert_called_once()
        self.assertEqual(apply_.call_args.args[-1], ['plan'])

    def test_usb_method_rejects_ssh_only_actions(self):
        with patch.object(m, 'Nbt') as nbt:
            with self.assertRaises(m.InstallError):
                m.perform(self.args(cli='hutool-check', method='usb'), print)
        nbt.assert_not_called()


class CarStatusTest(unittest.TestCase):
    def args(self, **over):
        base = dict(host=m.DEFAULT_HOST, port=None)
        base.update(over)
        return argparse.Namespace(**base)

    def test_gateway_found(self):
        with patch.object(m, '_discover_gateway', return_value='169.254.199.1'), \
                patch.object(m, '_enet_source', return_value=None):
            status = m.car_status(self.args())
        self.assertTrue(status['found'])
        self.assertEqual(status['gateway'], '169.254.199.1')

    def test_gateway_silent_ssh_open(self):
        with patch.object(m, '_discover_gateway', return_value=None), patch.object(m, '_enet_source', return_value=None), \
                patch.object(m, 'port_open', side_effect=lambda host, port, timeout=3.0: port == 22):
            status = m.car_status(self.args())
        self.assertTrue(status['found'])
        self.assertIsNone(status['gateway'])

    def test_nothing_found(self):
        with patch.object(m, '_discover_gateway', return_value=None), patch.object(m, '_enet_source', return_value=None), \
                patch.object(m, 'port_open', return_value=False):
            status = m.car_status(self.args())
        self.assertFalse(status['found'])

    def test_known_gateway_reused(self):
        known = {'gateway': '169.254.199.1', 'host': m.DEFAULT_HOST, 'found': True, 'why': 'x'}
        with patch.object(m, '_discover_gateway', return_value='169.254.199.1') as discover, \
                patch.object(m, '_enet_source', return_value=None):
            status = m.car_status(self.args(), known=known)
        self.assertIs(status, known)
        discover.assert_called_once()

    def test_known_gateway_not_reused_after_host_change(self):
        known = {'gateway': '169.254.199.1', 'host': '169.254.17.1', 'found': True, 'why': 'x'}
        with patch.object(m, '_discover_gateway', return_value='169.254.199.1'), \
                patch.object(m, '_enet_source', return_value=None):
            status = m.car_status(self.args(host=m.DEFAULT_HOST), known=known)
        self.assertIsNot(status, known)
        self.assertEqual(status['host'], m.DEFAULT_HOST)


if __name__ == '__main__':
    unittest.main()
