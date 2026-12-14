import os
import pty
import select
import subprocess
import tempfile
import time
import unittest
from unittest.mock import patch

from kitty_cli import Output, discover_ips, menu, load_config, save_config, main, start_menu
from highlight import spans


class RulesTest(unittest.TestCase):
    def test_addresses(self):
        self.assertEqual(discover_ips('10.1.0.1 10.2.199.42 10.3.255.9 10.2.1.4 999.2.0.1'),
                         ['10.1.0.1', '10.2.199.42', '10.3.255.9'])

    def test_highlight(self):
        text = 'Duplex up down Gi1/0/4 ERROR'
        self.assertEqual([(text[a:b], color, bold) for a, b, color, bold in spans(text)],
                         [('up', 32, False), ('down', 31, False), ('Gi1/0/4', 36, False), ('ERROR', 31, True)])

    def test_stream_and_escape(self):
        out = Output()
        parts = [out.feed(b'\x1b[3'), out.feed(b'1mER'), out.feed(b'ROR 10.2.199.'),
                 out.feed(b'42\r\n'), out.feed(b'', flush=True)]
        self.assertIn(b'\x1b[31m', b''.join(parts))
        self.assertIn(b'\x1b[1;31mERROR\x1b[0m\x1b[31m', b''.join(parts))
        self.assertEqual(out.addresses, ['10.2.199.42'])

    def test_osc_preserved(self):
        out = Output()
        self.assertEqual(out.feed(b'\x1b]0;title'), b'')
        self.assertEqual(out.feed(b'\x07'), b'\x1b]0;title\x07')

    def test_ip_not_truncated_on_idle(self):
        out = Output(False)
        out.feed(b'10.2.199.4', flush=True)
        self.assertEqual(out.addresses, [])
        out.feed(b'2\n')
        self.assertEqual(out.addresses, ['10.2.199.42'])

    def test_search_and_select(self):
        out = Output(False)
        out.addresses = ['10.1.199.42', '10.2.0.7']
        with patch('builtins.input', side_effect=['199', '1']), patch('builtins.print'):
            self.assertEqual(menu(out), '10.1.199.42')

    def test_manual_address(self):
        with patch('builtins.input', return_value='192.168.42.1'), patch('builtins.print'):
            self.assertEqual(menu(Output()), '192.168.42.1')

    def test_saved_user_and_override(self):
        with tempfile.TemporaryDirectory() as tmp, patch.dict(os.environ, {'XDG_CONFIG_HOME': tmp}):
            save_config({'usuario': 'operador'})
            self.assertEqual(load_config()['usuario'], 'operador')
            with patch('sys.argv', ['kitty_cli.py', '10.1.0.1']), \
                 patch('os.isatty', return_value=True), patch('shutil.which', return_value='/usr/bin/ssh'), \
                 patch('termios.tcgetattr', return_value=[]), patch('kitty_cli.session', return_value=0) as run:
                self.assertEqual(main(), 0)
                self.assertEqual(run.call_args.args[1], ['-l', 'operador'])
            with patch('sys.argv', ['kitty_cli.py', 'outro@10.1.0.1']), \
                 patch('os.isatty', return_value=True), patch('shutil.which', return_value='/usr/bin/ssh'), \
                 patch('termios.tcgetattr', return_value=[]), patch('kitty_cli.session', return_value=0) as run:
                self.assertEqual(main(), 0)
                self.assertEqual(run.call_args.args[1], [])
                self.assertEqual(run.call_args.args[4], ['-l', 'operador'])

    def test_user_configuration_from_menus(self):
        with tempfile.TemporaryDirectory() as tmp, patch.dict(os.environ, {'XDG_CONFIG_HOME': tmp}):
            config, ssh_args = {}, []
            with patch('builtins.input', side_effect=['2', 'operador', '1', '10.2.0.1']), patch('builtins.print'):
                self.assertEqual(start_menu(config, ssh_args), '10.2.0.1')
            self.assertEqual(load_config()['usuario'], 'operador')
            self.assertEqual(ssh_args, ['-l', 'operador'])
            with patch('builtins.input', side_effect=['u', '-', '10.2.199.1']), patch('builtins.print'):
                self.assertEqual(menu(Output(), config, ssh_args), '10.2.199.1')
            self.assertNotIn('usuario', load_config())
            self.assertEqual(ssh_args, [])


class SessionTest(unittest.TestCase):
    def test_nested_session_and_return(self):
        with tempfile.TemporaryDirectory() as tmp:
            ssh = os.path.join(tmp, 'ssh')
            with open(ssh, 'w') as f:
                f.write('#!/bin/sh\nprintf "HOST:%s\\n10.1.199.42 up\\n" "$2"\nread value\n')
            os.chmod(ssh, 0o755)
            master, slave = pty.openpty()
            env = dict(os.environ, PATH=tmp + os.pathsep + os.environ['PATH'])
            proc = subprocess.Popen(['python3', os.path.join(os.path.dirname(__file__), 'kitty_cli.py'), 'initial'], stdin=slave, stdout=slave,
                                    stderr=slave, env=env, close_fds=True)
            os.close(slave)
            pending = b''
            def expect(needle):
                nonlocal pending
                deadline = time.monotonic() + 5
                while needle not in pending and time.monotonic() < deadline:
                    ready, _, _ = select.select([master], [], [], 0.2)
                    if ready:
                        try:
                            pending += os.read(master, 65536)
                        except OSError:
                            break
                self.assertIn(needle, pending)
                pending = pending.split(needle, 1)[1]
            try:
                expect(b'10.1.199.42')
                os.write(master, b'\x1d')
                expect(b'1. 10.1.199.42')
                os.write(master, b'1\n')
                expect(b'HOST:10.1.199.42')
                os.write(master, b'exit\n')
                expect(b'sess\xc3\xa3o anterior')
                os.write(master, b'exit\n')
                self.assertEqual(proc.wait(timeout=5), 0)
            finally:
                if proc.poll() is None:
                    proc.kill()
                    proc.wait()
                os.close(master)


if __name__ == '__main__':
    unittest.main()
