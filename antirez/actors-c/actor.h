/* Attori in C, a tappe (percorso in README.md). Le firme e i contratti sono qui, i corpi sono in actor.c e li
 * scrivi tu. Non cambiare le firme: i test le usano. Puoi aggiungere funzioni static in actor.c. */

#ifndef ACTOR_H
#define ACTOR_H

#include <stdbool.h>
#include <stddef.h>

/* -------------------------------------------------------------------------
 * Tappa 1 — attori, mailbox e il ciclo che consegna i messaggi
 *
 * Un attore è uno stato privato, una mailbox e un comportamento. Nessuno legge
 * o scrive lo stato di un altro attore: si comunica solo con messaggi.
 *
 * - actor_send NON chiama il destinatario: mette una COPIA del messaggio in
 *   fondo alla sua mailbox e torna subito. Il comportamento gira più tardi,
 *   quando system_run consegna il messaggio.
 * - Un attore elabora un messaggio alla volta, fino in fondo (run to
 *   completion): mentre il suo comportamento gira, nessun altro comportamento
 *   gira. Per questo dentro un comportamento non servono mutex.
 * - La mailbox ha una capacità fissa, decisa quando nasce l'attore. Se è piena
 *   actor_send restituisce false e il messaggio non viene consegnato: non
 *   cresce e non aspetta.
 * - Ordine: i messaggi in una mailbox si consegnano nell'ordine in cui sono
 *   arrivati (FIFO).
 * - Equità: in un giro di system_run ogni attore riceve al massimo UN
 *   messaggio, il più vecchio della sua mailbox; gli attori si visitano
 *   nell'ordine in cui sono nati.
 * ------------------------------------------------------------------------- */

typedef struct System System; /* opache: le struct le definisci tu in actor.c */
typedef struct Actor Actor;
typedef struct Block Block; /* tappa 2: un blocco di byte che passa di mano (definito più sotto) */

/* Un messaggio. type e value li sceglie chi usa la libreria; from è il mittente
 * (NULL se arriva da fuori, per esempio dal main), così chi riceve può
 * rispondere. Viaggia per valore: la mailbox ne tiene una copia. Dalla tappa 2
 * può portare un blocco: la copia del messaggio copia il puntatore, non i byte
 * (chi possiede il blocco lo dicono le regole della tappa 2). */
typedef struct {
  int type;
  Actor *from;
  long value;
  Block *block; /* tappa 2: NULL se il messaggio non porta dati */
} Message;

/* Il comportamento di un attore: cosa fa quando riceve un messaggio. m è valido
 * solo durante la chiamata, e così m->block: per tenerlo serve block_retain
 * (tappa 2). */
typedef void (*Behavior)(Actor *self, const Message *m);

/* Un sistema vuoto: gli attori e il ciclo che consegna i loro messaggi. */
System *system_new(void);

/* Un attore nuovo nel sistema. name serve per i messaggi di debug (resta di chi
 * chiama: di solito una stringa letterale). state è IN PRESTITO: resta di chi
 * chiama e deve vivere più dell'attore. mailbox_capacity >= 1. */
Actor *actor_new(System *sys, const char *name, Behavior behavior, void *state, size_t mailbox_capacity);

/* Mette una copia di m in fondo alla mailbox di to. true se c'era posto, false
 * se la mailbox era piena (m non viene consegnato). Non chiama mai il
 * comportamento di to. */
bool actor_send(Actor *to, Message m);

/* Da qui in poi i messaggi di a li riceve behavior: per cambiare stato (una
 * macchina a stati, come il Player o il Network coordinator). Di solito la
 * chiama l'attore stesso dentro il suo comportamento: vale dal messaggio dopo. */
void actor_become(Actor *a, Behavior behavior);

void *actor_state(const Actor *a);
const char *actor_name(const Actor *a);

/* Quanti messaggi aspettano nella mailbox di a. */
size_t actor_pending(const Actor *a);

/* La capacità della mailbox di a. */
size_t actor_capacity(const Actor *a);

/* Consegna i messaggi a giri (vedi "Equità") finché tutte le mailbox sono vuote
 * o sono passati max_rounds giri. Restituisce quanti messaggi ha consegnato. */
size_t system_run(System *sys, size_t max_rounds);

/* Libera il sistema, i suoi attori e le loro mailbox (i messaggi ancora in
 * attesa si perdono; dalla tappa 2 i loro blocchi vengono rilasciati). Gli
 * stati no: sono in prestito. */
void system_free(System *sys);

/* -------------------------------------------------------------------------
 * Tappa 2 — blocchi che passano di mano
 *
 * Un messaggio porta al massimo un blocco di byte (m.block, NULL se non ne
 * porta): 4 KB di audio non si copiano a ogni invio, viaggia il puntatore. Chi
 * libera il blocco lo decide il refcount: ogni proprietario ha un riferimento,
 * block_release ne toglie uno, e l'ultimo libera la memoria.
 *
 * - Inviare è un passaggio di mano. Se actor_send restituisce true, il
 *   riferimento del mittente passa al messaggio nella mailbox: il mittente non
 *   lo rilascia e non usa più il blocco. Se restituisce false, il riferimento
 *   resta al mittente, che lo rilascia o riprova più tardi.
 * - Ricevere è un prestito. Durante il comportamento m->block è valido; quando
 *   il comportamento ritorna, system_run rilascia il riferimento del messaggio.
 *   Chi vuole tenere il blocco (nel suo stato, o per inoltrarlo) fa
 *   block_retain.
 * - Inoltrare: b = block_retain(m->block), poi actor_send con .block = b; se
 *   actor_send restituisce false, block_release(b).
 * - Un blocco con un solo proprietario si può scrivere; uno con più
 *   proprietari si legge soltanto.
 * - system_free rilascia i blocchi dei messaggi rimasti nelle mailbox.
 * ------------------------------------------------------------------------- */

struct Block {
  size_t refcount;      /* quanti proprietari: lo cambiano solo block_retain e block_release */
  size_t size;          /* quanti byte ha data */
  size_t len;           /* quanti byte sono validi: li scrive chi riempie il blocco */
  unsigned char data[]; /* array flessibile: i size byte stanno nella stessa allocazione */
};

/* Un blocco nuovo di size byte (size >= 1), con len 0 e refcount 1: l'unico
 * riferimento è di chi chiama. Intestazione e dati in una sola allocazione. Ritorna NULL se size + sizeof(Block) va in overflow */
Block *block_new(size_t size);

/* Un proprietario in più. Restituisce b, così si scrive mio = block_retain(b). block_retain(NULL) non fa niente (i messaggi senza blocco) */
Block *block_retain(Block *b);

/* Un proprietario in meno: quando non ne resta nessuno il blocco viene
 * liberato. block_release(NULL) non fa niente (i messaggi senza blocco). */
void block_release(Block *b);

/* Quanti blocchi sono vivi adesso (creati e non ancora liberati). Serve ai
 * test, come stream_live_cells negli stream. */
size_t block_live(void);

#endif
