/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nuubos-themestore: the nuubOS theme catalogue (docs/dev/theming.md
 * "Sharing").
 *
 *   list      fetch the catalogue, verify its Ed25519 signature (the
 *             release key of the OTA updates) and print its themes;
 *             offline, the last verified copy
 *   get ID    download that theme's .nuubtheme, check its size and
 *             SHA-256 against the verified catalogue, install it
 *             (nuubos-themectl install --force)
 *
 * Catalogue (catalog + catalog.sig, raw 64-byte signature):
 *   format=1
 *   theme=<id>\t<version>\t<name>\t<author>\t<min nuubOS>\t<bytes>\t<sha256>\t<file>
 *   end=1
 * Hosts in order: SourceForge, then the GitHub release "themes".
 * Output: theme= lines, then ok=1 or error=<word>.
 */
#include <curl/curl.h>
#include <errno.h>
#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef STORE_PUBKEY_HEX
#define STORE_PUBKEY_HEX ""
#endif
#ifndef STORE_DIR
#define STORE_DIR "/userdata/.nuubos-themes"
#endif
#ifndef THEMECTL
#define THEMECTL "/usr/bin/nuubos-themectl"
#endif
#define CATALOG_MAX 65536
#define THEME_MAX (64L * 1024 * 1024)

static const char *const hosts[] = {
#ifdef STORE_TEST_URL
	STORE_TEST_URL,
#else
	"https://downloads.sourceforge.net/project/nuubos/themes/",
	"https://github.com/nuubos/nuubOS/releases/download/themes/",
#endif
};

static int fetch(const char *url, const char *path, long max)
{
	FILE *fp = fopen(path, "wb");
	CURL *c;
	CURLcode rc;
	long code = 0;

	if (!fp)
		return -1;
	c = curl_easy_init();
	if (!c) {
		fclose(fp);
		return -1;
	}
	curl_easy_setopt(c, CURLOPT_URL, url);
	curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(c, CURLOPT_USERAGENT, "nuubOS-themes");
	curl_easy_setopt(c, CURLOPT_WRITEDATA, fp);
	curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
	curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 15L);
	curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L);
	curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 60L);
	curl_easy_setopt(c, CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)max);
	rc = curl_easy_perform(c);
	curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
	curl_easy_cleanup(c);
	if (fclose(fp) != 0 || rc != CURLE_OK || code >= 400) {
		unlink(path);
		return -1;
	}
	return 0;
}

static long read_file(const char *path, unsigned char *buf, long size)
{
	FILE *fp = fopen(path, "rb");
	long n;

	if (!fp)
		return -1;
	n = (long)fread(buf, 1, (size_t)size, fp);
	if (ferror(fp) || !feof(fp))
		n = -1;
	fclose(fp);
	return n;
}

static unsigned char catalog[CATALOG_MAX + 1];

static int verified(const char *path, const char *sig_path)
{
	unsigned char pk[crypto_sign_PUBLICKEYBYTES], sig[crypto_sign_BYTES + 1];
	size_t len;
	long n, s;

	if (strlen(STORE_PUBKEY_HEX) != 2 * crypto_sign_PUBLICKEYBYTES ||
	    sodium_hex2bin(pk, sizeof(pk), STORE_PUBKEY_HEX, strlen(STORE_PUBKEY_HEX), NULL, &len, NULL) != 0)
		return 0;
	n = read_file(path, catalog, CATALOG_MAX);
	s = read_file(sig_path, sig, sizeof(sig));
	if (n <= 0 || s != crypto_sign_BYTES)
		return 0;
	catalog[n] = '\0';
	return crypto_sign_verify_detached(sig, catalog, (unsigned long long)n, pk) == 0 &&
	       strncmp((char *)catalog, "format=1\n", 9) == 0;
}

/* A fresh verified catalogue in STORE_DIR/catalog, else the last one. */
static int load_catalog(void)
{
	size_t i;

	mkdir(STORE_DIR, 0755);
	for (i = 0; i < sizeof(hosts) / sizeof(hosts[0]); i++) {
		char url[512];

		snprintf(url, sizeof(url), "%scatalog", hosts[i]);
		if (fetch(url, STORE_DIR "/catalog.new", CATALOG_MAX))
			continue;
		snprintf(url, sizeof(url), "%scatalog.sig", hosts[i]);
		if (fetch(url, STORE_DIR "/catalog.sig.new", 256))
			continue;
		if (verified(STORE_DIR "/catalog.new", STORE_DIR "/catalog.sig.new")) {
			rename(STORE_DIR "/catalog.new", STORE_DIR "/catalog");
			rename(STORE_DIR "/catalog.sig.new", STORE_DIR "/catalog.sig");
			return 0;
		}
	}
	unlink(STORE_DIR "/catalog.new");
	unlink(STORE_DIR "/catalog.sig.new");
	return verified(STORE_DIR "/catalog", STORE_DIR "/catalog.sig") ? 0 : -1;
}

/* Fields of one theme= line (tabs become NULs). */
static int fields(char *line, char *f[8])
{
	int n = 0;

	f[n++] = line;
	while (n < 8 && (line = strchr(line, '\t'))) {
		*line++ = '\0';
		f[n++] = line;
	}
	return n;
}

static int safe_name(const char *s)
{
	if (!*s || *s == '.')
		return 0;
	for (; *s; s++)
		if (!(('a' <= *s && *s <= 'z') || ('0' <= *s && *s <= '9') || *s == '-' || *s == '_' || *s == '.'))
			return 0;
	return 1;
}

static int sha256_file(const char *path, char hex[65], long *size)
{
	crypto_hash_sha256_state st;
	unsigned char buf[65536], out[crypto_hash_sha256_BYTES];
	FILE *fp = fopen(path, "rb");
	size_t n;

	if (!fp)
		return -1;
	*size = 0;
	crypto_hash_sha256_init(&st);
	while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
		crypto_hash_sha256_update(&st, buf, n);
		*size += (long)n;
	}
	fclose(fp);
	crypto_hash_sha256_final(&st, out);
	sodium_bin2hex(hex, 65, out, sizeof(out));
	return 0;
}

static int cmd_list(void)
{
	char *line, *save = NULL;

	if (load_catalog()) {
		puts("error=catalog");
		return 1;
	}
	for (line = strtok_r((char *)catalog, "\n", &save); line; line = strtok_r(NULL, "\n", &save))
		if (!strncmp(line, "theme=", 6))
			puts(line);
	puts("ok=1");
	return 0;
}

static int cmd_get(const char *id)
{
	char *line, *save = NULL, *f[8], path[512], hex[65], url[768];
	long size;
	size_t i;
	int got = -1, status;
	pid_t pid;

	if (load_catalog()) {
		puts("error=catalog");
		return 1;
	}
	for (line = strtok_r((char *)catalog, "\n", &save); line; line = strtok_r(NULL, "\n", &save))
		if (!strncmp(line, "theme=", 6) && fields(line + 6, f) == 8 && !strcmp(f[0], id))
			break;
	if (!line || !safe_name(f[7])) {
		puts("error=unknown");
		return 1;
	}
	snprintf(path, sizeof(path), STORE_DIR "/%s", f[7]);
	for (i = 0; got && i < sizeof(hosts) / sizeof(hosts[0]); i++) {
		snprintf(url, sizeof(url), "%s%s", hosts[i], f[7]);
		got = fetch(url, path, THEME_MAX);
		if (!got && (sha256_file(path, hex, &size) || size != atol(f[5]) || strcmp(hex, f[6]))) {
			unlink(path);
			got = -1;
		}
	}
	if (got) {
		puts("error=download");
		return 1;
	}
	pid = fork();
	if (pid == 0) {
		execl(THEMECTL, THEMECTL, "install", "--force", path, (char *)NULL);
		_exit(127);
	}
	status = -1;
	if (pid > 0)
		waitpid(pid, &status, 0);
	unlink(path);
	if (pid < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
		puts("error=install");
		return 1;
	}
	puts("ok=1");
	return 0;
}

int main(int argc, char **argv)
{
	int rc;

	if (sodium_init() < 0 || curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
		return 1;
	if (argc == 2 && !strcmp(argv[1], "list"))
		rc = cmd_list();
	else if (argc == 3 && !strcmp(argv[1], "get"))
		rc = cmd_get(argv[2]);
	else {
		fprintf(stderr, "usage: nuubos-themestore list | get ID\n");
		rc = 2;
	}
	curl_global_cleanup();
	return rc;
}
