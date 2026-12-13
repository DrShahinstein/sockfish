#include "thread.h"
#include "movegen.h"
#include "move_helper.h"
#include "evaluation.h"
#include "transposition_table.h"
#include "search.h"

void *helper_search_thread(void *arg) {
  HelperThreadData *data = (HelperThreadData*)arg;
  SF_Context ctx         = data->ctx;
  int thread_id          = data->thread_id;

  ctx.nodes        = 0;
  ctx.synced_nodes = 0;
  ctx.start_time   = get_time_ms();

  int depth_offset = thread_id % 2; // Lazy SMP asymmetry

  MoveList root_moves = sf_generate_moves(&ctx);
  if (root_moves.count == 0)
    return NULL;

  Move best_move = root_moves.moves[0];

  for (int depth=1; depth <= MAX_DEPTH; ++depth) {
    int search_depth = depth + depth_offset;
    if (search_depth > MAX_DEPTH) search_depth = MAX_DEPTH;

    if (is_depth_limit_exceeded(&ctx, search_depth)) break;
    if (check_stop_conditions(&ctx))                 break;

    int alpha            = -INF;
    int beta             = +INF;
    int max_score_so_far = -INF;
    Move best_so_far     = best_move;

    MoveList movelist = root_moves;

    CheckMasks masks = generate_check_masks(&ctx);

    int scores[MOVELIST_CAPACITY];
    for (int i = 0; i < movelist.count; ++i) {
      scores[i] = score_move(&ctx, movelist.moves[i], best_so_far, &masks, ROOT_PLY);
    }

    for (int i = 0; i < movelist.count; ++i) {
      bump_highest_scored_move(i, &movelist, scores);

      MoveHistory history;
      make_move(&ctx, movelist.moves[i], &history);

      int score = -negamax(&ctx, search_depth-1, ROOT_PLY+1, -beta, -alpha, ALLOW_NULL);

      unmake_move(&ctx, &history);

      if (should_stop(&ctx)) break;

      if (score > max_score_so_far) {
        max_score_so_far = score;
        best_so_far      = movelist.moves[i];
      }

      if (score > alpha) {
        alpha = score;
      }
    }

    if (should_stop(&ctx)) break;

    if (allow_tt_store(&ctx)) {
      int tt_record_score = score_to_tt(max_score_so_far, ROOT_PLY);
      tt_record(sf_tt_hash_key(&ctx), search_depth, tt_record_score, TT_EXACT, best_so_far);
    }

    best_move = best_so_far;
  }

  if (ctx.shared_nodes && ctx.nodes > ctx.synced_nodes) {
    atomic_fetch_add_explicit(ctx.shared_nodes, ctx.nodes - ctx.synced_nodes, memory_order_relaxed);
    ctx.synced_nodes = ctx.nodes;
  }

  return NULL;
}
