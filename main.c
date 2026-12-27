#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspctrl.h>
#include <math.h>
#include <string.h>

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

// Dibujar un rectángulo 2D simple con color ABGR
void draw_rect(float x, float y, float w, float h, unsigned int color) {
    Vertex* v = (Vertex*)sceGuGetMemory(2 * sizeof(Vertex));
    v[0].color = color;
    v[0].x = x;
    v[0].y = y;
    v[0].z = 0.0f;

    v[1].color = color;
    v[1].x = x + w;
    v[1].y = y + h;
    v[1].z = 0.0f;

    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, v);
}

int main(void) {
    setup_callbacks();

    // Inicializar controles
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
    const float ground_y = 210.0f;
    const float cube_size = 24.0f;
    float cube_x = 90.0f;
    float cube_y = ground_y - cube_size;
    float vel_y = 0.0f;
    int on_ground = 1;

    float phase = 0.0f;
    SceCtrlData pad;

    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);

        // Saltar con X
        if ((pad.Buttons & PSP_CTRL_CROSS) && on_ground) {
            vel_y = -8.5f;
            on_ground = 0;
        }
        // Salir rápido con START
        if (pad.Buttons & PSP_CTRL_START) {
            break;
        }

        // Física básica del salto
        vel_y += 0.45f; // Gravedad
        cube_y += vel_y;
        if (cube_y >= ground_y - cube_size) {
            cube_y = ground_y - cube_size;
            vel_y = 0.0f;
            on_ground = 1;
        }

        phase += 0.06f;

        // Renderizado
        sceGuStart(GU_DIRECT, list);
        sceGuClearColor(0xFF1A1008); // Fondo azul oscuro (formato ABGR)
        sceGuClear(GU_COLOR_BUFFER_BIT);

        // 1. Onda sinusoidal de fondo: y = A * sin(kx + phase)
        int points = 80;
        Vertex* wave = (Vertex*)sceGuGetMemory(points * sizeof(Vertex));
        for (int i = 0; i < points; i++) {
            float x = (float)i * ((float)SCR_WIDTH / (points - 1));
            float y = 136.0f + 40.0f * sinf((x * 0.03f) - phase);
            wave[i].color = 0xFF00FFAA; // Verde cian neón (ABGR)
            wave[i].x = x;
            wave[i].y = y;
            wave[i].z = 0.0f;
        }
        sceGuDrawArray(GU_LINE_STRIP, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, points, 0, wave);

        // 2. Suelo
        draw_rect(0.0f, ground_y, SCR_WIDTH, SCR_HEIGHT - ground_y, 0xFF332211);
        draw_rect(0.0f, ground_y, SCR_WIDTH, 2.0f, 0xFFFFFFFF);

        // 3. Cubo del jugador
        draw_rect(cube_x, cube_y, cube_size, cube_size, 0xFF00AAFF); // Naranja/Amarillo (ABGR)

        sceGuFinish();
        sceGuSync(0, 0);
        sceDisplayWaitVblankStart();
        sceGuSwapBuffers();
    }

    sceGuTerm();
    sceKernelExitGame();
    return 0;
}