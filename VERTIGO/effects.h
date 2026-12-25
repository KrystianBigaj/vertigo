void update_effects();
void draw_ground_effects(void);
void draw_effects(bool show_plane);

/* The engines */
enum {JET, ROCKET, PISTON};
void engine_breaks(int kind, int engine);

/* For BLAST.C and WRECK.C, which draw in the same way */
cartvektor vektor(float a, float b, float c);
cartvektor unit(cartvektor a);
float      limited(float value, float low, float high);
float      sunlight(void);
void       queue_shaded(const cartvektor *corner, const int *color, int ncorners);
void       queue_shaded_behind(const cartvektor *corner, const int *color, int ncorners, float behind);
