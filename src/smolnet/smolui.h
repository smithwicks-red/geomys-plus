/*
 * smolui.h - questions that Gemini and Spartan pages ask
 */
#ifndef SMOLUI_H
#define SMOLUI_H

#include <Types.h>

/* Ask for text. secret shows bullets. Returns the length (0 is a valid
 * answer) or -1 for Cancel. The text is Mac Roman. */
short smol_ask_text(const char *prompt, Boolean secret, char *buf,
    short size);
/* A caution alert (ALRT id) whose item 1, Cancel, is the default. True
 * for item 2. msg is Mac Roman, at most 255 characters. */
Boolean smol_confirm(short alert, const char *msg);
/* The site's certificate is not the one we know. Trust the new one?
 * unsure: we can't tell, because our list of sites can't be read. */
Boolean smol_ask_trust(const char *host, Boolean unsure);
/* The page moved to another protocol. Open url? */
Boolean smol_ask_moved(const char *url);

/* UTF-8 from a page or server, made fit for the Toolbox */
void smol_to_mac(const char *src, char *dst, short size);
/* And typed text for a server: Mac Roman to UTF-8. Returns the length. */
short smol_from_mac(const char *src, short len, char *dst, short size);

#endif
