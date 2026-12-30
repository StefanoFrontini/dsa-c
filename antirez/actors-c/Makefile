# Attori in C: `make test` esegue tutte le tappe, `make t1` una sola.
# I binari vanno fuori dal repo (in $TMPDIR/actors-c). -O0 + AddressSanitizer + UBSan, come negli stream.
# detect_stack_use_after_return: un puntatore a una variabile locale di una funzione già tornata è un errore.

CC ?= cc
CFLAGS = -std=gnu11 -W -Wall -Wextra -g -O0 -fsanitize=address,undefined -fno-omit-frame-pointer
OUT := $(shell echo $${TMPDIR:-/tmp/} | sed 's:/*$$::')/actors-c
export ASAN_OPTIONS = detect_stack_use_after_return=1:detect_leaks=0

# La tappa 3 entra in `make test` da quando esiste il suo file di test (lo scrivi tu).
TESTS = test_01_attori test_02_blocchi $(patsubst test/%.c,%,$(wildcard test/test_03_flusso.c))

.PHONY: test t1 t2 t3 clean

test: $(addprefix $(OUT)/,$(TESTS))
	@status=0; for t in $^; do $$t || status=1; done; exit $$status

t1: $(OUT)/test_01_attori
	@$<

t2: $(OUT)/test_02_blocchi
	@$<

t3: $(OUT)/test_03_flusso
	@$<

$(OUT)/test_03_flusso: test/test_03_flusso.c flow.c flow.h actor.c actor.h test/test.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) test/test_03_flusso.c flow.c actor.c -o $@ -lm

$(OUT)/%: test/%.c actor.c actor.h test/test.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) test/$*.c actor.c -o $@ -lm

clean:
	rm -rf $(OUT)
