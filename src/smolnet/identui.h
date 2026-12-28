/*
 * identui.h - dialogs for identities (client certificates)
 */
#ifndef IDENTUI_H
#define IDENTUI_H

#include "smolnet.h"

/* A capsule answered 60, 61 or 62. meta is what it said, shown the
 * identity it saw or "", server the SHA-256 of its certificate. 1 if the user chose an identity for it. */
short ident_ask(const SmolURL *url, short status, const char *meta,
    const char *shown, const unsigned char *server);
/* Options > Identities */
void ident_manage(void);

#endif
