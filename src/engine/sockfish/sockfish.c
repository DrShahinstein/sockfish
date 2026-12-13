#include "sockfish.h"
#include "evaluation.h"  // sf_init_evaluation()
#include <string.h>

SF_Context create_sf_ctx(BitboardSet *bitboard_set, Turn search_color, uint8_t castling_rights, Square ep_sq) {
  SF_Context ctx;
  ctx.bitboard_set    = *bitboard_set;
  ctx.search_color    = search_color;
  ctx.castling_rights = castling_rights;
  ctx.enpassant_sq    = ep_sq;
  ctx.should_stop     = NULL;
  ctx.shared_nodes    = NULL;
  ctx.allow_uci_info  = false;
  ctx.nodes           = 0;
  ctx.synced_nodes    = 0;
  ctx.start_time      = 0;
  ctx.time_limit      = 0;
  ctx.depth_limit     = 0;
  ctx.nodes_limit     = 0;
  ctx.infinite        = false;
  ctx.in_null_search  = false;
  ctx.hash_key        = 0;
  ctx.history_count   = 1;
  ctx.history_head    = 0;
  ctx.halfmove_clock  = 0;
  ctx.threads         = 1;
  ctx.nmp_min_ply     = 0;
  ctx.best            = MOVE_NONE;

  memset(ctx.killer_moves,      0, sizeof(ctx.killer_moves));
  memset(ctx.history_heuristic, 0, sizeof(ctx.history_heuristic));

  sf_init_hash_key(&ctx);
  sf_init_evaluation(&ctx);

  ctx.pos_history[ctx.history_head] = ctx.hash_key;

  return ctx;
}
