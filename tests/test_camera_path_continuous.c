#include <henka/camera_path.h>
#include <henka/memory.h>
#include "../examples/sandbox3d/project_route_travel.h"
#include <float.h>
#include <math.h>
#include <stdio.h>
#define TEST(c) do{if(!(c)){fprintf(stderr,"continuous path:%d %s\n",__LINE__,#c);return 1;}}while(0)
#define SMOOTH HENKA_CAMERA_PATH_CONTINUOUS
static int range(float a,float b,float c){return c>=fminf(a,b)-1e-6f&&c<=fmaxf(a,b)+1e-6f;}
int main(void){
 size_t start=henka_memory_get_allocation_count();
 henka_camera_path_key keys[]={{0,{0,1,4},3.10f,.2f,-3.10f,SMOOTH},{2,{4,3,2},-3.10f,.1f,3.1f,SMOOTH},{3,{5,3.5f,2.5f},-2.95f,.1f,3.0f,SMOOTH},{6,{10,1,1},-2.7f,-.2f,2.9f,SMOOTH}};
 henka_camera_path*p=NULL;TEST(henka_camera_path_create(keys,4,&p)==HENKA_SUCCESS);
 henka_camera c=henka_camera_create_perspective(1,1,.1f,100);henka_camera_path_motion m={0},left={0},right={0};
 for(size_t k=0;k<4;k++){TEST(henka_camera_path_sample(p,keys[k].seconds,&c)==HENKA_SUCCESS);TEST(c.position.x==keys[k].position.x&&c.position.y==keys[k].position.y&&c.position.z==keys[k].position.z&&c.yaw_radians==keys[k].yaw_radians);
  TEST(henka_camera_path_sample_motion(p,nextafter(keys[k].seconds,-INFINITY),&left)==HENKA_SUCCESS);TEST(henka_camera_path_sample_motion(p,keys[k].seconds,&right)==HENKA_SUCCESS);
  TEST(fabs(left.x-right.x)<1e-10&&fabs(left.y-right.y)<1e-10&&fabs(left.z-right.z)<1e-10&&fabs(left.yaw_radians_per_second-right.yaw_radians_per_second)<1e-10&&fabs(left.roll_radians_per_second-right.roll_radians_per_second)<1e-10);
 }
 TEST(henka_camera_path_sample_motion(p,2,&m)==HENKA_SUCCESS);TEST(m.x>0&&m.y>0&&m.z==0&&m.yaw_radians_per_second>0&&m.roll_radians_per_second<0);
 for(size_t k=0;k<3;k++)for(int n=1;n<100;n++){double t=keys[k].seconds+(keys[k+1].seconds-keys[k].seconds)*n/100.;TEST(henka_camera_path_sample(p,t,&c)==HENKA_SUCCESS);TEST(range(keys[k].position.x,keys[k+1].position.x,c.position.x)&&range(keys[k].position.y,keys[k+1].position.y,c.position.y)&&range(keys[k].position.z,keys[k+1].position.z,c.position.z)&&range(keys[k].pitch_radians,keys[k+1].pitch_radians,c.pitch_radians));
  henka_camera a=c,b=c;double h=.001;TEST(henka_camera_path_sample(p,t-h,&a)==HENKA_SUCCESS&&henka_camera_path_sample(p,t+h,&b)==HENKA_SUCCESS&&henka_camera_path_sample_motion(p,t,&m)==HENKA_SUCCESS);TEST(fabs((b.position.x-a.position.x)/(2*h)-m.x)<.001&&fabs((b.position.y-a.position.y)/(2*h)-m.y)<.001&&fabs((b.position.z-a.position.z)/(2*h)-m.z)<.001);}
 size_t owned=henka_memory_get_allocation_count();for(int i=0;i<1000;i++)TEST(henka_camera_path_sample_motion(p,i*.006,&m)==HENKA_SUCCESS);TEST(owned==henka_memory_get_allocation_count());henka_camera_path_destroy(p);
 keys[1].outgoing=HENKA_CAMERA_PATH_EASE_IN_OUT;TEST(henka_camera_path_create(keys,4,&p)==HENKA_SUCCESS);TEST(henka_camera_path_sample_motion(p,2,&m)==HENKA_SUCCESS&&m.x==0);TEST(henka_camera_path_sample_motion(p,nextafter(2.,0.),&m)==HENKA_SUCCESS&&fabs(m.x)<1e-10);henka_camera_path_destroy(p);
 sandbox3d_route_travel route={0};bool handled=false;
 TEST(sandbox3d_route_travel_field(&route,"travel.key.0","0,0,0,0,0,0,0,continuous",&handled)==HENKA_SUCCESS&&handled);
 TEST(sandbox3d_route_travel_field(&route,"travel.key.1","2,2,0,0,0,0,0,continuous",&handled)==HENKA_SUCCESS&&handled);
 TEST(sandbox3d_route_travel_field(&route,"travel.key.2","4,4,0,0,0,0,0,continuous",&handled)==HENKA_SUCCESS&&handled);
 TEST(sandbox3d_route_travel_field(&route,"travel.key.3","5,5,0,0,0,0,0,Continuous",&handled)==HENKA_ERROR_INVALID_ARGUMENT&&handled);
 TEST(sandbox3d_route_travel_compile(&route,&p)==HENKA_SUCCESS);
 TEST(henka_camera_path_sample_motion(p,2,&m)==HENKA_SUCCESS&&fabs(m.x-1)<1e-12);
 henka_camera_path_destroy(p);sandbox3d_route_travel_dispose(&route);
 const henka_camera_path_key extreme[]={{0,{0,0,0},0,0,0,SMOOTH},{DBL_MIN/100,{1000,0,0},0,0,0,SMOOTH}};
 TEST(henka_camera_path_create(extreme,2,&p)==HENKA_SUCCESS);m.x=123;
 TEST(henka_camera_path_sample_motion(p,DBL_MIN/200,&m)==HENKA_ERROR_NUMERIC_RANGE&&m.x==123);
 henka_camera_path_destroy(p);
 TEST(henka_memory_get_allocation_count()==start);puts("PASS monotonic coordinate bounds, analytic pose derivative, shortest angular arcs, continuous key joins, mixed ease boundaries, exact keys, no allocations");return 0;
}
