# Referência da API pública

[Índice do manual](README.md)

As assinaturas completas e layouts estão em [five.h](../include/five.h),
[five_systems.h](../include/five_systems.h) e [five_project.h](../include/five_project.h).
Esta página cobre todas as funções
públicas atuais e descreve resultados, uso e restrições. Funções de src/internal
e detalhes dos shaders não são uma API estável para aplicações.

## Convenções de retorno e execução

Criação de recurso retorna handle não zero quando aceita. Funções booleanas
retornam 1/0. Consultas de ponteiro retornam NULL quando não há resultado
válido. Funções void podem rejeitar operação inválida sem efetuar a mudança;
os contadores não cobrem de maneira uniforme toda rejeição possível. Portanto,
zero erros não comprova que todos os pedidos da aplicação tiveram sucesso.

Forneça números finitos em todas as operações. Nem todo helper de matemática
faz uma validação completa de NaN/Inf; não use uma matriz devolvida como
substituto da validação dos dados da aplicação.

Use criação/destruição em load/update/unload na thread principal; desenhos em
draw. Helpers puramente CPU podem ser usados fora do renderer com dados
próprios. Não compartilhe estado mutável dos serviços entre threads externas.

## Aplicação, entrada e matemática

| Função | Contrato |
| --- | --- |
| `five_run` | Inicializa backend e executa callbacks; 0 ao encerrar normalmente, 1 para configuração inválida/execução já ativa, 2 para falha inicial do renderer, 3 para load malsucedido |
| `five_quit` | Solicita saída do loop; não destrói imediatamente todos os recursos no ponto da chamada |
| `five_stats` | Ponteiro para estatísticas internas; trate como somente leitura |
| `five_post_mode` | Seleciona `FIVE_POST_DIRECT` (padrão), `FIVE_POST_COPY` (controle sem filtro) ou `FIVE_POST_FXAA` durante load/update, na thread de apresentação; 0 indica configuração inválida ou falha, preservando a configuração anterior |
| `five_post_overlay` | Registra callback e contexto para desenhar depois da composição, no viewport 960 × 544; NULL limpa a etapa. Mova o HUD para esse callback para não filtrá-lo |
| `five_post_stats` | Copia modo selecionado, contadores de cópia, FXAA, fallback e erros, e o último tempo de espera/submissão do pós em microssegundos |
| `five_axis` | Normaliza byte de analógico em -1..1 com deadzone; neutro em 128 |
| `five_identity` | Matriz identidade 4x4 |
| `five_multiply` | Produto a*b por convenção column-major |
| `five_translation` | Matriz de translação |
| `five_rotation_y` | Rotação no eixo Y, em radianos |
| `five_perspective` | Projeção com 0<fov<3,14159 radianos, aspect>0, near>0 e far>near; violar essas condições produz matriz zero |
| `five_orthographic` | Projeção com right>left, top>bottom, near>=0 e far>near, valores finitos; inválida produz matriz zero |
| `five_look_at` | Matriz de visão a partir de olho/alvo/up; orientação degenerada devolve identidade |
| `five_ray_bounds` | Ray/AABB até max_distance; sucesso escreve t se distance não for NULL |
| `five_data_path` | Junta raiz e nome relativo, respeitando capacity e rejeitando traversal/caminhos absolutos |

FiveInput.held indica botões ativos; pressed e released representam transições
desde a leitura anterior. Os bits são FIVE_UP, FIVE_DOWN, FIVE_LEFT,
FIVE_RIGHT, FIVE_CROSS, FIVE_CIRCLE, FIVE_SQUARE, FIVE_TRIANGLE, FIVE_L,
FIVE_R, FIVE_START e FIVE_SELECT. Eles não são os valores nativos do SDK.
move_x/move_y e look_x/look_y são normalizados; inverter Y é escolha da aplicação.

`FiveInput.touch[FIVE_TOUCH_FRONT]` e `touch[FIVE_TOUCH_BACK]` trazem a tela
frontal e o painel traseiro. Cada painel tem `count` toques (até 6 na frente e
4 atrás ao mesmo tempo, `FIVE_TOUCH_POINTS` = 8 com os encerrados) e
`available`, que é 0 no PS TV ou se o painel não pôde ser iniciado. Cada toque
tem `x` e `y` em pixels de tela (0..960, 0..544; o painel traseiro usa a mesma
faixa para a sua área ativa), `force` de 0 a 1, `id` estável enquanto o dedo
continua encostado e `phase`: `FIVE_TOUCH_BEGAN` no primeiro quadro,
`FIVE_TOUCH_HELD` depois e `FIVE_TOUCH_ENDED` uma única vez ao soltar, com a
última posição. A leitura é feita uma vez por quadro, antes de `update`. O
exemplo `sandbox` desenha os toques: branco na frente, laranja atrás.

FiveConfig contém data_root, fps (30 ou 60, ou 0 para benchmark sem espera vertical), deadzone (0 inclusivo até 1
exclusivo) e clear_color. FiveApplication contém load, update, draw, unload
e user; draw é obrigatório. Cores empacotadas usam FIVE_RGBA(r,g,b,a), com
canais inteiros 0..255, no formato little endian RGBA.

## Recursos e desenho básico

| Função | Contrato |
| --- | --- |
| `five_mesh_create` | Copia malha colorida indexada; triângulos, até 65535 vértices/índices |
| `five_mesh_destroy` | Libera malha residente após esperar leitores GPU; handle precisa ser válido |
| `five_mesh_draw` | Desenha malha colorida com matriz model_view_projection pronta; não aceita a malha de superfície/skinning |
| `five_texture_load` | Carrega PNG pelo nome relativo, síncrono |
| `five_texture_rgba` | Copia pixels RGBA para textura; width/height positivos, até 4096 por dimensão |
| `five_texture_from_memory` | Decodifica PNG de um buffer completo; valida estrutura/tamanho/dimensões antes do decoder |
| `five_texture_destroy` | Libera textura válida sem materiais retendo-a; espera a GPU |
| `five_sprite_draw` | Desenha textura em x/y de tela com escala x/y |
| `five_rectangle` | Desenha retângulo de tela colorido |

FiveMesh é usado pelos diferentes tipos de malha, mas a função de desenho
precisa corresponder ao tipo criado. Não há conversão automática entre tipos.
As 255 posições de malhas são compartilhadas entre coloridas, superfícies,
skinning e água. Há 255 posições de texturas e 255 de materiais. O limite de posições é independente do
orçamento de memória das texturas.

## Superfícies, iluminação e recursos avançados

| Função | Contrato |
| --- | --- |
| `five_runtime_info` | Versão, tipo de build (release), núcleo 3 ativo, thread principal fixa e estado do selo de debug |
| `five_debug_overlay` | Liga ou desliga o selo de debug no canto inferior direito; padrão ligado no debug e desligado no release |
| `five_texture_bc_levels` | Cria textura BC com cadeia de mipmaps (níveis de pelo menos 16 px) e filtro trilinear |
| `five_mesh_instanced_twin` | Versão instanciada de uma malha rígida, criada uma vez e destruída com a original |
| `five_world_auto_instance` | Troca malhas rígidas usadas por muitos objetos pelas versões instanciadas; fora do desenho |
| `five_texture_mipmaps` | Liga (padrão) ou desliga a cadeia de mipmaps das texturas RGBA e PNG criadas depois |
| `five_texture_memory` | Bytes, arredondados à página, que uma textura RGBA desse tamanho ocupa com a configuração atual |
| `five_material_create` | Copia FiveMaterialDesc, retém textura e retorna FiveMaterial |
| `five_material_destroy` | Remove material válido e solta referência de textura |
| `five_surface_create` | Cria superfície estática de FiveSurfaceVertex com índices de triângulos |
| `five_surface_from_memory` | Decodifica buffer F5M1 completo e alinhado a quatro bytes |
| `five_surface_load` | Loader síncrono F5M1, nome relativo, até 3 MiB de arquivo |
| `five_surface_draw` | Desenha superfície com material, model e view_projection separados |
| `five_opaque_prepare` | Fora de draw, registra os programas opacos rápidos; idempotente, retorna 1 em sucesso e 0 em falha |
| `five_opaque_draw` | Desenha superfície rígida opaca sem HDR, com FIVE_FAST (só textura) ou FIVE_LAMBERT (sol fixo); ignora tint, emissão, luzes, sombra e névoa |
| `five_lighting_set` | Copia iluminação ambiente/direcional, normaliza direção não nula |
| `five_local_lights_set` | Copia até quatro pontos/spots; NULL,0 desabilita; falha preserva a seleção anterior |
| `five_skin_mesh_create` | Cria bind mesh de FiveGpuSkinVertex com paleta declarada de 1..64 ossos |
| `five_skin_mesh_draw` | Desenha bind mesh com paleta FiveBone cujo total corresponde à criação |
| `five_instanced_create` | Cria malha com 1..64 cópias de uma superfície rígida; cópias × vértices e × índices até 65535 |
| `five_instanced_draw` | Desenha 1..cópias instâncias num draw call, cada uma posicionada por um FiveBone afim |
| `five_mesh_instances` | Capacidade de cópias de uma malha instanciada; 0 para outras malhas ou handle inválido |
| `five_water_create` | Cria grid residente de FiveWaterConfig, até 64x64 células e quatro ondas |
| `five_water_draw` | Desenha água com model derivado de center e tempo em ±100000 s |
| `five_water_move` | Troca o center de uma água válida, por exemplo após rebase; 0 para handle ou posição inválidos |
| `five_water_sample` | Consulta CPU da mesma fórmula de ondas; escreve altura e normal em ponteiros obrigatórios |
| `five_climate_sample` | Amostra até 64 chaves válidas/ordenadas, com ciclo de 24 horas |
| `five_climate_blend` | Mistura duas chaves com peso finito em 0..1; normaliza direção da luz |
| `five_climate_transition` | Agenda alvo/duração a partir de state.current válido; duração zero aplica de imediato |
| `five_climate_step` | Avança transição com dt finito não negativo; atualiza current |
| `five_climate_apply` | Aplica chave/posição da câmera ao renderer, fora de draw |
| `five_shadow_configure` | Configura/aloca alvo; NULL desliga; falha de nova alocação preserva configuração antiga |
| `five_shadow_scene` | Empresta mundo e copia light_view_projection; world NULL desanexa e invalida a sombra |
| `five_render_features_stats` | Retorna contadores de sombras/skinning/água, seleção local, memória de cor e erros |
| `five_hdr_defaults` | Retorna valores padrão de FiveHdrConfig sem habilitar o efeito |
| `five_hdr_configure` | Inicializa/recria HDR; NULL desabilita; requer renderer ativo, fora de draw |
| `five_hdr_camera_cut` | Solicita reinício da adaptação da exposição |
| `five_hdr_stats` | Retorna enabled, ready, frames, errors e meter_updates |

FiveMaterialDesc: texture, tint RGBA float, emission, alpha_cutoff,
transparent e double_sided. FiveLighting: direction, ambient RGB e color RGB.
FiveLocalLight: position, direction, color RGB, radius, intensity e cone_cos.

FiveWave: direction_x/z, amplitude, wavelength, speed e phase.
FiveWaterConfig: center, width/depth, columns/rows, wave_count e waves[4].
FiveClimateKey: hour, lighting, fog RGB/density, wind_x/z, rain, temperature
e exposure_bias. FiveClimateTransition mantém from/to/current e elapsed/duration.
As unidades, curvas, limites e exemplos estão em [Renderização](RENDERIZACAO.md).

## Streaming

| Função | Contrato |
| --- | --- |
| `five_stream_start` | Inicia worker/cache com orçamento entre 65536 e 128*1024*1024 bytes; serviço deve estar parado |
| `five_stream_running` | Indica que a thread do serviço existe |
| `five_stream_request` | Requisita nome/offset/bytes; retorna blob retido ou zero se inválido/sem capacidade |
| `five_stream_request_checked` | Requisita e confere CRC32 no worker antes de publicar READY; CRC zero também é conferido |
| `five_stream_state` | Retorna estado do handle, INVALID para referência inválida |
| `five_stream_data` | Ponteiro de blob READY ainda retido; size opcional recebe bytes; NULL nos outros casos |
| `five_stream_release` | Libera uma retenção; não use mais o ponteiro daquele pedido |
| `five_stream_stats` | Consulta orçamento, bytes usados, leituras, erros, expulsões e pendências |
| `five_stream_shutdown` | Solicita parada, espera worker e libera o cache |
| `five_world_stream_init` | Inicializa controlador novo/encerrado com mundo/descrições emprestados, 1..32 células e orçamento GPU >=4096 |
| `five_world_stream_update` | Decide distância, descarrega, requisita e promove até uploads_per_update, limitado a quatro |
| `five_world_stream_shutdown` | Remove entidades das células, destrói suas malhas, libera blobs e zera controlador |
| `five_world_stream_rebase` | Acumula o deslocamento aplicado aos centros e às novas instâncias das células |
| `five_terrain_rebase` / `five_city_rebase` / `five_bundle_stream_rebase` | Deslocam a origem interna do streamer; as instâncias se movem com five_world_rebase |

FiveStreamState: INVALID, QUEUED, READING, READY ou FAILED, prefixados por
FIVE_STREAM_. FiveStreamStats.reads conta tentativas de fread por bloco,
não quantidade de arquivos nem velocidade em bytes/s. O orçamento conta
buffers reservados, inclusive pendentes ou mantidos no cache.

FiveCellDesc contém name, offset, bytes, center, load_distance,
unload_distance e object. FiveCellState guarda blob/mesh/entity, gpu_bytes
e failed. FiveWorldStream guarda referências, capacidade e estados; a aplicação
não deve alterar diretamente esses estados durante sua operação.

## Áudio

| Função | Contrato |
| --- | --- |
| `five_audio_start` | Abre saída estéreo 48 kHz e worker; requer runtime ativo e serviço parado |
| `five_audio_running` | Informa se a thread/saída estão em execução |
| `five_sound_create` | Copia PCM16 mono/estéreo; frames positivo até 48000*120, canais 1/2 e orçamento total de 8 MiB |
| `five_sound_load_wav` | Lê WAV PCM16/48 kHz mono/estéreo de forma síncrona |
| `five_sound_play` | Enfileira reprodução; gain 0..4, pan -1..1, loop zero/não zero |
| `five_sound_play_instance` | Enfileira reprodução e retorna token específico da instância, ou zero |
| `five_sound_stop_instance` | Enfileira parada da instância indicada, preservando outras vozes do clip |
| `five_sound_stop` | Enfileira parada das vozes com o handle fornecido |
| `five_sound_destroy` | Para vozes e espera barreira do worker antes de liberar samples |
| `five_audio_stats` | active_voices, dropped_commands, underruns e mixed_frames |
| `five_audio_shutdown` | Para e espera worker, fecha porta, libera todos os clips |

Play aceito na fila não é confirmação de uma voz disponível. A fila é limitada
e o worker também pode descartar por falta de voz. O campo underruns registra
falhas da chamada de saída; não é medição independente de underrun físico.

## Mundo, animação e simulação

| Função | Contrato |
| --- | --- |
| `five_world_init` | Zera mundo novo; não libera recursos de mundo anterior |
| `five_world_add` | Copia objeto para slot livre e retorna entidade com geração |
| `five_world_get` | Ponteiro para objeto vivo e geração correspondente, ou NULL |
| `five_jobs_start` / `five_jobs_stop` | Inicia ou libera (com contagem de referências) os dois workers do sistema de tarefas nos núcleos 1 e 2 |
| `five_jobs_submit` | Enfileira function(data,0..count-1) num FiveJobGroup zerado; tudo ou nada, até FIVE_JOB_CAPACITY (256) |
| `five_jobs_wait` | Espera o grupo terminar, executando tarefas da fila enquanto espera |
| `five_jobs_stats` | Workers ativos, tarefas enviadas, executadas, ajudadas por quem esperava, recusadas e pico da fila |
| `five_world_set_order` | FIVE_ORDER_DISTANCE (padrão) ou FIVE_ORDER_STATE para opacos; 0 para valor inválido |
| `five_world_rebase` | Subtrai shift finito da translação de todos os objetos vivos; retorna quantos moveu |
| `five_origin_init` | Configura limite e passo da origem flutuante; passo >0 e limite >= passo/2 |
| `five_origin_update` | Retorna 1 e escreve shift quando o foco passa do limite; acumula a origem em double |
| `five_origin_local` / `five_origin_absolute` | Convertem entre posição absoluta em double e posição local float |
| `five_world_remove` | Marca instância como removida; 1 se válida, 0 caso contrário; não destrói recursos |
| `five_world_draw` | Filtra distância/frustum, ordena e desenha instâncias; pose não NULL seleciona GPU skinning |
| `five_bounds_visible` | Testa AABB contra as seis faces derivadas de uma matriz clip |
| `five_lod_select` | Seleciona nível desejado/residente em até 32 níveis; retorna count se não houver resultado |
| `five_skin` | Skinning CPU de posições, até quatro pesos; joints também precisam ser válidos com peso zero |
| `five_skin_surface` | Skinning CPU de posição/normal/UV, até 65535 vértices e 64 ossos |
| `five_pose_blend` | Mistura linear de arrays de matrizes afins, peso em 0..1 |
| `five_clip_sample` | Interpola frames*bones amostrados, tempo >=0, fps>0, loop opcional; produto frame_count*bones até 1000000 |
| `five_character_step` | Move personagem AABB com gravidade e obstáculos; retorna 0 para entrada/passos inválidos |
| `five_particles_step` | Atualiza/compacta partículas e retorna nova quantidade; entrada básica inválida mantém count |
| `five_nav_path` | Dijkstra em grafo de até 256 nós; retorna total do caminho ou zero; capacidade curta não recebe caminho parcial |

FiveObject reúne transform, mesh, material, bounds, lod_distance, campos
internos generation/live, transparent, no_shadow, pose e bone_count.
Preencha campos de conteúdo; deixe geração/live para a engine. get permite
atualizar uma instância, mas não guarde o ponteiro depois de remove/reinit.

FiveCharacter reúne position, velocity, radius, height e grounded. O integrador
usa velocity.y para gravidade; a aplicação calcula os deslocamentos horizontais.
FiveParticle reúne position, velocity, life, size e color. FiveNavScratch
é memória de trabalho reutilizável; FiveNavNode indica sua fatia no array de
FiveNavEdge. Não são componentes vinculados automaticamente a FiveWorld.

## Debug e estatísticas

| Função | Contrato |
| --- | --- |
| `five_debug_start` | Inicia HTTP de leitura em porta 1024..65535 e log opcional; requer runtime ativo, fora de draw |
| `five_debug_shutdown` | Espera worker, fecha socket e libera rede/pool de sua propriedade |

FiveStats.frames é acumulado; draw_calls e triangles refletem a última cena
principal, não todos os passes internos. mesh_bytes soma buffers residentes
de malha. fps/update_ms/render_ms são publicados por janela de cerca de um
segundo. resource_errors não substitui os retornos das APIs.

FiveRenderFeaturesStats separa shadow_updates, shadow_draws, skin_draws,
water_draws, local_lights, shadow_bytes e errors. local_lights é uma seleção
atual; draw/update são contadores acumulados. shadow_bytes exclui depth/driver.
FiveHdrStats.ready indica que o subsistema abriu seus recursos, não uma
certificação de imagem correta. [Operação](OPERACAO.md) detalha o JSON HTTP.

## Projetos, cenas e conteúdo por arquivos

| Função | Contrato |
| --- | --- |
| `five_content_id` | CRC32 do nome com namespace, compatível com o cooker; NULL resulta em zero |
| `five_project_decode` | Valida F5P1 em memória e preenche descrição do chamador; não cria recursos; só use a saída se retornar 1 |
| `five_scene_decode` | Valida F5S1 e referências contra a descrição de projeto fornecida |
| `five_project_open` | Abre F5P1 por nome relativo à raiz do runtime; retorna contexto ou NULL; engine ativa, fora de draw |
| `five_project_description` | Descrição emprestada e somente leitura; NULL para projeto NULL |
| `five_project_close` | Libera projeto sem cenas vivas; retorna 0 se ainda existirem cenas/chamada inválida |
| `five_project_register_behavior` | Registra tipo C antes de iniciar cenas; descritor copiado, user emprestado; máximo 32 tipos |
| `five_project_register_builtins` | Registra rotate, oscillate, event_gate e timer_emit |
| `five_scene_begin` | Cria carga; ID zero usa a cena padrão; NULL para ID inexistente ou falta de capacidade |
| `five_scene_update` | Avança carga com até quatro promoções e orçamento de bytes; em READY, atualiza hierarquia/colisores dirty |
| `five_scene_state` | LOADING, READY ou FAILED; NULL equivale a FAILED |
| `five_scene_error` | Erro de carga; NULL equivale a erro de formato |
| `five_scene_world` | Mundo emprestado apenas para READY, ou NULL |
| `five_scene_camera` | Câmera padrão emprestada apenas para READY |
| `five_scene_settings` | Câmera, clima e luzes emprestados apenas para READY |
| `five_scene_colliders` | Array emprestado de AABBs globais; count recebe quantidade; NULL/count zero se inválida |
| `five_scene_activate` | Aplica ambiente e enfileira autoplay uma vez; 0 se falhar; não confirma áudio audível |
| `five_scene_deactivate` | Para só autoplay dessa cena e permite reativação; conserva assets, sem restaurar outro ambiente |
| `five_scene_draw` | Desenha com câmera do arquivo e aspect positivo; não faz uploads durante draw |
| `five_scene_entity` | ID persistente de nó para FiveEntity; grupos/IDs desconhecidos retornam zero |
| `five_scene_logic` | Contexto lógico emprestado em READY; não destruir manualmente |
| `five_scene_actor` | ID persistente de nó para FiveActor, incluindo grupos; zero se inexistente |
| `five_scene_tick` | Executa lógica da cena ativa READY fora de draw e sincroniza renderização/colisores; dt finito entre 0 e 1 s |
| `five_scene_asset` | Handle emprestado de asset necessário/pronto com tipo conferido; resolve aliases; não destruir |
| `five_scene_material` | Material emprestado por ID, ou zero |
| `five_scene_set_transform` | Atualiza local affine válida por ID, fora de draw; marca hierarquia dirty |
| `five_scene_unload` | Cancela/libera inclusive FAILED, referências/vozes e desanexa sombras; aceita NULL |
| `five_content_stats` | Snapshot dos contextos vivos, erros e bytes de assets residentes gerenciados |

FiveProject e FiveScene são opacos, pertencem à aplicação até close/unload e
não podem ser usados depois de liberados. Há quatro projetos, quatro cenas
por projeto, 128 registros de assets/32 cenas por projeto e até 256 nós,
64 materiais e 32 referências de áudio por cena.

FiveSceneState usa FIVE_SCENE_LOADING=1, READY=2 e FAILED=3. FiveContentError
usa OK=0, FORMAT=1, REFERENCE=2, IO=3, BUDGET=4 e RESOURCE=5, com prefixo
FIVE_CONTENT_. Referências inválidas no arquivo atualmente resultam em FORMAT;
REFERENCE identifica, por exemplo, tipo de comportamento não registrado ou
parâmetros incompatíveis durante a preparação da cena.

FiveContentStats contém projects, scenes, loading, ready, errors, mesh_bytes,
texture_bytes, audio_bytes e last_error. Os bytes não incluem todos os
metadados CPU, materiais ou overhead do driver. Erros são acumulados no
processo. [Projetos e cenas](PROJETOS-CENAS.md) explica formatos e ownership.

Também contém actors, behaviors, timers, event_queue, events_delivered,
event_drops, behavior_calls, behavior_failures e colliders,
agregados das cenas vivas. Não são contadores globais permanentes.

## Entidades, comportamentos e eventos

Inclua five_behavior.h. FiveActor, FiveBehavior e FiveTimer são handles de
64 bits; zero indica falha/ausência. São tipados por contexto e geração:
não persista nem compare handles entre cenas. Todas as chamadas ocorrem na
thread da aplicação. Consulte [o guia completo](ENTIDADES-COMPORTAMENTOS.md)
para ordem dos callbacks, payload, reentrância, budgets e exemplos JSON/C.

| Função | Contrato |
| --- | --- |
| `five_logic_defaults` | Configuração padrão com limites fixos e passo de 1/60 s |
| `five_logic_bytes` | Tamanho necessário para armazenamento manual, independente dos limites configurados |
| `five_logic_init` | Inicializa memória do chamador alinhada a 16 bytes; não transfere sua propriedade |
| `five_logic_create` | Aloca e inicializa um contexto; NULL se inválido/sem memória |
| `five_logic_destroy` | Destrói componentes e libera memória somente quando possuída; rejeita reentrância |
| `five_logic_busy` | Indica execução de callbacks/tick/prepare; não é um lock entre threads |
| `five_logic_set_active` | Pausa/retoma contexto, incluindo relógio dos timers; disable/enable conforme elegibilidade |
| `five_logic_register` | Copia descritor C validado; estado até 128 bytes, parâmetros até 64; user emprestado |
| `five_logic_register_builtins` | Registra os quatro comportamentos padrão em contexto manual |
| `five_logic_prepare` | Executa construtores pendentes; não inicia gameplay nem atualiza componentes |
| `five_logic_tick` | Processa lifecycle, eventos, fixed e update com dt finito entre 0 e 1 s; sem alocação interna |
| `five_logic_sync` | Recalcula hierarquia dirty sem executar callbacks |
| `five_logic_revision` | Revisão para detectar alterações de atores/transformações; não é contador de frames |
| `five_logic_stats` | Snapshot de capacidades usadas e contadores; contexto inválido retorna zeros |
| `five_actor_create` | Copia descrição, valida ID/parent/matriz, retorna handle; user é emprestado |
| `five_actor_get` | Dados somente leitura emprestados; NULL para handle inválido |
| `five_actor_find` | Busca ID persistente não zero no contexto, ou retorna zero |
| `five_actor_destroy` | Remove ator e descendentes, componentes e timers associados; limpeza diferida em callbacks |
| `five_actor_set_transform` | Atualiza matriz local affine finita e marca hierarquia dirty |
| `five_actor_set_parent` | Define parent válido ou zero; rejeita ciclos; preserva matriz local |
| `five_actor_set_enabled` | Define ativação local, herdada pelos descendentes |
| `five_actor_set_tags` | Atualiza máscara de tags da aplicação |
| `five_behavior_attach` | Copia parâmetros de tamanho exato do tipo registrado; inicia no próximo ponto seguro |
| `five_behavior_remove` | Remove componente; disable/destroy uma vez conforme lifecycle |
| `five_behavior_set_enabled` | Pausa/retoma componente; start ocorre uma única vez |
| `five_behavior_listen` | Inscreve tipo de evento ou FIVE_EVENT_ANY; máximo quatro filtros |
| `five_behavior_unlisten` | Remove filtro; alterações durante dispatch só valem no próximo ponto seguro |
| `five_event_post` | Copia evento para FIFO; target zero faz broadcast; retorna 0 se inválido/fila cheia |
| `five_timer_start` | Agenda evento com owner opcional; intervalo zero é one-shot; repetição mínima 0,001 s |
| `five_timer_cancel` | Cancela timer válido e suas mensagens ainda pendentes |

FiveEventData transporta 16 bytes sem ownership de ponteiros. Eventos produzidos
por callbacks são processados no próximo tick. Timers atrasados agrupam disparos,
sem rajadas de catch-up. O máximo de passos fixos evita espiral de atraso;
fixed_skipped informa passos descartados. Callbacks C são código da aplicação:
suas alocações e tempo de execução não são limitados pela engine.

## Terreno em grade

Consulte [Terreno](TERRENO.md) para os tipos e funções de `five_terrain.h`.

## Regiões urbanas

Consulte [Cidade](CIDADE.md) para os tipos e funções de `five_city.h`.
