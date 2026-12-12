#ifndef PANGEA_REFLECTION_MAP_H
#define PANGEA_REFLECTION_MAP_H

#include <QD3DMath.h>

typedef struct
{
    float object[9];
    float normal[9];
    float camera[3];
} ReflectionMapUniforms;

static inline ReflectionMapUniforms ReflectionMap_MakeUniforms(
    const TQ3Matrix4x4* object, const TQ3Point3D* camera)
{
    TQ3Matrix4x4 normal;
    Q3Matrix4x4_Invert(object, &normal);
    Q3Matrix4x4_Transpose(&normal, &normal);
    ReflectionMapUniforms result = {.camera = {camera->x, camera->y, camera->z}};
    for (int column = 0; column < 3; column++)
    {
        for (int row = 0; row < 3; row++)
        {
            result.object[column * 3 + row] = object->value[column][row];
            result.normal[column * 3 + row] = normal.value[column][row];
        }
    }
    return result;
}

#define REFLECTION_MAP_SHADER_SOURCE \
    "uniform int u_ReflectionEnabled;\n" \
    "uniform highp mat3 u_ReflectionObject;\n" \
    "uniform highp mat3 u_ReflectionNormal;\n" \
    "uniform highp vec3 u_ReflectionCamera;\n" \
    "vec2 reflectionUV(vec3 position, vec3 normal) {\n" \
    "  highp vec3 n = u_ReflectionNormal * normal;\n" \
    "  highp float normalLength = length(n);\n" \
    "  if (normalLength > 0.0) n /= normalLength;\n" \
    "  highp vec3 eyeDirection = u_ReflectionObject * position - u_ReflectionCamera;\n" \
    "  highp vec3 reflected = -reflect(eyeDirection, n);\n" \
    "  highp float reflectedLength = length(reflected);\n" \
    "  return reflectedLength > 0.0 ? reflected.xy * (0.5 / reflectedLength) + 0.5 : vec2(0.5);\n" \
    "}\n"

#endif
