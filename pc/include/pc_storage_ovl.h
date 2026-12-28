#ifndef PC_STORAGE_OVL_H
#define PC_STORAGE_OVL_H

/* The storage window: the post office's letter storage window, holding items, with the pockets beside it. */

#include "types.h"
#include "m_submenu.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Sideways shift that puts the pocket slots and the storage window next to each other on a 4:3 screen. */
#define mST_POCKETS_OFS_X (-52.0f)
#define mST_WINDOW_OFS_X 24.0f

/* The page in front. */
int mST_page(void);
/* FALSE if that page is already in front. */
int mST_change_page(int page);

void mST_storage_ovl_construct(Submenu* submenu);
void mST_storage_ovl_destruct(Submenu* submenu);
void mST_storage_ovl_set_proc(Submenu* submenu);

#ifdef __cplusplus
}
#endif

#endif
