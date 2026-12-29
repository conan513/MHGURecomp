# WebAssembly / Emscripten build settings (included from Makefile when PLATFORM=wasm).
#
# Milestones:
#   make PLATFORM=wasm NULL_GPU=1 SKIP_GAMELIB=1 -j4   # headless runtime check
#   make PLATFORM=wasm NULL_GPU=0 SKIP_GAMELIB=1 -j4   # WebGPU backend (runtime/nvn/webgpu/)
#   make PLATFORM=wasm NULL_GPU=0 -j4                  # WebGPU + mhgugame.wasm
#   node wasm/coi-server.mjs                           # serve build-wasm/ with COOP/COEP headers

CC          := emcc
CXX         := em++
AR          := emar
NULL_GPU    ?= 1
WASM_MEM64  ?= 1
WASM_STATIC_GAMELIB ?= 0
WASM_USE_WEBGPU ?= $(if $(filter 1,$(NULL_GPU)),0,1)

EXE         := $(B)/mhgurecomp.html
GAMELIB     := $(B)/mhgugame.wasm
UPDATER     :=
ICON_RES    :=
UPD_ICON_RES :=
GENARCH     :=

# Disable native bundled desktop deps for the Wasm port.
SDL3        := system
SHADERC     := system
FFMPEG      := system
ZSTD        := system
AV_DEPS     :=
AV_LIBS     :=
SDL_DEPS    :=
SDL_LIBS    := --use-port=sdl3
SHADERC_DEPS :=
SHADERC_LIBS :=
ZSTD_DEPS   :=
ZSTD_LIBS   :=
LIB_INC     :=
LIB_STAMPS  :=
ENET_OBJ    :=
RYUSRV_OBJ  :=

# Exclude desktop-only runtime sources replaced by runtime/platform/wasm_stubs.c
WASM_EXCLUDE := \
	runtime/forge_imgui.c \
	runtime/hle/movie.c \
	runtime/engine_module.c \
	runtime/net/discord.c \
	runtime/net/ldn.c \
	runtime/net/room.c \
	runtime/net/roomsrv.c \
	runtime/net/ryuldn.c \
	runtime/net/ryusrv_log.c \
	runtime/nvn/vulkan/%

RT_SRC := $(filter-out $(WASM_EXCLUDE),$(RT_SRC)) runtime/platform/wasm_stubs.c

# WebGPU backend when NULL_GPU=0
ifeq ($(WASM_USE_WEBGPU),1)
RT_SRC += $(wildcard runtime/nvn/webgpu/*.c)
endif

# Common Emscripten flags:
# - -pthread: SharedArrayBuffer threads for runtime/kernel.c
# - -fwasm-exceptions -sSUPPORT_LONGJMP=wasm: native Wasm EH for svcExitThread setjmp/longjmp
# - -m64 (when WASM_MEM64=1): wasm64 memory64 to reserve the full 4 GB guest window
WASM_ARCH_FLAGS := $(if $(filter 1,$(WASM_MEM64)),-m64,)
WASM_COMMON     := -pthread -fwasm-exceptions -sSUPPORT_LONGJMP=wasm $(WASM_ARCH_FLAGS)
WASM_PORT_FLAGS := --use-port=sdl3 -sUSE_ZLIB=1 $(if $(filter 1,$(WASM_USE_WEBGPU)),--use-port=emdawnwebgpu,)

OSFLAGS     := $(WASM_COMMON) $(WASM_PORT_FLAGS) -DMHGU_WASM=1 -DMHGU_WASM_NO_IMGUI=1 $(if $(filter 1,$(WASM_STATIC_GAMELIB)),-DMHGU_STATIC_GAMELIB=1,)
GENFLAGS    := -Os -fno-strict-aliasing -ffp-contract=off -fno-math-errno \
               -Wno-return-type -Wno-unused-label -Wno-parentheses-equality -Wno-unused-value -Wno-unknown-attributes \
               -fvisibility=hidden -fPIC -Iruntime $(WASM_COMMON)

# Strip desktop Vulkan/FSR/SGSR2/ImGui Vulkan C++ objects on Wasm.
override RT_CXX :=
override IMGUI_SRC := $(filter-out %/imgui_impl_vulkan.cpp,$(IMGUI_SRC))

LDFLAGS     := $(WASM_COMMON) $(WASM_PORT_FLAGS) \
               -sPTHREAD_POOL_SIZE=32 \
               -sALLOW_MEMORY_GROWTH=1 \
               -sINITIAL_MEMORY=$(if $(filter 1,$(WASM_MEM64)),268435456,536870912) \
               -sMAXIMUM_MEMORY=$(if $(filter 1,$(WASM_MEM64)),6442450944,4294967296) \
               -sSTACK_SIZE=16777216 \
               -sPROXY_TO_PTHREAD=1 \
               -sOFFSCREENCANVAS_SUPPORT=1 \
               -sOFFSCREENCANVASES_TO_PTHREAD=#canvas \
               -sEXIT_RUNTIME=0 \
               -sASSERTIONS=1 \
               -sENVIRONMENT=web,worker \
               -sEXPORTED_FUNCTIONS='["_main","_malloc","_free"]' \
               -sEXPORTED_RUNTIME_METHODS='["FS","ENV","callMain","addRunDependency","removeRunDependency"]' \
               --shell-file wasm/index.html

ifneq ($(filter 1,$(WASM_STATIC_GAMELIB)),)
GAMELIB_BUILD :=
else
LDFLAGS       += -sMAIN_MODULE=2
GAMELIB_LDFLAGS := $(WASM_COMMON) -sSIDE_MODULE=2
endif
