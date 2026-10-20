#ifndef PANGEA_TOUCH_CONTROLS_GEOMETRY_H
#define PANGEA_TOUCH_CONTROLS_GEOMETRY_H
#include <math.h>
#include <string.h>

typedef struct Vertex { float x,y,r,g,b,a; } Vertex;
typedef struct Color { float r,g,b,a; } Color;
static Vertex vertices[24000];
static int count;

static Color shade(Color color, float brightness)
{
    return (Color){color.r * brightness, color.g * brightness, color.b * brightness, color.a};
}

static void vertex(float x, float y, Color color)
{
    vertices[count++] = (Vertex){x,y,color.r,color.g,color.b,color.a};
}

static void triangle(float x1, float y1, float x2, float y2, float x3, float y3, Color color)
{
    if (count + 3 > (int)(sizeof vertices / sizeof vertices[0])) return;
    vertex(x1, y1, color); vertex(x2, y2, color); vertex(x3, y3, color);
}

static void rect(float x, float y, float w, float h, Color color)
{
    triangle(x,y,x+w,y,x,y+h,color);
    triangle(x+w,y,x+w,y+h,x,y+h,color);
}

static void disc(float x, float y, float radius, Color color)
{
    for (int i = 0; i < 48; i++)
    {
        if (count + 3 > (int)(sizeof vertices / sizeof vertices[0])) return;
        float a = i * 6.2831853f / 48, b = (i + 1) * 6.2831853f / 48;
        vertex(x, y - radius * 0.18f, color);
        vertex(x + cosf(a)*radius, y + sinf(a)*radius, shade(color, 0.8f - 0.15f*sinf(a)));
        vertex(x + cosf(b)*radius, y + sinf(b)*radius, shade(color, 0.8f - 0.15f*sinf(b)));
    }
}

static void ring(float x, float y, float radius, float thickness, Color color)
{
    float inner = radius - thickness;
    for (int i = 0; i < 48; i++)
    {
        float a = i * 6.2831853f / 48, b = (i + 1) * 6.2831853f / 48;
        float x1 = x + cosf(a)*radius, y1 = y + sinf(a)*radius;
        float x2 = x + cosf(b)*radius, y2 = y + sinf(b)*radius;
        float ix1 = x + cosf(a)*inner, iy1 = y + sinf(a)*inner;
        float ix2 = x + cosf(b)*inner, iy2 = y + sinf(b)*inner;
        Color edge = shade(color, 0.82f - 0.18f*sinf(a));
        triangle(x1,y1,x2,y2,ix1,iy1,edge);
        triangle(x2,y2,ix2,iy2,ix1,iy1,edge);
    }
}

static void line(float x1, float y1, float x2, float y2, float width, Color color)
{
    float dx = x2 - x1, dy = y2 - y1;
    float length = sqrtf(dx*dx + dy*dy);
    if (length <= 0) return;
    float px = -dy * width / (2*length), py = dx * width / (2*length);
    triangle(x1+px,y1+py,x2+px,y2+py,x1-px,y1-py,color);
    triangle(x2+px,y2+py,x2-px,y2-py,x1-px,y1-py,color);
}

#include "TouchControlsLabels.h"

static Color action_color(const char* name)
{
    if (!SDL_strcasecmp(name,"jump")) return (Color){1.0f,0.68f,0.13f,0.96f};
    if (!SDL_strcasecmp(name,"fire") || !SDL_strcasecmp(name,"shoot")
        || !SDL_strcasecmp(name,"kick") || !SDL_strcasecmp(name,"punch"))
        return (Color){1.0f,0.29f,0.28f,0.96f};
    if (!SDL_strncasecmp(name,"jet",3) || !SDL_strcasecmp(name,"gas"))
        return (Color){0.10f,0.88f,0.60f,0.96f};
    if (!SDL_strcasecmp(name,"weapon") || !SDL_strcasecmp(name,"prev")
        || !SDL_strcasecmp(name,"next") || !SDL_strcasecmp(name,"morph"))
        return (Color){0.64f,0.40f,1.0f,0.96f};
    if (!SDL_strncasecmp(name,"cam",3) || !SDL_strcasecmp(name,"gps")
        || !SDL_strcasecmp(name,"radar") || !SDL_strcasecmp(name,"rear"))
        return (Color){0.32f,0.56f,0.88f,0.91f};
    return (Color){0.08f,0.72f,0.94f,0.96f};
}

static void action_button(TouchControlCircle circle, const char* name, bool held)
{
    Color color = action_color(name);
    color.a = held ? 0.82f : 0.72f;
    disc(circle.x, circle.y + circle.radius*0.1f, circle.radius, (Color){0.01f,0.03f,0.08f,0.18f});
    if (held) { circle.radius *= 0.95f; circle.y += circle.radius*0.045f; }
    Color rim = {(color.r+1)*0.5f,(color.g+1)*0.5f,(color.b+1)*0.5f,0.8f};
    ring(circle.x, circle.y, circle.radius, circle.radius*0.065f, rim);
    disc(circle.x, circle.y, circle.radius*0.87f, shade(color, held ? 1.08f : 1.0f));
    label(&circle, name);
}

static void camera_button(TouchControlCircle circle, const char* name, bool held)
{
    circle.radius *= 0.8f;
    disc(circle.x, circle.y, circle.radius, held
        ? (Color){0.24f,0.56f,0.88f,0.82f} : (Color){0.12f,0.29f,0.48f,0.68f});
    ring(circle.x, circle.y, circle.radius, circle.radius*0.035f, (Color){0.56f,0.78f,1,0.8f});
    label(&circle, name);
}

static void utility_button(TouchControlCircle circle, int index, bool held)
{
    /* Keep the existing touch target while reducing the visible menu chrome. */
    circle.radius *= 0.8f;
    disc(circle.x, circle.y, circle.radius, held
        ? (Color){0.15f,0.45f,0.63f,0.82f} : (Color){0.06f,0.11f,0.18f,0.68f});
    ring(circle.x, circle.y, circle.radius, fmaxf(1.5f,circle.radius*0.025f), (Color){0.72f,0.82f,0.92f,0.6f});
    float x = circle.x, y = circle.y, r = circle.radius;
    Color ink = {0.94f,0.97f,1,1};
    if (index == 0)
    {
        line(x-r*0.36f,y,x-r*0.08f,y+r*0.26f,r*0.12f,ink);
        line(x-r*0.08f,y+r*0.26f,x+r*0.38f,y-r*0.3f,r*0.12f,ink);
    }
    else if (index == 1)
    {
        line(x+r*0.16f,y-r*0.32f,x-r*0.2f,y,r*0.12f,ink);
        line(x-r*0.2f,y,x+r*0.16f,y+r*0.32f,r*0.12f,ink);
    }
    else
    {
        rect(x-r*0.25f,y-r*0.3f,r*0.15f,r*0.6f,ink);
        rect(x+r*0.1f,y-r*0.3f,r*0.15f,r*0.6f,ink);
    }
}

static const TouchLayout* geometry(void)
{
    const TouchLayout* layout = TouchControls_GetLayout();
    if (!layout || layout->width <= 0 || layout->height <= 0) return NULL;
    count = 0;
    TouchControlCircle stick = layout->stick;
    disc(stick.x,stick.y,stick.radius,(Color){0.03f,0.07f,0.11f,0.32f});
    ring(stick.x,stick.y,stick.radius,stick.radius*0.025f,(Color){0.66f,0.79f,0.88f,0.65f});
    float knobRadius = stick.radius * 0.38f;
    float knobX = TouchControls_GetKnobX(), knobY = TouchControls_GetKnobY();
    disc(knobX,knobY,knobRadius,TouchControls_StickActive()
        ? (Color){0.33f,0.72f,0.90f,0.92f} : (Color){0.27f,0.40f,0.51f,0.72f});
    ring(knobX,knobY,knobRadius,knobRadius*0.045f,(Color){0.79f,0.89f,0.96f,0.85f});
    const TouchControlProfile* profile = TouchControls_GetProfile();
    for (int i = 0; i < layout->actionCount; i++)
    {
        if (layout->cameraMask & (1u << i))
            camera_button(layout->actions[i], profile->buttons[i].label, TouchControls_ButtonHeld(i));
        else action_button(layout->actions[i], profile->buttons[i].label, TouchControls_ButtonHeld(i));
    }
    const int needs[] = {profile->confirmNeed,profile->backNeed,profile->pauseNeed};
    for (int i = 0; i < 3; i++)
        if (needs[i] >= 0) utility_button(layout->utility[i], i, TouchControls_ButtonHeld(8+i));
    return layout;
}
#endif
