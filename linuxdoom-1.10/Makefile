################################################################
#
# $Id:$
#
# $Log:$
#
PLATFORM := $(shell uname -s)
ifeq ($(PLATFORM),Darwin)
CC=clang
SDL_CONFIG ?= sdl2-config
CFLAGS=-g -Wall -Wno-unused-const-variable -std=gnu11 -fwrapv -fno-strict-aliasing -DNORMALUNIX -DUSE_SDL2
ifneq ($(MAKECMDGOALS),clean)
ifeq ($(shell command -v $(SDL_CONFIG)),)
$(error SDL2 is required. Run brew install sdl2 or set SDL_CONFIG)
endif
SDL_CFLAGS := $(shell $(SDL_CONFIG) --cflags)
CPPFLAGS += $(SDL_CFLAGS)
LIBS := $(shell $(SDL_CONFIG) --libs) -framework AudioToolbox
endif
O=macos
VIDEO=i_video_sdl
MUSIC=$(O)/mus.o $(O)/i_music_macos.o $(O)/music_opl.o $(O)/opl3.o
vpath opl3.c third_party/nuked-opl3
$(O)/opl3.o: CFLAGS += -O2
TARGET=$(O)/doom
else
CC=  gcc  # gcc or g++

CFLAGS=-g -Wall -DNORMALUNIX -DLINUX # -DUSEASM 
LDFLAGS=-L/usr/X11R6/lib
LIBS=-lXext -lX11 -lnsl -lm

# subdirectory for objects
O=linux
VIDEO=i_video
TARGET=$(O)/linuxxdoom
endif

# not too sophisticated dependency
OBJS=				\
		$(O)/wfc_paths.o $(O)/wfc_debug.o $(O)/wfc_room.o $(O)/wfc_solver.o \
		$(O)/wfc_validate.o $(O)/wfc_rules.o $(O)/wfc_graph.o $(O)/wfc_animate.o \
		$(O)/doomdef.o		\
		$(O)/doomstat.o		\
		$(O)/dstrings.o		\
		$(O)/i_system.o		\
		$(O)/i_sound.o		\
		$(O)/$(VIDEO).o		\
		$(O)/i_net.o			\
		$(O)/tables.o			\
		$(O)/f_finale.o		\
		$(O)/f_wipe.o 		\
		$(O)/d_main.o			\
		$(O)/d_net.o			\
		$(O)/d_items.o		\
		$(O)/g_game.o			\
		$(O)/m_menu.o			\
		$(O)/m_misc.o			\
		$(O)/m_argv.o  		\
		$(O)/m_bbox.o			\
		$(O)/m_fixed.o		\
		$(O)/m_swap.o			\
		$(O)/m_cheat.o		\
		$(O)/m_random.o		\
		$(O)/am_map.o			\
		$(O)/p_ceilng.o		\
		$(O)/p_doors.o		\
		$(O)/p_enemy.o		\
		$(O)/p_floor.o		\
		$(O)/p_inter.o		\
		$(O)/p_lights.o		\
		$(O)/p_map.o			\
		$(O)/p_maputl.o		\
		$(O)/p_plats.o		\
		$(O)/p_pspr.o			\
		$(O)/p_setup.o		\
		$(O)/p_sight.o		\
		$(O)/p_spec.o			\
		$(O)/p_switch.o		\
		$(O)/p_mobj.o			\
		$(O)/p_telept.o		\
		$(O)/p_tick.o			\
		$(O)/p_saveg.o		\
		$(O)/p_user.o			\
		$(O)/r_bsp.o			\
		$(O)/r_data.o			\
		$(O)/r_draw.o			\
		$(O)/r_main.o			\
		$(O)/r_plane.o		\
		$(O)/r_segs.o			\
		$(O)/r_sky.o			\
		$(O)/r_things.o		\
		$(O)/w_wad.o			\
		$(O)/wi_stuff.o		\
		$(O)/v_video.o		\
		$(O)/st_lib.o			\
		$(O)/st_stuff.o		\
		$(O)/hu_stuff.o		\
		$(O)/hu_lib.o			\
		$(O)/s_sound.o		\
		$(O)/z_zone.o			\
		$(O)/info.o				\
		$(O)/sounds.o $(MUSIC)

.PHONY: all clean
all: $(TARGET)

clean:
	rm -f $(O)/*.o $(O)/*.d $(TARGET) $(O)/smoke $(O)/music_test

$(TARGET):	$(OBJS) $(O)/i_main.o
	$(CC) $(CFLAGS) $(LDFLAGS) $(OBJS) $(O)/i_main.o \
	-o $@ $(LIBS)

$(O):
	mkdir -p $@

$(O)/%.o: %.c | $(O)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

-include $(O)/*.d

#############################################################
#
#############################################################
ifeq ($(PLATFORM),Darwin)
.PHONY: check
check: $(TARGET) $(O)/smoke $(O)/music_test
	@set -e; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
	cd "$$tmp"; \
	export HOME="$$tmp" DOOMWADDIR="$$tmp"; \
	"$(CURDIR)/$(O)/music_test"; \
	if "$(CURDIR)/$(TARGET)" -nomouse >startup.log 2>&1; then exit 1; fi; \
	grep -q 'No IWAD found' startup.log || { cat startup.log; exit 1; }; \
	printf 'mouse_sensitivity 7\nchatmacro0 "Mac test"  \t\nchatmacro1 "space "  \n' > test.cfg; \
	SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy "$(CURDIR)/$(O)/smoke" -config test.cfg; \
	grep -q 'chatmacro0.*"Mac test"' test.cfg

$(O)/smoke: $(OBJS) $(O)/macos_smoke.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@ $(LIBS)

$(O)/music_test: $(MUSIC) $(O)/m_argv.o $(O)/macos_music.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@ $(LIBS)

vpath macos_music.c tests
$(O)/macos_music.o: CPPFLAGS += -I.
vpath macos_smoke.c tests
$(O)/macos_smoke.o: CPPFLAGS += -I.
endif
