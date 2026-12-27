#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspctrl.h>
#include <pspaudio.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

PSP_MODULE_INFO("TrigonometryPass", 0, 1, 1);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

static unsigned int __attribute__((aligned(16))) list[262144];

#define BUF_WIDTH  (512)
#define SCR_WIDTH  (480)
#define SCR_HEIGHT (272)
#define PI         3.14159265f

typedef enum {
    STATE_MENU = 0,
    STATE_PLAYING,
    STATE_PAUSED,
    STATE_OPTIONS,
    STATE_CREDITS
} GameState;

typedef struct {
    unsigned int color;
    float x, y, z;
} Vertex;

typedef struct {
    float x;
    float w;
    float h;
    int type;
} Obstacle;

// Variables globales de audio (sintetizador estilo electrónico/NCS)
static volatile int audio_running = 1;
static volatile int music_enabled = 1;
static volatile int game_paused_audio = 0;
static volatile int jump_sfx_timer = 0;
static int audio_channel = -1;

// Callback para salir limpiamente con HOME
int exit_callback(int arg1, int arg2, void *common) {
    audio_running = 0;
    sceKernelExitGame();
    return 0;
}

int callback_thread(SceSize args, void *argp) {
    int cbid = sceKernelCreateCallback("Exit Callback", exit_callback, NULL);
    sceKernelRegisterExitCallback(cbid);
    sceKernelSleepThreadCB();
    return 0;
}

int setup_callbacks(void) {
    int thid = sceKernelCreateThread("update_thread", callback_thread, 0x11, 0xFA0, 0, 0);
    if (thid >= 0) sceKernelStartThread(thid, 0, 0);
    return thid;
}

// Hilo de audio: genera una base electrónica rítmica libre de copyright + SFX de salto
int audio_thread(SceSize args, void *argp) {
    const int samples = 1024;
    short buf[samples * 2];
    const float sr = 44100.0f;
    const unsigned int beat_samples = (unsigned int)(sr * 0.46f);
    unsigned int sample_idx = 0;

    float bass_phase = 0.0f;
    float arp_phase = 0.0f;
    float sfx_phase = 0.0f;

    const float bass_notes[4] = { 110.0f, 87.31f, 130.81f, 98.0f };
    const float arp_notes[16] = {
        440.0f, 523.25f, 659.25f, 523.25f,
        349.23f, 440.0f, 523.25f, 440.0f,
        523.25f, 659.25f, 783.99f, 659.25f,
        392.0f, 493.88f, 587.33f, 493.88f
    };

    while (audio_running) {
        // Si no hay música ni efecto de salto, duerme el hilo y libera CPU
        if ((!music_enabled || game_paused_audio) && jump_sfx_timer <= 0) {
            sceKernelDelayThread(15000);
            continue;
        }

        for (int i = 0; i < samples; i++) {
            float mix = 0.0f;

            // Efecto de salto ligero (onda cuadrada con subida de tono)
            if (jump_sfx_timer > 0) {
                float t = (float)(3200 - jump_sfx_timer) / 3200.0f;
                float freq = 320.0f + t * 480.0f;
                sfx_phase += freq / sr;
                if (sfx_phase >= 1.0f) sfx_phase -= 1.0f;
                mix += ((sfx_phase < 0.5f) ? 1.0f : -1.0f) * (1.0f - t) * 0.25f;
                jump_sfx_timer--;
            }

            if (music_enabled && !game_paused_audio) {
                int beat = (sample_idx / beat_samples) % 16;
                float beat_frac = (float)(sample_idx % beat_samples) / (float)beat_samples;

                // Bajo (diente de sierra rápido sin sinf/fmodf)
                int bar = (beat / 4) % 4;
                bass_phase += bass_notes[bar] / sr;
                if (bass_phase >= 1.0f) bass_phase -= 1.0f;
                float bass = (bass_phase * 2.0f - 1.0f) * 0.14f;

                // Arpegio (onda cuadrada rápida)
                arp_phase += arp_notes[beat] / sr;
                if (arp_phase >= 1.0f) arp_phase -= 1.0f;
                float arp_env = (beat_frac < 0.7f) ? (1.0f - beat_frac) : 0.0f;
                float arp = ((arp_phase < 0.5f) ? 1.0f : -1.0f) * arp_env * 0.08f;

                // Bombo simple por decaimiento
                float kick = (beat_frac < 0.15f) ? ((bass_phase < 0.5f ? 0.22f : -0.22f) * (1.0f - beat_frac * 6.0f)) : 0.0f;

                mix += bass + arp + kick;
            }

            if (mix > 0.85f) mix = 0.85f;
            if (mix < -0.85f) mix = -0.85f;
            short s = (short)(mix * 18000.0f);
            buf[i * 2] = s;
            buf[i * 2 + 1] = s;
            sample_idx++;
        }

        if (audio_channel >= 0) {
            sceAudioOutputBlocking(audio_channel, PSP_AUDIO_VOLUME_MAX, buf);
        }
    }
    return 0;
}

void draw_rect(float x, float y, float w, float h, unsigned int color) {
    Vertex* v = (Vertex*)sceGuGetMemory(2 * sizeof(Vertex));
    v[0].color = color; v[0].x = x;     v[0].y = y;     v[0].z = 0.0f;
    v[1].color = color; v[1].x = x + w; v[1].y = y + h; v[1].z = 0.0f;
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, v);
}

void draw_line(float x1, float y1, float x2, float y2, unsigned int color) {
    Vertex* v = (Vertex*)sceGuGetMemory(2 * sizeof(Vertex));
    v[0].color = color; v[0].x = x1; v[0].y = y1; v[0].z = 0.0f;
    v[1].color = color; v[1].x = x2; v[1].y = y2; v[1].z = 0.0f;
    sceGuDrawArray(GU_LINES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, v);
}

void draw_triangle(float x1, float y1, float x2, float y2, float x3, float y3, unsigned int color) {
    Vertex* v = (Vertex*)sceGuGetMemory(3 * sizeof(Vertex));
    v[0].color = color; v[0].x = x1; v[0].y = y1; v[0].z = 0.0f;
    v[1].color = color; v[1].x = x2; v[1].y = y2; v[1].z = 0.0f;
    v[2].color = color; v[2].x = x3; v[2].y = y3; v[2].z = 0.0f;
    sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 3, 0, v);
}

void draw_rotated_cube(float cx, float cy, float size, float angle_rad, unsigned int outer_col, unsigned int inner_col) {
    float c = cosf(angle_rad);
    float s = sinf(angle_rad);
    float hs = size * 0.5f;
    float hi = (size - 8.0f) * 0.5f;

    float ox[4] = { -hs,  hs, -hs,  hs };
    float oy[4] = { -hs, -hs,  hs,  hs };
    Vertex* vo = (Vertex*)sceGuGetMemory(4 * sizeof(Vertex));
    for (int i = 0; i < 4; i++) {
        vo[i].color = outer_col;
        vo[i].x = cx + ox[i] * c - oy[i] * s;
        vo[i].y = cy + ox[i] * s + oy[i] * c;
        vo[i].z = 0.0f;
    }
    sceGuDrawArray(GU_TRIANGLE_STRIP, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 4, 0, vo);

    float ix[4] = { -hi,  hi, -hi,  hi };
    float iy[4] = { -hi, -hi,  hi,  hi };
    Vertex* vi = (Vertex*)sceGuGetMemory(4 * sizeof(Vertex));
    for (int i = 0; i < 4; i++) {
        vi[i].color = inner_col;
        vi[i].x = cx + ix[i] * c - iy[i] * s;
        vi[i].y = cy + ix[i] * s + iy[i] * c;
        vi[i].z = 0.0f;
    }
    sceGuDrawArray(GU_TRIANGLE_STRIP, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 4, 0, vi);
}

// Fuente vectorial ampliada para menús y HUD
void draw_char(char ch, float x, float y, float s, unsigned int col) {
    float w = s, h = s * 1.6f, hm = h * 0.5f;
    int seg = 0;
    if (ch >= 'a' && ch <= 'z') ch -= 32; // a mayúscula

    switch (ch) {
        case '0': seg = 0x3F; break;
        case '1': seg = 0x06; break;
        case '2': seg = 0x5B; break;
        case '3': seg = 0x4F; break;
        case '4': seg = 0x66; break;
        case '5': seg = 0x6D; break;
        case '6': seg = 0x7D; break;
        case '7': seg = 0x07; break;
        case '8': seg = 0x7F; break;
        case '9': seg = 0x6F; break;
        case '-': seg = 0x40; break;
        case '.': draw_rect(x + w * 0.35f, y + h - 2.0f, 2.0f, 2.0f, col); return;
        case ':':
            draw_rect(x + w * 0.35f, y + hm - 3.0f, 2.0f, 2.0f, col);
            draw_rect(x + w * 0.35f, y + hm + 2.0f, 2.0f, 2.0f, col);
            return;
        case '>':
            draw_line(x, y + 2, x + w, y + hm, col);
            draw_line(x + w, y + hm, x, y + h - 2, col);
            return;
        case 'A': seg = 0x77; break;
        case 'B': seg = 0x7C; break;
        case 'C': seg = 0x39; break;
        case 'D': draw_line(x,y,x,y+h,col); draw_line(x,y,x+w*0.8f,y+h*0.2f,col); draw_line(x+w*0.8f,y+h*0.2f,x+w*0.8f,y+h*0.8f,col); draw_line(x+w*0.8f,y+h*0.8f,x,y+h,col); return;
        case 'E': seg = 0x79; break;
        case 'F': seg = 0x71; break;
        case 'G': seg = 0x3D; break;
        case 'H': seg = 0x76; break;
        case 'I': draw_line(x+w*0.5f,y,x+w*0.5f,y+h,col); draw_line(x,y,x+w,y,col); draw_line(x,y+h,x+w,y+h,col); return;
        case 'J': seg = 0x1E; break;
        case 'K': draw_line(x,y,x,y+h,col); draw_line(x+w,y,x,y+hm,col); draw_line(x,y+hm,x+w,y+h,col); return;
        case 'L': seg = 0x38; break;
        case 'M': draw_line(x,y+h,x,y,col); draw_line(x,y,x+w*0.5f,y+hm,col); draw_line(x+w*0.5f,y+hm,x+w,y,col); draw_line(x+w,y,x+w,y+h,col); return;
        case 'N': draw_line(x,y+h,x,y,col); draw_line(x,y,x+w,y+h,col); draw_line(x+w,y+h,x+w,y,col); return;
        case 'O': seg = 0x3F; break;
        case 'P': seg = 0x73; break;
        case 'R': seg = 0x77; draw_line(x+w*0.4f,y+hm,x+w,y+h,col); break;
        case 'S': seg = 0x6D; break;
        case 'T': draw_line(x,y,x+w,y,col); draw_line(x+w*0.5f,y,x+w*0.5f,y+h,col); return;
        case 'U': seg = 0x3E; break;
        case 'V': draw_line(x,y,x+w*0.5f,y+h,col); draw_line(x+w*0.5f,y+h,x+w,y,col); return;
        case 'Y': draw_line(x,y,x+w*0.5f,y+hm,col); draw_line(x+w,y,x+w*0.5f,y+hm,col); draw_line(x+w*0.5f,y+hm,x+w*0.5f,y+h,col); return;
        case 'X': draw_line(x,y,x+w,y+h,col); draw_line(x+w,y,x,y+h,col); return;
        default: return;
    }
    if (seg & 0x01) draw_line(x, y, x + w, y, col);
    if (seg & 0x02) draw_line(x + w, y, x + w, y + hm, col);
    if (seg & 0x04) draw_line(x + w, y + hm, x + w, y + h, col);
    if (seg & 0x08) draw_line(x, y + h, x + w, y + h, col);
    if (seg & 0x10) draw_line(x, y + hm, x, y + h, col);
    if (seg & 0x20) draw_line(x, y, x, y + hm, col);
    if (seg & 0x40) draw_line(x, y + hm, x + w, y + hm, col);
}

void draw_text(const char* str, float x, float y, float s, unsigned int col) {
    float cx = x;
    while (*str) {
        if (*str != ' ') draw_char(*str, cx, y, s, col);
        cx += s + 4.0f;
        str++;
    }
}

void draw_unit_circle_hud(float cx, float cy, float r, float theta) {
    const int segs = 28;
    Vertex* ring = (Vertex*)sceGuGetMemory((segs + 1) * sizeof(Vertex));
    for (int i = 0; i <= segs; i++) {
        float a = (2.0f * PI * i) / segs;
        ring[i].color = 0xFF665544;
        ring[i].x = cx + cosf(a) * r;
        ring[i].y = cy - sinf(a) * r;
        ring[i].z = 0.0f;
    }
    sceGuDrawArray(GU_LINE_STRIP, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, segs + 1, 0, ring);

    draw_line(cx - r - 4, cy, cx + r + 4, cy, 0xFF554433);
    draw_line(cx, cy - r - 4, cx, cy + r + 4, 0xFF554433);

    float px = cx + cosf(theta) * r;
    float py = cy - sinf(theta) * r;

    draw_line(cx, cy, px, py, 0xFFFFFFFF);
    draw_line(px, cy, px, py, 0xFF00FFAA);
    draw_line(cx, cy, px, cy, 0xFF00AAFF);
    draw_rect(px - 2.0f, py - 2.0f, 4.0f, 4.0f, 0xFF00FFAA);
}

void reset_obstacles(Obstacle obs[], int count, int level) {
    float start_x = SCR_WIDTH + 60.0f;
    float spacing = (level == 1) ? 195.0f : (level == 2 ? 165.0f : 145.0f);
    for (int i = 0; i < count; i++) {
        obs[i].type = (level >= 2 && (i % 3 == 2)) ? 1 : 0;
        obs[i].w = (obs[i].type == 1) ? 22.0f : 24.0f;
        obs[i].h = (obs[i].type == 1) ? 34.0f : ((level >= 2 && i % 2 == 1) ? 30.0f : 25.0f);
        obs[i].x = start_x + i * spacing;
    }
}

int main(void) {
    setup_callbacks();

    // Inicializar canal e hilo de audio
    audio_channel = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, 1024, PSP_AUDIO_FORMAT_STEREO);
    int athid = sceKernelCreateThread("audio_thread", audio_thread, 0x12, 0x10000, 0, 0);
    if (athid >= 0) sceKernelStartThread(athid, 0, 0);

    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    sceGuInit();
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, (void*)0, BUF_WIDTH);
    sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, (void*)(BUF_WIDTH * SCR_HEIGHT * 4), BUF_WIDTH);
    sceGuDepthBuffer((void*)(BUF_WIDTH * SCR_HEIGHT * 8), BUF_WIDTH);
    sceGuOffset(2048 - (SCR_WIDTH / 2), 2048 - (SCR_HEIGHT / 2));
    sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT);
    sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuFinish();
    sceGuSync(0, 0);

    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);

    const float ground_y = 216.0f;
    const float cube_size = 24.0f;
    const float cube_x = 85.0f;
    float cube_y = ground_y - cube_size;
    float vel_y = 0.0f;
    float cube_angle = 0.0f;
    int on_ground = 1;

    const int num_obs = 5;
    Obstacle obs[5];
    int level = 1;
    reset_obstacles(obs, num_obs, level);

    float scroll = 0.0f;
    float level_dist = 0.0f;
    const float level_goal = 2200.0f;
    float phase = 0.0f;
    int hit_flash = 0;

    GameState state = STATE_MENU;
    int menu_sel = 0;    // 0 = START GAME, 1 = OPTIONS, 2 = CREDITS
    int pause_sel = 0;   // 0 = RESUME, 1 = RESTART, 2 = MENU
    int opt_sel = 0;     // 0 = MUSIC, 1 = MODE
    int diff_mode = 1;   // 0 = EASY, 1 = NORM, 2 = HARD

    unsigned int old_buttons = 0;
    char hud_buf[32];
    SceCtrlData pad;

    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);
        unsigned int pressed = pad.Buttons & ~old_buttons;
        old_buttons = pad.Buttons;

        // Lógica según el estado del juego
        if (state == STATE_MENU) {
            game_paused_audio = 0;
            phase += 0.05f;
            scroll += 1.5f;

            // Salto automático decorativo del cubo en el menú
            if (on_ground && (int)(phase * 10) % 25 == 0) {
                vel_y = -7.5f;
                on_ground = 0;
            }
            vel_y += 0.45f;
            cube_y += vel_y;
            if (cube_y >= ground_y - cube_size) {
                cube_y = ground_y - cube_size;
                vel_y = 0.0f;
                on_ground = 1;
                float target = roundf(cube_angle / (PI * 0.5f)) * (PI * 0.5f);
                cube_angle += (target - cube_angle) * 0.3f;
            } else {
                cube_angle += 0.12f;
            }

            if (pressed & PSP_CTRL_UP)   menu_sel = (menu_sel + 2) % 3;
            if (pressed & PSP_CTRL_DOWN) menu_sel = (menu_sel + 1) % 3;
            if (pressed & PSP_CTRL_CROSS || pressed & PSP_CTRL_START) {
                if (menu_sel == 0) {
                    level = 1;
                    level_dist = 0.0f;
                    cube_y = ground_y - cube_size;
                    vel_y = 0.0f;
                    cube_angle = 0.0f;
                    on_ground = 1;
                    reset_obstacles(obs, num_obs, level);
                    state = STATE_PLAYING;
                } else if (menu_sel == 1) {
                    state = STATE_OPTIONS;
                } else {
                    state = STATE_CREDITS;
                }
            }
        } else if (state == STATE_OPTIONS) {
            phase += 0.03f;
            if (pressed & PSP_CTRL_UP)   opt_sel = (opt_sel + 1) % 2;
            if (pressed & PSP_CTRL_DOWN) opt_sel = (opt_sel + 1) % 2;
            if (pressed & PSP_CTRL_CROSS || pressed & PSP_CTRL_LEFT || pressed & PSP_CTRL_RIGHT) {
                if (opt_sel == 0) music_enabled = !music_enabled;
                if (opt_sel == 1) diff_mode = (diff_mode + 1) % 3;
            }
            if (pressed & PSP_CTRL_CIRCLE || pressed & PSP_CTRL_SELECT || pressed & PSP_CTRL_START) {
                state = STATE_MENU;
            }
        } else if (state == STATE_CREDITS) {
            phase += 0.03f;
            if (pressed & PSP_CTRL_CIRCLE || pressed & PSP_CTRL_CROSS || pressed & PSP_CTRL_START || pressed & PSP_CTRL_SELECT) {
                state = STATE_MENU;
            }
        } else if (state == STATE_PAUSED) {
            game_paused_audio = 1;
            if (pressed & PSP_CTRL_UP)   pause_sel = (pause_sel + 2) % 3;
            if (pressed & PSP_CTRL_DOWN) pause_sel = (pause_sel + 1) % 3;
            if (pressed & PSP_CTRL_START || pressed & PSP_CTRL_SELECT) {
                state = STATE_PLAYING;
                game_paused_audio = 0;
            }
            if (pressed & PSP_CTRL_CROSS) {
                if (pause_sel == 0) {
                    state = STATE_PLAYING;
                    game_paused_audio = 0;
                } else if (pause_sel == 1) {
                    level_dist = 0.0f;
                    cube_y = ground_y - cube_size;
                    vel_y = 0.0f;
                    cube_angle = 0.0f;
                    on_ground = 1;
                    reset_obstacles(obs, num_obs, level);
                    state = STATE_PLAYING;
                    game_paused_audio = 0;
                } else {
                    state = STATE_MENU;
                    game_paused_audio = 0;
                }
            }
        } else if (state == STATE_PLAYING) {
            game_paused_audio = 0;

            // Pausa con START o SELECT
            if (pressed & PSP_CTRL_START || pressed & PSP_CTRL_SELECT) {
                pause_sel = 0;
                state = STATE_PAUSED;
            }

            // Salto con X (manteniendo pulsado o al tocar)
            if ((pad.Buttons & (PSP_CTRL_CROSS | PSP_CTRL_UP | PSP_CTRL_RTRIGGER)) && on_ground) {
                vel_y = -9.2f;
                on_ground = 0;
                jump_sfx_timer = 3200;
            }

            float diff_mult = (diff_mode == 0) ? 0.85f : (diff_mode == 1 ? 1.0f : 1.25f);
            float speed = ((level == 1) ? 3.2f : (level == 2 ? 3.9f : 4.6f)) * diff_mult;

            vel_y += 0.48f;
            cube_y += vel_y;
            if (cube_y >= ground_y - cube_size) {
                cube_y = ground_y - cube_size;
                vel_y = 0.0f;
                on_ground = 1;
                float target = roundf(cube_angle / (PI * 0.5f)) * (PI * 0.5f);
                cube_angle += (target - cube_angle) * 0.35f;
            } else {
                cube_angle += 0.14f;
            }

            scroll += speed;
            level_dist += speed;
            phase += ((level == 3) ? 0.09f : 0.06f) * diff_mult;

            if (level_dist >= level_goal) {
                level_dist = 0.0f;
                level = (level < 3) ? level + 1 : 1;
                reset_obstacles(obs, num_obs, level);
            }

            for (int i = 0; i < num_obs; i++) {
                obs[i].x -= speed;
                if (obs[i].x + obs[i].w < 0.0f) {
                    float max_x = 0.0f;
                    for (int j = 0; j < num_obs; j++) {
                        if (obs[j].x > max_x) max_x = obs[j].x;
                    }
                    float gap = (level == 1) ? 180.0f : (level == 2 ? 150.0f : 130.0f);
                    obs[i].x = max_x + gap + (float)((i * 29) % 55);
                }

                float sx1 = obs[i].x + 5.0f, sx2 = obs[i].x + obs[i].w - 5.0f;
                float sy1 = ground_y - obs[i].h + 6.0f, sy2 = ground_y;
                float cx1 = cube_x + 3.0f, cx2 = cube_x + cube_size - 3.0f;
                float cy1 = cube_y + 3.0f, cy2 = cube_y + cube_size;

                if (cx2 > sx1 && cx1 < sx2 && cy2 > sy1 && cy1 < sy2) {
                    hit_flash = 10;
                    cube_y = ground_y - cube_size;
                    vel_y = 0.0f;
                    cube_angle = 0.0f;
                    on_ground = 1;
                    level_dist = 0.0f;
                    reset_obstacles(obs, num_obs, level);
                    break;
                }
            }
        }

        // ============ RENDERIZADO ============
        sceGuStart(GU_DIRECT, list);
        if (hit_flash > 0) {
            sceGuClearColor(0xFF101055);
            hit_flash--;
        } else {
            unsigned int bg = (level == 1 || state == STATE_MENU) ? 0xFF1A1008 : (level == 2 ? 0xFF200C18 : 0xFF0E1A18);
            sceGuClearColor(bg);
        }
        sceGuClear(GU_COLOR_BUFFER_BIT);

        // Fondo: cuadrícula en parallax
        float grid_step = 40.0f;
        float offset_x = fmodf(scroll * 0.5f, grid_step);
        for (float gx = -offset_x; gx < SCR_WIDTH; gx += grid_step) {
            draw_line(gx, 0.0f, gx, ground_y, 0xFF281C12);
        }
        for (float gy = 16.0f; gy < ground_y; gy += 40.0f) {
            draw_line(0.0f, gy, SCR_WIDTH, gy, 0xFF281C12);
        }

        // Onda sinusoidal (y coseno en menú)
        const float wave_cy = 136.0f;
        float wave_amp = (level == 1) ? 32.0f : (level == 2 ? 44.0f : 38.0f);
        float wave_freq = (level == 3) ? 0.052f : 0.030f;
        unsigned int wave_col = (level == 1) ? 0xFF00FFAA : (level == 2 ? 0xFFFF88AA : 0xFF00DDFF);

        draw_line(0.0f, wave_cy, SCR_WIDTH, wave_cy, 0xFF4A3828);

        int points = 90;
        Vertex* wave = (Vertex*)sceGuGetMemory(points * sizeof(Vertex));
        for (int i = 0; i < points; i++) {
            float x = (float)i * ((float)SCR_WIDTH / (points - 1));
            float y = wave_cy + wave_amp * sinf((x * wave_freq) - phase);
            wave[i].color = wave_col;
            wave[i].x = x; wave[i].y = y; wave[i].z = 0.0f;
        }
        sceGuDrawArray(GU_LINE_STRIP, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, points, 0, wave);

        if (state == STATE_MENU) {
            // Onda coseno decorativa en el menú
            Vertex* cwave = (Vertex*)sceGuGetMemory(points * sizeof(Vertex));
            for (int i = 0; i < points; i++) {
                float x = (float)i * ((float)SCR_WIDTH / (points - 1));
                float y = wave_cy + 26.0f * cosf((x * 0.030f) - phase);
                cwave[i].color = 0xFF00AAFF;
                cwave[i].x = x; cwave[i].y = y; cwave[i].z = 0.0f;
            }
            sceGuDrawArray(GU_LINE_STRIP, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, points, 0, cwave);
        }

        // Suelo y cubo
        draw_rect(0.0f, ground_y, SCR_WIDTH, SCR_HEIGHT - ground_y, 0xFF332211);
        draw_rect(0.0f, ground_y, SCR_WIDTH, 2.0f, 0xFFFFFFFF);
        draw_rotated_cube(cube_x + cube_size * 0.5f, cube_y + cube_size * 0.5f,
                          cube_size, cube_angle, 0xFF00AAFF, 0xFF0066AA);

        if (state == STATE_MENU) {
            // Pantalla de inicio interactiva
            float pulse = sinf(phase * 2.0f) * 3.0f;
            draw_text("TRIGONOMETRY PASS", 62.0f, 36.0f + pulse, 13.0f, 0xFF00FFAA);

            // Recuadro del menú
            draw_rect(145.0f, 96.0f, 190.0f, 102.0f, 0xCC18100A);
            draw_line(145.0f, 96.0f, 335.0f, 96.0f, 0xFF00FFAA);
            draw_line(145.0f, 198.0f, 335.0f, 198.0f, 0xFF00FFAA);

            const char* opts[3] = { "START GAME", "OPTIONS", "CREDITS" };
            for (int i = 0; i < 3; i++) {
                unsigned int col = (menu_sel == i) ? 0xFF00FFFF : 0xFFAAAAAA;
                float oy = 112.0f + i * 28.0f;
                if (menu_sel == i) draw_text(">", 162.0f, oy, 8.0f, 0xFF00FFAA);
                draw_text(opts[i], 182.0f, oy, 8.0f, col);
            }
            draw_unit_circle_hud(420.0f, 148.0f, 24.0f, phase);
        } else if (state == STATE_OPTIONS) {
            draw_rect(100.0f, 64.0f, 280.0f, 132.0f, 0xDD140D08);
            draw_line(100.0f, 64.0f, 380.0f, 64.0f, 0xFF00AAFF);
            draw_line(100.0f, 196.0f, 380.0f, 196.0f, 0xFF00AAFF);
            draw_text("OPTIONS", 180.0f, 78.0f, 10.0f, 0xFF00AAFF);

            snprintf(hud_buf, sizeof(hud_buf), "MUSIC: %s", music_enabled ? "ON" : "OFF");
            if (opt_sel == 0) draw_text(">", 122.0f, 118.0f, 8.0f, 0xFF00FFAA);
            draw_text(hud_buf, 142.0f, 118.0f, 8.0f, (opt_sel == 0) ? 0xFFFFFFFF : 0xFFAAAAAA);

            const char* dname = (diff_mode == 0) ? "EASY" : (diff_mode == 1 ? "NORM" : "HARD");
            snprintf(hud_buf, sizeof(hud_buf), "MODE: %s", dname);
            if (opt_sel == 1) draw_text(">", 122.0f, 146.0f, 8.0f, 0xFF00FFAA);
            draw_text(hud_buf, 142.0f, 146.0f, 8.0f, (opt_sel == 1) ? 0xFFFFFFFF : 0xFFAAAAAA);

            draw_text("O: BACK", 190.0f, 174.0f, 6.0f, 0xFF888888);
        } else if (state == STATE_CREDITS) {
            draw_rect(90.0f, 64.0f, 300.0f, 134.0f, 0xDD140D08);
            draw_line(90.0f, 64.0f, 390.0f, 64.0f, 0xFF00FFAA);
            draw_line(90.0f, 198.0f, 390.0f, 198.0f, 0xFF00FFAA);
            draw_text("CREDITS", 184.0f, 78.0f, 10.0f, 0xFF00FFAA);
            draw_text("BY JACOME2002", 142.0f, 110.0f, 7.0f, 0xFFFFFFFF);
            draw_text("SDK: PSPDEV GU", 140.0f, 132.0f, 7.0f, 0xFF00DDFF);
            draw_text("SYNTH: NO COPYRIGHT", 118.0f, 152.0f, 6.0f, 0xFFAAAAAA);
            draw_text("PRESS X OR O", 168.0f, 176.0f, 6.0f, 0xFF888888);
        } else {
            // Obstáculos y HUD durante el juego (y de fondo en pausa)
            for (int i = 0; i < num_obs; i++) {
                float x = obs[i].x, w = obs[i].w, h = obs[i].h;
                if (obs[i].type == 0) {
                    draw_triangle(x, ground_y, x + w, ground_y, x + w, ground_y - h, 0xFF4444FF);
                    draw_line(x, ground_y, x + w, ground_y - h, 0xFFFFFFFF);
                    draw_line(x + w, ground_y - h, x + w, ground_y, 0xFFFFFFFF);
                    draw_rect(x + w - 5.0f, ground_y - 5.0f, 5.0f, 5.0f, 0xFF00FFFF);
                } else {
                    draw_rect(x, ground_y - h, w, h, 0xFF8833FF);
                    draw_line(x, ground_y - h, x + w, ground_y - h, 0xFFFFFFFF);
                    draw_line(x, ground_y - h, x, ground_y, 0xFFFFFFFF);
                    draw_line(x + w, ground_y - h, x + w, ground_y, 0xFFFFFFFF);
                }
            }

            draw_unit_circle_hud(42.0f, 44.0f, 22.0f, phase);
            int deg = ((int)(phase * 180.0f / PI)) % 360;
            if (deg < 0) deg += 360;
            float s_val = sinf(phase);

            snprintf(hud_buf, sizeof(hud_buf), "DEG:%03d", deg);
            draw_text(hud_buf, 76.0f, 22.0f, 6.0f, 0xFFFFFFFF);
            snprintf(hud_buf, sizeof(hud_buf), "SIN:%.2f", s_val);
            draw_text(hud_buf, 76.0f, 40.0f, 6.0f, 0xFF00FFAA);
            snprintf(hud_buf, sizeof(hud_buf), "LVL:%d", level);
            draw_text(hud_buf, 390.0f, 22.0f, 6.0f, 0xFF00DDFF);

            float prog = level_dist / level_goal;
            if (prog > 1.0f) prog = 1.0f;
            draw_rect(170.0f, 18.0f, 180.0f, 8.0f, 0xFF332211);
            draw_rect(171.0f, 19.0f, 178.0f * prog, 6.0f, wave_col);

            if (state == STATE_PAUSED) {
                draw_rect(145.0f, 76.0f, 190.0f, 126.0f, 0xEE140D08);
                draw_line(145.0f, 76.0f, 335.0f, 76.0f, 0xFF00FFAA);
                draw_line(145.0f, 202.0f, 335.0f, 202.0f, 0xFF00FFAA);
                draw_text("PAUSED", 198.0f, 90.0f, 9.0f, 0xFF00FFAA);

                const char* popts[3] = { "RESUME", "RESTART", "MENU" };
                for (int i = 0; i < 3; i++) {
                    unsigned int col = (pause_sel == i) ? 0xFF00FFFF : 0xFFAAAAAA;
                    float oy = 122.0f + i * 24.0f;
                    if (pause_sel == i) draw_text(">", 168.0f, oy, 7.0f, 0xFF00FFAA);
                    draw_text(popts[i], 188.0f, oy, 7.0f, col);
                }
            }
        }

        sceGuFinish();
        sceGuSync(0, 0);
        sceDisplayWaitVblankStart();
        sceGuSwapBuffers();
    }

    audio_running = 0;
    if (audio_channel >= 0) sceAudioChRelease(audio_channel);
    sceGuTerm();
    sceKernelExitGame();
    return 0;
}