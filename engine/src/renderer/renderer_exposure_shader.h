#ifndef HENKA_RENDERER_EXPOSURE_SHADER_H
#define HENKA_RENDERER_EXPOSURE_SHADER_H

#include "exposure_policy.h"
#define HENKA_EXPOSURE_TEXT_INNER(x) #x
#define HENKA_EXPOSURE_TEXT(x) HENKA_EXPOSURE_TEXT_INNER(x)

/* Opt-in foundation for OpenGL 3.3 R32F reduction. Distinct source and
 * destination textures at each level avoid feedback. All HDR texels
 * contribute to the geometric mean in linear Rec.709 radiance; the first
 * pass measures log2 luminance, later levels integrate equal-area cells.
 * Input texture extents must first meet the renderer's target admission.
 * No CPU readback is required between measurement and adaptation passes. */
static const char* henka_exposure_meter_fragment =
    "#version 330 core\n"
    "uniform sampler2D sourceTexture; uniform bool sourceIsRadiance; uniform float meterFloor; out float outLogLuminance;\n"
    "float meterValue(ivec2 at){\n"
    "    vec3 value=texelFetch(sourceTexture,at,0).rgb;\n"
    "    if(!sourceIsRadiance)return value.r;\n"
    "    if(any(isnan(value))||any(isinf(value)))return uintBitsToFloat(0x7fc00000u);\n"
    "    float luminance=dot(max(value,vec3(0.0)),vec3(0.2126,0.7152,0.0722));\n"
    "    return log2(max(luminance,meterFloor));\n"
    "}\n"
    "void main(){\n"
    "    ivec2 sourceSize=textureSize(sourceTexture,0);\n"
    "    const int tile=" HENKA_EXPOSURE_TEXT(HENKA_EXPOSURE_REDUCTION_FACTOR) ";\n"
    "    ivec2 targetSize=max(sourceSize/tile,ivec2(1));\n"
    "    if(all(equal(sourceSize,targetSize*tile))){\n"
    "        ivec2 a=ivec2(gl_FragCoord.xy)*tile;float sum=0.0;\n"
    "        for(int y=0;y<tile;++y)for(int x=0;x<tile;++x)sum+=meterValue(a+ivec2(x,y));\n"
    "        outLogLuminance=sum/float(tile*tile);return;\n"
    "    }\n"
    "    ivec2 low=ivec2(gl_FragCoord.xy)*sourceSize;\n"
    "    ivec2 high=low+sourceSize;\n"
    "    ivec2 first=low/targetSize,last=(high-ivec2(1))/targetSize;\n"
    "    float result=0.0;\n"
    "    for(int y=first.y;y<=last.y;++y){\n"
    "        float wy=float(min(high.y,(y+1)*targetSize.y)-max(low.y,y*targetSize.y))/float(sourceSize.y);\n"
    "        for(int x=first.x;x<=last.x;++x){\n"
    "            float wx=float(min(high.x,(x+1)*targetSize.x)-max(low.x,x*targetSize.x))/float(sourceSize.x);\n"
    "            result+=meterValue(ivec2(x,y))*(wx*wy);\n"
    "        }\n"
    "    }\n"
    "    outLogLuminance=result;\n"
    "}\n";

/* Ping-pong a single R32F stop value, with explicitly supplied elapsed
 * seconds and half lives. A nonfinite meter result retains the previously
 * validated stop value instead of inventing a replacement measurement.
 * Policy uniforms and initial state are CPU-validated before use. */
static const char* henka_exposure_adaptation_fragment =
    "#version 330 core\n"
    "uniform sampler2D meanLogLuminance; uniform sampler2D previousStops;\n"
    "uniform float keyLuminance; uniform float minimumStops; uniform float maximumStops;\n"
    "uniform float brightenHalfLife; uniform float darkenHalfLife; uniform float elapsedSeconds; out float outStops;\n"
    "void main(){\n"
    "    float prior=texelFetch(previousStops,ivec2(0),0).r;\n"
    "    float mean=texelFetch(meanLogLuminance,ivec2(0),0).r;\n"
    "    if(isnan(mean)||isinf(mean)||elapsedSeconds==0.0){outStops=prior;return;}\n"
    "    float target=clamp(log2(keyLuminance)-mean,minimumStops,maximumStops);\n"
    "    float halfLife=target>prior?brightenHalfLife:darkenHalfLife;\n"
    "    float retained=exp2(-elapsedSeconds/halfLife);\n"
    "    outStops=clamp(mix(target,prior,retained),minimumStops,maximumStops);\n"
    "}\n";

#undef HENKA_EXPOSURE_TEXT
#undef HENKA_EXPOSURE_TEXT_INNER

#endif
