#ifndef HENKA_RENDERER_BLOOM_SHADER_H
#define HENKA_RENDERER_BLOOM_SHADER_H

/* Threshold each source HDR texel before filtering. The renderer's bloom
 * target is floor(source/2) per dimension, with a minimum extent of one.
 * Integer footprint numerators preserve every pixel at odd dimensions,
 * including 3-to-1 and 1-to-1. All weights are nonnegative and integrate to
 * one output pixel's area. Source dimensions are admitted by the existing
 * renderer target policy before this pass. */
static const char* henka_bloom_extract_fragment =
    "#version 330 core\n"
    "in vec2 uv; uniform sampler2D hdrTexture; uniform float threshold; out vec4 outColor;\n"
    "vec3 extractRadiance(vec3 radiance){\n"
    "    vec3 color=max(radiance,vec3(0.0));\n"
    "    float peak=max(max(color.r,color.g),color.b);\n"
    "    if(peak<=0.0)return vec3(0.0);\n"
    "    float level=max(threshold,0.0);\n"
    "    float knee=level*0.5;\n"
    "    float excess=max(peak-level,0.0);\n"
    "    if(knee>0.0){\n"
    "        float soft=clamp(peak-level+knee,0.0,2.0*knee);\n"
    "        excess=max(excess,soft*soft/(4.0*knee));\n"
    "    }\n"
    "    return color*(excess/peak);\n"
    "}\n"
    "void main(){\n"
    "    ivec2 sourceSize=textureSize(hdrTexture,0);\n"
    "    ivec2 targetSize=max(sourceSize/2,ivec2(1));\n"
    "    if(all(equal(sourceSize,targetSize*2))){\n"
    "        ivec2 a=ivec2(gl_FragCoord.xy)*2;\n"
    "        vec3 sum=extractRadiance(texelFetch(hdrTexture,a,0).rgb);\n"
    "        sum+=extractRadiance(texelFetch(hdrTexture,a+ivec2(1,0),0).rgb);\n"
    "        sum+=extractRadiance(texelFetch(hdrTexture,a+ivec2(0,1),0).rgb);\n"
    "        sum+=extractRadiance(texelFetch(hdrTexture,a+ivec2(1,1),0).rgb);\n"
    "        outColor=vec4(sum*0.25,1.0);return;\n"
    "    }\n"
    "    ivec2 low=ivec2(gl_FragCoord.xy)*sourceSize;\n"
    "    ivec2 high=low+sourceSize;\n"
    "    ivec2 first=low/targetSize;\n"
    "    ivec2 last=(high-ivec2(1))/targetSize;\n"
    "    vec3 result=vec3(0.0);\n"
    "    for(int y=first.y;y<=last.y;++y){\n"
    "        float wy=float(min(high.y,(y+1)*targetSize.y)-max(low.y,y*targetSize.y))/float(sourceSize.y);\n"
    "        for(int x=first.x;x<=last.x;++x){\n"
    "            float wx=float(min(high.x,(x+1)*targetSize.x)-max(low.x,x*targetSize.x))/float(sourceSize.x);\n"
    "            result+=extractRadiance(texelFetch(hdrTexture,ivec2(x,y),0).rgb)*(wx*wy);\n"
    "        }\n"
    "    }\n"
    "    outColor=vec4(result,1.0);\n"
    "}\n";

#endif
