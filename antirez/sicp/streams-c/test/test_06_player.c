// Tappa 6 — il ponte verso il player: una sorgente esterna diventa uno stream, una pipeline di campioni, e un
// consumatore che tira a blocchi come la callback audio. Le sorgenti dei test contano quante volte vengono chiamate.
#include "../stream.h"
#include "test.h"

#define LIVE() ((long)stream_live_cells())

/* Una sorgente su un array: lo stato è l'array, la posizione e quante volte è stata chiamata. */
typedef struct {
  const Value *xs;
  size_t n, i;
  int calls;
} ArraySource;

static bool array_next(void *src, Value *out) {
  ArraySource *a = src;
  a->calls++;
  if (a->i == a->n) return false;
  *out = a->xs[a->i++];
  return true;
}

/* 0, 1, 2, ... fino a n - 1: un segnale lungo senza un array. */
typedef struct {
  long i, n;
  long calls;
} CountSource;

static bool count_next(void *src, Value *out) {
  CountSource *c = src;
  c->calls++;
  if (c->i == c->n) return false;
  *out = (Value)c->i++;
  return true;
}

/* ---------------------------------------------------------------- source_to_stream */

static void sorgente_una_volta_per_elemento(void) {
  long base = LIVE();
  const Value xs[] = {10, 20, 30, 40, 50};
  ArraySource a = {xs, 5, 0, 0};
  Stream *s = source_to_stream(array_next, &a);
  CHECK_EQ(a.calls, 1, "creare lo stream legge solo la testa");
  CHECK_EQ(stream_head(s), 10, "la testa è il primo valore");
  CHECK_EQ(stream_ref(s, 3), 40, "stream_ref(s, 3)");
  CHECK_EQ(a.calls, 4, "quattro elementi, quattro chiamate");
  CHECK_EQ(stream_ref(s, 3), 40, "di nuovo stream_ref(s, 3)");
  CHECK_EQ(a.calls, 4, "la memo: un valore già letto non si chiede di nuovo alla sorgente");
  Value out[10];
  size_t n = take(s, 10, out);
  CHECK_VALUES(out, n, "tutti i valori, poi la fine", 10, 20, 30, 40, 50);
  CHECK_EQ(a.calls, 6, "cinque valori più la chiamata che dice 'finita'");
  take(s, 10, out);
  CHECK_EQ(a.calls, 6, "anche la fine si memoizza: una sorgente finita non si richiama");
  stream_release(s);
  CHECK_EQ(LIVE() - base, 0, "rilasciato lo stream, nessuna cella resta");
}

static void sorgente_vuota(void) {
  long base = LIVE();
  ArraySource a = {NULL, 0, 0, 0};
  Stream *s = source_to_stream(array_next, &a);
  CHECK(s == THE_EMPTY_STREAM, "una sorgente già finita dà lo stream vuoto");
  CHECK_EQ(a.calls, 1, "una chiamata per scoprirlo");
  CHECK_EQ(LIVE() - base, 0, "nessuna cella");
}

static void la_sorgente_resta_di_chi_chiama(void) {
  long base = LIVE();
  const Value xs[] = {1, 2, 3, 4, 5};
  ArraySource a = {xs, 5, 0, 0}; /* sullo stack: AddressSanitizer si accorge se qualcuno la libera */
  Stream *s = source_to_stream(array_next, &a);
  CHECK_EQ(stream_ref(s, 2), 3, "tre elementi letti");
  stream_release(s);
  CHECK_EQ(LIVE() - base, 0, "lo stream è morto");
  Value x = 0;
  CHECK(array_next(&a, &x), "la sorgente è ancora viva dopo lo stream: era in prestito");
  CHECK_EQ(x, 4, "e riprende dal primo valore che lo stream non ha chiesto");
}

/* ---------------------------------------------------------------- la pipeline dei campioni */

static void smooth_media(void) {
  long base = LIVE();
  const Value xs[] = {0, 2, 4, 0};
  Value out[10];
  Stream *s = smooth(array_to_stream(xs, 4));
  size_t n = take(s, 10, out);
  CHECK_VALUES(out, n, "es. 3.76: la media di ogni coppia di campioni consecutivi", 1, 3, 2);
  stream_release(s);

  const Value one[] = {7};
  Stream *t = smooth(array_to_stream(one, 1));
  CHECK(t == THE_EMPTY_STREAM, "con un campione solo non c'è nessuna coppia");
  CHECK(smooth(THE_EMPTY_STREAM) == THE_EMPTY_STREAM, "smooth del vuoto");

  Stream *u = smooth(integers_from(0));
  CHECK_EQ(stream_ref(u, 1000), 1000.5, "anche su uno stream infinito");
  stream_release(u);
  CHECK_EQ(LIVE() - base, 0, "rilasciati, nessuna cella resta");
}

static void zero_crossings_libro(void) {
  CHECK_EQ(sign_change_detector(1, -1), 1, "da negativo a positivo");
  CHECK_EQ(sign_change_detector(-1, 1), -1, "da positivo a negativo");
  CHECK_EQ(sign_change_detector(2, 1), 0, "nessun cambio");
  CHECK_EQ(sign_change_detector(-2, -1), 0, "nessun cambio");
  CHECK_EQ(sign_change_detector(0, -1), 1, "lo zero conta come positivo");

  long base = LIVE();
  const Value sense[] = {1, 2, 1.5, 1, 0.5, -0.1, -2, -3, -2, -0.5, 0.2, 3, 4};
  Value out[20];
  Stream *z = zero_crossings(array_to_stream(sense, 13));
  size_t n = take(z, 20, out);
  CHECK_VALUES(out, n, "es. 3.74 sull'esempio del libro", 0, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1, 0, 0);
  stream_release(z);
  CHECK(zero_crossings(THE_EMPTY_STREAM) == THE_EMPTY_STREAM, "zero_crossings del vuoto");
  CHECK_EQ(LIVE() - base, 0, "rilasciato, nessuna cella resta");
}

static size_t count_crossings(Stream *s) {
  size_t k = 0;
  while (s != THE_EMPTY_STREAM) {
    if (stream_head(s) != 0) k++;
    s = stream_advance(s);
  }
  return k;
}

static void una_sorgente_due_lettori(void) {
  long base = LIVE();
  /* Il test della tappa 7 in TypeScript: 4 periodi di seno da 50 campioni, più un rumore che alterna +0.3 e -0.3. */
  Value clean[200], noisy[200];
  for (int i = 0; i < 200; i++) {
    clean[i] = sin(2 * M_PI * (i + 0.5) / 50);
    noisy[i] = clean[i] + (i % 2 == 0 ? 0.3 : -0.3);
  }
  size_t real = count_crossings(zero_crossings(array_to_stream(clean, 200)));
  CHECK_EQ(real, 7, "4 discese e 3 salite: il seno parte positivo, e il primo campione confrontato con 0 non è un passaggio");
  size_t spurious = count_crossings(zero_crossings(array_to_stream(noisy, 200)));
  CHECK(spurious > real, "il rumore aggiunge passaggi spuri");

  ArraySource a = {noisy, 200, 0, 0};
  size_t smoothed = count_crossings(zero_crossings(smooth(source_to_stream(array_next, &a))));
  CHECK_EQ(smoothed, real, "smooth toglie i passaggi spuri");
  CHECK_EQ(a.calls, 201,
           "smooth e zero_crossings leggono il loro stream due volte, ma la sorgente dà ogni campione una volta sola");
  CHECK_EQ(LIVE() - base, 0, "consumati con stream_advance, nessuna cella resta");
}

/* ---------------------------------------------------------------- il consumatore */

static void stream_fill_copia_e_avanza(void) {
  long base = LIVE();
  Value out[8];
  Stream *s = integers_from(0);
  CHECK_EQ(stream_fill(&s, out, 4), 4, "quattro valori chiesti, quattro copiati");
  CHECK_VALUES(out, 4, "i primi quattro", 0, 1, 2, 3);
  CHECK_EQ(stream_head(s), 4, "s è andato avanti: la sua testa è il prossimo valore da dare");
  CHECK_EQ(LIVE() - base, 1, "le celle già date sono morte: resta solo quella di s");
  CHECK_EQ(stream_fill(&s, out, 2), 2, "il blocco dopo");
  CHECK_VALUES(out, 2, "riprende da dove era arrivato", 4, 5);
  stream_release(s);

  const Value xs[] = {7, 8, 9};
  Stream *t = array_to_stream(xs, 3);
  CHECK_EQ(stream_fill(&t, out, 5), 3, "lo stream finisce prima: tre valori su cinque");
  CHECK_VALUES(out, 3, "i tre valori", 7, 8, 9);
  CHECK(t == THE_EMPTY_STREAM, "alla fine *s è lo stream vuoto");
  CHECK_EQ(stream_fill(&t, out, 5), 0, "da uno stream finito, niente");
  CHECK_EQ(LIVE() - base, 0, "nessuna cella resta");
}

static void il_player_legge_uno_avanti(void) {
  long base = LIVE();
  CountSource c = {0, 1000000, 0};
  Stream *s = source_to_stream(count_next, &c);
  Value out[512];
  stream_fill(&s, out, 512);
  CHECK_EQ(out[511], 511, "il primo blocco");
  CHECK_EQ(c.calls, 513, "512 campioni dati, ma la sorgente ne ha già dato uno in più: la testa di s");
  stream_fill(&s, out, 512);
  CHECK_EQ(out[0], 512, "il secondo blocco riparte da quel campione");
  CHECK_EQ(c.calls, 1025, "sempre uno solo in anticipo");
  stream_release(s);
  CHECK_EQ(LIVE() - base, 0, "nessuna cella resta");
}

static void il_player_a_memoria_costante(void) {
  long base = LIVE();
  /* Un secondo di audio a 44.100 Hz: sorgente → smooth → volume a metà, consumato a blocchi di 512 come
   * farebbe la callback audio. */
  CountSource c = {0, 44100, 0};
  Stream *s = scale_stream(smooth(source_to_stream(count_next, &c)), 0.5);
  Value out[512];
  long k = 0, max_live = 0;
  int wrong = 0;
  size_t got;
  while ((got = stream_fill(&s, out, 512)) > 0) {
    for (size_t j = 0; j < got; j++, k++)
      if (out[j] != (k + 0.5) * 0.5) wrong++; /* (k + (k + 1)) / 2, a metà volume */
    if (LIVE() - base > max_live) max_live = LIVE() - base;
  }
  CHECK_EQ(k, 44099, "44.100 campioni, uno in meno dopo smooth");
  CHECK_EQ(wrong, 0, "ogni campione è la media di due, a metà volume");
  CHECK(max_live <= 16, "memoria costante: tra un blocco e l'altro vivono solo poche celle, non tutto quello già suonato");
  CHECK_EQ(c.calls, 44101, "ogni campione chiesto una volta sola, più la chiamata che dice 'finita'");
  CHECK_EQ(LIVE() - base, 0, "finito lo stream, nessuna cella resta");
}

int main(void) {
  printf("tappa 6 · il ponte verso il player\n");
  RUN(sorgente_una_volta_per_elemento, "source_to_stream: una chiamata per elemento, e solo quando serve");
  RUN(sorgente_vuota, "source_to_stream: una sorgente già finita");
  RUN(la_sorgente_resta_di_chi_chiama, "source_to_stream: la sorgente è in prestito");
  RUN(smooth_media, "smooth: la media di due campioni consecutivi");
  RUN(zero_crossings_libro, "zero_crossings: il primo campione confrontato con 0");
  RUN(una_sorgente_due_lettori, "smooth e zero_crossings su una sorgente: ogni campione letto una volta");
  RUN(stream_fill_copia_e_avanza, "stream_fill: copia un blocco e fa avanzare lo stream");
  RUN(il_player_legge_uno_avanti, "stream_fill: la sorgente è sempre un campione avanti");
  RUN(il_player_a_memoria_costante, "un secondo di audio a blocchi di 512, a memoria costante");
  return test_summary("tappa 6");
}
