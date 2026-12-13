# Guia de início

[Índice do manual](README.md)

## Ambiente necessário

A compilação atual usa Python 3, VitaSDK e bibliotecas instaladas nesse SDK.
São necessárias libvita2d, libpng16, libjpeg, zlib e os stubs de GXM, display,
controle, áudio, rede e serviços do sistema usados pelo backend.

O código da aplicação é C11. O diretório do SDK pode ser informado por
VITASDK; o builder também procura `../Tools/vitasdk` como alternativa local.
Esse caminho é uma conveniência do builder, não uma dependência de conteúdo
do runtime.

No PowerShell, a partir da raiz da FiveEngine:

```powershell
$env:VITASDK = 'C:/caminho/para/vitasdk'
python -B tools/build.py
```

O SDK precisa conter `arm-vita-eabi/include/vita2d.h` e seus executáveis em
`bin/`. Definir a variável para a pasta `bin` em vez da raiz do SDK está errado.
No Windows, `build.cmd` executa o mesmo builder.

## O que a build produz

| Saída | Finalidade |
| --- | --- |
| `build/libfive.a` | Biblioteca estática ARM |
| `build/sandbox.vpk` | Pacote temporário da demonstração |
| `build/build-report.json` | Caminho, hash do pacote e indicação de teste físico |
| Objetos, ELF, VELF, SFO e executável em `build/` | Intermediários da compilação |

O sandbox tem Title ID `FIVEN0001` e APP_VER `00.02` no builder atual. O pacote
contém executável, metadados e `models/plane.f5m`, uma pequena malha do exemplo.
Textura de teste e tom sonoro são criados pelo próprio exemplo.

O pacote do sandbox serve para validação. Ele não substitui o pacote final
de outra aplicação. Não mantenha coleções de VPKs de teste ou cópias completas
de conteúdo em sessões. Depois dos testes, preserve biblioteca e evidências
e remova os descartáveis com o procedimento de limpeza deste guia.

## Primeira aplicação

O exemplo abaixo é uma aplicação completa sem arquivos externos. Ele desenha
uma barra e encerra ao pressionar START. É um exemplo de código-fonte; o
builder fornecido continua selecionando `examples/sandbox.c`.

```c
#include "five.h"

typedef struct {
    float seconds;
} Demo;

static int load(void *user) {
    Demo *demo = user;
    demo->seconds = 0;
    return 1;
}

static void update(void *user, const FiveInput *input, float dt) {
    Demo *demo = user;
    demo->seconds += dt;
    if (input->pressed & FIVE_START) five_quit();
}

static void draw(void *user) {
    (void)user;
    five_rectangle(30, 30, 240, 18, FIVE_RGBA(60, 180, 130, 255));
}

static void unload(void *user) {
    (void)user;
}

int main(void) {
    Demo demo = {0};
    FiveConfig config = {"app0:", 60, .15f, FIVE_RGBA(18, 24, 36, 255)};
    FiveApplication app = {load, update, draw, unload, &demo};
    return five_run(&config, &app);
}
```

`user` é o mesmo ponteiro entregue aos quatro callbacks. A biblioteca não
conhece nem copia o estado Demo. Ele precisa continuar válido durante toda
a execução de `five_run`.

`load` retorna 1 quando a preparação termina. Se retornar 0, o loop não é
executado e `unload` ainda será chamado depois da inicialização do backend.
Portanto, inicialize handles com zero e faça a limpeza tolerar carga parcial.
Configuração inválida ou falha inicial de libvita2d ocorrem antes desse ciclo.

## Usar a biblioteca em outra aplicação

Inclua os headers de `include/` e vincule `build/libfive.a` usando VitaSDK.
O builder oferece `--project caminho/project.json` para selecionar entry,
metadados e conteúdo. Não há editor visual nem gerador de template.
Veja [Projetos e cenas](PROJETOS-CENAS.md) para o fluxo completo; para uma
integração própria, use a etapa de link de `tools/build.py` como referência.

O link precisa preservar os wraps de `vita2d_pool_malloc`,
`vita2d_pool_memalign`, `vita2d_pool_reset`, `vita2d_pool_free_space`,
`vita2d_start_drawing` e `sceGxmEndScene`, além das bibliotecas listadas no
builder. Não basta adicionar somente `-lfive`: os wraps participam da
proteção dos buffers que a GPU ainda está lendo.

## Executar a validação existente

Dependências de testes no PC:

```powershell
python -m pip install unicorn PyYAML Pillow
python -B tools/check.py
```

Unicorn executa o código ARM de testes. PyYAML auxilia a configuração do
emulador; Pillow compara capturas. Nenhum deles é embutido no VPK.

Para o teste de integração, forneça um Vita3K com a bridge nativa esperada e
um perfil que já possua firmware instalado pelo usuário:

```powershell
python -B tools/smoke_vita3k.py --exe 'C:/caminho/Vita3K.exe' --firmware 'C:/caminho/perfil-com-firmware'
```

Um Vita3K comum sem essa bridge não atende automaticamente ao comando. O
script usa um perfil privado em `build/smoke/`, vincula as pastas de firmware
e instala apenas o pequeno sandbox. Ele não necessita de bancos de conteúdo
externos. O som do perfil de teste fica silenciado.

Depois de o emulador encerrar:

```powershell
python -B tools/clean_validation.py
```

A limpeza preserva `libfive.a`, relatórios, log e capturas de evidência. Remove
o VPK temporário, intermediários, perfil e caches. Não execute a limpeza
enquanto o sandbox ainda estiver usando esses arquivos.

## Shaders

Builds comuns usam programas GXP já gerados e verificam seus hashes contra
os fontes Cg. Não exigem um compilador de shaders instalado.

Ao alterar um shader, gere novamente os programas e valide os hashes. O
compilador fica em `tools/cg/psp2cgc.exe`; `FIVE_CG_COMPILER` substitui o
caminho:

```powershell
python -B tools/build_shaders.py
python -B tools/build_shaders.py --check
```

O compilador é proprietário e não é coberto pela licença MIT; revise seus
termos antes de publicar o repositório (veja THIRD_PARTY.md). A alternativa open-shacccg
disponível no ambiente de desenvolvimento não compila todo o conjunto HDR.
Mudar apenas o arquivo Cg sem regenerar os programas faz a verificação falhar.

## Controles do sandbox

| Comando | Efeito |
| --- | --- |
| Analógico esquerdo | Modifica a velocidade de rotação |
| X | Reproduz um tom curto |
| Triângulo | Desliga ou recria o HDR |
| Círculo segurado | Afasta o observador do streaming; soltar permite recarga |
| Quadrado | Alterna sombras, luzes locais e desenho da água |
| R | Alterna somente a sombra |
| L | Alterna amostras de dia e noite |
| Direcional para cima | Alterna luzes locais |
| SELECT | Congela o tempo procedural |
| Direcional para baixo | Alterna a referência CPU de uma pose congelada |
| Direcional para a direita | Avança somente a fase das ondas |
| START | Encerra |

Esses controles pertencem à demonstração. A aplicação que usa a biblioteca
define seu próprio mapeamento e suas próprias ações.
