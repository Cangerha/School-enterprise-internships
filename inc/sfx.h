#ifndef __SFX_H__
#define __SFX_H__

typedef enum
{
    SFX_SHOOT = 0,
    SFX_ENEMY_SHOOT,
    SFX_HIT,
    SFX_EXPLODE,
    SFX_EXPLODE_BIG,
    SFX_PLAYER_HIT,
    SFX_PICKUP,
    SFX_SKILL,
    SFX_GAME_OVER,
    SFX_CLICK,
    SFX_SELECT,
    SFX_MOVE,
    SFX_BLOCKED,
    SFX_UNDO,
    SFX_WIN,
    SFX_COUNT
} sfx_id_t;

/* Starts the non-blocking sound mixer. WAV files are read from /root/project/sfx
 * or assets/sfx when running from the project directory. */
int sfx_init(void);
void sfx_play(sfx_id_t id);
void sfx_shutdown(void);

#endif
