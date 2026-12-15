#ifndef TB_BUILDER_H
#define TB_BUILDER_H

#include "target.h"

int has_engine(TargetId id);
int is_supported(const char* version);
const char* out_prompt(void);
char* done_message(const char* target, const char* out);
char* cia_message(const char* path);
char* crack_message(const char* reason);

#endif
