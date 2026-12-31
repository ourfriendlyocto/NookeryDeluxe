#ifndef PC_STARGAZE_H
#define PC_STARGAZE_H

/* The night sky over the whole screen, through Celeste's telescope (pc_constellation_edit.c) */
#define PC_NOOP_STARGAZE 0xAC5713u /* where in a display list it is drawn */
#define PC_SKY_LINE_MAX 48

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float alpha;
    float heading, pitch, fov_y; /* radians; heading as the sky's azimuth before turning */
    float zenith[3], horizon[3];
    float night, overcast, turn;
    int line_num, edit_num;
    float lines[PC_SKY_LINE_MAX][4];
    float hl[4];
    int hl_on;
} PCSkyGaze;
/* Set it, then put a PC_NOOP_STARGAZE tag where it should be drawn; it stays until set again */
void pc_sky_set_gaze(const PCSkyGaze* gaze);

/* From emu64, for each NoOp tag that it doesn't know itself */
void pc_stargaze_noop(unsigned int tag);

#ifdef __cplusplus
}
#endif

#endif /* PC_STARGAZE_H */
