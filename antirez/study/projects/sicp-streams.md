# SICP 3.5 Streams in TypeScript e in C (percorso a tappe)  — stato: working
Path: `sicp/streams/src/stream.ts`, `sicp/streams/src/generators.ts`, `sicp/streams/src/animation.ts`, `sicp/streams/test/`, `sicp/streams-c/` · Percorso: `sicp/streams/README.md`, `sicp/streams-c/README.md` · Ultima modifica: 2026-12-10

## Cosa fa
Implementazione degli stream del capitolo 3.5 di SICP (edizione JS) a tappe, con le firme fissate in
`sicp/streams/src/stream.ts` e un file di test per tappa in `sicp/streams/test/`.
Concetti e domande di autoverifica (con le risposte) nell'area [Stream (SICP 3.5)](../notes/sicp-streams.md).

## Come si compila / si esegue
```sh
cd antirez/sicp/streams
node --test test/01-basi.test.ts     # una tappa alla volta (Node 24 esegue i .ts)
npm test                             # tutte le tappe
npm run typecheck                    # tsc --noEmit

cd antirez/sicp/streams-c
make t1                              # tappa 1 in C (t2…t6; make test per tutte)
make play                            # facoltativo: tappa 6, lo stream suona (SDL3)
```

## Esito verifica
- 9 tappe: 54/54 test (`npm test`), typecheck senza errori (2026-10-31).
- Stream in C, tappa 1: 6/6 (`make t1`, ASan e UBSan puliti, 2026-11-04); tappa 2: 4/4 (`make t2`, 2026-11-07); tappe 1-3: 16/16 (`make test`, 2026-11-11); tappe 1-4: 25/25 (`make test`, 2026-11-22), e 0 leak con `leaks --atExit` su programmi che usano i costruttori e `scale_stream`; tappe 1-5: 34/34 (`make test`, 2026-12-01), 0 leak con `leaks` sia nel regime refcount sia con tutti i costruttori nell'arena; tappe 1-6: 43/43 (`make test`, 2026-12-06), 0 leak con `leaks` su `source_to_stream` e su `smooth` + `zero_crossings`, `play.c` verificata con `SDL_AUDIO_DRIVER=dummy` (88.200 campioni a SDL, 0 celle vive).

## Cosa funziona
- Tappa 1: `cons_stream` con coda ritardata, `take` che non forza oltre l'ultimo elemento, `array_to_stream`, `integers_from`.
- Tappa 2: `memo` con flag separato dal valore, `cons_stream` memoizzato.
- Tappa 3: `stream_map` su più stream, `stream_filter` iterativo (stack costante, un test del predicato per elemento), `add_streams`/`mul_streams`/`scale_stream`.
- Tappa 4: `ones`, `integers`, `fibs`, `sieve`, `primes`/`is_prime`, `merge` + `hamming`, `factorials`.
- Tappa 5: `partial_sums` implicito e lineare, `sqrt_stream`, `pi_stream`, `euler_transform`, `make_tableau`/`accelerated_sequence`, `integrate_series`, `exp_series`, `sine_series`/`cosine_series`.
- Tappa 6: `integral` con l'integrando come thunk, `solve` (Eulero; `solve(y => y, 1, 0.001)` ≈ e).
- Tappa 7: `sign_change_detector`, `zero_crossings` con lo 0 davanti, `smooth`, `smoothed_zero_crossings` come composizione.
- Tappa 8 (`src/generators.ts`): `integers_from_gen`, `take_gen` (controlla `done`, non chiede valori in più), `map_gen`/`filter_gen` come cicli, i ponti `stream_to_gen`/`gen_to_stream` (memoizzato, un `next()` per valore), `sieve_gen`.
- Tappa 9 (`src/animation.ts`): `iterate` (la `f` sta nella coda: un passo per livello, niente calcoli in anticipo), `cycle` circolare con k celle (la coda dell'ultima torna alla prima), `play` con `requestAnimationFrame` come orologio (indice assoluto dal primo frame, elementi in ritardo attraversati ma non disegnati, avanzamento con un ciclo, `stop`). Colla con il browser in `sicp/language-picture/animation.ts`: livelli di `right_split` con `iterate`, andata e ritorno 0…5…1 con `take` + `cycle`, `play` con `requestAnimationFrame`; verificata nel browser (`animation.html`, build `tsc -p tsconfig.anim.json`).

- Stream in C, tappa 1 (`sicp/streams-c/stream.c`): coda come `TailFn` + ambiente sull'heap, `take` e `stream_ref` come cicli (un milione di elementi a stack costante), `integers_from`, `stream_enumerate_interval`, `array_to_stream` che prende in prestito l'array, allocazioni solo quando nasce una cella.
- Stream in C, tappa 2: memo dentro la cella, con `tail_fn` messo a `NULL` come flag "già calcolata" (anche la coda vuota si memoizza); `ones` implicito con `&ones`.
- Stream in C, tappa 3: `stream_map`/`stream_map2` con un contesto `void *ctx` preso in prestito, `stream_filter` come ciclo, `add_streams`/`mul_streams` con `stream_map2`, `scale_stream` con il fattore copiato sull'heap; `fibs` implicito lineare grazie alla memo.
- Stream in C, tappa 4: `refcount` ed `EnvRelease` nella cella, `stream_retain`/`stream_release` (un ciclo: un milione di celle a stack costante), ambiente rilasciato in `stream_tail` appena la coda è calcolata, `stream_advance` per consumare senza tenere la testa, map/map2/filter che possiedono la sorgente, `scale_stream` con un ambiente suo (`{ fact, s }`), costruttori con `cons_stream_owning(..., free)`, contatore `stream_live_cells`.
- Stream in C, tappa 5 (`sicp/streams-c/arena.c`): un'arena con i blocchi in lista (il corrente in testa), `max_align_t data[]` come array flessibile, pezzi arrotondati con `(x + A - 1) & ~(A - 1)`, `arena_used` come contatore; le celle ricordano la loro arena (`stream_set_arena`), `stream_tail` fa nascere la coda nell'arena della cella, retain/release/`EnvRelease` non fanno niente per le celle dell'arena; `fibs` e `ones` muoiono con `arena_free`.
- Stream in C, tappa 6: `source_to_stream` (una chiamata a `next` per elemento e solo quando serve, `src` in prestito, ambiente con `cons_stream_owning(..., free)`), `smooth` e `zero_crossings` con `stream_map2` (retain sulla coda; `zero_davanti` come cella unica che possiede un riferimento a `s`; adattatore `static` per `sign_change_detector`), `stream_fill` con `stream_advance`: un secondo di audio a blocchi di 512 con al massimo 4 celle vive. `play.c`: la callback `feed` di SDL3 tira i campioni con `stream_fill`, li converte in `float`, conta in byte e segnala la fine con `done`.

## Cosa manca
- La prima bozza `sicp/streams/streams.ts` (commentata) resta come storia: `make_stream(h, t)` riceveva la coda già calcolata e andava in stack overflow.
- `sicp/pair.ts` (commentato): esperimenti di coppia procedurale (SICP 2.1.3, es. 2.4); `pair.ts:53` `head2` restituisce `p` inesistente.

## Concetti applicati
- [Coda ritardata (thunk) e valutazione eager](../notes/sicp-streams.md#coda-ritardata-thunk-e-valutazione-eager)
- [Memoizzazione delle code e memoria](../notes/sicp-streams.md#memoizzazione-delle-code-e-memoria)
- [stream_map, stream_filter e la pigrizia](../notes/sicp-streams.md#stream_map-stream_filter-e-la-pigrizia)
- [Stream infiniti e definizioni implicite](../notes/sicp-streams.md#stream-infiniti-e-definizioni-implicite)
- [Sequenze di approssimazioni e acceleratori](../notes/sicp-streams.md#sequenze-di-approssimazioni-e-acceleratori)
- [Serie di potenze come stream di coefficienti](../notes/sicp-streams.md#serie-di-potenze-come-stream-di-coefficienti)
- [Ritardo esplicito: integral e solve](../notes/sicp-streams.md#ritardo-esplicito-integral-e-solve)
- [Segnali come stream: zero crossing e smooth](../notes/sicp-streams.md#segnali-come-stream-zero-crossing-e-smooth)
- [Generatori JS: stream senza memoria](../notes/sicp-streams.md#generatori-js-stream-senza-memoria)
- [Animazione: lo stream dice cosa, l'orologio dice quando](../notes/sicp-streams.md#animazione-lo-stream-dice-cosa-lorologio-dice-quando)
- [Stream in C: la closure scritta a mano](../notes/sicp-streams.md#stream-in-c-la-closure-scritta-a-mano)
- [Stream in C: la memo dentro la cella](../notes/sicp-streams.md#stream-in-c-la-memo-dentro-la-cella)
- [Stream in C: map, filter e il contesto](../notes/sicp-streams.md#stream-in-c-map-filter-e-il-contesto)
- [Stream in C: chi possiede le celle](../notes/sicp-streams.md#stream-in-c-chi-possiede-le-celle)
- [Stream in C: i cicli e l'arena](../notes/sicp-streams.md#stream-in-c-i-cicli-e-larena)
- [Stream in C: il ponte verso il player](../notes/sicp-streams.md#stream-in-c-il-ponte-verso-il-player)
- [Stream dalla rete: fetch, HTML e socket](../notes/sicp-streams.md#stream-dalla-rete-fetch-html-e-socket)

## Prossimo passo consigliato
Il **player vero** (README di `sicp/streams-c/`, "Dopo l'ultima tappa"): un ring buffer di PCM come `Source` (un produttore e un consumatore: due atomici), la callback di SDL che tira con `stream_fill` senza chiedere più dei campioni disponibili e mette zeri quando la rete non tiene il passo, le celle da un pool preallocato invece di `malloc` nel thread audio.
