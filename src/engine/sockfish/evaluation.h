#pragma once

#include "sockfish.h"

#define calc_color_offset(t) ((t) == WHITE ? 1 : -1)
#define flip(s) ((s) ^ 56)

#define MG 0
#define EG 1

#define PHASE_PAWN   0
#define PHASE_KNIGHT 1
#define PHASE_BISHOP 1
#define PHASE_ROOK   2
#define PHASE_QUEEN  4
#define TOTAL_PHASE 24

#define PENALTY_SEMI_OPEN_FILE 15
#define PENALTY_OPEN_FILE 30
#define PENALTY_DOUBLED_PAWN  10
#define PENALTY_ISOLATED_PAWN 15

#define BONUS_BISHOP_PAIR_MG    30
#define BONUS_BISHOP_PAIR_EG    50
#define BONUS_ROOK_SEMI_OPEN_MG 10
#define BONUS_ROOK_SEMI_OPEN_EG 10
#define BONUS_ROOK_OPEN_MG      20
#define BONUS_ROOK_OPEN_EG      20
#define BONUS_ROOK_ON_7TH_MG    25
#define BONUS_ROOK_ON_7TH_EG    35

typedef enum {
  PST_PAWN,
  PST_KNIGHT,
  PST_BISHOP,
  PST_ROOK,
  PST_QUEEN,
  PST_KING,
} PestoIdx;

extern const int MG_MATERIAL[6];
extern const int EG_MATERIAL[6];
extern const int PESTO_TABLE[6][2][64];
extern U64 passed_pawn_masks[2][64];

void sf_init_eval_masks(void);
void sf_init_evaluation(SF_Context *ctx);
int sf_evaluate_position(const SF_Context *ctx);
int evaluate_king_safety(const BitboardSet *bbs, Turn color);
void evaluate_pawns(const BitboardSet *bbs, Turn color, int *mg_bonus, int *eg_bonus);
bool is_insufficient_material(const BitboardSet *bbs);
