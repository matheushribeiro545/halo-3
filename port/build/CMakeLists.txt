# Host build of the game source (tu/ and include/) for PC, against the Xbox SDK API that port/sdk implements.
#
#   cmake -S port/build -B build-pc/windows -G Ninja --toolchain port/build/toolchains/x86_64-windows-msvc.cmake
#   cmake -S port/build -B build-pc/linux   -G Ninja --toolchain port/build/toolchains/x86_64-linux-gnu.cmake
#   cmake -S port/build -B build-pc/android -G Ninja --toolchain port/build/toolchains/aarch64-linux-android.cmake
#   ninja -C build-pc/windows -k 0
#
# Stage 1: every unit in tu/ compiles directly against include/; the SDK is declared by the port's clean-room headers
# (port/sdk/xbox-api/include: no XDK on the build machine), with port/sdk overrides ahead of them.
# -DHALO3_XDK_HEADERS=ON compiles against an XDK install (XDK_DIR) instead, only to A/B the objects.
cmake_minimum_required(VERSION 3.24)
# The game is a retail (NDEBUG) build: the release DLL runtime, so no _DEBUG (which would turn on the SDK's debug-only
# inline code, e.g. d3d9.h's PIX methods).
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
# Optimized with debug information by default (-O2 -g); configure with -DCMAKE_BUILD_TYPE=Debug for -O0.
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()
project(halo3_pc C CXX)

# Every target, in every configuration (directory options come before the targets' own, so the game's
# -U__SSE__ -U__SSE2__ -U__MMX__ below still hide SSE from the Xbox headers' preprocessor):
#   - code generation for 32-bit x86 with SSE2: scalar float math in SSE registers, each operation rounded to float or
#     double as the Xbox's FPU does (x87 keeps 80-bit intermediates), and the VMX128 helpers (port/sdk/vmx) inlined as
#     SSE code;
#   - the semantics the decompiled PowerPC code relies on, whatever the optimizer: pointer casts between unrelated
#     types (-fno-strict-aliasing), wrapping signed arithmetic (-fwrapv), null checks the optimizer must keep
#     (-fno-delete-null-pointer-checks), and a defined value in every local before its first store
#     (-ftrivial-auto-var-init=zero): the Xbox code zeroes vectors as v ^ v of an unset v, which PowerPC computes as 0
#     but an optimizer may fold to anything (GAME-CHANGES F89).
add_compile_options(-fno-strict-aliasing -fwrapv -fno-delete-null-pointer-checks
                    -ftrivial-auto-var-init=zero)
if(HALO3_PORT_ARCH STREQUAL "aarch64")
  set(halo3_lto_default OFF)
  add_compile_options(-ffp-contract=off -fno-omit-frame-pointer)
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
else()
  set(halo3_lto_default ON)
  add_compile_options(-msse2 -mfpmath=sse)
endif()
option(HALO3_THINLTO "Enable ThinLTO (-flto=thin) for optimized builds" ${halo3_lto_default})
if(HALO3_PORT_TARGET STREQUAL "android" AND HALO3_THINLTO)
  message(FATAL_ERROR "Android uses separate game and NDK compiler versions. Set HALO3_THINLTO=OFF.")
endif()
if(HALO3_THINLTO AND NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
  add_compile_options(-flto=thin)
endif()

get_filename_component(HALO3_REPO "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(HALO3_PORT "${HALO3_REPO}/port")
option(HALO3_REPRODUCIBLE "Normalize embedded source paths for deterministic builds" OFF)
if(HALO3_REPRODUCIBLE)
  add_compile_options("-ffile-prefix-map=${HALO3_REPO}=.")
endif()
# The Xbox SDK API the game is compiled against: clean-room declarations of exactly what the game and port/sdk use,
# ABI- and code-identical to the XDK's: every object compiles to the same bytes (port/sdk/xbox-api/README.md).
set(HALO3_SDK_HEADERS "${HALO3_PORT}/sdk/xbox-api/include" CACHE PATH "Clean-room Xbox 360 SDK headers")
option(HALO3_XDK_HEADERS "Compile against the XDK headers in XDK_DIR instead of HALO3_SDK_HEADERS (A/B checks)" OFF)
set(HALO3_RETAIL_PE "${HALO3_REPO}/local/reference/default.pe" CACHE FILEPATH
  "The retail image, loaded (indexed by RVA): the stage-1 link poisons data stubs that have retail values")
if(HALO3_XDK_HEADERS)
  set(XDK_DIR "${HALO3_REPO}/local/xdk/XDK" CACHE PATH "Xbox 360 XDK (headers only; from the owner's install)")
  if(NOT EXISTS "${XDK_DIR}/include/xbox/xtl.h")
    message(FATAL_ERROR "XDK headers not found under ${XDK_DIR}/include/xbox")
  endif()
  set(halo3_sdk_headers "${XDK_DIR}/include/xbox")
  set(halo3_crt_intrin "${XDK_DIR}/Source/crt/intrin.h")
  set(halo3_sdk_define)
else()
  if(NOT EXISTS "${HALO3_SDK_HEADERS}/xtl.h")
    message(FATAL_ERROR "clean-room SDK headers not found under ${HALO3_SDK_HEADERS}")
  endif()
  set(halo3_sdk_headers "${HALO3_SDK_HEADERS}")
  set(halo3_crt_intrin "${HALO3_SDK_HEADERS}/intrin.h")
  set(halo3_sdk_define PORT_ZERO_XDK=1)
endif()
if(NOT DEFINED HALO3_PORT_TARGET)
  message(FATAL_ERROR "use a toolchain file from port/build/toolchains")
endif()

# The game and the SDK headers see a big-endian PowerPC Xbox: the target's x86 macros are removed and the PPC ones
# defined. __stdcall is dropped: PowerPC has one calling convention, and the game redeclares SDK functions without it.
# __forceinline becomes plain inline: the Xbox build inlines some __forceinline functions defined in one unit into
# callers in other units (link-time code generation); as plain inline functions, the unit that defines and uses one
# emits a shared copy that the other units link to.
# _STATIC_CPPLIB: the C++ library is linked statically (the Xbox has no C++ runtime DLL, and the port links none): on
# Windows the DLL C runtime defines _DLL, and a unit that reads the C++ library headers before xtl.h sets _XBOX_VER
# would otherwise declare that library imported from msvcp*.dll, an import nothing resolves (port/sdk/runtime/
# stl_throw.cpp: std::char_traits<char>::length). The SDK headers' own yvals.h says the same, but only after
# crtdefs.h has chosen the import macros. No effect where _DLL is not defined (Linux).
set(halo3_defines _M_PPC=1 _M_PPCBE _XBOX XBOX NDEBUG _WIN32 _Complex=_cplx_arg __stdcall= _stdcall=
    __forceinline=inline _STATIC_CPPLIB
    "PORT_XDK_CRT_INTRIN_H=\"${halo3_crt_intrin}\"" ${halo3_sdk_define})
set(halo3_flags
    -fms-extensions -fms-compatibility -fms-compatibility-version=14 -fno-builtin -nobuiltininc
    -U_M_X64 -U_M_AMD64 -U_M_IX86 -U__x86_64__ -U__i386__ -U_X86_ -U__SSE__ -U__SSE2__ -U__MMX__
    -Wno-everything -ferror-limit=0 -fno-caret-diagnostics -fdiagnostics-show-option
    # No unit uses dynamic_cast, typeid, try or catch, and the retail build has no C++ exceptions. Without them
    # the MS ABI also needs no "largest" COMDATs (vftables with RTTI) or EH funclets, which ELF cannot express.
    -fno-rtti -fno-exceptions
    # A load or store through a pointer assumes at most 4-byte alignment (objects keep their declared alignment). The
    # Xbox moves vector data with lvx / stvx, which never fault, and the code reaches vectors through
    # pointers to storage the PC build does not lay out 16-aligned (float arrays, 12-byte points, pooled objects);
    # assuming the type's 16 made those accesses movaps, which faults (GAME-CHANGES F92).
    -fmax-type-align=4
    # Neutralize Xbox 360 MSVC decompilation hints (__assume(0) on switch defaults) so Clang keeps switch bounds checks.
    "SHELL:-include ${HALO3_PORT}/sdk/include/port_game_compat.h")
if(HALO3_PORT_ARCH MATCHES "^(x86_64|aarch64)$")
  list(APPEND halo3_defines HALO3_64BIT=1)
endif()
if(HALO3_PORT_TARGET STREQUAL "android")
  set(halo3_game_triple aarch64-pc-windows-msvc-elf)
  # Uncapped simulation measures frame deltas with QPC. Exclude time spent in
  # the background from that clock while host I/O and GPU deadlines keep ticking.
  set_property(SOURCE "${HALO3_REPO}/tu/blamlibxbox/main_time.cpp" APPEND PROPERTY
    COMPILE_DEFINITIONS QueryPerformanceCounter=port_android_frame_counter)
  find_program(HALO3_ANDROID_GAME_CLANG NAMES clang-22 clang NO_CMAKE_FIND_ROOT_PATH REQUIRED)
  set(halo3_abi_check "${CMAKE_CURRENT_BINARY_DIR}/android-game-abi.cpp")
  file(WRITE "${halo3_abi_check}"
    "static_assert(sizeof(long)==4 && sizeof(void*)==8 && sizeof(wchar_t)==2);\n"
    "#ifndef __ELF__\n#error Expected ELF\n#endif\nvoid port_abi_check() {}\n")
  execute_process(COMMAND "${HALO3_ANDROID_GAME_CLANG}" --target=${halo3_game_triple}
    -c "${halo3_abi_check}" -o "${halo3_abi_check}.o"
    RESULT_VARIABLE halo3_abi_result ERROR_VARIABLE halo3_abi_error)
  if(NOT halo3_abi_result STREQUAL "0")
    message(FATAL_ERROR "Set HALO3_ANDROID_GAME_CLANG to Clang with ARM64 MS-ABI ELF support (verified with Clang 22).\n${halo3_abi_error}")
  endif()
  # The Windows driver rejects -fPIC even for ELF. Set the ELF PIC mode in cc1.
  # Emulated TLS also handles game declarations fixed to local-exec for the
  # desktop executables and Android releases before API 29.
  list(APPEND halo3_flags --target=${halo3_game_triple} -ffixed-x18 -femulated-tls
    "SHELL:-Xclang -mrelocation-model -Xclang pic -Xclang -pic-level -Xclang 2"
    "SHELL:-include ${HALO3_PORT}/sdk/include/port_seh.h")
endif()
if(HALO3_PORT_TARGET STREQUAL "macos")
  if(HALO3_THINLTO)
    message(FATAL_ERROR "The Mach-O stage-1 link requires native objects. Set HALO3_THINLTO=OFF.")
  endif()
  add_compile_options(-mcpu=apple-m1)
  list(APPEND halo3_flags --target=aarch64-pc-windows-msvc-macho -fno-autolink -ffixed-x18 -femulated-tls
    "SHELL:-Xclang -mrelocation-model -Xclang pic -Xclang -pic-level -Xclang 2"
    "SHELL:-include ${HALO3_PORT}/sdk/include/port_seh.h")
  list(APPEND halo3_defines HALO3_MACHO=1)
endif()
if(HALO3_PORT_TARGET STREQUAL "linux")
  # The game code needs the MS C++ ABI; on Linux it is compiled for <arch>-pc-windows-msvc-elf (MS ABI, ELF objects),
  # while the port runtime stays <arch>-linux-gnu. The later --target wins over the toolchain's.
  # SEH (__try) has no Linux runtime: port/sdk/include/port_seh.h maps it to plain blocks.
  if(HALO3_PORT_ARCH STREQUAL "x86_64")
    list(APPEND halo3_flags "SHELL:-Xclang -mrelocation-model -Xclang pic -Xclang -pic-level -Xclang 2")
    list(APPEND halo3_flags --target=x86_64-pc-windows-msvc-elf "SHELL:-include ${HALO3_PORT}/sdk/include/port_seh.h")
  else()
    list(APPEND halo3_flags --target=i686-pc-windows-msvc-elf "SHELL:-include ${HALO3_PORT}/sdk/include/port_seh.h")
  endif()
endif()

# Search order: port overrides, the game's headers, case forwarders (and the base for the XDK-relative
# <../../Source/crt/intrin.h>), decompiler types, then the SDK headers.
set(halo3_includes
    "${HALO3_PORT}/sdk/include"
    "${HALO3_REPO}/include")
set(halo3_system_includes
    "${HALO3_PORT}/sdk/xdk-compat/include/xbox"
    "${HALO3_REPO}/metadata/judge-inputs"
    "${halo3_sdk_headers}")

if(HALO3_PORT_ARCH MATCHES "^(x86_64|aarch64)$")
  list(APPEND halo3_defines HALO3_BOTS_ENABLED=1)
endif()
file(GLOB_RECURSE halo3_units RELATIVE "${HALO3_REPO}" CONFIGURE_DEPENDS "${HALO3_REPO}/tu/*.cpp")
list(SORT halo3_units)
include("${HALO3_PORT}/build/bot-hooks.cmake")
set(halo3_sources)
foreach(unit IN LISTS halo3_units)
  set(path "${HALO3_REPO}/${unit}")
  file(STRINGS "${path}" unit_flags REGEX "^// @flags" LIMIT_COUNT 1)
  if(HALO3_PORT_ARCH MATCHES "^(x86_64|aarch64)$" AND unit MATCHES "/(life_cycle_manager|network_session_membership|network_session_interface|network_session_parameters|network_session_host|simulation_watcher|simulation_world|player_control|damage|device_controls|game_state|players|multiplayer_game_hopper|gui_screen_pregame_lobby|gui_player_select_screen_widget|c_gui_text_widget)\\.cpp$")
    bot_game_source("${unit}" "${path}" path)
  endif()
  list(APPEND halo3_sources "${path}")
  # Per-unit compiler flags from the unit's `// @flags` line: /TC compiles it as C, /J makes char unsigned.
  if(unit_flags MATCHES " /TC( |$)")
    set_source_files_properties("${path}" PROPERTIES LANGUAGE C)
  endif()
  if(unit_flags MATCHES " /J( |$)")
    set_property(SOURCE "${path}" APPEND PROPERTY COMPILE_OPTIONS -funsigned-char)
  endif()
endforeach()
list(LENGTH halo3_sources halo3_unit_count)
message(STATUS "halo3: ${halo3_unit_count} units, target ${HALO3_PORT_TARGET}")

# The game's inline functions other units call (cross-unit-inline.txt): kept out of line in their defining unit, so an
# optimized build still emits the copy the other units link to. A response file (written here, at configure time) keeps
# the MS-mangled names away from the shell; every unit depends on it.
file(STRINGS "${HALO3_PORT}/build/cross-unit-inline.txt" halo3_cross_unit_inline REGEX "^[^#]")
set(halo3_cross_unit_inline_rsp "${CMAKE_BINARY_DIR}/cross-unit-inline.rsp")
set(halo3_rsp_text "")
foreach(name IN LISTS halo3_cross_unit_inline)
  string(APPEND halo3_rsp_text "-mllvm \"-force-attribute=${name}:noinline\"\n")
endforeach()
file(WRITE "${halo3_cross_unit_inline_rsp}.new" "${halo3_rsp_text}")
configure_file("${halo3_cross_unit_inline_rsp}.new" "${halo3_cross_unit_inline_rsp}" COPYONLY) # rewritten only when it changes
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${HALO3_PORT}/build/cross-unit-inline.txt")
if(halo3_cross_unit_inline)
  list(APPEND halo3_flags "@${halo3_cross_unit_inline_rsp}")
endif()

if(HALO3_PORT_ARCH MATCHES "^(x86_64|aarch64)$")
  set_property(SOURCE "${HALO3_REPO}/tu/blamlibxbox/main_game.cpp" APPEND PROPERTY COMPILE_OPTIONS
               -include "${HALO3_PORT}/sdk/bots/map_hook.h")
  set_property(SOURCE "${CMAKE_BINARY_DIR}/bot-sources/tu/blamlibxbox/players.cpp" APPEND PROPERTY COMPILE_OPTIONS
               -include "${HALO3_PORT}/sdk/bots/activation_hook.h")
endif()

add_library(halo3_game OBJECT ${halo3_sources})
if(halo3_cross_unit_inline)
  set_source_files_properties(${halo3_sources} PROPERTIES OBJECT_DEPENDS "${halo3_cross_unit_inline_rsp}")
endif()
target_compile_definitions(halo3_game PRIVATE ${halo3_defines})
target_compile_options(halo3_game PRIVATE ${halo3_flags})
target_include_directories(halo3_game PRIVATE ${halo3_includes})
target_include_directories(halo3_game SYSTEM PRIVATE ${halo3_system_includes})

# The port's own code (port/sdk): host code for the toolchain's target, never the Xbox SDK headers. A file named
# *_windows.c, *_linux.c, and *_android.c select the host. Android also uses the
# listed Linux implementations that expose POSIX services.
file(GLOB halo3_runtime_sources CONFIGURE_DEPENDS "${HALO3_PORT}/sdk/*/*.c")
list(FILTER halo3_runtime_sources EXCLUDE REGEX "_(windows|linux|android|macos)\\.c$")
file(GLOB halo3_runtime_target_sources CONFIGURE_DEPENDS "${HALO3_PORT}/sdk/*/*_${HALO3_PORT_TARGET}.c")
list(APPEND halo3_runtime_sources ${halo3_runtime_target_sources})
if(HALO3_PORT_TARGET STREQUAL "android")
  # Android currently uses the game's original glyph atlas.
  list(REMOVE_ITEM halo3_runtime_sources "${HALO3_PORT}/sdk/runtime/hd_font.c")
  foreach(source IN ITEMS audio/audio kernel/fibers kernel/kernel kernel/minidump kernel/storage kernel/time
      online/lan online/live runtime/config runtime/crash runtime/crt runtime/gpu_host
      runtime/libc_msabi runtime/ms_printf runtime/vulkan_host xam/locale xhv/xhv_capture)
    list(APPEND halo3_runtime_sources "${HALO3_PORT}/sdk/${source}_linux.c")
  endforeach()
  set(halo3_android_glue "${ANDROID_NDK}/sources/android/native_app_glue")
  list(APPEND halo3_runtime_sources "${halo3_android_glue}/android_native_app_glue.c")
endif()
if(HALO3_PORT_TARGET STREQUAL "macos")
  enable_language(OBJCXX)
  foreach(source IN ITEMS audio/audio kernel/fibers kernel/kernel kernel/minidump kernel/storage kernel/time
      online/lan online/live runtime/config runtime/crash runtime/crt runtime/gpu_host runtime/libc_msabi
      runtime/ms_printf runtime/vulkan_host xam/locale xhv/xhv_capture)
    list(APPEND halo3_runtime_sources "${HALO3_PORT}/sdk/${source}_linux.c")
  endforeach()
  list(APPEND halo3_runtime_sources "${HALO3_PORT}/sdk/runtime/optional_android.c")
  file(GLOB macos_runtime CONFIGURE_DEPENDS "${HALO3_PORT}/sdk/runtime/*_macos.mm")
  list(APPEND halo3_runtime_sources ${macos_runtime})
  if(macos_runtime)
    set_source_files_properties(${macos_runtime} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  endif()
endif()
add_library(halo3_runtime OBJECT ${halo3_runtime_sources})
if(HALO3_PORT_TARGET STREQUAL "android")
  target_include_directories(halo3_runtime PRIVATE "${halo3_android_glue}"
                                                   "${HALO3_PORT}/third_party/libadrenotools/include")
endif()
# Some compiler caches omit C23 #embed inputs from their direct-mode cache key.
foreach(face IN ITEMS halo3 halo3_tvnord)
  set(otf "${HALO3_PORT}/data/fonts/${face}.otf")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${otf}")
  file(SHA256 "${otf}" digest)
  list(APPEND hd_font_digests "PORT_${face}_DIGEST=${digest}")
endforeach()
set_source_files_properties("${HALO3_PORT}/sdk/runtime/hd_font.c"
  PROPERTIES COMPILE_OPTIONS -std=c23 COMPILE_DEFINITIONS "${hd_font_digests}")
if(HALO3_THINLTO AND NOT CMAKE_BUILD_TYPE STREQUAL "Debug" AND HALO3_PORT_TARGET STREQUAL "windows")
  # crt_windows.c / crt_divide.c define symbols emitted by LLVM lowering after LTO (_fltused, _tls_index,
  # __atomic_*, __chkstk) and the PE .tls directory (_tls_used); entry_windows.c uses .CRT$XI*/XC* sentinels.
  set_source_files_properties(
    "${HALO3_PORT}/sdk/runtime/crt_windows.c"
    "${HALO3_PORT}/sdk/runtime/crt_divide.c"
    "${HALO3_PORT}/sdk/runtime/entry_windows.c"
    PROPERTIES COMPILE_OPTIONS -fno-lto)
endif()
option(HALO3_RELEASE_BUILD "Hide debug/developer-only Guide settings and CLI options" OFF)
include("${HALO3_PORT}/tools/keycaps.cmake")
if(CMAKE_BUILD_TYPE STREQUAL "Release" OR HALO3_RELEASE_BUILD)
  target_compile_definitions(halo3_runtime PRIVATE HALO3_RELEASE_BUILD=1)
endif()
if(HALO3_PORT_ARCH MATCHES "^(x86_64|aarch64)$")
  target_compile_definitions(halo3_runtime PRIVATE HALO3_64BIT=1)
endif()
if(HALO3_PORT_ARCH STREQUAL "x86_64")
  target_compile_options(halo3_runtime PRIVATE -Wall -Wextra -Werror)
endif()
target_compile_options(halo3_runtime PRIVATE -fms-extensions -fno-builtin -include "${HALO3_PORT}/sdk/runtime/port_abi.h")
if(HALO3_PORT_TARGET STREQUAL "linux")
  # The game's MS-ABI code keeps the stack 4-byte aligned; the System V ABI promises 16. Host code realigns on entry.
  target_compile_options(halo3_runtime PRIVATE -mstackrealign)
  if(HALO3_PORT_ARCH STREQUAL "x86_64")
    set_property(TARGET halo3_runtime PROPERTY POSITION_INDEPENDENT_CODE ON)
  endif()
  # Only the host ABI sees FreeType's headers. The shared library is optional at run time.
  find_path(HALO3_FREETYPE_INCLUDE_DIR ft2build.h PATH_SUFFIXES freetype2 REQUIRED)
  set_source_files_properties("${HALO3_PORT}/sdk/runtime/hd_font_linux.c"
    PROPERTIES INCLUDE_DIRECTORIES "${HALO3_FREETYPE_INCLUDE_DIR}")
endif()

# Load-time data conversion (port/data: cache-file byte order, Xenos texture untiling and transcoding): host C++ for
# the toolchain's target with C linkage at its interface, never the Xbox SDK headers, and no C++ runtime (no exceptions,
# RTTI or dynamic initializers).
file(GLOB halo3_data_sources CONFIGURE_DEPENDS "${HALO3_PORT}/data/*.cpp")
add_library(halo3_data OBJECT ${halo3_data_sources})
if(HALO3_PORT_ARCH MATCHES "^(x86_64|aarch64)$")
  target_compile_definitions(halo3_data PRIVATE HALO3_64BIT=1)
endif()
if(HALO3_PORT_ARCH STREQUAL "x86_64")
  target_compile_options(halo3_data PRIVATE -Wall -Wextra -Werror)
endif()
target_compile_options(halo3_data PRIVATE -fno-exceptions -fno-rtti -fno-threadsafe-statics -include "${HALO3_PORT}/sdk/runtime/port_abi.h")
if(HALO3_PORT_TARGET STREQUAL "linux")
  # Called from the game's MS-ABI code, whose stack is only 4-byte aligned (see halo3_runtime).
  target_compile_options(halo3_data PRIVATE -mstackrealign)
  if(HALO3_PORT_ARCH STREQUAL "x86_64")
    set_property(TARGET halo3_data PROPERTY POSITION_INDEPENDENT_CODE ON)
  endif()
endif()

# The PC renderer (port/sdk/d3d: the Xenos GPU frontend vulkan_device.cpp and xenos_*.cpp, the backend seam gpu_*.cpp,
# and the Vulkan 1.3 backend vulkan_*.cpp; Metal on macOS) and the shader pack it draws with
# (port/shaders): host C++ like port/data, never the Xbox SDK headers; the graphics API is loaded at run time
# (port/sdk/runtime/vulkan_host_*.c). The zlib interface (inflating the pack) is the game's own include/zlib/zlib.h,
# implemented by port/sdk/runtime/zlib_shim.cpp.
file(GLOB halo3_gpu_sources CONFIGURE_DEPENDS "${HALO3_PORT}/shaders/*.cpp" "${HALO3_PORT}/sdk/d3d/vulkan_*.cpp"
     "${HALO3_PORT}/sdk/d3d/gpu_*.cpp" "${HALO3_PORT}/sdk/d3d/xenos_*.cpp")
add_library(halo3_gpu OBJECT ${halo3_gpu_sources})
set_target_properties(halo3_gpu PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
if(HALO3_PORT_TARGET STREQUAL "macos")
  target_sources(halo3_gpu PRIVATE "${HALO3_PORT}/sdk/d3d/metal_backend.mm")
  set_source_files_properties("${HALO3_PORT}/sdk/d3d/metal_backend.mm" PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif()
if(HALO3_PORT_ARCH MATCHES "^(x86_64|aarch64)$")
  target_compile_definitions(halo3_gpu PRIVATE HALO3_64BIT=1)
endif()
target_compile_options(halo3_gpu PRIVATE -fno-exceptions -fno-rtti -fno-threadsafe-statics -include "${HALO3_PORT}/sdk/runtime/port_abi.h")
target_include_directories(halo3_gpu PRIVATE "${HALO3_REPO}/include")
if(HALO3_PORT_TARGET STREQUAL "linux")
  # Called from the game's MS-ABI code, whose stack is only 4-byte aligned (see halo3_runtime).
  target_compile_options(halo3_gpu PRIVATE -mstackrealign)
  if(HALO3_PORT_ARCH STREQUAL "x86_64")
    set_property(TARGET halo3_gpu PROPERTY POSITION_INDEPENDENT_CODE ON)
  endif()
endif()

# SDK implementations that need the SDK's own layouts (port/sdk/*/*.cpp: the D3D device the game's inline D3D code
# reads and writes): built like the game, against the SDK headers. The renderer is host code (halo3_gpu).
file(GLOB halo3_sdk_sources CONFIGURE_DEPENDS "${HALO3_PORT}/sdk/*/*.cpp")
list(FILTER halo3_sdk_sources EXCLUDE REGEX "/sdk/d3d/(vulkan|gpu|xenos)_[^/]*\\.cpp$")
list(FILTER halo3_sdk_sources EXCLUDE REGEX "/sdk/navmesh/")
add_library(halo3_sdk OBJECT ${halo3_sdk_sources})
target_compile_definitions(halo3_sdk PRIVATE ${halo3_defines})
target_compile_options(halo3_sdk PRIVATE ${halo3_flags} "SHELL:-include ${HALO3_PORT}/sdk/runtime/port_abi.h")
target_include_directories(halo3_sdk PRIVATE ${halo3_includes})
target_include_directories(halo3_sdk SYSTEM PRIVATE ${halo3_system_includes})

if(HALO3_PORT_TARGET MATCHES "^(android|macos)$")
  # Desktop probe builds supply these title-side hooks separately from stage 1.
  foreach(extra IN ITEMS achievements_exit_flush bot_lobby campaign_bot guide_ingame_ui guide_menu high_hz_interpolation
      invite_lobby mp_bots start_menu_pc_settings ui_mouse)
    target_sources(halo3_sdk PRIVATE "${HALO3_PORT}/probe/extra/${extra}.cpp")
  endforeach()
  target_sources(halo3_sdk PRIVATE "${HALO3_PORT}/probe/android_title.cpp")
  target_compile_definitions(halo3_sdk PRIVATE HALO3_NO_AUTO_HOPPER=1)
  target_compile_options(halo3_sdk PRIVATE -iquote "${HALO3_PORT}/sdk")
  # Host-ABI Detour navmesh runtime behind the PORT_MS_ABI C boundary (bot_nav_*).
  file(GLOB halo3_detour_sources CONFIGURE_DEPENDS "${HALO3_PORT}/third_party/recastnavigation/Detour/Source/*.cpp")
  add_library(halo3_botnav OBJECT
    "${HALO3_PORT}/sdk/bots/navigation.cc"
    "${HALO3_PORT}/sdk/navmesh/navmesh.cpp"
    "${HALO3_PORT}/sdk/navmesh/query.cpp"
    ${halo3_detour_sources})
  target_compile_features(halo3_botnav PRIVATE cxx_std_17)
  target_compile_definitions(halo3_botnav PRIVATE H3NAV_BUILD=1)
  target_compile_options(halo3_botnav PRIVATE -fexceptions -fvisibility=hidden)
  target_include_directories(halo3_botnav PRIVATE "${HALO3_PORT}/third_party/recastnavigation/Detour/Include")
  if(CMAKE_BUILD_TYPE STREQUAL "Release" OR HALO3_RELEASE_BUILD)
    target_compile_definitions(halo3_sdk PRIVATE HALO3_RELEASE_BUILD=1)
  endif()
  set(logo_source "${HALO3_PORT}/probe/extra/h3_hd_logo.cpp")
  set(logo_images "${CMAKE_CURRENT_BINARY_DIR}/h3_hd_logo.png" "${CMAKE_CURRENT_BINARY_DIR}/bungie_hd_logo.png")
  add_custom_command(OUTPUT ${logo_images}
    COMMAND bash "${HALO3_PORT}/probe/render-menu-logos.sh" "${CMAKE_CURRENT_BINARY_DIR}"
    DEPENDS "${HALO3_PORT}/probe/render-menu-logos.sh" "${HALO3_PORT}/probe/extra/halo-3-menu-press.svg"
            "${HALO3_PORT}/probe/extra/bungie-halo-3-menu.svg" VERBATIM)
  target_sources(halo3_sdk PRIVATE "${logo_source}")
  set_source_files_properties("${logo_source}" PROPERTIES OBJECT_DEPENDS "${logo_images}"
    COMPILE_OPTIONS "--embed-dir=${CMAKE_CURRENT_BINARY_DIR}")
endif()
if(HALO3_PORT_TARGET STREQUAL "android")
  set(halo3_game_launcher bash "${HALO3_PORT}/build/game-compiler.sh" "${HALO3_ANDROID_GAME_CLANG}")
  set_target_properties(halo3_game halo3_sdk PROPERTIES POSITION_INDEPENDENT_CODE OFF
    C_COMPILER_LAUNCHER "${halo3_game_launcher}" CXX_COMPILER_LAUNCHER "${halo3_game_launcher}")
  # libadrenotools (port/third_party/libadrenotools, BSD-2) opens a user-imported Vulkan driver such as Mesa Turnip
  # (port/sdk/runtime/vulkan_host_linux.c). Its loader goes into libhalo3; the hook libraries it loads into an
  # isolated linker namespace ship as APK assets (port/packaging/android/package.sh) and keep their upstream names.
  set(halo3_adrenotools_dir "${HALO3_PORT}/third_party/libadrenotools")
  set(halo3_linkernsbypass_sources "${halo3_adrenotools_dir}/lib/linkernsbypass/android_linker_ns.cpp"
                                   "${halo3_adrenotools_dir}/lib/linkernsbypass/elf_soname_patcher.cpp")
  add_library(halo3_adrenotools OBJECT "${halo3_adrenotools_dir}/src/driver.cpp" ${halo3_linkernsbypass_sources})
  target_include_directories(halo3_adrenotools PRIVATE "${halo3_adrenotools_dir}/include" "${halo3_adrenotools_dir}/src"
                                                       "${halo3_adrenotools_dir}/lib/linkernsbypass")
  set_target_properties(halo3_adrenotools PROPERTIES POSITION_INDEPENDENT_CODE ON)
  add_library(adrenotools_hook_impl SHARED "${halo3_adrenotools_dir}/src/hook/hook_impl.cpp" ${halo3_linkernsbypass_sources})
  target_include_directories(adrenotools_hook_impl PRIVATE "${halo3_adrenotools_dir}/include"
                                                           "${halo3_adrenotools_dir}/lib/linkernsbypass")
  target_link_libraries(adrenotools_hook_impl PRIVATE android dl log)
  set_target_properties(adrenotools_hook_impl PROPERTIES OUTPUT_NAME hook_impl CXX_VISIBILITY_PRESET hidden)
  target_link_options(adrenotools_hook_impl PRIVATE "-Wl,-z,max-page-size=16384")
  set(halo3_adrenotools_hooks adrenotools_hook_impl)
  foreach(hook IN ITEMS main_hook file_redirect_hook gsl_alloc_hook)
    add_library(adrenotools_${hook} SHARED "${halo3_adrenotools_dir}/src/hook/${hook}.c")
    target_link_libraries(adrenotools_${hook} PRIVATE adrenotools_hook_impl)
    target_link_options(adrenotools_${hook} PRIVATE -Wl,-z,global "-Wl,-z,max-page-size=16384")
    set_target_properties(adrenotools_${hook} PROPERTIES OUTPUT_NAME ${hook})
    list(APPEND halo3_adrenotools_hooks adrenotools_${hook})
  endforeach()
  set(halo3_object_list "")
  foreach(group IN ITEMS game runtime data gpu sdk botnav adrenotools)
    string(APPEND halo3_object_list "$<JOIN:$<TARGET_OBJECTS:halo3_${group}>,\n>\n")
  endforeach()
  file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/android-objects.txt" CONTENT "${halo3_object_list}")
  add_custom_target(halo3 ALL
    COMMAND "${HALO3_PORT}/build/link-stage1.sh" android "${CMAKE_BINARY_DIR}" "${HALO3_RETAIL_PE}" aarch64
      "${CMAKE_CXX_COMPILER}" "${CMAKE_CXX_COMPILER_TARGET}" "${CMAKE_SYSROOT}"
    BYPRODUCTS "${CMAKE_BINARY_DIR}/libhalo3.so"
    DEPENDS halo3_game halo3_runtime halo3_data halo3_gpu halo3_sdk halo3_botnav halo3_adrenotools
    USES_TERMINAL
    COMMENT "Linking the Android NativeActivity library")
  string(REGEX MATCH "[0-9]+$" halo3_android_api "${CMAKE_CXX_COMPILER_TARGET}")
  if(halo3_android_api LESS 28)
    message(FATAL_ERROR "The Android host requires API 28 or newer")
  endif()
  add_library(halo3_settings SHARED "${HALO3_PORT}/packaging/android/resolution_jni.c"
                                    "${HALO3_PORT}/packaging/android/prewarm_probe.cpp")
  target_link_libraries(halo3_settings PRIVATE dl)
  target_link_options(halo3_settings PRIVATE "-Wl,-z,max-page-size=16384")
  set(android_packager bash "${HALO3_PORT}/packaging/android/package.sh")
  set(android_package_args "${CMAKE_BINARY_DIR}" "${halo3_android_api}" "${CMAKE_STRIP}")
  add_custom_target(halo3_apk
    COMMAND ${android_packager} ${android_package_args}
    BYPRODUCTS "${CMAKE_BINARY_DIR}/halo3-debug.apk"
    DEPENDS halo3 halo3_settings ${halo3_adrenotools_hooks} USES_TERMINAL VERBATIM
    COMMENT "Packaging the Android ARM64 APK")
  add_custom_target(halo3_release_apk
    COMMAND ${android_packager} --release ${android_package_args}
    BYPRODUCTS "${CMAKE_BINARY_DIR}/Halo3-Android-arm64.apk" "${CMAKE_BINARY_DIR}/Halo3-Android-arm64.apk.sha256"
    DEPENDS halo3 halo3_settings ${halo3_adrenotools_hooks} USES_TERMINAL VERBATIM
    COMMENT "Packaging the signed Android ARM64 release")
  return()
endif()

if(HALO3_PORT_TARGET STREQUAL "macos")
  find_program(HALO3_LLVM_CONFIG NAMES llvm-config-22 llvm-config NO_CMAKE_FIND_ROOT_PATH REQUIRED)
  set(pass "${CMAKE_BINARY_DIR}/macho-game-pass${CMAKE_SHARED_MODULE_SUFFIX}")
  add_custom_command(OUTPUT "${pass}"
    COMMAND bash "${HALO3_PORT}/tools/macho/build-pass.sh" "${HALO3_LLVM_CONFIG}" "${CMAKE_CXX_COMPILER}"
        "${HALO3_PORT}/tools/macho/game-pass.cpp" "${pass}"
    DEPENDS "${HALO3_PORT}/tools/macho/build-pass.sh" "${HALO3_PORT}/tools/macho/game-pass.cpp" VERBATIM)
  add_custom_target(macho_game_pass DEPENDS "${pass}")
  foreach(group IN ITEMS game sdk)
    add_dependencies(halo3_${group} macho_game_pass)
    target_compile_options(halo3_${group} PRIVATE "-fpass-plugin=${pass}")
  endforeach()
  get_target_property(macos_sdk_sources halo3_sdk SOURCES)
  set_property(SOURCE ${halo3_sources} ${macos_sdk_sources} APPEND PROPERTY OBJECT_DEPENDS "${pass}")
  set_target_properties(halo3_game halo3_sdk PROPERTIES POSITION_INDEPENDENT_CODE OFF)
  add_custom_target(halo3 ALL
    COMMAND "${HALO3_PORT}/build/link-stage1.sh" macos "${CMAKE_BINARY_DIR}" "${HALO3_RETAIL_PE}" aarch64
      "${CMAKE_C_COMPILER}" "${CMAKE_OSX_SYSROOT}" "${CMAKE_OSX_DEPLOYMENT_TARGET}"
    DEPENDS halo3_game halo3_sdk halo3_gpu halo3_runtime halo3_data halo3_botnav USES_TERMINAL)
  if(CMAKE_HOST_APPLE)
    find_program(HALO3_PYTHON NAMES python3 NO_CMAKE_FIND_ROOT_PATH REQUIRED)
    add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/halo3.metallib"
      COMMAND "${HALO3_PYTHON}" "${HALO3_PORT}/tools/metal/shaders.py" --output "${CMAKE_BINARY_DIR}/halo3.metallib"
      DEPENDS "${HALO3_PORT}/tools/metal/shaders.py" "${HALO3_PORT}/sdk/d3d/metal_rect.metal" VERBATIM)
    add_custom_target(halo3_app
      COMMAND bash "${HALO3_PORT}/packaging/macos/package.sh" "${CMAKE_BINARY_DIR}"
      DEPENDS halo3 "${CMAKE_BINARY_DIR}/halo3.metallib" VERBATIM)
  endif()
  return()
endif()

# Stage-1 link: a trial link lists what is undefined, port/tools/stubgen defines it, the final link makes the binary
# (port/build/link-stage1.sh). Rerun after every change to tu/ or port/sdk.
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/compiled-objects.txt"
  CONTENT "$<JOIN:$<TARGET_OBJECTS:halo3_game>;$<TARGET_OBJECTS:halo3_runtime>;$<TARGET_OBJECTS:halo3_data>;$<TARGET_OBJECTS:halo3_gpu>;$<TARGET_OBJECTS:halo3_sdk>,\n>\n")
add_custom_target(halo3 ALL
  COMMAND "${HALO3_PORT}/build/link-stage1.sh" "${HALO3_PORT_TARGET}" "${CMAKE_BINARY_DIR}" "${HALO3_RETAIL_PE}" "${HALO3_PORT_ARCH}"
  DEPENDS halo3_game halo3_runtime halo3_data halo3_gpu halo3_sdk
  USES_TERMINAL
  COMMENT "stage-1 link with generated stubs")
