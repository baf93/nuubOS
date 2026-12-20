/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nuubOS native PICO-8 wget helper (EPIC-057).
 *
 * PICO-8 0.2.7 does not link libcurl itself: its downloader runs
 * `wget "<url>" -q -O "<file>" [--post-file=<file>]` through /bin/sh.
 * nuubOS's BusyBox wget has no HTTPS support, while Lexaloffle's BBS
 * redirects cartridge downloads from HTTP to HTTPS and serves cart
 * previews over HTTPS, so Splore failed with "could not connect to bbs".
 *
 * emud puts /usr/libexec/nuubos-pico8 first in PICO-8's PATH. This
 * helper is installed there as `wget` and implements the subset PICO-8
 * uses on top of libcurl with TLS.
 */
#include <curl/curl.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define PICO8_WGET_USER_AGENT "Wget/1.21.4"
#define PICO8_WGET_CA_BUNDLE "/etc/ssl/certs/ca-certificates.crt"

static size_t write_cb(char *ptr, size_t size, size_t nmemb, void *userdata)
{
	FILE *fp = userdata;
	size_t len = size * nmemb;

	return fwrite(ptr, 1, len, fp);
}

static int read_post_file(const char *path, char **buf, size_t *len)
{
	FILE *fp;
	long size;
	char *data;

	fp = fopen(path, "rb");
	if (!fp) {
		fprintf(stderr, "wget: cannot open %s: %s\n", path, strerror(errno));
		return -1;
	}
	if (fseek(fp, 0, SEEK_END) != 0 || (size = ftell(fp)) < 0 ||
	    fseek(fp, 0, SEEK_SET) != 0) {
		fprintf(stderr, "wget: cannot read %s: %s\n", path, strerror(errno));
		fclose(fp);
		return -1;
	}
	data = malloc(size > 0 ? (size_t)size : 1);
	if (!data) {
		fprintf(stderr, "wget: out of memory reading %s\n", path);
		fclose(fp);
		return -1;
	}
	if (size > 0 && fread(data, 1, (size_t)size, fp) != (size_t)size) {
		fprintf(stderr, "wget: cannot read %s: %s\n", path, strerror(errno));
		free(data);
		fclose(fp);
		return -1;
	}
	fclose(fp);
	*buf = data;
	*len = (size_t)size;
	return 0;
}

static const char *default_output_name(const char *url)
{
	static char name[256];
	const char *p = strrchr(url, '/');
	const char *end;
	size_t len;

	if (!p || !p[1]) {
		return "index.html";
	}
	p++;
	end = strpbrk(p, "?#");
	len = end ? (size_t)(end - p) : strlen(p);
	if (len == 0) {
		return "index.html";
	}
	if (len >= sizeof(name)) {
		len = sizeof(name) - 1;
	}
	memcpy(name, p, len);
	name[len] = '\0';
	return name;
}

int main(int argc, char **argv)
{
	const char *url = NULL;
	const char *output = NULL;
	const char *post_file = NULL;
	int quiet = 0;
	int i;
	int rc = 0;
	FILE *fp = NULL;
	char *post_buf = NULL;
	size_t post_len = 0;
	CURL *curl = NULL;
	CURLcode cres;
	char errbuf[CURL_ERROR_SIZE] = {0};

	for (i = 1; i < argc; i++) {
		const char *arg = argv[i];

		if (!strcmp(arg, "-q") || !strcmp(arg, "--quiet")) {
			quiet = 1;
		} else if (!strcmp(arg, "-O")) {
			if (++i >= argc) {
				fprintf(stderr, "wget: -O needs a file\n");
				return 1;
			}
			output = argv[i];
		} else if (!strncmp(arg, "-O", 2) && arg[2]) {
			output = arg + 2;
		} else if (!strcmp(arg, "--post-file")) {
			if (++i >= argc) {
				fprintf(stderr, "wget: --post-file needs a file\n");
				return 1;
			}
			post_file = argv[i];
		} else if (!strncmp(arg, "--post-file=", 12)) {
			post_file = arg + 12;
		} else if (!strcmp(arg, "--")) {
			if (++i < argc && !url) {
				url = argv[i];
			}
		} else if (arg[0] == '-' && arg[1] != '\0') {
			fprintf(stderr, "wget: unsupported option %s\n", arg);
			return 1;
		} else if (!url) {
			url = arg;
		} else {
			fprintf(stderr, "wget: only one URL is supported\n");
			return 1;
		}
	}

	if (!url) {
		fprintf(stderr, "wget: missing URL\n");
		return 1;
	}
	if (!output) {
		output = default_output_name(url);
	}
	if (strcmp(output, "-") == 0) {
		fp = stdout;
	} else {
		fp = fopen(output, "wb");
		if (!fp) {
			fprintf(stderr, "wget: cannot create %s: %s\n", output, strerror(errno));
			return 1;
		}
	}
	if (post_file && read_post_file(post_file, &post_buf, &post_len) != 0) {
		if (fp != stdout) {
			fclose(fp);
		}
		return 1;
	}

	if (curl_global_init(CURL_GLOBAL_DEFAULT) != 0) {
		fprintf(stderr, "wget: cannot initialise libcurl\n");
		rc = 1;
		goto out;
	}
	curl = curl_easy_init();
	if (!curl) {
		fprintf(stderr, "wget: cannot initialise libcurl\n");
		rc = 1;
		goto out;
	}
	curl_easy_setopt(curl, CURLOPT_URL, url);
	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
	curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
	curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
	curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 30L);
	curl_easy_setopt(curl, CURLOPT_USERAGENT, PICO8_WGET_USER_AGENT);
	curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_cb);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, fp);
	if (access(PICO8_WGET_CA_BUNDLE, R_OK) == 0) {
		curl_easy_setopt(curl, CURLOPT_CAINFO, PICO8_WGET_CA_BUNDLE);
	}
	if (post_file) {
		curl_easy_setopt(curl, CURLOPT_POST, 1L);
		curl_easy_setopt(curl, CURLOPT_POSTFIELDS, post_buf);
		curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)post_len);
		curl_easy_setopt(curl, CURLOPT_POSTREDIR, CURL_REDIR_POST_ALL);
	}
	cres = curl_easy_perform(curl);
	if (cres != CURLE_OK) {
		if (!quiet) {
			fprintf(stderr, "wget: %s: %s\n", url,
				errbuf[0] ? errbuf : curl_easy_strerror(cres));
		}
		rc = 1;
	}

out:
	if (fp != stdout) {
		if (fclose(fp) != 0 && rc == 0) {
			rc = 1;
		}
	}
	if (rc != 0 && strcmp(output, "-") != 0) {
		unlink(output);
	}
	if (curl) {
		curl_easy_cleanup(curl);
		curl_global_cleanup();
	}
	free(post_buf);
	return rc;
}
