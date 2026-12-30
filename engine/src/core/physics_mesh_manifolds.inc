/* Actual static triangle surface manifolds for the final-pose solver.
 * A clipped triangle remains a subset of that triangle. Adjacent
 * triangles may share a group but no hull bridges a missing surface. */
#define PHYSICS_MESH_CLIP_VERTICES 9U
#define PHYSICS_MESH_CONTACT_SKIN 1e-5

static bool physics_mesh_clip(double polygon[PHYSICS_MESH_CLIP_VERTICES][3],
    size_t* count,size_t axis,double sign,double limit)
{
    if (!*count) return true;
    double next[PHYSICS_MESH_CLIP_VERTICES][3];
    size_t n=0;
    for (size_t i=0;i<*count;++i)
    {
        const double* a=polygon[(i+*count-1U)%*count];
        const double* b=polygon[i];
        const double da=sign*a[axis]-limit,db=sign*b[axis]-limit;
        if (!isfinite(da) || !isfinite(db)) return false;
        if ((da>0 && db<0) || (da<0 && db>0))
        {
            if (n>=PHYSICS_MESH_CLIP_VERTICES) return false;
            const double t=da/(da-db);
            for (size_t k=0;k<3U;++k) next[n][k]=a[k]+(b[k]-a[k])*t;
            ++n;
        }
        if (db<=0)
        {
            if (n>=PHYSICS_MESH_CLIP_VERTICES) return false;
            memcpy(next[n++],b,sizeof(next[0]));
        }
    }
    memcpy(polygon,next,n*sizeof(next[0]));*count=n;
    return true;
}

static bool physics_mesh_face_aligned(const double triangle[3][3],const double normal[3])
{
    double a[3],b[3],face[3];
    for (size_t i=0;i<3U;++i)
    {
        a[i]=triangle[1][i]-triangle[0][i];
        b[i]=triangle[2][i]-triangle[0][i];
    }
    physics_ccd_cross(a,b,face);
    const double length=hypot(hypot(face[0],face[1]),face[2]);
    return isfinite(length) && length>0 &&
        fabs(physics_ccd_dot(face,normal))/length>=PHYSICS_CONTACT_GROUP_ALIGNMENT;
}

static bool physics_mesh_local_overlap(const double triangle[3][3],const double half[3])
{
    for (size_t i=0;i<3U;++i)
    {
        const double lo=fmin(triangle[0][i],fmin(triangle[1][i],triangle[2][i]));
        const double hi=fmax(triangle[0][i],fmax(triangle[1][i],triangle[2][i]));
        if (lo>half[i]+PHYSICS_MESH_CONTACT_SKIN || hi< -half[i]-PHYSICS_MESH_CONTACT_SKIN)
            return false;
    }
    return true;
}

static henka_result physics_mesh_box_group(const henka_physics_body_state* body,
    const henka_physics_body_state* mesh,const physics_obb* box,const double world_triangle[3][3],
    bool reverse,physics_contact_groups* groups)
{
    double triangle[3][3];
    for (size_t i=0;i<3U;++i)
    {
        double p[3];
        for (size_t j=0;j<3U;++j) p[j]=world_triangle[i][j]-box->center[j];
        physics_obb_local(box,p,triangle[i]);
    }
    if (!physics_mesh_local_overlap((const double (*)[3])triangle,box->half)) return HENKA_SUCCESS;
    const physics_ccd_shape shape={{0,0,0},{box->half[0],box->half[1],box->half[2]},0,{0,0,0}};
    const double delta[3]={0,0,0};
    bool hit;
    double fraction,normal[3],point[3],penetration;
    const henka_result cast=physics_ccd_box_triangle(&shape,(const double (*)[3])triangle,delta,
        PHYSICS_MESH_CONTACT_SKIN,&hit,&fraction,normal,point,&penetration);
    if (cast!=HENKA_SUCCESS || !hit) return cast;
    double world_normal[3],world_point[3];
    physics_obb_world(box,normal,world_normal);
    physics_obb_world(box,point,world_point);
    for (size_t i=0;i<3U;++i)
    {
        world_point[i]+=box->center[i];
        if (reverse) world_normal[i]=-world_normal[i];
    }
    henka_physics_contact witness;
    const henka_result built=physics_obb_contact(reverse?mesh:body,reverse?body:mesh,
        world_normal,world_point,penetration,&witness);
    if (built!=HENKA_SUCCESS) return built;
    /* Edge-edge SAT axes retain the exact existing witness. A triangle
     * face-normal contact can use its whole clipped region. */
    if (physics_mesh_face_aligned((const double (*)[3])triangle,normal))
    {
        double polygon[PHYSICS_MESH_CLIP_VERTICES][3];
        memcpy(polygon,triangle,sizeof(triangle));
        size_t count=3U;
        for (size_t i=0;i<3U;++i)
        {
            const double extent=box->half[i]+PHYSICS_MESH_CONTACT_SKIN;
            if (!physics_mesh_clip(polygon,&count,i,1,extent) ||
                !physics_mesh_clip(polygon,&count,i,-1,extent))
                return HENKA_ERROR_NUMERIC_RANGE;
        }
        for (size_t i=0;i<count;++i)
        {
            double p[3];physics_obb_world(box,polygon[i],p);
            for (size_t j=0;j<3U;++j) p[j]+=box->center[j];
            physics_contact_patch single={0};
            if (!physics_patch_add(&single,p)) return HENKA_ERROR_NUMERIC_RANGE;
            const henka_result offered=physics_contact_groups_offer(groups,&witness,&single);
            if (offered!=HENKA_SUCCESS) return offered;
        }
        if (count) return HENKA_SUCCESS;
    }
    const physics_contact_patch empty={0};
    return physics_contact_groups_offer(groups,&witness,&empty);
}

/* Suppress only a sphere's redundant interior-edge witness if a
 * uniquely adjacent coplanar face supplies a real face contact.
 * Boundary vertices, nonmanifold edges, unwelded geometry and creases
 * keep their original collision witnesses. */
static henka_result physics_mesh_redundant_sphere_edge(const henka_physics_body_state* mesh,
    const physics_ccd_shape* shape,uint32_t index,const double triangle[3][3],
    const double normal[3],const double point[3],size_t* budget,bool* redundant)
{
    *redundant=false;
    if (shape->extent[1]!=0) return HENKA_SUCCESS;
    /* Unlike face grouping, the seam proof must distinguish a nearly
     * parallel edge normal from an actual plane normal; its small lateral
     * component can otherwise create an endless zero-time CCD blocker. */
    double ab_face[3],ac_face[3],face_normal[3];
    for (size_t k=0;k<3U;++k)
    {
        ab_face[k]=triangle[1][k]-triangle[0][k];
        ac_face[k]=triangle[2][k]-triangle[0][k];
    }
    physics_ccd_cross(ab_face,ac_face,face_normal);
    const double face_length=hypot(hypot(face_normal[0],face_normal[1]),face_normal[2]);
    if (!(face_length>0) || !isfinite(face_length) ||
        fabs(physics_ccd_dot(face_normal,normal))/face_length>=1-1e-12) return HENKA_SUCCESS;
    const uint32_t* indices=mesh->collider.data.triangle_mesh.indices;
    size_t edge=SIZE_MAX;
    for (size_t i=0;i<3U;++i)
    {
        double d[3],p[3];
        for (size_t k=0;k<3U;++k)
        {
            d[k]=triangle[(i+1U)%3U][k]-triangle[i][k];
            p[k]=point[k]-triangle[i][k];
        }
        const double length=physics_ccd_dot(d,d);
        if (!(length>0) || !isfinite(length)) continue;
        const double t=physics_ccd_dot(p,d)/length;
        if (t<=1e-6 || t>=1-1e-6) continue;
        double residual[3];
        for (size_t k=0;k<3U;++k) residual[k]=p[k]-t*d[k];
        if (physics_ccd_dot(residual,residual)<=1e-12*fmin(1.0,length))
        {edge=i;break;}
    }
    if (edge==SIZE_MAX) return HENKA_SUCCESS;
    const uint32_t u=indices[index+edge],v=indices[index+(edge+1U)%3U];
    uint32_t neighbor=UINT32_MAX;
    for (uint32_t i=0;i<mesh->collider.data.triangle_mesh.index_count;i+=3U)
    {
        if (i==index) continue;
        if (!*budget) return HENKA_ERROR_LIMIT;
        --*budget;
        bool has_u=false,has_v=false;
        for (size_t k=0;k<3U;++k)
        {
            has_u|=indices[i+k]==u;
            has_v|=indices[i+k]==v;
        }
        if (has_u && has_v)
        {
            if (neighbor!=UINT32_MAX) return HENKA_SUCCESS;
            neighbor=i;
        }
    }
    if (neighbor==UINT32_MAX) return HENKA_SUCCESS;
    double other[3][3];
    if (!henka_physics_triangle_mesh_world_triangle(mesh,neighbor,other))
        return HENKA_ERROR_NUMERIC_RANGE;
    double e[3],left[3],right[3],face[3],adjacent[3];
    size_t third=SIZE_MAX;
    for (size_t i=0;i<3U;++i)
        if (indices[neighbor+i]!=u && indices[neighbor+i]!=v) third=i;
    if (third==SIZE_MAX) return HENKA_SUCCESS;
    for (size_t k=0;k<3U;++k)
    {
        e[k]=triangle[(edge+1U)%3U][k]-triangle[edge][k];
        left[k]=triangle[(edge+2U)%3U][k]-triangle[edge][k];
        right[k]=other[third][k]-triangle[edge][k];
    }
    physics_ccd_cross(e,left,face);
    physics_ccd_cross(e,right,adjacent);
    const double f=hypot(hypot(face[0],face[1]),face[2]);
    const double g=hypot(hypot(adjacent[0],adjacent[1]),adjacent[2]);
    if (!(f>0) || !(g>0) || !isfinite(f) || !isfinite(g)) return HENKA_SUCCESS;
    for (size_t k=0;k<3U;++k) {face[k]/=f;adjacent[k]/=g;}
    /* Opposite sides of the shared edge, essentially identical planes.
     * Do not weld a fold or overlapping triangles. */
    if (physics_ccd_dot(face,adjacent)>-1+1e-12 ||
        fabs(physics_ccd_dot(face,right))>1e-8) return HENKA_SUCCESS;
    const double delta[3]={0,0,0};
    bool hit;
    double fraction,n[3],p[3],penetration;
    const henka_result cast=physics_ccd_round_triangle(shape,(const double (*)[3])other,delta,
        PHYSICS_MESH_CONTACT_SKIN,&hit,&fraction,n,p,&penetration);
    if (cast!=HENKA_SUCCESS || !hit) return cast;
    if (fabs(physics_ccd_dot(face,n))<1-1e-12) return HENKA_SUCCESS;
    /* Require the replacement witness to lie strictly inside the
     * neighboring triangle, away from its own exterior edges. */
    double ab[3],ac[3],ap[3];
    for (size_t k=0;k<3U;++k)
    {
        ab[k]=other[1][k]-other[0][k];ac[k]=other[2][k]-other[0][k];
        ap[k]=p[k]-other[0][k];
    }
    const double aa=physics_ccd_dot(ab,ab),bb=physics_ccd_dot(ac,ac);
    const double c=physics_ccd_dot(ab,ac),d=physics_ccd_dot(ap,ab),h=physics_ccd_dot(ap,ac);
    const double det=aa*bb-c*c;
    if (!(det>0) || !isfinite(det)) return HENKA_SUCCESS;
    const double x=(bb*d-c*h)/det,y=(aa*h-c*d)/det;
    *redundant=x>1e-6 && y>1e-6 && x+y<1-1e-6;
    return HENKA_SUCCESS;
}

static henka_result physics_mesh_round_group(const henka_physics_body_state* body,
    const henka_physics_body_state* mesh,const physics_ccd_shape* shape,
    const double triangle[3][3],bool reverse,uint32_t index,size_t* budget,
    bool suppress_seams,physics_contact_groups* groups)
{
    for (size_t i=0;i<3U;++i)
    {
        const double lo=fmin(triangle[0][i],fmin(triangle[1][i],triangle[2][i]));
        const double hi=fmax(triangle[0][i],fmax(triangle[1][i],triangle[2][i]));
        const double reach=shape->extent[i]+shape->radius+PHYSICS_MESH_CONTACT_SKIN;
        if (lo>shape->center[i]+reach || hi<shape->center[i]-reach) return HENKA_SUCCESS;
        if (DBL_EPSILON*fabs(shape->center[i])>shape->radius*0.000001)
            return HENKA_ERROR_NUMERIC_RANGE;
    }
    const double delta[3]={0,0,0};
    bool hit;
    double fraction,normal[3],point[3],penetration;
    const henka_result cast=physics_ccd_round_triangle(shape,triangle,delta,
        PHYSICS_MESH_CONTACT_SKIN,&hit,&fraction,normal,point,&penetration);
    if (cast!=HENKA_SUCCESS || !hit) return cast;
    if (suppress_seams)
    {
        bool redundant;
        const henka_result seam=physics_mesh_redundant_sphere_edge(mesh,shape,index,
            triangle,normal,point,budget,&redundant);
        if (seam!=HENKA_SUCCESS || redundant) return seam;
    }
    if (reverse)
        for (size_t i=0;i<3U;++i) normal[i]=-normal[i];
    henka_physics_contact witness;
    const henka_result built=physics_obb_contact(reverse?mesh:body,reverse?body:mesh,
        normal,point,penetration,&witness);
    if (built!=HENKA_SUCCESS) return built;
    const physics_contact_patch empty={0};
    return physics_contact_groups_offer(groups,&witness,&empty);
}

static henka_result physics_mesh_contact_groups(const henka_physics_body_state* a,
    const henka_physics_body_state* b,size_t* budget,bool suppress_seams,physics_contact_groups* groups)
{
    groups->count=0;
    const bool reverse=a->collider.shape==HENKA_PHYSICS_SHAPE_TRIANGLE_MESH;
    const henka_physics_body_state* mesh=reverse?a:b;
    const henka_physics_body_state* body=reverse?b:a;
    if (mesh->collider.shape!=HENKA_PHYSICS_SHAPE_TRIANGLE_MESH ||
        mesh->type!=HENKA_PHYSICS_BODY_STATIC) return HENKA_ERROR_INVALID_STATE;
    const size_t count=body->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND?
        body->collider.data.compound.count:1U;
    for (size_t i=0;i<count;++i)
    {
        henka_physics_body_state child;
        if (!physics_compound_child(body,i,&child)) return HENKA_ERROR_NUMERIC_RANGE;
        const bool is_box=physics_patch_box_shape(child.collider.shape);
        physics_obb box;
        physics_ccd_shape round;
        if (is_box)
        {
            if (!physics_obb_build(&child,&box)) return HENKA_ERROR_NUMERIC_RANGE;
        }
        else if (!physics_ccd_primitive(&child,&round) || round.radius<=0)
            return HENKA_ERROR_INVALID_STATE;
        for (uint32_t t=0;t<mesh->collider.data.triangle_mesh.index_count;t+=3U)
        {
            if (!*budget) return HENKA_ERROR_LIMIT;
            --*budget;
            double triangle[3][3];
            if (!henka_physics_triangle_mesh_world_triangle(mesh,t,triangle))
                return HENKA_ERROR_NUMERIC_RANGE;
            const henka_result r=is_box?
                physics_mesh_box_group(&child,mesh,&box,(const double (*)[3])triangle,reverse,groups):
                physics_mesh_round_group(&child,mesh,&round,(const double (*)[3])triangle,reverse,t,budget,suppress_seams,groups);
            if (r!=HENKA_SUCCESS) return r;
        }
    }
    return physics_contact_groups_finalize(groups);
}
