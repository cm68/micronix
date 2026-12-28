/*
 * ld - Whitesmith's object file linker
 *
 * Two-pass linker:
 * Pass 1: assign addresses, resolve symbols
 * Pass 2: write output with relocations applied
 */
#include <stdarg.h>

#ifdef linux
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
/*
 * for creat's mode argument, in write_output: the output of a linker
 * is a program and has to be created executable.  On micronix creat
 * is in libunix and needs no declaration; here the prototype has to be
 * in scope or gcc treats the call as an error rather than a guess.
 */
#include <types.h>
#include <sys/stat.h>
#include <fcntl.h>

/*
 * __malloc is the allocation that may come back empty.  On Micronix
 * malloc reports and exits, so asking "is there room" has to go to the
 * entry point underneath it; on the host, malloc is already that.
 */
#ifdef linux
#define __malloc malloc
#endif
#else
/*
 * The micronix build names only what it calls.  The three library
 * headers are a hundred interned names between them, and c0 - which
 * runs inside a 64K process - runs out of heap on this file with them
 * in scope.  The types are the bodies' own.
 */
extern void exit(int);
extern char *malloc(unsigned);
extern char *__malloc(unsigned);
extern int free(char *);
extern int strcmp(char *, char *);
extern int strncmp(char *, char *, unsigned);
extern unsigned strlen(char *);
extern char *strcpy(char *, char *);
extern void *memset(void *, int, unsigned);
extern int creat(char *, int);
extern int open(char *, int, ...);
extern int close(int);
extern int unlink(char *);
extern int read(int, char *, int);
extern int write(int, char *, int);
extern int getpid(void);
extern long lseek(unsigned char, long, int);
extern long seekraw(int, unsigned, int);
#endif

#ifdef CCC
/* no stdio to flush on exit */
void
_cleanup(void)
{
}
#endif

#include <obj.h>
#ifdef DO_HITECH
#include "hiobj.h"
#endif

/*
 * segment names and the relocation writer, both in wsobj.c
 */
#include <fcntl.h>
/*
 * A small buffered file layer over raw descriptors.  ld used stdio
 * only for sequential object reads, seeks, and output; this keeps the
 * same handle-driven shape without dragging in the whole stdio library.
 */
#define LBUFSZ 256
struct lfile {
    int fd;
    long pos;                   /* logical position of next byte */
    int ri, rn;                 /* read buffer index and valid bytes */
    int wn;                     /* pending write bytes in buf */
    char *buf;
    struct lfile *next;
};
typedef struct lfile FILE;

#ifndef EOF
#define EOF (-1)
#endif
#ifndef NULL
#define NULL ((void *)0)
#endif
#ifndef SEEK_SET
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#endif

static void
wrall(fd, buf, n)
int fd;
char *buf;
int n;
{
    int k;

    while (n > 0) {
        k = write(fd, buf, n);
        if (k <= 0)
            return;
        buf += k;
        n -= k;
    }
}

static long
fdseek(fd, pos)
int fd;
long pos;
{
#ifdef CPM
    return lseek((unsigned char)fd, pos, 0);
#else
#ifdef CCC
    if (pos >> 9) {
        if (seekraw(fd, (unsigned)(pos >> 9), 3) < 0)
            return -1;
        if ((int)pos & 511)
            if (seekraw(fd, (unsigned)pos & 511, 1) < 0)
                return -1;
    } else if (seekraw(fd, (unsigned)pos, 0) < 0)
        return -1;
    return pos;
#else
    return lseek((unsigned char)fd, pos, 0);
#endif
#endif
}

static char *
emitp(dst, fd, s, n)
char *dst;
int fd;
char *s;
int n;
{
    if (dst) {
        while (n--)
            *dst++ = *s++;
        return dst;
    }
    wrall(fd, s, n);
    return 0;
}

static char dig[] = "0123456789abcdef";

static char *
putdec(p, u)
char *p;
unsigned int u;
{
    char rev[8];
    int n = 0, i;

    do {
        rev[n++] = dig[u % 10];
        u /= 10;
    } while (u);
    for (i = n; i > 0; )
        *p++ = rev[--i];
    return p;
}

static char *
puthex(p, u, w)
char *p;
unsigned long u;
int w;
{
    char rev[12];
    int n = 0, i;

    do {
        rev[n++] = dig[u & 15];
        u >>= 4;
    } while (u);
    while (n < w)
        rev[n++] = '0';
    for (i = n; i > 0; )
        *p++ = rev[--i];
    return p;
}

static void
vfmt(dst, fd, fmt, ap)
char *dst;
int fd;
char *fmt;
va_list ap;
{
    char *p = dst;
    char *s;
    char tmp[16];
    char ch;
    int i, n, w, left, zero;

    while (*fmt) {
        if (*fmt != '%') {
            s = fmt;
            while (*fmt && *fmt != '%')
                fmt++;
            p = emitp(p, fd, s, fmt - s);
            continue;
        }
        fmt++;
        left = zero = 0;
        w = 0;
        if (*fmt == '-') {
            left = 1;
            fmt++;
        }
        if (*fmt == '0') {
            zero = 1;
            fmt++;
        }
        while (*fmt >= '0' && *fmt <= '9') {
            w = w * 10 + *fmt++ - '0';
        }
        switch (*fmt++) {
        case 's':
            s = va_arg(ap, char *);
            n = strlen(s);
            if (!left && n < w)
                p = emitp(p, fd, "                    ", w - n);
            p = emitp(p, fd, s, n);
            if (left && n < w)
                p = emitp(p, fd, "                    ", w - n);
            break;
        case 'c':
            ch = (char)va_arg(ap, int);
            p = emitp(p, fd, &ch, 1);
            break;
        case 'd':
            i = va_arg(ap, int);
            if (i < 0) {
                ch = '-';
                p = emitp(p, fd, &ch, 1);
                i = -i;
            }
            p = emitp(p, fd, tmp, putdec(tmp, (unsigned int)i) - tmp);
            break;
        case 'u':
            p = emitp(p, fd, tmp,
                      putdec(tmp, va_arg(ap, unsigned int)) - tmp);
            break;
        case 'x':
            p = emitp(p, fd, tmp,
                      puthex(tmp, (unsigned long)va_arg(ap, unsigned int),
                             zero ? w : 0) - tmp);
            break;
        case 'l':
            fmt++;
            p = emitp(p, fd, tmp,
                      puthex(tmp, va_arg(ap, unsigned long), w) - tmp);
            break;
        }
    }
    if (dst)
        *p = 0;
}

#ifdef CPM
#define LDOUTFD 2
#else
#define LDOUTFD 1
#endif

void
ldfmt_out(char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    vfmt(0, LDOUTFD, fmt, ap);
    va_end(ap);
}

void
ldfmt_err(char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    vfmt(0, 2, fmt, ap);
    va_end(ap);
}

void
ldfmt_sprintf(char *dst, char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    vfmt(dst, -1, fmt, ap);
    va_end(ap);
}

static void
errs(char *s)
{
    wrall(2, s, strlen(s));
}

static FILE *lfhead;

static FILE *
lf_open(name, mode)
char *name;
char *mode;
{
    int fd;
    FILE *f;

    if (mode[0] == 'r')
        fd = open(name, O_RDONLY);
    else {
        fd = creat(name, 0666);
        if (fd >= 0) {
            close(fd);
            fd = open(name, O_RDWR);
        }
    }
    if (fd < 0)
        return NULL;
    f = (FILE *)malloc(sizeof(FILE) + LBUFSZ);
    if (!f) {
        close(fd);
        return NULL;
    }
    memset(f, 0, sizeof(FILE));
    f->fd = fd;
    f->buf = (char *)(f + 1);
    f->next = lfhead;
    lfhead = f;
    return f;
}

static int
lf_flush(f)
FILE *f;
{
    if (f->wn) {
        if (write(f->fd, f->buf, f->wn) != f->wn)
            return -1;
        f->wn = 0;
    }
    return 0;
}

static int
lf_close(f)
FILE *f;
{
    FILE **pp;

    if (!f)
        return -1;
    lf_flush(f);
    for (pp = &lfhead; *pp; pp = &(*pp)->next)
        if (*pp == f) {
            *pp = f->next;
            break;
        }
    close(f->fd);
    free(f);
    return 0;
}

static void
lf_flushall(void)
{
    FILE *f;

    for (f = lfhead; f; f = f->next)
        lf_flush(f);
}

static void
lddie(void)
{
    lf_flushall();
    exit(1);
}

static int
lf_seek(f, off, whence)
FILE *f;
long off;
int whence;
{
    if (lf_flush(f) != 0)
        return -1;
    if (off < 0)
        return -1;
    if (fdseek(f->fd, off) < 0)
        return -1;
    f->pos = off;
    f->ri = f->rn = 0;
    return 0;
}

static int lf_read(void *, unsigned, FILE *);
static int lf_write(void *, unsigned, FILE *);

static int
lf_getc(f)
FILE *f;
{
    char ch;

    if (lf_read(&ch, 1, f) != 1)
        return EOF;
    return (unsigned char)ch;
}

static int
lf_putc(c, f)
int c;
FILE *f;
{
    char ch = (char)c;

    if (lf_write(&ch, 1, f) != 1)
        return EOF;
    return c & 0xff;
}

static int
lf_read(buf, want, f)
void *buf;
unsigned want;
FILE *f;
{
    char *dst = (char *)buf;
    unsigned got = 0;

    while (got < want) {
        if (f->ri >= f->rn) {
            int n;

            if (f->wn && lf_flush(f) != 0)
                break;
            n = read(f->fd, f->buf, LBUFSZ);
            if (n <= 0)
                break;
            f->ri = 0;
            f->rn = n;
        }
        dst[got++] = f->buf[f->ri++];
        f->pos++;
    }
    return (int)got;
}

static int
lf_write(buf, want, f)
void *buf;
unsigned want;
FILE *f;
{
    char *src = (char *)buf;
    unsigned done = 0, k;

    while (done < want) {
        if (f->wn == LBUFSZ && lf_flush(f) != 0)
            break;
        k = LBUFSZ - f->wn;
        if (k > want - done)
            k = want - done;
        while (k--) {
            f->buf[f->wn++] = src[done++];
            f->pos++;
        }
    }
    return (int)done;
}

#define fopen lf_open
#define fclose lf_close
#define fread(buf, size, nitems, fp) lf_read(buf, nitems, fp)
#define fwrite(buf, size, nitems, fp) lf_write(buf, nitems, fp)
#define fseek lf_seek
#define fgetc lf_getc
#define getc lf_getc
#define fputc lf_putc
#define fflush lf_flush
#define ftell(f) ((f)->pos)

/*
 * segment names for diagnostics
 */
static char *wsSegNames[] = { "undef", "text", "data", "bss", "abs", "ext" };

/*
 * relocation encoding, locally implemented over the file layer
 */
static void
wsEncBump(FILE *fp, int bump)
{
    while (bump >= REL_BUMP_LIM) {
        fputc(REL_BUMP_EXT + REL_BUMP_MAX, fp);
        fputc(0xff, fp);
        bump -= REL_BUMP_LIM;
    }
    if (bump >= REL_BUMP_EXT) {
        bump -= REL_BUMP_EXT;
        fputc((bump >> 8) + REL_BUMP_EXT, fp);
        fputc(bump & 0xff, fp);
    } else if (bump)
        fputc(bump, fp);
}

static void
wsEncReloc(FILE *fp, int seg, int symidx, int hilo)
{
    int control;

    switch (seg) {
    case SEG_ABS:
        fputc(REL_ABS + hilo, fp);
        return;
    case SEG_TEXT:
        fputc(REL_TEXT + hilo, fp);
        return;
    case SEG_DATA:
        fputc(REL_DATA + hilo, fp);
        return;
    case SEG_BSS:
        fputc(REL_BSS + hilo, fp);
        return;
    }
    control = symidx + REL_SYM_OFS;
    if (control < REL_EXT_THR1)
        fputc(((control + REL_SYM_SHIFT) << 2) | hilo, fp);
    else if (control < REL_EXT_THR2) {
        fputc(REL_SYM_EXT | hilo, fp);
        fputc(control - REL_EXT_THR1, fp);
    } else {
        control -= REL_EXT_THR2;
        fputc(REL_SYM_EXT | hilo, fp);
        fputc((control >> 8) + REL_EXT_LONG, fp);
        fputc(control, fp);
    }
}

static void
wsEndReloc(FILE *fp)
{
    fputc(0, fp);
}

char verbose;
char Vflag;            /* -V: list object files */
char rflag;            /* -r: emit relocatable output */
char rawflag;           /* -R: write a raw .com, no 16-byte header */
char sflag;            /* -s: strip symbols */
char out_symlen;       /* output symbol length (0=15, set by -9) */
char *absfile;         /* -A<image>: resolve undefined symbols from it */

/*
 * segment base addresses (command line settable)
 */
unsigned short text_base;
unsigned short data_base;
unsigned short bss_base;
int data_set;                   /* -Tdata given, so it is absolute */
int bss_set;                    /* -Tbss given, so it is absolute */
int seg_fold;                   /* -Sdata/-Stext: fold every section into one */
int high_flag;                  /* -Shigh: park data-only objects after bss */

/*
 * running totals for segment layout
 */
unsigned short text_pos;
unsigned short data_pos;
unsigned short bss_pos;
unsigned short high_pos;        /* data-only objects parked after bss */

/*
 * final segment sizes
 */
unsigned short total_text;
unsigned short total_data;
unsigned short total_bss;
unsigned short placed_bss;      /* a placed object's bss: in the header, not the file */

/*
 * symbol table entry
 */
/*
 * A SYMBOL COSTS WHAT ITS NAME COSTS.  The name was a fixed char[16]
 * at the front, so every symbol paid for sixteen bytes whether it
 * needed them or not, and the average name in what this links is six
 * characters.  It is a tail now: last member, one byte declared, the
 * rest allocated behind the structure by whoever makes the symbol.
 *
 * name[1] and not name[0] or name[], deliberately.  sizeof then
 * carries the terminator, so permalloc(sizeof(struct symbol) + len)
 * is exactly right for a name of len characters on both compilers -
 * ccc gives a flexible member one byte and gcc gives it none - and
 * "char name[0]" is a GNU extension that -pedantic -Werror rejects.
 *
 * This is what LD.md has described this structure as being for some
 * time, and it was not: it said the name is a variable-length tail
 * "so a symbol costs what its name costs" while the code carried the
 * array.  Now it does.
 */
struct symbol {
    unsigned short value;   /* final resolved address */
    unsigned short size;    /* bss: how big, from the object that owns it */
    unsigned char type;     /* original type byte */
    unsigned char seg;      /* decoded segment */
    struct object *obj;     /* defining object (NULL for extern) */
    struct symbol *next;
    char name[1];           /* variable length tail */
};

struct symbol *symbols;
int num_globals;

/*
 * -A<image>: the symbols a linked image already resolved, to fill in
 * the externals of an object linked on its own.
 *
 * A linked image is written in the same format it reads, and its
 * symbol table holds the addresses its own link arrived at.  The
 * values are final, so this needs nothing else - no segment, no
 * defining object, no relocating at output.
 *
 * It is deliberately not the link's own symbol list.  These are
 * answers, not definitions: they must not reach the output symbol
 * table, which is sized by num_globals and would then have to carry
 * every name the kernel has, and they must not displace anything the
 * object under link defines.  Shadowing is the point - it is how a
 * driver keeps its interrupt-path state in the kernel and takes the
 * rest of itself from the module.  See docs/DRIVERS.md.
 */
struct abssym {
    struct abssym *next;
    unsigned short value;
    unsigned char abi;      /* SF_ARG8|SF_RET8 from the image */
    char name[1];           /* variable length tail */
};

struct abssym *abssyms;

/*
 * object file info
 */
/*
 * A range of an object's bss that merging took away, because an
 * earlier object already defines the symbol that occupied it.
 * Everything above it moves down by len.
 */
struct bssexc {
    unsigned short off;             /* bss-relative, as it was */
    unsigned short len;
    struct bssexc *next;
};

struct object {
    char *name;
    char *path;                     /* the file to reopen for pass 2 */
    FILE *fp;
    long file_base;                 /* base offset in file (for archives) */
    unsigned char config;
    unsigned char placed;           /* -r object: segments at absolute addrs */
    unsigned char symlen;
    unsigned short symtab_size;
    unsigned short text_size;
    unsigned short data_size;
    unsigned short bss_size;
    unsigned short heap_size;
    unsigned short hdr_text_off;    /* from header */
    unsigned short hdr_data_off;    /* from header */
    unsigned short num_syms;
    /* assigned during pass 1 */
    unsigned short text_off;        /* offset in final text segment */
    unsigned short data_off;        /* offset in final data segment */
    unsigned short bss_off;         /* offset in final bss segment */
    /* relocation table offsets in file */
    long textRelocOff;            /* file offset of text relocs */
    long dataRelocOff;            /* file offset of data relocs */
    /* local symbol table for relocation lookups */
    struct symbol **symtab;         /* array indexed by symbol index */
    /*
     * The value each symbol had IN THIS OBJECT.  A merged bss symbol
     * belongs to whichever object defined it first and its struct
     * holds that object's offset, so a later object cannot ask the
     * symbol where its own copy was.  This can.
     */
    unsigned short *symval;
    /*
     * And the segment THIS object gave it.  symtab[] points at the
     * shared symbol, whose segment is whatever the defining object
     * said - so an object that merely refers to a bss global looks,
     * through symtab[], exactly like one that defines it.
     */
    unsigned char *symseg;
    struct bssexc *exc;             /* what merging removed, in order */
#ifdef DO_HITECH
    /*
     * Hi-Tech specific fields.  Guarded with the code that uses them:
     * five members on every object record is not something to carry
     * for a format nothing in the tree has emitted in years.
     */
    char is_hitech;                 /* 1 if Hi-Tech format */
    unsigned char *ht_text;         /* collected text segment data */
    unsigned char *ht_data;         /* collected data segment data */
    struct ht_reloc *ht_relocs;     /* relocation array */
    int ht_nrelocs;                 /* number of relocations */
#endif
    struct object *next;
};

struct object *objects;
struct object *objects_tail;

struct infile {
    char *name;
    int is_archive;
    FILE *fp;           /* archives: opened once, kept for pass 2 */
    struct infile *next;
};

struct infile *infiles;
struct infile *infiles_tail;

/*
 * pending relocation for -r output
 */
struct outreloc {
    unsigned short offset;      /* offset in merged segment */
    struct symbol *sym;         /* symbol (for ext) or NULL (for seg) */
    unsigned char seg;          /* segment type if sym is NULL */
    unsigned char hilo;         /* REL_WORD/LO/HI */
    struct outreloc *next;
};

/*
 * A -r relocation stream.  Relocations arrive in strictly increasing
 * offset order - apply_relocs only ever moves forward - so they never
 * need a backward fixup and can be written straight through.  They sit
 * in memory for the common case and spill to a temp file only when an
 * individual node no longer fits, the same spill-or-window choice
 * copy_segment makes for a segment.  A link small enough to hold them
 * all never opens a temp file.
 */
struct relstream {
    struct outreloc *list;      /* in-memory nodes, until it spills */
    struct outreloc *tail;
    FILE *fp;                   /* the spill stream, once spilled */
    int last;                   /* offset after the last reloc written */
};

struct relstream text_relocs;
struct relstream data_relocs;

#ifdef DO_HITECH
/*
 * Hi-Tech relocation entry for linking
 */
struct ht_reloc {
    unsigned short offset;      /* offset within segment */
    unsigned char type;         /* HT_RPSECT/HT_RNAME | HT_RBYTE/HT_RWORD */
    unsigned char seg;          /* SEG_TEXT or SEG_DATA */
    char target[16];            /* target name (symbol or psect) */
};
#endif

char *outfile = "a.out";
FILE *outfp;

/* library search paths */
#define MAX_LIBPATHS 64
char *libpaths[MAX_LIBPATHS];
int nlibpaths;

/* linker-defined symbol patching */
#define LSYM_LTEXT  0
#define LSYM_HTEXT  1
#define LSYM_LDATA  2
#define LSYM_HDATA  3
#define LSYM_LBSS   4
#define LSYM_HBSS   5
#define LSYM_COUNT  6

struct lnksym {
    char *name;
    struct object *obj;
    unsigned short off;
} lnksyms[] = {
    { "__Ltext", 0, 0 },
    { "__Htext", 0, 0 },
    { "__Ldata", 0, 0 },
    { "__Hdata", 0, 0 },
    { "__Lbss",  0, 0 },
    { "__Hbss",  0, 0 },
};


struct useline {
    char *opt;
    char *desc;
};

static struct useline uselines[] = {
    { "-V", "list object files linked" },
    { "-r", "emit relocatable output (for subsequent links)" },
    { "-R", "write a raw image, with no 16-byte header" },
    { "-s", "strip symbol table from output" },
    { "-9", "use 9-char symbols in output (default 15)" },
    { "-A<image>", "resolve undefined symbols from a linked image" },
    { "-L<dir>", "add <dir> to library search path" },
    { "-l<lib>", "link with library lib<lib>.a" },
    { "-Ttext=addr", "set text segment base address" },
    { "-Tdata=addr", "set data segment base address" },
    { "-Tbss=addr", "set bss segment base address" },
    { "-Sdata", "fold every section into data (with -r, bss as zeros)" },
    { "-Stext", "fold every section into text (with -r, bss as zeros)" },
    { "-Shigh", "park an unplaced data-only object after bss" },
    { 0, 0 }
};

void
usage()
{
    int i;

    errs("usage: ld [-vV9rsR] [-o outfile] [-A<image>] [-L<dir>] [-l<lib>] [-Ttext=addr] [-Tdata=addr] [-Tbss=addr] file...\n");
    for (i = 0; uselines[i].opt; i++)
        ldfmt_err("  %-14s%s\n", uselines[i].opt, uselines[i].desc);
    lddie();
}
/*
 * find library file in search paths
 * given "foo", searches for "libfoo.a" in each -L directory
 * returns allocated path string or NULL if not found
 */
/*
 * Allocation that cannot come back empty.
 *
 * Not one of the malloc call sites here looked at what came back;
 * every one dereferenced it at once - memset over a struct object,
 * sprintf into a member name, strcpy of a library path.  On this
 * machine the first thing written through a null lands in page zero,
 * where the rst 08 syscall trap lives.
 *
 * Destroying that trap is not a crash, which is what makes it so hard
 * to find.  The next write() does not trap: execution runs forward
 * through page zero, now zeros, to 0x0100 - the entry point - and the
 * program starts again.  It runs out of memory again, and again, each
 * pass eating another frame, until the stack has walked down through
 * the heap.  What you see is a linker that has consumed 39K of stack
 * at a call depth of four, with no diagnostic anywhere near the cause.
 *
 * cpp had the same thirteen-sites-no-checks problem and the same
 * symptom; see xalloc in cpp/util.c.  There is nothing useful to do
 * with a failed allocation, so say so and stop.
 */
char *permalloc(unsigned);

char *
xalloc(n)
unsigned n;
{
    return permalloc(n);
}

/*
 * permalloc - the permanent arena
 *
 * NOTHING xalloc HANDS OUT IS EVER FREED.  Symbols, objects, their
 * symtab index maps and the display names of archive members all live
 * from the moment they are made until ld exits - the only free() in
 * this file is segbuf, which comes from __malloc and not from here.
 *
 * Paying malloc for that is expensive on the machine this links for:
 * the allocator in its libc keeps a three-byte header per block and
 * rounds the payload up to a three-byte granule, so the header alone
 * was costing more than the type byte and the segment byte of every
 * symbol put together.  Here it is paid once per chunk.
 *
 * PERMCHUNK is a multiple of the 129-byte granule that libc's malloc
 * grabs from sbrk, so a chunk is a whole number of them.
 *
 * The chunks are not linked and there is no way to give one back.
 * That is the point: this is the allocator for things that last as
 * long as the program does, and ld links one output and exits.
 */
#define PERMCHUNK   (8 * 129)       /* 1032 */

static char *permp;                 /* next free byte */
static unsigned permleft;           /* how many are left there */

/*
 * A symbol with room for its name.  Names are truncated to 15
 * characters, the width of the field in the object file, so that is
 * the most this ever allocates a tail for.
 */
struct symbol *
newsym(name)
char *name;
{
    struct symbol *s;
    register char *d;
    unsigned n;

    for (n = 0; n < 15 && name[n]; n++)
        ;

    s = (struct symbol *)permalloc(sizeof(struct symbol) + n);
    d = s->name;
    while (n--)
        *d++ = *name++;
    *d = '\0';
    s->size = 0;
    return s;
}

char *
permalloc(n)
unsigned n;
{
    char *p;

    /*
     * Even only for the host: its pointers want the alignment.  The
     * Z80 addresses any byte, so the native build takes n as asked.
     */
#ifndef CCC
    n = (n + sizeof(char *) - 1) & ~(sizeof(char *) - 1);
#endif

    if (n > permleft) {
        /*
         * What is left of the old chunk is abandoned - at most one
         * node's worth, and chasing it would cost more than it saves.
         */
        permleft = n > PERMCHUNK ? n : PERMCHUNK;
        permp = malloc(permleft);
        if (!permp) {
            ldfmt_err("ld: out of memory\n");
            lddie();
        }
    }
    p = permp;
    permp += n;
    permleft -= n;
    return p;
}

char *
findlib(name)
char *name;
{
    char path[1024];
    char *result;
    int i;
    FILE *fp;

    for (i = 0; i < nlibpaths; i++) {
        ldfmt_sprintf(path, "%s/lib%s.a", libpaths[i], name);
        fp = fopen(path, "rb");
        if (fp) {
            fclose(fp);
            result = xalloc(strlen(path) + 1);
            strcpy(result, path);
            return result;
        }
    }
    return 0;
}

void
error(msg)
char *msg;
{
    ldfmt_err("ld: %s\n", msg);
    lddie();
}

void
error2(msg, arg)
char *msg;
char *arg;
{
    ldfmt_err("ld: %s: %s\n", msg, arg);
    lddie();
}

unsigned short
read_word(fp)
FILE *fp;
{
    unsigned char buf[2];
    if (fread(buf, 1, 2, fp) != 2)
        error("read error");
    return buf[0] | (buf[1] << 8);
}

unsigned char
read_byte(fp)
FILE *fp;
{
    int c;
    c = fgetc(fp);
    if (c == EOF)
        error("read error");
    return c;
}

void
write_byte(b)
unsigned char b;
{
    if (fputc(b, outfp) == EOF)
        error("write error");
}

void
write_word(w)
unsigned short w;
{
    write_byte(w & 0xff);
    write_byte(w >> 8);
}

/*
 * decode segment from type byte
 */
unsigned char
decode_seg(type)
unsigned char type;
{
    unsigned char t = type & 0x07;
    unsigned char seg;

    if (t < 4 || t > 7)
        return SEG_EXT;
    seg = t == 4 ? SEG_ABS : t - 4;
    /* -Sdata/-Stext folds every relocatable section into one segment */
    if (seg_fold && seg != SEG_ABS)
        seg = seg_fold;
    return seg;
}

/*
 * lookup symbol by name in global table
 */
struct symbol *
sym_lookup(name)
char *name;
{
    struct symbol *s;
    for (s = symbols; s; s = s->next) {
        if (strcmp(s->name, name) == 0)
            return s;
    }
    return 0;
}

/*
 * A symbol that belongs to one object and is not offered to the link.
 *
 * Bit 3 of the type byte is the global flag, and until now nothing
 * here looked at it: every symbol table entry went into the global
 * table, so a local symbol in two objects collided exactly as two
 * globals would.  That is what the segment sentinels asz emits ran
 * into - .edata and .ebss are in every object by construction.
 *
 * It still gets a symbol struct and still goes in obj->symtab[],
 * because relocations name symbols by index and a local one can be
 * the target of a relocation like any other.  It just never joins
 * the chain the rest of the link searches.
 */
struct symbol *
sym_local(name, value, seg, type, obj)
char *name;
unsigned short value;
unsigned char seg;
unsigned char type;
struct object *obj;
{
    struct symbol *s;

    /*
     * A local symbol is only reached through its object's symbol index
     * during relocation.  Its name is never looked up or written, so
     * do not pay for a name tail on every local the large rule tables
     * produce; the linker runs in a 64K process.
     */
    s = (struct symbol *)permalloc(sizeof(struct symbol));
    s->name[0] = '\0';
    s->value = value;
    s->seg = seg;
    s->type = type;
    s->obj = obj;
    s->next = 0;
    return s;
}

/*
 * add or update symbol in global table
 */
struct symbol *
sym_define(name, value, seg, type, obj)
char *name;
unsigned short value;
unsigned char seg;
unsigned char type;
struct object *obj;
{
    struct symbol *s;

    s = sym_lookup(name);
    if (s) {
        /* already exists */
        if (s->seg != SEG_EXT && seg != SEG_EXT) {
            /*
             * Two definitions of one uninitialised global is how C of
             * this vintage is written: a header says "struct user u;"
             * and every file that includes it defines it.  They are
             * the same object - the first wins the address and
             * bss_merge() takes the duplicate space back, having
             * first checked they agree about the size.
             */
            if (s->seg == SEG_BSS && seg == SEG_BSS)
                return s;
            ldfmt_err("ld: duplicate symbol: %s\n", name);
            ldfmt_err("  defined in %s and %s\n",
                    s->obj ? s->obj->name : "?", obj ? obj->name : "?");
            lddie();
        }
        if (seg != SEG_EXT) {
            /* this is the definition */
            s->value = value;
            s->seg = seg;
            s->type = type;
            s->obj = obj;
        }
        return s;
    }

    /* new symbol */
    s = newsym(name);
    s->value = value;
    s->seg = seg;
    s->type = type;
    s->obj = obj;
    s->next = symbols;
    symbols = s;
    num_globals++;
    return s;
}

static struct object *
new_object(name, path, fp, base)
char *name;
char *path;
FILE *fp;
long base;
{
    struct object *obj;

    obj = (struct object *)xalloc(sizeof(struct object));
    memset(obj, 0, sizeof(struct object));
    obj->name = name;
    obj->path = path;
    obj->fp = fp;
    obj->file_base = base;

    obj->config = read_byte(fp);
    if ((obj->config & CONF_ARCH) != CONF_ARCH_Z80 &&
        (obj->config & CONF_ARCH) != CONF_ARCH_Z280)
        error2("undefined architecture in", name);
    obj->symlen = (obj->config & CONF_SYMASK) * 2 + 1;
    obj->symtab_size = read_word(fp);
    obj->text_size = read_word(fp);
    obj->data_size = read_word(fp);
    obj->bss_size = read_word(fp);
    obj->heap_size = read_word(fp);
    obj->hdr_text_off = read_word(fp);
    obj->hdr_data_off = read_word(fp);
    obj->num_syms = obj->symtab_size / (obj->symlen + 3);

    if (Vflag)
        ldfmt_out("%s\n", name);

    if (verbose) {
        ldfmt_out("%s: symlen=%d text=%d data=%d bss=%d syms=%d\n",
               name, obj->symlen,
               obj->text_size, obj->data_size, obj->bss_size, obj->num_syms);
    }

    /* add to list */
    if (!objects) {
        objects = objects_tail = obj;
    } else {
        objects_tail->next = obj;
        objects_tail = obj;
    }
    return obj;
}

static void
finish_object(obj, fp)
struct object *obj;
FILE *fp;
{
    struct symbol *gsym;
    unsigned short val;
    unsigned char type, seg;
    char symname[16];
    int i;

    /* allocate local symbol table for relocation lookups */
    obj->symtab = (struct symbol **)xalloc(obj->num_syms * sizeof(struct symbol *));
    obj->symval = (unsigned short *)xalloc(obj->num_syms * sizeof(unsigned short));
    obj->symseg = (unsigned char *)xalloc(obj->num_syms);

    /* skip to symbol table: header(16) + text + data */
    fseek(fp, (long)(obj->file_base + 16 + obj->text_size + obj->data_size),
          SEEK_SET);

    /* read symbols */
    for (i = 0; i < obj->num_syms; i++) {
        val = read_word(fp);
        type = read_byte(fp);
        fread(symname, 1, obj->symlen, fp);
        symname[obj->symlen] = '\0';
        seg = decode_seg(type);

        gsym = (type & 0x08)
                ? sym_define(symname, val, seg, type, obj)
                : sym_local(symname, val, seg, type, obj);
        obj->symtab[i] = gsym;
        obj->symval[i] = val;
        obj->symseg[i] = seg;

        if (verbose > 1) {
            ldfmt_out("  [%d] %s: val=0x%04x seg=%s%s\n",
                   i, symname, val, wsSegNames[seg],
                   (type & 0x08) ? " global" : "");
        }
    }

    /* record relocation table positions */
    obj->textRelocOff = ftell(fp);

    /* skip text relocs to find data relocs */
    while (1) {
        unsigned char b = read_byte(fp);
        if (b == 0) break;
        if (b >= 32 && b < 64) read_byte(fp);  /* extended bump */
        else if (b == 0xfc) {
            b = read_byte(fp);
            if (b >= 0x80) read_byte(fp);  /* extended symbol */
        }
    }
    obj->dataRelocOff = ftell(fp);

    if (verbose > 1) {
        ldfmt_out("  text_reloc@0x%lx data_reloc@0x%lx\n",
               obj->textRelocOff, obj->dataRelocOff);
    }
}

/*
 * read object file header and symbols
 */
void
read_object(name)
char *name;
{
    struct object *obj;
    FILE *fp;
    unsigned char magic;

    fp = fopen(name, "rb");
    if (fp == NULL)
        error2("cannot open", name);

    magic = read_byte(fp);
    if (magic != MAGIC)
        error2("bad magic", name);

    obj = new_object(name, name, fp, 0);
    finish_object(obj, fp);

    /*
     * Done with it until pass 2, which opens it again by name.  Held
     * open, fourteen objects and three libraries is more files than a
     * program has - and holding them bought nothing, because every
     * offset that matters is recorded above.
     */
    fclose(fp);
    obj->fp = NULL;
}

/*
 * check if symbol name is currently undefined
 */
int
is_undefined(name)
char *name;
{
    struct symbol *s = sym_lookup(name);
    return s && s->seg == SEG_EXT;
}

/*
 * check if there are any undefined symbols
 */
int
has_undefined()
{
    struct symbol *s;
    for (s = symbols; s; s = s->next) {
        if (s->seg == SEG_EXT)
            return 1;
    }
    return 0;
}

int ar_byindex(char *, FILE *, int);

/*
 * read object from archive at given offset
 * name is the archive member name for display
 */
void
read_ar_obj(arname, fp, base, membername)
char *arname;
FILE *fp;
long base;
char *membername;
{
    struct object *obj;
    unsigned char magic;
    char *fullname;

    fseek(fp, (long)(base), SEEK_SET);

    magic = read_byte(fp);
    if (magic != MAGIC) {
        ldfmt_err("ld: %s(%s): bad magic\n", arname, membername);
        return;
    }

    /* create display name "archive(member)" */
    fullname = (char *)xalloc(strlen(arname) + strlen(membername) + 3);
    ldfmt_sprintf(fullname, "%s(%s)", arname, membername);

    obj = new_object(fullname, arname, fp, base);
    finish_object(obj, fp);
}

/*
 * process archive file - include only objects that satisfy undefined symbols
 * returns number of objects added
 */
int
read_archive(f)
struct infile *f;
{
    char *name = f->name;
    FILE *fp;
    unsigned char buf[2];
    unsigned short magic16;
    int count;
    int v7;

    /*
     * Once for the whole link.  The caller's loop can call this again
     * for circularity between archives, and the members taken out of
     * an archive keep its handle for pass 2 - so reopening leaked a
     * FILE and its 512 byte buffer per call, and _NFILE is twelve.
     * Linking anything that needed three passes over libc ran out of
     * files on an archive that was already open.
     */
    if (!f->fp) {
        struct infile *o;

        /*
         * A library can be named more than once - the driver passes
         * "-lc -lu -lc" so that libc and libunix can satisfy each other -
         * and each mention is its own record.  They are the same file
         * and must share the one handle: three opens of libc.a used
         * three of the twelve a program has, and the output file had
         * nowhere left to go.
         */
        for (o = infiles; o; o = o->next)
            if (o != f && o->fp && strcmp(o->name, name) == 0)
                break;
        if (o) {
            f->fp = o->fp;
        } else {
            f->fp = fopen(name, "rb");
            if (f->fp == NULL)
                error2("cannot open", name);
        }
    }
    fp = f->fp;
    if (fseek(fp, 0L, SEEK_SET) != 0)
        error2("seek error", name);

    if (fread(buf, 1, 2, fp) != 2)
        error2("read error", name);

    /*
     * Two archive formats, told apart by the magic and differing only
     * in the member header.  ar(1) writes the v7 one and is becoming
     * the librarian here; the whitesmiths one is what wslib wrote and
     * what every library on disk still is.
     *
     * They start the same way - fourteen bytes of name - so only the
     * rest of the header, the way the end is found, and the padding
     * are per-format.
     */
    magic16 = buf[0] | (buf[1] << 8);
    if (magic16 == AR_MAGIC)
        v7 = 0;
    else if (magic16 == V7_MAGIC)
        v7 = 1;
    else
        error2("bad archive magic", name);

    if (verbose) {
        ldfmt_out("scanning %s archive %s\n", v7 ? "v7" : "ws", name);
    }

    /*
     * EVERY ARCHIVE HAS AN INDEX.  ar writes one whenever it writes an
     * archive and maintains it through delete, move and quick-append,
     * and its offsets are three bytes, so there is no size at which it
     * declines - sixteen megabytes is past anything this machine can
     * hold, let alone link.
     *
     * So an archive without an index is not a slower kind of archive,
     * it is a broken one, and saying so is better than quietly taking
     * an hour to do what should take a moment.
     *
     * What used to be here was the walk: open every member in turn,
     * read its whole symbol table, ask whether it defined anything
     * still wanted, and go round again because a member taken can
     * want one already passed.  That is gone, and ar_needed with it.
     */
    count = ar_byindex(name, fp, v7);
    if (count < 0)
        error2("no symbol index in", name);

    /* the handle stays on the infile record; pass 2 still needs it */
    return count;
}

/*
 * Take members named by the archive's symbol index.
 *
 * The index is a member called __.SYMDEF and it is the first one -
 * see the long comment in ar.c for what is in it.  Two bytes of
 * count, then per symbol THREE bytes of offset and a NUL terminated
 * name, the offset naming the member's HEADER so a reader can seek
 * there and carry on as though it had walked to it.
 *
 * Three because two capped a usable archive at 64K and libc.a was
 * already 40K.  Three reaches 16M and still costs no long arithmetic
 * to assemble - a load and two shifts - which is the whole reason
 * this format is not v7's four.
 *
 * What this replaces is ar_needed(), which opens every member in the
 * archive and reads its whole symbol table to ask one question.  With
 * an index the question is asked of one member's worth of bytes read
 * once, and the members that are not wanted are never touched.
 *
 * Returns the number of members taken, or -1 for "no index here",
 * which is not an error: an archive from before this existed, or one
 * too big to index, is read the old way by the caller.
 *
 * The pass repeats while it keeps taking, for the same reason the
 * caller's loop does: a member pulled in can want something defined
 * by a member EARLIER in the index, which this pass has already gone
 * by.  Each repeat costs a walk of the index and no file reads at
 * all, so draining an archive this way is cheap where draining it by
 * ar_needed() is what made the linker slow.
 */
static long
read3(p)
unsigned char *p;
{
    return (long)(p[0] & 0xff)
         | ((long)(p[1] & 0xff) << 8)
         | ((long)(p[2] & 0xff) << 16);
}

int
ar_byindex(name, fp, v7)
char *name;
FILE *fp;
int v7;
{
    unsigned char hdr[26];
    char membername[16];
    long idxbase, idxend, pos;
    long base;
    unsigned short nsym, i;
    long memboff;
    char symname[64];
    int j, c, count, added;

    if (fseek(fp, 2L, SEEK_SET) != 0)
        return -1;
    if (fread(membername, 1, 14, fp) != 14)
        return -1;
    membername[14] = '\0';
    if (strcmp(membername, "__.SYMDEF") != 0)
        return -1;

    /* the index member's own length, per format */
    if (v7) {
        if (fread(hdr, 1, 12, fp) != 12)
            return -1;
        /*
         * Three bytes of the v7 size, which is four.  An index for a
         * 16M archive - the most ar will write one for - cannot need
         * the fourth, and reading three keeps this off long
         * arithmetic it does not need.
         */
        idxend = read3(&hdr[V7_SIZEOFF]);
        idxbase = 2 + V7_HDRSIZ;
    } else {
        if (fread(hdr, 1, 2, fp) != 2)
            return -1;
        idxend = hdr[0] | (hdr[1] << 8);
        idxbase = 2 + 16;
    }
    if (idxend < 2)
        return -1;
    idxend += idxbase;

    /*
     * Read from the file rather than into a buffer.
     *
     * The index is a few kilobytes - libc's is 253 symbols - and this
     * linker has sixty-four of them for everything.  Buffering it
     * would cost that much for as long as the archive is being
     * scanned, and for nothing: the passes below are few, stdio is
     * already buffering the reads, and the walk this replaces read
     * every member of the archive rather than every byte of one.
     */
    count = 0;
    do {
        added = 0;
        if (fseek(fp, idxbase, SEEK_SET) != 0)
            break;
        if (fread(hdr, 1, 2, fp) != 2)
            break;
        nsym = hdr[0] | (hdr[1] << 8);

        for (i = 0; i < nsym; i++) {
            if (ftell(fp) >= idxend)
                break;
            if (fread(hdr, 1, 3, fp) != 3)
                break;
            memboff = read3(hdr);
            for (j = 0; (c = getc(fp)) != EOF && c; ) {
                if (j < (int)sizeof(symname) - 1)
                    symname[j++] = c;
            }
            symname[j] = '\0';
            if (c == EOF)
                break;

            if (!is_undefined(symname))
                continue;

            /*
             * Wanted.  The place in the index has to be kept: the
             * member is read through the same handle, and the scan
             * carries on from here afterwards.
             */
            pos = ftell(fp);

            if (fseek(fp, memboff, SEEK_SET) != 0)
                break;
            if (fread(membername, 1, 14, fp) != 14)
                break;
            membername[14] = '\0';
            /*
             * The header is read to be sure it is there, not to learn
             * the length: read_ar_obj() works from the base and the
             * object's own header says how big it is.  A walk needs
             * the length to find the NEXT member; an index does not.
             */
            if (v7) {
                if (fread(hdr, 1, 12, fp) != 12)
                    break;
                base = memboff + V7_HDRSIZ;
            } else {
                if (fread(hdr, 1, 2, fp) != 2)
                    break;
                base = memboff + 16;
            }

            if (verbose)
                ldfmt_out("including %s(%s) [index]\n", name, membername);
            read_ar_obj(name, fp, base, membername);
            count++;
            added++;

            if (fseek(fp, pos, SEEK_SET) != 0)
                break;
        }
    } while (added);

    return count;
}

#ifdef DO_HITECH
/*
 * map Hi-Tech psect name to Whitesmith segment
 */
unsigned char
map_psect(psect)
char *psect;
{
    if (strcmp(psect, "text") == 0)
        return SEG_TEXT;
    if (strcmp(psect, "data") == 0)
        return SEG_DATA;
    if (strcmp(psect, "bss") == 0)
        return SEG_BSS;
    /* empty or unknown psect maps to absolute */
    return SEG_ABS;
}

/*
 * read string from file (null-terminated, max len-1 chars)
 */
int
read_str(fp, buf, maxlen)
FILE *fp;
char *buf;
int maxlen;
{
    int i;
    int c;
    for (i = 0; i < maxlen - 1; i++) {
        c = fgetc(fp);
        if (c == EOF || c == '\0') {
            buf[i] = '\0';
            return i;
        }
        buf[i] = c;
    }
    buf[i] = '\0';
    /* skip rest of string if truncated */
    while ((c = fgetc(fp)) != EOF && c != '\0')
        ;
    return i;
}

/*
 * read Hi-Tech object file
 */
void
read_ht_object(name)
char *name;
{
    struct object *obj;
    FILE *fp;
    unsigned char hdr[3];
    int reclen, rectype;
    long off, size;
    unsigned char *textbuf = NULL;
    unsigned char *databuf = NULL;
    unsigned short textsize = 0, textalloc = 0;
    unsigned short datasize = 0, dataalloc = 0;
    unsigned short bsssize = 0;
    struct ht_reloc *htrelocs = NULL;
    int htreloc_alloc = 0, nhtrelocs = 0;
    unsigned char cur_seg = SEG_TEXT;
    unsigned short cur_off = 0;

    fp = fopen(name, "rb");
    if (fp == NULL)
        error2("cannot open", name);

    fseek(fp, 0L, SEEK_END);
    size = ftell(fp);
    fseek(fp, 0L, SEEK_SET);

    obj = (struct object *)xalloc(sizeof(struct object));
    memset(obj, 0, sizeof(struct object));
    obj->name = name;
    obj->path = name;
    obj->fp = fp;
    obj->is_hitech = 1;

    if (Vflag)
        ldfmt_out("%s (HiTech)\n", name);

    /* add to object list */
    if (!objects) {
        objects = objects_tail = obj;
    } else {
        objects_tail->next = obj;
        objects_tail = obj;
    }

    /* parse records */
    off = 0;
    while (off < size - 3) {
        fseek(fp, (long)(off), SEEK_SET);
        if (fread(hdr, 1, 3, fp) != 3)
            break;

        reclen = hdr[0] | (hdr[1] << 8);
        rectype = hdr[2];
        off += 3;

        if (off + reclen > size)
            break;

        switch (rectype) {
        case HT_IDENT:
        case HT_PSECT:
        case HT_START:
            /* skip - not needed for linking */
            break;

        case HT_TEXT:
            if (reclen >= 5) {
                /* TEXT: 4-byte offset + psect name + data */
                unsigned long toff;
                char psect[64];
                int plen, dlen;
                unsigned char seg;
                unsigned short endoff;

                toff = read_word(fp);
                toff |= (unsigned long)read_word(fp) << 16;
                plen = read_str(fp, psect, 64);

                dlen = reclen - 4 - plen - 1;
                seg = map_psect(psect);
                cur_seg = seg;
                cur_off = (unsigned short)toff;

                /* collect data into appropriate buffer */
                if (seg == SEG_TEXT && dlen > 0) {
                    endoff = cur_off + dlen;
                    if (endoff > textsize) textsize = endoff;
                    if (endoff > textalloc) {
                        textalloc = endoff + 256;
                        textbuf = realloc(textbuf, textalloc);
                    }
                    fread(textbuf + cur_off, 1, dlen, fp);
                } else if (seg == SEG_DATA && dlen > 0) {
                    endoff = cur_off + dlen;
                    if (endoff > datasize) datasize = endoff;
                    if (endoff > dataalloc) {
                        dataalloc = endoff + 256;
                        databuf = realloc(databuf, dataalloc);
                    }
                    fread(databuf + cur_off, 1, dlen, fp);
                } else if (seg == SEG_BSS) {
                    endoff = cur_off + dlen;
                    if (endoff > bsssize) bsssize = endoff;
                }
            }
            break;

        case HT_RELOC:
            /* RELOC records apply to most recent TEXT segment */
            fseek(fp, (long)(off), SEEK_SET);
            {
                long rend = off + reclen;
                while (ftell(fp) < rend) {
                    unsigned short reloff;
                    unsigned char reltype;
                    char target[64];

                    reloff = read_word(fp);
                    reltype = read_byte(fp);
                    read_str(fp, target, 64);

                    /* grow reloc array if needed */
                    if (nhtrelocs >= htreloc_alloc) {
                        htreloc_alloc = htreloc_alloc ? htreloc_alloc * 2 : 32;
                        htrelocs = realloc(htrelocs,
                            htreloc_alloc * sizeof(struct ht_reloc));
                    }

                    /* record relocation */
                    htrelocs[nhtrelocs].offset = cur_off + reloff;
                    htrelocs[nhtrelocs].type = reltype;
                    htrelocs[nhtrelocs].seg = cur_seg;
                    strncpy(htrelocs[nhtrelocs].target, target, 15);
                    htrelocs[nhtrelocs].target[15] = '\0';
                    nhtrelocs++;
                }
            }
            break;

        case HT_SYMBOL:
            /* parse symbol record */
            fseek(fp, (long)(off), SEEK_SET);
            {
                long send = off + reclen;
                while (ftell(fp) < send) {
                    unsigned long val;
                    unsigned short flags;
                    char psect[64], symname[64];
                    unsigned char seg, type;

                    val = read_word(fp);
                    val |= (unsigned long)read_word(fp) << 16;
                    flags = read_word(fp);
                    read_str(fp, psect, 64);
                    read_str(fp, symname, 64);

                    if (symname[0] == '\0')
                        continue;

                    /* overflow check for 32->16 bit */
                    if (val > 0xFFFF && verbose) {
                        ldfmt_err("ld: warning: %s value truncated\n",
                                symname);
                    }

                    /* determine segment */
                    if ((flags & 0x0f) == 6) {
                        seg = SEG_EXT;  /* undefined/external */
                    } else if (flags & HT_F_ABS) {
                        seg = SEG_ABS;
                    } else {
                        seg = map_psect(psect);
                    }

                    /* construct type byte for WS compatibility */
                    type = 0;
                    if (flags & HT_F_GLOBAL)
                        type |= 0x08;  /* global flag */
                    switch (seg) {
                    case SEG_ABS:  type |= 4; break;
                    case SEG_TEXT: type |= 5; break;
                    case SEG_DATA: type |= 6; break;
                    case SEG_BSS:  type |= 7; break;
                    }

                    /* register symbol (only globals for now) */
                    if (flags & HT_F_GLOBAL) {
                        sym_define(symname, (unsigned short)val, seg, type, obj);
                    }

                    if (verbose > 1) {
                        ldfmt_out("  %s: val=0x%04x seg=%s%s\n",
                               symname, (unsigned short)val,
                               wsSegNames[seg],
                               (flags & HT_F_GLOBAL) ? " global" : "");
                    }
                }
            }
            break;

        case HT_END:
            goto done_parsing;
        }

        off += reclen;
    }

done_parsing:
    /* store collected data in object */
    obj->ht_text = textbuf;
    obj->ht_data = databuf;
    obj->text_size = textsize;
    obj->data_size = datasize;
    obj->bss_size = bsssize;
    obj->ht_relocs = htrelocs;
    obj->ht_nrelocs = nhtrelocs;

    /* close file - data is now in memory buffers */
    fclose(fp);
    obj->fp = NULL;

    if (verbose) {
        ldfmt_out("%s: text=%d data=%d bss=%d relocs=%d\n",
               name, textsize, datasize, bsssize, nhtrelocs);
    }
}

/*
 * read Hi-Tech object from memory buffer (library member)
 */
void
read_ht_ar_obj(arname, fp, base, msize, membername)
char *arname;
FILE *fp;
long base;
long msize;
char *membername;
{
    struct object *obj;
    unsigned char hdr[3];
    int reclen, rectype;
    long off, endpos;
    unsigned char *textbuf = NULL;
    unsigned char *databuf = NULL;
    unsigned short textsize = 0, textalloc = 0;
    unsigned short datasize = 0, dataalloc = 0;
    unsigned short bsssize = 0;
    struct ht_reloc *htrelocs = NULL;
    int htreloc_alloc = 0, nhtrelocs = 0;
    unsigned char cur_seg = SEG_TEXT;
    unsigned short cur_off = 0;
    char *fullname;

    /* create "archive(member)" name */
    fullname = xalloc(strlen(arname) + strlen(membername) + 3);
    ldfmt_sprintf(fullname, "%s(%s)", arname, membername);

    obj = (struct object *)xalloc(sizeof(struct object));
    memset(obj, 0, sizeof(struct object));
    obj->name = fullname;
    obj->path = arname;
    obj->fp = fp;
    obj->file_base = base;
    obj->is_hitech = 1;

    if (Vflag)
        ldfmt_out("%s (HiTech)\n", fullname);

    /* add to object list */
    if (!objects) {
        objects = objects_tail = obj;
    } else {
        objects_tail->next = obj;
        objects_tail = obj;
    }

    endpos = base + msize;
    off = base;

    /* parse records */
    while (off < endpos - 3) {
        fseek(fp, (long)(off), SEEK_SET);
        if (fread(hdr, 1, 3, fp) != 3)
            break;

        reclen = hdr[0] | (hdr[1] << 8);
        rectype = hdr[2];
        off += 3;

        if (off + reclen > endpos)
            break;

        switch (rectype) {
        case HT_IDENT:
        case HT_PSECT:
        case HT_START:
            break;

        case HT_TEXT:
            if (reclen >= 5) {
                unsigned long toff;
                char psect[64];
                int plen, dlen;
                unsigned char seg;
                unsigned short endoff;

                toff = read_word(fp);
                toff |= (unsigned long)read_word(fp) << 16;
                plen = read_str(fp, psect, 64);

                dlen = reclen - 4 - plen - 1;
                seg = map_psect(psect);
                cur_seg = seg;
                cur_off = (unsigned short)toff;

                if (seg == SEG_TEXT && dlen > 0) {
                    endoff = cur_off + dlen;
                    if (endoff > textsize) textsize = endoff;
                    if (endoff > textalloc) {
                        textalloc = endoff + 256;
                        textbuf = realloc(textbuf, textalloc);
                    }
                    fread(textbuf + cur_off, 1, dlen, fp);
                } else if (seg == SEG_DATA && dlen > 0) {
                    endoff = cur_off + dlen;
                    if (endoff > datasize) datasize = endoff;
                    if (endoff > dataalloc) {
                        dataalloc = endoff + 256;
                        databuf = realloc(databuf, dataalloc);
                    }
                    fread(databuf + cur_off, 1, dlen, fp);
                } else if (seg == SEG_BSS) {
                    endoff = cur_off + dlen;
                    if (endoff > bsssize) bsssize = endoff;
                }
            }
            break;

        case HT_RELOC:
            fseek(fp, (long)(off), SEEK_SET);
            {
                long rend = off + reclen;
                while (ftell(fp) < rend) {
                    unsigned short reloff;
                    unsigned char reltype;
                    char target[64];

                    reloff = read_word(fp);
                    reltype = read_byte(fp);
                    read_str(fp, target, 64);

                    if (nhtrelocs >= htreloc_alloc) {
                        htreloc_alloc = htreloc_alloc ? htreloc_alloc * 2 : 32;
                        htrelocs = realloc(htrelocs,
                            htreloc_alloc * sizeof(struct ht_reloc));
                    }

                    htrelocs[nhtrelocs].offset = cur_off + reloff;
                    htrelocs[nhtrelocs].type = reltype;
                    htrelocs[nhtrelocs].seg = cur_seg;
                    strncpy(htrelocs[nhtrelocs].target, target, 15);
                    htrelocs[nhtrelocs].target[15] = '\0';
                    nhtrelocs++;
                }
            }
            break;

        case HT_SYMBOL:
            fseek(fp, (long)(off), SEEK_SET);
            {
                long send = off + reclen;
                while (ftell(fp) < send) {
                    unsigned long val;
                    unsigned short flags;
                    char psect[64], symname[64];
                    unsigned char seg, type;

                    val = read_word(fp);
                    val |= (unsigned long)read_word(fp) << 16;
                    flags = read_word(fp);
                    read_str(fp, psect, 64);
                    read_str(fp, symname, 64);

                    if (symname[0] == '\0')
                        continue;

                    if ((flags & 0x0f) == 6) {
                        seg = SEG_EXT;
                    } else if (flags & HT_F_ABS) {
                        seg = SEG_ABS;
                    } else {
                        seg = map_psect(psect);
                    }

                    type = 0;
                    if (flags & HT_F_GLOBAL)
                        type |= 0x08;
                    switch (seg) {
                    case SEG_ABS:  type |= 4; break;
                    case SEG_TEXT: type |= 5; break;
                    case SEG_DATA: type |= 6; break;
                    case SEG_BSS:  type |= 7; break;
                    }

                    if (flags & HT_F_GLOBAL) {
                        sym_define(symname, (unsigned short)val, seg, type, obj);
                    }
                }
            }
            break;

        case HT_END:
            goto done_ar;
        }

        off += reclen;
    }

done_ar:
    obj->ht_text = textbuf;
    obj->ht_data = databuf;
    obj->text_size = textsize;
    obj->data_size = datasize;
    obj->bss_size = bsssize;
    obj->ht_relocs = htrelocs;
    obj->ht_nrelocs = nhtrelocs;

    /* don't store fp - library manages it, data is in memory */
    obj->fp = NULL;

    if (verbose) {
        ldfmt_out("%s: text=%d data=%d bss=%d relocs=%d\n",
               fullname, textsize, datasize, bsssize, nhtrelocs);
    }
}

/*
 * check if Hi-Tech library module defines any currently undefined symbol
 * reads from symbol directory in library header
 */
int
ht_ar_needed(fp, symoff, symcnt)
FILE *fp;
long symoff;
int symcnt;
{
    int i;
    unsigned char symflag;
    char symname[64];

    fseek(fp, (long)(symoff), SEEK_SET);

    for (i = 0; i < symcnt; i++) {
        symflag = fgetc(fp);

        /* read symbol name */
        read_str(fp, symname, 64);

        /* check if this is a defined symbol that we need */
        if (symflag == HT_SYM_DEF || symflag == HT_SYM_COMMON) {
            if (is_undefined(symname)) {
                if (verbose) {
                    ldfmt_out("  %s satisfies undefined\n", symname);
                }
                return 1;
            }
        }
    }
    return 0;
}

/*
 * process Hi-Tech library file
 * returns number of modules included
 */
int
read_ht_ar(name)
char *name;
{
    FILE *fp;
    unsigned char buf[16];
    unsigned short sym_size, num_mods;
    long symoff, modoff;
    int i, count = 0;

    fp = fopen(name, "rb");
    if (fp == NULL)
        error2("cannot open", name);

    /* read library header */
    if (fread(buf, 1, 4, fp) != 4)
        error2("read error", name);

    sym_size = buf[0] | (buf[1] << 8);
    num_mods = buf[2] | (buf[3] << 8);

    if (verbose) {
        ldfmt_out("scanning HiTech library %s: %d modules\n", name, num_mods);
    }

    modoff = 4 + sym_size;  /* module data starts after symbol directory */
    symoff = 4;             /* symbol directory starts after header */

    /* scan each module */
    for (i = 0; i < num_mods; i++) {
#ifdef notdef
        unsigned short symSize;
#endif
		unsigned short symCnt;
        unsigned long moduleSize;
        char moduleName[256];
        long mod_symoff;
        int j;

        fseek(fp, (long)(symoff), SEEK_SET);
        if (fread(buf, 1, 12, fp) != 12)
            break;

#ifdef notdef
        symSize = buf[0] | (buf[1] << 8);
#endif
        symCnt = buf[2] | (buf[3] << 8);
        moduleSize = buf[4] | (buf[5] << 8) |
                     ((unsigned long)buf[6] << 16) |
                     ((unsigned long)buf[7] << 24);
        symoff += 12;

        /* read module name */
        read_str(fp, moduleName, 256);
        symoff += strlen(moduleName) + 1;

        mod_symoff = symoff;  /* remember symbol entries offset */

        /* check if this module is needed */
        if (ht_ar_needed(fp, mod_symoff, symCnt)) {
            if (verbose) {
                ldfmt_out("including %s(%s)\n", name, moduleName);
            }
            read_ht_ar_obj(name, fp, modoff, moduleSize, moduleName);
            count++;
        }

        /* skip past symbol entries */
        fseek(fp, (long)(mod_symoff), SEEK_SET);
        for (j = 0; j < symCnt; j++) {
            fgetc(fp);  /* flags */
            while (fgetc(fp) != '\0')  /* name */
                ;
        }
        symoff = ftell(fp);

        modoff += moduleSize;
    }

    /* always close - objects have data in memory buffers */
    fclose(fp);

    return count;
}

#endif /* DO_HITECH */

/*
 * Pass 1: assign segment addresses to each object
 */

/*
 * How much of this object's bss was taken away below a given offset.
 * The offset is as it was in the object; the ranges are in order.
 */
unsigned short
bss_shift(obj, off)
struct object *obj;
unsigned short off;
{
    struct bssexc *e;
    unsigned short n = 0;

    for (e = obj->exc; e; e = e->next)
        if (off >= e->off + e->len)
            n += e->len;
    return n;
}

/*
 * MERGE THE UNINITIALISED GLOBALS.
 *
 * A header of this vintage writes "struct user u;" and every file
 * that includes it defines it, so forty objects each carry their own
 * u.  They are one object, and the C of the day expected the linker
 * to say so: the first definition wins the address and the rest are
 * that same storage under that same name.
 *
 * Merging the addresses alone is not enough - the image would still
 * carry thirty-nine copies of everything the headers declare.  The
 * bytes come back too: each later object has the range cut out of its
 * bss and everything above it moves down, which is what exc records
 * and bss_shift answers questions about.  Two objects of 1K, sharing
 * 500 bytes of one name, come to 1500 and not 2000.
 *
 * Sizes have to agree.  Two objects that disagree about how big u is
 * were compiled against different headers, and merging them would lay
 * one file's idea of the layout over another's.  That is said out
 * loud rather than resolved.
 *
 * A symbol's size is the distance to whatever comes next, which is
 * why asz names every byte of bss: .ebss closes the last one, and the
 * local symbol of a static stops an unreferenced one from being
 * folded into the global before it.
 */
void
bss_merge()
{
    struct object *obj;
    struct symbol *s;
    unsigned short *off;
    struct symbol **sym;
    int i, j, n;
    unsigned short base, shift;
    struct bssexc *e, **tail;
    int phase;
    unsigned short maxsyms;

    /*
     * ONE SET OF SCRATCH BUFFERS FOR THE WHOLE FUNCTION, sized to the
     * largest object.  These used to be allocated inside the loop, so
     * once per object per phase - 126 allocations linking cpp - out of
     * an allocator that never gives anything back.  They held 12,612
     * bytes by the end, more than the symbols and more than twice the
     * per-object index maps, and every one of them was dead the moment
     * its object's iteration finished.
     *
     * They are working state for sorting one object's bss symbols by
     * offset.  Nothing in them outlives the loop body, so nothing has
     * to be kept: the buffers are reused, and only the largest object
     * decides how big they are.
     */
    maxsyms = 0;
    for (obj = objects; obj; obj = obj->next) {
        if (obj->num_syms > maxsyms)
            maxsyms = obj->num_syms;
    }
    if (maxsyms == 0)
        return;

    off = (unsigned short *)xalloc(maxsyms * sizeof(*off));
    sym = (struct symbol **)xalloc(maxsyms * sizeof(*sym));

    /*
     * Two passes over the objects.  The first records, for every bss
     * symbol, how big the object that DEFINES it says it is; the
     * second merges the duplicates and checks them against that.
     *
     * They cannot be one pass.  The object that defines a symbol is
     * not necessarily the first one the link reaches - norm.o defines
     * szq and cfold.o only refers to it, but cfold.o is read first -
     * so a single pass compares a duplicate against a size nobody has
     * filled in yet, and calls a 2888-byte array a disagreement with
     * zero.
     */
    for (phase = 0; phase < 2; phase++)
    for (obj = objects; obj; obj = obj->next) {
        if (obj->num_syms == 0)
            continue;
        base = obj->text_size + obj->data_size;   /* asz biases by this */

        n = 0;
        for (i = 0; i < obj->num_syms; i++) {
            s = obj->symtab[i];
            if (!s || obj->symseg[i] != SEG_BSS)
                continue;
            off[n] = obj->symval[i] - base;
            sym[n] = s;
            n++;
        }
        for (i = 1; i < n; i++) {                  /* by offset */
            unsigned short t = off[i];
            struct symbol *ts = sym[i];

            for (j = i; j > 0 && t < off[j - 1]; j--) {
                off[j] = off[j - 1];
                sym[j] = sym[j - 1];
            }
            off[j] = t;
            sym[j] = ts;
        }
        tail = &obj->exc;
        shift = 0;
        for (i = 0; i < n; i++) {
            unsigned short z = (i + 1 < n) ? off[i + 1] - off[i]
                                 : obj->bss_size - off[i];

            s = sym[i];
            if (!(s->type & 0x08) || s->obj == obj) {
                /* ours: it says how big the thing is, and on the
                 * second pass it moves down by what went before it */
                if (phase == 0) {
                    if (s->type & 0x08)
                        s->size = z;
                } else {
                    s->value -= shift;
                }
                continue;
            }
            if (phase == 0)
                continue;
            /*
             * No storage of its own here, so there is nothing to take
             * back and nothing to disagree about - two symbols at one
             * offset, which is what a zero-length delta means.  The
             * address still merges; that happened in sym_define.
             */
            if (z == 0)
                continue;
            if (s->size != z) {
                ldfmt_err(
                    "ld: %s is %u bytes in %s but %u in %s\n",
                    s->name, s->size, s->obj ? s->obj->name : "?",
                    z, obj->name);
                lddie();
            }
            e = (struct bssexc *)xalloc(sizeof(*e));
            e->off = off[i];
            e->len = z;
            e->next = 0;
            *tail = e;
            tail = &e->next;
            shift += z;
        }
        if (phase == 1) {
            if (shift && verbose)
                ldfmt_out("%s: %u bytes of bss merged away\n",
                       obj->name, shift);
            obj->bss_size -= shift;
        }
    }
}

/*
 * lookup symbol by name among the image's answers
 */
struct abssym *
abs_lookup(name)
char *name;
{
    struct abssym *a;

    for (a = abssyms; a; a = a->next)
        if (strcmp(a->name, name) == 0)
            return a;
    return 0;
}

/*
 * -A<image>: read the symbol table of an image that is linked already.
 *
 * The image is in the same object format its own inputs are, so this is
 * a header read and a walk: HDR_SIZE + text + data to the entries, then
 * symtab_size bytes of value(2) type(1) name(symlen).  Every global
 * entry - type bit 0x08 - becomes an answer.  The local entries are the
 * names an -r fold was linked from, and no relocation refers to them.
 *
 * The value is taken as it stands: it is the address the image's own
 * link assigned, and the image does not move, so there is nothing to
 * add and no segment to keep.  decode_seg is not used for the same
 * reason it exists - it folds segments under -Sdata, and a folded
 * answer is no longer the address.
 */
void
read_abssyms(name)
char *name;
{
    FILE *fp;
    struct abssym *a;
    struct symbol *s;
    unsigned char magic, config, type;
    unsigned short symtab_size, text_size, data_size, val;
    int symlen, nsyms, i;
    char symname[16];

    fp = fopen(name, "rb");
    if (fp == NULL)
        error2("cannot open", name);

    magic = read_byte(fp);
    if (magic != MAGIC)
        error2("not an object file", name);

    config = read_byte(fp);
    symlen = (config & CONF_SYMASK) * 2 + 1;
    symtab_size = read_word(fp);
    text_size = read_word(fp);
    data_size = read_word(fp);

    if (symtab_size == 0)
        error2("no symbol table in", name);

    fseek(fp, (long)(HDR_SIZE + text_size + data_size), SEEK_SET);

    nsyms = symtab_size / (symlen + 3);
    for (i = 0; i < nsyms; i++) {
        val = read_word(fp);
        type = read_byte(fp);
        fread(symname, 1, symlen, fp);
        symname[symlen] = '\0';

        if ((type & 0x08) == 0)
            continue;                   /* local: nothing refers to it */

        /*
         * A name the object under link defines too.  The object's
         * definition wins, and saying so is how a driver that is still
         * in the kernel shows up.
         */
        s = sym_lookup(symname);
        if (s && s->seg != SEG_EXT)
            ldfmt_err("ld: -A: %s: the module defines this too\n",
                    symname);

        a = (struct abssym *)permalloc(sizeof(struct abssym) + symlen);
        strcpy(a->name, symname);
        a->value = val;
        /*
         * Keep the calling-convention bits.  A driver module calls
         * into the resident image through an -A answer, and without
         * them its marked call has nothing to check against.
         */
        a->abi = type & (SF_ARG8 | SF_RET8);
        a->next = abssyms;
        abssyms = a;
    }
    fclose(fp);
}

static void
lnk_vals(vals)
unsigned short *vals;
{
    vals[LSYM_LTEXT] = text_base;
    vals[LSYM_HTEXT] = text_base + total_text;
    vals[LSYM_LDATA] = data_base;
    vals[LSYM_HDATA] = data_base + total_data;
    vals[LSYM_LBSS]  = bss_base;
    vals[LSYM_HBSS]  = bss_base + total_bss;
}

void
pass1_layout()
{
    struct object *obj;
    struct symbol *s;

    bss_merge();

    /*
     * Mark placed objects: a -r object whose header records absolute
     * segment addresses.  The assembler writes textoff=0 and
     * dataoff=text_size, so anything else means "linked once already,
     * at these addresses".  A data-only -r link (text_base 0) has
     * textoff=0 too, which is why the dataoff half matters.
     */
    for (obj = objects; obj; obj = obj->next)
        obj->placed = !(obj->hdr_text_off == 0 &&
                        obj->hdr_data_off == obj->text_size);

    /*
     * assign segment offsets to each object.  Placed objects go at the
     * absolute addresses their -r header recorded; everyone else packs
     * contiguously, as before.
     */
    for (obj = objects; obj; obj = obj->next) {
        if (obj->placed) {
            if (obj->hdr_text_off == 0) {
                /* A -Tdata-only -r link left the text at 0: it is
                 * relative, not absolute, so pack it into the main text
                 * like any other object.  The data's file offset is
                 * 16 + text_size, so the size must survive. */
                obj->text_off = text_pos;
                text_pos += obj->text_size;
            } else {
                obj->text_off = obj->hdr_text_off - text_base;
            }
            obj->data_off = 0;      /* filled in once data_base is known */
            obj->bss_off = 0;
        } else if (seg_fold == SEG_DATA) {
            /* fold every section into data, [text][data][bss] per object */
            obj->text_off = data_pos;
            obj->data_off = data_pos + obj->text_size;
            obj->bss_off = data_pos + obj->text_size + obj->data_size;
            data_pos += obj->text_size + obj->data_size + obj->bss_size;
        } else if (seg_fold == SEG_TEXT) {
            /* fold every section into text, [text][data][bss] per object */
            obj->text_off = text_pos;
            obj->data_off = text_pos + obj->text_size;
            obj->bss_off = text_pos + obj->text_size + obj->data_size;
            text_pos += obj->text_size + obj->data_size + obj->bss_size;
        } else if (high_flag && !rflag && obj->text_size == 0 &&
                   obj->data_size > 0 && obj->bss_size == 0) {
            /* A data-only object that was not placed, in a final link:
             * the -r -Sdata fold of init-only code.  Park it after bss,
             * in the region the kernel reclaims, rather than in the
             * regular data segment.  obj->data_off holds the high-
             * relative offset for now; the real offset is added below
             * once total_data/total_bss are known. */
            obj->text_off = 0;
            obj->data_off = high_pos;
            obj->bss_off = 0;
            high_pos += obj->data_size;
        } else {
            obj->text_off = text_pos;
            obj->data_off = data_pos;
            obj->bss_off = bss_pos;

            text_pos += obj->text_size;
            data_pos += obj->data_size;
            bss_pos += obj->bss_size;
        }

        if (verbose) {
            ldfmt_out("%s: text@0x%04x data@0x%04x bss@0x%04x%s\n",
                   obj->name, obj->text_off, obj->data_off, obj->bss_off,
                   obj->placed ? " (placed)" : "");
        }
    }

    total_text = text_pos;
    total_data = data_pos;
    total_bss = bss_pos;

    /*
     * Now that total_data and total_bss are known, the data-only objects
     * parked after bss get their real offsets: _ebss (= data_base +
     * total_data + total_bss) plus their high-relative offset.  Only in
     * a plain link - under -r or -Sdata/-Stext there is no separate bss
     * to park anything after.
     */
    if (high_flag && !rflag && !seg_fold)
        for (obj = objects; obj; obj = obj->next)
            if (obj->text_size == 0 && obj->data_size > 0 &&
                obj->bss_size == 0 && !obj->placed)
                obj->data_off += total_data + total_bss;

    /*
     * data and bss bases are absolute addresses, like text_base.  When
     * neither was given, data follows the text and bss follows the data -
     * the ordinary layout.  An explicit -Tdata/-Tbss is used as-is, which
     * is how upm loads its CCP at 0x0100 below the text.
     */
    if (!data_set)
        data_base = text_base + total_text;
    if (!bss_set)
        bss_base = data_base + total_data;

    /*
     * Now that data_base is fixed, resolve the placed objects' data and
     * bss offsets and widen the totals so the segments span them.  A
     * placed object's bss rides just after its own data, in the gap the
     * -r link left at the object's own address rather than in the bss
     * segment the packed objects built.
     */
    for (obj = objects; obj; obj = obj->next) {
        unsigned short end;

        if (!obj->placed)
            continue;
        obj->data_off = obj->hdr_data_off - data_base;
        obj->bss_off = obj->data_off + obj->data_size;

        /* A data-only placed object (hdr_text_off 0) has no text, and
         * text_off wraps to a huge value when text_base is nonzero;
         * its (empty) text must not widen the segment.  Same for an
         * empty data segment. */
        if (obj->text_size != 0) {
            end = obj->text_off + obj->text_size;
            if (end > total_text)
                total_text = end;
        }
        if (obj->data_size != 0) {
            end = obj->data_off + obj->data_size;
            if (end > total_data)
                total_data = end;
        }
    }

    /*
     * A placed object's bss is not in the file.  copy_segment never
     * writes bss, and the resident bss is folded into the data stream
     * on purpose (see the header write below), but folding this one
     * would put its zeros back in front of the loader, which is the
     * whole thing the placed object's bss is there to avoid.  It rides
     * just after its own data instead, and the header reports it so
     * whoever clears bss knows where it is.
     */
    for (obj = objects; obj; obj = obj->next) {
        unsigned short bend;

        if (!obj->placed)
            continue;
        bend = obj->data_off + obj->data_size + obj->bss_size;
        if (bend > total_data && bend - total_data > placed_bss)
            placed_bss = bend - total_data;
    }

    /* find linker-defined symbols and save original offsets BEFORE resolution */
    {
        int i;
        for (i = 0; i < LSYM_COUNT; i++) {
            s = sym_lookup(lnksyms[i].name);
            if (s && s->seg == SEG_DATA && s->obj) {
                lnksyms[i].obj = s->obj;
                /* original value is text_size + data_offset */
                lnksyms[i].off = s->value - s->obj->text_size;
            }
        }
    }

    /* now resolve all symbol addresses */
    {
    int undef_count = 0;
    for (s = symbols; s; s = s->next) {
        if (s->seg == SEG_EXT) {
            struct abssym *a;

            /*
             * -A: the image is linked already, so its answer is the
             * value, and SEG_ABS is what says so - it is what keeps the
             * object's own placement from being added to it below.
             * Only symbols still undefined get here, so anything the
             * object defines has already won.
             */
            a = abs_lookup(s->name);
            if (a) {
                s->value = a->value;
                s->seg = SEG_ABS;
                s->type |= a->abi;
                continue;
            }
            /* -r emits a relocatable object for a later link, so an
             * extern still undefined here is expected and is not worth
             * reporting; the final link is what names and fails on it. */
            if (!rflag)
                ldfmt_err("ld: undefined symbol: %s\n", s->name);
            undef_count++;
            continue;
        }
        if (s->seg == SEG_ABS)
            continue;

        /* adjust value based on object's segment offset.  A placed
         * object's symbols were resolved to absolute addresses by the
         * -r link that produced it, so they are left alone. */
        if (s->obj && !s->obj->placed) {
            if (s->seg == SEG_TEXT)
                s->value = text_base + s->obj->text_off + s->value;
            else if (s->seg == SEG_DATA)
                s->value = data_base + s->obj->data_off +
                           (s->value - s->obj->text_size);
            else if (s->seg == SEG_BSS)
                s->value = bss_base + s->obj->bss_off +
                           (s->value - s->obj->text_size - s->obj->data_size);
        }

        if (verbose > 1) {
            ldfmt_out("resolved %s = 0x%04x\n", s->name, s->value);
        }
    }
    if (undef_count && !rflag)
        lddie();
    }

    /* set linker symbol values and change to absolute */
    {
        unsigned short vals[LSYM_COUNT];
        int i;

        lnk_vals(vals);

        for (i = 0; i < LSYM_COUNT; i++) {
            s = sym_lookup(lnksyms[i].name);
            if (s) {
                s->value = vals[i];
                s->seg = SEG_ABS;
                if (verbose)
                    ldfmt_out("%s = 0x%04x\n", lnksyms[i].name, vals[i]);
            }
        }
    }
}

/*
 * find symbol index in output symbol table
 */
int
findSymIdx(sym)
struct symbol *sym;
{
    struct symbol *s;
    int idx = 0;
    for (s = symbols; s; s = s->next, idx++) {
        if (s == sym)
            return idx;
    }
    return -1;
}

/*
 * write one relocation to fp, bump-encoded against *lastp, which is
 * advanced past it.  Shared by the in-memory writer and the spill.
 */
static void
put_reloc(fp, offset, sym, seg, hilo, lastp)
FILE *fp;
unsigned short offset;
struct symbol *sym;
unsigned char seg;
unsigned char hilo;
int *lastp;
{
    int bump = offset - *lastp;

    wsEncBump(fp, bump);
    if (sym) {
        int idx = findSymIdx(sym);
        wsEncReloc(fp, -1, idx, hilo);
    } else {
        wsEncReloc(fp, seg, 0, hilo);
    }
    *lastp = offset + (hilo ? 1 : 2);
}

/*
 * Move a stream's accumulated nodes to a temp file and free them, so
 * the rest of the link no longer pays for them.  The file is written
 * through the shared wsEnc* encoder and copied back out at the end.
 *
 * The native side cannot just fopen() it.  This runs exactly when the
 * heap is gone, and fopen's freopen would ask _bufallo for a BUFSIZ
 * buffer - with sbrk, which has just begun to refuse.  free() puts the
 * nodes back on malloc's list but never retracts the break, so that
 * freshly freed memory cannot satisfy the sbrk.  Instead the descriptor
 * is made with raw syscalls and driven through an unbuffered FILE:
 * _base is NULL, which _flsbuf and _filbuf both read as "write (or
 * read) straight through", so wsEnc* needs no buffer at all.
 */
static void
reloc_spill(rs)
struct relstream *rs;
{
    char name[32];
    struct outreloc *r, *next;

#ifdef CPM
    ldfmt_sprintf(name, rs == &text_relocs ? "LD$$$T.TMP" : "LD$$$D.TMP");
#else
    ldfmt_sprintf(name, "/tmp/ld%d.%c", getpid(),
            rs == &text_relocs ? 't' : 'd');
#endif

    rs->fp = fopen(name, "w+b");
    if (rs->fp == NULL)
        error2("cannot create", name);
#ifndef CPM
    unlink(name);
#endif

    rs->last = 0;
    for (r = rs->list; r; r = next) {
        put_reloc(rs->fp, r->offset, r->sym, r->seg, r->hilo, &rs->last);
        next = r->next;
        free(r);
    }
    rs->list = rs->tail = 0;
}

/*
 * add one relocation to a stream: into its in-memory list while a node
 * fits, straight to the temp file once it has spilled.
 */
static void
add_reloc(rs, offset, sym, seg, hilo)
struct relstream *rs;
unsigned short offset;
struct symbol *sym;
unsigned char seg;
unsigned char hilo;
{
    if (rs->fp == NULL) {
        struct outreloc *r =
            (struct outreloc *)__malloc(sizeof(struct outreloc));

        if (r == NULL) {
            /* out of room: spill what is here and stream the rest */
            reloc_spill(rs);
            put_reloc(rs->fp, offset, sym, seg, hilo, &rs->last);
            return;
        }
        r->offset = offset;
        r->sym = sym;
        r->seg = seg;
        r->hilo = hilo;
        r->next = NULL;
        if (rs->tail)
            rs->tail->next = r;
        else
            rs->list = r;
        rs->tail = r;
        return;
    }
    put_reloc(rs->fp, offset, sym, seg, hilo, &rs->last);
}

/*
 * write a relocation stream out: the temp file is copied through, or
 * the in-memory list is encoded now.  Either way the terminator follows.
 */
static void
write_relocs(rs)
struct relstream *rs;
{
    if (rs->fp) {
        unsigned char buf[512];
        int n;

        if (fflush(rs->fp) != 0 || fseek(rs->fp, 0L, SEEK_SET) != 0)
            error("seek error");
        while ((n = fread(buf, 1, sizeof(buf), rs->fp)) > 0)
            if (fwrite(buf, 1, n, outfp) != n)
                error("write error");
        fclose(rs->fp);
    } else {
        struct outreloc *r;
        int last = 0;

        for (r = rs->list; r; r = r->next)
            put_reloc(outfp, r->offset, r->sym, r->seg, r->hilo, &last);
    }
    wsEndReloc(outfp);
}

/*
 * apply relocations to segment data
 * reloc_off: file offset of relocation table
 * buf: segment data buffer
 * seg_size: size of segment
 * seg_base: base address adjustment for this object's segment
 * is_text: 1 for text segment, 0 for data segment (for -r reloc collection)
 */
/*
 * The segment being relocated, reached one byte at a time.
 *
 * There are two ways to hold it.  If the whole segment fits in memory
 * it is read in, patched, and written once - one read and one write,
 * which is what a link on a machine with room should cost.  If it does
 * not fit, the raw bytes are copied to the output first and patched
 * where they lie, through a window that is written back when it moves.
 *
 * Both look the same to apply_relocs, which is the point: the
 * relocation logic is delicate and there is only one copy of it.  The
 * memory case is simply a window as big as the segment, and the
 * fallback is a write-back cache that spills.
 *
 * Relocation positions only ever move forward - the stream is a series
 * of bumps along the segment - so one window is enough and it is never
 * asked to go back.
 */
#define WINSZ 512

static unsigned char *segbuf;       /* whole segment, or 0 when spilled */
static unsigned char winbuf[WINSZ];
static FILE *winfp;                 /* what the window is a window onto */
static long winbase = -1;           /* file offset of winbuf[0] */
static long winlo, winhi;           /* the segment, so a short window */
static int winlen, windirty;        /* cannot write past the end of it */

static void
winflush()
{
    if (winbase >= 0 && windirty) {
        if (fseek(winfp, winbase, SEEK_SET) != 0)
            error("seek error");
        if (fwrite(winbuf, 1, winlen, winfp) != winlen)
            error("write error");
    }
    windirty = 0;
}

static void
winload(off)
long off;
{
    long start;

    if (winbase >= 0 && off >= winbase && off < winbase + winlen)
        return;
    winflush();
    start = off - ((off - winlo) & (WINSZ - 1));
    winlen = WINSZ;
    if (start + winlen > winhi)
        winlen = (int)(winhi - start);
    if (fseek(winfp, start, SEEK_SET) != 0)
        error("seek error");
    if (fread(winbuf, 1, winlen, winfp) != winlen)
        error("read error");
    winbase = start;
}

static unsigned char
bget(pos)
unsigned pos;
{
    if (segbuf)
        return segbuf[pos];
    winload(winlo + pos);
    return winbuf[winlo + pos - winbase];
}

static void
bput(pos, v)
unsigned pos;
unsigned char v;
{
    if (segbuf) {
        segbuf[pos] = v;
        return;
    }
    winload(winlo + pos);
    winbuf[winlo + pos - winbase] = v;
    windirty = 1;
}

void
apply_relocs(obj, reloc_off, seg_size, seg_base, is_text, in_text, reloc_base)
struct object *obj;
long reloc_off;
unsigned seg_size;
unsigned short seg_base;
int is_text;
int in_text;                    /* this is the object's text section */
unsigned short reloc_base;      /* offset to add to pos for -r relocations */
{
    unsigned pos = 0;
    unsigned char b;
    int bump, idx;
    unsigned short val, add;
    struct symbol *s;
    int need_reloc;     /* for -r: does this reloc need to be preserved? */
    int bssrel;         /* addend is a bss offset, so merging moves it */
    unsigned char outseg;
    int hilo;           /* 0=word, 1=lo, 2=hi */
    int size;           /* relocation size: 2 for word, 1 for lo/hi */

    fseek(obj->fp, (long)(reloc_off), SEEK_SET);

    while (1) {
        b = read_byte(obj->fp);
        if (b == 0) break;  /* end of relocs */

        /* decode bump */
        if (b < 32) {
            bump = b;
        } else if (b < 64) {
            bump = ((b - 32) << 8) + read_byte(obj->fp) + 32;
        } else {
            /* control byte - determine relocation type */
            add = 0;
            need_reloc = 0;
            bssrel = 0;
            s = NULL;
            outseg = 0;
            hilo = 0;

            /* segment relocations: 0x40-0x4f range */
            if (b >= 0x40 && b < 0x50) {
                unsigned char kind = b & ~3;

                hilo = b & 3;
                if (kind == 0x44) {
                    /* -r preserves the relocation, so the operand must
                     * stay relative to the output segment; adding the
                     * base here would be applied again on the final
                     * link.  Under -Sdata/-Stext the section is folded
                     * into the other segment, so its base moves there. */
                    add = rflag ? obj->text_off
                         : (seg_fold == SEG_DATA ? data_base : text_base)
                           + obj->text_off;
                    if (rflag) {
                        need_reloc = 1;
                        outseg = SEG_TEXT;
                    }
                } else if (kind == 0x48) {
                    add = rflag ? obj->data_off
                         : (seg_fold == SEG_TEXT ? text_base : data_base)
                           + obj->data_off;
                    if (rflag) {
                        need_reloc = 1;
                        outseg = SEG_DATA;
                    }
                } else if (kind == 0x4c) {
                    add = rflag ? obj->bss_off
                         : (seg_fold == SEG_DATA ? data_base :
                            seg_fold == SEG_TEXT ? text_base : bss_base)
                           + obj->bss_off;
                    bssrel = 1;
                    if (rflag) {
                        need_reloc = 1;
                        outseg = SEG_BSS;
                    }
                }
            } else if ((b >= 0x50 && b < 0xfc) || ((b & ~3) == 0xfc)) {
                int ext = (b & ~3) == 0xfc;

                /* symbol reference - low 2 bits are hilo */
                hilo = b & 3;
                if (!ext) {
                    idx = (b - 0x50) >> 2;
                } else {
                    b = read_byte(obj->fp);
                    if (b < 0x80) {
                        idx = b + 47 - 4;
                    } else {
                        idx = ((b - 0x80) << 8) + read_byte(obj->fp)
                              + 175 - 4;
                    }
                }
                if (idx < obj->num_syms) {
                    s = obj->symtab[idx];
                    if (hilo && s->obj == obj) {
                        /* hi/lo on symbol in same object: use segment base */
                        if (s->seg == SEG_TEXT)
                            add = text_base + obj->text_off;
                        else if (s->seg == SEG_DATA)
                            add = data_base + obj->data_off - obj->text_size;
                        else if (s->seg == SEG_BSS)
                            add = bss_base + obj->bss_off
                                  - obj->text_size - obj->data_size;
                        else
                            add = s->value;
                        /* in -r mode, preserve as symbol relocation */
                        if (rflag && hilo)
                            need_reloc = 1;
                    } else {
                        /* word reloc or external symbol.  In -r mode a
                         * reference to a symbol that stays in the output
                         * symbol table - still undefined, or a global -
                         * is preserved with its addend intact for the
                         * final link to resolve; adding the value now
                         * would double-count it there. */
                        if (rflag && (s->seg == SEG_EXT ||
                                      (s->type & 0x08))) {
                            add = 0;
                            need_reloc = 1;
                        } else {
                            add = s->value;
                            /* in -r mode, preserve symbol hi/lo relocations */
                            if (rflag && hilo)
                                need_reloc = 1;
                        }
                    }
                }
            }

            /*
             * A byte half of a bss address cannot be shifted: the
             * offset is split across two relocations and neither
             * half is the number that needs moving.  Nothing emits
             * one - the compiler addresses bss with word
             * relocations - so this is a refusal, not a gap.
             */
            if (bssrel && hilo) {
                ldfmt_err(
                    "ld: %s: byte relocation on a bss offset\n",
                    obj->name);
                lddie();
            }

            /* determine relocation size */
            size = (hilo == 0) ? 2 : 1;

            /* apply relocation at current position */
            if (pos < seg_size) {
                /*
                 * A direct call is marked with its convention: call nn
                 * is 16-bit argument and return, and the reserved
                 * conditional calls po/pe/p are the other three.  The
                 * callee's definition carries the same two bits in the
                 * high half of its object symbol's flag byte.  If they
                 * agree the marker becomes an ordinary call; if they do
                 * not, the link fails rather than run the wrong one.
                 * The conditions the peephole and the hand-written
                 * assembly really use - nz, z, nc, c, m - are left
                 * alone.
                 */
                if (in_text && hilo == 0 && pos > 0) {
                    static char *abinm[] = {
                        "arg16/ret16", "arg8/ret16",
                        "arg16/ret8", "arg8/ret8"
                    };
                    unsigned char op = bget(pos - 1);
                    int callbits, defbits;

                    if (op == 0xE4)
                        callbits = 3;	/* marker: A arg and return */
                    else if (op == 0xEC)
                        callbits = 1;	/* marker: A argument */
                    else if (op == 0xF4)
                        callbits = 2;	/* marker: A return */
                    else if (op == 0xCD || op == 0xC4 || op == 0xCC ||
                             op == 0xD4 || op == 0xDC || op == 0xFC)
                        /*
                         * An ordinary call, or a real conditional call
                         * (the peephole's nz/z and the hand-written
                         * asm's nc/c/m).  Its operand is the ordinary
                         * convention; check it, but leave the opcode.
                         */
                        callbits = 0;
                    else
                        callbits = -1;

                    if (!s) {
                        /*
                         * A LOCAL target is a segment relocation, not a
                         * symbol one: the assembler resolved the address
                         * and the object carries no symbol entry for the
                         * callee, so there is nothing to compare the
                         * marker against.  Swizzle it to a plain call
                         * anyway.  Leaving the marker in place is not
                         * harmless - 0xE4/0xEC/0xF4 are CALL PO/PE/P,
                         * so the call would run only when the parity or
                         * sign flag happened to say so.
                         *
                         * This is the only place a -r link may touch a
                         * marker, and it must: a local call inside a
                         * folded module (the kernel's -r -Sdata pages)
                         * is a local relocation too, and the final link
                         * would find it in a data segment and never look
                         * at the opcode.
                         */
                        if (callbits > 0)
                            bput(pos - 1, 0xCD);
                    } else if (callbits >= 0 && (!rflag || seg_fold)) {
                        /*
                         * A fold - -Sdata or -Stext - puts this code
                         * in a segment the final link will not read as
                         * text, so its markers would never be seen
                         * again.  Swizzle them here.  A plain -r link
                         * leaves a symbol marker alone: its callee may
                         * be in another module and the final link can
                         * still check it.
                         */
                        if (!rflag) {
                            defbits = ((s->type & SF_ARG8) ? 1 : 0) |
                                      ((s->type & SF_RET8) ? 2 : 0);
                            if (callbits != defbits) {
                                ldfmt_err(
                                    "ld: call ABI mismatch: %s: call site %s, definition %s (in %s @%04x, op %02x)\n",
                                    s->name, abinm[callbits], abinm[defbits],
                                    obj->name, pos, op);
                                lddie();
                            }
                        }
                        if (callbits > 0)
                            bput(pos - 1, 0xCD);
                    }
                }

                if (hilo == 0) {
                    /* word relocation */
                    if (pos + 1 < seg_size) {
                        val = bget(pos) | (bget(pos + 1) << 8);
                        if (bssrel)
                            val -= bss_shift(obj, (unsigned short)val);
                        val += add;
                        bput(pos, val & 0xff);
                        bput(pos + 1, val >> 8);
                    }
                } else if (hilo == 1) {
                    /* lo byte relocation */
                    val = bget(pos) + (add & 0xff);
                    bput(pos, val & 0xff);
                } else {
                    /* hi byte relocation */
                    val = bget(pos) + (add >> 8);
                    bput(pos, val & 0xff);
                }

                if (verbose > 2) {
                    ldfmt_out("    reloc @%04x += %04x -> %02x (%s)\n",
                           seg_base + pos, add,
                           hilo ? bget(pos) : (bget(pos) | (bget(pos+1)<<8)),
                           hilo == 0 ? "word" : hilo == 1 ? "lo" : "hi");
                }
            }

            /* collect reloc for -r output.  The offset is relative to
             * the output segment, so it is pos plus the object's own
             * offset within that segment - not seg_base, which already
             * carries the segment base (text_base/data_base) and would
             * turn a -Tdata=-r link's offsets absolute. */
            if (need_reloc) {
                /* -Sdata/-Stext re-targets a segment relocation at the
                 * folded segment. */
                if (seg_fold && outseg)
                    outseg = seg_fold;
                if (is_text)
                    add_reloc(&text_relocs, pos + reloc_base, s, outseg, hilo);
                else
                    add_reloc(&data_relocs, pos + reloc_base, s, outseg, hilo);
            }

            pos += size;
            continue;
        }

        pos += bump;
    }
}

#ifdef DO_HITECH
/*
 * apply Hi-Tech relocations to segment data
 */
void
apply_htrel(obj, buf, seg, seg_size, seg_base)
struct object *obj;
unsigned char *buf;
unsigned char seg;           /* SEG_TEXT or SEG_DATA */
unsigned short seg_size;
unsigned short seg_base;
{
    int i;
    struct symbol *s;
    unsigned short target_val;
    unsigned short pos;
    int rsize;

    for (i = 0; i < obj->ht_nrelocs; i++) {
        struct ht_reloc *r = &obj->ht_relocs[i];

        if (r->seg != seg)
            continue;

        pos = r->offset;
        if (pos >= seg_size)
            continue;

        rsize = r->type & HT_RSIZE_MASK;

        /* get target value */
        if (r->type & HT_RPSECT) {
            /* psect-relative: target is segment name */
            unsigned char tseg = map_psect(r->target);
            switch (tseg) {
            case SEG_TEXT:
                target_val = text_base + obj->text_off;
                break;
            case SEG_DATA:
                target_val = data_base + obj->data_off;
                break;
            case SEG_BSS:
                target_val = bss_base + obj->bss_off;
                break;
            default:
                target_val = 0;
            }
        } else {
            /* symbol reference: lookup target name */
            s = sym_lookup(r->target);
            if (s == NULL) {
                ldfmt_err("ld: undefined symbol: %s\n", r->target);
                target_val = 0;
            } else {
                target_val = s->value;
            }
        }

        /* apply relocation */
        if (rsize == HT_RWORD && pos + 1 < seg_size) {
            unsigned short val = buf[pos] | (buf[pos+1] << 8);
            val += target_val;
            buf[pos] = val & 0xff;
            buf[pos+1] = val >> 8;
        } else if (rsize == HT_RBYTE) {
            buf[pos] += target_val & 0xff;
        }

        if (verbose > 2) {
            ldfmt_out("  ht_reloc @%04x += %04x (%s)\n",
                   seg_base + pos, target_val, r->target);
        }
    }
}
#endif

/*
 * patch linker-defined symbols in data segment
 * these are symbols like __Lbss/__Hbss that need their values written
 * to the data location where they are defined
 */
void
patch_lnksyms(obj, seg_size)
struct object *obj;
unsigned seg_size;
{
    unsigned short vals[LSYM_COUNT];
    int i;

    lnk_vals(vals);

    for (i = 0; i < LSYM_COUNT; i++) {
        if (lnksyms[i].obj == obj && lnksyms[i].off + 1 < seg_size) {
            bput(lnksyms[i].off, vals[i] & 0xff);
            bput(lnksyms[i].off + 1, vals[i] >> 8);
            if (verbose > 1)
                ldfmt_out("  patched %s at data+0x%04x = 0x%04x\n",
                       lnksyms[i].name, lnksyms[i].off, vals[i]);
        }
    }
}

/*
 * copy segment data with relocations applied
 */
void
copy_segment(obj, seg_start, seg_size, reloc_off, seg_base, is_text, in_text, dest, reloc_base)
struct object *obj;
unsigned seg_start;
unsigned seg_size;
long reloc_off;
unsigned short seg_base;
int is_text;
int in_text;                    /* the section being copied is text */
FILE *dest;
unsigned short reloc_base;      /* offset to add to pos for -r relocations */
{
    static unsigned char cbuf[WINSZ];
    long obase;
    unsigned done, want;

    if (seg_size == 0)
        return;

    /*
     * Ask for the whole segment.  __malloc rather than malloc: coming
     * back empty is not a failure here, it is the answer to "is there
     * room", and the spilled path below is what happens when there is
     * not.
     */
    segbuf = (unsigned char *)__malloc(seg_size);

#ifdef DO_HITECH
    if (obj->is_hitech) {
        if (!segbuf)
            error("out of memory");     /* hi-tech has no spilled path */
        if (is_text) {
            if (obj->ht_text)
                memcpy(segbuf, obj->ht_text, seg_size);
            else
                memset(segbuf, 0, seg_size);
            apply_htrel(obj, segbuf, SEG_TEXT, seg_size, seg_base);
        } else {
            if (obj->ht_data)
                memcpy(segbuf, obj->ht_data, seg_size);
            else
                memset(segbuf, 0, seg_size);
            apply_htrel(obj, segbuf, SEG_DATA, seg_size, seg_base);
            patch_lnksyms(obj, seg_size);
        }
        if (fwrite(segbuf, 1, seg_size, dest) != seg_size)
            error("write error");
        free(segbuf);
        segbuf = 0;
        return;
    }
#endif

    if (fseek(obj->fp, (long)(obj->file_base + seg_start), SEEK_SET) != 0)
        error("seek error");

    if (segbuf) {
        /* it fits: one read, patch it, one write */
        if (fread(segbuf, 1, seg_size, obj->fp) != seg_size)
            error("read error");
        apply_relocs(obj, reloc_off, seg_size, seg_base, is_text, in_text, reloc_base);
        if (!is_text)
            patch_lnksyms(obj, seg_size);
        if (fwrite(segbuf, 1, seg_size, dest) != seg_size)
            error("write error");
        free(segbuf);
        segbuf = 0;
        return;
    }

    /*
     * It does not fit.  Copy the segment out as it stands and patch it
     * where it lies, through the window.  Costs a second pass over the
     * bytes and a seek per window, and is what makes a link possible at
     * all when the segment is bigger than the room left.
     */
    obase = ftell(dest);
    for (done = 0; done < seg_size; done += want) {
        want = seg_size - done;
        if (want > WINSZ)
            want = WINSZ;
        if (fread(cbuf, 1, want, obj->fp) != want)
            error("read error");
        if (fwrite(cbuf, 1, want, dest) != want)
            error("write error");
    }

    winfp = dest;
    winlo = obase;
    winhi = obase + seg_size;
    winbase = -1;
    windirty = 0;

    apply_relocs(obj, reloc_off, seg_size, seg_base, is_text, in_text, reloc_base);
    if (!is_text)
        patch_lnksyms(obj, seg_size);

    winflush();
    winbase = -1;

    /* the window left it wherever it last wrote; the next segment appends */
    if (fseek(dest, obase + seg_size, SEEK_SET) != 0)
        error("seek error");
}

/*
 * Pass 2: write output file
 */
/*
 * Write n zero bytes.  This is what fills the gap a placed object leaves
 * between itself and the segment before it, so the loader's one
 * contiguous copy lands each piece at its own address.
 */
void
write_zeros(fp, n)
FILE *fp;
int n;
{
    static unsigned char zbuf[512];

    while (n > 0) {
        int m = n > sizeof(zbuf) ? sizeof(zbuf) : n;

        if (fwrite(zbuf, 1, m, fp) != m)
            error("write error");
        n -= m;
    }
}

static void
ordererr(isdata)
int isdata;
{
    if (isdata)
        error("objects out of address order (data)");
    else
        error("objects out of address order (text)");
}

void
pass2_output()
{
    struct object *obj;
    unsigned char config, arch;
    int symlen;
    FILE *datafp;
    char tmpname[32];
    unsigned char xferbuf[512];
    int n;
    unsigned short data_extent;

    /* default to 15-char symbols */
    symlen = out_symlen ? out_symlen : 15;

    /*
     * CREATE IT WITH THE MODE IT SHOULD HAVE.  What a linker writes is
     * a program, and fopen has no way to say so - it creates under the
     * umask, 0664, and nothing here was putting the execute bit back.
     * creat takes the mode, and fopen below does not disturb the mode
     * of a file that already exists, so this is where it gets decided.
     * There is no fdopen in this libc or the one on micronix, which is
     * why it is two calls and not open() with a mode.
     *
     * It went unnoticed while every install copied ONTO a file that
     * was already executable, because cp keeps the mode of a
     * destination that exists.  The first install to remove the old
     * name first produced a /bin full of programs that would not run,
     * and make(1) found it: it checks access(path, 1) before it will
     * exec, so it walked past everything in /bin and said "could not
     * locate ccc" about a file sitting right there.
     *
     * -r output is not a program.  It is a relocatable object to be
     * linked again, and it gets 0644 like any other .o.
     */
#ifdef linux
    close(creat(outfile, rflag ? 0600 : 0700));	/* host: no group bits */
#else
    close(creat(outfile, rflag ? 0644 : 0755));
#endif

    /*
     * "w+b", not "wb": a segment too big to hold is copied out and
     * then patched where it lies, which means reading back what was
     * just written.
     */
    outfp = fopen(outfile, "w+b");
    if (outfp == NULL)
        error2("cannot create", outfile);

    /*
     * A placed object can open a gap in the data that the bss must
     * precede (see pass1_layout).  The data stream then runs through
     * the placed object, and the bss sits inside the gap rather than
     * after the data, so the data length is the further of the last
     * data object and the end of the bss at its own base - not the
     * sum of the two.
     */
    data_extent = total_data;
    if (!rflag) {
        unsigned short bss_end =
            (unsigned short)(bss_base - data_base) + total_bss;
        if (bss_end > data_extent)
            data_extent = bss_end;
        /* the data-only objects parked after bss extend the data
         * stream past _ebss into the reclaimed region */
        if (high_pos) {
            unsigned short high_end = bss_end + high_pos;
            if (high_end > data_extent)
                data_extent = high_end;
        }
    }
    arch = CONF_ARCH_Z80;
    for (obj = objects; obj; obj = obj->next) {
        unsigned char a = obj->config & CONF_ARCH;

        if (a == CONF_ARCH_Z280)
            arch = CONF_ARCH_Z280;
        else if (a != CONF_ARCH_Z80)
            error2("undefined architecture in", obj->name);
    }
    if (!rawflag) {
        /* write header */
        write_byte(MAGIC);
        config = CONF_LITTLE | ((symlen - 1) >> 1) | arch;
        if (!rflag)
            config |= CONF_NORELO;
        write_byte(config);
        write_word(sflag ? 0 : num_globals * (symlen + 3));   /* symtab size */
        write_word(total_text);
        if (rflag) {
            write_word(total_data);
            write_word(total_bss);
        } else {
            /*
             * bss is folded into data: the zero bytes are emitted below,
             * so exec() reads them into FULL pages instead of leaving them
             * GROW.  The original toolchain wrote bss: 0; the kernel only
             * nails down what is in the file, so a separate bss stays GROW
             * and is swept up (and clobbered) by the first sbrk that moves
             * the grow segment.
             *
             * A placed object's bss is the exception, and is what the bss
             * word reports: its bytes are deliberately not in the file, so
             * the data length stops at the placed data's end and the field
             * says how much bss follows it.
             */
            write_word(data_extent);
            write_word(placed_bss);
        }
        write_word(0);              /* heap */
        write_word(text_base);      /* text offset */
        write_word(data_base);      /* data offset */
    }

    /*
     * One pass over the inputs.
     *
     * The output wants all the text and then all the data, but an
     * object carries both - so walking the objects once per segment
     * kind means opening every input twice, or holding them all open,
     * and _NFILE is twelve.  The data goes to a second stream instead
     * and is appended when the text is done, which costs one temporary
     * file and lets the link hold one input at a time.
     */
#ifdef CPM
    ldfmt_sprintf(tmpname, "LD$$$M.TMP");
#else
    ldfmt_sprintf(tmpname, "/tmp/ld%d", getpid());
#endif
    datafp = fopen(tmpname, "w+b");
    if (datafp == NULL)
        error2("cannot create", tmpname);
#ifndef CPM
    unlink(tmpname);            /* it lives only as long as the handle */
#endif

    {
        unsigned short cur_text = 0, cur_data = 0, *cur;
        FILE *dest;
        unsigned short base;
        int foldD = seg_fold == SEG_DATA;
        int foldT = seg_fold == SEG_TEXT;
        int ist;

        for (obj = objects; obj; obj = obj->next) {
            obj->fp = fopen(obj->path, "rb");
            if (obj->fp == NULL)
                error2("cannot reopen", obj->path);

            if (obj->text_size) {
                if (foldD) {
                    cur = &cur_data;
                    dest = datafp;
                    base = data_base;
                    ist = 0;
                } else {
                    cur = &cur_text;
                    dest = outfp;
                    base = text_base;
                    ist = 1;
                }
                if (obj->text_off < *cur)
                    ordererr(foldD);
                write_zeros(dest, obj->text_off - *cur);
                copy_segment(obj, 16, obj->text_size, obj->textRelocOff,
                             base + obj->text_off, ist, 1, dest,
                             obj->text_off);
                *cur = obj->text_off + obj->text_size;
            }
            if (obj->data_size) {
                if (foldT) {
                    cur = &cur_text;
                    dest = outfp;
                    base = text_base;
                    ist = 1;
                } else {
                    cur = &cur_data;
                    dest = datafp;
                    base = data_base;
                    ist = 0;
                }
                if (obj->data_off < *cur)
                    ordererr(!foldT);
                write_zeros(dest, obj->data_off - *cur);
                copy_segment(obj, 16 + obj->text_size, obj->data_size,
                             obj->dataRelocOff, base + obj->data_off,
                             ist, 0, dest, obj->data_off);
                *cur = obj->data_off + obj->data_size;
            }

            fclose(obj->fp);
            obj->fp = NULL;
        }

        if (cur_text < total_text)
            write_zeros(outfp, total_text - cur_text);
        if (cur_data < total_data)
            write_zeros(datafp, total_data - cur_data);
    }

    /*
     * The bss rides after the data as zeros.  Written to the file it is
     * part of the data segment, so exec() nails the pages FULL; left out
     * of the file it stays GROW and shares the grow segment with the
     * heap, which the first sbrk clobbers.
     *
     * It goes into the data stream at its own base, not appended to the
     * end: a placed object can have opened a gap in the data that the
     * bss precedes, and appended it would land past that object.
     */
    if (!rflag && total_bss) {
        if (fseek(datafp, (long)bss_base - (long)data_base, SEEK_SET) != 0)
            error("seek error");
        write_zeros(datafp, total_bss);
    }

    /* and now the data, onto the end of the text */
    if (fseek(datafp, 0L, SEEK_SET) != 0)
        error("seek error");
    while ((n = fread(xferbuf, 1, sizeof(xferbuf), datafp)) > 0)
        if (fwrite(xferbuf, 1, n, outfp) != n)
            error("write error");
    fclose(datafp);

    /* write symbol table (after text and data) unless stripped */
    if (!sflag) {
        struct symbol *s;
        int i;
        unsigned char type;
        unsigned char ebuf[18];
        char *np;

        for (s = symbols; s; s = s->next) {
            /* warn if symbol name will be truncated */
            if (strlen(s->name) > symlen) {
                ldfmt_err("ld: symbol truncated: %s\n", s->name);
            }
            /* symbol entry: value, type, name */
            ebuf[0] = s->value;
            ebuf[1] = s->value >> 8;
            /* encode segment in type byte */
            if (s->seg >= SEG_TEXT && s->seg <= SEG_BSS)
                type = 0x08 | (s->seg + 4);
            else if (s->seg == SEG_ABS)
                type = 0x0c;
            else
                type = 0x08;
            type |= s->type & (SF_ARG8 | SF_RET8);
            ebuf[2] = type;
            np = s->name;
            for (i = 0; i < symlen; i++)
                ebuf[3 + i] = *np ? *np++ : 0;
            if (fwrite(ebuf, 1, symlen + 3, outfp) != symlen + 3)
                error("write error");
        }
    }

    /* write text relocs */
    if (rflag) {
        write_relocs(&text_relocs);
    }

    /* write data relocs */
    if (rflag) {
        write_relocs(&data_relocs);
    }

    fclose(outfp);
}

/*
 * print load map to stderr
 */
void
print_map()
{
    struct object *obj;
    struct symbol *s;

    errs("\nLoad map:\n");
    ldfmt_err("  text: 0x%04x - 0x%04x (%d bytes)\n",
            text_base, text_base + total_text - 1, total_text);
    ldfmt_err("  data: 0x%04x - 0x%04x (%d bytes)\n",
            data_base,
            data_base + total_data - 1, total_data);
    ldfmt_err("  bss:  0x%04x - 0x%04x (%d bytes)\n",
            bss_base,
            bss_base + total_bss - 1, total_bss);

    errs("\nObjects:\n");
    for (obj = objects; obj; obj = obj->next) {
        ldfmt_err("  %-20s text@%04x data@%04x bss@%04x\n",
                obj->name,
                text_base + obj->text_off,
                data_base + obj->data_off,
                bss_base + obj->bss_off);
    }

    errs("\nSymbols:\n");
    for (s = symbols; s; s = s->next) {
        ldfmt_err("  %04x %c %s\n",
                s->value,
                s->seg == SEG_TEXT ? 'T' :
                s->seg == SEG_DATA ? 'D' :
                s->seg == SEG_BSS ? 'B' :
                s->seg == SEG_ABS ? 'A' : 'U',
                s->name);
    }
}

/*
 * Case-insensitive prefix test, for the option words that reach the
 * linker through a CP/M command line: the CCP folds the whole tail to
 * upper case, so "-Ttext" arrives as "-TTEXT" and "-Sdata" as
 * "-SDATA".  Comparing without regard to case keeps one spelling of
 * the option working on both systems.
 */
static int
ci_prefix(s, p)
char *s;
char *p;
{
    while (*p) {
        if ((*s | 32) != (*p | 32))
            return 0;
        s++;
        p++;
    }
    return 1;
}

unsigned short
parse_addr(s)
char *s;
{
    unsigned short val = 0;
    int base = 10;

    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        base = 16;
        s += 2;
    } else if (s[0] == '0') {
        base = 8;
    }

    while (*s) {
        char c = *s;

        val *= base;
        if (c >= '0' && c <= '9')
            val += c - '0';
        else if (base == 16 && (c | 32) >= 'a' && (c | 32) <= 'f')
            val += (c | 32) - 'a' + 10;
        else
            error2("bad address", s);
        s++;
    }
    return val;
}

#ifdef DO_HITECH

/*
 * check if file is Hi-Tech object format
 * looks for IDENT record: 0x0A 0x00 0x07 (len=10, type=7)
 */
int
is_hitech_obj(name)
char *name;
{
    FILE *fp;
    unsigned char buf[3];
    int result = 0;

    fp = fopen(name, "rb");
    if (fp == NULL)
        return 0;

    if (fread(buf, 1, 3, fp) == 3) {
        result = HT_IS_HITECH(buf);
    }
    fclose(fp);
    return result;
}

/*
 * check if file is Hi-Tech library
 * libraries have: 4-byte header, then module data starting with IDENT record
 */
int
is_hitech_lib(name)
char *name;
{
    FILE *fp;
    unsigned char buf[20];
    unsigned short sym_size, num_mods;
    long size, mod_off;
    int result = 0;

    fp = fopen(name, "rb");
    if (fp == NULL)
        return 0;

    fseek(fp, 0L, SEEK_END);
    size = ftell(fp);
    fseek(fp, 0L, SEEK_SET);

    if (fread(buf, 1, 4, fp) == 4) {
        sym_size = buf[0] | (buf[1] << 8);
        num_mods = buf[2] | (buf[3] << 8);
        mod_off = 4 + sym_size;

        /* sanity check and verify first module is HT object */
        if (num_mods > 0 && num_mods < 1000 &&
            mod_off > 4 && mod_off < size) {
            unsigned char ident[3];
            fseek(fp, (long)(mod_off), SEEK_SET);
            if (fread(ident, 1, 3, fp) == 3 && HT_IS_HITECH(ident)) {
                result = 1;
            }
        }
    }
    fclose(fp);
    return result;
}

#endif /* DO_HITECH */

/*
 * check if file is an archive
 * returns: 0 = not archive, 1 = WS archive, 2 = HT library
 */
int
is_archive(name)
char *name;
{
    FILE *fp;
    unsigned char buf[2];
    unsigned short magic16;

    /* check WS archive first (quick magic check) */
    fp = fopen(name, "rb");
    if (fp == NULL)
        return 0;

    if (fread(buf, 1, 2, fp) != 2) {
        fclose(fp);
        return 0;
    }
    fclose(fp);

    magic16 = buf[0] | (buf[1] << 8);
    if (magic16 == AR_MAGIC || magic16 == V7_MAGIC)
        return 1;               /* read_archive tells the two apart */

#ifdef DO_HITECH
    /* check Hi-Tech library */
    if (is_hitech_lib(name))
        return 2;
#endif

    return 0;
}

/*
 * input file list for archive re-processing
 */

void
add_infile(name, is_ar)
char *name;
int is_ar;
{
    struct infile *f = (struct infile *)xalloc(sizeof(struct infile));
    f->name = name;
    f->is_archive = is_ar;
    f->fp = NULL;
    f->next = 0;

    if (!infiles) {
        infiles = infiles_tail = f;
    } else {
        infiles_tail->next = f;
        infiles_tail = f;
    }
}

static char *
posarg(arg, eq, argv, ip, argc)
char *arg;
int eq;
char **argv;
int *ip;
int argc;
{
    if (arg[eq] == '=')
        return &arg[eq + 1];
    if (++*ip < argc)
        return argv[*ip];
    usage();
    return 0;
}

int
main(argc, argv)
int argc;
char **argv;
{
    int i;
    char *arg;
    struct infile *f;
    int added, pass;

    /* first pass: parse options and collect input files */
    for (i = 1; i < argc; i++) {
        arg = argv[i];

#ifdef CPM
        /*
         * There is only one case on a CP/M command line: the CCP
         * folds it all to upper.  The driver's own spelling is the
         * lower-case one, but what the linker reads is upper case,
         * so map the switches back here and give the two that would
         * collide (-R raw and -r relocatable) separate letters.
         */
        if (arg[0] == '-') {
            switch (arg[1]) {
            case 'O':
                arg[1] = 'o';       /* -O <image>: output */
                break;
            case 'R':
                arg[1] = 'r';       /* -R: relocatable */
                break;
            case 'X':
                arg[1] = 'R';       /* -X: raw image, no header */
                break;
            case 'L':
                arg[1] = 'l';       /* -L: link a library */
                break;
            case 'S':
                if (arg[2] == '\0')
                    arg[1] = 's';   /* -S: strip */
                break;
            }
        }
#endif

        if (arg[0] == '-') {
            switch (arg[1]) {
            case 'v':
                verbose++;
                break;

            case 'V':
                Vflag++;
                break;

            case 'R':
                rawflag = 1;
                break;
            case 'r':
                rflag++;
                break;

            case 's':
                sflag++;
                break;

            case '9':
                out_symlen = 9;
                break;

            case 'A':
                /* -A<image>: resolve undefined symbols from a linked image */
                if (arg[2])
                    absfile = &arg[2];
                else if (++i < argc)
                    absfile = argv[i];
                else
                    usage();
                break;

            case 'o':
                if (arg[2])
                    outfile = &arg[2];
                else if (++i < argc)
                    outfile = argv[i];
                else
                    usage();
                break;

            case 'L':
                /* -L<dir>: add to library search path */
                if (arg[2]) {
                    if (nlibpaths < MAX_LIBPATHS)
                        libpaths[nlibpaths++] = &arg[2];
                } else {
                    usage();
                }
                break;

            case 'l':
                /* -l<lib>: find and add library */
                if (arg[2]) {
#ifdef CPM
                    /*
                     * No search path exists: the 8.3 libraries sit on
                     * the current drive as LIBC.A, LIBUTIL.A and the
                     * like, so -lutil means LIBUTIL.A.
                     */
                    char libname[16];
                    int k = 0;

                    libname[k++] = 'L';
                    libname[k++] = 'I';
                    libname[k++] = 'B';
                    {
                        char *np = &arg[2];
                        while (*np && k < 11)
                            libname[k++] = *np++;
                    }
                    libname[k++] = '.';
                    libname[k++] = 'A';
                    libname[k] = 0;
                    add_infile(libname, 1);
#else
                    char *libpath = findlib(&arg[2]);
                    if (libpath == 0)
                        error2("library not found", &arg[2]);
                    add_infile(libpath, is_archive(libpath));
#endif
                } else {
                    usage();
                }
                break;

            case 'T':
                /* -Ttext, -Tdata, -Tbss */
                if (ci_prefix(&arg[2], "text"))
                    text_base = parse_addr(posarg(arg, 6, argv, &i, argc));
                else if (ci_prefix(&arg[2], "data")) {
                    data_base = parse_addr(posarg(arg, 6, argv, &i, argc));
                    data_set = 1;
                } else if (ci_prefix(&arg[2], "bss")) {
                    bss_base = parse_addr(posarg(arg, 5, argv, &i, argc));
                    bss_set = 1;
                } else
                    usage();
                break;

            case 'S':
                /* -Sdata / -Stext: fold every section (text, data, bss)
                 * into one segment.  bss becomes emitted zero bytes.
                 * -Shigh: in a final link, park an unplaced data-only
                 * object (a -r -Sdata fold) after bss instead of into the
                 * regular data segment. */
                if (ci_prefix(&arg[2], "data"))
                    seg_fold = SEG_DATA;
                else if (ci_prefix(&arg[2], "text"))
                    seg_fold = SEG_TEXT;
                else if (ci_prefix(&arg[2], "high"))
                    high_flag = 1;
                else
                    usage();
                break;

            default:
                usage();
            }
        } else {
            /* input file - check if archive or object */
            add_infile(arg, is_archive(arg));
        }
    }

    if (!infiles)
        usage();

    /* process input files, handling archives specially */
    /* first load all .o files unconditionally */
    for (f = infiles; f; f = f->next) {
        if (f->is_archive == 0) {
            /* object file - auto-detect format */
#ifdef DO_HITECH
            if (is_hitech_obj(f->name))
                read_ht_object(f->name);
            else
#endif
                read_object(f->name);
        }
    }

    /*
     * Now the archives.  Each one drains itself - ar_byindex repeats
     * while it keeps taking, and the walk it falls back to does the
     * same - so this loop asks each once and is left only with
     * genuine circularity BETWEEN two archives.
     *
     * That draining is what makes naming a library first mean
     * something.  A member is only taken if something already
     * undefined needs it when the scan arrives, so a single pass
     * misses whatever a member taken late asks of one passed early;
     * an archive that has not finished answering lets the next one
     * answer instead.  With "-lc -lu -lc" naming two different libcs
     * that decided which of them a program got, and it was the wrong
     * one - see the commit that moved the driver's own libraries to
     * the end of the link.
     */
    pass = 0;
    do {
        added = 0;
        for (f = infiles; f; f = f->next) {
            if (f->is_archive == 1) {
                /* Whitesmith or v7 archive */
                added += read_archive(f);
#ifdef DO_HITECH
            } else if (f->is_archive == 2) {
                /* Hi-Tech library */
                added += read_ht_ar(f->name);
#endif
            }
        }
        pass++;
        if (verbose && added) {
            ldfmt_out("archive pass %d: added %d objects\n", pass, added);
        }
    } while (added > 0 && has_undefined());

    /*
     * -A<image>: read the image's symbol table now, after every object
     * is in.  Doing it earlier would make each name the object defines
     * look like a name the image shadows, which is the one thing the
     * read has to be able to tell apart.
     */
    if (absfile)
        read_abssyms(absfile);

    /* Pass 1: assign addresses and resolve symbols */
    pass1_layout();


    /* Pass 2: write output */
    pass2_output();

    /*
     * The map and the symbol list are a diagnostic, not a product.
     * A link of any size buries whatever the user was actually told
     * under a few hundred lines of it, and on this machine every one
     * of those lines is a write() through the simulator.
     */
    if (verbose)
        print_map();

    /* close all object files (avoid double-close for archive members) */
    {
        struct object *obj, *obj2;
        for (obj = objects; obj; obj = obj->next) {
            if (obj->fp) {
                fclose(obj->fp);
                /* clear fp from any other objects sharing the same handle */
                for (obj2 = obj->next; obj2; obj2 = obj2->next) {
                    if (obj2->fp == obj->fp)
                        obj2->fp = NULL;
                }
                obj->fp = NULL;
            }
        }
    }

    return 0;
}

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */
