#include <henka/camera.h>

#include <float.h>
#include <math.h>
#include <stdio.h>

static int failures;
#define VERIFY(e) do { if (!(e)) { fprintf(stderr,"ray triangle regression:%d: %s\n",__LINE__,#e); ++failures; } } while (0)
static bool close_float(float a,float b)
{
    return fabsf(a-b)<=8.0f*FLT_EPSILON*fmaxf(fabsf(a),fabsf(b));
}

static void test_scale(float side)
{
    const henka_vec3 a={0,0,0},b={side,0,0},c={0,side,0};
    const henka_ray ray={{side*.25f,side*.25f,2},{0,0,-2}};
    float distance=-1;
    henka_vec2 weights={-1,-1};
    const bool result=henka_ray_intersects_triangle(ray,a,b,c,1.0f,&distance,&weights);
    VERIFY(result && close_float(distance,1.0f) && close_float(weights.x,.25f) && close_float(weights.y,.25f));
    /* Mirrored winding still intersects the two-sided API. */
    VERIFY(henka_ray_intersects_triangle(ray,a,c,b,1.0f,&distance,&weights));
    VERIFY(close_float(distance,1.0f));
#ifndef HENKA_RAY_BASELINE_NO_CULLING
    VERIFY(henka_ray_intersects_triangle_with_culling(ray,a,b,c,1.0f,true,&distance,&weights));
    VERIFY(!henka_ray_intersects_triangle_with_culling(ray,a,c,b,1.0f,true,&distance,&weights));
    VERIFY(henka_ray_intersects_triangle_with_culling(ray,a,c,b,1.0f,false,&distance,&weights));
#endif
}

int main(void)
{
    test_scale(1.0f);
    test_scale(1.0e-12f);   /* Old absolute determinant epsilon rejects this. */
    test_scale(1.0e20f);    /* Old float cross/dot overflows. */
    test_scale(1.0e-30f);   /* Float area products underflow. */
    test_scale(1.0e30f);    /* Huge finite vertices remain meaningful. */
    const henka_vec3 a={0,0,0},b={1,0,0},c={0,1,0};
    const henka_ray ray={{.25f,.25f,1},{0,0,-1}};
    float distance=17;
    henka_vec2 weights={23,29};
    VERIFY(henka_ray_intersects_triangle(ray,a,b,c,1.0f,&distance,&weights));
    VERIFY(close_float(distance,1.0f) && close_float(weights.x,.25f) && close_float(weights.y,.25f));
    /* Boundary hits are inclusive, including max ray parameter and t==0. */
    VERIFY(henka_ray_intersects_triangle((henka_ray){{.5f,.5f,1},{0,0,-1}},a,b,c,1.0f,&distance,&weights));
    VERIFY(weights.x+weights.y==1.0f);
    VERIFY(henka_ray_intersects_triangle((henka_ray){{0,0,1},{0,0,-1}},a,b,c,1.0f,&distance,&weights));
    VERIFY(weights.x==0.0f && weights.y==0.0f);
    VERIFY(henka_ray_intersects_triangle((henka_ray){{.25f,.25f,0},{0,0,-1}},a,b,c,0.0f,&distance,NULL));
    VERIFY(distance==0.0f);
    VERIFY(henka_ray_intersects_triangle((henka_ray){{.25f,.25f,1},{0,0,-1e-30f}},a,b,c,2e30f,&distance,NULL));
    VERIFY(close_float(distance,1e30f));
    VERIFY(henka_ray_intersects_triangle(ray,a,b,c,1.0f,NULL,NULL));
    /* Large offsets preserve the actual representable float geometry.
     * Four ULP sides provide an exactly representable quarter sample. */
    const float large=1e30f;
    const float x1=nextafterf(large,FLT_MAX);
    const float x4=nextafterf(nextafterf(nextafterf(x1,FLT_MAX),FLT_MAX),FLT_MAX);
    const henka_vec3 ta={large,large,0},tb={x4,large,0},tc={large,x4,0};
    VERIFY(henka_ray_intersects_triangle((henka_ray){{x1,x1,1},{0,0,-1}},ta,tb,tc,1.0f,&distance,&weights));
    VERIFY(close_float(weights.x,.25f) && close_float(weights.y,.25f));
    /* Highly anisotropic but finite and nondegenerate source triangles. */
    VERIFY(henka_ray_intersects_triangle((henka_ray){{2.5e29f,2.5e-31f,1},{0,0,-1}},
        a,(henka_vec3){1e30f,0,0},(henka_vec3){0,1e-30f,0},1.0f,&distance,&weights));
    VERIFY(close_float(weights.x,.25f) && close_float(weights.y,.25f));
    /* Oblique exact vertex hit on an integer-coordinate triangle. */
    VERIFY(henka_ray_intersects_triangle((henka_ray){{4,4,7},{-1,-2,-3}},
        (henka_vec3){1,2,3},(henka_vec3){3,2,4},(henka_vec3){2,5,6},1.0f,&distance,&weights));
    VERIFY(distance==1.0f && weights.x==1.0f && weights.y==0.0f);
#ifndef HENKA_RAY_BASELINE_NO_CULLING
    VERIFY(!henka_ray_intersects_triangle_with_culling((henka_ray){{.25f,.25f,-1},{0,0,1}},
        a,b,c,1.0f,true,NULL,NULL));
    VERIFY(henka_ray_intersects_triangle_with_culling((henka_ray){{.25f,.25f,-1},{0,0,1}},
        a,c,b,1.0f,true,NULL,NULL));
#endif

    /* Every miss preserves caller outputs, whether geometric or invalid. */
    distance=17;weights=(henka_vec2){23,29};
    VERIFY(!henka_ray_intersects_triangle(ray,a,b,c,.999f,&distance,&weights));
    VERIFY(!henka_ray_intersects_triangle((henka_ray){{-.001f,.25f,1},{0,0,-1}},a,b,c,2,&distance,&weights));
    VERIFY(!henka_ray_intersects_triangle((henka_ray){{.6f,.6f,1},{0,0,-1}},a,b,c,2,&distance,&weights));
    VERIFY(!henka_ray_intersects_triangle((henka_ray){{.25f,.25f,-1},{0,0,-1}},a,b,c,2,&distance,&weights));
    VERIFY(!henka_ray_intersects_triangle((henka_ray){{.25f,.25f,1},{1,0,0}},a,b,c,2,&distance,&weights));
    VERIFY(!henka_ray_intersects_triangle(ray,a,b,(henka_vec3){2,0,0},2,&distance,&weights));
    VERIFY(!henka_ray_intersects_triangle(ray,a,a,c,2,&distance,&weights));
    VERIFY(!henka_ray_intersects_triangle((henka_ray){{0,0,0},{0,0,0}},a,b,c,2,&distance,&weights));
    VERIFY(!henka_ray_intersects_triangle((henka_ray){{NAN,0,0},{0,0,-1}},a,b,c,2,&distance,&weights));
    VERIFY(!henka_ray_intersects_triangle((henka_ray){{0,0,0},{0,INFINITY,-1}},a,b,c,2,&distance,&weights));
    VERIFY(!henka_ray_intersects_triangle(ray,a,(henka_vec3){NAN,0,0},c,2,&distance,&weights));
    VERIFY(!henka_ray_intersects_triangle(ray,a,b,c,-1,&distance,&weights));
    VERIFY(!henka_ray_intersects_triangle(ray,a,b,c,INFINITY,&distance,&weights));
    VERIFY(!henka_ray_intersects_triangle(ray,a,b,c,NAN,&distance,&weights));
#ifndef HENKA_RAY_BASELINE_NO_CULLING
    VERIFY(!henka_ray_intersects_triangle_with_culling(ray,a,c,b,2,true,&distance,&weights));
#endif
    VERIFY(distance==17 && weights.x==23 && weights.y==29);
    if (!failures) puts("shared ray triangle scale, winding, endpoints and invalid inputs PASS");
    return failures?1:0;
}
