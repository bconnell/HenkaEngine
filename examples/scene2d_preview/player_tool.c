#include <henka/scene_document2d.h>
#include <errno.h>
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool parse_uint(const char* text,uint64_t max,uint64_t* out)
{
    uint64_t n=0U;
    if (!text || !*text) return false;
    for (size_t i=0U;text[i];++i)
    {
        if (i>=20U || text[i]<'0' || text[i]>'9') return false;
        const uint64_t d=(uint64_t)(text[i]-'0');
        if (d>max || n>(max-d)/10U) return false;
        n=n*10U+d;
    }
    *out=n;return true;
}

static bool parse_real(const char* text,float* out)
{
    if (!text || !*text || strlen(text)>48U) return false;
    for (size_t i=0U;text[i];++i)
        if ((text[i]<'0' || text[i]>'9') && text[i]!='.' && text[i]!='-' && text[i]!='+' &&
            text[i]!='e' && text[i]!='E') return false;
    char* end=NULL;
    errno=0;
    const float v=strtof(text,&end);
    if (errno || end==text || *end || !isfinite(v)) return false;
    *out=v;return true;
}

static void usage(void)
{
    fputs("Usage: henka_player2d_tool <root> <scene.hscene> inspect\n"
        "  henka_player2d_tool <root> <scene.hscene> remove <object-id>\n"
        "  henka_player2d_tool <root> <scene.hscene> configure <object-id> <platformer|topdown>\n"
        "    <half-x> <half-y> <speed> <acceleration> <gravity> <jump-speed> <terminal-speed>\n"
        "    <collision-mask> <coyote-ticks> <buffer-ticks> <follow|fixed> [<graph.hag2> <initial-state>]\n"
        "  camera <object-id> <dead-x> <dead-y> <lookahead> <response> [bounds <min-x> <min-y> <max-x> <max-y>] [pixel <ppu> <zoom>]\n"
        "  camera-default <object-id>\n"
        "  physics-check | physics-world <player-id> <initial.h2pw> <layer> <friction>\n"
        "  physics-off <player-id> (clears all coupling layers, preserves assets)\n"
        "  controller <object-id> <platformer|topdown> <half-x> <half-y> <speed> <acceleration>\n"
        "    <gravity> <jump-speed> <terminal-speed> <mask> <coyote> <buffer> <layer> <friction>\n"
        "  controller-off <object-id>\n"
        "  parallax <object-id> <factor-x> <factor-y> | parallax-off <object-id>\n"
        "  repeat <object-id> <x|y|both|none>\n"
        "  group-add <name> <x> <y>\n"
        "  ambient <object-id> <r> <g> <b> <min-layer> <max-layer>\n"
        "  point <object-id> <r> <g> <b> <min-layer> <max-layer> <radius> <intensity> <shadow-mask>\n"
        "  blocker <object-id> <half-x> <half-y> <mask> | light-off <object-id>\n"
        "  particles <object-id> <seed> <delay> <interval> <burst> <lifetime> <duration>\n"
        "    <vx-min> <vy-min> <vx-max> <vy-max> <ax> <ay> <scale-start> <scale-end> <alpha-end> <spin-min> <spin-max>\n"
        "  particles-off <object-id>\n"
        "  particle-blend <object-id> <alpha|additive>\n"
        "  particle-event <object-id> <auto|tile|graph> [<layer-or-state-id>]\n"
        "  animate <object-id> <graph.hag2> <initial-state> <flags> | animation-off <object-id>\n",stderr);
}

static void inspect(const henka_scene_document* doc)
{
    const size_t count=henka_scene_document_get_object_count(doc);
    for (size_t i=0U;i<count;++i)
    {
        henka_scene_document_object o;
        if (henka_scene_document_get_object_at(doc,i,&o)!=HENKA_SUCCESS) continue;
        if (!o.sprite2d.enabled)
        {
            if (o.source.kind==HENKA_SCENE_DOCUMENT_SOURCE_NONE && !o.tilemap2d.enabled)
            {
                const henka_scene_document_light2d* l=&o.light2d;
                printf("Group %llu: %s\n",(unsigned long long)o.id,o.name);
                if (l->kind==HENKA_DOCUMENT_LIGHT2D_AMBIENT || l->kind==HENKA_DOCUMENT_LIGHT2D_POINT)
                {
                    printf("  %s color %.9g %.9g %.9g layers %ld %ld\n",
                        l->kind==HENKA_DOCUMENT_LIGHT2D_AMBIENT?"ambient":"point",(double)l->color.x,
                        (double)l->color.y,(double)l->color.z,(long)l->minimum_layer,(long)l->maximum_layer);
                    if (l->kind==HENKA_DOCUMENT_LIGHT2D_POINT)
                        printf("  radius %.9g intensity %.9g shadow-mask %lu\n",(double)l->radius,
                            (double)l->intensity,(unsigned long)l->mask);
                }
                else if (l->kind==HENKA_DOCUMENT_LIGHT2D_OCCLUDER)
                    printf("  blocker half %.9g %.9g mask %lu\n",(double)l->half.x,(double)l->half.y,(unsigned long)l->mask);
            }
            continue;
        }
        printf("Sprite %llu: %s%s\n",(unsigned long long)o.id,o.name,o.player2d.enabled?" [player]":"");
        if (o.parallax2d_enabled)
        {
            printf("  parallax %.9g %.9g\n",(double)o.parallax2d_factor.x,(double)o.parallax2d_factor.y);
            printf("  repeat %s\n",o.parallax2d_repeat_x?(o.parallax2d_repeat_y?"both":"x"):
                o.parallax2d_repeat_y?"y":"none");
        }
        if (o.particle2d_enabled)
        {
            const henka_particle2d_config* p=&o.particle2d;
            printf("  particles seed %llu delay %u interval %u burst %u lifetime %u duration %u\n",
                (unsigned long long)p->seed,(unsigned)p->delay_ticks,(unsigned)p->interval_ticks,
                (unsigned)p->burst_count,(unsigned)p->lifetime_ticks,(unsigned)p->duration_ticks);
            printf("  velocity %.9g %.9g to %.9g %.9g acceleration %.9g %.9g\n",
                (double)p->velocity_min.x,(double)p->velocity_min.y,(double)p->velocity_max.x,
                (double)p->velocity_max.y,(double)p->acceleration.x,(double)p->acceleration.y);
            printf("  scale %.9g %.9g end-alpha %.9g spin %.9g %.9g\n",(double)p->start_scale,
                (double)p->end_scale,(double)p->end_alpha,(double)p->spin_min,(double)p->spin_max);
            printf("  particle blend %s event %s %llu\n",p->additive?"additive":"alpha",
                o.particle2d_activation==HENKA_PARTICLE2D_TRIGGER_BEGIN?"tile":
                o.particle2d_activation==HENKA_PARTICLE2D_GRAPH_ENTRY?"graph":"auto",
                (unsigned long long)o.particle2d_event_id);
        }
        if (o.animation2d_enabled)
            printf("  animation graph %s initial %llu flags %lu\n",o.animation2d_path,
                (unsigned long long)o.animation2d_initial_state,(unsigned long)o.animation2d_flags);
        if (o.controller2d.enabled)
        {
            const henka_controller2d_config* c=&o.controller2d.config;
            printf("  controller %s half %.9g %.9g speed %.9g accel %.9g gravity %.9g jump %.9g terminal %.9g mask %lu coyote %u buffer %u layer %lu friction %.9g\n",
                c->mode==HENKA_CONTROLLER2D_PLATFORMER?"platformer":"topdown",(double)c->half.x,(double)c->half.y,
                (double)c->speed,(double)c->acceleration,(double)c->gravity,(double)c->jump_speed,(double)c->terminal_speed,
                (unsigned long)c->mask,(unsigned)c->coyote_ticks,(unsigned)c->buffer_ticks,
                (unsigned long)o.controller2d.collision_layer,(double)o.controller2d.collision_friction);
        }
        if (!o.player2d.enabled) continue;
        const henka_scene_document_player2d* p=&o.player2d;
        if (p->physics_world_path[0])
            printf("  initial world %s collision layer %lu friction %.9g\n",p->physics_world_path,
                (unsigned long)p->collision_layer,(double)p->collision_friction);
        const henka_controller2d_config* c=&p->controller;
        printf("  %s half %.9g %.9g speed %.9g acceleration %.9g gravity %.9g jump %.9g terminal %.9g\n",
            c->mode==HENKA_CONTROLLER2D_PLATFORMER?"platformer":"topdown",(double)c->half.x,(double)c->half.y,
            (double)c->speed,(double)c->acceleration,(double)c->gravity,(double)c->jump_speed,(double)c->terminal_speed);
        printf("  mask %lu coyote %u buffer %u camera %s graph %s state %llu\n",
            (unsigned long)c->mask,(unsigned)c->coyote_ticks,(unsigned)c->buffer_ticks,p->follow_camera?"follow":"fixed",
            p->animation_path[0]?p->animation_path:"(none)",(unsigned long long)p->initial_state);
        if (p->camera_profile_enabled)
        {
            const henka_camera2d_profile* v=&p->camera_profile;
            printf("  camera profile dead %.9g %.9g lookahead %.9g response %.9g\n",
                (double)v->follow.dead_zone.x,(double)v->follow.dead_zone.y,
                (double)v->follow.look_ahead_seconds,(double)v->follow.responsiveness);
            if (v->bounded)
                printf("  bounds %.9g %.9g %.9g %.9g\n",(double)v->bounds.minimum.x,
                    (double)v->bounds.minimum.y,(double)v->bounds.maximum.x,(double)v->bounds.maximum.y);
            if (v->pixel_aligned)
                printf("  pixel %.9g %u\n",(double)v->pixels_per_unit,(unsigned)v->integer_zoom);
        }
    }
}

static bool parse_controller_config(char** argv,henka_controller2d_config* c)
{
    if (strcmp(argv[5],"platformer")==0) c->mode=HENKA_CONTROLLER2D_PLATFORMER;
    else if (strcmp(argv[5],"topdown")==0) c->mode=HENKA_CONTROLLER2D_TOP_DOWN;
    else return false;
    uint64_t mask,coyote,buffer;
    if (!parse_real(argv[6],&c->half.x) || !parse_real(argv[7],&c->half.y) ||
        !parse_real(argv[8],&c->speed) || !parse_real(argv[9],&c->acceleration) ||
        !parse_real(argv[10],&c->gravity) || !parse_real(argv[11],&c->jump_speed) ||
        !parse_real(argv[12],&c->terminal_speed) || !parse_uint(argv[13],UINT32_MAX,&mask) ||
        !parse_uint(argv[14],120U,&coyote) || !parse_uint(argv[15],120U,&buffer)) return false;
    c->mask=(uint32_t)mask;c->coyote_ticks=(uint32_t)coyote;c->buffer_ticks=(uint32_t)buffer;
    return henka_controller2d_validate_config(c)==HENKA_SUCCESS;
}
static bool parse_player(int argc,char** argv,henka_scene_document_player2d* out)
{
    if (argc!=17 && argc!=19) return false;
    henka_scene_document_player2d p=*out;
    p.enabled=true;
    if (!parse_controller_config(argv,&p.controller)) return false;
    if (strcmp(argv[16],"follow")==0) p.follow_camera=true;
    else if (strcmp(argv[16],"fixed")==0) p.follow_camera=false;
    else return false;
    memset(p.animation_path,0,sizeof(p.animation_path));p.initial_state=0;
    if (argc==19)
    {
        const size_t length=strlen(argv[17]);
        if (!length || length>=sizeof(p.animation_path) || !parse_uint(argv[18],UINT64_MAX,&p.initial_state) ||
            !p.initial_state) return false;
        memcpy(p.animation_path,argv[17],length+1U);
    }
    *out=p;return true;
}

static bool parse_camera(int argc,char** argv,henka_scene_document_player2d* player)
{
    henka_camera2d_profile p={0};
    if (!player->enabled || argc<9 ||
        !parse_real(argv[5],&p.follow.dead_zone.x) || !parse_real(argv[6],&p.follow.dead_zone.y) ||
        !parse_real(argv[7],&p.follow.look_ahead_seconds) || !parse_real(argv[8],&p.follow.responsiveness))
        return false;
    for (int i=9;i<argc;)
    {
        if (strcmp(argv[i],"bounds")==0 && !p.bounded && argc-i>=5)
        {
            if (!parse_real(argv[i+1],&p.bounds.minimum.x) || !parse_real(argv[i+2],&p.bounds.minimum.y) ||
                !parse_real(argv[i+3],&p.bounds.maximum.x) || !parse_real(argv[i+4],&p.bounds.maximum.y)) return false;
            p.bounded=true;i+=5;
        }
        else if (strcmp(argv[i],"pixel")==0 && !p.pixel_aligned && argc-i>=3)
        {
            uint64_t zoom;
            if (!parse_real(argv[i+1],&p.pixels_per_unit) || !parse_uint(argv[i+2],64U,&zoom) || !zoom)
                return false;
            p.integer_zoom=(uint32_t)zoom;p.pixel_aligned=true;i+=3;
        }
        else return false;
    }
    if (henka_camera2d_validate_profile(&p)!=HENKA_SUCCESS) return false;
    player->camera_profile=p;player->camera_profile_enabled=true;
    return true;
}

static bool parse_layer(const char* text,int32_t* out)
{
    if (!text || !*text) return false;
    const bool negative=*text=='-';
    uint64_t n;
    if (!parse_uint(text+(negative?1U:0U),negative?UINT64_C(2147483648):INT32_MAX,&n)) return false;
    *out=(int32_t)(negative?-(int64_t)n:(int64_t)n);
    return true;
}

static bool parse_light(int argc,char** argv,henka_scene_document_light2d* out)
{
    henka_scene_document_light2d l={0};
    if (strcmp(argv[3],"ambient")==0 && argc==10) l.kind=HENKA_DOCUMENT_LIGHT2D_AMBIENT;
    else if (strcmp(argv[3],"point")==0 && argc==13) l.kind=HENKA_DOCUMENT_LIGHT2D_POINT;
    else if (strcmp(argv[3],"blocker")==0 && argc==8)
    {
        uint64_t mask;
        l.kind=HENKA_DOCUMENT_LIGHT2D_OCCLUDER;
        if (!parse_real(argv[5],&l.half.x) || !parse_real(argv[6],&l.half.y) ||
            !parse_uint(argv[7],UINT32_MAX,&mask) || !mask) return false;
        l.mask=(uint32_t)mask;*out=l;return true;
    }
    else return false;
    if (!parse_real(argv[5],&l.color.x) || !parse_real(argv[6],&l.color.y) || !parse_real(argv[7],&l.color.z) ||
        !parse_layer(argv[8],&l.minimum_layer) || !parse_layer(argv[9],&l.maximum_layer)) return false;
    if (l.kind==HENKA_DOCUMENT_LIGHT2D_POINT)
    {
        uint64_t mask;
        if (!parse_real(argv[10],&l.radius) || !parse_real(argv[11],&l.intensity) ||
            !parse_uint(argv[12],UINT32_MAX,&mask)) return false;
        l.mask=(uint32_t)mask;
    }
    *out=l;return true;
}

static bool parse_particles(int argc,char** argv,henka_particle2d_config* out)
{
    if (argc!=22) return false;
    henka_particle2d_config p={0};
    uint64_t delay,interval,burst,lifetime,duration;
    if (!parse_uint(argv[5],UINT64_MAX,&p.seed) || !parse_uint(argv[6],36000U,&delay) ||
        !parse_uint(argv[7],36000U,&interval) || !parse_uint(argv[8],HENKA_PARTICLE2D_MAX_LIVE,&burst) ||
        !parse_uint(argv[9],3600U,&lifetime) || !parse_uint(argv[10],36000U,&duration) ||
        !parse_real(argv[11],&p.velocity_min.x) || !parse_real(argv[12],&p.velocity_min.y) ||
        !parse_real(argv[13],&p.velocity_max.x) || !parse_real(argv[14],&p.velocity_max.y) ||
        !parse_real(argv[15],&p.acceleration.x) || !parse_real(argv[16],&p.acceleration.y) ||
        !parse_real(argv[17],&p.start_scale) || !parse_real(argv[18],&p.end_scale) ||
        !parse_real(argv[19],&p.end_alpha) || !parse_real(argv[20],&p.spin_min) ||
        !parse_real(argv[21],&p.spin_max)) return false;
    p.delay_ticks=(uint32_t)delay;p.interval_ticks=(uint32_t)interval;p.burst_count=(uint32_t)burst;
    p.lifetime_ticks=(uint32_t)lifetime;p.duration_ticks=(uint32_t)duration;
    size_t max;
    if (henka_particle2d_validate(&p,&max)!=HENKA_SUCCESS) return false;
    p.additive=out->additive;
    *out=p;return true;
}

static bool parse_particle_event(int argc,char** argv,henka_scene_document_object* o)
{
    if (!o->particle2d_enabled || (argc!=6 && argc!=7)) return false;
    henka_particle2d_activation activation;
    uint64_t id=0;
    if (strcmp(argv[5],"auto")==0 && argc==6) activation=HENKA_PARTICLE2D_AUTOSTART;
    else if (strcmp(argv[5],"tile")==0) activation=HENKA_PARTICLE2D_TRIGGER_BEGIN;
    else if (strcmp(argv[5],"graph")==0) activation=HENKA_PARTICLE2D_GRAPH_ENTRY;
    else return false;
    if (argc==7 && !parse_uint(argv[6],UINT64_MAX,&id)) return false;
    o->particle2d_activation=activation;o->particle2d_event_id=id;
    return true;
}

static henka_result validate_presentation_set(const henka_scene_document* doc)
{
    size_t ambient=0,points=0,blockers=0,emitters=0,actors=0;
    for (size_t i=0;i<henka_scene_document_get_object_count(doc);++i)
    {
        henka_scene_document_object o;
        henka_result r=henka_scene_document_get_object_at(doc,i,&o);
        if (r!=HENKA_SUCCESS) return r;
        ambient+=o.light2d.kind==HENKA_DOCUMENT_LIGHT2D_AMBIENT?1U:0U;
        points+=o.light2d.kind==HENKA_DOCUMENT_LIGHT2D_POINT?1U:0U;
        blockers+=o.light2d.kind==HENKA_DOCUMENT_LIGHT2D_OCCLUDER?1U:0U;
        emitters+=o.particle2d_enabled?1U:0U;
        actors+=o.animation2d_enabled?1U:0U;
        if (o.particle2d_enabled && o.particle2d_activation==HENKA_PARTICLE2D_TRIGGER_BEGIN && o.particle2d_event_id)
        {
            henka_scene_document_object layer;
            if (henka_scene_document_get_object(doc,o.particle2d_event_id,&layer)!=HENKA_SUCCESS || !layer.tilemap2d.enabled)
                return HENKA_ERROR_INVALID_STATE;
        }
    }
    if (ambient>1U || ((points || blockers) && !ambient)) return HENKA_ERROR_INVALID_STATE;
    if (points>HENKA_LIGHT2D_MAX_POINTS || blockers>HENKA_LIGHT2D_MAX_OCCLUDERS ||
        emitters>HENKA_SCENE_DOCUMENT2D_MAX_EMITTERS ||
        actors>HENKA_SCENE_DOCUMENT2D_MAX_ANIMATED_SPRITES) return HENKA_ERROR_LIMIT;
    return HENKA_SUCCESS;
}

static henka_result check_physics(const henka_scene_document* document,const char* root,bool print)
{
    henka_world2d* world=calloc(1U,sizeof(*world));
    if (!world) return HENKA_ERROR_OUT_OF_MEMORY;
    henka_world2d_config config;
    bool has_world=false;
    henka_result r=henka_scene_document2d_prepare_initial_physics(document,root,world,&config,&has_world);
    if (r==HENKA_SUCCESS && print)
        printf("Physics bindings valid: initial world %s; bodies %zu; joints %zu\n",
            has_world?"present":"absent",world->body_count,world->joint_count);
    free(world);
    return r;
}

int main(int argc,char** argv)
{
    if (!setlocale(LC_NUMERIC,"C") || argc<4 || !argv[1][0] || !argv[2][0]) {usage();return 2;}
    const char* root=argv[1];const char* path=argv[2];
    henka_scene_document *original=NULL,*candidate=NULL,*disk=NULL;
    henka_result r=henka_scene_document_create(&original);
    if (r==HENKA_SUCCESS) r=henka_scene_document_load_file(original,root,path);
    if (r!=HENKA_SUCCESS) goto cleanup;
    if (strcmp(argv[3],"inspect")==0 && argc==4) {inspect(original);goto cleanup;}
    if (strcmp(argv[3],"physics-check")==0 && argc==4) {r=check_physics(original,root,true);goto cleanup;}
    uint64_t id=0;
    henka_scene_document_object object=henka_scene_document_object_default();
    const bool add_group=strcmp(argv[3],"group-add")==0;
    const bool physics_switch=strcmp(argv[3],"physics-world")==0 || strcmp(argv[3],"physics-off")==0;
    if (add_group)
    {
        if (argc!=7 || !argv[4][0] || strlen(argv[4])>=sizeof(object.name) ||
            !parse_real(argv[5],&object.transform.position.x) ||
            !parse_real(argv[6],&object.transform.position.y) ||
            fabsf(object.transform.position.x)>1000000 || fabsf(object.transform.position.y)>1000000)
        {r=HENKA_ERROR_INVALID_ARGUMENT;goto cleanup;}
        memcpy(object.name,argv[4],strlen(argv[4])+1U);
    }
    else
    {
        if (argc<5 || !parse_uint(argv[4],UINT64_MAX,&id) || !id) {r=HENKA_ERROR_INVALID_ARGUMENT;goto cleanup;}
        r=henka_scene_document_get_object(original,id,&object);
        if (r!=HENKA_SUCCESS) goto cleanup;
    }
    if (add_group) {}
    else if (strcmp(argv[3],"remove")==0 && argc==5)
    {
        if (!object.player2d.enabled) {r=HENKA_ERROR_INVALID_STATE;goto cleanup;}
        object.player2d=(henka_scene_document_player2d){0};
    }
    else if (strcmp(argv[3],"configure")==0 && parse_player(argc,argv,&object.player2d))
    {
        const size_t count=henka_scene_document_get_object_count(original);
        for (size_t i=0U;i<count;++i)
        {
            henka_scene_document_object other;
            r=henka_scene_document_get_object_at(original,i,&other);
            if (r!=HENKA_SUCCESS) goto cleanup;
            if (other.parent_id==id || (other.id!=id && other.player2d.enabled))
            {r=HENKA_ERROR_INVALID_STATE;goto cleanup;}
        }
    }
    else if (strcmp(argv[3],"physics-world")==0 && argc==8 && object.player2d.enabled)
    {
        uint64_t layer;
        const size_t length=strlen(argv[5]);
        if (!length || length>=sizeof(object.player2d.physics_world_path) ||
            !parse_uint(argv[6],UINT32_MAX,&layer) ||
            !parse_real(argv[7],&object.player2d.collision_friction))
        {r=HENKA_ERROR_INVALID_ARGUMENT;goto cleanup;}
        memcpy(object.player2d.physics_world_path,argv[5],length+1U);
        object.player2d.collision_layer=(uint32_t)layer;
    }
    else if (strcmp(argv[3],"physics-off")==0 && argc==5 && object.player2d.enabled)
    {
        memset(object.player2d.physics_world_path,0,sizeof(object.player2d.physics_world_path));
        object.player2d.collision_layer=0;object.player2d.collision_friction=0;
    }
    else if (strcmp(argv[3],"controller")==0 && argc==18)
    {
        uint64_t layer;
        henka_scene_document_controller2d a={0};a.enabled=true;
        if (!parse_controller_config(argv,&a.config) || !parse_uint(argv[16],UINT32_MAX,&layer) ||
            !parse_real(argv[17],&a.collision_friction))
        {r=HENKA_ERROR_INVALID_ARGUMENT;goto cleanup;}
        a.collision_layer=(uint32_t)layer;object.controller2d=a;
    }
    else if (strcmp(argv[3],"controller-off")==0 && argc==5 && object.controller2d.enabled)
        object.controller2d=(henka_scene_document_controller2d){0};
    else if (strcmp(argv[3],"camera")==0 && parse_camera(argc,argv,&object.player2d)) {}
    else if (strcmp(argv[3],"camera-default")==0 && argc==5 && object.player2d.enabled)
    {
        object.player2d.camera_profile_enabled=false;
        object.player2d.camera_profile=(henka_camera2d_profile){0};
    }
    else if (strcmp(argv[3],"parallax")==0 && argc==7 && object.sprite2d.enabled &&
        parse_real(argv[5],&object.parallax2d_factor.x) && parse_real(argv[6],&object.parallax2d_factor.y))
        object.parallax2d_enabled=true;
    else if (strcmp(argv[3],"repeat")==0 && argc==6 && object.parallax2d_enabled)
    {
        if (strcmp(argv[5],"both")==0) {object.parallax2d_repeat_x=true;object.parallax2d_repeat_y=true;}
        else if (strcmp(argv[5],"x")==0) {object.parallax2d_repeat_x=true;object.parallax2d_repeat_y=false;}
        else if (strcmp(argv[5],"y")==0) {object.parallax2d_repeat_x=false;object.parallax2d_repeat_y=true;}
        else if (strcmp(argv[5],"none")==0) {object.parallax2d_repeat_x=false;object.parallax2d_repeat_y=false;}
        else {r=HENKA_ERROR_INVALID_ARGUMENT;goto cleanup;}
    }
    else if (strcmp(argv[3],"parallax-off")==0 && argc==5 && object.sprite2d.enabled)
    {
        object.parallax2d_enabled=false;object.parallax2d_factor=(henka_vec2){0};
    }
    else if (strcmp(argv[3],"animate")==0 && argc==8)
    {
        uint64_t flags;
        const size_t length=strlen(argv[5]);
        if (!length || length>=sizeof(object.animation2d_path) ||
            !parse_uint(argv[6],UINT64_MAX,&object.animation2d_initial_state) || !object.animation2d_initial_state ||
            !parse_uint(argv[7],UINT32_MAX,&flags)) {r=HENKA_ERROR_INVALID_ARGUMENT;goto cleanup;}
        memcpy(object.animation2d_path,argv[5],length+1U);
        object.animation2d_flags=(uint32_t)flags;object.animation2d_enabled=true;
    }
    else if (strcmp(argv[3],"animation-off")==0 && argc==5 && object.animation2d_enabled)
        object.animation2d_enabled=false;
    else if (strcmp(argv[3],"particles")==0 && parse_particles(argc,argv,&object.particle2d))
        object.particle2d_enabled=true;
    else if (strcmp(argv[3],"particle-event")==0 && parse_particle_event(argc,argv,&object)) {}
    else if (strcmp(argv[3],"particle-blend")==0 && argc==6 && object.particle2d_enabled &&
        (strcmp(argv[5],"alpha")==0 || strcmp(argv[5],"additive")==0))
        object.particle2d.additive=strcmp(argv[5],"additive")==0;
    else if (strcmp(argv[3],"particles-off")==0 && argc==5 && object.particle2d_enabled)
    {
        object.particle2d_enabled=false;object.particle2d=(henka_particle2d_config){0};
    }
    else if (strcmp(argv[3],"light-off")==0 && argc==5 && object.light2d.kind!=HENKA_DOCUMENT_LIGHT2D_NONE)
        object.light2d=(henka_scene_document_light2d){0};
    else if (parse_light(argc,argv,&object.light2d)) {}
    else {r=HENKA_ERROR_INVALID_ARGUMENT;goto cleanup;}
    r=henka_scene_document_create(&candidate);
    if (r==HENKA_SUCCESS) r=henka_scene_document_copy(candidate,original);
    if (r==HENKA_SUCCESS) r=add_group?henka_scene_document_add_object(candidate,&object,&id):
        henka_scene_document_set_object(candidate,&object);
    /* Coupling is a scene-wide opt-in. A switch is one transaction:
     * existing nonzero per-controller settings are retained when coupled;
     * newly coupled controllers inherit the selected default layer/friction.
     * Switching off clears all coupling settings, not the controller role. */
    if (r==HENKA_SUCCESS && physics_switch)
        for (size_t i=0;i<henka_scene_document_get_object_count(candidate);++i)
        {
            henka_scene_document_object other;
            r=henka_scene_document_get_object_at(candidate,i,&other);
            if (r!=HENKA_SUCCESS) break;
            if (!other.controller2d.enabled) continue;
            if (!object.player2d.collision_layer)
            {other.controller2d.collision_layer=0;other.controller2d.collision_friction=0;}
            else if (!other.controller2d.collision_layer)
            {
                other.controller2d.collision_layer=object.player2d.collision_layer;
                other.controller2d.collision_friction=object.player2d.collision_friction;
            }
            r=henka_scene_document_set_object(candidate,&other);
            if (r!=HENKA_SUCCESS) break;
        }
    if (r==HENKA_SUCCESS) r=validate_presentation_set(candidate);
    if (r==HENKA_SUCCESS) r=check_physics(candidate,root,false);
    bool equal=false;
    if (r==HENKA_SUCCESS) r=henka_scene_document_content_equal(original,candidate,&equal);
    if (r==HENKA_SUCCESS && !equal)
    {
        /* Compare the current canonical saved baseline before replacement.
         * This is a single-writer authoring operation, not an interprocess lock. */
        r=henka_scene_document_create(&disk);
        if (r==HENKA_SUCCESS) r=henka_scene_document_load_file(disk,root,path);
        if (r==HENKA_SUCCESS) r=henka_scene_document_content_equal(original,disk,&equal);
        if (r==HENKA_SUCCESS && !equal) r=HENKA_ERROR_INVALID_STATE;
        if (r==HENKA_SUCCESS) r=henka_scene_document_save_file(candidate,root,path);
    }
    if (r==HENKA_SUCCESS) inspect(candidate);
cleanup:
    henka_scene_document_destroy(disk);henka_scene_document_destroy(candidate);henka_scene_document_destroy(original);
    if (r!=HENKA_SUCCESS) fprintf(stderr,"Player authoring rejected: %s\n",henka_result_to_string(r));
    return r==HENKA_SUCCESS?0:1;
}
