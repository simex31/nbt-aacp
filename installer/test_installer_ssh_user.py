"""SSH port and user selection without a head unit, window or build payload (from valinet's 4c56f296).

python installer/test_installer_ssh_user.py
"""
import sys
import unittest
from unittest.mock import patch

import bimmerconnectlite_installer as m


class SshTargetTest(unittest.TestCase):
    CASES = ((22, None, 'root'), (31, None, 'root'), (8000, None, 'admin'), (8000, 'root', 'root'),
             (8000, 'custom', 'custom'))

    def test_found_port(self):
        for port, user, expected in self.CASES:
            with self.subTest(port=port, user=user), patch.object(m, 'find_port', return_value=port):
                self.assertEqual(m.ssh_target(m.DEFAULT_HOST, None, user), (port, expected))

    def test_given_port(self):
        with patch.object(m, 'find_port') as find:
            self.assertEqual(m.ssh_target(m.DEFAULT_HOST, 8000), (8000, 'root'))
            self.assertEqual(m.ssh_target(m.DEFAULT_HOST, 8000, 'custom'), (8000, 'custom'))
            find.assert_not_called()

    def test_find_port(self):
        for answering, expected in (({31, 8000}, 31), ({8000}, 8000), (set(), 22)):
            with self.subTest(answering=answering), \
                    patch.object(m, 'port_open', side_effect=lambda host, port: port in answering):
                self.assertEqual(m.find_port(m.DEFAULT_HOST), expected)

    def test_cli_prompt_and_connection(self):
        with patch.object(m, 'find_port', return_value=8000), patch.object(m, 'paramiko'), \
                patch.object(m, 'Nbt') as nbt, patch.object(m, 'install'), \
                patch.object(sys, 'argv', ['installer', '--cli', 'install']), \
                patch.object(m.getpass, 'getpass', return_value='password') as prompt:
            m.main()
        prompt.assert_called_once_with('%s admin@%s: ' % (m.tr('password'), m.DEFAULT_HOST))
        self.assertEqual(nbt.call_args.args[:3], (m.DEFAULT_HOST, 8000, 'admin'))


if __name__ == '__main__':
    unittest.main()
