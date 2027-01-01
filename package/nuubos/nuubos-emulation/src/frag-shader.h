/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * A single-pass fragment shader (.frag) written for muOS's players, as a
 * RetroArch one: GLSL ES 1.00 without a header, the player adds the
 * uniforms (u_tex, u_resolution, u_native_resolution, ...) and v_uv. Its
 * body stays as it is; only what Vulkan's GLSL wants otherwise is renamed.
 * Used by emud.c and tests/frag-shader.sh.
 */
#ifndef FRAG_SHADER_H
#define FRAG_SHADER_H

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FRAG_MAX (128 * 1024) /* muOS's own limit */
#define FRAG_PARAMS 16
#define FRAG_NAME 64

struct frag_params {
	char name[FRAG_PARAMS][FRAG_NAME];
	char line[FRAG_PARAMS][256];
	int count;
};

static bool frag_ident(char c)
{
	return isalnum((unsigned char)c) || c == '_';
}

/* The next word from P into W (size FRAG_NAME); where it ends. */
static const char *frag_word(const char *p, const char *end, char *w)
{
	size_t n = 0;

	while (p < end && (*p == ' ' || *p == '\t'))
		p++;
	while (p < end && frag_ident(*p) && n < FRAG_NAME - 1)
		w[n++] = *p++;
	w[n] = '\0';
	return p;
}

static void frag_copy(FILE *out, const char *p, const char *end, bool vulkan)
{
	/* Words Vulkan's GLSL keeps for itself. */
	static const char *const reserved[] = { "texture", "sample", "sampler", "buffer", "shared",
						"patch", "coherent", "restrict", "subroutine", NULL };
	char w[FRAG_NAME];

	while (p < end) {
		const char *q = p;

		if (p[0] == '/' && p + 1 < end && (p[1] == '/' || p[1] == '*')) {
			bool block = p[1] == '*';

			p += 2;
			while (p < end && (block ? !(p[0] == '*' && p + 1 < end && p[1] == '/') : *p != '\n'))
				p++;
			if (block && p < end)
				p += 2;
			if (!block || p > end)
				fputc(p < end ? '\n' : ' ', out);
			if (!block && p < end)
				p++;
			continue;
		}
		if (!frag_ident(*p)) {
			fputc(*p++, out);
			continue;
		}
		while (p < end && frag_ident(*p))
			p++;
		if (p - q >= FRAG_NAME) {
			fwrite(q, 1, (size_t)(p - q), out);
			continue;
		}
		memcpy(w, q, (size_t)(p - q));
		w[p - q] = '\0';
		if (!strcmp(w, "texture2D")) {
			fputs("nb_texture", out);
			continue;
		}
		if (!strcmp(w, "gl_FragColor") && vulkan) {
			fputs("FragColor", out);
			continue;
		}
		fputs(w, out);
		for (int i = 0; vulkan && reserved[i]; i++)
			if (!strcmp(w, reserved[i]))
				fputc('_', out);
	}
}

/* The lines of the source: parameters are noted, what the player or the
 * parameters declare is left out, the rest goes to OUT (NULL: note only). */
static void frag_lines(const char *src, size_t size, struct frag_params *par, FILE *out, bool vulkan)
{
	const char *end = src + size;
	bool comment = false; /* inside a block comment */

	for (const char *l = src; l < end;) {
		const char *e = memchr(l, '\n', (size_t)(end - l));
		const char *p = l;
		char a[FRAG_NAME], b[FRAG_NAME], c[FRAG_NAME];
		bool skip = false;

		e = e ? e + 1 : end;
		while (p < e && (*p == ' ' || *p == '\t'))
			p++;
		if (!comment && *p == '#') {
			const char *q = frag_word(p + 1, e, a);

			q = frag_word(q, e, b);
			if (!strcmp(a, "version") || !strcmp(a, "extension")) {
				skip = true;
			} else if (!strcmp(a, "pragma") && !strcmp(b, "parameter")) {
				(void)frag_word(q, e, c);
				if (!out && c[0] && par->count < FRAG_PARAMS && e - p < 250) {
					snprintf(par->name[par->count], FRAG_NAME, "%s", c);
					snprintf(par->line[par->count], sizeof(par->line[0]), "%.*s",
						 (int)strcspn(p, "\r\n") < (int)(e - p) ? (int)strcspn(p, "\r\n") : (int)(e - p), p);
					par->count++;
				}
				skip = true;
			}
		} else if (!comment) {
			const char *q = frag_word(p, e, a);

			if (!strcmp(a, "precision")) {
				skip = true;
			} else if (!strcmp(a, "uniform") || !strcmp(a, "varying")) {
				q = frag_word(q, e, b);
				if (!strcmp(b, "highp") || !strcmp(b, "mediump") || !strcmp(b, "lowp"))
					q = frag_word(q, e, b);
				(void)frag_word(q, e, c);
				skip = !strncmp(c, "u_", 2) || !strcmp(c, "v_uv");
				for (int i = 0; i < par->count && !skip; i++)
					skip = !strcmp(c, par->name[i]);
			}
		}
		if (out) {
			if (skip)
				fputc('\n', out);
			else
				frag_copy(out, l, e, vulkan);
		}
		for (p = l; p + 1 < e; p++) {
			if (comment ? p[0] == '*' && p[1] == '/' : p[0] == '/' && p[1] == '*')
				comment = !comment;
			else if (!comment && p[0] == '/' && p[1] == '/')
				break;
		}
		l = e;
	}
}

/* Writes IN as a RetroArch shader: .slang for Vulkan, .glsl for OpenGL. */
static bool frag_shader_convert(const char *in, const char *path, bool vulkan)
{
	static struct frag_params par;
	char *src = malloc(FRAG_MAX + 1);
	FILE *fp = fopen(in, "r");
	size_t size = 0;
	bool ok;

	if (src && fp)
		size = fread(src, 1, FRAG_MAX + 1, fp);
	if (fp)
		fclose(fp);
	if (!src || !size || size > FRAG_MAX || memchr(src, '\0', size) || !(fp = fopen(path, "w"))) {
		free(src);
		return false;
	}
	memset(&par, 0, sizeof(par));
	frag_lines(src, size, &par, NULL, vulkan);
	if (vulkan) {
		fputs("#version 450\n", fp);
		for (int i = 0; i < par.count; i++)
			fprintf(fp, "%s\n", par.line[i]);
		fputs("layout(std140, set = 0, binding = 0) uniform UBO {\n"
		      "\tmat4 MVP;\n\tvec4 SourceSize;\n\tvec4 OriginalSize;\n\tvec4 OutputSize;\n"
		      "\tuint FrameCount;\n", fp);
		for (int i = 0; i < par.count; i++)
			fprintf(fp, "\tfloat %s;\n", par.name[i]);
		fputs("};\n"
		      "#pragma stage vertex\n"
		      "layout(location = 0) in vec4 Position;\nlayout(location = 1) in vec2 TexCoord;\n"
		      "layout(location = 0) out vec2 v_uv;\n"
		      "void main() { gl_Position = MVP * Position; v_uv = TexCoord; }\n"
		      "#pragma stage fragment\n"
		      "layout(location = 0) in vec2 v_uv;\nlayout(location = 0) out vec4 FragColor;\n"
		      "layout(set = 0, binding = 2) uniform sampler2D Source;\n"
		      "#define u_tex Source\n"
		      "#define u_resolution OutputSize.xy\n"
		      "#define u_native_resolution OriginalSize.xy\n"
		      "#define u_source_resolution SourceSize.xy\n"
		      "#define u_texture_resolution SourceSize.xy\n"
		      "#define u_source_uv_extent vec2(1.0)\n"
		      "#define u_time float(FrameCount)\n"
		      "#define u_frame int(FrameCount)\n"
		      "vec4 nb_texture(sampler2D s, vec2 uv) { return texture(s, uv); }\n"
		      "vec4 nb_texture(sampler2D s, vec2 uv, float b) { return texture(s, uv, b); }\n", fp);
	} else {
		for (int i = 0; i < par.count; i++)
			fprintf(fp, "%s\n", par.line[i]);
		fputs("#if defined(VERTEX)\n"
		      "attribute vec4 VertexCoord;\nattribute vec4 TexCoord;\n"
		      "uniform mat4 MVPMatrix;\nuniform vec2 TextureSize;\nuniform vec2 InputSize;\n"
		      "varying vec2 v_uv;\n"
		      "void main() { gl_Position = MVPMatrix * VertexCoord; v_uv = TexCoord.xy * TextureSize / InputSize; }\n"
		      "#elif defined(FRAGMENT)\n"
		      "#ifdef GL_ES\n#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\n"
		      "precision mediump float;\n#endif\n#endif\n"
		      "uniform sampler2D Texture;\nuniform vec2 OutputSize;\nuniform vec2 TextureSize;\n"
		      "uniform vec2 InputSize;\nuniform int FrameCount;\nvarying vec2 v_uv;\n"
		      "#define u_tex Texture\n"
		      "#define u_resolution OutputSize\n"
		      "#define u_native_resolution InputSize\n"
		      "#define u_source_resolution InputSize\n"
		      "#define u_texture_resolution InputSize\n"
		      "#define u_source_uv_extent vec2(1.0)\n"
		      "#define u_time float(FrameCount)\n"
		      "#define u_frame FrameCount\n"
		      /* The game fills only a part of RetroArch's texture. */
		      "vec4 nb_texture(sampler2D s, vec2 uv) { return texture2D(s, uv * InputSize / TextureSize); }\n"
		      "vec4 nb_texture(sampler2D s, vec2 uv, float b) { return texture2D(s, uv * InputSize / TextureSize, b); }\n"
		      "#ifdef PARAMETER_UNIFORM\n", fp);
		for (int i = 0; i < par.count; i++)
			fprintf(fp, "uniform float %s;\n", par.name[i]);
		fputs("#else\n", fp);
		for (int i = 0; i < par.count; i++) {
			/* #pragma parameter name "Label" default ... */
			const char *v = strrchr(par.line[i], '"');

			fprintf(fp, "#define %s %f\n", par.name[i], v ? atof(v + 1) : 0.0);
		}
		fputs("#endif\n", fp);
	}
	frag_lines(src, size, &par, fp, vulkan);
	fputs(vulkan ? "\n" : "\n#endif\n", fp);
	ok = !ferror(fp);
	if (fclose(fp) != 0)
		ok = false;
	free(src);
	return ok;
}

#endif
