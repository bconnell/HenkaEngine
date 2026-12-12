#include <henka/skeleton.h>
#include <henka/skeleton_asset.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"Skeleton regression line %d: %s\n", \
    __LINE__,#x); return false; } } while (0)

static henka_skeleton_bone bone(const char* name,uint32_t parent,float y)
{
    henka_skeleton_bone b={0};
    (void)snprintf(b.name,sizeof(b.name),"%s",name);
    b.parent=parent;b.length=1.0f;b.rest=henka_transform_identity();b.rest.position.y=y;
    return b;
}

static bool closef(float a,float b)
{
    return fabsf(a-b)<0.00001f;
}

static bool test_hierarchy(void)
{
    henka_skeleton s={0};
    uint32_t index=UINT32_MAX;
    henka_skeleton_bone root=bone("root",HENKA_SKELETON_NO_PARENT,0.0f);
    henka_skeleton_bone child=bone("child",0U,2.0f);
    CHECK(henka_skeleton_append(&s,&root,&index)==HENKA_SUCCESS && index==0U);
    CHECK(henka_skeleton_append(&s,&child,&index)==HENKA_SUCCESS && index==1U);
    CHECK(henka_skeleton_append(&s,&child,&index)==HENKA_ERROR_INVALID_ARGUMENT && s.count==2U);
    root.parent=1U;
    CHECK(henka_skeleton_replace(&s,0U,&root)==HENKA_ERROR_INVALID_ARGUMENT);
    root.parent=HENKA_SKELETON_NO_PARENT;
    root.rest.scale.x=2.0f;
    CHECK(henka_skeleton_replace(&s,0U,&root)==HENKA_ERROR_INVALID_ARGUMENT);
    henka_skeleton_palette palette;
    CHECK(henka_skeleton_evaluate(&s,NULL,&palette)==HENKA_SUCCESS && palette.count==2U);
    CHECK(closef(palette.rest_global[1].m[13],2.0f));
    const henka_mat4 identity=henka_mat4_identity();
    for (size_t j=0U;j<2U;++j)
        for (size_t i=0U;i<16U;++i) CHECK(palette.skin[j].m[i]==identity.m[i]);
    henka_skeleton_pose p;
    CHECK(henka_skeleton_rest_pose(&s,&p)==HENKA_SUCCESS);
    p.local[0].rotation=henka_quat_from_axis_angle((henka_vec3){0,0,1},1.57079632679f);
    p.local[0].position=(henka_vec3){3,0,0};
    CHECK(henka_skeleton_evaluate(&s,&p,&palette)==HENKA_SUCCESS);
    CHECK(closef(palette.pose_global[1].m[12],1.0f));
    CHECK(closef(palette.pose_global[1].m[13],0.0f));
    CHECK(closef(palette.skin[1].m[12],3.0f));
    CHECK(closef(palette.skin[1].m[1],1.0f));
    henka_skeleton_segments segments;
    CHECK(henka_skeleton_evaluate_segments(&s,NULL,&segments)==HENKA_SUCCESS && segments.count==2U);
    CHECK(closef(segments.bones[1].origin.y,2.0f) && closef(segments.bones[1].tip.y,3.0f));
    CHECK(henka_skeleton_evaluate_segments(&s,&p,&segments)==HENKA_SUCCESS);
    CHECK(closef(segments.bones[0].origin.x,3.0f) && closef(segments.bones[0].tip.x,2.0f));
    CHECK(closef(segments.bones[1].origin.x,1.0f) && closef(segments.bones[1].tip.x,0.0f));
    p.local[1].rotation=(henka_quat){0};
    CHECK(henka_skeleton_evaluate_segments(&s,&p,&segments)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(closef(segments.bones[0].origin.x,3.0f));
    CHECK(henka_skeleton_evaluate(&s,&p,&palette)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(closef(palette.skin[1].m[12],3.0f));
    CHECK(henka_skeleton_remove_last(&s)==HENKA_SUCCESS && s.count==1U);
    CHECK(henka_skeleton_remove_last(&s)==HENKA_SUCCESS && s.count==0U);
    CHECK(henka_skeleton_remove_last(&s)==HENKA_ERROR_INVALID_ARGUMENT);
    return true;
}

static bool test_capacity_and_range(void)
{
    henka_skeleton s={0};
    uint32_t index;
    for (size_t i=0U;i<HENKA_SKELETON_MAX_BONES;++i)
    {
        char name[HENKA_SKELETON_NAME_BYTES];
        (void)snprintf(name,sizeof(name),"joint%zu",i);
        const henka_skeleton_bone b=bone(name,i?(uint32_t)(i-1U):HENKA_SKELETON_NO_PARENT,1.0f);
        CHECK(henka_skeleton_append(&s,&b,&index)==HENKA_SUCCESS && index==i);
    }
    const henka_skeleton_bone extra=bone("extra",0U,0.0f);
    CHECK(henka_skeleton_append(&s,&extra,&index)==HENKA_ERROR_LIMIT);
    henka_skeleton_palette p;
    CHECK(henka_skeleton_evaluate(&s,NULL,&p)==HENKA_SUCCESS);
    CHECK(p.rest_global[s.count-1U].m[13]==(float)s.count);
    henka_skeleton_pose pose;
    CHECK(henka_skeleton_rest_pose(&s,&pose)==HENKA_SUCCESS);
    pose.local[0].position.y=FLT_MAX;
    pose.local[1].position.y=FLT_MAX;
    CHECK(henka_skeleton_evaluate(&s,&pose,&p)==HENKA_ERROR_NUMERIC_RANGE);
    CHECK(p.rest_global[s.count-1U].m[13]==(float)s.count);
    return true;
}

static bool test_asset(void)
{
    henka_skeleton s={0},loaded={0};
    uint32_t index;
    henka_skeleton_bone root=bone("root",HENKA_SKELETON_NO_PARENT,0.33333334f);
    henka_skeleton_bone child=bone("arm.L",0U,1.25f);
    child.rest.rotation=henka_quat_from_axis_angle((henka_vec3){0,0,1},0.75f);
    child.length=0.625f;
    CHECK(henka_skeleton_append(&s,&root,&index)==HENKA_SUCCESS);
    CHECK(henka_skeleton_append(&s,&child,&index)==HENKA_SUCCESS);
    henka_settings* settings=NULL;
    CHECK(henka_settings_create(&settings)==HENKA_SUCCESS);
    CHECK(henka_skeleton_write_settings(&s,settings)==HENKA_SUCCESS);
    CHECK(henka_skeleton_read_settings(settings,&loaded)==HENKA_SUCCESS);
    CHECK(loaded.count==2U && strcmp(loaded.bones[1].name,"arm.L")==0);
    CHECK(loaded.bones[0].rest.position.y==root.rest.position.y);
    CHECK(loaded.bones[1].rest.rotation.z==child.rest.rotation.z);
    CHECK(loaded.bones[1].length==child.length && loaded.bones[1].parent==0U);
    CHECK(henka_settings_set_string(settings,"skeleton.bone.1.name","root")==HENKA_SUCCESS);
    CHECK(henka_skeleton_read_settings(settings,&loaded)==HENKA_ERROR_ASSET_SOURCE);
    CHECK(strcmp(loaded.bones[1].name,"arm.L")==0);
    CHECK(henka_settings_set_string(settings,"skeleton.bone.1.name","arm.L")==HENKA_SUCCESS);
    CHECK(henka_settings_set_string(settings,"skeleton.bone.1.rest","invalid")==HENKA_SUCCESS);
    CHECK(henka_skeleton_read_settings(settings,&loaded)==HENKA_ERROR_ASSET_SOURCE);
    CHECK(loaded.bones[1].length==child.length);
    CHECK(henka_skeleton_write_settings(&s,settings)==HENKA_SUCCESS);
    CHECK(henka_settings_set_string(settings,"skeleton.count","ffffffff")==HENKA_SUCCESS);
    CHECK(henka_skeleton_read_settings(settings,&loaded)==HENKA_ERROR_ASSET_SOURCE);
    CHECK(loaded.count==2U);
    henka_settings_destroy(settings);
    return true;
}

static bool test_inverse_kinematics(void)
{
    henka_skeleton rig={0};
    uint32_t index;
    const henka_skeleton_bone a=bone("root",HENKA_SKELETON_NO_PARENT,0.0f);
    const henka_skeleton_bone b=bone("end",0U,1.0f);
    const henka_skeleton_bone other=bone("other",HENKA_SKELETON_NO_PARENT,5.0f);
    CHECK(henka_skeleton_append(&rig,&a,&index)==HENKA_SUCCESS);
    CHECK(henka_skeleton_append(&rig,&b,&index)==HENKA_SUCCESS);
    CHECK(henka_skeleton_append(&rig,&other,&index)==HENKA_SUCCESS);
    henka_skeleton_pose p;
    CHECK(henka_skeleton_rest_pose(&rig,&p)==HENKA_SUCCESS);
    henka_skeleton_ik_desc d={0U,1U,{1,1,0},0.002f,32U,NULL,0U};
    henka_skeleton_ik_report report;
    CHECK(henka_skeleton_solve_ik(&rig,&p,&d,&p,&report)==HENKA_SUCCESS);
    CHECK(report.reached && report.residual<=d.tolerance && report.stop_reason==HENKA_SKELETON_IK_REACHED);
    CHECK(p.local[1].position.y==1.0f && p.local[2].position.y==5.0f &&
        p.local[2].rotation.w==1.0f);
    henka_skeleton_segments segments;
    CHECK(henka_skeleton_evaluate_segments(&rig,&p,&segments)==HENKA_SUCCESS);
    CHECK(fabsf(segments.bones[1].tip.x-1.0f)<0.002f &&
        fabsf(segments.bones[1].tip.y-1.0f)<0.002f);
    float limits[3]={0,0,0};
    d.max_rest_angle=limits;d.limit_count=3U;
    CHECK(henka_skeleton_solve_ik(&rig,&p,&d,&p,&report)==HENKA_SUCCESS);
    CHECK(!report.reached && fabs(report.residual-sqrt(2.0))<1e-5 && report.stop_reason==HENKA_SKELETON_IK_STAGNATED);
    CHECK(p.local[0].rotation.w==1.0f && p.local[1].rotation.w==1.0f);
    d.max_rest_angle=NULL;d.limit_count=0U;
    d.root=1U;d.target=(henka_vec3){0,0,0};
    CHECK(henka_skeleton_solve_ik(&rig,&p,&d,&p,&report)==HENKA_SUCCESS);
    CHECK(report.reached && p.local[0].rotation.w==1.0f);
    d.target=(henka_vec3){0,-100,0};
    CHECK(henka_skeleton_solve_ik(&rig,&p,&d,&p,&report)==HENKA_SUCCESS);
    CHECK(!report.reached && report.residual>90.0);
    CHECK(henka_skeleton_rest_pose(&rig,&p)==HENKA_SUCCESS);
    d.root=0U;
    d.target=(henka_vec3){1.2f,1.2f,0.0f};
    d.iterations=1U;
    CHECK(henka_skeleton_solve_ik(&rig,&p,&d,&p,&report)==HENKA_SUCCESS);
    CHECK(!report.reached && report.iterations==1U && report.stop_reason==HENKA_SKELETON_IK_EFFORT_EXHAUSTED);
    const double coarse_residual=report.residual;
    d.iterations=4096U;
    CHECK(henka_skeleton_solve_ik(&rig,&p,&d,&p,&report)==HENKA_SUCCESS);
    CHECK(report.residual<coarse_residual && report.reached && report.iterations<d.iterations);
    const henka_skeleton_pose saved=p;
    const henka_skeleton_ik_report saved_report=report;
    d.iterations=0U;
    CHECK(henka_skeleton_solve_ik(&rig,&p,&d,&p,&report)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&saved,&p,sizeof(p))==0 && report.residual==saved_report.residual);
    d.iterations=4096U;
    d.root=2U;
    CHECK(henka_skeleton_solve_ik(&rig,&p,&d,&p,&report)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&saved,&p,sizeof(p))==0 && report.residual==saved_report.residual);
    return true;
}

static bool test_model_joint_transform(void)
{
    henka_skeleton rig={0};
    uint32_t index;
    const henka_skeleton_bone a=bone("root",HENKA_SKELETON_NO_PARENT,0.0f);
    const henka_skeleton_bone b=bone("child",0U,2.0f);
    CHECK(henka_skeleton_append(&rig,&a,&index)==HENKA_SUCCESS);
    CHECK(henka_skeleton_append(&rig,&b,&index)==HENKA_SUCCESS);
    henka_skeleton_pose pose;
    CHECK(henka_skeleton_rest_pose(&rig,&pose)==HENKA_SUCCESS);
    pose.local[0].position.x=3.0f;
    pose.local[0].rotation=henka_quat_from_axis_angle((henka_vec3){0,0,1},1.57079632679f);
    const henka_vec3 position={3,1,0};
    const henka_quat delta=henka_quat_from_axis_angle((henka_vec3){0,1,0},1.57079632679f);
    CHECK(henka_skeleton_pose_transform_joint(&rig,&pose,1U,&position,&delta,&pose)==HENKA_SUCCESS);
    CHECK(closef(pose.local[1].position.x,1.0f) && closef(pose.local[1].position.y,0.0f));
    CHECK(pose.local[0].position.x==3.0f && pose.local[1].scale.x==1.0f);
    henka_skeleton_segments segments;
    CHECK(henka_skeleton_evaluate_segments(&rig,&pose,&segments)==HENKA_SUCCESS);
    CHECK(closef(segments.bones[1].origin.x,3.0f) && closef(segments.bones[1].origin.y,1.0f));
    CHECK(closef(segments.bones[1].tip.x,3.0f) && closef(segments.bones[1].tip.y,1.0f) &&
        closef(segments.bones[1].tip.z,1.0f));
    const henka_skeleton_pose retained=pose;
    const henka_quat invalid={0};
    CHECK(henka_skeleton_pose_transform_joint(&rig,&pose,1U,NULL,&invalid,&pose)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&retained,&pose,sizeof(pose))==0);
    CHECK(henka_skeleton_pose_transform_joint(&rig,&pose,2U,&position,NULL,&pose)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&retained,&pose,sizeof(pose))==0);
    return true;
}

int main(void)
{
    return test_hierarchy() && test_capacity_and_range() && test_asset() && test_inverse_kinematics() && test_model_joint_transform()?EXIT_SUCCESS:EXIT_FAILURE;
}
