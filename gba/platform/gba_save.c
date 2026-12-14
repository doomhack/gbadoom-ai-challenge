/* Savegames go to cartridge SRAM in milestone M5; until then saving is unavailable. */
#include "pico.h"
#include "doomtype.h"
#include "p_saveg.h"

void P_SaveGameGetExistingFlashSlotAddresses(flash_slot_info_t *slots, int count) {
    for (int i = 0; i < count; i++) { slots[i].data = NULL; slots[i].size = 0; }
}
boolean P_SaveGameWriteFlashSlot(int slot, const uint8_t *buffer, uint size, uint8_t *buffer4k) {
    (void)slot; (void)buffer; (void)size; (void)buffer4k;
    return false;
}
