// Parser do painel "Ultimo erro / log" (testavel fora do Xbox:
// tools/test_log_parse.cpp compila este header com g++/cl e roda os
// casos das fotos reais).
//
// ONDE PAROU = ultima etapa do JOGO antes da falha, nunca linha do
// host da abertura seguinte. Defeitos provados nas fotos:
//  0.2.22.0: pegava stages.back() = "host: controle detectado" da
//            abertura pos-crash.
//  0.2.24.0: a correcao procurava a linha FALHA nas ultimas 40
//            linhas, mas o dump do anel kernel (200 linhas) vem
//            DEPOIS da FALHA e empurra a FALHA para fora da janela;
//            sem FALHA na janela, voltava para stages.back().
// Agora o chamador le janela grande (600) e este parser:
//  1. acha a ultima linha FALHA;
//  2. se depois dela ha dump do anel (linhas "] #<seq> ..."), a
//     ultima chamada do anel antes de qualquer linha "] host:" da
//     abertura seguinte e onde o jogo parou;
//  3. senao, volta da FALHA ate a etapa anterior que nao seja host;
//  4. sem FALHA, ultima linha que nao seja host (ou a ultima).
#pragma once

#include <string>
#include <vector>

namespace ea1943 {

inline bool IsHostLine(const std::wstring& l)
{
    return l.find(L"] host:") != std::wstring::npos;
}

inline std::wstring WhereStopped(const std::vector<std::wstring>& stages)
{
    size_t falha = stages.size();
    for (size_t i = stages.size(); i-- > 0;) {
        if (stages[i].find(L"FALHA:") != std::wstring::npos) {
            falha = i;
            break;
        }
    }
    if (falha < stages.size()) {
        std::wstring lastRing;
        for (size_t i = falha + 1; i < stages.size(); ++i) {
            if (IsHostLine(stages[i]))
                break; // abertura seguinte: nada depois e do jogo
            if (stages[i].find(L"] #") != std::wstring::npos)
                lastRing = stages[i];
        }
        if (!lastRing.empty())
            return lastRing;
        for (size_t j = falha; j-- > 0;) {
            if (!IsHostLine(stages[j]) &&
                stages[j].find(L"FALHA:") == std::wstring::npos)
                return stages[j];
        }
        return stages[falha];
    }
    for (size_t i = stages.size(); i-- > 0;) {
        if (!IsHostLine(stages[i]))
            return stages[i];
    }
    return stages.empty() ? std::wstring() : stages.back();
}

} // namespace ea1943
