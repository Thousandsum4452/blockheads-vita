#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
typedef unsigned GLenum; typedef unsigned char GLboolean; typedef int GLsizei; typedef unsigned GLuint; typedef int GLint; typedef char GLchar;
#define GL_TRUE 1
#define GL_FALSE 0
#define GL_VERTEX_SHADER 0x8B31
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_INVALID_ENUM 0
#define SET_GL_ERROR_WITH_VALUE(a,b) return;
#define SET_GL_ERROR(a) return;
#define MAX_CG_TEXCOORD_ID 10
#define MAX_CG_COLOR_ID 2
#define MAX_CG_CLIP_ID 8
#define vgl_fast_memcpy memcpy
#define vgl_memset memset
#define vglMalloc malloc
#define vgl_malloc malloc
#define vgl_free free
#define vgl_realloc realloc
#define vglRealloc realloc
#define vgl_log printf
#define min(a,b) ((a)<(b)?(a):(b))
typedef enum { VGL_TYPE_NONE, VGL_TYPE_TEXCOORD, VGL_TYPE_TEXCOORD_CENTROID, VGL_TYPE_COLOR, VGL_TYPE_COLOR_CENTROID, VGL_TYPE_FOG, VGL_TYPE_FOG_CENTROID, VGL_TYPE_CLIP } vglSemanticType;
enum { VGL_MODE_SHADER_PAIR, VGL_MODE_GLOBAL, VGL_MODE_POSTPONED };
typedef struct { GLboolean texcoord_used[MAX_CG_TEXCOORD_ID]; char texcoord_names[MAX_CG_TEXCOORD_ID][64]; GLboolean color_used[MAX_CG_COLOR_ID]; char color_names[MAX_CG_COLOR_ID][64]; } binds_map;
typedef struct { GLenum type; GLboolean is_glsl; binds_map semantics; void *prog; uint32_t size; char *source; } shader;
void vglAddSemanticBinding(const GLchar *const *varying, GLint index, GLenum type);
#include "utils/glsl_utils.h"
#define sceClibMemmove memmove
#define sceClibPrintf printf
