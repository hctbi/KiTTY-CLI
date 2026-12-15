"""Regression: recover a Ctrl+C menu binding; support typed and actual Ctrl keys."""
import ctypes
import os
import pty
import select
import struct
import subprocess
import tempfile
import time
from pathlib import Path

binary=Path(__file__).resolve().parents[1]/'kitty-cli'
class ProfileV1(ctypes.Structure):
    _fields_=[(name,ctypes.c_char*size) for name,size in [('name',80),('host',256),('user',80),('port',8),('key',512)]]
class ConfigV1(ctypes.Structure):
    _fields_=[('magic',ctypes.c_char*8),('user',ctypes.c_char*80),('menu_key',ctypes.c_int),('save_key',ctypes.c_int),('colour',ctypes.c_int),('count',ctypes.c_int),('profiles',ProfileV1*64)]
with tempfile.TemporaryDirectory() as tmp:
    directory=Path(tmp)/'kitty-cli'; directory.mkdir()
    config=directory/'native.dat'
    old=ConfigV1(); old.magic=b'KITCLI1'; old.menu_key=3; old.save_key=19; old.colour=1
    config.write_bytes(bytes(old))
    master,slave=pty.openpty()
    proc=subprocess.Popen([str(binary)],stdin=slave,stdout=slave,stderr=slave,
                          env=dict(os.environ,TERM='xterm',XDG_CONFIG_HOME=tmp))
    os.close(slave)
    pending=b''
    def expect(text):
        global pending
        needle=text.encode(); deadline=time.monotonic()+5
        while needle not in pending and time.monotonic()<deadline:
            ready,_,_=select.select([master],[],[],.1)
            if ready: pending+=os.read(master,65536)
        assert needle in pending,(text,pending)
        pending=pending.split(needle,1)[1]
    def send(data):
        os.write(master,data); time.sleep(.1)
    def binding():
        return struct.unpack_from('i',config.read_bytes(),88)[0]
    def editor():
        send(b'jj\r'); expect('Atalho:')
    def assigned(value,expected):
        send(value); expect('Voltar ao menu'); assert binding()==expected
    try:
        expect('Nova conex'); send(b'jj\r'); expect('Ctrl+C')
        editor(); assigned(b'Ctrl+J\r',10)
        editor(); assigned(b'^K\r',11)
        editor(); assigned(b'J\r',10)
        editor(); assigned(b'\x03',3)  # Ctrl+C must be captured without SIGINT.
        assert proc.poll() is None
        editor(); send(b'\x06'); expect('Atalho j')  # Search already uses Ctrl+F.
        assert binding()==3
        assigned(b'Ctrl + J\r',10)
        editor(); assigned(b'\x0a',10)  # Direct Ctrl+J is distinct from CR/Enter.
        editor(); assigned(b'\x1b',10)  # Cancel preserves the binding.
        editor(); assigned(b'Ctrl+]\r',29)
        send(b'\x1b'); expect('Nova conex'); send(b'\x1b')
        assert proc.wait(timeout=5)==0
        assert binding()==29
        os.close(master)
        master,slave=pty.openpty()
        proc=subprocess.Popen([str(binary)],stdin=slave,stdout=slave,stderr=slave,
                              env=dict(os.environ,TERM='xterm',XDG_CONFIG_HOME=tmp))
        os.close(slave); pending=b''
        expect('Nova conex'); send(b'jj\r'); expect('Ctrl+]')
        editor(); assigned(b'Ctrl+J\r',10)
        send(b'\x1b'); expect('Nova conex'); send(b'\x1b')
        assert proc.wait(timeout=5)==0
        assert binding()==10
        print('OK: Ctrl+C -> Ctrl+J, formatos textuais, captura direta, conflitos e cancelamento')
    finally:
        if proc.poll() is None: proc.kill(); proc.wait()
        os.close(master)
