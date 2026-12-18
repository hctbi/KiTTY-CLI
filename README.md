# KiTTY CLI (`kty`)

Fork do PuTTY 0.76 inspirado no KiTTY. Feito para rodar em linha de comando (CLI nativa em C), com abas SSH, sessões salvas, perfis de credenciais, busca rápida por IPv4, busca no histórico, realce de sintaxe e suporte a mouse.

Funciona nativamente no **Linux** e no **Windows 10 (1809+) / Windows 11** sobre **CMD**, **PowerShell** e **Windows Terminal** (`kty.exe`).

A versão Windows do projeto ainda não foi muito testada, em casos de ocorrências de bugs favor reportarem. 

# Video demo

https://github.com/user-attachments/assets/9c27d645-506e-4199-844a-ad73d3bba559
 
# [Atalhos e comandos](docs/shortcuts.md)


## Como compilar no Windows (CMD e PowerShell)

### Pré-requisitos
- Windows 10 (1809+) ou Windows 11
- Compilador `gcc` (MinGW-W64 x86_64 UCRT) no `PATH` (ex.: WinLibs via `winget install BrechtSanders.WinLibs.POSIX.UCRT`)
- PowerShell

O `libvterm` 0.3.3 já está incluído em `src/native-cli/third_party/libvterm/` e o backend SSH Windows é compilado diretamente de `src/0.76_My_PuTTY/`.

### Compilação e execução
A partir da raiz do repositório:

```powershell
powershell -ExecutionPolicy Bypass -File src/native-cli/build-win.ps1
.\src\native-cli\kitty-cli.exe --self-test
.\src\native-cli\kitty-cli.exe --backend -V
.\src\native-cli\kty.exe
```

- Os binários gerados são `src/native-cli/kitty-cli.exe` e `src/native-cli/kty.exe` (standalone, sem DLLs externas).
- Para reconstruir a árvore `src/native-cli/build-win/` do zero, execute com `-Clean`:
  ```powershell
  powershell -ExecutionPolicy Bypass -File src/native-cli/build-win.ps1 -Clean
  ```
- As configurações ficam em `%APPDATA%\kitty-cli\native.dat` (criptografadas com Windows DPAPI, vinculadas à conta do usuário logado).

## Como compilar no Linux e WSL

### Pré-requisitos
- Compilador C (`gcc`), `make`, `patch`, `tar`, `ncurses` (wide-char) e `libvterm`
- `python3` (apenas para os testes automatizados)
- O arquivo `putty-0.76.tar.gz` na raiz do repositório (um nível acima de `src/`)

### Compilação, verificação e execução
A partir da raiz do repositório:

```sh
sh src/native-cli/build.sh
./src/native-cli/kitty-cli --self-test
./src/native-cli/kitty-cli
```

Opcionalmente, crie um link simbólico no seu `PATH`:

```sh
ln -sf "$(pwd)/src/native-cli/kitty-cli" ~/.local/bin/kty # ou o nome do atalho de sua preferência
```

Para rodar a suíte de testes no Linux/WSL:

```sh
./src/native-cli/kitty-cli --self-test
python3 src/native-cli/test_ui.py
python3 src/native-cli/tests/test_shortcuts.py
python3 src/native-cli/tests/test_tmux.py
sh src/native-cli/tests/test_sessions.sh
```

## Uso básico

```sh
kty
kty 10.10.199.42
kty --session "Switch central"
kty --help
kty --version
```

No Windows, substitua `kty` por `kty.exe` (ou `.\src\native-cli\kty.exe`). Ou então adicione a ferramenta no seu PATH do Windows com o nome de sua escolha.

## Documentação e Contribuição
- [Codex](https://learn.chatgpt.com/pt-BR/docs/codex/cli) by OpenAI: Agent utilizado como código assistido para o desenvolvimento do projeto.
- [Antigravity](https://antigravity.google/) by Google: Agent utilizado no port da ferramenta de Linux para Windows e na criação do vídeo de demonstração.
- [docs/shortcuts.md](docs/shortcuts.md): guia de atalhos, mouse e personalização de teclas.
- [src/native-cli/README.md](src/native-cli/README.md): detalhes operacionais da CLI nativa.
