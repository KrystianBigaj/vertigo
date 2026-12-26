/* EFFECTS.C */
/* What can be seen of the engines, and of the air that the wings go through: flames,
   smoke, contrails, and the white streaks behind the wing tips. Also the exhaust
   nozzles that open and close, and those of the Harrier, which turn.

   It watches the flight and never changes it. That includes the random numbers: the
   flames flicker without rand(), as the turbulence and the engine failures use it. */

#include <math.h>
#include <string.h>

#include <allegro.h>

#include "bool.h"
#include "objects/objects.h"
#include "vertigo.h"
#include "polygrap.h"
#include "carrier.h"
#include "map.h"
#include "mods.h"
#include "mymath.h"
#include "effects.h"
#include "blast.h"
#include "wreck.h"
#include "sound.h"

extern object3D      object[maxnobjects];
extern int           poly_plane_id[nmodels];
extern short         current_model, viewpoint;
extern jetengine     jengine[maxnjetengines+1];
extern propengine    pengine[maxnpropengines+1];
extern rocketengine  rengine[maxnrocketengines+1];
extern undercarriage gear[maxngears+maxnhardpts+1];
extern tank          fueltank[maxnfueltanks+1];
extern short         ngears, nfueltanks;
extern bool          detail_jet;
extern cartvektor    top, pilotpos, v_air, wind;
extern cartvektor    viewfront, viewleft, viewtop;
extern float         x, y, z, viewx, viewy, viewz, viewdist, scrnwidth, dtperframe;
extern int           xpixels;
extern float         port_lift, stb_lift;
extern PALETTE       verpal;

/* In MYMATH.C, GRAPHICS.C and FLTMODEL.C */
cartvektor vplus(cartvektor a, cartvektor b);
cartvektor vminus(cartvektor a, cartvektor b);
cartvektor vkryds(cartvektor a, cartvektor b);
cartvektor svmult(float a, cartvektor b);
cartvektor rot_to_plane(cartvektor a);
float atmospheric_temperature(float h);
float atmospheric_pressure(float h);
float atmospheric_density(float h);


/* ---------- What is where ---------- */

typedef struct {
   int        object;            /* The aircraft */
   int        kind, engine;      /* The engine, and its number among those of its kind */
   int        vertex, nvertices; /* Of the 3D model: around the pipe, where it leaves the body */
   cartvektor offset;            /* From the middle of these to the axis of the pipe */
   float      length;            /* From there to its end */
   float      closed, opened;    /* The smallest and the largest radius at the end */
   float      smoke;             /* 0 to 1: how much there is at full power */
   } exhaust;

/* The nozzles of the TF30 (F-14) and the J79 (F-104) have flaps that change the width of
   the opening. The others are plain pipes. The J79 was known for its smoke. */
static const exhaust exhausts[] = {
   {F14,     JET,    0, 120, 8, {0,0,0},              0.96, 0.37, 0.56, 0.35},
   {F14,     JET,    1, 136, 8, {0,0,0},              0.96, 0.37, 0.56, 0.35},
   {F104,    JET,    0,  25, 8, {0,0,0},              0.38, 0.29, 0.45, 1.0},
   {HARRIER, JET,    0,  73, 4, {0,0,0},              0.40, 0.21, 0.21, 0},  /* Air from the fan */
   {HARRIER, JET,    0,  77, 4, {0,0,0},              0.40, 0.21, 0.21, 0},
   {HARRIER, JET,    0,  81, 4, {0,0,0},              0.40, 0.21, 0.21, 0.4},
   {HARRIER, JET,    0,  85, 4, {0,0,0},              0.40, 0.21, 0.21, 0.4},
   {U2,      JET,    0,  41, 8, {0,0,0},              0,    0.33, 0.33, 0.5},
   {X15,     ROCKET, 0,  54, 8, {0,0,0},              0,    0.33, 0.33, 0},
   {LM,      ROCKET, 0, 126, 8, {0,0,0},              0,    0.70, 0.70, 0},
   {CORSAIR, PISTON, 0,   5, 1, {-1.40,-0.16,-0.22},  0,    0.07, 0.07, 0.6},
   {CORSAIR, PISTON, 0,   2, 1, {-1.40, 0.16,-0.22},  0,    0.07, 0.07, 0.6},
   {T17,     PISTON, 0,   1, 1, {-0.05,-0.35,-0.05},  0,    0.04, 0.04, 0.3}
   };

#define nexhausts (int)(sizeof(exhausts)/sizeof(exhausts[0]))
#define maxnpipes 4              /* Of one aircraft */

typedef struct {
   int object;
   int port, starboard;          /* Vertices of the 3D model, at the rear end of the tips */
   } wing_tips;

static const wing_tips tips[] = {
   {F14,     312, 313},
   {F104,    110, 112},
   {HARRIER,   5,  12},
   {U2,        2,   6},
   {X15,      26,  27},
   {CORSAIR,  44,  48},
   {T17,      48,  55}
   };

#define ntips (int)(sizeof(tips)/sizeof(tips[0]))


/* ---------- How it is at the moment ---------- */

typedef struct {
   bool  running;
   float power;                  /* 0 is idle, 1 is all it has without the afterburner */
   float burner;                 /* 0 to 1: how much of the afterburner is lit */
   } engine_state;

typedef struct {
   cartvektor pos;
   cartvektor speed;             /* Through the air */
   float      age;               /* In seconds */
   float      opacity;           /* 0 to 1. When it is 0, there is nothing to see. */
   float      radius;            /* Both are those of the beginning. See look_of(). */
   float      decay;             /* radius^2 of a vortex gets smaller by this in each second */
   } trail_point;

#define maxntrailpoints 200

typedef struct {
   trail_point point[maxntrailpoints]; /* Oldest first. The last one moves with the aircraft */
   int         n;
   } trail;

enum {VORTEX, SMOKE, CONTRAIL};

static const struct {
   float interval, lifetime;     /* In seconds */
   } trail_time[] = {{0.04,3.5}, {0.07,5}, {0.3,45}};

static int   shown_object=-1;    /* Everything below belongs to this aircraft */
static float opening[maxnpipes]; /* Of the nozzles, 0 to 1 */
static float flame[maxnpipes];   /* Follows the afterburner without jumps */
static float broken[maxnpipes];  /* So many seconds this engine will still smoke after a failure */
static trail vortex[2], smoke[maxnpipes], contrail[maxnpipes];
static float avg_lift[2];
static float effect_time=0;



cartvektor vektor(float a, float b, float c)
{
 cartvektor v;

 v.x=a; v.y=b; v.z=c;
 return(v);
}



cartvektor unit(cartvektor a)
{
 float length=sqrt(VPRIK(a,a));

 return(length > 0 ? svmult(1/length,a) : a);
}



float limited(float value, float low, float high)
{
 if (value < low) return(low);
 return(value > high ? high : value);
}



static bool has_fuel()
{
 int i;

 for (i=0; i<nfueltanks; i++) if (fueltank[i].content > 0) return(true);
 return(false);
}



static engine_state state_of(const exhaust *e)
{
 engine_state s={false,0,0};

 if (e->kind==JET) {
    const jetengine *jet=&jengine[e->engine];

    if (detail_jet) {
       s.running=jet->ignition;
       s.power  =(jet->rpm-jet->idle_rpm)/(100-jet->idle_rpm);
       /* A stage has no thrust before it is completely lit */
       if (jet->n_abstages > 0) s.burner=(int)jet->ab_status/(float)jet->n_abstages;
    }
    else {
       /* The simple engine has only one number, from no thrust to full afterburner */
       float dry=jet->mil_thrust/(jet->mil_thrust+jet->n_abstages*jet->ab_stg_thrust);

       s.running=jet->rpm > 0;
       s.power  =jet->rpm/(100*dry);
       if (jet->n_abstages > 0) s.burner=(jet->rpm/100-dry)/(1-dry);
    }
 }
 if (e->kind==ROCKET) {
    const rocketengine *rocket=&rengine[e->engine];

    s.running=rocket->ignition;
    s.power  =rocket->min_thrust_fraction+(1-rocket->min_thrust_fraction)*rocket->throttle/100;
 }
 if (e->kind==PISTON) {
    s.running=pengine[e->engine].power > 0 && has_fuel(); /* No power after a failure */
    s.power  =pengine[e->engine].throttle/100;
 }

 s.power =s.running ? limited(s.power, 0,1) : 0;
 s.burner=s.running ? limited(s.burner,0,1) : 0;
 return(s);
}



static bool on_wheels()
{
 int i;

 for (i=0; i<ngears; i++) if (gear[i].strokepos > 0) return(true);
 return(false);
}



static float wanted_opening(int id, engine_state s)
/* The hot gas of the afterburner needs more room, or the pressure in the engine would rise
   until its compressor stalls. Without it, a narrow nozzle gives the most thrust. */
{
 if (id==F14) {
    if (s.burner > 0) return(0.3+0.7*s.burner);
    /* Open at idle on the ground, where less thrust is better for taxiing */
    return(on_wheels() ? limited(1-2.5*s.power,0,1) : 0);
 }
 /* The J79 has it open at idle in the air too */
 if (id==F104) return(s.burner > 0 ? 0.45+0.55*s.burner : 0.85-0.75*s.power);
 return(0);
}



static cartvektor pipe_start(const exhaust *e)
/* In the coordinates of the aircraft, as everything that is not said to be otherwise */
{
 cartvektor sum=e->offset;
 int        i;

 for (i=0; i<e->nvertices; i++)
     sum=vplus(sum,svmult(1.0/e->nvertices,object[e->object].vertex[e->vertex+i]));
 return(sum);
}



static cartvektor exhaust_direction(const exhaust *e)
{
 if (e->kind==ROCKET) return(svmult(-1,rengine[e->engine].thrustvector));
 if (e->object==HARRIER) {
    float angle=jengine[e->engine].vectorpos*PI/180;

    return(vektor(-cos(angle),0,-sin(angle)));
 }
 return(vektor(-1,0,0));
}



static cartvektor outwards(const exhaust *e)
/* The Harrier has two nozzles on each side */
{
 return(vektor(0, pipe_start(e).y > 0 ? 1 : -1, 0));
}



static cartvektor pipe_end(const exhaust *e)
{
 cartvektor end=vplus(pipe_start(e),svmult(e->length,exhaust_direction(e)));

 return(e->object==HARRIER ? vplus(end,svmult(0.14,outwards(e))) : end);
}



static float end_radius(const exhaust *e, int pipe)
{
 return(e->closed+(e->opened-e->closed)*opening[pipe]);
}



static cartvektor in_the_world(cartvektor body)
{
 return(vplus(vektor(x,y,z),rot_to_plane(body)));
}



static float surface_at(cartvektor pos)
/* The altitude of the ground, or of the deck of the carrier */
{
 float ground=groundalt(pos.x,pos.y), deck=carrier_deck_alt(pos.x,pos.y);

 return(deck > ground ? deck : ground);
}



static void open_nozzle(int number, bool open)
/* An octagon closes the pipe in the 3D model. With all of its corners in one place it has
   no front side, and is not drawn any more. When the nozzles do not move, the model has to
   be as it was, with the end of the F-14's pipe in its old place. */
{
 static bool           opened[nexhausts];
 static polygon_struct lid[nexhausts];
 static cartvektor     ring[nexhausts][8];
 const exhaust *e=exhausts+number;
 cartvektor    *end=object[e->object].vertex+e->vertex+8;
 int            i, j;

 if (e->closed==e->opened || open==opened[number]) return;
 opened[number]=open;

 if (e->object==F14) {
    if (open) memcpy(ring[number],end,sizeof(ring[number]));
    else      memcpy(end,ring[number],sizeof(ring[number]));
 }
 for (i=0; i<object[e->object].nfacets; i++) {
     polygon_struct *facet=object[e->object].facet+i;

     if (facet->nedges!=8 || facet->edge[0] < e->vertex || facet->edge[0] >= e->vertex+16) continue;
     if (open) {
        lid[number]=*facet;
        for (j=1; j<8; j++) facet->edge[j]=facet->edge[0];
     }
     else *facet=lid[number];
 }
}



static void move_F14_nozzle(const exhaust *e, int pipe)
/* The vertices around the end of this pipe follow those around its start */
{
 cartvektor *ring  =object[F14].vertex+e->vertex;
 cartvektor  middle=pipe_start(e);
 int         i;

 for (i=0; i<8; i++) {
     ring[i+8]=vplus(middle,svmult(end_radius(e,pipe),unit(vminus(ring[i],middle))));
     /* The flaps slide backwards on rails to close */
     ring[i+8].x=middle.x-e->length-0.08*(1-opening[pipe]);
 }
}


/* ---------- The air ---------- */

static float saturation(float t)
/* Water vapor condenses above this pressure. In Pa, for a temperature in degrees Celsius. */
{
 return(611.2*exp(17.62*t/(243.12+t)));
}



static float humidity(float h)
/* There is no weather in the game. This is an ordinary day: rather humid, up to the dry
   air of the stratosphere. */
{
 return(limited(0.68-0.0002*(h-16000), 0.03,0.68));
}



static trail_point wing_tip_air(cartvektor tip, float lift)
/* "lift" is that of the whole aircraft, if the other half has the same.

   At each wing tip, the air flows around from below to above, and goes on turning behind
   it. The pressure is low in the middle of that vortex. With a lot of lift, it is so low
   that the air gets cold enough for its water to condense, as in a cloud. So the white
   streaks are seen in tight turns, in humid air, and not just because of a high speed. */
{
 trail_point air={{0}};
 float span    =2*fabs(tip.y);
 float density =atmospheric_density(z);
 float pressure=1000*atmospheric_pressure(z);
 float t       =atmospheric_temperature(z)+273.1; /* Kelvin */
 float speed   =sqrt(VPRIK(v_air,v_air));
 float core    =0.012*span;
 float circulation, needed, square;

 air.pos=in_the_world(tip);
 if (speed < 25 || density < 0.01 || lift <= 0) return(air);

 circulation=lift/(density*speed*span*PI/4);
 /* The two vortices push each other down */
 air.speed=svmult(-circulation/(2*PI*span*PI/4),top);
 /* The friction with the air around it makes the core wider, and the pressure rises */
 air.decay=5e-4*circulation;

 /* When the pressure drops by a factor p, the temperature drops by p^0.286 and that of the
    vapor by p. It condenses at about exp(-5423/t). This is solved for the drop in Pa. */
 needed=pressure*(1-exp(log(humidity(z))/(0.286*5423/t-1)));

 /* The drop at a distance r from the middle (Burnham and Hallock) is
    density*circulation^2 / (8*PI^2*(r^2+core^2)) */
 square=density*SQR(circulation)/(8*SQR(PI)*needed) - SQR(core);
 if (square <= 0) return(air);

 air.radius=sqrt(square);
 /* High up it is so cold that there is hardly any water in the air */
 air.opacity=limited(sqrt(humidity(z)*saturation(t-273.1)/600),0,1);
 return(air);
}



static float contrail_strength(float water)
/* While the exhaust mixes with the air, its heat and its water get thinner at the same
   rate. But the first degrees reduce what the air can hold much more than the last ones.
   So in very cold air, there is too much water for a while: it condenses, and freezes.
   This is the criterion of Schmidt and Appleman, which gives altitudes from 9.6 to 16 km
   here. "water" is how much of it there is for the heat, compared to burning kerosene. */
{
 float t=atmospheric_temperature(z);
 float slope=6.7e-5*1000*atmospheric_pressure(z)*water; /* Pa of vapor for each degree */
 float t_limit, l;

 if (slope < 0.06) return(0);
 l=log(slope-0.053);
 t_limit=-46.46+9.43*l+0.72*l*l; /* Where the curve of the saturation is as steep as this */
 if (t >= t_limit) return(0);
 return(limited(humidity(z)*saturation(t)+slope*(t_limit-t)-saturation(t_limit), 0,1));
}


/* ---------- Trails ---------- */

static int age_trail(trail *t, int kind)
/* Returns how many of its points are too old. The last one never is. */
{
 const float slower=exp(-dtperframe/0.4);
 int i, nold=0;

 for (i=0; i<t->n; i++) {
     trail_point *p=t->point+i;

     p->age+=dtperframe;
     /* The wind is where it comes from, and not where it goes */
     p->pos=vplus(p->pos,svmult(dtperframe,vminus(p->speed,wind)));
     if (kind!=VORTEX) p->speed=svmult(slower,p->speed);
     /* The Harrier blows it onto the ground */
     if (kind==SMOKE && p->speed.z < -1) {
        float lowest=surface_at(p->pos)+0.3;

        if (p->pos.z < lowest) p->pos.z=lowest;
     }
     if (p->age > trail_time[kind].lifetime && i < t->n-1) nold=i+1;
 }
 return(nold);
}



static void update_trail(trail *t, int kind, trail_point now)
/* "now" is where it begins at this moment */
{
 int nold=age_trail(t,kind);

 if (t->n >= 2) {
    const trail_point *last=t->point+t->n-1;

    if (now.opacity==0 && last[0].opacity==0 && last[-1].opacity==0)
       /* Nothing to see: only remember where it was one frame ago, for the beginning */
       t->point[t->n-2]=t->point[t->n-1];
    else if (last[-1].age >= trail_time[kind].interval) {
       if (t->n==maxntrailpoints && nold==0) nold=1;
       t->n++;
    }
 }
 else t->n++;

 if (nold > 0) {
    t->n-=nold;
    memmove(t->point,t->point+nold,(t->n-1)*sizeof(trail_point));
 }
 t->point[t->n-1]=now;
}



static void let_trail_go(trail *t, int kind)
/* Nothing makes it longer any more */
{
 int nold=age_trail(t,kind);

 if (t->n==0) return;
 t->point[t->n-1].opacity=0;
 if (t->point[t->n-1].age > trail_time[kind].lifetime) nold=t->n;
 t->n-=nold;
 memmove(t->point,t->point+nold,t->n*sizeof(trail_point));
}



static void clear_effects(int id)
{
 int i;

 shown_object=id;
 for (i=0; i<2; i++) {
     vortex[i].n=0;
     avg_lift[i]=0;
 }
 for (i=0; i<maxnpipes; i++) {
     smoke[i].n=0;
     contrail[i].n=0;
     flame[i]=0;
     broken[i]=0;
     opening[i]=-1;       /* It has no way to go to its first position */
 }
}



static void update_pipe(const exhaust *e, int pipe)
{
 engine_state s=state_of(e);
 trail_point  gas={{0}};
 float        wanted=wanted_opening(e->object,s);
 float        soot;

 if (opening[pipe] < 0) opening[pipe]=wanted;
 opening[pipe]+=limited(wanted-opening[pipe], -1.2*dtperframe,1.2*dtperframe);
 flame[pipe]  +=limited(s.burner-flame[pipe], -5*dtperframe,  5*dtperframe);
 if (e->object==F14 && mods[MOD_FLAMES]) move_F14_nozzle(e,pipe);
 if (!mods[MOD_SMOKE]) {
    smoke[pipe].n=contrail[pipe].n=0;
    return;
 }

 gas.pos   =in_the_world(pipe_end(e));
 gas.speed =svmult(70*s.power,rot_to_plane(exhaust_direction(e)));
 gas.radius=end_radius(e,pipe);

 /* The flame of the afterburner burns the soot too */
 soot=e->smoke*SQR(s.power)*(1-limited(3*flame[pipe],0,0.9));
 if (e->kind==PISTON && s.running) soot=e->smoke*(0.3+0.7*SQR(s.power));
 gas.opacity=0.5*soot*atmospheric_density(z)/1.225;
 if (s.running) broken[pipe]=0;         /* The pilot has started it again */
 if (broken[pipe] > 0) {
    /* Oil on hot metal */
    broken[pipe]-=dtperframe;
    gas.opacity=0.95*limited(broken[pipe]/8,0,1);
    gas.radius*=1.7;
 }
 update_trail(&smoke[pipe],SMOKE,gas);

 /* The rocket of the X-15 burns ammonia, which gives a lot more water */
 gas.opacity=0;
 if (s.running && !(e->object==HARRIER && e->smoke==0))
    gas.opacity=0.7*contrail_strength(e->kind==ROCKET ? 4 : 1);
 update_trail(&contrail[pipe],CONTRAIL,gas);
}



void engine_breaks(int kind, int engine)
/* With a bang, and smoke for a while */
{
 extern cartvektor  v;
 static const short metal[]={DARKGRAY,LIGHTGRAY};
 int i, pipe=0;

 for (i=0; i<nexhausts; i++) {
     const exhaust *e=exhausts+i;

     if (e->object!=poly_plane_id[current_model]) continue;
     if (e->kind==kind && e->engine==engine && e->smoke > 0) {
        cartvektor pos=in_the_world(pipe_end(e));

        broken[pipe]=25;
        if (mods[MOD_EXPLOSIONS]) {
           fireball(pos,v,1.6);
           throw_scraps(pos,v,12,0.12,metal,2,8);
        }
     }
     pipe++;
 }
 if (mods[MOD_EXPLOSIONS]) play_wav(EXPLODE_WAV, 180, 128, 1100, false);
}



static void update_after_the_end()
/* The aircraft has gone. What it has left in the air is still there. */
{
 int i;

 for (i=0; i<2; i++) let_trail_go(&vortex[i],VORTEX);
 for (i=0; i<maxnpipes; i++) {
     let_trail_go(&smoke[i],SMOKE);
     let_trail_go(&contrail[i],CONTRAIL);
 }
}



void update_effects()
/* Once for each frame, also when nothing of it is drawn */
{
 int id=poly_plane_id[current_model];
 int i, pipe=0;

 update_blasts();
 if (aircraft_is_broken()) {
    update_wreck();
    update_after_the_end();
    return;
 }

 if (id != shown_object) clear_effects(id);
 effect_time=fmod(effect_time+dtperframe,2*PI);

 for (i=0; i<nexhausts; i++) if (exhausts[i].object==id) {
     open_nozzle(i,mods[MOD_FLAMES]);
     update_pipe(exhausts+i,pipe++);
 }

 for (i=0; i<ntips; i++) {
     int side;

     if (tips[i].object!=id) continue;
     for (side=0; side<2; side++) {
         cartvektor  tip =object[id].vertex[side==0 ? tips[i].port : tips[i].starboard];
         float       lift=2*(side==0 ? port_lift : stb_lift);

         avg_lift[side]+=(lift-avg_lift[side])*limited(dtperframe/0.1,0,1);
         if (mods[MOD_VAPOR]) update_trail(&vortex[side],VORTEX, wing_tip_air(tip,avg_lift[side]));
         else vortex[side].n=0;
     }
 }
}


/* ---------- Drawing ---------- */

/* The queue does not copy the colors, so they stay here until the next frame */
#define maxncolors 60000
static int corner_colors[maxncolors];
static int ncolors=0;

void queue_shaded_behind(const cartvektor *corner, const int *color, int ncorners, float behind)
/* Sorted as if it was so much farther away */
{
 int *kept=corner_colors+ncolors;

 if (ncolors+ncorners > maxncolors) return;
 ncolors+=ncorners;
 memcpy(kept,color,ncorners*sizeof(int));
 shaded_polygon_to_queue(corner,kept,ncorners,behind);
}



void queue_shaded(const cartvektor *corner, const int *color, int ncorners)
{
 queue_shaded_behind(corner,color,ncorners,0);
}



float sunlight(void)
/* From 1 down to 0.15 at night, as setup_palette() has it */
{
 return(verpal[WHITE_SHADE].r/63.0);
}



static cartvektor from_observer(cartvektor body)
/* Not by way of the world inside of the cockpit, as for the aircraft itself */
{
 if (viewpoint==8 || viewpoint < 4) return(rot_to_plane(vminus(body,pilotpos)));
 return(vplus(vektor(x-viewx,y-viewy,z-viewz),rot_to_plane(body)));
}



typedef struct {
   cartvektor pos;               /* From the observer */
   float      radius, opacity;
   } trail_sample;

static trail_sample look_of(const trail_point *p, int kind)
{
 const float  age=p->age, part=age/trail_time[kind].lifetime;
 trail_sample s;
 float        smallest;

 s.pos=vminus(p->pos,vektor(viewx,viewy,viewz));
 s.radius =p->radius;
 s.opacity=p->opacity*(1-part);

 if (kind==VORTEX) {
    float square=SQR(p->radius)-p->decay*age;

    /* It winds up behind the wing, and begins as a thin line */
    s.radius=square > 0 ? 1.2*sqrt(square)*limited(0.25+age/0.12,0,1) : 0;
    s.opacity*=0.85*(1-exp(-s.radius/0.12));
 }
 if (kind==SMOKE) {
    s.radius+=0.8*age;
    s.opacity/=1+age;
 }
 if (kind==CONTRAIL) {
    /* It needs some time to cool down. The wake of the aircraft makes it wider later. */
    s.radius+=1.1*sqrt(age);
    s.opacity*=limited((age-0.05)/0.12,0,1);
 }

 /* It ends some meters in front of the eye, as there is no way to cut it there */
 s.opacity*=limited((VPRIK(s.pos,viewfront)-6)/12,0,1);
 s.opacity*=1-haze_at(sqrt(SQR(s.pos.x)+SQR(s.pos.y)));

 /* Lines that are thinner than a pixel would be interrupted */
 smallest=0.8*sqrt(VPRIK(s.pos,s.pos))*scrnwidth/(viewdist*xpixels);
 if (s.radius < smallest) {
    s.opacity*=s.radius/smallest;
    s.radius  =smallest;
 }
 return(s);
}



static int trail_color(int kind, float opacity)
{
 float light=sunlight();

 if (kind==SMOKE) return(makeacol(62*light,54*light,48*light, 255*opacity));
 return(makeacol(240*light,244*light,255*light, 255*opacity));
}



static void draw_puff(const trail_sample *s, int color)
/* A round cloud, invisible at its edge */
{
 cartvektor corner[10];
 int        colors[10], i;

 corner[0]=s->pos;
 colors[0]=color;
 for (i=1; i<10; i++) {
     float angle=i*PI/4;

     corner[i]=vplus(s->pos,vplus(svmult(1.3*s->radius*cos(angle),viewleft),
                                  svmult(1.3*s->radius*sin(angle),viewtop)));
     colors[i]=makeacol(0,0,0,0);
 }
 queue_shaded(corner,colors,10);
}



#define maxnpieces 12

static int pieces_of(const trail_point *a, const trail_point *b, int kind)
/* The points can be too far apart where the look of the trail changes: where a contrail
   begins, and where it goes by close to the eye */
{
 cartvektor from =vminus(a->pos,vektor(viewx,viewy,viewz));
 cartvektor along=vminus(b->pos,a->pos);
 float      square=VPRIK(along,along)+1e-6;
 cartvektor nearest=vplus(from,svmult(limited(-VPRIK(from,along)/square,0,1),along));
 int        n=1+(int)limited(3*sqrt(square)/(sqrt(VPRIK(nearest,nearest))+5), 0,maxnpieces-1);

 return(kind==CONTRAIL && a->age < 0.4 && n < 4 ? 4 : n);
}



static void draw_trail(const trail *t, int kind)
/* A band that always turns its flat side to the observer, solid in the middle and
   invisible at the edges */
{
 static trail_sample sample[maxntrailpoints*2];
 const int  room=maxntrailpoints*2-maxnpieces;
 cartvektor last_edge[3];
 int        last_color=0;
 int        i, j, n=0;

 for (i=t->n-1; i>=0 && n<room; i--) {
     const trail_point *p=t->point+i, *next=t->point+(i > 0 ? i-1 : 0);
     int                pieces;

     sample[n++]=look_of(p,kind);
     if (i==0 || (p->opacity==0 && next->opacity==0)) continue;
     pieces=pieces_of(p,next,kind);
     for (j=1; j<pieces; j++) {
        trail_point between=*p;
        float       part=j/(float)pieces;

        between.pos      =vplus(p->pos,svmult(part,vminus(next->pos,p->pos)));
        between.age     +=part*(next->age-p->age);
        between.opacity +=part*(next->opacity-p->opacity);
        between.radius  +=part*(next->radius-p->radius);
        sample[n++]=look_of(&between,kind);
     }
 }

 for (i=0; i<n; i++) {
     const trail_sample *s=sample+i;
     cartvektor along=unit(vminus(sample[i<n-1 ? i+1 : i].pos,sample[i>0 ? i-1 : i].pos));
     cartvektor aside=vkryds(along,s->pos);
     cartvektor edge[3], corner[4];
     float      passing=sqrt(VPRIK(aside,aside)); /* How close its line comes to the eye */
     float      band=limited((passing/(s->radius+1e-6)-2)/3,0,1);
     int        color=trail_color(kind,band*s->opacity);

     /* Someone who looks along the trail sees no band, but many clouds in a row */
     if (band < 1 && s->opacity > 0) draw_puff(s,trail_color(kind,0.4*(1-band)*s->opacity));
     aside=svmult(s->radius,unit(aside));
     edge[0]=vplus(s->pos,aside);
     edge[1]=s->pos;
     edge[2]=vminus(s->pos,aside);

     if (i > 0 && (s->opacity > 0 || sample[i-1].opacity > 0)) for (j=0; j<2; j++) {
        const int none=makeacol(0,0,0,0);
        const int side[2][4]={{none,last_color,color,none}, {last_color,none,none,color}};

        corner[0]=last_edge[j];
        corner[1]=last_edge[j+1];
        corner[2]=edge[j+1];
        corner[3]=edge[j];
        queue_shaded(corner,side[j],4);
     }
     memcpy(last_edge,edge,sizeof(edge));
     last_color=color;
 }
}



/* A flame is made of rings around its axis */
typedef struct {
   float x, radius;              /* Distance from the end of the pipe */
   float density;                /* How much light comes from one meter of it */
   float r, g, b;                /* 0 to 1 */
   } flame_ring;

#define FLAME_SIDES 12

static void draw_rings(cartvektor start, cartvektor axis, const flame_ring *ring, int nrings, float room)
/* The gas is transparent, so its brightness depends on how much of it is in the line of
   sight. That is calculated for the surface: nothing at the edge, most in the middle. */
{
 cartvektor side=unit(vkryds(axis,fabs(axis.z) < 0.9 ? vektor(0,0,1) : vektor(1,0,0)));
 cartvektor up  =vkryds(side,axis);
 cartvektor normal[FLAME_SIDES], pos[2][FLAME_SIDES];
 int        color[2][FLAME_SIDES];
 int        i, j;

 for (j=0; j<FLAME_SIDES; j++) {
     float angle=2*PI*j/FLAME_SIDES;

     normal[j]=vplus(svmult(cos(angle),up),svmult(sin(angle),side));
 }

 for (i=0; i<nrings; i++) {
     float      behind=ring[i].x, radius=ring[i].radius, density=ring[i].density;
     cartvektor middle;

     if (behind > room) {   /* It hits the ground and spreads */
        radius +=0.4*(behind-room);
        density*=0.5;
        behind  =room;
     }
     middle=vplus(start,svmult(behind,axis));

     for (j=0; j<FLAME_SIDES; j++) {
         cartvektor p    =vplus(middle,svmult(radius,normal[j]));
         float      dist =sqrt(VPRIK(p,p))+1e-3;
         float      along=VPRIK(p,axis)/dist;
         float      depth=radius*fabs(VPRIK(p,normal[j]))/dist/(1-SQR(along)+0.04);
         float      gas;

         if (depth > 5*radius) depth=5*radius;
         gas=density*depth*limited((dist-1)/3,0,1);
         pos[i & 1][j]=p;
         color[i & 1][j]=makelight(255*(1-exp(-gas*ring[i].r)),
                                   255*(1-exp(-gas*ring[i].g)),
                                   255*(1-exp(-gas*ring[i].b)));
     }

     if (i > 0) for (j=0; j<FLAME_SIDES; j++) {
        int        next=(j+1) % FLAME_SIDES, now=i & 1;
        cartvektor corner[4];
        int        colors[4];

        corner[0]=pos[!now][j];    colors[0]=color[!now][j];
        corner[1]=pos[!now][next]; colors[1]=color[!now][next];
        corner[2]=pos[now][next];  colors[2]=color[now][next];
        corner[3]=pos[now][j];     colors[3]=color[now][j];
        queue_shaded(corner,colors,4);
     }
 }
}



static float room_for_flame(cartvektor start, cartvektor direction, float length)
/* World coordinates. Until the ground, the deck, or the blast deflector of a catapult. */
{
 const int steps=6;
 float     room=room_before_JBD(start);
 float     last_height=1;
 int       i;

 if (start.z-groundalt(start.x,start.y) > 200) return(length);
 for (i=0; i<=steps && length*i/steps < room; i++) {
     cartvektor p=vplus(start,svmult(length*i/steps,direction));
     float      height=p.z-surface_at(p);

     if (height < 0) {
        if (i==0) return(0);
        return(length/steps*(i-height/(height-last_height)));
     }
     last_height=height;
 }
 return(room < length ? room : length);
}



static float flicker(int number)
{
 return(1+0.05*sin(67*effect_time+2*number)+0.04*sin(109*effect_time+5*number));
}



static flame_ring flame_ring_of(float ringx, float radius, float density, float r, float g, float b)
{
 flame_ring ring;

 ring.x=ringx;
 ring.radius=radius;
 ring.density=density;
 ring.r=r; ring.g=g; ring.b=b;
 return(ring);
}



static void draw_burner_flame(cartvektor start, cartvektor direction, float radius, float burner, int pipe)
/* The gas leaves with more than the speed of sound, and its pressure swings around that of
   the air: it is bright where it is compressed. These are the "shock diamonds". */
{
 enum {NOUTER=11, PERIOD=6, NCORE=6*PERIOD+1};
 flame_ring ring[NCORE];
 cartvektor from=from_observer(start), axis=rot_to_plane(direction);
 float      thin  =1-atmospheric_density(z)/1.225;   /* Then the flame gets wider and longer */
 float      bright=(1.1-0.2*sunlight())*flicker(pipe);
 float      length=radius*(5+11*burner)*(1+0.5*thin)*flicker(pipe+2);
 float      room  =room_for_flame(in_the_world(start),axis,length);
 float      period=2.3*radius*(1+0.5*thin);
 int        i;

 if (room <= 0) return;
 for (i=0; i<NOUTER; i++) {
     float t=i/(NOUTER-1.0), c=limited(4*t,0,1);
     float wide=(1+thin*limited(3*t,0,1))*(1+0.6*t*(1-t))*sqrt(1-t*t);

     ring[i]=flame_ring_of(length*t, radius*wide, bright*(0.4+0.6*burner)*0.8*(1-t)/radius,
                           0.45+0.55*c, 0.55-0.25*t, 1.0-0.75*c-0.15*t);
 }
 draw_rings(from,axis,ring,NOUTER,room);

 for (i=0; i<NCORE; i++) {
     float behind=period*i/PERIOD, t=behind/(0.85*length);
     float swing =fabs(cos(PI*i/PERIOD));

     if (t > 1) break;
     ring[i]=flame_ring_of(behind, radius*(0.3+0.4*swing)*(1-0.5*t)*(1+0.5*thin),
                           bright*(0.5+0.5*burner)*(0.5+2.2*SQR(1-swing))*(1-t)/radius,
                           1.0, 0.75+0.15*(1-swing), 0.4+0.35*(1-swing));
 }
 draw_rings(from,axis,ring,i,room);
}



static void draw_rocket_flame(const exhaust *e, engine_state s, int pipe)
{
 enum {NRINGS=13};
 flame_ring ring[2*NRINGS];
 cartvektor start=pipe_end(e), direction=exhaust_direction(e);
 cartvektor from=from_observer(start), axis=rot_to_plane(direction);
 float      radius=e->closed, wide=4, length=9*radius, density=0.12, room;
 int        i;

 if (e->object==X15) {
    /* Less and less air holds the gas together */
    float pressure=atmospheric_pressure(z)/101.3;

    wide   =limited(pow(pressure+1e-6,-0.3),1,7);
    length =radius*(12+10*s.power)*pow(wide,0.7);
    density=(1.0-0.4*sunlight())*(0.4+0.6*s.power)/wide;
 }
 length*=flicker(pipe);
 room=room_for_flame(in_the_world(start),axis,length);
 if (room <= 0) return;

 for (i=0; i<NRINGS; i++) {
     float t=i/(NRINGS-1.0), r;

     if (e->object==X15) r=radius*(1+(wide-1)*limited(1.7*sqrt(t),0,1))*sqrt(1-SQR(t)*t);
     else                r=radius*(1+(wide-1)*t);
     ring[i]=flame_ring_of(length*t, r, density*0.8*SQR(1-t)/radius, 0.85,0.72,0.95-0.45*t);
 }
 draw_rings(from,axis,ring,NRINGS,room);
 if (e->object!=X15) return;

 for (i=0; i<2*NRINGS; i++) {
     float t=i/(2*NRINGS-1.0), swing=fabs(cos(PI*i/5));

     ring[i]=flame_ring_of(0.75*length*t, radius*(0.45+0.4*swing)*(1-0.6*t)*(1+0.4*(wide-1)*t),
                           density*(0.8+1.5*SQR(1-swing))*(1-t)/radius, 1.0,0.88,0.62);
 }
 draw_rings(from,axis,ring,2*NRINGS,room);
}



static void draw_piston_flame(const exhaust *e, engine_state s, int pipe)
/* Short and blue, and only seen in the dark */
{
 flame_ring ring[5];
 float      bright=(1-sunlight())*(0.4+0.6*s.power)*flicker(pipe);
 int        i;

 if (bright < 0.05) return;
 for (i=0; i<5; i++)
     ring[i]=flame_ring_of(0.12*i, e->closed*(1.2-0.2*i), bright*(1-0.2*i)/e->closed,
                           0.35+0.15*i, 0.45, 1.0-0.15*i);
 draw_rings(from_observer(pipe_end(e)),rot_to_plane(exhaust_direction(e)),ring,5,10);
}



static void make_ring(cartvektor *ring, cartvektor middle, cartvektor flow, cartvektor up, float radius)
/* Eight points, clockwise for someone who looks into the pipe from its end, like those of
   the F-14 in the 3D model. The result is relative to the observer. */
{
 cartvektor side=vkryds(up,flow);
 int        i;

 for (i=0; i<8; i++) {
     float angle=(i+0.5)*PI/4;

     ring[i]=from_observer(vplus(middle,vplus(svmult(radius*cos(angle),up),
                                              svmult(radius*sin(angle),side))));
 }
}



static void draw_wall(const cartvektor *start, const cartvektor *end, short color)
/* The outside of a pipe, between two rings */
{
 int i;

 for (i=0; i<8; i++) {
     int        next=(i+1) % 8;
     cartvektor corner[4];

     corner[0]=end[i];
     corner[1]=end[next];
     corner[2]=start[next];
     corner[3]=start[i];
     solid_polygon_to_queue(corner,4,color);
 }
}



static int hot_metal(float gray, float turbine, float burner)
/* With the light of the day, dark red from the turbine, and yellow from the afterburner */
{
 gray*=255*sunlight();
 return(makecol(limited(gray+200*turbine+255*burner,0,255),
                limited(gray+ 50*turbine+205*burner,0,255),
                limited(gray+ 10*turbine+140*burner,0,255)));
}



static void draw_inside(const cartvektor *bottom, const cartvektor *end, engine_state s, float burner)
/* The bottom of the pipe with the glow of the turbine, or of the afterburner, and the
   inside of its wall */
{
 float      turbine=SQR(s.power)*(1-burner)*(1-0.4*sunlight());
 int        glow=hot_metal(0.11,0.55*turbine,burner);
 int        edge=hot_metal(0.08,0.15*turbine,0.8*burner);
 int        rim =hot_metal(0.18,0.03*turbine,0.35*burner);
 int        color[10], i;
 cartvektor corner[10];

 color[0]=color[1]=rim;
 color[2]=color[3]=edge;
 for (i=0; i<8; i++) {
     int        next=(i+1) % 8;
     cartvektor normal;

     corner[0]=end[next];
     corner[1]=end[i];
     corner[2]=bottom[i];
     corner[3]=bottom[next];
     normal=vkryds(vminus(corner[1],corner[0]),vminus(corner[2],corner[1]));
     if (VPRIK(normal,corner[0]) < 0) queue_shaded(corner,color,4);
 }
 /* One polygon for all of the bottom, with its brightest corner in the middle: it may be
    just behind the end of the body, and must not be sorted apart */
 corner[0]=svmult(0.5,vplus(bottom[0],bottom[4]));
 color[0] =glow;
 for (i=1; i<10; i++) {
     corner[i]=bottom[(9-i) % 8];
     color[i] =edge;
 }
 queue_shaded(corner,color,10);
}



static void draw_nozzle(const exhaust *e, engine_state s, int pipe)
/* What the 3D models do not have: the flaps of the F-104, the turning nozzles of the
   Harrier, and the inside of the pipes */
{
 const cartvektor zenith=vektor(0,0,1);
 cartvektor start=pipe_start(e), flow=exhaust_direction(e), end=pipe_end(e);
 cartvektor ring[3][8], bottom[8];
 int        i;

 if (e->object==HARRIER) {
    /* An elbow, from the side of the body to where the exhaust goes */
    cartvektor out  =outwards(e);
    cartvektor up   =vkryds(out,flow);
    short      color=e->smoke > 0 ? DARKGRAY : BLUE;

    make_ring(ring[0],vplus(start,svmult(-0.06,out)),out,up,0.25);
    make_ring(ring[1],vplus(start,vplus(svmult(0.10,out),svmult(0.08,flow))),
              unit(vplus(out,flow)),up,0.25);
    make_ring(ring[2],end,flow,up,end_radius(e,pipe));
    make_ring(bottom,vplus(end,svmult(-0.12,flow)),flow,up,0.9*end_radius(e,pipe));
    draw_wall(ring[0],ring[1],color);
    draw_wall(ring[1],ring[2],color);
    if (e->smoke==0) s.power=0;   /* Air from the fan does not make it glow */
 }
 if (e->object==F104) {
    for (i=0; i<8; i++) ring[1][i]=from_observer(object[F104].vertex[e->vertex+i]);
    make_ring(ring[2],end,flow,zenith,end_radius(e,pipe));
    make_ring(bottom,start,flow,zenith,0.50);
    draw_wall(ring[1],ring[2],DARKGRAY);
 }
 if (e->object==F14) {
    for (i=0; i<8; i++) ring[2][i]=from_observer(object[F14].vertex[e->vertex+8+i]);
    /* A surface of the body goes across the start of the pipe. The bottom has to be well
       in front of that, or the queue may put it behind. */
    make_ring(bottom,vplus(start,svmult(0.35,flow)),flow,zenith,
              0.63+(end_radius(e,pipe)-0.63)*0.35/e->length);
 }
 if (e->object==U2) {
    make_ring(ring[2],vplus(start,svmult(0.02,flow)),flow,zenith,e->closed);
    memcpy(bottom,ring[2],sizeof(bottom));
 }

 /* The end is open towards the observer? */
 if (VPRIK(from_observer(end),rot_to_plane(flow)) < 0)
    draw_inside(bottom,ring[2],s,flame[pipe]);
}



void draw_ground_effects(void)
/* Lies on the ground, below everything else */
{
 extern void sort_poly_queue(void), draw_poly_queue(void);

 ncolors=0;
 draw_blast_marks();
 sort_poly_queue();
 draw_poly_queue();
}



void draw_effects(bool show_plane)
/* Adds everything to the queue, to be sorted together with the aircraft */
{
 const bool inside=(viewpoint==8 || viewpoint < 4 || viewpoint==10);
 float      dist=sqrt(SQR(x-viewx)+SQR(y-viewy)+SQR(z-viewz));
 int        i, pipe=0;

 if (shown_object!=poly_plane_id[current_model] && !aircraft_is_broken()) return;
 ncolors=0;

 for (i=0; i<2; i++) draw_trail(&vortex[i],VORTEX);
 for (i=0; i<maxnpipes; i++) {
     draw_trail(&smoke[i],SMOKE);
     draw_trail(&contrail[i],CONTRAIL);
 }
 draw_blasts();
 if (aircraft_is_broken()) {
    draw_wreck();
    return;
 }

 /* The surfaces of the body are not drawn when seen from inside, so they do not hide what
    is behind them. Only the pilot of the F-14 can look past it at the flames. */
 if (inside && shown_object!=F14) show_plane=false;

 if (show_plane && mods[MOD_FLAMES]) for (i=0; i<nexhausts; i++) {
    const exhaust *e=exhausts+i;
    engine_state   s;

    if (e->object!=shown_object) continue;
    s=state_of(e);
    if (e->kind==JET && dist < 1000) draw_nozzle(e,s,pipe);
    if (flame[pipe] > 0)
       draw_burner_flame(pipe_end(e),exhaust_direction(e),end_radius(e,pipe),flame[pipe],pipe);
    if (e->kind==ROCKET && s.running) draw_rocket_flame(e,s,pipe);
    if (e->kind==PISTON && s.running && dist < 1000) draw_piston_flame(e,s,pipe);
    pipe++;
 }
}
