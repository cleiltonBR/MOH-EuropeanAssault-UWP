// Teste local do parser ONDE PAROU (uwp/host/log_parse.h).
// Compilar: g++ -std=c++17 -I uwp/host tools/test_log_parse.cpp -o /tmp/t && /tmp/t
// Casos montados das fotos reais 0.2.22.0/0.2.24.0: FALHA seguida do
// dump do anel (200 linhas) e das linhas host da abertura seguinte.
#include "log_parse.h"

#include <cassert>
#include <iostream>
#include <string>
#include <vector>

static std::wstring W(const char* s)
{
    std::wstring w;
    for (; *s; ++s) w += static_cast<wchar_t>(*s);
    return w;
}

int main()
{
    // Foto 0.2.24.0: FALHA, anel ate #1193, host da abertura seguinte.
    std::vector<std::wstring> stages;
    stages.push_back(W("[2026-12-19 11:48:20] jogo: thread entrou"));
    stages.push_back(W("[2026-12-19 11:48:28] FALHA: Excecao 0xC0000005"));
    stages.push_back(W("[2026-12-19 11:48:28] anel kernel: ultimas 200"));
    for (int i = 994; i <= 1193; ++i)
        stages.push_back(W("[2026-12-19 11:48:28] #") +
                         std::to_wstring(i) +
                         W(" RtlLeaveCriticalSection(294) -> 00000000"));
    stages.push_back(W("[2026-12-19 11:48:30] host: captura instalada"));
    stages.push_back(W("[2026-12-19 11:48:31] host: controle detectado"));
    std::wstring where = ea1943::WhereStopped(stages);
    assert(where.find(L"#1193") != std::wstring::npos);
    assert(where.find(L"host:") == std::wstring::npos);

    // Sem anel: volta ate a etapa do jogo anterior a FALHA.
    std::vector<std::wstring> s2 = {
        W("[t] host: Iniciar apertado"),
        W("[t] jogo: entry point chamado"),
        W("[t] FALHA: algo"),
        W("[t] host: controle detectado"),
    };
    assert(ea1943::WhereStopped(s2).find(L"entry point") !=
           std::wstring::npos);

    // Sem FALHA: ultima linha nao-host.
    std::vector<std::wstring> s3 = {
        W("[t] jogo: rodando"),
        W("[t] host: swapchain ok"),
    };
    assert(ea1943::WhereStopped(s3).find(L"rodando") !=
           std::wstring::npos);

    // Vazio.
    assert(ea1943::WhereStopped({}).empty());

    std::cout << "test_log_parse: OK (4 casos)\n";
    return 0;
}
