/*
 * ttrf's OpenGL painter (paint.h): OpenGL 1.1 in immediate mode, which
 * is what IMPACT and VPro draw fastest and any Mesa has. No textures:
 * flat and shaded polygons, blended and smoothed lines.
 *
 * Built without TTR_HAVE_GL, init() always fails.
 */
#include "paint.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(TTR_HAVE_GL)
#include <GL/gl.h>
#include <GL/glx.h>
#endif

namespace ttrf {

GLPainter::GLPainter()
    : dpy_(0), win_(0), ctx_(0), dbl_(false), accelerated_(false), smooth_lines_(false)
{
    name_[0] = 0;
}

#if defined(TTR_HAVE_GL)

namespace {

void color(unsigned rgb, int alpha)
{
    glColor4ub((GLubyte)((rgb >> 16) & 255), (GLubyte)((rgb >> 8) & 255), (GLubyte)(rgb & 255),
               (GLubyte)(alpha < 0 ? 0 : alpha > 255 ? 255 : alpha));
}

} /* namespace */

GLPainter::~GLPainter()
{
    if (ctx_) {
        glXMakeCurrent(dpy_, None, 0);
        glXDestroyContext(dpy_, (GLXContext)ctx_);
    }
}

bool GLPainter::choose_visual(Display* dpy, int screen, XVisualInfo* out)
{
    int ev = 0, er = 0;
    if (!glXQueryExtension(dpy, &er, &ev))
        return false;
    int dbl[] = { GLX_RGBA, GLX_DOUBLEBUFFER, GLX_RED_SIZE, 4, GLX_GREEN_SIZE, 4,
                  GLX_BLUE_SIZE, 4, None };
    int single[] = { GLX_RGBA, GLX_RED_SIZE, 4, GLX_GREEN_SIZE, 4, GLX_BLUE_SIZE, 4, None };
    XVisualInfo* vi = glXChooseVisual(dpy, screen, dbl);
    if (!vi)
        vi = glXChooseVisual(dpy, screen, single);
    if (!vi)
        return false;
    *out = *vi;
    XFree(vi);
    return true;
}

bool GLPainter::init(Display* dpy, Window win, const XVisualInfo& vi, char* why, int n)
{
    dpy_ = dpy;
    win_ = win;
    XVisualInfo v = vi;
    int dbl = 0;
    glXGetConfig(dpy, &v, GLX_DOUBLEBUFFER, &dbl);
    GLXContext ctx = glXCreateContext(dpy, &v, 0, True);
    if (!ctx) {
        snprintf(why, (size_t)n, "glXCreateContext failed");
        return false;
    }
    ctx_ = ctx;
    dbl_ = dbl != 0;
    if (!glXMakeCurrent(dpy, win, ctx)) {
        snprintf(why, (size_t)n, "glXMakeCurrent failed");
        return false;
    }
    const char* r = (const char*)glGetString(GL_RENDERER);
    if (!r)
        r = "";
    snprintf(name_, sizeof(name_), "OpenGL: %.120s%s", r,
             glXIsDirect(dpy, ctx) ? "" : " (indirect)");
    /* Software rasterizers and the Indy's Newport (no blending worth the
     * name): X draws faster there. IMPACT, VPro, Elan and the rest draw
     * these few polygons in hardware. */
    static const char* const slow[] = { "llvmpipe", "softpipe", "Software Rasterizer", "swrast",
                                        "NEWPORT", "Newport", 0 };
    accelerated_ = glXIsDirect(dpy, ctx) != 0;
    for (int i = 0; slow[i]; i++)
        if (strstr(r, slow[i]))
            accelerated_ = false;
    smooth_lines_ = getenv("TTRF_GL_ROUGH") == 0;
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glShadeModel(GL_SMOOTH);
    if (!dbl_)
        glDrawBuffer(GL_FRONT);
    return true;
}

void GLPainter::begin(int w, int h)
{
    glXMakeCurrent(dpy_, win_, (GLXContext)ctx_);
    glViewport(0, 0, w, h);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, w, h, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    additive(false);
}

void GLPainter::end()
{
    if (dbl_)
        glXSwapBuffers(dpy_, win_);
    else
        glFlush();
}

void GLPainter::additive(bool on)
{
    glBlendFunc(GL_SRC_ALPHA, on ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
}

void GLPainter::fill(int x, int y, int w, int h, unsigned rgb)
{
    color(rgb, 255);
    glRecti(x, y, x + w, y + h);
}

void GLPainter::fill_alpha(int x, int y, int w, int h, unsigned rgb, int alpha)
{
    color(rgb, alpha);
    glRecti(x, y, x + w, y + h);
}

void GLPainter::fill_alpha_f(float x, float y, float w, float h, unsigned rgb, int alpha)
{
    color(rgb, alpha);
    glRectf(x, y, x + w, y + h);
}

void GLPainter::gradient(int x, int y, int w, int h, unsigned top, unsigned bottom)
{
    glBegin(GL_QUADS);
    color(top, 255);
    glVertex2i(x, y);
    glVertex2i(x + w, y);
    color(bottom, 255);
    glVertex2i(x + w, y + h);
    glVertex2i(x, y + h);
    glEnd();
}

void GLPainter::polygon(const int* xy, int n, unsigned rgb)
{
    color(rgb, 255);
    glBegin(GL_POLYGON);
    for (int i = 0; i < n; i++)
        glVertex2i(xy[2 * i], xy[2 * i + 1]);
    glEnd();
}

void GLPainter::line(int x1, int y1, int x2, int y2, unsigned rgb, int width)
{
    if (smooth_lines_)
        glEnable(GL_LINE_SMOOTH);
    glLineWidth((GLfloat)(width > 0 ? width : 1));
    color(rgb, 255);
    glBegin(GL_LINES);
    glVertex2f(x1 + 0.5f, y1 + 0.5f);
    glVertex2f(x2 + 0.5f, y2 + 0.5f);
    glEnd();
    /* Round joints: a point at each end as wide as the line. */
    if (width > 2) {
        glEnable(GL_POINT_SMOOTH);
        glPointSize((GLfloat)width);
        glBegin(GL_POINTS);
        glVertex2f(x1 + 0.5f, y1 + 0.5f);
        glVertex2f(x2 + 0.5f, y2 + 0.5f);
        glEnd();
        glDisable(GL_POINT_SMOOTH);
    }
    if (smooth_lines_)
        glDisable(GL_LINE_SMOOTH);
}

void GLPainter::glow_line(int x1, int y1, int x2, int y2, unsigned rgb, int width)
{
    /* Light round it, widest and faintest first, then the line white
     * hot in the middle. */
    additive(true);
    if (smooth_lines_)
        glEnable(GL_LINE_SMOOTH);
    static const int widths[3] = { 5, 3, 2 };
    static const int alphas[3] = { 28, 50, 90 };
    for (int i = 0; i < 3; i++) {
        glLineWidth((GLfloat)(width * widths[i]));
        color(rgb, alphas[i]);
        glBegin(GL_LINES);
        glVertex2f(x1 + 0.5f, y1 + 0.5f);
        glVertex2f(x2 + 0.5f, y2 + 0.5f);
        glEnd();
    }
    additive(false);
    if (smooth_lines_)
        glDisable(GL_LINE_SMOOTH);
    line(x1, y1, x2, y2, lighter(rgb, 110), width);
}

#else /* !TTR_HAVE_GL */

GLPainter::~GLPainter()
{
}

bool GLPainter::choose_visual(Display*, int, XVisualInfo*)
{
    return false;
}

bool GLPainter::init(Display*, Window, const XVisualInfo&, char* why, int n)
{
    snprintf(why, (size_t)n, "built without OpenGL");
    return false;
}

void GLPainter::begin(int, int) {}
void GLPainter::end() {}
void GLPainter::additive(bool) {}
void GLPainter::fill(int, int, int, int, unsigned) {}
void GLPainter::fill_alpha(int, int, int, int, unsigned, int) {}
void GLPainter::fill_alpha_f(float, float, float, float, unsigned, int) {}
void GLPainter::gradient(int, int, int, int, unsigned, unsigned) {}
void GLPainter::polygon(const int*, int, unsigned) {}
void GLPainter::line(int, int, int, int, unsigned, int) {}
void GLPainter::glow_line(int, int, int, int, unsigned, int) {}

#endif

} /* namespace ttrf */
