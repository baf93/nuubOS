/* nuubOS QA: a port's desktop OpenGL through the GL shim (PORT-5), built for
 * 64 and for 32 bit; SDL2 comes from where the port runs, by name.
 * qa-gl MODE: s = a shader program linked before anything is drawn or used,
 * t = as s, "texture" is a parameter and a uniform of the shaders (Balatro),
 * i = glBegin/glEnd with every state at its default. s and i drew from an unbound
 * block until 2026-12-29: the GPU faulted, 500 ms a frame (docs/dev/gl-shim.md). */
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#define ES2_VS 0x8B31
#define ES2_FS 0x8B30
static void *sdl;
static void *(*proc)(const char *);
#define S(ret, name, ...) ret (*name)(__VA_ARGS__) = (ret (*)(__VA_ARGS__))dlsym(sdl, #name)
#define G(ret, name, ...) ret (*name)(__VA_ARGS__) = (ret (*)(__VA_ARGS__))proc(#name)

int main(int argc, char **argv)
{
	const char *mode = argc > 1 ? argv[1] : "s";
	static const float tri[] = { -.6f, -.6f, .6f, -.6f, 0, .6f };
	static const char *vs = "attribute vec2 a;void main(){gl_Position=vec4(a,0.0,1.0);}";
	static const char *fs = "void main(){gl_FragColor=vec4(1.0,1.0,0.0,1.0);}";
	/* As LOVE writes them: the call hidden in a macro of the newer GLSL. */
	static const char *vt = "#version 120\n"
		"#if __VERSION__ >= 130\n#define Texel texture\n#else\n#define Texel texture2D\n#endif\n"
		"attribute vec2 a;vec4 pick(sampler2D texture, vec2 uv){return Texel(texture, uv);}"
		"void main(){gl_Position=vec4(a,0.0,1.0);}";
	static const char *ft = "#version 120\n"
		"#if __VERSION__ >= 130\n#define Texel texture\n#else\n#define Texel texture2D\n#endif\n"
		"uniform sampler2D texture;"
		"void main(){gl_FragColor=vec4(1.0,1.0,0.0,1.0)+0.001*Texel(texture, vec2(0.5));}";
	unsigned char px[4] = { 0 }, event[128];
	unsigned start, frames = 0;
	int w = 0, h = 0, name = 0;

	setvbuf(stdout, NULL, _IOLBF, 0);
	sdl = dlopen("libSDL2-2.0.so.0", RTLD_NOW | RTLD_GLOBAL);
	if (!sdl) { printf("%s=no-sdl %s\n", mode, dlerror()); return 1; }
	S(int, SDL_Init, unsigned);
	S(int, SDL_GL_SetAttribute, int, int);
	S(void *, SDL_CreateWindow, const char *, int, int, int, int, unsigned);
	S(void *, SDL_GL_CreateContext, void *);
	S(void, SDL_GL_GetDrawableSize, void *, int *, int *);
	S(void, SDL_GL_SwapWindow, void *);
	S(int, SDL_PollEvent, void *);
	S(unsigned, SDL_GetTicks, void);
	*(void **)&proc = dlsym(RTLD_DEFAULT, "SDL_GL_GetProcAddress");
	SDL_Init(0x20);
	SDL_GL_SetAttribute(17, 2); /* context 2.1 */
	SDL_GL_SetAttribute(18, 1);
	void *win = SDL_CreateWindow("qa-gl", 0, 0, 640, 480, 0x1001 | 2); /* fullscreen desktop, OpenGL */
	if (!win || !SDL_GL_CreateContext(win)) { printf("%s=no-context\n", mode); return 1; }
	SDL_GL_GetDrawableSize(win, &w, &h);
	G(void, glViewport, int, int, int, int);
	G(void, glClearColor, float, float, float, float);
	G(void, glClear, unsigned);
	G(void, glReadPixels, int, int, int, int, unsigned, unsigned, void *);
	G(unsigned, glGetError, void);
	G(void, glBegin, unsigned);
	G(void, glEnd, void);
	G(void, glColor3f, float, float, float);
	G(void, glVertex2f, float, float);
	G(void, glDrawArrays, unsigned, int, int);
	if (mode[0] != 'i') {
		G(unsigned, glCreateProgram, void);
		G(unsigned, glCreateShader, unsigned);
		G(void, glShaderSource, unsigned, int, const char **, const int *);
		G(void, glCompileShader, unsigned);
		G(void, glAttachShader, unsigned, unsigned);
		G(void, glLinkProgram, unsigned);
		G(void, glUseProgram, unsigned);
		G(void, glVertexAttribPointer, unsigned, int, unsigned, unsigned char, int, const void *);
		G(void, glEnableVertexAttribArray, unsigned);
		unsigned p = glCreateProgram(), a = glCreateShader(ES2_VS), b = glCreateShader(ES2_FS);
		glShaderSource(a, 1, mode[0] == 't' ? &vt : &vs, NULL);
		glShaderSource(b, 1, mode[0] == 't' ? &ft : &fs, NULL);
		glCompileShader(a);
		glCompileShader(b);
		glAttachShader(p, a);
		glAttachShader(p, b);
		glLinkProgram(p);
		glUseProgram(p);
		if (mode[0] == 't') { /* the uniform is still found by its name, and says it */
			G(int, glGetUniformLocation, unsigned, const char *);
			G(void, glGetActiveUniform, unsigned, unsigned, int, int *, int *, unsigned *, char *);
			char got[64] = "";
			int len, size, all = 0;
			unsigned type;

			G(void, glGetProgramiv, unsigned, unsigned, int *);
			glGetProgramiv(p, 0x8B86, &all); /* the shim's own are among them */
			for (int i = 0; i < all && strcmp(got, "texture"); i++)
				glGetActiveUniform(p, i, sizeof(got), &len, &size, &type, got);
			name = glGetUniformLocation(p, "texture") < 0 || strcmp(got, "texture");
		}
		glVertexAttribPointer(0, 2, 0x1406, 0, 0, tri);
		glEnableVertexAttribArray(0);
	}
	glViewport(0, 0, w, h);
	for (start = SDL_GetTicks(); SDL_GetTicks() - start < 3000; frames++) {
		while (SDL_PollEvent(event))
			;
		glClearColor(0, .6f, .2f, 1);
		glClear(0x4000);
		if (mode[0] != 'i') {
			glDrawArrays(4, 0, 3);
		} else {
			glBegin(4);
			glColor3f(1, 1, 0);
			glVertex2f(-.6f, -.6f);
			glVertex2f(.6f, -.6f);
			glVertex2f(0, .6f);
			glEnd();
		}
		if (frames == 5)
			glReadPixels(w / 2, h / 2, 1, 1, 0x1908, 0x1401, px);
		SDL_GL_SwapWindow(win);
	}
	printf("%s%d=%s pixel=%02x%02x%02x fps=%u error=%x\n", mode, (int)sizeof(void *) * 8,
	       name ? "no-uniform" : px[0] > 250 && px[1] > 250 && px[2] < 5 ? "yellow" : "wrong", px[0], px[1], px[2], frames / 3, glGetError());
	return 0;
}
