# KiTTY CLI nativo para Linux e Windows

Aplicação em C com interface de terminal e o motor SSH do KiTTY/PuTTY ligado ao próprio executável. Não executa o cliente OpenSSH e não precisa de Python para funcionar. Suporta Linux/WSL (`kitty-cli` / `kty`) e Windows 10 (1809+) / Windows 11 no CMD, PowerShell e Windows Terminal (`kitty-cli.exe` / `kty.exe`). O teste de interface no Linux usa Python apenas para automatizar um terminal.

## Executar

Na pasta KiTTY-0.76.1.13:

```sh
./native-cli/kitty-cli
```

Os menus permitem criar conexões, salvar antes de conectar, abrir, editar e excluir sessões, definir um usuário padrão, ligar/desligar o realce e configurar atalhos. Use `j/k` (Vim) ou as setas para navegar; `g/G` vai ao primeiro/último item. Enter confirma e Esc volta. Isso funciona também nos submenus e listas. Nos campos, as letras são inseridas normalmente, sem interpretar comandos Vim. Os campos mantêm o valor atual com Enter e são limpos com `-`. Salvar com o mesmo nome substitui a sessão existente. A exclusão pede confirmação.

O campo de IP do menu inicial aceita um IPv4. Digite o endereço e pressione Enter para conectar sem passar pelo formulário. Backspace apaga e Esc limpa a busca (ou sai se ela estiver vazia).

Durante a conexão, `Ctrl+F` abre diretamente a busca de IPs, `Ctrl+J` abre o menu principal da conexão em um popup centralizado e `Ctrl+S` salva a sessão atual. O popup mantém a tela SSH visível ao redor e continua recebendo as atualizações do equipamento enquanto estiver aberto, inclusive nos campos e submenus. Ao fechar o popup, a tela atual da sessão é recomposta a partir do estado do terminal virtual, sem repetir o histórico de mensagens. Em terminais pequenos, a área livre ao redor será menor. Ao redimensionar o terminal, o popup é fechado; reabra-o para usar as novas dimensões.

O padrão anterior Ctrl+] é migrado para Ctrl+J ao carregar as configurações; outros atalhos personalizados são preservados. Ctrl+J envia o mesmo código que LF (0x0A), portanto esse código fica reservado ao menu durante a sessão; o Enter normal envia CR e continua sendo encaminhado ao equipamento. Os atalhos reservados podem ser alterados em Configurações. No editor, digite `J`, `Ctrl+J` ou `^J` e confirme com Enter; também é possível pressionar a combinação diretamente. Esc cancela. Um atalho em uso por outra função é rejeitado com uma mensagem na própria tela. O texto `Ctrl+J` é interpretado integralmente, sem confundir sua primeira letra com Ctrl+C. Escolha letras que não sejam necessárias para enviar comandos ao equipamento, porque esses atalhos são consumidos localmente. As demais teclas são enviadas à sessão SSH.

Dentro do tmux, um binding global como `bind -n C-j select-pane -D` intercepta Ctrl+J antes do aplicativo. Quando o menu usa Ctrl+J, o KiTTY consulta esse binding ao iniciar e ao salvar configurações. Se ele corresponder exatamente à navegação de painel encontrada, aplica uma regra condicional: `send-keys C-j` quando o comando em primeiro plano é `kty` ou `kitty-cli`, e `select-pane -D` nos demais casos. Outros bindings personalizados não são substituídos. A mudança é feita no servidor tmux da sessão atual, sem editar seu arquivo de configuração; se recarregar o arquivo do tmux, reabra o KiTTY para reaplicar a integração.

O menu da conexão permite buscar IPs exibidos, digitar um novo IPv4, abrir sessões salvas ou informar outro destino. A busca automática lista IPv4 com terceiro octeto 0, 199 ou 255; um IPv4 completo digitado pode pertencer a qualquer faixa. Cada aba tem sua própria conexão SSH e tela. A barra superior mostra o destino ativo e os números das demais abas. Use Alt esquerdo + 1 a 9 para alternar diretamente. O KiTTY aceita o prefixo Esc dos terminais tradicionais e os formatos estendidos CSI u e modifyOtherKeys. O menu Trocar aba permite acessar qualquer aba. Ctrl+X fecha o KiTTY e encerra todas as conexões. Com Ctrl+J, escolha **Nova aba** para conectar, **Trocar aba** para alternar ou **Fechar aba** para desconectar a aba ativa. Também é possível abrir abas pela busca ou pelas sessões salvas. Há um limite de 16 abas. Ao fechar a última, o menu inicial reaparece automaticamente. A tela original do shell é restaurada ao sair. Os equipamentos devem ser alcançáveis a partir do Linux/WSL.

O menu Sessões salvas contém a listagem, a opção Adicionar manualmente e o submenu Conexões recentes. O histórico mantém os 20 destinos mais recentes, sem duplicar destino/usuário/porta. Ele registra tentativas de conexão, inclusive as que falharem, e permite conectar novamente ou salvar como sessão.

As sessões guardam nome, destino, usuário, porta, caminho da chave privada e, opcionalmente, senha. Configurações permite salvar uma senha padrão junto ao usuário. A senha tem entrada oculta; Enter mantém e `-` remove. Conexões rápidas usam as credenciais padrão; perfis salvos usam suas próprias credenciais. O arquivo de configuração é `~/.config/kitty-cli/native.dat`, ou `$XDG_CONFIG_HOME/kitty-cli/native.dat`. É um formato binário local versionado e gravado atomicamente com permissões 0600. As senhas salvas ficam em texto legível nesse arquivo local, sem criptografia. Elas não aparecem nas telas, nos argumentos do processo ou no histórico de recentes. O backend recebe a senha por chamada interna em memória e continua verificando a identidade do servidor. O histórico reutiliza a senha padrão apenas quando seu usuário coincide com o padrão. Os formatos anteriores (`KITCLI1` e `KITCLI2`) são migrados para `KITCLI3`, preservando sessões e configurações. A migração do atalho padrão antigo ocorre apenas nos formatos anteriores; um Ctrl+] escolhido explicitamente no novo editor continua salvo ao reiniciar. Chaves seguem o formato PPK do PuTTY; o motor também suporta a autenticação por agente disponível no PuTTY Unix. A verificação de identidade do servidor é feita pelo motor PuTTY e suas decisões são armazenadas pela camada Unix.

Em **Configurações → Realce de sintaxe**, escolha quais palavras e interfaces Cisco recebem destaque. Enter alterna o item e Esc volta. A opção de realce geral controla todas as regras e as escolhas são salvas.

## Compilar no Windows (CMD e PowerShell)

Requer Windows 10 (1809+) ou Windows 11 e `gcc` (MinGW-W64 x86_64 UCRT) no PATH. O `libvterm` 0.3.3 já está incluído em `native-cli/third_party/libvterm/` e o backend Windows do Plink é compilado direto de `0.76_My_PuTTY/`.

Na pasta `KiTTY-0.76.1.13`:

```powershell
powershell -ExecutionPolicy Bypass -File native-cli/build-win.ps1
.\native-cli\kitty-cli.exe --self-test
.\native-cli\kitty-cli.exe --backend -V
.\native-cli\kty.exe
```

O build gera `native-cli/kitty-cli.exe` e `native-cli/kty.exe` como binários standalone (sem DLLs externas). As configurações ficam em `%APPDATA%\kitty-cli\native.dat` (mesmo formato `KITCLI3` do Linux). Use `-Clean` no script para refazer a árvore `native-cli/build-win/`.

## Compilar no Linux e WSL

São necessários compilador C, make, bibliotecas/cabeçalhos ncurses e libvterm e o arquivo `putty-0.76.tar.gz` na pasta imediatamente acima do projeto. No Arch, as dependências são fornecidas por `base-devel`, `ncurses` e `libvterm`.

```sh
./native-cli/build.sh
```

A compilação extrai uma cópia isolada em `native-cli/build`, sobrepõe os fontes C/cabeçalhos de `0.76_My_PuTTY` e compila o cliente Unix. O `main` do cliente é renomeado para `kitty_backend_main` e ligado à interface no mesmo ELF. `kitty_syntax.c` e `kitty_syntax.h` são os arquivos originais personalizados do projeto, compilados diretamente. Para reconstruir após modificar os fontes KiTTY, apague `native-cli/build` e execute o script novamente.

Três adaptações são feitas somente na cópia de compilação: corrigir o include de terminal em `noterm.c`, remover um include exclusivo do Windows em `sshshare.c` e restaurar o tipo booleano de `rxvt_homeend` usado pela configuração Unix sem `MOD_PERSO`. As funções específicas do Windows protegidas pelas opções `MOD_*` não são habilitadas nesta versão Linux.

## Verificação e limites

```sh
./native-cli/kitty-cli --self-test
./native-cli/kitty-cli --backend -V
python3 native-cli/test_ui.py
python3 native-cli/tests/test_shortcuts.py
python3 native-cli/tests/test_tmux.py
./native-cli/tests/test_sessions.sh
```

O autoteste verifica suas regras de realce em C e a seleção das faixas IPv4. O teste de interface valida migração, senha oculta, permissões 0600 e persistência entre processos. O teste de sessões liga a interface a um backend C simulado para validar os atalhos, a navegação Vim, as credenciais, a troca de abas, o histórico, a atualização do fundo SSH enquanto o popup está aberto, o isolamento visual entre equipamentos e a restauração do shell, sem acessar equipamentos reais. O teste do tmux simula sua CLI para verificar a regra condicional e a preservação de bindings personalizados; não altera o servidor do usuário. As verificações de tela interpretam a saída com libvterm, incluindo entrada/saída de tela alternativa remota, em vez de verificar apenas o texto do log. Ainda é necessário validar autenticação e comandos em equipamentos reais.

Esta é uma versão inicial do porte. O terminal local recebe as sequências de controle remotas; o realce aplica suas regras aos trechos de texto entre essas sequências. Palavras partidas por pausas ou códigos de controle podem não ser realçadas. O motor gráfico completo e os recursos específicos do Windows não foram portados. Sessões Windows existentes não são importadas automaticamente. Recursos avançados do backend também podem ser acessados com `--backend`, que usa a interface de linha de comando do Plink.

A base criptográfica continua na versão 0.76 do projeto fornecido. Ela precisa ser atualizada com correções de segurança antes de considerar esta versão pronta para produção.

Licença: aplica-se a licença do projeto KiTTY/PuTTY em `../LICENCE.TXT`; a distribuição extraída também mantém seus avisos originais.
