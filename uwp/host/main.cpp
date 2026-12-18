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

#include <winrt/base.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Gaming.Input.h>
#include <winrt/Windows.Media.Core.h>
#include <winrt/Windows.Media.Playback.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.UI.Core.h>

#include <d3d11_1.h>
#include <dxgi1_2.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

using namespace winrt;
using namespace Windows::ApplicationModel;
using namespace Windows::ApplicationModel::Core;
using namespace Windows::Foundation;
using namespace Windows::Gaming::Input;
using namespace Windows::Media::Core;
using namespace Windows::Media::Playback;
using namespace Windows::Storage;
using namespace Windows::UI::Core;

namespace {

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
        OpenLog();
        Log("Initialize: host UWP de diagnostico (marco 1, sem codigo do jogo)");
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
            m_device.get(), get_unknown(m_window), &desc, nullptr, m_swapChain.put()));
        Log("D3D11: swap chain da CoreWindow criada " +
            std::to_string(m_width) + "x" + std::to_string(m_height));
        CreateRenderTarget();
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

        // --- cor de fundo ---
        float r = 0.02f, g = 0.16f, b = 0.05f;
        if (!padConnected)
        {
            const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(m_frames) * 0.03f);
            g = 0.08f + 0.10f * pulse;
        }
        else
        {
            r += static_cast<float>(std::max(0.0, stickX)) * 0.35f;
            g += static_cast<float>(std::max(0.0, stickY)) * 0.35f;
            if ((buttons & GamepadButtons::A) != GamepadButtons::None) { r = 0.05f; g = 0.65f; b = 0.10f; }
            if ((buttons & GamepadButtons::B) != GamepadButtons::None) { r = 0.65f; g = 0.05f; b = 0.05f; }
            if ((buttons & GamepadButtons::X) != GamepadButtons::None) { r = 0.05f; g = 0.15f; b = 0.70f; }
            if ((buttons & GamepadButtons::Y) != GamepadButtons::None) { r = 0.75f; g = 0.65f; b = 0.05f; }
        }
        const float clear[4] = { r, g, b, 1.0f };
        m_context->ClearRenderTargetView(m_rtv.get(), clear);

        // --- X central (retangulos via ClearView) ---
        const float xColor[4] = {
            padConnected ? 1.0f : 0.55f,
            padConnected ? 0.95f : 0.55f,
            padConnected ? 0.25f : 0.55f,
            1.0f,
        };
        const int size = std::min(m_width, m_height) / 2;
        const int cx = m_width / 2;
        const int cy = m_height / 2;
        const int thickness = std::max(8, size / 10);
        std::vector<D3D11_RECT> rects;
        const int steps = 48;
        for (int i = 0; i <= steps; ++i)
        {
            const int t = -size / 2 + (size * i) / steps;
            rects.push_back(D3D11_RECT{ cx + t - thickness / 2, cy + t - thickness / 2,
                                        cx + t + thickness / 2, cy + t + thickness / 2 });
            rects.push_back(D3D11_RECT{ cx + t - thickness / 2, cy - t - thickness / 2,
                                        cx + t + thickness / 2, cy - t + thickness / 2 });
        }
        m_context1->ClearView(m_rtv.get(), xColor, rects.data(),
                              static_cast<UINT>(rects.size()));

        UpdateMusicFade();
        const HRESULT hr = m_swapChain->Present(1, 0);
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
    double m_musicTargetVolume = 0.0;
    MusicState m_musicState = MusicState::Menu;
    std::uint64_t m_frames = 0;
};

} // namespace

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
