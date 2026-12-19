// Medal of Honor: European Assault — UWP/Xbox host (marco 1: diagnóstico)
//
// Este executável ainda NÃO contém o jogo nem o runtime de recompilação.
// Ele prova, num pacote UWP real instalável no Xbox em Developer Mode:
//   1. ciclo de vida UWP (CoreApplication / IFrameworkView, suspender/retomar);
//   2. apresentação Direct3D 11 numa CoreWindow (swap chain do Xbox);
//   3. leitura do controle pelas APIs UWP (Windows.Gaming.Input);
//   4. escrita de log na pasta de dados do app (app data).
//
// Tela esperada: fundo verde-escuro com um X claro no centro.
//   - sem controle conectado: o X fica cinza e o fundo pulsa devagar;
//   - com controle: o X fica branco/amarelo;
//   - A = fundo verde vivo, B = vermelho, X = azul, Y = amarelo;
//   - analógico esquerdo mistura vermelho/verde no fundo.
//
// O log "moh-uwp-diagnostic.log" fica na pasta local do app e registra
// ativação, tamanho da janela, frames apresentados, controle e botões.

// windows.h primeiro (familia APP via /DWINAPI_FAMILY=WINAPI_FAMILY_APP
// nos scripts de build). ATENCAO a particao: nem toda Win32 existe no
// container. CreateFileW e AddVectoredExceptionHandler sao DESKTOP
// (runs privadas #12/#13: identifier not found mesmo com windows.h);
// no APP usa-se CreateFile2 e nao ha VEH -- a captura fica no filtro
// SEH de nao tratadas + terminate/atexit + log de etapas com flush.
// WriteFile, FlushFileBuffers, CloseHandle, GetLastError,
// SetUnhandledExceptionFilter, GetModuleHandleExW,
// GetModuleFileNameW, WideCharToMultiByte e ExitThread sao APP.
#include <windows.h>

#include <winrt/base.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.ApplicationModel.Activation.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Gaming.Input.h>
#include <winrt/Windows.Media.Core.h>
#include <winrt/Windows.Media.Playback.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.UI.Core.h>

#include <d3d11_1.h>
#include "menu.h"
#include "game_import.h"
#include "log_parse.h"
#include <thread>
#include <dxgi1_2.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <exception>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <fcntl.h>
#include <io.h>
#include <mutex>
#include <string>
#include <vector>

using namespace winrt;
using namespace Windows::ApplicationModel;
using namespace Windows::ApplicationModel::Activation;
using namespace Windows::ApplicationModel::Core;
using namespace Windows::Foundation;
using namespace Windows::Gaming::Input;
using namespace Windows::Media::Core;
using namespace Windows::Media::Playback;
using namespace Windows::Storage;
using namespace Windows::UI::Core;

#ifdef EA1943_FULL_GAME
extern "C" int ea1943_game_main(const char* game_dir, const char* save_dir);
extern "C" const uint32_t* xbox_FramebufferUwpFrame(uint32_t* w, uint32_t* h, long* seq);
// Offset host->guest da janela de memoria (run #25: C2598 --
// linkage specification so em escopo global, nao dentro da funcao).
extern "C" long long ea1943_guest_mem_offset(void);
#endif

namespace {

// --- captura de falhas + log de etapas (o app nao fecha em silencio) ---
// 0.2.11.0 provou que o diagnostico anterior nao gravava nada no Xbox:
// ultimo-erro.txt vazio e jogo-saida.log vazio apos o app fechar no
// Iniciar. Causas plausiveis no codigo antigo, todas corrigidas aqui:
//  1. stdout e stderr redirecionados com DOIS _wfreopen_s para o MESMO
//     arquivo: o segundo abre com compartilhamento incompativel, falha
//     e fecha o stream -- stderr (onde o boot escreve) morria calado.
//     Agora um unico HANDLE via CreateFile2, _open_osfhandle e _dup2
//     para os fds 1 e 2: os dois streams escrevem no mesmo arquivo.
//  2. Nenhum marcador era gravado ANTES de criar a thread do jogo: se o
//     processo morria sem excecao tratavel (ExitProcess do runtime,
//     kill do sistema), nao sobrava prova nem de que Iniciar foi
//     apertado. Agora inicio-jogo.log recebe cada etapa com
//     WriteFile+FlushFileBuffers+CloseHandle, do toque em Iniciar ate
//     o entry point do guest: a ultima linha nomeia onde morreu.
//  3. WriteLastError usava std::ofstream (aloca; pode falhar com a
//     pilha estourada). Agora e CreateFile2/WriteFile/Flush diretos.
// ultimo-erro.txt: codigo/endereco/modulo da falha; inicio-jogo.log:
// etapas; jogo-saida.log: stdout/stderr do runtime e do jogo. Tudo no
// app data, exibido em Armazenamento > Ver Ultimo Erro / Log.
std::wstring g_localFolder;
std::atomic<bool> g_gameThreadDone{false};
std::atomic<int> g_gameThreadCode{0};
std::atomic<bool> g_gameStarted{false};
std::mutex g_stageMutex;

std::string Timestamp(); // definida abaixo

// CreateFile2: equivalente APP do CreateFileW (desktop). Mesma
// semantica de acesso/compartilhamento/disposicao para os logs.
HANDLE OpenLogFile(const std::wstring& path, DWORD access,
                   DWORD disposition)
{
    CREATEFILE2_EXTENDED_PARAMETERS params{};
    params.dwSize = sizeof(params);
    params.dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
    return CreateFile2(path.c_str(), access,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, disposition,
                       &params);
}

void WriteFileUtf8(const std::wstring& path, const std::string& text,
                   bool append)
{
    if (g_localFolder.empty())
        return;
    HANDLE h = OpenLogFile(path,
                           append ? FILE_APPEND_DATA : GENERIC_WRITE,
                           append ? OPEN_ALWAYS : CREATE_ALWAYS);
    if (h == INVALID_HANDLE_VALUE)
        return;
    DWORD written = 0;
    WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &written,
              nullptr);
    FlushFileBuffers(h);
    CloseHandle(h);
}

void WriteLastError(const std::string& text)
{
    WriteFileUtf8(g_localFolder + L"\\ultimo-erro.txt", text + "\n", false);
    WriteFileUtf8(g_localFolder + L"\\inicio-jogo.log",
                  "[" + Timestamp() + "] FALHA: " + text + "\n", true);
}

// Log de etapas do inicio do jogo: uma linha por etapa, gravada e
// descarregada na hora. Chamavel de qualquer thread (host, thread do
// jogo, runtime via ea1943_stage_log).
void StageLog(const std::string& text)
{
    std::lock_guard<std::mutex> lock(g_stageMutex);
    WriteFileUtf8(g_localFolder + L"\\inicio-jogo.log",
                  "[" + Timestamp() + "] " + text + "\n", true);
}

std::string ModuleOf(void* addr)
{
    HMODULE mod = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(addr), &mod) && mod)
    {
        wchar_t path[MAX_PATH]{};
        if (GetModuleFileNameW(mod, path, MAX_PATH))
        {
            char buf[MAX_PATH * 2]{};
            WideCharToMultiByte(CP_UTF8, 0, path, -1, buf, sizeof(buf),
                                nullptr, nullptr);
            return buf;
        }
    }
    return "(módulo desconhecido)";
}

extern "C" void ea1943_kernel_ring_dump();

// Offset dentro do modulo (base do exe): mapeia a funcao no binario
// sem depender do endereco absoluto (ASLR muda a cada abertura).
std::string ModuleOffset(void* addr)
{
    HMODULE mod = nullptr;
    if (addr && GetModuleHandleExW(
                    GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    reinterpret_cast<LPCWSTR>(addr), &mod) && mod)
    {
        char buf[64]{};
        std::snprintf(buf, sizeof(buf), "+0x%llX",
                      static_cast<unsigned long long>(
                          reinterpret_cast<uintptr_t>(addr) -
                          reinterpret_cast<uintptr_t>(mod)));
        return buf;
    }
    return "+?";
}

// Varredura da pilha em funcao separada, sem objetos com destrutor:
// __try dentro de funcao que exige unwinding de objetos C++ e erro
// C2712 (run privada #23). Retorna quantos enderecos de retorno
// (offsets no exe) foram achados, ate maxOut.
int ScanStackReturns(uintptr_t rsp, uintptr_t base, uintptr_t* out,
                     int maxOut)
{
    const uintptr_t* sp = reinterpret_cast<const uintptr_t*>(rsp);
    int found = 0;
    for (int i = 0; i < 512 && found < maxOut; ++i)
    {
        uintptr_t v = 0;
        __try { v = sp[i]; } __except (EXCEPTION_EXECUTE_HANDLER) { break; }
        if (v > base && v < base + 0x4000000)
            out[found++] = v - base;
    }
    return found;
}

LONG WINAPI UnhandledFilter(EXCEPTION_POINTERS* info)
{
    char buf[4096]{};
    const DWORD code = info && info->ExceptionRecord
                           ? info->ExceptionRecord->ExceptionCode : 0;
    void* addr = info && info->ExceptionRecord
                     ? info->ExceptionRecord->ExceptionAddress : nullptr;
    // Detalhes que mapeiam a funcao (log 0.2.22.0: AV apos #1184, sem
    // endereco falho nem pilha -- nao dava para saber onde caiu):
    // tipo de acesso + endereco que falhou (ExceptionInformation),
    // RIP como offset no exe e enderecos de retorno da pilha como
    // offsets. Varredura simples da pilha: valores que apontam para
    // dentro do exe, sem unwinding (seguro mesmo com pilha danificada).
    // Linhas curtas separadas (foto 0.2.24.0: uma linha longa com
    // caminho completo + pilha cortava a direita e o TailLines
    // truncava em 240 -- a pilha nunca aparecia inteira na foto).
    std::string detail;
    if (info && info->ExceptionRecord &&
        code == EXCEPTION_ACCESS_VIOLATION &&
        info->ExceptionRecord->NumberParameters >= 2)
    {
        const ULONG_PTR kind = info->ExceptionRecord->ExceptionInformation[0];
        const ULONG_PTR fault = info->ExceptionRecord->ExceptionInformation[1];
        char d[200]{};
        // Bytes do endereco como texto: 0x7666445C = "\\dfv" -- endereco
        // montado de texto/caminho, nao ponteiro guest valido.
        char ascii[8] = "....";
        for (int i = 0; i < 4; ++i) {
            const unsigned char c =
                static_cast<unsigned char>((fault >> (8 * i)) & 0xFF);
            ascii[i] = (c >= 0x20 && c < 0x7F) ? static_cast<char>(c) : '.';
        }
        std::snprintf(d, sizeof(d), "\nAcesso: %s em 0x%llX (bytes \"%s\").",
                      kind == 0 ? "leitura" : kind == 1 ? "escrita"
                      : kind == 8 ? "execucao (DEP)" : "desconhecido",
                      static_cast<unsigned long long>(fault), ascii);
        detail += d;
#ifdef EA1943_FULL_GAME
        // VA guest correspondente, se o endereco cai na janela guest:
        // separa "guest sem traducao de base" de "host invalido".
        const long long off = ea1943_guest_mem_offset();
        if (off != 0) {
            const long long gva =
                static_cast<long long>(fault) - off;
            char g[128]{};
            if (gva >= 0 && gva < 0x100000000LL)
                std::snprintf(g, sizeof(g),
                              "\nVA guest do endereco: 0x%llX.",
                              static_cast<unsigned long long>(gva));
            else
                std::snprintf(g, sizeof(g),
                              "\nEndereco fora da janela guest "
                              "(offset 0x%llX).",
                              static_cast<unsigned long long>(off));
            detail += g;
        }
#endif
    }
    detail += "\nRIP exe" + ModuleOffset(addr) + ".";
    if (info && info->ContextRecord)
    {
        HMODULE exe = GetModuleHandleW(nullptr);
        const uintptr_t base = reinterpret_cast<uintptr_t>(exe);
        uintptr_t offsets[8]{};
        const int found = ScanStackReturns(
            static_cast<uintptr_t>(info->ContextRecord->Rsp), base,
            offsets, 8);
        for (int i = 0; i < found; ++i)
        {
            char f[64]{};
            std::snprintf(f, sizeof(f), "\nPilha[%d]: exe+0x%llX", i,
                          static_cast<unsigned long long>(offsets[i]));
            detail += f;
        }
    }
    // So o nome do modulo, nao o caminho inteiro (cortava a foto).
    std::string mod = ModuleOf(addr);
    const size_t bs = mod.rfind('\\');
    if (bs != std::string::npos)
        mod = mod.substr(bs + 1);
    std::snprintf(buf, sizeof(buf),
                  "Exceção não tratada: código 0x%08lX (%s).%s\n"
                  "O jogo fechou; esta falha ficou registrada.",
                  code, mod.c_str(), detail.c_str());
    WriteLastError(buf);
    // Anel das ultimas 200 chamadas kernel (runtime) no log de etapas:
    // nomeia a chamada/thread onde o processo morreu.
    ea1943_kernel_ring_dump();
    return EXCEPTION_EXECUTE_HANDLER;
}

// Sem VEH no container (AddVectoredExceptionHandler e desktop):
// stack overflow/fastfail caem no filtro SEH acima quando o sistema
// o invoca; se nem isso rodar, a ultima linha do inicio-jogo.log
// (flush a cada etapa) nomeia onde o processo morreu.

void TerminateHandler()
{
    ea1943_kernel_ring_dump();
    WriteLastError("std::terminate: o jogo abortou (excecao C++ nao "
                   "tratada ou abort). Esta falha ficou registrada.");
    std::abort();
}

void InstallCrashCapture(const std::wstring& localFolder)
{
    g_localFolder = localFolder;
    SetUnhandledExceptionFilter(UnhandledFilter);
    std::atexit([] {
        if (g_gameStarted.load())
            WriteLastError("O processo saiu via exit() com o jogo em "
                           "execucao (saida limpa indevida do runtime/"
                           "jogo). Ultimas linhas em jogo-saida.log.");
    });
    std::set_terminate(TerminateHandler);
    StageLog("host: captura de falhas instalada");
    // Saida do runtime/jogo (printf/fprintf) para arquivo no app data.
    // O esquema anterior (_open_osfhandle sobre handle FILE_APPEND_DATA
    // + _dup2 para 1/2) reportava "ok" mas jogo-saida.log ficou VAZIO
    // no Xbox (log de 2026-12-19, 0.2.14.0: "(sem saida do jogo
    // registrada)" apesar de dezenas de printf antes do entry point):
    // no container os FILE* padrao nascem sem handle valido atras, e
    // so trocar o fd nao os religava ao arquivo. Agora quem abre e o
    // proprio CRT: um unico _wfreopen_s em stdout (append) e _dup2 do
    // fd 1 para o 2 -- nunca dois freopen no mesmo arquivo, que foi o
    // defeito da 0.2.11.0. Os handles padrao do processo tambem sao
    // apontados para o arquivo: GetStdHandle no container pode vir
    // invalido, e runtime/jogo nao podem fechar/esperar num handle
    // assim (no Xbox isso levanta STATUS_INVALID_HANDLE).
    const std::wstring out = localFolder + L"\\jogo-saida.log";
    FILE* reopened = nullptr;
    const errno_t fe = _wfreopen_s(&reopened, out.c_str(), L"a", stdout);
    if (fe != 0 || !reopened)
    {
        StageLog("host: FALHOU freopen jogo-saida.log, errno " +
                 std::to_string(fe));
        return;
    }
    const int r2 = _dup2(_fileno(stdout), 2);
    setvbuf(stdout, nullptr, _IONBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);
    {
        const intptr_t osfh = _get_osfhandle(1);
        if (osfh != -1)
        {
            SetStdHandle(STD_OUTPUT_HANDLE,
                         reinterpret_cast<HANDLE>(osfh));
            SetStdHandle(STD_ERROR_HANDLE,
                         reinterpret_cast<HANDLE>(osfh));
        }
    }
    // Prova de escrita: uma linha real pelos dois streams, com flush,
    // antes de declarar ok. Se nao gravar, o log de etapas diz.
    std::fprintf(stdout, "[host] stdout -> jogo-saida.log\n");
    std::fprintf(stderr, "[host] stderr -> jogo-saida.log\n");
    std::fflush(stdout);
    std::fflush(stderr);
    StageLog(std::string("host: stdout/stderr -> jogo-saida.log ") +
             (r2 == 0 ? "ok (freopen+dup2, prova escrita)"
                      : "FALHOU dup2"));
}

std::vector<std::wstring> TailLines(const std::wstring& path, size_t maxLines)
{
    std::vector<std::wstring> lines;
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return lines;
    std::string all((std::istreambuf_iterator<char>(in)),
                    std::istreambuf_iterator<char>());
    if (all.size() > 65536)
        all.erase(0, all.size() - 65536);
    std::string cur;
    for (char c : all)
    {
        if (c == '\n') { lines.push_back(winrt::to_hstring(cur).c_str()); cur.clear(); }
        else if (c != '\r') cur += c;
    }
    if (!cur.empty())
        lines.push_back(winrt::to_hstring(cur).c_str());
    if (lines.size() > maxLines)
        lines.erase(lines.begin(), lines.end() - maxLines);
    for (auto& l : lines)
        if (l.size() > 240) l = l.substr(0, 240) + L"…";
    return lines;
}

std::string Timestamp()
{
    const auto now = std::chrono::system_clock::now();
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
    localtime_s(&tm, &t);
    char buf[32]{};
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm);
    return buf;
}

struct App : implements<App, IFrameworkViewSource, IFrameworkView>
{
    IFrameworkView CreateView() { return *this; }

    void Initialize(CoreApplicationView const& applicationView)
    {
        try {
            InstallCrashCapture(
                ApplicationData::Current().LocalFolder().Path().c_str());
        } catch (...) {}
        OpenLog();
        Log("Initialize: host UWP de diagnostico (marco 1, sem código do jogo)");
        applicationView.Activated({ this, &App::OnActivated });
        CoreApplication::Suspending({ this, &App::OnSuspending });
        CoreApplication::Resuming({ this, &App::OnResuming });
    }

    void SetWindow(CoreWindow const& window)
    {
        m_window = window;
        Log("SetWindow: janela recebida");
        m_window.SizeChanged([this](CoreWindow const&, WindowSizeChangedEventArgs const& args) {
            m_width = std::max(1, static_cast<int>(args.Size().Width));
            m_height = std::max(1, static_cast<int>(args.Size().Height));
            m_resizePending = true;
            Log("SizeChanged: " + std::to_string(m_width) + "x" + std::to_string(m_height));
        });
        m_window.VisibilityChanged([this](CoreWindow const&, VisibilityChangedEventArgs const& args) {
            m_visible = args.Visible();
            Log(m_visible ? "VisibilityChanged: visivel" : "VisibilityChanged: oculta");
        });
        m_window.Closed([this](CoreWindow const&, CoreWindowEventArgs const&) {
            m_closed = true;
            Log("Closed: janela fechada");
        });
        const auto bounds = m_window.Bounds();
        m_width = std::max(1, static_cast<int>(bounds.Width));
        m_height = std::max(1, static_cast<int>(bounds.Height));
    }

    void Load(hstring const& entryPoint)
    {
        Log("Load: entryPoint=" + winrt::to_string(entryPoint));
        CreateDeviceResources();
        TryStartMenuMusic();
    }

    void Run()
    {
        m_window.Activate();
        Log("Run: loop de apresentacao iniciado");
        while (!m_closed)
        {
            if (m_visible)
            {
                m_window.Dispatcher().ProcessEvents(CoreProcessEventsOption::ProcessAllIfPresent);
                Render();
            }
            else
            {
                m_window.Dispatcher().ProcessEvents(CoreProcessEventsOption::ProcessOneAndAllPending);
            }
        }
        Log("Run: fim, frames apresentados=" + std::to_string(m_frames));
    }

    void Uninitialize()
    {
        Log("Uninitialize");
        if (m_log.is_open())
            m_log.close();
    }

private:
    void OnActivated(CoreApplicationView const&, IActivatedEventArgs const&)
    {
        Log("Activated");
        if (m_window)
            m_window.Activate();
    }

    void OnSuspending(IInspectable const&, SuspendingEventArgs const& args)
    {
        // Nada a salvar ainda; o deferral so confirma que registramos o evento.
        auto deferral = args.SuspendingOperation().GetDeferral();
        Log("Suspending: frames=" + std::to_string(m_frames));
        deferral.Complete();
    }

    void OnResuming(IInspectable const&, IInspectable const&)
    {
        Log("Resuming");
    }

    // Musica do menu de selecao de armazenamento: "Dogs of War - Main
    // Title" (tema principal do jogo), em loop, vinda dos dados do
    // proprio jogo do usuario. Nenhum audio da EA vai no pacote: o
    // arquivo e localizado na pasta de dados do app (extraido na
    // importacao dos dados do jogo, ver docs/UWP_MUSICA_MENU.md) e,
    // se ainda nao existir, o menu fica em silencio sem travar nada.
    fire_and_forget TryStartMenuMusic()
    {
        auto lifetime = get_strong();
        const wchar_t* candidates[] = {
            L"menu-music.mp3", L"menu-music.wav", L"menu-music.wma",
            L"menu-music.m4a", L"game\\menu-music.mp3",
            L"game\\menu-music.wav", L"musica-menu.mp3",
        };
        for (const wchar_t* name : candidates)
        {
            try
            {
                auto file = co_await ApplicationData::Current().LocalFolder()
                                .GetFileAsync(name);
                m_music = MediaPlayer{};
                m_music.Source(MediaSource::CreateFromStorageFile(file));
                m_music.IsLoopingEnabled(true);
                m_music.Volume(0.0);
                m_music.Play();
                m_musicState = MusicState::Menu;
                m_musicTargetVolume = kMenuVolume;
                Log(std::string("Musica do menu tocando em loop: ") +
                    winrt::to_string(name));
                co_return;
            }
            catch (...)
            {
                // candidato ausente: tenta o proximo
            }
        }
        Log("Musica do menu: arquivo ainda nao importado; menu em silencio");
    }

    // Fade suave de entrada/saida, um passo por frame, sem bloquear a
    // navegacao com o controle.
    void UpdateMusicFade()
    {
        if (!m_music)
            return;
        const double current = m_music.Volume();
        const double step = kMenuVolume / 90.0; // ~1,5 s de fade completo
        if (current < m_musicTargetVolume)
            m_music.Volume(std::min(m_musicTargetVolume, current + step));
        else if (current > m_musicTargetVolume)
        {
            m_music.Volume(std::max(m_musicTargetVolume, current - step));
            if (m_musicTargetVolume == 0.0 && m_music.Volume() == 0.0)
                m_music.Pause();
        }
    }

    // Estados da musica "Dogs of War - Main Title" (pedido do Cleilton):
    // menu inicial/selecao de armazenamento em volume normal; so para
    // (fade out) quando a partida realmente comeca; no menu de pausa
    // volta em volume reduzido; ao retomar, fade out de novo. Nunca
    // corte seco: tudo passa pelo UpdateMusicFade, um passo por frame.
    enum class MusicState { Menu, InGame, Paused };
    static constexpr double kMenuVolume = 0.55;
    static constexpr double kPauseVolume = 0.30;

    void OnGameStarted()
    {
        m_musicState = MusicState::InGame;
        m_musicTargetVolume = 0.0;
        Log("Musica: partida iniciada, fade out");
    }

    void OnGamePaused()
    {
        m_musicState = MusicState::Paused;
        if (m_music && m_music.PlaybackSession().PlaybackState() !=
                           MediaPlaybackState::Playing)
            m_music.Play();
        m_musicTargetVolume = kPauseVolume;
        Log("Musica: pausa aberta, fade in em volume reduzido");
    }

    void OnGameResumed()
    {
        m_musicState = MusicState::InGame;
        m_musicTargetVolume = 0.0;
        Log("Musica: jogo retomado, fade out");
    }

    void OnBackToMenu()
    {
        m_musicState = MusicState::Menu;
        if (m_music && m_music.PlaybackSession().PlaybackState() !=
                           MediaPlaybackState::Playing)
            m_music.Play();
        m_musicTargetVolume = kMenuVolume;
        Log("Musica: de volta ao menu, fade in em volume normal");
    }

    void OpenLog()
    {
        try
        {
            const std::wstring folder = ApplicationData::Current().LocalFolder().Path().c_str();
            const std::wstring path = folder + L"\\moh-uwp-diagnostic.log";
            m_log.open(path, std::ios::app);
            if (m_log.is_open())
                Log("Log aberto na pasta de dados do app");
        }
        catch (...)
        {
            // Sem log o diagnostico visual continua valendo; nao derrubar o app.
        }
    }

    void Log(const std::string& message)
    {
        if (m_log.is_open())
        {
            m_log << "[" << Timestamp() << "] " << message << "\n";
            m_log.flush();
        }
    }

    void CreateDeviceResources()
    {
        m_rtv = nullptr;
        m_swapChain = nullptr;
        m_context1 = nullptr;
        m_context = nullptr;
        m_device = nullptr;

        const D3D_FEATURE_LEVEL levels[] = {
            D3D_FEATURE_LEVEL_11_1,
            D3D_FEATURE_LEVEL_11_0,
            D3D_FEATURE_LEVEL_10_1,
            D3D_FEATURE_LEVEL_10_0,
        };
        D3D_FEATURE_LEVEL created{};
        StageLog("host: criando device D3D11");
        check_hresult(D3D11CreateDevice(
            nullptr,
            D3D_DRIVER_TYPE_HARDWARE,
            nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            levels,
            static_cast<UINT>(std::size(levels)),
            D3D11_SDK_VERSION,
            m_device.put(),
            &created,
            m_context.put()));
        m_context1 = m_context.as<ID3D11DeviceContext1>();
        Log("D3D11: dispositivo criado, feature level 0x" +
            std::to_string(static_cast<unsigned>(created)));
        StageLog("host: device D3D11 ok; criando swapchain da CoreWindow");

        com_ptr<IDXGIDevice> dxgiDevice = m_device.as<IDXGIDevice>();
        com_ptr<IDXGIAdapter> adapter;
        check_hresult(dxgiDevice->GetAdapter(adapter.put()));
        com_ptr<IDXGIFactory2> factory;
        check_hresult(adapter->GetParent(IID_PPV_ARGS(factory.put())));

        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = static_cast<UINT>(m_width);
        desc.Height = static_cast<UINT>(m_height);
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.Stereo = FALSE;
        desc.SampleDesc.Count = 1;
        desc.SampleDesc.Quality = 0;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.Scaling = DXGI_SCALING_STRETCH;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        desc.Flags = 0;

        check_hresult(factory->CreateSwapChainForCoreWindow(
            m_device.get(), winrt::get_unknown(m_window), &desc, nullptr, m_swapChain.put()));
        Log("D3D11: swap chain da CoreWindow criada " +
            std::to_string(m_width) + "x" + std::to_string(m_height));
        StageLog("host: swapchain ok " + std::to_string(m_width) + "x" +
                 std::to_string(m_height));
        CreateRenderTarget();
        try {
            const std::wstring pkg =
                Windows::ApplicationModel::Package::Current()
                    .InstalledLocation().Path().c_str();
            const std::wstring local =
                ApplicationData::Current().LocalFolder().Path().c_str();
            m_menu.Init(dxgiDevice.get(), m_swapChain.get(), pkg, local);
            Log("Menu European Assault 1943 inicializado (previa aprovada)");
            // Persistencia da importacao: os dados vivem no LocalFolder
            // (identidade do pacote estavel), entao instalar por cima
            // mantem o jogo importado. Detectar na abertura e mostrar
            // pronto -- sem pedir importacao de novo. A deteccao e pelos
            // arquivos (default.xbe XBEH + DATA), nao por marcador: se
            // estao la, esta pronto, e Iniciar vai direto.
            if (ea1943::game_import::GameDataReady()) {
                m_menu.SetStatus(
                    L"Jogo importado. Pronto para jogar \u2014 "
                    L"Armazenamento > Iniciar o Jogo.");
                Log("Importacao detectada nos dados do app: jogo pronto, "
                    "sem reimportar");
            } else {
                Log("Jogo ainda nao importado (ou copia incompleta)");
            }
        } catch (...) {
            Log("Menu: falha ao inicializar Direct2D");
        }
    }

    void CreateRenderTarget()
    {
        m_rtv = nullptr;
        com_ptr<ID3D11Texture2D> backBuffer;
        check_hresult(m_swapChain->GetBuffer(0, IID_PPV_ARGS(backBuffer.put())));
        check_hresult(m_device->CreateRenderTargetView(backBuffer.get(), nullptr, m_rtv.put()));

        D3D11_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(m_width);
        viewport.Height = static_cast<float>(m_height);
        viewport.MinDepth = 0.0f;
        viewport.MaxDepth = 1.0f;
        m_context->RSSetViewports(1, &viewport);
    }

    void HandleResize()
    {
        m_resizePending = false;
        if (!m_swapChain)
            return;
        m_rtv = nullptr;
        const HRESULT hr = m_swapChain->ResizeBuffers(
            0, static_cast<UINT>(m_width), static_cast<UINT>(m_height),
            DXGI_FORMAT_UNKNOWN, 0);
        if (FAILED(hr))
        {
            Log("ResizeBuffers falhou (0x" + std::to_string(static_cast<unsigned>(hr)) +
                "); recriando dispositivo");
            CreateDeviceResources();
            return;
        }
        CreateRenderTarget();
        m_menu.OnResize(m_swapChain.get());
        Log("ResizeBuffers ok: " + std::to_string(m_width) + "x" + std::to_string(m_height));
    }

    void Render()
    {
        if (!m_swapChain)
            CreateDeviceResources();
        if (m_resizePending)
            HandleResize();

        // --- controle (Windows.Gaming.Input) ---
        bool padConnected = false;
        GamepadButtons buttons = GamepadButtons::None;
        double stickX = 0.0;
        double stickY = 0.0;
        auto pads = Gamepad::Gamepads();
        if (pads.Size() > 0)
        {
            padConnected = true;
            const GamepadReading reading = pads.GetAt(0).GetCurrentReading();
            buttons = reading.Buttons;
            stickX = reading.LeftThumbstickX;
            stickY = reading.LeftThumbstickY;
        }
        if (padConnected != m_padWasConnected)
        {
            m_padWasConnected = padConnected;
            Log(padConnected ? "Controle conectado" : "Controle desconectado");
            if (padConnected && !m_stageFirstPad) {
                m_stageFirstPad = true;
                StageLog("host: controle (Windows.Gaming.Input) detectado");
            }
        }
        if (buttons != m_prevButtons)
        {
            Log("Botoes: 0x" + std::to_string(static_cast<unsigned>(buttons)));
            // Vibracao curta ao apertar A: prova de saida para o controle.
            if (padConnected && pads.Size() > 0)
            {
                const bool aNow = (buttons & GamepadButtons::A) != GamepadButtons::None;
                const bool aBefore = (m_prevButtons & GamepadButtons::A) != GamepadButtons::None;
                if (aNow && !aBefore)
                    pads.GetAt(0).Vibration(GamepadVibration{ 0.25, 0.25, 0.0, 0.0 });
                else if (!aNow && aBefore)
                    pads.GetAt(0).Vibration(GamepadVibration{ 0.0, 0.0, 0.0, 0.0 });
            }
            m_prevButtons = buttons;
        }

        // --- menu / jogo (M3) ---
        const bool menuBtn = (buttons & GamepadButtons::Menu) != GamepadButtons::None;
        const bool menuBtnBefore = (m_prevButtonsRaw & GamepadButtons::Menu) != GamepadButtons::None;
        if (m_gameRunning && menuBtn && !menuBtnBefore) {
            m_paused = !m_paused;
            if (m_paused) OnGamePaused(); else OnGameResumed();
        }
        std::string action;
        if (!m_gameRunning || m_paused)
            action = m_menu.Update(buttons, m_prevButtonsRaw);
        m_prevButtonsRaw = buttons;
        if (action == "jogar") {
            StartGame();
        } else if (action == "armazenamento") {
            RunImport(false);
        } else if (action == "iso") {
            RunImport(true);
        } else if (action == "log") {
            ShowLastErrorLog();
        } else if (action == "externa") {
            RunChooseExternal();
        } else if (action == "interna") {
            ea1943::game_import::ClearExternalFolder();
            m_menu.SetStatus(L"Armazenamento interno em uso (saves/config no Xbox).");
        }
        if (m_gameRunning && g_gameThreadDone.load()) {
            m_gameRunning = false;
            m_paused = false;
            OnBackToMenu();
            const int code = g_gameThreadCode.load();
            Log("Jogo terminou, codigo=" + std::to_string(code));
            std::vector<std::wstring> lines = {
                code == 0
                    ? L"O jogo terminou e voltou ao menu."
                    : L"O jogo não conseguiu iniciar/continuar (código " +
                          std::to_wstring(code) + L").",
                L"Últimas linhas do registro do jogo:",
                L"",
            };
            auto err = TailLines(g_localFolder + L"\\ultimo-erro.txt", 3);
            lines.insert(lines.end(), err.begin(), err.end());
            lines.push_back(L"Para tentar de novo, feche e reabra o app.");
            auto tail = TailLines(g_localFolder + L"\\jogo-saida.log", 12);
            if (tail.empty())
                lines.push_back(L"(sem saída registrada)");
            lines.insert(lines.end(), tail.begin(), tail.end());
            m_menu.ShowMessage(L"O jogo terminou", lines);
        }
        const float clear[4] = { 0.02f, 0.02f, 0.02f, 1.0f };
        m_context->ClearRenderTargetView(m_rtv.get(), clear);
#ifdef EA1943_FULL_GAME
        if (m_gameRunning && !m_paused) {
            uint32_t fw = 0, fh = 0; long seq = 0;
            const uint32_t* frame = xbox_FramebufferUwpFrame(&fw, &fh, &seq);
            if (frame && !m_stageFirstFrame) {
                m_stageFirstFrame = true;
                StageLog("host: primeiro frame do jogo no scanout " +
                         std::to_string(fw) + "x" + std::to_string(fh) +
                         " seq=" + std::to_string(seq));
            }
            if (frame)
                m_menu.DrawGameFrame(frame, fw, fh,
                    static_cast<float>(m_width), static_cast<float>(m_height));
            else
                m_menu.Draw(static_cast<float>(m_width), static_cast<float>(m_height));
        } else
#endif
            m_menu.Draw(static_cast<float>(m_width), static_cast<float>(m_height));

        UpdateMusicFade();
        const HRESULT hr = m_swapChain->Present(1, 0);
        if (m_gameRunning && !m_stageFirstPresent) {
            m_stageFirstPresent = true;
            StageLog("host: primeiro Present com jogo rodando hr=0x" +
                     std::to_string(static_cast<unsigned>(hr)));
        }
        ++m_frames;
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
        {
            Log("Dispositivo D3D removido/resetado; recriando");
            CreateDeviceResources();
        }
        else if (FAILED(hr))
        {
            Log("Present falhou: 0x" + std::to_string(static_cast<unsigned>(hr)));
        }
        if (m_frames % 300 == 0)
        {
            Log("Frames=" + std::to_string(m_frames) +
                " controle=" + (padConnected ? "sim" : "nao") +
                " botoes=0x" + std::to_string(static_cast<unsigned>(buttons)));
        }
    }

    fire_and_forget RunImport(bool iso)
    {
        auto lifetime = get_strong();
        auto progress = [this](std::wstring msg) {
            m_menu.SetStatus(msg);
            Log(winrt::to_string(msg));
        };
        const bool ok = iso
            ? co_await ea1943::game_import::ImportIso(progress)
            : co_await ea1943::game_import::ImportFolder(progress);
        if (ok) {
            m_menu.SetStatus(L"Jogo importado. Pronto para jogar.");
            TryStartMenuMusic();
        }
    }

    fire_and_forget RunChooseExternal()
    {
        auto lifetime = get_strong();
        auto progress = [this](std::wstring msg) {
            m_menu.SetStatus(msg);
            Log(winrt::to_string(msg));
        };
        co_await ea1943::game_import::ChooseExternalFolder(progress);
    }

    void ShowLastErrorLog()
    {
        // Resumo do erro em portugues simples na PRIMEIRA tela (pedido
        // do Cleilton: uma foto basta, sem procurar nem rolar). Detalhes
        // tecnicos completos so atras da rolagem.
        auto err = TailLines(g_localFolder + L"\\ultimo-erro.txt", 16);
        auto stagesAll = TailLines(g_localFolder + L"\\inicio-jogo.log", 600);
        auto stages = stagesAll.size() > 40
            ? std::vector<std::wstring>(stagesAll.end() - 40, stagesAll.end())
            : stagesAll;
        std::vector<std::wstring> pinned;
        if (err.empty()) {
            pinned.push_back(L"Resumo: nenhuma falha registrada até agora.");
            pinned.push_back(L"O jogo ainda não fechou por erro neste app.");
        } else {
            // Erro agora e multilinha (Acesso/RIP/Pilha em linhas
            // curtas): a linha do codigo e a que contem 0xC..., nao
            // a ultima.
            std::wstring raw = err.back();
            for (const auto& l : err)
                if (l.find(L"0xC") != std::wstring::npos) { raw = l; break; }
            std::wstring meaning = L"falha interna do jogo/runtime";
            std::wstring code;
            const size_t cp = raw.find(L"0xC");
            if (cp != std::wstring::npos && cp + 10 <= raw.size()) {
                code = raw.substr(cp, 10);
                if (code == L"0xC0000008")
                    meaning = L"identificador inválido (handle): o jogo "
                              L"usou um identificador que o Xbox não "
                              L"aceita e o sistema fechou o app";
                else if (code == L"0xC0000005")
                    meaning = L"violação de acesso: o jogo tentou ler ou "
                              L"escrever numa memória inválida";
                else if (code == L"0xC00000FD")
                    meaning = L"estouro de pilha: chamadas demais sem "
                              L"retornar (recursão sem fim)";
                else if (code == L"0xC000001D")
                    meaning = L"instrução ilegal: código inválido foi "
                              L"executado";
                else if (code == L"0xC0000094")
                    meaning = L"divisão por zero no código do jogo";
                else if (code == L"0xC0000409")
                    meaning = L"falha de segurança interna detectada "
                              L"pelo sistema (fastfail)";
            }
            std::wstring module;
            const size_t lp = raw.rfind(L'(');
            const size_t rp = raw.rfind(L')');
            if (lp != std::wstring::npos && rp != std::wstring::npos &&
                rp > lp + 1)
                module = raw.substr(lp + 1, rp - lp - 1);
            pinned.push_back(L"O QUE ACONTECEU: o jogo fechou por " +
                             meaning + L".");
            if (!code.empty())
                pinned.push_back(L"Código do erro: " + code +
                                 (module.empty() ? L""
                                                 : L"  •  onde: " + module));
            else
                pinned.push_back(raw);
        }
        // ONDE PAROU via log_parse.h (testado em
        // tools/test_log_parse.cpp com os casos das fotos): janela de
        // 600 linhas porque o dump do anel (200) vem depois da FALHA
        // e empurrava a FALHA para fora das 40 antigas (0.2.24.0).
        const std::wstring where = ea1943::WhereStopped(stagesAll);
        if (!where.empty()) {
            pinned.push_back(L"ONDE PAROU: " + where);
        } else {
            pinned.push_back(L"ONDE PAROU: nenhuma etapa registrada.");
        }
        pinned.push_back(
            L"PRÓXIMA AÇÃO: fotografe esta tela e envie. Não precisa "
            L"rolar nem fotografar outras partes.");
        pinned.push_back(L"");

        std::vector<std::wstring> lines;
        lines.push_back(L"Detalhes técnicos (rolar para ver):");
        lines.push_back(L"Última falha (texto completo):");
        if (err.empty())
            lines.push_back(L"(nenhuma)");
        lines.insert(lines.end(), err.begin(), err.end());
        lines.push_back(L"");
        lines.push_back(L"Últimas chamadas/etapas:");
        if (stages.empty())
            lines.push_back(L"(nenhuma tentativa de início registrada)");
        else {
            const size_t from = stages.size() > 8 ? stages.size() - 8 : 0;
            lines.insert(lines.end(), stages.begin() + from, stages.end());
        }
        lines.push_back(L"");
        lines.push_back(L"Histórico completo de etapas:");
        lines.insert(lines.end(), stages.begin(), stages.end());
        lines.push_back(L"");
        lines.push_back(L"Registro do jogo (últimas linhas):");
        auto tail = TailLines(g_localFolder + L"\\jogo-saida.log", 8);
        if (tail.empty())
            lines.push_back(L"(sem saída do jogo registrada)");
        lines.insert(lines.end(), tail.begin(), tail.end());
        m_menu.ShowMessage(L"Último erro / log", lines, pinned);
    }

    void StartGame()
    {
        StageLog("host: Iniciar o Jogo apertado");
        if (m_gameRunning) {
            StageLog("host: ja havia jogo em execucao; ignorado");
            return;
        }
        const std::wstring problem =
            ea1943::game_import::GameDataProblem();
        if (!problem.empty()) {
            m_menu.ShowMessage(L"Não dá para iniciar ainda",
                               {problem, L"",
                                L"Depois de importar, volte aqui e "
                                L"escolha Iniciar o Jogo."});
            Log("Jogar recusado: " + winrt::to_string(problem));
            StageLog("host: pre-condicoes recusaram: " +
                     winrt::to_string(problem));
            return;
        }
#ifdef EA1943_FULL_GAME
        OnGameStarted();
        m_gameRunning = true;
        m_paused = false;
        const std::string gameDir = winrt::to_string(ea1943::game_import::GameDir());
        std::string saveDir;
        try {
            saveDir = winrt::to_string(ea1943::game_import::SaveDir());
        } catch (...) {
            m_gameRunning = false;
            OnBackToMenu();
            m_menu.ShowMessage(
                L"Não dá para iniciar ainda",
                {L"Não foi possível criar a pasta de salvamentos nos "
                 L"dados do app. Verifique o espaço livre do console "
                 L"e tente de novo."});
            Log("Jogar recusado: SaveDir falhou");
            StageLog("host: SaveDir falhou");
            return;
        }
        Log("Iniciando jogo: " + gameDir);
        StageLog("host: pre-condicoes ok; game_dir=" + gameDir +
                 " save_dir=" + saveDir);
        g_gameStarted.store(true);
        g_gameThreadDone.store(false);
        g_gameThreadCode.store(0);
        StageLog("host: criando thread do jogo");
        std::thread([gameDir, saveDir] {
            StageLog("jogo: thread entrou; chamando ea1943_game_main");
            int code = -1;
            try {
                code = ea1943_game_main(gameDir.c_str(), saveDir.c_str());
                StageLog("jogo: ea1943_game_main retornou codigo " +
                         std::to_string(code));
            } catch (...) {
                WriteLastError("Exceção C++ na thread do jogo.");
                code = -2;
            }
            g_gameThreadCode.store(code);
            g_gameThreadDone.store(true);
        }).detach();
#else
        m_menu.SetStatus(L"Esta versao e so o menu; o jogo entra no pacote completo.");
        Log("Jogar: pacote sem EA1943_FULL_GAME (menu apenas)");
#endif
    }

    CoreWindow m_window{ nullptr };
    com_ptr<ID3D11Device> m_device;
    com_ptr<ID3D11DeviceContext> m_context;
    com_ptr<ID3D11DeviceContext1> m_context1;
    com_ptr<IDXGISwapChain1> m_swapChain;
    com_ptr<ID3D11RenderTargetView> m_rtv;

    std::ofstream m_log;
    int m_width = 1920;
    int m_height = 1080;
    bool m_visible = true;
    bool m_closed = false;
    bool m_resizePending = false;
    bool m_padWasConnected = false;
    GamepadButtons m_prevButtons = GamepadButtons::None;
    MediaPlayer m_music{ nullptr };
    ea1943::Menu m_menu;
    bool m_gameRunning = false;
    bool m_stageFirstFrame = false;
    bool m_stageFirstPresent = false;
    bool m_stageFirstPad = false;
    bool m_paused = false;
    GamepadButtons m_prevButtonsRaw = GamepadButtons::None;
    double m_musicTargetVolume = 0.0;
    MusicState m_musicState = MusicState::Menu;
    std::uint64_t m_frames = 0;
};

} // namespace

// Pontes para o jogo/runtime (C): log de etapas e saida fatal guardada.
// ea1943_fatal_exit substitui os ExitProcess do runtime no UWP (ex.:
// HalReturnToFirmware quando o titulo desiste no boot): registra o
// motivo, avisa o host para voltar ao menu com painel de erro e encerra
// SO a thread do jogo -- o app nao fecha mais sem dizer por que. O
// estado do runtime fica inutilizavel depois disso; iniciar de novo
// pede reabrir o app (o painel diz isso).
extern "C" void ea1943_stage_log(const char* msg)
{
    StageLog(msg ? msg : "(etapa sem texto)");
}

extern "C" void ea1943_kernel_ring_dump();

extern "C" void ea1943_fatal_exit(const char* why, int code)
{
    ea1943_kernel_ring_dump();
    WriteLastError(why ? why : "Saida fatal do jogo sem motivo.");
    g_gameThreadCode.store(code);
    g_gameThreadDone.store(true);
    ExitThread(static_cast<DWORD>(code));
}

int __stdcall wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    try
    {
        winrt::init_apartment();
        CoreApplication::Run(winrt::make<App>());
        return 0;
    }
    catch (winrt::hresult_error const& e)
    {
        return static_cast<int>(e.code());
    }
    catch (...)
    {
        return -1;
    }
}
