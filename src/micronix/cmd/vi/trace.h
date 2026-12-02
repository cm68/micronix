/*
 * trace.h - the debug trace hooks.
 *
 * A release build has neither a trace file nor the flag that opens it.
 */
#ifdef DEBUG
IMPORT BOOL TFLAG;
IMPORT FIO *TRACE;
#else
#define TFLAG 0
#define TRACE 0
#endif
