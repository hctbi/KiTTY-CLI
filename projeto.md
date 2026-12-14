# KiTTY CLI — guia de arquitetura e manutenção

Este documento descreve a versão nativa em C do KiTTY CLI, chamada de `kty` quando instalada no PATH. O projeto é um cliente de terminal para operar equipamentos via SSH, com abas, sessões salvas, perfis de credenciais, busca de destinos, realce e interação com mouse. A CLI reaproveita o motor do KiTTY/PuTTY 0.76 e as regras de realce do fork. Os equipamentos reais não fazem parte dos testes automatizados.

## Estrutura do projeto

A pasta externa `KiTTY/` contém o pacote de fontes Unix e o histórico de trabalho. O repositório Git dos fontes fica dentro de `KiTTY-0.76.1.13/`. Se for distribuir os fontes por Git, confira os arquivos adicionados ao repositório interno e entregue também o pacote externo exigido pelo build.

| Caminho relativo a este documento | Função |
|---|---|
| [putty-0.76.tar.gz](putty-0.76.tar.gz) | Base oficial usada no preparo inicial do build. Fornece `configure`, o Makefile gerado e implementações Unix que não estavam completas no fork. |
| `putty-0.76/` | Cópia extraída no diretório externo durante a investigação inicial. O build atual usa sua própria cópia em `native-cli/build/`. |
| `putty-0.76.tar.gz:Zone.Identifier` | Metadado de procedência criado pelo Windows. Não participa da compilação. |
| [mods.md](mods.md) e [todo.md](todo.md) | Registro de mudanças e pedidos de desenvolvimento. O comportamento atual deve ser conferido pelos fontes e testes. |
| `KiTTY-0.76.1.13/0.76_My_PuTTY/` | Base C do fork usada como sobreposição no build Unix. O script copia os `.c` e `.h` do primeiro nível, não os subdiretórios. |
| `KiTTY-0.76.1.13/0.76b_My_PuTTY/` | Outra árvore legada do fork. O build nativo descrito aqui seleciona `0.76_My_PuTTY/`. |
| [kitty_syntax.c](KiTTY-0.76.1.13/kitty_syntax.c) e [kitty_syntax.h](KiTTY-0.76.1.13/kitty_syntax.h) | Implementação e interface do realce original. A CLI compila o C direto da raiz do fork. |
| [native-cli/](KiTTY-0.76.1.13/native-cli) | Interface em C, controle das abas, integração com o backend, ajustes no código Unix e testes. |
| [kitty_cli/](KiTTY-0.76.1.13/kitty_cli) | Protótipo histórico em Python. `kitty_cli.py` é o aplicativo antigo, `highlight.py` contém seu realce, `test_kitty_cli.py` contém seus testes, e `README.md` descreve esse protótipo. O `kty` atual usa o binário em C. |
| `KiTTY-0.76.1.13/kitty*.c`, `kitty*.h`, `docs/`, `res/` e bibliotecas auxiliares | Fontes e recursos herdados do KiTTY gráfico, incluindo integração com Windows, armazenamento, scripts, utilitários, imagens e documentação histórica. A lista de objetos do build, e não a presença de um arquivo na árvore, determina se ele integra o executável. |

Os módulos legados da raiz incluem `kitty.c` e `kitty.h` para código central do KiTTY gráfico, `kitty_win` e `kitty_registry` para integração Windows, `kitty_settings`, `kitty_store`, `kitty_ini` e `kitty_savedump` para configurações e exportação, `kitty_ssh` e `kitty_proxy` para funcionalidades do fork, `kitty_launcher` e `kitty_puttytray` para lançamento e bandeja. `kitty_crypt`, `kitty_keygen`, `kitty_regex`, `kitty_image`, `kitty_commun` e `kitty_tools` agrupam utilitários legados. O script nativo não compila esses arquivos da raiz diretamente, com exceção de `kitty_syntax.c`. Para o backend SSH, o código efetivamente selecionado é o conjunto de objetos do Plink dentro da árvore preparada.

## Compilar, executar e transferir para outro PC

A versão atual suporta **Linux (inclusive Arch no WSL)** e **Windows 10 (1809+) / Windows 11** rodando sobre **CMD**, **PowerShell** e **Windows Terminal**.

### Linux e WSL

Usa um compilador C, make, patch, tar, ncurses de caracteres largos e libvterm. Python é usado pelos testes de interface.

A partir da pasta externa `KiTTY/`, em um Arch com as dependências instaladas:

```sh
cd KiTTY-0.76.1.13
sh native-cli/build.sh
./native-cli/kitty-cli --self-test
./native-cli/kitty-cli
```

Em Arch, os pacotes de build indicados pelo projeto são `base-devel`, `ncurses` e `libvterm`. O binário final está em `KiTTY-0.76.1.13/native-cli/kitty-cli`. Um link simbólico em `~/.local/bin/kty` pode apontar para ele.

### Windows 10/11 (CMD, PowerShell e Windows Terminal)

Usa `gcc` (MinGW-W64 x86_64 UCRT) e PowerShell. O build compila o backend Windows do Plink diretamente a partir de `0.76_My_PuTTY/` (inclusive `windows/` e `charset/`), os fontes embutidos do `libvterm` 0.3.3 em `native-cli/third_party/libvterm/`, `kitty_syntax.c` e a camada Windows (`platform_win.c` e `popup_win.c`), sem precisar de `putty-0.76.tar.gz`, `ncurses` ou DLLs externas.

A partir de `KiTTY-0.76.1.13`:

```powershell
powershell -ExecutionPolicy Bypass -File native-cli/build-win.ps1
.\native-cli\kitty-cli.exe --self-test
.\native-cli\kty.exe
```

O script gera `native-cli/kitty-cli.exe` e uma cópia em `native-cli/kty.exe` ligadas estaticamente a `libgcc` (dependendo apenas das DLLs nativas do Windows 10/11). Passe `-Clean` para recriar `native-cli/build-win/` do zero.

Formas de uso (Linux `kty` ou Windows `kty.exe`):

```sh
kty
kty 10.10.199.42
kty --session "Switch central"
kty --help
kty --version
kty --backend -V
```

O argumento IPv4 abre uma conexão com o perfil de credenciais ativo. `--session` localiza uma sessão cadastrada por nome exato. `--backend` chama diretamente a entrada do Plink integrada no binário e usa a interface de argumentos dele.

### O que o build.sh faz

1. Usa como área de trabalho `native-cli/build/putty-0.76/`. Se o Makefile ainda não existir, extrai `../putty-0.76.tar.gz` em relação à raiz interna, copia os fontes de `0.76_My_PuTTY/` por cima e roda `configure --without-gtk`.
2. Corrige, na cópia de compilação, o include de `noterm.c`, remove `winerror.h` de `sshshare.c` e ajusta `rxvt_homeend` para o tipo booleano esperado pelo build Unix.
3. Aplica os dois patches de prompts em `unix/uxcons.c`. O script verifica marcadores antes de aplicar cada patch a uma árvore já preparada.
4. Executa `make -j2 plink`. Compila uma segunda entrada a partir de `unix/uxplink.c` com `-Dmain=kitty_backend_main`. O `main` da aplicação permanece o de `native-cli/main.c`.
5. Gera `kitty-link.mk` para consultar `plink_OBJECTS` no Makefile e exclui o `unix/uxplink.o` que tem o `main` original. Liga os objetos resultantes com UI (`main.c`), popup (`popup.c`), plataforma (`platform_unix.c`), realce (`kitty_syntax.c`), `libversion.a`, `ncursesw`, `vterm`, `util` e `m`.

### O que o build-win.ps1 faz

1. Copia os fontes de `0.76_My_PuTTY/` (`*.[ch]`, `windows/*.[ch]` e `charset/*.[ch]`) para `native-cli/build-win/putty/`, sem alterar os arquivos versionados.
2. Corrige na cópia o include de `noterm.c`, ajusta `rxvt_homeend` para booleano sem `MOD_PERSO`, neutraliza a verificação sem guarda de `MOD_PERSO` em `windows/winstore.c` e aplica em `windows/wincons.c` as políticas de prompt de `win-weak-crypto-enter.patch` e `win-unknown-host-enter.patch`.
3. Compila os objetos do Plink Windows, `windows/winplink.c` com `-Dmain=kitty_backend_main`, o `libvterm` 0.3.3 em `native-cli/third_party/libvterm/`, `kitty_syntax.c`, `main.c`, `popup_win.c` e `platform_win.c`.
4. Liga tudo em `native-cli/kitty-cli.exe` (e copia para `native-cli/kty.exe`) com `-static-libgcc` e apenas bibliotecas do sistema Windows (`ws2_32`, `advapi32`, `user32`, `kernel32`, etc.).

A sobreposição do fork é copiada apenas no preparo inicial. Se editar um arquivo de `0.76_My_PuTTY/`, ou alterar um patch já aplicado, preserve uma cópia do build se precisar inspecioná-lo e gere a árvore novamente para incorporar a mudança. `main.c`, `popup.c` e `kitty_syntax.c` são recompilados direto dos fontes a cada execução do script. No outro PC, leve o pacote `putty-0.76.tar.gz` junto da pasta interna e prefira gerar um build local. O executável pronto não usa o pacote em tempo de execução.

### Mapa do backend herdado

| Área | Fontes a consultar na árvore preparada |
|---|---|
| Entrada Unix e ciclo do Plink | `unix/uxplink.c`, `unix/uxcliloop.c`, `unix/uxpoll.c`, `unix/uxsel.c`. |
| Rede, sinais e utilitários de plataforma | `unix/uxnet.c`, `unix/uxfdsock.c`, `unix/uxsignal.c`, `unix/uxmisc.c`, `unix/uxutils.c`. |
| Autenticação e prompts | `cmdline.c` processa argumentos e senha, `unix/uxcons.c` roda os prompts interativos, `console.c` contém mensagens compartilhadas. `unix/uxstore.c` mantém as configurações PuTTY e o cache de chaves de host. |
| Protocolo SSH | `ssh.c` coordena o backend. Os módulos `ssh2transport`, `ssh2kex-client`, `ssh2userauth`, `ssh2connection-client`, `ssh2connection` e `mainchan` cobrem transporte, troca de chaves, autenticação, canais e sessão. Outros objetos implementam algoritmos, integração com agente e funcionalidades compartilhadas. |
| Configuração e infraestrutura | `conf.c`, `settings.c`, `storage.h`, `callback.c`, `logging.c`, `timing.c`, `tree234.c` e `marshal.c` dão suporte às camadas acima. |

A lista exata de objetos pode ser consultada no diretório preparado com `make -s -f kitty-link.mk kitty-object-list`. Alguns objetos são compartilhados com os demais clientes do PuTTY. A interface do KiTTY abre explicitamente sessões SSH.

## Arquitetura em execução

```text
Teclado/mouse → main.c → atalho local ou escrita no PTY da aba
                             │
                             └→ processo filho → kitty_backend_main → SSH
                                                                           
Equipamento → SSH → saída do filho pelo PTY → libvterm da aba
                                               │
                           moldura, realce e abas ← view_present
```

O processo pai executa a interface. No Linux, cada aba é criada com `forkpty()`, que entrega um pseudoterminal ao filho e um descritor ao pai, e o filho chama `kitty_backend_main` diretamente. No Windows, cada aba usa **ConPTY** (`CreatePseudoConsole`) e inicia um processo filho `kitty-cli.exe --backend` com os parâmetros da sessão (a senha, quando configurada, é passada via variável de ambiente privada `KITTY_CLI_PW`, removida imediatamente no filho antes de chamar `kitty_backend_main`, evitando exposição na linha de comando). A opção `-no-antispoof` retira a confirmação pós-autenticação do Plink. A verificação de chave de host continua no backend.

O pai opera o teclado em modo raw durante a sessão (no Windows, via `ReadConsoleInputW`, traduzindo teclado, mouse e `WINDOW_BUFFER_SIZE_EVENT` para o mesmo formato VT100/SGR usado pelo núcleo em `main.c`). `select()` (Linux) ou threads de leitura + `WaitForMultipleObjects` (Windows) monitoram entrada e todas as abas. Cada aba tem sua própria instância do libvterm, saída, cursor e histórico. A aba em primeiro plano é desenhada com uma moldura. As abas em segundo plano podem sinalizar atividade com `*`. No Linux os popups usam ncurses; no Windows `popup_win.c` desenha menus e popups diretamente em ANSI/VT100 + UTF-8 sobre o terminal remoto ao fundo. Durante menus e popups, `popup_getch` chama `pump_menu_sessions` para ler as sessões com dados disponíveis. `receive_tab` alimenta a tela virtual tanto nesses menus quanto no laço SSH. Uma falha deixa a aba selecionável com a saída anterior, e **Reconectar** cria um novo processo associado à tela da mesma aba. A aba sem conexão ativa não recebe digitação nem colagem. Uma saída normal pendente enquanto um menu está aberto é descartada pelo laço de sessões quando ele retoma. Os menus consultam as sessões a cada ciclo de entrada, com espera de até 50 ms enquanto o usuário está ocioso.

Ao encerrar uma aba, o código libera a tela virtual, fecha o PTY, sinaliza o filho e faz `waitpid`. Ao sair do programa, todas as abas são fechadas e o terminal local recupera seu modo anterior. A aplicação usa uma única tela alternativa local. A troca de abas e os redesenhos do conteúdo não limpam a tela inteira, para evitar a piscada da moldura.

## Referência do código novo

### [main.c](KiTTY-0.76.1.13/native-cli/main.c)

| Funções ou estado | Responsabilidade e pontos de manutenção |
|---|---|
| `main`, `application_leave`, `stop`, `on_resize` | Entrada do executável, argumentos, autoteste, instalação de sinais e restauração final. Os handlers registram flags. O laço de interface realiza o trabalho fora do handler. |
| `write_terminal`, `writebytes`, `frame`, `session_keys` | Escrita no terminal local, buffer de quadro e ativação/restauração dos protocolos de teclado e mouse enquanto o modo de sessão está ativo. |
| `capture_command`, `send_to_session`, `clipboard_paste` | Executam utilitários locais, capturam saída e enviam texto ao PTY ativo. A leitura de clipboard tenta Wayland, X11, PowerShell no WSL e buffer do tmux, conforme o ambiente. CRLF e LF colados são enviados como CR. |
| `configure_tmux_shortcut` | Reconhece a regra específica de Ctrl+J para mover o painel para baixo no tmux. Troca por uma regra condicional no servidor atual, para encaminhar Ctrl+J enquanto o painel está executando o KiTTY. Vinculações personalizadas diferentes são preservadas. |
| `Config`, `ConfigV1`, `Profile`, `Credentials`, `initconfig`, `persist` | Representam dados persistentes, migram versões antigas e gravam no arquivo local. `Profile` representa uma sessão e `Credentials` representa um par reutilizável de usuário e senha com nome. `saved_meta` mantém favorito e grupo em paralelo a `profiles`, e `ip_patterns` guarda a lista de filtros IPv4. |
| `ui_begin`, `ui_text`, `title`, `menu_item`, `menu_hint`, `menu_keypress` | Aparência comum dos menus. Acento em ciano, borda, marcador, rodapé e saída por Ctrl+X. Comece aqui para alterar estilos globais. |
| `choose_expandable`, `choose` | Seletores de lista com setas, j/k, g/G, Enter, Espaço e Esc. O primeiro pode inserir uma lista filha no próprio menu. Os itens raiz retornam seu índice original e os filhos usam índices a partir da quantidade de itens raiz. |
| `ui_readline`, `field`, `password_field`, `show_connection_profile` | Entrada de texto, confirmação/cancelamento e campo de senha oculto. Campo comum preserva valor com Enter vazio e limpa com `-`. O campo da busca de IP pode receber um ponteiro para o perfil temporário e reagir a Tab. |
| `profile_defaults`, `blank`, `credential_name`, `credentials_menu` | Aplicação do perfil escolhido, nome exibido, cadastro, edição e exclusão de perfis. O índice 0 é Padrão, o 1 é Sem credenciais, os seguintes apontam para a lista personalizada. |
| `valid_profile`, `edit_profile`, `save_profile`, `saved_list`, `saved_groups`, `saved` | Validação de destino e porta, edição, cadastro e gerenciamento de sessões. Salvar pelo mesmo nome substitui os dados de conexão e preserva favorito e grupo. `saved_list` ordena favoritos primeiro e filtra por nome, IPv4 ou grupo. O cadastro usa seus próprios dados ao conectar e a exclusão desloca os metadados junto com o perfil. |
| `recent_sessions`, `remember` | Histórico de até 20 tentativas, deduplicado por host, usuário e porta. O histórico não guarda senha. A reconexão pode usar a senha do perfil ativo se o usuário coincidir. |
| `parse_shortcut`, `edit_shortcut`, `settings`, `syntax_menu` | Edição de atalhos, prevenção de conflitos e configuração da máscara de realce. O editor aceita o nome completo do atalho ou a combinação pressionada. |
| `main_menu` | Busca rápida, sessões salvas, configurações e saída. Tab e Shift+Tab trocam e persistem o perfil. Com sessões abertas, oferece retomar e fechar todas com confirmação. |
| `Output`, `output`, `ip_flush`, `flush_text`, `replay_output` | Analisam a saída, separam texto de sequências ANSI e coletam IPv4. O caminho de desenho aplica o realce por blocos e restaura o estilo original. O estado silencioso coleta IPs sem imprimir a saída recebida diretamente. |
| `match_ip_patterns`, `allowed_ip`, `configure_ip_patterns` | Validam a lista, verificam se um IPv4 corresponde a algum padrão e integram a edição no menu. A mesma regra alimenta as sugestões, o clique e o realce das células. |
| `search_history` | Abre o campo de busca no rodapé com Alt+/. Chama `view_search` com o texto digitado e mostra falha na própria linha. |
| `pick_ip` | Abre **Alterar conexão**. Um IPv4 completo abre uma nova conexão. Um trecho filtra os IPs encontrados. Tab e Shift+Tab alteram o perfil só para essa nova conexão. |
| `SessionTab`, `open_tab`, `close_tab`, `draw_tab`, `run_session` | Modelo e ciclo de vida das abas. O índice no vetor define a posição. O desenho mantém os números em ordem, destaca o ativo, exibe o destino à direita e conserva a geometria clicável. Se faltar usuário, `open_tab` pede explicitamente antes de chamar o Plink. |
| `start_tab_backend`, `receive_tab`, `pump_menu_sessions` | Abrem o PTY e o filho, leem dados até encerramento e drenam todas as abas durante os menus sem esperar por dados de uma aba específica. O estado sem conexão distingue uma saída normal de um erro. Reconectar atualiza o descritor usado pela mesma tela. |
| `confirm_close_all`, `close_all_connections` | Implementam o fechamento coletivo, com confirmação no menu principal e no grupo expandido **Abas**. |
| `decode_modified_key`, `decode_keypad`, `read_session_key` | Separam atalhos das teclas remotas. Aceitam Alt como prefixo Esc e formatos estendidos CSI u ou modifyOtherKeys. Ignoram os bits de trava ao reconhecer modificadores e traduzem a faixa numérica do teclado auxiliar. |
| `handle_session_mouse`, `copy_selection`, `store_clipboard` | Leitura de eventos SGR do mouse, troca de abas, rolagem, colagem, seleção e identificação de cliques em IPv4. Cópia tenta wl-copy, xclip ou tmux, com OSC 52 como alternativa do terminal. |

### [popup.c](KiTTY-0.76.1.13/native-cli/popup.c) e [popup.h](KiTTY-0.76.1.13/native-cli/popup.h)

| Funções ou estado | Responsabilidade |
|---|---|
| `TerminalView`, `view_new`, `view_free`, `view_feed`, `view_resize`, `view_set_fd`, `terminal_reply` | Criam e mantêm a tela do libvterm, inclusive tela alternativa remota. Alimentam o estado com bytes do equipamento e devolvem respostas do emulador ao PTY. |
| `HistoryLine`, `history_push`, `view_scroll`, `absolute_cell`, `visible_cell` | Histórico circular de 2.000 linhas por aba. A consulta compõe a janela a partir do histórico e da tela corrente. |
| `popup_initialize`, `popup_flush`, `ui_write`, `terminal_write` | Integram a saída do ncurses a um fluxo intermediário. Filtram comandos de troca de tela alternativa do menu, para preservar a tela alternativa da aplicação. |
| `popup_begin`, `popup_window`, `popup_place`, `popup_dimensions`, `popup_footer`, `popup_getch`, `popup_set_pump`, `popup_end` | Iniciam, posicionam, atualizam e fecham o popup. O callback de entrada mantém as sessões em andamento. `popup_footer` usa uma linha dentro da moldura inferior. A abertura sincroniza as dimensões com o terminal e ignora eventos antigos de resize. Um redimensionamento durante o popup pode fechá-lo. |
| `view_ip_at`, `style_clickable_ip`, `char_at`, `ip_character` | Localizam um IPv4 nas células visíveis e usam o filtro do controlador para renderizar endereços clicáveis em ciano. |
| `match_end`, `view_search`, `style_search_match` | Buscam texto literal sem diferenciar caixa, percorrem ocorrências com rolagem e realçam os resultados. A navegação percorre tela e histórico e volta ao início ou ao fim quando chega ao limite. |
| `background`, `terminal_colour` | Reconstroem o fundo SSH no ncurses, incluindo moldura, cabeçalho das abas e destino. O fundo aproxima algumas cores com a paleta disponível no ncurses. |
| `selection_position`, `view_selection_start`, `view_selection_move`, `view_selection_clear`, `selected_cell` | Gerenciam os extremos do arrasto, convertem coordenadas em células e identificam o trecho que recebe destaque invertido. |
| `view_selection_copy`, `append_selection`, `emit_character` | Extraem células selecionadas em UTF-8, com separação entre linhas, e codificam caracteres Unicode. |
| `view_present`, `view_replay`, `emit_colour`, `emit_style` | Projetam a tela virtual no terminal com sequências ANSI, atributos e cursor correto. A viewport começa dentro da moldura. Espaços de preenchimento são desenhados mesmo quando uma linha de histórico é menor do que a largura atual. |

### Camada de plataforma e UI Windows

- [platform.h](KiTTY-0.76.1.13/native-cli/platform.h), [platform_unix.c](KiTTY-0.76.1.13/native-cli/platform_unix.c) e [platform_win.c](KiTTY-0.76.1.13/native-cli/platform_win.c): abstraem inicialização/restauração do terminal, sinais/Console Ctrl Handler, redimensionamento, modos de entrada, clipboard (Wayland/X11/WSL/tmux no Unix; Win32 `CF_UNICODETEXT` no Windows), caminho e gravação atômica de `native.dat`, integração tmux (Unix) e ciclo de vida das sessões (`forkpty`/`select` no Unix; ConPTY + thread leitora + `WaitForMultipleObjects` + `ReadConsoleInputW` no Windows).
- [popup_win.c](KiTTY-0.76.1.13/native-cli/popup_win.c): implementa `TerminalView` (`libvterm`) e os menus/popups em ANSI/VT100 + UTF-8 no Windows, compatível com a interface de [popup.h](KiTTY-0.76.1.13/native-cli/popup.h) sem depender de `ncurses` ou `PDCurses`.
- `third_party/libvterm/`: fontes C99 do `libvterm` 0.3.3 (licença MIT) usados na compilação estática do executável Windows.

### Realce e segurança dos prompts

`kitty_syntax.c` guarda a tabela `default_rules`. `is_word_char` define as fronteiras de palavra. `kitty_syntax_highlight_mask` aplica as regras habilitadas e chama `highlight_cisco_ports` para interfaces Cisco, incluindo Gi, GigabitEthernet, Fa, FastEthernet, Ten, Twe, Te e Eth (usando `regex.h` no Unix e um parser equivalente em C puro no Windows). `kitty_syntax_rule_count` e `kitty_syntax_rule_name` alimentam a tela de configuração. `kitty_syntax_highlight` serve aos chamadores que querem todas as regras. A máscara persistida usa posições da tabela. Ao inserir regras no meio ou mudar a ordem, planeje a migração dos bits antigos. A exibição em blocos pode não realçar palavras divididas por controle ANSI.

- [weak-crypto-enter.patch](KiTTY-0.76.1.13/native-cli/weak-crypto-enter.patch) / [win-weak-crypto-enter.patch](KiTTY-0.76.1.13/native-cli/win-weak-crypto-enter.patch) modificam `console_confirm_weak_crypto_primitive`: Enter ou y aceita o aviso de algoritmo legado, n recusa. Falha de leitura e final de arquivo não confirmam.
- [unknown-host-enter.patch](KiTTY-0.76.1.13/native-cli/unknown-host-enter.patch) / [win-unknown-host-enter.patch](KiTTY-0.76.1.13/native-cli/win-unknown-host-enter.patch) modificam `console_verify_ssh_host_key`: para chave ainda desconhecida, Enter ou n conecta uma vez, y grava, i exibe detalhes e q cancela. Para chave conhecida que mudou, Enter continua cancelando. A impressão digital permanece visível para comparação com uma fonte confiável.

## Operação e mudanças entregues

- Menus no próprio terminal, visual compacto, seletor com marcador, moldura e ajuda de teclado. O grupo **Abas** abre para baixo no mesmo popup. Setas ou j/k movem a seleção, g/G vão às extremidades e Enter ou Espaço confirmam.
- **Ctrl+J** abre o popup da sessão. **Ctrl+F** abre **Alterar conexão**, com caixa compacta e aba atual visível. **Ctrl+S** salva a sessão, **Ctrl+Q** fecha a aba ativa e **Ctrl+X** fecha a aplicação. Os atalhos de menu, busca e salvamento podem ser editados. **Alt+M** volta direto ao menu principal.
- Até 16 abas, posição estável ao selecionar, destino ativo no canto direito, atividade em segundo plano e retorno pelo menu. Alt esquerdo + 1 a 9 seleciona pelo número. Alt+h/l navega entre todas. Um clique no número também troca de aba.
- Sessões salvas com cadastro manual, edição, exclusão, favoritos, grupos e filtro por nome, IP ou grupo. Histórico recente pode abrir ou virar sessão salva. O menu principal permite retomar as abas abertas ou fechar todas sem sair do programa. A opção equivalente também está em **Ctrl+J → Abas → Fechar todas as abas**.
- Perfil de credenciais ativo no canto superior direito da tela inicial. Tab e Shift+Tab alternam perfil padrão, **Sem credenciais** e até 16 perfis personalizados. No popup de Ctrl+F, a escolha vale só para o destino que será aberto. Sem usuário salvo, o KiTTY pede um nome e cancela se ficar vazio, evitando o login local automático do Plink.
- **IPs clicáveis** aceita padrões como `10.23.*.*, 172.16.10.*`. O padrão inicial é `*.*.255.*, *.*.0.*, *.*.199.*`. A correspondência determina o realce ciano, os cliques e as sugestões coletadas da saída. Limpar o campo com `-` desativa esses três comportamentos. É possível digitar um IPv4 completo em **Alterar conexão** independentemente da faixa.
- **Alt+/** abre uma linha no rodapé. Alt+n e Alt+p percorrem as ocorrências, e confirmar a linha vazia limpa o destaque. A busca opera no texto da tela e do histórico da aba, dentro de cada linha. `/` sem Alt continua sendo enviado à aplicação remota.
- Roda do mouse navega no histórico local. Arrastar com botão esquerdo seleciona e copia ao soltar. Botão direito cola, incluindo quebras de linha. Em um prompt de comandos, essas quebras podem executar linhas imediatamente. Shift+arrasto pode continuar disponível pelo próprio emulador.
- A sessão inicia depois de autenticar e retorna automaticamente quando fecha. Enter em avisos SSH segue as políticas acima. Um backend antigo continua sendo uma limitação para distribuição em produção. Atualizar o PuTTY e repetir os testes do porte é uma etapa separada.

## Dados locais e compatibilidade

No Linux, o arquivo `native.dat` fica em `$XDG_CONFIG_HOME/kitty-cli/` ou em `~/.config/kitty-cli/`, gravado com `mkstemp` e `rename` (permissão 0600). No Windows, fica em `%APPDATA%\kitty-cli\native.dat` (ou `%XDG_CONFIG_HOME%\kitty-cli\native.dat`, se definida), gravado atomicamente via arquivo temporário e `MoveFileExA`. O armazenamento é binário e usa o layout das estruturas C (`KITCLI3`), compatível entre as duas plataformas. O leitor aceita versões antigas com base no tamanho e no marcador. Preserve ordenação e tamanhos dos campos existentes, ou introduza uma versão de formato com migração explícita.

Senhas salvas podem existir em texto legível dentro desse arquivo. Permissões 0600 restringem acesso local, mas não criptografam os registros. O Plink recebe a senha por argumentos passados à chamada C no processo filho, sem passar a senha para um comando no shell. O cache de chaves de host pertence à camada de armazenamento do PuTTY Unix e é separado de `native.dat`. Não compartilhe arquivos de configuração reais como se fossem fontes ou fixtures.

## Arquivos de teste e roteiro de manutenção

| Arquivo em `native-cli/` | Finalidade |
|---|---|
| `README.md` | Instruções de uso e compilação para o operador. |
| `.gitignore` | Exclui artefatos gerados do controle de versão. |
| `build/`, `build.log`, `kitty-cli` | Árvore preparada, log de build e executável, respectivamente. |
| `test_ui.py` | Verifica menus, migração do formato antigo, entrada de senha oculta, favoritos, busca de sessões, grupos e persistência com permissões 0600. |
| `tests/backend_stub.c` | Backend simulado em C. Emite saída previsível para testar abas, autenticação simulada, tela alternativa, histórico e colagem. |
| `tests/test_sessions.sh` | Compila o programa e liga uma variante de teste substituindo a entrada SSH pelo stub. |
| `tests/test_sessions.py` | Conduz o binário simulado pelo pseudoterminal e verifica mouse, perfis, popups, IP clicável, navegação, histórico, fechamento, saída em segundo plano e reconexão. |
| `tests/terminal_screen.py` | Interpreta a saída ANSI com libvterm para verificar o que realmente ficou visível na tela. |
| `tests/test_shortcuts.py` | Testa edição e persistência de atalhos, formatos de entrada e conflitos. |
| `tests/test_tmux.py` | Simula o executável tmux para testar a integração do atalho sem tocar no servidor tmux do usuário. |

Comandos a partir de `KiTTY-0.76.1.13/`:

```sh
sh native-cli/build.sh
./native-cli/kitty-cli --self-test
python3 native-cli/test_ui.py
python3 native-cli/tests/test_shortcuts.py
python3 native-cli/tests/test_tmux.py
sh native-cli/tests/test_sessions.sh
```

Para mudar menus ou atalhos, encontre a ação em `main.c` e verifique o fluxo de uso pelo teste de sessões. Para renderização ou histórico, parta de `popup.c` e valide o resultado pela tela interpretada. Para mudar comportamento de autenticação ou rede, localize o módulo do Plink e mantenha a alteração em fonte ou patch que seja reaplicado em um build limpo. Uma mudança de credenciais deve incluir um teste com configuração antiga e um caso sem credenciais. Alterações em terminal precisam considerar redimensionamento, tela alternativa remota e encerramento do programa com mais de uma aba.
