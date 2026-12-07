/* SICP JS 3.5 — stream in C. I corpi li scrivi tu, una tappa alla volta
 * (README.md). Per ora la memoria non si libera mai: chi possiede le celle è la
 * domanda della tappa 4. */

#include "stream.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#define TODO(tappa)                                                            \
  do {                                                                         \
    fprintf(stderr, "TODO tappa %d: %s da implementare\n", tappa, __func__);   \
    abort();                                                                   \
  } while (0)

static size_t live_cells = 0;

static Arena *arena_active = NULL;

static void *xmalloc(size_t size) {
  if (arena_active == NULL) {
    void *ptr = malloc(size);
    if (ptr == NULL) {
      fprintf(stderr, "Out of memory allocation %zu bytes\n", size);
      exit(1);
    }
    return ptr;
  } else {
    return arena_alloc(arena_active, size);
  }
}

static void *cell_malloc(size_t size) {
  void *ptr = xmalloc(size);
  if (arena_active == NULL) live_cells++;
  return ptr;
}

/* -------------------------------------------------------------------------
 * Tappa 1 — una cella con la coda ritardata
 * ------------------------------------------------------------------------- */

Stream *cons_stream(Value head, TailFn tail_fn, void *env) {
  Stream *s = cell_malloc(sizeof(Stream));
  s->head = head;
  s->tail_fn = tail_fn;
  s->env = env;
  s->result = THE_EMPTY_STREAM;
  s->refcount = 1;
  s->env_rel_fn = NULL;
  s->arena = arena_active;
  return s;
}

Value stream_head(Stream *s) {
  if (s == THE_EMPTY_STREAM) {
    fprintf(stderr, "stream is empty\n");
    abort();
  }
  return s->head;
}

Stream *stream_tail(Stream *s) {
  if (s == THE_EMPTY_STREAM) {
    fprintf(stderr, "stream is empty\n");
    abort();
  }
  if (s->tail_fn == NULL) { // coda calcolata
    return s->result;
  }
  Arena *prev = stream_set_arena(s->arena);
  Stream *result = s->tail_fn(s->env);
  stream_set_arena(prev);
  s->result = result;
  if (s->arena == NULL && s->env_rel_fn != NULL) {
    s->env_rel_fn(s->env);
    s->env = NULL;
  }
  s->tail_fn = NULL;
  return result;
}

Value stream_ref(Stream *s, size_t n) {
  while (n--) {
    s = stream_tail(s);
  }
  return stream_head(s);
}

size_t take(Stream *s, size_t n, Value *out) {
  size_t i = 0;
  for (; i < n; i++) {
    if (s == THE_EMPTY_STREAM) break;
    out[i] = stream_head(s);
    if (i < n - 1) {
      s = stream_tail(s);
    }
  }
  return i;
}

struct EnvIntFrom {
  Value next;
};

static Stream *integers_tail(void *env) {
  Value *v = (Value *)env;
  return integers_from(*v);
}

Stream *integers_from(Value n) {
  Value *next = xmalloc(sizeof(Value));
  *next = n + 1;
  return cons_stream_owning(n, integers_tail, next, free);
}

struct Env {
  Value low;
  Value high;
};

static Stream *enum_tail(void *env) {
  struct Env *e = (struct Env *)env;
  return stream_enumerate_interval(e->low, e->high);
}

Stream *stream_enumerate_interval(Value low, Value high) {
  if (low > high) return THE_EMPTY_STREAM;
  struct Env *env = xmalloc(sizeof(struct Env));
  env->low = low + 1;
  env->high = high;
  return cons_stream_owning(low, enum_tail, env, free);
}

struct EnvArr {
  const Value *next;
  const Value *end;
};
static Stream *iter(const Value *xs, const Value *end);

static Stream *array_tail(void *env) {
  struct EnvArr *e = (struct EnvArr *)env;
  return iter(e->next, e->end);
}

static Stream *iter(const Value *xs, const Value *end) {
  if (xs >= end) return THE_EMPTY_STREAM;
  struct EnvArr *e = xmalloc(sizeof(struct EnvArr));
  Value v = xs[0];
  e->next = xs + 1;
  e->end = end;
  return cons_stream_owning(v, array_tail, e, free);
}

Stream *array_to_stream(const Value *xs, size_t n) {
  const Value *end = xs + n;
  return iter(xs, end);
}

/* -------------------------------------------------------------------------
 * Tappa 3 — map, filter, operazioni
 * ------------------------------------------------------------------------- */

struct EnvMap {
  MapFn f;
  void *ctx;
  Stream *s;
};

static void env_map_rel(void *env) {
  struct EnvMap *e = (struct EnvMap *)env;
  stream_release(e->s);
  free(e);
}

static Stream *stream_map_tail(void *env) {
  struct EnvMap *e = (struct EnvMap *)env;
  return stream_map(e->f, e->ctx, stream_retain(stream_tail(e->s)));
}

Stream *stream_map(MapFn f, void *ctx, Stream *s) {
  if (s == THE_EMPTY_STREAM) return THE_EMPTY_STREAM;
  struct EnvMap *env = xmalloc(sizeof(struct EnvMap));
  env->f = f;
  env->ctx = ctx;
  env->s = s;
  return cons_stream_owning(f(stream_head(s), ctx), stream_map_tail, env,
                            env_map_rel);
}

struct EnvMap2 {
  MapFn2 f;
  void *ctx;
  Stream *a;
  Stream *b;
};

static void env_map2_rel(void *env) {
  struct EnvMap2 *e = (struct EnvMap2 *)env;
  stream_release(e->a);
  stream_release(e->b);
  free(e);
}

static Stream *stream_map_tail2(void *env) {
  struct EnvMap2 *e = (struct EnvMap2 *)env;
  return stream_map2(e->f, e->ctx, stream_retain(stream_tail(e->a)),
                     stream_retain(stream_tail(e->b)));
}

Stream *stream_map2(MapFn2 f, void *ctx, Stream *a, Stream *b) {
  if (a == THE_EMPTY_STREAM || b == THE_EMPTY_STREAM) {
    stream_release(a);
    stream_release(b);
    return THE_EMPTY_STREAM;
  }
  struct EnvMap2 *env = xmalloc(sizeof(struct EnvMap2));
  env->f = f;
  env->ctx = ctx;
  env->a = a;
  env->b = b;
  return cons_stream_owning(f(stream_head(a), stream_head(b), ctx),
                            stream_map_tail2, env, env_map2_rel);
}

struct EnvFilter {
  Pred pred;
  void *ctx;
  Stream *s;
};

static void env_fil_rel(void *env) {
  struct EnvFilter *e = (struct EnvFilter *)env;
  stream_release(e->s);
  free(e);
}

static Stream *stream_filter_tail(void *env) {
  struct EnvFilter *e = (struct EnvFilter *)env;
  return stream_filter(e->pred, e->ctx, stream_retain(stream_tail(e->s)));
}

Stream *stream_filter(Pred pred, void *ctx, Stream *s) {
  while (!(s == THE_EMPTY_STREAM || pred(stream_head(s), ctx))) {
    s = stream_advance(s);
  }
  if (s == THE_EMPTY_STREAM) return THE_EMPTY_STREAM;

  struct EnvFilter *env = xmalloc(sizeof(struct EnvFilter));
  env->pred = pred;
  env->ctx = ctx;
  env->s = s;
  return cons_stream_owning(stream_head(s), stream_filter_tail, env,
                            env_fil_rel);
}

static Value add(Value x, Value y, void *ctx) {
  (void)ctx;
  return x + y;
}

Stream *add_streams(Stream *a, Stream *b) {
  return stream_map2(add, NULL, a, b);
}

static Value mul(Value x, Value y, void *ctx) {
  (void)ctx;
  return x * y;
}

Stream *mul_streams(Stream *a, Stream *b) {
  return stream_map2(mul, NULL, a, b);
}

struct EnvScale {
  Value fact;
  Stream *s;
};

// static Value scale(Value x, void *ctx) {
//   struct EnvScale* e = (struct EnvScale *)ctx;
//   return x * e->fact;
// }

static void env_scale_rel(void *env) {
  struct EnvScale *e = (struct EnvScale *)env;
  stream_release(e->s);
  free(e);
}

static Stream *stream_scale_tail(void *env) {
  struct EnvScale *e = (struct EnvScale *)env;
  return scale_stream(stream_retain(stream_tail(e->s)), e->fact);
}

Stream *scale_stream(Stream *s, Value factor) {
  if (s == THE_EMPTY_STREAM) return THE_EMPTY_STREAM;
  struct EnvScale *env = xmalloc(sizeof(struct EnvScale));
  env->fact = factor;
  env->s = s;
  return cons_stream_owning(stream_head(s) * factor, stream_scale_tail, env,
                            env_scale_rel);
}

/* -------------------------------------------------------------------------
 * Tappa 4 — chi possiede le celle (convenzione in stream.h)
 * stream_retain e stream_release per ora non fanno niente, così i test delle
 * tappe 1-3, che già li chiamano, continuano a passare.
 * ------------------------------------------------------------------------- */

Stream *cons_stream_owning(Value head, TailFn tail_fn, void *env,
                           EnvRelease release_env) {
  Stream *s = cell_malloc(sizeof(Stream));
  s->head = head;
  s->tail_fn = tail_fn;
  s->env = env;
  s->result = THE_EMPTY_STREAM;
  s->refcount = 1;
  s->env_rel_fn = release_env;
  s->arena = arena_active;
  return s;
}

Stream *stream_retain(Stream *s) {
  if (s == THE_EMPTY_STREAM || s->arena != NULL) return s;
  assert(s->refcount > 0);
  s->refcount++;
  return s;
}

// static void freeCell(Stream *s) {
//   if (s->tail_fn == NULL) { // coda calcolata
//     stream_release(s->result);
//   } else { // coda non calcolata
//     if (s->env_rel_fn != NULL) s->env_rel_fn(s->env);
//   }
//   free(s);
//   live_cells--;
// }

// void stream_release(Stream *s) {
//   if (s == THE_EMPTY_STREAM) return;
//   assert(s->refcount > 0);
//   s->refcount--;
//   if (s->refcount == 0) freeCell(s);
// }
void stream_release(Stream *s) {
  while (s != THE_EMPTY_STREAM && s->arena == NULL) {
    s->refcount--;
    if (s->refcount > 0) { // cella ancora viva
      break;
    }
    // cella morta
    if (s->tail_fn != NULL) { // coda non calcolata
      if (s->env_rel_fn != NULL) s->env_rel_fn(s->env);
      free(s);
      live_cells--;
      break;
    } else { // coda calcolata
      Stream *t = s->result;
      free(s);
      live_cells--;
      s = t;
    }
  }
}

Stream *stream_advance(Stream *s) {
  Stream *t = stream_retain(stream_tail(s));
  stream_release(s);
  return t;
}

size_t stream_live_cells(void) {
  return live_cells;
}

/* -------------------------------------------------------------------------
 * Tappa 5 — cicli: refcount o arena (convenzione in stream.h)
 * Oltre a stream_set_arena cambiano le funzioni che allocano celle e ambienti,
 * stream_tail, stream_retain e stream_release.
 * ------------------------------------------------------------------------- */

Arena *stream_set_arena(Arena *a) {
  Arena *prev = arena_active;
  arena_active = a;
  return prev;
}

/* -------------------------------------------------------------------------
 * Tappa 6 — il ponte verso il player (convenzione in stream.h)
 * ------------------------------------------------------------------------- */

/** Il ponte inverso: uno stream (memoizzato) che chiede a `g` ogni valore una
 * volta sola. */
struct EnvSourceStream {
  void *src;
  Source next;
};

static Stream *source_stream_tail(void *env) {
  struct EnvSourceStream *e = (struct EnvSourceStream *)env;
  return source_to_stream(e->next, e->src);
}

Stream *source_to_stream(Source next, void *src) {
  Value out = 0;
  bool res = next(src, &out);
  if (res == false) return THE_EMPTY_STREAM;
  struct EnvSourceStream *env = xmalloc(sizeof(struct EnvSourceStream));
  env->src = src;
  env->next = next;
  return cons_stream_owning(out, source_stream_tail, env, free);
}

static Value average(Value a, Value b, void *ctx) {
  (void)ctx;
  return (a + b) / 2;
}

Stream *smooth(Stream *s) {
  if (s == THE_EMPTY_STREAM) return THE_EMPTY_STREAM;
  return stream_map2(average, NULL, s, stream_retain(stream_tail(s)));
}
static Value sign(Value current, Value previous, void *ctx) {
  (void)ctx;
  return sign_change_detector(current, previous);
}

Value sign_change_detector(Value current, Value previous) {
  if (previous < 0 && current >= 0)
    return 1;
  else if (previous >= 0 && current < 0)
    return -1;
  else
    return 0;
}

struct ZeroEnv {
  Stream *s;
};

static void env_zero_rel(void *env) {
  struct ZeroEnv *e = (struct ZeroEnv *)env;
  stream_release(e->s);
  free(e);
}


static Stream *zero_crossings_tail(void *env) {
  struct ZeroEnv *e = (struct ZeroEnv *)env;
  return stream_retain(e->s);
}

Stream *zero_crossings(Stream *s) {
  if (s == THE_EMPTY_STREAM) return THE_EMPTY_STREAM;

  struct ZeroEnv *env = xmalloc(sizeof(struct ZeroEnv));
  env->s = stream_retain(s);
  return stream_map2(
      sign, NULL, s,
      cons_stream_owning(0, zero_crossings_tail, env, env_zero_rel));
}

size_t stream_fill(Stream **s, Value *out, size_t n) {
  size_t i = 0;
  for (; i < n; i++) {
    if (*s == THE_EMPTY_STREAM) break;
    out[i] = stream_head(*s);
    *s = stream_advance(*s);
  }
  return i;
}
