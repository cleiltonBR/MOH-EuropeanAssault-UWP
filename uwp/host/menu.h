// European Assault 1943 — menu principal/opções (prévia aprovada pelo Cleilton)
// Fundo com a arte da capa, título metálico, painel escuro com dourado
// envelhecido e verde Xbox sutil, estrela de medalha, seções
// Gráficos/Áudio/Controles/Armazenamento, interruptores e seletores,
// navegação 100% pelo controle. Configurações persistem em app data.
#pragma once

#include <winrt/base.h>
#include <winrt/Windows.Gaming.Input.h>

#include <d2d1_1.h>
#include <dwrite.h>
#include <dxgi1_2.h>

#include <map>
#include <string>
#include <vector>

namespace ea1943 {

struct Option {
    enum class Kind { Choice, Slider, Toggle, Action };
    Kind kind;
    std::wstring label;
    std::wstring desc;
    std::string key;                    // chave em settings.ini
    std::vector<std::wstring> choices;  // Choice
    double minValue = 0, maxValue = 100, step = 1, def = 0;
    std::wstring suffix;                // Slider (ex.: L"%")
};

struct Section {
    std::wstring name;
    std::wstring subtitle;
    std::vector<Option> options;
};

class Menu {
public:
    // dxgiDevice: dispositivo D3D11 como IDXGIDevice; swapChain p/ alvo D2D.
    void Init(IDXGIDevice* dxgiDevice, IDXGISwapChain1* swapChain,
              const std::wstring& packageFolder,
              const std::wstring& localFolder);
    void OnResize(IDXGISwapChain1* swapChain);
    // buttons/prev: leitura atual e anterior do controle (bordas).
    // Retorna ação pedida: "", "jogar", "armazenamento".
    std::string Update(winrt::Windows::Gaming::Input::GamepadButtons buttons,
                       winrt::Windows::Gaming::Input::GamepadButtons prev);
    void Draw(float width, float height);
    // Scanout do jogo (M3): frame ARGB do runtime em tela cheia 16:9.
    void DrawGameFrame(const uint32_t* pixels, uint32_t w, uint32_t h,
                       float width, float height);
    double Get(const std::string& key, double fallback) const;
    std::wstring StatusLine() const { return m_status; }
    void SetStatus(const std::wstring& s) { m_status = s; }
    // Painel de mensagem/erro sobre o menu (PT-BR); A ou B fecha.
    // pinned: linhas fixas no topo do painel, fora da rolagem (ex.:
    // codigo da ultima falha -- a foto sempre captura, mesmo rolado).
    void ShowMessage(const std::wstring& title,
                     const std::vector<std::wstring>& lines,
                     const std::vector<std::wstring>& pinned = {});

private:
    void BuildSections();
    void LoadSettings();
    void SaveSettings();
    void RestoreDefaults();
    void Adjust(int dir);
    winrt::com_ptr<IDWriteTextFormat> Format(float size, bool bold, bool center = false);
    void Text(const std::wstring& s, float x, float y, float w, float h,
              float size, D2D1_COLOR_F color, bool bold = false, bool center = false);
    void Panel(float x, float y, float w, float h, float alpha);
    void LoadBackground(const std::wstring& path);

    winrt::com_ptr<ID2D1Factory1> m_factory;
    winrt::com_ptr<ID2D1Device> m_d2dDevice;
    winrt::com_ptr<ID2D1DeviceContext> m_ctx;
    winrt::com_ptr<ID2D1Bitmap1> m_target;
    winrt::com_ptr<ID2D1Bitmap> m_background;
    winrt::com_ptr<IDWriteFactory> m_dwrite;
    std::map<std::string, winrt::com_ptr<IDWriteTextFormat>> m_formats;

    std::vector<Section> m_sections;
    std::map<std::string, double> m_values;
    int m_section = 0;      // Gráficos primeiro, como na prévia aprovada
    int m_option = 0;
    bool m_inOptions = true;
    std::wstring m_localFolder;
    std::wstring m_status;
    bool m_hidden = false;      // View oculta o menu p/ ver a arte de fundo
    float m_alpha = 1.0f;       // fade suave do menu (1 = visivel)
    long long m_lastDrawMs = 0;
    std::wstring m_msgTitle;
    std::vector<std::wstring> m_msgLines;
    std::vector<std::wstring> m_msgPinned;
    int m_msgScroll = 0;  // rolagem do painel (D-pad cima/baixo)
};

} // namespace ea1943
