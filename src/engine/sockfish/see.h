#pragma once

#include "sockfish.h"

/*
 * Static Exchange Evaluation (SEE):
 * Simulates the sequence of least-valuable recaptures on `move`'s target square
 * (including X-ray sliders uncovered during the exchange) and returns the net
 * material balance in centipawns from the side to move's perspective.
 */
int static_exchange_eval(const SF_Context *ctx, Move move);

/*
 * Returns true if `static_exchange_eval(ctx, move) >= threshold`, using exact
 * upper/lower material bounds to skip the bitboard simulation whenever possible.
 */
bool see_at_least(const SF_Context *ctx, Move move, int threshold);

