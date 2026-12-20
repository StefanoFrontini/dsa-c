# Attori in C: push, pull e backpressure (percorso a tappe)  — stato: in-progress
Path: `actors-c/actor.c`, `actors-c/actor.h`, `actors-c/test/` · Percorso: `actors-c/README.md` · Ultima modifica: 2026-12-20

## Cosa fa
Lo scheletro di un'architettura ad attori in C, a tappe: un ciclo in un thread solo che consegna messaggi ad attori
con stato privato e mailbox limitate. Seguiranno blocchi di dati che passano di mano, la demand fra produttore e
consumatore (backpressure), uno stream dentro un attore, il terminale (tastiera, timer e un renderer con le
statistiche) e la rete non bloccante (HTTP incrementale, poi TLS). Alla fine lo scheletro torna nel
player ad attori ([audio-player-actor](audio-player-actor.md)). Le firme sono in `actors-c/actor.h`, i corpi in
`actors-c/actor.c` li scrive Stefano. Concetti e domande di autoverifica (con le risposte) nell'area
[Actor model](../notes/actor-model.md).

## Come si compila / si esegue
```sh
cd antirez/actors-c
make t1          # solo la tappa 1 (binari in $TMPDIR/actors-c, -O0 + ASan/UBSan, un processo per test)
make test        # tutte le tappe
```
Leak (i test girano con `detect_leaks=0`): un programma di prova che crea attori, lascia messaggi nelle mailbox e chiama
`system_free`, compilato senza ASan: `cc -W -Wall -g -I. prova.c actor.c -o /tmp/prova && leaks --atExit -- /tmp/prova`.

## Esito verifica
- Tappa 1: 9/9 (`make t1`, ASan e UBSan puliti) e 0 leak con `leaks --atExit`, 2026-12-20.

## Cosa funziona
- Tappa 1: `Actor` con nome, comportamento (puntatore a funzione), stato in prestito e mailbox ring buffer di `Message`
  per valore (testa, coda e contatore; un'allocazione per attore, nessuna per messaggio; indici aggiornati con un `if`
  invece del `%`). `System` con un array di attori che cresce, in ordine di nascita. `system_run` a giri: al massimo un
  messaggio per attore, copiato in una variabile locale e tolto dalla mailbox prima di chiamare il comportamento.
  `actor_become`, `system_free` che libera mailbox, attori, array e sistema.

## Cosa manca
- Tappe 2-6 da preparare (blocchi che passano di mano, demand, uno stream dentro un attore, il terminale con `poll`,
  timer e un renderer, la rete non bloccante); poi un ring buffer SPSC progettato da solo e il player. La tappa 7
  (verifica formale con Breeze) è già nel README, da fare dopo il player.
- I test della tappa 1 usano solo capacità potenze di 2 (1, 2, 4, 8, 16): un arrotondamento della capacità non
  verrebbe scoperto (servirebbe capacità 5 con 6 invii).

## Concetti applicati
- [Attori in C: mailbox, giri e copie](../notes/actor-model.md#attori-in-c-mailbox-giri-e-copie)
- [Actor model: stato privato, mailbox, comportamento](../notes/actor-model.md#actor-model-stato-privato-mailbox-comportamento)
- [Event loop di dispatch e mailbox come ring buffer](../notes/actor-model.md#event-loop-di-dispatch-e-mailbox-come-ring-buffer)
- [Macchina a stati come comportamento (switch stato × evento)](../notes/actor-model.md#macchina-a-stati-come-comportamento-switch-stato--evento)

## Prossimo passo consigliato
La **tappa 2**: un messaggio che porta un blocco di audio da 4 KB non si copia a ogni invio. Chi possiede il blocco,
chi lo libera se `actor_send` restituisce `false`, cosa succede ai blocchi rimasti nelle mailbox in `system_free`.
