#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <assert.h>
#include <string.h>

static int display, surface;
static EGLuint64KHR next = 1;

EGLDisplay eglGetCurrentDisplay(void) {
  return &display;
}
EGLSurface eglGetCurrentSurface(EGLint which) {
  assert(which == EGL_DRAW);
  return &surface;
}
const char *eglQueryString(EGLDisplay dpy, EGLint name) {
  assert(dpy == &display && name == EGL_EXTENSIONS);
  return "EGL_KHR_surfaceless_context EGL_ANDROID_get_frame_timestamps";
}
EGLBoolean eglSurfaceAttrib(EGLDisplay dpy, EGLSurface surf, EGLint attr, EGLint value) {
  assert(dpy == &display && surf == &surface && attr == EGL_TIMESTAMPS_ANDROID);
  return value == EGL_TRUE;
}
static EGLBoolean supported(EGLDisplay dpy, EGLSurface surf, EGLint name) {
  assert(dpy == &display && surf == &surface);
  return name == EGL_DISPLAY_PRESENT_TIME_ANDROID;
}
static EGLBoolean next_id(EGLDisplay dpy, EGLSurface surf, EGLuint64KHR *id) {
  assert(dpy == &display && surf == &surface);
  *id = next++;
  return EGL_TRUE;
}
static EGLBoolean timestamps(EGLDisplay dpy, EGLSurface surf, EGLuint64KHR id, EGLint count,
                             const EGLint *names, EGLnsecsANDROID *values) {
  assert(dpy == &display && surf == &surface && count == 1 && names[0] == EGL_DISPLAY_PRESENT_TIME_ANDROID);
  if (next - id < 2)
    values[0] = EGL_TIMESTAMP_PENDING_ANDROID;
  else if (id == 2)
    values[0] = EGL_TIMESTAMP_INVALID_ANDROID;
  else
    values[0] = (EGLnsecsANDROID)(id * 20000000);
  return EGL_TRUE;
}
__eglMustCastToProperFunctionPointerType eglGetProcAddress(const char *name) {
  if (!strcmp(name, "eglGetFrameTimestampSupportedANDROID"))
    return (__eglMustCastToProperFunctionPointerType)supported;
  if (!strcmp(name, "eglGetNextFrameIdANDROID"))
    return (__eglMustCastToProperFunctionPointerType)next_id;
  if (!strcmp(name, "eglGetFrameTimestampsANDROID"))
    return (__eglMustCastToProperFunctionPointerType)timestamps;
  return NULL;
}
