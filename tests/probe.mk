# Loaded after the Mac Makefile. Reuse its object set without the normal main.
.PHONY: lab-probe
lab-probe: $(OBJS) ../tests/probe.c
	@$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -I. $^ -o ../.doomlab/probe $(LIBS)
