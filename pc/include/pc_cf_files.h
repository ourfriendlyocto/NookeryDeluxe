#ifndef PC_CF_FILES_H
#define PC_CF_FILES_H

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* What was made from the City Folk disc (pc_cf_convert.hpp), in the folder "city_folk" next to the saves */

/* A complete set of this version is there. Looked up again after pc_cf_files_changed. */
int pc_cf_files_ready(void);
void pc_cf_files_changed(void);
/* NULL when it is not there, or when the set is not complete */
FILE* pc_cf_open(const char* name);

#ifdef __cplusplus
}
#endif

#endif /* PC_CF_FILES_H */
