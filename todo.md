A fazer, favor preencher o que foi feito com comentarios.

[x] Adicionar modo de navegação em VIM no menu.
    Comentário: j/k navegam para baixo/cima e g/G vão ao primeiro/último item, no menu inicial, submenus e listas. As setas continuam funcionando e os campos de texto mantêm a digitação normal.

[x] Faça o Ctrl + J abrir o menu em forma de popup, mantendo o equipamento SSH visível no background.
    Comentário: Ctrl+J abre um popup centralizado sobre a tela SSH. A saída remota continua sendo recebida e atualizada ao redor do popup, inclusive em submenus e campos. Esc retoma a conexão, reaplicando a saída recebida. O atalho antigo padrão Ctrl+] é migrado para Ctrl+J; atalhos personalizados são preservados. Ao redimensionar, o popup fecha para ser reaberto nas novas dimensões. Em telas pequenas, há menos espaço visível ao redor.


[x] A opção de apertar um atalho para abrir uma barra de pesquisa, nessa barra de pesquisa a opção de colocar um endereço IP e esse endereço IP abrir uma nova conexão SSH.
    Comentário: Ctrl+F abre diretamente a busca durante a conexão. Um IPv4 completo abre outra conexão; uma parte do endereço filtra os IPs encontrados. O atalho pode ser alterado em Configurações.

[x] A opção de um atalho que faça voltar automaticamente para o menu.
    Comentário: Ctrl+J abre o menu principal em popup (substituindo o padrão anterior Ctrl+]). O popup é da conexão ativa, com busca, nova conexão, sessões salvas e configurações. Esc retoma a conexão. O atalho é configurável e a conexão permanece aberta enquanto o menu é usado.

[x] Uma barra de pesquisa direto no menu, para conexões rápidas.
    Comentário: a barra IP: fica no menu inicial. Digite o endereço completo e Enter para conectar usando o usuário e a senha padrão, sem formulário. Backspace apaga; Esc limpa a busca.

[x] A opção de salvar a senha junto ao nome do usuário.
    Comentário: Configurações oferece usuário e senha padrão; cada sessão também pode ter sua própria senha. A entrada é oculta. Enter mantém e - remove a senha. O arquivo native.dat é gravado com permissão 0600; as senhas ficam em texto legível localmente, sem criptografia, e são entregues ao backend por chamada interna, sem expor a senha nos argumentos do processo. O formato antigo de configuração é migrado automaticamente.

[x] Um menu com sessões salvas, que podem ser adicionadas manualmente, mas que contenha um submenu com as sessões mais recentes.
    Comentário: Sessões salvas contém Listar sessões salvas, Adicionar manualmente e Conexões recentes. O submenu mantém até 20 tentativas recentes (inclusive conexões que falharem), permite reconectar ou salvar e não guarda senhas no histórico. As sessões salvas continuam com edição e exclusão.

Validação: navegação Vim, popup Ctrl+J e fundo SSH com atualização contínua em teste de backend C simulado; compilação nativa e autoteste do realce/faixas IPv4; teste de menus, migração e persistência; teste com backend C simulado para busca, atalhos, credenciais, conexões aninhadas e recentes. Autenticação SSH real ainda precisa ser validada nos equipamentos do ambiente.
