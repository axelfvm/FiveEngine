# Regiões urbanas

A API em `five_city.h` carrega regiões agrupadas de uma grade XZ. Cada página
reúne piso, construções, mobiliário e vegetação estática em uma malha opaca
por nível. O atlas usa regiões de UV com margem interna. A geometria é
agrupada na preparação do conteúdo. Não há uma entidade por janela ou árvore.

## Execução

1. Crie um FiveWorld e inicie five_stream_start. Reserve FiveCity no heap ou em
   armazenamento estático. Preserve o mundo e o nome do arquivo até o fim.
2. Passe os limites de memória e as distâncias em FiveCityDesc para
   five_city_init. O retorno zero indica configuração inválida. Reserve até 49
   entidades e espaço para a malha de substituição, além dos demais recursos.
3. Chame five_city_update antes do desenho na thread principal. A posição
   controla a janela circular 7 × 7. O índice da página é linha × colunas +
   coluna. O diretório fica no arquivo. Apenas os registros necessários
   são consultados e o cache de leitura é limitado pelo serviço de streaming.
4. Espere as páginas de partida antes de iniciar a simulação. Na demonstração,
   a câmera só começa o percurso após as 49 páginas estarem prontas.
   Em teletransportes, aguarde a cobertura do novo destino. Uma página sem
   malha inicial ainda não aparece. Uma troca de detalhe mantém a anterior
   até o sucesso da substituição.
5. Use five_city_step para movimentar corpos e five_world_draw para desenhar.
   Encerre com five_city_shutdown antes do mundo e do serviço de leitura.

O agendador ordena pela distância horizontal até a borda das páginas.
A margem de saída reduz alternâncias perto dos limites de HD e LOD.
Há até quatro leituras pendentes e um envio de malha ou atlas por atualização.
A página mantém uma referência ao atlas identificado por arquivo, faixa,
CRC e dimensão. Quando a última referência sai, o material e a textura
são liberados respeitando a conclusão da GPU. Há até 12 atlas simultâneos.

O limite de upload é em bytes. O custo de malhas e texturas inclui
arredondamento a páginas de 4096 bytes. A memória ainda em uso pela GPU,
o catálogo ativo, as colisões, as arenas e o cache de leitura são separados.
Confira five_city_stats e o campo city de /status. O contador blocked registra
impedimentos por orçamento. Se faltar memória para a primeira malha,
o aplicativo precisa ajustar os recursos ou a região. Entradas com CRC
inválido ficam isoladas até o recarregamento. O nível anterior sobrevive
a uma falha de refinamento.

## Formato F5C1

O início do arquivo contém uma entrada little-endian de 96 bytes por página.
A aplicação informa dimensões, origem e tamanho da grade. Uma faixa tem
três u32 com posição absoluta, tamanho e CRC32 dos bytes.

| Posição | Dados |
| --- | --- |
| 0 | Identificador F5C1 e índice u32 |
| 8 | Três faixas de malha F5M1 em ordem HD, LOD, SLOD |
| 44 | Faixa RGBA8 do atlas quadrado |
| 56 | Faixa de até 128 caixas locais, seis f32 por caixa em ordem min.xyz e max.xyz |
| 68 | Lado do atlas, número de prédios, objetos e árvores, quatro u32 |
| 84 | Piso e altura máxima em dois f32 |
| 92 | CRC32 dos primeiros 92 bytes |

O piso procedural tem uma borda rebaixada de 12,5 cm para cada lado da
junção, com margem correspondente no volume de visibilidade. A superfície
de colisão mantém os limites originais.

## Colisão

O ponto de posição fica nos pés. A varredura por eixo usa o raio horizontal
e a altura do corpo contra sólidos alinhados aos eixos. Ela testa as páginas
atravessadas, inclusive ao cruzar uma divisa. Uma região ainda sem colisão
impede o passo e preserva o corpo. Comece fora dos sólidos. O sistema distingue
o piso inferior, a face de baixo da ponte e o tabuleiro superior. Paredes
inclinadas, rampas arbitrárias e colisões dinâmicas não fazem parte desse
formato. Para o relevo contínuo há também a API independente de [terreno](TERRENO.md).

## Ensaio no Vita3K

Use os caminhos da ponte Immediate e do firmware de [Operação](OPERACAO.md).

```powershell
python -B tools/build.py --benchmark city
python -B tools/smoke_vita3k.py --benchmark city --exe $exe --firmware $firmware
python -B tools/city_report.py
python -B tools/clean_validation.py
```

O ensaio usa 64 × 64 regiões de 400 m, doze modelos de quadra e quatro atlas.
A vista varia até 2 km de largura. A rota percorre a rua a 100 m/s, inverte
o sentido e volta. Em cada atualização há um passo de rua e quatro sondagens
de colisão independentes no bloco atual. Os contadores de contato incluem
essas sondagens. Os totais de objetos são dos descritores residentes, não
a quantidade de objetos individuais visíveis. O teste verifica cinco imagens,
contagens, limites de memória e transições. O relatório fica em
`build/city-summary.json`. O ensaio não mede uma cidade com recursos únicos
em cada página, simulação de tráfego, iluminação HDR ou hardware físico.
