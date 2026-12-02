#
/*
 * kstat - shared declarations for the table dumpers.
 *
 * The kernel structure headers are included only by the file that
 * walks that table; this header carries the common bit-name type and
 * the prototypes between the files.
 */
#ifndef BSH_KSTAT_H
#define BSH_KSTAT_H

struct bitname {
	unsigned mask;
	char *name;
};

union word32 {
	unsigned long l;
	unsigned w[2];
};

#define NMIO	4

extern int memfd;

void kread(unsigned short, char *, unsigned);
void printbits(unsigned, struct bitname *, int);

void dump_proc(unsigned short);
void dump_tty(unsigned short);
void dump_buf(unsigned short, unsigned);
void dump_mount(unsigned short);
void dump_file(unsigned short);
void dump_inode(unsigned short);
void dump_clist(unsigned short, unsigned short);

#endif
