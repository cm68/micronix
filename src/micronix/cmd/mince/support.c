/*
 * support.c - the small library MINCE carries with it.
 *
 * These are the routines the Whitesmiths library supplied: a length
 * that returns int, a compare that returns TRUE when equal, variadic
 * string copies, and the number scanner the mode line uses.  They are
 * here rather than in libc because their names and their answers are
 * MINCE's own, not Unix's.
 */
#include "std.h"
#include <stdlib.h>

extern int getpid(void);

int
lenstr(char *s)
{
    int len = 0;
    while (*s++)
        len++;
    return len;
}

/* TRUE when the strings are equal; the opposite of strcmp's answer. */
int
cmpstr(char *s1, char *s2)
{
    while (*s1 && *s2 && *s1 == *s2) {
        s1++;
        s2++;
    }
    return (*s1 == *s2);
}

int
cmpbuf(char *s1, char *s2, int len)
{
    while (len-- > 0)
        if (*s1++ != *s2++)
            return 0;
    return 1;
}

/*
 * The callers pass one string and a NULL.  The second string is kept
 * for the two-string form the source once used; there are no varargs
 * here because c0's va_arg and a pointer type do not meet.
 */
char *
cpystr(char *dst, char *s1, char *s2)
{
    while (*s1)
        *dst++ = *s1++;
    if (s2)
        while (*s2)
            *dst++ = *s2++;
    *dst = '\0';
    return dst;
}

char *
catstr(char *dst, char *s1, char *s2)
{
    char *d = dst;

    while (*d)
        d++;
    while (*s1)
        *d++ = *s1++;
    if (s2)
        while (*s2)
            *d++ = *s2++;
    *d = '\0';
    return dst;
}

int
btoi(char *s, int len, int *result, int sign)
{
    int val = 0;
    int neg = 0;

    if (len <= 0)
        return 0;
    if (*s == '-' && sign) {
        neg = 1;
        s++;
        len--;
    } else if (*s == '+' && sign) {
        s++;
        len--;
    }
    while (len > 0 && *s >= '0' && *s <= '9') {
        val = val * 10 + (*s - '0');
        s++;
        len--;
    }
    *result = neg ? -val : val;
    return 1;
}

int
btos(char *s, int len, int *result, int sign)
{
    return btoi(s, len, result, sign);
}

/*
 * The swap file.  MINCE creates it when MINCESWAP is not set and
 * removes it again on a clean exit.  /tmp is the one directory a user
 * can always write.
 *
 * The name carries the process id.  Two editors on one machine are
 * two processes with two buffers, and a fixed name made the second
 * one page its text through the first one's file.  A pid that is
 * reused later does no harm: the create path truncates the old file
 * before it is used.
 */
char *
uname(void)
{
    static char name[32];
    char digits[8];
    char *p = name;
    char *s = "/tmp/mince.";
    int pid = getpid();
    int n = 0;

    while (*s)
        *p++ = *s++;
    do {
        digits[n++] = '0' + pid % 10;
        pid /= 10;
    } while (pid);
    while (n)
        *p++ = digits[--n];
    *p++ = '.';
    *p++ = 's';
    *p++ = 'w';
    *p++ = 'p';
    *p = '\0';
    return name;
}

/*
 * The editor's option string is "b:F <file>": b is a flag and the
 * first non-option is the file.  There are no other callers, so this
 * parses that shape rather than growing a getopt.  It returns the
 * first file argument and its count; a char *** in the parameter list
 * is one pointer level more than c0 can dereference.
 */
char **
getflags(int argc, char **argv, int *bflag, int *newargc)
{
    int i;

    for (i = 1; i < argc; i++) {
        if (argv[i][0] != '-')
            break;
        if (argv[i][1] == 'b') {
            if (bflag)
                *bflag = 1;
        }
    }
    *newargc = argc - i;
    return &argv[i];
}

int
error(char *msg1, char *msg2)
{
    if (msg1)
        mince_write(2, msg1, lenstr(msg1));
    if (msg2)
        mince_write(2, msg2, lenstr(msg2));
    mince_write(2, "\r\n", 2);
    exit(1);
    return 0;
}
