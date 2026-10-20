#ifndef PANGEA_TOUCH_CONTROLS_LABELS_H
#define PANGEA_TOUCH_CONTROLS_LABELS_H

static const unsigned char glyphs[26][7] = {
{14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},
{30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
{14,17,16,23,17,17,15},{17,17,17,31,17,17,17},{31,4,4,4,4,4,31},
{7,2,2,2,18,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
{17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},
{30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
{15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
{17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
{17,17,10,4,4,4,4},{31,1,2,4,8,16,31}};

static void text_line(const char* text, int length, float x, float y, float scale, Color color)
{
    for (int i = 0; i < length; i++)
    {
        unsigned char ch = (unsigned char)text[i];
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if (ch < 'A' || ch > 'Z') continue;
        for (int row = 0; row < 7; row++)
        {
            for (int col = 0; col < 5; col++)
            {
                if (!(glyphs[ch - 'A'][row] & (1 << (4 - col)))) continue;
                rect(x + (i * 6 + col) * scale, y + row * scale, scale, scale, color);
            }
        }
    }
}

static void label_line(const char* text, int length, float cx, float y, float scale)
{
    float x = cx - (length * 6 - 1) * scale * 0.5f;
    text_line(text, length, x, y + scale * 0.4f, scale, (Color){0.03f,0.06f,0.10f,0.55f});
    text_line(text, length, x, y, scale, (Color){1,1,1,1});
}

static void label(const TouchControlCircle* circle, const char* text)
{
    if (!text || !*text) return;
    const char* split = strchr(text, ' ');
    int first = split ? (int)(split - text) : (int)strlen(text);
    int second = split ? (int)strlen(split + 1) : 0;
    int longest = first > second ? first : second;
    float scale = fminf(circle->radius * 0.06f, circle->radius * 1.48f / (longest * 6));
    float y = circle->y - (split ? 7.8f : 3.5f) * scale;
    label_line(text, first, circle->x, y, scale);
    if (split) label_line(split + 1, second, circle->x, y + 8.6f * scale, scale);
}
#endif
