# Entidades, comportamentos e eventos

[Índice do manual](README.md)

## Entidade lógica e objeto de renderização

`FiveActor` representa uma entidade lógica: ID persistente opcional, tags,
parent, transformação local/global, estado enabled e dados emprestados do
aplicativo. Pode existir sem malha, por exemplo como grupo, controlador ou
ponto de origem de eventos.

`FiveEntity` continua sendo o handle de uma instância no FiveWorld, usado pelo
renderizador. A distinção preserva a API anterior: five_scene_entity ainda
retorna zero para grupos; five_scene_actor também encontra grupos sem malha.
O runtime conecta os nós de cena às duas representações quando apropriado.

Handles de actor, comportamento e timer têm 64 bits e incluem contexto, tipo,
slot e geração. Referências antigas, de outro contexto ou do tipo errado são
rejeitadas. Não serialize esses handles em saves: use os IDs persistentes.
IDs de atores são únicos no contexto; zero pode identificar um ator anônimo.

## Contexto e capacidades

```c
FiveLogicConfig config = five_logic_defaults();
config.event_budget = 32;
config.fixed_dt = 1.f/60;
config.max_fixed_steps = 4;
FiveLogic *logic = five_logic_create(&config);
/* Registrar tipos, criar atores, anexar comportamentos. */
/* A cada update: five_logic_tick(logic, dt); */
/* Encerramento: five_logic_destroy(logic); */
```

create faz uma alocação na inicialização, com alinhamento explícito. Quem já
possui uma arena pode consultar five_logic_bytes e fornecer memória alinhada
a 16 bytes para five_logic_init. Destroy libera somente a memória que create
alocou; no segundo caso, o armazenamento permanece com o chamador. Não
reinicialize um contexto vivo sem encerrá-lo.

| Item | Capacidade máxima/default |
| --- | --- |
| Atores | 256 |
| Comportamentos | 256 |
| Tipos registrados | 32 |
| Eventos pendentes | 128 |
| Eventos processados por tick | Default 64; configurável até 128 |
| Temporizadores | 64 |
| Estado por comportamento | Até 128 bytes |
| Parâmetros diretos em C | Até 64 bytes |
| Filtros de evento por comportamento | 4 |
| Passos fixos por tick | Default 4; máximo 8 |

As capacidades menores restringem o uso, mas a estrutura de armazenamento
continua tendo tamanho fixo. Não há malloc/free interno por frame, por evento,
por ator criado ou por comportamento anexado. A criação/destruição do contexto
é separada do tick. Callbacks C do aplicativo continuam responsáveis pelos
seus próprios custos e alocações.

Todas as APIs são da thread principal. O sistema não é uma fila concorrente
para workers nem uma VM de código não confiável. Um callback C que execute
trabalho excessivo ainda pode bloquear o frame.

## Criar e organizar atores

```c
FiveActorData description = {
    .id = five_content_id("actor:controller"),
    .local = five_identity(),
    .enabled = 1
};
FiveActor controller = five_actor_create(logic, &description);
```

world e effective_enabled são calculados. parent e local definem a hierarquia;
set_parent preserva a transformação local e rejeita ciclos. A transformação
global é parent.world*local. Matrizes devem ser afins, finitas e não singulares.
set_transform marca a hierarquia dirty; five_logic_sync a atualiza sem executar
comportamentos. Tick também sincroniza nos limites das fases.

get retorna uma visão emprestada, somente leitura. world pode representar a
última sincronização se a transformação foi alterada na fase atual. Para uma
consulta que precisa do resultado imediatamente, sincronize explicitamente.

Disabled é herdado dos pais e suspende callbacks ativos. Uma habilitação feita
dentro de callback passa a valer no tick seguinte. Destruir ator invalida-o
logicamente e marca seus descendentes, componentes e timers associados para
remoção segura. Não reutiliza o estado de um callback enquanto ele executa.

Entidades lógicas criadas manualmente não recebem malha/GPU automaticamente.
As entidades originadas dos nós de arquivo têm a ligação feita pelo adapter
da cena. Instanciar novos prefabs em runtime e serializar alterações permanece
uma extensão futura; os prefabs atuais são expandidos no pipeline do PC.

## Registrar um comportamento C

```c
typedef struct { unsigned hits; } Counter;

static void received(FiveBehaviorContext *c, const FiveEvent *event) {
    Counter *state = c->state;
    state->hits++;
    (void)event;
}

FiveBehaviorType type = {
    .id = five_content_id("behavior:counter"),
    .state_bytes = sizeof(Counter),
    .param_bytes = 0,
    .event = received
};
five_logic_register(logic, &type);
FiveBehavior counter = five_behavior_attach(logic, controller, type.id, NULL, 0);
five_behavior_listen(logic, counter, five_content_id("event:hit"));
```

O estado é próprio de cada instância, alinhado e inicialmente zerado. params
é uma cópia imutável; a quantidade de bytes deve corresponder exatamente à
descrição registrada. user vem da descrição do tipo e é emprestado; owner vem
da configuração do contexto. Em cenas, owner aponta para a FiveScene.

Callbacks disponíveis:

| Callback | Quando ocorre |
| --- | --- |
| create | Uma vez, ao preparar a instância; recebe parâmetros e estado zerado; retorna 0 se inválida |
| enable | Ao se tornar ativa, incluindo retomadas |
| start | Uma vez, depois do primeiro enable, antes do primeiro processamento ativo |
| event | Quando um evento selecionado é entregue |
| fixed | Zero ou mais vezes por tick, com fixed_dt |
| update | Uma vez por tick ativo, com dt fornecido |
| disable | Ao parar, desabilitar ou remover uma instância ativa |
| destroy | Ao remover uma instância cujo create já foi chamado, inclusive se create falhou |

Construtores devem preparar/validar dados, sem iniciar efeitos de gameplay.
five_logic_prepare executa construtores sem start/update/event. Se create
falhar, destroy permite limpar uma preparação parcial; a instância é removida
e init_failures aumenta. Instâncias anexadas durante callbacks ficam pendentes
até o próximo tick, evitando execução recursiva no mesmo frame.

Desabilitar conserva estado e start não se repete ao reabilitar. Remover chama
disable quando necessário e destroy uma única vez. Remoções são processadas
em pontos seguros; o handle marcado para remoção já é considerado inválido.
Não chame destroy do contexto dentro de seus callbacks: a operação é rejeitada.

## Ordem do tick

1. Avança o relógio lógico, confirma remoções anteriores e sincroniza atores.
2. Enfileira timers vencidos e fixa a quantidade de mensagens elegíveis.
3. Prepara componentes pendentes e aplica filtros de evento pendentes.
4. Executa enable/start das instâncias elegíveis.
5. Processa até event_budget mensagens da fila elegível.
6. Executa passos fixos, limitados por max_fixed_steps.
7. Executa update e confirma disable/destroy e transformações restantes.

Eventos gerados por callbacks não entram recursivamente nessa mesma janela
de entrega. Alterações de inscrição também passam a valer no próximo tick;
para receber desde a primeira execução, registre os filtros antes de prepare.
Slots são percorridos em ordem estável. Isso define ordem de execução, sem
prometer resultados de ponto flutuante idênticos entre plataformas.

dt precisa ser finito, entre zero e um segundo. fixed_dt zero desliga apenas
a fase fixa. Se o acúmulo exigir mais passos que o limite, o excesso de passos
inteiros é descartado e contabilizado em fixed_skipped; a fração é preservada.
O motor não tenta recuperar indefinidamente todo o tempo perdido.

set_active(false) pausa o contexto: o relógio, os timers e os callbacks não
avançam. A fila normal é preservada. Isso controla lógica, não áudio/GPU de
uma aplicação independente.

## Eventos

```c
FiveEvent event = {
    .type = five_content_id("event:hit"),
    .source = controller,
    .target = controller,
    .data.words = { 10, 0, 0, 0 }
};
if (!five_event_post(logic, &event)) {
    /* Tratar fila cheia ou referência inválida. */
}
```

Payload é uma cópia de 16 bytes, acessível como quatro words ou quatro floats.
Não coloque ponteiros para memória temporária na mensagem. source/target zero
representam origem de sistema e broadcast. Um target não zero restringe a
entrega aos componentes daquele ator. Cada componente seleciona até quatro
IDs; FIVE_EVENT_ANY é filtro wildcard e não pode ser postado como tipo.

A fila é FIFO e não sobrescreve mensagens aceitas. Cheia, post retorna zero
e incrementa events_dropped. O orçamento limita mensagens retiradas, não o
tempo gasto em um callback. Destinos destruídos são descartados sem chamar
componentes novos que reutilizem o slot. Source pode já ter desaparecido
quando o evento for observado; consulte sua validade antes de usá-lo.

Não há bus global entre cenas. Para transportar uma mensagem entre contextos,
o aplicativo resolve os IDs no destino e cria uma nova mensagem apropriada;
handles da cena anterior não são reutilizados.

## Timers

five_timer_start copia um evento e aceita owner opcional, delay de 0..86400
segundos e interval de zero (uma vez) ou 0,001..86400 segundos (repetição).
Timers só enfileiram eventos; não executam um callback recursivo.

Após atraso grande, um timer repetitivo emite no máximo uma mensagem pendente
e avança para o próximo prazo futuro. Não produz uma rajada para cada intervalo
perdido. Fila cheia mantém a tentativa vencida para uma atualização posterior.
Enquanto a mensagem anterior estiver pendente, não acumula novas cópias.

Cancelar invalida também mensagens ainda pendentes daquele token. Destruir
owner/target cancela timers associados. Owner desabilitado suspende emissões;
na retomada, períodos perdidos são condensados. Timers sem owner pertencem ao
contexto. Os timers são pausados junto com o relógio lógico.

## Cenas e comportamentos por arquivo

Registre os tipos no projeto antes de criar cenas:

```c
FiveProject *project = five_project_open("project.f5p");
five_project_register_builtins(project);
/* Ou five_project_register_behavior(project, &custom_type). */
FiveScene *pending = five_scene_begin(project, 0);
```

O registro fica bloqueado enquanto houver cenas do projeto. No JSON de nó ou
prefab:

```json
{
  "id": "grupo",
  "behaviors": [
    {"type":"rotate", "params":[0,0.2,0]},
    {"type":"event_gate", "events":["visibility"]},
    {"type":"timer_emit", "params":[0.05,0.1], "events":["heartbeat"]}
  ]
}
```

O cooker mantém os comportamentos dos prefabs e acrescenta os da instância.
Cada binding tem tipo, até oito parâmetros float, até quatro filtros e enabled
booleano opcional. Os IDs seguem behavior:nome e event:nome; `"*"` é wildcard
de inscrição. Tipos customizados podem ser cozinhados, mas precisam existir
no registro C da aplicação para carregar a cena. Nada executável é carregado
dos arquivos. Tipo ausente ou tamanho de parâmetros incompatível falha com
REFERENCE antes de carregar assets; construtor inicial inválido provoca
rollback da cena em staging.

F5S1 versão 2 acrescenta registros de comportamento de 64 bytes. Leitura da
versão 1 continua disponível; cenas sem bindings ainda podem ser emitidas em
versão 1. Há no máximo 256 bindings, dentro do limite total de metadados.

Depois de ativar a cena, chame five_scene_tick uma vez por frame. Ele processa
a lógica e sincroniza malhas e colisores. Desabilitar um ator ou pai remove
suas instâncias visíveis/colisores, sem destruir os assets compartilhados;
reabilitar recria apenas as instâncias CPU. Destruir um ator remove também
os descendentes. five_scene_set_transform permanece compatível e passa pela
entidade lógica. Os sistemas de render e streaming antigos continuam separados.

five_scene_logic retorna um contexto emprestado: a cena é sua proprietária,
portanto não chame five_logic_destroy nesse ponteiro. Desativação chama disable
e pausa a lógica; unload chama destroy, cancela filas/timers e libera o contexto.
Troca/unload de cena dentro de seus callbacks é rejeitada: envie uma solicitação
ao controlador da aplicação e faça a troca depois de retornar do tick.

## Comportamentos padrão

| Nome | Parâmetros | Função |
| --- | --- | --- |
| rotate | Velocidades angulares x,y,z em rad/s | Rotação contínua relativa à transformação capturada no create |
| oscillate | Direção x,y,z, amplitude, velocidade de fase e fase inicial | Oscilação da translação local; direção normalizada |
| event_gate | Nenhum; inscrever filtros | data.words[0] identifica o ator persistente e words[1] define enabled |
| timer_emit | Delay e intervalo repetitivo | Emite o primeiro evento inscrito em broadcast; owner é o próprio ator |

timer_emit cancela seu timer ao desabilitar e agenda de novo ao habilitar.
rotate/oscillate possuem a transformação local enquanto ativos; não use dois
escritores concorrentes para o mesmo transform sem definir uma composição.
Os nomes podem ser usados também em contextos manuais com
five_logic_register_builtins.

## Diagnóstico e limites restantes

five_logic_stats informa entidades/componentes/timers vivos, fila, mensagens,
callbacks, passos fixos, falhas de inicialização e chamadas inválidas. A HTTP
agrega estatísticas dos contextos de cena vivos, incluindo logic_actors,
logic_behaviors, logic_timers, logic_events_queued/delivered/dropped,
logic_callbacks, logic_init_failures e scene_colliders. Esses totais podem
diminuir quando uma cena é descarregada.

Este sistema fornece estado por comportamento e callbacks C; não é uma ECS
arbitrária com consultas por arquétipo nem uma VM de scripts. Persistência de
estado, editor de componentes, jobs concorrentes e navegação automática por
componentes continuam extensões. O custo dos limites deve ser medido no Vita
físico; a ausência de alocação interna por frame não garante FPS em callbacks
ou cenas de custo arbitrário.
