# retro-pogue: the program in this folder around the consoles of several emulators, and pogue-overlay. scripts/build.sh gives the
# folders: CORES has the emulators' source, with patches/ over it. None of their own build files are used.
cmake_minimum_required(VERSION 3.22)
project(retro-pogue C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ${LTO})
set(CMAKE_POLICY_DEFAULT_CMP0069 NEW)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)
find_package(SDL3 REQUIRED CONFIG)
add_compile_options(-ffunction-sections -fdata-sections)

# ---- mGBA: Game Boy, Game Boy Color, Game Boy Advance
set(mgba ${CORES}/mgba)
file(GLOB mgba_sources ${mgba}/src/arm/*.c ${mgba}/src/sm83/*.c ${mgba}/src/core/*.c ${mgba}/src/gb/*.c ${mgba}/src/gb/mbc/*.c
  ${mgba}/src/gb/renderers/*.c ${mgba}/src/gba/*.c ${mgba}/src/gba/cart/*.c ${mgba}/src/gba/cheats/*.c ${mgba}/src/gba/renderers/*.c
  ${mgba}/src/gba/sio/gbp.c ${mgba}/src/util/*.c ${mgba}/src/util/vfs/vfs-mem.c ${mgba}/src/util/vfs/vfs-fifo.c ${mgba}/src/util/vfs/vfs-fd.c ${mgba}/src/third-party/inih/*.c)
list(FILTER mgba_sources EXCLUDE REGEX "/(gl|gui|lockstep|elf-read|thread|library|scripting|rewind)\\.c$")
file(WRITE ${CMAKE_BINARY_DIR}/mgba/version.c "#include <mgba/core/version.h>
const char* const gitCommit = \"\"; const char* const gitCommitShort = \"\"; const char* const gitBranch = \"\"; const int gitRevision = 0;
const char* const binaryName = \"mgba\"; const char* const projectName = \"mGBA\"; const char* const projectVersion = \"\";\n")
add_library(mgba STATIC ${mgba_sources} ${CMAKE_BINARY_DIR}/mgba/version.c)
target_include_directories(mgba PUBLIC ${mgba}/include PRIVATE ${mgba}/src)
target_compile_definitions(mgba PUBLIC M_CORE_GB M_CORE_GBA ENABLE_VFS DISABLE_THREADING MGBA_STANDALONE BUILD_STATIC MINIMAL_CORE=2
  ENABLE_VFS_FD HAVE_STRDUP HAVE_STRNDUP HAVE_LOCALTIME_R HAVE_LOCALE HAVE_STRTOF_L PRIVATE _GNU_SOURCE)
target_compile_options(mgba PRIVATE -w)

# ---- MesenCE: miniz and 7-Zip's reader
set(mesen ${CORES}/mesen)
file(GLOB seven_sources ${mesen}/SevenZip/*.c)
add_library(archives STATIC ${seven_sources} ${mesen}/Utilities/miniz.cpp)
target_include_directories(archives PUBLIC ${mesen} PRIVATE ${mesen}/Utilities ${mesen}/Core)
target_compile_options(archives PRIVATE -w)

# ---- MesenCE: NES, SNES, Master System. What is in mesen/ here comes before its own files of the same names;
# bsnes has the SNES chips that need no program of their own there
file(READ ${mesen}/UI/Dependencies/MesenNesDB.txt nes_games HEX)
string(REGEX REPLACE "(..)" "0x\\1," nes_games "${nes_games}")
file(WRITE ${CMAKE_BINARY_DIR}/mesen/games.c "const unsigned char MesenNesDb[] = {${nes_games}};\nconst unsigned int MesenNesDbSize = sizeof MesenNesDb;\n")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${mesen}/UI/Dependencies/MesenNesDB.txt)
set(mesen_left_out Core/NES/BisqwitNtscFilter.cpp Core/NES/NesDefaultVideoFilter.cpp Core/NES/NesNtscFilter.cpp Core/SMS/SmsNtscFilter.cpp Core/SNES/SnesDefaultVideoFilter.cpp Core/SNES/SnesNtscFilter.cpp Core/Shared/Utilities/S3511ARtc.cpp Utilities/FolderUtilities.cpp Utilities/PNGHelper.cpp Utilities/Socket.cpp Utilities/UPnPPortMapper.cpp Utilities/miniz.cpp Utilities/pch.cpp)
file(GLOB mesen_sources ${mesen}/Core/NES/*.cpp ${mesen}/Core/NES/APU/*.cpp ${mesen}/Core/NES/Loaders/*.cpp ${mesen}/Core/NES/Mappers/FDS/*.cpp ${mesen}/Core/NES/Mappers/Homebrew/*.cpp ${mesen}/Core/NES/Mappers/NSF/*.cpp ${mesen}/Core/NES/Mappers/VsSystem/*.cpp ${mesen}/Core/SMS/*.cpp ${mesen}/Core/SMS/Carts/*.cpp ${mesen}/Core/SNES/*.cpp ${mesen}/Core/SNES/Coprocessors/BSX/*.cpp ${mesen}/Core/SNES/Coprocessors/CX4/*.cpp ${mesen}/Core/SNES/Coprocessors/DSP/*.cpp ${mesen}/Core/SNES/Coprocessors/GSU/*.cpp ${mesen}/Core/SNES/Coprocessors/MSU1/*.cpp ${mesen}/Core/SNES/Coprocessors/OBC1/*.cpp ${mesen}/Core/SNES/Coprocessors/SA1/*.cpp ${mesen}/Core/SNES/Coprocessors/SDD1/*.cpp ${mesen}/Core/SNES/Coprocessors/SPC7110/*.cpp ${mesen}/Core/SNES/DSP/*.cpp ${mesen}/Core/SNES/Input/*.cpp ${mesen}/Core/Shared/Utilities/*.cpp ${mesen}/Utilities/*.cpp ${mesen}/Utilities/Audio/*.cpp ${mesen}/Utilities/Audio/ymfm/*.cpp ${mesen}/Utilities/Patches/*.cpp)
foreach(name ${mesen_left_out})
  list(REMOVE_ITEM mesen_sources ${mesen}/${name})
endforeach()
list(APPEND mesen_sources
  ${mesen}/Core/Shared/BaseControlDevice.cpp
  ${mesen}/Core/Shared/BaseControlManager.cpp
  ${mesen}/Core/Shared/Audio/PcmReader.cpp)
file(GLOB mesen_ours mesen/*.cpp)
add_library(mesen STATIC ${mesen_sources} ${mesen_ours} core_mesen.cpp ${CMAKE_BINARY_DIR}/mesen/games.c)
set_property(SOURCE ${mesen_sources} PROPERTY COMPILE_OPTIONS -std=gnu++17)
target_include_directories(mesen PRIVATE mesen ${CORES}/bsnes/bsnes/sfc/coprocessor ${mesen}/Core ${mesen} ${mesen}/Utilities .)
target_compile_options(mesen PRIVATE -w $<$<COMPILE_LANGUAGE:CXX>:-include ${CMAKE_CURRENT_SOURCE_DIR}/mesen/pch.h>)
target_link_libraries(mesen PRIVATE SDL3::SDL3 archives)

# ---- ares: Mega Drive, Nintendo 64. What is in ares/ here comes before its own files of the same names
set(ares ${CORES}/ares)
set(rdp ${ares}/ares/n64/vulkan/parallel-rdp)
file(GLOB rdp_sources ${rdp}/parallel-rdp/*.cpp)
foreach(name vulkan/buffer vulkan/buffer_pool vulkan/command_buffer vulkan/command_pool vulkan/context vulkan/cookie vulkan/descriptor_set vulkan/device
    vulkan/event_manager vulkan/fence vulkan/fence_manager vulkan/image vulkan/indirect_layout vulkan/memory_allocator vulkan/pipeline_event vulkan/query_pool
    vulkan/render_pass vulkan/sampler vulkan/semaphore vulkan/semaphore_manager vulkan/shader vulkan/texture/texture_format util/arena_allocator util/logging
    util/thread_id util/aligned_alloc util/timer util/timeline_trace_file util/environment util/thread_name)
  list(APPEND rdp_sources ${rdp}/${name}.cpp)
endforeach()
set(ares_sources)
foreach(name bus cpu apu vdp opn2 m32x mcd system cartridge controller)
  list(APPEND ares_sources ${ares}/ares/md/${name}/${name}.cpp)
endforeach()
foreach(name ai aleck64 cartridge cic controller cpu dd memory mi pi pif rdp rdram ri rsp si system vi vulkan)
  list(APPEND ares_sources ${ares}/ares/n64/${name}/${name}.cpp)
endforeach()
foreach(name audio/sn76489/sn76489 audio/ym2612/ym2612 eeprom/m24c/m24c processor/m68000/m68000 processor/sh2/sh2 processor/sm5k/sm5k
    processor/ssp1601/ssp1601 processor/z80/z80)
  list(APPEND ares_sources ${ares}/ares/component/${name}.cpp)
endforeach()
file(GLOB qon_sources ${ares}/thirdparty/qon/*.cpp ${ares}/thirdparty/qon/*.c)
file(GLOB ares_ours ares/*.cpp)
add_library(ares STATIC ${ares_sources} ${rdp_sources} ${rdp}/volk/volk.c ${qon_sources} ${ares}/ares/ares/memory/fixed-allocator.cpp
  ${ares}/nall/nall/nall.cpp ${ares}/libco/libco.c ${ares}/thirdparty/sljitAllocator.cpp
  ${ares}/thirdparty/sljit/sljit_src/sljitLir.c ${ares_ours} core_ares.cpp core_megadrive.cpp core_nintendo64.cpp)
target_include_directories(ares PRIVATE . ${ares} ${ares}/ares ${ares}/nall ${ares}/libco ${ares}/thirdparty ${rdp}/parallel-rdp ${rdp}/volk ${rdp}/vulkan
  ${rdp}/vulkan-headers/include ${rdp}/util)
target_compile_definitions(ares PRIVATE CORE_MD CORE_N64 VULKAN SLJIT_HAVE_CONFIG_PRE=1 SLJIT_HAVE_CONFIG_POST=1)
# As it is made for: numbers go round, and its x86 code is for processors from 2009 on
target_compile_options(ares PRIVATE -w -fwrapv -fno-strict-aliasing $<$<STREQUAL:${CMAKE_SYSTEM_PROCESSOR},x86_64>:-march=x86-64-v2>)
# (it changes stacks in the middle of its functions)
set_property(TARGET ares PROPERTY INTERPROCEDURAL_OPTIMIZATION OFF)
target_link_libraries(ares PRIVATE SDL3::SDL3 ${CMAKE_DL_LIBS})

# ---- the menu and the title bar
set(POGUE_OVERLAY_DEMO OFF)
add_subdirectory(${POGUE_OVERLAY} pogue-overlay)

# ---- the program
add_executable(retro-pogue main.cpp archive.cpp audio.cpp battery.cpp common.cpp blob.cpp core.cpp core_mgba.cpp game.cpp games.cpp gl.cpp graphics.cpp input.cpp
  link.cpp net.cpp peers.c script.cpp settings.cpp states.cpp texts.cpp video.cpp watch.cpp ${POGUE_OVERLAY}/examples/pogue_overlay_gl.c)
set_property(SOURCE peers.c PROPERTY COMPILE_DEFINITIONS _GNU_SOURCE)
target_compile_definitions(retro-pogue PRIVATE RETRO_POGUE_VERSION="${RETRO_POGUE_VERSION}")
target_compile_options(retro-pogue PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-missing-field-initializers>)
target_include_directories(retro-pogue PRIVATE ${POGUE_OVERLAY}/examples)
target_link_libraries(retro-pogue PRIVATE mgba mesen ares archives pogue-overlay-sdl3 pogue-update SDL3::SDL3 Threads::Threads)
target_link_options(retro-pogue PRIVATE -static-libstdc++ -static-libgcc -Wl,--gc-sections -Wl,-z,relro,-z,now)

# ---- the consoles without a window, for the tests
add_executable(core-test EXCLUDE_FROM_ALL ../tests/core.cpp archive.cpp battery.cpp common.cpp core.cpp core_mgba.cpp games.cpp)
target_include_directories(core-test PRIVATE .)
target_link_libraries(core-test PRIVATE mgba mesen ares archives SDL3::SDL3 Threads::Threads)
