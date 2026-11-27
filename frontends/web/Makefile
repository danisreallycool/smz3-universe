# Web build of the PC frontend (Emscripten): the same C sources as frontends/pc, the snes9x libretro core built with
# platform=emscripten, SDL2 from Emscripten's ports. Output: build/web/{index.html,smz3.js,smz3.wasm,...}
# Run inside the smz3-build image:  emmake make -C frontends/web
ROOT := $(abspath ../..)
PC := $(ROOT)/frontends/pc
S9X := $(ROOT)/vendor/snes9x_libretro
CORE := $(ROOT)/core
OUT := $(ROOT)/build/web
CC := emcc

COMMON := -O2 -pthread -sUSE_SDL=2
CFLAGS := $(COMMON) -I$(PC) -std=gnu11 -w -I$(CORE) -I$(CORE)/gen -I$(CORE)/smgen -I$(CORE)/z3gen -I$(CORE)/ui -I$(CORE)/common \
          -I$(S9X)/libretro -I$(S9X)/libretro/libretro-common/include -DSMZ3_VERSION='"web"' -include $(CURDIR)/web_audio.h
LDFLAGS := $(COMMON) -sASYNCIFY -sASYNCIFY_STACK_SIZE=262144 -sALLOW_MEMORY_GROWTH -sINITIAL_MEMORY=268435456 -sSTACK_SIZE=4194304 \
           -sPTHREAD_POOL_SIZE=6 -sDEFAULT_PTHREAD_STACK_SIZE=4194304 -lidbfs.js -sFORCE_FILESYSTEM \
           -sEXPORTED_RUNTIME_METHODS=FS,ENV -sENVIRONMENT=web,worker -sNO_DISABLE_EXCEPTION_CATCHING --pre-js $(CURDIR)/pre.js -lstdc++ $(EXTRA_LDFLAGS)

SMGEN := sm_generate sm_fill sm_world sm_world_gen sm_patch sm_options_gen
Z3GEN := $(notdir $(basename $(wildcard $(CORE)/z3gen/*.c)))
GEN := smz3_generate smz3_fill smz3_world smz3_world_gen smz3_rng smz3_patch smz3_rom smz3_text smz3_sprite smz3_hints smz3_itemopts smz3_plando smz3_md5 smz3_romsetup smz3_romderived smz3_dungeonmaps smz3_goalicons
SRC := $(addprefix $(CORE)/gen/,$(addsuffix .c,$(GEN))) $(addprefix $(CORE)/smgen/,$(addsuffix .c,$(SMGEN))) $(addprefix $(CORE)/z3gen/,$(addsuffix .c,$(Z3GEN))) $(CORE)/smz3_state.c $(CORE)/smz3_locations.c $(CORE)/smz3_inventory.c \
       $(addprefix $(CORE)/ui/,smz3_ui.c smz3_ui_opts.c smz3_run.c smz3_host.c smz3_tracker.c smz3_goal.c smz3_daily.c smz3_race.c smz3_shortcuts.c smz3_counters.c smz3_discovery.c smz3_runlogic.c smz3_proof.c smz3_preview.c smz3_rewind.c smz3_sm.c smz3_z3.c smz3_smmap.c smz3_json.c smz3_romm.c smz3_sync.c) \
       $(wildcard $(PC)/pc_*.c) $(PC)/font_data.c $(OUT)/ips_data.c $(OUT)/sm_ips_data.c $(OUT)/z3_ips_data.c $(OUT)/map_data.c $(OUT)/logo_data.c $(OUT)/music_data.c \
       $(CORE)/state/smz3_statecvt.c $(CURDIR)/web_http.c $(CURDIR)/web_audio.c
# Map Rando (core/maprando, Rust 1.90.0 as its rust-toolchain.toml pins, so seeds match the other hosts), built for
# wasm32-unknown-emscripten with std rebuilt with atomics (the app uses threads); its data (tools/maprando/fetch.sh ->
# build/maprando-data) is preloaded at /maprando-data, where pc_maprando.c looks beside the program
MR_LIB := $(ROOT)/build/maprando-wasm/wasm32-unknown-emscripten/release/libsmz3_maprando.a
CFLAGS += -DSMZ_MAPRANDO -I$(CORE)/maprando

OBJ := $(patsubst %.c,$(OUT)/o/%.o,$(notdir $(SRC)))

all: $(OUT)/index.html

# STATIC_LINKING=0 keeps libretro-common's file streams in the core (the PC app links them from there); -pthread because the
# app uses threads, and wasm shared memory needs every object built with atomics
$(OUT)/libsnes9x.a:
	$(MAKE) -C $(S9X)/libretro clean >/dev/null
	$(MAKE) -C $(S9X)/libretro platform=emscripten STATIC_LINKING=0 CC='emcc -pthread -O2' CXX='em++ -pthread -O2' -j$$(nproc) >/dev/null
	mkdir -p $(OUT)
	cd $(S9X) && emar rcs $(OUT)/libsnes9x.a $$(find . -name '*.o' ! -name 'compat_*snprintf*' | sort)

$(OUT)/ips_data.c: ; mkdir -p $(OUT) && python3 $(ROOT)/tools/gen_ips_c.py $(ROOT)/vendor/Lemuroid/lemuroid-app/src/main/assets/smz3/ips $@
$(OUT)/sm_ips_data.c: ; mkdir -p $(OUT) && python3 $(ROOT)/tools/gen_sm_ips_c.py $(ROOT)/patches/sm_randomizer.ips $@
$(OUT)/z3_ips_data.c: ; mkdir -p $(OUT) && python3 $(ROOT)/tools/z3/gen_z3_ips_c.py $(ROOT)/patches/z3_base.ips $@
$(OUT)/map_data.c: ; mkdir -p $(OUT) && python3 $(ROOT)/tools/gen_pc_assets.py $(ROOT)/vendor/Lemuroid/lemuroid-app/src/main/assets/smz3 $@
$(OUT)/logo_data.c: ; mkdir -p $(OUT) && python3 $(ROOT)/tools/gen_pc_logo.py $(ROOT)/assets/logo.png $@
$(OUT)/music_data.c: ; mkdir -p $(OUT) && python3 $(ROOT)/tools/gen_pc_music.py $(ROOT)/assets/music/smz3_intro.mp3 $@

VPATH := $(sort $(dir $(SRC)))
$(OUT)/o/%.o: %.c
	@mkdir -p $(OUT)/o
	$(CC) $(CFLAGS) -c $< -o $@
$(OUT)/o/%.o: $(OUT)/%.c
	@mkdir -p $(OUT)/o
	$(CC) $(CFLAGS) -c $< -o $@

$(MR_LIB): $(wildcard $(CORE)/maprando/src/*.rs)
	cd $(CORE)/maprando && CARGO_TARGET_WASM32_UNKNOWN_EMSCRIPTEN_LINKER=em++ RUSTC_BOOTSTRAP=1 RUSTFLAGS='-C target-feature=+atomics,+bulk-memory,+mutable-globals' \
	  CFLAGS_wasm32_unknown_emscripten='-pthread' cargo build --release --lib --target wasm32-unknown-emscripten \
	  -Zbuild-std=std,panic_unwind --target-dir $(ROOT)/build/maprando-wasm

# the bundled sprites are preloaded into /sprites (the program dir is "" in the browser, so the app finds them there)
$(OUT)/smz3.js: $(OBJ) $(OUT)/libsnes9x.a $(MR_LIB) pre.js
	em++ $(OBJ) $(OUT)/libsnes9x.a $(MR_LIB) -o $@ $(LDFLAGS) --preload-file $(ROOT)/assets/sprites@/sprites \
	  --preload-file $(ROOT)/build/maprando-data@/maprando-data

# The same program for Node, for checking that the web build makes the same seeds as the PC app (smz3-node.js gen ...);
# no page, the real filesystem (NODERAWFS)
$(OUT)/smz3-node.js: $(OBJ) $(OUT)/libsnes9x.a $(MR_LIB)
	em++ $(OBJ) $(OUT)/libsnes9x.a $(MR_LIB) -o $@ -O2 -pthread -sUSE_SDL=2 -sALLOW_MEMORY_GROWTH -sINITIAL_MEMORY=268435456 \
	  -sSTACK_SIZE=4194304 -sPTHREAD_POOL_SIZE=6 -sDEFAULT_PTHREAD_STACK_SIZE=4194304 -sNODERAWFS -sENVIRONMENT=node \
	  -sEXIT_RUNTIME -sNO_DISABLE_EXCEPTION_CATCHING -sASYNCIFY -sASYNCIFY_STACK_SIZE=262144 -lstdc++

$(OUT)/index.html: $(OUT)/smz3.js index.html
	cp index.html $@
