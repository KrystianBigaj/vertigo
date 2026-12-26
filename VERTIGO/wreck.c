/* WRECK.C */
/* What becomes of an aircraft that has hit something, or whose wings had to carry too much.

   Its 3D model is cut into parts, each with a joint to the next one towards the middle. An
   impact breaks the joints that are too weak for it. What still hangs together is one body,
   which flies, falls, bounces and slides on its own, and may break again when it hits the
   ground the next time. The fuel explodes and burns: see BLAST.C. */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <allegro.h>

#include "bool.h"
#include "objects/objects.h"
#include "vertigo.h"
#include "polygrap.h"
#include "carrier.h"
#include "config.h"
#include "map.h"
#include "message.h"
#include "mods.h"
#include "mymath.h"
#include "effects.h"
#include "blast.h"
#include "sound.h"
#include "wreck.h"

extern object3D     object[maxnobjects];
extern int          poly_plane_id[nmodels];
extern short        current_model, npropengines, groundtype;
extern propengine   pengine[maxnpropengines+1];
extern cartvektor   front, left, top, v, wind, sun;
extern float        x, y, z, wfront, wleft, wtop, G, dt, dtperframe, gpull;
extern float        viewx, viewy, viewz, traildist;
extern float        port_lift, stb_lift;
extern int          world, airfieldalt, ntargets, selected_target;
extern target_specs target[maxntargets];

/* In MYMATH.C, GRAPHICS.C and FLTMODEL.C */
cartvektor vplus(cartvektor a, cartvektor b);
cartvektor vminus(cartvektor a, cartvektor b);
cartvektor vkryds(cartvektor a, cartvektor b);
cartvektor svmult(float a, cartvektor b);
cartvektor rot_to_plane(cartvektor a);
float atmospheric_density(float h);
float get_aircraft_empty_weight();
float get_aircraft_fuel_weight();


/* ---------- Where the aircraft break ---------- */

#define ANY 99

enum {OUTER=1, ROOT=2};

typedef struct {
   int   object;                 /* The aircraft */
   int   parent;                 /* The row of the part that holds it, counted from the first one
                                    of this aircraft. -1 for the one in the middle */
   bool  pair;                   /* This is the port side, and the other one has the same */
   int   wing;                   /* What can break off in flight */
   float x0, x1, y0, y1, z0, z1; /* What is in this box, and not in one of those before it */
   float mass;                   /* Percent of the aircraft */
   float strength;               /* The impact that breaks its joint, in m/s */
   } part_row;

static const part_row rows[] = {
   {F14,      1, true,  OUTER,  -ANY, ANY,   6.4, ANY,   0.3, ANY,   1.6, 10},
   {F14,      7, true,  ROOT,   -ANY, ANY,   3.3, ANY,   0.3, ANY,   4.5, 17},
   {F14,      5, true,  0,      -ANY,-2.9,  2.25, ANY,  -ANY, 0.35,  1.5, 13},  /* Tailplanes */
   {F14,      5, true,  0,      -ANY,-3.1,   0.4, ANY,  0.62, ANY,   1.2, 12},  /* Fins */
   {F14,      6, false, 0,       8.2, ANY,  -ANY, ANY,  -ANY, ANY,   2.5,  8},  /* Radome */
   {F14,      8, true,  0,      -ANY,-1.9,  0.72, ANY,  -ANY, ANY,    11, 26},  /* Engines */
   {F14,      8, false, 0,       3.2, ANY, -0.95,0.95,  -ANY, ANY,    13, 20},  /* Cockpit */
   {F14,      8, true,  0,      -1.9, ANY,  0.95, ANY,  -ANY, ANY,     8, 28},  /* Intakes */
   {F14,     -1, false, 0,      -ANY, ANY,  -ANY, ANY,  -ANY, ANY,    20,  0},

   {F104,     1, false, 0,      -ANY, ANY,  -ANY, ANY,  2.25, ANY,     2, 12},  /* Tailplane */
   {F104,     4, false, 0,      -ANY,-3.0,  -ANY, ANY,  0.86, ANY,     2, 15},
   {F104,     7, true,  ROOT,     -3, 0.8,  1.12, ANY,  -ANY, 0.1,     4, 16},
   {F104,     5, false, 0,       7.2, ANY,  -ANY, ANY,  -ANY, ANY,     2,  9},
   {F104,     7, false, 0,      -ANY,-3.2,  -ANY, ANY,  -ANY, ANY,    20, 22},  /* Engine */
   {F104,     8, false, 0,      3.85, ANY,  -ANY, ANY,  -ANY, ANY,    16, 20},
   {F104,     8, true,  0,      -3.2, ANY,  0.68, ANY,  -ANY, ANY,     3, 14},
   {F104,     8, false, 0,      -ANY, 0.6,  -ANY, ANY,  -ANY, ANY,    22, 27},
   {F104,    -1, false, 0,      -ANY, ANY,  -ANY, ANY,  -ANY, ANY,    20,  0},

   {HARRIER,  1, true,  OUTER,    -4, 1.6,   2.5, ANY,  -ANY, ANY,     2, 10},
   {HARRIER,  8, true,  ROOT,     -3, 1.6,  1.25, ANY,  -ANY, ANY,     4, 16},
   {HARRIER,  6, true,  0,      -ANY,-4.4,  0.22, ANY,  -ANY, ANY,     1, 12},
   {HARRIER,  6, false, 0,      -ANY,-3.1,  -ANY, ANY,  0.66, ANY,   1.5, 12},
   {HARRIER,  5, false, 0,       5.7, ANY,  -ANY, ANY,  -ANY, ANY,     2,  8},
   {HARRIER,  8, false, 0,      3.35, ANY,  -ANY, ANY,  -ANY, ANY,    12, 18},
   {HARRIER,  7, false, 0,      -ANY,-2.9,  -ANY, ANY,  -ANY, ANY,     9, 20},
   {HARRIER,  8, false, 0,      -ANY,-0.3,  -ANY, ANY,  -ANY, ANY,    22, 28},
   {HARRIER, -1, false, 0,      -ANY, ANY,  -ANY, ANY,  -ANY, ANY,    36,  0},

   {U2,       1, true,  OUTER,    -3,   3,   6.3, ANY,  -ANY, ANY,     3,  8},
   {U2,       8, true,  ROOT,     -3,   3,   1.0, ANY,  -ANY, ANY,     8, 12},
   {U2,       6, true,  0,      -ANY,-5.2,  0.32, ANY,  -ANY, ANY,   1.2, 10},
   {U2,       6, false, 0,      -ANY,-5.4,  -ANY, ANY,  0.61, ANY,     2, 11},
   {U2,       5, false, 0,       5.6, ANY,  -ANY, ANY,  -ANY, ANY,     4,  9},
   {U2,       8, false, 0,       3.1, ANY,  -ANY, ANY,  -ANY, ANY,    14, 16},
   {U2,       7, false, 0,      -ANY,-4.3,  -ANY, ANY,  -ANY, ANY,    10, 15},
   {U2,       8, false, 0,      -ANY,-0.9,  -ANY, ANY,  -ANY, ANY,    20, 20},
   {U2,      -1, false, 0,      -ANY, ANY,  -ANY, ANY,  -ANY, ANY,    28,  0},

   {X15,      7, true,  ROOT,   -2.6, 1.6,  1.12, ANY,  -ANY, ANY,     3, 16},
   {X15,      6, true,  0,      -ANY,-2.9,  1.12, ANY,  -ANY, ANY,   2.5, 14},
   {X15,      6, false, 0,      -ANY,-2.0,  -ANY, ANY,  0.76, ANY,     3, 15},
   {X15,      6, false, 0,      -ANY,-2.8,  -ANY, ANY,  -ANY,-0.76,    2,  9},
   {X15,      5, false, 0,       7.9, ANY,  -ANY, ANY,  -ANY, ANY,     4,  9},
   {X15,      8, false, 0,       3.5, ANY,  -ANY, ANY,  -ANY, ANY,    14, 20},
   {X15,      7, false, 0,      -ANY,-2.2,  -ANY, ANY,  -ANY, ANY,    22, 24},
   {X15,      8, false, 0,      -ANY, 1.0,  -ANY, ANY,  -ANY, ANY,    22, 27},
   {X15,     -1, false, 0,      -ANY, ANY,  -ANY, ANY,  -ANY, ANY,    22,  0},

   {CORSAIR,  1, true,  OUTER,    -3, ANY,  1.97, ANY,  -ANY, ANY,     5, 14},
   {CORSAIR,  7, true,  ROOT,     -3, ANY,  0.63, ANY,  -ANY, ANY,     5, 20},
   {CORSAIR,  5, true,  0,      -ANY,-5.7,   0.2, ANY,  -ANY, ANY,     1, 11},
   {CORSAIR,  5, false, 0,      -ANY,-4.8,  -ANY, ANY,  0.75, ANY,     1, 11},
   {CORSAIR,  7, false, 0,      0.95, ANY,  -ANY, ANY,  -ANY, ANY,    27, 16},  /* Engine */
   {CORSAIR,  6, false, 0,      -ANY,-3.7,  -ANY, ANY,  -ANY, ANY,     8, 17},
   {CORSAIR,  7, false, 0,      -ANY,-1.15, -ANY, ANY,  -ANY, ANY,    14, 24},
   {CORSAIR, -1, false, 0,      -ANY, ANY,  -ANY, ANY,  -ANY, ANY,    18,  0},

   {T17,      1, true,  OUTER,    -3, ANY,   2.7, ANY,  -ANY, ANY,     3,  9},
   {T17,      7, true,  ROOT,     -3, ANY,   0.6, ANY,  -0.5, ANY,     6, 13},
   {T17,      4, false, 0,      -ANY,-3.3,  -ANY, ANY,  0.45, ANY,     3, 10},
   {T17,      7, false, 0,      0.75, ANY,  -ANY, ANY,  -ANY, ANY,    24, 14},  /* Engine */
   {T17,      7, false, 0,      -ANY,-1.5,  -ANY, ANY,  -ANY, ANY,     8, 14},
   {T17,      7, true,  0,      -ANY, ANY,   0.3, ANY,  -ANY,-0.52,  1.5,  8},  /* Wheels */
   {T17,      7, false, 0,      -ANY, ANY,  -ANY, ANY,  0.42, ANY,     5,  9},  /* Canopy */
   {T17,     -1, false, 0,      -ANY, ANY,  -ANY, ANY,  -ANY, ANY,    40,  0},

   {LM,       5, true,  0,      -ANY, ANY,   2.1, ANY,  -ANY, ANY,     4,  8},  /* Legs */
   {LM,       5, false, 0,       2.1, ANY,  -ANY, ANY,  -ANY, ANY,     4,  8},
   {LM,       6, false, 0,      -ANY,-2.1,  -ANY, ANY,  -ANY, ANY,     4,  8},
   {LM,       5, false, 0,      -ANY, ANY,  -ANY, ANY,  1.66, ANY,    30, 10},  /* The ascent stage */
   {LM,       5, false, 0,      -ANY, ANY,  -ANY, ANY,  -ANY,-0.29,    4,  9},
   {LM,      -1, false, 0,         0, ANY,  -ANY, ANY,  -ANY, ANY,    25,  0},
   {LM,       5, false, 0,      -ANY, ANY,  -ANY, ANY,  -ANY, ANY,    25, 16}
   };

#define ntablerows (int)(sizeof(rows)/sizeof(rows[0]))

/* The lift that the wings can carry, in kN: about the load that they were tested with, which
   is 1.5 times what the pilots are allowed to use. A little more for some of them, as the
   player does not feel how hard it is to pull the stick at high speed. Downwards it is less. */
static const struct {
   int   object;
   float lift;
   } wing_strength[] = {
   {F14,     3300},              /* 13 G with full tanks */
   {F104,    1030},              /* 11 G */
   {HARRIER, 1040},              /* 13 G */
   {U2,       445},              /*  4.5 G: it is very light for its size */
   {X15,      850},              /* 11 G without fuel, 6 G with it */
   {CORSAIR,  610},              /* 11.5 G */
   {T17,       88}               /*  9 G */
   };

#define nstrengths (int)(sizeof(wing_strength)/sizeof(wing_strength[0]))
#define downwards 0.8


/* ---------- The parts ---------- */

#define maxnparts   20           /* Two for each row */
#define maxnpanels  3600         /* Pieces of the surface */
#define maxncorners 8
#define maxncontacts 14
#define INTACT      255

typedef struct {
   cartvektor    corner[maxncorners];
   cartvektor    normal;
   unsigned char ncorners;
   unsigned char cut_by[maxncorners]; /* The part whose edge is there, or INTACT */
   unsigned char part;
   short         color;
   } panel;

typedef struct {
   bool       exists;
   int        parent;
   bool       attached;          /* To its parent */
   float      mass, area, strength;
   cartvektor middle, half_size;
   float      soot;              /* 0 to 1 */
   } wreck_part;

typedef struct {
   unsigned int parts;           /* One bit for each */
   cartvektor   pos, speed, spin;
   cartvektor   front, left, top;
   cartvektor   middle;          /* The center of mass, in the coordinates of the aircraft */
   cartvektor   gyration;        /* Moment of inertia around the three axes, for 1 kg */
   float        mass, area, reach;
   cartvektor   contact[maxncontacts]; /* The corners that can touch the ground, from the middle */
   int          ncontacts;
   float        hit;             /* The hardest contact in this frame, in m/s */
   float        fire;            /* Its size in m */
   float        age, wet, quiet; /* So many seconds */
   bool         asleep;
   float        height;          /* Above the deck, where it sleeps */
   } body;

static const part_row *first_row;
static int             nparts=0;
static wreck_part      parts[maxnparts];
static panel           panels[maxnpanels];
static int             npanels=0;
static body            bodies[maxnparts];
static int             nbodies=0;

static bool       broken=false;
static cartvektor origin;        /* As in BLAST.C */
static float      wreck_time;
static float      fuel;          /* What has not burnt yet, in kg */
static float      next_failure, next_explosion, last_noise; /* See wreck_time. 0: never */
static cartvektor site;          /* Of the last big explosion */
static float      site_fire;     /* The size of what still burns there. 0: nothing */
static cartvektor focus;         /* What the observer looks at */
static float      roughness;     /* Of the broken edges, in m */
static float      raised;        /* The upper part of the Lunar Module is a model of its own */



bool aircraft_is_broken(void)
{
 return(broken);
}



static cartvektor from_axes(const body *b, cartvektor a)
{
 return(vplus(svmult(a.x,b->front),vplus(svmult(a.y,b->left),svmult(a.z,b->top))));
}



static cartvektor to_axes(const body *b, cartvektor a)
{
 return(vektor(VPRIK(a,b->front),VPRIK(a,b->left),VPRIK(a,b->top)));
}



static float length_of(cartvektor a)
{
 return(sqrt(VPRIK(a,a)));
}



static float along_axis(cartvektor a, int axis)
{
 return(axis==0 ? a.x : axis==1 ? a.y : a.z);
}



static float place_noise(cartvektor place, int number)
/* From -1 to 1. The same place always has the same value, so polygons that touch each other
   there still do that when both corners are moved. */
{
 unsigned int n=(unsigned int)(int)floor(50*place.x+0.5)*73856093u
              ^ (unsigned int)(int)floor(50*place.y+0.5)*19349663u
              ^ (unsigned int)(int)floor(50*place.z+0.5)*83492791u;

 n=(n+number*2654435761u);
 n=(n ^ (n >> 15))*2246822519u;
 n=(n ^ (n >> 13))*3266489917u;
 return(((n >> 8) & 0xFFFF)/32767.5-1);
}


/* ---------- Cutting the model ---------- */

#define maxnshape 28

typedef struct {
   cartvektor    corner[maxnshape];
   unsigned char cut_by[maxnshape];
   int           n;
   cartvektor    normal;
   short         color;
   } shape;

static void add_corner(shape *s, cartvektor corner, int cut_by)
{
 if (s->n==maxnshape) return;
 s->corner[s->n]=corner;
 s->cut_by[s->n]=cut_by;
 s->n++;
}



static cartvektor torn_point(cartvektor low, cartvektor high, float part)
/* Metal does not break along a straight line. Two polygons that share this edge have to
   get the same point, so it does not depend on the direction. */
{
 cartvektor edge=vminus(high,low), p=vplus(low,svmult(part,edge));

 part+=roughness*place_noise(p,0)/length_of(edge);
 return(vplus(low,svmult(limited(part,0.04,0.96),edge)));
}



static void add_teeth(shape *s, cartvektor from, cartvektor to, bool backwards, int cut_by)
/* Between two points of a broken edge */
{
 cartvektor edge=backwards ? vminus(from,to) : vminus(to,from), start=backwards ? to : from;
 float      length=length_of(edge);
 int        i, n=(int)limited(length/(1.6*roughness),0,4);
 cartvektor aside=unit(vkryds(s->normal,edge));

 for (i=1; i<=n; i++) {
     float      part=(backwards ? n+1-i : i)/(n+1.0);
     cartvektor p=vplus(start,svmult(part,edge));

     add_corner(s,vplus(p,svmult(roughness*place_noise(p,1),aside)),cut_by);
 }
}



static void cut_shape(const shape *s, int axis, float place, int cut_by, shape *low, shape *high)
{
 const float tolerance=0.04;
 cartvektor  first={0,0,0};
 int         i, nlow=0, nhigh=0, ncuts=0;
 bool        starts_low=along_axis(s->corner[0],axis) < place;

 *low=*high=*s;
 for (i=0; i<s->n; i++) {
     float d=along_axis(s->corner[i],axis)-place;

     if (d < -tolerance) nlow++;
     if (d >  tolerance) nhigh++;
 }
 /* What only just reaches to the other side is not worth it */
 if (nhigh==0) { high->n=0; return; }
 if (nlow==0)  { low->n=0;  return; }

 low->n=high->n=0;
 for (i=0; i<s->n; i++) {
     cartvektor a=s->corner[i], b=s->corner[(i+1) % s->n], p;
     float      da=along_axis(a,axis)-place, db=along_axis(b,axis)-place;
     shape     *away, *home;

     add_corner(da < 0 ? low : high,a,s->cut_by[i]);
     if ((da < 0)==(db < 0)) continue;

     p=da < 0 ? torn_point(a,b,da/(da-db)) : torn_point(b,a,db/(db-da));
     ncuts++;
     if (ncuts % 2==1) {
        first=p;
        add_corner(low, p,cut_by);
        add_corner(high,p,cut_by);
        continue;
     }
     /* The one that the loop has started with has a gap to fill now. The other one is
        complete, but for the way back to its first corner. */
     home=starts_low ? low  : high;
     away=starts_low ? high : low;
     add_teeth(home,first,p,false,cut_by);
     add_corner(home,p,cut_by);
     add_corner(away,p,cut_by);
     add_teeth(away,p,first,true,cut_by);
 }
}



static void add_panel(const shape *s, int part)
/* All triangles of a polygon have its first corner. A broken edge is not convex, so that
   has to be one that is far away from it. */
{
 int   i, j, start=0;
 float best=-1;

 if (s->n < 3) return;
 for (i=0; i<s->n; i++) {
     float nearest=1000;

     for (j=0; j<s->n; j++) if (s->cut_by[j]!=INTACT) {
        float d=length_of(vminus(s->corner[i],s->corner[j]));

        if (d < nearest) nearest=d;
     }
     if (nearest > best) {
        best=nearest;
        start=i;
     }
 }
 /* One with many corners becomes several panels */
 for (i=1; i<s->n-1 && npanels<maxnpanels; i+=maxncorners-2) {
     panel *p=panels+npanels++;

     p->part  =part;
     p->color =s->color;
     p->normal=s->normal;
     p->ncorners=0;
     for (j=0; j<maxncorners && (j==0 || i+j-1<s->n); j++) {
         int from=(start+(j==0 ? 0 : i+j-1)) % s->n;

         p->corner[j]=s->corner[from];
         p->cut_by[j]=s->cut_by[from];
         p->ncorners++;
     }
 }
}



static bool part_is_used(int part)
{
 return(part % 2==0 || first_row[part/2].pair);
}



static float box_face(int part, int axis, int end)
/* Port has the positive side */
{
 const part_row *r=first_row+part/2;

 if (axis==0) return(end==0 ? r->x0 : r->x1);
 if (axis==2) return(end==0 ? r->z0 : r->z1);
 if (part % 2==1) return(end==0 ? -r->y1 : -r->y0);
 return(end==0 ? r->y0 : r->y1);
}



static bool reaches_into(const shape *s, int part)
{
 const float tolerance=0.04;
 int axis, i;

 for (axis=0; axis<3; axis++) {
     float lowest=1000, highest=-1000;

     for (i=0; i<s->n; i++) {
         float d=along_axis(s->corner[i],axis);

         if (d < lowest)  lowest=d;
         if (d > highest) highest=d;
     }
     if (highest < box_face(part,axis,0)+tolerance || lowest > box_face(part,axis,1)-tolerance) return(false);
 }
 return(true);
}



static void deal_out(const shape *s, int part)
/* Each part takes what is in its box, and leaves the rest to the next ones */
{
 shape inside=*s, low, high;
 int   axis, end;

 while (part < nparts && (!part_is_used(part) || !reaches_into(s,part))) part++;
 if (part >= nparts) return;

 for (axis=0; axis<3; axis++) for (end=0; end<2; end++) {
     float  face=box_face(part,axis,end);
     shape *outside=(end==0 ? &low : &high);

     if (fabs(face)==ANY) continue;
     cut_shape(&inside,axis,face,part,&low,&high);
     if (outside->n > 0) deal_out(outside,part+1);
     inside=(end==0 ? high : low);
     if (inside.n==0) return;
 }
 add_panel(&inside,part);
}



static void take_polygon(const cartvektor *corner, int ncorners, short color)
{
 shape s;
 float size;
 int   i;

 s.n=0;
 s.color=color;
 s.normal=vkryds(vminus(corner[1],corner[0]),vminus(corner[2],corner[1]));
 size=length_of(s.normal);
 if (size < 1e-5) return;        /* It has no front side. See open_nozzle(). */
 s.normal=svmult(1/size,s.normal);
 for (i=0; i<ncorners; i++) {
     add_corner(&s,corner[i],INTACT);
     s.corner[i].z+=raised;
 }
 deal_out(&s,0);
}



static float panel_area(const panel *p, cartvektor *middle)
{
 float area=0;
 int   i;

 *middle=vektor(0,0,0);
 for (i=2; i<p->ncorners; i++) {
     cartvektor a=vminus(p->corner[i-1],p->corner[0]), b=vminus(p->corner[i],p->corner[0]);
     float      part=0.5*length_of(vkryds(a,b));

     area+=part;
     *middle=vplus(*middle,svmult(part/3,vplus(p->corner[0],vplus(p->corner[i-1],p->corner[i]))));
 }
 if (area > 0) *middle=svmult(1/area,*middle);
 return(area);
}



static void measure_parts()
{
 cartvektor low[maxnparts], high[maxnparts], middle;
 float      total=0, weight=get_aircraft_empty_weight()+get_aircraft_fuel_weight();
 int        i, j;

 for (i=0; i<nparts; i++) {
     memset(parts+i,0,sizeof(wreck_part));
     low[i] =vektor( 1000, 1000, 1000);
     high[i]=vektor(-1000,-1000,-1000);
 }
 for (i=0; i<npanels; i++) {
     const panel *p=panels+i;
     wreck_part  *part=parts+p->part;
     float        area=panel_area(p,&middle);

     part->exists=true;
     part->area+=area;
     part->middle=vplus(part->middle,svmult(area,middle));
     for (j=0; j<p->ncorners; j++) {
         cartvektor c=p->corner[j], *l=low+p->part, *h=high+p->part;

         if (c.x < l->x) l->x=c.x;
         if (c.y < l->y) l->y=c.y;
         if (c.z < l->z) l->z=c.z;
         if (c.x > h->x) h->x=c.x;
         if (c.y > h->y) h->y=c.y;
         if (c.z > h->z) h->z=c.z;
     }
 }
 for (i=0; i<nparts; i++) {
     wreck_part *part=parts+i;

     if (!part->exists) continue;
     part->middle=svmult(1/(part->area+1e-6),part->middle);
     part->half_size=svmult(0.5,vminus(high[i],low[i]));
     part->mass=first_row[i/2].mass;
     total+=part->mass;
 }
 for (i=0; i<nparts; i++) {
     int row=i/2;

     parts[i].mass*=weight/total;
     parts[i].area*=0.25;        /* What a convex body shows from an average direction */
     parts[i].strength=first_row[row].strength;
     /* With the wings of the F-14 swept back, there is nothing in the box of the outer ones */
     do {
        row=first_row[row].parent;
        parts[i].parent=row < 0 ? -1 : 2*row+(first_row[row].pair ? i % 2 : 0);
     } while (row >= 0 && !parts[parts[i].parent].exists);
     parts[i].attached=(row >= 0);
 }
}



static void cut_aircraft(int id)
{
 float longest=0;
 int   i, nrows=0;

 for (i=ntablerows-1; i>=0; i--) if (rows[i].object==id) {
    first_row=rows+i;
    nrows++;
 }
 nparts=2*nrows;
 npanels=0;
 for (i=0; i<object[id].nvertices; i++)
     if (fabs(object[id].vertex[i].x) > longest) longest=fabs(object[id].vertex[i].x);
 roughness=0.06+0.018*longest;

 raised=0;
 aircraft_polygons(id,take_polygon);
 if (id==LM) {
    raised=0.35;                 /* As in outside() */
    aircraft_polygons(LM_ASCENT,take_polygon);
 }
 measure_parts();
}



static void crumple(unsigned int which, float depth)
/* Each corner goes somewhere else, but together with those that are in the same place */
{
 int i, j;

 for (i=0; i<npanels; i++) {
     panel     *p=panels+i;
     cartvektor normal={0,0,0};

     if (!(which >> p->part & 1)) continue;
     for (j=0; j<p->ncorners; j++) {
         cartvektor c=p->corner[j];

         p->corner[j]=vplus(c,svmult(depth,vektor(place_noise(c,3),place_noise(c,4),place_noise(c,5))));
     }
     for (j=2; j<p->ncorners; j++)
         normal=vplus(normal,vkryds(vminus(p->corner[j-1],p->corner[0]),vminus(p->corner[j],p->corner[0])));
     if (VPRIK(normal,normal) > 1e-9) p->normal=unit(normal);
 }
}


/* ---------- Bodies ---------- */

static void find_contacts(body *b)
/* The corners that stick out most */
{
 static const signed char direction[maxncontacts][3]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1},
    {1,1,1},{1,1,-1},{1,-1,1},{1,-1,-1},{-1,1,1},{-1,1,-1},{-1,-1,1},{-1,-1,-1}};
 cartvektor best[maxncontacts];
 float      farthest[maxncontacts];
 int        i, j, k;

 for (k=0; k<maxncontacts; k++) farthest[k]=-1000;
 for (i=0; i<npanels; i++) {
     if (!(b->parts >> panels[i].part & 1)) continue;
     for (j=0; j<panels[i].ncorners; j++) {
         cartvektor c=vminus(panels[i].corner[j],b->middle);

         for (k=0; k<maxncontacts; k++) {
             float d=c.x*direction[k][0]+c.y*direction[k][1]+c.z*direction[k][2];

             if (d > farthest[k]) {
                farthest[k]=d;
                best[k]=c;
             }
         }
     }
 }
 b->ncontacts=0;
 b->reach=0.1;
 for (k=0; k<maxncontacts; k++) {
     bool known=(farthest[k]==-1000);

     for (j=0; j<b->ncontacts; j++) {
         cartvektor d=vminus(best[k],b->contact[j]);

         if (VPRIK(d,d) < 0.01) known=true;
     }
     if (known) continue;
     b->contact[b->ncontacts++]=best[k];
     if (length_of(best[k]) > b->reach) b->reach=length_of(best[k]);
 }
}



static body make_body(unsigned int which, const body *from)
/* A piece of another body, with the motion that it had there */
{
 body       b=*from;
 cartvektor offset;
 int        i;

 b.parts=which;
 b.mass=b.area=0;
 b.middle=b.gyration=vektor(0,0,0);
 for (i=0; i<nparts; i++) if (which >> i & 1) {
    b.mass+=parts[i].mass;
    b.area+=parts[i].area;
    b.middle=vplus(b.middle,svmult(parts[i].mass,parts[i].middle));
 }
 b.middle=svmult(1/b.mass,b.middle);
 for (i=0; i<nparts; i++) if (which >> i & 1) {
    cartvektor h=parts[i].half_size, d=vminus(parts[i].middle,b.middle);
    float      share=parts[i].mass/b.mass;

    b.gyration.x+=share*((SQR(h.y)+SQR(h.z))/3+SQR(d.y)+SQR(d.z));
    b.gyration.y+=share*((SQR(h.x)+SQR(h.z))/3+SQR(d.x)+SQR(d.z));
    b.gyration.z+=share*((SQR(h.x)+SQR(h.y))/3+SQR(d.x)+SQR(d.y));
 }
 b.gyration=vplus(b.gyration,vektor(0.05,0.05,0.05));

 offset =from_axes(from,vminus(b.middle,from->middle));
 b.pos  =vplus(from->pos,offset);
 b.speed=vplus(from->speed,vkryds(from->spin,offset));
 b.hit=b.age=b.quiet=0;
 b.asleep=false;
 find_contacts(&b);
 return(b);
}



static int main_body()
/* The one with the middle of the aircraft */
{
 int i, j;

 for (i=0; i<nbodies; i++)
     for (j=0; j<nparts; j++)
         if (parts[j].exists && parts[j].parent < 0 && (bodies[i].parts >> j & 1)) return(i);
 return(0);
}



static int innermost(int part)
/* What it is still fixed to */
{
 while (parts[part].attached) part=parts[part].parent;
 return(part);
}



static bool come_apart(int number)
/* If joints of this body have broken */
{
 body         old=bodies[number];
 unsigned int left=old.parts;
 int          i, j, now=number, heaviest=number;

 for (i=0; i<nparts; i++) {
     unsigned int which=0;

     if (!(left >> i & 1)) continue;
     for (j=i; j<nparts; j++)
         if ((left >> j & 1) && innermost(j)==innermost(i)) which|=1u << j;
     if (which==old.parts) return(false);
     left&=~which;
     /* The first one takes the place of the old one */
     bodies[now]=make_body(which,&old);
     bodies[now].fire=0;
     if (bodies[now].mass > bodies[heaviest].mass) heaviest=now;
     now=(left!=0 ? nbodies++ : now);
 }
 bodies[heaviest].fire=old.fire;
 return(true);
}



static bool break_body(int number, float violence)
/* Returns false if all of its joints are strong enough */
{
 int i;

 if (!mods[MOD_PIECES]) return(false);
 for (i=0; i<nparts; i++)
     if ((bodies[number].parts >> i & 1) && parts[i].attached &&
         parts[i].strength*between(0.75,1.25) < violence) parts[i].attached=false;
 return(come_apart(number));
}



static float lightness(const body *b)
/* How easily an explosion moves it. About 1 for a wing, less for an engine. */
{
 return(limited(sqrt(60*b->area/b->mass),0.35,1.5));
}


/* ---------- Motion ---------- */

static cartvektor in_world(cartvektor local)
{
 return(vplus(origin,local));
}



static float resistance(const body *b, cartvektor arm, cartvektor direction)
/* Of 1 kg, against a push at the end of the arm: that also makes it turn */
{
 cartvektor turn=to_axes(b,vkryds(arm,direction));

 return(1+SQR(turn.x)/b->gyration.x+SQR(turn.y)/b->gyration.y+SQR(turn.z)/b->gyration.z);
}



static void push_body(body *b, cartvektor arm, cartvektor push)
/* In m/s for the whole of it */
{
 cartvektor turn=to_axes(b,vkryds(arm,push));

 turn.x/=b->gyration.x;
 turn.y/=b->gyration.y;
 turn.z/=b->gyration.z;
 b->speed=vplus(b->speed,push);
 b->spin =vplus(b->spin,from_axes(b,turn));
}



static void float_and_sink(body *b, float surface_height, float step)
/* The water slows it down, and lifts what is below the surface */
{
 const float floats=1+3*lightness(b); /* At first there is still air in it */
 int   i, nwet=0;
 float part;

 for (i=0; i<b->ncontacts; i++)
     if (b->pos.z+from_axes(b,b->contact[i]).z < surface_height) nwet++;
 if (nwet==0) return;

 if (b->wet==0 && b->speed.z < -2) {
    cartvektor pos=in_world(b->pos);

    pos.z=0;
    splash(pos,limited((0.35+0.02*fabs(b->speed.z))*b->reach,0.8,9));
 }
 b->wet+=step;
 part=nwet/(float)b->ncontacts;
 b->speed=svmult(exp(-(0.6+3.4*part)*step),b->speed);
 b->spin =svmult(exp(-2.5*part*step),b->spin);
 b->speed.z+=G*part*(b->wet < floats ? 1.6 : 0.8)*step;
 if (part > 0.6) b->fire=0;
}



static void touch_ground(body *b, const surface *ground, float step)
/* The ground is flat for one body. Each corner that is in it gets a push out of it, and one
   against the direction in which it slides. */
{
 const bool  soft=(ground->kind==LAND || ground->kind==MOON_DUST);
 /* It digs in. In the end, so much that it does not slide down all of a mountain. */
 const float friction=(soft ? 0.75 : 0.45)+0.3*limited(b->age-4,0,10);
 cartvektor  n=ground->normal, below=vminus(ground->pos,origin), motion;
 float       deepest=0;
 int         i, pass;

 for (pass=0; pass<2; pass++) for (i=0; i<b->ncontacts; i++) {
     cartvektor arm=from_axes(b,b->contact[i]);
     float      depth=-VPRIK(vminus(vplus(b->pos,arm),below),n);
     cartvektor speed;
     float      into, push, sliding;

     if (depth <= 0) continue;
     if (depth > deepest) deepest=depth;
     speed=vminus(vplus(b->speed,vkryds(b->spin,arm)),ground->speed);
     into=-VPRIK(speed,n);
     if (into <= 0) continue;
     if (into > b->hit) b->hit=into;

     push=(into > 2 ? 1.2 : 1)*into/resistance(b,arm,n);
     push_body(b,arm,svmult(push,n));

     speed=vplus(speed,svmult(into,n));
     sliding=length_of(speed);
     if (sliding > 1e-3) {
        cartvektor direction=svmult(1/sliding,speed);
        float      stop=sliding/resistance(b,arm,direction);

        if (stop > friction*push) stop=friction*push;
        push_body(b,arm,svmult(-stop,direction));
     }
 }
 if (deepest==0) {
    b->quiet=0;
    return;
 }
 if (deepest > 0.02) b->pos=vplus(b->pos,svmult(0.35*deepest,n));

 if (soft) {
    b->speed=svmult(exp(-0.8*step),b->speed);
    b->spin =svmult(exp(-1.2*step),b->spin);
 }
 motion=vminus(b->speed,ground->speed);
 if (VPRIK(motion,motion) < 0.25 && VPRIK(b->spin,b->spin) < 0.25) b->quiet+=step;
 else b->quiet=0;
 if (b->quiet > 0.5) {
    b->asleep=true;
    b->speed=b->spin=vektor(0,0,0);
    b->height=b->pos.z-below.z;
 }
}



static bool inside_building(cartvektor pos)
/* Also the side of the ship */
{
 float roof=roof_alt(pos.x,pos.y);

 if (world!=EARTH) return(false);
 if (roof==0 || pos.z > roof) {
    roof=carrier_deck_alt(pos.x,pos.y);
    if (roof > 0) roof-=1.5;
 }
 return(roof > 0 && pos.z < roof-1.5);
}



static void move_body(body *b, float step)
{
 surface ground;

 b->age+=step;
 if (b->asleep) {
    ground=surface_below(in_world(b->pos));
    if (ground.kind==DECK) {
       /* The ship takes it along */
       b->pos=vplus(b->pos,svmult(step,ground.speed));
       b->pos.z=ground.pos.z-origin.z+b->height;
    }
    return;
 }

 b->speed.z-=G*step;
 if (world==EARTH) {
    /* The wind is where it comes from */
    cartvektor air=vplus(b->speed,wind);
    float      speed=length_of(air), density=atmospheric_density(b->pos.z+origin.z);

    air=svmult(1/(1+0.45*density*b->area/b->mass*speed*step),air);
    b->speed=vminus(air,wind);
    b->spin =svmult(1/(1+0.006*density*speed*step),b->spin);
    /* It tumbles */
    b->spin=vplus(b->spin,svmult(0.5*lightness(b)*density*limited(speed/60,0,2)*sqrt(step),random_direction()));
 }
 b->pos=vplus(b->pos,svmult(step,b->speed));
 if (inside_building(in_world(b->pos))) {
    b->pos=vminus(b->pos,svmult(1.5*step,b->speed));
    b->speed.x*=-0.2;
    b->speed.y*=-0.2;
 }
 {
    float angle=length_of(b->spin);

    if (angle > 1e-4) {
       cartvektor axis=svmult(1/angle,b->spin);

       b->front=turned(b->front,axis,angle*step);
       b->left =turned(b->left, axis,angle*step);
       /* Without this, the rounding would bend the axes in the end */
       b->front=unit(b->front);
       b->top  =unit(vkryds(b->front,b->left));
       b->left =vkryds(b->top,b->front);
    }
 }
 ground=surface_below(in_world(b->pos));
 if (ground.kind==SEA) float_and_sink(b,-origin.z,step);
 else touch_ground(b,&ground,step);
}


/* ---------- What happens ---------- */

static void make_noise(int sample, float volume, float pitch)
/* Many pieces may hit the ground at the same time */
{
 if (wreck_time-last_noise < 0.15) return;
 last_noise=wreck_time;
 play_wav(sample,volume,160,pitch,false);
}



static void paint_scraps(cartvektor pos, cartvektor speed, float violence, int n)
/* With the colors of the skin */
{
 short colors[8];
 int   i;

 if (npanels==0 || !mods[MOD_PIECES]) return;
 for (i=0; i<8; i++) colors[i]=panels[(int)(npanels*0.999*chance())].color;
 throw_scraps(pos,speed,violence,0.7*roughness+0.08,colors,8,n);
}



static float fire_size()
/* Of the main fire, for an aircraft of this mass */
{
 float mass=0;
 int   i;

 for (i=0; i<nparts; i++) mass+=parts[i].mass;
 return(0.4+1.6*pow(mass/8000,1/3.0));
}



static void explode(cartvektor pos, cartvektor speed, float kg)
/* So much of the fuel. "pos" is relative to the origin. */
{
 const float   size=fireball_size(0.25*kg); /* The rest burns more slowly */
 const float   push=limited(4+0.55*size,4,20);
 const surface ground=surface_below(in_world(pos));
 int           i, j;

 if (kg < 3) return;
 fuel-=kg;
 site=pos;
 if (pos.z+origin.z < ground.pos.z+0.5*size) {
    /* It also burns on the sea */
    site.z=ground.pos.z-origin.z;
    site_fire=1.2*fire_size();
 }
 fireball(in_world(pos),speed,size);
 paint_scraps(in_world(pos),speed,8+size,(int)limited(size,8,30));
 scorch(in_world(pos),0.55*size);

 for (i=0; i<nbodies; i++) {
     body      *b=bodies+i;
     cartvektor away=vminus(b->pos,pos);
     float      distance=length_of(away);
     float      strength=push*lightness(b)*between(0.6,1.2)/(1+SQR(distance/(0.6*size+3)));

     away=vplus(unit(away),vplus(vektor(0,0,0.45),svmult(0.5,random_direction())));
     b->speed=vplus(b->speed,svmult(strength,unit(away)));
     b->spin =vplus(b->spin,svmult(0.35*strength,random_direction()));
     if (strength > 0.5) b->asleep=false;
     for (j=0; j<nparts; j++) if (b->parts >> j & 1)
        parts[j].soot=limited(parts[j].soot+between(0.3,0.5)/(1+SQR(distance/(0.5*size+1))),0,0.6);
 }
 last_noise=0;
 play_wav(EXPLODE_WAV,255,128,520,false);
 play_wav(EXPLODE_WAV,200,100,340,false);
}



static void set_on_fire(int number, float size)
{
 if (world!=MOON && fuel > 3) bodies[number].fire=size;
}



static void set_pieces_on_fire()
/* The middle, where most of the fuel is, and two or three others */
{
 int i, n=0;

 set_on_fire(main_body(),fire_size());
 for (i=0; i<nbodies && n<3; i++)
     if (i!=main_body() && bodies[i].mass > 0.03*bodies[main_body()].mass && chance() < 0.4) {
        set_on_fire(i,fire_size()*between(0.35,0.6));
        n++;
     }
}



static cartvektor lowest_point(const body *b, float *height)
/* The corner that is closest to the ground, and how high it is. Relative to the origin. */
{
 cartvektor lowest=b->pos;
 int        i;

 *height=1000;
 for (i=0; i<b->ncontacts; i++) {
     cartvektor p=vplus(b->pos,from_axes(b,b->contact[i]));
     surface    ground=surface_below(in_world(p));
     float      h=(p.z+origin.z-ground.pos.z)*ground.normal.z;

     if (h < *height) {
        *height=h;
        lowest=p;
     }
 }
 return(lowest);
}



static void throw_propellers(cartvektor speed)
{
 int i, j;

 for (i=0; i<npropengines; i++) for (j=0; j<pengine[i].n_blades; j++) {
     float      angle=2*PI*j/pengine[i].n_blades+0.5*chance();
     cartvektor blade=rot_to_plane(vektor(0,cos(angle),sin(angle)));
     cartvektor hub  =vplus(vektor(x,y,z),rot_to_plane(pengine[i].spinnerloc));
     float      half =0.5*pengine[i].radius;

     throw_plate(vplus(hub,svmult(half,blade)),vplus(speed,svmult(between(8,20),blade)),
                 svmult(half,blade),svmult(0.12*half,front),DARKGRAY);
 }
}



static void hit_something()
/* The whole aircraft hits the ground, the sea, a building or the ship */
{
 body      *b=bodies;
 surface    ground;
 cartvektor point, n, speed, along;
 float      height, into, sliding, violence;
 int        i, attempts;

 point=lowest_point(b,&height);
 ground=surface_below(in_world(point));
 speed=vminus(b->speed,ground.speed);
 n=ground.normal;
 if (crash_cause==HIT_OBSTACLE) {
    /* A wall. The aircraft comes straight at it, as there is no more to know about that. */
    n=vektor(-speed.x,-speed.y,0);
    n=VPRIK(n,n) > 0.1 ? unit(n) : vektor(0,0,1);
    for (i=0; i<b->ncontacts; i++) {
        cartvektor p=vplus(b->pos,from_axes(b,b->contact[i]));

        if (VPRIK(p,n) < VPRIK(point,n)) point=p;
    }
 }
 else if (height < 0 && VPRIK(speed,n) < -1) {
    /* Back to where it has touched the ground */
    b->pos=vplus(b->pos,svmult(limited(height/-VPRIK(speed,n),-0.3,0),speed));
    point=lowest_point(b,&height);
 }
 into=limited(-VPRIK(speed,n),0,1000);
 along=vplus(speed,svmult(into,n));
 sliding=length_of(along);
 violence=into+(ground.kind==SEA ? 0.45 : 0.3)*sliding;
 site=point;

 throw_propellers(svmult(0.5,speed));
 crumple(b->parts,limited(0.012*violence,0,1)*roughness);
 /* However slow it was, this is the end of it: something has to come off */
 for (attempts=0; attempts<30 && !break_body(0,violence+attempts); attempts++) ;

 for (i=0; i<nbodies; i++) {
     float keep=0.95-(0.95-between(0.12,0.45))*limited(violence/45,0,1);

     b=bodies+i;
     b->speed=vplus(ground.speed,svmult(keep,along));
     b->speed=vplus(b->speed,svmult(limited(0.12*into,0.3,12)*between(0.3,1.2),n));
     b->speed=vplus(b->speed,svmult(limited(0.06*violence,0,8),random_direction()));
     b->spin =vplus(b->spin,svmult(limited(0.05*violence,0.2,5)*between(0.3,1),random_direction()));
 }

 if (crash_cause!=HIT_OBSTACLE) throw_dust(in_world(point),along,limited(2+0.16*violence,3,16));
 if (ground.kind!=SEA)
    throw_sparks(in_world(point),along,limited(6+0.1*violence,6,22),(int)limited(violence,12,60));
 paint_scraps(in_world(point),along,limited(5+0.12*violence,5,25),(int)limited(8+0.4*violence,8,40));

 if (violence < 16) {
    /* It has not exploded yet, but the fuel runs out */
    if (ground.kind!=SEA && ground.kind!=MOON_DUST) next_explosion=wreck_time+between(2,3.2);
    return;
 }
 explode(vplus(bodies[main_body()].pos,svmult(0.4,vminus(point,bodies[main_body()].pos))),
         svmult(0.5,vplus(speed,svmult(into,n))),0.6*fuel);
 set_pieces_on_fire();
 if (ground.kind!=SEA) next_explosion=wreck_time+between(0.7,1.8);
}



static void lose_wing()
/* The aircraft is high in the air, and has to carry more than it can */
{
 const float up=(port_lift+stb_lift > 0 ? 1 : -1);
 const int   side=(fabs(port_lift)==fabs(stb_lift) ? chance() < 0.5 : fabs(port_lift) < fabs(stb_lift));
 const bool  outer_only=(chance() < 0.35);
 char        text[MESSAGE_NAMELEN];
 cartvektor  joint;
 int         i, wing=-1, rest;

 for (i=side; i<nparts; i+=2)
     if (parts[i].exists && first_row[i/2].wing==(outer_only ? OUTER : ROOT)) wing=i;
 if (wing < 0) for (i=side; i<nparts; i+=2) if (parts[i].exists && first_row[i/2].wing) wing=i;
 if (wing < 0) return;

 sprintf(text,"The %s wing broke off at %.1f G",side==0 ? "port" : "starboard",gpull);
 set_message(text,12,LIGHTRED);

 parts[wing].attached=false;
 come_apart(0);
 rest=main_body();
 for (i=0; i<nbodies; i++) {
     body *b=bodies+i;
     float sign=(side==0 ? -1 : 1);

     if (i==rest) {
        /* The other wing still has its lift */
        b->spin=vplus(b->spin,svmult(sign*up*between(2,3.5),b->front));
        b->spin=vplus(b->spin,svmult(-up*between(0.3,1.2),b->left));
     }
     else {
        b->speed=vplus(b->speed,svmult(up*between(5,10),b->top));
        b->spin =vplus(b->spin,svmult(-sign*up*between(4,8),b->front));
     }
 }
 joint=vektor(parts[wing].middle.x,
              parts[wing].middle.y+(side==0 ? -1 : 1)*parts[wing].half_size.y,parts[wing].middle.z);
 joint=vplus(bodies[rest].pos,from_axes(bodies+rest,vminus(joint,bodies[rest].middle)));
 paint_scraps(in_world(joint),bodies[rest].speed,12,24);
 explode(joint,bodies[rest].speed,0.12*fuel);
 set_on_fire(rest,0.8*fire_size());
 for (i=0; i<nbodies; i++) if (i!=rest) set_on_fire(i,0.45*fire_size());
 next_failure=wreck_time+between(0.7,2);
 if (chance() < 0.4) next_explosion=wreck_time+between(1.2,3.5);
}



static void burst_in_the_air()
/* After a collision with a target */
{
 int i;

 crumple(bodies[0].parts,0.5*roughness);
 throw_propellers(bodies[0].speed);
 break_body(0,40);
 for (i=0; i<nbodies; i++) {
     bodies[i].speed=svmult(between(0.65,0.95),bodies[i].speed);
     bodies[i].spin=vplus(bodies[i].spin,svmult(between(1,5),random_direction()));
 }
 explode(bodies[main_body()].pos,bodies[main_body()].speed,0.6*fuel);
 set_pieces_on_fire();
}



void break_aircraft(void)
/* Takes over from the flight, where that has ended */
{
 int  i, id=poly_plane_id[current_model];
 body whole;

 broken=true;
 wreck_time=0;
 last_noise=0;
 next_failure=next_explosion=site_fire=0;
 fuel=mods[MOD_EXPLOSIONS] ? get_aircraft_fuel_weight() : 0; /* Then there is nothing to burn */
 cut_aircraft(id);
 origin=vektor(x,y,z);

 memset(&whole,0,sizeof(whole));
 whole.front=front;
 whole.left =left;
 whole.top  =top;
 whole.speed=v;
 /* The angular velocities of the flight model turn the other way: see motion() */
 whole.spin =svmult(-1,vplus(svmult(wfront,front),vplus(svmult(wleft,left),svmult(wtop,top))));
 for (i=0; i<nparts; i++) if (parts[i].exists) whole.parts|=1u << i;
 bodies[0]=make_body(whole.parts,&whole);
 nbodies=1;
 focus=site=bodies[0].pos;

 if (crash_cause==OVERLOAD) lose_wing();
 else if (crash_cause==HIT_TARGET) burst_in_the_air();
 else hit_something();
}



static void after_a_hit(int number)
/* One of the pieces has hit the ground */
{
 const body *b=bodies+number;
 float      height, hit=b->hit;
 cartvektor point=in_world(lowest_point(b,&height)), speed=b->speed;
 surface    ground=surface_below(point);
 float      size=limited(0.10*hit*sqrt(b->reach),0,6);

 if (hit > 9) crumple(b->parts,limited(0.012*hit,0,0.6)*roughness);
 if (size > 0.8) throw_dust(point,speed,size);
 if (ground.kind==DECK || ground.kind==HARD_GROUND)
    throw_sparks(point,speed,4+0.2*hit,(int)limited(0.7*hit,3,25));
 make_noise(CRASH_WAV,limited(12*hit,40,220),between(800,1300));

 if (hit+0.12*length_of(speed) > 25 && fuel > 20 && number==main_body()) {
    /* It has come down with most of the fuel */
    if (break_body(number,hit+0.2*length_of(speed))) paint_scraps(point,speed,10,20);
    explode(bodies[main_body()].pos,svmult(0.4,speed),0.75*fuel);
    set_pieces_on_fire();
    next_explosion=wreck_time+between(0.8,2);
    return;
 }
 if (break_body(number,hit)) paint_scraps(point,speed,8,10);
}



static void update_events()
{
 if (next_failure > 0 && wreck_time > next_failure) {
    int rest=main_body();

    next_failure=0;
    /* The air tears off what is not made for flying sideways */
    if (length_of(bodies[rest].speed) > 40 && break_body(rest,14.5))
       paint_scraps(in_world(bodies[rest].pos),bodies[rest].speed,8,12);
 }
 if (next_explosion > 0 && wreck_time > next_explosion) {
    int number=main_body();

    next_explosion=0;
    if (bodies[number].wet==0 && fuel > 5) {
       explode(bodies[number].pos,svmult(0.7,bodies[number].speed),0.7*fuel);
       break_body(number,45);
       set_pieces_on_fire();
       if (fuel > 60) next_explosion=wreck_time+between(3,9);
    }
 }
}



static void update_fires()
{
 int i;

 if (site_fire > 0) {
    surface ground=surface_below(in_world(site));

    /* The deck moves, and the fuel is used up in the end */
    site=vplus(site,svmult(dtperframe,ground.speed));
    site.z=ground.pos.z-origin.z;
    burn(in_world(site),vektor(0,0,0),site_fire);
    site_fire-=0.05*dtperframe;
 }

 for (i=0; i<nbodies; i++) {
     body *b=bodies+i;

     if (b->fire <= 0) continue;
     burn(in_world(b->pos),b->speed,b->fire);
     if (b->asleep) scorch(in_world(b->pos),1.5+1.6*b->fire);
     b->fire*=exp(-dtperframe/50);
     if (b->fire < 0.25) b->fire=0;
 }
}



static void update_focus()
/* It moves with the largest piece, and not behind it. After an impact, the place where the
   fire is has to stay in the picture too. */
{
 const body *b=bodies+main_body();
 cartvektor  wanted=b->pos, away=vminus(site,b->pos);
 surface     ground=surface_below(in_world(b->pos));
 float       distance=length_of(away);

 if (b->wet > 4) wanted=site;    /* There is nothing left of it above the water */
 else if (b->pos.z+origin.z < ground.pos.z+30 && distance < 250)
    wanted=vplus(wanted,svmult(limited(0.45*distance,0,0.4*traildist)/(distance+1),away));
 if (ground.kind==SEA && wanted.z+origin.z < 0) wanted.z=-origin.z;
 focus=vplus(focus,svmult(b->asleep ? 0 : dtperframe,b->speed));
 focus=vplus(focus,svmult(limited(2.5*dtperframe,0,1),vminus(wanted,focus)));
}



void update_wreck(void)
/* Once for each frame */
{
 int   i, j, n, nsteps=1+(int)limited(dtperframe/0.004,0,40);
 float step=dtperframe/nsteps;

 if (step > 0.02) step=0.02;     /* The window was moved, or the like */
 wreck_time+=dtperframe;
 for (i=0; i<nbodies; i++) {
     bodies[i].hit=0;
     for (j=0; j<nsteps; j++) move_body(bodies+i,step);
 }
 /* New ones come behind these */
 for (i=0, n=nbodies; i<n; i++) if (bodies[i].hit > 4) after_a_hit(i);
 update_events();
 update_fires();
 update_focus();

 for (i=0; i<nbodies; i++) {
     body *b=bodies+i;

     /* The sea has swallowed it. The last one stays, as something has to be looked at. */
     if (b->wet > 0 && b->pos.z+origin.z < -b->reach-1 && nbodies > 1) bodies[i--]=bodies[--nbodies];
 }
}


/* ---------- Loads and obstacles ---------- */

bool wings_fail(void)
/* For each step of the flight model */
{
 static float         load=0, last_warning=-10;
 extern float         elapsed_time;
 float                strongest=0, part, seconds=elapsed_time*3600;
 int                  i;

 for (i=0; i<nstrengths; i++)
     if (wing_strength[i].object==poly_plane_id[current_model]) strongest=1000*wing_strength[i].lift;

 /* A very short load only bends the wings */
 load+=(port_lift+stb_lift-load)*limited(dt/0.12,0,1);
 if (!mods[MOD_WINGS] || strongest==0) return(false);

 part=load > 0 ? load/strongest : -load/(downwards*strongest);
 if (part > 0.78 && fabs(seconds-last_warning) > 2) {
    last_warning=seconds;
    set_message("Too many G's for the wings!",1.5,LIGHTRED);
 }
 return(part >= 1);
}



static float distance_to_line(cartvektor pos, cartvektor from, cartvektor to)
{
 cartvektor line=vminus(to,from), start=vminus(pos,from);
 float      part=limited(VPRIK(start,line)/(VPRIK(line,line)+1e-6),0,1);

 return(length_of(vminus(start,svmult(part,line))));
}



int hits_obstacle(void)
/* The ground and the deck are not among them: FINDACCEL() takes care of these.
   For each step of the flight model. */
{
 enum {NOSE, TAIL, PORT_TIP, STB_TIP, FIN, PORT_HALF, STB_HALF, MIDDLE, NPROBES};
 static int        known_object=-1;
 static cartvektor probe[NPROBES];
 cartvektor        pos=vektor(x,y,z), at[NPROBES];
 int               i, id=poly_plane_id[current_model];

 if (world!=EARTH || !mods[MOD_OBSTACLES]) return(BY_PLAYER);
 if (id!=known_object) {
    known_object=id;
    memset(probe,0,sizeof(probe));
    for (i=0; i<object[id].nvertices; i++) {
        cartvektor c=object[id].vertex[i];

        if (c.x > probe[NOSE].x)     probe[NOSE]=c;
        if (c.x < probe[TAIL].x)     probe[TAIL]=c;
        if (c.y > probe[PORT_TIP].y) probe[PORT_TIP]=c;
        if (c.y < probe[STB_TIP].y)  probe[STB_TIP]=c;
        if (c.z > probe[FIN].z)      probe[FIN]=c;
    }
    probe[PORT_HALF]=svmult(0.5,probe[PORT_TIP]);
    probe[STB_HALF] =svmult(0.5,probe[STB_TIP]);
 }
 for (i=0; i<NPROBES; i++) at[i]=vplus(pos,rot_to_plane(probe[i]));

 /* One can still taxi into the hangar, but only slowly */
 if (VPRIK(v,v) > SQR(8)) for (i=0; i<NPROBES; i++) {
    float roof=roof_alt(at[i].x,at[i].y);

    if (roof > 0 && at[i].z < roof) return(HIT_OBSTACLE);
 }

 for (i=0; i<ntargets; i++) {
     cartvektor away=vminus(target[i].pos,pos);

     if (target[i].nhits >= target[i].strength || VPRIK(away,away) > SQR(40)) continue;
     if (distance_to_line(target[i].pos,at[NOSE],at[TAIL]) < 2.7 ||
         distance_to_line(target[i].pos,at[PORT_TIP],at[STB_TIP]) < 2.2) {
        target[i].nhits=target[i].strength;
        if (selected_target==i) selected_target=-1;
        burst_target(i);
        return(HIT_TARGET);
     }
 }
 return(BY_PLAYER);
}



void burst_target(int number)
{
 static const short colors[]={LIGHTRED,WHITE};
 cartvektor pos=target[number].pos, speed=target[number].vel;

 if (!mods[MOD_EXPLOSIONS]) return;
 fireball(pos,speed,7);
 throw_scraps(pos,speed,18,1.1,colors,2,16);
 if (pos.z < surface_below(pos).pos.z+6) {
    throw_dust(pos,vektor(0,0,0),5);
    scorch(surface_below(pos).pos,6);
 }
}


/* ---------- Drawing ---------- */

static int above_water(cartvektor *corner, float *soot, int n)
/* Cuts off what is below the surface of the sea. Relative to the observer. */
{
 cartvektor kept[maxncorners+2];
 float      kept_soot[maxncorners+2];
 int        i, nkept=0;

 for (i=0; i<n; i++) {
     int   next=(i+1) % n;
     float a=corner[i].z+viewz, b=corner[next].z+viewz;

     if (a >= 0) {
        kept[nkept]=corner[i];
        kept_soot[nkept++]=soot[i];
     }
     if ((a >= 0) != (b >= 0) && nkept < maxncorners+2) {
        kept[nkept]=vplus(corner[i],svmult(a/(a-b),vminus(corner[next],corner[i])));
        kept_soot[nkept++]=soot[i]+a/(a-b)*(soot[next]-soot[i]);
     }
     if (nkept >= maxncorners+1) break;
 }
 memcpy(corner,kept,nkept*sizeof(cartvektor));
 memcpy(soot,kept_soot,nkept*sizeof(float));
 return(nkept);
}



static bool open_edge(const panel *p, int corner)
/* Whether there is nothing on the other side of a cut */
{
 int by=p->cut_by[corner];

 if (by==INTACT) return(false);
 return(innermost(by)!=innermost(p->part) || (by==p->part && !parts[by].attached));
}



static void draw_panel(const body *b, const panel *p, cartvektor eye, bool in_sea)
/* The skin is thin: from the back, one looks at the dark inside. That is sorted behind all of
   the outside of this part, as only an open end can show it. */
{
 cartvektor corner[maxncorners+2], normal=from_axes(b,p->normal);
 float      soot[maxncorners+2], light, firelight;
 int        colors[maxncorners+2], i, n=p->ncorners;
 bool       inside;

 for (i=0; i<n; i++) {
     corner[i]=vminus(vplus(b->pos,from_axes(b,vminus(p->corner[i],b->middle))),eye);
     soot[i]=limited(parts[p->part].soot*(0.75+0.5*place_noise(p->corner[i],7))+(open_edge(p,i) ? 0.55 : 0),0,1);
 }
 inside=(VPRIK(normal,corner[0]) > 0);
 if (inside) normal=svmult(-1,normal);
 if (in_sea) n=above_water(corner,soot,n);
 if (n < 3) return;

 light=VPRIK(normal,sun);
 firelight=firelight_on(vplus(corner[0],vektor(viewx,viewy,viewz)),normal);
 for (i=0; i<n; i++)
     colors[i]=inside ? lit_color(DARKGRAY,light,limited(0.45+0.4*soot[i],0,0.9),0.6*firelight)
                      : lit_color(p->color,light,soot[i],firelight);
 queue_shaded_behind(corner,colors,n,inside ? 1.5*length_of(parts[p->part].half_size) : 0);
}



void draw_wreck(void)
{
 cartvektor eye=vminus(vektor(viewx,viewy,viewz),origin);
 int        i, j;

 for (i=0; i<nbodies; i++) {
     const body *b=bodies+i;
     bool        in_sea=(world==EARTH && groundtype!=0 && b->pos.z+origin.z < b->reach
                         && surface_below(in_world(b->pos)).kind==SEA);

     for (j=0; j<npanels; j++)
         if (b->parts >> panels[j].part & 1) draw_panel(b,panels+j,eye,in_sea);
 }
}


/* ---------- The observer ---------- */

cartvektor wreck_focus(void)
{
 return(in_world(focus));
}



float wreck_view_distance(void)
/* From where the explosion fits into the picture. For the beginning. */
{
 return(limited(2.7*fireball_size(0.15*fuel)+1.5*bodies[main_body()].reach,32,125));
}



float wreck_view_direction(void)
/* Where the observer has to be, as an angle like "azi" */
{
 cartvektor course=unit(vektor(v.x,v.y,0)), valley=surface_below(in_world(site)).normal;
 float      best=-100, angle=0;
 int        i;

 for (i=0; i<24; i++) {
     float a=i*2*PI/24, c=cos(a), s=sin(a);
     float score=-0.5*(c*sun.x+s*sun.y);             /* The sun should shine on this side */

     score+=0.12*limited(c*wind.x+s*wind.y,-8,8);    /* and the wind take the smoke away. */
     score-=0.8*fabs(c*course.x+s*course.y+0.3);     /* The pieces should fly past, and */
     score+=8*(c*valley.x+s*valley.y);               /* there must be no mountain in between */
     if (score > best) {
        best=score;
        angle=a;
     }
 }
 return(angle);
}
