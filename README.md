# KiTTY CLI (`kty`)

Fork do KiTTY feito para rodar em linha de comando (CLI nativa em C), com abas SSH, sessões salvas, perfis de credenciais, busca rápida por IPv4, busca no histórico, realce de sintaxe e suporte a mouse.

Funciona nativamente no **Linux / WSL** (`kty`) e no **Windows 10 (1809+) / Windows 11** sobre **CMD**, **PowerShell** e **Windows Terminal** (`kty.exe`).

## Como compilar no Windows (CMD e PowerShell)

### Pré-requisitos
- Windows 10 (1809+) ou Windows 11
- Compilador `gcc` (MinGW-W64 x86_64 UCRT) no `PATH` (ex.: WinLibs via `winget install BrechtSanders.WinLibs.POSIX.UCRT`)
- PowerShell

O `libvterm` 0.3.3 já está incluído em `KiTTY-0.76.1.13/native-cli/third_party/libvterm/` e o backend SSH Windows é compilado diretamente de `KiTTY-0.76.1.13/0.76_My_PuTTY/`.

### Compilação e execução
A partir da pasta `KiTTY-0.76.1.13`:

```powershell
cd KiTTY-0.76.1.13
powershell -ExecutionPolicy Bypass -File native-cli/build-win.ps1
.\native-cli\kitty-cli.exe --self-test
.\native-cli\kitty-cli.exe --backend -V
.\native-cli\kty.exe
```

- Os binários gerados são `native-cli/kitty-cli.exe` e `native-cli/kty.exe` (standalone, sem DLLs externas).
- Para reconstruir a árvore `native-cli/build-win/` do zero, execute com `-Clean`:
  ```powershell
  powershell -ExecutionPolicy Bypass -File native-cli/build-win.ps1 -Clean
  ```
- As configurações ficam em `%APPDATA%\kitty-cli\native.dat`.

## Como compilar no Linux e WSL

### Pré-requisitos
- Compilador C (`gcc`), `make`, `patch`, `tar`, `ncurses` (wide-char) e `libvterm`
- `python3` (apenas para os testes automatizados)
- O arquivo `putty-0.76.tar.gz` na raiz do projeto (um nível acima de `KiTTY-0.76.1.13/`)

No Arch Linux / Arch no WSL:

```sh
sudo pacman -S base-devel ncurses libvterm python
```

### Compilação, verificação e execução
A partir da pasta `KiTTY-0.76.1.13`:

```sh
cd KiTTY-0.76.1.13
sh native-cli/build.sh
./native-cli/kitty-cli --self-test
./native-cli/kitty-cli
```

Opcionalmente, crie um link simbólico no seu `PATH`:

```sh
ln -sf "$(pwd)/native-cli/kitty-cli" ~/.local/bin/kty
```

Para rodar a suíte de testes no Linux/WSL:

```sh
./native-cli/kitty-cli --self-test
python3 native-cli/test_ui.py
python3 native-cli/tests/test_shortcuts.py
python3 native-cli/tests/test_tmux.py
sh native-cli/tests/test_sessions.sh
```

## Uso básico

```sh
kty
kty 10.10.199.42
kty --session "Switch central"
kty --help
kty --version
```

No Windows, substitua `kty` por `kty.exe` (ou `.\native-cli\kty.exe`).

## Documentação

- [mods.md](mods.md): recursos atuais, atalhos e comportamento voltado ao usuário.
- [projeto.md](projeto.md): arquitetura, mapa de arquivos/funções, persistência e guia de manutenção.
- [KiTTY-0.76.1.13/native-cli/README.md](KiTTY-0.76.1.13/native-cli/README.md): detalhes operacionais da CLI nativa.
- [todo.md](todo.md): histórico de pedidos e validações.
