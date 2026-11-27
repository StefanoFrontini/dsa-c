# SICP 3.5 — Stream in C

Gli stessi stream del percorso in TypeScript (`../streams/`), riscritti in C, verso il player audio.
Le firme sono in [`stream.h`](stream.h), i corpi in [`stream.c`](stream.c) sono `TODO(n)` e li scrivi tu, una
tappa alla volta. I test in `test/` ti dicono quando una tappa è finita.

In TypeScript tre cose erano gratis, e in C diventano esplicite:

| in TypeScript | in C |
|---|---|
| la coda è una lambda `() => integers_from(n + 1)` | una **funzione** (`TailFn`) più il suo **ambiente** (`void *env`): i "parametri catturati" messi a mano in una struct sull'heap |
| la lambda cattura le variabili | catturare una variabile vuol dire passare il suo **indirizzo** (`&ones`); catturarne il valore vuol dire **copiarlo** nell'ambiente |
| il garbage collector libera le celle | **qualcuno** deve chiamare `free`: chi possiede le celle? (tappa 4), e i cicli? (tappa 5) |

## Come si lavora

```sh
cd antirez/sicp/streams-c
make t1          # solo la tappa 1 (t2, t3, t4, t5 per le altre)
make test        # tutte le tappe
make clean
```

- I binari finiscono in `$TMPDIR/streams-c`, fuori dal repo.
- Si compila con `-O0`, AddressSanitizer e UBSan. `-O0` toglie l'ottimizzazione delle chiamate in coda: una
  ricorsione dove serve un ciclo finisce lo stack (8 MB) e il test va in crash. AddressSanitizer segnala gli
  accessi fuori dai limiti e i puntatori a variabili locali di funzioni già tornate (`stack-use-after-return`).
- Ogni test gira in un processo figlio (`fork`): un crash (anche l'`abort` di un `TODO`) o un test che dura più
  di 10 secondi fanno fallire solo quel test.
- **Nelle tappe 1–3 la memoria non si libera mai**: allocano e basta. Dalla tappa 4 ogni cella ha un proprietario.
- Segui l'ordine delle tappe; puoi aggiungere funzioni `static` di supporto, ma non cambiare le firme di `stream.h`.
- I suggerimenti sono chiusi in `<details>`: aprili solo dopo averci provato.

---

## Tappa 1 — Una cella con la coda ritardata

Da implementare: `cons_stream`, `stream_head`, `stream_tail`, `stream_ref`, `take`, `integers_from`,
`stream_enumerate_interval`, `array_to_stream`. Test: `make t1`.

La cella è già nella `struct Stream`: la testa, la funzione della coda e il suo ambiente. `cons_stream` alloca la
cella e **non** chiama `tail_fn`; `stream_tail` la chiama passandole `env`. Ogni stream "con parametri"
(`integers_from(n)`, `stream_enumerate_interval(low, high)`, `array_to_stream(xs, n)`) ha bisogno della sua
funzione di coda e del suo ambiente.

<details><summary>Suggerimento</summary>

- `integers_from(n)`: l'ambiente è il prossimo numero. Alloca un `Value` sull'heap, mettici `n + 1` e scrivi una
  `static Stream *integers_tail(void *env)` che lo legge e chiama `integers_from`.
- Quando l'ambiente ha più campi (`low` e `high`, oppure l'array e la posizione) definisci una piccola struct.
- `take` e `stream_ref` vanno scritte con un **ciclo**: il test del milione di elementi lo verifica.
- `take` non deve forzare la coda dopo l'ultimo elemento richiesto: il test "take non forza oltre" conta le code.
</details>

Domande per te:
1. Perché l'ambiente di `integers_from` deve stare sull'heap? Cosa succederebbe con `Value next = n + 1;` e
   `cons_stream(n, integers_tail, &next)`?
2. `array_to_stream` *prende in prestito* l'array. Scrivi un caso in cui lo stream sopravvive all'array: cosa
   leggerebbe la coda? In TypeScript il problema c'era?
3. In TypeScript `take` era ricorsiva e funzionava su un milione di elementi? Perché in C serve un ciclo?

## Tappa 2 — Memoizzazione

Nessuna funzione nuova: aggiungi i campi che servono nella `struct Stream` (in `stream.h`, dove c'è il commento) e
cambia `cons_stream` e `stream_tail`. Test: `make t2`.

È la tappa 2 di TypeScript (`memo`), con una differenza: in C la memo sta **dentro la cella** invece che in una
closure che avvolge la coda.

<details><summary>Suggerimento</summary>

- Ti servono la coda calcolata e un modo per sapere **se** è già stata calcolata. `NULL` non basta: è anche lo
  stream vuoto, un risultato valido (test "anche la coda vuota").
- Il test `ones_implicito` costruisce `ones` passando `&ones` come ambiente: la coda legge la variabile quando
  viene forzata, dopo l'assegnamento. È la closure sulla variabile di `cycle` (tappa 9), scritta a mano.
</details>

Domande per te:
1. Dopo che la coda è stata calcolata, la cella ha ancora bisogno di `tail_fn` e di `env`? Cosa ne faresti?
   (Tienilo a mente per la tappa 4.)
2. In `ones_implicito` l'ambiente è `&ones`, l'indirizzo di una variabile **locale** del test. Quando diventerebbe
   un puntatore pendente?
3. `stream_tail` scrive dentro la cella. Cosa vuol dire per uno stream condiviso fra due thread (pensa agli attori
   del player)?

## Tappa 3 — map, filter e operazioni

Da implementare: `stream_map`, `stream_map2`, `stream_filter`, `add_streams`, `mul_streams`, `scale_stream`.
Test: `make t3`.

In TypeScript `scale_stream` era `stream_map(x => x * factor, s)`: la lambda catturava `factor`. In C una
funzione non può catturare niente, quindi `MapFn`, `MapFn2` e `Pred` ricevono un **contesto** `void *ctx` scelto
da chi chiama: `stream_map(f, ctx, s)` chiamerà `f(x, ctx)` per ogni elemento.

<details><summary>Suggerimento</summary>

- `stream_map`: se `s` è vuoto, vuoto; altrimenti una cella con testa `f(head, ctx)` e un ambiente che ricorda
  `f`, `ctx` e `s` (una struct). La coda applica `stream_map` alla coda di `s`.
- `stream_filter`: è la tua tappa 3 in TypeScript. Prima un **ciclo** che scarta gli elementi finché il predicato
  è falso, poi una cella. Il predicato una volta sola per elemento.
- `add_streams`, `mul_streams` sono `stream_map2` con una funzione `static`. `scale_stream` deve dare a
  `stream_map` un `ctx` che punti a `factor`… ma quale `factor`? Il test `scaled_ints` forza la coda quando
  `scale_stream` è già tornata, e AddressSanitizer controlla.
- `fibs` nel test è definito come in SICP: tre celle e `add_streams(stream_tail(fibs), fibs)`.
</details>

Domande per te:
1. Perché `scale_stream` non può passare `&factor` a `stream_map`? Che errore dà AddressSanitizer, e perché
   senza AddressSanitizer potrebbe *sembrare* funzionare?
2. In `stream_map` l'ambiente deve contenere `ctx` (il puntatore) o il valore a cui punta? Chi decide quanto vive
   il contesto?
3. Il test `fibs_implicito` calcola F(78) in un istante. Quanto ci metterebbe senza memo, e perché?
4. In `fibs`, chi punta a chi? Disegna le celle e le frecce dopo `take(fibs, 5)`: c'è un ciclo? (Tappa 4.)

---

## Tappa 4 — Chi possiede le celle

Da implementare: `stream_retain`, `stream_release`, `cons_stream_owning`, `stream_advance`, `stream_live_cells`;
poi far rispettare la convenzione a tutte le funzioni delle tappe 1–3. Test: `make t4` (e `make test`: le tappe 1–3
devono restare verdi).

Finora nessuno liberava niente. Adesso ogni cella ha un **contatore di riferimenti**, come gli oggetti di toyforth
(`retain`/`release` in `../../toyforth/toyforth.c:129-137`): nasce a 1, il riferimento di chi l'ha creata, e muore
quando arriva a 0. La convenzione è scritta in `stream.h`, in testa alla sezione della tappa 4. In breve:

| funzione | gli stream che riceve | lo stream che restituisce |
|---|---|---|
| `cons_stream`, `integers_from`, `stream_enumerate_interval`, `array_to_stream` | — | nuovo (di chi chiama) |
| `stream_map`, `stream_map2`, `stream_filter`, `add_streams`, `mul_streams`, `scale_stream` | **ne prendono possesso** | nuovo |
| `stream_head`, `stream_ref`, `take` | **in prestito** | — |
| `stream_tail` | in prestito | **in prestito**: la coda appartiene alla cella |
| una `TailFn` | il suo ambiente | nuovo: la cella lo tiene come coda calcolata |
| `stream_advance` | ne prende possesso | nuovo (la coda) |

Due casi diversi per l'ambiente: con `cons_stream` la cella lo prende **in prestito** e non lo rilascia mai (come
`&ones`, che appartiene alla variabile del test); con `cons_stream_owning` lo **possiede** e chiama la sua funzione
di rilascio (`EnvRelease`) una volta sola, appena non serve più. Cioè **subito dopo aver calcolato la coda**
(domanda 1 della tappa 2), oppure quando la cella muore con la coda mai calcolata.

I test delle tappe 1–3 sono stati aggiornati alla convenzione in tre punti, e per ora `stream_retain`/`stream_release`
negli stub non fanno niente, così quei test continuano a passare:
- le code spia (`spy_tail`) e `ones_tail` restituiscono `stream_retain(...)`: una `TailFn` restituisce un riferimento
  nuovo, e quello stream resta anche a chi lo aveva;
- `fibs_rest` diventa `add_streams(stream_retain(stream_tail(fibs)), stream_retain(fibs))`: `add_streams` prende
  possesso dei suoi argomenti, ma le due celle restano anche a `fibs`. I due `retain` sono proprio i punti in cui lo
  stream è condiviso.

<details><summary>Suggerimento</summary>

- Nella `struct Stream` servono il contatore e la funzione di rilascio dell'ambiente (`NULL` se l'ambiente è in
  prestito). `cons_stream` può diventare `cons_stream_owning(head, tail_fn, env, NULL)`.
- Quando una cella muore ha **una sola** cosa da rilasciare: la coda calcolata (`result`) se `tail_fn` è `NULL`,
  altrimenti l'ambiente. Mai tutte e due: l'ambiente se n'è già andato quando la coda è stata calcolata.
- `stream_release` deve essere un **ciclo**: rilasciare la testa di un milione di celle calcolate fa morire la prima,
  che rilascia la seconda, che muore e rilascia la terza... Scritta ricorsiva, a `-O0` finisce lo stack (test
  "rilasciare un milione di celle").
- `stream_tail` restituisce un prestito, i costruttori prendono possesso: nella coda di `stream_map` serve
  `stream_map(f, ctx, stream_retain(stream_tail(e->s)))`. Senza `retain`, quando la cella rilascia il suo ambiente
  la sorgente scende di uno di troppo e AddressSanitizer segnala `heap-use-after-free`.
- Ogni ambiente che allochi va passato a `cons_stream_owning` con la sua funzione di rilascio: `free` basta per
  `integers_from` (un `Value`), mentre l'ambiente di `stream_map` deve prima rilasciare lo stream che contiene.
- `stream_filter` possiede lo stream che riceve: il ciclo che scarta deve rilasciare le celle scartate
  (`stream_advance`), e se non trova niente rilascia quello che ha. Lo stesso `stream_map2` quando uno dei due è
  vuoto: l'altro era suo.
</details>

Domande per te:
1. Perché `stream_tail` restituisce un prestito e non un riferimento nuovo? Cosa dovrebbe fare chi scrive
   `stream_ref` o `take` se restituisse un riferimento nuovo?
2. Nella coda di `stream_map` l'ordine è: calcolare la coda (con il `retain`), salvarla, poi rilasciare l'ambiente.
   Cosa succederebbe rilasciando l'ambiente **prima** di calcolare la coda?
3. Il test "consumare senza tenere la testa" percorre un milione di elementi con una cella viva alla volta. Cosa
   cambia se il test tiene anche la testa in una variabile? E se lo stream fosse `primes`, tenuto da una costante?
   (Tappa 8: `stream_to_gen(primes)`.)
4. Il test "il refcount non libera i cicli" verifica che dopo `fibs` restino 3 celle, sia dopo 10 elementi sia dopo
   70. Perché proprio 3, e perché non crescono? Cosa resterebbe se gli ambienti si rilasciassero solo alla morte
   della cella?
5. `scale_stream` alloca `factor` sull'heap e lo passa come contesto. Chi lo libera adesso? I test non lo vedono
   (contano le celle, non i contesti): come lo sistemeresti? (Suggerimento: il contesto è condiviso da tutte le
   celle della map.)
6. Su macOS AddressSanitizer non ha il rilevatore di leak (`detect_leaks is not supported on this platform`): per
   questo i test contano le celle con `stream_live_cells`. Come verificheresti che anche gli **ambienti** vengano
   liberati? (Pensa a `leaks --atExit`, che però non vede i processi figli dei test.)

---

## Tappa 5 — Cicli: refcount o arena

Da implementare: tutto `arena.c` (la struct la decidi tu), `stream_set_arena`, e i cambiamenti in `stream.c` perché
ogni cella sappia in quale regime vive. Test: `make t5` (e `make test`: le tappe 1–4 devono restare verdi, perché
gli stream fuori da un'arena funzionano esattamente come prima).

### Il problema

La tappa 4 l'ha misurato: dopo aver rilasciato `fibs` restano 3 celle, dopo `ones` una. Si tengono a vicenda (la memo
punta in avanti, l'ambiente all'indietro), nessun riferimento esterno le raggiunge, e nessun contatore arriva a 0. Il
refcount guarda solo i numeri, non chi è ancora raggiungibile: un ciclo per lui è indistinguibile da una struttura
in uso.

### Cos'è un'arena

Un allocatore che chiede a `malloc` pochi **blocchi grandi** e li taglia in pezzi uno dopo l'altro:

```
blocco (4096 byte)
[ cella | amb | cella | amb | cella | amb |  ......... libero ......... ]
                                          ^
                                          used: il prossimo pezzo comincia qui
```

- `arena_alloc(a, n)`: se nel blocco corrente ci sono ancora `n` byte, restituisce l'indirizzo di `used` e lo sposta
  avanti di `n` (arrotondato). È un'addizione: per questo si chiama *bump allocator*, "sposta il puntatore". Se non ci
  stanno, chiede un blocco nuovo a `malloc`.
- **Non si libera un pezzo alla volta.** Non esiste `arena_free_one`: `arena_free` restituisce tutti i blocchi
  insieme, e con loro tutto quello che c'era dentro, cicli compresi. Nessuno deve contare niente.

Dove si usa: nei compilatori (l'albero sintattico di un file vive finché si compila quel file: `BumpPtrAllocator` di
LLVM), nei server (tutto ciò che serve a una richiesta muore con la richiesta: i *pool* di nginx e di Apache), nei
giochi (un'arena per frame, svuotata a ogni frame), in Zig (`std.heap.ArenaAllocator` nella libreria standard). Da
TypeScript l'hai già usata senza saperlo: V8 alloca gli oggetti giovani proprio così, spostando un puntatore, e poi li
libera in blocco. La differenza è che il garbage collector prima **copia fuori** gli oggetti ancora vivi; un'arena
no, libera tutto. Attenzione al nome: in `malloc` di glibc e in jemalloc "arena" vuol dire un'altra cosa (una parte
dell'heap riservata a un gruppo di thread).

### Refcount contro arena

| | refcount (tappa 4) | arena |
|---|---|---|
| allocare | una `malloc` per cella | quasi sempre un'addizione |
| liberare | ogni cella appena non serve più | tutto insieme, solo alla fine |
| memoria mentre consumi | costante (una cella viva con `stream_advance`) | cresce con tutto quello che hai letto |
| cicli | restano (`fibs` 3 celle, `ones` 1) | nessun problema |
| costo di un riferimento | un `retain`/`release` (scritture in memoria; atomiche se ci sono thread) | niente |
| errore tipico | retain dimenticato → crash; release dimenticato → leak | un puntatore che sopravvive all'arena → pendente dopo `arena_free` |
| AddressSanitizer | ogni cella è un blocco suo: vede gli sconfinamenti | un pezzo confina col successivo nello stesso blocco: non li vede |
| risorse esterne (file, socket) | la `EnvRelease` le chiude | nessuno le chiude: l'arena non chiama niente |
| va bene per | vita indefinita, consumo senza fine | un lavoro con una fine chiara: un calcolo, una richiesta, un frame |

### Come convivono qui

La convenzione è in `stream.h`, nella sezione della tappa 5. In breve:
- `stream_set_arena(a)` rende attiva un'arena: le celle create da lì in poi, e i loro ambienti, nascono in `a`.
  `stream_set_arena(NULL)` torna a `malloc` e refcount. Restituisce l'arena di prima, così si ripristina.
- Per una cella dell'arena `stream_retain`, `stream_release` e la sua `EnvRelease` non fanno niente, e
  `stream_live_cells` non la conta: muore con `arena_free`.
- **L'arena segue la cella, non il codice.** Le code si calcolano quando qualcuno le forza, magari molto dopo
  `stream_set_arena(prev)`: le celle nuove devono nascere nell'arena della cella di cui si calcola la coda, non in
  quella attiva in quel momento.
- Precondizione: uno stream non mescola i regimi (domanda 4).

<details><summary>Suggerimento</summary>

- `arena.c`: l'arena tiene una lista di blocchi; ogni blocco ricorda quanto è grande e quanto ne è usato, e i dati
  vengono subito dopo la sua intestazione. Un array flessibile in fondo alla struct (`max_align_t data[];`) è già
  allineato per qualsiasi tipo. Arrotonda ogni richiesta al multiplo di `_Alignof(max_align_t)`, che è una potenza
  di 2.
- Quando il blocco corrente non basta: un blocco nuovo da `block_size` byte, o da `size` se la richiesta è più grande.
  Il resto del blocco vecchio va sprecato, e va bene così.
- `arena_free` è un ciclo sulla lista, come `stream_release`: salva il successivo prima di liberare il blocco.
- In `stream.c`: l'arena attiva è una variabile `static`. Ti servono **un punto solo** dove nasce una cella (ce l'hai
  già: `cell_malloc`) e **un punto solo** dove nasce un ambiente (oggi gli ambienti si allocano con `xmalloc` in sette
  posti diversi).
- La cella ricorda la sua arena (il campo nuovo nella struct). In `stream_tail`, mentre gira `tail_fn`, l'arena attiva
  deve essere quella della cella; dopo, ripristina quella di prima.
- `stream_retain`, `stream_release` e il rilascio dell'ambiente in `stream_tail`: per una cella dell'arena non fanno
  niente.
</details>

Domande per te:
1. Perché per una cella dell'arena `stream_release` non deve chiamare `free`? Cosa ti direbbe AddressSanitizer? E
   perché non si chiama nemmeno la sua `EnvRelease`? Pensa a `integers_from`, che adesso passa `free`.
2. Il test "l'arena segue la cella" forza le code di due stream mentre è attiva un'altra arena. Cosa succederebbe se
   le celle nuove nascessero nell'arena attiva? E dopo `arena_free` di quell'arena?
3. Il test "consumare nell'arena": quanti byte occupa uno stream di 100.000 elementi (`sizeof(Stream)` più
   l'ambiente di `integers_from`)? E un player che legge un campione alla volta a 44.100 Hz per un'ora? Quale regime
   sceglieresti per il player, e quale per calcolare F(70) o i primi 1000 primi?
4. Mescolare i regimi: con un'arena attiva, `stream_map(f, ctx, s)` dove `s` è stato creato fuori. Chi rilascia `s`?
   E al contrario: una cella del refcount che tiene una cella dell'arena, dopo `arena_free`?
5. Un riferimento **debole** punta a una cella senza contare nel suo refcount. Quale freccia del ciclo di `fibs`
   renderesti debole: la memo (in avanti) o l'ambiente (all'indietro)? Prova tutte e due, sia con chi tiene la testa
   sia con chi consuma con `stream_advance`. E per `ones`, che punta a se stessa? (Python affianca al refcount un
   raccoglitore dei cicli, il modulo `gc`; Swift invece chiede a te di scrivere `weak`.)
6. Se una funzione scrive un byte oltre la fine di una cella dell'arena, AddressSanitizer se ne accorge? Perché con
   `malloc` sì? (Facoltativo: `ASAN_POISON_MEMORY_REGION` in `<sanitizer/asan_interface.h>`.)
7. I test controllano che gli ambienti finiscano nell'arena con un limite inferiore su `arena_used`. Come
   verificheresti con `leaks` che nessun ambiente sia nato con `malloc`? (Tappa 4, domanda 6.)

---

## L'ultima tappa (in preparazione)

La preparo quando arrivi qui, così la adattiamo a come hai scritto la tappa 5.

6. **Il ponte verso il player.** Uno stream che tira i dati da una sorgente esterna (come `gen_to_stream`, o come
   `read_packet` che tira byte dal ring buffer), e una pipeline di campioni: `smooth`, `scale_stream` come volume,
   `zero_crossings`. Chi spinge, chi tira, dove sta il buffer, e quale regime di memoria.
