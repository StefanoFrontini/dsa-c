// Tappa 4 — chi possiede le celle: retain/release, ambienti posseduti, celle vive.
// Ogni test misura le celle vive con stream_live_cells(): prima, durante e dopo.
#include "../stream.h"
#include "test.h"

#define LIVE() ((long)stream_live_cells())

static void una_cella_nuova(void) {
  long base = LIVE();
  Stream *s = integers_from(0);
  CHECK_EQ(LIVE() - base, 1, "una cella nuova è viva");
  stream_release(s);
  CHECK_EQ(LIVE() - base, 0, "rilasciato l'unico riferimento, la cella muore");
  CHECK(stream_retain(THE_EMPTY_STREAM) == THE_EMPTY_STREAM, "retain dello stream vuoto");
  stream_release(THE_EMPTY_STREAM); /* non deve fare niente */
}

static void retain_e_release(void) {
  long base = LIVE();
  Stream *s = integers_from(7);
  Stream *t = stream_retain(s);
  CHECK(t == s, "stream_retain restituisce lo stesso stream");
  stream_release(s);
  CHECK_EQ(LIVE() - base, 1, "resta un riferimento: la cella è ancora viva");
  CHECK_EQ(stream_head(t), 7, "e si può ancora leggere");
  stream_release(t);
  CHECK_EQ(LIVE() - base, 0, "rilasciato anche l'ultimo, la cella muore");
}

/* Un ambiente posseduto dalla cella: contiamo quante volte viene rilasciato. */
static int env_releases;
static void count_release(void *env) {
  env_releases++;
  free(env);
}
static Stream *empty_tail(void *env) {
  (void)env;
  return THE_EMPTY_STREAM;
}

static void ambiente_rilasciato_una_volta(void) {
  long base = LIVE();
  env_releases = 0;
  Stream *s = cons_stream_owning(1, empty_tail, malloc(16), count_release);
  CHECK_EQ(env_releases, 0, "finché la coda non è calcolata l'ambiente serve");
  stream_tail(s);
  CHECK_EQ(env_releases, 1, "calcolata la coda l'ambiente non serve più: rilasciato subito");
  stream_tail(s);
  stream_release(s);
  CHECK_EQ(env_releases, 1, "una volta sola, anche quando la cella muore");

  env_releases = 0;
  s = cons_stream_owning(2, empty_tail, malloc(16), count_release);
  stream_release(s);
  CHECK_EQ(env_releases, 1, "una cella che muore con la coda non calcolata rilascia il suo ambiente");
  CHECK_EQ(LIVE() - base, 0, "nessuna cella resta viva");
}

static void la_testa_tiene_la_catena(void) {
  long base = LIVE();
  Stream *s = integers_from(0);
  Value out[10];
  take(s, 10, out);
  CHECK_EQ(LIVE() - base, 10, "10 celle: la testa tiene tutte le code calcolate (memo)");
  stream_release(s);
  CHECK_EQ(LIVE() - base, 0, "rilasciata la testa, muore tutta la catena");
}

static void catena_lunga(void) {
  /* Una stream_release ricorsiva (muori, poi rilascia la coda) qui fa un milione di chiamate annidate. */
  long base = LIVE();
  Stream *s = integers_from(0);
  CHECK_EQ(stream_ref(s, 1000000), 1000000, "un milione di code calcolate, tutte tenute dalla testa");
  CHECK_EQ(LIVE() - base, 1000001, "un milione e una celle vive");
  stream_release(s);
  CHECK_EQ(LIVE() - base, 0, "tutta la catena liberata a stack costante");
}

static void consumare_senza_tenere_la_testa(void) {
  long base = LIVE(), max = 0;
  Stream *s = integers_from(0);
  for (int i = 0; i < 1000000; i++) {
    s = stream_advance(s);
    if (LIVE() - base > max) max = LIVE() - base;
  }
  CHECK_EQ(stream_head(s), 1000000, "un milione di passi");
  CHECK_EQ(max, 1, "memoria costante: dopo ogni passo resta viva una cella sola");
  stream_release(s);
  CHECK_EQ(LIVE() - base, 0, "rilasciato l'ultimo riferimento");
}

static Value times(Value x, void *ctx) { return x * *(Value *)ctx; }
static Value plus(Value x, Value y, void *ctx) {
  (void)ctx;
  return x + y;
}
static bool is_even(Value x, void *ctx) {
  (void)ctx;
  return fmod(x, 2) == 0;
}
static bool greater_than(Value x, void *ctx) { return x > *(Value *)ctx; }

static void map_e_filter_possiedono_la_sorgente(void) {
  long base = LIVE();
  Value three = 3, out[5];
  Stream *m = stream_map(times, &three, integers_from(1));
  size_t n = take(m, 5, out);
  CHECK_VALUES(out, n, "map", 3, 6, 9, 12, 15);
  CHECK_EQ(LIVE() - base, 6, "5 celle della map + 1 della sorgente (quella che serve alla coda non calcolata)");
  stream_release(m);
  CHECK_EQ(LIVE() - base, 0, "rilasciando la map muore anche la sorgente");

  Stream *evens = stream_filter(is_even, NULL, integers_from(1));
  n = take(evens, 3, out);
  CHECK_VALUES(out, n, "filter", 2, 4, 6);
  CHECK_EQ(LIVE() - base, 4, "3 celle del filtro + 1 della sorgente: le scartate sono già morte");
  stream_release(evens);
  CHECK_EQ(LIVE() - base, 0, "rilasciando il filtro muore anche la sorgente");
}

static void gli_stream_vuoti_rilasciano(void) {
  long base = LIVE();
  CHECK(stream_map2(plus, NULL, integers_from(1), THE_EMPTY_STREAM) == THE_EMPTY_STREAM,
        "map2 con uno stream vuoto");
  CHECK_EQ(LIVE() - base, 0, "map2 rilascia l'altro stream, di cui aveva preso possesso");
  Value ten = 10;
  const Value xs[] = {1, 2, 3};
  CHECK(stream_filter(greater_than, &ten, array_to_stream(xs, 3)) == THE_EMPTY_STREAM,
        "filter senza elementi buoni");
  CHECK_EQ(LIVE() - base, 0, "filter rilascia le celle scartate");
  Value out[10];
  Stream *s = add_streams(integers_from(1), array_to_stream(xs, 3));
  size_t n = take(s, 10, out);
  CHECK_VALUES(out, n, "1+1, 2+2, 3+3", 2, 4, 6);
  CHECK(LIVE() - base > 0, "le celle lette sono vive finché qualcuno tiene s");
  stream_release(s);
  CHECK_EQ(LIVE() - base, 0, "add_streams finito: tutto rilasciato");
}

/* fibs e ones come nelle tappe 2 e 3. */
static Stream *fibs_rest(void *env) {
  Stream *fibs = *(Stream **)env;
  return add_streams(stream_retain(stream_tail(fibs)), stream_retain(fibs));
}
static Stream *fibs_second(void *env) { return cons_stream(1, fibs_rest, env); }

/* Legge fibs fino all'elemento n, rilascia fibs e restituisce quante celle restano vive. */
static long celle_rimaste_dopo_fibs(size_t n, Value atteso) {
  long base = LIVE();
  Stream *fibs;
  fibs = cons_stream(0, fibs_second, &fibs);
  CHECK_EQ(stream_ref(fibs, n), atteso, "fibs");
  stream_release(fibs);
  return LIVE() - base;
}

static Stream *ones_tail(void *env) { return stream_retain(*(Stream **)env); }

static void il_refcount_non_libera_i_cicli(void) {
  CHECK_EQ(celle_rimaste_dopo_fibs(10, 55), 3,
           "dopo 10 elementi restano 3 celle: la frontiera, tenuta da un ciclo");
  CHECK_EQ(celle_rimaste_dopo_fibs(70, 190392490709135.0), 3,
           "anche dopo 70: gli ambienti si rilasciano quando la coda è calcolata, il leak non cresce");
  long base = LIVE();
  Stream *ones;
  ones = cons_stream(1, ones_tail, &ones);
  stream_tail(ones);
  stream_release(ones);
  CHECK_EQ(LIVE() - base, 1, "ones punta a se stessa: il refcount resta 1 e la cella non muore");
}

int main(void) {
  printf("tappa 4 · chi possiede le celle\n");
  RUN(una_cella_nuova, "una cella nuova ha un proprietario");
  RUN(retain_e_release, "retain e release si bilanciano");
  RUN(ambiente_rilasciato_una_volta, "l'ambiente si rilascia una volta sola, appena non serve");
  RUN(la_testa_tiene_la_catena, "la testa tiene in vita le code calcolate");
  RUN(catena_lunga, "rilasciare un milione di celle a stack costante");
  RUN(consumare_senza_tenere_la_testa, "consumare senza tenere la testa: memoria costante");
  RUN(map_e_filter_possiedono_la_sorgente, "map e filter possiedono la sorgente");
  RUN(gli_stream_vuoti_rilasciano, "map2 e filter rilasciano anche quando restituiscono il vuoto");
  RUN(il_refcount_non_libera_i_cicli, "il refcount non libera i cicli (fibs, ones)");
  return test_summary("tappa 4");
}
