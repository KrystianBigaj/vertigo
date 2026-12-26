/* TERRAIN.C */
/* The fractal landscape of the OpenGL version, up to hundreds of km away.

   With two triangles for each square km, there would be too many of them. So the squares get
   larger with the distance: 1 km up to 126 km away (62 on phones), 2 km up to twice as far,
   and so on. On the screen, all of these look equally large. Each of these levels is a large
   square around the observer, with a hole where the one with the smaller squares is.

   Nothing may change suddenly when the observer moves, and smaller squares take over. So a
   level turns into the next one towards its outer edge: the corners that the larger squares
   do not have move onto the surface of these, and the colors become the same. From very high
   up, everything is far away, and the levels with small squares are left out. */

#include <math.h>
#include <string.h>

#include <allegro.h>

#include "bool.h"
#include "objects/objects.h"
#include "vertigo.h"
#include "polygrap.h"
#include "map.h"
#include "mymath.h"
#include "terrain.h"

extern cartvektor viewfront, viewleft, viewtop, sun;
extern float      viewx, viewy, viewz, viewdist, scrnwidth, scrnheight, xmargin, ymargin;
extern int        xpixels, ypixels, xcenter, ycenter, horizon_color;
extern short      ground_view;
extern short      colortable[16][16];
extern PALETTE    verpal;
extern BITMAP     *active_page;

/* In GRAPHICS.C */
int   poly_map_color(int h1, int h2, int h3);
short find_ground_color(float lighting, float dist, short gnd_col);

/* Phones have slower processors and smaller screens. They get a quarter of the triangles. */
#ifdef TOUCH_CONTROLS
#  define half_width   64        /* Of a level, counted in its own squares */
#  define nlevels      4
#else
#  define half_width   128
#  define nlevels      3
#endif
#define fading         (half_width/4)   /* So many of these at its edge become like the next level */
#define blocksize      8         /* The squares are looked at in blocks of 8 by 8, */
#define period         (mapsize-1)              /* and the map is the same again after 64 */
#define max_ntriangles (8*SQR(half_width)+6*SQR(half_width)*(nlevels-1)+8000)

typedef struct {
   float r, g, b;                /* 0 to 63, as in the palette */
   } tint;

typedef struct {
   float x, y, z;                /* From the observer */
   float ahead, left, up;        /* The same, in the direction that he looks */
   float dist;
   float scr_x, scr_y;
   int   outside;                /* One bit for each side of the view that it is beyond */
   } corner;

typedef struct {
   float scr_coords[6];
   int   color;
   } ground_triangle;

static float           height[period][period];
static float           lowest, highest, view_height;      /* The last one is above the highest place */
static tint            tints[nlevels][period][period][2];  /* The second one is across the diagonal */
static ground_triangle triangle[max_ntriangles];
static float           distance[max_ntriangles];
static int             order[max_ntriangles];             /* The most distant first */
static int             ntriangles=0, ndrawn=0;
static float           view_scale[2], view_edge[4];       /* See look_around() */


/* ---------- Colors ---------- */

static tint tint_of(float slope_x, float slope_y, int h1, int h2, int h3, bool second)
{
 const float mask=1000;
 float       light=(mask*sun.z-slope_x*sun.x-slope_y*sun.y)/sqrt(SQR(slope_x)+SQR(slope_y)+SQR(mask));
 int         color=find_ground_color(second ? light+0.2 : light,0,poly_map_color(h1,h2,h3));
 tint        t;

 if (color < 16) {
    /* Snow, and the surface of the Moon. As in shade_and_queue() */
    int fill=(1-(second ? light+0.41 : light))*8;

    if (fill <  0) fill= 0;
    if (fill > 15) fill=15;
    color=colortable[color][fill];
 }
 t.r=verpal[color].r;
 t.g=verpal[color].g;
 t.b=verpal[color].b;
 return(t);
}



static tint average_of(tint a, tint b, tint c, tint d)
{
 a.r=(a.r+b.r+c.r+d.r)/4;
 a.g=(a.g+b.g+c.g+d.g)/4;
 a.b=(a.b+b.b+c.b+d.b)/4;
 return(a);
}



static void read_map(void)
/* A larger triangle consists of four smaller ones, and has their average color */
{
 int i, j, level;

 lowest=highest=map_vertex(0,0);
 for (i=0; i<period; i++) for (j=0; j<period; j++) {
     height[i][j]=map_vertex(i,j);
     if (height[i][j] < lowest)  lowest =height[i][j];
     if (height[i][j] > highest) highest=height[i][j];
 }

 for (i=0; i<period; i++) for (j=0; j<period; j++) {
     int   next_i=(i+1) % period, next_j=(j+1) % period;
     float a=height[i][j],      b=height[next_i][j];
     float c=height[i][next_j], d=height[next_i][next_j];

     tints[0][i][j][0]=tint_of(b-a,c-a,a,c,b,false);
     tints[0][i][j][1]=tint_of(d-c,d-b,d,c,b,true);
 }
 for (level=1; level<nlevels; level++) {
     int n=period >> level;

     for (i=0; i<n; i++) for (j=0; j<n; j++) {
         tint (*near_row)[2]=tints[level-1][2*i]+2*j, (*far_row)[2]=tints[level-1][2*i+1]+2*j;

         tints[level][i][j][0]=average_of(near_row[0][0],far_row[0][0],near_row[1][0],near_row[0][1]);
         tints[level][i][j][1]=average_of(far_row[1][1],near_row[1][1],far_row[0][1],far_row[1][0]);
     }
 }
}


/* ---------- One triangle ---------- */

enum {IN_FRONT, ABOVE, BELOW};     /* Of the eye, and of the horizon */
static const float near_dist=0.1;

static void project(corner *c)
{
 c->scr_x=xcenter-view_scale[0]*c->left/c->ahead;
 c->scr_y=ycenter-view_scale[1]*c->up/c->ahead;
}



static float inside_by(const corner *c, int side)
{
 if (side==IN_FRONT) return(c->ahead-near_dist);
 return(side==ABOVE ? c->z : -c->z);
}



static corner point_between(const corner *a, const corner *b, float part)
{
 corner c=*a;

 c.z    +=part*(b->z-a->z);
 c.ahead+=part*(b->ahead-a->ahead);
 c.left +=part*(b->left-a->left);
 c.up   +=part*(b->up-a->up);
 if (c.ahead > 0) project(&c);
 return(c);
}



static int cut(const corner *whole, int n, int side, corner *part)
/* Returns the number of corners of what is on this side. Up to one more than before. */
{
 int i, npart=0;

 for (i=0; i<n; i++) {
     const corner *a=whole+i, *b=whole+(i+1) % n;
     float         da=inside_by(a,side), db=inside_by(b,side);

     if (da >= 0) part[npart++]=*a;
     /* The same end is the first one for the neighbor, and for what is on the other side.
        So they get exactly the same point. */
     if ((da >= 0) != (db >= 0))
        part[npart++]=fabs(da) > fabs(db) ? point_between(a,b,da/(da-db)) : point_between(b,a,db/(db-da));
 }
 return(npart);
}



static void store(const corner *c, int n, float dist, int color)
{
 int i;

 for (i=2; i<n && ntriangles<max_ntriangles; i++) {
     float *p=triangle[ntriangles].scr_coords;

     p[0]=c[0].scr_x;   p[1]=c[0].scr_y;
     p[2]=c[i-1].scr_x; p[3]=c[i-1].scr_y;
     p[4]=c[i].scr_x;   p[5]=c[i].scr_y;
     triangle[ntriangles].color=color;
     distance[ntriangles++]=dist;
 }
}



static int hazy(tint t, float haze, int haze_color)
{
 const RGB *h=&verpal[haze_color & 255];

 return(makecol((t.r+(h->r-t.r)*haze)*255/63,
                (t.g+(h->g-t.g)*haze)*255/63,
                (t.b+(h->b-t.b)*haze)*255/63));
}



static void add_triangle(const corner *a, const corner *b, const corner *c, tint t)
{
 corner whole[3], part[4], seen[5];
 float  dist, haze;
 int    n, nabove, side;

 if (a->outside & b->outside & c->outside) return;
 dist=(a->dist+b->dist+c->dist)/3;
 haze=haze_at(sqrt(SQR(a->x+b->x+c->x)+SQR(a->y+b->y+c->y))/3);
 nabove=(a->z >= 0)+(b->z >= 0)+(c->z >= 0);

 whole[0]=*a; whole[1]=*b; whole[2]=*c;
 if (a->ahead >= near_dist && b->ahead >= near_dist && c->ahead >= near_dist
     && (haze==0 || nabove==0 || nabove==3)) {
    store(whole,3,dist,hazy(t,haze,nabove==0 ? horizon_color : SKY_BLUE));
    return;
 }
 /* It fades into what is behind it, and that is a different color above the horizon than
    below. With one color for all, the mountains got a jagged edge there. */
 for (side=ABOVE; side<=BELOW; side++) {
     n=cut(whole,3,side,part);
     n=cut(part,n,IN_FRONT,seen);
     store(seen,n,dist,hazy(t,haze,side==ABOVE ? SKY_BLUE : horizon_color));
 }
}


/* ---------- One level ---------- */

static float likeness(float x, float y, float size)
/* How much the squares there have to be like those of the next level, 0 to 1. The middle of a
   level can be one square away from the observer, so its edge can be closer by that. */
{
 float away=fabs(x), part;

 if (fabs(y) > away)     away=fabs(y);
 if (view_height > away) away=view_height;
 part=(away/size-(half_width-1-fading))/fading;
 if (part < 0) return(0);
 return(part > 1 ? 1 : part);
}



static float height_of(int i, int j, int step)
{
 return(height[(i*step) & (period-1)][(j*step) & (period-1)]);
}



static void look_at(corner *c, int i, int j, int level, bool last)
/* The corner i,j of the squares of this level */
{
 int   step=1 << level, odd_i=i & 1, odd_j=j & 1;
 float size=1000*step, z=height_of(i,j,step);

 c->x=i*size-viewx;
 c->y=j*size-viewy;
 if (!last && (odd_i || odd_j)) {
    float part=likeness(c->x,c->y,size);

    /* In the middle of a side of a larger square, or of its diagonal */
    if (part > 0) z+=part*((height_of(i-odd_i,j+odd_j,step)+height_of(i+odd_i,j-odd_j,step))/2-z);
 }
 c->z=z-viewz;

 c->ahead=VPRIK(*c,viewfront);
 c->left =VPRIK(*c,viewleft);
 c->up   =VPRIK(*c,viewtop);
 c->dist =sqrt(VPRIK(*c,*c));
 c->outside=(c->left > c->ahead*view_edge[0])   | (-c->left > c->ahead*view_edge[1]) << 1
          | (c->up > c->ahead*view_edge[2]) << 2 | (-c->up > c->ahead*view_edge[3]) << 3;
 if (c->ahead >= near_dist) project(c);
}



static bool block_is_seen(float x, float y, float size)
/* Coordinates of its middle, from the observer */
{
 float      half=0.5*blocksize*size;
 float      radius=sqrt(2*SQR(half)+SQR((highest-lowest)/2));
 float      ahead, left, up;
 cartvektor middle;
 int        i;

 if (sqrt(SQR(x)+SQR(y))-1.5*half > ground_view*1000.0) return(false);
 middle.x=x;
 middle.y=y;
 middle.z=(highest+lowest)/2-viewz;
 ahead=VPRIK(middle,viewfront);
 left =VPRIK(middle,viewleft);
 up   =VPRIK(middle,viewtop);
 for (i=0; i<4; i++) {
     float across=i<2 ? left : up;

     if ((i & 1 ? -across : across)-ahead*view_edge[i] > radius*sqrt(1+SQR(view_edge[i]))) return(false);
 }
 return(true);
}



static void add_block(int first_i, int first_j, int level, bool first, bool last, int hole_i, int hole_j)
{
 static corner c[blocksize+1][blocksize+1];
 const int     n=period >> level, size=1000 << level;
 int           i, j;

 for (i=0; i<=blocksize; i++) for (j=0; j<=blocksize; j++) look_at(&c[i][j],first_i+i,first_j+j,level,last);

 for (i=0; i<blocksize; i++) for (j=0; j<blocksize; j++) {
     const corner *a=&c[i][j], *b=&c[i+1][j], *d=&c[i+1][j+1], *e=&c[i][j+1];
     float         x=a->x+size/2, y=a->y+size/2, part;
     int           wi=first_i+i, wj=first_j+j;
     const tint    *own;
     tint          t[2];

     /* It ends in a circle */
     if (SQR(x)+SQR(y) > SQR(ground_view*1000.0)) continue;
     if (!first && wi >= hole_i && wi < hole_i+half_width && wj >= hole_j && wj < hole_j+half_width) continue;

     own=tints[level][wi & (n-1)][wj & (n-1)];
     t[0]=own[0];
     t[1]=own[1];
     part=last ? 0 : likeness(x,y,size);
     if (part > 0) {
        /* The larger triangles that these two are parts of */
        const tint *next=tints[level+1][(wi & (n-1)) >> 1][(wj & (n-1)) >> 1];
        int        k, place=(wi & 1)+(wj & 1);

        for (k=0; k<2; k++) {
            const tint *goal=next+(place+k >= 2);

            t[k].r+=part*(goal->r-t[k].r);
            t[k].g+=part*(goal->g-t[k].g);
            t[k].b+=part*(goal->b-t[k].b);
        }
     }
     /* Only what can be seen from above */
     if (size*a->z < (b->z-a->z)*a->x+(e->z-a->z)*a->y) add_triangle(b,e,a,t[0]);
     if (size*d->z < (d->z-e->z)*d->x+(d->z-b->z)*d->y) add_triangle(d,e,b,t[1]);
 }
}



static int middle_of(float view, float size)
/* An even number, as the edge of a level has to fit to the larger squares */
{
 return(2*(int)floor(view/(2*size)+0.5));
}



static void add_level(int level, bool first, bool last)
{
 const float size=1000 << level;
 int         middle_i=middle_of(viewx,size), middle_j=middle_of(viewy,size), i, j;
 int         hole_i=middle_of(viewx,size/2)/2-half_width/2, hole_j=middle_of(viewy,size/2)/2-half_width/2;

 for (i=middle_i-half_width; i<middle_i+half_width; i+=blocksize)
     for (j=middle_j-half_width; j<middle_j+half_width; j+=blocksize)
         if (block_is_seen((i+blocksize/2)*size-viewx,(j+blocksize/2)*size-viewy,size))
            add_block(i,j,level,first,last,hole_i,hole_j);
}


/* ---------- All of it ---------- */

static void look_around(void)
/* What is between the edges of the window? The left one is at left=ahead*view_edge[0]. */
{
 view_scale[0]=viewdist*xpixels/scrnwidth;
 view_scale[1]=viewdist*ypixels/scrnheight;
 view_edge[0]=(xcenter+xmargin)/view_scale[0];
 view_edge[1]=(xpixels+xmargin-xcenter)/view_scale[0];
 view_edge[2]=(ycenter+ymargin)/view_scale[1];
 view_edge[3]=(ypixels+ymargin-ycenter)/view_scale[1];
}



static void sort_triangles(void)
/* In two passes, with 11 bits of the distance each. That is a lot faster than comparing. */
{
 static int first_pass[max_ntriangles], key[max_ntriangles];
 int        place[2][2049];
 int        i, k;
 float      farthest=1;

 for (i=0; i<ntriangles; i++) if (distance[i] > farthest) farthest=distance[i];
 memset(place,0,sizeof(place));
 for (i=0; i<ntriangles; i++) {
     key[i]=(1-distance[i]/farthest)*4194303;
     place[0][(key[i] & 2047)+1]++;
     place[1][(key[i] >> 11)+1]++;
 }
 for (k=0; k<2; k++) for (i=1; i<2048; i++) place[k][i]+=place[k][i-1];
 for (i=0; i<ntriangles; i++) first_pass[place[0][key[i] & 2047]++]=i;
 for (i=0; i<ntriangles; i++) order[place[1][key[first_pass[i]] >> 11]++]=first_pass[i];
}



void prepare_terrain(void)
/* Finds everything that can be seen from here */
{
 int  level;
 bool first=true, last=false;

 read_map();
 look_around();
 view_height=viewz > highest ? viewz-highest : 0;
 ntriangles=ndrawn=0;
 for (level=0; !last; level++) {
     /* Far enough without larger ones? */
     last=(level==nlevels-1 || ground_view <= (half_width-2) << level);
     /* All of it is like the next level when seen from there */
     if (!last && likeness(0,0,1000 << level)==1) continue;
     add_level(level,first,last);
     first=false;
 }
 sort_triangles();
}



void draw_terrain_to(float dist)
/* Goes on from the far end up to this distance */
{
 for (; ndrawn<ntriangles && distance[order[ndrawn]] > dist; ndrawn++) {
     const ground_triangle *t=triangle+order[ndrawn];

     polygon(active_page,3,t->scr_coords,t->color);
 }
}



float terrain_reach(float dist)
/* The distance of a triangle is that of its middle. This is how much farther away one of its
   corners can be. */
{
 int level=0;

 while (level < nlevels-1 && dist > (float)((half_width-2)*1000 << level)) level++;
 return(800 << level);
}
