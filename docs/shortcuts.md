# Atalhos do KiTTY CLI (`kty` / `kty.exe`)

Referência completa de atalhos de teclado, ações de mouse, navegação em menus e personalização de teclas do KiTTY CLI nativo (Linux/WSL e Windows 10/11).

---

## 1. Atalhos durante a sessão SSH

### Atalhos principais (configuráveis)

| Atalho padrão | Ação | Observações |
|---|---|---|
| `Ctrl+J` | Abre o popup **Sessão ativa** | Mantém o terminal SSH visível ao fundo e recebendo saída em tempo real |
| `Ctrl+F` | Abre **Alterar conexão** | Digite um IPv4 completo para conectar ou um trecho para filtrar IPs coletados na saída |
| `Ctrl+S` | **Salvar sessão** | Salva a sessão atual na lista de sessões salvas |

> Esses três atalhos podem ser alterados em **Configurações** (veja a seção [Como alterar os atalhos](#5-como-alterar-os-atalhos)).

### Abas, busca e controle da aplicação (fixos)

| Atalho | Ação |
|---|---|
| `Alt+1` a `Alt+9` | Seleciona diretamente a aba pelo número (1 a 9) |
| `Alt+h` | Vai para a aba anterior (navegação circular entre todas as abas, até 16) |
| `Alt+l` | Vai para a próxima aba (navegação circular entre todas as abas, até 16) |
| `Alt+m` | Retorna ao **Menu principal** mantendo as sessões abertas em segundo plano |
| `Alt+/` | Abre a busca no histórico (`/`) no rodapé da aba |
| `Alt+n` | Vai para a próxima ocorrência da busca |
| `Alt+p` | Vai para a ocorrência anterior da busca |
| `Ctrl+Q` | Fecha apenas a aba ativa (ao fechar a última, volta ao menu principal) *(reservado)* |
| `Ctrl+X` | Encerra o KiTTY CLI e fecha todas as conexões *(reservado)* |

> **Dica de busca (`Alt+/`):** a busca é literal, ignora maiúsculas/minúsculas e percorre a tela e o histórico local (até 2.000 linhas). Para limpar o destaque, pressione `Alt+/` e confirme com `Enter` vazio. A tecla `/` sem `Alt` continua sendo enviada normalmente ao equipamento (ex.: busca no Vim).

---

## 2. Navegação nos menus e campos

### Listas e menus

| Tecla | Ação |
|---|---|
| `↑` / `↓` ou `k` / `j` | Move a seleção para cima / baixo (navegação estilo Vim) |
| `g` / `G` | Vai para o primeiro / último item da lista |
| `Enter` ou `Espaço` | Confirma a seleção (ou expande/recolhe grupos como **Abas ›**) |
| `Esc` | Volta ao menu anterior, recolhe grupo expandido (**Abas ⌄**) ou fecha o popup |
| `Ctrl+X` | Encerra o KiTTY CLI imediatamente a partir de qualquer menu |

### Menu principal e popup **Alterar conexão** (`Ctrl+F`)

| Tecla | Ação |
|---|---|
| `Tab` / `Shift+Tab` | No **Menu principal**: alterna e salva o perfil de credenciais ativo (**Padrão**, **Sem credenciais** ou perfis personalizados). Em **Alterar conexão** (`Ctrl+F`): alterna o perfil apenas para a nova conexão |
| `0–9` e `.` | No **Menu principal**: digita diretamente no campo de busca rápida por IPv4 |
| `Backspace` | Apaga o último caractere digitado na busca rápida |
| `Enter` ou `Espaço` | Com IP digitado no menu principal, conecta usando o perfil ativo |
| `Esc` | Limpa a busca rápida (se já estiver vazia, sai do programa) |

### Campos de texto e senha

| Tecla | Ação |
|---|---|
| `Enter` (vazio) | Mantém o valor atual sem alterar |
| `-` + `Enter` | Limpa o campo (ou remove a senha salva) |
| `Backspace` | Apaga o último caractere |
| `Esc` | Cancela a edição sem salvar |

> Em campos de texto, `j`, `k`, `g`, `G` e `Espaço` funcionam como texto normal.

---

## 3. Ações com o mouse (durante a sessão SSH)

| Ação do mouse | Comportamento |
|---|---|
| **Roda do mouse** | Rola pelo histórico local da aba (até 2.000 linhas, 3 linhas por passo) |
| **Clique esquerdo no número da aba** | Seleciona a aba clicada na barra superior |
| **Clique esquerdo em IPv4 em ciano** | Abre uma nova aba para o IP clicado usando o perfil de credenciais ativo (respeitando o filtro de **Configurações → IPs clicáveis**) |
| **Arrastar com botão esquerdo e soltar** | Seleciona o trecho e copia automaticamente ao soltar (Linux/WSL: `wl-copy`, `xclip`, `tmux` ou OSC 52; Windows: clipboard Win32) |
| **Clique direito** | Cola o texto da área de transferência na sessão ativa (quebras de linha são enviadas como `CR` e podem executar comandos imediatamente) |
| **Shift + arrasto** | Seleção nativa do emulador de terminal (quando suportada pelo terminal) |

---

## 4. Prompts interativos do SSH

| Situação | Teclas |
|---|---|
| **Algoritmo legado (weak crypto)** | `Enter` ou `y` aceita e continua; `n` recusa |
| **Chave de host desconhecida** | `Enter` ou `n` conecta uma vez sem salvar; `y` grava a chave; `i` mostra detalhes/fingerprints; `q` cancela |
| **Chave de host conhecida alterada** | `Enter` cancela por segurança |

---

## 5. Como alterar os atalhos

Os três atalhos configuráveis da sessão são:
1. **Voltar ao menu** (padrão: `Ctrl+J`)
2. **Salvar sessão** (padrão: `Ctrl+S`)
3. **Abrir busca** (padrão: `Ctrl+F`)

### Passo a passo

1. Abra o menu de configurações:
   - Pelo menu inicial: **Configurações / usuário / atalhos**
   - Durante uma sessão SSH: pressione `Ctrl+J` (ou seu atalho atual de menu) → **Configurações**
2. Selecione o atalho desejado (**Voltar ao menu**, **Salvar sessão** ou **Abrir busca**).
3. Na tela **Alterar atalho**, informe a nova combinação de uma das duas formas:
   - **Pressionando diretamente** a combinação desejada (ex.: `Ctrl+K`, `Ctrl+]`), **ou**
   - **Digitando em texto** e confirmando com `Enter`:
     - Apenas a letra: `K`
     - Forma completa: `Ctrl+K` (espaços e maiúsculas/minúsculas são ignorados)
     - Notação caret: `^K`
     - Colchete de fechamento: `Ctrl+]` ou `^]`
4. Pressione `Enter` vazio para manter o atalho atual ou `Esc` para cancelar.

### Regras e limitações

- **Teclas aceitas:** `Ctrl+A` até `Ctrl+Z` e `Ctrl+]`.
- **Atalhos reservados (não permitidos):** `Ctrl+X` (sair da aplicação) e `Ctrl+Q` (fechar aba ativa).
- **Prevenção de conflitos:** não é possível atribuir o mesmo atalho a mais de uma função; o editor exibe aviso na tela e mantém a configuração anterior.
- **Consumo local:** os atalhos escolhidos são interceptados pelo KiTTY CLI e não são enviados ao equipamento remoto. Evite escolher teclas que você precisa enviar com frequência no equipamento (por exemplo, `Ctrl+C` ou `Ctrl+Z`).
- **Nota sobre `Ctrl+J`:** `Ctrl+J` usa o código ASCII `LF` (`0x0A`), enquanto a tecla `Enter` envia `CR` (`0x0D`), por isso `Enter` continua funcionando normalmente no equipamento.

### Onde os atalhos ficam salvos

As alterações são gravadas automaticamente no arquivo binário `native.dat`:
- **Linux / WSL:** `$XDG_CONFIG_HOME/kitty-cli/native.dat` ou `~/.config/kitty-cli/native.dat` (permissão `0600`)
- **Windows 10/11:** `%APPDATA%\kitty-cli\native.dat`

Configurações herdadas de versões anteriores (`KITCLI1` / `KITCLI2`) que ainda usavam o padrão antigo `Ctrl+]` são migradas automaticamente para `Ctrl+J`; atalhos personalizados são preservados.

---

## 6. Compatibilidade com `tmux` e teclados estendidos

- **`tmux` (Linux/WSL):** quando o menu usa `Ctrl+J` e existe o binding global `bind -n C-j select-pane -D` (ou `bind-key -T root C-j select-pane -D`), o KiTTY CLI aplica automaticamente uma regra condicional no servidor `tmux` atual para encaminhar `Ctrl+J` ao `kty`/`kitty-cli` quando ele estiver em primeiro plano, mantendo a navegação de painéis nos demais programas. Outros bindings personalizados não são alterados. Se você recarregar o `.tmux.conf`, basta reabrir o KiTTY CLI para reaplicar a regra.
- **Teclado numérico e travas:** no Linux/WSL, o KiTTY CLI reconhece formatos estendidos (`CSI u` e `modifyOtherKeys`), traduz códigos do teclado numérico e ignora `Num Lock` / `Caps Lock` ao identificar atalhos. No Windows, a leitura direta de eventos do console (`ReadConsoleInputW`) trata `Ctrl`, `Alt`, `Shift` e `AltGr` nativamente.
