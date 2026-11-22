# Stream (SICP 3.5) in TypeScript
Periodo: 2026-10-03 → 2026-10-31 (9 tappe fatte, 54/54 test) · Percorso a tappe con test in `sicp/streams/README.md` · Progetto: [sicp-streams](../projects/sicp-streams.md)

## Introduzione: perché vale la pena padroneggiare gli stream

Il valore principale è un'idea: separare *che cosa* è una sequenza di dati da *quanto* e *quando* la si consuma.
Chi produce descrive la sequenza, magari infinita; chi consuma decide quanto leggerne e a che ritmo. Da qui vengono
quattro vantaggi:

1. **Composizione.** Un programma diventa una catena di piccole trasformazioni indipendenti:
   `smoothed_zero_crossings = zero_crossings(smooth(s))` invece di un unico `while` con dentro tutto, come la
   versione di Alyssa.
2. **Memoria costante su dati enormi o infiniti.** Se nessuno tiene la testa, si elaborano un milione o un miliardo
   di elementi tenendone in memoria pochi (`integers_from`, `play`).
3. **Il tempo come dato.** SICP 3.5.5 propone gli stream come alternativa agli oggetti con stato: invece di un conto
   che cambia, lo stream dei suoi saldi. Senza assegnamenti è più facile ragionare sul codice e condividerlo fra
   thread.
4. **Le domande giuste.** Chi decide il ritmo? Cosa tengo in memoria (memo contro ricalcolo)? Chi possiede i dati?
   Chi tira e chi spinge? Sono le domande di qualunque sistema che elabora dati nel tempo.

### Dove è fondamentale

| ambito | dove compare lo stream | cosa serve di quello che hai imparato |
|---|---|---|
| **Audio e video** (il player) | byte di rete → pacchetti TS → frame PCM → dispositivo; filtri come `smooth`, volume come `scale_stream` | chi tira (`read_packet`, `networking/client_http.c:333`) e chi spinge (SDL3, `SDL_PutAudioStreamData`), buffer fra i due, scartare elementi per restare in orario |
| **Rete e protocolli** | TCP è uno stream di byte; HTTP chunked, HLS e WebSocket arrivano a pezzi | parser incrementali che consumano un byte alla volta (`getNextByte`) |
| **Parser e compilatori** | caratteri → token → AST; il Pratt parser consuma uno stream di token | sbirciare il prossimo token senza consumarlo: il memo di `gen_to_stream` |
| **Frontend** | eventi dell'interfaccia (RxJS, observable), `fetch` con `ReadableStream`, le risposte di un LLM un token alla volta, scroll infinito | push contro pull, cancellazione (`stop`, il cleanup di `useEffect`), backpressure |
| **Dati grandi** | log, CSV ed ETL che non stanno in memoria: stream di Node, generatori Python, pipe Unix; Kafka e Flink in produzione | non tenere la testa, elaborare a pezzi |
| **Animazioni, giochi, simulazioni** | frame nel tempo, integrazione numerica (`integral`, `solve`) | l'orologio decide il ritmo; il tempo assoluto evita la deriva |
| **Sensori e segnali** | campioni da un sensore, rilevamento di eventi (gli zero crossing di Alyssa) | finestre sugli elementi vicini, smussamento, ritardo |

### "Stream" vuol dire cose diverse

La parola copre cinque modelli; le idee del percorso servono a riconoscere quale si ha davanti:

- **lista pigra** (SICP, Haskell): si tira e si rilegge grazie alla memo;
- **iteratore o generatore** (JS, Python): si tira, ma non si rilegge;
- **stream di I/O** (Node, Web Streams, i socket in C): si tira a pezzi, con un buffer e la backpressure (il
  consumatore lento rallenta il produttore);
- **stream di eventi** (RxJS, DOM): si spinge, e chi consuma reagisce;
- **log persistente** (Redis Streams, Kafka): un log in sola aggiunta, condiviso fra processi. I dati li producono
  gli scrittori quando vogliono (eager, non pigro); i consumatori tirano al loro ritmo e possono rileggere per
  posizione, come una lista pigra con memo. La memoria non la libera un GC: "chi tiene la testa?" diventa una
  politica di conservazione esplicita.

#### Redis Streams

Il tipo **Stream** di Redis (dalla 5.0, 2018) l'ha progettato antirez, ispirandosi a Kafka ma tenendo i dati in
memoria. Ogni voce ha un ID crescente `<millisecondi>-<sequenza>` (es. `1730000000000-0`) e qualche coppia
campo/valore.

| comando | cosa fa |
|---|---|
| `XADD key * campo valore` | aggiunge una voce in fondo (`*` = genera l'ID) |
| `XRANGE key start end` | legge un intervallo di ID: si **rilegge** quando si vuole |
| `XREAD BLOCK 0 STREAMS key $` | aspetta le voci nuove: il consumatore **tira** quando è pronto |
| `XREADGROUP` / `XACK` | **gruppi di consumatori**: più lettori si dividono le voci e confermano quelle elaborate |
| `XADD key MAXLEN ~ 1000 …` / `XTRIM` | tiene solo le ultime ~1000 voci: la politica di conservazione |

| | stream di SICP | Redis Stream |
|---|---|---|
| chi produce | il consumatore, forzando le code (pigro) | i produttori con `XADD` (eager) |
| rileggere | sì, grazie alla memo | sì, per ID (`XRANGE`) |
| chi decide il ritmo | chi consuma | chi consuma (`XREAD` tira, anche bloccandosi in attesa) |
| quando si libera la memoria | quando nessuno tiene la testa (GC) | quando lo decidi tu (`MAXLEN`, `XTRIM`) |
| infinito | sì, perché calcolato | no: finito ma in crescita, e condiviso in rete |

Dentro Redis lo stream è scritto in C: le voci stanno in un **radix tree** (`rax.c`) i cui nodi contengono blocchi
compatti di voci (**listpack**, `listpack.c`). È una buona lettura dopo le tappe sulla memoria degli stream in C:
strutture compatte, ID come chiavi ordinate, ownership dei blocchi.

### Quando non usarli

- Serve l'accesso casuale: con uno stream arrivare all'elemento n costa n passi.
- I dati sono pochi e stanno in un array: lo stream aggiunge complessità senza vantaggi.
- La memo fa crescere la memoria senza che te ne accorga (il caso di `const first = s` nella tappa 9).

Per questo percorso i due ambiti più concreti sono il **player audio**, che è già una pipeline di stream e dove la
domanda è chi possiede i buffer (la si affronta negli stream in C, `sicp/streams-c/README.md`), e il **frontend**,
dove lo streaming delle risposte AI e gli eventi dell'interfaccia sono oggi i casi d'uso più comuni.

## Mappa in breve
- Uno stream è `null` oppure `{ head, tail }`: la testa è già un valore, la coda è un **thunk** (funzione senza argomenti) che calcola il resto solo quando viene forzata (`stream_tail`).
- Con la **memoizzazione** (`memo`) ogni coda si calcola una volta sola: è ciò che rende possibili le definizioni implicite (`integers`, `fibs`, `primes`) senza costi esponenziali.
- `stream_map` / `stream_filter` separano *chi descrive il calcolo* da *chi consuma*: si calcola solo quello che qualcuno chiede.
- Gli stream infiniti si definiscono **in termini di se stessi**: funziona perché la coda è ritardata, quindi quando il thunk parte la costante esiste già.
- I generatori JS (tappa 8) sono pigri come gli stream ma **senza memoria**: un valore letto è consumato; `gen_to_stream` aggiunge la memo e ne fa uno stream.
- Con l'animazione (tappa 9) lo stream dice **cosa** mostrare e l'orologio del browser (`requestAnimationFrame`) dice **quando**: `play` è il consumatore che tira gli elementi al ritmo del tempo, non dei frame.
- In C (`sicp/streams-c/`) la coda è una **funzione più il suo ambiente** (`TailFn` + `void *env`): la closure si scrive a mano e la vita dell'ambiente la decidi tu (heap, non stack).
- In C (tappa 4) ogni cella ha un **refcount**: `stream_tail` presta, chi restituisce uno stream dà un riferimento nuovo, map e filter prendono possesso; `stream_advance` consuma senza tenere la testa. Il refcount non libera i cicli delle definizioni implicite.
- Domanda di fondo che torna in ogni tappa e che diventerà centrale nella versione C: **chi tiene vivo cosa**, cioè chi ha un riferimento alla testa e quindi impedisce di liberare le celle già calcolate.
- Le risposte qui sono quelle corrette, verificate con i test (`cd sicp/streams && node --test`) o con piccoli esperimenti in Node.

## Concetti

### Coda ritardata (thunk) e valutazione eager
- Cos'è: JavaScript valuta gli argomenti **prima** di chiamare la funzione. `make_stream(n, integers_from(n + 1))` esegue `integers_from(n + 1)` prima che `make_stream` possa avvolgerlo in una lambda: ricorsione infinita, stack overflow. La lambda deve scriverla **il chiamante**: `cons_stream(n, () => integers_from(n + 1))`.
- `stream_ref(integers_from(1), 1000)` chiama `integers_from` 1001 volte: una per la testa, una per ogni coda forzata.
- `take(s, n)` deve forzare solo n-1 code: dopo l'ultimo elemento richiesto non serve chiedere la coda (c'è un test apposta).
- Stesso principio del picture language: `M(make_fractal)` non va in loop perché la chiamata ricorsiva sta dentro una funzione che parte solo quando serve.

### Memoizzazione delle code e memoria
- `memo(f)` restituisce un thunk che chiama `f` la prima volta e poi restituisce sempre lo stesso risultato. Servono **due** variabili nella closure, un flag e il valore: usare il valore come flag (`if (value === undefined)`) sbaglia quando il risultato è `null` (lo stream vuoto), `0` o `undefined`.
- Senza memo ogni `stream_tail` ricalcola la coda: due `take(s, 10)` sullo stesso `s` forzano 9 + 9 code.
- Con memo le celle forzate restano attaccate alla catena (ogni coda memoizzata punta alla cella successiva). Restano in memoria **solo finché qualcuno tiene la testa**: con `const s = integers_from(1); stream_ref(s, 1e6)` il milione di celle è raggiungibile da `s`; con `stream_ref(integers_from(1), 1e6)` (e un `stream_ref` iterativo) le celle superate diventano spazzatura.
- Senza memo una cella tiene solo il thunk: si paga in tempo (ricalcolo), non in memoria.
- In C non c'è il GC: bisognerà decidere chi possiede la cella calcolata (refcount come in toyforth, o un'arena).

### stream_map, stream_filter e la pigrizia
- `stream_map` applica `f` alla testa **subito**, quando costruisce la cella, e ritarda il resto. Con più stream (es. 3.50) si ferma appena uno è vuoto.
- Es. 3.51 con `x = stream_map(display, stream_enumerate_interval(0, 10))`: alla definizione stampa `0`; `stream_ref(x, 5)` stampa `1 2 3 4 5`; poi `stream_ref(x, 7)` stampa solo `6 7` grazie alla memo. Senza memo la seconda chiamata ristamperebbe `1 2 3 4 5 6 7`.
- `display` deve restituire il valore (`(console.log(v), v)`, operatore virgola): ciò che restituisce `f` diventa la testa dello stream risultato.
- Costruire uno stream non lo percorre: per applicare un effetto a tutti gli elementi qualcuno deve forzare le code fino a `null` (`stream_for_each`). Su uno stream infinito non termina.
- `stream_filter`: se la testa non soddisfa il predicato non c'è una cella da restituire, quindi bisogna cercare **subito** (senza lambda). `stream_filter(x => false, integers_from(1))` non può terminare.
- Scritto con la ricorsione, il ramo "scarta" va in stack overflow anche su stream finiti lunghi (10.000 elementi scartati di fila), perché JavaScript non ottimizza le chiamate in coda. Con un ciclo (`while (s !== null && !pred(stream_head(s))) s = stream_tail(s);`) lo stack resta costante e, se nessuno tiene la testa, anche lo heap: la riassegnazione di `s` rende irraggiungibili le celle scartate.
- Il predicato va chiamato **una volta** per elemento: chiamarlo due volte (nel test e nel ciclo) fa fallire il test che conta le chiamate a `is_prime` (secondo primo tra 10.000 e 1.000.000: 10 chiamate, non 11).

### Closure: si cattura la variabile, non il valore
- In `cons_stream(stream_head(s), () => stream_filter(pred, stream_tail(s)))` la lambda cattura la **variabile** `s` e ne legge il valore quando viene eseguita. Riassegnare `s` non crea una nuova variabile.
- Funziona perché la lambda nasce **dopo** il ciclo e `s` non viene più riassegnata: quando la coda viene forzata, `s` contiene ancora la cella trovata.
- Ogni *chiamata* di `stream_filter` ha il suo `s` (parametri nuovi a ogni invocazione): per questo le lambda di celle diverse non interferiscono.
- `let s = 1; const f = () => s; s = 2; f()` restituisce 2.
- In C una "closure" è una `struct` in cui si copiano i valori (cattura per valore); tenere un puntatore a una variabile sullo stack di una funzione già ritornata è un bug.

### Stream infiniti e definizioni implicite
- `ones = cons_stream(1, () => ones)`: una sola cella che punta a se stessa.
- `integers = cons_stream(1, () => add_streams(ones, integers))`: lo stream prodotto da `add_streams` **è** la coda di `integers`, non una copia. Per la cella k si legge la cella k-1, già memoizzata. Lavoro e memoria per l'elemento 1.000.000 sono dello stesso ordine di `integers_from(1)` (circa un milione di celle e di passi); cambia la costante: ogni passo è un `stream_map` con un'addizione e celle un po' più grosse.
- La differenza vera è la dipendenza dalla memo: senza memo `integers` implicito diventa quadratico e `fibs` esponenziale, mentre `integers_from` funziona lo stesso (ogni cella sa già il suo numero).
- `factorials = cons_stream(1, () => mul_streams(stream_tail(integers), factorials))`: si moltiplica 2, 3, 4, … per 1!, 2!, 3!, …; con `integers` si ottiene uno sfasamento (1, 1, 2, 6, …).
- Le costanti di modulo (`integers`, `primes`, `fibs`) sono tenute vive dal modulo stesso: le celle forzate non vengono mai liberate.

### primes e is_prime: definizione circolare
- `primes = cons_stream(2, () => stream_filter(is_prime, integers_from(3)))` e `is_prime(n)` scorre `primes` finché `p * p > n`.
- Vantaggio della costante memoizzata: ogni primo viene **calcolato** una volta sola in tutta la vita del programma e tutte le chiamate a `is_prime` lo rileggono gratis (cache dei risultati, non risparmio di allocazioni). Se ogni chiamata ricostruisse il suo stream dei primi, ogni livello rifarebbe il lavoro del precedente. Prezzo: le celle non vengono mai liberate (memoria contro tempo).
- Perché non si blocca: la testa 2 è data, e `is_prime(n)` legge solo primi con `p² ≤ n`. Quando `primes` cerca il primo dopo pₖ, i candidati sono minori di pₖ² (il primo successivo è già minore di 2·pₖ, postulato di Bertrand), quindi `is_prime` resta dentro le celle già calcolate. Per i candidati vicino a 7919 servono i primi fino a 89 (circa il 24°).
- Senza il 2 esplicito (`primes = stream_filter(is_prime, integers_from(2))`) il filtro chiama subito `is_prime(2)`, che legge `primes` mentre la costante è ancora in inizializzazione: `ReferenceError: Cannot access 'primes' before initialization` (temporal dead zone di `const`).
- `is_prime` è esportata: deve rispondere `false` per `n < 2` (0, 1, negativi), altrimenti `2 * 2 > n` la fa rispondere `true`.

### Sequenze di approssimazioni e acceleratori
- `sqrt_stream(x)`: 1 seguito da `stream_map(improve, stream)` sullo stream stesso (Newton, `(g + x/g) / 2`). Per √2 le cifre corrette circa raddoppiano a ogni passo (0, 1, 3, 6, 12, 16). Con x = 0 la radice è doppia: il passo diventa `g / 2` e la convergenza è lineare.
- Lo stream separa *cosa* si calcola da *quando fermarsi*: decide il consumatore (`take`, `stream_ref`, `stream_limit` dell'es. 3.64). Non si calcola meno che con un `while`, ma generatore e criterio si combinano liberamente e la sequenza diventa un valore da trasformare.
- `pi_stream` = 4 · somme parziali di 1, −1/3, 1/5, … (dispari con `stream_map(n => 2*n - 1, integers)`, segni con `alternating_ones = cons_stream(1, () => stream_map(x => -x, alternating_ones))`). Errore circa 1/n: per 10 cifre servirebbero 10¹⁰ termini (e non basterebbero per gli arrotondamenti).
- `euler_transform(s)`: il primo elemento usa S0, S1, S2, la coda è `euler_transform(stream_tail(s))` (finestra che scorre). Su `pi_stream` l'errore all'elemento 7 passa da 0,12 a 3,4·10⁻⁴.
- `make_tableau(t, s)` è uno stream di stream (`s`, `t(s)`, `t(t(s))`, …) con la stessa forma di `sqrt_stream`; `accelerated_sequence` prende la testa di ogni riga. Su π: precisione macchina (≈10⁻¹⁵) in 8 elementi.
- Oltre la precisione del double (64 bit, 53 di mantissa, 15-17 cifre) una riga diventa costante: `0 / 0 = NaN` dall'elemento 10, e il `NaN` si propaga a tutte le righe successive. Serve un consumatore che si fermi.
- Tipi: `stream_map(stream_head, …)` inferisce `R = unknown` (la generica `T` non ha da dove essere dedotta); una lambda tipizzata evita il cast `as`.

### Serie di potenze come stream di coefficienti
- `partial_sums(s)`: `const ps_stream = cons_stream(stream_head(s), () => add_streams(stream_tail(s), ps_stream))`, con `null` per `s` vuoto. Dare un nome al risultato fa condividere le celle (lineare); chiamare `partial_sums(s)` nella coda crea uno stream nuovo a ogni livello (quadratico). Senza memo è quadratico in entrambi i casi.
- `integrate_series(s)`: moltiplica elemento per elemento per 1, 1/2, 1/3, … (coefficiente di xⁿ → coefficiente di xⁿ⁺¹).
- `exp_series = cons_stream(1, () => integrate_series(exp_series))`: 1, 1, 1/2, 1/6, … = 1/n!, senza fattoriali.
- `cosine_series = cons_stream(1, () => integrate_series(scale_stream(sine_series, -1)))` e `sine_series = cons_stream(0, () => integrate_series(cosine_series))`: costanti cos 0 = 1 e sin 0 = 0; si usano a vicenda solo dentro le lambda, quindi l'ordine delle dichiarazioni non conta.

### Ritardo esplicito: integral e solve
- `integral(delayed_integrand, initial, dt)`: `const integ = cons_stream(initial, () => add_streams(scale_stream(delayed_integrand(), dt), integ))`. Il thunk dell'integrando si chiama solo dentro la coda.
- In `solve`, `const y = integral(() => dy, y0, dt); const dy = stream_map(f, y);`: alla prima riga `dy` è in temporal dead zone. Il ritardo della coda di `cons_stream` protegge ciò che sta dentro la cella, non gli argomenti di una funzione: serve un ritardo esplicito sull'argomento.
- `solve(y => y, 1, dt)` è il metodo di Eulero su dy/dt = y: yₙ = (1 + dt)ⁿ, e con n = 1/dt passi si ottiene (1 + 1/n)ⁿ → e. Errore circa e·dt/2 (primo ordine): 1,36·10⁻³ con dt = 0,001.
- Eulero usa la pendenza all'inizio dell'intervallo: sottostima le curve convesse (eᵗ, ma anche e⁻ᵗ: 0,367695 contro 0,367879) e sovrastima quelle concave.

### Segnali come stream: zero crossing e smooth
- `sign_change_detector(corrente, precedente)`: +1 da negativo a ≥ 0, −1 da ≥ 0 a negativo, altrimenti 0 (lo zero conta come positivo).
- `zero_crossings(s) = stream_map(sign_change_detector, s, cons_stream(0, () => s))`: lo stream contro se stesso spostato di uno, con 0 davanti; niente casi particolari per il primo campione.
- `smooth(s) = stream_map(average, s, stream_tail(s))`, con il controllo per `s` vuoto (altrimenti `stream_tail(null)` lancia prima che `stream_map` possa fermarsi); un elemento in meno.
- `smoothed_zero_crossings(s) = zero_crossings(smooth(s))`: composizione, non copia. Copiare il corpo chiamando `smooth` due volte crea due stream separati e duplica il rilevatore.
- Ponte verso l'audio: il PCM che il player passa a SDL è uno stream di campioni; filtri e rilevatori sono trasformazioni da stream a stream.

### Generatori JS: stream senza memoria
- Cos'è: `function*` è pigro come uno stream (non esegue nulla finché qualcuno non chiama `next()`, ogni `yield` sospende il calcolo come la lambda della coda), ma lo stato sta **dentro** il generatore e avanza a ogni `next()`: un valore letto è consumato, non resta da rileggere. Uno stream memoizzato è un **valore**; un generatore è un **processo**.
- `integers_from_gen` (`sicp/streams/src/generators.ts:19`) è un `while (true) { yield n++; }`: lo stato in una variabile locale. Scritto come `yield n; yield* integers_from_gen(n + 1)` ogni livello resta sospeso dentro `yield*`: dopo k valori c'è una catena di k generatori e ogni `next()` la attraversa tutta (k frame sullo stack, O(n²) in tutto, `RangeError` dopo circa 5400 valori). `yield*` va bene solo se la profondità è limitata dalla forma del problema (l'altezza di un albero), non se cresce con la lunghezza della sequenza.
- `take_gen` (`generators.ts:28`) controlla `done`, non `value === undefined` (stesso errore del memo della tappa 2), e il controllo `n === 0` sta prima di chiedere valori. Con `for...of` + `break` il generatore verrebbe chiuso (`return()`): la seconda `take_gen` sullo stesso generatore darebbe `[]` (vedi le domande).
- `map_gen` (`generators.ts:66`) e `filter_gen` (`generators.ts:77`) sono cicli: stack costante. `map_gen` chiama `next()` su tutti gli iteratori prima di guardare `done`: se il primo è finito, il valore estratto dal secondo è perso. Uno stream invece ha la testa già calcolata e la si può guardare senza consumarla.
- `filter_gen(x => false, …)` su una sequenza infinita non termina, come `stream_filter`, ma si blocca solo al primo `next()`: lo stream è pigro sulla coda e non sulla testa, il generatore anche sul primo valore.
- I due ponti: `stream_to_gen` (`generators.ts:91`) percorre lo stream riassegnando `s` (le celle superate sono liberabili se nessun altro tiene la testa; con `primes` no, la tiene il modulo). `gen_to_stream` (`generators.ts:99`) è la memo che manca ai generatori: valore salvato + resto da chiedere quando serve = una cella di stream. Funziona solo con `cons_stream` memoizzato e se nessun altro chiama `g.next()`: passare `g` cede l'ownership allo stream.
- Le definizioni implicite (`ones`, `fibs`) non si traducono: sono dati letti in due punti, e con un generatore le due letture si rubano i valori. `fibs` diventa un ciclo con stato esplicito `(a, b)`.
- `sieve_gen` (`generators.ts:116`) usa `yield*` e annida un `filter_gen` per ogni primo: per il k-esimo primo ogni `next()` attraversa k livelli (2000 primi ok, 5000 `RangeError`). Anche `sieve` con gli stream va in `RangeError` a 5000: la catena di filtri è dell'algoritmo, `yield*` aggiunge la catena di delega.
- Test: `sicp/streams/test/08-generatori.test.ts` (8 test; `counting` conta le chiamate a `next()` per verificare la pigrizia e che `gen_to_stream` chieda ogni valore una volta sola).

### Animazione: lo stream dice cosa, l'orologio dice quando
- Cos'è: la tappa 9 separa *cosa* mostrare (uno stream di painter, o di stringhe e numeri nei test) da *quando* mostrarlo (l'orologio del browser). La parte pura sta in `sicp/streams/src/animation.ts`, senza DOM, testata con un orologio finto; la colla con il browser sta in `sicp/language-picture/animation.ts` (pagina `animation.html`, build `tsc -p tsconfig.anim.json` → `dist/`, esclusa dal repo con il `.gitignore`), fatta e verificata nel browser il 2026-10-31.
- La colla (`sicp/language-picture/animation.ts:13-34`): i livelli con `iterate(smaller => beside(painter)(below(smaller)(smaller)), painter)` (`:13`), cioè il passo ricorsivo di `right_split` (`script.ts:709`) con il painter originale fisso a sinistra e il livello precedente sotto e sopra; l'andata e ritorno con `cycle([...levels, ...levels.slice(1, -1).reverse()])` (`:21`), che dà 0 1 2 3 4 5 4 3 2 1 senza ripetere 5 e 0 quando il cerchio si chiude; `play` con `requestAnimationFrame`, `clearRect` prima di ogni painter (`:29`) e `stop` restituito (`:25`). I nomi di `script.js` (caricato prima come script classico) sono globali e il modulo li vede senza import; il restringimento `if (!ctx) throw` di `script.ts` però non attraversa i file, quindi in `animation.ts` `ctx` resta `CanvasRenderingContext2D | null` (`:28`).
- `iterate(f, x)` (`sicp/streams/src/animation.ts:19`): x, f(x), f(f(x)), … La chiamata a `f` sta dentro la lambda della coda: costruire lo stream non chiama `f` e, con la memo, ogni elemento si calcola una volta sola. Calcolare `f(x)` prima della `cons_stream` lascia la memo ma anticipa il lavoro di un elemento (vedi le domande).
- È la forma giusta per `right_split` (`sicp/language-picture/script.ts:709`): il livello n+1 è **un passo** (`beside(p)(below(s)(s))`) sul livello n. Fino al livello 10: 10 passi con `iterate`, 1 + 2 + … + 10 = 55 con `stream_map(n => right_split(p, n), integers_from(0))`, che ricostruisce ogni livello da zero. Costruire un painter costa poco (crea closure, non disegna); disegnarlo costa: il livello n contiene 2ⁿ⁺¹ − 1 copie del painter base, cioè 2047 George (17 segmenti) ≈ 34.800 linee al livello 10, a ogni disegno.
- `cycle(xs)` (`animation.ts:24`) è una definizione implicita come `ones`: `let stream` parte vuota (`:25`), `iter(i)` costruisce una cella con la coda ritardata e dopo l'ultima la coda restituisce `stream` (`:27`), che nel frattempo è stata assegnata alla prima cella (`:29`). Funziona perché la closure cattura la **variabile** e la coda viene forzata dopo l'assegnamento. Infinito con k celle in tutto (il test verifica che tre `stream_tail` su `cycle([1, 2, 3])` tornino alla stessa cella); con `xs = []` restituisce lo stream vuoto.
- `play(s, draw, schedule, period)` (`animation.ts:50`): `schedule` ha la forma di `requestAnimationFrame` (tipo `Schedule`, `:34`) e vale **una volta sola**, quindi la callback `step` si ri-registra a ogni frame (`:81`). Non è ricorsione sullo stack: `step` consegna se stessa al browser e ritorna, come un thunk ("chiamami dopo"). Fermarsi vuol dire non ri-registrarsi: fine dello stream (`:75`) o `stop`.
- Tempo assoluto: al primo frame `play` disegna la testa e fissa `start` (`:62-67`), mai più aggiornato; a ogni frame l'indice è `Math.floor((t − start) / period)` (`:70`) e un ciclo con un contatore separato fa avanzare lo stream fin lì (`:72-77`). Gli elementi rimasti indietro si **attraversano** (lo stream è sequenziale, le code vanno forzate) ma non si disegnano; frame nello stesso periodo non ridisegnano. Con il ciclo 100.000 elementi in un frame non fanno stack overflow.
- Perché non "un elemento per periodo dall'ultimo disegno": i frame non arrivano regolari (disegno pesante, GC, scheda in background che sospende `requestAnimationFrame`). Con il tempo relativo ogni elemento può durare fino a un frame in più e i ritardi si sommano (deriva): decide il browser. Con l'indice assoluto l'animazione resta in orario e salta elementi: decide l'orologio, come nei lettori audio/video (l'audio non rallenta, il video scarta fotogrammi).
- Tre "frame" diversi: il frame del browser (una chiamata della callback con il tempo `t`, circa 60 al secondo), l'elemento dello stream (mostrato per `period` ms, cioè per molti frame del browser) e `frame1` del picture language (il parallelogramma in cui il painter disegna).
- `stop` (`:85`) è una closure sullo stato privato di `play`: l'unico modo di fermare da fuori qualcosa che continua dopo il ritorno. Il flag si controlla all'inizio della callback (`:61`) perché una callback già registrata verrà chiamata comunque. Stesso schema del cleanup di `useEffect` (avvia e restituisci chi annulla); `clearInterval`, `cancelAnimationFrame` e `removeEventListener` fanno lo stesso con un id. Non è un thunk di stream: produce un effetto, non un valore, e chiamarla due volte è innocuo.
- Memoria: `play` riassegna `s` (`:74`), quindi le celle già mostrate diventano irraggiungibili e un `iterate` di un'ora occupa memoria costante. Tenere la testa (dentro `play`, nel chiamante o in una costante di modulo come `primes`) con la memo tiene tutte le celle: 60 elementi al secondo sono 216.000 celle in un'ora. Con `cycle` le celle sono k e restano comunque: tenere la testa è gratis. Per ricominciare si tiene la **ricetta**, non lo stream: `() => iterate(step, painter)`, un thunk un livello più su (lo scambio memoria/lavoro delle tappe 2 e 4).
- Test: `sicp/streams/test/09-animazione.test.ts` (9 test). `fakeClock` (`:11`) tiene una **lista** di callback in attesa, come il browser (più animazioni registrano le loro callback e vengono chiamate nello stesso frame con lo stesso `t`): così il test vede una doppia registrazione (`pending` = 2), che con un posto solo resterebbe nascosta e nel browser raddoppierebbe le callback a ogni frame (1024 dopo 10 frame).
- Spingere e tirare: `requestAnimationFrame` spinge una callback a ogni frame, `play` tira gli elementi dallo stream quando servono. Nel player audio il tirare è `read_packet` (`networking/client_http.c:333`), che FFmpeg chiama quando ha fame di byte e che li prende dal ring buffer, mentre la rete (e gli attori nella versione ad attori) spinge. Con SDL3 il tuo codice spinge anche il PCM (`SDL_PutAudioStreamData`) e il dispositivo lo tira dalla coda di SDL al suo ritmo (con la callback di SDL2 quel pull sarebbe esplicito, come `play`). Il buffer in mezzo è il punto d'incontro.

### Stream in C: la closure scritta a mano
- Cos'è: la tappa 1 di `sicp/streams-c/` (percorso in `sicp/streams-c/README.md`, firme fissate in `sicp/streams-c/stream.h`). In TypeScript la coda era una lambda `() => integers_from(n + 1)`; in C non ci sono closure, quindi la coda diventa **due cose**: una funzione `TailFn` (`stream.h:25`) e il suo ambiente `void *env`, cioè i "parametri catturati" messi a mano in una struct. `cons_stream` (`sicp/streams-c/stream.c:28`) alloca la cella, copia la testa e salva funzione e ambiente senza chiamare niente; `stream_tail` (`stream.c:48`) chiama `tail_fn(env)`. Ogni stream con parametri ha la sua coppia costruttore + coda: `integers_from`/`integers_tail` (`stream.c:86`, `:81`), `stream_enumerate_interval`/`enum_tail` (`:102`, `:97`), `iter`/`array_tail` (`:123`, `:118`).
- **L'ambiente deve vivere quanto la cella**, quindi sull'heap: `integers_from` alloca un `Value` con `n + 1` e lo passa a `cons_stream`. Con `Value next = n + 1;` e `&next` l'ambiente punterebbe al frame di `integers_from`, che muore quando la funzione restituisce la cella: un puntatore pendente. Il puntatore nella cella non "si perde", resta lo stesso indirizzo; è la memoria a cui punta che viene riusata dalle chiamate successive.
- L'errore fatto davvero: `Value *next = xmalloc(...)` (il valore sull'heap, giusto) ma `cons_stream(n, integers_tail, &next)`, cioè l'indirizzo della **variabile puntatore**, che sta sullo stack. AddressSanitizer: `stack-use-after-return ... 'next' (line 87)`. Senza ASan il programma esce con 0 e `take(integers_from(1), 5)` dà `1, 2.47e-323, 2.6e-314, 2.6e-314, 2.6e-314`: gli 8 byte letti come double IEEE 754 hanno l'esponente a zero (numeri subnormali); `2.47e-323` sono i bit dell'intero 5, cioè lo slot era già stato sovrascritto da un'altra chiamata. Comportamento indefinito che "sembra funzionare". `-Wall -Wextra` tacciono perché `env` è `void *`: ogni puntatore si converte implicitamente, e l'accordo sul tipo fra chi crea la cella e chi forza la coda lo garantisci tu (vedi `memoria-c/generics-macro-void`).
- **Un puntatore allo stack si può prestare, non deve sfuggire.** Una versione intermedia di `array_to_stream` passava `&env` (struct locale) a `iter`, che lo leggeva, copiava i campi in un ambiente nuovo sull'heap e salvava quello nella cella: corretto, ASan d'accordo. `&next` invece veniva **salvato** nella cella, che sopravvive al frame. È la regola del prestito di Rust, che in C non controlla nessuno (a runtime, ASan). Poi `iter` è diventata `iter(const Value *xs, size_t n, size_t i)` (`stream.c:123`): parametri tipizzati nel costruttore, `void *` solo nella `TailFn`, come `integers_from(Value n)`.
- **Un ambiente per cella, non uno condiviso.** Una versione di `array_to_stream` usava un solo ambiente con un cursore `p` che ogni coda forzata incrementava: i test della tappa 1 passavano (leggono ogni stream una volta, in ordine), ma forzare due volte la stessa coda di `{10, 20, 30}` dava 20 e poi 30, e una `take(s, 5)` successiva dava solo `10`. È un generatore travestito da stream (stato in un posto solo che avanza a ogni lettura, tappa 8). La versione finale (`stream.c:119-131`) alloca per ogni cella `{ next, end }` (16 byte invece di 24, e `malloc` su macOS arrotonda a multipli di 16): `end = xs + n` è il puntatore **uno oltre la fine**, che in C si può calcolare e confrontare ma non dereferenziare. Il `const` va mantenuto in tutti e due i campi: la firma promette di non modificare l'array e il compilatore avvisa (`discards qualifiers`) se un campo lo perde.
- Allocare **dopo** aver deciso che serve una cella: `stream_enumerate_interval(5, 4)` e `array_to_stream(xs, 0)` restituiscono lo stream vuoto senza `malloc`. Ora non si libera niente, ma dalla tappa 4 ogni allocazione dovrà avere un proprietario: un ambiente che nessuna cella tiene è un leak sicuro.
- `take` (`stream.c:68`) e `stream_ref` (`stream.c:58`) sono **cicli**: un milione di `stream_ref` ricorsive sono un milione di **frame** aperti (gli elementi stanno sull'heap), ben oltre gli 8 MB a `-O0` con ASan. La chiamata in posizione di coda non basta: lo standard C non garantisce l'ottimizzazione (clang a `-O2` probabilmente la fa, a `-O0` no). In TypeScript neppure: V8 non la implementa (solo Safari), e Node regge circa 10.000 frame prima del `RangeError`. `take` controlla lo stream vuoto **in un punto solo**, prima di leggere la testa (vuoto all'inizio e vuoto a metà sono lo stesso caso), non forza la coda dopo l'ultimo elemento richiesto e restituisce `i`, che vale il numero di elementi copiati in entrambe le uscite.
- Contratti diversi per errori diversi: `stream_ref(stream_enumerate_interval(1, 3), 10)` viola una **precondizione** (chi chiama ha costruito uno stream di 3 elementi e ne chiede l'undicesimo): fermarsi è giusto, e un `Value` non ha un valore libero per dire "non c'è" (anche `NaN` può essere un campione). `take` invece promette "fino a n" e restituisce quanti ne ha copiati, come `read(2)`. Una variante che non si ferma sarebbe `bool stream_try_ref(Stream *s, size_t n, Value *out)`. Per gli errori di programmazione `abort()` è meglio di `exit(1)`: il runner dei test scrive "crash" e `lldb` mostra la catena di chiamate.
- `array_to_stream` **prende in prestito** l'array: se una funzione restituisce `array_to_stream(xs, 3)` con `Value xs[]` locale, le code lette dopo leggono stack morto. In TypeScript il GC tiene vivo l'array finché la closure lo cattura, ma resta l'**aliasing**: chi modifica l'array dopo aver creato lo stream cambia gli elementi non ancora forzati (in C uguale: la testa si copia nella cella solo quando la cella nasce). Tre contratti possibili: prestito (gratis, la vita la garantisce chi chiama, ed è la firma fissata in `stream.h:68`), copia (O(n) subito e un buffer condiviso da tutte le celle da liberare quando muore l'ultima: tappa 4), cessione (chi chiama passa un buffer allocato e lo stream lo libera). SDL3 offre i primi due: `SDL_PutAudioStreamData` copia (puoi riusare il buffer subito), `SDL_PutAudioStreamDataNoCopy` presta e ti avvisa con una callback quando ha finito (`SDL3/SDL_audio.h:1453`, `:1530` nella 3.4).
- `static`: fuori dalle funzioni vuol dire *linkage interno* (il nome non arriva al linker: è il "non esportato" di TypeScript, ma in C il default è esportare), per questo `xmalloc` (`stream.c:16`), `integers_tail` e `iter` sono `static`; i tag delle `struct` non hanno linkage e non creano conflitti. Dentro una funzione vuol dire *durata statica*: una sola variabile per tutto il programma, inizializzata una volta (`static Value out[1000000]` nel test: 8 MB, sullo stack non ci starebbe). Una `static Value next` in `integers_from` non risolverebbe: tutte le celle punterebbero alla **stessa** variabile.
- Test: `sicp/streams-c/test/test_01_basi.c` (6 test, `make t1`), ognuno in un processo figlio con ASan e UBSan; 6/6 il 2026-11-04.

### Stream in C: la memo dentro la cella
- Cos'è: la tappa 2 di `sicp/streams-c/`. In TypeScript la memo era una closure che avvolgeva la coda (`memo` con `already_run` e `result`); in C sta **dentro la cella** (`sicp/streams-c/stream.h:27`): `result` tiene la coda calcolata e il flag "già calcolata" è `tail_fn` stesso, che `stream_tail` (`sicp/streams-c/stream.c:45`) mette a `NULL` dopo il calcolo (`stream.c:55`). Invariante unico: `tail_fn == NULL` se e solo se la coda è calcolata; in quel caso si restituisce `result` così com'è, anche se è `NULL`.
- Perché `tail_fn` e non gli altri campi: `result == NULL` vuol dire sia "non calcolata" sia "calcolata ed è lo stream vuoto" (test "anche la coda vuota"); `env == NULL` è un ambiente valido fin dalla nascita della cella (`cons_stream(1, spy_tail, THE_EMPTY_STREAM)` ha `env` nullo e la coda va forzata). Un puntatore a una funzione che esiste invece non è mai `NULL`: è un valore libero, quindi un flag gratis. La struct passa da 40 byte (con un `int already_run` e il padding) a 32.
- Percorso degli errori: prima `if (result != NULL) return result` (la coda vuota si ricalcolava), poi `tail_fn = NULL` **solo** quando il risultato era vuoto, con un `if` che restituiva sempre `THE_EMPTY_STREAM` (si ricalcolavano le code non vuote, 8 code invece di 4), poi una versione a due flag corretta (`result != NULL` per le celle calcolate non vuote, `tail_fn == NULL` per quelle vuote). L'equivoco: il flag è della **cella** ("la mia coda è calcolata?"), non dello **stream** ("finisce qui?"); la seconda domanda la decide `result`, ma solo dopo aver saputo la prima.
- Dopo il calcolo `env` non serve più: dalla tappa 4 è il momento in cui la cella lo rilascia. Ma non sempre l'ambiente appartiene alla cella: `&ones` punta a una variabile del test, e un `free` lì sarebbe un errore. Serve dire chi possiede l'ambiente (tappa 4).
- `ones` (`sicp/streams-c/test/test_02_memo.c:61`): `Stream *ones;` è una variabile locale di `ones_implicito` e la cella salva `&ones`. Diventerebbe pendente se lo stream uscisse dalla funzione (`return ones;`) e qualcuno forzasse la coda **per la prima volta** dopo. Dopo la prima forzatura la memo ha salvato `result = ones` (la cella stessa) e `env` non viene più letto: la memo taglia la dipendenza dalla variabile. È la closure sulla variabile di `cycle` (tappa 9), con la vita della variabile a carico tuo.
- Thread: `stream_tail` **scrive** nella cella. Due thread che forzano la stessa coda vedono entrambi `tail_fn != NULL` e la calcolano due volte: due celle diverse come coda (una persa), e una sorgente con effetti (come `gen_to_stream`) consumata due volte. Peggio, senza sincronizzazione compilatore e CPU possono riordinare le scritture: un thread può vedere `tail_fn == NULL` prima di vedere `result` aggiornato, e concludere che lo stream è finito. In C11 è una *data race*, cioè comportamento indefinito. Rimedi: un mutex (per cella o globale), atomici con release/acquire (scrivi `result`, poi `tail_fn = NULL` con release; leggi `tail_fn` con acquire), `pthread_once`/`call_once` (la memo è proprio "esegui una volta"), oppure non condividere: nel modello ad attori ogni stream ha un solo proprietario e fra attori viaggiano valori, non celle.
- Flag prima o dopo la chiamata: per gli stream visti (`ones`, `integers_from`, `fibs`) non cambia niente, perché nessuna `tail_fn` forza la coda della **propria** cella. Con una coda rientrante (`self_tail` che fa `stream_tail` della sua cella), flag dopo: ricorsione infinita e crash (`exit=139`, stack overflow); flag prima: la chiamata interna vede la coda "calcolata", restituisce `result` ancora `NULL` e lo stream finisce in silenzio (`exit=0`, risultato sbagliato). Meglio un errore rumoroso che un risultato sbagliato silenzioso; la terza via è uno stato "in calcolo" che rileva il rientro e si ferma con un messaggio chiaro, come il *blackhole* di GHC (Haskell stampa `<<loop>>`).
- Test: `sicp/streams-c/test/test_02_memo.c` (4 test, `make t2`); 4/4 e la tappa 1 sempre 6/6 il 2026-11-07.

### Stream in C: map, filter e il contesto
- Cos'è: la tappa 3 di `sicp/streams-c/`. In TypeScript `scale_stream` era `stream_map(x => x * factor, s)` e la lambda catturava `factor`; in C una funzione non cattura niente, quindi `MapFn`, `MapFn2` e `Pred` ricevono un `void *ctx` scelto da chi chiama. `stream_map` (`sicp/streams-c/stream.c:146`) calcola subito la testa `f(head, ctx)` e mette nell'ambiente `{ f, ctx, s }`; la coda (`stream.c:141`) è `stream_map(f, ctx, stream_tail(s))`. `stream_map2` (`stream.c:167`) è uguale con due stream e si ferma al più corto; `add_streams`/`mul_streams` (`stream.c:206`, `:215`) sono `stream_map2` con una funzione `static` e `ctx = NULL` (il parametro inutilizzato si dichiara con `(void)ctx;`, altrimenti `-Wextra` avvisa).
- **Il contesto è preso in prestito**: `stream_map` salva il puntatore, non il valore, e non potrebbe fare altrimenti perché dietro un `void *` non sa né il tipo né la dimensione. Chi chiama deve garantire che il contesto viva **quanto lo stream** (finché qualcuno può forzarne una coda), non quanto la chiamata. `scale_stream` (`stream.c:223`) quindi non può passare `&factor`: `factor` è un parametro, vive nel frame di `scale_stream`, e il test `scaled_ints` (`sicp/streams-c/test/test_03_operazioni.c:44`) forza la coda quando quel frame è morto (ASan: `stack-use-after-return`; senza ASan il 2.5 può essere ancora lì e sembrare giusto). La soluzione è copiare `factor` sull'heap: un solo contesto **condiviso da tutte le celle** della map, che si potrà liberare solo quando muore l'ultima (tappa 4).
- Nell'ambiente va `s`, non `stream_tail(s)`: forzare la coda della sorgente nel costruttore forza sempre un elemento in più (costruire la map: 1 coda invece di 0; `take(m, 3)`: 3 invece di 2), lavoro sprecato con una sorgente cara e un blocco inutile con una sorgente che aspetta dati (come `read_packet`). E rompe le definizioni implicite: con `integers = 1, stream_map(inc, integers)` forzare la coda della prima cella chiama `stream_map`, che forza subito la stessa coda: coda rientrante, ricorsione infinita, `exit=139`. Tutto ciò che riguarda il resto dello stream va dentro la coda (come `iterate` nella tappa 9).
- `stream_filter` (`stream.c:189`) è un **ciclo** che scarta finché il predicato è falso (999.999 elementi scartati a stack costante), poi una cella con la testa già testata: il predicato si chiama una volta per elemento. `!(s == THE_EMPTY_STREAM || pred(...))` sfrutta il cortocircuito: `pred` non vede mai uno stream vuoto. L'ambiente va allocato dopo aver saputo che serve una cella.
- `stream_map2` forza le code di **tutti e due** gli stream prima di controllare se uno è finito: con `integers_from(1)` e un array di 3 elementi, alla fine crea una cella di `integers_from` che nessuno leggerà. Forzando una coda, controllando, e solo poi forzando l'altra si risparmia la coda da un lato solo: quale stream finisce prima non si sa senza forzarlo, quindi si sceglie quale proteggere (per esempio forzare per ultima la sorgente cara o bloccante).
- `fibs` (`test_03_operazioni.c:79`): `fibs_rest` restituisce `add_streams(stream_tail(fibs), fibs)`. Con la memo ogni cella si calcola una volta: F(78) in un istante. **Senza memo** ogni `stream_tail` ricrea la cella, e le due copie lette da `add_streams` si ricalcolano indipendentemente: è la ricorsione ad albero di `fib(n) = fib(n−1) + fib(n−2)`, quindi un numero di somme dell'ordine di F(n) ≈ φⁿ (φ ≈ 1,618). Per F(78) sono circa 10¹⁶ operazioni: con un miliardo al secondo, mesi; il test va in timeout dopo 10 secondi. Il costo esponenziale non viene dal "ritornare fino alla cella 0" (sarebbe lineare per elemento) ma dal **ramificarsi in due** a ogni livello.
- Le celle di `fibs` dopo `take(fibs, 5)` (stampate con un programma che include `stream.c`): le celle 0 e 1 hanno come ambiente `&fibs`, la variabile del test; dalla 2 in poi `env.a` e `env.b` puntano **all'indietro** alle due celle precedenti (cella 2: `a` = 1, `b` = 0); ogni cella calcolata ha `tail_fn = NULL` e `result` che punta **in avanti** alla successiva; la cella 4 ha la coda ancora da calcolare. Memo in avanti più ambienti all'indietro fanno **cicli** (3 → 4 con `result`, 4 → 3 con `env.a`) senza che il programma ne scriva uno esplicito.
- Refcount e cicli, se il test butta `fibs`: se gli ambienti non si rilasciano dopo il calcolo, la cella 0 è tenuta da `env.b` della cella 2, e così via: **tutte** le celle restano in memoria (n celle dopo n elementi letti). Se ogni cella rilascia il suo ambiente quando calcola la coda, le frecce all'indietro restano solo nella frontiera: la cella 4 (coda non calcolata) tiene le celle 3 e 2 con il suo ambiente, la 2 tiene la 3 e la 3 tiene la 4 con `result`: restano **3 celle, sempre**, qualunque sia il numero di elementi letti. `ones` punta a se stessa con `result`: quando nessun altro la tiene il suo refcount è 1, non arriva mai a 0, e la cella resta. Il refcount non libera i cicli: è la domanda della tappa 5 (refcount o arena).
- Test: `sicp/streams-c/test/test_03_operazioni.c` (6 test, `make t3`); tutte e tre le tappe 16/16 il 2026-11-11.

### Stream in C: chi possiede le celle
- Cos'è: la tappa 4 di `sicp/streams-c/`. Ogni cella ha un `refcount` e una funzione `EnvRelease` per il suo ambiente (`sicp/streams-c/stream.h:29`, `:40-41`). La convenzione è scritta in `stream.h:113-133`: chi restituisce uno `Stream *` restituisce un riferimento **nuovo** (unica eccezione `stream_tail`, che **presta**); map, map2, filter e le operazioni **prendono possesso** degli stream che ricevono; `stream_head`, `stream_ref` e `take` li prendono in prestito; una `TailFn` restituisce un riferimento nuovo, che la cella tiene come memo. È lo schema di toyforth (`createObject` a 1, `listPush` che ruba il riferimento).
- **Il contatore delle celle vive** (`stream_live_cells`, `stream.c:368`) è una variabile `static` di file: tutte le celle allocate e non ancora liberate, raggiungibili o no. Non può prendere uno stream come argomento: le celle perse (il ciclo di `fibs` dopo il rilascio) non sono raggiungibili da nessun puntatore, e percorrere uno stream infinito vorrebbe dire forzarne le code, cioè cambiare quello che si misura. È il `used_memory` di Redis (`zmalloc.c` aggiorna un contatore a ogni `malloc`/`free`). Si incrementa in **un punto solo**, `cell_malloc` (`stream.c:28`), usato da `cons_stream` e `cons_stream_owning`, e si decrementa accanto al `free` della cella. Non è thread-safe: in Redis il contatore è atomico.
- **L'ambiente si rilascia una volta, nel punto in cui smette di servire**: in `stream_tail` (`stream.c:57`) subito **dopo** `tail_fn(env)` (prima, la coda leggerebbe un ambiente liberato: `heap-use-after-free`), e solo nel ramo che calcola, non in quello della memo (che gira a ogni lettura successiva: rilascio doppio). Poi `env = NULL`. Se la cella muore con la coda non calcolata, l'ambiente lo rilascia `stream_release`; la guardia è la stessa della memo, `tail_fn == NULL`. `free` sul puntatore a funzione non si fa: il codice sta nel segmento di testo, e `free` vale solo per ciò che ha restituito `malloc`.
- **Un ambiente contiene riferimenti**, quindi `free(env)` non basta: l'ambiente di una cella di `fibs` tiene le due celle precedenti, e liberando solo la struct i loro +1 restano per sempre. Solo chi ha creato l'ambiente ne conosce la forma, quindi la cella si porta dietro la funzione che sa rilasciarlo (`env_map_rel`, `env_map2_rel`, `env_fil_rel`, `env_scale_rel`: prima rilasciano gli stream, poi la struct), come `TailFn` sa leggerlo e come `freeObject` in toyforth. Per un ambiente senza stream dentro la funzione giusta è `free` stessa, che ha già la firma `void (*)(void *)`: `integers_from`, `stream_enumerate_interval` e `array_to_stream` usano `cons_stream_owning(..., free)` (`array_to_stream` non libera `xs`, che è in prestito). `cons_stream` resta per gli ambienti che **non appartengono** alla cella: `NULL`, una variabile globale o una variabile di chi chiama che vive più dello stream, come `&fibs` e `&ones` nei test.
- **`stream_release` è un ciclo** (`stream.c:341`): la versione ricorsiva (muori, poi rilascia la coda) apre un frame per cella e un milione di celle fanno crash, come lo `stream_ref` ricorsivo della tappa 1. A ogni giro: stream vuoto → fine; dopo il decremento la cella è ancora viva → fine; morta con coda non calcolata → rilascia l'ambiente, `free`, fine; morta con coda calcolata → salva `result` **prima** del `free`, libera, e continua dalla coda. Un solo caso continua, quindi basta un ciclo. Una funzione che rilascia non deve mai chiamare `stream_tail`: su una cella non calcolata si metterebbe a calcolare. La ricorsione che resta passa da `EnvRelease` (l'ambiente della map rilascia la sorgente): è profonda quanto la **pila di trasformazioni** (map di map di map), non quanto lo stream.
- **`stream_advance`** (`stream.c:362`): prende possesso di `s` e restituisce un riferimento nuovo alla coda, `retain(stream_tail(s))` e poi `release(s)`. Nell'ordine opposto, con `s` e la coda a refcount 1, il release di `s` scende a cascata sulla coda e la libera prima che venga restituita. Con `s->result` invece di `stream_tail` una coda mai forzata sarebbe `NULL`, cioè "stream finito": troncamento silenzioso. Conti: coda da 1 (memo di `s`) a 2 col retain, a 1 col release di `s` che muore; il numero è lo stesso ma il proprietario è cambiato (ora è chi chiama). Se `s` aveva refcount 2, la coda finisce a 2: la memo di `s`, ancora viva, e chi chiama (chi tiene la testa possiede `s`, non la coda). Serve per **consumare**: `s = stream_advance(s)` mantiene l'invariante "possiedo esattamente un riferimento", e le celle già lette muoiono (il test percorre un milione di elementi con al massimo una cella viva). `s = stream_tail(s)` su uno stream posseduto perde la testa: leak di tutta la catena. Il problema di tenere la testa è lo *holding onto the head* di Clojure.
- **Il retain nel tail**: `stream_map(e->f, e->ctx, stream_retain(stream_tail(e->s)))`. `stream_tail` presta la coda (la possiede la memo della sorgente), la nuova cella ne prende possesso, poi `stream_tail` rilascia l'ambiente vecchio e con lui la sorgente. Senza retain la coda scende a 0 e la nuova cella resta con un puntatore pendente: `heap-use-after-free` al prossimo `stream_head`. È successo davvero in `scale_stream`, che passava `e->s` (stessa cella, senza retain). **Un retain dimenticato fa crash, un release dimenticato fa leak.** Filter consuma con `stream_advance` (le scartate muoiono subito); map2 rilascia l'altro stream quando uno dei due finisce.
- **Il contesto condiviso**: `scale_stream` passava a `stream_map` un `factor` copiato sull'heap, ma con il ctx in prestito nessuno lo liberava. Non può liberarlo chi chiama `take`: non ha mai visto quel puntatore, e le celle della map possono nascere dopo il `take`, a ogni coda forzata (la vita del ctx è quella delle celle, non di una chiamata). Non può liberarlo `env_map_rel`: violerebbe il prestito (i test passano `&factor` dallo stack) e verrebbe chiamata **una volta per cella**, tutte con lo stesso ctx: `free` doppio. Due strade: contare chi usa il ctx (un refcount anche sul contesto, come `NoCopy` di SDL con la callback) o togliere la condivisione. `scale_stream` ora costruisce le sue celle con `cons_stream_owning` e un ambiente `{ fact, s }` (`stream.c:290`): 16 byte invece dei 24 di `EnvMap` più il blocco di `fact`. I dati piccoli si copiano, quelli grandi si condividono, e chi condivide deve contare.
- **Leak senza LeakSanitizer**: su macOS ASan non lo ha (`detect_leaks is not supported on this platform`) e `LIVE()` conta solo le celle. `leaks --atExit -- ./prog` su un programma a parte, compilato **senza** `-fsanitize`: con `scale_stream(integers_from(1), 2)`, `take` di 5 e rilascio, la vecchia versione dava 6 leak (5 ambienti di `integers_from` creati con `cons_stream` + `fact`), la nuova 5, la versione con `integers_from` corretto 0. Ma 0 su quel programma non diceva niente di `stream_enumerate_interval` (5 leak con un programma che la usava): un'analisi dinamica vede solo i percorsi eseguiti. Attenzione a una copia di `stream.h` accanto al programma: `#include "..."` cerca prima nella cartella del `.c`.
- **Tenere la testa**: dopo `stream_ref(primes, 100000)` con `primes` globale restano vive tutte le celle lette (100.001, più quelle della sorgente tenute dai filtri). `stream_advance` su una copia (`stream_retain(primes)`) non cambia niente: la testa resta tenuta dalla globale, e alla fine c'è solo un riferimento in più sull'ultima cella. La memoria resta costante solo se il riferimento che avanzi è l'**unico**: niente globale, si crea lo stream e lo si consuma.
- **I cicli**: dopo `stream_ref(fibs, 10)` e `stream_release(fibs)` restano 3 celle, le 8, 9 e 10. La 10 ha la coda non calcolata e il suo ambiente tiene la 9 e la 8; la memo della 8 tiene la 9, la memo della 9 tiene la 10. Le celle da 0 a 7 muoiono perché il loro ambiente è stato rilasciato quando la coda è stata calcolata, e quindi le frecce all'indietro esistono solo nella frontiera: 3 celle dopo 10 elementi come dopo 70. Restano perché si tengono **a vicenda** (memo in avanti, ambiente all'indietro), senza nessun riferimento esterno: il refcount non scende mai a 0. `ones` ha la memo che punta a se stessa: dopo il rilascio il refcount resta 1. Senza il rilascio degli ambienti al calcolo, restavano tutte (11 dopo 10, 71 dopo 70).
- Test: `sicp/streams-c/test/test_04_ownership.c` (9 test, `make t4`); tutte e quattro le tappe 25/25 il 2026-11-22, e 0 leak con `leaks` sui costruttori e su `scale_stream`.

## Domande di autoverifica
1. Perché `integers_from(n) = make_stream(n, integers_from(n + 1))` va in stack overflow? Dove deve stare la lambda?
2. Quante volte `stream_ref(integers_from(1), 1000)` chiama `integers_from`? E senza memo, quante code forzano due `take(s, 10)` sullo stesso `s`?
3. Perché `memo` ha bisogno di un flag separato dal valore?
4. Con la memo, perché `const s = integers_from(1); stream_ref(s, 1_000_000)` occupa memoria per un milione di celle e `stream_ref(integers_from(1), 1_000_000)` no?
5. Es. 3.51: cosa stampano la definizione di `x`, `stream_ref(x, 5)` e poi `stream_ref(x, 7)`? E senza memo?
6. Perché la funzione passata a `stream_map` per stampare deve restituire il valore?
7. Perché `stream_map(display, s)` da solo non stampa tutti gli elementi?
8. Perché nel ramo "scarta" di `stream_filter` non si può mettere la lambda? Perché la versione ricorsiva fallisce con 10.000 elementi scartati e quella col ciclo no?
9. Cosa succede se `stream_filter` chiama il predicato due volte sullo stesso elemento?
10. La coda di `stream_filter` usa `s`, che il ciclo riassegna: perché funziona?
11. `integers` implicito e `integers_from(1)`: che differenza c'è in lavoro e memoria per l'elemento 1.000.000? E senza memo?
12. Che vantaggio ha `primes` come costante memoizzata per `is_prime`?
13. Perché la definizione circolare `primes`/`is_prime` non si blocca? Cosa succede senza il 2 esplicito?
14. In `partial_sums`, perché chiamare `partial_sums(s)` nella coda è quadratico e la versione con `const ps_stream` no? E senza memo?
15. Con uno stream di approssimazioni chi decide quando fermarsi? Che vantaggio ha rispetto a un `while`?
16. Perché `sqrt_stream(9)` raddoppia le cifre corrette e `sqrt_stream(0)` no?
17. Con l'errore di `pi_stream` circa 1/n, quanti termini servono per 10 cifre di π? Basterebbero?
18. Perché `accelerated_sequence(euler_transform, pi_stream)` dà `NaN` dall'elemento 10?
19. Perché `stream_map(stream_head, …)` ha bisogno di `as Stream<number>`?
20. Come si ottengono `exp_series`, `sine_series` e `cosine_series` senza fattoriali? Quali sono le costanti?
21. Perché in `exp_series` la chiamata a `integrate_series` deve stare dentro la lambda?
22. In `solve`, perché `integral` deve ricevere l'integrando come thunk? Il ritardo della coda di `cons_stream` non basta?
23. Perché `stream_ref(solve(y => y, 1, 0.001), 1000)` approssima e? Come scala l'errore con dt?
24. Perché Eulero sta sotto e? E con `solve(y => -y, 1, 0.001)`?
25. Come si scrive `zero_crossings` con una sola `stream_map`?
26. Perché `smoothed_zero_crossings` va scritto come composizione? Perché `smooth` controlla lo stream vuoto?
27. Perché `take_gen` deve controllare `done` e non `value === undefined`?
28. Cosa succede se `integers_from_gen` è scritto come `yield n; yield* integers_from_gen(n + 1)`? Perché lo stream `integers_from` non ha lo stesso problema?
29. Si possono scrivere `ones` o `fibs` implicitamente con i generatori?
30. Con `take_gen` scritto con `for...of` e `break`, perché una seconda `take_gen(g, 3)` restituisce `[]`? Come si rimedia?
31. Perché la chiusura automatica di `for...of` (`return()` al `break`) è utile?
32. `map_gen` chiama `next()` su tutti gli iteratori e poi controlla `done`: cosa si perde? Come si "sbircia" un generatore?
33. `filter_gen(x => false, integers_from_gen(1))` e `stream_filter(x => false, integers_from(1))`: che differenza c'è?
34. Percorrendo un milione di elementi con `stream_to_gen(integers_from(1))`, le celle lette sono liberabili? E con `stream_to_gen(primes)`?
35. Se `gen_to_stream` usasse un `cons_stream` senza memo, cosa darebbe la seconda `take(s, 5)` su un generatore 1, 2, 3, …?
36. Dopo `s = gen_to_stream(g)` e `take(s, 3)` qualcuno chiama `g.next()`: cosa dà `take(s, 5)`?
37. Quanto è profonda `sieve_gen` per arrivare al 1000° primo? E lo stream `sieve`?
38. `iterate` scritto con `const next = f(x); return cons_stream(x, () => iterate(f, next))`: cosa cambia? Quale test fallisce?
39. Con `stream_map(n => right_split(p, n), integers_from(0))` invece di `iterate`, quanti passi `beside`/`below` servono fino al livello 10? Costruire un painter costa quanto disegnarlo?
40. In `cycle`, quando chiami `iter(0)` la variabile `stream` vale ancora `the_empty_stream`: perché l'ultima cella torna alla prima?
41. Cosa darebbe `cycle` con una `cons_stream` che valuta subito la coda? Ci sarebbe un `ReferenceError`?
42. Quanta memoria occupa `cycle`? E senza la memo di `cons_stream`?
43. Cosa si intende per "frame" in `play`? Quanti significati ci sono in gioco?
44. Cosa vuol dire "chiedere il frame successivo"? È ricorsione?
45. Perché `fakeClock` tiene una lista di callback in attesa invece di un posto solo?
46. Perché `play` fa avanzare più elementi in un frame invece di mostrare "un elemento ogni volta che passa un periodo" dall'ultimo disegno?
47. Perché `play` restituisce `() => void`? Dove hai già visto lo stesso schema?
48. Quali errori tipici si fanno scrivendo `play` (start, contatore, tempo relativo e assoluto)?
49. `play` riassegna `s`: cosa succede alla memoria con `play(iterate(...))` per un'ora? E se `play` facesse `const first = s`? E con `cycle`?
50. Come si ricomincia un'animazione senza leak?
51. `requestAnimationFrame` spinge, `play` tira: dove trovi la stessa coppia nel player audio?
52. Nella colla, `iterate(p => right_split(p, 2), painter)`: che cosa disegna l'elemento k?
53. Perché in `animation.ts` TypeScript dice che `ctx` può essere `null`, se `script.ts` lancia un errore quando lo è? Quale rimedio scegliere?
54. Perché in C l'ambiente di `integers_from` deve stare sull'heap? Cosa succederebbe con `Value next = n + 1;` e `cons_stream(n, integers_tail, &next)`?
55. Con `Value *next = xmalloc(sizeof(Value)); *next = n + 1;` ma `cons_stream(n, integers_tail, &next)`, cosa legge la coda? Perché `-Wall -Wextra` non avvisano?
56. Perché in C `take` e `stream_ref` vanno scritte con un ciclo? La ricorsione in coda non basterebbe? E in TypeScript?
57. `stream_ref(stream_enumerate_interval(1, 3), 10)` termina con un errore, mentre `take` su uno stream più corto restituisce meno elementi. Perché due comportamenti diversi?
58. In una versione di `array_to_stream` si passava `&env`, una struct locale sullo stack, a `iter`, e funzionava; `&next` in `integers_from` no. Qual è la differenza?
59. Perché allocare l'ambiente solo dopo aver controllato che lo stream non sia vuoto?
60. `array_to_stream` prende in prestito l'array: cosa succede se lo stream sopravvive all'array? E in TypeScript? Conviene copiare?
61. Cosa vuol dire `static` in C, fuori e dentro una funzione? Una `static Value next` in `integers_from` risolverebbe il problema dell'ambiente?
62. Un solo ambiente con un cursore condiviso da tutte le celle di `array_to_stream` passa i test della tappa 1. Cosa non va? E perché?
63. In C, come si distingue "coda non ancora calcolata" da "coda calcolata ed è lo stream vuoto" senza aggiungere un campo? Perché non vanno bene `result` o `env`?
64. Perché mettere `tail_fn = NULL` solo quando la coda calcolata è vuota non funziona?
65. Nel test `ones_implicito` l'ambiente è `&ones`, l'indirizzo di una variabile locale del test. Quando diventerebbe un puntatore pendente? Perché dopo la prima forzatura non è più un problema?
66. `stream_tail` scrive dentro la cella. Cosa succede se due thread forzano la stessa coda nello stesso momento? Quali rimedi?
67. Se `stream_tail` azzerasse `tail_fn` prima di chiamarla (salvandola in una variabile locale), cosa cambierebbe? E con una coda che forza la coda della sua stessa cella?
68. Perché `scale_stream` non può passare `&factor` a `stream_map`? Perché senza AddressSanitizer potrebbe sembrare funzionare?
69. Nell'ambiente di `stream_map` va il puntatore `ctx` o il valore a cui punta? Chi decide quanto vive il contesto?
70. In `stream_map`, perché nell'ambiente si mette `s` e non direttamente `stream_tail(s)`?
71. `stream_map2(plus, NULL, integers_from(1), array_to_stream(xs, 3))`: quando forzi la coda della terza cella, quale coda forzata è inutile? Si può evitare?
72. Il test `fibs_implicito` calcola F(78) in un istante. Quanto ci metterebbe senza memo, e perché?
73. Disegna le celle di `fibs` dopo `take(fibs, 5)`, con le frecce che passano dagli ambienti. Ci sono cicli?
74. Con un refcount, quante celle di `fibs` restano in memoria quando il test butta `fibs`, se gli ambienti non vengono rilasciati dopo il calcolo della coda? E se vengono rilasciati? E `ones`?
75. Perché `stream_live_cells` non prende uno stream come argomento? Dove si incrementa e dove si decrementa il contatore?
76. Perché `stream_tail` restituisce un riferimento in prestito e non uno nuovo?
77. In `stream_tail`, in quale punto si rilascia l'ambiente? Perché non prima di `tail_fn(env)` e non nel ramo della memo? Cosa impedisce un secondo rilascio quando la cella muore?
78. Perché un ambiente ha bisogno di una funzione `EnvRelease` e non basta `free(env)`? Quando la funzione giusta è proprio `free`?
79. Perché `stream_release` deve essere un ciclo? Quali sono i casi a ogni giro?
80. In `stream_advance`, perché prima il retain della coda e poi il release di `s`? Perché `stream_tail` e non `s->result`? Se `s` e la coda hanno refcount 1, quanto vale la coda alla fine, e chi la possiede? E se `s` avesse refcount 2?
81. A cosa serve `stream_advance` rispetto a `stream_tail`? Cosa succede con `s = stream_tail(s)` in un ciclo su uno stream che possiedi?
82. Perché nella coda di `stream_map` serve `stream_retain(stream_tail(e->s))`? Cosa succede senza?
83. `scale_stream` passava a `stream_map` un `factor` copiato sull'heap. Chi deve liberarlo? Perché non chi chiama `take`, e perché non `env_map_rel`?
84. Su macOS ASan non rileva i leak e i test contano solo le celle. Come verifichi che anche gli ambienti vengano liberati? Perché 0 leak su un programma non basta?
85. Dopo `stream_ref(primes, 100000)`, con `primes` globale, quante celle restano vive? Cambia qualcosa consumando con `stream_advance`?
86. Dopo `stream_ref(fibs, 10)` e `stream_release(fibs)` restano 3 celle. Quali, e chi le tiene in vita? Perché sono 3 anche dopo 70 elementi? E `ones`?
87. Ora che i costruttori usano `cons_stream_owning`, quando ha ancora senso `cons_stream`?
