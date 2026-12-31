#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void fail(const char *msg) {
    fprintf(stderr, "%s: egl=0x%x\n", msg, eglGetError());
    exit(1);
}
int main(void) {
    const EGLint config_attrs[] = {
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_NONE
    };
    const EGLint surface_attrs[] = { EGL_WIDTH, 32, EGL_HEIGHT, 32, EGL_NONE };
    const EGLint context_attrs[] = {
        EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 3,
        EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
        EGL_NONE
    };
    EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    if (d == EGL_NO_DISPLAY) fail("eglGetPlatformDisplay");
    if (!eglInitialize(d, NULL, NULL)) fail("eglInitialize");
    if (!eglBindAPI(EGL_OPENGL_API)) fail("eglBindAPI");
    EGLConfig cfg = NULL; EGLint num = 0;
    if (!eglChooseConfig(d, config_attrs, &cfg, 1, &num) || num != 1) fail("eglChooseConfig");
    EGLSurface surf = eglCreatePbufferSurface(d, cfg, surface_attrs);
    if (surf == EGL_NO_SURFACE) fail("eglCreatePbufferSurface");
    EGLContext ctx = eglCreateContext(d, cfg, EGL_NO_CONTEXT, context_attrs);
    if (ctx == EGL_NO_CONTEXT) fail("eglCreateContext");
    if (!eglMakeCurrent(d, surf, surf, ctx)) fail("eglMakeCurrent");
    const char *renderer = (const char*)glGetString(GL_RENDERER);
    if (!renderer || !strstr(renderer, "MobileGL")) fail("not the MobileGL renderer");
    printf("renderer=%s\n", renderer);
    glViewport(0,0,32,32);
    glClearColor(1.0f, 0.0f, 0.5f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glFinish();
    unsigned char px[4] = {0};
    glReadPixels(16,16,1,1,GL_RGBA,GL_UNSIGNED_BYTE,px);
    printf("pixel=%u,%u,%u,%u\n",px[0],px[1],px[2],px[3]);
    int ok = glGetError() == GL_NO_ERROR && px[0] == 255 && px[1] == 0 && (px[2]==127 || px[2]==128) && px[3]==255;
    if (!eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT)) fail("release current");
    eglDestroyContext(d,ctx); eglDestroySurface(d,surf); eglTerminate(d);
    if (!ok) return 2;
    puts("REMOTE_PIXEL_PASS"); return 0;
}
