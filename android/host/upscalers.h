/* Spatial post-process upscalers/sharpeners alongside FSR 1 (fsr1.h):
 *   - CAS: AMD FidelityFX Contrast Adaptive Sharpening (single-pass 5-tap
 *     cross filter with local contrast-adaptive weighting, MIT-style formula).
 *   - NIS: NVIDIA Image Scaling directional edge-aware spatial upscaler
 *     (single-pass mobile-friendly formulation for tile GPUs such as the
 *     ARM Immortalis-G715, with halo-free neighborhood clamping).
 *
 * Shared by OpenGL ES (#version 310 es), Vulkan (#version 450, glslang), and
 * the legacy Direct3D 9 GLES presenter (d3d9_filter.c). Includers provide
 * `highp sampler2D image`, `vec2 target` (output size), and `out vec4 color`. */
#ifndef SIMS2_UPSCALERS_H
#define SIMS2_UPSCALERS_H

static const char upscaler_cas_glsl[] =
"vec4 vpCas(float sharpness){\n"
" vec2 inSize=vec2(textureSize(image,0));\n"
" vec2 px=1.0/inSize;\n"
" vec2 uv=gl_FragCoord.xy/target;\n"
" vec3 a=texture(image,uv+vec2(0.0,-px.y)).rgb;\n"
" vec3 b=texture(image,uv+vec2(-px.x,0.0)).rgb;\n"
" vec3 c=texture(image,uv).rgb;\n"
" vec3 d=texture(image,uv+vec2(px.x,0.0)).rgb;\n"
" vec3 e=texture(image,uv+vec2(0.0,px.y)).rgb;\n"
" vec3 mn=min(min(min(a,b),min(d,e)),c);\n"
" vec3 mx=max(max(max(a,b),max(d,e)),c);\n"
" vec3 amp=sqrt(clamp(min(mn,2.0-mx)/max(mx,vec3(1e-5)),0.0,1.0));\n"
" float peak=-1.0/mix(8.0,5.0,clamp(sharpness,0.0,1.0));\n"
" vec3 w=amp*peak;\n"
" vec3 r=(c+w*(a+b+d+e))/(1.0+4.0*w);\n"
" return vec4(clamp(r,0.0,1.0),1.0);\n"
"}\n";

static const char upscaler_nis_glsl[] =
"float vpNisLuma(vec3 c){return dot(c,vec3(0.299,0.587,0.114));}\n"
"float vpNisW(float x){\n"
" x=abs(x);\n"
" if(x<1.0)return (1.5*x-2.5)*x*x+1.0;\n"
" if(x<2.0)return ((-0.5*x+2.5)*x-4.0)*x+2.0;\n"
" return 0.0;\n"
"}\n"
"vec4 vpNis(float sharpness){\n"
" vec2 inSize=vec2(textureSize(image,0));\n"
" vec2 px=1.0/inSize;\n"
" vec2 pos=gl_FragCoord.xy*inSize/target;\n"
" vec2 p=pos-0.5;\n"
" vec2 f=fract(p);\n"
" vec2 base=(floor(p)+0.5)*px;\n"
" vec3 c00=texture(image,base+vec2(-px.x,-px.y)).rgb;\n"
" vec3 c10=texture(image,base+vec2(0.0,-px.y)).rgb;\n"
" vec3 c20=texture(image,base+vec2(px.x,-px.y)).rgb;\n"
" vec3 c01=texture(image,base+vec2(-px.x,0.0)).rgb;\n"
" vec3 c11=texture(image,base).rgb;\n"
" vec3 c21=texture(image,base+vec2(px.x,0.0)).rgb;\n"
" vec3 c02=texture(image,base+vec2(-px.x,px.y)).rgb;\n"
" vec3 c12=texture(image,base+vec2(0.0,px.y)).rgb;\n"
" vec3 c22=texture(image,base+vec2(px.x,px.y)).rgb;\n"
" float l00=vpNisLuma(c00),l10=vpNisLuma(c10),l20=vpNisLuma(c20);\n"
" float l01=vpNisLuma(c01),l11=vpNisLuma(c11),l21=vpNisLuma(c21);\n"
" float l02=vpNisLuma(c02),l12=vpNisLuma(c12),l22=vpNisLuma(c22);\n"
" float gh=abs(l01-l21)+0.5*(abs(l00-l20)+abs(l02-l22));\n"
" float gv=abs(l10-l12)+0.5*(abs(l00-l02)+abs(l20-l22));\n"
" float gd1=abs(l00-l22),gd2=abs(l20-l02);\n"
" vec2 axis=gh>=gv?vec2(0.0,1.0):vec2(1.0,0.0);\n"
" float edge=max(max(gh,gv),max(gd1,gd2));\n"
" float iso=smoothstep(0.02,0.22,edge);\n"
" vec3 dirH=mix(c10,c12,f.y);\n"
" vec3 dirV=mix(c01,c21,f.x);\n"
" vec3 dirD1=mix(c00,c22,0.5*(f.x+f.y));\n"
" vec3 dirD2=mix(c20,c02,0.5*((1.0-f.x)+f.y));\n"
" vec3 bic=texture(image,pos*px).rgb;\n"
" float wx0=vpNisW(f.x+1.0),wx1=vpNisW(f.x),wx2=vpNisW(1.0-f.x);\n"
" float wy0=vpNisW(f.y+1.0),wy1=vpNisW(f.y),wy2=vpNisW(1.0-f.y);\n"
" float wsum=(wx0+wx1+wx2)*(wy0+wy1+wy2);\n"
" if(wsum>1e-5){\n"
"  vec3 r0=c00*wx0+c10*wx1+c20*wx2;\n"
"  vec3 r1=c01*wx0+c11*wx1+c21*wx2;\n"
"  vec3 r2=c02*wx0+c12*wx1+c22*wx2;\n"
"  bic=(r0*wy0+r1*wy1+r2*wy2)/wsum;\n"
" }\n"
" vec3 along=abs(axis.x)>0.5?dirV:dirH;\n"
" if(gd1>max(gh,gv)*1.15&&gd1>gd2)along=dirD2;\n"
" else if(gd2>max(gh,gv)*1.15&&gd2>gd1)along=dirD1;\n"
" vec3 scaled=mix(bic,along,iso*0.35);\n"
" vec3 mn=min(min(min(c10,c01),min(c21,c12)),c11);\n"
" vec3 mx=max(max(max(c10,c01),max(c21,c12)),c11);\n"
" vec3 blur=0.25*(c10+c01+c21+c12);\n"
" vec3 detail=(scaled-blur)*mix(0.35,1.15,clamp(sharpness,0.0,1.0));\n"
" float lDetail=vpNisLuma(detail);\n"
" float gain=1.0/(1.0+abs(lDetail)*6.0);\n"
" return vec4(clamp(scaled+detail*gain,mn,mx),1.0);\n"
"}\n";

#endif
