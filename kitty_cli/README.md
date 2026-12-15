# KiTTY CLI para Linux

Protótipo de terminal SSH com as regras de destaque personalizadas do KiTTY e navegação entre equipamentos. Usa Python 3 e o cliente OpenSSH instalado no sistema. No Arch Linux, o cliente é fornecido pelo pacote `openssh`.

```sh
python3 kitty_cli/kitty_cli.py usuario@10.10.0.1
```

Ou execute `python3 kitty_cli/kitty_cli.py` para abrir o menu inicial. Selecione **1** para conectar ou **2** para configurar o usuário padrão. Na configuração, digite `-` para remover o usuário salvo ou pressione Enter para cancelar.

Também aceita `-l usuario`, `-p porta`, `-i arquivo_da_chave` e `--sem-cor`. As configurações de `~/.ssh/config`, as chaves e a verificação de identidade do servidor são tratadas pelo próprio OpenSSH.

Para salvar um usuário padrão pela linha de comando, como alternativa ao menu:

```sh
python3 kitty_cli/kitty_cli.py --salvar-usuario operador
python3 kitty_cli/kitty_cli.py 10.10.0.1
```

O usuário é guardado em `~/.config/kitty-cli/config.json` (ou em `$XDG_CONFIG_HOME/kitty-cli/config.json`, quando definido) e aplicado também às conexões abertas pelo menu. Para substituir o usuário em uma execução, use `-l outro` ou, na conexão inicial, `outro@host`. O usuário explícito tem prioridade. Para apagar o padrão, execute `python3 kitty_cli/kitty_cli.py --remover-usuario`. Sem usuário salvo, o OpenSSH escolhe o usuário conforme suas próprias configurações.

Salvar o nome não salva a senha: o OpenSSH ainda pode solicitá-la. Para autenticação sem digitar senha, configure uma chave SSH no cliente e no equipamento, conforme a política do seu ambiente.

Durante a conexão, pressione **Ctrl+]** para abrir o menu local. Digite `u` para configurar o usuário das próximas conexões. Digite parte do endereço, como `199` ou `10.10`, para filtrar a lista de IPs encontrados; depois digite o número do resultado. Também é possível digitar um IPv4 completo para conectar diretamente. Um número que corresponda a um item da lista seleciona esse item. A nova conexão é executada localmente, em uma sessão separada; ao sair dela com `exit`, a sessão anterior volta a ficar ativa. Pressione Enter no menu para voltar sem conectar. A lista é mantida por sessão e inclui até 100 endereços únicos; o menu mostra os 30 mais recentes que correspondem à busca.

A detecção automática considera IPv4 válidos com terceiro octeto `0`, `199` ou `255` (por exemplo `10.10.199.20`). O endereço digitado pode ter qualquer terceiro octeto. O endereço precisa ser alcançável a partir da máquina Linux/WSL; para passar por um servidor intermediário, configure `ProxyJump` em `~/.ssh/config`. As opções `-l`, `-p` e `-i` são reutilizadas nas sessões abertas pelo menu.

O realce inclui palavras de estado e interfaces Cisco, seguindo as regras de `kitty_syntax.c`. O atalho Ctrl+] é reservado pelo programa. Os dados do terminal são processados em blocos: texto dividido por sequências de controle ou por uma pausa pode não ser realçado integralmente. Aplicações de tela cheia e códigos de terminal incomuns ainda precisam de validação no ambiente real. A CLI usa OpenSSH, portanto não importa automaticamente sessões, senhas ou outras configurações específicas do KiTTY Windows; recursos gráficos do KiTTY também não foram portados.

Para testar:

```sh
python3 -m unittest discover -s kitty_cli -p 'test*.py' -v
```
