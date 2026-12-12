# Desempenho, testes e diagnóstico

[Índice do manual](README.md)

## Como definir um orçamento no Vita

Comece medindo uma cena representativa sem recursos opcionais. Habilite um
sistema por vez e compare o mesmo percurso, câmera, conteúdo e configuração
de hardware. Um teste com poucos triângulos mostra integração; não determina
o orçamento de um mundo grande.

| Recurso | Limite/memória atual | Como controlar o custo |
| --- | --- | --- |
| Malhas/texturas/materiais | 64 slots de cada tipo | Compartilhar recursos e descarregar os que não serão usados |
| Vértices expandidos | Colorido 16, superfície 32, skinning 52 bytes por índice submetido | Reduzir índices/partes e usar LOD |
| Buffers de malha | Arredondados para 4096 bytes por alocação | Evitar milhares de malhas mínimas |
| Arenas transitórias | Duas de 2 MiB | Limitar geometria dinâmica e tratar falhas de capacidade |
| Arenas de uniforms | Duas de 256 KiB, com reserva interna de índices | Limitar submissões e paletas por frame |
| Streaming CPU | 32 blobs; orçamento escolhido entre 64 KiB e 128 MiB | Reter só o necessário e reservar margem para o restante da aplicação |
| Streaming de células | 32 células, até quatro promoções por update | Começar com uma promoção e histerese de distância |
| Áudio | 8 MiB de PCM, 32 clips, 16 vozes | Sons curtos, reuso e ganho balanceado |
| Luzes locais | Até quatro | Selecionar apenas as relevantes |
| Sombra | Cor RGBA8: size*size*4; depth/driver adicionais | Resolução, update_hz, caster budget e PCF |
| HDR | Cena RGBA16F, saída e cadeia de medição, com overhead de targets | Resolução interna e meter_hz |
| Água | Grid até 64x64 células, quatro ondas | Diminuir grid, ondas e cobertura transparente da tela |
| Debug | Pool de rede de 512 KiB, worker e snapshots | Habilitar só quando útil; coletar logs sem acumular indefinidamente |

Slots limitados não significam memória total pequena. Por exemplo, 64 texturas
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
