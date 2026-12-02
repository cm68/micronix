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
char vi_expat[80];
char *vi_exerr;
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

static MRK *vi_mark(void);
static void vi_unkill(MRK *m);
static void vi_line_start(void);
static void vi_line_end(void);
static int vi_next_line(void);
static int vi_prev_line(void);
static int vi_col(void);
static void vi_set_col(int col);
static int vi_word(int, int);
static int vi_word_end(int);
static int vi_word_back(int);
static int vi_find(int, int, int);
static int vi_search(int, char *);
static int vi_match(char *);
static void vi_display(void);
static int vi_render(int *, int *);
static void vi_status(void);
static void vi_jbegin(void);
static void vi_jend(void);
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
static void vi_cmdline(int);
static void vi_exec(char *);
static void vi_prompt(char *, char *, int);
static void vi_message(char *);
static void vi_resetmarks(void);
static void vi_load(char *);
static void vi_quit(void);
static int vi_digit(int);
static void vi_str(char *, char *);
static void vi_num(char *, long);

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

static void
vi_message(char *s)
{
	char *d = vi_msg;
	int n = sizeof(vi_msg) - 1;

	while (*s && n-- > 0)
		*d++ = *s++;
	*d = '\0';
}

static void
vi_str(char *d, char *s)
{
	while (*s)
		*d++ = *s++;
	*d = '\0';
}

static void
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

static MRK *
vi_mark(void)
{
	return (MRK *)BCreMrk();
}

static void
vi_unkill(MRK *m)
{
	if (m)
		BKillMrk((void *)m);
}

static void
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

static void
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

static int
vi_next_line(void)
{
	vi_line_end();
	if (!BIsEnd()) {
		BMove(1);
		return 1;
	}
	return 0;
}

static int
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

static int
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
static long vi_jstart;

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

static void
vi_jbegin(void)
{
	vi_jpending = 1;
	vi_jactive = 1;
	vi_jstart = BLocation();
}

static void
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

static void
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

static void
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

static void
vi_prompt(char *label, char *buf, int size)
{
	int i = 0, c;

	vi_str(buf, "");
	for (;;) {
		TSetPoint(vi_rows, 0);
		TCLEOL();
		TPrntStr(label);
		TPrntStr(buf);
		TForce();
		c = TGetKb();
		if (c == ESCAPE) {
			buf[0] = '\0';
			return;
		}
		if (c == CTRL('V')) {
			/* quote the next byte, so a CR can go in a pattern */
			c = TGetKb();
			if (i < size - 1) {
				buf[i++] = c;
				buf[i] = '\0';
			}
			continue;
		}
		if (c == '\r' || c == '\n') {
			buf[i] = '\0';
			return;
		}
		if (c == 0177 || c == '\b') {
			if (i > 0)
				buf[--i] = '\0';
			continue;
		}
		if (i < size - 1) {
			buf[i++] = c;
			buf[i] = '\0';
		}
	}
}

static void
vi_cmdline(int first)
{
	if (first == ':' || first == '/' || first == '?') {
		vi_prompt(first == ':' ? ":" : (first == '/' ? "/" : "?"),
		    vi_cmd, sizeof(vi_cmd));
		if (first == ':') {
			if (vi_cmd[0])
				vi_exec(vi_cmd);
		} else {
			if (vi_cmd[0])
				vi_str(vi_lastpat, vi_cmd);
			if (vi_lastpat[0]) {
				vi_search(first == '/', vi_lastpat);
				vi_recenter = 1;
			}
		}
	}
}

/*
 * ex addresses.  An address is a line number, ., $, or /pattern/ or
 * ?pattern/ (the pattern is the editor's search string), and a range
 * is one address or two separated by a comma.  The addresses are
 * resolved before the command is looked at.
 */
static long
vi_curline(void)
{
	long n = 1;
	MRK *m = vi_mark();

	BToStart();
	while (BIsBeforeMrk((void *)m)) {
		if (Buff() == '\n')
			n++;
		BMove(1);
	}
	BPntToMrk((void *)m);
	vi_unkill(m);
	return n;
}

static long
vi_lastline(void)
{
	long n = 1;
	int lastnl = 0;
	MRK *m = vi_mark();

	BToStart();
	while (!BIsEnd()) {
		lastnl = Buff() == '\n';
		if (lastnl)
			n++;
		BMove(1);
	}
	if (lastnl)
		n--;
	BPntToMrk((void *)m);
	vi_unkill(m);
	return n;
}

static void
vi_goto_line(long n)
{
	long l;

	BToStart();
	for (l = 1; l < n; l++)
		if (!vi_next_line())
			break;
	vi_line_start();
}

static char *
vi_getline(long n, long *lenp)
{
	MRK *m;
	char *buf, *d;
	long len;

	vi_goto_line(n);
	m = vi_mark();
	len = 0;
	while (!BIsEnd() && Buff() != '\n') {
		len++;
		BMove(1);
	}
	BPntToMrk((void *)m);
	if (len > 20000) {       /* more than the substitution heap */
		vi_unkill(m);
		return 0;
	}
	buf = (char *)__malloc((unsigned) len + 1);
	if (!buf) {
		vi_unkill(m);
		return 0;
	}
	d = buf;
	while (!BIsEnd() && Buff() != '\n') {
		*d++ = Buff();
		BMove(1);
	}
	*d = '\0';
	vi_unkill(m);
	*lenp = len;
	return buf;
}

static int
vi_line_has(long n)
{
	char *buf;
	long len;
	int ok;

	buf = vi_getline(n, &len);
	if (!buf)
		return 0;
	ok = re_match(buf);
	free((void *) buf);
	return ok;
}

static long
vi_find_line(long base, int dir)
{
	long last, l, i, x;

	last = vi_lastline();
	if (last < 1)
		last = 1;
	if (base < 1)
		base = 1;
	for (i = 1; i <= last; i++) {
		if (dir > 0)
			x = base - 1 + i;
		else
			x = base - 1 + last * 2 - i;
		x %= last;
		l = x + 1;
		if (vi_line_has(l))
			return l;
	}
	return 0;
}

static int
vi_parse_addr(char **pp, long *out, int *given, long base, int *search)
{
	char *p = *pp;
	char pat[80];
	int i, delim;
	long n;

	while (*p == ' ' || *p == '\t')
		p++;
	*given = 0;
	*search = 0;
	if (*p >= '0' && *p <= '9') {
		n = 0;
		while (*p >= '0' && *p <= '9') {
			n = n * 10 + *p - '0';
			p++;
		}
		*out = n;
		*given = 1;
	} else if (*p == '.') {
		p++;
		*out = vi_curline();
		*given = 1;
	} else if (*p == '$') {
		p++;
		*out = vi_lastline();
		*given = 1;
	} else if (*p == '/' || *p == '?') {
		delim = *p++;
		i = 0;
		while (*p && *p != delim) {
			if (*p == '\\' && p[1]) {
				if (i < (int) sizeof(pat) - 1)
					pat[i++] = *p;
				p++;
			}
			if (i < (int) sizeof(pat) - 1)
				pat[i++] = *p;
			p++;
		}
		if (*p != delim)
			return -1;
		p++;
		pat[i] = '\0';
		if (!pat[0]) {
			if (!vi_expat[0])
				return -1;
			vi_str(pat, vi_expat);
		} else
			vi_str(vi_expat, pat);
		if (base < 0)
			base = vi_curline();
		if (re_compile(pat) < 0)
			return -1;
		n = vi_find_line(base, delim == '/');
		if (n < 1) {
			vi_exerr = "Pattern not found";
			return -1;
		}
		*search = 1;
		*out = n;
		*given = 1;
	} else {
		*pp = p;
		return 0;
	}
	*pp = p;
	return 1;
}

static int
vi_ex_parse(char **pp, long *a1, long *a2, int *naddr, int *search)
{
	char *p = *pp;
	long v;
	int g, r, s1, s2;

	*naddr = 0;
	*search = 0;
	if (*p == '%') {
		p++;
		*a1 = 1;
		*a2 = vi_lastline();
		*naddr = 2;
		*pp = p;
		return 0;
	}
	r = vi_parse_addr(&p, &v, &g, -1, &s1);
	if (r < 0)
		return -1;
	if (!g) {
		if (*p == ',' || *p == ';') {
			v = vi_curline();
			g = 1;
		} else {
			*pp = p;
			return 0;
		}
	}
	*a1 = v;
	*a2 = v;
	*naddr = 1;
	*search = s1;
	if (*p == ',' || *p == ';') {
		p++;
		r = vi_parse_addr(&p, &v, &g, *a1, &s2);
		if (r < 0)
			return -1;
		if (!g)
			v = vi_lastline();
		*a2 = v;
		*naddr = 2;
		*search = 0;
	}
	*pp = p;
	return 0;
}

static void
vi_rawstr(char *s)
{
	while (*s) {
		if (*s == '\n')
			TPutChar('\r');
		TPutChar(*s++);
	}
}

static void
vi_exputline(void)
{
	int c, col = 0, tw;

	tw = tabincr;
	if (tw < 1)
		tw = 8;
	while (!BIsEnd() && (c = Buff()) != '\n') {
		if (c == '\t') {
			do {
				TPutChar(' ');
				col++;
			} while (col % tw);
		} else if (c < ' ' || c == 127) {
			TPutChar('^');
			TPutChar(c ^ '@');
			col += 2;
		} else {
			TPutChar(c);
			col++;
		}
		BMove(1);
	}
	vi_rawstr("\n");
}

static void
vi_more(void)
{
	vi_rawstr("-- More --");
	K_Flush();
	TGetKb();
	vi_rawstr("\n");
}

static void
vi_scr_reset(void)
{
	int i;

	TClrWind();
	for (i = 0; i < ROWMAX; i++)
		vi_oldlen[i] = 0;
}

static void
vi_show_line(void)
{
	char b[80];
	int i = 0, c;
	MRK *m = vi_mark();

	while (!BIsEnd() && (c = Buff()) != '\n' && i < (int) sizeof(b) - 1) {
		b[i++] = c;
		BMove(1);
	}
	b[i] = '\0';
	BPntToMrk((void *)m);
	vi_unkill(m);
	vi_message(b);
}

static void
vi_ex_p(long a1, long a2)
{
	long l;
	int count = 0;

	if (a1 == a2) {
		vi_goto_line(a1);
		vi_show_line();
		vi_recenter = 1;
		return;
	}
	vi_rawstr("\n");
	for (l = a1; l <= a2; l++) {
		vi_goto_line(l);
		vi_exputline();
		count++;
		if (count >= vi_rows - 1 && l < a2) {
			vi_more();
			count = 0;
		}
	}
	if (count > 0)
		vi_more();
	vi_scr_reset();
	vi_goto_line(a2);
	vi_recenter = 1;
}

static void
vi_ex_p_all(void)
{
	long l, last, prev = 0;
	int count = 0;

	last = vi_lastline();
	vi_rawstr("\n");
	for (l = 1; l <= last; l++) {
		if (!vi_line_has(l))
			continue;
		prev = l;
		vi_goto_line(l);
		vi_exputline();
		count++;
		if (count >= vi_rows - 1 && l < last) {
			vi_more();
			count = 0;
		}
	}
	if (!prev) {
		vi_scr_reset();
		vi_message("Pattern not found");
		return;
	}
	if (count > 0)
		vi_more();
	vi_scr_reset();
	vi_goto_line(prev);
	vi_recenter = 1;
}

static void
vi_del_range(long a1, long a2)
{
	MRK *s, *e;

	vi_goto_line(a1);
	s = vi_mark();
	vi_goto_line(a2);
	vi_line_end();
	if (!BIsEnd())
		BMove(1);
	e = vi_mark();
	BPntToMrk((void *)s);
	if (BIsAtMrk((void *)e)) {
		vi_unkill(s);
		vi_unkill(e);
		return;
	}
	BDelToMrk((void *)e);
	vi_unkill(s);
	vi_unkill(e);
	vi_modified = 1;
	vi_recenter = 1;
}

static void
vi_ex_d(long a1, long a2, int isearch)
{
	long l, last, startpos;
	int saved = 0;
	MRK *orig;

	if (BLength((void *)filebuf) == 0)
		return;
	startpos = BLocation();
	if (!isearch) {
		vi_jbegin();
		vi_jstart = startpos;
		vi_del_range(a1, a2);
		vi_jend();
		return;
	}
	orig = vi_mark();
	last = vi_lastline();
	l = 1;
	while (l <= last) {
		if (vi_line_has(l)) {
			if (!saved) {
				vi_jbegin();
				vi_jstart = startpos;
				saved = 1;
			}
			vi_del_range(l, l);
			last--;
		} else
			l++;
	}
	if (saved)
		vi_jend();
	if (!saved)
		BPntToMrk((void *)orig);
	vi_unkill(orig);
}

static int
vi_alnum(int c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
	    (c >= '0' && c <= '9');
}

/*
 * Append len bytes of s to a malloc'd string that grows to at most
 * 20001 bytes.  The caller keeps the capacity in cap and the length
 * in n.
 */
static int
vi_sapp(char **buf, int *cap, int *n, char *s, int len)
{
	int i, nc;
	char *nb;

	if (*n + len + 1 > *cap) {
		nc = *cap;
		while (nc < *n + len + 1) {
			if (nc > 10000) {
				nc = 20001;
				break;
			}
			nc *= 2;
		}
		if (*n + len + 1 > nc)
			return -1;
		nb = (char *)__malloc((unsigned) nc);
		if (!nb)
			return -1;
		for (i = 0; i < *n; i++)
			nb[i] = (*buf)[i];
		free((void *) *buf);
		*buf = nb;
		*cap = nc;
	}
	while (len-- > 0)
		(*buf)[(*n)++] = *s++;
	return 0;
}

/*
 * Expand the replacement text for the match just found.  & is the
 * whole match,  .. \9 are groups, \& and \ are literals, and a
 * backslash before anything else quotes it.
 */
static int
vi_srep(char **out, int *cap, int *n, char *rep)
{
	char *p = rep;
	char *s, *e;
	int i;

	while (*p) {
		if (*p == '&') {
			if (vi_sapp(out, cap, n, re_start, (int)(re_end - re_start)) < 0)
				return -1;
			p++;
		} else if (*p == '\\' && p[1]) {
			p++;
			if (*p >= '1' && *p <= '9') {
				i = *p - '1';
				s = re_group_start(i);
				e = re_group_end(i);
				if (s && e)
					if (vi_sapp(out, cap, n, s, (int)(e - s)) < 0)
						return -1;
			} else if (*p == '&') {
				if (vi_sapp(out, cap, n, "&", 1) < 0)
					return -1;
			} else if (*p == '\\') {
				if (vi_sapp(out, cap, n, "\\", 1) < 0)
					return -1;
			} else {
				if (vi_sapp(out, cap, n, p, 1) < 0)
					return -1;
			}
			p++;
		} else {
			if (vi_sapp(out, cap, n, p, 1) < 0)
				return -1;
			p++;
		}
	}
	return 0;
}

static char *
vi_sub_line(char *line, char *rep, int global, int *didmatch, long *lenp)
{
	char *out, *pos;
	int cap, n;
	long len;

	len = lenstr(line);
	cap = (int) len + 64;
	if (cap > 20001)
		cap = 20001;
	out = (char *)__malloc((unsigned) cap);
	if (!out)
		return 0;
	n = 0;
	*didmatch = 0;
	pos = line;
	for (;;) {
		if (!re_match(pos))
			break;
		*didmatch = 1;
		if (vi_sapp(&out, &cap, &n, pos, (int)(re_start - pos)) < 0)
			goto bad;
		if (vi_srep(&out, &cap, &n, rep) < 0)
			goto bad;
		if (re_end == re_start) {
			if (*re_end) {
				if (vi_sapp(&out, &cap, &n, re_end, 1) < 0)
					goto bad;
				pos = re_end + 1;
			} else {
				pos = re_end;
				break;
			}
		} else
			pos = re_end;
		if (!global || re_anchored())
			break;
	}
	if (vi_sapp(&out, &cap, &n, pos, (int) lenstr(pos)) < 0)
		goto bad;
	out[n] = '\0';
	*lenp = n;
	return out;
bad:
	free((void *) out);
	return 0;
}

static void
vi_ex_s(char *p, long a1, long a2)
{
	char delim, pat[80], rep[80];
	int pi, ri, global, print, i;
	long l, changed = 0, startpos;
	int saved = 0, matched = 0, printed = 0, count = 0;
	MRK *orig;

	delim = *p++;
	pi = 0;
	while (*p && *p != delim) {
		if (*p == '\\' && p[1]) {
			if (pi < (int) sizeof(pat) - 1)
				pat[pi++] = *p;
			p++;
		}
		if (pi < (int) sizeof(pat) - 1)
			pat[pi++] = *p;
		p++;
	}
	if (*p != delim) {
		Error("Bad substitute");
		return;
	}
	p++;
	pat[pi] = '\0';
	ri = 0;
	while (*p && *p != delim) {
		if (*p == '\\' && p[1]) {
			if (ri < (int) sizeof(rep) - 1)
				rep[ri++] = *p;
			p++;
		}
		if (ri < (int) sizeof(rep) - 1)
			rep[ri++] = *p;
		p++;
	}
	if (*p != delim) {
		Error("Bad substitute");
		return;
	}
	p++;
	rep[ri] = '\0';
	global = print = 0;
	while (*p) {
		if (*p == 'g')
			global = 1;
		else if (*p == 'p')
			print = 1;
		else if (*p != ' ' && *p != '\t') {
			Error("Bad substitute");
			return;
		}
		p++;
	}
	if (!pat[0]) {
		if (vi_expat[0])
			vi_str(pat, vi_expat);
		else if (vi_lastpat[0])
			vi_str(pat, vi_lastpat);
		else {
			Error("No previous pattern");
			return;
		}
	} else
		vi_str(vi_expat, pat);
	if (re_compile(pat) < 0) {
		Error("Bad pattern");
		return;
	}
	startpos = BLocation();
	orig = vi_mark();
	for (l = a1; l <= a2; l++) {
		char *line, *new;
		long len, oldlen, pfx, sfx;
		int didmatch;

		line = vi_getline(l, &len);
		if (!line)
			continue;
		oldlen = len;
		new = vi_sub_line(line, rep, global, &didmatch, &len);
		if (didmatch)
			matched = 1;
		if (didmatch && new && !cmpstr(line, new)) {
			if (!saved) {
				vi_jbegin();
				vi_jstart = startpos;
				saved = 1;
			}
			/*
			 * Replace only the differing middle of the line.
			 * Removing a carriage return is then a one-byte
			 * delete, not a delete and insert of the whole line.
			 */
			pfx = 0;
			while (pfx < oldlen && pfx < len && line[pfx] == new[pfx])
				pfx++;
			sfx = 0;
			while (sfx < oldlen - pfx && sfx < len - pfx &&
			       line[oldlen - 1 - sfx] == new[len - 1 - sfx])
				sfx++;
			vi_goto_line(l);
			for (i = 0; i < pfx; i++)
				BMove(1);
			if (oldlen - pfx - sfx > 0)
				BDelete((unsigned) (oldlen - pfx - sfx));
			for (i = pfx; i < len - sfx; i++)
				BInsert(new[i]);
			vi_modified = 1;
			changed = l;
			if (print) {
				if (!printed) {
					vi_rawstr("\n");
					printed = 1;
				}
				vi_goto_line(l);
				vi_exputline();
				count++;
				if (count >= vi_rows - 1) {
					vi_more();
					count = 0;
				}
			}
		}
		if (new)
			free((void *) new);
		free((void *) line);
	}
	if (saved)
		vi_jend();
	if (!matched) {
		BPntToMrk((void *)orig);
		vi_unkill(orig);
		Error("No match");
		return;
	}
	if (printed) {
		if (count > 0)
			vi_more();
		vi_scr_reset();
	} else if (!saved)
		BPntToMrk((void *)orig);
	vi_unkill(orig);
	if (changed) {
		vi_goto_line(changed);
		vi_recenter = 1;
	}
}

static void
vi_exec(char *s)
{
	char *p = s, *arg;
	char *d;
	long a1, a2;
	int naddr, isearch = 0, force = 0;

	while (*p == ' ' || *p == '\t')
		p++;
	if (!*p)
		return;
	vi_exerr = 0;
	if (vi_ex_parse(&p, &a1, &a2, &naddr, &isearch) < 0) {
		Error(vi_exerr ? vi_exerr : "Bad address");
		return;
	}
	while (*p == ' ' || *p == '\t')
		p++;
	if (naddr) {
		long last = vi_lastline();

		if (a1 < 1)
			a1 = 1;
		if (a2 < 1)
			a2 = 1;
		if (a1 > last)
			a1 = last;
		if (a2 > last)
			a2 = last;
		if (a1 > a2) {
			long t = a1;

			a1 = a2;
			a2 = t;
		}
		if (*p == 's' && p[1] && !vi_alnum(p[1])) {
			vi_ex_s(p + 1, a1, a2);
			return;
		}
		if (*p == 'p') {
			if (isearch)
				vi_ex_p_all();
			else
				vi_ex_p(a1, a2);
			return;
		}
		if (*p == 'd') {
			vi_ex_d(a1, a2, isearch);
			return;
		}
		if (*p == '=') {
			char b[40];

			vi_num(b, a2);
			vi_message(b);
			return;
		}
		if (!*p) {
			vi_goto_line(a2);
			vi_recenter = 1;
			return;
		}
		Error("Address not allowed");
		return;
	}
	if (*p == 's' && p[1] && !vi_alnum(p[1])) {
		long l = vi_curline();

		vi_ex_s(p + 1, l, l);
		return;
	}
	arg = p;
	while (*p && *p != ' ')
		p++;
	if (*p) {
		*p++ = '\0';
		while (*p == ' ')
			p++;
	}
	if (p[-1] == '!') {
		p[-1] = '\0';
		force = 1;
	}
	if (cmpstr(arg, "p")) {
		long l = vi_curline();

		vi_ex_p(l, l);
		return;
	}
	if (cmpstr(arg, "d")) {
		long l = vi_curline();

		vi_ex_d(l, l, 0);
		return;
	}
	if (cmpstr(arg, "q")) {
		if (vi_modified && !force) {
			Error("No write since last change");
			return;
		}
		vi_quit();
	}
	if (cmpstr(arg, "q!")) {
		vi_quit();
	}
	if (cmpstr(arg, "w") || cmpstr(arg, "wq") || cmpstr(arg, "x")) {
		d = *p ? p : vi_file;
		if (!*d) {
			Error("No file name");
			return;
		}
		if (!BWriteFile(d))
			Error("Write error");
		else {
			vi_modified = 0;
			vi_message("written");
		}
		if (cmpstr(arg, "w"))
			return;
		vi_quit();
	}
	if (cmpstr(arg, "e")) {
		if (vi_modified && !force) {
			Error("No write since last change");
			return;
		}
		vi_load(*p ? p : vi_file);
		return;
	}
	if (cmpstr(arg, "r")) {
		BUFF *tb;
		MRK *e, *save;

		if (!*p) {
			Error("No file name");
			return;
		}
		tb = (BUFF *)BCreate();
		if (!tb) {
			Error("No buffer free");
			return;
		}
		BSwitchTo(tb);
		if (!BReadFile(p)) {
			BDelBuff((void *)tb);
			BSwitchTo(filebuf);
			Error("Cannot read file");
			return;
		}
		BToStart();
		BToEnd();
		e = vi_mark();
		BToStart();
		vi_jbegin();
		BSwitchTo(filebuf);
		save = vi_mark();
		BSwitchTo(tb);
		BCopyRgn((void *)e, (void *)filebuf);
		BSwitchTo(filebuf);
		BPntToMrk(save);
		vi_unkill(save);
		vi_unkill(e);
		BDelBuff((void *)tb);
		vi_modified = 1;
		vi_jend();
		return;
	}
	if (cmpstr(arg, "f")) {
		vi_message(vi_file);
		return;
	}
	if (cmpstr(arg, "=")) {
		char b[40];

		vi_num(b, vi_curline());
		vi_message(b);
		return;
	}
	if (cmpstr(arg, "set")) {
		vi_message("options are fixed");
		return;
	}
	Error("Not a vi command");
}

/*
 * The screen image is kept row by row.  A row is rewritten only when
 * its rendered text differs from what is already on the terminal, so
 * a cursor move writes nothing but the status line, and an edit
 * rewrites only the rows it touched.
 */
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
