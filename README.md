# KiTTY CLI (`kty`)

Fork do PuTTY 0.76 inspirado no KiTTY. Feito para rodar em linha de comando (CLI nativa em C), com abas SSH, sessões salvas, perfis de credenciais, busca rápida por IPv4, busca no histórico, realce de sintaxe e suporte a mouse.

Funciona nativamente no **Linux** e no **Windows 10 (1809+) / Windows 11** sobre **CMD**, **PowerShell** e **Windows Terminal** (`kty.exe`).

A versão Windows do projeto ainda não foi muito testada, em casos de ocorrências de bugs favor reportarem. 
 
# [Atalhos e comandos](docs/shortcuts.md)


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
ln -sf "$(pwd)/native-cli/kitty-cli" ~/.local/bin/kty :ou o nome do atalho de sua preferencia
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

No Windows, substitua `kty` por `kty.exe` (ou `.\native-cli\kty.exe`). Ou então adicione a ferramenta no seu path do Windows com o nome de sua escolha.

## Documentação

- [KiTTY-0.76.1.13/native-cli/README.md](KiTTY-0.76.1.13/native-cli/README.md): detalhes operacionais da CLI nativa.
