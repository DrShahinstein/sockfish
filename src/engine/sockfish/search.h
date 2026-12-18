#pragma once

#include "sockfish.h"
#include "movegen.h"

/*
 * Search Glossary:
 * - TT  (Transposition Table):      Caches previously searched positions by Zobrist hash.
 * - PV  (Principal Variation):      Best line of play found so far, searched with a full [alpha, beta] window.
 * - HH  (History Heuristic):        Scores quiet moves that historically caused beta cutoffs.
 * - RFP (Reverse Futility Pruning): Prunes shallow nodes whose static eval already beats beta by a wide margin.
 * - NMP (Null Move Pruning):        Tests passing the turn; if even a free move for the opponent fails high, prune.
 * - LMR (Late Move Reductions):     Searches late quiet moves at reduced depth, re-searching if they surprise.
 * - SEE (Static Exchange Eval):     Simulates recaptures on a single square to spot winning vs losing captures.
 */

#define INF 9999999
#define MATE_SCORE 9000000
#define MATE_BOUND 8000000
#define MAX_DEPTH 40
#define RULE50_TT_CUTOFF_THRESHOLD 90
#define LMR_TABLE_MOVES 64

static const int ROOT_PLY=0;
static const int ALLOW_NULL=true;
static const int DEPTH_0=0;
static const int HH_LIMIT=8192;
static const int HH_DELTA_MAX=MAX_DEPTH*MAX_DEPTH;
static const int RFP_MAX_DEPTH=5;
static const int RFP_MARGIN=85;
static const int LMR_MIN_DEPTH=3;
static const int LMR_MIN_MOVE=4;
static const double LMR_BASE=0.75;
static const double LMR_DIVISOR=2.25;

typedef struct {
  U64 pawn;
  U64 knight;
  U64 bishop;
  U64 rook;
} CheckMasks;

Move sf_search(SF_Context *ctx);
bool search_root(SF_Context *ctx, const MoveList *root_moves, int depth, Move *best_move, int *best_score);
int negamax(SF_Context *ctx, int depth, int ply, int alpha, int beta, bool allow_null);
int quiescence_search(SF_Context *ctx, int ply, int alpha, int beta);
bool null_move_search(SF_Context *ctx, int depth, int ply, int beta, int static_eval);
int score_move(const SF_Context *ctx, Move move, Move best_so_far, const CheckMasks *masks, int ply);

bool check_stop_conditions(SF_Context *ctx);
void bump_highest_scored_move(int i, MoveList *movelist, int *scores);
CheckMasks generate_check_masks(const SF_Context *ctx);
int extract_pv(const SF_Context *ctx, Move *pv_line, int max_len);
int score_to_tt(int score, int ply);
int score_from_tt(int score, int ply);
void format_score(int score, char *buf);

static inline int clamp_int(int value, int min, int max) {
  if (value < min) return min;
  if (value > max) return max;
  return value;
}

static inline bool is_mate_score(int score) {
  return score >= MATE_BOUND || score <= -MATE_BOUND;
}

static inline bool allow_tt_store(const SF_Context *ctx) {
  return ctx->halfmove_clock < RULE50_TT_CUTOFF_THRESHOLD;
}

static inline U64 flush_shared_nodes(SF_Context *ctx) {
  if (!ctx->shared_nodes)
    return ctx->nodes;

  U64 delta = ctx->nodes - ctx->synced_nodes;
  if (delta > 0) {
    ctx->synced_nodes = ctx->nodes;
    return atomic_fetch_add_explicit(ctx->shared_nodes, delta, memory_order_relaxed) + delta;
  }

  return atomic_load_explicit(ctx->shared_nodes, memory_order_relaxed);
}

