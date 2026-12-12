# Manual da FiveEngine

A FiveEngine é uma biblioteca em C voltada inicialmente ao PlayStation Vita.
Ela fornece infraestrutura de execução, recursos, renderização e simulação.
A aplicação define seu conteúdo, regras, personagens, interface e progressão.
Este manual descreve o código atual; recursos planejados não são apresentados
como disponíveis.

## Por onde começar

| Objetivo | Documento |
| --- | --- |
| Preparar o ambiente, compilar e escrever a primeira aplicação | [Guia de início](GUIA-INICIO.md) |
| Entender o ciclo de execução, threads e propriedade dos recursos | [Arquitetura](ARQUITETURA.md) |
| Trabalhar com arquivos, streaming, áudio, cena e simulação | [Recursos e sistemas](SISTEMAS.md) |
| Transmitir terreno em blocos, alternar detalhe e consultar o chão | [Terreno](TERRENO.md) |
| Carregar regiões urbanas, compartilhar atlas e resolver colisões sobrepostas | [Cidade](CIDADE.md) |
| Carregar projetos/cenas, instanciar prefabs e preparar dependências | [Projetos e pipeline de assets](PROJETOS-CENAS.md) |
| Criar entidades lógicas, comportamentos C, eventos e temporizadores | [Entidades e comportamentos](ENTIDADES-COMPORTAMENTOS.md) |
| Configurar materiais, sombras, luzes, GPU skinning, água, clima e HDR | [Guia de renderização](RENDERIZACAO.md) |
| Consultar todas as funções públicas e seus contratos | [Referência da API](API.md) |
| Investigar erros, medir custos e executar os testes | [Desempenho e diagnóstico](OPERACAO.md) |
| Entender a licença e preservar autoria nas redistribuições | [Licença e créditos](LICENCA.md) |

Uma sequência útil de aprendizado é: compilar o sandbox, compreender
load/update/draw/unload, carregar uma malha, desenhá-la com material e somente
depois habilitar streaming, sombras e HDR. Isso permite associar cada custo ao
sistema que o introduziu.

## Estado atual

| Área | Implementado | Limites importantes |
| --- | --- | --- |
| Aplicação | Callbacks, entrada, controle de saída, temporização | Um backend Vita; sem editor visual |
| Geometria e materiais | Malhas coloridas/texturizadas, PNG, transparência, iluminação | Sem normal/specular maps |
| Cena e streaming | Projetos/cenas por arquivos, prefabs, hierarquia, cache e células | Pipeline estático OBJ/PNG/WAV; particionamento espacial explícito |
| Lógica | Entidades com handles, componentes C, eventos e timers; vínculos por arquivos | Capacidades fixas; sem VM de scripts ou consultas por arquétipo |
| Áudio | PCM/WAV, vozes, pan, ganho e repetição | 48 kHz; sem música comprimida em streaming |
| Renderização opcional | Sombra direcional, luzes locais, GPU skinning, água e HDR | Custos e capacidades configuráveis |
| Clima | Curvas de horário, transições, luz, neblina e exposição | Chuva/vento/temperatura são parâmetros; sem precipitação desenhada |
| Simulação | Personagem contra caixas, partículas, navegação e animação amostrada | Sem física geral de corpos rígidos e veículos |
| Diagnóstico | HTTP de leitura, JSONL e contadores internos | Sem deploy, controle remoto ou porcentagens de CPU/VRAM |

Biblioteca e sandbox foram compilados para ARM. Há testes do código CPU e
validação de integração no Vita3K, incluindo comparação visual GPU/CPU.
Desempenho no Vita físico, cenas grandes e sessões prolongadas continuam
pendentes de medição. Uma captura no emulador não representa esse resultado.

## Fontes de referência

Os contratos públicos estão em [five.h](../include/five.h) e
[five_systems.h](../include/five_systems.h). O exemplo integrado está em
[sandbox.c](../examples/sandbox.c). O builder atual é
[build.py](../tools/build.py).

Também permanecem disponíveis as notas técnicas em inglês:
[ARCHITECTURE.md](ARCHITECTURE.md), [RENDERING.md](RENDERING.md) e o registro
de validação [VALIDATION.md](VALIDATION.md). Dependências e situação da licença
estão em [THIRD_PARTY.md](../THIRD_PARTY.md).

O código é a referência final quando a documentação e a implementação
divergirem. Ao mudar uma assinatura, formato ou limite, atualize a página do
sistema, a API e os exemplos correspondentes.
