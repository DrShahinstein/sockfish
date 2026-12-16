#include "thread.h"
#include "config.h"
#include "movegen.h"
#include "search.h"
#include <stdlib.h>

static void *helper_search_thread(void *arg);

void start_helper_threads(SearchHelpers *helpers, const SF_Context *ctx) {
  helpers->threads = NULL;
  helpers->data    = NULL;
  helpers->count   = 0;

  int num_threads = clamp_int(ctx->threads, SF_THREADS_MIN, SF_THREADS_MAX);
  int capacity    = num_threads - 1;
  if (capacity <= 0)
    return;

  helpers->threads = (pthread_t *)malloc((size_t)capacity * sizeof(pthread_t));
  helpers->data    = (HelperThreadData *)malloc((size_t)capacity * sizeof(HelperThreadData));

  if (!helpers->threads || !helpers->data) {
    free(helpers->threads);
    free(helpers->data);
    helpers->threads = NULL;
    helpers->data    = NULL;
    return;
  }

  for (int i=0; i < capacity; ++i) {
    helpers->data[i].ctx       = *ctx;
    helpers->data[i].thread_id = i + 1;

    if (pthread_create(&helpers->threads[i], NULL, helper_search_thread, &helpers->data[i]) != 0)
      break;

    helpers->count++;
  }
}

void stop_helper_threads(SearchHelpers *helpers, const SF_Context *ctx) {
  if (helpers->count > 0) {
    request_search_stop(ctx);

    for (int i=0; i < helpers->count; ++i) {
      pthread_join(helpers->threads[i], NULL);
    }
  }

  free(helpers->threads);
  free(helpers->data);
  helpers->threads = NULL;
  helpers->data    = NULL;
  helpers->count   = 0;
}

static void *helper_search_thread(void *arg) {
  HelperThreadData *data = (HelperThreadData *)arg;
  SF_Context ctx         = data->ctx;

  ctx.nodes        = 0;
  ctx.synced_nodes = 0;
  ctx.start_time   = get_time_ms();

  MoveList root_moves = sf_generate_moves(&ctx);
  if (root_moves.count == 0)
    return NULL;

  Move best_move   = root_moves.moves[0];
  int depth_offset = data->thread_id % 2; // Lazy SMP asymmetry

  for (int depth=1; depth <= MAX_DEPTH; ++depth) {
    int search_depth = depth + depth_offset;
    if (search_depth > MAX_DEPTH)
      search_depth = MAX_DEPTH;

    if (is_depth_limit_exceeded(&ctx, search_depth) || check_stop_conditions(&ctx))
      break;

    if (!search_root(&ctx, &root_moves, search_depth, &best_move, NULL))
      break;
  }

  flush_shared_nodes(&ctx);
  
  return NULL;
}
