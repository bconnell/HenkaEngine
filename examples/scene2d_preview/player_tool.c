#include <henka/scene_document.h>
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
        "  parallax <object-id> <factor-x> <factor-y> | parallax-off <object-id>\n"
        "  repeat <object-id> <x|y|both|none>\n",stderr);
}

static void inspect(const henka_scene_document* doc)
{
    const size_t count=henka_scene_document_get_object_count(doc);
    for (size_t i=0U;i<count;++i)
    {
        henka_scene_document_object o;
        if (henka_scene_document_get_object_at(doc,i,&o)!=HENKA_SUCCESS) continue;
        if (!o.sprite2d.enabled) continue;
        printf("Sprite %llu: %s%s\n",(unsigned long long)o.id,o.name,o.player2d.enabled?" [player]":"");
        if (o.parallax2d_enabled)
        {
            printf("  parallax %.9g %.9g\n",(double)o.parallax2d_factor.x,(double)o.parallax2d_factor.y);
            printf("  repeat %s\n",o.parallax2d_repeat_x?(o.parallax2d_repeat_y?"both":"x"):
                o.parallax2d_repeat_y?"y":"none");
        }
        if (!o.player2d.enabled) continue;
        const henka_scene_document_player2d* p=&o.player2d;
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

static bool parse_player(int argc,char** argv,henka_scene_document_player2d* out)
{
    if (argc!=17 && argc!=19) return false;
    henka_scene_document_player2d p={0};
    p.enabled=true;
    if (strcmp(argv[5],"platformer")==0) p.controller.mode=HENKA_CONTROLLER2D_PLATFORMER;
    else if (strcmp(argv[5],"topdown")==0) p.controller.mode=HENKA_CONTROLLER2D_TOP_DOWN;
    else return false;
    henka_controller2d_config* c=&p.controller;
    uint64_t mask,coyote,buffer;
    if (!parse_real(argv[6],&c->half.x) || !parse_real(argv[7],&c->half.y) ||
        !parse_real(argv[8],&c->speed) || !parse_real(argv[9],&c->acceleration) ||
        !parse_real(argv[10],&c->gravity) || !parse_real(argv[11],&c->jump_speed) ||
        !parse_real(argv[12],&c->terminal_speed) || !parse_uint(argv[13],UINT32_MAX,&mask) ||
        !parse_uint(argv[14],120U,&coyote) || !parse_uint(argv[15],120U,&buffer)) return false;
    c->mask=(uint32_t)mask;c->coyote_ticks=(uint32_t)coyote;c->buffer_ticks=(uint32_t)buffer;
    if (strcmp(argv[16],"follow")==0) p.follow_camera=true;
    else if (strcmp(argv[16],"fixed")!=0) return false;
    if (argc==19)
    {
        const size_t length=strlen(argv[17]);
        if (!length || length>=sizeof(p.animation_path) || !parse_uint(argv[18],UINT64_MAX,&p.initial_state) ||
            !p.initial_state) return false;
        memcpy(p.animation_path,argv[17],length+1U);
    }
    if (henka_controller2d_validate_config(c)!=HENKA_SUCCESS) return false;
    p.camera_profile_enabled=out->camera_profile_enabled;
    p.camera_profile=out->camera_profile;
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

int main(int argc,char** argv)
{
    if (!setlocale(LC_NUMERIC,"C") || argc<4 || !argv[1][0] || !argv[2][0]) {usage();return 2;}
    const char* root=argv[1];const char* path=argv[2];
    henka_scene_document *original=NULL,*candidate=NULL,*disk=NULL;
    henka_result r=henka_scene_document_create(&original);
    if (r==HENKA_SUCCESS) r=henka_scene_document_load_file(original,root,path);
    if (r!=HENKA_SUCCESS) goto cleanup;
    if (strcmp(argv[3],"inspect")==0 && argc==4) {inspect(original);goto cleanup;}
    uint64_t id;
    if (argc<5 || !parse_uint(argv[4],UINT64_MAX,&id) || !id) {r=HENKA_ERROR_INVALID_ARGUMENT;goto cleanup;}
    henka_scene_document_object object;
    r=henka_scene_document_get_object(original,id,&object);
    if (r!=HENKA_SUCCESS) goto cleanup;
    if (strcmp(argv[3],"remove")==0 && argc==5)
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
    else {r=HENKA_ERROR_INVALID_ARGUMENT;goto cleanup;}
    r=henka_scene_document_create(&candidate);
    if (r==HENKA_SUCCESS) r=henka_scene_document_copy(candidate,original);
    if (r==HENKA_SUCCESS) r=henka_scene_document_set_object(candidate,&object);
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
