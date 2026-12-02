/*
 * size - display Whitesmith's object file sizes
 *
 * Output format matches linux 'size' command.
 *
 * An object is a 16-byte header followed by its segments.  An archive
 * is a sequence of member headers followed by member data: 16-byte
 * headers with a 2-byte length in the Whitesmiths form, 26-byte
 * headers with a 4-byte length in the V7 form.  Only the headers are
 * read; the bodies are skipped with fseek.  Reading the whole file
 * merely to look at its first sixteen bytes is what put a 40K object
 * through a 16-bit buffer.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <obj.h>

#define WSHDRSIZ	16		/* whitesmiths archive header */

char *progname;
int verbose;

void
usage()
{
    fprintf(stderr, "usage: %s file...\n", progname);
    exit(1);
}

/*
 * read 16-bit little-endian value
 */
unsigned short
read16(buf)
unsigned char *buf;
{
    return buf[0] | (buf[1] << 8);
}

/*
 * read 32-bit little-endian value
 */
unsigned long
read32(buf)
unsigned char *buf;
{
    return (unsigned long)buf[0] |
           ((unsigned long)buf[1] << 8) |
           ((unsigned long)buf[2] << 16) |
           ((unsigned long)buf[3] << 24);
}

/*
 * dump the 16-byte object header, every field in hex
 */
void
dumpHeader(buf, name)
unsigned char *buf;
char *name;
{
    printf("%s: header\n", name);
    printf("    magic   %02x\n", buf[HDR_MAGIC]);
    printf("    config  %02x\n", buf[HDR_CONFIG]);
    printf("    symtab  %04x\n", read16(buf + HDR_SYMTAB));
    printf("    text    %04x\n", read16(buf + HDR_TEXT));
    printf("    data    %04x\n", read16(buf + HDR_DATA));
    printf("    bss     %04x\n", read16(buf + HDR_BSS));
    printf("    heap    %04x\n", read16(buf + HDR_HEAP));
    printf("    textoff %04x\n", read16(buf + HDR_TEXTOFF));
    printf("    dataoff %04x\n", read16(buf + HDR_DATAOFF));
}

/*
 * process a single object header
 */
int
processObj(buf, name)
unsigned char *buf;
char *name;
{
    unsigned short text_size, data_size, bss_size;
    unsigned long total;

    if (buf[0] != MAGIC) {
        fprintf(stderr, "%s: %s: not an object file\n", progname, name);
        return 1;
    }

    text_size = read16(buf + 4);
    data_size = read16(buf + 6);
    bss_size = read16(buf + 8);
    total = (unsigned long) text_size + data_size + bss_size;

    printf("%7u\t%7u\t%7u\t%7lu\t%7lx\t%s\n",
           text_size, data_size, bss_size, total, total, name);

    if (verbose)
        dumpHeader(buf, name);

    return 0;
}

/*
 * process an archive.  The two-byte magic has already been read.
 */
int
processAr(fp, magic, name)
FILE *fp;
unsigned short magic;
char *name;
{
    unsigned char hdr[V7_HDRSIZ];
    unsigned char objhdr[16];
    char membername[15];
    char fullname[256];
    unsigned long memberlen, pad;
    int hsz, i, n, ret = 0;

    hsz = (magic == V7_MAGIC) ? V7_HDRSIZ : WSHDRSIZ;

    for (;;) {
        n = fread(hdr, 1, hsz, fp);
        if (n == 0)
            break;              /* clean end at a member boundary */
        if (n != hsz) {
            fprintf(stderr, "%s: %s: truncated archive\n", progname, name);
            return 1;
        }

        for (i = 0; i < 14 && hdr[i]; i++)
            membername[i] = hdr[i];
        membername[i] = '\0';

        /* a null name ends the archive */
        if (membername[0] == '\0')
            break;

        if (hsz == V7_HDRSIZ) {
            memberlen = read32(hdr + 14 + V7_SIZEOFF);
            pad = memberlen & 1;        /* v7 pads members to even */
        } else {
            memberlen = read16(hdr + 14);
            pad = 0;
        }

        /* the symbol index is not an object */
        if (strncmp(membername, "__.SYMDEF", 9) == 0) {
            if (fseek(fp, (long) (memberlen + pad), SEEK_CUR) != 0)
                goto seekerr;
            continue;
        }

        if (memberlen < 16) {
            if (fseek(fp, (long) (memberlen + pad), SEEK_CUR) != 0)
                goto seekerr;
            continue;
        }

        if (fread(objhdr, 1, 16, fp) != 16) {
            fprintf(stderr, "%s: %s: truncated archive\n", progname, name);
            return 1;
        }

        if (objhdr[0] == MAGIC) {
            sprintf(fullname, "%s(%s)", name, membername);
            ret |= processObj(objhdr, fullname);
        }

        if (fseek(fp, (long) (memberlen - 16 + pad), SEEK_CUR) != 0)
            goto seekerr;
    }

    return ret;

seekerr:
    fprintf(stderr, "%s: %s: seek failed\n", progname, name);
    return 1;
}

int
main(argc, argv)
int argc;
char **argv;
{
    FILE *fp;
    int ret = 0, hdrPrinted = 0;
    unsigned char hdr[16];
    unsigned short magic;
    int n;

    progname = *argv++;
    argc--;

    while (argc > 0 && **argv == '-') {
        switch ((*argv)[1]) {
        case 'v':
            verbose = 1;
            break;
        default:
            usage();
        }
        argc--;
        argv++;
    }

    if (argc == 0)
        usage();

    while (argc--) {
        char *name = *argv++;

        fp = fopen(name, "rb");
        if (fp == NULL) {
            perror(name);
            ret = 1;
            continue;
        }

        n = fread(hdr, 1, 2, fp);
        if (n != 2) {
            fprintf(stderr, "%s: %s: file too small\n", progname, name);
            fclose(fp);
            ret = 1;
            continue;
        }
        magic = read16(hdr);

        if (hdr[0] == MAGIC) {
            if (fread(hdr + 2, 1, 14, fp) != 14) {
                fprintf(stderr, "%s: %s: truncated object\n",
                        progname, name);
                fclose(fp);
                ret = 1;
                continue;
            }
            if (!hdrPrinted) {
                printf("   text\t   data\t    bss\t    dec\t    hex\tfilename\n");
                hdrPrinted = 1;
            }
            ret |= processObj(hdr, name);
        } else if (magic == AR_MAGIC || magic == V7_MAGIC) {
            if (!hdrPrinted) {
                printf("   text\t   data\t    bss\t    dec\t    hex\tfilename\n");
                hdrPrinted = 1;
            }
            ret |= processAr(fp, magic, name);
        } else {
            fprintf(stderr, "%s: %s: not an object or archive\n",
                    progname, name);
            ret = 1;
        }
        fclose(fp);
    }

    return ret;
}

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */
