Card: — (projeto pessoal, sem board)
Status: em revisão — PR #1, 2026-12-09

# Seleção de driver Vulkan (Turnip) no Android

## Problema

O S23 Ultra (Adreno 740) com o driver proprietário da Qualcomm (`0x802a4000`, Vulkan 1.3.128) já exigiu
workaround: perda do cull mode/front face dinâmico após `vkCmdBindVertexBuffers2` (issue #67, commit `dd9c2da`),
em `port/sdk/d3d/vulkan_backend.cpp:778-781`. O mesmo driver tem blend dinâmico (EDS3) quebrado, motivo de o
Android forçar blend estático (`vulkan_backend.cpp:955-959`).

O dev observa que o jogo roda muito bem com Turnip (Mesa) carregado como driver customizado. Hoje não há como
usar outro driver: o port abre sempre o loader do sistema.

## Objetivo

No launcher Android, poder **importar** um pacote de driver no formato AdrenoTools (`.zip` com `meta.json`) e
**escolher** entre "System driver" e os drivers importados. O jogo e o prewarm passam a usar o driver escolhido, e o
cache de pipelines acompanha a troca. Pronto = o jogo roda no S23 Ultra com o Turnip escolhido e volta ao driver do
sistema quando o dev seleciona "System".

Fora de escopo: Linux/Windows/macOS; baixar drivers de dentro do app; empacotar um driver no APK; seleção por
jogo/perfil; remover workarounds Qualcomm; limpeza geral de código fora dos arquivos tocados.

## Estado atual (com evidência)

**No Android, o Vulkan do jogo e do prewarm é aberto num único ponto:**
- `port_vk_load_library()` faz `dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL)` no Android —
  `port/sdk/runtime/vulkan_host_linux.c:8-11`. Contrato em `port/sdk/d3d/vulkan_host.h:14-22`. O mesmo arquivo
  serve o macOS (`port/build/CMakeLists.txt:242-246`, ramo `__APPLE__` em `vulkan_host_linux.c:12-13`).
- Único chamador no Android: o backend, `vulkan_backend.cpp:1974-1985`. O `desktop_prewarm.c` não compila no
  Android (`port/sdk/runtime/desktop_prewarm.c:3`).
- O `:prewarm` chega ao backend por `PipelinePrewarm.compileChunk` (`PrewarmService.java:104`) →
  `entry_android.c:101-104` → backend.
- O backend descarrega o loader no destroy (`vulkan_backend.cpp:2165`), inclusive na falha de init (`:2043`).
- A mensagem de loader ausente cita `libvulkan.so.1` também no Android (`vulkan_backend.cpp:1976-1982`).
- O log do backend imprime o driver como número: `driver=%u/0x%08x` (`vulkan_backend.cpp:2060-2063`).

**O probe do launcher abre o Vulkan por outro caminho:**
- `libhalo3_settings` linka `vulkan` (DT_NEEDED) — `CMakeLists.txt:412-414` — e `prewarm_probe.cpp` chama
  `vkCreateInstance` etc. estaticamente (`port/packaging/android/prewarm_probe.cpp:39-51`). Roda no processo do
  launcher (`LauncherModel.java:238`, via `PipelinePrewarm.java:7,16`).
- A identidade do driver (vendorID, deviceID, driverVersion, pipelineCacheUUID — `prewarm_probe.cpp:116-118`)
  entra no stamp (`:167-169`), comparado com o cache em `:171-176`. É memoizada por processo em
  `static Driver drivers[3]` (`:154-156`). As mensagens de erro são fixas (`:51`, `:62`).
- `libhalo3_settings` também é carregada no `:game` (`DisplayResolutions.java:10`, chamada a partir de
  `Halo3GameActivity.java:67`) e no `:prewarm` (`PipelinePrewarm.java:7`). Ou seja, o DT_NEEDED põe a
  `libvulkan.so` do sistema nos três processos.
- `PipelinePrewarm.compile` (`entry_android.c:68-70`) é exportado mas não tem chamador Java — só `compileChunk` é
  usado.

**O cache do jogo já se protege de driver trocado:** `create_pipeline_cache` descarta o cache quando vendor,
device ou UUID não batem (`vulkan_backend.cpp:1894-1905`).

**Reaproveitamento de processos:**
- `:game`: se o processo ainda vive, o jogo não é recriado (`g_started`, `entry_android.c:199-208`); o env novo é
  aplicado mas o Vulkan já foi aberto. `Os.setenv` só roda quando o extra existe (`Halo3GameActivity.java:21-22`).
- `:prewarm`: o launcher manda `MSG_EXIT` e espera a morte do processo por até 2 s (`LauncherModel.java:204-208`);
  `System.loadLibrary("halo3")` roda a cada `runChunk` (`PrewarmService.java:95`).

**Precedentes:** env do launcher para o nativo via extra do Intent + `Os.setenv` (`Halo3GameActivity.java:18-33`,
Intent em `Halo3LauncherActivity.java:274-277`); parâmetros do `:prewarm` via `Bundle` (`LauncherModel.java:151-159`,
lidos em `PrewarmService.java:96-103`). UI: helper `choice` com `Spinner` (`Halo3LauncherActivity.java:419-433`),
seletor de shader pack (`:447-460`), botão "Import shader pack" (`:491`), `ini.save()` (`:534`) e
`prefs...putBoolean("auto")` (`:536`). Import: `.tmp` + validação + `ATOMIC_MOVE` (`LauncherModel.java:359-379`).

**Build/empacotamento:** `extractNativeLibs="false"` (`AndroidManifest.xml:6`); só `libhalo3.so` e
`libhalo3_settings.so` entram no APK (`package.sh:149-152`); Java compilado com `javac` direto, sem suíte de testes
(`package.sh:143-145`). API mínima 28 (`aarch64-linux-android.cmake:18`, `CMakeLists.txt:408-410`). `libhalo3` é
linkada por `link-stage1.sh` com grupos de objetos fixos (`CMakeLists.txt:396-399`), `--allow-multiple-definition`,
CRT própria e version script que exporta poucos símbolos (`link-stage1.sh:177-178`, `:196-202`). Terceiros ficam
em `port/third_party/` (`recastnavigation`, `CMakeLists.txt:369`).

**Detecção de vendor no backend:** `is_qualcomm` = `driverID == QUALCOMM_PROPRIETARY || vendorID == 0x5143`
(`vulkan_backend.cpp:775-776`). Turnip reporta vendorID `0x5143`, então o workaround de cull (`:781`) continua
ativo. Já `xenos_scalar_addresses` exige o driverID proprietário (`:801`) e fica desligado sob Turnip.

## Decisões

1. **Carregar o driver com libadrenotools** (bylaws/libadrenotools, BSD-2), vendorizada em
   `port/third_party/libadrenotools` e linkada **só na `libhalo3`**. No ramo `__ANDROID__`,
   `port_vk_load_library()` chama `adrenotools_open_libvulkan(..., ADRENOTOOLS_DRIVER_CUSTOM, ...)` quando há
   driver selecionado; senão mantém o `dlopen("libvulkan.so")`. A interface `vulkan_host.h` não muda.
   - *Por quê:* é o caminho para o qual os pacotes Turnip "AdrenoTools" são feitos (mesmo `meta.json`), resolve o
     namespace do linker do Android e é usado em produção por emuladores.
   - *Alternativa descartada:* `dlopen` direto do `.so` do Turnip + `vk_icdGetInstanceProcAddr`. Pula o loader e
     depende de cada build só usar libs públicas do NDK.
   - *Risco:* entrar no link do `link-stage1.sh` (grupo de objetos novo, CRT própria). Validado no spike (decisão 6).

2. **O launcher nunca carrega um driver customizado.** O probe continua no processo do launcher, mas:
   - com "System", abre o loader do sistema como hoje;
   - com driver customizado, **não abre Vulkan**: a identidade do driver é o `file_identity` (já existe em
     `prewarm_probe.cpp:22-30`) do `.so` do driver + do `meta.json`. A compatibilidade real é checada pelo backend no
     `:prewarm`, e uma falha volta como erro do prewarm.
   - A memo `drivers[3]` passa a ser chaveada também pelo driver selecionado e pela identidade do arquivo, para que
     reimportar um driver com o mesmo nome invalide o cache.
   - *Por quê:* cada `adrenotools_open_libvulkan` cria um namespace novo que não descarrega; alternar drivers no
     processo longo do launcher acumularia drivers e estado global das hook libs. Assim a adrenotools fica só na
     `libhalo3`, sem segunda cópia na `libhalo3_settings`.
   - *Alternativa descartada:* mover o probe para o `:prewarm`. Isola o driver, mas obriga subir um processo e
     carregar a `libhalo3` a cada abertura do launcher, mesmo com cache quente.

3. **A `libhalo3_settings` deixa de linkar `vulkan`** e passa a fazer `dlopen("libvulkan.so")` só dentro do probe
   com "System". Assim o loader do sistema não é mapeado no `:game` nem no `:prewarm` antes da adrenotools.

4. **Como a seleção chega a cada processo** (o caminho absoluto do diretório do driver, ou vazio para "System"):
   - `:game`: extra do Intent → `Os.setenv("HALO3_VULKAN_DRIVER", ...)`; com "System", `Os.unsetenv` explícito.
   - `:prewarm`: campo novo no `Bundle` e argumento novo de `compileChunk`, aplicado a **cada** chamada (não só no
     primeiro `loadLibrary`).
   - `port_vk_load_library()` lê a seleção na hora de abrir o loader.
   - Ao salvar um driver diferente com o `:game` vivo, o launcher avisa que o jogo em segundo plano será fechado e
     encerra o processo `:game` (mesmo UID). Senão o próximo "Play" reaproveitaria o driver antigo
     (`entry_android.c:199-208`).

5. **O cache de pipelines é reconstruído ao trocar de driver**, sem cache separado por driver. Trocar de ida e
   volta recompila toda vez. Aceito para não mexer no nome nem no formato do cache; o backend já descarta cache de
   outro driver (`vulkan_backend.cpp:1894-1905`).

6. **Spike primeiro: hook libs e `extractNativeLibs`.** O APK usa `extractNativeLibs="false"`, então as hook libs
   da adrenotools não existem em disco no `nativeLibraryDir`. A ideia é empacotá-las e dar ao `hookLibDir` um
   diretório real (ex.: copiadas para `noBackupFilesDir`) sem mudar `extractNativeLibs`, para não duplicar a
   `libhalo3.so` no armazenamento. O spike também valida o link da adrenotools no `link-stage1.sh` e o
   `MESA_SHADER_CACHE_DIR` para um diretório gravável (sem ele o cache de shaders do Turnip fica desligado). Se
   algum desses só funcionar mudando a estrutura do APK, a decisão volta para o dev.

7. **Armazenamento:** cada driver importado é extraído em `noBackupFilesDir/drivers/<nome-sanitizado>/`. A seleção
   fica em `SharedPreferences` (precedente `prefs` "auto"), não no `halo3.ini`, porque é conceito só do launcher
   Android. Valor ausente/"system" = comportamento atual.

8. **Falha do driver customizado não cai silenciosamente no do sistema.** Se `adrenotools_open_libvulkan` falhar ou
   o backend recusar o dispositivo, o launcher mostra erro com o nome do driver e a instrução para voltar a
   "System driver".

9. **Workarounds Qualcomm continuam ativos sob Turnip** (mesmo `vendorID`). Restringir por `driverID` fica para
   depois, com medição. O backend não muda, exceto a mensagem do item M-2.

10. **Validação do import:**
    - aceitar só `.zip` com `meta.json` válido (`schemaVersion`, `name`, `libraryName`);
    - `libraryName` tem de ser nome simples (sem `/` nem `..`) e existir no zip;
    - extrair só entradas sem path traversal e sem caminho absoluto, com limite de tamanho total;
    - usar `.tmp` + rename atômico, como em `importPack`.

## Segurança

Entrada externa: o zip vem do usuário via document picker e traz código nativo que será carregado no processo do
jogo. O risco é aceito por definição (o dev escolhe o driver), mas o import precisa impedir **zip slip**, limitar o
tamanho extraído e rejeitar `libraryName` com separadores (decisão 10). Nenhum dado sensível envolvido; nada é
baixado da rede.

## Melhorias no código tocado

Escopo limitado aos arquivos que esta entrega já altera, para não ampliar conflitos no rebase do upstream.

Conferido sem vazamento real:
- `probe_driver` destrói a instância em todos os caminhos após criá-la (`prewarm_probe.cpp:50-51`, `:121`).
- O backend descarrega o loader no destroy e na falha de init (`vulkan_backend.cpp:2165`, `:2043`).
- `importPack` usa try-with-resources e apaga o `.tmp` no `finally` (`LauncherModel.java:371-378`).

Incluídas na entrega:
- **M-1** Remover o JNI morto `PipelinePrewarm.compile` (`entry_android.c:68-96`) e sua declaração
  (`PipelinePrewarm.java:17`). Não tem chamador e, se fosse usado, rodaria o backend — e o driver customizado —
  dentro do processo do launcher, contra a decisão 2.
- **M-2** A mensagem de loader ausente (`vulkan_backend.cpp:1976-1982`) passa a citar `libvulkan.so` no Android, ou
  o driver customizado que falhou (alimenta o CA-6). Os comentários desatualizados em `vulkan_host.h:5-7` e
  `vulkan_host_linux.c:1-3` são atualizados junto.
- **M-3** As mensagens fixas do probe (`prewarm_probe.cpp:51`, `:62`) passam a citar o driver quando ele não é o do
  sistema.

Cuidado novo trazido por esta entrega (não é bug atual):
- **M-4** O handle da adrenotools é liberado pelo mesmo `port_vk_unload_library`, e os diretórios temporários e de
  hooks não crescem a cada abertura do jogo ou do prewarm.

## Critérios de aceite

- CA-1 `[manual]` Em Settings existe um seletor "Vulkan driver" com "System driver" (padrão) e cada driver
  importado (pelo `name` do `meta.json`), além de um botão "Import driver".
- CA-2 `[manual]` Importar `Banners-Turnip v27.0.0-20261126-r2` (ou o r3) no S23 Ultra mostra o driver na lista.
- CA-3 `[manual]` Com Turnip selecionado, o launcher roda "Preparing graphics..." e o jogo abre; o log do backend
  mostra `driver=18/` (`VK_DRIVER_ID_MESA_TURNIP`).
- CA-4 `[manual]` Com Turnip, uma partida de campanha e uma de multiplayer no Performance pack renderizam sem
  texturas ausentes nem personagens transparentes (regressão do #67).
- CA-5 `[manual]` Voltar para "System driver" reconstrói o cache e o jogo volta ao driver Qualcomm (log com
  `driver=8/`).
- CA-6 `[manual]` Com o driver selecionado apagado ou falhando ao abrir, o launcher mostra erro com o nome do driver
  e a instrução para voltar a "System driver"; o jogo não abre com outro driver.
- CA-7 `[manual]` O dev importa zips montados para o teste (sem `meta.json`, `libraryName` com `/`, `libraryName`
  ausente do zip, entrada `../x.so`). Cada um é rejeitado com mensagem e nada fica em `noBackupFilesDir/drivers`.
  *(Rebaixado de `[unit]` por decisão do dev: o repo não tem suíte Java.)*
- CA-8 `[manual]` Com o jogo em segundo plano, trocar o driver em Settings avisa e fecha o jogo; o próximo "Play"
  usa o driver novo (confere no log).
- CA-9 `[manual]` Reimportar uma versão diferente de um driver com o mesmo nome dispara novo "Preparing graphics..."
  na mesma sessão do launcher.
- CA-10 `[manual]` Linux, Windows e macOS: build inalterado (mudança só no ramo `__ANDROID__`).

## Driver para teste

O S23 Ultra é Adreno 740 (A7xx); "Gen8" é o suporte a A8xx e não importa para este aparelho. O "v27.0.0-R2" que o
dev usa corresponde a **The412Banner/Banners-Turnip `v27.0.0-20261126-r2`** (Mesa main, A6xx/A7xx, formato
AdrenoTools). Há um **r3** com variante "Samsung One UI" para Adreno 740, que corrige flicker de UI — candidato a
testar também. Alternativas: whitebelyash/AdrenoToolsDrivers, K11MCH1/AdrenoToolsDrivers.

## Riscos

- **Spike da decisão 6** (hook libs, link no `link-stage1.sh`, cache de shaders do Mesa) — maior incógnita técnica.
- **Rebase do upstream:** concentrar a mudança em `vulkan_host_linux.c`, `prewarm_probe.cpp`, `entry_android.c`,
  launcher Java, `package.sh` e CMake.
- **Original (Xenos) pack sob Turnip:** não testado; `xenos_scalar_addresses` fica desligado
  (`vulkan_backend.cpp:801`). O alvo é o Performance pack.
- **Assinatura:** o APK continua assinado com o mesmo debug keystore, senão o save é perdido (ver memória do
  projeto).

## Dúvidas em aberto

Nenhuma.
