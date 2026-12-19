/* Stub fraco: membro de lib estatica so e puxado se ninguem definiu
 * o simbolo. No pacote completo o host define a versao real (objeto
 * direto no link), entao este arquivo nem entra. Gate M2 e alvos
 * de runtime sem host usam este no-op. */
#include "ea1943_stage_log.h"
#if defined(_MSC_VER)
#pragma comment(linker, "/alternatename:ea1943_stage_log=ea1943_stage_log_stub")
void ea1943_stage_log_stub(const char *msg) { (void)msg; }
#else
__attribute__((weak)) void ea1943_stage_log(const char *msg) { (void)msg; }
#endif
