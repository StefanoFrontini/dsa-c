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
make t1          # solo la tappa 1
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

1. **Attori, mailbox e il ciclo che consegna i messaggi** (pronta).
2. **Blocchi che passano di mano**: un messaggio che porta 4 KB di audio non si copia a ogni invio. Chi possiede il
   blocco, chi lo libera se la mailbox lo rifiuta, e cosa succede ai blocchi rimasti nelle mailbox alla fine.
3. **Push, pull e demand**: un produttore veloce e un consumatore lento. Prima tutto push (cosa si rompe?), poi la
   demand: le mailbox restano limitate e non si perde niente.
4. **Uno stream dentro un attore**: la pipeline della tappa 6 degli stream, su blocchi invece che su campioni (volume,
   `smooth`, un misuratore di livello), dentro un attore e mai fra due attori.
5. **Il mondo esterno**: la tastiera, i socket e i timer non sono attori. `poll` li trasforma in messaggi, e una rete
   finta e lenta mette alla prova la demand. Poi il ritorno al player vero.

Le tappe dalla 2 in poi le preparo quando arrivi lì, così le adattiamo a come hai scritto la tappa 1.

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
   consegnare? (Tappa 5.)
8. **Leak.** I test non controllano che `system_free` liberi tutto. Come lo verifichi? (Tappa 5 degli stream,
   domanda 7.)
