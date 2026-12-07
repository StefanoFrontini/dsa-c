/* Tappa 6, facoltativo — lo stream suona: `make play`.
 *
 * Tre oscillatori (sorgenti) → tre stream → add_streams (un accordo di La
 * maggiore) → scale_stream (il volume) → la callback di SDL, che tira i
 * campioni a blocchi con stream_fill.
 *
 * SDL chiama la callback dal SUO thread audio quando la sua coda si sta
 * svuotando: è il modello "pull", chi consuma decide quando. Il player
 * (../../networking/client_http.c) usa il modello "push": il thread di
 * decodifica chiama SDL_PutAudioStreamData appena ha dei campioni. */

#include "stream.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

#define RATE 44100 /* campioni al secondo */
#define SECONDS 2

/* Un oscillatore: la sorgente di un'onda sinusoidale di frequenza freq che dura
 * n campioni. */
typedef struct {
  double freq;
  long i, n;
} Osc;

static bool osc_next(void *src, Value *out) {
  Osc *o = src;
  if (o->i == o->n) return false;
  *out = sin(2 * M_PI * o->freq * (double)o->i / RATE);
  o->i++;
  return true;
}

/* Lo stato condiviso fra il thread principale e quello audio di SDL. Lo stream
 * lo tocca solo la callback; done è atomico perché lo scrive il thread audio e
 * lo legge il thread principale. */
typedef struct {
  Stream *s;
  atomic_bool done;
} Player;

/* SDL la chiama quando gli servono almeno additional_amount byte di campioni
 * float (mono, RATE Hz). */
static void SDLCALL feed(void *userdata, SDL_AudioStream *as,
                         int additional_amount, int total_amount) {
  /* Tappa 6, facoltativo: tira dallo stream i campioni che servono con
   * stream_fill, a blocchi (per esempio 512 alla volta in un array locale),
   * convertili in float e passali a SDL con SDL_PutAudioStreamData(as,
   * campioni, byte). Quando lo stream finisce, atomic_store(&p->done, true).
   * Non bloccarti mai qui dentro: finché la callback non torna, le casse
   * aspettano. */
  (void)total_amount;
  Player *p = userdata;
  Value out[512];
  float out_float[512];
  int total = 0;
  while (total < additional_amount) {
    // got -> campioni
    // 1 campione SDL_AUDIO_F32 = 4 bytes
    size_t got = stream_fill(&(p->s), out, 512);
    if (got == 0) {
      atomic_store(&p->done, true);
      break;
    }
    for (size_t i = 0; i < got; i++) {
      out_float[i] = (float)out[i];
    }
    if (!SDL_PutAudioStreamData(as, out_float, sizeof out_float[0] * got)) {
      fprintf(stderr, "SDL_PutAudioStreamData: %s\n", SDL_GetError());
    }
    total += sizeof out_float[0] * got;
    if (p->s == THE_EMPTY_STREAM) {
      atomic_store(&p->done, true);
      break;
    }
  }
}

int main(void) {
  /* La maggiore: La, Do diesis, Mi. Le sorgenti vivono qui, nello stack del
   * main: più a lungo dello stream. */
  Osc a = {440.00, 0, SECONDS * RATE}, cs = {554.37, 0, SECONDS * RATE},
      e = {659.25, 0, SECONDS * RATE};
  Stream *chord = add_streams(add_streams(source_to_stream(osc_next, &a),
                                          source_to_stream(osc_next, &cs)),
                              source_to_stream(osc_next, &e));
  Player p = {
      scale_stream(chord, 0.2),
      false}; /* tre onde sommate arrivano a 3: il volume le riporta sotto 1 */

  if (!SDL_Init(SDL_INIT_AUDIO)) {
    fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
    return 1;
  }
  SDL_AudioSpec spec = {SDL_AUDIO_F32, 1, RATE};
  SDL_AudioStream *as = SDL_OpenAudioDeviceStream(
      SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, feed, &p);
  if (as == NULL) {
    fprintf(stderr, "SDL_OpenAudioDeviceStream: %s\n", SDL_GetError());
    return 1;
  }
  SDL_ResumeAudioStreamDevice(
      as); /* da qui la callback parte, sul thread audio */
  printf("suono %d secondi di La maggiore...\n", SECONDS);

  while (!atomic_load(&p.done))
    SDL_Delay(10);
  while (SDL_GetAudioStreamQueued(as) > 0)
    SDL_Delay(10); /* lascia suonare quello che è ancora in coda */
  SDL_Delay(100);
  SDL_DestroyAudioStream(as); /* da qui la callback non gira più: lo stream è di
                                 nuovo solo del main */
  SDL_Quit();

  stream_release(p.s);
  printf("fine: %ld campioni per oscillatore, %zu celle vive\n", a.i,
         stream_live_cells());
  return 0;
}
