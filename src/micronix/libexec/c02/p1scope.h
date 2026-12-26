/*
 * p1scope.h - the scope stack, without the symbol-table API.
 *
 * parse.c pushes and pops scopes and reads the level; it does not
 * create, find or drop names.  This is the part it needs.
 */
#ifndef _P1SCOPE_H
#define _P1SCOPE_H

extern unsigned char lexlevel;
extern char spanStop;	/* a function definition just ended */

void pushScope(void);
void popScope(void);

#endif
