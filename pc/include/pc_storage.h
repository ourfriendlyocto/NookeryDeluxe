#ifndef PC_STORAGE_H
#define PC_STORAGE_H

/*
 * Shared wardrobe storage: 8 pages of 20 items for each of the town's four players.
 *
 * It lives in the end of the save's main block, which the game reserves but never uses. That way it is
 * always saved, backed up and moved together with the pockets the items came from. Versions of Nookery
 * without this feature drop that part when they save.
 */

#include "m_actor_type.h"
#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PC_STORAGE_PAGE_NUM 8
#define PC_STORAGE_PAGE_SIZE 20
#define PC_STORAGE_NAME_LEN 12

/* TRUE if the wardrobes in this room open the current player's storage. */
int pc_storage_is_available(void);
/* TRUE for empty pockets too, so that they can receive items. */
int pc_storage_can_store(mActor_name_t item, u32 item_cond);

mActor_name_t pc_storage_get(int page, int idx);
void pc_storage_set(int page, int idx, mActor_name_t item);
/* Editable, PC_STORAGE_NAME_LEN characters padded with spaces. */
u8* pc_storage_page_name(int page);

/* Look for room on the given page first, then on the others in order. */
int pc_storage_find_empty(int first_page, int* page, int* idx);
int pc_storage_put(mActor_name_t item, int first_page);

#ifdef __cplusplus
}
#endif

#endif
