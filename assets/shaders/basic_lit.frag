#version 330 core

in vec3 fragNormal;
in vec3 fragWorldPosition;
in vec2 fragUv;
in vec2 fragUv1;
in vec3 fragTangent;
in float fragTangentHandedness;
in vec4 fragVertexColor;
in vec4 fragTerrainWeights;
in vec4 fragLightSpacePosition;
in vec4 fragCascadeShadowPosition;
in vec4 fragLocalShadowPosition;
in vec4 fragCurrentClipPosition;
in vec4 fragPreviousClipPosition;
in float fragViewDepth;

uniform vec4 baseColor;
uniform sampler2D baseColorTexture;
uniform int baseColorUvSet;
uniform bool useTexture;
uniform bool useVertexColor;
uniform bool useTerrainLayers;
uniform vec4 terrainLayerBaseColor[4];
uniform vec4 terrainLayerParameters[4];
uniform int terrainLayerBaseColorAvailable[4];
uniform int terrainLayerNormalAvailable[4];
uniform int terrainLayerMetallicRoughnessAvailable[4];
uniform sampler2D terrainLayerBaseColorTextures[4];
uniform sampler2D terrainLayerNormalTextures[4];
uniform sampler2D terrainLayerMetallicRoughnessTextures[4];
uniform vec3 cameraPosition;
uniform vec3 lightDirection;
uniform vec3 lightColor;
uniform float lightIntensity;
uniform vec3 ambientColor;
uniform bool useLighting;
#ifdef HENKA_PARTICLE_SCATTER_VARIANT
uniform bool useParticleScattering;
uniform int particleEnvironmentSampleCount;
#endif
uniform bool useEnvironment;
uniform vec3 environmentGroundColor;
uniform vec3 environmentHorizonColor;
uniform vec3 environmentZenithColor;
uniform float environmentIntensity;
uniform int environmentMode;
uniform vec3 environmentSunDirection;
uniform vec3 environmentSunColor;
uniform float environmentSunIntensity;
uniform vec4 environmentAtmosphere;
uniform vec4 environmentAtmosphereOptics;
uniform vec4 environmentCloudShape;
uniform bool environmentCurvedClouds;
uniform vec4 environmentCloudMotion;
uniform float environmentAerialDensity;
uniform vec3 environmentGroundAlbedo;
uniform float environmentHorizonIntensity;
uniform float environmentSunAngularRadius;
uniform vec3 environmentMoonDirection;
uniform vec3 environmentMoonColor;
uniform float environmentMoonIntensity;
uniform float environmentMoonDiscIntensity;
uniform float environmentMoonLitFraction;
uniform float environmentMoonAngularRadius;
uniform bool environmentStarsEnabled;
uniform float environmentStarsIntensity;
uniform float environmentStarsRotation;
uniform sampler2D environmentTexture;
uniform bool useEnvironmentTexture;
uniform float environmentRotation;
uniform samplerCube iblIrradianceMap;
uniform samplerCube iblPrefilterMap;
uniform sampler2D iblBrdfLut;
/* The renderer supplies the highest allocated level for the selected
 * environment/probe resource. Keeping this value in the resource owner
 * prevents shader lookup from silently going stale when level counts change. */
uniform float iblPrefilterMaxLod;
uniform float iblDiagnosticPrefilterLod;
uniform bool useIBL;
uniform bool useDynamicIBL;
uniform bool useIblBrdfLut;
uniform int iblDiagnosticMode;
const int IBL_DIAGNOSTIC_NORMAL_COLOR = 1;
const int IBL_DIAGNOSTIC_DIFFUSE_ONLY = 2;
const int IBL_DIAGNOSTIC_SPECULAR_ONLY = 3;
const int IBL_DIAGNOSTIC_SIMPLE_ENVIRONMENT = 4;
const int IBL_DIAGNOSTIC_EMPTY_ENVIRONMENT = 5;
uniform vec3 reflectionProbePosition;
uniform vec3 reflectionProbeExtents;
uniform bool useReflectionProbe;
uniform bool useReflectionProbeBoxProjection;
uniform samplerCube reflectionProbeMap;
uniform bool useReflectionProbeMap;
uniform samplerCube reflectionProbeMapSecondary;
uniform bool useReflectionProbeMapSecondary;
uniform vec3 reflectionProbePositionSecondary;
uniform vec3 reflectionProbeExtentsSecondary;
uniform bool useReflectionProbeBoxProjectionSecondary;
uniform float reflectionProbeBlendWeight;
uniform bool useReflectionProbeDiffuse;
uniform bool doubleSided;
uniform int localLightCount;
uniform vec4 localLightPositionRange[4];
uniform vec4 localLightColorIntensity[4];
uniform vec4 localLightDirectionInner[4];
uniform vec4 localLightOuterType[4];
/* Positive, exactly representable indices in OuterType.w select a separate
 * optional measured optical profile. Zero preserves the circular ABI. */
#ifndef HENKA_SPOT_CUTOFF_CAPACITY
#define HENKA_SPOT_CUTOFF_CAPACITY 0
#endif
#if HENKA_SPOT_CUTOFF_CAPACITY > 0
layout(std140) uniform HenkaSpotCutoffProfiles {
    vec4 henkaSpotCutoffData[HENKA_SPOT_CUTOFF_CAPACITY * 2];
};
#endif
/* Native runtime injects the measured context capacity after #version.
 * External standalone compilation retains the original four-light ABI. */
#ifndef HENKA_EXTENDED_LIGHT_CAPACITY
#define HENKA_EXTENDED_LIGHT_CAPACITY 0
#endif
#if HENKA_EXTENDED_LIGHT_CAPACITY > 0
layout(std140) uniform HenkaExtendedLights {
    vec4 henkaExtendedLightData[HENKA_EXTENDED_LIGHT_CAPACITY * 4];
};
#endif

uniform bool fogEnabled;
uniform int fogMode;
uniform vec3 fogColor;
uniform float fogStartDistance;
uniform float fogEndDistance;
uniform float fogDensity;
uniform sampler2D normalTexture;
uniform int normalUvSet;
uniform sampler2D metallicRoughnessTexture;
uniform int metallicRoughnessUvSet;
uniform sampler2D occlusionTexture;
uniform int occlusionUvSet;
uniform sampler2D emissiveTexture;
uniform int emissiveUvSet;
uniform sampler2D transmissionTexture;
uniform int transmissionUvSet;
uniform bool useTransmissionTexture;
uniform sampler2D thicknessTexture;
uniform int thicknessUvSet;
uniform bool useThicknessTexture;
uniform bool useNormalTexture;
uniform bool useMetallicRoughnessTexture;
uniform bool useOcclusionTexture;
uniform bool useEmissiveTexture;
uniform float metallic;
uniform float roughness;
uniform float specularFactor;
uniform vec3 specularColor;
uniform float ior;
uniform float transmission;
uniform float subsurface;
uniform float thickness;
uniform float attenuationDistance;
uniform vec3 attenuationColor;
uniform vec3 subsurfaceColor;
uniform float normalScale;
uniform float occlusionStrength;
uniform vec3 emissiveColor;
uniform float emissiveStrength;
uniform float clearcoat;
uniform float clearcoatRoughness;
uniform vec3 sheenColor;
uniform float sheenRoughness;
uniform int alphaMode;
uniform float alphaCutoff;
uniform sampler2D shadowMap;
uniform bool useShadowMap;
uniform bool shadowSourceMoon;
uniform sampler2D cascadeShadowMap;
uniform bool useCascadeShadowMap;
uniform float cascadeSplitDistance;
uniform float cascadeBlendDistance;
uniform samplerCube pointShadowMap;
uniform bool usePointShadowMap;
uniform vec3 pointShadowLightPosition;
uniform float pointShadowFarPlane;
uniform sampler2D localShadowMap;
uniform bool useLocalShadowMap;
uniform mat4 localShadowMatrix;
uniform bool useMotionVectors;

out vec4 outColor;
layout(location = 1) out vec2 outMotion;
layout(location = 2) out float outReactive;
layout(location = 3) out float outRoughness;

const float PI = 3.14159265359;

float saturate(float value)
{
    return clamp(value, 0.0, 1.0);
}

vec2 materialUv(int uvSet)
{
    return uvSet == 1 ? fragUv1 : fragUv;
}

float terrainMacroHash(vec2 cell)
{
    return fract(sin(dot(cell, vec2(127.1, 311.7))) * 43758.5453);
}

float terrainMacroVariation(vec2 worldPosition)
{
    vec2 cellPosition = worldPosition * 0.035;
    vec2 cell = floor(cellPosition);
    vec2 fraction = fract(cellPosition);
    fraction = fraction * fraction * (3.0 - 2.0 * fraction);
    float lower = mix(
        terrainMacroHash(cell),
        terrainMacroHash(cell + vec2(1.0, 0.0)),
        fraction.x);
    float upper = mix(
        terrainMacroHash(cell + vec2(0.0, 1.0)),
        terrainMacroHash(cell + vec2(1.0, 1.0)),
        fraction.x);
    return mix(lower, upper, fraction.y);
}

/* Terrain layer images are intentionally bounded runtime fixtures in the
 * Sandbox, so their authored resolution must not be the only source of
 * material detail. This value-noise path is shared by albedo, roughness, and
 * tangent-normal response. It is deliberately subtle and world-space so it
 * breaks large texture repeats without producing a painted overlay or a
 * camera-dependent pattern. */
float terrainDetailHash(vec2 cell)
{
    return fract(sin(dot(cell, vec2(127.1, 311.7)) + 19.19) * 43758.5453);
}

float terrainDetailNoise(vec2 position)
{
    vec2 cell = floor(position);
    vec2 fraction = fract(position);
    fraction = fraction * fraction * (3.0 - 2.0 * fraction);
    float lower = mix(
        terrainDetailHash(cell),
        terrainDetailHash(cell + vec2(1.0, 0.0)),
        fraction.x);
    float upper = mix(
        terrainDetailHash(cell + vec2(0.0, 1.0)),
        terrainDetailHash(cell + vec2(1.0, 1.0)),
        fraction.x);
    return mix(lower, upper, fraction.y);
}

float terrainLayerDetail(vec2 worldPosition, float layerIndex)
{
    vec2 offset = vec2(layerIndex * 17.0 + 3.0, layerIndex * 11.0 + 5.0);
    float fine = terrainDetailNoise(worldPosition * 0.34 + offset);
    float medium = terrainDetailNoise(worldPosition * 0.12 + offset * 0.47);
    return (fine - 0.5) * 0.78 + (medium - 0.5) * 0.34;
}

vec2 terrainLayerDetailSlope(vec2 worldPosition, float layerIndex)
{
    const float sampleDistance = 0.28;
    float xForward = terrainLayerDetail(worldPosition + vec2(sampleDistance, 0.0), layerIndex);
    float xBackward = terrainLayerDetail(worldPosition - vec2(sampleDistance, 0.0), layerIndex);
    float zForward = terrainLayerDetail(worldPosition + vec2(0.0, sampleDistance), layerIndex);
    float zBackward = terrainLayerDetail(worldPosition - vec2(0.0, sampleDistance), layerIndex);
    return vec2(xForward - xBackward, zForward - zBackward) /
        (2.0 * sampleDistance);
}

vec3 safeNormalize(vec3 value, vec3 fallback)
{
    float lengthSquared = dot(value, value);
    return lengthSquared > 0.000001 ? value * inversesqrt(lengthSquared) : fallback;
}

/* A bounded view-aware three-lobe diffusion-profile approximation for direct
 * light. The lobes widen with authored thickness, the through-light lobe
 * follows the view direction, and the geometric-normal curvature term keeps
 * the response concentrated around thin transitions instead of washing flat
 * surfaces with a uniform tint. It is intentionally local to the shaded
 * point: it does not claim true screen-space or multi-scatter transport. */
float subsurfaceDirectProfile(
    vec3 normal,
    vec3 lightDirection,
    vec3 viewDirection,
    float thicknessValue,
    float curvatureValue)
{
    float normalLight = dot(normal, lightDirection);
    float backLight = saturate(-normalLight);
    float broadWidth = mix(0.20, 0.62, thicknessValue);
    float broadLobe = saturate((normalLight + broadWidth) / (1.0 + broadWidth));
    float wideLobe = pow(backLight, mix(5.0, 1.80, thicknessValue));
    float middleLobe = pow(backLight, mix(11.0, 3.50, thicknessValue));
    float narrowLobe = pow(backLight, mix(22.0, 7.0, thicknessValue));
    float throughLight = saturate(dot(-lightDirection, viewDirection));
    float grazingView = 1.0 - saturate(dot(normal, viewDirection));
    float throughLobe = pow(
        throughLight,
        mix(5.0, 1.75, thicknessValue)) *
        mix(0.08, 0.24, thicknessValue) *
        mix(0.35, 1.0, grazingView);
    float edgeLobe = pow(
        grazingView,
        mix(1.60, 0.70, thicknessValue)) *
        mix(0.02, 0.08, curvatureValue);
    return saturate(
        broadLobe * 0.22 +
        wideLobe * 0.42 +
        middleLobe * 0.20 +
        narrowLobe * 0.07 +
        throughLobe +
        edgeLobe);
}

vec3 parallaxCorrectReflectionDirection(vec3 direction)
{
    if (!useReflectionProbe || !useReflectionProbeBoxProjection)
    {
        return direction;
    }
    vec3 boxMin = reflectionProbePosition - reflectionProbeExtents;
    vec3 boxMax = reflectionProbePosition + reflectionProbeExtents;
    vec3 safeDirection = safeNormalize(direction, vec3(0.0, 0.0, 1.0));
    vec3 firstIntersection = (boxMax - fragWorldPosition) / safeDirection;
    vec3 secondIntersection = (boxMin - fragWorldPosition) / safeDirection;
    vec3 furthestIntersection = max(firstIntersection, secondIntersection);
    float distanceToBox = min(min(furthestIntersection.x, furthestIntersection.y), furthestIntersection.z);
    if (!(distanceToBox > 0.0) || distanceToBox > 65536.0)
    {
        return direction;
    }
    return safeNormalize(
        fragWorldPosition + safeDirection * distanceToBox - reflectionProbePosition,
        direction);
}

vec3 parallaxCorrectSecondaryReflectionDirection(vec3 direction)
{
    if (!useReflectionProbeMapSecondary || !useReflectionProbeBoxProjectionSecondary)
    {
        return direction;
    }
    vec3 boxMin = reflectionProbePositionSecondary - reflectionProbeExtentsSecondary;
    vec3 boxMax = reflectionProbePositionSecondary + reflectionProbeExtentsSecondary;
    vec3 safeDirection = safeNormalize(direction, vec3(0.0, 0.0, 1.0));
    vec3 firstIntersection = (boxMax - fragWorldPosition) / safeDirection;
    vec3 secondIntersection = (boxMin - fragWorldPosition) / safeDirection;
    vec3 furthestIntersection = max(firstIntersection, secondIntersection);
    float distanceToBox = min(min(furthestIntersection.x, furthestIntersection.y), furthestIntersection.z);
    if (!(distanceToBox > 0.0) || distanceToBox > 65536.0)
    {
        return direction;
    }
    return safeNormalize(
        fragWorldPosition + safeDirection * distanceToBox - reflectionProbePositionSecondary,
        direction);
}

vec3 fresnelSchlick(float cosTheta, vec3 f0)
{
    return f0 + (1.0 - f0) * pow(1.0 - saturate(cosTheta), 5.0);
}

float distributionGGX(float nDotH, float alpha)
{
    float a2 = alpha * alpha;
    float denominator = nDotH * nDotH * (a2 - 1.0) + 1.0;
    denominator = max(PI * denominator * denominator, 0.0001);
    return a2 / denominator;
}

float visibilitySmithGGXCorrelated(float nDotV, float nDotL, float alpha)
{
    float a2 = alpha * alpha;
    float gv = nDotL * sqrt(max(nDotV * nDotV * (1.0 - a2) + a2, 0.0));
    float gl = nDotV * sqrt(max(nDotL * nDotL * (1.0 - a2) + a2, 0.0));
    return 0.5 / max(gv + gl, 0.0001);
}

float nearCascadeShadowFactor(vec3 normal, vec3 lightDir)
{
    if (!useShadowMap)
    {
        return 1.0;
    }

    float lightSpaceW = fragLightSpacePosition.w;
    if (abs(lightSpaceW) <= 0.0001)
    {
        return 1.0;
    }

    vec3 shadowCoordinate = fragLightSpacePosition.xyz / lightSpaceW;
    shadowCoordinate = shadowCoordinate * 0.5 + 0.5;
    if (shadowCoordinate.x < 0.0 || shadowCoordinate.x > 1.0 ||
        shadowCoordinate.y < 0.0 || shadowCoordinate.y > 1.0 ||
        shadowCoordinate.z < 0.0 || shadowCoordinate.z > 1.0)
    {
        return 1.0;
    }

    float nDotL = saturate(dot(normal, lightDir));
    float slopeBias = max(0.0025 * (1.0 - nDotL), 0.0010);
    float currentDepth = shadowCoordinate.z - slopeBias;
    vec2 texelSize = 1.0 / vec2(textureSize(shadowMap, 0));
    float centerDepth = texture(shadowMap, shadowCoordinate.xy).r;
    float centerVisible = centerDepth >= currentDepth ? 1.0 : 0.0;
    float visible = 0.0;
    if (centerVisible < 0.5)
    {
        /* A bounded wider kernel only near a blocker tightens contact edges
         * without paying the wider sample cost across the whole surface. */
        for (int x = -2; x <= 2; ++x)
        {
            for (int y = -2; y <= 2; ++y)
            {
                float sampleDepth = texture(shadowMap, shadowCoordinate.xy + vec2(x, y) * texelSize).r;
                visible += sampleDepth >= currentDepth ? 1.0 : 0.0;
            }
        }
        /* Do not force a minimum light leak in a confirmed blocker. The
         * kernel already softens the edge; a visibility ceiling made fully
         * occluded receivers read as permanently lit, especially on the
         * showcase ground and launch pad. */
        return visible / 25.0;
    }
    for (int x = -1; x <= 1; ++x)
    {
        for (int y = -1; y <= 1; ++y)
        {
            float sampleDepth = texture(shadowMap, shadowCoordinate.xy + vec2(x, y) * texelSize).r;
            visible += sampleDepth >= currentDepth ? 1.0 : 0.0;
        }
    }
    return visible / 9.0;
}

float farCascadeShadowFactor(vec3 normal, vec3 lightDir)
{
    if (!useCascadeShadowMap)
    {
        return 1.0;
    }
    float lightSpaceW = fragCascadeShadowPosition.w;
    if (abs(lightSpaceW) <= 0.0001)
    {
        return 1.0;
    }
    vec3 shadowCoordinate = fragCascadeShadowPosition.xyz / lightSpaceW;
    shadowCoordinate = shadowCoordinate * 0.5 + 0.5;
    if (shadowCoordinate.x < 0.0 || shadowCoordinate.x > 1.0 ||
        shadowCoordinate.y < 0.0 || shadowCoordinate.y > 1.0 ||
        shadowCoordinate.z < 0.0 || shadowCoordinate.z > 1.0)
    {
        return 1.0;
    }
    float nDotL = saturate(dot(normal, lightDir));
    float currentDepth = shadowCoordinate.z - max(0.0030 * (1.0 - nDotL), 0.0012);
    vec2 texelSize = 1.0 / vec2(textureSize(cascadeShadowMap, 0));
    float visible = 0.0;
    for (int x = -1; x <= 1; ++x)
    {
        for (int y = -1; y <= 1; ++y)
        {
            float sampleDepth = texture(cascadeShadowMap, shadowCoordinate.xy + vec2(x, y) * texelSize).r;
            visible += sampleDepth >= currentDepth ? 1.0 : 0.0;
        }
    }
    return visible / 9.0;
}

float shadowFactor(vec3 normal, vec3 lightDir)
{
    /* Cascade boundaries are defined along the camera view direction. Using
     * radial world distance makes the transition move for wide/side views. */
    float cameraDepth = max(fragViewDepth, 0.0);
    float blendDistance = max(cascadeBlendDistance, 0.0);
    float blendStart = max(0.0, cascadeSplitDistance - blendDistance);
    if (useCascadeShadowMap && cameraDepth > blendStart)
    {
        float nearVisibility = nearCascadeShadowFactor(normal, lightDir);
        float farVisibility = farCascadeShadowFactor(normal, lightDir);
        float blend = smoothstep(blendStart, cascadeSplitDistance + blendDistance, cameraDepth);
        return mix(nearVisibility, farVisibility, blend);
    }
    return nearCascadeShadowFactor(normal, lightDir);
}

// A cubemap stores radial distance, so offset taps must compare against
// the radial distance of the same geometric receiver plane. Interpolated
// shading normals and normal maps cannot define this plane.
vec3 pointReceiverPlaneNormal()
{
    vec3 dx = dFdx(fragWorldPosition);
    vec3 dy = dFdy(fragWorldPosition);
    if (any(isnan(dx)) || any(isinf(dx)) || any(isnan(dy)) || any(isinf(dy)))
    {
        return vec3(0.0);
    }
    float sx = max(max(abs(dx.x), abs(dx.y)), abs(dx.z));
    float sy = max(max(abs(dy.x), abs(dy.y)), abs(dy.z));
    if (!(sx > 0.0 && sy > 0.0))
    {
        return vec3(0.0);
    }
    vec3 plane = cross(dx / sx, dy / sy);
    float lengthSquared = dot(plane, plane);
    // Reject nearly collinear derivative directions at the precision of
    // the normalized single-precision cross product.
    if (!(lengthSquared > 1.1920929e-7))
    {
        return vec3(0.0);
    }
    return plane * inversesqrt(lengthSquared);
}

/* OpenGL cube-face coordinates use the same directions and up vectors as
 * the actual point shadow pass. Keep depths NEAREST and interpolate only
 * comparison results, preserving the blocked/lit regions and receiver-plane
 * correction. Do not average incompatible radial depths across an edge. */
vec2 pointShadowCubeCoordinates(vec3 direction, out int face)
{
    vec3 a = abs(direction);
    float major;
    vec2 coordinate;
    if (a.x >= a.y && a.x >= a.z)
    {
        major = a.x;
        if (direction.x >= 0.0) { face = 0; coordinate = vec2(-direction.z, -direction.y); }
        else { face = 1; coordinate = vec2(direction.z, -direction.y); }
    }
    else if (a.y >= a.z)
    {
        major = a.y;
        if (direction.y >= 0.0) { face = 2; coordinate = vec2(direction.x, direction.z); }
        else { face = 3; coordinate = vec2(direction.x, -direction.z); }
    }
    else
    {
        major = a.z;
        if (direction.z >= 0.0) { face = 4; coordinate = vec2(direction.x, -direction.y); }
        else { face = 5; coordinate = vec2(-direction.x, -direction.y); }
    }
    return coordinate / major;
}

vec3 pointShadowCubeDirection(int face, vec2 coordinate)
{
    float s = coordinate.x;
    float t = coordinate.y;
    if (face == 0) return normalize(vec3(1.0, -t, -s));
    if (face == 1) return normalize(vec3(-1.0, -t, s));
    if (face == 2) return normalize(vec3(s, 1.0, t));
    if (face == 3) return normalize(vec3(s, -1.0, -t));
    if (face == 4) return normalize(vec3(s, -t, 1.0));
    return normalize(vec3(-s, -t, -1.0));
}

vec3 pointShadowCubeTexelDirection(int face, vec2 texel, float resolution)
{
    vec2 coordinate = 2.0 * ((texel + vec2(0.5)) / resolution) - vec2(1.0);
    vec3 direction = pointShadowCubeDirection(face, coordinate);
    if (texel.x >= 0.0 && texel.y >= 0.0 && texel.x < resolution && texel.y < resolution)
        return direction;
    // A bilinear footprint may straddle the next cube face. Reproject
    // to its actual sampled texel centre before the radial comparison,
    // rather than clamping the footprint to the original face edge.
    int adjacentFace;
    vec2 adjacent = pointShadowCubeCoordinates(direction, adjacentFace);
    vec2 adjacentTexel = clamp(floor((adjacent * 0.5 + 0.5) * resolution),
        vec2(0.0), vec2(resolution - 1.0));
    return pointShadowCubeDirection(adjacentFace,
        2.0 * ((adjacentTexel + vec2(0.5)) / resolution) - vec2(1.0));
}

float pointShadowReceiverCompare(vec3 centerDirection, vec3 tapDirection,
    float centerCosine, vec3 receiverPlane, float distanceToLight, float currentDepth)
{
    float tapDepth = currentDepth;
    // Preserve the original guarded tangent-plane radial correction.
    // The tap is now the actual texel-centre direction, including the
    // neighbour on an adjacent face, not an interpolated stored depth.
    float footprint = length(tapDirection - centerDirection);
    if (footprint > 0.0 && centerCosine * centerCosine >= footprint)
    {
        float tapCosine = dot(receiverPlane, tapDirection);
        if (tapCosine * tapCosine >= footprint && centerCosine * tapCosine > 0.0)
        {
            float receiverDistance = distanceToLight * centerCosine / tapCosine;
            if (receiverDistance > 0.0 && receiverDistance <= pointShadowFarPlane)
                tapDepth += (receiverDistance - distanceToLight) /
                    max(pointShadowFarPlane, 0.0001);
        }
    }
    return texture(pointShadowMap, tapDirection).r >= tapDepth ? 1.0 : 0.0;
}

float pointShadowBilinearCompare(vec3 centerDirection, vec3 filterDirection,
    float centerCosine, vec3 receiverPlane, float distanceToLight, float currentDepth)
{
    int face;
    vec2 coordinate = pointShadowCubeCoordinates(filterDirection, face);
    float resolution = float(textureSize(pointShadowMap, 0).x);
    vec2 texel = (coordinate * 0.5 + 0.5) * resolution - vec2(0.5);
    vec2 baseTexel = floor(texel);
    vec2 phase = fract(texel);
    float visibility = 0.0;
    for (int x = 0; x < 2; ++x)
    {
        for (int y = 0; y < 2; ++y)
        {
            float weight = (x == 0 ? 1.0 - phase.x : phase.x) *
                (y == 0 ? 1.0 - phase.y : phase.y);
            if (weight > 0.0)
            {
                vec3 tap = pointShadowCubeTexelDirection(face,
                    baseTexel + vec2(x, y), resolution);
                visibility += weight * pointShadowReceiverCompare(centerDirection,
                    tap, centerCosine, receiverPlane, distanceToLight, currentDepth);
            }
        }
    }
    return visibility;
}

float pointShadowFactor(vec3 normal, vec3 lightDir, vec3 receiverPlane)
{
    if (!usePointShadowMap)
        return 1.0;
    vec3 direction = fragWorldPosition - pointShadowLightPosition;
    float distanceToLight = length(direction);
    if (distanceToLight <= 0.0001 || distanceToLight > pointShadowFarPlane)
        return 1.0;
    float currentDepth = distanceToLight / max(pointShadowFarPlane, 0.0001) -
        max(0.002 * (1.0 - saturate(dot(normal, lightDir))), 0.0005);
    vec3 sampleDirection = direction / distanceToLight;
    vec3 offsets[4] = vec3[4](vec3(0.0), vec3(0.02, 0.0, 0.0), vec3(0.0, 0.02, 0.0), vec3(0.0, 0.0, 0.02));
    float centerCosine = dot(receiverPlane, sampleDirection);
    float visible = 0.0;
    for (int i = 0; i < 4; ++i)
    {
        vec3 tapDirection = normalize(sampleDirection + offsets[i]);
        visible += pointShadowBilinearCompare(sampleDirection, tapDirection,
            centerCosine, receiverPlane, distanceToLight, currentDepth);
    }
    return visible / 4.0;
}

float localShadowFactor(vec3 normal, vec3 lightDir)
{
    if (!useLocalShadowMap)
    {
        return 1.0;
    }
    float lightSpaceW = fragLocalShadowPosition.w;
    if (abs(lightSpaceW) <= 0.0001)
    {
        return 1.0;
    }
    vec3 shadowCoordinate = fragLocalShadowPosition.xyz / lightSpaceW;
    shadowCoordinate = shadowCoordinate * 0.5 + 0.5;
    if (shadowCoordinate.x < 0.0 || shadowCoordinate.x > 1.0 ||
        shadowCoordinate.y < 0.0 || shadowCoordinate.y > 1.0 ||
        shadowCoordinate.z < 0.0 || shadowCoordinate.z > 1.0)
    {
        return 1.0;
    }
    float nDotL = saturate(dot(normal, lightDir));
    float currentDepth = shadowCoordinate.z - max(0.0015 * (1.0 - nDotL), 0.0005);
    // Interpolate comparison results, never depths: averaging depths
    // before comparison can leak light across a real occluder. This is the
    // continuous bilinear extension of the previous 3x3 nearest PCF.
    // At texel centres its weights are exactly the original nine taps.
    vec2 dimensions = vec2(textureSize(localShadowMap, 0));
    vec2 texel = shadowCoordinate.xy * dimensions - vec2(0.5);
    vec2 baseTexel = floor(texel);
    vec2 phase = fract(texel);
    vec4 weightX = vec4(1.0 - phase.x, 1.0, 1.0, phase.x);
    vec4 weightY = vec4(1.0 - phase.y, 1.0, 1.0, phase.y);
    float visible = 0.0;
    for (int x = 0; x < 4; ++x)
    {
        for (int y = 0; y < 4; ++y)
        {
            // NEAREST samples at exact texel centres retain the shadow
            // texture's existing lit-border behavior outside its extent.
            vec2 sampleUV = (baseTexel + vec2(x, y) - vec2(0.5)) / dimensions;
            float sampleDepth = texture(localShadowMap, sampleUV).r;
            visible += weightX[x] * weightY[y] * (sampleDepth >= currentDepth ? 1.0 : 0.0);
        }
    }
    return saturate(visible / 9.0);
}

vec3 evaluateSkyAtmosphere(vec3 direction, vec3 gradient, vec3 sunVector,
    vec4 parameters, vec4 optics, vec3 groundAlbedo, float horizonIntensity)
{
    float up = clamp(direction.y, -1.0, 1.0);
    float viewElevation = max(up, 0.0);
    float solarDay = smoothstep(-0.16, 0.10, sunVector.y);
    float cosine = clamp(dot(direction, sunVector), -1.0, 1.0);
    // Spherical shell path length divided by the zenith shell thickness.
    // Rationalized form avoids catastrophic cancellation near the zenith.
    float shellRatio = clamp(optics.z / max(optics.w, 0.000001), 0.000001, 10000.0);
    float opticalMass = clamp((2.0 + shellRatio) /
        (sqrt(viewElevation * viewElevation + shellRatio * (2.0 + shellRatio)) + viewElevation), 1.0, 16.0);
    float density = clamp(parameters.z, 0.0, 8.0);
    float rayleighDepth = parameters.x * density * opticalMass;
    float mieDepth = parameters.y * density * (0.65 + 0.35 * parameters.w) * opticalMass;
    // Competing extinction mechanisms share one interaction probability.
    // The thin-path expansion avoids subtracting nearly equal floats.
    float depthSum = rayleighDepth + mieDepth;
    float opticalDepth = clamp(depthSum, 0.0, 32.0);
    float interaction = opticalDepth < 0.001 ?
        opticalDepth * (1.0 - 0.5 * opticalDepth) : 1.0 - exp(-opticalDepth);
    float rayleighWeight = depthSum > 0.0 ? rayleighDepth / depthSum : 0.0;
    float rayleigh = interaction * rayleighWeight;
    float mie = interaction * (1.0 - rayleighWeight);
    float rayleighPhase = 0.75 * (1.0 + cosine * cosine);
    float g = clamp(optics.x, -0.99, 0.99);
    float miePhase = clamp((1.0 - g * g) /
        pow(max(1.0 + g * g - 2.0 * g * cosine, 0.001), 1.5), 0.0, 8.0);
    float horizon = exp(-abs(up) * 5.0) * clamp(horizonIntensity, 0.0, 16.0);
    vec3 ozone = exp(-clamp(optics.y * density * opticalMass * 0.05, 0.0, 8.0) *
        vec3(0.35, 0.65, 0.10));
    vec3 rayleighColor = vec3(0.24, 0.43, 0.95) * rayleigh * rayleighPhase;
    vec3 mieColor = mix(vec3(1.0, 0.58, 0.30), vec3(1.0, 0.91, 0.78),
        smoothstep(0.0, 0.45, sunVector.y)) * mie * miePhase * (0.04 + 0.12 * horizon);
    float ambientDay = mix(0.18, 1.0, solarDay);
    // Approximate higher scattering orders with a bounded isotropic closure.
    // The interaction probability is zero in vacuum. Escape/absorption
    // weights attenuate subsequent orders instead of summing unbounded energy.
    vec3 meanScatter = mix(vec3(0.82, 0.70, 0.58), vec3(0.24, 0.43, 0.95), rayleighWeight);
    float retention = 0.35 * interaction;
    vec3 higherOrders = meanScatter * interaction * retention * (1.0 + retention);
    vec3 sky = gradient * ambientDay + (rayleighColor + mieColor + higherOrders) * ozone * solarDay;
    return max(mix(sky, groundAlbedo * ambientDay, max(-up, 0.0) * 0.65), vec3(0.0));
}

// Shared bounded cloud field; periodic in 256 lattice cells.
float cloudHash(ivec3 cell)
{
    uvec3 p = uvec3(cell & ivec3(255));
    uint h = (p.x * 1597334677u) ^ (p.y * 3812015801u) ^ (p.z * 2798796415u);
    h ^= h >> 16u;
    h *= 2246822519u;
    h ^= h >> 13u;
    return float(h & 65535u) / 65535.0;
}
float cloudNoise(vec3 p)
{
    ivec3 i = ivec3(floor(p));
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = mix(cloudHash(i), cloudHash(i + ivec3(1,0,0)), f.x);
    float b = mix(cloudHash(i + ivec3(0,1,0)), cloudHash(i + ivec3(1,1,0)), f.x);
    float c = mix(cloudHash(i + ivec3(0,0,1)), cloudHash(i + ivec3(1,0,1)), f.x);
    float e = mix(cloudHash(i + ivec3(0,1,1)), cloudHash(i + ivec3(1,1,1)), f.x);
    return mix(mix(a,b,f.y), mix(c,e,f.y), f.z);
}
float cloudDensityAt(vec3 p, vec4 shape, vec4 motion)
{
    float h = (p.y - shape.z) / max(shape.w, 1.0);
    if (h <= 0.0 || h >= 1.0) return 0.0;
    float scale = max(motion.x, 1.0);
    vec2 q = mod(p.xz, scale * 256.0) / scale - motion.yz;
    vec3 v = vec3(q.x, h * 2.0, q.y);
    float coarse = 0.7 * cloudNoise(v);
    // Conservative upper bound: avoid detail noise only for guaranteed empty space.
    if (coarse + 0.3 < 1.0 - shape.x - 0.000001) return 0.0;
    float n = coarse + 0.3 * cloudNoise(v * 4.0);
    float envelope = smoothstep(0.0, 0.15, h) * (1.0 - smoothstep(0.7, 1.0, h));
    return smoothstep(1.0 - shape.x, 1.2 - shape.x, n) * envelope * shape.y;
}
// Local-tangent spherical cloud shell, metres. dirY is the ray's unit vertical component.
// Two intervals are sufficient after subtracting the inner sphere and clipping at the opaque ground.
bool cloudSphereRoots(float radius, float height, float altitude, float dirY, out vec2 span)
{
    span = vec2(0.0);
    float r = radius + altitude;
    float b = r * dirY;
    float c = (altitude - height) * (2.0 * radius + altitude + height);
    float discriminant = b * b - c;
    if (discriminant < 0.0) return false;
    float root = sqrt(discriminant);
    float q = -b - (b < 0.0 ? -root : root);
    if (q == 0.0) return true;
    float second = c / q;
    span = vec2(min(q, second), max(q, second));
    return true;
}
int cloudShellIntervals(float radius, float base, float top, float altitude, float dirY, out vec4 intervals)
{
    intervals = vec4(0.0);
    vec4 values = vec4(radius, base, top, altitude);
    if (any(isnan(values)) || any(isinf(values)) || isnan(dirY) || isinf(dirY) ||
        !(radius > 0.0 && altitude >= 0.0 && base >= 0.0 && top > base && abs(dirY) <= 1.0)) return 0;
    if (altitude == 0.0 && dirY < 0.0) return 0;
    vec2 outer;
    if (!cloudSphereRoots(radius, top, altitude, dirY, outer)) return 0;
    outer.x = max(outer.x, 0.0);
    vec2 ground;
    if (cloudSphereRoots(radius, 0.0, altitude, dirY, ground) && ground.x > 0.0)
        outer.y = min(outer.y, ground.x);
    if (outer.y <= outer.x) return 0;
    vec2 inner;
    if (!cloudSphereRoots(radius, base, altitude, dirY, inner) || inner.y <= outer.x || inner.x >= outer.y)
    {
        intervals.xy = outer;
        return 1;
    }
    int count = 0;
    if (inner.x > outer.x)
    {
        intervals.xy = vec2(outer.x, min(inner.x, outer.y));
        count = 1;
    }
    if (inner.y < outer.y)
    {
        vec2 second = vec2(max(inner.y, outer.x), outer.y);
        if (count == 0) intervals.xy = second;
        else intervals.zw = second;
        count += 1;
    }
    return count;
}
float cloudShellAltitude(float radius, float altitude, float dirY, float distance)
{
    float r = radius + altitude;
    float change = distance * (2.0 * r * dirY + distance);
    return altitude + change / (sqrt(max(r * r + change, 0.0)) + r);
}
// Spherical shell in a local world tangent frame with the planet center at
// (0,-radius,0). Keep the small altitude separate from the planetary radius.
bool cloudShellLocalRay(float radius, vec3 origin, vec3 direction, out vec2 altitudeAndCosine)
{
    altitudeAndCosine = vec2(0.0);
    if (isnan(radius) || isinf(radius) || radius <= 0.0 ||
        any(isnan(origin)) || any(isinf(origin)) ||
        any(isnan(direction)) || any(isinf(direction))) return false;
    float vertical = radius + origin.y;
    if (vertical <= 0.0) return false;
    vec3 radial = vec3(origin.x, vertical, origin.z);
    float r = length(radial);
    float denominator = r + vertical;
    if (isnan(r) || isinf(r) || denominator <= 0.0) return false;
    float altitude = origin.y + dot(origin.xz, origin.xz) / denominator;
    float directionLength = length(direction);
    if (isnan(altitude) || isinf(altitude) || altitude < 0.0 ||
        isnan(directionLength) || isinf(directionLength) || directionLength <= 0.0) return false;
    float cosine = clamp(dot(radial / r, direction / directionLength), -1.0, 1.0);
    altitudeAndCosine = vec2(altitude, cosine);
    return true;
}
// Allocate the existing sampling budget between disjoint visible intervals.
// A nonempty near or far interval always gets at least one sample.
ivec2 cloudShellSampleCounts(vec4 intervals, int count, int budget)
{
    if (count <= 0 || budget <= 0) return ivec2(0);
    if (count == 1) return ivec2(budget, 0);
    float nearLength = intervals.y - intervals.x;
    float farLength = intervals.w - intervals.z;
    if (budget < 2 || nearLength <= 0.0 || farLength <= 0.0) return ivec2(0);
    int nearCount = clamp(int(floor(float(budget) * nearLength / (nearLength + farLength) + 0.5)),
        1, budget - 1);
    return ivec2(nearCount, budget - nearCount);
}

vec2 cloudShellSample(vec4 intervals, ivec2 counts, int ordinal)
{
    if (ordinal < counts.x)
    {
        float stepLength = (intervals.y - intervals.x) / float(counts.x);
        return vec2(intervals.x + (float(ordinal) + 0.5) * stepLength, stepLength);
    }
    float stepLength = (intervals.w - intervals.z) / float(counts.y);
    return vec2(intervals.z + (float(ordinal - counts.x) + 0.5) * stepLength, stepLength);
}

// Candidate opt-in curved geometry path. Legacy planar sky and lighting are unchanged when disabled.
bool cloudShellGroundBlocked(float radius, vec2 localRay)
{
    vec2 ground;
    return (localRay.x == 0.0 && localRay.y < 0.0) ||
        (cloudSphereRoots(radius, 0.0, localRay.x, localRay.y, ground) && ground.x > 0.0);
}
float cloudCurvedDensity(vec3 p, vec4 shape, vec4 motion, float radius)
{
    vec2 localRay;
    if (!cloudShellLocalRay(radius, p, vec3(0.0, 1.0, 0.0), localRay)) return 0.0;
    return cloudDensityAt(vec3(p.x, localRay.x, p.z), shape, motion);
}
float cloudTransmissionCurved(vec3 origin, vec3 ray, vec4 shape, vec4 motion)
{
    if (shape.x <= 0.0 || shape.y <= 0.0 || shape.w < 1.0) return 1.0;
    float radius = environmentAtmosphereOptics.w * 1000.0;
    vec2 localRay;
    if (!cloudShellLocalRay(radius, origin, ray, localRay)) return 0.0;
    if (cloudShellGroundBlocked(radius, localRay)) return 0.0;
    vec4 intervals;
    int count = cloudShellIntervals(radius, shape.z, shape.z + shape.w, localRay.x, localRay.y, intervals);
    ivec2 counts = cloudShellSampleCounts(intervals, count, 3);
    float tau = 0.0;
    for (int i = 0; i < 3; ++i)
    {
        if (i >= counts.x + counts.y) break;
        vec2 sampleInfo = cloudShellSample(intervals, counts, i);
        tau += cloudCurvedDensity(origin + ray * sampleInfo.x, shape, motion, radius) * sampleInfo.y;
    }
    return exp(-clamp(tau / max(shape.w, 1.0), 0.0, 16.0));
}
float cloudCurvedExtinction()
{
    vec4 p = environmentAtmosphere;
    return (p.x + p.y * (0.65 + 0.35 * p.w)) * p.z /
        max(environmentAtmosphereOptics.z * 1000.0, 1.0);
}
vec3 cloudCompositeCurved(vec3 sky, vec3 origin, vec3 ray, vec3 sun, vec3 solar,
    vec3 moon, vec3 lunar, vec4 shape, vec4 motion, int steps)
{
    if (shape.x <= 0.0 || shape.y <= 0.0 || shape.w < 1.0) return sky;
    float radius = environmentAtmosphereOptics.w * 1000.0;
    vec2 localRay;
    if (!cloudShellLocalRay(radius, origin, ray, localRay)) return sky;
    vec4 intervals;
    int count = cloudShellIntervals(radius, shape.z, shape.z + shape.w, localRay.x, localRay.y, intervals);
    ivec2 counts = cloudShellSampleCounts(intervals, count, steps);
    float trans = 1.0;
    vec3 light = vec3(0.0);
    vec3 ambient = vec3(0.045, 0.065, 0.10) *
        mix(0.15, 1.0, smoothstep(-0.15, 0.15, sun.y));
    float phase = 0.22 + 0.48 * pow(max(dot(ray, sun), 0.0), 8.0);
    vec3 solarSource = solar * phase * smoothstep(0.0, 0.08, sun.y);
    vec3 lunarSource = lunar * 0.18 * smoothstep(0.0, 0.08, moon.y);
    bool sunActive = any(greaterThan(solarSource, vec3(0.0)));
    bool moonActive = any(greaterThan(lunarSource, vec3(0.0)));
    for (int i = 0; i < 12; ++i)
    {
        if (i >= counts.x + counts.y || trans < 0.002) break;
        vec2 sampleInfo = cloudShellSample(intervals, counts, i);
        vec3 p = origin + ray * sampleInfo.x;
        float density = cloudCurvedDensity(p, shape, motion, radius);
        float a = 1.0 - exp(-clamp(density * sampleInfo.y / max(shape.w, 1.0), 0.0, 16.0));
        if (a > 0.0001)
        {
            vec3 source = ambient;
            if (sunActive) source += solarSource * cloudTransmissionCurved(p, sun, shape, motion);
            if (moonActive) source += lunarSource * cloudTransmissionCurved(p, moon, shape, motion);
            light += trans * a * source;
            trans *= 1.0 - a;
        }
    }
    // Match the original cloud branch's atmospheric attenuation intent.
    // The existing analytical extinction estimate is an approximation.
    float visibility = exp(-min(cloudCurvedExtinction() * intervals.x, 32.0));
    return max(mix(sky, sky * trans + light, visibility), vec3(0.0));
}

bool cloudInterval(vec3 origin, vec3 ray, vec4 shape, vec4 motion, out vec2 span)
{
    span = vec2(0.0);
    if (shape.x <= 0.0 || shape.y <= 0.0 || shape.w < 1.0) return false;
    float limit = max(motion.x, shape.w) * 8.0;
    if (abs(ray.y) < 0.0001)
    {
        if (origin.y <= shape.z || origin.y >= shape.z + shape.w) return false;
        span = vec2(0.0, limit);
        return true;
    }
    float a = (shape.z - origin.y) / ray.y;
    float b = (shape.z + shape.w - origin.y) / ray.y;
    span = vec2(max(min(a,b), 0.0), max(a,b));
    return span.y > span.x;
}
float cloudTransmission(vec3 origin, vec3 ray, vec4 shape, vec4 motion)
{
    if (environmentCurvedClouds) return cloudTransmissionCurved(origin, ray, shape, motion);
    vec2 span;
    if (ray.y <= 0.0 || !cloudInterval(origin, ray, shape, motion, span)) return 1.0;
    float ds = (span.y - span.x) / 3.0;
    float tau = 0.0;
    for (int i = 0; i < 3; ++i)
        tau += cloudDensityAt(origin + ray * (span.x + (float(i) + 0.5) * ds), shape, motion);
    return exp(-clamp(tau * ds / max(shape.w, 1.0), 0.0, 16.0));
}
vec3 cloudComposite(vec3 sky, vec3 origin, vec3 ray, vec3 sun, vec3 solar,
    vec3 moon, vec3 lunar, vec4 shape, vec4 motion, int steps)
{
    if (environmentCurvedClouds)
        return cloudCompositeCurved(sky, origin, ray, sun, solar, moon, lunar, shape, motion, steps);
    vec2 span;
    if (!cloudInterval(origin, ray, shape, motion, span)) return sky;
    float ds = (span.y - span.x) / float(steps);
    float trans = 1.0;
    vec3 light = vec3(0.0);
    vec3 ambient = vec3(0.045, 0.065, 0.10) *
        mix(0.15, 1.0, smoothstep(-0.15, 0.15, sun.y));
    float phase = 0.22 + 0.48 * pow(max(dot(ray, sun), 0.0), 8.0);
    vec3 solarSource = solar * phase * smoothstep(0.0, 0.08, sun.y);
    vec3 lunarSource = lunar * 0.18 * smoothstep(0.0, 0.08, moon.y);
    bool sunActive = any(greaterThan(solarSource, vec3(0.0)));
    bool moonActive = any(greaterThan(lunarSource, vec3(0.0)));
    for (int i = 0; i < 12; ++i)
    {
        if (i >= steps || trans < 0.002) break;
        vec3 p = origin + ray * (span.x + (float(i) + 0.5) * ds);
        float density = cloudDensityAt(p, shape, motion);
        float a = 1.0 - exp(-clamp(density * ds / max(shape.w, 1.0), 0.0, 16.0));
        if (a > 0.0001)
        {
            vec3 source = ambient;
            if (sunActive) source += solarSource * cloudTransmission(p, sun, shape, motion);
            if (moonActive) source += lunarSource * cloudTransmission(p, moon, shape, motion);
            light += trans * a * source;
            trans *= 1.0 - a;
        }
    }
    return max(sky * trans + light, vec3(0.0));
}

float starHash(vec3 p){ return fract(sin(dot(p,vec3(127.1,311.7,74.7)))*43758.5453); }
float evaluateStarRadiance(vec3 direction, vec3 sunVector, bool enabled, float intensity, float rotation)
{
    if (!enabled || intensity <= 0.0) return 0.0;
    float up = clamp(direction.y, -1.0, 1.0);
    float night = 1.0 - smoothstep(-0.10, 0.10, sunVector.y);
    if (night <= 0.0 || up <= 0.0) return 0.0;
    float a = mod(rotation, 2.0 * PI);
    float c = cos(a), s = sin(a);
    vec3 starCell = vec3(c * direction.x + s * direction.z, direction.y,
        -s * direction.x + c * direction.z) * 96.0;
    float star = step(0.9975, starHash(floor(starCell)));
    return star * max(intensity, 0.0) * night * smoothstep(0.0, 0.08, up);
}

float evaluateMoonDisc(vec3 ray, vec3 moon, vec3 sun, float radius, float fraction)
{
    float chord = 2.0 * sin(max(radius, 0.0001) * 0.5);
    float disc = 1.0 - smoothstep(chord * 0.8, chord * 1.2, length(ray - moon));
    if (fraction >= 1.0 || disc <= 0.0) return disc;
    if (fraction <= 0.0) return 0.0;
    vec3 tangent = sun - moon * dot(sun, moon);
    if (dot(tangent, tangent) < 0.00000001)
    {
        vec3 axis = abs(moon.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
        tangent = axis - moon * dot(axis, moon);
    }
    tangent = normalize(tangent);
    vec3 offset = ray - moon;
    vec3 projected = offset - moon * dot(offset, moon);
    vec3 p = projected / sin(max(radius, 0.0001));
    float radial = dot(p, p);
    float depth = sqrt(max(0.0, 1.0 - radial));
    float cosine = 2.0 * fraction - 1.0;
    float sine = sqrt(max(0.0, 1.0 - cosine * cosine));
    float light = dot(p, tangent) * sine + depth * cosine;
    return disc * step(0.0000001, light);
}

vec3 sampleProceduralEnvironment(vec3 direction)
{
    float up = clamp(direction.y, -1.0, 1.0);
    float height = clamp(up * 0.5 + 0.5, 0.0, 1.0);
    float horizon = smoothstep(0.04, 0.48, height);
    vec3 lower = mix(environmentGroundColor, environmentHorizonColor, horizon);
    vec3 gradient = mix(lower, environmentZenithColor, smoothstep(0.48, 1.0, height));
    vec3 sunVector = length(environmentSunDirection) > 0.0001 ? normalize(-environmentSunDirection) : vec3(0.0, 1.0, 0.0);
    vec3 sky = evaluateSkyAtmosphere(direction, gradient, sunVector,
        environmentAtmosphere, environmentAtmosphereOptics, environmentGroundAlbedo, environmentHorizonIntensity);
    float sunFacing = max(dot(direction, sunVector), 0.0);
    float sunChord = 2.0 * sin(max(environmentSunAngularRadius, 0.0001) * 0.5);
    float sunDisc = 1.0 - smoothstep(sunChord * 0.8, sunChord * 1.2, length(direction - sunVector));
    float sunHalo = pow(sunFacing, 32.0) * 0.035;
    sky = max(sky + (sunDisc + sunHalo) * max(environmentSunIntensity, 0.0) *
        max(environmentSunColor, vec3(0.0)) * smoothstep(-0.02, 0.02, sunVector.y) *
        smoothstep(-0.01, 0.01, up), vec3(0.0));
    vec3 moonVector = safeNormalize(-environmentMoonDirection, vec3(0.0, 1.0, 0.0));
    float moonDisc = evaluateMoonDisc(direction, moonVector, sunVector,
        environmentMoonAngularRadius, environmentMoonLitFraction);
    float moonHalo = pow(max(dot(direction, moonVector), 0.0), 24.0) * 0.02;
    sky += (moonDisc * max(environmentMoonDiscIntensity, 0.0) +
        moonHalo * max(environmentMoonIntensity, 0.0)) *
        max(environmentMoonColor, vec3(0.0)) * smoothstep(-0.02, 0.02, moonVector.y);
    sky += vec3(evaluateStarRadiance(direction, sunVector, environmentStarsEnabled,
        environmentStarsIntensity, environmentStarsRotation));
    return cloudComposite(sky, vec3(0.0), direction, sunVector,
        environmentSunColor * environmentSunIntensity,
        safeNormalize(-environmentMoonDirection, vec3(0.0, 1.0, 0.0)),
        environmentMoonColor * environmentMoonIntensity,
        environmentCloudShape, environmentCloudMotion, 3);
}

vec3 sampleEnvironment(vec3 direction)
{
    if (environmentMode == 2)
    {
        return min(sampleProceduralEnvironment(direction) * max(environmentIntensity, 0.0), vec3(65504.0));
    }
    if (environmentMode == 1 && useEnvironmentTexture)
    {
        float longitude = atan(direction.z, direction.x) / (2.0 * PI) + 0.5 + environmentRotation / (2.0 * PI);
        float latitude = acos(clamp(direction.y, -1.0, 1.0)) / PI;
        return min(max(texture(environmentTexture, vec2(fract(longitude), latitude)).rgb, vec3(0.0)) * max(environmentIntensity, 0.0), vec3(65504.0));
    }
    float height = clamp(direction.y * 0.5 + 0.5, 0.0, 1.0);
    float horizon = smoothstep(0.04, 0.48, height);
    vec3 lower = mix(environmentGroundColor, environmentHorizonColor, horizon);
    vec3 color = mix(lower, environmentZenithColor, smoothstep(0.48, 1.0, height));
    return min(max(color, vec3(0.0)) * max(environmentIntensity, 0.0), vec3(65504.0));
}

vec3 sampleSimpleDiagnosticEnvironment(vec3 direction)
{
    float height = clamp(direction.y * 0.5 + 0.5, 0.0, 1.0);
    vec3 lower = vec3(0.06, 0.07, 0.09);
    vec3 upper = vec3(0.18, 0.23, 0.30);
    return mix(lower, upper, smoothstep(0.08, 0.92, height));
}

vec3 sampleSceneProbeDiffuse(vec3 direction)
{
    vec3 normal = safeNormalize(direction, vec3(0.0, 1.0, 0.0));
    vec3 tangent = safeNormalize(
        abs(normal.y) < 0.95 ? cross(normal, vec3(0.0, 1.0, 0.0)) :
            cross(normal, vec3(1.0, 0.0, 0.0)),
        vec3(1.0, 0.0, 0.0));
    vec3 bitangent = safeNormalize(cross(normal, tangent), vec3(0.0, 0.0, 1.0));
    vec3 diffuse = textureLod(reflectionProbeMap, normal, 0.0).rgb * 0.40;
    diffuse += textureLod(reflectionProbeMap, safeNormalize(normal + tangent, normal), 0.0).rgb * 0.15;
    diffuse += textureLod(reflectionProbeMap, safeNormalize(normal - tangent, normal), 0.0).rgb * 0.15;
    diffuse += textureLod(reflectionProbeMap, safeNormalize(normal + bitangent, normal), 0.0).rgb * 0.15;
    diffuse += textureLod(reflectionProbeMap, safeNormalize(normal - bitangent, normal), 0.0).rgb * 0.15;
    return min(max(diffuse, vec3(0.0)), vec3(8.0));
}

vec3 sampleSecondarySceneProbeDiffuse(vec3 direction)
{
    vec3 normal = safeNormalize(direction, vec3(0.0, 1.0, 0.0));
    vec3 tangent = safeNormalize(
        abs(normal.y) < 0.95 ? cross(normal, vec3(0.0, 1.0, 0.0)) :
            cross(normal, vec3(1.0, 0.0, 0.0)),
        vec3(1.0, 0.0, 0.0));
    vec3 bitangent = safeNormalize(cross(normal, tangent), vec3(0.0, 0.0, 1.0));
    vec3 diffuse = textureLod(reflectionProbeMapSecondary, normal, 0.0).rgb * 0.40;
    diffuse += textureLod(reflectionProbeMapSecondary, safeNormalize(normal + tangent, normal), 0.0).rgb * 0.15;
    diffuse += textureLod(reflectionProbeMapSecondary, safeNormalize(normal - tangent, normal), 0.0).rgb * 0.15;
    diffuse += textureLod(reflectionProbeMapSecondary, safeNormalize(normal + bitangent, normal), 0.0).rgb * 0.15;
    diffuse += textureLod(reflectionProbeMapSecondary, safeNormalize(normal - bitangent, normal), 0.0).rgb * 0.15;
    return min(max(diffuse, vec3(0.0)), vec3(8.0));
}

/* OpenGL 3.3 core permits sampler-array access only with a compile-time
 * constant index on the supported Mesa/llvmpipe path. Keep the terrain layer
 * selection dynamic while spelling out the four legal sampler accesses. */
vec4 sampleTerrainBaseColorTexture(int layerIndex, vec2 uv)
{
    if (layerIndex == 0)
    {
        return texture(terrainLayerBaseColorTextures[0], uv);
    }
    if (layerIndex == 1)
    {
        return texture(terrainLayerBaseColorTextures[1], uv);
    }
    if (layerIndex == 2)
    {
        return texture(terrainLayerBaseColorTextures[2], uv);
    }
    return texture(terrainLayerBaseColorTextures[3], uv);
}

vec3 sampleTerrainNormalTexture(int layerIndex, vec2 uv)
{
    if (layerIndex == 0)
    {
        return texture(terrainLayerNormalTextures[0], uv).xyz;
    }
    if (layerIndex == 1)
    {
        return texture(terrainLayerNormalTextures[1], uv).xyz;
    }
    if (layerIndex == 2)
    {
        return texture(terrainLayerNormalTextures[2], uv).xyz;
    }
    return texture(terrainLayerNormalTextures[3], uv).xyz;
}

vec4 sampleTerrainMetallicRoughnessTexture(int layerIndex, vec2 uv)
{
    if (layerIndex == 0)
    {
        return texture(terrainLayerMetallicRoughnessTextures[0], uv);
    }
    if (layerIndex == 1)
    {
        return texture(terrainLayerMetallicRoughnessTextures[1], uv);
    }
    if (layerIndex == 2)
    {
        return texture(terrainLayerMetallicRoughnessTextures[2], uv);
    }
    return texture(terrainLayerMetallicRoughnessTextures[3], uv);
}

void main()
{
    // Derivatives require uniform control flow, before alpha discard or
    // per-fragment branches. The point-shadow admission flag is a uniform.
    vec3 pointReceiverPlane = vec3(0.0);
    if (usePointShadowMap)
    {
        pointReceiverPlane = pointReceiverPlaneNormal();
    }
    vec4 surfaceColor = baseColor;
    if (useTerrainLayers)
    {
        vec4 terrainWeights = max(fragTerrainWeights, vec4(0.0));
        float terrainWeightSum = max(dot(terrainWeights, vec4(1.0)), 0.0001);
        terrainWeights /= terrainWeightSum;
        vec3 terrainAlbedo = vec3(0.0);
        for (int layerIndex = 0; layerIndex < 4; ++layerIndex)
        {
            vec4 layerColor = terrainLayerBaseColor[layerIndex];
            vec2 layerUv = fragWorldPosition.xz / max(terrainLayerParameters[layerIndex].z, 0.001);
            if (terrainLayerBaseColorAvailable[layerIndex] != 0)
            {
                layerColor *= sampleTerrainBaseColorTexture(layerIndex, layerUv);
            }
            float macro = terrainMacroVariation(fragWorldPosition.xz + vec2(float(layerIndex) * 19.0));
            float detail = terrainLayerDetail(fragWorldPosition.xz, float(layerIndex));
            layerColor.rgb *= clamp(0.90 + macro * 0.12 + detail * 0.18, 0.68, 1.14);
            terrainAlbedo += layerColor.rgb * terrainWeights[layerIndex];
        }
        surfaceColor = vec4(terrainAlbedo * max(baseColor.rgb, vec3(0.0)), baseColor.a);
    }
    else if (useTexture)
    {
        surfaceColor *= texture(baseColorTexture, materialUv(baseColorUvSet));
    }
    if (useVertexColor)
    {
        surfaceColor *= fragVertexColor;
    }
    if (alphaMode == 1 && surfaceColor.a < alphaCutoff)
    {
        discard;
    }

    vec3 geometricNormal = safeNormalize(fragNormal, vec3(0.0, 1.0, 0.0));
    if (doubleSided && !gl_FrontFacing)
    {
        geometricNormal = -geometricNormal;
    }
    vec3 normal = geometricNormal;
    if (useTerrainLayers)
    {
        vec4 terrainWeights = max(fragTerrainWeights, vec4(0.0));
        float terrainWeightSum = max(dot(terrainWeights, vec4(1.0)), 0.0001);
        terrainWeights /= terrainWeightSum;
        vec3 terrainTangentNormal = vec3(0.0, 0.0, 0.0);
        vec3 tangent = fragTangent - geometricNormal * dot(geometricNormal, fragTangent);
        tangent = safeNormalize(tangent, vec3(1.0, 0.0, 0.0));
        vec3 bitangent = safeNormalize(cross(geometricNormal, tangent), vec3(0.0, 0.0, 1.0)) * fragTangentHandedness;
        for (int layerIndex = 0; layerIndex < 4; ++layerIndex)
        {
            vec3 layerNormal = vec3(0.0, 0.0, 1.0);
            if (terrainLayerNormalAvailable[layerIndex] != 0)
            {
                vec2 layerUv = fragWorldPosition.xz / max(terrainLayerParameters[layerIndex].z, 0.001);
                layerNormal = sampleTerrainNormalTexture(layerIndex, layerUv) * 2.0 - 1.0;
                layerNormal.xy *= terrainLayerParameters[layerIndex].w;
                layerNormal.xy += terrainLayerDetailSlope(
                    fragWorldPosition.xz, float(layerIndex)) *
                    (0.16 + terrainLayerParameters[layerIndex].w * 0.10);
                layerNormal = safeNormalize(layerNormal, vec3(0.0, 0.0, 1.0));
            }
            terrainTangentNormal += layerNormal * terrainWeights[layerIndex];
        }
        normal = safeNormalize(
            mat3(tangent, bitangent, geometricNormal) * safeNormalize(terrainTangentNormal, vec3(0.0, 0.0, 1.0)),
            geometricNormal);
    }
    else if (useNormalTexture)
    {
        vec3 tangent = fragTangent - geometricNormal * dot(geometricNormal, fragTangent);
        tangent = safeNormalize(tangent, vec3(1.0, 0.0, 0.0));
        vec3 bitangent = safeNormalize(cross(geometricNormal, tangent), vec3(0.0, 0.0, 1.0)) * fragTangentHandedness;
        vec3 mappedNormal = texture(normalTexture, materialUv(normalUvSet)).xyz * 2.0 - 1.0;
        mappedNormal.xy *= normalScale;
        normal = safeNormalize(mat3(tangent, bitangent, geometricNormal) * safeNormalize(mappedNormal, vec3(0.0, 0.0, 1.0)), geometricNormal);
    }

    float surfaceMetallic = saturate(metallic);
    float surfaceRoughness = clamp(roughness, 0.045, 1.0);
    float surfaceTransmission = saturate(transmission);
    if (useTransmissionTexture)
    {
        surfaceTransmission *= clamp(texture(transmissionTexture, materialUv(transmissionUvSet)).r, 0.0, 1.0);
    }
    float surfaceSubsurface = saturate(subsurface);
    vec3 surfaceSubsurfaceColor = clamp(subsurfaceColor, vec3(0.0), vec3(1.0));
    float surfaceThickness = saturate(thickness);
    if (useThicknessTexture)
    {
        surfaceThickness *= clamp(texture(thicknessTexture, materialUv(thicknessUvSet)).r, 0.0, 1.0);
    }
    /* Derivatives of the geometric normal provide a bounded curvature proxy
     * that is stable across tangent-space detail textures and adds scatter at
     * real silhouette/crease transitions without inventing screen-space
     * transport. */
    float surfaceCurvature = saturate(length(fwidth(geometricNormal)) * 4.0);
    /* Reserve more diffuse energy as the authored thickness increases. The
     * response below remains a bounded raster approximation, not a profile or
     * thickness-texture diffusion model. */
    float diffuseEnergyWeight = 1.0 - surfaceSubsurface *
        mix(0.65, 0.78, surfaceThickness);
    float surfaceIor = clamp(ior, 1.01, 2.5);
    float safeAttenuationDistance = max(attenuationDistance, 0.0001);
    vec3 volumeTransmittance = pow(
        clamp(attenuationColor, vec3(0.0001), vec3(1.0)),
        vec3(surfaceThickness / safeAttenuationDistance));
    float surfaceClearcoat = saturate(clearcoat);
    float surfaceClearcoatRoughness = clamp(clearcoatRoughness, 0.045, 1.0);
    vec3 surfaceSheenColor = clamp(sheenColor, vec3(0.0), vec3(1.0));
    float surfaceSheenRoughness = clamp(sheenRoughness, 0.045, 1.0);
    if (useTerrainLayers)
    {
        vec4 terrainWeights = max(fragTerrainWeights, vec4(0.0));
        float terrainWeightSum = max(dot(terrainWeights, vec4(1.0)), 0.0001);
        terrainWeights /= terrainWeightSum;
        surfaceMetallic = 0.0;
        surfaceRoughness = 0.0;
        for (int layerIndex = 0; layerIndex < 4; ++layerIndex)
        {
            vec2 layerUv = fragWorldPosition.xz / max(terrainLayerParameters[layerIndex].z, 0.001);
            float layerMetallic = terrainLayerParameters[layerIndex].x;
            float layerRoughness = terrainLayerParameters[layerIndex].y;
            if (terrainLayerMetallicRoughnessAvailable[layerIndex] != 0)
            {
                vec4 layerMaterialData = sampleTerrainMetallicRoughnessTexture(layerIndex, layerUv);
                layerMetallic *= layerMaterialData.b;
                layerRoughness *= layerMaterialData.g;
            }
            float macro = terrainMacroVariation(fragWorldPosition.xz + vec2(float(layerIndex) * 19.0));
            float detail = terrainLayerDetail(fragWorldPosition.xz, float(layerIndex));
            layerRoughness *= clamp(0.94 + macro * 0.08 + detail * 0.10, 0.72, 1.10);
            surfaceMetallic += saturate(layerMetallic) * terrainWeights[layerIndex];
            surfaceRoughness += clamp(layerRoughness, 0.045, 1.0) * terrainWeights[layerIndex];
        }
        surfaceMetallic = saturate(surfaceMetallic);
        surfaceRoughness = clamp(surfaceRoughness, 0.045, 1.0);
    }
    else if (useMetallicRoughnessTexture)
    {
        vec4 materialData = texture(metallicRoughnessTexture, materialUv(metallicRoughnessUvSet));
        surfaceMetallic = saturate(surfaceMetallic * materialData.b);
        surfaceRoughness = clamp(surfaceRoughness * materialData.g, 0.045, 1.0);
    }

    float occlusion = 1.0;
    if (useOcclusionTexture)
    {
        occlusion = mix(1.0, texture(occlusionTexture, materialUv(occlusionUvSet)).r, saturate(occlusionStrength));
    }

    vec3 albedo = max(surfaceColor.rgb, vec3(0.0));
    vec3 viewDirection = safeNormalize(cameraPosition - fragWorldPosition, vec3(0.0, 0.0, 1.0));
    vec3 transmissionDirection = safeNormalize(
        refract(-viewDirection, normal, 1.0 / surfaceIor),
        -normal);
    vec3 lightDir = safeNormalize(-lightDirection, vec3(0.0, 1.0, 0.0));
    vec3 safeLightColor = clamp(lightColor, vec3(0.0), vec3(1.0));
    float safeLightIntensity = clamp(lightIntensity, 0.0, 10000.0);
    vec3 radiance = min(safeLightColor * safeLightIntensity, vec3(65504.0));
    if (useEnvironment && environmentMode == 2 && environmentCloudMotion.w > 0.0)
        radiance *= mix(1.0, cloudTransmission(fragWorldPosition, lightDir,
            environmentCloudShape, environmentCloudMotion), environmentCloudMotion.w);
    float dielectricF0 = pow((max(ior, 1.0) - 1.0) / (max(ior, 1.0) + 1.0), 2.0);
    vec3 f0 = mix(clamp(specularColor, vec3(0.0), vec3(1.0)) *
        dielectricF0 * saturate(specularFactor), albedo, surfaceMetallic);
    vec3 color = vec3(0.0);
#ifdef HENKA_PARTICLE_SCATTER_VARIANT
    /* Explicit material opt-in; ordinary lit or transparent vertex color
     * surfaces retain their existing shared shader path. Particle radiance
     * uses a normalized isotropic phase instead of the surface BRDF. */
    bool scatterMode = useParticleScattering && useLighting && useVertexColor && alphaMode == 2;
    vec3 scatterIncident = max(ambientColor,vec3(0.0));
    const float isotropicPhase = 1.0/(4.0*PI);
    if(scatterMode && useEnvironment)
    {
        if(environmentMode==0)
        {
            // Exact solid-angle mean of the native gradient smoothsteps.
            scatterIncident += max(environmentIntensity,0.0)*max(
                0.26*environmentGroundColor+0.48*environmentHorizonColor+0.26*environmentZenithColor,vec3(0.0));
        }
        else
        {
            // Same six-direction quadrature, evaluated through one
            // shared environment sampler without six inlined sky programs.
            vec3 summed = vec3(0.0);
            for(int i=0;i<particleEnvironmentSampleCount;++i)
            {
                vec3 sampleDirection=vec3(0.0);
                sampleDirection[i/2]=(i%2)==0?1.0:-1.0;
                summed+=sampleEnvironment(sampleDirection);
            }
            scatterIncident += summed/float(particleEnvironmentSampleCount);
        }
    }
#endif

    if (iblDiagnosticMode == IBL_DIAGNOSTIC_NORMAL_COLOR)
    {
        color = normal * 0.5 + 0.5;
    }
    else if (iblDiagnosticMode == IBL_DIAGNOSTIC_DIFFUSE_ONLY)
    {
        /* Display irradiance directly so the control remains informative for
         * the all-metal IBL ladder, whose physically diffuse response is zero. */
        color = min(texture(iblIrradianceMap, normal).rgb, vec3(65504.0));
    }
    else if (iblDiagnosticMode == IBL_DIAGNOSTIC_SPECULAR_ONLY ||
        iblDiagnosticMode == IBL_DIAGNOSTIC_SIMPLE_ENVIRONMENT ||
        iblDiagnosticMode == IBL_DIAGNOSTIC_EMPTY_ENVIRONMENT)
    {
        float diagnosticNDotV = saturate(dot(normal, viewDirection));
        vec3 diagnosticReflectionDirection = reflect(-viewDirection, normal);
        vec3 diagnosticEnvironment =
            (iblDiagnosticMode == IBL_DIAGNOSTIC_SIMPLE_ENVIRONMENT ||
             iblDiagnosticMode == IBL_DIAGNOSTIC_EMPTY_ENVIRONMENT)
            ? sampleSimpleDiagnosticEnvironment(diagnosticReflectionDirection)
            : textureLod(
                iblPrefilterMap,
                parallaxCorrectReflectionDirection(diagnosticReflectionDirection),
                iblDiagnosticPrefilterLod >= 0.0
                    ? clamp(iblDiagnosticPrefilterLod, 0.0, 1024.0)
                    : clamp(surfaceRoughness, 0.0, 1.0) *
                      clamp(iblPrefilterMaxLod, 0.0, 1024.0)).rgb;
        vec2 diagnosticBrdf = texture(
            iblBrdfLut,
            vec2(diagnosticNDotV, 1.0 - surfaceRoughness)).rg;
        color = diagnosticEnvironment *
            (f0 * diagnosticBrdf.x + diagnosticBrdf.y) *
            (0.35 + 0.65 * (1.0 - surfaceRoughness));
    }
    if (iblDiagnosticMode != 0)
    {
        outColor = vec4(min(max(color, vec3(0.0)), vec3(65504.0)), surfaceColor.a);
        outReactive = 0.0;
        outRoughness = clamp(surfaceRoughness, 0.045, 1.0);
        outMotion = vec2(0.0);
        return;
    }

    if (useLighting)
    {
        float nDotV = saturate(dot(normal, viewDirection));
        vec3 viewFresnel = fresnelSchlick(nDotV, f0);
        float nDotL = saturate(dot(normal, lightDir));
        vec3 halfVector = safeNormalize(viewDirection + lightDir, normal);
        float nDotH = saturate(dot(normal, halfVector));
        float vDotH = saturate(dot(viewDirection, halfVector));
        float alpha = surfaceRoughness;
        vec3 fresnel = fresnelSchlick(vDotH, f0);
        float distribution = distributionGGX(nDotH, alpha);
        float visibility = visibilitySmithGGXCorrelated(nDotV, nDotL, alpha);
        /* Bound the direct GGX response at raster resolution. A very narrow
         * lobe can otherwise turn one sampled light into a clipped patch,
         * even though the integrated BRDF remains energy conserving. */
        float microfacetResponse = min(distribution * visibility, 8.0);
        vec3 specular = microfacetResponse * fresnel;
        vec3 diffuse = (1.0 - surfaceTransmission) * (1.0 - fresnel) * (1.0 - surfaceMetallic) * albedo * diffuseEnergyWeight / PI;
        vec3 baseLayerTransmission = vec3(1.0);
        if (surfaceClearcoat > 0.0)
        {
            vec3 clearcoatViewFresnel = fresnelSchlick(nDotV, vec3(0.04));
            baseLayerTransmission *= 1.0 - clearcoatViewFresnel * surfaceClearcoat;
        }
        if (max(max(surfaceSheenColor.r, surfaceSheenColor.g), surfaceSheenColor.b) > 0.0)
        {
            vec3 sheenTransmission = vec3(1.0) -
                surfaceSheenColor * (1.0 - surfaceMetallic) * 0.35;
            baseLayerTransmission *= max(sheenTransmission, vec3(0.0));
        }
        float shadow = shadowSourceMoon ? 1.0 : shadowFactor(normal, lightDir);
#ifdef HENKA_PARTICLE_SCATTER_VARIANT
        if(scatterMode)scatterIncident += radiance*shadow*isotropicPhase;
#endif
        color += (diffuse + specular) * baseLayerTransmission * radiance * nDotL * shadow;
        color += albedo * surfaceSubsurfaceColor * surfaceSubsurface *
            subsurfaceDirectProfile(normal, lightDir, viewDirection, surfaceThickness, surfaceCurvature) * radiance * shadow;
        float directTransmission = pow(
            saturate(dot(-normal, lightDir)),
            mix(2.20, 0.80, surfaceThickness));
        color += albedo * volumeTransmittance * surfaceTransmission *
            (vec3(1.0) - fresnel) * directTransmission * radiance * shadow * 0.35;

        /* The selected celestial source owns the existing directional
         * cascades. The other source remains independent and unshadowed. */
        if (useEnvironment && environmentMoonIntensity > 0.0)
        {
            vec3 moonLightDir = safeNormalize(-environmentMoonDirection, vec3(0.0, 1.0, 0.0));
            vec3 moonRadiance = min(
                clamp(environmentMoonColor, vec3(0.0), vec3(16.0)) *
                    clamp(environmentMoonIntensity, 0.0, 16.0) *
                smoothstep(-0.02, 0.02, moonLightDir.y),
                vec3(65504.0));
            if (useEnvironment && environmentMode == 2 && environmentCloudMotion.w > 0.0)
                moonRadiance *= mix(1.0, cloudTransmission(fragWorldPosition, moonLightDir,
                    environmentCloudShape, environmentCloudMotion), environmentCloudMotion.w);
            if (shadowSourceMoon)
                moonRadiance *= shadowFactor(normal, moonLightDir);
#ifdef HENKA_PARTICLE_SCATTER_VARIANT
            if(scatterMode)scatterIncident += moonRadiance*isotropicPhase;
#endif
            float moonNDotL = saturate(dot(normal, moonLightDir));
            vec3 moonHalfVector = safeNormalize(viewDirection + moonLightDir, normal);
            float moonNDotH = saturate(dot(normal, moonHalfVector));
            float moonVDotH = saturate(dot(viewDirection, moonHalfVector));
            vec3 moonFresnel = fresnelSchlick(moonVDotH, f0);
            float moonDistribution = distributionGGX(moonNDotH, alpha);
            float moonVisibility = visibilitySmithGGXCorrelated(nDotV, moonNDotL, alpha);
            float moonMicrofacetResponse = min(
                moonDistribution * moonVisibility,
                8.0);
            vec3 moonSpecular = moonMicrofacetResponse * moonFresnel;
            vec3 moonDiffuse = (1.0 - surfaceTransmission) *
                (1.0 - moonFresnel) * (1.0 - surfaceMetallic) * albedo * diffuseEnergyWeight / PI;
            color += (moonDiffuse + moonSpecular) * baseLayerTransmission *
                moonRadiance * moonNDotL;
            float moonBackScatter = pow(saturate(dot(-normal, moonLightDir)), 2.0);
            float moonWrappedLight = saturate((dot(normal, moonLightDir) + 0.35) / 1.35);
            color += albedo * surfaceSubsurfaceColor * surfaceSubsurface *
                (moonBackScatter * 0.90 + moonWrappedLight * 0.10) * moonRadiance;
        }

        if (surfaceClearcoat > 0.0)
        {
            float clearcoatAlpha = surfaceClearcoatRoughness;
            vec3 clearcoatFresnel = fresnelSchlick(vDotH, vec3(0.04));
            float clearcoatDistribution = distributionGGX(nDotH, clearcoatAlpha);
            float clearcoatVisibility = visibilitySmithGGXCorrelated(nDotV, nDotL, clearcoatAlpha);
            /* A very narrow clearcoat lobe can exceed the incident pixel
             * energy on low-resolution reference targets. Bound the
             * microfacet response after the authored Fresnel/roughness terms
             * so a valid highlight remains readable instead of becoming a
             * broad clipped color patch. */
            float clearcoatMicrofacet = min(
                clearcoatDistribution * clearcoatVisibility,
                32.0);
            color += clearcoatFresnel * clearcoatMicrofacet *
                radiance * nDotL * shadow * surfaceClearcoat * 0.25;
        }

        if (max(max(surfaceSheenColor.r, surfaceSheenColor.g), surfaceSheenColor.b) > 0.0)
        {
            float sheenAlpha = surfaceSheenRoughness;
            vec3 sheenFresnel = fresnelSchlick(vDotH, surfaceSheenColor);
            float sheenDistribution = distributionGGX(nDotH, sheenAlpha);
            float sheenVisibility = visibilitySmithGGXCorrelated(nDotV, nDotL, sheenAlpha);
            float sheenMicrofacetResponse = min(
                sheenDistribution * sheenVisibility,
                32.0);
            color += sheenFresnel * sheenMicrofacetResponse *
                radiance * nDotL * shadow * (1.0 - surfaceMetallic) * 0.35;
        }

        // Ambient remains an indirect fallback for scenes without a richer probe path.
        vec3 safeAmbient = min(max(ambientColor, vec3(0.0)), vec3(16.0));
        color += min(safeAmbient * ((1.0 - surfaceTransmission) * (1.0 - surfaceMetallic) * albedo * diffuseEnergyWeight + viewFresnel * 0.5) *
            baseLayerTransmission * occlusion, vec3(65504.0));
        if (useEnvironment)
        {
            bool derivedLighting = useIBL || useDynamicIBL;
            vec3 environmentDiffuse = derivedLighting ? texture(iblIrradianceMap, normal).rgb : sampleEnvironment(normal);
            vec3 environmentBackScatter = derivedLighting ?
                texture(iblIrradianceMap, -normal).rgb : sampleEnvironment(-normal);
            if (derivedLighting)
            {
                environmentDiffuse *= max(environmentIntensity, 0.0);
                environmentBackScatter *= max(environmentIntensity, 0.0);
            }
            if (useReflectionProbeDiffuse)
            {
                /* A captured scene probe adds bounded local color transfer to
                 * the environment irradiance. This is a scene-space
                 * approximation, not a full irradiance volume or GI solution. */
                vec3 sceneProbeDiffuse = sampleSceneProbeDiffuse(normal);
                if (useReflectionProbeMapSecondary)
                {
                    sceneProbeDiffuse = mix(
                        sceneProbeDiffuse,
                        sampleSecondarySceneProbeDiffuse(normal),
                        clamp(reflectionProbeBlendWeight, 0.0, 1.0));
                }
                environmentDiffuse = min(
                    environmentDiffuse + sceneProbeDiffuse * 0.18,
                    vec3(8.0));
            }
            vec3 reflectionDirection = reflect(-viewDirection, normal);
            /* Roughness is resolved by the GGX-prefiltered environment and
             * split-sum BRDF. Do not blur the direction a second time here:
             * that approximation compresses reflections toward the normal and
             * can turn a smooth studio gradient into a broad visible band. */
            vec3 blurredReflectionDirection = reflectionDirection;
            blurredReflectionDirection = parallaxCorrectReflectionDirection(blurredReflectionDirection);
            vec3 environmentSpecular = vec3(0.0);
            float environmentPrefilterLod =
                clamp(surfaceRoughness, 0.0, 1.0) *
                clamp(iblPrefilterMaxLod, 0.0, 1024.0);
            /* The direct-light Fresnel factor above is based on the sun
             * half-vector. Environment reflection and transmission are
             * view-dependent terms, so keep their Fresnel response separate
             * from directional-light evaluation. */
            vec3 environmentFresnel = viewFresnel;
            /* The bounded fractional-LOD capture keeps the ordinary
             * production branch intact while replacing only its calculated
             * LOD. This isolates hardware trilinear/face sampling from the
             * separate diagnostic shader branch. */
            if (iblDiagnosticPrefilterLod >= 0.0)
            {
                environmentPrefilterLod = clamp(
                    iblDiagnosticPrefilterLod,
                    0.0,
                    1024.0);
            }
            if (derivedLighting)
            {
                if (useIBL && useReflectionProbeMap)
                {
                    environmentSpecular = textureLod(
                        reflectionProbeMap,
                        blurredReflectionDirection,
                        environmentPrefilterLod).rgb;
                    if (useReflectionProbeMapSecondary)
                    {
                        vec3 secondaryReflectionDirection = parallaxCorrectSecondaryReflectionDirection(
                            reflectionDirection);
                        environmentSpecular = mix(
                            environmentSpecular,
                            textureLod(
                                reflectionProbeMapSecondary,
                                secondaryReflectionDirection,
                                environmentPrefilterLod).rgb,
                            clamp(reflectionProbeBlendWeight, 0.0, 1.0));
                    }
                }
                else
                {
                    environmentSpecular = textureLod(
                        iblPrefilterMap,
                        blurredReflectionDirection,
                        environmentPrefilterLod).rgb * max(environmentIntensity, 0.0);
                }
            }
            else
            {
                environmentSpecular = sampleEnvironment(blurredReflectionDirection);
            }
            vec2 brdf = useIblBrdfLut ? texture(iblBrdfLut, vec2(nDotV, 1.0 - surfaceRoughness)).rg : vec2(1.0, 0.0);
            /* The split-sum LUT already integrates the Schlick angular
             * response into A and B. F0*A+B reproduces that integral;
             * applying view Fresnel again double-weights grazing light.
             * The non-integrated analytical/live fallback still uses its
             * direct view-dependent approximation. */
            vec3 environmentSpecularFresnel = useIblBrdfLut ? f0 : environmentFresnel;
            color += min(
                environmentDiffuse * ((1.0 - surfaceTransmission) * (1.0 - surfaceMetallic) * albedo * diffuseEnergyWeight / PI) *
                    baseLayerTransmission * occlusion * 0.55 +
                environmentSpecular * (environmentSpecularFresnel * brdf.x + brdf.y) * baseLayerTransmission * occlusion *
                    (0.35 + 0.65 * (1.0 - surfaceRoughness)) +
                environmentBackScatter * albedo * surfaceSubsurfaceColor * surfaceSubsurface *
                    (0.08 + 0.12 * surfaceThickness) * occlusion +
                (surfaceTransmission > 0.0 ?
                    (useDynamicIBL ? textureLod(iblPrefilterMap, transmissionDirection, 0.0).rgb *
                        max(environmentIntensity, 0.0) : sampleEnvironment(transmissionDirection)) *
                    albedo * surfaceTransmission * volumeTransmittance * (1.0 - environmentFresnel) * 0.55 :
                    vec3(0.0)),
                vec3(65504.0));
        }
        for (int lightIndex = 0; lightIndex < localLightCount; ++lightIndex)
        {
            vec4 positionRange, colorIntensity, directionInner, outerType;
            if (lightIndex < 4)
            {
                positionRange = localLightPositionRange[lightIndex];
                colorIntensity = localLightColorIntensity[lightIndex];
                directionInner = localLightDirectionInner[lightIndex];
                outerType = localLightOuterType[lightIndex];
            }
            else
            {
#if HENKA_EXTENDED_LIGHT_CAPACITY > 0
                int extendedIndex = (lightIndex - 4) * 4;
                if (extendedIndex >= HENKA_EXTENDED_LIGHT_CAPACITY * 4) break;
                positionRange = henkaExtendedLightData[extendedIndex];
                colorIntensity = henkaExtendedLightData[extendedIndex + 1];
                directionInner = henkaExtendedLightData[extendedIndex + 2];
                outerType = henkaExtendedLightData[extendedIndex + 3];
#else
                break;
#endif
            }
            vec3 toLocalLight = positionRange.xyz - fragWorldPosition;
            float localDistance = length(toLocalLight);
            vec3 localLightDirection = safeNormalize(toLocalLight, normal);
            float localRange = max(positionRange.w, 0.0001);
            float rangeFade = saturate(1.0 - localDistance / localRange);
            float attenuation = rangeFade * rangeFade / max(localDistance * localDistance, 1.0);
            if (outerType.y > 0.5)
            {
                float cone = dot(-localLightDirection, safeNormalize(directionInner.xyz, vec3(0.0, -1.0, 0.0)));
                attenuation *= smoothstep(
                    outerType.x,
                    directionInner.w,
                    cone);
#if HENKA_SPOT_CUTOFF_CAPACITY > 0
                if (outerType.w > 0.5)
                {
                    int profile = (int(outerType.w) - 1) * 2;
                    if (cone <= 0.0 || profile < 0 || profile >= HENKA_SPOT_CUTOFF_CAPACITY * 2)
                        attenuation = 0.0;
                    else
                    {
                        vec4 upper = henkaSpotCutoffData[profile];
                        float slope = dot(-localLightDirection, upper.xyz) / cone;
                        attenuation *= 1.0 - smoothstep(upper.w, henkaSpotCutoffData[profile + 1].x, slope);
                    }
                }
#endif
            }
            float localNDotL = saturate(dot(normal, localLightDirection));
            vec3 localHalf = safeNormalize(viewDirection + localLightDirection, normal);
            float localNDotH = saturate(dot(normal, localHalf));
            float localVDotH = saturate(dot(viewDirection, localHalf));
            vec3 localFresnel = fresnelSchlick(localVDotH, f0);
            float localDistribution = distributionGGX(localNDotH, alpha);
            float localVisibility = visibilitySmithGGXCorrelated(nDotV, localNDotL, alpha);
            vec3 localRadiance = min(
                clamp(colorIntensity.rgb, vec3(0.0), vec3(16.0)) *
                clamp(colorIntensity.w, 0.0, 100000.0) * attenuation,
                vec3(65504.0));
            float localShadow = outerType.z > 1.5 ?
                pointShadowFactor(normal, localLightDirection, pointReceiverPlane) :
                (outerType.z > 0.5 ?
                    localShadowFactor(normal, localLightDirection) : 1.0);
#ifdef HENKA_PARTICLE_SCATTER_VARIANT
            if(scatterMode)scatterIncident += localRadiance*localShadow*isotropicPhase;
#endif
            float localMicrofacetResponse = min(
                localDistribution * localVisibility,
                8.0);
            vec3 localSpecular = localMicrofacetResponse * localFresnel;
            vec3 localDiffuse = (1.0 - surfaceTransmission) * (1.0 - localFresnel) * (1.0 - surfaceMetallic) * albedo * diffuseEnergyWeight / PI;
            color += (localDiffuse + localSpecular) * localRadiance * localNDotL * localShadow;
            color += albedo * surfaceSubsurfaceColor * surfaceSubsurface *
                subsurfaceDirectProfile(normal, localLightDirection, viewDirection, surfaceThickness, surfaceCurvature) * localRadiance * localShadow;
            float localDirectTransmission = pow(
                saturate(dot(-normal, localLightDirection)),
                mix(2.20, 0.80, surfaceThickness));
            color += albedo * volumeTransmittance * surfaceTransmission *
                (vec3(1.0) - localFresnel) * localDirectTransmission * localRadiance * localShadow * 0.35;
        }
    }
    else
    {
        color = albedo;
    }

#ifdef HENKA_PARTICLE_SCATTER_VARIANT
    if(scatterMode)color=clamp(albedo,0.0,1.0)*scatterIncident;
#endif

    vec3 emissive = min(max(emissiveColor, vec3(0.0)), vec3(1.0)) * clamp(emissiveStrength, 0.0, 100.0);
    if (useEmissiveTexture)
    {
        emissive *= max(texture(emissiveTexture, materialUv(emissiveUvSet)).rgb, vec3(0.0));
    }
    vec3 finalColor = min(max(color + emissive, vec3(0.0)), vec3(65504.0));
    if (useEnvironment && environmentMode == 2 && environmentAerialDensity > 0.0 &&
        iblDiagnosticMode == 0)
    {
        vec3 delta = fragWorldPosition - cameraPosition;
        float distanceToSurface = length(delta);
        vec3 ray = safeNormalize(delta, vec3(0.0, 1.0, 0.0));
        vec3 sun = safeNormalize(-environmentSunDirection, vec3(0.0, 1.0, 0.0));
        float opticalDepth = clamp(environmentAerialDensity * distanceToSurface, 0.0, 16.0);
        vec3 air = evaluateSkyAtmosphere(ray, environmentHorizonColor, sun,
            environmentAtmosphere, environmentAtmosphereOptics, environmentGroundAlbedo,
            environmentHorizonIntensity) * max(environmentIntensity, 0.0);
        finalColor = mix(finalColor, air, 1.0 - exp(-opticalDepth));
    }
    if (fogEnabled)
    {
        float distanceFromCamera = length(cameraPosition - fragWorldPosition);
        float fogAmount = 0.0;
        if (fogMode == 0)
        {
            fogAmount = clamp(
                (distanceFromCamera - max(fogStartDistance, 0.0)) /
                    max(fogEndDistance - fogStartDistance, 0.0001),
                0.0,
                1.0);
        }
        else if (fogMode == 1)
        {
            fogAmount = 1.0 - exp(-clamp(fogDensity, 0.0, 1.0) * distanceFromCamera);
        }
        else
        {
            float exponentialTerm = clamp(fogDensity, 0.0, 1.0) * distanceFromCamera;
            fogAmount = 1.0 - exp(-(exponentialTerm * exponentialTerm));
        }
        finalColor = mix(finalColor, max(fogColor, vec3(0.0)), fogAmount);
    }
    outColor = vec4(min(finalColor, vec3(65504.0)), surfaceColor.a);
    /* Reactive pixels must not drag stale history across transparency,
     * transmission, or rapidly changing emissive highlights. */
    outReactive = clamp(
        max(
            surfaceColor.a < 0.999 ? 1.0 : 0.0,
            max(surfaceTransmission * 0.65, max(emissive.r, max(emissive.g, emissive.b)) * 0.08)),
        0.0,
        1.0);
    outRoughness = clamp(surfaceRoughness, 0.045, 1.0);
    if (useMotionVectors && abs(fragCurrentClipPosition.w) > 0.0001 &&
        abs(fragPreviousClipPosition.w) > 0.0001)
    {
        vec2 currentNdc = fragCurrentClipPosition.xy / fragCurrentClipPosition.w;
        vec2 previousNdc = fragPreviousClipPosition.xy / fragPreviousClipPosition.w;
        outMotion = (currentNdc - previousNdc) * 0.5;
    }
    else
    {
        outMotion = vec2(0.0);
    }
}
