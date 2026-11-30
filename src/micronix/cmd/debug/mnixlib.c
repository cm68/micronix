/*
 * The lib system-call formatter, for format_instr's RST 8 operands.
 * Only the host build uses it; the native fallback disassembler does
 * not call fmt_syscall.
 */
#ifdef HAVE_LIBDIS
/*
 * mnix_sys.c's get_syscall uses strtol, which the guest libc does not
 * provide.  Debug never calls get_syscall; this keeps the formatter's
 * translation unit linkable.
 */
long
strtol(s, end, base)
char *s;
char **end;
int base;
{
    long v = 0;

    while (*s >= '0' && *s <= '9')
        v = v * 10 + (*s++ - '0');
    if (end)
        *end = s;
    return v;
}

#include "../../../lib/mnix_sys.c"
#endif

/* vim: tabstop=4 shiftwidth=4 expandtab: */
