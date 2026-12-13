#include "evaluation.h"
#include "bitboard.h"
#include "movegen.h"


static const U64 FILE_MASKS[8] = {
  0x0101010101010101ULL, // A-File
  0x0202020202020202ULL, // B-File
  0x0404040404040404ULL, // C-File
  0x0808080808080808ULL, // D-File
  0x1010101010101010ULL, // E-File
  0x2020202020202020ULL, // F-File
  0x4040404040404040ULL, // G-File
  0x8080808080808080ULL  // H-File
};

static const U64 DARK_SQUARES  = 0xAA55AA55AA55AA55ULL;
static const U64 LIGHT_SQUARES = 0x55AA55AA55AA55AAULL;

const int MG_MATERIAL[6] = {82, 337, 365, 477, 1025, 0};
const int EG_MATERIAL[6] = {94, 281, 297, 512,  936, 0};

static const int PASSED_PAWN_BONUS_MG[8] = {0, 0, 10, 30,  50,  75, 100, 0};
static const int PASSED_PAWN_BONUS_EG[8] = {0, 0, 20, 50,  80, 120, 170, 0};

/*
 * PeSTO's Piece-Square Tables (Material + Positional)
 * [0] = Middle Game (MG), [1] = End Game (EG)
 * https://www.chessprogramming.org/PeSTO%27s_Evaluation_Function
 */
const int PESTO_TABLE[6][2][64] = {
/* ---------------- PAWN ---------------- */
{
  /* MG */
  {
      0,   0,   0,   0,   0,   0,  0,   0,
     98, 134,  61,  95,  68, 126, 34, -11,
     -6,   7,  26,  31,  65,  56, 25, -20,
    -14,  13,   6,  21,  23,  12, 17, -23,
    -27,  -2,  -5,  12,  17,   6, 10, -25,
    -26,  -4,  -4, -10,   3,   3, 33, -12,
    -35,  -1, -20, -23, -15,  24, 38, -22,
      0,   0,   0,   0,   0,   0,  0,   0,
  },

  /* EG */
  {
      0,   0,   0,   0,   0,   0,   0,   0,
    178, 173, 158, 134, 147, 132, 165, 187,
     94, 100,  85,  67,  56,  53,  82,  84,
     32,  24,  13,   5,  -2,   4,  17,  17,
     13,   9,  -3,  -7,  -7,  -8,   3,  -1,
      4,   7,  -6,   1,   0,  -5,  -1,  -8,
     13,   8,   8,  10,  13,   0,   2,  -7,
      0,   0,   0,   0,   0,   0,   0,   0,
  },
},

/* ---------------- KNIGHT ---------------- */
{
  /* MG */
  {
    -167, -89, -34, -49,  61, -97, -15, -107,
     -73, -41,  72,  36,  23,  62,   7,  -17,
     -47,  60,  37,  65,  84, 129,  73,   44,
      -9,  17,  19,  53,  37,  69,  18,   22,
     -13,   4,  16,  13,  28,  19,  21,   -8,
     -23,  -9,  12,  10,  19,  17,  25,  -16,
     -29, -53, -12,  -3,  -1,  18, -14,  -19,
    -105, -21, -58, -33, -17, -28, -19,  -23,
  },

  /* EG */
  {
    -58, -38, -13, -28, -31, -27, -63, -99,
    -25,  -8, -25,  -2,  -9, -25, -24, -52,
    -24, -20,  10,   9,  -1,  -9, -19, -41,
    -17,   3,  22,  22,  22,  11,   8, -18,
    -18,  -6,  16,  25,  16,  17,   4, -18,
    -23,  -3,  -1,  15,  10,  -3, -20, -22,
    -42, -20, -10,  -5,  -2, -20, -23, -44,
    -29, -51, -23, -15, -22, -18, -50, -64,
  },
},

/* ---------------- BISHOP ---------------- */
{
  /* MG */
  {
    -29,   4, -82, -37, -25, -42,   7,  -8,
    -26,  16, -18, -13,  30,  59,  18, -47,
    -16,  37,  43,  40,  35,  50,  37,  -2,
     -4,   5,  19,  50,  37,  37,   7,  -2,
     -6,  13,  13,  26,  34,  12,  10,   4,
      0,  15,  15,  15,  14,  27,  18,  10,
      4,  15,  16,   0,   7,  21,  33,   1,
    -33,  -3, -14, -21, -13, -12, -39, -21,
  },

  /* EG */
  {
    -14, -21, -11,  -8, -7,  -9, -17, -24,
     -8,  -4,   7, -12, -3, -13,  -4, -14,
      2,  -8,   0,  -1, -2,   6,   0,   4,
     -3,   9,  12,   9, 14,  10,   3,   2,
     -6,   3,  13,  19,  7,  10,  -3,  -9,
    -12,  -3,   8,  10, 13,   3,  -7, -15,
    -14, -18,  -7,  -1,  4,  -9, -15, -27,
    -23,  -9, -23,  -5, -9, -16,  -5, -17,
  },
},

/* ---------------- ROOK ---------------- */
{
  /* MG */
  {
     32,  42,  32,  51, 63,  9,  31,  43,
     27,  32,  58,  62, 80, 67,  26,  44,
     -5,  19,  26,  36, 17, 45,  61,  16,
    -24, -11,   7,  26, 24, 35,  -8, -20,
    -36, -26, -12,  -1,  9, -7,   6, -23,
    -45, -25, -16, -17,  3,  0,  -5, -33,
    -44, -16, -20,  -9, -1, 11,  -6, -71,
    -19, -13,   1,  17, 16,  7, -37, -26,
  },

  /* EG */
  {
    13, 10, 18, 15, 12,  12,   8,   5,
    11, 13, 13, 11, -3,   3,   8,   3,
     7,  7,  7,  5,  4,  -3,  -5,  -3,
     4,  3, 13,  1,  2,   1,  -1,   2,
     3,  5,  8,  4, -5,  -6,  -8, -11,
    -4,  0, -5, -1, -7, -12,  -8, -16,
    -6, -6,  0,  2, -9,  -9, -11,  -3,
    -9,  2,  3, -1, -5, -13,   4, -20,
  },
},

/* ---------------- QUEEN ---------------- */
{
  /* MG */
  {
    -28,   0,  29,  12,  59,  44,  43,  45,
    -24, -39,  -5,   1, -16,  57,  28,  54,
    -13, -17,   7,   8,  29,  56,  47,  57,
    -27, -27, -16, -16,  -1,  17,  -2,   1,
     -9, -26,  -9, -10,  -2,  -4,   3,  -3,
    -14,   2, -11,  -2,  -5,   2,  14,   5,
    -35,  -8,  11,   2,   8,  15,  -3,   1,
     -1, -18,  -9,  10, -15, -25, -31, -50,
  },

  /* EG */
  {
     -9,  22,  22,  27,  27,  19,  10,  20,
    -17,  20,  32,  41,  58,  25,  30,   0,
    -20,   6,   9,  49,  47,  35,  19,   9,
      3,  22,  24,  45,  57,  40,  57,  36,
    -18,  28,  19,  47,  31,  34,  39,  23,
    -16, -27,  15,   6,   9,  17,  10,   5,
    -22, -23, -30, -16, -16, -23, -36, -32,
    -33, -28, -22, -43,  -5, -32, -20, -41,
  },
},

/* ---------------- KING ---------------- */
{
  /* MG */
  {
    -65,  23,  16, -15, -56, -34,   2,  13,
     29,  -1, -20,  -7,  -8,  -4, -38, -29,
     -9,  24,   2, -16, -20,   6,  22, -22,
    -17, -20, -12, -27, -30, -25, -14, -36,
    -49,  -1, -27, -39, -46, -44, -33, -51,
    -14, -14, -22, -46, -44, -30, -15, -27,
      1,   7,  -8, -64, -43, -16,   9,   8,
    -15,  36,  12, -54,   8, -28,  24,  14,
  },

  /* EG */
  {
    -74, -35, -18, -18, -11,  15,   4, -17,
    -12,  17,  14,  17,  17,  38,  23,  11,
     10,  17,  23,  15,  20,  45,  44,  13,
     -8,  22,  24,  27,  26,  33,  26,   3,
    -18,  -4,  21,  24,  27,  23,   9, -11,
    -19,  -3,  11,  21,  23,  16,   7,  -9,
    -27, -11,   4,  13,  14,   4,  -5, -17,
    -53, -34, -21, -11, -28, -14, -24, -43
  },
}

};

U64 passed_pawn_masks[2][64];


/* Extracted Functions: Called once and used for clarity */
static void king_safety(const SF_Context *ctx, int *mg_white, int *mg_black);
static void pawn_structure(const SF_Context *ctx, int *mg_white, int *mg_black, int *eg_white, int *eg_black);
static void bishop_pair(const SF_Context *ctx, int *mg_white, int *mg_black, int *eg_white, int *eg_black);
static void rooks(const SF_Context *ctx, int *mg_white, int *mg_black, int *eg_white, int *eg_black);


void sf_init_eval_masks(void) {
  for (int sq = 0; sq < 64; ++sq) {
    int r = sq / 8;
    int c = sq % 8;

    U64 w_mask = 0;
    for (int i = r+1; i < 8; ++i) {
      w_mask |= (1ULL << (i * 8 + c));
      if (c > 0) w_mask |= (1ULL << (i * 8 + c - 1));
      if (c < 7) w_mask |= (1ULL << (i * 8 + c + 1));
    }
    passed_pawn_masks[WHITE][sq] = w_mask;

    U64 b_mask = 0;
    for (int i = r-1; i >= 0; --i) {
      b_mask |= (1ULL << (i * 8 + c));
      if (c > 0) b_mask |= (1ULL << (i * 8 + c - 1));
      if (c < 7) b_mask |= (1ULL << (i * 8 + c + 1));
    }
    passed_pawn_masks[BLACK][sq] = b_mask;
  }
}


void sf_init_evaluation(SF_Context *ctx) {
  static bool masks_initialized = false;

  if (!masks_initialized) {
    sf_init_eval_masks();
    masks_initialized = true;
  }

  ctx->mg_score[WHITE] = 0;
  ctx->mg_score[BLACK] = 0;
  ctx->eg_score[WHITE] = 0;
  ctx->eg_score[BLACK] = 0;
  ctx->game_phase      = 0;

  const BitboardSet *bbset = &ctx->bitboard_set;
  int phase_values[6] = {PHASE_PAWN, PHASE_KNIGHT, PHASE_BISHOP, PHASE_ROOK, PHASE_QUEEN, 0};

  U64 bitboards[2][6] = {
    {bbset->pawns[WHITE], bbset->knights[WHITE], bbset->bishops[WHITE], bbset->rooks[WHITE], bbset->queens[WHITE], bbset->kings[WHITE]},
    {bbset->pawns[BLACK], bbset->knights[BLACK], bbset->bishops[BLACK], bbset->rooks[BLACK], bbset->queens[BLACK], bbset->kings[BLACK]}
  };

  for (int color = WHITE; color <= BLACK; ++color) {
    for (int piece=0; piece < 6; ++piece) {
      U64 bb = bitboards[color][piece];
      
      while (bb) {
        int sq = POP_LSB(&bb);
        
        // PeSTOs assumes A8=0 but it's A1=0 for us
        int table_sq = (color == WHITE) ? flip(sq) : sq;

        ctx->mg_score[color] += PESTO_TABLE[piece][MG][table_sq] + MG_MATERIAL[piece];
        ctx->eg_score[color] += PESTO_TABLE[piece][EG][table_sq] + EG_MATERIAL[piece];
        ctx->game_phase      += phase_values[piece];
      }
    }
  }
}


int sf_evaluate_position(const SF_Context *ctx) {
  int mg_white = ctx->mg_score[WHITE];
  int mg_black = ctx->mg_score[BLACK];
  int eg_white = ctx->eg_score[WHITE];
  int eg_black = ctx->eg_score[BLACK];

  king_safety(ctx, &mg_white, &mg_black);
  pawn_structure(ctx, &mg_white, &mg_black, &eg_white, &eg_black);
  bishop_pair(ctx, &mg_white, &mg_black, &eg_white, &eg_black);
  rooks(ctx, &mg_white, &mg_black, &eg_white, &eg_black);

  int mg_score = mg_white - mg_black;
  int eg_score = eg_white - eg_black;

  int phase = ctx->game_phase;
  if (phase > 24) phase = 24;

  /* Tapered Evaluation: Adjusts the evaluation score by the weight of the game phase */
  int eval = (mg_score * phase + eg_score * (24 - phase)) / 24;

  return eval * calc_color_offset(ctx->search_color);
}


int evaluate_king_safety(const BitboardSet *bbs, Turn color) {
  if (bbs->kings[color] == 0) return 0;

  int penalty    = 0;
  Square king_sq = GET_LSB(bbs->kings[color]);
  int king_rank  = king_sq / 8;
  int king_file  = square_to_col(king_sq);
  Turn opponent  = !color;
  U64 my_pawns   = bbs->pawns[color];
  U64 opp_pawns  = bbs->pawns[opponent];

  U64 shield_ranks = 0;
  int dir          = (color == WHITE) ? 1 : -1;
  for (int step = 1; step <= 2; ++step) {
    int r = king_rank + dir * step;
    if (r >= 0 && r < 8)
      shield_ranks |= (0xFFULL << (r * 8));
  }

  int start_file = (king_file > 0) ? king_file - 1 : 0;
  int end_file   = (king_file < 7) ? king_file + 1 : 7;

  for (int f = start_file; f <= end_file; ++f) {
    U64 file_mask = FILE_MASKS[f];

    if (!(my_pawns & file_mask & shield_ranks)) {
      if (!(opp_pawns & file_mask))
        penalty += PENALTY_OPEN_FILE;
      else
        penalty += PENALTY_SEMI_OPEN_FILE;
    }
  }

  return penalty;
}


void evaluate_pawns(const BitboardSet *bbs, Turn color, int *mg_bonus, int *eg_bonus) {
  U64 my_pawns  = bbs->pawns[color];
  U64 opp_pawns = bbs->pawns[!color];
  
  int mg = 0;
  int eg = 0;

  for (int f = 0; f < 8; ++f) {
    int pawn_count = COUNT_BITS(my_pawns & FILE_MASKS[f]);

    if (pawn_count > 1) {
      mg -= PENALTY_DOUBLED_PAWN * (pawn_count - 1);
      eg -= PENALTY_DOUBLED_PAWN * (pawn_count - 1);
    }
  }

  U64 pawns_copy = my_pawns;

  while (pawns_copy) {
    Square sq          = POP_LSB(&pawns_copy);
    int rank           = sq / 8;
    int file           = sq % 8;
    int relative_rank  = (color == WHITE) ? rank : (7-rank);
    U64 adjacent_files = 0;

    if (file > 0) adjacent_files |= FILE_MASKS[file - 1];
    if (file < 7) adjacent_files |= FILE_MASKS[file + 1];

    if (!(my_pawns & adjacent_files)) {
      mg -= PENALTY_ISOLATED_PAWN;
      eg -= PENALTY_ISOLATED_PAWN;
    }

    if (!(opp_pawns & passed_pawn_masks[color][sq])) {
      mg += PASSED_PAWN_BONUS_MG[relative_rank];
      eg += PASSED_PAWN_BONUS_EG[relative_rank];
    }
  }
  
  *mg_bonus = mg;
  *eg_bonus = eg;
}


bool is_insufficient_material(const BitboardSet *bbs) {
  U64 pawns  = bbs->pawns[WHITE]  | bbs->pawns[BLACK];
  U64 rooks  = bbs->rooks[WHITE]  | bbs->rooks[BLACK];
  U64 queens = bbs->queens[WHITE] | bbs->queens[BLACK];

  if (pawns || rooks || queens)
    return false;

  U64 knights     = bbs->knights[WHITE] | bbs->knights[BLACK];
  U64 bishops     = bbs->bishops[WHITE] | bbs->bishops[BLACK];
  int minor_count = COUNT_BITS(knights  | bishops);

  if (minor_count <= 1)
    return true;

  if (knights)
    return false;

  return (bishops & DARK_SQUARES) == 0 || (bishops & LIGHT_SQUARES) == 0;
}


/* ------ Extracted Functions ------ */

static void king_safety(const SF_Context *ctx, int *mg_white, int *mg_black) {
  *mg_white -= evaluate_king_safety(&ctx->bitboard_set, WHITE);
  *mg_black -= evaluate_king_safety(&ctx->bitboard_set, BLACK);
}

static void pawn_structure(const SF_Context *ctx, int *mg_white, int *mg_black, int *eg_white, int *eg_black) {
  int w_mg_pawns = 0, w_eg_pawns = 0;
  int b_mg_pawns = 0, b_eg_pawns = 0;
  
  evaluate_pawns(&ctx->bitboard_set, WHITE, &w_mg_pawns, &w_eg_pawns);
  evaluate_pawns(&ctx->bitboard_set, BLACK, &b_mg_pawns, &b_eg_pawns);

  *mg_white += w_mg_pawns; *eg_white += w_eg_pawns;
  *mg_black += b_mg_pawns; *eg_black += b_eg_pawns;
}

static void bishop_pair(const SF_Context *ctx, int *mg_white, int *mg_black, int *eg_white, int *eg_black) {
  const BitboardSet *bbs = &ctx->bitboard_set;

  if (COUNT_BITS(bbs->bishops[WHITE]) >= 2) {
    *mg_white += BONUS_BISHOP_PAIR_MG;
    *eg_white += BONUS_BISHOP_PAIR_EG;
  }
  
  if (COUNT_BITS(bbs->bishops[BLACK]) >= 2) {
    *mg_black += BONUS_BISHOP_PAIR_MG;
    *eg_black += BONUS_BISHOP_PAIR_EG;
  }
}

static void rooks(const SF_Context *ctx, int *mg_white, int *mg_black, int *eg_white, int *eg_black) {
  const BitboardSet *bbs = &ctx->bitboard_set;

  for (int color = WHITE; color <= BLACK; ++color) {
    U64 rooks     = bbs->rooks[color];
    U64 my_pawns  = bbs->pawns[color];
    U64 opp_pawns = bbs->pawns[!color];
    
    int mg = 0, eg = 0;
    
    while (rooks) {
      Square sq = POP_LSB(&rooks);
      int rank  = sq / 8;
      int file  = sq % 8;
      
      U64 file_mask = FILE_MASKS[file];
      
      if (!(my_pawns & file_mask)) {
        if (!(opp_pawns & file_mask)) {
          mg += BONUS_ROOK_OPEN_MG;
          eg += BONUS_ROOK_OPEN_EG;
        } 
        else {
          mg += BONUS_ROOK_SEMI_OPEN_MG;
          eg += BONUS_ROOK_SEMI_OPEN_EG;
        }
      }
      
      int relative_rank = (color == WHITE) ? rank : (7 - rank);
      
      if (relative_rank == 6) {
        mg += BONUS_ROOK_ON_7TH_MG;
        eg += BONUS_ROOK_ON_7TH_EG;
      }
    }
    
    if (color == WHITE) {
      *mg_white += mg; *eg_white += eg;
    } else {
      *mg_black += mg; *eg_black += eg;
    }
  }
}

