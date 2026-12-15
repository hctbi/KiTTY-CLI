"""Integration tests of the compiled C application; no Python runtime is used by the app."""
import os
import ctypes
import struct
import pty
import select
import subprocess
import tempfile
import time
from pathlib import Path

binary = str(Path(__file__).resolve().with_name('kitty-cli'))
with tempfile.TemporaryDirectory() as tmp:
    # Seed the previous on-disk format to exercise lossless migration.
    class ProfileV1(ctypes.Structure):
        _fields_ = [(name, ctypes.c_char * size) for name, size in
                    [('name',80), ('host',256), ('user',80), ('port',8), ('key',512)]]
    class ConfigV1(ctypes.Structure):
        _fields_ = [('magic',ctypes.c_char*8), ('user',ctypes.c_char*80),
                    ('menu_key',ctypes.c_int), ('save_key',ctypes.c_int),
                    ('colour',ctypes.c_int), ('count',ctypes.c_int),
                    ('profiles',ProfileV1*64)]
    old=ConfigV1()
    old.magic=b'KITCLI1'; old.user=b'operador-antigo'
    old.menu_key=29; old.save_key=19; old.colour=1; old.count=1
    old.profiles[0].name=b'sessao-antiga'; old.profiles[0].host=b'10.2.0.1'
    old.profiles[0].user=b'operador-antigo'; old.profiles[0].port=b'22'
    config_dir=Path(tmp)/'kitty-cli'
    config_dir.mkdir(mode=0o700)
    (config_dir/'native.dat').write_bytes(bytes(old))
    def launch():
        master, slave = pty.openpty()
        env = dict(os.environ, TERM='xterm', XDG_CONFIG_HOME=tmp)
        proc = subprocess.Popen([binary], stdin=slave, stdout=slave, stderr=slave, env=env)
        os.close(slave)
        return proc, master
    proc, fd = launch()
    pending = b''
    def expect(text):
        global pending
        needle = text.encode()
        deadline = time.monotonic() + 5
        while needle not in pending and time.monotonic() < deadline:
            ready, _, _ = select.select([fd], [], [], 0.1)
            if ready:
                pending += os.read(fd, 65536)
        assert needle in pending, (text, pending)
        pending = pending.split(needle, 1)[1]
    def send(data):
        os.write(fd, data)
        time.sleep(.08)
    down = b'\x1bOB'
    try:
        expect('Nova conex')
        send(down + down + b'\n')
        expect('operador-antigo')
        expect('Voltar ao menu')
        send(b'\n')
        expect('Novo valor')
        send(b'operador\n')
        expect('operador')
        send(down + b'\n')
        expect('oculta;')
        send(b'senha-de-teste\n')
        expect('Voltar ao menu')
        assert b'senha-de-teste' not in pending
        config = Path(tmp) / 'kitty-cli' / 'native.dat'
        assert config.stat().st_mode & 0o777 == 0o600
        assert b'senha-de-teste' in config.read_bytes()
        assert b'sessao-antiga' in config.read_bytes()
        assert config.read_bytes().startswith(b'KITCLI3')
        assert struct.unpack_from('i', config.read_bytes(), 88)[0] == 10
        send(b'\x1b')
        expect('Nova conex')
        send(b'\n')
        expect('Novo valor')
        send(b'10.1.199.42\n')
        expect('operador')
        send(b'\n')
        expect('oculta;')
        send(b'\n')
        expect('Porta SSH')
        send(b'\n')
        expect('Chave privada')
        send(b'\n')
        expect('Salvar sem conectar')
        send(down + down + b'\n')
        expect('Novo valor')
        send(b'switch-teste\n')
        expect('Nova conex')
        send(down + b'\n')
        expect('Adicionar manualmente')
        send(b'\n')
        expect('switch-teste')
        send(down+b'\n'); expect('Marcar como favorito')
        send(b'Gk\n'); expect('★')
        send(b'\n'); expect('Definir grupo')
        send(b'G\n'); expect('Novo valor')
        send(b'CPD\n'); expect('CPD /')
        send(b'\x1b'); time.sleep(.6)
        expect('Favoritos')
        send(b'Gk\n'); expect('Buscar por nome')
        send(b'10.1.199\n'); expect('switch-teste')
        send(b'\x1b')
        time.sleep(.6)
        send(b'\x1b')
        time.sleep(.6)
        send(b'\x1b')
        assert proc.wait(timeout=5) == 0
        os.close(fd)
        # The second process must see the session persisted by the first.
        proc, fd = launch()
        pending = b''
        expect('Nova conex')
        send(down + b'\n')
        expect('Adicionar manualmente')
        send(b'\n')
        expect('★ CPD / switch-teste')
        send(b'\x1b')
        time.sleep(.6)
        send(b'\x1b')
        time.sleep(.6)
        send(b'\x1b')
        assert proc.wait(timeout=5) == 0
        print('OK: migração, menus, senha oculta, permissões 0600 e persistência de sessões')
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()
        os.close(fd)
