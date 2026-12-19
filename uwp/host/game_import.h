// European Assault 1943 — importação dos dados do jogo (host UWP/Xbox)
//
// O pacote NÃO contém nenhum dado do jogo. O usuário fornece a própria
// cópia, de um destes dois jeitos, e o conteúdo vai para a pasta de
// dados do app (LocalFolder), onde o runtime consegue ler sem nenhuma
// permissão ampla de disco:
//
//   LocalFolder\game\default.xbe + LocalFolder\game\DATA\...  (jogo)
//   LocalFolder\saves\                                          (saves)
//
//   (a) ImportFolder: o usuário escolhe a pasta do jogo já extraída
//       (a que contém default.xbe e DATA). Validamos a assinatura
//       "XBEH" do default.xbe e a existência de DATA não vazia e
//       copiamos a pasta inteira, recursivamente.
//   (b) ImportIso: o usuário escolhe um arquivo .iso do Xbox clássico.
//       Lemos o sistema de arquivos XDVDFS com parser próprio (sem
//       biblioteca nova) e extraímos default.xbe + DATA.
//
// Nos dois casos a importação é feita primeiro numa pasta temporária
// (LocalFolder\game-importing) e só substitui LocalFolder\game depois
// de copiada/extraída e revalidada por completo: se algo falhar no
// meio (mídia removida, ISO truncada, falta de espaço), o jogo que já
// estava importado continua intacto e o erro é reportado. Os saves
// nunca são tocados pela importação. Como consequência, durante a
// importação é preciso espaço livre para as duas cópias ao mesmo tempo.
//
// Seletores no Xbox: FileOpenPicker/FolderPicker são UI do sistema.
// No Xbox em Developer Mode eles abrem a tela do sistema para escolher
// arquivo/pasta (ex.: pendrive/HD externo USB ou mídia acessível ao
// console), navegável pelo controle; o app recebe acesso somente ao
// item escolhido, sem precisar de capability de acesso amplo ao disco
// no manifesto. Por serem UI do sistema, ImportFolder/ImportIso DEVEM
// ser chamadas da thread de UI, com o app em primeiro plano. Cancelar
// o seletor não é erro: retorna false com mensagem de cancelamento.
//
// Erros nunca são silenciosos: toda falha (e o progresso, arquivo a
// arquivo) vai para o callback de status, em PT-BR, pronto para exibir
// na tela e/ou gravar no log. O retorno bool diz apenas se o jogo ficou
// importado e válido ao final.
//
// Integração no build: compilar game_import.cpp junto do host
// (cl.exe /std:c++20 /APPCONTAINER, link windowsapp.lib — já usado).
// Só APIs UWP (Windows.Storage, Windows.Storage.Pickers,
// Windows.Storage.Streams) + biblioteca padrão C++20; nenhuma
// dependência nova.
#pragma once

#include <winrt/Windows.Foundation.h>

#include <functional>
#include <string>

namespace ea1943::game_import {

// Callback de status/progresso: recebe mensagens em PT-BR já prontas
// para exibição (ex.: "Copiando arquivo 42 de 913: DATA\\...").
// Pode ser vazio ({}), mas aí os erros só aparecem no retorno bool —
// o chamador deve sempre passar um callback que mostre/logue a
// mensagem. É chamado na thread que aguarda a operação (UI).
using ProgressCallback = std::function<void(std::wstring)>;

// Abre o FolderPicker, valida default.xbe (assinatura XBEH) + pasta
// DATA não vazia na pasta escolhida e copia o conteúdo inteiro,
// recursivamente, para LocalFolder\game (substituindo o anterior só
// após cópia completa e revalidada; ver cabeçalho do arquivo).
// Os nomes da raiz são normalizados para exatamente "default.xbe" e
// "DATA". Retorna true somente com o jogo importado e válido.
winrt::Windows::Foundation::IAsyncOperation<bool> ImportFolder(
    ProgressCallback progress);

// Abre o FileOpenPicker (.iso), interpreta o XDVDFS da imagem com
// parser próprio e extrai default.xbe + DATA para LocalFolder\game
// (mesma substituição segura de ImportFolder). ISO sem XDVDFS
// reconhecível (ex.: ISO9660 comum, imagem de outro console ou
// arquivo truncado) é rejeitada com erro claro no callback, sem tocar
// no jogo já importado. Retorna true somente com o jogo importado e
// válido.
winrt::Windows::Foundation::IAsyncOperation<bool> ImportIso(
    ProgressCallback progress);

// true se LocalFolder\game\default.xbe existe, começa com a
// assinatura "XBEH" e LocalFolder\game\DATA existe como pasta.
// Síncrono e barato (só metadados + 4 bytes), para decidir na abertura
// do menu se "Jogar" está liberado ou se é preciso importar antes.
bool GameDataReady();

// Motivo em PT-BR de o jogo nao poder iniciar (pasta ausente,
// default.xbe ausente/pequeno/sem XBEH, DATA ausente/vazia), ou
// string vazia se estiver tudo pronto. Para mostrar na tela em vez
// de fechar/recusar em silencio.
std::wstring GameDataProblem();

// Caminho absoluto de LocalFolder\game (não cria a pasta: quem cria é
// a importação; se ela ainda não existe, GameDataReady() é false).
std::wstring GameDir();

// Caminho absoluto de LocalFolder\saves, criando a pasta se ainda não
// existir. Lança std::filesystem::filesystem_error se a criação falhar
// (erro nunca silencioso; o chamador decide como mostrar/logar).
std::wstring SaveDir();

// Pasta externa escolhida pelo usuário (SSD externo): saves, config
// editável e texturas customizadas futuras moram lá. Acesso via
// FolderPicker + FutureAccessList (token persistente entre versões).
winrt::Windows::Foundation::IAsyncOperation<bool> ChooseExternalFolder(
    ProgressCallback progress);
std::wstring ExternalDir();          // caminho escolhido ou vazio
void ClearExternalFolder();          // volta ao armazenamento interno
std::wstring TexturesDir();          // externa\texturas ou interna

} // namespace ea1943::game_import
