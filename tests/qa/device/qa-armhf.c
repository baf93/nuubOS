/* nuubOS QA: a 32-bit ARM program for the 32-bit runtime (PORT-2): it
 * loads what 32-bit ports use most from the runtime and prints the result.
 * Since runtime v2 also the SDL2 add-ons, OpenAL, FreeType and bzip2 that
 * the PortMaster survey found (docs/dev/emulation.md). */
#include <dlfcn.h>
#include <stdio.h>
int main(void)
{
	const char *libs[] = { "libSDL2-2.0.so.0", "libEGL.so.1", "libGLESv2.so.2", "libstdc++.so.6",
		"libSDL2_mixer-2.0.so.0", "libSDL2_image-2.0.so.0", "libSDL2_ttf-2.0.so.0",
		"libopenal.so.1", "libfreetype.so.6", "libbz2.so.1.0" };
	int ok = 1;
	printf("armhf=%zu-bit\n", sizeof(void *) * 8);
	for (unsigned i = 0; i < sizeof(libs) / sizeof(libs[0]); i++) {
		void *h = dlopen(libs[i], RTLD_NOW);
		printf("%s=%s\n", libs[i], h ? "ok" : dlerror());
		ok &= h != NULL;
	}
	printf("result=%s\n", ok ? "pass" : "fail");
	return ok ? 0 : 1;
}
