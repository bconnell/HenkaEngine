/* Automatic bounded convex chart atlas. All projection and packing
 * calculations use double precision; final UVs are published together. */
#define UV_AUTO_MAX_FACES 4096U
#define UV_AUTO_MAX_CORNERS 32768U
#define UV_AUTO_MAX_FACE_CORNERS 64U
#define UV_AUTO_MAX_OVERLAP_WORK 4194304U

typedef struct uv_auto_point { double x,y; } uv_auto_point;
typedef struct uv_auto_face
{
    henka_authoring_face_id id;
    size_t start,count,chart;
    double normal[3],origin[3],extent;
    uv_auto_point min,max;
} uv_auto_face;
typedef struct uv_auto_chart
{
    size_t id;
    double origin[3],u[3],v[3],normal[3];
    uv_auto_point min,max,packed;
} uv_auto_chart;
typedef struct uv_auto_order
{
    size_t index;
    double width,height;
} uv_auto_order;

static double uv_auto_dot(const double a[3],const double b[3])
{return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
static void uv_auto_cross(const double a[3],const double b[3],double out[3])
{
    out[0]=a[1]*b[2]-a[2]*b[1];out[1]=a[2]*b[0]-a[0]*b[2];out[2]=a[0]*b[1]-a[1]*b[0];
}
static bool uv_auto_normalize(double a[3])
{
    const double length=hypot(hypot(a[0],a[1]),a[2]);
    if (!(length>0) || !isfinite(length)) return false;
    for (size_t k=0;k<3U;++k) a[k]/=length;
    return true;
}
static void uv_auto_relative(henka_vec3 p,const double origin[3],double out[3])
{
    out[0]=(double)p.x-origin[0];out[1]=(double)p.y-origin[1];out[2]=(double)p.z-origin[2];
}

static bool uv_auto_prepare_face(const henka_authoring_mesh* mesh,uv_auto_face* f)
{
    const henka_authoring_face* face=henka_authoring_mesh_get_face(mesh,f->id);
    const henka_vec3 first=henka_authoring_mesh_get_vertex(mesh,face->vertices[0])->position;
    f->origin[0]=first.x;f->origin[1]=first.y;f->origin[2]=first.z;
    for (size_t i=1U;i+1U<f->count;++i)
    {
        double a[3],b[3],cross[3];
        uv_auto_relative(henka_authoring_mesh_get_vertex(mesh,face->vertices[i])->position,f->origin,a);
        uv_auto_relative(henka_authoring_mesh_get_vertex(mesh,face->vertices[i+1U])->position,f->origin,b);
        uv_auto_cross(a,b,cross);
        for (size_t k=0;k<3U;++k)
        {
            f->normal[k]+=cross[k];
            f->extent=fmax(f->extent,fmax(fabs(a[k]),fabs(b[k])));
        }
    }
    return f->extent>0 && uv_auto_normalize(f->normal);
}

static bool uv_auto_basis(const uv_auto_face* seed,uv_auto_chart* chart)
{
    size_t axis=0;
    for (size_t k=1;k<3U;++k) if (fabs(seed->normal[k])<fabs(seed->normal[axis])) axis=k;
    double reference[3]={0};reference[axis]=1;
    for (size_t k=0;k<3U;++k)
    {
        chart->normal[k]=seed->normal[k];chart->origin[k]=seed->origin[k];
    }
    uv_auto_cross(reference,chart->normal,chart->u);
    if (!uv_auto_normalize(chart->u)) return false;
    uv_auto_cross(chart->normal,chart->u,chart->v);
    return uv_auto_normalize(chart->v);
}

static double uv_auto_turn(uv_auto_point a,uv_auto_point b,uv_auto_point c)
{return (b.x-a.x)*(c.y-b.y)-(b.y-a.y)*(c.x-b.x);}

/* Convex, positive-winding projected polygons only. Nonplanar convex
 * polygons may form individual projected charts, but are never joined
 * to a coplanar neighbor based on an approximate face normal alone. */
static bool uv_auto_project(const henka_authoring_mesh* mesh,uv_auto_face* f,
    const uv_auto_chart* chart,uv_auto_point* points,bool require_plane)
{
    const henka_authoring_face* face=henka_authoring_mesh_get_face(mesh,f->id);
    uv_auto_point* p=points+f->start;
    f->min=(uv_auto_point){DBL_MAX,DBL_MAX};f->max=(uv_auto_point){-DBL_MAX,-DBL_MAX};
    for (size_t i=0;i<f->count;++i)
    {
        double relative[3];
        uv_auto_relative(henka_authoring_mesh_get_vertex(mesh,face->vertices[i])->position,chart->origin,relative);
        if (require_plane && fabs(uv_auto_dot(relative,chart->normal))>f->extent*1e-8) return false;
        p[i]=(uv_auto_point){uv_auto_dot(relative,chart->u),uv_auto_dot(relative,chart->v)};
        if (!isfinite(p[i].x) || !isfinite(p[i].y)) return false;
        f->min.x=fmin(f->min.x,p[i].x);f->min.y=fmin(f->min.y,p[i].y);
        f->max.x=fmax(f->max.x,p[i].x);f->max.y=fmax(f->max.y,p[i].y);
    }
    const double extent=fmax(f->max.x-f->min.x,f->max.y-f->min.y);
    if (!(extent>0)) return false;
    /* Every other vertex must lie strictly on the interior side of
     * each oriented edge. This also rejects stars and self-intersections. */
    const double tolerance=extent*extent*1e-12;
    for (size_t i=0;i<f->count;++i)
        for (size_t j=0;j<f->count;++j)
        {
            const size_t next=(i+1U)%f->count;
            if (j==i || j==next) continue;
            if (uv_auto_turn(p[i],p[next],p[j])<=tolerance) return false;
        }
    return true;
}

static bool uv_auto_winding_opposes(const henka_authoring_face* a,
    const henka_authoring_face* b,henka_authoring_edge_id edge)
{
    size_t x=0,y=0;
    while (x<a->corner_count && a->edges[x]!=edge) ++x;
    while (y<b->corner_count && b->edges[y]!=edge) ++y;
    return x<a->corner_count && y<b->corner_count &&
        a->vertices[x]==b->vertices[(y+1U)%b->corner_count] &&
        b->vertices[y]==a->vertices[(x+1U)%a->corner_count];
}

/* Convex separating-axis test. Shared boundaries are allowed. Any
 * positive-area overlap forces a new chart. Work is explicitly bounded. */
static henka_result uv_auto_overlap(const uv_auto_face* a,const uv_auto_face* b,
    const uv_auto_point* points,size_t* budget,bool* overlap)
{
    *overlap=false;
    if (a->max.x<=b->min.x || b->max.x<=a->min.x ||
        a->max.y<=b->min.y || b->max.y<=a->min.y) return HENKA_SUCCESS;
    const uv_auto_face* faces[2]={a,b};
    for (size_t k=0;k<2U;++k)
    {
        const uv_auto_face* face=faces[k];
        const uv_auto_point* p=points+face->start;
        for (size_t i=0;i<face->count;++i)
        {
            const size_t cost=a->count+b->count;
            if (*budget<cost) return HENKA_ERROR_LIMIT;
            *budget-=cost;
            const uv_auto_point q=p[(i+1U)%face->count];
            const double x=-(q.y-p[i].y),y=q.x-p[i].x;
            double low[2]={DBL_MAX,DBL_MAX},high[2]={-DBL_MAX,-DBL_MAX};
            for (size_t j=0;j<2U;++j)
            {
                const uv_auto_face* f=faces[j];
                for (size_t n=0;n<f->count;++n)
                {
                    const uv_auto_point v=points[f->start+n];
                    const double value=(v.x-p[i].x)*x+(v.y-p[i].y)*y;
                    low[j]=fmin(low[j],value);high[j]=fmax(high[j],value);
                }
            }
            if (high[0]<=low[1] || high[1]<=low[0]) return HENKA_SUCCESS;
        }
    }
    *overlap=true;
    return HENKA_SUCCESS;
}

static void uv_auto_expand(uv_auto_chart* chart,const uv_auto_face* f)
{
    chart->min.x=fmin(chart->min.x,f->min.x);chart->min.y=fmin(chart->min.y,f->min.y);
    chart->max.x=fmax(chart->max.x,f->max.x);chart->max.y=fmax(chart->max.y,f->max.y);
}

static henka_result uv_auto_build_charts(const henka_authoring_mesh* mesh,
    uv_auto_face* faces,uv_auto_chart* charts,uv_auto_point* points,size_t* queue,
    const henka_authoring_mesh_desc d,size_t* out_count)
{
    size_t budget=UV_AUTO_MAX_OVERLAP_WORK,projection_budget=UV_AUTO_MAX_OVERLAP_WORK,chart_count=0;
    for (size_t i=0;i<d.max_faces;++i)
    {
        uv_auto_face* seed=&faces[i];
        if (!seed->id || seed->chart) continue;
        uv_auto_chart* chart=&charts[chart_count];
        chart->id=++chart_count;
        const size_t seed_cost=3U*seed->count*seed->count;
        if (projection_budget<seed_cost) return HENKA_ERROR_LIMIT;
        projection_budget-=seed_cost;
        if (!uv_auto_basis(seed,chart) || !uv_auto_project(mesh,seed,chart,points,false))
            return HENKA_ERROR_INVALID_ARGUMENT;
        chart->min=seed->min;chart->max=seed->max;seed->chart=chart->id;
        size_t used=1;queue[0]=i;
        /* A nonplanar seed is deliberately an individual chart. */
        if (!uv_auto_project(mesh,seed,chart,points,true))
        {
            if (!uv_auto_project(mesh,seed,chart,points,false)) return HENKA_ERROR_INVALID_ARGUMENT;
            continue;
        }
        for (size_t j=0;j<used;++j)
        {
            const henka_authoring_face* current=henka_authoring_mesh_get_face(mesh,faces[queue[j]].id);
            for (size_t k=0;k<current->corner_count;++k)
            {
                const henka_authoring_edge* edge=henka_authoring_mesh_get_edge(mesh,current->edges[k]);
                if (edge->face_count!=2U || edge->hard || edge->seam) continue;
                const henka_authoring_face_id other_id=edge->faces[0]==current->id?edge->faces[1]:edge->faces[0];
                size_t slot;
                if (henka_authoring_mesh_get_face_slot(mesh,other_id,&slot)!=HENKA_SUCCESS)
                    return HENKA_ERROR_INVALID_STATE;
                uv_auto_face* other=&faces[slot];
                const henka_authoring_face* neighbor=henka_authoring_mesh_get_face(mesh,other_id);
                if (other->chart || current->material_region!=neighbor->material_region ||
                    !uv_auto_winding_opposes(current,neighbor,edge->id) ||
                    uv_auto_dot(other->normal,chart->normal)<1-1e-10) continue;
                const size_t cost=other->count*other->count;
                if (projection_budget<cost) return HENKA_ERROR_LIMIT;
                projection_budget-=cost;
                if (!uv_auto_project(mesh,other,chart,points,true)) continue;
                bool overlap=false;
                for (size_t n=0;n<used && !overlap;++n)
                {
                    if (!budget) return HENKA_ERROR_LIMIT;
                    --budget;
                    const henka_result r=uv_auto_overlap(other,&faces[queue[n]],points,&budget,&overlap);
                    if (r!=HENKA_SUCCESS) return r;
                }
                if (overlap) continue;
                other->chart=chart->id;queue[used++]=slot;uv_auto_expand(chart,other);
            }
        }
    }
    *out_count=chart_count;
    return HENKA_SUCCESS;
}

static int uv_auto_order_compare(const void* left,const void* right)
{
    const uv_auto_order* a=left,*b=right;
    if (a->height!=b->height) return a->height>b->height?-1:1;
    if (a->width!=b->width) return a->width>b->width?-1:1;
    return a->index<b->index?-1:a->index>b->index?1:0;
}

static bool uv_auto_shelf(uv_auto_chart* charts,const uv_auto_order* order,size_t count,
    double padding,double scale,bool commit)
{
    double x=0,y=0,row_height=0;
    for (size_t i=0;i<count;++i)
    {
        const double w=order[i].width*scale+2*padding,h=order[i].height*scale+2*padding;
        if (w>1 || h>1 || !isfinite(w) || !isfinite(h)) return false;
        if (x+w>1)
        {
            y+=row_height;x=0;row_height=0;
        }
        if (y+h>1) return false;
        if (commit) charts[order[i].index].packed=(uv_auto_point){x+padding,y+padding};
        x+=w;row_height=fmax(row_height,h);
    }
    return true;
}

static henka_result uv_auto_pack(uv_auto_chart* charts,size_t count,float padding,double* out_scale)
{
    uv_auto_order* order=henka_calloc(count,sizeof(*order));
    if (!order) return HENKA_ERROR_OUT_OF_MEMORY;
    double max_extent=0;
    for (size_t i=0;i<count;++i)
    {
        order[i]=(uv_auto_order){i,charts[i].max.x-charts[i].min.x,charts[i].max.y-charts[i].min.y};
        max_extent=fmax(max_extent,fmax(order[i].width,order[i].height));
    }
    qsort(order,count,sizeof(*order),uv_auto_order_compare);
    double low=0,high=(1-2*(double)padding)/max_extent;
    for (size_t step=0;step<40U;++step)
    {
        const double middle=(low+high)*0.5;
        if (uv_auto_shelf(charts,order,count,padding,middle,false)) low=middle;
        else high=middle;
    }
    const bool valid=low>0 && uv_auto_shelf(charts,order,count,padding,low,true);
    henka_free(order);
    if (!valid) return HENKA_ERROR_LIMIT;
    *out_scale=low;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_unwrap_auto(
    henka_authoring_mesh* mesh,float padding,henka_authoring_uv_atlas_report* out_report)
{
    if (out_report) *out_report=(henka_authoring_uv_atlas_report){0};
    if (!mesh || !isfinite(padding) || padding<1e-6f || padding>=0.5f ||
        !henka_authoring_mesh_validate(mesh)) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(mesh);
    const henka_authoring_mesh_counts c=henka_authoring_mesh_get_counts(mesh);
    if (!c.faces) return HENKA_ERROR_INVALID_ARGUMENT;
    if (c.faces>UV_AUTO_MAX_FACES) return HENKA_ERROR_LIMIT;
    size_t corners=0;
    for (size_t i=0;i<d.max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const size_t n=henka_authoring_mesh_get_face(mesh,id)->corner_count;
        if (n>UV_AUTO_MAX_FACE_CORNERS || !henka_checked_size_add(corners,n,&corners) ||
            corners>UV_AUTO_MAX_CORNERS) return HENKA_ERROR_LIMIT;
    }
    uv_auto_face* faces=henka_calloc(d.max_faces,sizeof(*faces));
    uv_auto_chart* charts=henka_calloc(c.faces,sizeof(*charts));
    uv_auto_point* points=henka_calloc(corners,sizeof(*points));
    size_t* queue=henka_calloc(c.faces,sizeof(*queue));
    henka_result r=faces && charts && points && queue?HENKA_SUCCESS:HENKA_ERROR_OUT_OF_MEMORY;
    size_t cursor=0,chart_count=0,seams=0;
    double scale=0;
    for (size_t i=0;i<d.max_faces && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        uv_auto_face* f=&faces[i];
        f->id=id;f->start=cursor;f->count=henka_authoring_mesh_get_face(mesh,id)->corner_count;
        cursor+=f->count;
        if (!uv_auto_prepare_face(mesh,f)) r=HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (r==HENKA_SUCCESS) r=uv_auto_build_charts(mesh,faces,charts,points,queue,d,&chart_count);
    if (r==HENKA_SUCCESS) r=uv_auto_pack(charts,chart_count,padding,&scale);
    henka_authoring_mesh* candidate=NULL;
    if (r==HENKA_SUCCESS) r=henka_authoring_mesh_clone(mesh,&candidate);
    for (size_t i=0;i<d.max_faces && r==HENKA_SUCCESS;++i)
    {
        uv_auto_face* f=&faces[i];
        if (!f->id) continue;
        f->min=(uv_auto_point){DBL_MAX,DBL_MAX};f->max=(uv_auto_point){-DBL_MAX,-DBL_MAX};
        const uv_auto_chart* chart=&charts[f->chart-1U];
        uv_auto_point packed[UV_AUTO_MAX_FACE_CORNERS];
        for (size_t j=0;j<f->count && r==HENKA_SUCCESS;++j)
        {
            const uv_auto_point p=points[f->start+j];
            const double x=chart->packed.x+(p.x-chart->min.x)*scale;
            const double y=chart->packed.y+(p.y-chart->min.y)*scale;
            const henka_vec2 uv={(float)x,(float)y};
            if (!uv_finite_vec2(uv) || uv.x<0 || uv.x>1 || uv.y<0 || uv.y>1)
            {r=HENKA_ERROR_NUMERIC_RANGE;break;}
            packed[j]=(uv_auto_point){uv.x,uv.y};
            points[f->start+j]=packed[j];
            f->min.x=fmin(f->min.x,uv.x);f->min.y=fmin(f->min.y,uv.y);
            f->max.x=fmax(f->max.x,uv.x);f->max.y=fmax(f->max.y,uv.y);
            r=henka_authoring_mesh_set_face_corner_uv(candidate,f->id,j,uv);
        }
        /* Reject collapsed packed faces rather than publishing a chart
         * whose float representation has lost valid area. */
        for (size_t j=0;j<f->count && r==HENKA_SUCCESS;++j)
            for (size_t k=0;k<f->count;++k)
            {
                const size_t next=(j+1U)%f->count;
                if (k!=j && k!=next && uv_auto_turn(packed[j],packed[next],packed[k])<=0)
                {r=HENKA_ERROR_NUMERIC_RANGE;break;}
            }
    }
    /* Recheck the actual binary32 packed coordinates, not only the
     * double-precision projection. If rounding introduces overlap in
     * a chart, reject publication. Across charts the positive minimum
     * padding exceeds unit-square binary32 rounding error. */
    size_t final_budget=UV_AUTO_MAX_OVERLAP_WORK;
    for (size_t i=0;i<d.max_faces && r==HENKA_SUCCESS;++i)
    {
        if (!faces[i].id) continue;
        for (size_t j=0;j<i && r==HENKA_SUCCESS;++j)
        {
            if (!faces[j].id || faces[j].chart!=faces[i].chart) continue;
            if (!final_budget) {r=HENKA_ERROR_LIMIT;break;}
            --final_budget;
            bool overlap=false;
            r=uv_auto_overlap(&faces[i],&faces[j],points,&final_budget,&overlap);
            if (r==HENKA_SUCCESS && overlap) r=HENKA_ERROR_NUMERIC_RANGE;
        }
    }
    for (size_t i=0;i<d.max_edges && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_edge* edge=henka_authoring_mesh_get_edge(mesh,id);
        if (edge->face_count!=2U) continue;
        size_t a,b;
        if (henka_authoring_mesh_get_face_slot(mesh,edge->faces[0],&a)!=HENKA_SUCCESS ||
            henka_authoring_mesh_get_face_slot(mesh,edge->faces[1],&b)!=HENKA_SUCCESS)
        {r=HENKA_ERROR_INVALID_STATE;break;}
        if (faces[a].chart!=faces[b].chart)
        {
            if (!edge->seam) ++seams;
            r=henka_authoring_mesh_set_edge_seam(candidate,id,true);
        }
    }
    if (r==HENKA_SUCCESS)
    {
        r=uv_commit(mesh,candidate);candidate=NULL;
        if (r==HENKA_SUCCESS && out_report)
            *out_report=(henka_authoring_uv_atlas_report){chart_count,seams,scale};
    }
    henka_authoring_mesh_destroy(candidate);
    henka_free(queue);henka_free(points);henka_free(charts);henka_free(faces);
    return r;
}
