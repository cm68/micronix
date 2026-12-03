/*
 * vi.c - a vi command layer over MINCE's virtual buffer.
 *
 * STevie's command set, MINCE's paging.  The buffer, terminal and
 * system files beside this one are MINCE's: text lives in 1K pages,
 * a page that is not in memory is in /tmp/vi.<pid>.swp, and marks
 * move with the text.  The commands here are vi's.
 *
 * The editor keeps the cursor as the buffer point and a mark at the
 * top line.  A motion moves the point; a yank copies the range to a
 * second buffer; a change copies the whole file to a third buffer
 * first, so u can put it back.
 */
#include "vi.h"

BUFF *filebuf, *yankbuf;
extern BUFF *cur_buff;
extern PAGE_DESC *cur_page;
extern int flag8;
extern int free_page(BUFF *tbuff, PAGE_DESC *tpage);

char vi_file[64];
char vi_msg[80];
char vi_lastpat[80];
char vi_cmd[80];

int vi_modified;
int vi_state;
int vi_rows, vi_cols;
int vi_prenum;
int vi_yankline;
int vi_undovalid;
int vi_recenter;

/*
 * The buffer and terminal code came from MINCE and names these.
 * MINCE's own command layer defines them; this one has to.
 */
COUNT savecol;
COUNT divide;
COUNT tabincr = 8;

int
ClrEcho()
{
	vi_msg[0] = '\0';
	return 0;
}

MRK *vi_topmark;
long vi_insstart;

/* The rendered rows, compared before a row is written again. */
static char vi_oldrow[ROWMAX][COLMAX];
static int vi_oldlen[ROWMAX];

static int vi_col(void);
static void vi_set_col(int col);
static int vi_word(int, int);
static int vi_word_end(int);
static int vi_word_back(int);
static int vi_find(int, int, int);
static int vi_match(char *);
static void vi_display(void);
static int vi_render(int *, int *);
static void vi_status(void);
static void vi_jclear(void);
static void vi_jnote(int, long, char *, int);
static void vi_undo(void);
static void vi_clear(BUFF *);
static void vi_delete(MRK *, MRK *);
static void vi_yank(MRK *, MRK *);
static void vi_put(int);
static void vi_insert_key(int);
static void vi_normal_key(int);
static void vi_operator(int);
static void vi_resetmarks(void);
static int vi_digit(int);

int
Error(char *msg)
{
	vi_message(msg);
	TBell();
	return 0;
}

int
Echo(char *msg)
{
	vi_message(msg);
	return 0;
}

void
vi_message(char *s)
{
	char *d = vi_msg;
	int n = sizeof(vi_msg) - 1;

	while (*s && n-- > 0)
		*d++ = *s++;
	*d = '\0';
}

void
vi_str(char *d, char *s)
{
	while (*s)
		*d++ = *s++;
	*d = '\0';
}

void
vi_num(char *d, long n)
{
	char b[12];
	char *p = b + sizeof(b) - 1;
	int neg = n < 0;

	*p = '\0';
	if (neg)
		n = -n;
	do {
		*--p = '0' + n % 10;
		n /= 10;
	} while (n);
	if (neg)
		*--p = '-';
	while (*p)
		*d++ = *p++;
	*d = '\0';
}

MRK *
vi_mark(void)
{
	return (MRK *)BCreMrk();
}

void
vi_unkill(MRK *m)
{
	if (m)
		BKillMrk((void *)m);
}

void
vi_line_start(void)
{
	if (BIsStart())
		return;
	BMove(-1);
	if (Buff() == '\n') {
		BMove(1);
		return;
	}
	if (!BCRSearch('\n'))
		BToStart();
	else
		BMove(1);
}

void
vi_line_end(void)
{
	if (BIsEnd())
		return;
	if (Buff() == '\n')
		return;
	if (BCSearch('\n'))
		BMove(-1);
	else
		BToEnd();
}

int
vi_next_line(void)
{
	vi_line_end();
	if (!BIsEnd()) {
		BMove(1);
		return 1;
	}
	return 0;
}

int
vi_prev_line(void)
{
	int moved = 0;

	vi_line_start();
	if (!BIsStart()) {
		BMove(-1);
		vi_line_start();
		moved = 1;
	}
	return moved;
}

static int
vi_col(void)
{
	return BGetCol();
}

static void
vi_set_col(int col)
{
	BMakeCol(col);
}

static void
vi_seek(long p)
{
	BToStart();
	while (p > 8192) {
		BMove(8192);
		p -= 8192;
	}
	if (p > 0)
		BMove((int)p);
}

static int
vi_digit(int c)
{
	return c >= '0' && c <= '9';
}

static int
vi_issep(int c)
{
	if (c == ' ' || c == '\t' || c == '\n')
		return 1;
	if (c == '(' || c == ')' || c == '[' || c == ']' ||
	    c == '{' || c == '}' || c == ',' || c == ';' ||
	    c == ':' || c == '\'' || c == '"' || c == '-')
		return 1;
	return 0;
}

static int
vi_word(int dir, int big)
{
	int c;

	if (dir > 0) {
		if (BIsEnd())
			return 0;
		BMove(1);
		while (!BIsEnd()) {
			c = Buff();
			if (!(big ? (c == ' ' || c == '\t' || c == '\n')
				  : vi_issep(c)))
				break;
			BMove(1);
		}
		return 1;
	}
	if (BIsStart())
		return 0;
	BMove(-1);
	while (!BIsStart()) {
		c = Buff();
		if (!(big ? (c == ' ' || c == '\t' || c == '\n')
			  : vi_issep(c)))
			break;
		BMove(-1);
	}
	while (!BIsStart()) {
		BMove(-1);
		c = Buff();
		if (big ? (c == ' ' || c == '\t' || c == '\n')
			: vi_issep(c)) {
			BMove(1);
			break;
		}
	}
	return 1;
}

static int
vi_word_end(int big)
{
	int c;

	if (BIsEnd())
		return 0;
	BMove(1);
	while (!BIsEnd()) {
		c = Buff();
		if (!(big ? (c == ' ' || c == '\t' || c == '\n')
			  : vi_issep(c)))
			break;
		BMove(1);
	}
	while (!BIsEnd()) {
		c = Buff();
		if (big ? (c == ' ' || c == '\t' || c == '\n')
			: vi_issep(c))
			break;
		BMove(1);
	}
	if (!BIsEnd())
		BMove(-1);
	return 1;
}

static int
vi_word_back(int big)
{
	return vi_word(0, big);
}

static int
vi_find(int dir, int c, int until)
{
	if (dir > 0) {
		BMove(1);
		while (!BIsEnd()) {
			if (Buff() == c) {
				if (until)
					BMove(-1);
				return 1;
			}
			BMove(1);
		}
	} else {
		BMove(-1);
		while (!BIsStart()) {
			if (Buff() == c) {
				if (until)
					BMove(1);
				return 1;
			}
			BMove(-1);
		}
	}
	return 0;
}

static int
vi_match(char *pat)
{
	char *p = pat;

	while (*p) {
		if (BIsEnd() || Buff() != *p)
			return 0;
		BMove(1);
		p++;
	}
	return 1;
}

int
vi_search(int dir, char *pat)
{
	MRK *start = vi_mark();
	int found = 0;

	if (!*pat)
		return 0;
	if (dir > 0) {
		if (!BIsEnd())
			BMove(1);
		for (;;) {
			MRK *cand = vi_mark();
			if (vi_match(pat)) {
				BPntToMrk(cand);
				vi_unkill(cand);
				found = 1;
				break;
			}
			BPntToMrk(cand);
			vi_unkill(cand);
			if (BIsEnd()) {
				BToStart();
				if (BIsAtMrk(start))
					break;
			} else
				BMove(1);
			if (BIsAtMrk(start))
				break;
		}
	} else {
		if (BIsStart())
			BToEnd();
		else
			BMove(-1);
		for (;;) {
			MRK *cand = vi_mark();
			if (vi_match(pat)) {
				BPntToMrk(cand);
				vi_unkill(cand);
				found = 1;
				break;
			}
			BPntToMrk(cand);
			vi_unkill(cand);
			if (BIsStart()) {
				BToEnd();
				if (BIsAtMrk(start))
					break;
			} else
				BMove(-1);
			if (BIsAtMrk(start))
				break;
		}
	}
	BPntToMrk(start);
	vi_unkill(start);
	return found;
}

static void
vi_clear(BUFF *b)
{
	MRK *e;

	BSwitchTo(b);
	BToEnd();
	e = vi_mark();
	BToStart();
	BDelToMrk((void *)e);
	vi_unkill(e);
}

/*
 * Undo is a journal of the logical changes: inserted and deleted
 * bytes at absolute positions.  It is replayed in reverse through
 * the buffer's own insert and delete routines, so page splits and
 * merges are undone by the code that made them.  The journal lives
 * in memory and is bounded; a change too large for it leaves the
 * text correct and simply has no undo.
 */
#define VI_JINS		1
#define VI_JDEL		2
#define VI_JBUDGET	4096

TYPEDEF struct vi_jent {
	int type;
	long pos;
	int len;
	char *data;
} JENT;

static JENT *vi_jents;
static int vi_jcount, vi_jcap, vi_jused;
static int vi_jactive, vi_jpending, vi_jfail, vi_jredo;
long vi_jstart;

static void
vi_jclear(void)
{
	int i;

	for (i = 0; i < vi_jcount; i++)
		if (vi_jents[i].data)
			free((void *) vi_jents[i].data);
	vi_jcount = 0;
	vi_jused = 0;
	vi_jactive = 0;
	vi_jpending = 0;
	vi_jfail = 0;
	vi_jredo = 0;
	vi_undovalid = 0;
}

void
vi_jbegin(void)
{
	vi_jpending = 1;
	vi_jactive = 1;
	vi_jstart = BLocation();
}

void
vi_jend(void)
{
	vi_jactive = 0;
	if (vi_jpending) {
		vi_jpending = 0;
		return;
	}
	if (vi_jfail) {
		vi_undovalid = 0;
		vi_message("Undo buffer full");
	} else
		vi_undovalid = vi_jcount > 0;
}

static void
vi_jnote(int kind, long pos, char *data, int len)
{
	JENT *e, *ne;
	char *d;
	int i, nc;

	if (!vi_jactive || vi_jfail || len <= 0 || cur_buff != filebuf)
		return;
	if (vi_jpending) {
		vi_jclear();
		vi_jactive = 1;
		vi_jpending = 0;
	}
	if (vi_jcount > 0) {
		e = &vi_jents[vi_jcount - 1];
		if (e->type == kind &&
		    ((kind == VI_JINS && e->pos + e->len == pos) ||
		     (kind == VI_JDEL && e->pos == pos))) {
			if (vi_jused + len > VI_JBUDGET) {
				vi_jfail = 1;
				return;
			}
			d = (char *) __malloc((unsigned) (e->len + len));
			if (!d) {
				vi_jfail = 1;
				return;
			}
			for (i = 0; i < e->len; i++)
				d[i] = e->data[i];
			for (i = 0; i < len; i++)
				d[e->len + i] = data[i];
			free((void *) e->data);
			e->data = d;
			e->len += len;
			vi_jused += len;
			return;
		}
	}
	if (vi_jused + (int) sizeof(JENT) + len > VI_JBUDGET) {
		vi_jfail = 1;
		return;
	}
	if (vi_jcount == vi_jcap) {
		nc = vi_jcap ? vi_jcap * 2 : 16;
		ne = (JENT *) __malloc((unsigned) (nc * sizeof(JENT)));
		if (!ne) {
			vi_jfail = 1;
			return;
		}
		for (i = 0; i < vi_jcount; i++) {
			ne[i].type = vi_jents[i].type;
			ne[i].pos = vi_jents[i].pos;
			ne[i].len = vi_jents[i].len;
			ne[i].data = vi_jents[i].data;
		}
		if (vi_jents)
			free((void *) vi_jents);
		vi_jents = ne;
		vi_jcap = nc;
	}
	d = (char *) __malloc((unsigned) len);
	if (!d) {
		vi_jfail = 1;
		return;
	}
	for (i = 0; i < len; i++)
		d[i] = data[i];
	e = &vi_jents[vi_jcount++];
	e->type = kind;
	e->pos = pos;
	e->len = len;
	e->data = d;
	vi_jused += (int) sizeof(JENT) + len;
}

static void
vi_undo(void)
{
	int i, j;
	long pos = vi_jstart;

	if (!vi_undovalid || vi_jfail || vi_jcount == 0) {
		Error("Already at oldest change");
		return;
	}
	vi_jactive = 0;
	if (!vi_jredo) {
		for (i = vi_jcount - 1; i >= 0; i--) {
			vi_seek(vi_jents[i].pos);
			if (vi_jents[i].type == VI_JINS)
				BDelete(vi_jents[i].len);
			else
				for (j = 0; j < vi_jents[i].len; j++)
					BInsert(vi_jents[i].data[j]);
		}
		vi_jredo = 1;
	} else {
		for (i = 0; i < vi_jcount; i++) {
			vi_seek(vi_jents[i].pos);
			if (vi_jents[i].type == VI_JINS)
				for (j = 0; j < vi_jents[i].len; j++)
					BInsert(vi_jents[i].data[j]);
			else
				BDelete(vi_jents[i].len);
		}
		vi_jredo = 0;
	}
	vi_modified = 1;
	vi_resetmarks();
	vi_seek(pos);
	vi_recenter = 1;
}

static void
vi_delete(MRK *a, MRK *b)
{
	BPntToMrk(a);
	BDelToMrk((void *)b);
	vi_modified = 1;
	vi_recenter = 1;
}

static void
vi_yank(MRK *a, MRK *b)
{
	vi_clear(yankbuf);
	BPntToMrk(a);
	BSwitchTo(yankbuf);
	BToEnd();
	BSwitchTo(filebuf);
	BPntToMrk(a);
	BCopyRgn((void *)b, (void *)yankbuf);
	vi_msg[0] = '\0';
}

static void
vi_put(int after)
{
	MRK *e, *save;

	if (yankbuf == 0)
		return;
	vi_jbegin();
	BSwitchTo(yankbuf);
	if (BIsStart() && BIsEnd()) {
		BSwitchTo(filebuf);
		vi_jend();
		return;
	}
	BToStart();
	BToEnd();
	e = vi_mark();
	BToStart();
	BSwitchTo(filebuf);
	if (vi_yankline) {
		if (after) {
			vi_line_end();
			if (!BIsEnd())
				BMove(1);
		} else
			vi_line_start();
	} else if (after)
		BMove(1);
	save = vi_mark();
	BSwitchTo(yankbuf);
	BCopyRgn((void *)e, (void *)filebuf);
	BSwitchTo(filebuf);
	BPntToMrk(save);
	vi_unkill(save);
	vi_unkill(e);
	vi_modified = 1;
	vi_recenter = 1;
	vi_jend();
}

static void
vi_resetmarks(void)
{
	if (vi_topmark)
		BKillMrk((void *)vi_topmark);
	vi_topmark = 0;
	BSwitchTo(filebuf);
	BToStart();
	vi_topmark = vi_mark();
	vi_recenter = 0;
}

/*
 * BReadFile always appends one empty page after the text.  While that
 * page is there the point can sit at the end of the page before it and
 * still not be BIsEnd(), and make_offset walks one byte past the page.
 * Trim the empty page so the last text page is the last page.
 */
static void
vi_trim(void)
{
	PAGE_DESC *p;

	if (!cur_buff)
		return;
	p = cur_buff->lastp;
	if (!p || p == cur_buff->firstp || p->plen != 0)
		return;
	if (p == cur_page)
		BToStart();
	if (cur_buff->pnt_page == p)
		cur_buff->pnt_page = cur_buff->firstp;
	free_page(cur_buff, p);
}

void
vi_load(char *name)
{
	int new;

	BSwitchTo(filebuf);
	new = BReadFile(name);
	vi_trim();
	if (name && *name)
		vi_str(vi_file, name);
	vi_modified = 0;
	vi_jclear();
	vi_resetmarks();
	vi_recenter = 1;
	if (!new)
		vi_message("[New File]");
	else
		vi_message("");
}

void
vi_quit(void)
{
	TFini();
	BFini();
	exit(0);
}

static void
vi_insert_key(int c)
{
	if (c == ESCAPE) {
		vi_state = VI_NORMAL;
		vi_message("");
		vi_jend();
		return;
	}
	if (c == '\r' || c == '\n') {
		BInsert('\n');
		vi_modified = 1;
		return;
	}
	if (c == 0177 || c == '\b') {
		if (BLocation() > vi_insstart) {
			BMove(-1);
			BDelete(1);
			vi_modified = 1;
		}
		return;
	}
	if (c == '\t') {
		BInsert('\t');
		vi_modified = 1;
		return;
	}
	BInsert(c);
	vi_modified = 1;
}

static void
vi_startinsert(int where)
{
	vi_state = VI_INSERT;
	switch (where) {
	case 'a':
		if (!BIsEnd())
			BMove(1);
		break;
	case 'A':
		vi_line_end();
		break;
	case 'I':
		vi_line_start();
		break;
	case 'o':
		vi_line_end();
		BInsert('\n');
		vi_modified = 1;
		break;
	case 'O':
		vi_line_start();
		BInsert('\n');
		BMove(-1);
		vi_modified = 1;
		break;
	}
	vi_insstart = BLocation();
}

static void
vi_operator(int op)
{
	int c, n, linewise = 0, big = 0;
	MRK *a, *b;

	c = TGetKb();
	n = vi_prenum ? vi_prenum : 1;
	if (c == op) {
		linewise = 1;
		c = 'j';
	}
	if (c == 'W' || c == 'B' || c == 'E')
		big = 1;
	if (linewise) {
		int i;

		vi_line_start();
		a = vi_mark();
		for (i = 0; i < n; i++)
			if (!vi_next_line() && i + 1 < n)
				break;
		b = vi_mark();
		vi_yankline = YANK_LINE;
	} else {
		a = vi_mark();
		for (n = vi_prenum ? vi_prenum : 1; n > 0; n--) {
			switch (c) {
			case 'h': if (!BIsStart()) BMove(-1); break;
			case 'l': if (!BIsEnd()) BMove(1); break;
			case 'j': vi_next_line(); break;
			case 'k': vi_prev_line(); break;
			case 'w': vi_word(1, big); break;
			case 'b': vi_word(0, big); break;
			case 'e': vi_word_end(big); break;
			case '0': vi_line_start(); break;
			case '$': vi_line_end(); break;
			case 'G': BToEnd(); vi_recenter = 1; break;
			}
		}
		b = vi_mark();
		vi_yankline = YANK_CHAR;
	}
	vi_yank(a, b);
	if (op != 'y') {
		vi_jbegin();
		vi_delete(a, b);
		if (op == 'c')
			vi_startinsert('i');
		else
			vi_jend();
	}
	vi_unkill(a);
	vi_unkill(b);
}

static void
vi_normal_key(int c)
{
	int n, col, hadcount;

	if (vi_digit(c) && (vi_prenum > 0 || c != '0')) {
		vi_prenum = vi_prenum * 10 + c - '0';
		return;
	}
	hadcount = vi_prenum != 0;
	n = vi_prenum ? vi_prenum : 1;
	vi_prenum = 0;
	vi_msg[0] = '\0';

	switch (c) {
	case 'h': case 'l': case 'j': case 'k':
		col = vi_col();
		while (n-- > 0) {
			if (c == 'h' && !BIsStart()) BMove(-1);
			else if (c == 'l' && !BIsEnd()) BMove(1);
			else if (c == 'j') { vi_next_line(); vi_set_col(col); }
			else if (c == 'k') { vi_prev_line(); vi_set_col(col); }
		}
		break;
	case '0': vi_line_start(); break;
	case '^':
		vi_line_start();
		while (!BIsEnd() && (Buff() == ' ' || Buff() == '\t'))
			BMove(1);
		break;
	case '$': vi_line_end(); break;
	case ' ': if (!BIsEnd()) BMove(1); break;
	case '\b': if (!BIsStart()) BMove(-1); break;
	case '+': vi_next_line(); break;
	case '-': vi_prev_line(); break;
	case 'w': case 'W':
		while (n-- > 0) vi_word(1, c == 'W');
		break;
	case 'b': case 'B':
		while (n-- > 0) vi_word(0, c == 'B');
		break;
	case 'e': case 'E':
		while (n-- > 0) vi_word_end(c == 'E');
		break;
	case 'G':
		if (hadcount) {
			BToStart();
			while (--n > 0 && vi_next_line())
				;
		} else {
			BToEnd();
			if (!BIsStart())
				BMove(-1);
		}
		vi_line_start();
		vi_recenter = 1;
		break;
	case 'g':
		c = TGetKb();
		if (c == 'g') {
			if (hadcount) {
				BToStart();
				while (--n > 0 && vi_next_line())
					;
			} else
				BToStart();
			vi_recenter = 1;
		}
		break;
	case 'i': vi_jbegin(); vi_startinsert('i'); break;
	case 'a': vi_jbegin(); vi_startinsert('a'); break;
	case 'I': vi_jbegin(); vi_startinsert('I'); break;
	case 'A': vi_jbegin(); vi_startinsert('A'); break;
	case 'o': vi_jbegin(); vi_startinsert('o'); break;
	case 'O': vi_jbegin(); vi_startinsert('O'); break;
	case 'x':
		if (!BIsEnd()) {
			vi_jbegin();
			while (n-- > 0 && !BIsEnd())
				BDelete(1);
			vi_modified = 1;
			vi_recenter = 1;
			vi_jend();
		}
		break;
	case 'X':
		if (!BIsStart()) {
			vi_jbegin();
			while (n-- > 0 && !BIsStart()) {
				BMove(-1);
				BDelete(1);
			}
			vi_modified = 1;
			vi_jend();
		}
		break;
	case 'd': case 'c': case 'y':
		vi_prenum = n;
		vi_operator(c);
		vi_prenum = 0;
		break;
	case 'p': vi_put(1); break;
	case 'P': vi_put(0); break;
	case 'u': vi_undo(); break;
	case 'J':
		vi_jbegin();
		vi_line_end();
		if (!BIsEnd()) {
			BDelete(1);
			BInsert(' ');
		}
		vi_modified = 1;
		vi_jend();
		break;
	case 'r':
		c = TGetKb();
		if (!BIsEnd()) {
			vi_jbegin();
			BDelete(1);
			BInsert(c);
			vi_modified = 1;
			vi_jend();
		}
		break;
	case '~':
		if (!BIsEnd()) {
			c = Buff();
			vi_jbegin();
			BDelete(1);
			if (c >= 'a' && c <= 'z') c -= 32;
			else if (c >= 'A' && c <= 'Z') c += 32;
			BInsert(c);
			vi_modified = 1;
			vi_jend();
		}
		break;
	case 'f': case 'F': case 't': case 'T':
		n = c;
		c = TGetKb();
		vi_find(n == 'f' || n == 't', c, n == 't' || n == 'T');
		break;
	case '/': case '?':
		vi_cmdline(c);
		break;
	case 'n':
		if (vi_lastpat[0])
			vi_search(1, vi_lastpat);
		break;
	case 'N':
		if (vi_lastpat[0])
			vi_search(0, vi_lastpat);
		break;
	case ':':
		vi_cmdline(':');
		break;
	case CTRL('F'):
		while (n-- > 0) {
			int i;
			for (i = 0; i < vi_rows - 2; i++)
				vi_next_line();
			vi_recenter = 1;
		}
		break;
	case CTRL('B'):
		while (n-- > 0) {
			int i;
			for (i = 0; i < vi_rows - 2; i++)
				vi_prev_line();
			vi_recenter = 1;
		}
		break;
	case CTRL('D'):
		while (n-- > 0) {
			int i;
			for (i = 0; i < vi_rows / 2; i++)
				vi_next_line();
			vi_recenter = 1;
		}
		break;
	case CTRL('U'):
		while (n-- > 0) {
			int i;
			for (i = 0; i < vi_rows / 2; i++)
				vi_prev_line();
			vi_recenter = 1;
		}
		break;
	default:
		break;
	}
}

/*
 * The screen image is kept row by row.  A row is rewritten only when
 * its rendered text differs from what is already on the terminal, so
 * a cursor move writes nothing but the status line, and an edit
 * rewrites only the rows it touched.
 */
void
vi_scr_reset(void)
{
	int i;

	TClrWind();
	for (i = 0; i < ROWMAX; i++)
		vi_oldlen[i] = 0;
}

static int
vi_cell(char *row, int len, int c)
{
	int i, w, tw;

	if (c == '\t') {
		tw = tabincr;
		if (tw < 1)
			tw = 8;
		w = tw - (len % tw);
		for (i = 0; i < w; i++)
			if (len < vi_cols - 1)
				row[len++] = ' ';
		return len;
	}
	if ((c > ' ' && c <= '~') ||
	    (flag8 && !(c == 0 || (c >= 7 && c <= 13) ||
			(c >= 27 && c <= 31)))) {
		if (len < vi_cols - 1)
			row[len++] = c;
		return len;
	}
	if (c & ~127) {
		if (len < vi_cols - 1)
			row[len++] = '~';
		c &= 127;
	}
	if (c < ' ' || c == 127) {
		if (len < vi_cols - 1)
			row[len++] = '^';
		if (len < vi_cols - 1)
			row[len++] = c ^ '@';
	} else if (len < vi_cols - 1)
		row[len++] = c;
	return len;
}

static int
vi_render(int *crow, int *ccol)
{
	MRK *cur = vi_mark();
	char row[COLMAX];
	int r, i, len, found = 0, c;

	BPntToMrk((void *)vi_topmark);
	for (r = 0; r < vi_rows; r++) {
		len = 0;
		if (BIsEnd())
			break;
		for (;;) {
			if (BIsAtMrk((void *)cur)) {
				*crow = r;
				*ccol = len;
				found = 1;
			}
			if (BIsEnd())
				break;
			c = Buff();
			if (c == '\n') {
				BMove(1);
				break;
			}
			len = vi_cell(row, len, c);
			if (len >= vi_cols - 1) {
				while (!BIsEnd() && Buff() != '\n')
					BMove(1);
				if (!BIsEnd())
					BMove(1);
				break;
			}
			BMove(1);
		}
		if (BIsAtMrk((void *)cur)) {
			*crow = r;
			*ccol = len;
			found = 1;
		}
		if (len != vi_oldlen[r] ||
		    (len && !cmpbuf(row, vi_oldrow[r], len))) {
			TSetPoint(r, 0);
			TCLEOL();
			for (i = 0; i < len; i++)
				TPrntChar(row[i]);
			for (i = 0; i < len; i++)
				vi_oldrow[r][i] = row[i];
			vi_oldlen[r] = len;
		}
	}
	for (; r < vi_rows; r++) {
		if (vi_oldlen[r]) {
			TSetPoint(r, 0);
			TCLEOL();
			vi_oldlen[r] = 0;
		}
	}
	if (!found && BIsAtMrk((void *)cur)) {
		*crow = r < vi_rows ? r : vi_rows - 1;
		*ccol = 0;
		found = 1;
	}
	BPntToMrk((void *)cur);
	vi_unkill(cur);
	return found;
}

static void
vi_display(void)
{
	int crow = 0, ccol = 0, found, i;
	MRK *cur;

	if (!vi_topmark) {
		BToStart();
		vi_topmark = vi_mark();
	}
	cur = vi_mark();
	if (vi_recenter) {
		BPntToMrk((void *)cur);
		vi_line_start();
		for (i = 0; i < vi_rows / 2; i++)
			vi_prev_line();
		vi_unkill(vi_topmark);
		vi_topmark = vi_mark();
		vi_recenter = 0;
	}
	for (;;) {
		BPntToMrk((void *)vi_topmark);
		if (BIsAfterMrk((void *)cur)) {
			vi_prev_line();
			vi_unkill(vi_topmark);
			vi_topmark = vi_mark();
			continue;
		}
		BPntToMrk((void *)cur);
		found = vi_render(&crow, &ccol);
		if (found)
			break;
		BPntToMrk((void *)vi_topmark);
		vi_next_line();
		vi_unkill(vi_topmark);
		vi_topmark = vi_mark();
	}
	vi_unkill(cur);
	vi_status();
	TSetPoint(crow, ccol);
	TForce();
}

static void
vi_status(void)
{
	char b[80];

	TSetPoint(vi_rows, 0);
	TCLEOL();
	TPrntStr(vi_file);
	if (vi_modified)
		TPrntStr(" [Modified]");
	TPrntStr("  ");
	if (vi_msg[0])
		TPrntStr(vi_msg);
	else {
		vi_num(b, BLocation());
		TPrntStr(b);
		TPrntStr(" bytes");
	}
	TForce();
}

/*
 * Size the page pool from the memory that is actually there.  The
 * image is loaded at the bottom of the 64K space and the stack starts
 * at the top; leave room for the stack and for the page descriptors
 * and substitution buffers that are allocated while editing.  Each
 * 1K frame costs 1032 bytes in this malloc (it rounds the request to
 * an internal block).
 */
#define VI_STACK	2048
#define VI_DYNAMIC	6000
#define VI_FRAME	1032

extern char *sbrk(int);
extern unsigned getsp(void);
extern int pagemax;

static void
vi_setpages(void)
{
	unsigned base, sp, avail;
	int n;

	base = (unsigned) sbrk(0);
	sp = getsp();
	if (sp <= base) {
		pagemax = PAGEMIN;
		return;
	}
	avail = sp - base;
	if (avail <= VI_STACK + VI_DYNAMIC) {
		pagemax = PAGEMIN;
		return;
	}
	n = (avail - VI_STACK - VI_DYNAMIC) / VI_FRAME;
	if (n < PAGEMIN)
		n = PAGEMIN;
	if (n > PAGEMAX)
		n = PAGEMAX;
	pagemax = n;
}

int
main(argc, argv)
	int argc;
	char *argv[];
{
	int swp;

	TInit(0);
	vi_rows = TMaxRow() - 1;
	vi_cols = TMaxCol();
	swp = create(uname(), UPDATE, 1);
	if (swp < 0) {
		Error("Cannot open swap file");
		exit(1);
	}
	vi_setpages();
	BInit(swp);
	filebuf = (BUFF *)BCreate();
	yankbuf = (BUFF *)BCreate();
	if (!filebuf || !yankbuf) {
		Error("No buffer free");
		exit(1);
	}
	BUndoNote = vi_jnote;
	if (argc > 1)
		vi_str(vi_file, argv[1]);
	else
		vi_str(vi_file, "main");
	vi_load(vi_file);
	BSwitchTo(filebuf);
	vi_state = VI_NORMAL;
	vi_prenum = 0;
	for (;;) {
		vi_display();
		if (!TKbPoll())
			continue;
		if (vi_state == VI_INSERT)
			vi_insert_key(TGetKb());
		else
			vi_normal_key(TGetKb());
	}
}
