/*
 * core-probe (EMU-18): loads a libretro core the way RetroArch does, with no
 * BIOS and a file that is not a game: it must load (every symbol there), say
 * what it is, start, answer to the file and stop. A crash or a hang after an
 * update is seen without a game or a BIOS, which most systems need.
 *
 *   core-probe FOLDER CORE.so...
 * One line each: "ok|BAD <core> <what>". Each core in a process of its own.
 */
#include <dlfcn.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

struct info { const char *name, *version, *extensions; bool need_path, block_extract; };
struct game { const char *path; const void *data; size_t size; const char *meta; };

static const char *folder;
static int step_fd;

static void quiet(int level, const char *fmt, ...) { (void)level; (void)fmt; }
static struct { void (*log)(int, const char *, ...); } logger = { quiet };

/* The core's options with their defaults, as RetroArch answers them: some cores
 * trust that an option they declared has a value. */
struct value { const char *value, *label; };
struct option2 { const char *key, *desc, *desc2, *info, *info2, *category; struct value values[128]; const char *def; };
struct option1 { const char *key, *desc, *info; struct value values[128]; const char *def; };
struct variable { const char *key, *value; };
static struct variable options[4096];
static size_t option_count;

static void option(const char *key, const char *value)
{
	if (option_count < sizeof(options) / sizeof(options[0]) && value)
		options[option_count++] = (struct variable){ strdup(key), strdup(value) };
}
static void take2(const struct option2 *o)
{
	for (; o && o->key; o++)
		option(o->key, o->def ? o->def : o->values[0].value);
}
static void take1(const struct option1 *o)
{
	for (; o && o->key; o++)
		option(o->key, o->def ? o->def : o->values[0].value);
}

static bool environment(unsigned cmd, void *data)
{
	struct variable *v = data;

	switch (cmd & 0xffff) {
	case 9: case 30: case 31:	/* system, assets, save folder */
		*(const char **)data = folder;
		return true;
	case 10:			/* pixel format */
		return true;
	case 27:
		memcpy(data, &logger, sizeof(logger));
		return true;
	case 15:			/* variable: its default */
		v->value = NULL;
		for (size_t n = 0; n < option_count; n++)
			if (!strcmp(options[n].key, v->key))
				v->value = options[n].value;
		return v->value != NULL;
	case 16:			/* variables: "Text; first|second" */
		for (; v && v->key && v->value; v++) {
			const char *first = strchr(v->value, ';');
			char *value = strdup(first ? first + 1 + strspn(first + 1, " ") : "");

			value[strcspn(value, "|")] = 0;
			option(v->key, value);
			free(value);
		}
		return true;
	case 52:
		*(unsigned *)data = 2;
		return true;
	case 53:
		take1(data);
		return true;
	case 54:
		take1(*(const struct option1 **)data);
		return true;
	case 67:			/* { categories, definitions } */
		take2(((const struct option2 **)data)[1]);
		return true;
	case 68:			/* { us, local } */
		take2((*(const struct option2 ***)data)[1]);
		return true;
	case 17:
		*(bool *)data = false;
		return true;
	}
	return false;
}
static void video(const void *d, unsigned w, unsigned h, size_t p) { (void)d; (void)w; (void)h; (void)p; }
static void audio(int16_t l, int16_t r) { (void)l; (void)r; }
static size_t audio_batch(const int16_t *d, size_t n) { (void)d; return n; }
static void poll_input(void) { }
static int16_t input(unsigned p, unsigned d, unsigned i, unsigned id) { (void)p; (void)d; (void)i; (void)id; return 0; }

static void step(char c) { if (write(step_fd, &c, 1) != 1) _exit(9); }

static void *sym(void *h, const char *name)
{
	void *p = dlsym(h, name);

	if (!p) {
		dprintf(step_fd, "!no %s", name);
		_exit(3);
	}
	return p;
}

static void probe(const char *path)
{
	char file[512], ext[16] = "bin";
	struct info i = { 0 };
	struct game g = { 0 };
	static char junk[65536];
	void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
	FILE *fp;

	if (!h) {
		dprintf(step_fd, "!%s", dlerror());
		_exit(3);
	}
	step('L');
	if (((unsigned (*)(void))sym(h, "retro_api_version"))() != 1)
		_exit(4);
	((void (*)(struct info *))sym(h, "retro_get_system_info"))(&i);
	if (!i.name || !i.name[0] || !i.version)
		_exit(5);
	step('I');
	((void (*)(void *))sym(h, "retro_set_environment"))((void *)environment);
	((void (*)(void *))sym(h, "retro_set_video_refresh"))((void *)video);
	((void (*)(void *))sym(h, "retro_set_audio_sample"))((void *)audio);
	((void (*)(void *))sym(h, "retro_set_audio_sample_batch"))((void *)audio_batch);
	((void (*)(void *))sym(h, "retro_set_input_poll"))((void *)poll_input);
	((void (*)(void *))sym(h, "retro_set_input_state"))((void *)input);
	sym(h, "retro_run");
	sym(h, "retro_serialize");
	((void (*)(void))sym(h, "retro_init"))();
	step('S');
	if (i.extensions)
		sscanf(i.extensions, "%15[^|]", ext);
	for (size_t n = 0; n < sizeof(junk); n++)
		junk[n] = (char)(n * 31 + (n >> 7));
	snprintf(file, sizeof(file), "%s/not-a-game.%s", folder, ext);
	fp = fopen(file, "wb");
	if (!fp || fwrite(junk, 1, sizeof(junk), fp) != sizeof(junk) || fclose(fp))
		_exit(6);
	g.path = file;
	if (!i.need_path) {
		g.data = junk;
		g.size = sizeof(junk);
	}
	step(((bool (*)(struct game *))sym(h, "retro_load_game"))(&g) ? 'T' : 'R');
	_exit(0);
}

int main(int argc, char **argv)
{
	int bad = 0;

	if (argc < 3)
		return 2;
	folder = argv[1];
	for (int n = 2; n < argc; n++) {
		const char *name = strrchr(argv[n], '/') ? strrchr(argv[n], '/') + 1 : argv[n];
		char said[400] = "";
		size_t used = 0;
		ssize_t r;
		int p[2], status;
		pid_t pid;

		fflush(stdout);
		if (pipe(p) || (pid = fork()) < 0)
			return 2;
		if (!pid) {
			struct rlimit none = { 0, 0 };

			close(p[0]);
			step_fd = p[1];
			setrlimit(RLIMIT_CORE, &none);
			if (!freopen("/dev/null", "w", stdout) || !freopen("/dev/null", "w", stderr))
				_exit(9);
			alarm(20);
			probe(argv[n]);
		}
		close(p[1]);
		while (used < sizeof(said) - 1 && (r = read(p[0], said + used, sizeof(said) - 1 - used)) > 0)
			used += (size_t)r;
		close(p[0]);
		waitpid(pid, &status, 0);
		/* Started: what it makes of a file that is no game is its own
		 * matter (some exit), but never a crash or a wait. */
		if (WIFEXITED(status) && strchr(said, 'S') && !strchr(said, '!')) {
			printf("ok %s %s\n", name, strchr(said, 'T') ? "takes it" : strchr(said, 'R') ? "refuses it" : "ends");
			continue;
		}
		bad = 1;
		if (WIFSIGNALED(status))
			printf("BAD %s %s after \"%s\"\n", name, WTERMSIG(status) == SIGALRM ? "hangs" : strsignal(WTERMSIG(status)), said);
		else
			printf("BAD %s code %d %s\n", name, WEXITSTATUS(status), said);
		fflush(stdout);
	}
	return bad;
}
