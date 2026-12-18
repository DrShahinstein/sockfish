#include "see.h"
#include "movegen.h"
#include "move_helper.h"

static const int SEE_PAWN_VALUE=100;
static const int SEE_KNIGHT_VALUE=320;
static const int SEE_BISHOP_VALUE=330;
static const int SEE_ROOK_VALUE=500;
static const int SEE_QUEEN_VALUE=900;
static const int SEE_KING_VALUE=20000;

static int see_piece_value(PieceType piece) {
  switch (piece) {
    case W_PAWN:   case B_PAWN:   return SEE_PAWN_VALUE;
    case W_KNIGHT: case B_KNIGHT: return SEE_KNIGHT_VALUE;
    case W_BISHOP: case B_BISHOP: return SEE_BISHOP_VALUE;
    case W_ROOK:   case B_ROOK:   return SEE_ROOK_VALUE;
    case W_QUEEN:  case B_QUEEN:  return SEE_QUEEN_VALUE;
    case W_KING:   case B_KING:   return SEE_KING_VALUE;
    default:                      return 0;
  }
}

static int see_promotion_value(PromotionType promo) {
  switch (promo) {
    case PROMOTE_QUEEN:  return SEE_QUEEN_VALUE;
    case PROMOTE_ROOK:   return SEE_ROOK_VALUE;
    case PROMOTE_BISHOP: return SEE_BISHOP_VALUE;
    case PROMOTE_KNIGHT: return SEE_KNIGHT_VALUE;
    default:             return SEE_QUEEN_VALUE;
  }
}

/*
 * Computes the immediate material gain of `move` and the value of the piece
 * left standing on the target square (accounting for promotions and en passant).
 */
static void see_initial_values(const SF_Context *ctx, Move move, int *initial_gain, int *piece_on_target) {
  const BitboardSet *bbset = &ctx->bitboard_set;
  MoveType type            = move_type(move);
  Square from              = move_from(move);
  Square to                = move_to(move);

  PieceType attacker = get_piece_type(bbset, from);
  PieceType victim   = get_piece_type(bbset, to);

  if (type == MOVE_CASTLING) {
    *initial_gain    = 0;
    *piece_on_target = 0;
    return;
  }

  int captured_val = (type == MOVE_EN_PASSANT) ? SEE_PAWN_VALUE : see_piece_value(victim);

  if (type == MOVE_PROMOTION) {
    int promo_val    = see_promotion_value(move_promotion(move));
    *initial_gain    = captured_val + promo_val - SEE_PAWN_VALUE;
    *piece_on_target = promo_val;
    return;
  }

  *initial_gain    = captured_val;
  *piece_on_target = see_piece_value(attacker);
}

/* Returns a bitboard of every piece of either color currently attacking `sq`. */
static U64 all_attackers_to(const BitboardSet *bbset, Square sq, U64 occupied) {
  U64 diagonal_sliders   = bbset->bishops[WHITE] | bbset->bishops[BLACK] |
                           bbset->queens[WHITE]  | bbset->queens[BLACK];
  U64 orthogonal_sliders = bbset->rooks[WHITE]   | bbset->rooks[BLACK]   |
                           bbset->queens[WHITE]  | bbset->queens[BLACK];

  return (pawn_attacks[BLACK][sq] & bbset->pawns[WHITE])
       | (pawn_attacks[WHITE][sq] & bbset->pawns[BLACK])
       | (knight_attacks[sq]      & (bbset->knights[WHITE] | bbset->knights[BLACK]))
       | (king_attacks[sq]        & (bbset->kings[WHITE]   | bbset->kings[BLACK]))
       | (get_bishop_attacks(sq, occupied) & diagonal_sliders)
       | (get_rook_attacks(sq, occupied)   & orthogonal_sliders);
}

/*
 * Removes `side`'s least valuable attacker of the target square from `*occupied`
 * and returns its material value (or 0 if `side` has no attackers left).
 */
static int pop_least_valuable_attacker(const BitboardSet *bbset, U64 side_attackers, Turn side, U64 *occupied) {
  const Bitboard piece_bbs[6] = {
    bbset->pawns[side],
    bbset->knights[side],
    bbset->bishops[side],
    bbset->rooks[side],
    bbset->queens[side],
    bbset->kings[side],
  };
  static const int piece_vals[6] = {
    SEE_PAWN_VALUE,
    SEE_KNIGHT_VALUE,
    SEE_BISHOP_VALUE,
    SEE_ROOK_VALUE,
    SEE_QUEEN_VALUE,
    SEE_KING_VALUE,
  };

  for (int i=0; i < 6; ++i) {
    U64 subset = side_attackers & piece_bbs[i];
    if (subset) {
      CLEAR_BIT(*occupied, GET_LSB(subset));
      return piece_vals[i];
    }
  }

  return 0;
}

int static_exchange_eval(const SF_Context *ctx, Move move) {
  if (move_type(move) == MOVE_CASTLING)
    return 0;

  const BitboardSet *bbset = &ctx->bitboard_set;
  Square from              = move_from(move);
  Square to                = move_to(move);

  int gain[32];
  int piece_on_target = 0;
  see_initial_values(ctx, move, &gain[0], &piece_on_target);

  U64 occupied = bbset->occupied;
  CLEAR_BIT(occupied, from);

  if (move_type(move) == MOVE_EN_PASSANT) {
    Square ep_victim_sq = (Square)((int)to + ((ctx->search_color == WHITE) ? -8 : 8));
    CLEAR_BIT(occupied, ep_victim_sq);
  }

  U64 diagonal_sliders   = bbset->bishops[WHITE] | bbset->bishops[BLACK] |
                           bbset->queens[WHITE]  | bbset->queens[BLACK];
  U64 orthogonal_sliders = bbset->rooks[WHITE]   | bbset->rooks[BLACK]   |
                           bbset->queens[WHITE]  | bbset->queens[BLACK];
  U64 attackers          = all_attackers_to(bbset, to, occupied) & occupied;

  int depth = 0;
  Turn side = !ctx->search_color;

  /* Simulate alternating least-valuable recaptures on `to`. */
  while (depth < 31) {
    U64 side_attackers = attackers & bbset->all_pieces[side];
    if (!side_attackers)
      break;

    int next_attacker_val = pop_least_valuable_attacker(bbset, side_attackers, side, &occupied);
    if (next_attacker_val == 0)
      break;

    depth++;
    gain[depth]     = piece_on_target - gain[depth - 1];
    piece_on_target = next_attacker_val;
    side            = !side;

    /* Any piece leaving its square can uncover a sliding X-ray attacker behind it. */
    attackers |= (get_bishop_attacks(to, occupied) & diagonal_sliders)
               | (get_rook_attacks(to, occupied)   & orthogonal_sliders);
    attackers &= occupied;
  }

  /* Minimax unwind: at each ply, the side to move may either recapture or stand pat. */
  while (--depth >= 0) {
    int stand_pat         = -gain[depth];
    int continue_exchange = gain[depth + 1];
    gain[depth] = -(stand_pat > continue_exchange ? stand_pat : continue_exchange);
  }

  return gain[0];
}

bool see_at_least(const SF_Context *ctx, Move move, int threshold) {
  int initial_gain    = 0;
  int piece_on_target = 0;
  see_initial_values(ctx, move, &initial_gain, &piece_on_target);

  /*
   * Exact bounds before running the swap simulation:
   * - Upper bound: the opponent can always stand pat, so SEE <= initial_gain.
   * - Lower bound: we can stand pat after one recapture, so SEE >= initial_gain - piece_on_target.
   */
  if (initial_gain < threshold)
    return false;
  if (initial_gain - piece_on_target >= threshold)
    return true;

  return static_exchange_eval(ctx, move) >= threshold;
}

