#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Shaders made for muOS's players (.frag): what frag-shader.h writes compiles
# for Vulkan (slang) and OpenGL ES. Own samples with the traps met in the
# public ones; FRAGS=DIR tries every .frag below a folder too.
# Run: sh package/nuubos/nuubos-emulation/tests/frag-shader.sh
S="$(cd "$(dirname "$0")/../src" && pwd)"
command -v glslangValidator >/dev/null || { echo "[SKIP] frag-shader: no glslangValidator"; exit 0; }
T="$(mktemp -d)"; trap 'rm -rf "${T:?}"' EXIT
cat > "$T/t.c" <<'C'
#include "frag-shader.h"
int main(int c, char **v) { return c == 4 && frag_shader_convert(v[1], v[2], v[3][0] == 'v') ? 0 : 1; }
C
${CC:-cc} -Wall -Wextra -Werror -fsanitize=address,undefined -I"$S" "$T/t.c" -o "$T/conv" || exit 1
mkdir "$T/own"
cat > "$T/own/params.frag" <<'C'
// Name: Params
#version 100
/* uniform float strength; in a comment */
precision highp float;
#pragma parameter strength "Effect (Strength)" 0.50 0.00 1.00 0.05
uniform float strength;
uniform highp sampler2D u_tex;
varying vec2 v_uv;
vec4 sample(vec2 uv) { return texture2D(u_tex, uv, 0.0); }
void main() {
    vec4 texture = sample(v_uv); // gl_FragColor in a comment
    float grid = sin(v_uv.y * u_native_resolution.y * 3.14) * strength;
    gl_FragColor = vec4(texture.rgb * (1.0 - grid), 1.0);
    if (mod(float(u_frame), 2.0) > 0.5) gl_FragColor.r += u_time * 0.0 + u_resolution.x * 0.0;
}
C
printf 'void main(){gl_FragColor=texture2D(u_tex,v_uv);}' > "$T/own/short.frag"
printf 'void main(){gl_FragColor=texture2D(u_tex,v_uv);}\0junk' > "$T/binary.frag"
bad=0; n=0
ok() { if [ "$1" = 0 ]; then echo "[PASS] $2"; else echo "[FAIL] $2"; bad=1; fi; }
# The stage of a RetroArch shader as its loader cuts it, compiled.
slang() { # FILE STAGE
    awk -v want="$2" '/^#pragma stage/{on=($3==want);next} /^#pragma stage/||/^#pragma parameter/{next} !seen||on{print} /^};/{seen=1}' "$1" > "$T/x.$2"
    glslangValidator -V --quiet -S "$([ "$2" = vertex ] && echo vert || echo frag)" "$T/x.$2" -o /dev/null
}
glsl() { # FILE DEFINE stage
    { echo '#version 100'; echo "#define $2"; echo '#define PARAMETER_UNIFORM'; grep -v '^#pragma parameter' "$1"; } > "$T/y.$3"
    glslangValidator --quiet -S "$3" "$T/y.$3"
}
find "$T/own" ${FRAGS:+"$FRAGS"} -name '*.frag' > "$T/list"
while read -r f; do
    n=$((n + 1))
    "$T/conv" "$f" "$T/o.slang" v && slang "$T/o.slang" vertex && slang "$T/o.slang" fragment &&
        "$T/conv" "$f" "$T/o.glsl" g && glsl "$T/o.glsl" VERTEX vert && glsl "$T/o.glsl" FRAGMENT frag ||
        { echo "[FAIL] $f"; bad=1; }
done < "$T/list"
ok "$bad" "$n shaders compile for Vulkan and OpenGL ES"
"$T/conv" "$T/own/params.frag" "$T/o.slang" v; grep -q '^#pragma parameter strength "Effect (Strength)" 0.50' "$T/o.slang"; ok $? "the adjustable settings stay"
! "$T/conv" "$T/binary.frag" "$T/o.slang" v; ok $? "a file that is no text is refused"
! "$T/conv" "$T/none.frag" "$T/o.slang" v; ok $? "a missing file is refused"
exit $bad
