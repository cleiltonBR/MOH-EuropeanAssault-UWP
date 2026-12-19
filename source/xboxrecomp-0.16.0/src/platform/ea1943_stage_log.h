#ifndef EA1943_STAGE_LOG_H
#define EA1943_STAGE_LOG_H
/* Log de etapas do host UWP (inicio-jogo.log, flush por linha).
 * Definicao real: uwp/host/main.cpp. Stub fraco no runtime
 * (ea1943_stage_log_stub.c) para alvos sem host linkarem. */
#ifdef __cplusplus
extern "C" {
#endif
void ea1943_stage_log(const char *msg);
#ifdef __cplusplus
}
#endif
#endif
