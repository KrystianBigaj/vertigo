/* Explosions, fire, smoke, dust and splashes */

typedef struct {
   cartvektor pos;             /* On the surface */
   cartvektor normal, speed;   /* The deck of the carrier moves */
   int        kind;            /* See below */
   } surface;

enum {LAND, HARD_GROUND, SEA, DECK, MOON_DUST};

float      chance(void);
float      between(float low, float high);
cartvektor random_direction(void);
cartvektor turned(cartvektor a, cartvektor axis, float angle);

surface    surface_below(cartvektor pos);

float      fireball_size(float fuel);
void       fireball(cartvektor pos, cartvektor speed, float size);
void       throw_sparks(cartvektor pos, cartvektor speed, float violence, int n);
void       throw_scraps(cartvektor pos, cartvektor speed, float violence, float size, const short *colors, int ncolors, int n);
void       throw_plate(cartvektor pos, cartvektor speed, cartvektor half_length, cartvektor half_width, short color);
void       throw_dust(cartvektor pos, cartvektor speed, float size);
void       splash(cartvektor pos, float size);
void       burn(cartvektor pos, cartvektor speed, float size);
void       smolder(cartvektor pos, cartvektor speed, float size, float opacity);
void       scorch(cartvektor pos, float radius);

float      firelight_on(cartvektor pos, cartvektor normal);
int        lit_color(short color, float light, float soot, float firelight);

void       update_blasts(void);
void       draw_blast_marks(void);
void       draw_blasts(void);
