/* Gate-only stubs: symbols the generated game code provides in M3.
 * This file is linked ONLY into the CI whole-archive link test DLL;
 * it is never packaged. Each stub returns the documented "not found"
 * value so the gate proves imports, not gameplay. */
#include <stdint.h>
#include <stddef.h>

/* recomp_types.h: recomp_func_t recomp_lookup(uint32_t xbox_va);
 * NULL = no translated function at that VA. Real definition comes
 * from the private generated code in M3. */
void *recomp_lookup(uint32_t xbox_va)
{
    (void)xbox_va;
    return NULL;
}

/* kernel_bridge.c: recomp_func_t recomp_lookup_manual(uint32_t xbox_va);
 * hand-written title hooks, provided by the private title code in M3. */
void *recomp_lookup_manual(uint32_t xbox_va)
{
    (void)xbox_va;
    return NULL;
}

/* nv2a_pb_replay.c: int fe_menu_get_pb_state(void); title front-end
 * state machine (private title code, M3). -1 = unknown state. */
int fe_menu_get_pb_state(void)
{
    return -1;
}

/* nv2a_pb_replay.c: extern int g_fe_cursor; title front-end cursor
 * (private title code, M3). */
int g_fe_cursor;

/* kernel_bridge.c (UWP): saida fatal guardada do host. No pacote real
 * quem define e uwp/host/main.cpp; aqui so prova o link do gate. */
void ea1943_fatal_exit(const char *why, int code)
{
    (void)why;
    (void)code;
}

/* kernel_bridge.c (UWP): log de etapas do host (inicio-jogo.log).
 * No pacote real quem define e uwp/host/main.cpp; aqui so prova o
 * link do gate. */
void ea1943_stage_log(const char *msg)
{
    (void)msg;
}
