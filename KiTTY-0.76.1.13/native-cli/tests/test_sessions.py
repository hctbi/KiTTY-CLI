"""Exercise the native session controller against a deterministic C test backend."""
import os
import fcntl
import termios
import struct
import pty
import re
import select
import subprocess
import sys
import tempfile
import time
from pathlib import Path
from terminal_screen import Screen

with tempfile.TemporaryDirectory() as tmp:
    clipboard=Path(tmp)/'wl-paste'
    clipboard.write_text("#!/bin/sh\nprintf 'um\\r\\ndois\\n'\n")
    clipboard.chmod(0o755)
    copy_sink=Path(tmp)/'wl-copy'
    copy_sink.write_text('#!/bin/sh\ncat > "$XDG_CONFIG_HOME/copied-text"\n')
    copy_sink.chmod(0o755)
    master, slave = pty.openpty()
    proc = subprocess.Popen([sys.argv[1]], stdin=slave, stdout=slave, stderr=slave,
                            env=dict(os.environ, TERM='xterm', XDG_CONFIG_HOME=tmp,
                                     WAYLAND_DISPLAY='test', PATH=tmp+os.pathsep+os.environ['PATH']))
    os.close(slave)
    pending = b''
    transcript=b''
    screen=Screen()
    screen.feed(b'ORIGINAL_SHELL')
    def expect(text):
        global pending, transcript
        needle = text.encode()
        deadline = time.monotonic()+5
        while needle not in pending and time.monotonic()<deadline:
            ready, _, _ = select.select([master], [], [], .1)
            if ready:
                data=os.read(master, 65536)
                transcript+=data
                screen.feed(data)
                pending = re.sub(rb"\x1b\[[0-9;]*m",b"",pending+data)
        assert needle in pending, (text, pending)
        pending = pending.split(needle, 1)[1]
    def send(data):
        os.write(master, data)
        time.sleep(.1)
    down = b'\x1bOB'
    try:
        expect('Nova conex')
        send(down+down+b'\n')
        expect('Voltar ao menu')
        send(b'\n')
        expect('Novo valor')
        send(b'operador\n')
        expect('operador')
        send(down+b'\n')
        expect('oculta;')
        send(b'senha-de-teste\n')
        expect('Voltar ao menu')
        send(b'\x1b')
        expect('Nova conex')
        # Direct search bar: no new-connection wizard.
        send(b'10.1.0.1 ')
        expect('BACKEND:10.1.0.1 USER:operador AUTH:yes')
        expect('START:direct')
        expect('┘')
        assert screen.text().splitlines()[1].startswith('│')
        assert b'\x1b[0;1;36;49m10.1.199.42' in transcript
        ip_lines=screen.text().splitlines()
        row=next(i for i,line in enumerate(ip_lines,1) if '10.1.199.42' in line)
        column=ip_lines[row-1].index('10.1.199.42')+2
        send(f'\x1b[<0;{column};{row}M\x1b[<0;{column};{row}m'.encode())
        expect('BACKEND:10.1.199.42 USER:operador AUTH:yes')
        send(b'\r'); expect('BACKEND:10.1.0.1')
        expect('┘')
        pending=b''
        frame_start=len(transcript)
        send(b'z'); expect('┘')
        assert b'\x1b[2J' not in transcript[frame_start:]
        send(b'\x1b[<0;2;2M\x1b[<32;11;2M\x1b[<0;11;2m')
        assert (Path(tmp)/'copied-text').read_text()=='BACKGROUND'
        send(b'\x1b[<0;2;2M\x1b[<0;2;2m')
        send(b'a'); expect('REMOTE_ALTERNATE')
        assert 'BACKEND:10.1.0.1' not in screen.text(), screen.text()
        send(b'b'); expect('BACKEND:10.1.0.1')
        assert 'REMOTE_ALTERNATE' not in screen.text(), screen.text()
        # Resize while outside curses, then open the popup with a single Ctrl+F.
        screen.resize(25,80)
        fcntl.ioctl(master, termios.TIOCSWINSZ, struct.pack('HHHH',25,80,0,0))
        send(b'\x06')
        expect('Alterar conexão')
        assert 'Novo valor' not in screen.text()
        send(b'10.2.255.8\n')
        expect('BACKEND:10.2.255.8 USER:operador AUTH:yes')
        expect('START:direct')
        assert 'BACKEND:10.1.0.1' not in screen.text(), screen.text()
        assert 'ORIGINAL_SHELL' not in screen.text()
        expect('┘')
        bar=screen.text().splitlines()[0]
        assert bar.index('[1') < bar.index('[2'), bar
        column=bar.index('[1')+2
        send(f'\x1b[<0;{column};1M'.encode())
        expect('BACKEND:10.1.0.1')
        expect('┘')
        bar=screen.text().splitlines()[0]
        assert bar.index('[1') < bar.index('[2'), bar
        assert 'BACKEND:10.2.255.8' not in screen.text()
        send(b'\x1b[27;3;50~'); expect('BACKEND:10.2.255.8')
        send(b'\x1bm'); expect('Retomar conexão')
        send(b'\n'); expect('BACKEND:10.2.255.8')
        send(b'\x1bh'); expect('BACKEND:10.1.0.1')
        send(b'\x1bl'); expect('BACKEND:10.2.255.8')
        send(b'\x0a'); expect('Sessão ativa')
        send(b'j\n'); expect('Fechar aba')
        assert 'Sessão ativa' in screen.text() and 'Menu principal' in screen.text()
        send(b'j\n'); expect('Trocar aba')
        send(b'\n'); expect('BACKEND:10.1.0.1')
        send(b'\x1bl'); expect('BACKEND:10.2.255.8')
        send(b'\x06'); expect('Alterar conexão')
        header=screen.text().splitlines()[0]
        assert '[1' in header and '[2' in header and '10.2.255.8' in header, header
        send(b'\x1b'); expect('BACKEND:10.2.255.8')
        send(b's'); expect('HISTORY_LINE_44'); expect('┘')
        pending=b''
        send(b'\x1b[<64;20;8M'*20)
        expect('HISTORY_LINE_00')
        pending=b''
        send(b'\x1b[<65;20;8M'*20)
        expect('HISTORY_LINE_44')
        send(b'p'); send(b'\x1b[<2;20;8M')
        expect('PASTE_OK')
        send(b'\x1b/'); expect(' / ')
        assert screen.text().splitlines()[-2].lstrip('│ ').startswith('/')
        send(b'history_line_00\n'); expect('HISTORY_LINE_00'); expect('┘')
        assert 'HISTORY_LINE_00' in screen.text()
        send(b'\x1b/'); expect(' / ')
        assert screen.text().splitlines()[-2].lstrip('│ ').startswith('/')
        send(b'HISTORY_LINE_4\n'); expect('HISTORY_LINE_43')
        send(b'\x1bp'); expect('HISTORY_LINE_42')
        send(b'd'); expect('Conexão interrompida'); expect('┘')
        assert 'BEFORE_DISCONNECT' in screen.text()
        send(b'\x0a'); expect('Reconectar')
        send(b'G\n'); expect('Reconectando'); expect('BACKEND:10.2.255.8')
        expect('┘')
        header=screen.text().splitlines()[0]
        assert '[1' in header and '[2' in header and '[3' not in header,header
        assert 'BEFORE_DISCONNECT' in screen.text()
        send(b'v')
        send(b'\x1bh'); expect('BACKEND:10.1.0.1')
        send(b'\x1bm'); expect('Retomar conexão')
        deadline=time.monotonic()+5
        while not (Path(tmp)/'burst-complete').exists() and time.monotonic()<deadline:
            time.sleep(.05)
        assert (Path(tmp)/'burst-complete').exists(), 'background PTY was not drained in the main menu'
        send(b'\n'); expect('BACKEND:10.1.0.1')
        send(b'\x1bl'); expect('BACKGROUND_BURST')
        send(b'\x11')
        expect('BACKEND:10.1.0.1')
        assert 'BACKEND:10.2.255.8' not in screen.text(), screen.text()
        assert 'Conexão encerrada' not in screen.text()
        # Menu shortcut returns to the main actions of the active connection.
        send(b'\x0a')
        expect('Sessão ativa')
        expect('Sess')
        # The SSH screen remains visible outside the centered overlay and updates live.
        expect('\x1b[2;45H')
        # Saved sessions -> recent connections.
        send(b'jj\n')
        expect('dicionar manualmente')
        send(b'jj\n')
        expect('10.2.255.8')
        expect('10.1.0.1')
        # Cancel recent list, saved submenu, active connection menu.
        send(b'\x1b'); time.sleep(.6)
        send(b'\x1b'); time.sleep(.6)
        send(b'\x0a')
        expect('Sessão ativa')
        screen.resize(30,100)
        fcntl.ioctl(master, termios.TIOCSWINSZ, struct.pack('HHHH', 30, 100, 0, 0))
        expect('BACKEND:10.1.0.1')
        expect('┘')
        expect('\x1b[30;1H└')
        expect('┘')
        assert screen.text().splitlines()[-1].endswith('┘')
        send(b'\x0a')
        expect('Sessão ativa')
        send(b'j\n'); expect('Fechar todas as abas')
        send(b'jjj\n'); expect('Cancelar')
        send(b'j\n')
        expect('Todas as conexões foram fechadas.')
        assert 'Retomar conexão' not in screen.text()
        assert 'Fechar todas as conexões' not in screen.text()
        assert 'BACKEND:10.1.0.1' not in screen.text(), screen.text()
        send(b'jj\n'); expect('Perfis de credenciais')
        send(b'Gkk\n'); expect('Adicionar perfil')
        send(b'\n'); expect('Novo valor')
        send(b'Plantao\n'); expect('Usuário do perfil')
        send(b'plantonista\n'); expect('oculta;')
        send(b'senha-de-teste\n'); expect('Plantao')
        send(b'\x1b'); expect('Voltar ao menu')
        send(b'\x1b'); expect('Nova conex')
        send(b'\t'); expect('Sem credenciais')
        send(b'10.7.0.1\n'); expect('Usuário SSH')
        send(b'\n'); expect('Conexões — busca rápida')
        assert b'BACKEND:10.7.0.1' not in transcript
        send(b'10.7.0.1\n'); expect('Usuário SSH')
        send(b'operador-manual\n'); expect('BACKEND:10.7.0.1 USER:operador-manual AUTH:no')
        send(b'\r'); expect('Conexões — busca rápida')
        send(b'\t'); expect('Plantao')
        send(b'10.7.0.2\n'); expect('BACKEND:10.7.0.2 USER:plantonista AUTH:yes')
        send(b'\x06'); expect('Alterar conexão')
        send(b'10.7.0.3\t'); expect('adrão')
        send(b'\n'); expect('BACKEND:10.7.0.3 USER:operador AUTH:yes')
        send(b'\x1bm'); expect('Retomar conexão')
        assert 'Plantao' in screen.text()
        send(b'\x18')
        expect('\x1b[?1049l')
        assert 'ORIGINAL_SHELL' in screen.text(), (transcript.count(b'\x1b[?1049h'), transcript.count(b'\x1b[?1049l'),screen.text())
        assert b'Pressione Enter' not in transcript
        assert proc.wait(timeout=5)==0
        assert (Path(tmp)/'kitty-cli'/'native.dat').read_bytes().count(b'senha-de-teste') == 2
        print('OK: busca no menu, Ctrl+F, conexão aninhada, Ctrl+J, popup com fundo vivo, credenciais, recentes, telas isoladas e restauração do shell')
    finally:
        if proc.poll() is None:
            proc.kill(); proc.wait()
        screen.close()
        os.close(master)
