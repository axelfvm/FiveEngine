# Validação de projetos e cenas por arquivos

O pipeline e o runtime foram verificados com a aplicação
`examples/file_game/project.json`. O teste usa assets próprios mínimos e um
perfil isolado do Vita3K; não utiliza bancos de conteúdo externos.

## Verificações executadas

| Camada | Resultado |
| --- | --- |
| Cooker no PC | 11 testes passaram: determinismo/incremental, dependências, IDs/aliases, OBJ multimaterial, prefabs, budgets, caminhos e entradas inválidas |
| ARM CPU existente | Testes de matemática, arenas/fences, simulação, render helpers e áudio passaram |
| ARM de projetos | Formatos/CRC, referências, hierarquia/colisores, compartilhamento, cancelamento, rollback, orçamento e alocações balanceadas passaram |
| Build de projeto | Biblioteca e pacote temporário compilados com entrada/metadados/conteúdo do arquivo de projeto |
| Vita3K de projetos | Carga real, troca, cancelamento, falha de integridade, fechamento/reabertura e trocas repetidas passaram |
| Regressão do sandbox anterior | HDR, sombra, GPU skinning, luzes, água e streaming existentes passaram, incluindo comparação GPU/CPU |

## Memória observada no exemplo

| Estado | Malhas gerenciadas | Textura gerenciada | PCM gerenciado |
| --- | ---: | ---: | ---: |
| Cena pronta | 8192 bytes | 4096 bytes | 9600 bytes |
| Depois da troca para outra cena usando os mesmos assets | 8192 | 4096 | 9600 |
| Depois de fechar cenas e projeto | 0 | 0 | 0 |
| Depois de reabrir e repetir trocas | 8192 | 4096 | 9600 |

Esses números são dos assets gerenciados, não do uso total de RAM/VRAM.
Metadados CPU, shaders, buffers internos e overhead do driver são adicionais.
Uma única voz em loop permaneceu ativa depois das trocas; fechar o projeto
liberou os recursos e encerrou os serviços que ele próprio havia iniciado.

O teste corrompe deliberadamente a cópia de uma cena ainda não carregada no
perfil temporário. Houve exatamente um erro de streaming e um de conteúdo,
com código IO=3, e a cena anterior continuou pronta com seus recursos intactos.
Isso é o resultado esperado desse caso de teste, não falha incidental ignorada.
Os contadores de erro de recursos gráficos e de saída de áudio ficaram zerados.

As imagens das duas cenas apresentaram diferença visual clara, confirmando a
mudança de ambiente carregado por arquivo. A referência do skinning CPU/GPU
do sandbox anterior continuou com erro médio de imagem zero na comparação.

## Evidência local e alcance

Os relatórios locais preservados são `build/project-smoke-report.json`,
`build/project-smoke-process.log`, `build/project-validation-frame.png` e
`build/content-report.json`. A regressão anterior mantém seus próprios arquivos
`build/smoke-report.json` e `build/validation-*.png`. A limpeza remove pacotes,
objetos, metadados cozinhados de teste e perfis temporários.

Esses resultados comprovam integração e os casos exercitados. Não estabelecem
FPS, picos de decode/upload, estabilidade longa ou orçamento de cenas grandes
no Vita físico. Essa medição continua pendente; nenhuma configuração de clock
foi alterada para produzir os resultados.
