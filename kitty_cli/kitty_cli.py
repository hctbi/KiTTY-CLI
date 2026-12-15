#!/usr/bin/env python3
"""Cliente interativo para o terminal local, usando o cliente OpenSSH."""
import argparse
import fcntl
import ipaddress
import json
import os
from pathlib import Path
import re
import select
import shutil
import signal
import sys
import termios
import tempfile
import tty

from highlight import spans

IP_RE = re.compile(r'(?<![\w.])(?:[0-9]{1,3}\.){3}[0-9]{1,3}(?![\w.])')
# CSI, OSC, DCS e sequências ESC simples. Dados incompletos são conservados.
ESC_RE = re.compile(rb'\x1b(?:\[[0-?]*[ -/]*[@-~]|\][^\x07\x1b]*(?:\x07|\x1b\\)|[PX^_][^\x1b]*\x1b\\|[ -/]+[0-~]|(?![\[\]PX^_])[0-~])')


def discover_ips(text):
    result = []
    for match in IP_RE.finditer(text):
        try:
            address = ipaddress.IPv4Address(match.group())
        except ValueError:
            continue
        if address.packed[2] in (0, 199, 255):
            result.append(str(address))
    return result


class Output:
    def __init__(self, enabled=True):
        self.enabled = enabled
        self.pending = b''
        self.sgr = b''
        self.addresses = []
        self.scan_tail = ''

    def scan(self, text):
        combined = self.scan_tail + text
        # Não aceita um endereço truncado no fim de um bloco de leitura.
        complete = combined
        tail = re.search(r'[0-9.]+\Z', combined)
        if tail:
            complete = combined[:tail.start()]
        for address in discover_ips(complete):
            if address not in self.addresses:
                self.addresses.append(address)
                self.addresses = self.addresses[-100:]
        self.scan_tail = combined[-32:]

    def plain(self, data):
        text = data.decode('utf-8', 'surrogateescape')
        self.scan(text)
        if not self.enabled:
            return data
        result = bytearray()
        pos = 0
        for start, end, color, bold in spans(text):
            result.extend(text[pos:start].encode('utf-8', 'surrogateescape'))
            result.extend(('\x1b[%s%dm' % ('1;' if bold else '22;', color)).encode())
            result.extend(text[start:end].encode('utf-8', 'surrogateescape'))
            result.extend(b'\x1b[0m' + self.sgr)
            pos = end
        result.extend(text[pos:].encode('utf-8', 'surrogateescape'))
        return bytes(result)

    def feed(self, data, flush=False, final=False):
        self.pending += data
        result = bytearray()
        while self.pending:
            esc = self.pending.find(b'\x1b')
            if esc == 0:
                match = ESC_RE.match(self.pending)
                if not match:
                    # Um limite evita acumular dados indefinidamente numa sequência inválida.
                    if len(self.pending) > 65536 or final:
                        result.extend(self.pending[:1]); self.pending = self.pending[1:]
                        continue
                    break
                seq = match.group()
                if seq.startswith(b'\x1b[') and seq.endswith(b'm'):
                    params = seq[2:-1].split(b';')
                    if not params or params[0] in (b'', b'0'):
                        self.sgr = seq
                    else:
                        self.sgr += seq
                    if len(self.sgr) > 4096:
                        self.sgr = self.sgr[-4096:]
                result.extend(seq)
                self.pending = self.pending[len(seq):]
            else:
                end = esc if esc >= 0 else len(self.pending)
                # Aguarda palavras e endereços até o delimitador ou breve ociosidade.
                if esc < 0 and not flush:
                    tail = re.search(rb'[A-Za-z0-9_./-]+\Z', self.pending[:end])
                    if tail:
                        end = tail.start()
                if not end:
                    if len(self.pending) > 65536:
                        end = len(self.pending) - 256
                    else:
                        break
                result.extend(self.plain(self.pending[:end]))
                self.pending = self.pending[end:]
        return bytes(result)


def write_all(fd, data):
    while data:
        try:
            n = os.write(fd, data)
        except InterruptedError:
            continue
        data = data[n:]


def winsize(master):
    try:
        fcntl.ioctl(master, termios.TIOCSWINSZ, fcntl.ioctl(0, termios.TIOCGWINSZ, b'\0' * 8))
    except OSError:
        pass


def configure_user(config, ssh_args):
    current = config.get('usuario') or '(nenhum)'
    print(f'Usuário padrão atual: {current}', flush=True)
    print('Digite o novo usuário, - para remover ou Enter para cancelar.', flush=True)
    try:
        value = input('Usuário: ').strip()
    except (EOFError, KeyboardInterrupt):
        print()
        return
    if not value:
        return
    if any(c.isspace() for c in value) or '@' in value:
        print('Usuário inválido.', flush=True)
        return
    updated = dict(config)
    if value == '-':
        updated.pop('usuario', None)
    else:
        updated['usuario'] = value
    try:
        save_config(updated)
    except OSError as exc:
        print(f'Não foi possível salvar a configuração: {exc}', flush=True)
        return
    config.clear()
    config.update(updated)
    if '-l' in ssh_args:
        index = ssh_args.index('-l')
        del ssh_args[index:index + 2]
    if value != '-':
        ssh_args[0:0] = ['-l', value]
    print('Usuário padrão atualizado.', flush=True)


def menu(output, config=None, ssh_args=None):
    query = ''
    while True:
        print('\n\r\nKiTTY CLI — buscar conexão (Enter para voltar)', flush=True)
        addresses = [ip for ip in reversed(output.addresses) if query in ip][:30]
        if query:
            print(f'Busca: {query}', flush=True)
        if not addresses:
            print('Nenhum IP encontrado na sessão.', flush=True)
        for i, address in enumerate(addresses, 1):
            print(f'{i:2}. {address}', flush=True)
        try:
            value = input('Número, parte do IP, IPv4 completo ou U para usuário: ').strip()
        except (EOFError, KeyboardInterrupt):
            return None
        if not value:
            return None
        if value.lower() == 'u' and config is not None and ssh_args is not None:
            configure_user(config, ssh_args)
            continue
        if value.isdecimal() and 1 <= int(value) <= len(addresses):
            return addresses[int(value) - 1]
        try:
            return str(ipaddress.IPv4Address(value))
        except ValueError:
            if re.fullmatch(r'[0-9.]+', value):
                query = value
            else:
                print('Digite apenas números e pontos para buscar um IP.', flush=True)


def session(host, ssh_args, enabled, original, nested_args=None, config=None):
    pid, master = os.forkpty()
    if pid == 0:
        try:
            os.execvp('ssh', ['ssh', *ssh_args, '--', host])
        except OSError as exc:
            print(f'Não foi possível executar ssh: {exc}', file=sys.stderr)
            os._exit(127)
    winsize(master)
    previous_winch = signal.getsignal(signal.SIGWINCH)
    signal.signal(signal.SIGWINCH, lambda *_: winsize(master))
    output = Output(enabled)
    status = None
    try:
        tty.setraw(0)
        while True:
            ready, _, _ = select.select([0, master], [], [], 0.05 if output.pending else None)
            if not ready:
                write_all(1, output.feed(b'', flush=True))
                continue
            if master in ready:
                try:
                    data = os.read(master, 65536)
                except OSError:
                    data = b''
                if not data:
                    write_all(1, output.feed(b'', flush=True, final=True))
                    break
                write_all(1, output.feed(data))
            if 0 in ready:
                data = os.read(0, 4096)
                if not data:
                    break
                if b'\x1d' in data:
                    before, _, after = data.partition(b'\x1d')
                    if before:
                        write_all(master, before)
                    write_all(1, output.feed(b'', flush=True))
                    termios.tcsetattr(0, termios.TCSADRAIN, original)
                    active_args = nested_args if nested_args is not None else ssh_args
                    target = menu(output, config, active_args)
                    if target:
                        print(f'Conectando a {target}; ao sair, você volta à sessão anterior.', flush=True)
                        session(target, active_args, enabled, original, config=config)
                    tty.setraw(0)
                    print('\r\nRetornando à sessão anterior.\r', flush=True)
                    winsize(master)
                    if after:
                        write_all(master, after)
                else:
                    write_all(master, data)
    finally:
        termios.tcsetattr(0, termios.TCSADRAIN, original)
        signal.signal(signal.SIGWINCH, previous_winch)
        os.close(master)
        try:
            _, status = os.waitpid(pid, 0)
        except ChildProcessError:
            pass
    return os.waitstatus_to_exitcode(status) if status is not None else 1


def config_path():
    base = os.environ.get('XDG_CONFIG_HOME')
    return (Path(base) if base and os.path.isabs(base) else Path.home() / '.config') / 'kitty-cli' / 'config.json'


def load_config():
    try:
        with config_path().open(encoding='utf-8') as file:
            data = json.load(file)
    except FileNotFoundError:
        return {}
    if not isinstance(data, dict) or ('usuario' in data and not isinstance(data['usuario'], str)):
        raise ValueError('formato de configuração inválido')
    return data


def save_config(config):
    path = config_path()
    path.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    fd, temporary = tempfile.mkstemp(prefix='.config-', dir=path.parent)
    try:
        with os.fdopen(fd, 'w', encoding='utf-8') as file:
            json.dump(config, file, ensure_ascii=False, indent=2)
            file.write('\n')
        os.replace(temporary, path)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def start_menu(config, ssh_args):
    while True:
        print('\nKiTTY CLI')
        print(f"Usuário padrão: {config.get('usuario') or '(não configurado)'}")
        print('1. Conectar')
        print('2. Configurar usuário padrão')
        print('0. Sair')
        try:
            choice = input('Escolha uma opção: ').strip()
            if choice == '1':
                host = input('Endereço ou nome do servidor: ').strip()
                if host:
                    return host
            elif choice == '2':
                configure_user(config, ssh_args)
            elif choice in ('0', ''):
                return None
            else:
                print('Opção inválida.')
        except (EOFError, KeyboardInterrupt):
            print()
            return None


def main():
    parser = argparse.ArgumentParser(description='SSH interativo com realce KiTTY. Ctrl+] abre o menu de conexões.')
    parser.add_argument('--sem-cor', action='store_true', help='desativa o realce')
    parser.add_argument('-l', '--usuario', help='usuário SSH')
    saved = parser.add_mutually_exclusive_group()
    saved.add_argument('--salvar-usuario', metavar='USUARIO', help='salva o usuário SSH padrão')
    saved.add_argument('--remover-usuario', action='store_true', help='remove o usuário SSH padrão')
    parser.add_argument('-p', '--porta', type=int, help='porta SSH')
    parser.add_argument('-i', '--identidade', help='arquivo de chave privada')
    parser.add_argument('host', nargs='?', help='servidor inicial (nome ou IP)')
    args = parser.parse_args()
    try:
        config = load_config()
        if args.salvar_usuario is not None:
            if not args.salvar_usuario.strip() or any(c.isspace() for c in args.salvar_usuario):
                parser.error('usuário inválido')
            config['usuario'] = args.salvar_usuario
            save_config(config)
            print(f'Usuário padrão salvo: {args.salvar_usuario}')
        elif args.remover_usuario:
            config.pop('usuario', None)
            save_config(config)
            print('Usuário padrão removido.')
    except (OSError, ValueError) as exc:
        parser.error(f'não foi possível acessar a configuração: {exc}')
    if (args.salvar_usuario is not None or args.remover_usuario) and args.host is None:
        return 0
    if not os.isatty(0) or not os.isatty(1):
        parser.error('é necessário executar em um terminal interativo')
    user = args.usuario or config.get('usuario')
    ssh_args = []
    for flag, value in (('-l', user), ('-p', args.porta), ('-i', args.identidade)):
        if value is not None:
            ssh_args.extend((flag, str(value)))
    if args.host is None:
        args.host = start_menu(config, ssh_args)
        if not args.host:
            return 0
    if not shutil.which('ssh'):
        parser.error('cliente ssh não encontrado; instale o pacote openssh')
    if args.host.startswith('-'):
        parser.error('host inválido')
    if args.porta is not None and not 1 <= args.porta <= 65535:
        parser.error('porta deve estar entre 1 e 65535')
    original = termios.tcgetattr(0)
    # Um usuário explícito no destino tem precedência sobre o padrão salvo.
    initial_args = ssh_args
    if '@' in args.host and args.usuario is None and '-l' in ssh_args:
        index = ssh_args.index('-l')
        initial_args = ssh_args[:index] + ssh_args[index + 2:]
    return session(args.host, initial_args, not args.sem_cor, original, ssh_args, config)


if __name__ == '__main__':
    sys.exit(main())
