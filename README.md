# FiveEngine

Engine de jogos em C com foco no PlayStation Vita e API independente do conteudo.

**[Manual completo em português](docs/README.md)** — início, arquitetura,
sistemas, renderização, referência de API e diagnóstico.

[Leitura de catálogos externos](docs/catalogo.md) e inspeção de componentes em ARM.

Inclui cena 3D, streaming assincrono com orcamentos, materiais texturizados e
iluminados, audio PCM/WAV, HDR configuravel, animacao CPU, colisao, navegacao,
simulacao de particulas e telemetria HTTP. Sombras direcionais, luzes locais,
GPU skinning, agua e clima sao opcionais e tem limites configuraveis.
O exemplo usa uma malha propria,
importada de OBJ, e nao exige instalacao externa de conteudo.

Biblioteca ARM e VPK compilaveis. Testes ARM e integracao no Vita3K verificados.
Desempenho no Vita fisico ainda precisa ser medido. Consulte os contratos,
capacidades e sistemas ainda pendentes em [arquitetura](docs/ARCHITECTURE.md).

## Compilar

Requer Python 3 e VitaSDK com libvita2d, libpng16, libjpeg e zlib. Defina
VITASDK; no Windows, o builder tambem reconhece ../Tools/vitasdk.

```powershell
python -B tools/build.py
```

Use `--release` para o build de release; sem a opcao, o build e de debug,
com selo de versao no canto da tela. Saidas: `build/libfive.a` e o pacote
temporario `build/sandbox.vpk`.
Title ID padrao: FIVEN0001. O pacote inclui executavel, metadados, avisos de
licenca e conteudo do exemplo selecionado; remova-o depois dos testes.
Shaders compilados sao verificados por hash; regeneracao exige compilador
externo compativel, conforme documentado na arquitetura.

Para uma aplicação com projeto, cenas, prefabs e assets por arquivos:

```powershell
python -B tools/build.py --project examples/file_game/project.json
```

Veja o [guia de projetos e pipeline](docs/PROJETOS-CENAS.md).

As cenas também descrevem comportamentos registrados em C, com entidades
lógicas hierárquicas, eventos e temporizadores. O processamento usa pools e
fila com capacidades fixas, sem alocação interna durante o tick. Veja
[entidades e comportamentos](docs/ENTIDADES-COMPORTAMENTOS.md) e o exemplo
[file_game](examples/file_game/main.c), incluindo eventos que ativam/desativam
renderização e colisores dos nós.

## Aplicacoes e exemplo

Inclua `five.h` e `five_systems.h`; implemente load/update/draw/unload em
FiveApplication. Cada aplicacao escolhe diretorio de dados, FPS, deadzone,
orcamentos e recursos opcionais. Veja [sandbox](examples/sandbox.c).

- Analogico esquerdo: altera a rotacao.
- X: reproduz um tom curto.
- Triangulo: desliga/recria o HDR.
- Circulo segurado: afasta o observador do streaming; ao soltar, recarrega a celula.
- START: encerra o exemplo.
- Toques na tela e no painel traseiro aparecem como quadrados (branco e
  laranja), maiores com mais força.

SQUARE alterna os novos recursos; L alterna dia/noite. Os demais comandos de
diagnostico e os limites estao em [renderizacao](docs/RENDERING.md).

O exemplo serve telemetria em `http://IP_DO_DISPOSITIVO:31338/status` e grava
`ux0:data/fiveengine/telemetry.jsonl`. O servico e opcional na biblioteca.

## Testes

```powershell
python -m pip install unicorn PyYAML Pillow
python -B tools/check.py
python -B tools/smoke_vita3k.py --help
python -B tools/clean_validation.py
```

Os testes ARM executam funcoes reais e simulam notificacoes GPU atrasadas.
O smoke usa Vita3K com bridge nativa e firmware fornecido pelo usuario, criando
perfil isolado em build/. Verifica HTTP, HDR, audio e ciclo de streaming.
Depois de encerrar o emulador, a limpeza remove o pacote temporario e caches,
preservando a biblioteca, os relatorios e uma captura de validacao.

## Licenca

O nucleo da FiveEngine usa a [licenca MIT](LICENSE): permite copiar, modificar,
redistribuir e usar comercialmente, preservando os avisos de autoria e licenca.
Autoria: Axel Foley e colaboradores da FiveEngine.
Veja [como preservar os creditos](docs/LICENCA.md) e os termos independentes
das dependencias em [THIRD_PARTY.md](THIRD_PARTY.md).
