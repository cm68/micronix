/*
 * p1sig.h - the signal and alarm calls pass1 names.
 *
 * The timeout is host-only, but the target and the CP/M shim keep
 * the same interface so a source that names SIGALRM still compiles.
 */
#ifndef _P1SIG_H
#define _P1SIG_H

#ifdef __GNUC__

#include <signal.h>

#else

#define SIGALRM 14
extern unsigned int alarm(unsigned int);
extern short signal(int, short);

#endif

#endif
