#include "shared.h"
extern const char *bh_vgl_sums;
void vglAddSemanticBinding(const GLchar *const *v, GLint i, GLenum t) {}
#include "../../src/gfx/lean.c"
static char *rd(const char *n, const char *k) { char p[300]; sprintf(p, "/tmp/shd/%s.%s", n, k); FILE *f = fopen(p, "rb"); char *t = calloc(1, 20000); fread(t, 1, 19999, f); fclose(f); return t; }
int main(int c, char **v) {
    bh_vgl_sums = lean_sums; glsl_sema_mode = VGL_MODE_SHADER_PAIR;
    char *a = rd(v[1], "vsh"), *b = rd(v[1], "fsh");
    if (c > 2) { int w = lean_find(v[1]); char *(*t)(int, const char *, bool) = v[2][0] == 115 ? lean_simple : lean_text; a = t(w, a, false); b = t(w, b, true); }
    shader vs = { GL_VERTEX_SHADER, 1 }, fs = { GL_FRAGMENT_SHADER, 1 };
    vs.source = strdup(a); vs.size = strlen(a); fs.source = strdup(b); fs.size = strlen(b);
    glsl_translator_set_process(&vs, &fs);
    FILE *f = fopen("/tmp/tr2/o.v", "w"); fputs(vs.source, f); fclose(f); f = fopen("/tmp/tr2/o.f", "w"); fputs(fs.source, f); fclose(f); return 0; }
void bh_vgl_log(const char *f, ...) { printf("LOG %s\n", f); }
