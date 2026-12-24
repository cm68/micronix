/*
 * Runtime tests for struct bitfields.
 *
 * Exercises bfext/bfins and the bitfield layout: multiple widths in
 * one word, fields spanning the byte boundary, fields entirely in the
 * high byte, low-byte-only fields, arrays and pointers, compound
 * assignment, and register variables live across bitfield operations.
 * Also checks that a 4-bit field occupies one byte.
 */
#define CHECK(n, got, want)	if ((got) != (want)) return (n)

struct two {
    unsigned a : 3;
    unsigned b : 5;
    unsigned c : 8;
};

struct wide {
    unsigned lo : 5;
    unsigned mid : 11;
    unsigned hi : 4;
};

struct high {
    unsigned pad : 8;
    unsigned top : 4;
};

struct mixed {
    unsigned char tag : 4;
    unsigned char flag : 1;
    unsigned char pad : 3;
};

struct foo {
    int xx : 4;
};

struct small {
    unsigned int xx : 4;
};

struct two g_two;
struct wide g_wide;
struct mixed g_mixed;

short
get_two(p)
struct two *p;
{
    return p->a + p->b + p->c;
}

short
set_two(p, a, b, c)
struct two *p;
short a;
short b;
short c;
{
    p->a = a;
    p->b = b;
    p->c = c;
    return p->a + p->b + p->c;
}

short
roundtrip(a, b, c)
short a;
short b;
short c;
{
    struct two t;

    t.a = a;
    t.b = b;
    t.c = c;
    return t.a + t.b + t.c;
}

short
get_foo(p)
struct foo *p;
{
    return p->xx;
}

int
main()
{
    struct two arr[3];
    struct two loc;
    struct two *p;
    struct wide w;
    struct high h;
    struct mixed m;
    struct foo f;
    struct small s;
    struct small sa[3];
    short n;
    short i;

    g_two.a = 3;
    g_two.b = 5;
    g_two.c = 0x53;
    CHECK(1, g_two.a, 3);
    CHECK(2, g_two.b, 5);
    CHECK(3, g_two.c, 0x53);
    CHECK(4, get_two(&g_two), 3 + 5 + 0x53);

    CHECK(5, set_two(&g_two, 7, 19, 0xa5), 7 + 19 + 0xa5);
    CHECK(6, g_two.a, 7);
    CHECK(7, g_two.b, 19);
    CHECK(8, g_two.c, 0xa5);

    loc.a = 1;
    loc.b = 2;
    loc.c = 3;
    p = &loc;
    CHECK(9, p->a + p->b + p->c, 6);

    arr[0].a = 3;
    arr[0].b = 5;
    arr[0].c = 7;
    arr[1].a = 2;
    arr[1].b = 6;
    arr[1].c = 8;
    arr[2].a = 1;
    arr[2].b = 4;
    arr[2].c = 9;
    CHECK(10, arr[0].a + arr[1].b + arr[2].c, 3 + 6 + 9);
    CHECK(11, arr[0].c, 7);
    CHECK(12, arr[1].c, 8);

    w.lo = 17;
    w.mid = 0x5a5;
    w.hi = 0x9;
    CHECK(13, w.lo, 17);
    CHECK(14, w.mid, 0x5a5);
    CHECK(15, w.hi, 0x9);
    w.mid = w.mid + 0x111;
    CHECK(16, w.mid, 0x6b6);
    w.lo &= 0x0f;
    CHECK(17, w.lo, 1);

    h.pad = 0xa5;
    h.top = 0xc;
    CHECK(18, h.pad, 0xa5);
    CHECK(19, h.top, 0xc);
    h.top = h.top + 3;
    CHECK(20, h.top, 0xf);

    m.tag = 0x9;
    m.flag = 1;
    m.pad = 0x5;
    CHECK(21, m.tag, 0x9);
    CHECK(22, m.flag, 1);
    CHECK(23, m.pad, 0x5);

    g_mixed.tag = 0xa;
    g_mixed.flag = 0;
    g_mixed.pad = 0x3;
    CHECK(24, g_mixed.tag, 0xa);
    CHECK(25, g_mixed.flag, 0);
    CHECK(26, g_mixed.pad, 0x3);

    s.xx = 0;
    s.xx = 5;
    CHECK(27, s.xx, 5);
    s.xx = 15;
    CHECK(28, s.xx, 15);
    s.xx = 0x1a;
    CHECK(29, s.xx, 0x0a);

    sa[0].xx = 3;
    sa[1].xx = 7;
    sa[2].xx = 11;
    CHECK(30, sa[0].xx, 3);
    CHECK(31, sa[1].xx, 7);
    CHECK(32, sa[2].xx, 11);

    f.xx = 5;
    CHECK(33, get_foo(&f), 5);

    n = 0;
    for (i = 0; i < 8; i++) {
        loc.a = i;
        loc.b = 7 - i;
        n += loc.a + loc.b;
    }
    CHECK(34, n, 56);

    CHECK(35, roundtrip(5, 12, 0x33), 5 + 12 + 0x33);
    CHECK(36, sizeof(struct foo), 1);
    CHECK(37, sizeof(struct small), 1);

    return 0;
}
