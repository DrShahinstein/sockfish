#include "sockfish/sockfish.h"
#include "sockfish/movegen.h"
#include "sockfish/transposition_table.h"
#include "sockfish/uci.h"

int main(void) {
  init_zobrist_keys();    // init zobrist hashing
  init_attack_tables();   // init precomputed attack tables for sockfish's move generation logic
  init_magic_bitboards(); // init magic bitboards for sliding pieces in move generation logic

  uci_loop();

  cleanup_magic_bitboards();
  tt_free();

  return 0;
}

