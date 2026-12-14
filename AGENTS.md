# Instruções para agentes no projeto KiTTY

Estas instruções se aplicam ao workspace `KiTTY/`, incluindo o repositório de fontes em `KiTTY-0.76.1.13/`. O foco atual é o **KiTTY CLI nativo em C**, usado como `kty` no Linux/WSL e `kty.exe` no Windows 10/11 (CMD, PowerShell e Windows Terminal). O protótipo em Python de `KiTTY-0.76.1.13/kitty_cli/` é histórico.

## Antes de alterar

1. Leia [projeto.md](projeto.md) para entender a arquitetura, a compilação, o fluxo das sessões SSH, o formato de configuração e o mapa de funções.
2. Leia [mods.md](mods.md) para conferir o comportamento atual, os atalhos e os caminhos dos menus. Consulte [todo.md](todo.md) para pedidos e registros anteriores. Um item no arquivo de tarefas não autoriza trabalho fora do pedido atual.
3. Consulte os fontes e testes da área que vai alterar. Se houver divergência, confira a implementação e corrija a documentação junto com a mudança.

| Assunto | Arquivos a consultar |
|---|---|
| Menus, atalhos, perfis, sessões, abas e ciclo SSH | [main.c](KiTTY-0.76.1.13/native-cli/main.c) |
| Camada de plataforma (Unix/WSL e Windows ConPTY/Console) | [platform.h](KiTTY-0.76.1.13/native-cli/platform.h), [platform_unix.c](KiTTY-0.76.1.13/native-cli/platform_unix.c), [platform_win.c](KiTTY-0.76.1.13/native-cli/platform_win.c) |
| Renderização, popups, histórico, busca e seleção | [popup.c](KiTTY-0.76.1.13/native-cli/popup.c), [popup_win.c](KiTTY-0.76.1.13/native-cli/popup_win.c), [popup.h](KiTTY-0.76.1.13/native-cli/popup.h) |
| Regras de realce de palavras e interfaces | [kitty_syntax.c](KiTTY-0.76.1.13/kitty_syntax.c), [kitty_syntax.h](KiTTY-0.76.1.13/kitty_syntax.h) |
| Backend SSH, compilação e patches Unix/Windows | [build.sh](KiTTY-0.76.1.13/native-cli/build.sh), [build-win.ps1](KiTTY-0.76.1.13/native-cli/build-win.ps1), [0.76_My_PuTTY/](KiTTY-0.76.1.13/0.76_My_PuTTY), patches em [native-cli/](KiTTY-0.76.1.13/native-cli/) |
| Uso e validação | [README da CLI](KiTTY-0.76.1.13/native-cli/README.md), [test_ui.py](KiTTY-0.76.1.13/native-cli/test_ui.py), [testes de integração](KiTTY-0.76.1.13/native-cli/tests/) |

## Documentação no mesmo conjunto de mudanças

- **`mods.md`** descreve o que o usuário consegue fazer na versão atual. Atualize o item correspondente ao adicionar, alterar ou remover um recurso, atalho, opção de menu, padrão ou limitação. Substitua instruções antigas sobre o mesmo comportamento.
- **`projeto.md`** é o guia de manutenção. Mantenha atualizados o mapa de arquivos e funções, os fluxos, o formato dos dados, as dependências, os patches de build e os testes. Atualize as referências se mover ou renomear código.
- Atualize o **`README.md` da CLI** quando a mudança afetar instalação, compilação, comandos ou instruções de uso ali documentadas.
- Se a tarefa vier do **`todo.md`**, registre o andamento e explique o que foi feito e o que falta validar. Diferencie resultado testado, limitação atual e ideia futura. Preserve histórico relevante.
- Antes de concluir, compare os nomes, as teclas e os comandos documentados com o código e a saída de `--help`. Use exemplos fictícios e mantenha senhas e dados de equipamentos fora da documentação, dos testes e dos logs.

## Compilação e verificação

- Edite os fontes e patches versionáveis, pois `native-cli/build/` (Linux) e `native-cli/build-win/` (Windows) são cópias de trabalho geradas. A base Unix `putty-0.76.tar.gz` fica um nível acima de `KiTTY-0.76.1.13/`. Se alterar um fonte do fork que é copiado no preparo ou um patch já aplicado, verifique a mudança em uma árvore de compilação nova (`-Clean` no Windows ou removendo `native-cli/build/` no Linux).
- Para mudanças na CLI Linux, compile a partir de `KiTTY-0.76.1.13/` com `sh native-cli/build.sh` (saída em `native-cli/kitty-cli`). Para Windows 10/11, compile com `powershell -ExecutionPolicy Bypass -File native-cli/build-win.ps1` (saída em `native-cli/kitty-cli.exe` e `native-cli/kty.exe`).
- Rode `./native-cli/kitty-cli --self-test` e os testes relevantes à alteração. O fluxo com SSH simulado usa `sh native-cli/tests/test_sessions.sh`. Migração e persistência são cobertas por `python3 native-cli/test_ui.py`. Os testes de atalhos e tmux ficam no mesmo diretório de integração.
- Ao alterar o formato de configuração, preserve a leitura dos arquivos antigos ou forneça uma migração explícita. Ao alterar terminal ou sessões, considere redimensionamento, abas em segundo plano e restauração do terminal ao sair. Na entrega, informe o que foi verificado e se o teste envolveu sessões simuladas.
