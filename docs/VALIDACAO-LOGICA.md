# Validação de entidades, comportamentos e eventos

Validação realizada em 12/12/2026. O Vita físico ainda não foi testado nesta
etapa; FPS e tempos do emulador não são medidas do hardware do console.

## Código CPU e pipeline

`python -B tools/check.py` passou nos testes ARM executando o código de produção
em Unicorn: núcleo existente, projetos/cenas e nova suíte de lógica. Ela cobre
handles inválidos/obsoletos e entre contextos, ciclos de parentesco, remoção em
cascata, transformações, lifecycle, falha de construtor com destruição, remoção
e criação em callbacks, pausa herdada, eventos diferidos, fila cheia, orçamento
de dispatch, descarte de destinatário removido, cancelamento de mensagem de
timer, repetição agrupada e limite de passos fixos.

`python -B -m unittest discover -s tests -p cook_project_test.py` passou em
14 testes host. Incluem composição de comportamentos de prefab/instância,
validação de parâmetros/eventos, tipos customizados e compatibilidade com os
assets, dependências e budgets do pipeline anterior. O decoder ARM aceita
F5S1 v1 e v2 e rejeita metadados inválidos. Tipo C ausente falha antes de criar
recursos da nova cena, preservando a atual.

## Integração no Vita3K

O exemplo file_game foi compilado e executado com bridge nativa, firmware do
ambiente e perfil isolado. O caminho final de inicialização passou em duas
execuções completas consecutivas. Uma falha intermediária de abertura motivou
retornos explícitos por etapa e um log escrito somente em caso de falha;
não foi determinada uma causa de baixo nível para aquela ocorrência.

O teste automatizado verificou:

- Cena com quatro atores, cinco comportamentos e um timer carregados dos arquivos.
- Callbacks e eventos avançando, sem perda de fila nem falhas de construtor.
- UP envia evento ao grupo; o filho perde renderização e colisor e depois volta.
  Os quatro atores e os 8192 bytes de malhas compartilhadas permanecem residentes.
- Trocas repetidas, cancelamento de carga e rejeição de cena corrompida mantendo
  a cena ativa. O erro de IO/conteúdo provocado é esperado nesse teste.
- Fechar projeto zera atores, componentes, timers e fila; reabrir funciona.

Evidências locais são preservadas em build/project-smoke-report.json,
build/project-smoke-process.log e build/project-validation-frame.png. Os
artefatos descartáveis e o perfil do emulador são removidos após os testes.

O sandbox gráfico anterior também foi recompilado e passou no smoke completo:
HDR, sombras, luzes locais, água, clima, comparação de skinning GPU/CPU,
áudio por contadores e descarregamento/recarga de streaming. Não houve erros
de recursos ou dos recursos gráficos opcionais. Evidências ficam em
build/smoke-report.json e nas capturas build/validation-*.png. O áudio do perfil
é silenciado; sua qualidade audível não foi avaliada.

## Custo e limites

A lógica reserva seus pools na criação, usa travessia iterativa da hierarquia,
fila limitada e passos fixos com teto. O tick não aloca memória internamente
nem usa a GPU ou workers. Recursos compartilhados são conservados ao ocultar
nós. Cenas desativadas pausam a lógica e os temporizadores.

O orçamento de eventos limita mensagens retiradas da fila, não o tempo arbitrário
dos callbacks C. É necessário medir callbacks reais, cenas maiores, memória e
sessões prolongadas no Vita físico. Criação de ator lógico em runtime não cria
automaticamente malha/material; instanciamento dinâmico de prefab e VM de scripts
continuam fora deste sistema.
