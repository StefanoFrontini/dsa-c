# Stream in C: `make test` esegue tutte le tappe, `make t1` … `t6` una sola.
# I binari vanno fuori dal repo (in $TMPDIR/streams-c). -O0 di proposito: niente ottimizzazione delle
# chiamate in coda, così una ricorsione al posto di un ciclo si vede (stack overflow).
# AddressSanitizer + UBSan trovano accessi fuori dai limiti e puntatori a variabili locali già morte.

CC ?= cc
CFLAGS = -std=gnu11 -W -Wall -Wextra -g -O0 -fsanitize=address,undefined -fno-omit-frame-pointer
OUT := $(shell echo $${TMPDIR:-/tmp/} | sed 's:/*$$::')/streams-c
export ASAN_OPTIONS = detect_stack_use_after_return=1:detect_leaks=0

TESTS = test_01_basi test_02_memo test_03_operazioni test_04_ownership test_05_arena test_06_player

.PHONY: test t1 t2 t3 t4 t5 t6 play clean

test: $(addprefix $(OUT)/,$(TESTS))
	@status=0; for t in $^; do $$t || status=1; done; exit $$status

t1: $(OUT)/test_01_basi
	@$<
t2: $(OUT)/test_02_memo
	@$<
t3: $(OUT)/test_03_operazioni
	@$<
t4: $(OUT)/test_04_ownership
	@$<
t5: $(OUT)/test_05_arena
	@$<
t6: $(OUT)/test_06_player
	@$<

$(OUT)/%: test/%.c stream.c stream.h arena.c arena.h test/test.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) test/$*.c stream.c arena.c -o $@ -lm

# Facoltativo, tappa 6: lo stream suona davvero (SDL3, come il player). Senza sanitizer e con -O2: è una
# demo, non un test.
play: $(OUT)/play
	@$<

$(OUT)/play: play.c stream.c stream.h arena.c arena.h
	@mkdir -p $(OUT)
	$(CC) -std=gnu11 -W -Wall -Wextra -g -O2 play.c stream.c arena.c -o $@ $$(pkg-config --cflags --libs sdl3) -lm

clean:
	rm -rf $(OUT)
