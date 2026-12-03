/*
 * viex.c - the ex/colon command layer of vi.
 *
 * The address parser, the print/delete/substitute commands, the command
 * loop and the prompt live here rather than in vi.c.  vi.c is the
 * command layer over the paged buffer and the screen; this is the line
 * editor beside it.  The split keeps each translation unit inside what
 * pass0 can hold on a 64K process.
 */
#include "vi.h"

char vi_expat[80];
char *vi_exerr;

static void vi_exec(char *);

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

void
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
	char *p = s, *xarg;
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
	xarg = p;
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
	if (cmpstr(xarg, "p")) {
		long l = vi_curline();

		vi_ex_p(l, l);
		return;
	}
	if (cmpstr(xarg, "d")) {
		long l = vi_curline();

		vi_ex_d(l, l, 0);
		return;
	}
	if (cmpstr(xarg, "q")) {
		if (vi_modified && !force) {
			Error("No write since last change");
			return;
		}
		vi_quit();
	}
	if (cmpstr(xarg, "q!")) {
		vi_quit();
	}
	if (cmpstr(xarg, "w") || cmpstr(xarg, "wq") || cmpstr(xarg, "x")) {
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
		if (cmpstr(xarg, "w"))
			return;
		vi_quit();
	}
	if (cmpstr(xarg, "e")) {
		if (vi_modified && !force) {
			Error("No write since last change");
			return;
		}
		vi_load(*p ? p : vi_file);
		return;
	}
	if (cmpstr(xarg, "r")) {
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
	if (cmpstr(xarg, "f")) {
		vi_message(vi_file);
		return;
	}
	if (cmpstr(xarg, "=")) {
		char b[40];

		vi_num(b, vi_curline());
		vi_message(b);
		return;
	}
	if (cmpstr(xarg, "set")) {
		vi_message("options are fixed");
		return;
	}
	Error("Not a vi command");
}

