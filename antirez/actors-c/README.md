# Attori in C — push, pull e backpressure

Un percorso a tappe per costruire lo scheletro di un'architettura ad attori in C: un ciclo in un thread solo che
consegna messaggi ad attori con stato privato, mailbox limitate, blocchi di dati che passano di mano, e un modo
per il consumatore di dire al produttore quanto può ricevere (**backpressure**). Alla fine lo riporti nel player ad
attori (`../networking/actor/client_http_actor.c`, oggi fermo: vedi `../study/projects/audio-player-actor.md`), e
lo stesso scheletro serve per il broker MQTT.

Nasce dalla tappa 6 degli stream (`../sicp/streams-c/`): gli stream sono **pull** (si calcola quello che il
consumatore chiede), gli attori sono **push** (chi ha un dato manda un messaggio). Il punto in cui si incontrano è
la **demand**: il consumatore manda un messaggio "dammene n", il produttore ne manda al massimo n. È l'idea di
Reactive Streams (Akka Streams è costruito sugli attori), di GenStage in Elixir, dei canali con capacità di Go.

Le firme sono in [`actor.h`](actor.h), i corpi in [`actor.c`](actor.c) sono `TODO(n)` e li scrivi tu, una tappa alla
volta. I test in `test/` ti dicono quando una tappa è finita.

Molte di queste cose le hai già viste nel browser:

| qui | nel browser |
|---|---|
| `system_run`: un ciclo in un thread solo che consegna un messaggio alla volta | l'event loop di JavaScript, che esegue un task alla volta |
| run to completion: un comportamento non viene mai interrotto | un task JS non viene interrotto: un ciclo lungo blocca la pagina (un *long task*) |
| `actor_send` copia il messaggio nella mailbox | `worker.postMessage(m)` copia `m` (*structured clone*) |
| tappa 2: un blocco di dati che passa di mano | `postMessage(m, [buffer])`: l'`ArrayBuffer` viene trasferito, e chi lo manda non può più usarlo |
| tappa 3: la demand | `ReadableStream`: `pull()` viene chiamata quando la coda scende sotto `highWaterMark` (`desiredSize > 0`) |
| `actor_become`: il comportamento come macchina a stati | XState, dove ogni macchina è un attore |

## Come si lavora

```sh
cd antirez/actors-c
make t1          # solo la tappa 1 (t2 per la 2, t3 per la 3)
make test        # tutte le tappe
make clean
```

Valgono le regole degli stream in C:
- i binari vanno in `$TMPDIR/actors-c`, fuori dal repo;
- si compila con `-O0`, AddressSanitizer e UBSan, e ogni test gira in un processo figlio, quindi un crash o un
  `TODO` fanno fallire solo quel test;
- non cambiare le firme di `actor.h`, ma puoi aggiungere funzioni `static`;
- i suggerimenti sono chiusi in `<details>`: aprili solo dopo averci provato.

## Il percorso

1. **Attori, mailbox e il ciclo che consegna i messaggi** (fatta).
2. **Blocchi che passano di mano**: un messaggio che porta 4 KB di audio non si copia a ogni invio. Chi possiede il
   blocco, chi lo libera se la mailbox lo rifiuta, e cosa succede ai blocchi rimasti nelle mailbox alla fine (fatta).
3. **Push, pull e demand**: un produttore veloce e un consumatore lento. Prima tutto push (cosa si rompe?), poi la
   demand: le mailbox restano limitate e non si perde niente (pronta: le firme le scrivi tu).
4. **Uno stream dentro un attore**: la pipeline della tappa 6 degli stream, su blocchi invece che su campioni (volume,
   `smooth`, un misuratore di livello), dentro un attore e mai fra due attori.
5. **Il terminale: tastiera, timer e schermo**: la tastiera e i timer non sono attori. `poll` li trasforma in
   messaggi; la tastiera in modo non canonico (`termios`, ripristinato anche con Ctrl-C); un attore *renderer* che
   ridisegna al massimo 30 volte al secondo con i codici ANSI le statistiche (riempimento delle mailbox, demand),
   separando "cosa mostrare" (una funzione `stato → stringa`, che si testa) da "come scriverlo". Un produttore finto
   mostra la demand dal vivo.
6. **La rete non bloccante**: un client HTTP come attore. `connect` che restituisce `EINPROGRESS`, `read` che dà i
   byte che ci sono (mezzo header, tre risposte insieme), un parser **incrementale** come macchina a stati (con
   `actor_become`), errori e chiusure a metà. I test usano un server finto locale che manda un byte alla volta, si
   ferma o chiude: ogni caso difficile si ripete identico. Poi TLS (`SSL_ERROR_WANT_READ`, `SSL_pending`).

Dopo la tappa 6, prima del player:
- **un pezzo progettato da solo**: il ring buffer di PCM fra decodifica e thread audio (un produttore, un
  consumatore, atomici) con un pool di celle preallocato;
- **il player ad attori, tutto tuo**: prima un breve documento di progetto (attori, messaggi, chi possiede ogni
  blocco, dove agisce la demand), poi il codice. HLS e la rete vera (Radio 24) arrivano qui, con la UI della tappa 5.

7. **La verifica formale, con Breeze** (dopo il player ad attori): cosa vuol dire dimostrare che un pezzo di codice
   rispetta una specifica, cosa aggiunge ai test e cosa no. [È già scritta qui sotto](#tappa-7--la-verifica-formale-con-breeze).

Le tappe dalla 4 alla 6 le preparo quando arrivi lì, così le adattiamo a come hai scritto le precedenti. Le tappe 1 e 2
hanno firme e test già pronti; dalla 3 l'impalcatura si riduce: ti do l'obiettivo e i comportamenti attesi, e firme,
contratti di proprietà e parte dei test li scrivi tu. La 7 è già scritta, ma i pezzi del player da verificare li
scegliamo quando il player c'è.

---

## Tappa 1 — Attori, mailbox e il ciclo che consegna i messaggi

Da implementare: tutto `actor.c` (le due struct le decidi tu). Test: `make t1`.

Un attore è tre cose: uno **stato privato**, una **mailbox** e un **comportamento** (`Behavior`, la funzione che
riceve un messaggio). Nessuno tocca lo stato di un altro attore: si comunica solo con messaggi.

```
main ──actor_send──►  [mailbox di A: m3 m2 m1] ─┐
                                                 │  system_run, un giro:
A ──actor_send──►     [mailbox di B: m5 m4]  ───┤  ogni attore con messaggi riceve il PIÙ VECCHIO,
                                                 │  uno solo, nell'ordine in cui gli attori sono nati
                      [mailbox di C: vuota]  ───┘
```

Le regole sono scritte in `actor.h`. In breve:
- **`actor_send` non chiama il destinatario.** Mette una copia del messaggio in fondo alla mailbox e torna subito.
  Il comportamento gira più tardi, quando `system_run` consegna il messaggio.
- **Run to completion**: un attore elabora un messaggio alla volta, fino in fondo, e mentre gira nessun altro
  comportamento gira. Per questo, dentro un comportamento, i mutex non servono.
- **La mailbox ha una capacità fissa.** Piena, `actor_send` restituisce `false`: non cresce e non aspetta.
- **FIFO**: i messaggi di una mailbox si consegnano nell'ordine di arrivo.
- **Equità**: a ogni giro ogni attore riceve al massimo un messaggio. Un attore che continua a mandare messaggi a
  se stesso non lascia senza messaggi gli altri.
- **`actor_become`** cambia il comportamento a partire dal messaggio dopo: è una macchina a stati in cui ogni stato
  è una funzione.

Il test `become` è un piccolo Player con due stati, `paused` e `playing`; `ping_pong` mostra come rispondere al
mittente con `m->from`.

<details><summary>Suggerimento</summary>

- La mailbox è un ring buffer di `Message`, come quello del player: un array di capacità fissa, l'indice del messaggio
  più vecchio e **quanti** messaggi ci sono. Con un contatore, "piena" e "vuota" non si confondono (con soli due
  indici, `head == tail` vuol dire tutte e due le cose).
- Il sistema tiene gli attori nell'ordine in cui sono nati: una lista con un puntatore all'ultimo, oppure un array
  che cresce.
- In `system_run`, per ogni attore con messaggi: **copia** il più vecchio in una variabile locale, togli il messaggio
  dalla mailbox, e solo dopo chiama il comportamento con l'indirizzo della copia. Il test "ricevere libera il posto"
  ti dice perché quest'ordine conta. Un giro in cui nessuno riceve niente vuol dire che il sistema è fermo.
- `system_free` è un ciclo sulla lista come `arena_free`: salva il successivo prima di liberare.
</details>

Domande per te:
1. **Mailbox piena.** Perché, in un ciclo con un thread solo, `actor_send` non può aspettare che si liberi posto?
   Erlang ha mailbox illimitate: cosa rischia? Cosa può fare un mittente che riceve `false`? (Tienilo per la tappa 3.)
2. **Run to completion.** Perché dentro un comportamento non servono mutex? Cosa succede a tutti gli altri attori se
   un comportamento fa un calcolo di un secondo? Nel browser come si chiama questo problema?
3. **La copia.** Cosa succederebbe se la mailbox tenesse un puntatore al messaggio invece di una copia? E se un
   messaggio dovesse portare 4 KB di audio, li copieresti a ogni invio? (Tappa 2.)
4. **Equità.** Perché un messaggio per attore a ogni giro, e non tutta la mailbox? Immagina il test "nessuno resta a
   digiuno" con l'altra scelta.
5. **Ordine.** A manda m1 a C, poi B manda m2 a C. In questo sistema C li riceve in quest'ordine? E se A e B fossero
   su due macchine diverse? (Erlang garantisce l'ordine solo fra una coppia mittente–destinatario.)
6. **`become` o uno `switch`.** Nel tuo `client_http_actor.c` ogni attore ha una variabile di stato e uno `switch`.
   Cosa cambia con `become`, per chi legge il codice e per chi aggiunge uno stato? Quale useresti per il Network
   coordinator, con i suoi 5 macro-stati e il RETRY?
7. **Quando si ferma.** `system_run` si ferma quando le mailbox sono vuote. Nel player la tastiera, il socket e i
   timer non sono attori: da dove arrivano i loro messaggi, e cosa deve fare il ciclo quando non c'è niente da
   consegnare? (Tappe 5 e 6.)
8. **Leak.** I test non controllano che `system_free` liberi tutto. Come lo verifichi? (Tappa 5 degli stream,
   domanda 7.)

---

## Tappa 2 — Blocchi che passano di mano

Da implementare: `block_new`, `block_retain`, `block_release`, `block_live`, e due modifiche al codice della tappa 1
(`system_run` e `system_free`). Test: `make t2`. Le regole sono in `actor.h`, nella sezione della tappa 2.

Nella tappa 1 un messaggio era di 24 byte e copiarlo non costava niente. Un pezzo di audio è di 4 KB, e nel player ne
passano decine al secondo da un attore all'altro: rete → decodifica → audio. Copiarli a ogni invio vorrebbe dire
azzerarli, copiarli nella mailbox, copiarli fuori, e tenere 4 KB per ogni posto di ogni mailbox anche quando è vuoto
(l'hai visto nell'assembly con `char data[4096]`). Allora il messaggio porta solo un **puntatore** a un blocco:

```
Message (32 byte)                  Block (una sola malloc)
┌──────┬──────┬───────┬───────┐    ┌──────────┬──────┬─────┬──────────────────────┐
│ type │ from │ value │ block ┼───►│ refcount │ size │ len │ data[]  (4096 byte)  │
└──────┴──────┴───────┴───────┘    └──────────┴──────┴─────┴──────────────────────┘
```

Copiare il messaggio adesso copia il puntatore, e la domanda diventa: **chi libera il blocco, e quando?** Il blocco
ha un refcount, come le celle degli stream della tappa 4: ogni proprietario ha un riferimento, `block_release` ne
toglie uno e l'ultimo libera la memoria. Le regole sono tre, e corrispondono a tre verbi:

- **Inviare è un passaggio di mano.** Se `actor_send` restituisce `true`, il riferimento del mittente passa al
  messaggio nella mailbox: il mittente non lo rilascia e non tocca più il blocco. Se restituisce `false`, il
  riferimento è ancora del mittente, che lo rilascia o riprova.
- **Ricevere è un prestito.** Durante il comportamento `m->block` è valido; quando il comportamento ritorna,
  `system_run` rilascia il riferimento del messaggio. È la stessa regola di `m`, "valido solo durante la chiamata".
- **Tenere è un `block_retain`.** Chi vuole il blocco dopo la consegna (nel suo stato, o per passarlo a un altro
  attore) prende un riferimento suo. Per inoltrare: `b = block_retain(m->block)`, poi `actor_send` con
  `.block = b`; se la send restituisce `false`, `block_release(b)`.

```
main            filtro                      uscita
block_new ─►  [mailbox] ─► comportamento ─► [mailbox] ─► comportamento
refcount 1    (del messaggio)  retain: 2       (del messaggio)   ritorna:
                               ritorna: 1                        release → 0, free
```

Un blocco con un solo proprietario si può scrivere (il filtro del test scrive nel blocco prima di inoltrarlo); uno
con più proprietari si legge soltanto. Nel browser è `postMessage(m, [buffer])`: l'`ArrayBuffer` passa di mano e
non si copia. La differenza è che il browser lo **stacca** dal mittente (`buffer.byteLength` diventa 0), mentre in
C il mittente ha ancora il puntatore e nessuno gli impedisce di usarlo.

<details><summary>Suggerimento</summary>

- `Block` finisce con un array flessibile: intestazione e dati in una sola allocazione, come il blocco dell'arena
  negli stream (tappa 5) e le `sds` di Redis. Quanto chiedi a `malloc`?
- `block_live` legge un contatore `static` in `actor.c`, come `stream_live_cells`: aumenta quando nasce un blocco,
  diminuisce quando viene liberato davvero (non a ogni `block_release`).
- `actor_send` deve cambiare? Prova a rispondere seguendo il riferimento nei due casi, `true` e `false`.
- In `system_run` il riferimento del messaggio si rilascia **dopo** il comportamento. Quale blocco rilasci: quello
  della copia locale o quello dello slot della mailbox? Il test "rispondere a se stesso" ti dice perché la scelta
  conta (ripensa alla domanda A della tappa 1).
- In `system_free` i messaggi ancora in attesa sono `len`, a partire dal più vecchio, e l'anello può aver fatto il
  giro. I messaggi senza blocco hanno `block == NULL`.
</details>

Domande per te:
1. **Nessuno ti ferma.** Dopo `actor_send` il mittente ha ancora il puntatore al blocco. Cosa succede se ci scrive
   dentro dopo l'invio? Quando se ne accorgerebbe un test, e quando ASan? Come renderesti l'errore più difficile da
   fare in C (pensa a una macro)? Cosa fa invece il browser con l'`ArrayBuffer` trasferito?
2. **Prestito o possesso.** Abbiamo scelto che, alla consegna, il blocco lo rilasci `system_run`. L'alternativa: lo
   possiede chi riceve, che deve rilasciarlo o inoltrarlo. Cosa succede, con l'alternativa, al blocco di un messaggio
   che il comportamento ignora (come i `TICK` ignorati da `paused` nella tappa 1)? Quale delle due scelte rende più
   facile dimenticarsi qualcosa?
3. **`actor_send(self, *m)`.** L'attore `forever` della tappa 1 si rimanda il messaggio che ha ricevuto. Se quel
   messaggio portasse un blocco, cosa andrebbe storto? Segui il refcount passo per passo. ASan se ne accorgerebbe nel
   punto dell'errore o più tardi? Come si scrive giusto?
4. **L'ordine in `system_run`.** Perché il rilascio viene dopo il comportamento e non prima? E perché dalla copia
   locale e non dallo slot?
5. **Condiviso vuol dire in sola lettura.** Due attori ricevono lo stesso blocco e il primo scrive in `data[0]`. Con
   un thread solo è una *data race*? Cosa si rompe lo stesso? E se i due attori fossero su due thread, come il thread
   audio del player: cosa dovrebbe diventare il refcount? Come faresti "scrivo solo se sono l'unico proprietario,
   altrimenti copio" (*copy-on-write*)?
6. **Quanti blocchi vivi.** Nel test della catena non ci sono mai più di 5 blocchi vivi. Da dove viene questo
   limite? E se il `main`, quando la mailbox è piena, tenesse da parte il blocco rifiutato e ne creasse subito un
   altro? (Tienilo per la tappa 3.)
7. **Le copie del vecchio player.** In `../networking/client_http.c` segui un byte da `SSL_read` fino a
   `SDL_PutAudioStreamData`: in quanti buffer passa, e chi lo copia ogni volta? Quali copie eviterebbe un blocco che
   passa di mano, e quali no (la decodifica produce byte nuovi)?
8. **Il contatore.** `block_live` legge una variabile `static` globale. Cosa conta, se nel programma ci sono due
   `System`? E se due thread creano e liberano blocchi insieme? Come verifichi che non restino blocchi né altra
   memoria dopo `system_free`?

---

## Tappa 3 — Push, pull e demand

In questa tappa le firme le scrivi tu. `actor.h` e `actor.c` **non cambiano**: la demand è un messaggio come gli altri,
con un `type`, il numero di blocchi chiesti in `value` e `block` a `NULL`. La conoscono solo i due attori che la usano.
`type` è un `int` scelto da chi usa la libreria, quindi l'`enum` dei messaggi sta nei file nuovi.

| file | cosa contiene |
|---|---|
| `flow.h` | i tipi di messaggio, le struct di stato, le firme, i contratti |
| `flow.c` | i comportamenti del produttore e del consumatore |
| `test/test_03_flusso.c` | i tuoi test (parti da `test_02_blocchi.c`: stesso `test.h`, stesso `main`) |

`make t3` li compila insieme ad `actor.c`. `make test` include la tappa 3 da quando esiste il file di test.

**Come procediamo**
1. Scrivi `flow.h`, senza corpi, e fammelo vedere: una firma si corregge più facilmente prima di avere il codice.
2. Scrivi 3 o 4 test, scegliendo fra i comportamenti qui sotto, e poi `flow.c`. Una parte alla volta: A, B, C.
3. Aggiungo i miei test sulle tue firme, e confrontiamo le firme con quelle che avrei scritto io.

Il produttore è una sorgente finta di N blocchi da 4096 byte, numerati: il blocco i-esimo ha `data[0] == i`. Il
consumatore annota il numero di ogni blocco che usa, nell'ordine. Riceve un messaggio per giro, quindi è lui il lento.

### Parte A — Tutto push

Il produttore va da solo: a ogni messaggio crea **3** blocchi, li manda e si rimanda un messaggio per continuare, finché
ne ha creati **100**. Il consumatore ha una mailbox da **4**. Se la send viene rifiutata, il blocco si butta.

Comportamenti attesi:
- il consumatore non riceve tutti i blocchi, e nella sequenza ci sono dei buchi;
- ricevuti + rifiutati = 100;
- alla fine `block_live()` è 0: anche un blocco rifiutato va rilasciato.

**Prima di eseguirlo, scrivi quanti blocchi ti aspetti che arrivino.** Poi prova con una mailbox da 64: il problema è
risolto?

### Parte B — La demand

Il consumatore ha una **finestra** W: quanti blocchi può aver chiesto e non ancora usato. Parte con un messaggio di avvio
dal `main` e chiede W blocchi; ne chiede un altro ogni volta che ne ha usato uno. Il produttore tiene il conto dei
blocchi chiesti e non ancora mandati, e non ne crea mai uno che nessuno ha chiesto.

Comportamenti attesi, con 100 blocchi, W = 4 e una mailbox da 4 per il consumatore:
1. arrivano tutti e 100, in ordine, e nessuna send viene rifiutata (nemmeno quelle della demand);
2. non ci sono mai più di W blocchi vivi, e il conto del produttore non supera mai W;
3. senza il messaggio di avvio non nasce nessun blocco;
4. vale anche con W = 1, con N più piccolo di W, con N = 0, e scambiando l'ordine di nascita dei due attori.

La rete non ha sempre dati pronti. Un messaggio dal `main` al produttore dice "ci sono altri k blocchi pronti":

5. **dati pronti, nessuna demand**: non nasce nessun blocco, ma quando arriva la demand i dati ci sono ancora;
6. **demand, nessun dato**: il comportamento ritorna subito, senza aspettare, e i blocchi partono appena i dati arrivano;
7. con W = 2 e una demand di 2, se è pronto un solo blocco parte quello, e la seconda richiesta non va persa.

### Parte C — Pausa e fine

Nella mailbox del consumatore arrivano anche messaggi di controllo, che hanno bisogno di **posti riservati**: mailbox da
4, W = 2. Il messaggio di pausa dice lo stato voluto (1 suona, 0 pausa), non "cambia"; quello di fine lo manda il
produttore dopo l'ultimo blocco.

Comportamenti attesi, con 10 blocchi:
1. in pausa nessun blocco viene usato. Quelli già chiesti arrivano lo stesso e non si perdono, ma sono al massimo W;
2. alla ripresa si riparte da dove si era rimasti: tutti e 10, in ordine;
3. due messaggi di pausa di fila hanno lo stesso effetto di uno solo;
4. il consumatore è *finito* quando ha **usato** l'ultimo blocco, non quando riceve il messaggio di fine: prova con la
   fine che arriva durante la pausa;
5. nessuna send viene rifiutata, e alla fine `block_live()` è 0.

### Cosa decidere in `flow.h`

- I **tipi di messaggio**: per ognuno, chi lo manda, chi lo riceve, cosa c'è in `value` e in `block`.
- Lo **stato** di ogni attore. Per ogni campo chiediti se si può ricavare da un altro: due campi che dicono la stessa
  cosa prima o poi non sono d'accordo.
- Come si **collegano**: il produttore deve conoscere il consumatore e viceversa, ma uno dei due nasce prima.
- Come un **test** vede il risultato: quanti blocchi, quali, quanti rifiutati.
- I **contratti**, nei commenti: chi possiede lo stato e quanto deve vivere, chi possiede ogni blocco in ogni momento
  (anche in pausa), le precondizioni (W, capacità delle due mailbox) e chi le controlla.

<details><summary>Suggerimento</summary>

- Un comportamento ha già la sua firma: `Behavior`. Le firme davvero nuove sono poche.
- Per il collegamento ci sono due strade: un campo dello stato riempito dopo `actor_new`, oppure `m->from`. Quale
  funziona anche se il primo messaggio arriva dal `main`?
- Nella parte B il produttore può spedire in due momenti: quando arriva la demand e quando arrivano i dati. La regola è
  la stessa nei due casi.
- In pausa il consumatore tiene dei blocchi oltre la fine del comportamento: è il terzo verbo della tappa 2.
- Quando un blocco è "usato", in pausa? Da lì si capisce quando chiederne un altro.
</details>

Domande per te:
1. **Una mailbox più grande.** Nella parte A, con 64 posti si perdono meno blocchi. Con 100.000 blocchi invece di 100
   cosa succede? Quando un buffer più grande è la soluzione giusta e quando rimanda soltanto il problema?
2. **Il silenzio.** Se una demand va persa le mailbox si svuotano e `system_run` ritorna come se il lavoro fosse finito.
   Come distingui, in un test e nel player, "finito" da "bloccato"?
3. **Chi garantisce i posti riservati?** La mailbox non sa quali messaggi sono di controllo. Cosa succede se il `main`
   manda tre messaggi di pausa prima che il primo venga consegnato? Dove scriveresti la regola?
4. **W = 1.** Funziona, quindi perché usarne di più? Pensa a un produttore che impiega un secondo a rispondere, come la
   rete, e al suono che non deve fermarsi.
5. **Uno alla volta o a gruppi.** Chiedere un blocco dopo ognuno usato manda tanti messaggi di demand quanti sono i
   blocchi. E se il consumatore chiedesse W/2 blocchi ogni W/2 usati? Cosa ci guadagni e cosa rischi?
6. **Nel browser.** Un `ReadableStream` ha `highWaterMark`, `desiredSize` e `pull()`. A cosa corrispondono qui? E la
   finestra TCP?

---

## Tappa 7 — La verifica formale, con Breeze

Da fare **dopo il player ad attori**. Non c'è niente da implementare in `actor.c` e non c'è `make t7`: qui scrivi
specifiche, un test esaustivo e un breve resoconto.

### L'idea

Questa funzione ha un bug:

```c
/* Restituisce la somma degli n elementi di a. */
int somma(const int *a, int n) {
  int s = 0;
  for (int i = 0; i <= n; i++) s += a[i];
  return s;
}
```

Con `{1, 2, 3}` in un blocco di `malloc`, sul tuo Mac stampa `6`, il risultato giusto: il test passa. ASan il bug lo
vede, ma solo se esegui un input che lo provoca. Una **verifica formale** fa un'altra domanda: non "funziona con
questo input?" ma "funziona con **tutti** gli input ammessi?". La risposta è una dimostrazione, controllata da un
programma (qui [Lean](https://lean-lang.org)).

La domanda si scrive come **tripla di Hoare**, `{precondizione} codice {postcondizione}`:

```
{ a ha n elementi, n >= 0 }   r = somma(a, n)   { r è la somma di quegli n elementi }
```

Si legge: se prima vale la precondizione, il codice non fa errori (per esempio letture fuori dai limiti) e, **se
termina**, dopo vale la postcondizione. Le parole da conoscere:

| parola | significato |
|---|---|
| specifica | precondizione + postcondizione: cosa vuol dire "corretto", scritto da te |
| invariante | una proprietà vera prima e dopo ogni operazione (o a ogni giro di un ciclo) |
| modello | la versione del codice su cui si ragiona: non è il codice C |
| dimostrazione | vale per tutti gli input ammessi, **sul modello** |
| controesempio | un input ammesso che viola la specifica |

Se conosci TypeScript, un'idea ce l'hai già: il type checker dimostra una proprietà semplice per tutti gli input, senza
eseguire il programma. E `as` è un punto in cui gli chiedi di fidarsi di te.

### Cosa aggiunge ai test, e cosa no

| | quali input | su cosa |
|---|---|---|
| test + ASan/UBSan | quelli che provi | il codice vero |
| test esaustivo | tutti, fino a una certa dimensione | il codice vero |
| Breeze | tutti quelli ammessi | un modello scritto dall'agente |
| ProofCert (*cert*) | tutti quelli ammessi | il C estratto in automatico, non il binario |

[Breeze](https://github.com/facebookresearch/code-proof) è la parte leggera di `code-proof`, la skill di Meta
raccontata in [questo articolo](https://research.meta.ai/blog/code-proof-for-everybody): l'agente traduce poche funzioni
in un piccolo linguaggio dentro Lean, poi dimostra la specifica oppure trova un controesempio. Lean controlla la
dimostrazione, ma **non** controlla due cose:
1. che la specifica dica quello che volevi;
2. che il modello si comporti come il tuo C.

Quindi i due esiti non valgono uguale. Un controesempio **rieseguito sul C vero** è un bug certo. Una dimostrazione
riuscita vale quanto il modello e la specifica: non vuol dire "il programma non ha bug".

ProofCert qui non si usa: vuole Linux x86_64, solo codice sequenziale, e non modella `exit`, `fprintf`, i socket,
OpenSSL, FFmpeg e SDL.

### Preparazione

In Claude Code:

```
/plugin marketplace add facebookresearch/code-proof
/plugin install code-proof@code-proof
```

Servono `git`, `jq`, Python 3.11+ e Lean 4.35.0 (con `elan`): sul Mac M1 ci sono già. Il primo passo è chiedere a Claude
di eseguire il *preflight* di Breeze, che controlla gli strumenti e compila le librerie Lean. Il 15 dicembre 2026, su una
copia del repo di Meta, è passato in 38 secondi, e Lean ha accettato le dimostrazioni di `sum-c` e `withdraw-c`. Non sono
ancora provati l'installazione come plugin (i due comandi qui sopra) e una verifica sul tuo codice. La skill esegue codice
in locale e non ha una sandbox: leggi cosa chiede prima di approvare.

I risultati finiscono in `.code-proof/breeze/<nome>/` nella root del repo. I sorgenti non vengono toccati. I file che
contano per te:
- `LEDGER.md`: ogni approssimazione del modello, con la sua classe. `exact`: si comporta come il C. `over`: fa anche
  cose in più. `under`: copre solo una parte dei casi. `divergent`: la corrispondenza non è stabilita.
- `Verify.lean`: il modello, la specifica (`pre` e `post`) e la dimostrazione. Leggi i primi due, la dimostrazione no.
- `REPORT.md`: l'esito e cosa **non** è stato controllato.

### Il lavoro

**1. Leggi due esempi già fatti**, in `skills/code-proof/breeze/examples/` del repo di Meta.
- `sum-c` è la `somma` di sopra. Trova in `Verify.lean` la precondizione, la postcondizione e il controesempio.
- `withdraw-c` ha due thread che prelevano da un conto, e **ogni accesso è protetto da un mutex**. ThreadSanitizer non
  segnala niente, eppure il saldo può diventare -20. Trova il perché prima di leggere `REPORT.md`.

**2. Scrivi la specifica della mailbox**, a parole o in pseudo-C, prima di aprire Breeze: le triple di
`message_enqueue`, `message_dequeue` e `actor_send`, e l'**invariante** che lega `mailbox_head`, `mailbox_tail`,
`mailbox_len` e `mailbox_capacity`. Poi attaccala: per ogni postcondizione cerca un'implementazione **sbagliata** che
la rispetta. Se la trovi, la specifica è troppo debole.

**3. Scrivi un test esaustivo.** Tutte le sequenze di "manda" e "ricevi" lunghe 12, con capacità da 1 a 4: sono 16.384, e
con i sanitizer girano in pochi secondi. A ogni passo confronta la mailbox con una coda così semplice da essere
ovviamente giusta: quella coda è un modello. Poi rompi una **copia** di `actor.c` in tre modi (un `%` dimenticato, il
controllo "piena" sbagliato di uno, l'ultimo messaggio al posto del primo): il test deve accorgersene ogni volta.

<details><summary>Suggerimento</summary>

- Una sequenza di 12 scelte fra due operazioni è un numero da 0 a 4095: il bit `i` dice cosa fare al passo `i`.
- Basta l'API pubblica. Con un attore solo, `system_run(sys, 1)` consegna al massimo un messaggio.
- Nella coda di confronto non riusare gli indici circolari: un array lungo 12 e due indici che crescono soltanto.
</details>

**4. La stessa specifica con Breeze.** Dai a Claude la **tua** specifica e indica la semantica, altrimenti si ferma a
chiedertela (`wp` per il codice sequenziale, `sc` per i thread):

```
Usa la skill code-proof, lane breeze, semantica wp, su message_enqueue e message_dequeue
in antirez/actors-c/actor.c. La specifica è questa: ...
Prima di dimostrare, mostrami il modello, la specifica in Lean e il LEDGER.
```

Controlla che `pre` e `post` dicano quello che avevi scritto, e leggi ogni riga del `LEDGER`. Poi ripeti su una delle
copie rotte: deve uscire un controesempio. Se Breeze "dimostra" anche quella, cosa è andato storto?

**5. Un bug che dipende dal modello.** Nella tappa 1 `actor_new` calcolava `sizeof(Message) * mailbox_capacity`. Con una
capacità enorme il prodotto supera i 64 bit di `size_t` e riparte da zero: il blocco è minuscolo, e ASan segnala una
scrittura fuori dai limiti. Fai verificare quella versione due volte: con `size_t` come intero senza limiti, e con
`size_t` a 64 bit. Prima di guardare, scrivi cosa ti aspetti dalle due verifiche.

**6. Un pezzo del tuo player**, scelto da te: piccolo, con una proprietà che sai dire in una frase e senza librerie in
mezzo. Alcune idee:
- la **demand** (tappa 3): il produttore non manda mai più blocchi di quelli chiesti;
- la **proprietà dei blocchi** (tappa 2): ogni blocco viene liberato una volta sola;
- il **parser** del numero di sequenza della playlist. In `client_http.c:606` legge solo le ultime 7 cifre: quale
  precondizione nascosta c'è?
- il **ring buffer di PCM** fra l'event loop e il thread audio, con la semantica `sc`.

Se esce un controesempio, riproducilo in C prima di crederci. Su questo Mac `valgrind` non c'è: per gli accessi fuori dai
limiti ricompila con ASan. Se invece l'esito è `inconclusive`, non vuol dire che il codice è giusto né che è sbagliato.

**7. Il resoconto**, mezza pagina: quali proprietà hai dimostrato, con quali precondizioni, su quale modello, e cosa resta
fuori. La frase "il player è verificato" non può comparire.

### Domande per te

1. **Corretto rispetto a cosa?** La specifica di `actor_send` dice solo: "se restituisce `true`, `mailbox_len` è aumentato
   di 1". Scrivi un'implementazione sbagliata che la rispetta. Cosa aggiungi per escluderla?
2. **Precondizioni.** Con la precondizione `false` si dimostra qualsiasi cosa. Perché? Come ti accorgi che la tua
   precondizione esclude proprio i casi interessanti? E chi garantisce che chi chiama la funzione la rispetti?
3. **Invariante.** Perché non basta che l'invariante valga dopo `actor_new`? Cosa devi dimostrare di `enqueue` e di
   `dequeue`? Somiglia a una dimostrazione che conosci dalla matematica?
4. **Test e dimostrazione.** Il test esaustivo arriva a capacità 4 sul codice vero, Breeze a ogni capacità su un modello.
   Di quale ti fidi di più per la mailbox? Quale bug può sfuggire al primo e non al secondo, e viceversa?
5. **Le classi del ledger.** Con un modello `over`, una dimostrazione vale ancora per il C? E un controesempio? Con
   `under`, cosa cambia?
6. **Thread.** Perché ThreadSanitizer non vede il bug di `withdraw-c`? Nel player, dove controlli una condizione e agisci
   dopo aver lasciato il lock? L'actor model elimina questo tipo di bug, o lo sposta nei messaggi?
7. **Memoria debole.** Se il ring buffer usa atomici `acquire`/`release`, la semantica `sc` copre solo una parte delle
   esecuzioni possibili. Quale riga deve comparire nel ledger? Cosa puoi ancora concludere da una dimostrazione?
8. **Il comportamento sconosciuto.** `system_run` chiama `a->behavior`, che può essere qualsiasi funzione. Cosa deve
   promettere un `Behavior` perché `system_run` sia corretto? Può chiamare `actor_new`? `system_run`? `system_free`?
   Dove scriveresti questo contratto?
9. **Terminazione.** Breeze non dimostra che il codice termina. Perché `system_run` termina sempre, se ogni comportamento
   termina? Cosa succederebbe senza `max_rounds`?
10. **Quando ne vale la pena?** Per quali pezzi del player rifaresti una verifica, e per quali bastano i test con i
    sanitizer?
