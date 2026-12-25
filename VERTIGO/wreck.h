/* What has ended the flight */
enum {BY_PLAYER, HIT_GROUND, HIT_OBSTACLE, HIT_TARGET, OVERLOAD};

extern int  crash_cause;       /* One of these. In VERTIGO.C, with the next one */
extern bool stress_limits;     /* The wings break when they have to carry too much */

int        hits_obstacle(void);
bool       wings_fail(void);
void       burst_target(int number);

void       break_aircraft(void);
bool       aircraft_is_broken(void);
void       update_wreck(void);
void       draw_wreck(void);

cartvektor wreck_focus(void);
float      wreck_view_distance(void);
float      wreck_view_direction(void);
