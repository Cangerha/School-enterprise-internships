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

/* 启动基于 mplayer（slave/FIFO）的音效播放，WAV 从 /root/project/sfx
 * 或项目目录下的 assets/sfx 读取；播放过程非阻塞。 */
int sfx_init(void);
void sfx_play(sfx_id_t id);
void sfx_shutdown(void);

#endif
