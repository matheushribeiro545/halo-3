Card: — (projeto pessoal, sem board)
Status: em revisão — PR #1, 2026-12-09

# Seleção de driver Vulkan (Turnip) no Android — Plano

> **Para quem executa:** use `/cs:execute-plan`. Marque os checkboxes (`- [ ]` → `- [x]`)
> conforme avança: este arquivo é o estado da execução.

**Objetivo:** no launcher Android, importar um driver AdrenoTools (`.zip`) e escolher entre ele e o driver do
sistema; jogo, prewarm e cache de pipelines passam a seguir a escolha.

**Arquitetura:** a `libadrenotools` entra só na `libhalo3`. O ramo `__ANDROID__` de `port_vk_load_library()`
(`port/sdk/runtime/vulkan_host_linux.c`) lê a seleção de variáveis de ambiente e abre o Turnip pela adrenotools, ou o
`libvulkan.so` do sistema.

O launcher (Java) guarda a seleção em `SharedPreferences("launcher")` (`Updates.java:22`), resolve o diretório do
driver, copia as hook libs e repassa a seleção:
- ao `:game` por extra do Intent + `Os.setenv`/`Os.unsetenv`;
- ao `:prewarm` por `Bundle` + argumento JNI de `compileChunk`, que aplica o env a cada chamada;
- ao probe (`libhalo3_settings`) por argumento JNI.

O probe nunca carrega driver customizado. Com Turnip, a identidade vem da identidade de arquivo do `.so` e do
`meta.json`; com "System", ele abre o loader por `dlopen` (a lib deixa de linkar `vulkan`). As hook libs vão como
assets e são copiadas para `noBackupFilesDir`.

**Spec:** `specs/2026-12-09-turnip-driver-selection.md`

**Gates ao final:** o repo não declara gates (`.claude/code-standards.json` ausente) nem tem suíte de testes. Os
gates deduzidos são:
- build do APK no container (`ninja halo3_apk`), que já roda `javac -Xlint:all -Werror`, `apksigner verify` e a
  checagem de assets (`port/packaging/android/package.sh:143-175`);
- checagem dos ramos não-Android (Tarefa 11);
- roteiro manual no aparelho (Tarefa 12).

---

## Ambiente (vale para todas as tarefas)

Exporte no shell antes de rodar qualquer comando:

```
REPO=/Volumes/Dev/workspace/halo-3
IMG=localhost/halo3-android-build:local
PCIMG=localhost/halo3-pc-build:debian11-llvm22     # imagem padrão de port/build/container/build.sh:57
VOL=halo3-build
OUT=$REPO/build-pc/android-out                     # ignorado pelo git (/build-pc/)
RETAIL_DIR=$REPO/local/reference                   # default.pe (ignorado pelo git: /local/)
PKG=io.github.summers_aaron.halo3
```

O código-fonte do build vive **dentro** do volume `halo3-build` em `/src`; não é bind mount. Toda mudança precisa ser
sincronizada antes de compilar. Comandos:

- **SYNC:**
  `docker run --rm -v $VOL:/src -v $REPO:/host:ro $IMG bash -c 'cd /host && tar --exclude=./build-pc --exclude=./tmp --exclude=./.git --exclude=./local -cf - . | tar -C /src -xf - && echo SYNC-OK'`
  Expected: `SYNC-OK`.
- **BUILD:**
  `docker run --rm -e HALO3_VERSION=v0.11.0-beta.1 -e HALO3_ANDROID_VERSION_CODE=10124 -e HALO3_ANDROID_PERFORMANCE_PACK=/bundle/halo3_shaders_performance.pack -e HALO3_HD_MAP_ICONS_DIR=/bundle/hd_map_icons -e HALO3_NAVMESH_DIR=/bundle/navmeshes -v $VOL:/src -v $RETAIL_DIR:/retail:ro -v $OUT/bundle:/bundle:ro $IMG ninja -C /src/build-pc/android halo3_apk`
  (o container não tem `git`, então o `package.sh:28-45` exige versão explícita. O app instalado em 2026-12-09
  era `v0.11.0-beta.1`/`10123`; o código precisa ser ≥ ao instalado, senão o Android recusa como downgrade.
  O pack Performance, os ícones HD e os navmeshes vêm do APK que estava instalado, extraídos em `$OUT/bundle`
  (`unzip` de `$OUT/installed/base.apk`), para o APK novo ter os mesmos assets.)
  Expected: exit 0. A saída inclui `Packaging the Android ARM64 APK` e não tem `error:`. O `CMakeCache.txt` aponta
  `HALO3_RETAIL_PE=/retail/default.pe`.
- **COPY:**
  `mkdir -p $OUT && docker run --rm -v $VOL:/src -v $OUT:/out $IMG cp /src/build-pc/android/halo3-debug.apk /out/ && ls -la $OUT/halo3-debug.apk`
  Expected: o arquivo com data/hora de agora.
- **INSTALL:** `adb install -r $OUT/halo3-debug.apk`
  Expected: `Success`.
- **LOG:** `adb logcat -d -s Halo3 | grep -E "vulkan: (using|could not)" | tail -1`
  A tag `Halo3` vem de `port/sdk/runtime/entry_android.c:145` e o formato da linha, de
  `port/sdk/d3d/vulkan_backend.cpp:2060`. `driver=8/` = Qualcomm proprietário; `driver=18/` = Mesa Turnip.
  Rode `adb logcat -c` antes de abrir o jogo para não ler linhas antigas.
- **RUNAS:** comandos dentro do app sempre no formato `adb shell "run-as $PKG sh -c '<comando>'"`, com o comando
  inteiro entre aspas duplas. Sem isso, o shell do aparelho interpreta `&&`, `<` e `>` fora do `run-as`.

**Regra de segurança do save:** nunca rode `adb uninstall`, `pm clear` nem `adb install` sem `-r`. Se o INSTALL falhar
com `INSTALL_FAILED_UPDATE_INCOMPATIBLE`, a assinatura mudou: **pare e avise o dev**. O keystore certo é
`/src/build-pc/android/apk/debug.keystore` no volume. Desinstalar apaga o save sem volta (`allowBackup=false`).

---

### Tarefa 1: Baseline do build e do aparelho

**Atende:** pré-requisito de todos os CA
**Arquivos:** nenhum alterado.

- [x] **Passo 1: `default.pe` disponível.** Gerado em 2026-12-09 a partir de
  `/sdcard/Download/halo3-disc/default.xex` com `port/tools/xex2pe`.

  Rodar: `ls -la $RETAIL_DIR/default.pe`
  Expected: 19496960 bytes. Se faltar, regenere:
  `adb pull /sdcard/Download/halo3-disc/default.xex $RETAIL_DIR/ && docker run --rm -v $REPO:/host:ro -v $RETAIL_DIR:/retail $IMG bash -c 'mkdir -p /tmp/x && odin build /host/port/tools/xex2pe -out:/tmp/x/xex2pe -o:speed && /tmp/x/xex2pe /retail/default.xex /retail/default.pe'`
  (Expected: `xex2pe: extracted /retail/default.pe (19496960 bytes)`).

- [x] **Passo 2: Compilar sem mudanças.** Feito em 2026-12-09; APK com a mesma lista de arquivos e assets do instalado e o mesmo certificado (SHA-256 `af714aff…f498`).

  Rodar: SYNC, BUILD.
  Expected: os de SYNC e BUILD. Se falhar num `#embed` de keycaps (`port/sdk/input/keycap.c`), **pergunte ao dev**:
  é um workaround de uma sessão anterior.

- [x] **Passo 3: Instalar e registrar o baseline.** *(Baseline: `vulkan: using Adreno (TM) 740 (... Vulkan 1.3.128, vendor=0x5143, driver=8/0x802a4000, ...)`.)*

  Rodar: COPY, INSTALL, `adb logcat -c`, abrir o jogo no aparelho até o menu, LOG.
  Expected: `Success` e uma linha com `driver=8/`. Copie a linha para cá: `<baseline>`.
  *(2026-12-09: APK instalado com `Success`; a leitura do log fica para a sessão no aparelho com o dev, junto da Tarefa 6.
  Não automatize toques na tela: o aparelho é de uso pessoal.)*

### Tarefa 2: Vendorizar a libadrenotools e linkar na `libhalo3` (spike, parte A)

**Atende:** CA-3 (base técnica)
**Arquivos:**
- Criar: `port/third_party/libadrenotools/` (sem `.git`), `port/third_party/libadrenotools/VERSION`
- Alterar: `port/build/CMakeLists.txt:396-405` (grupo de objetos + `DEPENDS` do link)
- Alterar: `port/build/CMakeLists.txt:412-426` (hook libs + `DEPENDS` do APK)
- Alterar: `port/packaging/android/package.sh:149-152` (hook libs como assets)

- [x] **Passo 1: Copiar a fonte num commit fixo.** `8fae8ce254dfc1344527e05301e43f37dea2df80` (linkernsbypass `aa39758`).

  Rodar:
  `rm -rf /private/tmp/adrenotools-src && git clone --recursive https://github.com/bylaws/libadrenotools /private/tmp/adrenotools-src && git -C /private/tmp/adrenotools-src rev-parse HEAD`
  Expected: um hash de 40 caracteres. Grave-o em `port/third_party/libadrenotools/VERSION`, depois rode
  `rsync -a --exclude .git /private/tmp/adrenotools-src/ $REPO/port/third_party/libadrenotools/`.

  Rodar: `ls $REPO/port/third_party/libadrenotools/include/adrenotools/driver.h $REPO/port/third_party/libadrenotools/lib/linkernsbypass/CMakeLists.txt && grep -n "adrenotools_open_libvulkan" -A3 $REPO/port/third_party/libadrenotools/include/adrenotools/driver.h`
  Expected: os dois arquivos existem e aparece a declaração. **Assinatura real:** `void *adrenotools_open_libvulkan(int dlopenMode, int featureFlags, const char *tmpLibDir, const char *hookLibDir, const char *customDriverDir, const char *customDriverName, const char *fileRedirectDir, void **userMappingHandle);`
  Notas de `src/driver.cpp:19-94`: na API ≥ 29 usa memfd e ignora `tmpLibDir`; `customDriverDir + customDriverName` é
  concatenado sem separador (o `/` final é obrigatório); carrega `libhook_impl.so` e `libmain_hook.so` de `hookLibDir`
  e uma cópia isolada de `/system/lib64/libvulkan.so`.
  As Tarefas 3 e seguintes usam essa assinatura, não a de memória.

- [x] **Passo 2: Ler como a adrenotools se monta.** Lib: `src/driver.cpp` + linkernsbypass
  (`android_linker_ns.cpp`, `elf_soname_patcher.cpp`). Hooks: `hook_impl` (C++, + linkernsbypass, `log`) e
  `main_hook`/`file_redirect_hook`/`gsl_alloc_hook` (C, linkam `hook_impl`, `-z global`). O STL é `c++_static`
  (toolchain), então não há `libc++_shared.so`. Os targets foram recriados no nosso CMake, porque o upstream exige
  `CMAKE_ANDROID_ARCH_ABI`. Abra `port/third_party/libadrenotools/CMakeLists.txt` e
  `src/hook/CMakeLists.txt` e anote:
  - as fontes da lib principal;
  - as fontes do `linkernsbypass`;
  - os nomes e as fontes de cada hook lib (esperado: `hook_impl`, `main_hook`, `file_redirect_hook`,
    `gsl_alloc_hook`) e o que cada uma linka.

  Expected: lista anotada aqui.

- [x] **Passo 3: CMake.** Dentro de `if(HALO3_PORT_TARGET STREQUAL "android")`, antes do `foreach(group ...)`
  (`CMakeLists.txt:397`):
  - `add_library(halo3_adrenotools OBJECT <fontes da lib principal + linkernsbypass>)`, com os includes da
    adrenotools e `POSITION_INDEPENDENT_CODE ON`, **sem** `C_COMPILER_LAUNCHER`/`CXX_COMPILER_LAUNCHER` (só
    `halo3_game` e `halo3_sdk` recebem o launcher do jogo, `:393-395`);
  - `foreach(group IN ITEMS game runtime data gpu sdk botnav adrenotools)` (`:397`);
  - acrescente `halo3_adrenotools` ao `DEPENDS` de `add_custom_target(halo3 ...)` (`:405`). Sem isso o ninja pode
    linkar antes de compilar os objetos;
  - hook libs: `add_subdirectory("${HALO3_PORT}/third_party/libadrenotools/src/hook" adrenotools_hooks)`, se o
    `CMakeLists.txt` dela for autossuficiente; senão recrie os targets `SHARED` com as fontes e os links anotados no
    Passo 2. Em cada uma, `target_link_options(<hook> PRIVATE "-Wl,-z,max-page-size=16384")` (igual a `:415`);
  - acrescente os 4 targets de hook ao `DEPENDS` de `halo3_apk` (`:421`) e de `halo3_release_apk` (`:426`).

- [x] **Passo 4: Hook libs como assets.** Em `package.sh`, logo após `:150`, para cada hook:
  - `"$strip" --strip-unneeded -o "$stage/assets/adrenotools/hooks/<nome>.so" "$build/<caminho do target>"`. O caminho
    é o `$<TARGET_FILE>`; com `add_subdirectory`, fica em `$build/adrenotools_hooks/`;
  - crie a pasta com `mkdir -p` antes;
  - depois, `(cd "$stage/assets/adrenotools/hooks" && LC_ALL=C ls -1 *.so | xargs sha256sum | sha256sum | awk '{print $1}' > "$stage/assets/adrenotools/hooks.sha256")`,
    mesmo padrão de `navmeshes.sha256` (`:128`).

  **Atenção:** o `aapt2 link` (`:139-142`) roda **antes** do strip e empacota `-A "$stage/assets"`. Os assets de hook
  precisam existir antes de `:139`. Coloque este bloco antes do `aapt2 compile` (`:138`), não depois de `:150`.

- [x] **Passo 5: Compilar e conferir o link.** Stubs = 0, hook libs no APK. O símbolo só aparece depois que a
  Tarefa 3 o referencia (o link descarta o que ninguém usa): a contagem `1` é conferida no Passo 4 da Tarefa 3.

  Rodar: SYNC, BUILD e
  `docker run --rm -v $VOL:/src $IMG bash -c 'llvm-nm /src/build-pc/android/libhalo3.so | grep -c " T adrenotools_open_libvulkan"; grep -rlE "adrenotools|linkernsbypass" /src/build-pc/android/stage1/*.c* 2>/dev/null | wc -l; unzip -l /src/build-pc/android/halo3-debug.apk | grep adrenotools/'`
  Expected:
  - `1`: o símbolo está definido;
  - `0`: o `stubgen` não gerou stub para nada da adrenotools (`link-stage1.sh:2-6` transforma símbolo indefinido em
    stub em silêncio);
  - as 4 hook libs e `hooks.sha256` na listagem.

  Se o link falhar por conflito com a CRT do jogo (`--allow-multiple-definition`, `link-stage1.sh:200-202`) ou
  aparecer stub, **pare** e reporte ao dev: é o risco da decisão 6 da spec.

### Tarefa 3: Abrir o driver customizado em `port_vk_load_library` (spike, parte B)

**Atende:** CA-3, CA-6 (lado nativo), M-2, M-4
**Arquivos:**
- Alterar: `port/sdk/runtime/vulkan_host_linux.c:1-17`
- Alterar: `port/sdk/d3d/vulkan_host.h:4-8` (comentário)
- Alterar: `port/sdk/d3d/vulkan_backend.cpp:1975-1983` (mensagem)

- [x] **Passo 1: Contrato das variáveis de ambiente.** São lidas a cada chamada e nunca cacheadas; só o Java as
  define.
  - `HALO3_VULKAN_DRIVER`: diretório absoluto do driver. Ausente ou vazio = sistema.
  - `HALO3_VULKAN_DRIVER_LIB`: `libraryName` do `meta.json`.
  - `HALO3_VULKAN_HOOKS`: diretório das hook libs copiadas.
  - `HALO3_VULKAN_TMP`: diretório temporário da adrenotools; a API 28 precisa dele
    (`port/build/toolchains/aarch64-linux-android.cmake:18`).
  - `HALO3_VULKAN_CACHE`: diretório persistente para o cache de shaders do Mesa.

- [x] **Passo 2: Implementar.** Os ramos `__APPLE__` e Linux (`vulkan_host_linux.c:12-16`) ficam idênticos. No ramo
  `__ANDROID__`, com `HALO3_VULKAN_DRIVER` não vazio:
  - `mkdir` de `HALO3_VULKAN_CACHE` e `setenv("MESA_SHADER_CACHE_DIR", <HALO3_VULKAN_CACHE>, 0)`, **só neste
    ramo**;
  - chame `adrenotools_open_libvulkan` (assinatura anotada na Tarefa 2) com `RTLD_NOW | RTLD_LOCAL`,
    `ADRENOTOOLS_DRIVER_CUSTOM`, `tmpLibDir` = `HALO3_VULKAN_TMP`, `hookLibDir` = `HALO3_VULKAN_HOOKS`,
    `customDriverDir` = `HALO3_VULKAN_DRIVER` **com `/` final** e `customDriverName` = `HALO3_VULKAN_DRIVER_LIB`.
    Os demais parâmetros vão `NULL`;
  - se voltar `NULL`, escreva via `port_write_error` (`vulkan: adrenotools could not open <dir><lib>: <dlerror()>`)
    e retorne `NULL`. **Não** tente o sistema (decisão 8 da spec).

  Sem a variável, mantenha `dlopen("libvulkan.so", ...)`. `port_vk_unload_library` continua com `dlclose`.

  Atualize os comentários de `vulkan_host_linux.c:1-3` e `vulkan_host.h:4-8`, que hoje citam só `libvulkan.so.1`.

- [x] **Passo 3: Mensagem do backend (M-2).** Em `vulkan_backend.cpp:1976-1982`, acrescente um ramo
  `#elif defined(__ANDROID__)` que registra `vulkan: could not open the Vulkan driver (%s)`, com `HALO3_VULKAN_DRIVER`
  quando definido ou `"libvulkan.so"`. Os ramos `_WIN32` e o padrão ficam byte a byte iguais.

- [x] **Passo 4: Compilar.**

  Rodar: SYNC, BUILD.
  Expected: os de BUILD. Sem mudança de comportamento ainda: nada define `HALO3_VULKAN_DRIVER`.
  *(Feito: `llvm-nm` mostra `t adrenotools_open_libvulkan`, minúsculo porque a version script deixa local; stubgen 0.
  O log de falha usa `__android_log_print` com a tag `Halo3`, não `port_write_error`, que é MS-ABI.)*

### Tarefa 4: Probe sem `libvulkan` linkada

**Atende:** CA-3, CA-5 (garante que o `:game` não mapeia o loader do sistema antes da adrenotools — decisão 3 da spec)
**Arquivos:**
- Alterar: `port/build/CMakeLists.txt:414`
- Alterar: `port/packaging/android/prewarm_probe.cpp:1-12` (includes) e `:39-124` (`probe_driver`)

Vem antes do spike: a `libhalo3_settings` é carregada no `:game` (`DisplayResolutions.java:10`, via
`Halo3GameActivity.java:67`). Com o `DT_NEEDED libvulkan`, o spike poderia dar falso positivo ou falso negativo.

- [x] **Passo 1: Implementar.** *(As funções 1.1 — `vkGetPhysicalDeviceFeatures2`/`Properties2` — são opcionais: um
  loader 1.0 devolve null, e o probe passa a tratar isso como "falta Vulkan 1.3", igual ao comportamento anterior.)*
  - Em `CMakeLists.txt:414`, troque `vulkan` por `dl`.
  - Em `prewarm_probe.cpp`, defina `VK_NO_PROTOTYPES` antes de `#include <vulkan/vulkan.h>` (`:4`).
  - `probe_driver` abre `dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL)`; se falhar, devolve o erro de `:51`.
  - Obtenha `vkGetInstanceProcAddr` por `dlsym`. Pegue as globais (`vkEnumerateInstanceVersion`, `vkCreateInstance`,
    `vkEnumerateInstanceExtensionProperties`) com instância `VK_NULL_HANDLE`, e as demais funções usadas em
    `:52-121` com a instância criada.
  - Faça `dlclose` em todos os caminhos de retorno.

  O comportamento é o mesmo de hoje.

- [x] **Passo 2: Compilar e conferir.** NEEDED: `libdl`, `libm`, `libc`.

  Rodar: SYNC, BUILD e
  `docker run --rm -v $VOL:/src $IMG bash -c 'llvm-readelf -d /src/build-pc/android/libhalo3_settings.so | grep NEEDED'`
  Expected: nenhuma linha com `libvulkan.so`.

- [x] **Passo 3: Regressão rápida.** *(Coberta pelo CA-5: `driver=8/` com o probe por dlopen.)* COPY, INSTALL, abrir o launcher e tocar Play.
  Expected: o launcher mostra cache hit ou "Preparing graphics...", sem erro de GPU, e o LOG mostra `driver=8/`.

### Tarefa 5: Seleção no launcher e repasse ao `:game`

**Atende:** CA-3, CA-5, CA-6 (driver apagado)
**Arquivos:**
- Criar: `port/packaging/android/src/io/github/summers_aaron/halo3/VulkanDrivers.java`
- Alterar: `LauncherModel.java:30` (campo `launchDriver`), `:289` (preencher junto de `launchPack`)
- Alterar: `Halo3LauncherActivity.java:268-271` (`play()`), `:274-277` (extras)
- Alterar: `Halo3GameActivity.java:18-33` (env)

- [x] **Passo 1: `VulkanDrivers`.** Classe final com regra e arquivos, sem UI; Java 8 (`--release 8`, `package.sh:144`).
  - `static final class Driver { final String name, libraryName; final File dir; }`.
  - `root(Context)` = `new File(ctx.getNoBackupFilesDir(), "drivers")`.
  - `installed(Context)`: subpastas de `root` (ignorando as que começam com `.`) com `meta.json` legível.
  - `selectedFolder(SharedPreferences)`: lê `vulkanDriver`; ausente ou `"system"` → `null`.
  - `resolve(Context, SharedPreferences)`: `null` para sistema. Senão, lê o `meta.json` da pasta. Se a pasta, o
    `meta.json` ou o `.so` não existirem, lança
    `IOException("The Vulkan driver \"<pasta>\" is missing. Choose System driver in Settings.")`.
  - `prepareHooks(Context)`: copia `assets/adrenotools/hooks/*.so` (via `AssetManager.list`/`open`) para
    `noBackupFilesDir/adrenotools/hooks/`.
    - Só copia quando o `hooks.sha256` do asset difere do copiado. Copie cada `.so` para `.tmp` e mova com
      `Files.move(..., ATOMIC_MOVE)` (padrão de `LauncherModel.java:370-378`); grave o `.sha256` por último (M-4: não
      reescreve a cada abertura).
    - Crie também `getCodeCacheDir()/adrenotools` (tmp) e `noBackupFilesDir/mesa_cache`.
  - `env(Context, Driver)`: devolve um `String[5]` com os valores das 5 variáveis da Tarefa 3, ou `null` para
    sistema.
  - `applyEnv(String[] values)`: `Os.setenv` das 5, ou `Os.unsetenv` das 5 quando `values == null`. Os nomes ficam
    num array `static final String[] KEYS`.

- [x] **Passo 2: Resolver no Play.** *(Ajuste: o driver entra como 3º argumento de `model.optimize(pack, data, driver)`, que
  grava `launchDriver` no início — único chamador em `play()`. Evita um campo setado fora do model.)* Em `play()` (`Halo3LauncherActivity.java:268-271`), antes de `model.optimize`:
  - `Driver d = VulkanDrivers.resolve(this, model.updates.prefs)`; se houver driver, `VulkanDrivers.prepareHooks(this)`;
  - uma `IOException` vai para `showError(LauncherModel.error(e))` (`:416`) e o jogo não abre;
  - guarde `d` num campo novo `model.launchDriver` (ao lado de `launchPack`, `LauncherModel.java:30`). Hoje o
    `launchPack` é preenchido no fim do `optimize` (`:289`); o `launchDriver` é preenchido no `play()` e limpo junto
    com `launchPack` em `Halo3LauncherActivity.java:278`.

- [x] **Passo 3: Repasse ao jogo.** Em `changed()` (`Halo3LauncherActivity.java:274-277`), acrescente ao Intent o extra
  `vulkanEnv` (`putExtra(String, String[])`) com `VulkanDrivers.env(this, model.launchDriver)`. Pode ser `null`.

  Em `Halo3GameActivity.onCreate`, dentro do `try` (`:20-32`), chame
  `VulkanDrivers.applyEnv(getIntent().getStringArrayExtra("vulkanEnv"))`. O `unsetenv` com `null` é obrigatório,
  porque `Os.setenv` hoje só roda com extra presente (`:21-22`).

  O env chega a tempo: o Vulkan só é aberto na thread criada em `APP_CMD_INIT_WINDOW` (`entry_android.c:199-208`),
  depois de `super.onCreate`.

- [x] **Passo 4: Compilar.**

  Rodar: SYNC, BUILD.
  Expected: os de BUILD (o `javac -Werror` passa).

### Tarefa 6: Checkpoint do spike no aparelho

**Atende:** CA-3, CA-4 (primeira evidência); decide se o plano segue (decisão 6 da spec)
**Arquivos:** nenhum.

- [x] **Passo 1: Pegar o driver.**

  Rodar:
  `mkdir -p $OUT/drivers-src && cd $OUT/drivers-src && gh release download v27.0.0-20261126-r2 -R The412Banner/Banners-Turnip -p '*.zip' && ls`
  Expected: um ou mais `.zip`. Se houver mais de um, escolha o de A6xx/A7xx (não o A8xx) e anote o nome aqui.

  Rodar: `unzip -l <zip> && unzip -p <zip> meta.json`
  Expected: `meta.json` e o `.so` **na raiz do zip**, e o JSON com `schemaVersion`, `name` e `libraryName`. Anote
  `name` e `libraryName`. Se estiverem dentro de uma pasta, use essa pasta como raiz no Passo 2.

- [x] **Passo 2: Instalar e colocar o driver à mão.** A build de debug é `debuggable` (`package.sh:157-159`), então
  `run-as` funciona.

  Rodar:
  ```
  adb install -r $OUT/halo3-debug.apk
  adb shell am force-stop $PKG
  rm -rf $OUT/drivers-src/turnip-r2 && unzip -o <zip> -d $OUT/drivers-src/turnip-r2
  adb push $OUT/drivers-src/turnip-r2 /data/local/tmp/
  adb shell "run-as $PKG sh -c 'mkdir -p no_backup/drivers && cp -r /data/local/tmp/turnip-r2 no_backup/drivers/ && ls no_backup/drivers/turnip-r2'"
  ```
  Expected: `Success`; o último comando lista `meta.json` e o `.so`.

- [x] **Passo 3: Gravar a seleção.**

  Rodar:
  `adb shell "run-as $PKG sh -c 'sed -i \"s#</map>#<string name=\\\"vulkanDriver\\\">turnip-r2</string></map>#\" shared_prefs/launcher.xml && cat shared_prefs/launcher.xml'"`
  Expected: o XML impresso contém `<string name="vulkanDriver">turnip-r2</string>` uma única vez, antes de `</map>`.
  Se as aspas falharem, use o caminho alternativo: `adb shell "run-as $PKG cat shared_prefs/launcher.xml" > $OUT/launcher.xml`,
  edite localmente e devolva com `adb push $OUT/launcher.xml /data/local/tmp/ && adb shell "run-as $PKG cp /data/local/tmp/launcher.xml shared_prefs/launcher.xml"`.

- [x] **Passo 4: Jogar.** *(2026-12-09: ✅ o dev confirmou que o jogo abriu e está rodando. Log:
  `vulkan: using Turnip Adreno (TM) 740 (integrated GPU, Vulkan 1.4.368, vendor=0x5143, driver=18/0x06863063, ...)`.
  Como esperado antes das Tarefas 7/8, o prewarm compilou para o driver do sistema (`driver=8/`) e o jogo descartou
  esse cache (`ignoring pipeline cache ... uuid=0`). `mesa_cache` ficou vazio: o Turnip tem disk cache, mas os builds
  Android do Mesa o deixam desligado por padrão. Acrescentei `MESA_SHADER_CACHE_DISABLE=false` em
  `vulkan_host_linux.c`, a conferir na Tarefa 12. O release r2 traz `Turnip-v27.0.0-20261126-r2.zip` (usado) e a
  variante `-8G2-OneUI.zip`, ambos com `libvulkan_freedreno.so`.)* `adb logcat -c`, abra o app, toque em Play e jogue até carregar uma missão.

  Rodar: LOG.
  Expected: `driver=18/`. O jogo chega ao menu e a campanha renderiza normal. Pode haver stutter de compilação: o
  probe ainda usa a identidade do sistema até a Tarefa 8.

  Rodar: `adb shell "run-as $PKG sh -c 'ls no_backup/mesa_cache | head; ls code_cache/adrenotools | wc -l'"`
  Expected: `mesa_cache` não vazio (o cache do Turnip está gravando). Anote a contagem de `code_cache/adrenotools`.

  **Se der `could not open the Vulkan driver`, `adrenotools could not open` ou crash:** colete
  `adb logcat -d | grep -iE "adrenotools|linker|Halo3" > $OUT/spike-fail.log`, **pare** e leve ao dev. Pela decisão 6
  da spec, mudar `extractNativeLibs` ou a estrutura do APK é decisão dele.

- [x] **Passo 5: M-4.** *(`code_cache/adrenotools` = 0 arquivos: na API ≥ 29 a adrenotools usa memfd, então não há
  crescimento.)* Feche e abra o jogo mais 2 vezes (force-stop entre elas) e repita o `ls code_cache/adrenotools | wc -l`.
  Expected: a contagem não cresce a cada abertura. Se crescer, limpe o tmp no `prepareHooks` (Tarefa 5) antes de
  seguir.

- [x] **Passo 6: Voltar ao sistema.** *(Substituído pelo CA-5, já pela UI.)*

  Rodar:
  `adb shell am force-stop $PKG && adb shell "run-as $PKG sh -c 'sed -i \"s#<string name=\\\"vulkanDriver\\\">turnip-r2</string>##\" shared_prefs/launcher.xml && grep -c vulkanDriver shared_prefs/launcher.xml'"`
  Expected: `0`. Depois `adb logcat -c`, abra o jogo e rode LOG: `driver=8/`.

### Tarefa 7: Prewarm com o driver escolhido + remover o JNI morto (M-1)

**Atende:** CA-3, CA-5, CA-6 (falha no prewarm)
**Arquivos:**
- Alterar: `port/sdk/runtime/entry_android.c:67-96` (remover `PipelinePrewarm_compile`) e `:101-104` (assinatura de `compileChunk`)
- Alterar: `port/build/link-stage1.sh:178` (version script)
- Alterar: `PipelinePrewarm.java:17-19`
- Alterar: `PrewarmService.java` (chaves `KEY_*` e `:96-106`)
- Alterar: `LauncherModel.java:151-159`, `:280-282`

- [x] **Passo 1: Remover o JNI morto (M-1).**
  - Apague `Java_..._PipelinePrewarm_compile` e o comentário acima dele (`entry_android.c:67-96`).
  - Apague a declaração `compile` (`PipelinePrewarm.java:17`).
  - Tire `Java_io_github_summers_1aaron_halo3_PipelinePrewarm_compile;` da version script (`link-stage1.sh:178`),
    mantendo `..._compileChunk`.

  Rodar: `grep -rnE "PipelinePrewarm_compile;|PipelinePrewarm_compile\(|PipelinePrewarm\.compile\(" $REPO/port`
  Expected: nenhuma saída.

- [x] **Passo 2: Env em `compileChunk`.** *(Ajuste na execução: em vez de mudar a assinatura JNI, o
  `PrewarmService.runChunk` chama `VulkanDrivers.applyEnv(args.getStringArray(KEY_VULKAN_ENV))` antes de cada
  `compileChunk`: mesmo processo, mesmo efeito a cada chamada, sem tocar o C. `ErrnoException` vira erro do prewarm.)* Acrescente `jobjectArray vulkanEnv` como último parâmetro do JNI
  (`entry_android.c:101-104`) e `String[] vulkanEnv` em `PipelinePrewarm.java:18-19`. No C, a cada chamada e
  **antes** de criar o backend:
  - com `vulkanEnv == NULL`, faça `unsetenv` dos 5 nomes da Tarefa 3;
  - senão, `setenv` de cada um com o elemento correspondente.

  Isso cobre um `:prewarm` reaproveitado: o `loadLibrary` em `PrewarmService.java:95` só tem efeito na primeira
  vez.

  **Atualize as chamadas existentes:**
  - `PrewarmService`: declare `KEY_VULKAN_ENV` junto às outras `KEY_*`, leia `args.getStringArray(KEY_VULKAN_ENV)` e
    passe-o em `compileChunk` (`:104-106`);
  - `LauncherModel`: `args.putStringArray(PrewarmService.KEY_VULKAN_ENV, VulkanDrivers.env(app, launchDriver))` no
    `Bundle` (`:152-159`).

- [x] **Passo 3: Erro com o nome do driver.** Em `LauncherModel.optimize`, no `catch (Exception e)` (`:281`): com
  `launchDriver != null`, a mensagem final vira
  `"The Vulkan driver \"<name>\" failed: " + error(e) + " Choose System driver in Settings."`.

  Isso basta para o CA-6 com cache quente: o stamp só é gravado depois de um prewarm bem-sucedido, que abriu esse
  mesmo `.so` (mesma identidade de arquivo), e qualquer mudança no arquivo muda o stamp (Tarefa 8).

- [x] **Passo 4: Compilar e conferir.**

  Rodar: SYNC, BUILD e `grep -rn -A2 "compileChunk(" $REPO/port/packaging/android/src`
  Expected: os de BUILD; a declaração em `PipelinePrewarm.java` e a chamada em `PrewarmService.java` terminam com
  o argumento `vulkanEnv`.

### Tarefa 8: Identidade do driver customizado no probe (M-3)

**Atende:** CA-3, CA-5, CA-9, M-3
**Arquivos:**
- Alterar: `port/packaging/android/prewarm_probe.cpp:136-177`
- Alterar: `PipelinePrewarm.java:16`
- Alterar: `LauncherModel.java:238`, `:272`

- [x] **Passo 1: Implementar.** Acrescente `jstring driverDir, jstring driverLib` ao fim da assinatura de `probe`
  (JNI em `:136-137`, Java em `PipelinePrewarm.java:16`). Com `driverDir` não vazio:
  - **não** abra Vulkan;
  - `driver.identity = file_identity(file_identity(UINT64_C(14695981039346656037), dir + "/" + lib), dir + "/meta.json") | 1`
    (o literal é a semente FNV de `:117`; `file_identity` está em `:22-30`);
  - não use a memo `drivers[3]` (`:154-156`), que continua só para o sistema. O cálculo é só `stat`, barato, e
    reimportar muda inode/ctime (CA-9);
  - o resto do stamp (`:167-169`) não muda.

  Com `driverDir` vazio, o caminho atual segue igual. Arquivo ausente não chega aqui: `resolve` (Tarefa 5) barra
  antes, com o nome do driver na mensagem. As mensagens de `:51`/`:62` só valem para o sistema e continuam como
  estão (M-3).

- [x] **Passo 2: Atualizar as chamadas.** `LauncherModel.java:238` e `:272` passam `launchDriver.dir.getAbsolutePath()`
  e `launchDriver.libraryName`, ou `""` e `""` quando `launchDriver == null`.

- [x] **Passo 3: Compilar.**

  Rodar: SYNC, BUILD e `grep -rn "PipelinePrewarm.probe(" $REPO/port/packaging/android/src`
  Expected: os de BUILD; duas linhas, ambas com 6 argumentos.

### Tarefa 9: Importar driver com validação

**Atende:** CA-2, CA-7, Segurança (zip slip), decisão 10 da spec
**Arquivos:**
- Alterar: `VulkanDrivers.java` (`importZip`)
- Alterar: `LauncherModel.java:15` (`DRIVER = 6`), `:339-357` (`importDocument`)
- Alterar: `Halo3LauncherActivity.java:413` (`onActivityResult`)

- [x] **Passo 1: `VulkanDrivers.importZip(Context, ContentResolver, Uri)` devolve o `name` do driver.**
  - Apague `root/.import.tmp` se existir, recrie, e leia o zip por `ZipInputStream`.
  - Pule entradas de diretório (`isDirectory()`) e crie as pastas-pai das demais.
  - Rejeite com `IOException` e mensagem clara:
    - nome de entrada com `..`, `\` ou começando por `/`, ou cujo caminho canônico sai de `.import.tmp`. No Android
      14+, com targetSdk 35, o próprio `ZipInputStream` já lança `ZipException`: trate-a como rejeição também e use
      a mensagem `"Invalid driver package: unsafe file path."`;
    - mais de 256 MiB extraídos (conte os bytes ao copiar; não confie no `size` da entrada);
    - `meta.json` ausente ou inválido para `org.json.JSONObject`;
    - sem `schemaVersion` numérico, ou sem `name`/`libraryName` como strings não vazias;
    - `libraryName` com `/`, `\` ou `..`;
    - arquivo `libraryName` ausente entre os extraídos.
  - Pasta final: o `name` sanitizado (`[^A-Za-z0-9._-]` → `_`, máximo 64 caracteres, prefixo `_` se começar com `.`).
    Se a pasta já existir, apague-a recursivamente e mova `.import.tmp` para ela com `Files.move(..., ATOMIC_MOVE)`.
  - No `finally`, apague `.import.tmp` recursivamente. Falha nunca deixa nada em `drivers/` (CA-7).

- [x] **Passo 2: Ligar ao fluxo de import.**
  - `LauncherModel`: `static final int ISO = 1, TREE = 2, ODST = 3, PACK = 4, DRIVER = 6;`. O 5 já é
    `INSTALL_PERMISSION` em `Halo3LauncherActivity.java:24`.
  - Em `importDocument` (`:339-357`), trate `DRIVER` **antes** de chamar `job(...)` com um `job` próprio: o lambda
    chama `VulkanDrivers.importZip` e guarda o nome num campo `importedDriver`; a mensagem de sucesso é
    `() -> message = "Driver \"" + importedDriver + "\" imported. Select it in Settings."`. Faça `return` depois. Assim
    `DiscImport.recover` (`:346`) e `updates.defaultPack` (`:355`) não rodam para driver.
  - Em `Halo3LauncherActivity.onActivityResult` (`:413`), mude a condição para
    `(request >= LauncherModel.ISO && request <= LauncherModel.PACK || request == LauncherModel.DRIVER)`.
    `pick` (`:388-395`) já trata qualquer `kind` diferente de `TREE` como documento.

- [x] **Passo 3: Compilar.**

  Rodar: SYNC, BUILD.
  Expected: os de BUILD.

### Tarefa 10: UI de Settings e fechamento do `:game`

**Atende:** CA-1, CA-5, CA-8
**Arquivos:**
- Alterar: `Halo3LauncherActivity.java:435-540` (`settings()`)
- Alterar: `VulkanDrivers.java` (`gamePid`)

- [x] **Passo 1: Seletor.** Em `settings()`, logo após o seletor "Shader pack" (`:460`):
  - `LinkedHashMap<String,String> drivers` com `"System driver" → "system"` e, para cada item de
    `VulkanDrivers.installed`, `name` (do `meta.json`) → nome da pasta. Mesmo padrão de `packs` (`:447`);
  - o rótulo atual sai de `selectedFolder(prefs)` (`"System driver"` quando `null`);
  - `Spinner driver = choice(form, "Vulkan driver", <rótulo atual>, drivers.keySet().toArray(new String[0]));`.

  Botão: `Button importDriver = action(form, "Import driver", false, () -> pick(LauncherModel.DRIVER));` logo após
  `importPack` (`:491`), e `importDriver.setOnClickListener(v -> { dialog.dismiss(); pick(LauncherModel.DRIVER); });`
  junto do de `importPack` (`:508`).

- [x] **Passo 2: Salvar.** *(O corpo do Save virou um `Runnable save` local em vez de método, para não mexer nos
  capturados do diálogo. Um driver selecionado que sumiu continua no seletor pelo nome da pasta, para o Save não trocá-lo
  em silêncio.)* Extraia o corpo atual do Save (`:511-538`) para um método `saveSettings(...)`.

  No `OnClickListener` (`:510`), se a pasta escolhida difere da atual:
  - grave `vulkanDriver` (pasta ou `"system"`) no `prefs.edit()` de `:536`;
  - se `VulkanDrivers.gamePid(this)` (procura `getPackageName() + ":game"` em
    `ActivityManager.getRunningAppProcesses()`) devolver um pid, mostre antes um `AlertDialog` com
    `"The game is running in the background and will be closed to switch the Vulkan driver."` e os botões
    Cancel/Continue;
  - no Continue, `Process.killProcess(pid)` e depois `saveSettings`. No Cancel, nada é salvo.

  Sem troca de driver, o fluxo fica como hoje.

- [x] **Passo 3: Compilar e conferir visualmente.** *(Build verde; o dev conferiu a tela no CA-1.)*

  Rodar: SYNC, BUILD, COPY, INSTALL. Abra Settings no aparelho e rode
  `adb exec-out screencap -p > $OUT/settings.png`.
  Expected: "Vulkan driver" aparece abaixo de "Shader pack", com "System driver" e o `name` do driver da Tarefa 6
  (se a pasta `turnip-r2` ainda existir), e o botão "Import driver" abaixo de "Import shader pack". Mostre o
  screenshot ao dev.

### Tarefa 11: Outros alvos inalterados

**Atende:** CA-10
**Arquivos:** nenhum.

- [x] **Passo 1: Ramo Linux de `vulkan_host_linux.c`.**

  Rodar: `docker run --rm -v $REPO:/host:ro $PCIMG clang -fsyntax-only -x c /host/port/sdk/runtime/vulkan_host_linux.c; echo exit=$?`
  Expected: `exit=0`.

- [x] **Passo 2: Ramo macOS.**

  Rodar: `clang -fsyntax-only -x c $REPO/port/sdk/runtime/vulkan_host_linux.c; echo exit=$?`
  Expected: `exit=0`.

- [x] **Passo 3: `vulkan_backend.cpp` só muda no Android.** *(O bloco novo é `#ifdef __ANDROID__ … #else <original> #endif`;
  as linhas originais ficaram intactas.)*

  Rodar: `git -C $REPO diff -U0 master -- port/sdk/d3d/vulkan_backend.cpp`
  Expected: cada hunk está entre `#elif defined(__ANDROID__)` e o `#else`/`#endif` seguinte, sem linha alterada nos
  ramos `_WIN32` e padrão.

- [x] **Passo 4: Conjunto de arquivos.**

  Rodar: `git -C $REPO status --short`
  Expected: só os arquivos listados nas Tarefas 2 a 10, mais `port/third_party/libadrenotools/`, `specs/` e `plans/`.

### Tarefa 12: Roteiro de aceite no aparelho

**Atende:** CA-1 a CA-9
**Arquivos:** nenhum. Registre aqui o resultado de cada CA (✅/❌ + linha de log).

- [x] **Passo 1: Estado limpo.** *(2026-12-09: APK final instalado; `drivers/` removido; pref `vulkanDriver` removida;
  zips r2, r2-8G2-OneUI e os 4 inválidos do CA-7 em `/sdcard/Download`.)*

  Rodar:
  `adb shell am force-stop $PKG && adb shell "run-as $PKG sh -c 'rm -rf no_backup/drivers/turnip-r2 && sed -i \"/vulkanDriver/d\" shared_prefs/launcher.xml && ls no_backup/drivers 2>&1; grep -c vulkanDriver shared_prefs/launcher.xml'"`
  Expected: `drivers` vazio (ou inexistente) e `0`. Depois SYNC, BUILD, COPY, INSTALL com os seus Expected.

- [x] **CA-1:** *(✅ 2026-12-09 — o dev confirmou o seletor e o botão.)* abrir Settings.
  Expected: "Vulkan driver" = "System driver" e o botão "Import driver".
- [x] **CA-2:** *(✅ r2 e r2-8G2-OneUI importados (`no_backup/drivers/Mesa_Turnip_v27.0.0-20261126-r2*`).)* `adb push <zip do r2> /sdcard/Download/` (Expected: `1 file pushed`) → "Import driver" → escolher o zip.
  Expected: a mensagem `Driver "<name>" imported...` e o driver no seletor.
- [x] **CA-3:** *(✅ prewarm e jogo com `driver=18/0x06863063` (Turnip, Vulkan 1.4.368), sem `ignoring pipeline cache`; o Mesa cache gravou 29 MB.)* selecionar o Turnip, Save, `adb logcat -c`, Play.
  Expected: "Preparing graphics..." → o jogo abre → LOG com `driver=18/`.
- [x] **CA-4:** *(✅ o dev confirmou texturas e personagens ok. Nota: com o aparelho a 40 °C (Thermal Status 2), o Turnip ficou um pouco abaixo do driver do sistema, e o prewarm levou 13,6 s contra 7,6 s.)* uma missão de campanha e uma partida de multiplayer no Performance pack.
  Expected: sem texturas ausentes nem personagens transparentes. O dev confirma.
- [x] **CA-5:** *(✅ de volta a `system`: prewarm recompilou e o jogo voltou a `driver=8/0x802a4000`.)* "System driver", Save, `adb logcat -c`, Play.
  Expected: "Preparing graphics..." de novo → LOG com `driver=8/`.
- [x] **CA-6:** *(✅ `.so` apagado com o Turnip selecionado: erro de driver ausente, nenhum `vulkan: using` no log e nenhum processo `:game`.)* com o Turnip selecionado, rode
  `adb shell "run-as $PKG sh -c 'rm no_backup/drivers/<pasta>/<libraryName> && echo RM-OK'"` (Expected: `RM-OK`) e
  toque Play.
  Expected: erro com `The Vulkan driver "<pasta>" is missing. Choose System driver in Settings.` e o jogo não abre.
  Reimporte o zip depois.
- [x] **CA-7:** *(✅ os 4 zips foram rejeitados com mensagens diferentes; `drivers/` sem `bad` nem `.import.tmp`.)* gere os 4 zips inválidos.

  Rodar:
  ```
  python3 -I -c '
  import zipfile, json, sys
  d = sys.argv[1]
  def mk(n, files):
      with zipfile.ZipFile(f"{d}/{n}.zip", "w") as z:
          for k, v in files.items(): z.writestr(k, v)
  meta = lambda lib: json.dumps({"schemaVersion": 1, "name": "bad", "libraryName": lib})
  mk("no-meta", {"vulkan.ad07XX.so": b"x"})
  mk("lib-slash", {"meta.json": meta("../x.so"), "x.so": b"x"})
  mk("lib-missing", {"meta.json": meta("nope.so")})
  mk("slip", {"meta.json": meta("x.so"), "x.so": b"x", "../evil.so": b"x"})
  ' $OUT && ls $OUT/*.zip && adb push $OUT/no-meta.zip $OUT/lib-slash.zip $OUT/lib-missing.zip $OUT/slip.zip /sdcard/Download/
  ```
  Expected: os 4 zips listados e `4 files pushed`. Importe cada um pelo app.
  Expected: os 4 rejeitados com mensagem. Depois
  `adb shell "run-as $PKG sh -c 'ls -a no_backup/drivers'"` não mostra `bad` nem `.import.tmp`.
- [ ] **CA-8:** *(⏭️ não verificado no aparelho, por decisão do dev (risco baixo: no pior caso a troca só vale depois de fechar o jogo; o código passou pela revisão final).)* com o jogo em segundo plano (Home durante a partida), abra o launcher → Settings → troque o driver →
  Save.
  Expected: aparece o aviso; com Continue, `adb shell "ps -A | grep $PKG:game"` não retorna nada. `adb logcat -c`,
  Play, LOG mostra o driver novo.
- [x] **CA-9:** *(✅ reimportar o r2 às 11:58:06 disparou novo "Preparing graphics..." (13,8 s) na mesma sessão.)* sem fechar o launcher, importe o zip do **r3** (`gh release download v27.0.0-20261126-r3 -R The412Banner/Banners-Turnip -p '*.zip'`)
  ou o mesmo r2 de novo, e toque Play.
  Expected: "Preparing graphics..." roda de novo.

### Tarefa 13: Publicação

- [x] **Passo 1: Pedir "sim" explícito ao dev.** *(Sim em 2026-12-09.)*
- [x] **Passo 2:** *(Push + PR no fork: https://github.com/matheushribeiro545/halo-3/pull/1.)* confirmar com o dev se quer commit direto em `master` (fork pessoal) ou branch + PR, e então rodar
  `/cs:ship`.
- [x] **Passo 3:** *(O aparelho roda o APK do commit `dc797dd`, último commit de código.)* conferir que o aparelho roda o APK commitado.

  Rodar: `adb shell dumpsys package $PKG | grep -E "versionName|lastUpdateTime"`
  Expected: `lastUpdateTime` igual ao horário do último INSTALL da Tarefa 12.
