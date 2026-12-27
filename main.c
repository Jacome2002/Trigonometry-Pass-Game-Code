#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspctrl.h>
#include <math.h>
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
} Spike;

// Callback para salir limpiamente con el botón HOME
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

// Dibuja el HUD: circunferencia unitaria + vector sin(theta) en tiempo real
void draw_unit_circle_hud(float cx, float cy, float r, float theta) {
    const int segs = 28;
    Vertex* ring = (Vertex*)sceGuGetMemory((segs + 1) * sizeof(Vertex));
    for (int i = 0; i <= segs; i++) {
        float a = (2.0f * PI * i) / segs;
        ring[i].color = 0xFF665544; // Gris azulado tenue
        ring[i].x = cx + cosf(a) * r;
        ring[i].y = cy - sinf(a) * r;
        ring[i].z = 0.0f;
    }
    sceGuDrawArray(GU_LINE_STRIP, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, segs + 1, 0, ring);

    // Ejes del círculo
    draw_line(cx - r - 4, cy, cx + r + 4, cy, 0xFF554433);
    draw_line(cx, cy - r - 4, cx, cy + r + 4, 0xFF554433);

    float px = cx + cosf(theta) * r;
    float py = cy - sinf(theta) * r;

    // Radio (hipotenusa = 1)
    draw_line(cx, cy, px, py, 0xFFFFFFFF);
    // Cateto opuesto: sin(theta) en verde neón
    draw_line(px, cy, px, py, 0xFF00FFAA);
    // Cateto adyacente: cos(theta) en naranja/amarillo
    draw_line(cx, cy, px, cy, 0xFF00AAFF);
    // Punto sobre la circunferencia
    draw_rect(px - 2.0f, py - 2.0f, 4.0f, 4.0f, 0xFF00FFAA);
}

void reset_spikes(Spike spikes[], int count) {
    float start_x = SCR_WIDTH + 60.0f;
    float spacing = 190.0f;
    for (int i = 0; i < count; i++) {
        spikes[i].w = 24.0f;
        spikes[i].h = 26.0f;
        spikes[i].x = start_x + i * spacing;
    }
}

int main(void) {
    setup_callbacks();

    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    // Inicializar PSP GU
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

    // Variables del jugador (cubo)
    const float ground_y = 216.0f;
    const float cube_size = 24.0f;
    const float cube_x = 85.0f;
    float cube_y = ground_y - cube_size;
    float vel_y = 0.0f;
    int on_ground = 1;

    // Obstáculos (triángulos rectángulos)
    const int num_spikes = 4;
    Spike spikes[4];
    reset_spikes(spikes, num_spikes);

    float scroll = 0.0f;
    float phase = 0.0f;
    float speed = 3.2f;
    int hit_flash = 0;

    SceCtrlData pad;

    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);

        if ((pad.Buttons & PSP_CTRL_CROSS) && on_ground) {
            vel_y = -9.0f;
            on_ground = 0;
        }
        if (pad.Buttons & PSP_CTRL_START) {
            break;
        }

        // Física del cubo
        vel_y += 0.48f;
        cube_y += vel_y;
        if (cube_y >= ground_y - cube_size) {
            cube_y = ground_y - cube_size;
            vel_y = 0.0f;
            on_ground = 1;
        }

        // Movimiento de scroll y onda
        scroll += speed;
        phase += 0.06f;

        // Mover obstáculos y revisar colisión
        for (int i = 0; i < num_spikes; i++) {
            spikes[i].x -= speed;
            if (spikes[i].x + spikes[i].w < 0.0f) {
                // Reubicar al final con un ligero margen variable
                float max_x = 0.0f;
                for (int j = 0; j < num_spikes; j++) {
                    if (spikes[j].x > max_x) max_x = spikes[j].x;
                }
                spikes[i].x = max_x + 170.0f + (float)((i * 37) % 60);
            }

            // Caja de colisión un poco más justa para el jugador
            float sx1 = spikes[i].x + 5.0f;
            float sx2 = spikes[i].x + spikes[i].w - 5.0f;
            float sy1 = ground_y - spikes[i].h + 6.0f;
            float sy2 = ground_y;

            float cx1 = cube_x + 2.0f;
            float cx2 = cube_x + cube_size - 2.0f;
            float cy1 = cube_y + 2.0f;
            float cy2 = cube_y + cube_size;

            if (cx2 > sx1 && cx1 < sx2 && cy2 > sy1 && cy1 < sy2) {
                // Colisión: reinicio rápido con flash rojo
                hit_flash = 10;
                cube_y = ground_y - cube_size;
                vel_y = 0.0f;
                on_ground = 1;
                reset_spikes(spikes, num_spikes);
                break;
            }
        }

        // Renderizado
        sceGuStart(GU_DIRECT, list);
        if (hit_flash > 0) {
            sceGuClearColor(0xFF101055); // Flash rojo oscuro en ABGR
            hit_flash--;
        } else {
            sceGuClearColor(0xFF1A1008); // Fondo azul oscuro en ABGR
        }
        sceGuClear(GU_COLOR_BUFFER_BIT);

        // 1. Plano cartesiano tenue (cuadrícula en parallax)
        float grid_step = 40.0f;
        float offset_x = fmodf(scroll * 0.5f, grid_step);
        for (float gx = -offset_x; gx < SCR_WIDTH; gx += grid_step) {
            draw_line(gx, 0.0f, gx, ground_y, 0xFF281C12);
        }
        for (float gy = 16.0f; gy < ground_y; gy += 40.0f) {
            draw_line(0.0f, gy, SCR_WIDTH, gy, 0xFF281C12);
        }

        // Eje X central de la onda (y = 136)
        const float wave_cy = 136.0f;
        draw_line(0.0f, wave_cy, SCR_WIDTH, wave_cy, 0xFF4A3828);

        // 2. Onda sinusoidal de fondo: y = A * sin(kx - phase)
        int points = 80;
        Vertex* wave = (Vertex*)sceGuGetMemory(points * sizeof(Vertex));
        for (int i = 0; i < points; i++) {
            float x = (float)i * ((float)SCR_WIDTH / (points - 1));
            float y = wave_cy + 40.0f * sinf((x * 0.03f) - phase);
            wave[i].color = 0xFF00FFAA;
            wave[i].x = x;
            wave[i].y = y;
            wave[i].z = 0.0f;
        }
        sceGuDrawArray(GU_LINE_STRIP, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, points, 0, wave);

        // 3. Suelo
        draw_rect(0.0f, ground_y, SCR_WIDTH, SCR_HEIGHT - ground_y, 0xFF332211);
        draw_rect(0.0f, ground_y, SCR_WIDTH, 2.0f, 0xFFFFFFFF);

        // 4. Obstáculos (triángulos rectángulos)
        for (int i = 0; i < num_spikes; i++) {
            float x = spikes[i].x;
            float w = spikes[i].w;
            float h = spikes[i].h;
            // Triángulo rectángulo relleno
            draw_triangle(x, ground_y, x + w, ground_y, x + w, ground_y - h, 0xFF4444FF);
            // Borde blanco para destacar el ángulo de 90°
            draw_line(x, ground_y, x + w, ground_y - h, 0xFFFFFFFF);
            draw_line(x + w, ground_y - h, x + w, ground_y, 0xFFFFFFFF);
            // Marca de ángulo recto (90°)
            draw_rect(x + w - 5.0f, ground_y - 5.0f, 5.0f, 5.0f, 0xFF00FFFF);
        }

        // 5. Cubo del jugador
        draw_rect(cube_x, cube_y, cube_size, cube_size, 0xFF00AAFF);
        draw_rect(cube_x + 4.0f, cube_y + 4.0f, cube_size - 8.0f, cube_size - 8.0f, 0xFF0066AA);

        // 6. HUD visual: Circunferencia unitaria + sin(theta) en vivo
        draw_unit_circle_hud(52.0f, 52.0f, 26.0f, phase);

        sceGuFinish();
        sceGuSync(0, 0);
        sceDisplayWaitVblankStart();
        sceGuSwapBuffers();
    }

    sceGuTerm();
    sceKernelExitGame();
    return 0;
}