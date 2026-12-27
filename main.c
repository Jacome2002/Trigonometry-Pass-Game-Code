#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspctrl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

PSP_MODULE_INFO("TrigonometryPass", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

static unsigned int __attribute__((aligned(16))) list[262144];

#define BUF_WIDTH  (512)
#define SCR_WIDTH  (480)
#define SCR_HEIGHT (272)
#define PI         3.14159265f

typedef struct {
    unsigned int color;
    float x, y, z;
} Vertex;

typedef struct {
    float x;
    float w;
    float h;
    int type; // 0 = triangulo rectangulo, 1 = bloque alto
} Obstacle;

int exit_callback(int arg1, int arg2, void *common) {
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

// Dibuja un cubo rotado alrededor de su centro usando sinf/cosf
void draw_rotated_cube(float cx, float cy, float size, float angle_rad, unsigned int outer_col, unsigned int inner_col) {
    float c = cosf(angle_rad);
    float s = sinf(angle_rad);
    float hs = size * 0.5f;
    float hi = (size - 8.0f) * 0.5f;

    // 4 esquinas exteriores (triángulo strip = 4 vértices en orden)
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

    // 4 esquinas interiores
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

// Mini fuente vectorial (líneas) para texto/números del HUD sin parpadeos
void draw_char(char ch, float x, float y, float s, unsigned int col) {
    float w = s, h = s * 1.6f, hm = h * 0.5f;
    // Segmentos: a=top, b=tr, c=br, d=bot, e=bl, f=tl, g=mid
    int seg = 0;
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
        case 'D': draw_line(x,y,x,y+h,col); draw_line(x,y,x+w*0.8f,y+h*0.2f,col); draw_line(x+w*0.8f,y+h*0.2f,x+w*0.8f,y+h*0.8f,col); draw_line(x+w*0.8f,y+h*0.8f,x,y+h,col); return;
        case 'E': seg = 0x79; break;
        case 'G': seg = 0x3D; break;
        case 'I': draw_line(x+w*0.5f,y,x+w*0.5f,y+h,col); draw_line(x,y,x+w,y,col); draw_line(x,y+h,x+w,y+h,col); return;
        case 'L': seg = 0x38; break;
        case 'N': draw_line(x,y+h,x,y,col); draw_line(x,y,x+w,y+h,col); draw_line(x+w,y+h,x+w,y,col); return;
        case 'S': seg = 0x6D; break;
        case 'T': draw_line(x,y,x+w,y,col); draw_line(x+w*0.5f,y,x+w*0.5f,y+h,col); return;
        case 'V': draw_line(x,y,x+w*0.5f,y+h,col); draw_line(x+w*0.5f,y+h,x+w,y,col); return;
        default: return;
    }
    if (seg & 0x01) draw_line(x, y, x + w, y, col);           // a
    if (seg & 0x02) draw_line(x + w, y, x + w, y + hm, col);  // b
    if (seg & 0x04) draw_line(x + w, y + hm, x + w, y + h, col); // c
    if (seg & 0x08) draw_line(x, y + h, x + w, y + h, col);   // d
    if (seg & 0x10) draw_line(x, y + hm, x, y + h, col);      // e
    if (seg & 0x20) draw_line(x, y, x, y + hm, col);          // f
    if (seg & 0x40) draw_line(x, y + hm, x + w, y + hm, col); // g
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
    draw_line(px, cy, px, py, 0xFF00FFAA); // sin(theta)
    draw_line(cx, cy, px, cy, 0xFF00AAFF); // cos(theta)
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

    char hud_buf[32];
    SceCtrlData pad;

    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);

        if ((pad.Buttons & PSP_CTRL_CROSS) && on_ground) {
            vel_y = -9.2f;
            on_ground = 0;
        }
        if (pad.Buttons & PSP_CTRL_START) break;

        // Velocidad y onda según nivel
        float speed = (level == 1) ? 3.2f : (level == 2 ? 3.9f : 4.6f);
        float wave_amp = (level == 1) ? 32.0f : (level == 2 ? 44.0f : 38.0f);
        float wave_freq = (level == 3) ? 0.052f : 0.030f;

        // Física del cubo y rotación al saltar
        vel_y += 0.48f;
        cube_y += vel_y;
        if (cube_y >= ground_y - cube_size) {
            cube_y = ground_y - cube_size;
            vel_y = 0.0f;
            on_ground = 1;
            // Alinear al múltiplo de 90° (PI/2) más cercano
            float target = roundf(cube_angle / (PI * 0.5f)) * (PI * 0.5f);
            cube_angle += (target - cube_angle) * 0.35f;
        } else {
            cube_angle += 0.14f; // Giro en el aire
        }

        scroll += speed;
        level_dist += speed;
        phase += (level == 3) ? 0.09f : 0.06f;

        // Avance de nivel al completar la barra de progreso
        if (level_dist >= level_goal) {
            level_dist = 0.0f;
            level = (level < 3) ? level + 1 : 1;
            reset_obstacles(obs, num_obs, level);
        }

        // Mover obstáculos y colisiones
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

            float sx1 = obs[i].x + 5.0f;
            float sx2 = obs[i].x + obs[i].w - 5.0f;
            float sy1 = ground_y - obs[i].h + 6.0f;
            float sy2 = ground_y;

            float cx1 = cube_x + 3.0f;
            float cx2 = cube_x + cube_size - 3.0f;
            float cy1 = cube_y + 3.0f;
            float cy2 = cube_y + cube_size;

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

        // Renderizado
        sceGuStart(GU_DIRECT, list);
        if (hit_flash > 0) {
            sceGuClearColor(0xFF101055);
            hit_flash--;
        } else {
            // Color de fondo sutilmente distinto por nivel
            unsigned int bg = (level == 1) ? 0xFF1A1008 : (level == 2 ? 0xFF200C18 : 0xFF0E1A18);
            sceGuClearColor(bg);
        }
        sceGuClear(GU_COLOR_BUFFER_BIT);

        // 1. Cuadrícula cartesiana en parallax
        float grid_step = 40.0f;
        float offset_x = fmodf(scroll * 0.5f, grid_step);
        for (float gx = -offset_x; gx < SCR_WIDTH; gx += grid_step) {
            draw_line(gx, 0.0f, gx, ground_y, 0xFF281C12);
        }
        for (float gy = 16.0f; gy < ground_y; gy += 40.0f) {
            draw_line(0.0f, gy, SCR_WIDTH, gy, 0xFF281C12);
        }

        // Eje X central y onda sinusoidal
        const float wave_cy = 136.0f;
        draw_line(0.0f, wave_cy, SCR_WIDTH, wave_cy, 0xFF4A3828);

        int points = 90;
        Vertex* wave = (Vertex*)sceGuGetMemory(points * sizeof(Vertex));
        unsigned int wave_col = (level == 1) ? 0xFF00FFAA : (level == 2 ? 0xFFFF88AA : 0xFF00DDFF);
        for (int i = 0; i < points; i++) {
            float x = (float)i * ((float)SCR_WIDTH / (points - 1));
            float y = wave_cy + wave_amp * sinf((x * wave_freq) - phase);
            wave[i].color = wave_col;
            wave[i].x = x;
            wave[i].y = y;
            wave[i].z = 0.0f;
        }
        sceGuDrawArray(GU_LINE_STRIP, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, points, 0, wave);

        // 2. Suelo
        draw_rect(0.0f, ground_y, SCR_WIDTH, SCR_HEIGHT - ground_y, 0xFF332211);
        draw_rect(0.0f, ground_y, SCR_WIDTH, 2.0f, 0xFFFFFFFF);

        // 3. Obstáculos variados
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

        // 4. Cubo rotando
        draw_rotated_cube(cube_x + cube_size * 0.5f, cube_y + cube_size * 0.5f,
                          cube_size, cube_angle, 0xFF00AAFF, 0xFF0066AA);

        // 5. Círculo unitario + HUD numérico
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

        // Barra de progreso del nivel arriba
        float prog = level_dist / level_goal;
        if (prog > 1.0f) prog = 1.0f;
        draw_rect(170.0f, 18.0f, 180.0f, 8.0f, 0xFF332211);
        draw_rect(171.0f, 19.0f, 178.0f * prog, 6.0f, wave_col);

        sceGuFinish();
        sceGuSync(0, 0);
        sceDisplayWaitVblankStart();
        sceGuSwapBuffers();
    }

    sceGuTerm();
    sceKernelExitGame();
    return 0;
}