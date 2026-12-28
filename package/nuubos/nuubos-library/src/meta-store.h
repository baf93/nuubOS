/*
 * The games' sheets (title, story, year...), shared by nuubos-libraryd and
 * nuubos-scraper. A file per game took 128 KB of the card each: 4568 games,
 * 3 MB of text, 571 MB used (CubeXX, audit 2026-12-28). They are kept in one
 * file per system:
 *
 *   <root>/<system>/games.pack     records, the last one of a name counts:
 *       "=<bytes> <rom stem>\n" <bytes of key=value lines> "\n"
 *       "-0 <rom stem>\n\n"        the sheet was removed
 *
 * Records are appended, so a power cut can only cut the last one: reading
 * stops there and the next writing drops it. The file is written again when
 * more than half of it is old records.
 *
 * <rom stem>.txt files are still read, and win over the pack: older nuubOS,
 * a restored backup, a copy by hand. meta_fold() takes them into the pack.
 * A folder shared by Syncthing (.stfolder) keeps one file per game: two
 * consoles must never write the same file.
 */
#ifndef NUUBOS_META_STORE_H
#define NUUBOS_META_STORE_H

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#define META_PACK "games.pack"
#define META_SHEET_MAX (256 * 1024)

struct meta_rec {
	const char *stem, *data;	/* inside meta_pack.buf; data NULL = removed */
	size_t len, stem_len;
	size_t at;			/* order in the file */
};

struct meta_pack {
	char *buf;
	size_t size, valid;	/* bytes read, bytes of whole records */
	struct meta_rec *recs;	/* sorted by name, one per name */
	size_t count;
	size_t live;		/* bytes of the records that count */
};

/* The whole file, or NULL: errno ENOENT when there is none, anything else when
 * it could not be read whole (a card error, no memory). */
static inline char *meta_slurp(const char *path, size_t *size)
{
	struct stat st;
	size_t used = 0;
	char *buf;
	int fd = open(path, O_RDONLY | O_CLOEXEC);

	*size = 0;
	if (fd < 0)
		return NULL;
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size > 64 * 1024 * 1024 ||
	    !(buf = malloc((size_t)st.st_size + 1))) {
		close(fd);
		errno = EIO;
		return NULL;
	}
	while (used < (size_t)st.st_size) {
		ssize_t n = read(fd, buf + used, (size_t)st.st_size - used);

		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0)
			break;
		used += (size_t)n;
	}
	close(fd);
	if (used < (size_t)st.st_size) {
		free(buf);
		errno = EIO;
		return NULL;
	}
	buf[used] = '\0';
	*size = used;
	return buf;
}

/* The card takes "MARIO" and "Mario" for the same name: so does the pack. */
static inline int meta_name_order(const char *a, size_t an, const char *b, size_t bn)
{
	int c = strncasecmp(a, b, an < bn ? an : bn);

	return c ? c : an < bn ? -1 : an > bn;
}

static inline int meta_rec_order(const void *a, const void *b)
{
	const struct meta_rec *x = a, *y = b;
	int c = meta_name_order(x->stem, x->stem_len, y->stem, y->stem_len);

	if (c)
		return c;
	return x->at < y->at ? -1 : x->at > y->at;
}

static inline void meta_pack_free(struct meta_pack *p)
{
	free(p->buf);
	free(p->recs);
	memset(p, 0, sizeof(*p));
}

/* One record at `at`: its end, 0 when it is not whole. */
static inline size_t meta_rec_read(const char *buf, size_t size, size_t at, struct meta_rec *r)
{
	const char *nl = memchr(buf + at, '\n', size - at), *p = buf + at + 1;
	size_t len = 0, body;

	if (!nl || (buf[at] != '=' && buf[at] != '-') || p >= nl || *p < '0' || *p > '9')
		return 0;
	while (p < nl && *p >= '0' && *p <= '9' && len <= META_SHEET_MAX)
		len = len * 10 + (size_t)(*p++ - '0');
	if (len > META_SHEET_MAX || p >= nl || *p != ' ' || p + 1 >= nl)
		return 0;
	body = (size_t)(nl - buf) + 1;
	if (body + len + 1 > size || buf[body + len] != '\n')
		return 0;
	r->stem = p + 1;
	r->stem_len = (size_t)(nl - p) - 1;
	r->data = buf[at] == '=' ? buf + body : NULL;
	r->len = len;
	r->at = at;
	return body + len + 1;
}

/* Reads a system's pack (none: an empty one). False: it is there and could not
 * be read; nobody may write it then, that would be the end of its sheets. */
static inline bool meta_pack_load(struct meta_pack *p, const char *root, const char *sys)
{
	char path[PATH_MAX];
	size_t cap = 0, end, keep = 0;
	struct meta_rec r;

	memset(p, 0, sizeof(*p));
	if (snprintf(path, sizeof(path), "%s/%s/" META_PACK, root, sys) >= (int)sizeof(path))
		return true;
	p->buf = meta_slurp(path, &p->size);
	if (!p->buf && errno != ENOENT && errno != ENOTDIR)
		return false;
	while (p->buf && p->valid < p->size && (end = meta_rec_read(p->buf, p->size, p->valid, &r))) {
		if (p->count == cap) {
			struct meta_rec *n = realloc(p->recs, (cap = cap ? cap * 2 : 256) * sizeof(*n));

			if (!n) {
				meta_pack_free(p);
				return false;
			}
			p->recs = n;
		}
		p->recs[p->count++] = r;
		p->valid = end;
	}
	if (p->count)
		qsort(p->recs, p->count, sizeof(*p->recs), meta_rec_order);
	/* The last of each name; the names removed go too. */
	for (size_t i = 0; i < p->count; i++) {
		const struct meta_rec *a = &p->recs[i], *b = &p->recs[i + 1];

		if (i + 1 < p->count && !meta_name_order(a->stem, a->stem_len, b->stem, b->stem_len))
			continue;
		if (!a->data)
			continue;
		p->live += a->len + a->stem_len + 12;
		p->recs[keep++] = *a;
	}
	p->count = keep;
	return true;
}

static inline const struct meta_rec *meta_pack_find(const struct meta_pack *p, const char *stem)
{
	size_t lo = 0, hi = p->count, len = strlen(stem);

	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2;
		const struct meta_rec *r = &p->recs[mid];
		int c = meta_name_order(r->stem, r->stem_len, stem, len);

		if (!c)
			return r;
		if (c < 0)
			lo = mid + 1;
		else
			hi = mid;
	}
	return NULL;
}

static inline char *meta_rec_copy(const struct meta_rec *r, size_t *len)
{
	char *out = r ? malloc(r->len + 1) : NULL;

	if (!out)
		return NULL;
	memcpy(out, r->data, r->len);
	out[r->len] = '\0';
	*len = r->len;
	return out;
}

static inline bool meta_txt(char *out, size_t size, const char *root, const char *sys, const char *stem)
{
	return snprintf(out, size, "%s/%s/%s.txt", root, sys, stem) < (int)size;
}

/* A game's sheet (free() it), NULL when it has none. */
static inline char *meta_load(const char *root, const char *sys, const char *stem, size_t *len)
{
	struct meta_pack p;
	char path[PATH_MAX];
	char *out;

	*len = 0;
	if (meta_txt(path, sizeof(path), root, sys, stem) && (out = meta_slurp(path, len)))
		return out;
	if (!meta_pack_load(&p, root, sys))
		return NULL;
	out = meta_rec_copy(meta_pack_find(&p, stem), len);
	meta_pack_free(&p);
	return out;
}

/* Between programs that write (the pack is replaced, so its folder). */
static inline int meta_lock(const char *root, const char *sys)
{
	char path[PATH_MAX];
	int fd;

	snprintf(path, sizeof(path), "%s/%s", root, sys);
	fd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	while (fd >= 0 && flock(fd, LOCK_EX) != 0 && errno == EINTR)
		;
	return fd;
}

static inline bool meta_shared(const char *root)
{
	char path[PATH_MAX];

	snprintf(path, sizeof(path), "%s/.stfolder", root);
	return access(path, F_OK) == 0;
}

static inline bool meta_put(FILE *fp, const char *stem, size_t stem_len, const char *data, size_t len)
{
	fprintf(fp, "%c%zu %.*s\n", data ? '=' : '-', data ? len : 0, (int)stem_len, stem);
	if (data && len)
		fwrite(data, 1, len, fp);
	fputc('\n', fp);
	return !ferror(fp);
}

/* The pack written again: what counts of `p`, `extra` instead of the same
 * names. Safe at any moment: the old one is whole until the new one is. */
static inline bool meta_rewrite(const char *root, const char *sys, const struct meta_pack *p,
				const struct meta_pack *extra)
{
	char path[PATH_MAX - 8], tmp[PATH_MAX];
	bool ok = true;
	FILE *fp;

	if (snprintf(path, sizeof(path), "%s/%s/" META_PACK, root, sys) >= (int)sizeof(path))
		return false;
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	fp = fopen(tmp, "we");
	if (!fp)
		return false;
	for (size_t i = 0; ok && i < p->count; i++) {
		bool newer = false;

		for (size_t lo = 0, hi = extra ? extra->count : 0; lo < hi && !newer;) {
			size_t mid = lo + (hi - lo) / 2;
			const struct meta_rec *a = &extra->recs[mid], *b = &p->recs[i];
			int c = meta_name_order(a->stem, a->stem_len, b->stem, b->stem_len);

			if (!c)
				newer = true;
			else if (c < 0)
				lo = mid + 1;
			else
				hi = mid;
		}
		if (!newer)
			ok = meta_put(fp, p->recs[i].stem, p->recs[i].stem_len, p->recs[i].data, p->recs[i].len);
	}
	for (size_t i = 0; ok && extra && i < extra->count; i++)
		ok = meta_put(fp, extra->recs[i].stem, extra->recs[i].stem_len, extra->recs[i].data, extra->recs[i].len);
	ok = fflush(fp) == 0 && fsync(fileno(fp)) == 0 && ok;
	ok = fclose(fp) == 0 && ok;
	ok = ok && rename(tmp, path) == 0;
	if (!ok)
		unlink(tmp);
	return ok;
}

/* Stores a sheet (data NULL: removes it). The system's folder must be there. */
static inline bool meta_store(const char *root, const char *sys, const char *stem, const char *data, size_t len)
{
	struct meta_pack p = { 0 };
	char path[PATH_MAX - 8], tmp[PATH_MAX];
	bool ok = true, had;
	int lock, fd;
	FILE *fp;

	if (strchr(stem, '\n') || len > META_SHEET_MAX || !meta_txt(path, sizeof(path), root, sys, stem))
		return false;
	lock = meta_lock(root, sys);
	if (lock < 0)
		return !data;
	if (data && meta_shared(root)) {
		snprintf(tmp, sizeof(tmp), "%s.tmp", path);
		fp = fopen(tmp, "we");
		ok = fp && (!len || fwrite(data, 1, len, fp) == len);
		if (fp && fclose(fp) != 0)
			ok = false;
		if (!ok || rename(tmp, path) != 0) {
			unlink(tmp);
			ok = false;
		}
		close(lock);
		return ok;
	}
	ok = meta_pack_load(&p, root, sys);
	had = ok && meta_pack_find(&p, stem);
	if (ok && (data || had)) {
		snprintf(tmp, sizeof(tmp), "%s/%s/" META_PACK, root, sys);
		fd = open(tmp, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
		fp = fd >= 0 && ftruncate(fd, (off_t)p.valid) == 0 && lseek(fd, 0, SEEK_END) >= 0 ? fdopen(fd, "w") : NULL;
		if (!fp && fd >= 0)
			close(fd);
		ok = fp && meta_put(fp, stem, strlen(stem), data, len);
		/* It replaces a file that goes: on the card first. */
		if (ok && access(path, F_OK) == 0)
			ok = fflush(fp) == 0 && fsync(fileno(fp)) == 0;
		if (fp && fclose(fp) != 0)
			ok = false;
	}
	/* The old file last: it wins until the pack has the new sheet. */
	if (ok && unlink(path) != 0 && errno != ENOENT)
		ok = false;
	if (ok && p.valid > 64 * 1024 && p.live < p.valid / 2) {
		meta_pack_free(&p);
		if (meta_pack_load(&p, root, sys))
			(void)meta_rewrite(root, sys, &p, NULL);
	}
	meta_pack_free(&p);
	close(lock);
	return ok;
}

/* Every sheet of a system still in a file of its own, into its pack. Returns
 * how many, -1 when it could not (nothing is lost: the files stay). */
static inline int meta_fold_system(const char *root, const char *sys)
{
	struct meta_pack old = { 0 }, files = { 0 };
	char path[PATH_MAX];
	size_t cap = 0;
	int lock, done = 0;
	struct dirent *de;
	DIR *dir;
	bool ok = true;

	lock = meta_lock(root, sys);
	if (lock < 0)
		return 0;
	snprintf(path, sizeof(path), "%s/%s", root, sys);
	dir = meta_shared(root) ? NULL : opendir(path);
	while (dir && ok && (de = readdir(dir))) {
		size_t n = strlen(de->d_name), len;
		struct meta_rec *r;
		char *data;

		if (n < 5 || de->d_name[0] == '.' || strcmp(de->d_name + n - 4, ".txt") || strchr(de->d_name, '\n'))
			continue;
		if (snprintf(path, sizeof(path), "%s/%s/%s", root, sys, de->d_name) >= (int)sizeof(path) ||
		    !(data = meta_slurp(path, &len)))
			continue;
		if (len > META_SHEET_MAX) {
			free(data);
			continue;
		}
		if (files.count == cap) {
			r = realloc(files.recs, (cap = cap ? cap * 2 : 256) * sizeof(*r));
			if (!r) {
				free(data);
				ok = false;
				break;
			}
			files.recs = r;
		}
		r = &files.recs[files.count];
		*r = (struct meta_rec){ .stem = strndup(de->d_name, n - 4), .stem_len = n - 4, .data = data, .len = len };
		files.count++;
		if (!r->stem)
			ok = false;
	}
	if (dir)
		closedir(dir);
	if (ok && files.count) {
		qsort(files.recs, files.count, sizeof(*files.recs), meta_rec_order);
		ok = meta_pack_load(&old, root, sys) && meta_rewrite(root, sys, &old, &files);
		/* On the card for good before the first file goes. */
		if (ok)
			ok = syncfs(lock) == 0;
		for (size_t i = 0; ok && i < files.count; i++)
			if (meta_txt(path, sizeof(path), root, sys, files.recs[i].stem) && unlink(path) == 0)
				done++;
	}
	for (size_t i = 0; i < files.count; i++) {
		free((char *)files.recs[i].stem);
		free((char *)files.recs[i].data);
	}
	free(files.recs);
	meta_pack_free(&old);
	close(lock);
	return ok ? done : -1;
}

/* The other way, for a folder about to be shared: a file per game. */
static inline int meta_unfold_system(const char *root, const char *sys)
{
	struct meta_pack p = { 0 };
	char path[PATH_MAX - 8], tmp[PATH_MAX];
	int lock = meta_lock(root, sys), done = 0;
	bool ok = lock >= 0 && meta_pack_load(&p, root, sys);

	for (size_t i = 0; ok && i < p.count; i++) {
		char *stem = strndup(p.recs[i].stem, p.recs[i].stem_len);
		FILE *fp;

		ok = stem && meta_txt(path, sizeof(path), root, sys, stem);
		free(stem);
		if (!ok || access(path, F_OK) == 0)
			continue;
		snprintf(tmp, sizeof(tmp), "%s.tmp", path);
		fp = fopen(tmp, "we");
		ok = fp && fwrite(p.recs[i].data, 1, p.recs[i].len, fp) == p.recs[i].len;
		if (fp && fclose(fp) != 0)
			ok = false;
		if (!ok || rename(tmp, path) != 0) {
			unlink(tmp);
			ok = false;
		} else {
			done++;
		}
	}
	if (ok && p.buf && syncfs(lock) == 0) {
		snprintf(path, sizeof(path), "%s/%s/" META_PACK, root, sys);
		unlink(path);
	}
	meta_pack_free(&p);
	if (lock >= 0)
		close(lock);
	return ok ? done : -1;
}

/* All the systems: fold (or the other way); how many sheets moved. */
static inline int meta_fold(const char *root, bool fold)
{
	DIR *dir = opendir(root);
	struct dirent *de;
	int all = 0;

	while (dir && (de = readdir(dir))) {
		int n;

		if (de->d_name[0] == '.')
			continue;
		n = fold ? meta_fold_system(root, de->d_name) : meta_unfold_system(root, de->d_name);
		if (n < 0) {
			all = -1;
			break;
		}
		all += n;
	}
	if (dir)
		closedir(dir);
	return all;
}

#endif
