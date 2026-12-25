/* BLAST.C */
/* Explosions, fire, smoke, dust and splashes, and the sparks and scraps of metal that fly
   out of them. WRECK.C decides where they are.

   All of it is made of puffs: round clouds that move with the air, grow and fade away.
   A puff of a flame turns into black smoke when it has cooled down, as burning fuel does.

   Like the other effects, it has its own random numbers and leaves the flight alone. */

#include <math.h>
#include <string.h>

#include <allegro.h>

#include "bool.h"
#include "objects/objects.h"
#include "vertigo.h"
#include "polygrap.h"
#include "carrier.h"
#include "config.h"
#include "map.h"
#include "mymath.h"
#include "effects.h"
#include "blast.h"

extern cartvektor viewfront, viewleft, viewtop, wind;
extern float      viewx, viewy, viewz, viewdist, scrnwidth, dtperframe, G;
extern int        xpixels, world;
extern short      groundtype;
extern PALETTE    verpal;
extern short      colortable[16][16];

/* In MYMATH.C and FLTMODEL.C */
cartvektor vplus(cartvektor a, cartvektor b);
cartvektor vminus(cartvektor a, cartvektor b);
cartvektor vkryds(cartvektor a, cartvektor b);
cartvektor svmult(float a, cartvektor b);
float atmospheric_density(float h);


typedef struct {
   float r, g, b;                /* 0 to 255 */
   } tint;

typedef struct {
   cartvektor     pos, speed;
   float          age, lifetime; /* In seconds */
   float          burning;       /* So long it is a flame, and smoke after that */
   float          radius, growth, swelling; /* At the beginning, how much is added, and how quickly */
   float          opacity;
   float          drag, rise;    /* How quickly the air takes it along, and how fast it goes up there */
   bool           falling;       /* Water does not float in the air, nor does the dust of the Moon */
   tint           color;         /* When it does not burn */
   unsigned short pattern;
   } puff;

typedef struct {
   cartvektor pos, speed;
   float      age, lifetime;
   } spark;

typedef struct {
   cartvektor pos, speed;
   cartvektor length, width;     /* From its middle to its edges */
   cartvektor axis;
   float      spin, drag;
   short      color;
   bool       resting;
   } scrap;

typedef struct {
   cartvektor     pos;
   float          radius, age;
   bool           foam;          /* On the sea. On the ground it is soot. */
   unsigned short pattern;
   } mark;

#define maxnpuffs  600
#define maxnsparks 220
#define maxnscraps 110
#define maxnmarks  10

static puff  puffs[maxnpuffs];
static spark sparks[maxnsparks];
static scrap scraps[maxnscraps];
static mark  marks[maxnmarks];
static int   npuffs=0, nsparks=0, nscraps=0, nmarks=0;

/* Everything is stored relative to this. Far from the center of the map, a float changes in
   steps of some cm, and slow smoke would not move at all. */
static cartvektor origin;

static cartvektor flash_pos;
static float      flash_size=0, flash_age=0;
#define flash_time 0.22

static cartvektor fire_pos;      /* The middle of all flames, and how much light they give */
static float      fire_light=0;


/* ---------- Tools ---------- */

static unsigned int random_state=1;

float chance(void)
/* From 0 to 1. Not rand(): see above. */
{
 random_state=random_state*1664525u+1013904223u;
 return((random_state >> 8)/16777216.0);
}



float between(float low, float high)
{
 return(low+(high-low)*chance());
}



cartvektor random_direction(void)
{
 float height=between(-1,1), angle=between(0,2*PI), level=sqrt(1-SQR(height));

 return(vektor(level*cos(angle),level*sin(angle),height));
}



cartvektor turned(cartvektor a, cartvektor axis, float angle)
/* The axis has the length 1 */
{
 float c=cos(angle);

 return(vplus(vplus(svmult(c,a),svmult(sin(angle),vkryds(axis,a))),
              svmult((1-c)*VPRIK(axis,a),axis)));
}



static float noise(unsigned int pattern, int number)
/* From -1 to 1, always the same one for the same puff */
{
 unsigned int n=pattern*7919u+number*104729u;

 n=(n ^ (n >> 13))*1274126177u;
 return(((n >> 8) & 0xFFFF)/32767.5-1);
}



static int how_many(float per_second)
/* In this frame */
{
 return((int)(per_second*dtperframe+chance()));
}



static bool on_airfield(cartvektor pos)
{
 return(world==EARTH && pos.x > 1050 && pos.x < 2650 && pos.y > -20 && pos.y < 150);
}



surface surface_below(cartvektor pos)
{
 surface below;
 float   deck=(world==EARTH) ? carrier_deck_alt(pos.x,pos.y) : 0;

 below.pos=pos;
 below.speed=vektor(0,0,0);

 /* Someone who is far below the deck is beside the ship, and not on it */
 if (deck > 0 && pos.z > deck-3) {
    below.pos.z=deck;
    below.normal=vektor(0,0,1);
    below.speed=get_carrier_speed(pos.x,pos.y);
    below.kind=DECK;
    return(below);
 }
 below.pos.z=roof_alt(pos.x,pos.y);
 if (below.pos.z > 0 && pos.z > below.pos.z-1.5) {
    below.normal=vektor(0,0,1);
    below.kind=HARD_GROUND;
    return(below);
 }
 below.pos.z=groundalt(pos.x,pos.y);
 below.normal=groundnorm(pos.x,pos.y);
 below.kind=LAND;
 if (world==MOON) below.kind=MOON_DUST;
 else if (groundtype!=0 && below.pos.z < 1e-3) below.kind=SEA;
 else if (on_airfield(pos)) below.kind=HARD_GROUND;
 return(below);
}



static cartvektor in_world(cartvektor local)
{
 return(vplus(origin,local));
}



static cartvektor to_local(cartvektor pos)
{
 extern unsigned long int ticks_8h;

 if (npuffs==0 && nsparks==0 && nscraps==0 && nmarks==0) {
    origin=pos;
    random_state+=ticks_8h;      /* No two explosions are the same */
 }
 return(vminus(pos,origin));
}


/* ---------- What they are made of ---------- */

static const tint soot_color ={ 36, 32, 29};
static const tint dust_color ={150,130,102};
static const tint stone_color={150,148,142};
static const tint moon_color ={128,127,124};
static const tint water_color={226,235,244};

static puff *new_puff(cartvektor pos, cartvektor speed, float radius, float growth, float lifetime, tint color)
{
 puff *p;
 int   i;

 pos=to_local(pos);
 if (npuffs < maxnpuffs) p=puffs+npuffs++;
 else {
    /* The one that is almost gone has to make room */
    p=puffs;
    for (i=1; i<npuffs; i++)
        if (puffs[i].age*p->lifetime > p->age*puffs[i].lifetime) p=puffs+i;
 }
 p->pos=pos;
 p->speed=speed;
 p->age=0;
 p->lifetime=lifetime;
 p->burning=0;
 p->radius=radius;
 p->growth=growth;
 p->swelling=0.3*lifetime;
 p->opacity=0.7;
 p->drag=1.5;
 p->rise=0;
 p->falling=false;
 p->color=color;
 p->pattern=(unsigned short)(65535*chance());
 return(p);
}



static float puff_radius(const puff *p)
{
 return(p->radius+p->growth*(1-exp(-p->age/p->swelling)));
}



static float heat_of(const puff *p)
{
 return(p->age < p->burning ? 1-p->age/p->burning : 0);
}



static cartvektor mostly_up(cartvektor direction, float height, float size)
/* An explosion on the ground can only go upwards */
{
 if (height < size && direction.z < 0) direction.z*=-0.7;
 return(direction);
}



float fireball_size(float fuel)
/* The radius in m, for so many kg of burning fuel. This rule comes from accidents with
   tanks: the size depends on the third root, as it needs a certain volume of air. */
{
 return(2.9*pow(fuel+1e-6,1/3.0));
}



void throw_sparks(cartvektor pos, cartvektor speed, float violence, int n)
{
 cartvektor local=to_local(pos);
 float      height=pos.z-surface_below(pos).pos.z;

 for (; n>0 && nsparks<maxnsparks; n--) {
     spark *s=sparks+nsparks++;

     s->pos  =local;
     s->speed=vplus(svmult(between(0.1,0.7),speed),
                    svmult(violence*between(0.3,1),mostly_up(random_direction(),height,5)));
     s->age=0;
     s->lifetime=between(0.5,2.2);
 }
}



void fireball(cartvektor pos, cartvektor speed, float size)
/* The clouds keep a part of the speed of the aircraft for a while, so that it gets longer
   in the direction of the flight */
{
 float height=pos.z-surface_below(pos).pos.z;
 float seconds=0.45+0.035*size;
 int   i, n=(int)limited(9+0.5*size,9,24);

 /* Out of the way of the clouds in the middle */
 throw_sparks(pos,speed,8+1.3*size,(int)limited(20+1.5*size,0,70));
 flash_pos=to_local(pos);
 flash_size=size;
 flash_age=0;

 for (i=0; i<n; i++) {
     cartvektor direction=mostly_up(random_direction(),height,size);
     cartvektor out=svmult(size*between(0.4,1.7),direction);
     puff      *p;

     if (world==MOON) {
        /* Nothing holds the gas together, and there is no air to burn soot with */
        p=new_puff(pos,vplus(svmult(0.5,speed),svmult(2.5,out)),0.2*size,1.1*size,between(0.3,0.7),soot_color);
        p->burning=1.5*p->lifetime;
        p->drag=0;
        p->opacity=0.4;
        continue;
     }
     p=new_puff(vplus(pos,svmult(0.12*size,direction)),vplus(svmult(between(0.1,0.6),speed),out),
                between(0.10,0.17)*size,between(0.20,0.36)*size,1,soot_color);
     p->burning =seconds*between(0.6,1.5);
     p->lifetime=p->burning+between(2.5,6.5)*(0.5+size/40);
     p->swelling=0.35*seconds;
     p->opacity =0.96;
     p->drag    =2.2;
     p->rise    =1.5+between(0.10,0.22)*size;
 }
}



void throw_dust(cartvektor pos, cartvektor speed, float size)
/* What the impact throws up. The wreck of an aircraft on a runway or a deck has little of
   that around it. */
{
 surface ground=surface_below(pos);
 int     i, n=(int)limited(6+0.8*size,6,16);

 if (ground.kind==SEA) {
    splash(ground.pos,size);
    return;
 }
 if (ground.kind==DECK || ground.kind==HARD_GROUND) size*=0.5;
 for (i=0; i<n; i++) {
     cartvektor out=random_direction();
     puff      *p;

     out.z=0.35*fabs(out.z)+0.08;
     if (ground.kind==MOON_DUST) {
        /* Each grain flies like a stone, and falls down again */
        p=new_puff(ground.pos,vplus(svmult(between(0.05,0.3),speed),svmult(between(3,12),out)),
                   0.10*size,0.5*size,between(3,7),moon_color);
        p->falling=true;
        p->drag=0;
        p->opacity=0.4;
        continue;
     }
     p=new_puff(vplus(ground.pos,svmult(0.2*size,out)),
                vplus(svmult(between(0.05,0.45),speed),svmult(size*between(0.8,2.2),out)),
                0.2*size,between(0.5,1.0)*size,between(3,8),ground.kind==LAND ? dust_color : stone_color);
     p->swelling=1.2;
     p->opacity=0.5;
     p->rise=between(0.3,1.2);
 }
}



void splash(cartvektor pos, float size)
{
 int i, n=(int)limited(8+0.8*size,8,20);

 for (i=0; i<n; i++) {
     float      part=i/(float)n;          /* The column in the middle is the highest */
     cartvektor out=random_direction();
     puff      *p;

     out=vektor(out.x*(0.15+0.5*part),out.y*(0.15+0.5*part),between(0.75,1)*(1-0.65*part));
     p=new_puff(pos,svmult(sqrt(2*G*2.2*size),out),0.10*size,between(0.22,0.4)*size,between(2,3.4),water_color);
     p->swelling=0.8;
     p->falling=true;
     p->drag=0.25;
     p->opacity=0.8;
 }
 scorch(pos,1.4*size);                    /* On the sea, that is foam */
}



void burn(cartvektor pos, cartvektor speed, float size)
/* A fire of about this many meters. For each frame, as long as it burns. */
{
 float moving=sqrt(VPRIK(speed,speed));
 int   n;

 if (world==MOON) return;
 for (n=how_many(14+0.2*moving); n>0; n--) {
     /* Anywhere on the way since the last frame */
     cartvektor aside=vminus(svmult(0.6*size,random_direction()),svmult(dtperframe*chance(),speed));
     puff      *p;

     if (moving < 5) aside.z=0.3*fabs(aside.z);
     p=new_puff(vplus(pos,aside),svmult(0.8,speed),between(0.25,0.4)*size,between(0.2,0.5)*size,1,soot_color);
     p->burning =between(0.4,0.9)*(0.6+0.2*size);
     p->lifetime=p->burning+0.6;
     p->swelling=0.3;
     p->opacity =0.9;
     p->drag    =2.5;
     p->rise    =2+between(1,2)*size;
 }
 if (moving < 5) for (n=how_many(3+0.45*sqrt(VPRIK(wind,wind))); n>0; n--)
    smolder(vplus(pos,vektor(0,0,1.2*size)),speed,1.5*size,0.55);
 else for (n=how_many(limited(4+0.45*moving,0,45)); n>0; n--) {
    /* It leaves a trail, with a cloud every few meters */
    puff *p=new_puff(vminus(pos,svmult(dtperframe*chance(),speed)),svmult(0.35,speed),
                     between(0.45,0.7)*size,between(1.2,2.4)*size,between(2.5,5),soot_color);

    p->opacity=0.55;
    p->swelling=1.2;
    p->rise=1.5;
 }
}



void smolder(cartvektor pos, cartvektor speed, float size, float opacity)
/* One cloud of the black smoke */
{
 puff *p;

 if (world==MOON) return;
 p=new_puff(pos,speed,0.5*size,between(1.8,3.2)*size,between(7,13),soot_color);
 p->swelling=3.5;
 p->opacity=opacity;
 p->rise=1.5+between(0.8,1.4)*size;
}



static scrap *new_scrap(cartvektor pos, cartvektor speed, short color)
{
 scrap *s;

 if (nscraps==maxnscraps) return(NULL);
 pos=to_local(pos);
 s=scraps+nscraps++;
 s->pos=pos;
 s->speed=speed;
 s->axis=random_direction();
 s->spin=between(3,18);
 s->drag=G/SQR(between(14,30));  /* It falls with this speed in the end */
 s->color=color;
 s->resting=false;
 return(s);
}



void throw_scraps(cartvektor pos, cartvektor speed, float violence, float size, const short *colors, int ncolors, int n)
/* Bits of the skin, with the colors of the aircraft */
{
 float height=pos.z-surface_below(pos).pos.z;

 for (; n>0; n--) {
     cartvektor direction=random_direction();
     scrap     *s=new_scrap(vplus(pos,svmult(2*size,random_direction())),
                            vplus(svmult(between(0.15,0.75),speed),
                                  svmult(violence*between(0.2,1),mostly_up(direction,height,5))),
                            colors[(int)(ncolors*0.999*chance())]);

     if (!s) return;
     s->length=svmult(size*between(0.3,1),direction);
     s->width =svmult(size*between(0.3,1),unit(vkryds(direction,random_direction())));
 }
}



void throw_plate(cartvektor pos, cartvektor speed, cartvektor half_length, cartvektor half_width, short color)
/* One piece of a certain shape */
{
 scrap *s=new_scrap(pos,speed,color);

 if (!s) return;
 s->length=half_length;
 s->width =half_width;
}



void scorch(cartvektor pos, float radius)
{
 surface ground=surface_below(pos);
 mark   *m;
 int     i;

 if (world==MOON || pos.z > ground.pos.z+radius) return;
 pos=to_local(pos);
 for (i=0; i<nmarks; i++) {
     cartvektor away=vminus(marks[i].pos,pos);

     /* There is one already */
     if (VPRIK(away,away) < SQR(0.5*marks[i].radius)) return;
 }
 if (nmarks < maxnmarks) m=marks+nmarks++;
 else {
    m=marks;                      /* Instead of the oldest one */
    for (i=1; i<nmarks; i++) if (marks[i].age > m->age) m=marks+i;
 }
 m->pos=pos;
 m->radius=radius;
 m->age=0;
 m->foam=(ground.kind==SEA);
 m->pattern=(unsigned short)(65535*chance());
}


/* ---------- Motion ---------- */

static void update_puffs()
{
 int i;

 fire_light=0;
 for (i=0; i<npuffs; i++) {
     puff *p=puffs+i;
     float heat;

     p->age+=dtperframe;
     if (p->falling) {
        p->speed.z-=G*dtperframe;
        p->speed=svmult(exp(-p->drag*dtperframe),p->speed);
        p->pos=vplus(p->pos,svmult(dtperframe,p->speed));
        if (p->speed.z < 0) {
           cartvektor pos=in_world(p->pos);

           if (pos.z < surface_below(pos).pos.z) p->age=p->lifetime;
        }
     }
     else {
        /* The wind is where it comes from, and not where it goes */
        cartvektor air=vektor(-wind.x,-wind.y,p->rise*exp(-0.15*p->age));

        p->speed=vplus(air,svmult(exp(-p->drag*dtperframe),vminus(p->speed,air)));
        p->pos=vplus(p->pos,svmult(dtperframe,p->speed));
     }
     if (p->age >= p->lifetime) {
        puffs[i--]=puffs[--npuffs];
        continue;
     }
     heat=heat_of(p);
     if (heat > 0) {
        float light=heat*SQR(puff_radius(p))*p->opacity;

        fire_light+=light;
        /* The average of all */
        fire_pos=vplus(fire_pos,svmult(light/fire_light,vminus(p->pos,fire_pos)));
     }
 }
}



static void update_sparks()
{
 const float slower=exp(-0.7*dtperframe);
 int i;

 for (i=0; i<nsparks; i++) {
     spark     *s=sparks+i;
     cartvektor pos;
     float      height;

     s->age+=dtperframe;
     if (s->age >= s->lifetime) {
        sparks[i--]=sparks[--nsparks];
        continue;
     }
     if (world==EARTH) s->speed=svmult(slower,s->speed);
     s->speed.z-=G*dtperframe;
     s->pos=vplus(s->pos,svmult(dtperframe,s->speed));
     pos=in_world(s->pos);
     height=pos.z-surface_below(pos).pos.z;
     if (height < 0 && s->speed.z < 0) {
        s->pos.z-=height;
        s->speed=vektor(0.6*s->speed.x,0.6*s->speed.y,-0.35*s->speed.z);
     }
 }
}



static void lay_down(scrap *s, cartvektor normal)
/* Flat on the ground */
{
 float length=sqrt(VPRIK(s->length,s->length)), width=sqrt(VPRIK(s->width,s->width));
 cartvektor along=vminus(s->length,svmult(VPRIK(s->length,normal),normal));

 if (VPRIK(along,along) < 1e-4*SQR(length)) along=vkryds(normal,s->width);
 along=unit(along);
 s->length=svmult(length,along);
 s->width =svmult(width,vkryds(normal,along));
}



static void update_scraps()
{
 int i;

 for (i=0; i<nscraps; i++) {
     scrap     *s=scraps+i;
     cartvektor pos=in_world(s->pos);
     surface    ground=surface_below(pos);

     if (s->resting) {
        /* The ship takes it along */
        if (ground.kind==DECK) {
           s->pos=vplus(s->pos,svmult(dtperframe,ground.speed));
           s->pos.z=ground.pos.z+0.05-origin.z;
        }
        continue;
     }
     if (world==EARTH) {
        float speed=sqrt(VPRIK(s->speed,s->speed));

        s->speed=svmult(1/(1+s->drag*speed*dtperframe),s->speed);
     }
     s->speed.z-=G*dtperframe;
     s->pos=vplus(s->pos,svmult(dtperframe,s->speed));
     s->length=turned(s->length,s->axis,s->spin*dtperframe);
     s->width =turned(s->width, s->axis,s->spin*dtperframe);

     pos=in_world(s->pos);
     ground=surface_below(pos);
     if (pos.z < ground.pos.z) {
        cartvektor v=vminus(s->speed,ground.speed);
        float      into=VPRIK(v,ground.normal);

        if (ground.kind==SEA) {
           scraps[i--]=scraps[--nscraps];
           continue;
        }
        s->pos.z=ground.pos.z+0.05-origin.z;
        if (into > -1.5 && VPRIK(v,v) < 9) {
           s->resting=true;
           lay_down(s,ground.normal);
           continue;
        }
        if (into < 0) {
           /* It bounces a little, and the ground holds it back */
           v=vminus(v,svmult(into,ground.normal));
           s->speed=vplus(ground.speed,vplus(svmult(0.55,v),svmult(-0.3*into,ground.normal)));
           s->spin*=0.6;
           s->axis=random_direction();
        }
     }
 }
}



static void update_marks()
{
 int i;

 for (i=0; i<nmarks; i++) {
     mark   *m=marks+i;
     surface ground=surface_below(in_world(m->pos));

     m->age+=dtperframe;
     m->pos=vplus(m->pos,svmult(dtperframe,ground.speed));
     if (m->foam && m->age > 14) marks[i--]=marks[--nmarks];
 }
}



void update_blasts(void)
/* Once for each frame */
{
 flash_age+=dtperframe;
 if (flash_age > flash_time) flash_size=0;
 update_puffs();
 update_sparks();
 update_scraps();
 update_marks();
}


/* ---------- Drawing ---------- */

static cartvektor from_eye(cartvektor local)
{
 return(vplus(vektor(origin.x-viewx,origin.y-viewy,origin.z-viewz),local));
}



static tint mixed(tint a, tint b, float part)
{
 tint c;

 c.r=a.r+(b.r-a.r)*part;
 c.g=a.g+(b.g-a.g)*part;
 c.b=a.b+(b.b-a.b)*part;
 return(c);
}



static tint in_sunlight(tint t)
{
 float sun=sunlight();

 t.r*=sun;
 t.g*=sun;
 t.b*=sun;
 return(t);
}



static tint fire_color(float heat)
/* From almost white to dark red */
{
 static const tint colors[]={{70,20,8},{190,62,14},{246,122,24},{255,190,74},{255,240,190}};
 float place=limited(heat,0,0.999)*4;
 int   i=(int)place;

 return(mixed(colors[i],colors[i+1],place-i));
}



static float light_at(cartvektor pos)
/* Of the fire. "pos" is relative to the origin. */
{
 cartvektor away=vminus(fire_pos,pos);

 return(limited(0.7*fire_light/(VPRIK(away,away)+4),0,1));
}



float firelight_on(cartvektor pos, cartvektor normal)
/* On a surface with this direction, from 0 to 1 */
{
 cartvektor to_fire=vminus(in_world(fire_pos),pos);

 if (fire_light <= 0) return(0);
 return(light_at(vminus(pos,origin))*limited(0.25+0.75*VPRIK(unit(to_fire),normal),0,1));
}



int lit_color(short color, float light, float soot, float firelight)
/* A color of the aircraft as draw_polygons() has it, but with soot on it, and in the light
   of a fire. "light" is the direction to the sun, as elsewhere. */
{
 int  fill=(int)limited((1-light)*8,0,15);
 int  index=color < 0 ? -color : color < 16 ? colortable[color][fill] : color;
 tint t;

 t.r=verpal[index & 255].r*255/63.0;
 t.g=verpal[index & 255].g*255/63.0;
 t.b=verpal[index & 255].b*255/63.0;
 {
    float sun=sunlight();
    tint  black={26*sun,24*sun,22*sun};

    t=mixed(t,black,soot);
 }
 /* By day, there is already so much light that the fire adds little */
 firelight*=(1-0.7*sunlight())*(1-0.6*soot);
 return(makecol(limited(t.r+215*firelight,0,255),limited(t.g+105*firelight,0,255),limited(t.b+32*firelight,0,255)));
}



#define PUFF_SIDES 8

static void queue_part(const cartvektor *corner, const int *colors, int ncorners, float distance)
/* Of a cloud. All parts of it are sorted by the distance of its middle. Otherwise other
   clouds could get in between, and show where the parts begin and end. */
{
 float average=0;
 int   i;

 for (i=0; i<ncorners; i++) average+=sqrt(VPRIK(corner[i],corner[i]));
 queue_shaded_behind(corner,colors,ncorners,distance-average/ncorners);
}



static void draw_disc(cartvektor middle, const cartvektor *inner, const cartvektor *outer, int color, const int *inner_color, const int *outer_color)
/* Points around it, relative to the observer. The first one is not repeated. */
{
 cartvektor corner[PUFF_SIDES+2];
 float      distance=sqrt(VPRIK(middle,middle));
 int        colors[PUFF_SIDES+2], i;

 corner[0]=middle;
 colors[0]=color;
 for (i=0; i<=PUFF_SIDES; i++) {
     corner[i+1]=inner[i % PUFF_SIDES];
     colors[i+1]=inner_color[i % PUFF_SIDES];
 }
 queue_part(corner,colors,PUFF_SIDES+2,distance);
 for (i=0; i<PUFF_SIDES; i++) {
     int next=(i+1) % PUFF_SIDES;

     corner[0]=inner[i];    colors[0]=inner_color[i];
     corner[1]=inner[next]; colors[1]=inner_color[next];
     corner[2]=outer[next]; colors[2]=outer_color[next];
     corner[3]=outer[i];    colors[3]=outer_color[i];
     queue_part(corner,colors,4,distance);
 }
}



static int puff_color(const puff *p, float heat, float opacity, float firelight)
{
 static const tint ember={235,120,40};
 tint t=mixed(in_sunlight(p->color),ember,0.55*firelight);

 /* The last of the flames shine through the smoke */
 if (heat > 0) t=mixed(t,fire_color(heat),limited(4*heat,0,1));
 return(makeacol(t.r,t.g,t.b,255*opacity));
}



static void draw_puff(const puff *p)
/* A cloud with a pattern of its own: brighter and darker, and not quite round */
{
 cartvektor middle=from_eye(p->pos), inner[PUFF_SIDES], outer[PUFF_SIDES];
 float      depth=VPRIK(middle,viewfront), distance=sqrt(VPRIK(middle,middle));
 float      radius=puff_radius(p), heat=heat_of(p), opacity=p->opacity, firelight, turn;
 int        color, inner_color[PUFF_SIDES], outer_color[PUFF_SIDES], i;

 if (depth < 0.5) return;
 if (p->age > p->burning) {
    float part=(p->age-p->burning)/(p->lifetime-p->burning+1e-6);

    opacity*=(1-part)*(1-part*part)*(p->burning > 0 ? 1-0.25*limited(4*part,0,1) : 1);
 }
 opacity*=limited(p->age/0.04+0.3,0,1);
 /* It disappears before the eye gets into it */
 opacity*=limited((depth-0.4*radius)/(0.6*radius+3),0,1);
 opacity*=1-haze_at(sqrt(SQR(middle.x)+SQR(middle.y)));
 if (opacity < 0.01) return;

 firelight=p->age < p->burning ? 0 : light_at(p->pos)*(1-0.75*sunlight());
 turn=p->pattern*0.001+0.15*p->age*noise(p->pattern,99);
 for (i=0; i<PUFF_SIDES; i++) {
     float      angle=turn+i*2*PI/PUFF_SIDES;
     float      n=noise(p->pattern,i), m=noise(p->pattern,i+20);
     cartvektor out=vplus(svmult(cos(angle),viewleft),svmult(sin(angle),viewtop));

     inner[i]=vplus(middle,svmult(radius*(0.58+0.10*n),out));
     outer[i]=vplus(middle,svmult(radius*(1.02+0.16*m),out));
     inner_color[i]=puff_color(p,heat > 0 ? heat*(0.85+0.45*m)-0.03 : 0,opacity*(0.80+0.15*n),firelight*(1+0.5*m));
     outer_color[i]=makeacol(0,0,0,0);
 }
 color=puff_color(p,heat > 0 ? heat*1.12+0.05 : 0,opacity,firelight);

 if (radius/distance*viewdist*xpixels/scrnwidth > 5)
    draw_disc(middle,inner,outer,color,inner_color,outer_color);
 else {
    /* Only a few pixels: one round spot is enough */
    cartvektor corner[PUFF_SIDES+2];
    int        colors[PUFF_SIDES+2];

    corner[0]=middle;
    colors[0]=color;
    for (i=0; i<=PUFF_SIDES; i++) {
        corner[i+1]=outer[i % PUFF_SIDES];
        colors[i+1]=outer_color[i % PUFF_SIDES];
    }
    queue_shaded(corner,colors,PUFF_SIDES+2);
 }
}



static void draw_flash()
/* The first moment is brighter than the picture can show */
{
 cartvektor middle=from_eye(flash_pos), inner[PUFF_SIDES], outer[PUFF_SIDES];
 float      part=1-flash_age/flash_time, radius=flash_size*(1.6+2.6*flash_age/flash_time);
 int        inner_color[PUFF_SIDES], outer_color[PUFF_SIDES], i;

 if (flash_size <= 0 || VPRIK(middle,viewfront) < 1) return;
 for (i=0; i<PUFF_SIDES; i++) {
     float      angle=i*2*PI/PUFF_SIDES;
     cartvektor out=vplus(svmult(radius*cos(angle),viewleft),svmult(radius*sin(angle),viewtop));

     /* It gets weaker quickly at first, so that one does not see where it ends */
     inner[i]=vplus(middle,svmult(0.42,out));
     outer[i]=vplus(middle,out);
     inner_color[i]=makelight(95*part,84*part,62*SQR(part));
     outer_color[i]=makelight(0,0,0);
 }
 draw_disc(middle,inner,outer,makelight(255*part,232*part,180*SQR(part)),inner_color,outer_color);
}



static void draw_spark(const spark *s)
/* A short line behind it, as on a photograph */
{
 cartvektor head=from_eye(s->pos), along=svmult(-0.035,s->speed), aside, corner[4];
 float      heat=1-s->age/s->lifetime, distance=sqrt(VPRIK(head,head)), width;
 tint       t=fire_color(0.35+0.65*heat);
 int        colors[4];

 heat=limited(1.5*heat,0,1);
 aside=vkryds(along,head);
 width=0.7*distance*scrnwidth/(viewdist*xpixels);   /* About a pixel to each side */
 if (width < 0.02) width=0.02;
 aside=svmult(width,unit(aside));
 corner[0]=vplus(head,aside);
 corner[1]=vminus(head,aside);
 corner[2]=vminus(vplus(head,along),aside);
 corner[3]=vplus(vplus(head,along),aside);
 colors[0]=colors[1]=makelight(t.r*heat,t.g*heat,t.b*heat);
 colors[2]=colors[3]=makelight(0.15*t.r*heat,0.08*t.g*heat,0);
 queue_shaded(corner,colors,4);
}



static void draw_scrap(const scrap *s)
{
 extern cartvektor sun;
 cartvektor middle=from_eye(s->pos), corner[4];
 cartvektor normal=unit(vkryds(s->length,s->width));
 int        colors[4], i;

 if (VPRIK(normal,middle) > 0) normal=svmult(-1,normal);
 corner[0]=vplus(middle,s->length);
 corner[1]=vplus(middle,s->width);
 corner[2]=vminus(middle,svmult(0.8,s->length));
 corner[3]=vminus(vplus(middle,svmult(0.3,s->length)),s->width);
 for (i=0; i<4; i++)
     colors[i]=lit_color(s->color,VPRIK(normal,sun),0.25+0.15*(i & 1),firelight_on(in_world(s->pos),normal));
 queue_shaded(corner,colors,4);
}



typedef struct {
   cartvektor pos;               /* From the observer */
   tint       color;
   float      opacity;           /* Not for light */
   } ground_corner;

static ground_corner on_ground(const surface *middle, float angle, float distance, tint color, float opacity)
/* A point in this direction. It is on the ground too, but not beyond the edge of a deck. */
{
 ground_corner c;
 surface       below=*middle;
 int           i;

 for (i=0; i<12; i++) {
     cartvektor p=vplus(middle->pos,vektor(distance*cos(angle),distance*sin(angle),1));

     below=surface_below(p);
     if (middle->kind!=DECK || below.kind==DECK) break;
     distance*=0.8;
 }
 c.pos=vektor(below.pos.x-viewx,below.pos.y-viewy,below.pos.z+0.05-viewz);
 c.color=color;
 c.opacity=opacity;
 return(c);
}



static ground_corner on_the_way(const ground_corner *a, const ground_corner *b, float part)
{
 ground_corner c;

 c.pos=vplus(a->pos,svmult(part,vminus(b->pos,a->pos)));
 c.color=mixed(a->color,b->color,part);
 c.opacity=a->opacity+part*(b->opacity-a->opacity);
 return(c);
}



static void queue_ground(const ground_corner *corner, int ncorners, bool light)
/* The observer may stand in the middle of it, so what is behind has to be cut off */
{
 const float   near_dist=0.3;
 ground_corner kept[8];
 cartvektor    pos[8];
 int           colors[8], i, n=0;

 for (i=0; i<ncorners; i++) {
     const ground_corner *a=corner+i, *b=corner+(i+1) % ncorners;
     float da=VPRIK(a->pos,viewfront)-near_dist, db=VPRIK(b->pos,viewfront)-near_dist;

     if (da >= 0) kept[n++]=*a;
     if ((da < 0)!=(db < 0)) kept[n++]=on_the_way(a,b,da/(da-db));
 }
 if (n < 3) return;
 for (i=0; i<n; i++) {
     const tint *t=&kept[i].color;

     pos[i]=kept[i].pos;
     colors[i]=light ? makelight(t->r,t->g,t->b) : makeacol(t->r,t->g,t->b,255*kept[i].opacity);
 }
 queue_shaded(pos,colors,n);
}



static void draw_mark(const mark *m)
{
 static const tint black={17,16,14}, white={235,242,248};
 surface       ground=surface_below(in_world(m->pos));
 float         radius=m->radius, opacity, in_the_middle;
 tint          color=in_sunlight(m->foam ? white : black);
 ground_corner corner[4], center, last[2], next[2];
 int           i;

 if (m->foam) {
    /* It spreads, and is thinner in the middle */
    radius*=0.35+0.9*(1-exp(-m->age/2.5));
    opacity=0.65*(1-m->age/14);
    in_the_middle=0.6*opacity;
 }
 else {
    opacity=0.65*limited(m->age/0.5,0,1);
    in_the_middle=1.25*opacity;
 }
 center=on_ground(&ground,0,0,color,in_the_middle);
 for (i=0; i<=PUFF_SIDES; i++) {
     int   side=i % PUFF_SIDES;
     float angle=m->pattern+side*2*PI/PUFF_SIDES;

     next[0]=on_ground(&ground,angle,radius*(0.6 +0.12*noise(m->pattern,side)),   color,opacity);
     next[1]=on_ground(&ground,angle,radius*(1.05+0.25*noise(m->pattern,side+20)),color,0);
     if (i > 0) {
        corner[0]=center;
        corner[1]=last[0];
        corner[2]=next[0];
        queue_ground(corner,3,false);
        corner[0]=last[0];
        corner[1]=next[0];
        corner[2]=next[1];
        corner[3]=last[1];
        queue_ground(corner,4,false);
     }
     last[0]=next[0];
     last[1]=next[1];
 }
}



static void draw_glow_on_ground()
/* At night, a fire lights up what is around it */
{
 static const tint dark={0,0,0};
 cartvektor    pos=in_world(fire_pos);
 surface       ground=surface_below(pos);
 float         radius=limited(2.2*sqrt(fire_light),0,150), height=pos.z-ground.pos.z;
 float         light=0.55*(1-sunlight())/(1+SQR(2*height/(radius+1)));
 tint          bright={255*light,128*light,40*light};
 ground_corner corner[3];
 int           i;

 if (radius < 1 || light < 0.03) return;
 for (i=0; i<PUFF_SIDES; i++) {
     corner[0]=on_ground(&ground,0,0,bright,1);
     corner[1]=on_ground(&ground,i*2*PI/PUFF_SIDES,radius,dark,1);
     corner[2]=on_ground(&ground,(i+1)*2*PI/PUFF_SIDES,radius,dark,1);
     queue_ground(corner,3,true);
 }
}



void draw_blast_marks(void)
/* Before everything that stands on the ground */
{
 int i;

 for (i=0; i<nmarks; i++) draw_mark(marks+i);
 draw_glow_on_ground();
}



void draw_blasts(void)
/* Adds everything to the queue */
{
 int i;

 for (i=0; i<nscraps; i++) draw_scrap(scraps+i);
 for (i=0; i<npuffs; i++)  draw_puff(puffs+i);
 for (i=0; i<nsparks; i++) draw_spark(sparks+i);
 draw_flash();
}
