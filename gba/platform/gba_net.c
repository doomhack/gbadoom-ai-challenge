/* Link-cable multiplayer lands here in milestone M6, behind rp2040-doom's piconet API.
   For now there is never a connection. */
#include "pico.h"
#include "doomtype.h"
#include "piconet.h"

boolean net_client_connected;
boolean drone;

void piconet_init(void) {}
void piconet_start_host(int8_t deathmatch, int8_t epi, int8_t skill) { (void)deathmatch; (void)epi; (void)skill; }
void piconet_start_client(void) {}
void piconet_stop(void) {}
bool piconet_client_check_for_dropped_connection(void) { return false; }
void piconet_start_game(void) {}
int piconet_get_lobby_state(lobby_state_t *state) { state->status = lobby_no_connection; state->nplayers = 0; return 0; }
void piconet_new_local_tic(int tic) { (void)tic; }
int piconet_maybe_recv_tic(int fromtic) { return fromtic; }
