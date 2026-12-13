#pragma once

#include "sockfish.h"

#define MOVELIST_CAPACITY 256

typedef struct {
  Move moves[MOVELIST_CAPACITY]; // max possible moves in a chess position is =218
  int count;
} MoveList;

typedef struct {
  U64 *attacks;
  U64 mask;
  U64 magic;
  int shift;
} MagicEntry;

/* - Leaping Pieces - */
extern U64 pawn_attacks[2][64];
extern U64 knight_attacks[64];
extern U64 king_attacks[64];

/* - Sliding Pieces - */
extern MagicEntry rook_magic[64];
extern MagicEntry bishop_magic[64];
U64 get_bishop_attacks(Square square, U64 occupancy);
U64 get_rook_attacks(Square square, U64 occupancy);

void init_attack_tables(void);      // for leaping pieces (pawn, knight, king)
void init_magic_bitboards(void);    // for sliding pieces (bishop, rook, queen)
void cleanup_magic_bitboards(void);

void gen_pawns  (const BitboardSet *bbset, MoveList *movelist, Turn color, Square enpassant_sq);
void gen_rooks  (const BitboardSet *bbset, MoveList *movelist, Turn color);
void gen_knights(const BitboardSet *bbset, MoveList *movelist, Turn color);
void gen_bishops(const BitboardSet *bbset, MoveList *movelist, Turn color);
void gen_queens (const BitboardSet *bbset, MoveList *movelist, Turn color);
void gen_kings  (const BitboardSet *bbset, MoveList *movelist, Turn color, uint8_t castling_rights);

bool square_attacked(const BitboardSet *bbset, Square square, Turn color);
U64 compute_attacks(const BitboardSet *bbset, Turn enemy_color);

MoveList generate_noisy_moves(const SF_Context *ctx); // quiescence_search() uses this
MoveList generate_pseudo_legal_moves(const SF_Context *ctx);
MoveList sf_generate_moves(const SF_Context *ctx);

/*

* MagicEntry => https://www.chessprogramming.org/Magic_Bitboards#Fancy
* Precomputed attack tables:
  - Leaping pieces (pawn, knight, king)  have constant move patterns.
  - Sliding pieces (rook, bishop, queen) have variable move patterns depending on the position.
  - For performance reasons, we create precomputed attack tables for all pieces.
  - It's easier to do that for leaping pieces.
  - For sliding pieces, we are getting involved with 'magic' concept.
  - MagicEntry:
      U64 *attacks => sliding pieces have their attack table here in their MagicEntry
      U64 mask     => defines which squares are relevant for calculating attacks.
      U64 magic    => Special 64-bit constants that, when multiplied with occupancy patterns, 
                      produce unique indices into the attack tables through bit shifting
      int shift    => shift amounts to the right

*/