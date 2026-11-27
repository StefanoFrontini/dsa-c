// Tappa 5 — cicli: refcount o arena. Prima l'arena da sola (arena.c), poi le celle che vivono in un'arena.
// Le celle dell'arena non contano in stream_live_cells: i test misurano l'arena con arena_used.
#include "../stream.h"
#include "test.h"

#include <stdint.h>

#define LIVE() ((long)stream_live_cells())
#define ALIGN _Alignof(max_align_t)
/* size arrotondato al multiplo di ALIGN successivo: quanto occupa un pezzo nell'arena. */
#define ROUND(size) (((size) + ALIGN - 1) / ALIGN * ALIGN)

/* ---------------------------------------------------------------- l'arena da sola */

static void allinea_come_malloc(void) {
  Arena *a = arena_new(4096);
  CHECK_EQ(arena_blocks(a), 0, "un'arena nuova non ha ancora chiesto memoria");
  size_t sizes[] = {1, 3, 8, 13, 24, 7};
  for (size_t i = 0; i < sizeof sizes / sizeof *sizes; i++) {
    unsigned char *p = arena_alloc(a, sizes[i]);
    CHECK((uintptr_t)p % ALIGN == 0, "ogni pezzo è allineato a _Alignof(max_align_t), come quelli di malloc");
    memset(p, 0xAB, sizes[i]); /* AddressSanitizer: il pezzo è memoria valida */
  }
  arena_free(a);
}

static void un_pezzo_dopo_l_altro(void) {
  Arena *a = arena_new(4096);
  char *p = arena_alloc(a, 1);
  char *q = arena_alloc(a, 1);
  CHECK(q == p + ROUND(1), "il secondo pezzo comincia dove finisce il primo, arrotondato: basta un'addizione");
  CHECK_EQ(arena_used(a), 2 * ROUND(1), "arena_used conta i byte dati, arrotondati");
  CHECK_EQ(arena_blocks(a), 1, "un blocco solo");
  arena_free(a);
}

static void blocchi(void) {
  Arena *a = arena_new(1024);
  char *prev = NULL;
  for (int i = 0; i < 100; i++) {
    char *p = arena_alloc(a, 64);
    CHECK(p != prev, "ogni pezzo è nuovo");
    memset(p, i, 64);
    prev = p;
  }
  CHECK_EQ(arena_used(a), 6400, "100 pezzi da 64 byte");
  CHECK(arena_blocks(a) >= 7, "6400 byte non stanno in meno di 7 blocchi da 1024");
  CHECK(arena_blocks(a) <= 8, "ma neanche un blocco per pezzo: una malloc ogni tanto, non a ogni allocazione");
  arena_free(a);
}

static void richiesta_grande(void) {
  Arena *a = arena_new(64);
  char *big = arena_alloc(a, 1000);
  memset(big, 1, 1000); /* AddressSanitizer: i 1000 byte ci sono tutti */
  char *small = arena_alloc(a, 8);
  memset(small, 2, 8);
  CHECK(big[999] == 1, "la richiesta grande non viene sovrascritta da quella dopo");
  CHECK_EQ(arena_used(a), ROUND(1000) + ROUND(8), "contati anche i byte della richiesta grande");
  arena_free(a);
}

/* ---------------------------------------------------------------- celle nell'arena */

/* fibs e ones come nella tappa 4. */
static Stream *fibs_rest(void *env) {
  Stream *fibs = *(Stream **)env;
  return add_streams(stream_retain(stream_tail(fibs)), stream_retain(fibs));
}
static Stream *fibs_second(void *env) { return cons_stream(1, fibs_rest, env); }
static Stream *ones_tail(void *env) { return stream_retain(*(Stream **)env); }

static void i_cicli_nell_arena(void) {
  long base = LIVE();
  Arena *a = arena_new(4096);
  Arena *prev = stream_set_arena(a);
  CHECK(prev == NULL, "all'inizio non c'è un'arena attiva");
  Stream *fibs;
  fibs = cons_stream(0, fibs_second, &fibs);
  Stream *ones;
  ones = cons_stream(1, ones_tail, &ones);
  CHECK(stream_set_arena(prev) == a, "stream_set_arena restituisce l'arena di prima");

  /* L'arena non è più attiva, ma le code di fibs nascono comunque nell'arena di fibs. */
  CHECK_EQ(stream_ref(fibs, 70), 190392490709135.0, "fibs nell'arena");
  CHECK_EQ(stream_ref(ones, 5), 1, "ones nell'arena");
  CHECK_EQ(LIVE() - base, 0, "nessuna cella del refcount: le code sono nate nell'arena della cella, non con malloc");
  CHECK(arena_used(a) >= 71 * ROUND(sizeof(Stream)) + 69 * ROUND(4 * sizeof(void *)),
        "71 celle e 69 ambienti di map2 (quattro puntatori), tutti nell'arena");

  stream_release(fibs); /* per l'arena non fa niente */
  stream_release(ones);
  arena_free(a); /* i cicli muoiono insieme a tutto il resto */
  CHECK_EQ(LIVE() - base, 0, "dopo arena_free non resta niente");
}

static void retain_e_release_nell_arena(void) {
  long base = LIVE();
  Arena *a = arena_new(4096);
  Arena *prev = stream_set_arena(a);
  Stream *s = integers_from(5);
  stream_set_arena(prev);
  CHECK(stream_retain(s) == s, "stream_retain restituisce lo stesso stream");
  stream_release(s);
  stream_release(s);
  stream_release(s); /* più release che retain: per l'arena non importa, nessuno chiama free */
  CHECK_EQ(stream_head(s), 5, "la cella è ancora lì: muore solo con l'arena");
  CHECK_EQ(stream_head(stream_tail(s)), 6, "e la sua coda nasce nell'arena");
  CHECK_EQ(LIVE() - base, 0, "nessuna cella del refcount");
  arena_free(a);
}

/* Un ambiente scritto da chi usa la libreria, allocato nell'arena. */
static int env_releases;
static void count_release(void *env) {
  (void)env;
  env_releases++;
}
static Stream *empty_tail(void *env) {
  (void)env;
  return THE_EMPTY_STREAM;
}

static void ambiente_nell_arena(void) {
  Arena *a = arena_new(4096);
  Arena *prev = stream_set_arena(a);
  env_releases = 0;
  Stream *s = cons_stream_owning(1, empty_tail, arena_alloc(a, 16), count_release);
  Stream *t = cons_stream_owning(2, empty_tail, arena_alloc(a, 16), count_release);
  stream_set_arena(prev);
  CHECK(stream_tail(s) == THE_EMPTY_STREAM, "la coda si calcola come sempre");
  stream_release(s);
  stream_release(t);
  CHECK_EQ(env_releases, 0, "la EnvRelease di una cella dell'arena non viene mai chiamata: l'ambiente muore con l'arena");
  arena_free(a);
}

static void consumare_nell_arena(void) {
  long base = LIVE();
  Arena *a = arena_new(1 << 16);
  Arena *prev = stream_set_arena(a);
  Stream *s = integers_from(0);
  stream_set_arena(prev);
  for (int i = 0; i < 100000; i++) s = stream_advance(s);
  CHECK_EQ(stream_head(s), 100000, "centomila passi");
  CHECK_EQ(LIVE() - base, 0, "nessuna cella del refcount");
  CHECK(arena_used(a) >= 100001 * (ROUND(sizeof(Stream)) + ROUND(sizeof(Value))),
        "stream_advance non libera niente: nell'arena restano tutte le 100.001 celle e i loro ambienti");
  arena_free(a);
}

static void ogni_cella_nel_suo_regime(void) {
  long base = LIVE();
  Arena *a = arena_new(4096);
  Arena *b = arena_new(4096);

  Arena *prev = stream_set_arena(b);
  Stream *in_b = integers_from(0);
  stream_set_arena(prev);
  Stream *sul_heap = integers_from(0);

  /* Con a attiva si forzano le code degli altri due: ognuna nasce nel regime della sua cella. */
  stream_set_arena(a);
  CHECK_EQ(stream_ref(in_b, 100), 100, "lo stream di b");
  CHECK_EQ(stream_ref(sul_heap, 100), 100, "lo stream del refcount");
  stream_set_arena(prev);
  CHECK_EQ(arena_used(a), 0, "con a attiva, ma nessuna cella di a: in a non è nato niente");
  CHECK_EQ(LIVE() - base, 101, "le code dello stream del refcount sono celle del refcount");

  arena_free(a);
  CHECK_EQ(stream_ref(in_b, 100), 100, "liberata a, lo stream di b è intatto");
  stream_release(sul_heap);
  CHECK_EQ(LIVE() - base, 0, "e il refcount funziona come nella tappa 4");
  arena_free(b);
}

int main(void) {
  printf("tappa 5 · cicli: refcount o arena\n");
  RUN(allinea_come_malloc, "arena: ogni pezzo allineato come quelli di malloc");
  RUN(un_pezzo_dopo_l_altro, "arena: un pezzo dopo l'altro nello stesso blocco");
  RUN(blocchi, "arena: un blocco nuovo quando il corrente è pieno");
  RUN(richiesta_grande, "arena: una richiesta più grande di un blocco");
  RUN(i_cicli_nell_arena, "fibs e ones nell'arena: i cicli muoiono con arena_free");
  RUN(retain_e_release_nell_arena, "retain e release non toccano le celle dell'arena");
  RUN(ambiente_nell_arena, "l'ambiente di una cella dell'arena muore con l'arena");
  RUN(consumare_nell_arena, "consumare nell'arena: la memoria cresce fino alla fine");
  RUN(ogni_cella_nel_suo_regime, "l'arena segue la cella, non il codice");
  return test_summary("tappa 5");
}
