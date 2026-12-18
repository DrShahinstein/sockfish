#include "search.h"
#include "see.h"
#include "sockfish.h"
#include "evaluation.h"
#include "move_helper.h"
#include "movegen.h"
#include "transposition_table.h"
#include "thread.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>

static int lmr_table[MAX_DEPTH + 1][LMR_TABLE_MOVES];
static void init_lmr_table(void);

static bool try_tt_cutoff(const SF_Context *ctx, int depth, int ply, int alpha, int beta, int *score, Move *best_move);
static bool is_repetition_draw(const SF_Context *ctx, int ply);
static bool fifty_move_draw(SF_Context *ctx, int ply, int *draw_or_mate);
static bool likely_giving_check(Move move, PieceType attacker, const CheckMasks *masks);
static int piece_value(PieceType p);
static bool has_non_pawn_material(const SF_Context *ctx);
static bool position_has_legal_move(SF_Context *ctx);
static bool can_reverse_futility_prune(int depth, int beta, int static_eval, bool is_pv, bool in_check);
static bool can_null_move_prune(const SF_Context *ctx, int depth, int ply, int beta, int static_eval, bool allow_null, bool in_check);
static int get_null_move_reduction(int depth, int static_eval, int beta);
static bool can_late_move_reduce(int depth, int legal_moves, bool is_quiet, bool gives_check, bool in_check);
static int get_lmr_reduction(int depth, int legal_moves, bool is_pv);
static void save_killer_move(SF_Context *ctx, Move move, int ply);
static void adjust_hh_entry(SF_Context *ctx, Move move, int delta);
static void update_history_heuristic(SF_Context *ctx, Move cutoff_move, const Move *failed_quiet_moves, int failed_quiet_count, int depth);
static void send_uci_info(const SF_Context *ctx, int max_score_so_far, int depth);

Move sf_search(SF_Context *ctx) {
  init_lmr_table();
  tt_new_search();
  
  ctx->nodes        = 0;
  ctx->synced_nodes = 0;
  ctx->nmp_min_ply  = 0;
  ctx->start_time   = get_time_ms();

  memset(ctx->killer_moves,      0, sizeof(ctx->killer_moves));
  memset(ctx->history_heuristic, 0, sizeof(ctx->history_heuristic));

  atomic_bool local_stop             = false;
  atomic_bool *previous_stop         = ctx->should_stop;
  _Atomic U64 shared_nodes           = 0;
  _Atomic U64 *previous_shared_nodes = ctx->shared_nodes;

  if (ctx->should_stop == NULL)
    ctx->should_stop = &local_stop;
  ctx->shared_nodes = &shared_nodes;

  MoveList root_moves = sf_generate_moves(ctx);
  if (root_moves.count == 0) {
    ctx->should_stop  = previous_stop;
    ctx->shared_nodes = previous_shared_nodes;
    return MOVE_NONE;
  }

  Move best_move        = root_moves.moves[0];
  SearchHelpers helpers = {0};
  start_helper_threads(&helpers, ctx);

  for (int depth=1; depth <= MAX_DEPTH; ++depth) {
    if (is_depth_limit_exceeded(ctx, depth) || check_stop_conditions(ctx))
      break;

    int score = 0;
    if (!search_root(ctx, &root_moves, depth, &best_move, &score))
      break;

    if (ctx->allow_uci_info)
      send_uci_info(ctx, score, depth);
  }

  stop_helper_threads(&helpers, ctx);
  ctx->nodes        = flush_shared_nodes(ctx);
  ctx->should_stop  = previous_stop;
  ctx->shared_nodes = previous_shared_nodes;

  return best_move;
}

/* Returns false if the search stopped early, leaving *best_move unchanged. */
bool search_root(SF_Context *ctx, const MoveList *root_moves, int depth, Move *best_move, int *best_score) {
  int alpha            = -INF;
  int beta             = +INF;
  int max_score_so_far = -INF;
  Move best_so_far     = *best_move;

  MoveList movelist = *root_moves;
  CheckMasks masks  = generate_check_masks(ctx);

  int scores[MOVELIST_CAPACITY]; // scores[i] <===> movelist.moves[i]
  for (int i=0; i < movelist.count; ++i) {
    scores[i] = score_move(ctx, movelist.moves[i], best_so_far, &masks, ROOT_PLY);
  }

  for (int i=0; i < movelist.count; ++i) {
    bump_highest_scored_move(i, &movelist, scores);

    MoveHistory history;
    make_move(ctx, movelist.moves[i], &history);

    int score = -negamax(ctx, depth - 1, ROOT_PLY + 1, -beta, -alpha, ALLOW_NULL);

    unmake_move(ctx, &history);

    if (should_stop(ctx))
      return false;

    if (score > max_score_so_far) {
      max_score_so_far = score;
      best_so_far      = movelist.moves[i];
    }

    if (score > alpha)
      alpha = score;
  }

  if (allow_tt_store(ctx)) {
    int tt_record_score = score_to_tt(max_score_so_far, ROOT_PLY);
    tt_record(sf_tt_hash_key(ctx), depth, tt_record_score, TT_EXACT, best_so_far);
  }

  *best_move = best_so_far;
  if (best_score)
    *best_score = max_score_so_far;

  return true;
}

int negamax(SF_Context *ctx, int depth, int ply, int alpha, int beta, bool allow_null) {
  ctx->nodes++;

  if (ply >= SF_MAX_PLY)
    return sf_evaluate_position(ctx); // avoid potential stack overflow (shouldn't happen)

  if (check_stop_conditions(ctx))
    return 0;

  if (is_repetition_draw(ctx, ply))
    return 0;

  if (is_insufficient_material(&ctx->bitboard_set))
    return 0;

  int draw_or_mate;
  if (fifty_move_draw(ctx, ply, &draw_or_mate))
    return draw_or_mate;

  if (depth <= 0)
    return quiescence_search(ctx, ply, alpha, beta);

  int original_alpha = alpha;
  int tt_score = 0;
  Move tt_move = MOVE_NONE;

  if (try_tt_cutoff(ctx, depth, ply, alpha, beta, &tt_score, &tt_move))
    return tt_score;

  int static_eval = sf_evaluate_position(ctx);
  bool in_check   = king_in_check(&ctx->bitboard_set, ctx->search_color);
  bool is_pv      = (beta - alpha) > 1;

  if (can_reverse_futility_prune(depth, beta, static_eval, is_pv, in_check))
    return static_eval;

  if (can_null_move_prune(ctx, depth, ply, beta, static_eval, allow_null, in_check)) {
    if (null_move_search(ctx, depth, ply, beta, static_eval))
      return beta;

    if (should_stop(ctx))
      return 0;
  }

  MoveList movelist = generate_pseudo_legal_moves(ctx);
  Move best_so_far  = tt_move;   // the best result we obtained in previous nodes
  Move best_move    = MOVE_NONE; // the best result from this node (will be recorded to TT and potentially become next "best_so_far" if strong enough)
  int legal_moves   = 0;
  int max_score     = -INF;

  CheckMasks masks = generate_check_masks(ctx);

  int scores[MOVELIST_CAPACITY];
  for (int i=0; i < movelist.count; ++i) {
    scores[i] = score_move(ctx, movelist.moves[i], best_so_far, &masks, ply);
  }

  Move quiets[MOVELIST_CAPACITY];
  int quiets_count=0;

  for (int i = 0; i < movelist.count; ++i) {
    bump_highest_scored_move(i, &movelist, scores);

    Move move          = movelist.moves[i];
    PieceType attacker = get_piece_type(&ctx->bitboard_set, move_from(move));
    PieceType victim   = get_piece_type(&ctx->bitboard_set, move_to(move));
    bool is_quiet      = (move_type(move) == MOVE_NORMAL) && (victim == NO_PIECE);
    bool gives_check   = likely_giving_check(move, attacker, &masks);

    MoveHistory history;
    make_move(ctx, movelist.moves[i], &history);

    if (king_in_check(&ctx->bitboard_set, !ctx->search_color)) {
      unmake_move(ctx, &history);
      continue;
    }

    legal_moves++;
 
    int score;

    /* First move: Make a full-window search */
    if (legal_moves == 1) {
      score = -negamax(ctx, depth-1, ply+1, -beta, -alpha, ALLOW_NULL);
    } 

    /* Next moves: Reductional approach */
    else {
      int r = 0;
      if (can_late_move_reduce(depth, legal_moves, is_quiet, gives_check, in_check))
        r = get_lmr_reduction(depth, legal_moves, is_pv);
      
      /* Quick zero-window search at reduced depth */
      score = -negamax(ctx, depth-1-r, ply+1, -alpha-1, -alpha, ALLOW_NULL);

      /* If that search can surpass alpha, then the move is exceptionally good */
      if (score > alpha) {

        /* Run the same zero-window search without depth reduction */
        if (r > 0) {
          score = -negamax(ctx, depth-1, ply+1, -alpha-1, -alpha, ALLOW_NULL);
        }
        
        /* Still can surpass alpha? Stop being stubborn and make a full-window search */
        if (score > alpha && score < beta) {
          score = -negamax(ctx, depth-1, ply+1, -beta, -alpha, ALLOW_NULL);
        }
      }
    }

    unmake_move(ctx, &history);

    if (should_stop(ctx)) return 0;

    if (score > max_score) {
      max_score = score;
      best_move = movelist.moves[i]; // this will go to TT
    }

    if (score > alpha)
      alpha = score;

    if (alpha >= beta) {
      if (is_quiet) {
        if (ply < SF_MAX_PLY) {
          save_killer_move(ctx, move, ply);
        }
        update_history_heuristic(ctx, move, quiets, quiets_count, depth);
      }
      break;
    }

    if (is_quiet && quiets_count < MOVELIST_CAPACITY)
      quiets[quiets_count++] = move;
  }

  if (legal_moves == 0) {
    if (king_in_check(&ctx->bitboard_set, ctx->search_color))
      return -MATE_SCORE + ply;
    return 0;
  }

  TT_Flag flag;

  if (max_score <= original_alpha) {
    flag = TT_ALPHA;
  } else if (max_score >= beta) {
    flag = TT_BETA;
  } else {
    flag = TT_EXACT;
  }

  if (allow_tt_store(ctx)) {
    int tt_record_score = score_to_tt(max_score, ply);
    tt_record(sf_tt_hash_key(ctx), depth, tt_record_score, flag, best_move);
  }

  return max_score;
}

// https://www.chessprogramming.org/Quiescence_Search
int quiescence_search(SF_Context *ctx, int ply, int alpha, int beta) {
  ctx->nodes++;

  if (check_stop_conditions(ctx))
    return 0;

  if (ply >= SF_MAX_PLY)
    return sf_evaluate_position(ctx); // avoid potential stack overflow (shouldn't happen)

  if (is_repetition_draw(ctx, ply))
    return 0;

  if (is_insufficient_material(&ctx->bitboard_set))
    return 0;

  int draw_or_mate;
  if (fifty_move_draw(ctx, ply, &draw_or_mate))
    return draw_or_mate;

  int original_alpha = alpha;
  int tt_score = 0;
  Move tt_move = MOVE_NONE;

  if (try_tt_cutoff(ctx, DEPTH_0, ply, alpha, beta, &tt_score, &tt_move))
    return tt_score;

  bool in_check = king_in_check(&ctx->bitboard_set, ctx->search_color);
  int max_score = -INF; // we'll track the best score to write to TT

  MoveList movelist = in_check ? generate_pseudo_legal_moves(ctx) : generate_noisy_moves(ctx);

  if (!in_check) {
    int stand_pat = sf_evaluate_position(ctx);
    max_score     = stand_pat;

    if (stand_pat >= beta) {
      if (allow_tt_store(ctx))
        tt_record(sf_tt_hash_key(ctx), DEPTH_0, score_to_tt(stand_pat, ply), TT_BETA, MOVE_NONE);
      return stand_pat;
    }

    if (stand_pat > alpha)
      alpha = stand_pat;
  }

  Move best_so_far = tt_move;
  Move best_move   = MOVE_NONE;
  int legal_moves  = 0;

  CheckMasks masks = generate_check_masks(ctx);

  int scores[MOVELIST_CAPACITY];
  for (int i = 0; i < movelist.count; ++i) {
    scores[i] = score_move(ctx, movelist.moves[i], best_so_far, &masks, ply);
  }

  for (int i = 0; i < movelist.count; ++i) {
    bump_highest_scored_move(i, &movelist, scores);
    Move move = movelist.moves[i];

    /* Skip losing captures/promotions in quiescence search (when not escaping check). */
    if (!in_check && !see_at_least(ctx, move, 0))
      continue;

    MoveHistory history;
    make_move(ctx, move, &history);

    if (king_in_check(&ctx->bitboard_set, !ctx->search_color)) {
      unmake_move(ctx, &history);
      continue;
    }

    legal_moves++;

    int score = -quiescence_search(ctx, ply+1, -beta, -alpha);

    unmake_move(ctx, &history);

    if (should_stop(ctx)) return 0;

    if (score > max_score) {
      max_score = score;
      best_move = movelist.moves[i];
    }

    if (score >= beta) {
      if (allow_tt_store(ctx)) {
        int tt_record_score = score_to_tt(score, ply);
        tt_record(sf_tt_hash_key(ctx), DEPTH_0, tt_record_score, TT_BETA, best_move);
      }
      return score;
    }

    if (score > alpha) {
      alpha = score;
    }
  }

  if (legal_moves == 0 && in_check)
    return -MATE_SCORE + ply;

  TT_Flag flag;

  if (max_score <= original_alpha) {
    flag = TT_ALPHA;
  } else {
    flag = TT_EXACT;
  }

  if (allow_tt_store(ctx)) {
    int tt_record_score = score_to_tt(max_score, ply);
    tt_record(sf_tt_hash_key(ctx), DEPTH_0, tt_record_score, flag, best_move);
  }

  return max_score;
}

bool null_move_search(SF_Context *ctx, int depth, int ply, int beta, int static_eval) {
  int reduction = get_null_move_reduction(depth, static_eval, beta);
  
  NullMoveHistory null_history;
  make_null_move(ctx, &null_history);

  /* A null move only needs a zero-window search to prove a beta cutoff. */
  int null_score = -negamax(ctx, depth-1-reduction, ply+1, -beta, -beta+1, false);

  unmake_null_move(ctx, &null_history);

  if (should_stop(ctx) || null_score < beta)
    return false;

  /*
   * At shallow depths the null result is sufficiently cheap and reliable.
   * At deeper nodes, verify the cutoff from the real position with null-move
   * pruning disabled at this node. This protects zugzwang-like positions
   * where passing can look better than every legal move.
   */
  if (depth < 10 || ctx->nmp_min_ply != 0)
    return true;

  int verification_depth   = depth - reduction;
  int previous_nmp_min_ply = ctx->nmp_min_ply;
  int verification_span    = clamp_int((3 * verification_depth) / 4, 1, verification_depth);

  ctx->nmp_min_ply       = ply + verification_span;
  int verification_score = negamax(ctx, verification_depth, ply, beta-1, beta, false);
  ctx->nmp_min_ply       = previous_nmp_min_ply;

  return !should_stop(ctx) && verification_score >= beta;
}

int score_move(const SF_Context *ctx, Move move, Move best_so_far, const CheckMasks *masks, int ply) {
  if (move == best_so_far)
    return INF;

  MoveType type = move_type(move);
  Square from   = move_from(move);
  Square to     = move_to(move);

  const BitboardSet *bbset = &ctx->bitboard_set;
  PieceType attacker = get_piece_type(bbset, from);
  PieceType victim   = get_piece_type(bbset, to);

  bool check        = likely_giving_check(move, attacker, masks);
  bool capture      = victim != NO_PIECE;
  bool good_capture = capture && see_at_least(ctx, move, 0);
  bool good_check   = check && (!capture || good_capture);
  bool promote      = type == MOVE_PROMOTION;
  bool castle       = type == MOVE_CASTLING;
  bool en_passant   = type == MOVE_EN_PASSANT;
  bool quiet        = type == MOVE_NORMAL && victim == NO_PIECE;

  int score = 0;

  if (good_check)
    score += 50000;
  if (capture) {
    int capture_priority = piece_value(victim) * 10 - piece_value(attacker);
    score += (good_capture ? 50000 : -50000) + capture_priority;
  }
  if (promote)
    score += 60000;
  if (en_passant)
    score += 20000;
  if (castle)
    score += 10000;

  bool killer_scored=false;

  if (ply < SF_MAX_PLY) {
    /* primary killer move */
    if (move == ctx->killer_moves[ply][0]) {
      score += 10000;
      killer_scored=true;
    }

    /* secondary killer move */
    else if (move == ctx->killer_moves[ply][1]) {
      score += 9000;
      killer_scored=true;
    }
  }

  /* history heuristic with quiet moves */
  if (quiet && !killer_scored) {
    Turn c = ctx->search_color;
    score += ctx->history_heuristic[c][from][to];
  }

  return score;
}

/* Move the highest scored move to the top of the move list */
void bump_highest_scored_move(int i, MoveList *movelist, int *scores) {
  int best_i = i;
  
  for (int j = i+1; j < movelist->count; ++j)
    if (scores[j] > scores[best_i])
      best_i = j;

  if (best_i == i) return;

  Move tmp_m              = movelist->moves[i];
  movelist->moves[i]      = movelist->moves[best_i];
  movelist->moves[best_i] = tmp_m;
  
  int tmp_s      = scores[i];
  scores[i]      = scores[best_i];
  scores[best_i] = tmp_s;
}

CheckMasks generate_check_masks(const SF_Context *ctx) {
  CheckMasks masks = {0, 0, 0, 0};
  
  Turn us   = ctx->search_color;
  Turn them = !us;
  const BitboardSet *bbset = &ctx->bitboard_set;
  
  if (bbset->kings[them] == 0) return masks; // safety

  Square enemy_king = GET_LSB(bbset->kings[them]);
  U64 occupied = bbset->occupied;

  masks.pawn   = pawn_attacks[them][enemy_king]; 
  masks.knight = knight_attacks[enemy_king];
  masks.bishop = get_bishop_attacks(enemy_king, occupied);
  masks.rook   = get_rook_attacks(enemy_king, occupied);

  return masks;
}

bool check_stop_conditions(SF_Context *ctx) {
  if (should_stop(ctx))
    return true;

  if ((ctx->nodes & 2047) == 0) {
    U64 total_nodes = flush_shared_nodes(ctx);

    if (ctx->nodes_limit > 0 && total_nodes >= ctx->nodes_limit) {
      request_search_stop(ctx);
      return true;
    }

    if (!ctx->infinite && ctx->time_limit > 0) {
      if (get_time_ms() - ctx->start_time >= ctx->time_limit) {
        request_search_stop(ctx);
        return true;
      }
    }
  }

  return false;
}

/*
 * TT Mate Adjustments
 * When writing or reading a mate score into the transposition table,
 * We consider the score's distance (ply) from the root node.
 * This way we get quicker mates.
 */
int score_to_tt(int score, int ply) {
  if (score > MATE_BOUND)  return score + ply;
  if (score < -MATE_BOUND) return score - ply;
  return score;
}
int score_from_tt(int score, int ply) {
  if (score > MATE_BOUND)  return score - ply;
  if (score < -MATE_BOUND) return score + ply;
  return score;
}

/* Helps converting score to UCI format (centipawn | mate-in-x) */
void format_score(int score, char *buf) {
  if (score > MATE_BOUND) {
    int moves_to_mate = (MATE_SCORE - score + 1) / 2;
    sprintf(buf, "mate %d", moves_to_mate);
  } else if (score < -MATE_BOUND) {
    int moves_to_mate = (-MATE_SCORE - score - 1) / 2;
    sprintf(buf, "mate %d", moves_to_mate);
  } else {
    sprintf(buf, "cp %d", score);
  }
}

/* Extracts principal variation (PV) by reading transposition table */
int extract_pv(const SF_Context *ctx, Move *pv_line, int max_len) {
  int count = 0;
  SF_Context temp_ctx = *ctx;
  U64 seen_hashes[MAX_DEPTH];

  if (max_len > MAX_DEPTH)
    max_len = MAX_DEPTH;

  while (count < max_len) {
    bool cycle = false;
    for (int i = 0; i < count; ++i) {
      if (seen_hashes[i] == temp_ctx.hash_key) {
        cycle = true;
        break;
      }
    }
    if (cycle)
      break;

    seen_hashes[count] = temp_ctx.hash_key;

    TT_Data tt_data;
    if (!tt_probe(sf_tt_hash_key(&temp_ctx), &tt_data) || tt_data.best_move == MOVE_NONE)
      break;

    Move tt_move = tt_data.best_move;

    bool valid = false;
    MoveList list = generate_pseudo_legal_moves(&temp_ctx);
    for (int i = 0; i < list.count; ++i) {
      if (list.moves[i] == tt_move && is_move_legal(&temp_ctx, tt_move)) {
        valid = true;
        break;
      }
    }

    if (!valid)
      break;

    pv_line[count++] = tt_move;

    MoveHistory hist;
    make_move(&temp_ctx, tt_move, &hist);
  }

  return count;
}

















static bool try_tt_cutoff(const SF_Context *ctx, int depth, int ply, int alpha, int beta, int *score, Move *best_move) {
  TT_Data data;
  if (!tt_probe(sf_tt_hash_key(ctx), &data))
    return false;

  *best_move = data.best_move;
  if (ctx->halfmove_clock >= RULE50_TT_CUTOFF_THRESHOLD || data.depth < depth)
    return false;

  int decoded_score = score_from_tt(data.score, ply);
  bool cutoff =  data.flag == TT_EXACT                            ||
                (data.flag == TT_ALPHA && decoded_score <= alpha) ||
                (data.flag == TT_BETA  && decoded_score >= beta);

  if (!cutoff)
    return false;

  *score = decoded_score;

  return true;
}

static bool is_repetition_draw(const SF_Context *ctx, int ply) {
  if (ctx->history_count <= 0 || ctx->pos_history[ctx->history_head] != ctx->hash_key || ctx->in_null_search)
    return false;

  int reversible_plies = ctx->halfmove_clock;
  int available_plies  = ctx->history_count - 1;

  if (reversible_plies > available_plies)
    reversible_plies = available_plies;

  int repetitions = 1;
  for (int distance = 2; distance <= reversible_plies; distance += 2) {
    int history_index = ctx->history_head - distance;
    if (history_index < 0)
      history_index += SF_MAX_HIST;

    if (ctx->pos_history[history_index] == ctx->hash_key) {
      if (distance < ply)
        return true;
      if (++repetitions >= 3)
        return true;
    }
  }

  return false;
}

static bool fifty_move_draw(SF_Context *ctx, int ply, int *draw_or_mate) {
  if (ctx->in_null_search || ctx->halfmove_clock < FIFTY_MOVE_RULE_PLY_LIMIT) {
    return false;
  }

  /* Checkmate overrides the fifty-move rule */
  bool in_check = king_in_check(&ctx->bitboard_set, ctx->search_color);
  if (in_check && !position_has_legal_move(ctx))
    *draw_or_mate = -MATE_SCORE + ply;
  else
    *draw_or_mate = 0;

  return true;
}

/* Fast direct-check detection. Intentionally ignores discovered checks for performance. */
static bool likely_giving_check(Move move, PieceType attacker, const CheckMasks *masks) {
  Square to  = move_to(move);
  U64 to_bit = 1ULL << to;

  if (move_type(move) == MOVE_PROMOTION) {
    switch (move_promotion(move)) {
      case PROMOTE_BISHOP: return  (masks->bishop & to_bit) != 0;
      case PROMOTE_KNIGHT: return  (masks->knight & to_bit) != 0;
      case PROMOTE_ROOK:   return  (masks->rook   & to_bit) != 0;
      case PROMOTE_QUEEN:  return ((masks->bishop | masks->rook) & to_bit) != 0;
    }
  }

  switch (attacker) {
    case W_PAWN:   case B_PAWN:   return  (masks->pawn   & to_bit) != 0;
    case W_KNIGHT: case B_KNIGHT: return  (masks->knight & to_bit) != 0;
    case W_BISHOP: case B_BISHOP: return  (masks->bishop & to_bit) != 0;
    case W_ROOK:   case B_ROOK:   return  (masks->rook   & to_bit) != 0;
    case W_QUEEN:  case B_QUEEN:  return ((masks->bishop | masks->rook) & to_bit) != 0;
    default: return false;
  }
}

/* Helps score_move() function */
static int piece_value(PieceType p) {
  switch (p) {
    case W_PAWN:   case B_PAWN:   return 100;
    case W_KNIGHT: case B_KNIGHT: return 320;
    case W_BISHOP: case B_BISHOP: return 330;
    case W_ROOK:   case B_ROOK:   return 500;
    case W_QUEEN:  case B_QUEEN:  return 900;
    case W_KING:   case B_KING:   return 20000;
    default: return -1;
  }
}

static bool has_non_pawn_material(const SF_Context *ctx) {
  Turn us = ctx->search_color;
  const BitboardSet *bbs = &ctx->bitboard_set;
  return (bbs->knights[us] | bbs->bishops[us] | bbs->rooks[us] | bbs->queens[us]) != 0;
}

/* Generates every pseudo-legal move to test whether the side to move has any legal reply. */
static bool position_has_legal_move(SF_Context *ctx) {
  MoveList movelist = generate_pseudo_legal_moves(ctx);
  for (int i = 0; i < movelist.count; ++i) {
    if (is_move_legal(ctx, movelist.moves[i]))
      return true;
  }

  return false;
}

/*
 * Reverse Futility Pruning (RFP) Conditions:
 * 1. Not on a PV node and not currently in check
 * 2. Shallow enough that static eval is a reliable approximation (depth <= RFP_MAX_DEPTH)
 * 3. Beta is not a mate score
 * 4. Static eval still beats beta after subtracting a depth-scaled safety margin
 */
static bool can_reverse_futility_prune(int depth, int beta, int static_eval, bool is_pv, bool in_check) {
  return !is_pv && !in_check &&
         depth <= RFP_MAX_DEPTH &&
         !is_mate_score(beta) &&
         static_eval - RFP_MARGIN * depth >= beta;
}

/*
 * Null Move Pruning (NMP) Conditions:
 * 1. Allowed here (no back-to-back null moves) and outside a verification window
 * 2. Enough remaining depth (depth >= 3) and not currently in check
 * 3. Beta is not a mate score
 * 4. Side to move has non-pawn material (avoids pawn-endgame zugzwang traps)
 * 5. Static eval already meets or exceeds beta
 */
static bool can_null_move_prune(const SF_Context *ctx, int depth, int ply, int beta, int static_eval, bool allow_null, bool in_check) {
  return allow_null && ply >= ctx->nmp_min_ply &&
         depth >= 3 && !in_check &&
         !is_mate_score(beta) &&
         has_non_pawn_material(ctx) && static_eval >= beta;
}

static int get_null_move_reduction(int depth, int static_eval, int beta) {
  int reduction = 2;

  /* Search deeper positions more aggressively. */
  reduction += depth / 6;

  /* A comfortably fail-high static evaluation makes a larger reduction safer. */
  int eval_margin = static_eval - beta;
  reduction += clamp_int(eval_margin / 200, 0, 2);

  return clamp_int(reduction, 2, depth-1);
}

/*
 * Precomputes the Late Move Reduction (LMR) lookup table once using a smooth
 * logarithmic curve: deeper searches and later moves get larger reductions.
 */
static void init_lmr_table(void) {
  static bool initialized = false;
  if (initialized)
    return;

  for (int depth=1; depth <= MAX_DEPTH; ++depth) {
    for (int move=1; move < LMR_TABLE_MOVES; ++move) {
      lmr_table[depth][move] = (int)(LMR_BASE + log((double)depth) * log((double)move) / LMR_DIVISOR);
    }
  }

  initialized = true;
}

/*
 * Late Move Reductions (LMR) Conditions:
 * 1. Depth must be at least LMR_MIN_DEPTH (do not reduce at shallow depths)
 * 2. Must have searched at least LMR_MIN_MOVE - 1 moves already (protect TT move and good captures)
 * 3. The move must be quiet (no captures or promotions)
 * 4. The move must not give a check, and we must not currently be in check
 */
static bool can_late_move_reduce(int depth, int legal_moves, bool is_quiet, bool gives_check, bool in_check) {
  return depth >= LMR_MIN_DEPTH && legal_moves >= LMR_MIN_MOVE &&
         is_quiet && !gives_check && !in_check;
}

/*
 * Computes the LMR ply reduction from the precomputed logarithmic table.
 * PV nodes reduce 1 ply less for accuracy, and reductions are clamped so the
 * reduced search stays at depth >= 1 (never drops straight into qsearch).
 */
static int get_lmr_reduction(int depth, int legal_moves, bool is_pv) {
  int d = clamp_int(depth,       1, MAX_DEPTH);
  int m = clamp_int(legal_moves, 1, LMR_TABLE_MOVES - 1);

  int reduction = lmr_table[d][m];
  if (is_pv)
    reduction--;

  return clamp_int(reduction, 0, depth - 2);
}

static void save_killer_move(SF_Context *ctx, Move move, int ply) {
  bool new_primary_killer = (ctx->killer_moves[ply][0] != move);

  if (new_primary_killer) {
    ctx->killer_moves[ply][1] = ctx->killer_moves[ply][0];
    ctx->killer_moves[ply][0] = move;
  }
}

/*
 * Adjust History Heuristic Entry
 *
 * Updates a move's history score safely.
 * Positive delta rewards the move, negative penalizes it.
 *
 * Uses a "gravity" effect so updates shrink as the score nears HH_LIMIT.
 * - HH_LIMIT: The absolute ceiling/floor for a move's score (+/-).
 * - HH_DELTA_MAX: The biggest bonus or penalty allowed in a single step.
 */
static void adjust_hh_entry(SF_Context *ctx, Move move, int delta) {
  Turn c      = ctx->search_color;
  Square from = move_from(move);
  Square to   = move_to(move);
  int *entry  = &ctx->history_heuristic[c][from][to];

  delta = clamp_int(delta, -HH_DELTA_MAX, HH_DELTA_MAX);

  *entry += delta - (*entry * abs(delta)) / HH_LIMIT;
  *entry = clamp_int(*entry, -HH_LIMIT, HH_LIMIT);
}

/*
 * Called when a quiet move successfully causes a beta-cutoff.
 * Rewards the winning move based on depth (capped at HH_DELTA_MAX),
 * and penalizes all the quiet moves we tried before it that failed.
 */
static void update_history_heuristic(SF_Context *ctx, Move cutoff_move, const Move *failed_quiet_moves, int failed_quiet_count, int depth) {
  int bonus = clamp_int(depth*depth, 0, HH_DELTA_MAX);
  adjust_hh_entry(ctx, cutoff_move, bonus);

  int malus = bonus / 2;
  for (int i=0; i < failed_quiet_count; ++i) {
    adjust_hh_entry(ctx, failed_quiet_moves[i], -malus);
  }
}

static void send_uci_info(const SF_Context *ctx, int max_score_so_far, int depth) {
  U64 current_time = get_time_ms();
  U64 elapsed      = current_time - ctx->start_time;
  if (elapsed == 0) elapsed = 1;

  U64 total_nodes = ctx->nodes;
  if (ctx->shared_nodes) {
    total_nodes = atomic_load_explicit(ctx->shared_nodes, memory_order_relaxed)
                + (ctx->nodes - ctx->synced_nodes);
  }

  U64 nps = (total_nodes * 1000) / elapsed;

  char score_str[32];
  format_score(max_score_so_far, score_str);

  Move pv_line[MAX_DEPTH];
  int pv_length = extract_pv(ctx, pv_line, depth);

  int hashfull = tt_get_hashfull();

  char line[512];
  int offset = snprintf(line, sizeof(line),
      "info depth %d score %s time %llu nodes %llu nps %llu hashfull %d pv",
      depth, score_str,
      (unsigned long long) elapsed,
      (unsigned long long) total_nodes,
      (unsigned long long) nps,
      hashfull
  );

  if (offset < 0)
    return;

  size_t pos = (size_t)offset;
  for (int i = 0; i < pv_length && pos + 7 < sizeof(line); ++i) {
    char move_buf[6];
    move_to_uci_string(pv_line[i], move_buf);
    int written = snprintf(line + pos, sizeof(line) - pos, " %s", move_buf);
    if (written < 0)
      break;
    pos += (size_t)written;
  }

  if (pos + 1 < sizeof(line)) {
    line[pos++] = '\n';
    line[pos]   = '\0';
  } else {
    line[sizeof(line) - 2] = '\n';
    line[sizeof(line) - 1] = '\0';
  }

  fputs(line, stdout);
  fflush(stdout);
}

