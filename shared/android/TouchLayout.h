#ifndef PANGEA_TOUCH_LAYOUT_H
#define PANGEA_TOUCH_LAYOUT_H

typedef struct TouchControlCircle
{
    float x, y, radius;
} TouchControlCircle;

typedef struct TouchLayout
{
    float width, height;
    TouchControlCircle stick;
    TouchControlCircle actions[8];
    TouchControlCircle utility[3];
    int actionCount;
    unsigned cameraMask;
} TouchLayout;

static inline int TouchLayout_Contains(const TouchControlCircle* circle, float x, float y)
{
    float dx = x - circle->x, dy = y - circle->y;
    return circle->radius > 0 && dx * dx + dy * dy <= circle->radius * circle->radius;
}

static inline void TouchLayout_ComputeGrouped(TouchLayout* layout,
    float width, float height, int actionCount, unsigned cameraMask,
    float left, float top, float right, float bottom)
{
    *layout = (TouchLayout){0};
    layout->width = width;
    layout->height = height;
    if (width <= 0 || height <= 0) return;
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right < 0) right = 0;
    if (bottom < 0) bottom = 0;
    float safeWidth = width - left - right;
    float safeHeight = height - top - bottom;
    if (safeWidth <= 0 || safeHeight <= 0) return;

    layout->actionCount = actionCount < 0 ? 0 : (actionCount > 8 ? 8 : actionCount);
    layout->cameraMask = cameraMask & ((1u << layout->actionCount) - 1u);
    int gameplayCount = 0, cameraCount = 0;
    for (int i = 0; i < layout->actionCount; i++)
        if (layout->cameraMask & (1u << i)) cameraCount++; else gameplayCount++;
    int columns = (gameplayCount + 1) / 2;
    if (columns < 1) columns = 1;
    float widthUnits = 6.0f + 2.0f * columns;
    if (widthUnits < 10.5f) widthUnits = 10.5f;
    if (2.0f * cameraCount > widthUnits) widthUnits = 2.0f * cameraCount;
    float heightUnits = safeWidth < safeHeight ? 14.0f : 10.5f;
    float unit = safeWidth / widthUnits;
    if (safeHeight / heightUnits < unit) unit = safeHeight / heightUnits;
    float safeRight = width - right, safeBottom = height - bottom;
    float stickRadius = 2.0f * unit;
    float stickX = stickRadius + 0.2f * unit;
    /* The thumb knob clears cutouts; the passive base may extend into the left inset. */
    float safeStickX = left + stickRadius * 0.45f;
    if (safeStickX > stickX) stickX = safeStickX;
    layout->stick = (TouchControlCircle){stickX, safeBottom - 3.0f * unit, stickRadius};
    int action = 0, camera = 0;
    for (int i = 0; i < layout->actionCount; i++)
    {
        if (layout->cameraMask & (1u << i))
        {
            layout->actions[i] = (TouchControlCircle){
                safeRight - (0.92f + 1.8f * camera++) * unit,
                top + 2.72f * unit, 0.8f * unit};
            continue;
        }
        layout->actions[i] = (TouchControlCircle){
            safeRight - (1.8f + 2.0f * (action % columns)) * unit,
            safeBottom - (1.8f + 2.0f * (action / columns)) * unit,
            (action == 0 ? 0.94f : 0.82f) * unit};
        action++;
    }
    for (int i = 0; i < 3; i++)
    {
        layout->utility[i] = (TouchControlCircle){
            safeRight - (0.92f + (2 - i) * 1.6f) * unit,
            top + 0.92f * unit, 0.8f * unit};
    }
}

static inline void TouchLayout_ComputeWithInsets(TouchLayout* layout,
    float width, float height, int actionCount,
    float left, float top, float right, float bottom)
{
    TouchLayout_ComputeGrouped(layout, width, height, actionCount, 0, left, top, right, bottom);
}

static inline void TouchLayout_Compute(TouchLayout* layout, float width, float height, int actionCount)
{
    TouchLayout_ComputeWithInsets(layout, width, height, actionCount, 0, 0, 0, 0);
}
#endif
