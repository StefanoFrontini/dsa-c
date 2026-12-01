/* SICP JS 3.5 — stream in C.
 * Le firme sono fissate (i test le usano), i corpi li scrivi tu in stream.c,
 * una tappa alla volta. Percorso e domande: README.md. Test: `make test` oppure
 * `make t1` (solo la tappa 1), `make t2`, ...
 *
 * In TypeScript la coda era una lambda: `() => integers_from(n + 1)`. In C non
 * ci sono closure, quindi la coda diventa due cose: una funzione (TailFn) e il
 * suo ambiente (env), cioè i "parametri catturati" messi a mano in una struct
 * sull'heap. */

#ifndef STREAM_H
#define STREAM_H

#include <stdbool.h>
#include <stddef.h>

#include "arena.h" /* tappa 5 */

/* Il tipo degli elementi: double basta per gli interi esatti fino a 2^53 e per
 * i campioni audio. */
typedef double Value;

typedef struct Stream Stream;

/* Calcola la coda a partire dal suo ambiente: è il corpo della lambda della
 * coda. */
typedef Stream *(*TailFn)(void *env);

/* Tappa 4: rilascia un ambiente posseduto da una cella (libera la sua memoria e
 * rilascia gli stream che contiene). Vedi cons_stream_owning. */
typedef void (*EnvRelease)(void *env);

struct Stream {
  Value head;
  // Stream *(*tail_fn)(void *env);
  TailFn tail_fn; /* la coda ritardata: funzione... */
  void *env;      /* ...più il suo ambiente */
  /* Tappa 2: aggiungi qui i campi che servono alla memoizzazione. */
  Stream *result;
  /* Tappa 4: aggiungi qui il contatore dei riferimenti e quello che serve per
   * rilasciare l'ambiente. */
  int refcount;
  EnvRelease env_rel_fn;
  /* Tappa 5: aggiungi qui quello che serve a una cella per sapere se vive in
   * un'arena, e in quale. */
  Arena *arena;
};

/* Lo stream vuoto è il puntatore NULL. */
#define THE_EMPTY_STREAM ((Stream *)NULL)

/* -------------------------------------------------------------------------
 * Tappa 1 — una cella con la coda ritardata
 * ------------------------------------------------------------------------- */

/* Costruisce una cella. NON chiama tail_fn: la coda si calcola solo quando
 * qualcuno la forza. */
Stream *cons_stream(Value head, TailFn tail_fn, void *env);

Value stream_head(Stream *s);

/* Forza la coda: è qui che il calcolo ritardato viene eseguito. (Tappa 2: una
 * volta sola.) */
Stream *stream_tail(Stream *s);

/* L'elemento di indice n (0 = la testa). */
Value stream_ref(Stream *s, size_t n);

/* Copia i primi n elementi in out (che ha posto per almeno n valori) e
 * restituisce quanti ne ha copiati (meno di n se lo stream finisce prima). Non
 * forza più code del necessario. */
size_t take(Stream *s, size_t n, Value *out);

/* n, n+1, n+2, ... all'infinito. */
Stream *integers_from(Value n);

/* low, low+1, ..., high (vuoto se low > high). */
Stream *stream_enumerate_interval(Value low, Value high);

/* Gli elementi di xs[0..n-1]. Lo stream *prende in prestito* xs: l'array deve
 * vivere quanto lo stream. */
Stream *array_to_stream(const Value *xs, size_t n);

/* -------------------------------------------------------------------------
 * Tappa 2 — memoizzazione: nessuna funzione nuova, cambia stream_tail (e la
 * struct qui sopra).
 * ------------------------------------------------------------------------- */

/* -------------------------------------------------------------------------
 * Tappa 3 — map, filter, operazioni
 * In TS `x => x * factor` catturava factor; in C la funzione riceve un contesto
 * `ctx` scelto da chi chiama.
 * ------------------------------------------------------------------------- */

typedef Value (*MapFn)(Value x, void *ctx);
typedef Value (*MapFn2)(Value x, Value y, void *ctx);
typedef bool (*Pred)(Value x, void *ctx);

/* f(x0, ctx), f(x1, ctx), ... Come in SICP la testa si calcola subito, la coda
 * solo quando serve. */
Stream *stream_map(MapFn f, void *ctx, Stream *s);

/* f(a0, b0, ctx), f(a1, b1, ctx), ... Finisce quando finisce il più corto. */
Stream *stream_map2(MapFn2 f, void *ctx, Stream *a, Stream *b);

/* Gli elementi per cui pred è vero. Stack costante anche se scarta milioni di
 * elementi di fila; pred si chiama una volta sola per elemento. */
Stream *stream_filter(Pred pred, void *ctx, Stream *s);

Stream *add_streams(Stream *a, Stream *b);
Stream *mul_streams(Stream *a, Stream *b);
Stream *scale_stream(Stream *s, Value factor);

/* -------------------------------------------------------------------------
 * Tappa 4 — chi possiede le celle
 *
 * Ogni cella ha un contatore di riferimenti: nasce a 1 (il riferimento di chi
 * l'ha creata) e muore quando arriva a 0. La convenzione, scritta qui perché
 * ogni funzione la rispetti:
 *
 * - Una funzione che restituisce uno Stream* restituisce un riferimento NUOVO:
 *   appartiene a chi chiama, che prima o poi lo rilascia con stream_release.
 *   Unica eccezione: stream_tail.
 * - stream_tail restituisce un riferimento IN PRESTITO: la coda appartiene alla
 *   cella (è la sua memo) e resta valida finché la cella è viva. Per tenerla
 *   più a lungo: stream_retain.
 * - stream_map, stream_map2, stream_filter, add_streams, mul_streams e
 *   scale_stream PRENDONO POSSESSO degli stream che ricevono: chi chiama non
 *   deve più rilasciarli. Per passare uno stream che vuoi continuare a usare,
 *   fai prima stream_retain.
 * - stream_head, stream_ref e take PRENDONO IN PRESTITO lo stream: non cambiano
 *   i riferimenti.
 * - Una TailFn restituisce un riferimento NUOVO: la cella lo tiene come coda
 *   calcolata e lo rilascia quando muore.
 * - cons_stream prende in prestito env (la cella non lo rilascia mai: per
 *   esempio &ones, che appartiene a chi l'ha dichiarata); cons_stream_owning ne
 *   prende possesso.
 * ------------------------------------------------------------------------- */

/* Come cons_stream, ma la cella possiede env: chiama release_env(env) una volta
 * sola, appena env non serve più. Cioè subito dopo aver calcolato la coda,
 * oppure quando la cella muore senza che la coda sia mai stata calcolata. */
Stream *cons_stream_owning(Value head, TailFn tail_fn, void *env,
                           EnvRelease release_env);

/* Un riferimento in più a s, che può essere lo stream vuoto. Restituisce s,
 * così si può scrivere f(stream_retain(s)). */
Stream *stream_retain(Stream *s);

/* Un riferimento in meno a s, che può essere lo stream vuoto. Una cella che
 * resta senza riferimenti muore: rilascia la sua coda calcolata, oppure il suo
 * ambiente se la coda non è mai stata calcolata. Stack costante anche su una
 * catena di un milione di celle. */
void stream_release(Stream *s);

/* Prende possesso di s e restituisce un riferimento nuovo alla sua coda: per
 * percorrere uno stream senza tenerne la testa, s = stream_advance(s). */
Stream *stream_advance(Stream *s);

/* Quante celle sono vive in questo momento (create e non ancora liberate). I
 * test lo usano per contare. */
size_t stream_live_cells(void);

/* -------------------------------------------------------------------------
 * Tappa 5 — cicli: refcount o arena
 *
 * Il refcount non libera i cicli (fibs lascia 3 celle, ones 1). Un'arena
 * (arena.h) libera tutto insieme, cicli compresi, ma niente prima. Le due
 * strade convivono: ogni cella vive in UN regime, deciso quando nasce.
 *
 * - Una cella creata mentre un'arena è attiva (stream_set_arena) vive in
 *   quell'arena, e così il suo ambiente: per l'arena stream_retain e
 *   stream_release non fanno niente, la sua EnvRelease non viene mai chiamata,
 *   e non conta in stream_live_cells. Muore con arena_free, insieme a tutte le
 *   altre celle dell'arena.
 * - L'arena segue la cella, non il codice: quando stream_tail calcola la coda
 *   di una cella, le celle e gli ambienti nuovi nascono nell'arena di QUELLA
 *   cella (o con malloc, se la cella non è in un'arena), qualunque sia l'arena
 *   attiva in quel momento.
 * - Precondizione: uno stream non mescola i regimi. Una cella dell'arena non
 *   tiene celle del refcount, e viceversa (README, domanda 4).
 * ------------------------------------------------------------------------- */

/* Da qui in poi le celle nuove (e i loro ambienti) nascono nell'arena a; NULL
 * torna a malloc e refcount. Restituisce l'arena attiva prima, così si può
 * ripristinare: Arena *prev = stream_set_arena(a); ... stream_set_arena(prev);
 */
Arena *stream_set_arena(Arena *a);

/* -------------------------------------------------------------------------
 * Tappa 6 — il ponte verso il player
 *
 * Finora gli stream nascevano da numeri (integers_from) o da array. Il player
 * ha dei dati che arrivano da fuori (la rete, il decoder): uno stream li TIRA
 * da una sorgente, un campione alla volta e solo quando qualcuno lo chiede, e
 * il consumatore (la callback audio) li tira dallo stream a blocchi.
 * La convenzione della tappa 4 vale anche qui.
 * ------------------------------------------------------------------------- */

/* Una sorgente esterna: next(src, &x) mette in x il prossimo valore e
 * restituisce true, oppure restituisce false se la sorgente è finita. src è lo
 * stato della sorgente (un array e una posizione, un oscillatore, un ring
 * buffer...), che next riceve intatto: è il void *opaque di read_packet. */
typedef bool (*Source)(void *src, Value *out);

/* Lo stream dei valori di una sorgente. src è IN PRESTITO: resta di chi chiama
 * e deve vivere più dello stream. next si chiama una volta sola per elemento, e
 * solo quando serve: per la testa subito (una cella ha sempre la testa), per
 * ogni coda quando qualcuno la forza. Sorgente già finita: lo stream vuoto. */
Stream *source_to_stream(Source next, void *src);

/* Es. 3.76: (x0 + x1) / 2, (x1 + x2) / 2, ... un elemento in meno di s (meno
 * di due elementi: lo stream vuoto). Prende possesso di s. */
Stream *smooth(Stream *s);

/* Es. 3.74: 1 se il segnale passa da negativo a non negativo, -1 se passa da
 * non negativo a negativo, 0 altrimenti. */
Value sign_change_detector(Value current, Value previous);

/* sign_change_detector(x0, 0), sign_change_detector(x1, x0), ...: lo stesso
 * numero di elementi di s, il primo confrontato con 0. Prende possesso di s. */
Stream *zero_crossings(Stream *s);

/* Il consumatore del player: copia in out fino a n valori di *s e fa avanzare
 * *s oltre quelli copiati, senza tenere la testa. *s è un riferimento di chi
 * chiama, prima e dopo (alla fine può essere lo stream vuoto). Restituisce
 * quanti valori ha copiato: meno di n solo se lo stream è finito. */
size_t stream_fill(Stream **s, Value *out, size_t n);

#endif
