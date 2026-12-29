// The rest of the OpenGL ES calls the game and Apportable's graphics layer import (see gl_syms.c). Made once
// by a script from the libraries' import lists; edit by hand from now on.
#include "../android/bionic.h"
void glBindFramebuffer(int a0, int a1);
void glBindRenderbuffer(int a0, int a1);
// glBlendColor is not in vitaGL: accepted and ignored
void glBlendEquation(int a0);
void glBlendEquationSeparate(int a0, int a1);
void glBlendFuncSeparate(int a0, int a1, int a2, int a3);
void glBufferSubData(int a0, int a1, int a2, void *a3);
int glCheckFramebufferStatus(int a0);
void glClearDepthf(float a0);
void glClearStencil(int a0);
void glColorMask(int a0, int a1, int a2, int a3);
void glCompressedTexImage2D(int a0, int a1, int a2, int a3, int a4, int a5, int a6, void *a7);
void glCopyTexImage2D(int a0, int a1, int a2, int a3, int a4, int a5, int a6, int a7);
void glCopyTexSubImage2D(int a0, int a1, int a2, int a3, int a4, int a5, int a6, int a7);
void glDeleteFramebuffers(int a0, void *a1);
void glDeleteRenderbuffers(int a0, void *a1);
void glDepthFunc(int a0);
void glDepthMask(int a0);
void glDepthRangef(float a0, float a1);
// glDetachShader is not in vitaGL: accepted and ignored
void glFinish(void);
void glFlush(void);
void glFramebufferRenderbuffer(int a0, int a1, int a2, int a3);
void glFramebufferTexture2D(int a0, int a1, int a2, int a3, int a4);
void glGenFramebuffers(int a0, void *a1);
void glGenRenderbuffers(int a0, void *a1);
void glGenerateMipmap(int a0);
void glGetActiveAttrib(int a0, int a1, int a2, void *a3, void *a4, void *a5, void *a6);
void glGetActiveUniform(int a0, int a1, int a2, void *a3, void *a4, void *a5, void *a6);
int glGetAttribLocation(int a0, void *a1);
void glGetBooleanv(int a0, void *a1);
int glGetError(void);
void glGetFloatv(int a0, void *a1);
void glGetProgramInfoLog(int a0, int a1, void *a2, void *a3);
void glGetShaderInfoLog(int a0, int a1, void *a2, void *a3);
void * glGetString(int a0);
void glHint(int a0, int a1);
int glIsEnabled(int a0);
int glIsTexture(int a0);
int glIsProgram(int a0);
void glPixelStorei(int a0, int a1);
void glPolygonOffset(float a0, float a1);
void glReadPixels(int a0, int a1, int a2, int a3, int a4, int a5, void *a6);
void glRenderbufferStorage(int a0, int a1, int a2, int a3);
void glStencilFunc(int a0, int a1, int a2);
void glStencilMask(int a0);
void glStencilOp(int a0, int a1, int a2);
void glTexParameteri(int a0, int a1, int a2);
void glUniform1iv(int a0, int a1, void *a2);
void glUniform2f(int a0, float a1, float a2);
void glUniform2i(int a0, int a1, int a2);
void glUniform3f(int a0, float a1, float a2, float a3);
void glUniform3i(int a0, int a1, int a2, int a3);
void glUniform4f(int a0, float a1, float a2, float a3, float a4);
void glUniform4i(int a0, int a1, int a2, int a3, int a4);
void glUniformMatrix2fv(int a0, int a1, int a2, void *a3);
void glUniformMatrix3fv(int a0, int a1, int a2, void *a3);
void glAlphaFunc(int a0, float a1);
void glColor4f(float a0, float a1, float a2, float a3);
void glColor4ub(int a0, int a1, int a2, int a3);
void glColorPointer(int a0, int a1, int a2, void *a3);
void glDisableClientState(int a0);
void glEnableClientState(int a0);
void glLoadIdentity(void);
void glLoadMatrixf(void *a0);
void glMatrixMode(int a0);
void glMultMatrixf(void *a0);
void glOrthof(float a0, float a1, float a2, float a3, float a4, float a5);
void glFrustumf(float a0, float a1, float a2, float a3, float a4, float a5);
void glPointSize(float a0);
void glPopMatrix(void);
void glPushMatrix(void);
void glRotatef(float a0, float a1, float a2, float a3);
void glScalef(float a0, float a1, float a2);
void glTexCoordPointer(int a0, int a1, int a2, void *a3);
void glTexEnvf(int a0, int a1, float a2);
void glTexEnvi(int a0, int a1, int a2);
void glTexEnvfv(int a0, int a1, void *a2);
void glTranslatef(float a0, float a1, float a2);
void glVertexPointer(int a0, int a1, int a2, void *a3);
void glClientActiveTexture(int a0);
void glNormalPointer(int a0, int a1, void *a2);
void glShadeModel(int a0);
void glLightfv(int a0, int a1, void *a2);
// glLightf is not in vitaGL: accepted and ignored
void glMaterialfv(int a0, int a1, void *a2);
void glMaterialf(int a0, int a1, float a2);
void glFogf(int a0, float a1);
void glFogfv(int a0, void *a1);
// glSampleCoverage is not in vitaGL: accepted and ignored

SFP static void w_glBlendColor(float a0, float a1, float a2, float a3) { (void)a0; (void)a1; (void)a2; (void)a3;  }
SFP static void w_glClearDepthf(float a0) { glClearDepthf(a0); }
SFP static void w_glDepthRangef(float a0, float a1) { glDepthRangef(a0, a1); }
SFP static void w_glDetachShader(int a0, int a1) { (void)a0; (void)a1;  }
SFP static void w_glPolygonOffset(float a0, float a1) { glPolygonOffset(a0, a1); }
SFP static void w_glUniform2f(int a0, float a1, float a2) { glUniform2f(a0, a1, a2); }
SFP static void w_glUniform3f(int a0, float a1, float a2, float a3) { glUniform3f(a0, a1, a2, a3); }
SFP static void w_glUniform4f(int a0, float a1, float a2, float a3, float a4) { glUniform4f(a0, a1, a2, a3, a4); }
SFP static void w_glAlphaFunc(int a0, float a1) { glAlphaFunc(a0, a1); }
SFP static void w_glColor4f(float a0, float a1, float a2, float a3) { glColor4f(a0, a1, a2, a3); }
SFP static void w_glOrthof(float a0, float a1, float a2, float a3, float a4, float a5) { glOrthof(a0, a1, a2, a3, a4, a5); }
SFP static void w_glFrustumf(float a0, float a1, float a2, float a3, float a4, float a5) { glFrustumf(a0, a1, a2, a3, a4, a5); }
SFP static void w_glPointSize(float a0) { glPointSize(a0); }
SFP static void w_glRotatef(float a0, float a1, float a2, float a3) { glRotatef(a0, a1, a2, a3); }
SFP static void w_glScalef(float a0, float a1, float a2) { glScalef(a0, a1, a2); }
SFP static void w_glTexEnvf(int a0, int a1, float a2) { glTexEnvf(a0, a1, a2); }
SFP static void w_glTranslatef(float a0, float a1, float a2) { glTranslatef(a0, a1, a2); }
SFP static void w_glLightf(int a0, int a1, float a2) { (void)a0; (void)a1; (void)a2;  }
SFP static void w_glMaterialf(int a0, int a1, float a2) { glMaterialf(a0, a1, a2); }
SFP static void w_glFogf(int a0, float a1) { glFogf(a0, a1); }
SFP static void w_glSampleCoverage(float a0, int a1) { (void)a0; (void)a1;  }

// Apportable asks the drawing surface's size through this one.
int g_gl_surface_w = 960, g_gl_surface_h = 544;
static void renderbuffer_parameter(unsigned t, unsigned what, int *v) { (void)t; *v = what == 0x8D42 ? g_gl_surface_w : what == 0x8D43 ? g_gl_surface_h : 0; }

int g_depth_func = 0x0201;                       // GL_LESS, as at the start: what the game last asked for (behind.c puts it back)
int g_depth_mask = 1;                            // the same for writing depths (gl_overlay.c)
static void w_glDepthMask(int on) { g_depth_mask = on; glDepthMask(on); }
static void w_glDepthFunc(int f) { g_depth_func = f; glDepthFunc(f); }
const SymEntry g_gl_more_syms[] = {
    SYM(glBindFramebuffer),
    SYM_AS("glBindFramebufferOES", glBindFramebuffer),
    SYM(glBindRenderbuffer),
    SYM_AS("glBindRenderbufferOES", glBindRenderbuffer),
    SYM_AS("glBlendColor", w_glBlendColor),
    SYM(glBlendEquation),
    SYM(glBlendEquationSeparate),
    SYM(glBlendFuncSeparate),
    SYM(glBufferSubData),
    SYM(glCheckFramebufferStatus),
    SYM_AS("glCheckFramebufferStatusOES", glCheckFramebufferStatus),
    SYM_AS("glClearDepthf", w_glClearDepthf),
    SYM(glClearStencil),
    SYM(glColorMask),
    SYM(glCompressedTexImage2D),
    SYM(glCopyTexImage2D),
    SYM(glCopyTexSubImage2D),
    SYM(glDeleteFramebuffers),
    SYM_AS("glDeleteFramebuffersOES", glDeleteFramebuffers),
    SYM(glDeleteRenderbuffers),
    SYM_AS("glDeleteRenderbuffersOES", glDeleteRenderbuffers),
    SYM_AS("glDepthFunc", w_glDepthFunc),
    SYM_AS("glDepthMask", w_glDepthMask),
    SYM_AS("glDepthRangef", w_glDepthRangef),
    SYM_AS("glDetachShader", w_glDetachShader),
    SYM(glFinish),
    SYM(glFlush),
    SYM(glFramebufferRenderbuffer),
    SYM_AS("glFramebufferRenderbufferOES", glFramebufferRenderbuffer),
    SYM(glFramebufferTexture2D),
    SYM_AS("glFramebufferTexture2DOES", glFramebufferTexture2D),
    SYM(glGenFramebuffers),
    SYM_AS("glGenFramebuffersOES", glGenFramebuffers),
    SYM(glGenRenderbuffers),
    SYM_AS("glGenRenderbuffersOES", glGenRenderbuffers),
    SYM(glGenerateMipmap),
    SYM_AS("glGenerateMipmapOES", glGenerateMipmap),
    SYM(glGetActiveAttrib),
    SYM(glGetActiveUniform),
    SYM(glGetAttribLocation),
    SYM(glGetBooleanv),
    SYM(glGetError),
    SYM(glGetFloatv),
    SYM(glGetProgramInfoLog),
    SYM(glGetShaderInfoLog),
    SYM(glGetString),
    SYM(glHint),
    SYM(glIsEnabled),
    SYM(glIsTexture),
    SYM(glIsProgram),
    SYM(glPixelStorei),
    SYM_AS("glPolygonOffset", w_glPolygonOffset),
    SYM(glReadPixels),
    SYM(glRenderbufferStorage),
    SYM_AS("glRenderbufferStorageOES", glRenderbufferStorage),
    SYM(glStencilFunc),
    SYM(glStencilMask),
    SYM(glStencilOp),
    SYM(glTexParameteri),
    SYM(glUniform1iv),
    SYM_AS("glUniform2f", w_glUniform2f),
    SYM(glUniform2i),
    SYM_AS("glUniform3f", w_glUniform3f),
    SYM(glUniform3i),
    SYM_AS("glUniform4f", w_glUniform4f),
    SYM(glUniform4i),
    SYM(glUniformMatrix2fv),
    SYM(glUniformMatrix3fv),
    SYM_AS("glAlphaFunc", w_glAlphaFunc),
    SYM_AS("glColor4f", w_glColor4f),
    SYM(glColor4ub),
    SYM(glColorPointer),
    SYM(glDisableClientState),
    SYM(glEnableClientState),
    SYM(glLoadIdentity),
    SYM(glLoadMatrixf),
    SYM(glMatrixMode),
    SYM(glMultMatrixf),
    SYM_AS("glOrthof", w_glOrthof),
    SYM_AS("glFrustumf", w_glFrustumf),
    SYM_AS("glPointSize", w_glPointSize),
    SYM(glPopMatrix),
    SYM(glPushMatrix),
    SYM_AS("glRotatef", w_glRotatef),
    SYM_AS("glScalef", w_glScalef),
    SYM(glTexCoordPointer),
    SYM_AS("glTexEnvf", w_glTexEnvf),
    SYM(glTexEnvi),
    SYM(glTexEnvfv),
    SYM_AS("glTranslatef", w_glTranslatef),
    SYM(glVertexPointer),
    SYM(glClientActiveTexture),
    SYM(glNormalPointer),
    SYM(glShadeModel),
    SYM(glLightfv),
    SYM_AS("glLightf", w_glLightf),
    SYM(glMaterialfv),
    SYM_AS("glMaterialf", w_glMaterialf),
    SYM_AS("glFogf", w_glFogf),
    SYM(glFogfv),
    SYM_AS("glSampleCoverage", w_glSampleCoverage),
    SYM_AS("glGetRenderbufferParameteriv", renderbuffer_parameter), SYM_AS("glGetRenderbufferParameterivOES", renderbuffer_parameter),
    SYM_END
};
