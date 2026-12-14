# Desempenho, testes e diagnóstico

[Índice do manual](README.md)

## Como definir um orçamento no Vita

Comece medindo uma cena representativa sem recursos opcionais. Habilite um
sistema por vez e compare o mesmo percurso, câmera, conteúdo e configuração
de hardware. Um teste com poucos triângulos mostra integração; não determina
o orçamento de um mundo grande.

| Recurso | Limite/memória atual | Como controlar o custo |
| --- | --- | --- |
| Malhas/texturas/materiais | 255 slots de cada tipo | Compartilhar recursos e descarregar os que não serão usados |
| Malhas indexadas | Colorido 16, superfície 32, skinning 52 bytes por vértice e mais 2 por índice | Reduzir índices/partes e usar LOD |
| Buffers de malha | Arredondados para 4096 bytes por alocação | Evitar milhares de malhas mínimas |
| Arenas transitórias | Duas de 2 MiB | Limitar geometria dinâmica e tratar falhas de capacidade |
| Arenas de uniforms | Duas de 512 KiB (`FIVE_UNIFORM_BYTES`), com reserva de índices sob demanda | Limitar submissões e paletas por frame |
| Streaming CPU | 32 blobs; orçamento escolhido entre 64 KiB e 128 MiB | Reter só o necessário e reservar margem para o restante da aplicação |
| Streaming de células | 32 células, até quatro promoções por update | Começar com uma promoção e histerese de distância |
| Áudio | 8 MiB de PCM, 32 clips, 16 vozes | Sons curtos, reuso e ganho balanceado |
| Luzes locais | Até quatro | Selecionar apenas as relevantes |
| Sombra | Cor RGBA8: size*size*4; depth/driver adicionais | Resolução, update_hz, caster budget e PCF |
| HDR | Cena RGBA16F, saída e cadeia de medição, com overhead de targets | Resolução interna e meter_hz |
| Água | Grid até 64x64 células, quatro ondas | Diminuir grid, ondas e cobertura transparente da tela |
| Debug | Pool de rede de 512 KiB, worker e snapshots | Habilitar só quando útil; coletar logs sem acumular indefinidamente |

### Núcleos

O Vita libera três núcleos para aplicações. A thread que apresenta os quadros
roda a lógica, o envio de desenhos e um terço do culling. O sistema de tarefas
(`five_jobs.h`) mantém dois workers fixos nos núcleos 1 e 2; o draw worker
envia a eles os outros dois terços do culling.
Streaming, áudio e telemetria ficam restritos aos núcleos 1 e 2, longe do
núcleo 0. Ao iniciar, `five_run` fixa a thread que apresenta os quadros no
núcleo 0: medições no Vita físico mostraram que, sem isso, ela rodava nos
núcleos 1 e 2, disputando tempo com os workers enquanto o núcleo 0 ficava
ocioso. O campo `main_pinned` da telemetria vale 1 quando a fixação foi
aceita pelo sistema. A telemetria mostra `cores_main`, `cores_jobs`, `cores_stream` e
`cores_audio`: máscaras de bits dos núcleos em que cada thread rodou desde a
amostra anterior (bit 0 = núcleo 0). O Vita3K não reproduz núcleos reais.

### Quarto núcleo (CapUnlocker)

Na inicialização, `five_run` tenta rodar uma thread de teste no núcleo 3,
normalmente reservado ao sistema. Ele só é considerado ativo se a thread
realmente rodar ali, o que exige o plugin de kernel CapUnlocker instalado no
console. Ativo, streaming, áudio e telemetria passam a usar o núcleo 3,
deixando os núcleos 1 e 2 só para as tarefas; sem o plugin, nada muda. O
núcleo 3 é compartilhado com o sistema operacional, por isso recebe apenas
trabalho que tolera atraso. O estado aparece em `five_runtime_info().core3`, no
campo `core3` da telemetria e no selo de debug. O Vita3K sempre informa
desativado.

### Avisos e entrega

A biblioteca e os exemplos compilam com `-Wall -Wextra`, sem avisos. Mantenha
assim: o `build.py` usa essas opções nos dois tipos de build.

`python -B tools/release.py --benchmark scale` (ou `--project arquivo`) roda
os testes ARM, confere os shaders, gera o build de release, valida o pacote,
pode rodar o smoke do Vita3K (`--smoke --exe ... --firmware ...`), move o VPK
para `dist/<nome>-<versão>.vpk` com um relatório `.json` ao lado e limpa os
temporários. Recusa árvore com mudanças não commitadas, salvo
`--allow-dirty`. Cada app mantém só a versão mais recente em `dist/`.

### Builds de release e debug

`python -B tools/build.py` gera o build de debug: selo de debug ligado por
padrão e símbolos de depuração (`-g`). `--release` gera o de release, com o
selo desligado por padrão. Os dois usam as mesmas otimizações. O campo `APP_VER` do VPK
usa `application.version` do projeto (padrão `00.01`) ou `00.02` nos exemplos
internos. A build confere esse valor em `sce_sys/param.sfo` dentro do pacote
e o registra em `app_version` no `build-report.json`. O campo `version` do
relatório e o campo `build` da telemetria identificam o commit, com sufixo
`-dirty` quando há alterações em arquivos rastreados. O tipo de compilação
aparece em `config` no relatório e em `release` na telemetria.

O selo fica no canto inferior direito, em letras pequenas sobre tudo: versão,
tipo de build e estado do núcleo 3 (o FPS fica na telemetria). O `build.py`
gera a imagem do selo no PC, com a fonte do Pillow, e o console a desenha como
uma única textura por quadro. Com o texto desenhado letra a letra pela fonte
do sistema, o selo custava cerca de 0,38 ms por quadro no Vita3K; agora o
custo não é mensurável. Builds fora do `build.py` usam a fonte do sistema. `five_debug_overlay(0)` o desliga e
`five_debug_overlay(1)` o liga, em qualquer tipo de build.
`five_runtime_info()` devolve versão, tipo de build, núcleo 3, fixação da
thread principal e estado do selo, para exibir em menus ou registrar.

### Memória expandida

Os pacotes gerados por `tools/build.py` pedem ao sistema o orçamento expandido
de memória da aplicação (`ATTRIBUTE2=12` no `param.sfo`). Use
`--standard-memory`, ou `"extended_memory": false` em `application` de um
projeto, para gerar sem ele. O `build-report.json` registra `extended_memory`.

Isso amplia a memória disponível para blocos do sistema (malhas, arenas,
texturas). O heap de `malloc` do newlib continua com o padrão do VitaSDK
(128 MiB); uma aplicação que precise de mais deve definir
`unsigned int _newlib_heap_size_user = ...;` no próprio código. A telemetria
mostra `free_user`, `free_cdram` e `free_phycont` em bytes, para conferir no
aparelho o orçamento efetivo. O Vita3K não reproduz esse orçamento.

Slots limitados não significam memória total pequena. Por exemplo, 255 texturas
grandes podem ultrapassar a memória disponível muito antes de preencher os
slots. mesh_bytes também não inclui texturas, alvos, heap da aplicação, áudio
nem todas as estruturas do driver.

A redução de overdraw é importante: ordenação opaca de perto para longe ajuda
o depth test; transparências continuam cobrando pixels mesmo com poucos
triângulos. Sombras e HDR acrescentam passes e esperas GPU. Recriar qualquer
target ou destruir malhas continuamente pode produzir picos, mesmo com FPS
médio aparentemente bom.

Como ponto de partida experimental, o sandbox usa sombra 256 a 15 Hz com
32 casters, HDR 480x272 a 15 Hz e grid de água 20x20. São parâmetros do exemplo,
não um perfil aprovado para todo jogo nem uma medição no aparelho físico.

## Telemetria HTTP

Em load, o aplicativo pode chamar:

```c
if (!five_debug_start(31338, "ux0:data/fiveengine")) {
    /* Registrar falha ou continuar sem debug, conforme a aplicação. */
}
```

A pasta pai precisa existir; o serviço tenta criar o diretório final, sem
criação recursiva. NULL ou string vazia no diretório desabilita o arquivo.
O serviço é opcional, usa rede própria e pode falhar se a integração da
aplicação já inicializou a pilha de outra forma. Verifique o retorno.

As rotas GET `/` e `/status` retornam o mesmo JSON. A porta é a escolhida
no start. No PC, usando o IP real do dispositivo:

```powershell
Invoke-RestMethod 'http://192.168.1.26:31338/status'
```

O IP acima é somente exemplo. A engine não fixa esse endereço, não configura
a rede do aparelho e não implementa descoberta automática. Há um snapshot
novo aproximadamente por segundo; consultas muito rápidas podem devolver
o mesmo sample. Logo após iniciar, o objeto pode ser `{}` até a primeira
publicação.

| Campos JSON | Interpretação |
| --- | --- |
| sample, time_us | Número da amostra e tempo do processo em microssegundos |
| fps | Frames apresentados por segundo na janela medida |
| update_ms | Tempo médio CPU do update/entrada, por frame |
| render_ms | Tempo CPU do trecho de render, incluindo esperas que ocorrem nele |
| draw_calls, triangles | Última cena principal; não total agregado de todos os passes |
| mesh_bytes, resource_errors | Memória de malhas residentes e contador de erros detectados |
| stream_budget, stream_used | Orçamento e buffers CPU reservados do cache |
| stream_pending, stream_errors | Blobs pendentes e leituras com falha |
| voices, audio_frames | Vozes ocupadas e frames de áudio produzidos |
| audio_dropped | Comandos/reproduções descartados por fila ou vozes |
| audio_underruns | Erros retornados pela saída de áudio; não detector físico de underrun |
| hdr_ready, hdr_errors, hdr_meter_updates | Recursos HDR abertos, erros e atualizações de medição |
| shadow_updates, shadow_draws | Atualizações do mapa e submissões de casters, acumuladas |
| skin_draws, water_draws | Submissões desses caminhos na cena principal, acumuladas |
| local_lights | Quantidade atual de luzes locais selecionadas |
| shadow_bytes | Apenas a memória de cor do mapa atual |
| feature_errors | Erros detectados nos recursos de renderização opcionais |
| projects, scenes, scenes_loading, scenes_ready | Contextos vivos e estados das cenas |
| content_mesh_bytes, content_texture_bytes, content_audio_bytes | Assets residentes e compartilhados dos projetos |
| content_errors, content_last_error | Erros acumulados e último código; também contam falhas deliberadas no teste de corrupção |

render_ms não é cronômetro exclusivo da GPU. Os contadores não informam
utilização por núcleo, porcentagem de VRAM, heap livre total ou velocidade
real de armazenamento. Não converta CPU ociosa ou FPS em uma estimativa dessas
porcentagens. Compare deltas de contadores acumulados entre amostras.

`telemetry.jsonl` recebe um JSON por linha, em modo append. O worker faz a
gravação; o loop principal entrega snapshots sem esperar pelo lock se estiver
ocupado. Não existe rotação automática. A aplicação ou o fluxo de coleta deve
limitar/acumular os logs de forma consciente.

Esse servidor é de leitura: não instala pacotes, não transfere bancos, não
envia botões nem executa comandos remotos. A bridge do emulador usada pelo
teste é outra ferramenta; não confunda essa capacidade com a API HTTP da
FiveEngine. O serviço também não implementa autenticação/TLS ou comunicação
garantida com o aparelho suspenso.

## O que os testes comprovam

| Verificação | Evidência produzida | O que não comprova |
| --- | --- | --- |
| `python -B tools/check.py` | Código ARM executado e invariantes CPU/GPU simuladas | Tempo real da GPU ou gameplay no aparelho |
| `python -B tools/build_shaders.py --check` | Consistência de hashes fonte/programa | Aparência correta de toda cena |
| `python -B tools/build.py` | Biblioteca e pacote ARM, integridade e conteúdo esperado do VPK | Instalação/execução física |
| `tools/smoke_vita3k.py` | Execução, HTTP, capturas e transições no emulador | Desempenho equivalente ao hardware |
| Validação no Vita físico | Ainda pendente no registro atual | Não deve ser presumida a partir dos itens acima |

O smoke congela a cena e usa LDR nas comparações para evitar que adaptação de
exposição e movimento confundam a análise. Compara sombra ligada/desligada,
luzes locais, fase da água, dia/noite e skinning GPU/CPU, incluindo o osso 63.
Também confere reativação de HDR e unload/reload de streaming. A tolerância
GPU/CPU é do teste, não uma garantia universal de igualdade em todos os assets.

Consulte [VALIDATION.md](VALIDATION.md) para o registro executado. Evidência
local permanece em build/smoke-report.json, smoke-process.log e capturas
validation-*.png. O build-report mantém o hash do pacote temporário mesmo
depois de ele ser removido e registra temporary_package_removed.

## Diagnóstico por sintoma

| Sintoma | Conferir primeiro |
| --- | --- |
| Build não encontra vita2d.h | VITASDK aponta à raiz correta e libvita2d está instalada |
| Hash de shader falha | Fonte alterado sem regenerar GXP/manifest; compilador compatível disponível |
| Malha não aparece | Handle/retorno, tipo de draw, matriz, bounds, culling e tint/alpha |
| Textura não libera | Materiais ainda retêm a textura; ordem de destruição |
| request retorna zero | Serviço iniciado, nome/range válidos, budget, slots e retenções |
| stream_used não cai após release | Cache pode conservar blocos sem retenção até expulsão |
| Célula não carrega | Bytes/offset exatos, estado FAILED, distância, material e orçamento GPU |
| Célula alterna carga/descarga | Diferença insuficiente entre load_distance e unload_distance |
| Sombra não aparece | Mundo anexado, caster válido/opaco, bounds, luz dentro da projeção, orçamento |
| Sombra serrilhada ou acne | Área da projeção, resolução, PCF e bias coerentes com a escala |
| Skinning deformado | Layout 3x4, paleta final/inverse bind, soma dos pesos e índices abaixo de bones |
| Água não anima | wave_count/amplitude, tipo da malha, tempo atualizado e draw habilitado |
| Som não toca | Serviço, 48 kHz/PCM16, retorno do play, vozes, áudio silenciado no perfil |
| HTTP indisponível | Retorno de start, IP/porta/rede, processo ativo e inicialização da pilha |
| HTTP repete o mesmo JSON | Verificar sample; publicação é aproximadamente uma vez por segundo |
| Memória cresce na aplicação | Recursos próprios, retenções de blobs, alvos e buffers temporários |
| Queda ao habilitar HDR/sombras | Custo de pixels/passes/esperas; reduzir um parâmetro por comparação |

## Preservação e manutenção

O HTTP também publica logic_actors, logic_behaviors, logic_timers,
logic_events_queued, logic_events_delivered, logic_events_dropped,
logic_callbacks, logic_init_failures e scene_colliders, agregados das cenas
vivas. Esses totais diminuem no unload. Um crescimento em drops indica fila
cheia; init_failures indica falha de construtor. five_logic_stats oferece ainda
fixed_steps/fixed_skipped, events_discarded e invalid_calls por contexto.
Pools são reservados na criação; o tick não faz alocações internas, mas o custo
dos callbacks da aplicação continua sob responsabilidade de seu autor.
Resultados desta etapa: [Validação da lógica](VALIDACAO-LOGICA.md).

Documente para cada experimento: código/configuração, conteúdo usado, aparelho
ou emulador, procedimento, métricas e resultado. Preserve evidência necessária,
mas não guarde cópias de bancos completos e várias builds descartáveis.

Antes de limpar, encerre o processo de teste. Use clean_validation.py somente
para seus artefatos conhecidos: ele valida o diretório e remove os vínculos
de firmware sem apagar seus destinos. A pasta de material privado, código,
documentação, biblioteca e evidência são preservados. Não transforme limpeza
de testes em exclusão de trabalho de outra tarefa.

Mudanças de API devem atualizar headers, referência, exemplos e testes que
exercitem comportamento real. Para novas funcionalidades, descreva também
propriedade, limite, sincronização, caminho de falha e custo esperado. A licença
do núcleo e a revisão de dependências continuam registradas separadamente;
compilar e validar não autoriza publicação automática.

## Medição procedural pelo MCP nativo

O aplicativo de medição usa FiveConfig.fps = 0. A espera por vblank fica
desligada, mas a apresentação do host e as notificações de conclusão da GPU
continuam valendo. Execute uma modalidade por vez com a porta 31338 livre.
Mantenha o mesmo executável e o mesmo firmware nas três rodadas. Substitua
indexed por batched e por triple nas duas primeiras linhas a cada rodada.
O terceiro modo habilita uma arena extra apenas para a medição.

O benchmark usa `--present immediate` por padrão e verifica o modo Vulkan
no log do processo. As sessões normais continuam com a apresentação padrão.
Uma versão antiga da ponte pode aceitar comandos e ignorar o pedido de
apresentação imediata. Nesse caso o teste recusa a medição desbloqueada.

Quando houver uma build Ninja Release confiável com o suporte já compilado
em renderer.lib e um executável desatualizado, abra o terminal de desenvolvedor
MSVC x64. Defina $ninjaBuild como a pasta que contém build.ninja e $firmware
como a pasta com os diretórios de firmware. Execute uma vez antes das rodadas.

```powershell
python -B tools/link_mcp.py $ninjaBuild
$exe = "build/mcp-probe/Vita3K.exe"
```

O auxiliar usa os objetos e as bibliotecas existentes. Gera um executável de
teste na pasta build, sem executar as etapas de instalação do projeto externo.
Exige permissão para criar vínculos de diretório. Se o executável já suportar
Immediate, basta indicar seu caminho em $exe.

```powershell
python -B tools/build.py --benchmark indexed
python -B tools/smoke_vita3k.py --benchmark indexed --exe $exe --firmware $firmware
python -B tools/clean_validation.py
```

Para isolar a sincronização, use o mesmo executável e o mesmo pacote nos
dois modos, antes de limpar o pacote. Exemplo para blocos agrupados.

```powershell
python -B tools/build.py --benchmark batched
python -B tools/smoke_vita3k.py --benchmark batched --exe $exe --firmware $firmware --present default
python -B tools/smoke_vita3k.py --benchmark batched --exe $exe --firmware $firmware --present immediate
python -B tools/benchmark_report.py --sync batched
python -B tools/clean_validation.py
```

O comparativo em `build/benchmark-sync-batched.json` verifica os hashes dos
dois binários, modo efetivo, contagem de esperas por quadro, chamadas,
triângulos, erros e imagens. Uma espera registrada significa uma reutilização
de arena protegida. Não é um contador de imagens exibidas fisicamente.

### Escala do mundo

O exemplo procedural `examples/scale.c` mede o mesmo giro de câmera com 256,
512 e 1000 objetos, cada um nos modos `FIVE_ORDER_DISTANCE` e
`FIVE_ORDER_STATE`, com malhas individuais, instâncias agrupadas e um draw
instanciado por objeto (estresse do caminho de skinning), sempre com o draw
worker: 18 fases de 5 s, mais duas fases com 1000 objetos e mipmaps
desligados (individual e instâncias), 20 ao todo,
com 0,5 s de aquecimento. Cerca de um quarto dos objetos fica visível e 10%
são transparentes. Não usa conteúdo externo.

```powershell
python -B tools/build.py --benchmark scale
python -B tools/smoke_vita3k.py --benchmark scale --exe $exe --firmware $firmware
python -B tools/clean_validation.py
```

O app grava uma linha por fase em `ux0:data/fiveengine/scale.jsonl`. O smoke
valida as 20 fases, a ausência de erros e o mesmo conjunto visível entre modos,
e grava `build/benchmark-scale-immediate.json` e
`build/benchmark-scale-summary.md`. Colunas: preparo na thread principal
(`prep_us`; com worker, só o início do job), espera pelo worker (`wait_us`),
submissão dos desenhos (`submit_us`), tempo de quadro, objetos visíveis, draw
calls efetivos e trocas consecutivas de material na lista enviada. Resultados do
emulador não substituem medição no Vita físico, principalmente para o custo de
troca de estado na GPU.
Depois da última rodada, quando tiver usado o auxiliar, execute
`python -B tools/link_mcp.py $ninjaBuild --clean` com o emulador fechado.

Para comparar indexado e agrupado em Immediate, execute
`python -B tools/benchmark_report.py`. O relatório
em `build/benchmark-summary-immediate.json` contém as medianas de cinco janelas de
um segundo por carga e a comparação RGB de uma captura por carga. Se presente,
`benchmark-baseline.json` entra apenas com `--present legacy` e representa o executável histórico anterior à mudança.
O relatório rejeita modos de apresentação divergentes e falhas de cobertura
nas versões otimizadas. A cena plana com câmera fixa usa uma textura
e um material. Ela mede submissão com visibilidade total, sem streaming, HDR,
sombras ou animação. Não extrapole o FPS para uma cidade ou para hardware real.

| Campo | Interpretação |
|---|---|
| fence_ms | Aquisição do slot, espera pela GPU e coleta de recursos adiados |
| submit_ms | Tempo da thread de renderização após obter o slot, incluindo esperas internas dos passes |
| swap_ms | Apresentação e eventual espera vertical |
| worst_ms | Maior duração observada na janela, incluindo a apresentação |
| material_hits, matrix_hits | Reutilizações no último quadro, incluindo o passe de sombras |
| uniform_peak, uniform_overflows | Pico em bytes por arena e falhas acumuladas |
| retired, reclaimed, forced | Recursos adiados, recuperados e drenagens por fila cheia |
| mesh_bytes | Malhas com handle ativo, excluindo alocações aguardando a GPU |

O campo render_ms inclui fence_ms e submit_ms. Os valores não medem tempo
exclusivo de execução na GPU. A soma das medianas pode divergir da mediana
do tempo total.

## Perfil sob demanda (Vita)

Desligado por padrão. Numa build debug, crie um arquivo vazio `five-profile.flag` no `data_root` e reinicie o app para gravar 30 segundos em `profile.jsonl`, na mesma pasta. Retire o marcador para desativar na próxima abertura. Para controle pelo app, use `#include "five_profile.h"` e `five_profile_start(30000)` no carregamento ou no update; `five_profile_stop()` interrompe (mantém as janelas completas), e `five_profile_latest(&sample)` lê a última janela. O servidor de diagnóstico, se ligado pelo app, também expõe o último perfil em `/status`. Não há comando remoto novo nem alteração de clocks.

A cada janela completa, a thread principal coloca uma cópia da amostra numa
fila de 128 entradas. Uma thread independente do servidor HTTP formata o JSON
e grava `profile.jsonl`. A última janela pode aparecer em memória antes de
chegar ao arquivo. `five_profile_stop()` permite que a fila continue escoando.
Ao encerrar a aplicação normalmente, a engine aguarda as gravações pendentes.
Se a fila lotar, a nova janela fica fora do arquivo. Consulte
`five_profile_log_errors()` para contar descartes e falhas de gravação desde
o início da execução. Use uma raiz gravável para persistir o perfil.

Cada janela inclui timestamps monotônicos do kernel, PID, quadros concluídos pelo loop, média/p95 aproximado por faixas de 1 ms (limite superior) e máximo do frame, update, espera por slots, submissão, espera do pós-processamento (já incluída na submissão), apresentação, intervalo entre quadros, picos de draws/triângulos/malhas, erros e memória livre por tipo. Os tempos de estágio são tempo de parede na CPU, não tempo agendado de CPU nem execução da GPU. A memória livre reporta somente o que a API do sistema devolve ao app, não a RAM física total do console.

`cpu_busy_pct` calcula a ocupação do sistema por núcleo a partir dos deltas dos contadores de ociosidade de `sceKernelGetSystemInfo`. O campo `cpu_valid_mask` indica quais elementos são válidos; erros, núcleo sem leitura, contador congelado ou janela inconsistente produzem `null`. O Vita3K da validação não fornece esses contadores. Frequência, porcentagem ocupada e tempo de espera são grandezas diferentes.

`gpu_busy_pct` fica `null` dentro do jogo. O SDK público não fornece aqui os contadores de ocupação do SGX. Para medir no console, capture um `.rzlv` com o [gravador Razor](https://github.com/Grarak/psp2-tooling/tree/main/razor) em uma build de laboratório do mesmo app e salve o log da sessão. O relatório offline usa o decodificador local revisado para cruzar as janelas pelo relógio do kernel e PID. Soma a união de atividade TA e 3D, sem duplicar sobreposição, e não extrapola para trechos sem cobertura. A atividade PA é do sistema inteiro, não exclusivamente do PID do jogo. O método não incorpora o gravador externo à biblioteca nem instala módulos.

```powershell
python -B tools/profile_report.py build/exemplo-profile.jsonl --output build/relatorio.json
python -B tools/profile_report.py build/exemplo-profile.jsonl --razor build/captura.rzlv --razor-decoder C:/Ferramentas/psp2-tooling/razor/rzlv.py --same-device-boot --output build/relatorio-hardware.json
```

Opcionalmente, acrescente `--agent build/agent.jsonl` (saída de `performance watch --seconds 30` do `vita-agent-use`) e `--same-device-boot`. O relatório preserva o escopo do agente: CPU do sistema e submissões ao framebuffer, sem rebatizar esse número como FPS da GPU. `--same-device-boot` só deve ser usado se todos os arquivos vierem do mesmo aparelho, sem reinício entre as capturas. Para encontrar gargalos compare o mesmo trecho, resolução, clocks e estado de carregamento; capture imagens separadamente das janelas de medição.

No PC, `python -B -m unittest discover -s tools -p test_profile_report.py` testa o cruzamento (fixtures sintéticas). `tools/test_profile_vita3k.py` verifica a coleta no emulador antes e depois do FXAA. Só o console confirma a disponibilidade das leituras físicas na combinação real de firmware e ferramentas.

## Teste de hardware com a cidade procedural

Execute `python -B tools/build.py --hardware-debug`. O pacote independente
`build/FiveEngine-Debug.vpk` usa o ID `FIVE09001`, contém a cidade e roda
sem limite de FPS configurado pela aplicação. Não requer dados externos,
rede nem alteração de clocks. O módulo Razor é opcional.

A versão 00.03 usa o empacotador do VitaSDK com as imagens PNG indexadas
de 8 bits e o template em `examples/hardware/sce_sys`. A build verifica
a ordem, a compressão, os nomes e as dimensões antes de substituir o VPK.
Se estiver testando outra versão, confira o tamanho e o SHA-256 do pacote
em `build/hardware-debug-report.json` antes de transferir.

Ao abrir, o percurso automático inicia uma coleta de 120 segundos. O painel
mostra REC e a janela atual. Aguarde END e use SELECT para repetir ou START
para encerrar o app e concluir a escrita. O arquivo
`ux0:data/fiveengine/profile.jsonl` recebe uma linha por janela completa.
As sessões são acrescentadas ao arquivo. Separe-as por `session_us` e PID.

- CPU 0–3 mostra a ocupação do sistema por núcleo. O quarto item de
  `cpu_busy_pct` corresponde à CPU3. O selo inferior mostra se o teste de
  execução na CPU3 passou. C3 used indica execução observada no núcleo por
  streaming ou gravação na janela, sem atribuir ao app a carga do sistema.
  O bit 3 de `cores_stream` e `cores_writer` identifica cada origem.
- GPU mostra a atividade dos quadros fornecidos pelo Razor e o clock em MHz.
  `razor_frame_busy_pct` usa a soma das durações de atividade dividida pela
  soma das durações dos quadros válidos. Confira `razor_frames` e
  `razor_result`. O campo `gpu_busy_pct` continua reservado à análise externa.
  Leituras indisponíveis aparecem como -- ou null.
- Free RAM/CDRAM mostra memória disponível ao app em MiB. O log contém
  também memória física contígua livre em bytes, FPS do loop, tempos de
  quadro, draws, triângulos, erros de recursos e de gravação.
- No Vita3K use módulos automáticos e a fonte PGF do firmware. A implementação
  parcial de PGF em modo HLE falhou na renderização do painel durante o teste.
