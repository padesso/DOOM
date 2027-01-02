# Loaded after the Mac Makefile. Reuse its object set without the normal main.
.PHONY: lab-probe
lab-probe: $(OBJS) ../tests/probe.c
	@$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -I. $^ -o ../.doomlab/probe $(LIBS)

ROOM_PROBE ?= ../.doomlab/rooms
.PHONY: room-probe
room-probe: $(OBJS) ../tests/probe.c
	@$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -DROOM_TEST -I. $^ -o $(ROOM_PROBE) $(LIBS)
