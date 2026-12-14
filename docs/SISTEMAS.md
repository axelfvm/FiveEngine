# Recursos, streaming e simulação

[Índice do manual](README.md)

## Caminhos e conteúdo

`FiveConfig.data_root` define a raiz dos nomes usados pelos loaders. `app0:`
é útil para conteúdo pequeno incluído no pacote; uma aplicação pode selecionar
uma raiz externa para seus dados. O nome passado a um loader é relativo:
`models/sala.f5m`, `textures/chao.png`, `audio/efeito.wav`.

`five_data_path` combina raiz e nome em um buffer de capacidade explícita.
Rejeita nome vazio, caminhos absolutos, dois-pontos no nome, barras invertidas,
segmentos vazios e segmentos `.` ou `..`. Verifique seu retorno em vez de
continuar com um caminho incompleto.

Mantenha um conjunto de conteúdo por aplicação e use referências/vínculos nos
testes que precisarem dele. O sandbox independente usa apenas sua malha mínima.
Não precisa copiar bancos completos para perfil do emulador, caches ou releases.
Intermediários necessários devem ter escopo e limpeza definidos.

## Malhas e texturas

`FiveVertex` contém posição e cor empacotada com FIVE_RGBA. É usado por
`five_mesh_create` e `five_mesh_draw`, adequados a geometria colorida de teste.
`FiveSurfaceVertex` acrescenta normal e UV e usa materiais, através de
`five_surface_create` e `five_surface_draw`.

As duas criações recebem vértices e índices de triângulos. O total de índices
precisa ser múltiplo de três e cada índice precisa estar dentro da lista de
vértices. Há até 65535 vértices e 65535 índices por malha. O backend mantém os vértices e os índices U16 na mesma alocação.
Cada referência repetida custa dois bytes.

PNG é carregado de forma síncrona com `five_texture_load`. Pixels RGBA próprios
podem ser enviados com `five_texture_rgba`. O loader de PNG não é um serviço
de streaming de texturas. Decode, criação e destruição ficam fora de draw.

`five_sprite_draw` usa coordenadas de tela e escalas x/y. `five_rectangle`
desenha uma área colorida. A superfície de apresentação é 960x544. Quando HDR
está ligado, o callback inteiro é desenhado na cena HDR; não existe callback
separado de interface após o tonemapping na API atual.

## Formato F5M1 e importação

F5M1 é um formato simples para uma superfície estática. Não inclui materiais,
hierarquia, ossos, texturas ou regras da aplicação.

| Offset/tamanho | Campo |
| --- | --- |
| 0, quatro bytes | Magic ASCII F5M1 |
| 4, u32 | Versão, atualmente 1 |
| 8, u32 | Quantidade de vértices |
| 12, u32 | Quantidade de índices |
| 16, 32 bytes por vértice | Oito f32: x,y,z,nx,ny,nz,u,v |
| Depois dos vértices, dois bytes por índice | Índices u16 |

Todos os números usam little endian. O tamanho esperado é
`16 + vertices*32 + indices*2`. `five_surface_from_memory` exige buffer alinhado
a quatro bytes e valida tamanho exato, versão, triângulos, valores finitos e
índices. `five_surface_load` faz leitura síncrona e aceita arquivos de até
3 MiB. A versão em memória é útil para promover um blob pronto do streaming.

```powershell
python -B tools/import_obj.py origem.obj data/models/objeto.f5m
```

O importador entende posições, normais, UVs e índices OBJ negativos. Polígonos
são triangulados em leque, portanto devem ser convexos; faces degeneradas são
rejeitadas. Na ausência de normais, gera normais planas. O V da UV é invertido
na conversão. Não importa MTL nem divide automaticamente uma cena por material.
Divida no conteúdo as malhas que ultrapassarem a capacidade do formato/runtime.

## Streaming de bytes

O serviço é um cache de trechos de arquivos, com até 32 blobs. Comece com
`five_stream_start(budget_bytes)`, entre 64 KiB e 128 MiB. Esse é um limite
da implementação; não é uma recomendação de reservar 128 MiB no dispositivo.

Uma requisição contém nome, offset e quantidade exata de bytes. O serviço
reserva a memória CPU antes de enfileirar, respeitando o orçamento. Leituras
são feitas em blocos de até 64 KiB na thread de leitura. Não há decode nem
chamada GXM nessa thread.

```mermaid
stateDiagram-v2
    [*] --> QUEUED: request aceito
    QUEUED --> READING: worker assume
    READING --> READY: trecho inteiro lido
    READING --> FAILED: erro ou leitura incompleta
    READY --> INVALID: liberado e expulso do cache
    FAILED --> INVALID: liberado e expulso do cache
```

Fluxo ilustrativo, chamado em load/update na thread principal:

```c
/* O serviço já deve ter sido iniciado; mantenha blob entre updates. */
FiveBlob blob = five_stream_request("models/objeto.f5m", 0, tamanho_exato);
/* Em um update posterior, sem esperar em loop: */
if (five_stream_state(blob) == FIVE_STREAM_READY) {
    unsigned bytes = 0;
    const void *data = five_stream_data(blob, &bytes);
    FiveMesh mesh = five_surface_from_memory(data, bytes);
    five_stream_release(blob);
    blob = 0;
    /* A aplicação guarda mesh e verifica se a criação teve sucesso. */
}
```

Em caso FAILED, libere sua referência e trate a falha. Não faça espera ocupada
na thread principal. READY só é publicado após completar todo o trecho.

Pedidos idênticos de caminho/offset/tamanho compartilham o blob e aumentam
sua retenção. Cada pedido aceito precisa de um release correspondente. Não
use o ponteiro depois de release. A liberação permite expulsão, mas não
obriga liberação imediata da memória: o cache pode manter o bloco para reuso.

O LRU expulsa somente blocos READY/FAILED sem referências. Blocos em leitura
ou retidos não são expulsos. Se todos estiverem retidos ou não houver espaço,
request retorna zero. FAILED pode continuar em cache; requisitar novamente o
mesmo trecho não garante nova leitura. Não há API pública de hot reload ou
invalidação seletiva. Ranges de arquivo precisam caber abaixo de 2 GiB.

## Streaming de células do mundo

`FiveWorldStream` conecta o cache à cena. Cada `FiveCellDesc` descreve uma
superfície F5M1, centro, distâncias, trecho de arquivo e um modelo de objeto.
Os materiais são fornecidos e permanecem sob responsabilidade da aplicação.

| Campo | Uso |
| --- | --- |
| name, offset, bytes | Trecho exato a ler |
| center | Centro usado na decisão de distância, em coordenadas do mundo |
| load_distance | Distância em que uma célula passa a ser candidata à carga |
| unload_distance | Distância além da qual ela é descarregada |
| object | Transformação, material, bounds e opções da instância criada |

Use unload_distance maior que load_distance para evitar alternância contínua
na borda. A aplicação mantém o mundo, as descrições e suas strings vivos até
shutdown. Inicie apenas um streamer novo ou já encerrado; init não libera um
streamer anterior em funcionamento.

`five_world_stream_update(stream, eye, uploads)` descarrega células distantes
primeiro e depois requisita/promove as próximas. uploads controla promoções
por chamada, de zero a quatro; valores maiores são limitados a quatro. Um
valor zero permite leituras, mas adia uploads.

O orçamento GPU das células é separado do orçamento CPU dos blobs. Ele inclui
o total de vértices e índices arredondado em páginas de 4096 bytes. Não inclui
texturas, materiais, água criada fora do streamer ou alvos HDR/sombra.

Uma célula com erro fica marcada até o observador sair da distância de
descarregamento. Ao tentar novamente, a política do cache de blobs continua
valendo: um FAILED ainda em cache pode manter o erro. Shutdown remove as
instâncias, destrói suas malhas e libera blobs; não destrói os materiais.

## Mapas grandes e origem flutuante

Coordenadas `float` perdem precisão longe da origem: perto de 8 km o passo já
é de cerca de 1 mm, e vértices e câmera começam a tremer. A origem flutuante
mantém tudo perto de zero e guarda o deslocamento acumulado em `double`.

```c
FiveOrigin origin;
five_origin_init(&origin, 1024, 256); /* limite, passo (potência de dois) */
/* No update, fora de draw e de um job do draw worker: */
FiveVec3 shift;
if (five_origin_update(&origin, player.position, &shift)) {
    five_world_rebase(&world, shift);
    five_terrain_rebase(&terrain, shift);
    five_city_rebase(&city, shift);
    five_bundle_stream_rebase(&bundle, shift);
    five_world_stream_rebase(&cells, shift);
    five_water_move(lake, novo_centro);
    /* Subtraia shift da câmera, corpos, luzes e outras posições da aplicação. */
}
```

O deslocamento é arredondado ao passo, por eixo, só quando a posição passa do
limite. Com passo em potência de dois, as subtrações ficam exatas na escala
usual. `five_origin_absolute` e `five_origin_local` convertem entre a posição
local e a absoluta em `double`, para salvar jogo, rede e scripts.

O rebase do mundo move todos os objetos vivos, inclusive os criados pelos
streamers; o rebase de cada streamer só ajusta sua origem interna. Descrições
de células continuam em coordenadas absolutas: o controlador guarda o
deslocamento e o aplica a novas instâncias. Dados de página (colisão do bundle
e da cidade, alturas do terreno) são relativos à página e não mudam.

O exemplo `examples/origin.c` percorre 7 km da cidade procedural em x de 18
a 25 km, com limite e passo de 1024 m. A cada rebase ele confere que nenhum
objeto muda de posição absoluta, que uma nova atualização na mesma posição
absoluta não descarrega páginas nem muda o nível alvo de nenhum slot, e que
ponte, túnel e parede seguem corretos; a posição absoluta do personagem é
comparada à rota em todo quadro. No Vita3K: 6 rebases, deslocamento absoluto
de 0 mm, erro de rota de 0,06 mm e coordenadas locais sempre abaixo de 1024 m.

```powershell
python -B tools/build.py --benchmark origin
python -B tools/smoke_vita3k.py --benchmark origin --exe $exe --firmware $firmware
```

O smoke valida `ux0:data/fiveengine/origin.jsonl` e grava
`build/benchmark-origin-summary.md`.

## Cena, culling e LOD

`FiveWorld` armazena `FIVE_WORLD_CAPACITY` objetos: 1024 por padrão,
configurável de 1 a 2047 com `-DFIVE_WORLD_CAPACITY=N`, aplicado igualmente à
biblioteca e à aplicação. Cada objeto ocupa cerca de 128 bytes; um mundo de
1024 objetos usa cerca de 128 KiB, e cada `FiveDrawList` cerca de 8 KiB.
add copia o objeto e devolve um `FiveEntity` (geração nos 21 bits altos,
slot nos 11 baixos). get valida a geração; remove só remove a instância.
Remover uma instância não destrói a malha/material compartilhados.

Bounds são locais à malha. O culling primeiro testa uma esfera envolvente em
espaço de mundo contra os planos normalizados do frustum: objetos totalmente
fora são descartados e totalmente dentro são aceitos sem o teste exato. Só os
que cruzam um plano usam o teste exato da caixa, então o resultado é idêntico
ao teste exato. A lista é ordenada por heapsort (O(n log n), sem memória extra)
e as partições do draw worker são mescladas em tempo linear.

LOD automático: `lod_meshes[k]` substitui `mesh` a partir de `lod_ranges[k]`
metros (crescentes; zero encerra a lista). O culling grava a malha escolhida
em `FiveDrawList.meshes`, usada no envio, no agrupamento por estado, no
instancing e nos desenhos pré-computados. A sombra usa a malha base. Não há
histerese: um objeto exatamente no limite pode alternar entre quadros.

Instancing automático: `five_world_auto_instance(world, mínimo)`, chamado fora
do desenho, troca toda malha rígida (base ou LOD) usada por pelo menos
`mínimo` objetos sem pose pela sua versão instanciada
(`five_mesh_instanced_twin`, criada uma vez e destruída com a original). O
envio passa a agrupar esses objetos. Chame de novo após adicionar objetos.

`five_world_set_order` escolhe a ordem dos opacos. `FIVE_ORDER_DISTANCE`
(padrão) desenha de perto para longe. `FIVE_ORDER_STATE` agrupa por material,
depois malha, depois distância, reduzindo trocas de estado; na GPU tile-based
do Vita a remoção de superfícies ocultas não depende da ordem dos opacos.
Transparentes sempre vêm por último, de longe para perto. É ordenação por distância da origem transformada do objeto,
não classificação exata de cada triângulo. `transparent` deve acompanhar o
material. `lod_distance` é um corte máximo de distância, não seleção de malha.

`five_lod_select` ajuda a escolher um nível residente. Recebe distância, array
de limiares, quantidade de níveis e máscara de residência. Para N níveis,
forneça ao menos N-1 limiares crescentes. Busca o nível desejado e depois uma
alternativa residente mais grosseira; se necessário, procura uma mais fina.
Retorna N quando não há nível utilizável. A aplicação troca a malha escolhida;
o helper não carrega conteúdo automaticamente.

## Áudio

Inicie `five_audio_start` em load. Recursos são clips imutáveis, PCM16,
mono/estéreo, 48 kHz. `five_sound_create` copia amostras; frames representa
quadros de áudio, não quantidade total de valores int16 de um som estéreo.

Um som com 48000 frames tem um segundo. Em estéreo, contém 96000 valores
int16 e ocupa 192000 bytes. O orçamento total de clips é 8 MiB; há até 32
recursos e o limite individual de duração também é 120 segundos. O orçamento
total pode ser atingido antes da duração máxima.

`five_sound_load_wav` aceita RIFF/WAVE PCM não comprimido, 16 bits, 48 kHz,
um ou dois canais. A leitura é síncrona e usa um buffer temporário adicional.
Não há conversão automática de sample rate nem suporte a MP3/OGG/ADPCM.

`five_sound_play(sound, gain, pan, loop)` aceita ganho 0..4 e pan -1..1;
pan negativo favorece a esquerda. Play/stop enfileiram comandos. Retorno 1
significa comando aceito, não confirmação de som audível ou de uma voz já
iniciada. Há 16 vozes; um play pode ser descartado no worker se estiverem
ocupadas. A fila tem 64 posições, com uma reservada à distinção cheio/vazio.

O mixer trabalha com blocos de 512 frames estéreo e saturação de int16. Isso
limita o valor de saída, mas não substitui balanceamento de volumes. Várias
vozes altas podem causar distorção por saturação.

Stop para as vozes com o mesmo handle. Destroy envia stop com uma barreira e
espera antes de liberar as amostras; shutdown espera a thread terminar.
Essas operações podem bloquear durante a liberação e ficam fora de draw.

## Animação CPU e navegação

`five_pose_blend` interpola os 12 componentes de matrizes afins. Isso é uma
mistura linear de matrizes, sem slerp, grafo de animação ou solução de IK.
`five_clip_sample` espera frames organizados como frame*bones+bone, FPS
positivo e segundos não negativos. Pode repetir o clip ou fixar no último
frame. A paleta final e seus inverse binds são preparados pela aplicação.

`five_skin` gera posições em buffer próprio; `five_skin_surface` também gera
normais e preserva UVs, como referência/fallback do skinning GPU. As funções
não criam nem atualizam automaticamente um recurso gráfico residente.

Navegação usa um grafo dirigido com até 256 nós. Cada nó indica first/count
no array de arestas, cada aresta contém destino e custo não negativo.
`five_nav_path` calcula o menor custo por Dijkstra com scratch da aplicação.
Posições dos nós não criam custos ou colisões automaticamente. Retorno zero
pode indicar entrada inválida, destino inalcançável ou buffer de caminho curto.
Sucesso retorna a quantidade de nós, incluindo origem e destino.

## Colisão e partículas

`five_ray_bounds` testa raio contra AABB e retorna o parâmetro t do raio.
Para interpretá-lo como distância em unidades do mundo, normalize a direção.
O teste não consulta automaticamente todos os objetos da cena.

`FiveCharacter.position` representa a base do personagem. Radius e height
formam uma caixa de colisão; não é uma cápsula. `five_character_step` recebe
deslocamento do frame e aplica gravidade/velocidade vertical. move.x/z são
deslocamentos, portanto normalmente velocidade*dt. dt deve atender 0 < dt <= 0,25 s.
Movimentos são subdivididos em até 256 passos e testados por eixo contra
caixas de obstáculos. Há deslizamento e grounded; não há degrau automático,
escada, solver de contatos ou correção geral de penetração inicial.

`five_particles_step` atualiza velocidade/posição, reduz life e compacta as
partículas vivas preservando sua ordem. Retorna a nova quantidade. O buffer
pertence à aplicação. size e color são dados para um renderizador futuro;
essa função não desenha partículas nem emite novas automaticamente.

## Agrupamento de superfícies estáticas

`five_static_batch_create` recebe até 256 partes com transformações afins
de determinante positivo. O chamador deve separar materiais, transparências,
níveis de detalhe e regiões de visibilidade. A função transforma posições e
normais, ajusta os índices e devolve uma única FiveMesh para desenhar com
`five_surface_draw`. O limite agregado é de 65535 vértices e 65535 índices.
Partes inválidas ou excesso retornam zero. A geometria é construída uma vez,
fora de draw. Destrua a malha com `five_mesh_destroy`.

Use o agrupamento quando a redução de chamadas compensar a memória adicional.
Instâncias idênticas podem compartilhar uma única malha com muito menos memória.
O agrupamento é explícito e não substitui a seleção de visibilidade do mundo.

Projetos preparados anteriormente podem declarar um custo antigo de memória
por malha. Reprocesse o manifesto do projeto com o preparador atualizado antes
de carregá-lo. O layout F5M1 não mudou. O custo agora considera 32 bytes por
vértice mais dois por índice, com o total arredondado para páginas de 4096.
