#include "menu.h"

#include <wincodec.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>

using namespace winrt;
using Windows::Gaming::Input::GamepadButtons;

namespace ea1943 {
namespace {

D2D1_COLOR_F C(float r, float g, float b, float a = 1.0f) { return { r, g, b, a }; }
const D2D1_COLOR_F kGold      = C(0.79f, 0.64f, 0.25f);
const D2D1_COLOR_F kGoldLight = C(0.96f, 0.85f, 0.55f);
const D2D1_COLOR_F kGreen     = C(0.32f, 0.85f, 0.25f);
const D2D1_COLOR_F kText      = C(0.94f, 0.92f, 0.86f);
const D2D1_COLOR_F kMuted     = C(0.72f, 0.70f, 0.64f);
const D2D1_COLOR_F kDark      = C(0.03f, 0.03f, 0.03f);

Option Choice(const wchar_t* label, const wchar_t* desc, const char* key,
              std::vector<std::wstring> choices, double def) {
    Option o; o.kind = Option::Kind::Choice; o.label = label; o.desc = desc;
    o.key = key; o.choices = std::move(choices); o.def = def; return o;
}
Option Slider(const wchar_t* label, const wchar_t* desc, const char* key,
              double mn, double mx, double step, double def, const wchar_t* suffix = L"") {
    Option o; o.kind = Option::Kind::Slider; o.label = label; o.desc = desc;
    o.key = key; o.minValue = mn; o.maxValue = mx; o.step = step; o.def = def;
    o.suffix = suffix; return o;
}
Option Toggle(const wchar_t* label, const wchar_t* desc, const char* key, double def) {
    Option o; o.kind = Option::Kind::Toggle; o.label = label; o.desc = desc;
    o.key = key; o.def = def; return o;
}
Option Action(const wchar_t* label, const wchar_t* desc, const char* key) {
    Option o; o.kind = Option::Kind::Action; o.label = label; o.desc = desc;
    o.key = key; return o;
}

} // namespace

void Menu::BuildSections() {
    m_sections = {
        { L"Gráficos", L"AJUSTES VISUAIS E DE DESEMPENHO", {
            Choice(L"Qualidade Gráfica", L"Define o nível geral de detalhes visuais",
                   "gfx.qualidade", { L"Baixa", L"Média", L"Alta", L"Ultra" }, 3),
            Choice(L"Modo de Resolução", L"Prioriza resolução ou taxa de quadros",
                   "gfx.modo_resolucao", { L"Desempenho 1080p", L"Equilibrado 1440p", L"Qualidade 4K" }, 2),
            Choice(L"Taxa de Quadros", L"Alvo de FPS para uma jogabilidade fluida",
                   "gfx.fps", { L"30 FPS", L"60 FPS", L"120 FPS", L"Sem limite" }, 1),
            Slider(L"Brilho", L"Ajusta o nível de luminosidade da imagem",
                   "gfx.brilho", 0, 100, 5, 80),
            Slider(L"Campo de Visão (FOV)", L"Amplia a área visível ao redor do jogador",
                   "gfx.fov", 60, 120, 1, 90),
            Toggle(L"Desfoque de Movimento", L"Suaviza o movimento em alta velocidade",
                   "gfx.motion_blur", 1),
            Toggle(L"Vinheta de Dano", L"Exibe efeito visual ao sofrer dano",
                   "gfx.vinheta_dano", 1),
            Toggle(L"Legendas", L"Exibe legendas durante o jogo",
                   "gfx.legendas", 0),
            Choice(L"Filtro Anisotrópico", L"Nitidez das texturas em ângulo",
                   "gfx.aniso", { L"Desligado", L"2x", L"4x", L"8x", L"16x" }, 4),
            Toggle(L"FXAA", L"Suavização de bordas serrilhadas", "gfx.fxaa", 1),
            Toggle(L"VSync", L"Sincroniza quadros com a tela", "gfx.vsync", 1),
            Toggle(L"Texturas HD", L"Usa texturas redesenhadas em alta resolução",
                   "gfx.texturas_hd", 1),
            Slider(L"Escala de Renderização", L"Resolução interna em relação à tela",
                   "gfx.escala", 50, 200, 5, 100, L"%"),
            Choice(L"Distância de Desenho", L"Até onde o cenário é desenhado",
                   "gfx.distancia", { L"Baixa", L"Média", L"Alta", L"Máxima" }, 2),
        }},
        { L"Áudio", L"VOLUMES E MÚSICA DO MENU", {
            Slider(L"Volume Geral", L"Volume de todo o áudio", "audio.geral", 0, 100, 5, 80, L"%"),
            Slider(L"Música", L"Volume da trilha sonora", "audio.musica", 0, 100, 5, 70, L"%"),
            Slider(L"Efeitos Sonoros", L"Tiros, explosões e ambiente", "audio.efeitos", 0, 100, 5, 85, L"%"),
            Slider(L"Vozes", L"Diálogos e ordens de rádio", "audio.vozes", 0, 100, 5, 90, L"%"),
            Toggle(L"Música do Menu", L"\"Dogs of War\" em loop nos menus", "audio.musica_menu", 1),
            Toggle(L"Música na Pausa", L"Tema em volume reduzido ao pausar", "audio.musica_pausa", 1),
            Choice(L"Saída de Áudio", L"Configuração de caixas/fone", "audio.saida",
                   { L"Estéreo", L"Fone de ouvido", L"5.1", L"7.1" }, 0),
        }},
        { L"Controles", L"CONTROLE DO XBOX", {
            Slider(L"Sensibilidade", L"Velocidade da mira com o analógico", "pad.sensibilidade", 1, 20, 1, 8),
            Slider(L"Sensibilidade da Mira (ADS)", L"Velocidade ao mirar pela arma", "pad.sens_ads", 1, 20, 1, 6),
            Toggle(L"Inverter Eixo Y", L"Inverte o analógico vertical", "pad.inverter_y", 0),
            Toggle(L"Vibração", L"Retorno tátil do controle", "pad.vibracao", 1),
            Slider(L"Zona Morta", L"Folga central dos analógicos", "pad.zona_morta", 0, 40, 1, 10, L"%"),
            Choice(L"Layout de Botões", L"Esquema de comandos", "pad.layout",
                   { L"Padrão", L"Tático", L"Canhoto" }, 0),
        }},
        { L"Armazenamento", L"LOCAL DO JOGO E SALVAMENTOS", {
            Action(L"Selecionar Pasta do Jogo", L"Pasta com default.xbe e DATA", "storage.pasta"),
            Action(L"Selecionar Arquivo ISO", L"Imagem ISO do seu jogo", "storage.iso"),
            Action(L"Iniciar o Jogo", L"Começar a partida", "storage.jogar"),
            Toggle(L"Salvamento Automático", L"Salvar progresso automaticamente", "storage.autosave", 1),
            Action(L"Pasta Externa (SSD)", L"Saves, texturas e config no SSD externo", "storage.externa"),
            Action(L"Usar Armazenamento Interno", L"Voltar saves/config para o Xbox", "storage.interna"),
            Action(L"Ver Espaço Utilizado", L"Dados do jogo, saves e configurações", "storage.espaco"),
            Action(L"Ver Último Erro / Log", L"Última falha e registro do jogo", "storage.log"),
        }},
    };
}

void Menu::Init(IDXGIDevice* dxgiDevice, IDXGISwapChain1* swapChain,
                const std::wstring& packageFolder,
                const std::wstring& localFolder) {
    m_localFolder = localFolder;
    BuildSections();
    LoadSettings();

    check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
                                    m_factory.put()));
    check_hresult(m_factory->CreateDevice(dxgiDevice, m_d2dDevice.put()));
    check_hresult(m_d2dDevice->CreateDeviceContext(
        D2D1_DEVICE_CONTEXT_OPTIONS_NONE, m_ctx.put()));
    check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,
                                      __uuidof(IDWriteFactory),
                                      reinterpret_cast<IUnknown**>(m_dwrite.put())));
    OnResize(swapChain);
    LoadBackground(packageFolder + L"\\Assets\\MenuBackground.jpg");
}

void Menu::OnResize(IDXGISwapChain1* swapChain) {
    if (!m_ctx || !swapChain) return;
    m_ctx->SetTarget(nullptr);
    m_target = nullptr;
    com_ptr<IDXGISurface> surface;
    check_hresult(swapChain->GetBuffer(0, IID_PPV_ARGS(surface.put())));
    D2D1_BITMAP_PROPERTIES1 props{};
    props.pixelFormat = { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE };
    props.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
    check_hresult(m_ctx->CreateBitmapFromDxgiSurface(surface.get(), &props,
                                                     m_target.put()));
    m_ctx->SetTarget(m_target.get());
}

void Menu::LoadBackground(const std::wstring& path) {
    try {
        com_ptr<IWICImagingFactory> wic;
        check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                                       CLSCTX_INPROC_SERVER, IID_PPV_ARGS(wic.put())));
        com_ptr<IWICBitmapDecoder> decoder;
        check_hresult(wic->CreateDecoderFromFilename(
            path.c_str(), nullptr, GENERIC_READ,
            WICDecodeMetadataCacheOnDemand, decoder.put()));
        com_ptr<IWICBitmapFrameDecode> frame;
        check_hresult(decoder->GetFrame(0, frame.put()));
        com_ptr<IWICFormatConverter> conv;
        check_hresult(wic->CreateFormatConverter(conv.put()));
        check_hresult(conv->Initialize(frame.get(), GUID_WICPixelFormat32bppPBGRA,
                                       WICBitmapDitherTypeNone, nullptr, 0.0,
                                       WICBitmapPaletteTypeCustom));
        check_hresult(m_ctx->CreateBitmapFromWicBitmap(conv.get(), nullptr,
                                                       m_background.put()));
    } catch (...) {
        m_background = nullptr; // fundo escuro sólido continua fiel ao tema
    }
}

double Menu::Get(const std::string& key, double fallback) const {
    auto it = m_values.find(key);
    return it == m_values.end() ? fallback : it->second;
}


// settings.ini mora na pasta externa (config\settings.ini, editável
// no SSD) quando ela está definida; senão no LocalFolder.
std::wstring SettingsPath(const std::wstring& localFolder) {
    std::wifstream marker(localFolder + L"\\pasta-externa.txt");
    std::wstring ext; std::getline(marker, ext);
    if (!ext.empty()) {
        std::error_code ec;
        if (std::filesystem::is_directory(ext, ec)) {
            std::filesystem::create_directories(
                std::filesystem::path(ext) / L"config", ec);
            return ext + L"\\config\\settings.ini";
        }
    }
    return localFolder + L"\\settings.ini";
}

void Menu::LoadSettings() {
    for (auto& s : m_sections)
        for (auto& o : s.options)
            if (!o.key.empty()) m_values[o.key] = o.def;
    std::ifstream in(SettingsPath(m_localFolder));
    std::string line;
    while (std::getline(in, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        try { m_values[line.substr(0, eq)] = std::stod(line.substr(eq + 1)); }
        catch (...) {}
    }
}

void Menu::SaveSettings() {
    std::ofstream out(SettingsPath(m_localFolder), std::ios::trunc);
    for (auto& [k, v] : m_values) out << k << "=" << v << "\n";
}

void Menu::RestoreDefaults() {
    for (auto& s : m_sections)
        for (auto& o : s.options)
            if (!o.key.empty()) m_values[o.key] = o.def;
    SaveSettings();
    m_status = L"Padrões restaurados";
}

void Menu::Adjust(int dir) {
    Option& o = m_sections[m_section].options[m_option];
    double v = Get(o.key, o.def);
    switch (o.kind) {
    case Option::Kind::Choice:
        v = std::clamp(v + dir, 0.0, static_cast<double>(o.choices.size()) - 1);
        break;
    case Option::Kind::Slider:
        v = std::clamp(v + dir * o.step, o.minValue, o.maxValue);
        break;
    case Option::Kind::Toggle:
        v = v > 0.5 ? 0.0 : 1.0;
        break;
    case Option::Kind::Action:
        return;
    }
    m_values[o.key] = v;
    SaveSettings();
}

std::string Menu::Update(GamepadButtons buttons, GamepadButtons prev) {
    auto pressed = [&](GamepadButtons b) {
        return (buttons & b) != GamepadButtons::None &&
               (prev & b) == GamepadButtons::None;
    };
    const int optionCount =
        static_cast<int>(m_sections[m_section].options.size());

    // View: oculta/exibe o menu para ver a arte de fundo em tela cheia.
    // Oculto, qualquer comando traz o menu de volta exatamente onde
    // estava (selecao e valores intactos; o comando so reexibe).
    if (!m_msgLines.empty() || !m_msgPinned.empty()) {  // painel de erro/log aberto
        if (pressed(GamepadButtons::DPadDown))
            m_msgScroll += 5;
        else if (pressed(GamepadButtons::DPadUp))
            m_msgScroll = std::max(0, m_msgScroll - 5);
        else if (pressed(GamepadButtons::A) || pressed(GamepadButtons::B))
            m_msgLines.clear();
        return "";
    }
    if (pressed(GamepadButtons::View)) {
        m_hidden = !m_hidden;
        return "";
    }
    if (m_hidden) {
        const GamepadButtons any =
            GamepadButtons::A | GamepadButtons::B | GamepadButtons::X |
            GamepadButtons::Y | GamepadButtons::LeftShoulder |
            GamepadButtons::RightShoulder | GamepadButtons::DPadUp |
            GamepadButtons::DPadDown | GamepadButtons::DPadLeft |
            GamepadButtons::DPadRight;
        if ((buttons & any) != GamepadButtons::None &&
            (prev & any) == GamepadButtons::None)
            m_hidden = false;
        return "";
    }

    if (pressed(GamepadButtons::LeftShoulder) ||
        pressed(GamepadButtons::RightShoulder)) {
        const int dir = pressed(GamepadButtons::RightShoulder) ? 1 : -1;
        m_section = (m_section + dir + static_cast<int>(m_sections.size())) %
                    static_cast<int>(m_sections.size());
        m_option = 0;
        m_inOptions = true;
    } else if (pressed(GamepadButtons::DPadUp)) {
        if (m_inOptions)
            m_option = (m_option - 1 + optionCount) % optionCount;
        else {
            m_section = (m_section - 1 + static_cast<int>(m_sections.size())) %
                        static_cast<int>(m_sections.size());
            m_option = 0;
        }
    } else if (pressed(GamepadButtons::DPadDown)) {
        if (m_inOptions)
            m_option = (m_option + 1) % optionCount;
        else {
            m_section = (m_section + 1) % static_cast<int>(m_sections.size());
            m_option = 0;
        }
    } else if (pressed(GamepadButtons::DPadLeft)) {
        if (m_inOptions) Adjust(-1); else m_inOptions = true;
    } else if (pressed(GamepadButtons::DPadRight)) {
        if (m_inOptions) Adjust(1);
    } else if (pressed(GamepadButtons::A)) {
        if (!m_inOptions) {
            m_inOptions = true;
        } else {
            Option& o = m_sections[m_section].options[m_option];
            if (o.kind == Option::Kind::Toggle) Adjust(1);
            else if (o.kind == Option::Kind::Action) {
                if (o.key == "storage.jogar") return "jogar";
                if (o.key == "storage.pasta") return "armazenamento";
                if (o.key == "storage.iso") return "iso";
                if (o.key == "storage.log") return "log";
                if (o.key == "storage.externa") return "externa";
                if (o.key == "storage.interna") return "interna";
                m_status = o.label;
            }
        }
    } else if (pressed(GamepadButtons::B)) {
        if (m_inOptions) m_inOptions = false;
    } else if (pressed(GamepadButtons::X)) {
        RestoreDefaults();
    }
    return "";
}

com_ptr<IDWriteTextFormat> Menu::Format(float size, bool bold, bool center) {
    char key[64];
    std::snprintf(key, sizeof(key), "%.0f-%d-%d", size, bold ? 1 : 0, center ? 1 : 0);
    auto it = m_formats.find(key);
    if (it != m_formats.end()) return it->second;
    com_ptr<IDWriteTextFormat> fmt;
    check_hresult(m_dwrite->CreateTextFormat(
        L"Segoe UI", nullptr,
        bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"pt-BR",
        fmt.put()));
    fmt->SetTextAlignment(center ? DWRITE_TEXT_ALIGNMENT_CENTER
                                 : DWRITE_TEXT_ALIGNMENT_LEADING);
    fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    m_formats[key] = fmt;
    return fmt;
}

void Menu::Text(const std::wstring& s, float x, float y, float w, float h,
                float size, D2D1_COLOR_F color, bool bold, bool center) {
    com_ptr<ID2D1SolidColorBrush> brush;
    m_ctx->CreateSolidColorBrush(color, brush.put());
    m_ctx->DrawText(s.c_str(), static_cast<UINT32>(s.size()),
                    Format(size, bold, center).get(),
                    D2D1::RectF(x, y, x + w, y + h), brush.get(),
                    D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void Menu::Panel(float x, float y, float w, float h, float alpha) {
    com_ptr<ID2D1SolidColorBrush> fill, border;
    m_ctx->CreateSolidColorBrush(C(0.02f, 0.02f, 0.02f, alpha), fill.put());
    m_ctx->CreateSolidColorBrush(C(kGold.r, kGold.g, kGold.b, 0.55f), border.put());
    auto rect = D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), 10, 10);
    m_ctx->FillRoundedRectangle(rect, fill.get());
    m_ctx->DrawRoundedRectangle(rect, border.get(), 1.2f);
}

void Menu::Draw(float width, float height) {
    if (!m_ctx) return;
    const float sx = width / 1920.0f, sy = height / 1080.0f;
    const float s = std::min(sx, sy);
    auto X = [&](float v) { return v * sx; };
    auto Y = [&](float v) { return v * sy; };
    auto F = [&](float v) { return v * s; };

    // fade suave ao ocultar/exibir (View): alpha caminha p/ 0 ou 1
    const long long nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    const float dt = m_lastDrawMs
        ? std::min(0.1f, static_cast<float>(nowMs - m_lastDrawMs) / 1000.0f)
        : 0.016f;
    m_lastDrawMs = nowMs;
    const float target = m_hidden ? 0.0f : 1.0f;
    m_alpha += std::clamp(target - m_alpha, -3.0f * dt, 3.0f * dt);

    m_ctx->BeginDraw();
    m_ctx->Clear(kDark);
    if (m_background) {
        // oculto: arte em tela cheia, opacidade total, sem veu
        m_ctx->DrawBitmap(m_background.get(),
                          D2D1::RectF(0, 0, width, height),
                          0.85f + 0.15f * (1.0f - m_alpha),
                          D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }
    if (m_alpha <= 0.01f) {  // tela limpa: so a arte
        m_ctx->EndDraw();
        return;
    }
    // véu escuro + moldura verde sutil, como na prévia
    {
        com_ptr<ID2D1SolidColorBrush> veil, frame;
        m_ctx->CreateSolidColorBrush(C(0, 0, 0, 0.45f * m_alpha), veil.put());
        m_ctx->FillRectangle(D2D1::RectF(0, 0, width, height), veil.get());
        m_ctx->CreateSolidColorBrush(
            C(kGreen.r, kGreen.g, kGreen.b, 0.5f * m_alpha), frame.put());
        m_ctx->DrawRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(X(14), Y(14), width - X(14), height - Y(14)), 18, 18),
            frame.get(), 2.0f);
    }
    // paineis/textos numa camada com a opacidade do fade
    m_ctx->PushLayer(D2D1::LayerParameters(
        D2D1::RectF(0, 0, width, height), nullptr,
        D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(),
        m_alpha), nullptr);

    // título metálico + estrela de medalha
    Text(L"★", X(60), Y(28), X(340), Y(54), F(44), kGoldLight, true, true);
    Text(L"EUROPEAN", X(40), Y(84), X(380), Y(64), F(56), kText, true, true);
    Text(L"ASSAULT", X(40), Y(144), X(380), Y(64), F(56), kText, true, true);
    Text(L"— 1943 —", X(40), Y(208), X(380), Y(36), F(28), kGoldLight, true, true);
    Text(L"OPÇÕES", X(230), Y(268), X(420), Y(58), F(46), kText, true, true);
    Text(L"★", X(400), Y(326), X(80), Y(30), F(24), kGold, false, true);

    // seções à esquerda
    const float secX = X(220), secW = X(440), secH = Y(74), secGap = Y(14);
    float secY = Y(366);
    for (int i = 0; i < static_cast<int>(m_sections.size()); ++i) {
        const bool selected = i == m_section;
        com_ptr<ID2D1SolidColorBrush> fill, border;
        m_ctx->CreateSolidColorBrush(
            selected ? C(0.45f, 0.33f, 0.08f, 0.85f) : C(0.02f, 0.02f, 0.02f, 0.72f),
            fill.put());
        m_ctx->CreateSolidColorBrush(
            selected ? kGoldLight : C(kGold.r, kGold.g, kGold.b, 0.35f), border.put());
        auto rect = D2D1::RoundedRect(D2D1::RectF(secX, secY, secX + secW, secY + secH), 8, 8);
        m_ctx->FillRoundedRectangle(rect, fill.get());
        m_ctx->DrawRoundedRectangle(rect, border.get(), selected ? 2.0f : 1.0f);
        if (selected)
            Text(L"★", secX + X(18), secY, X(44), secH, F(30), kGoldLight, true, true);
        Text(m_sections[i].name, secX + X(76), secY, secW - X(120), secH,
             F(34), selected ? kGoldLight : kMuted, selected);
        Text(L"›", secX + secW - X(52), secY, X(36), secH, F(36),
             selected ? kGoldLight : kMuted, true, true);
        secY += secH + secGap;
    }

    // placa inferior esquerda
    Panel(X(220), Y(742), X(440), Y(150), 0.72f);
    Text(L"★", X(220), Y(752), X(440), Y(40), F(34), kGoldLight, true, true);
    Text(L"E U R O P E A N   A S S A U L T", X(220), Y(796), X(440), Y(32),
         F(24), kText, true, true);
    Text(L"1943", X(220), Y(828), X(440), Y(28), F(22), kGoldLight, true, true);
    Text(L"AJUSTE SUA EXPERIÊNCIA DE COMBATE", X(220), Y(856), X(440), Y(26),
         F(17), kMuted, false, true);

    // painel de opções à direita
    const float panX = X(712), panY = Y(238), panW = X(960);
    Section& section = m_sections[m_section];
    const float rowH = Y(86);
    const int visible = 7;
    const int first = std::clamp(m_option - visible + 1, 0,
                                 std::max(0, static_cast<int>(section.options.size()) - visible));
    const float panH = Y(96) + rowH * std::min(visible, static_cast<int>(section.options.size())) + Y(24);
    Panel(panX, panY, panW, panH, 0.78f);
    Text(section.name, panX + X(36), panY + Y(18), X(420), Y(56), F(42), kText, true);
    Text(section.subtitle, panX + panW - X(520), panY + Y(30), X(484), Y(36),
         F(19), kMuted, false, true);

    float rowY = panY + Y(96);
    for (int i = first; i < static_cast<int>(section.options.size()) && i < first + visible; ++i) {
        Option& o = section.options[i];
        const bool focused = m_inOptions && i == m_option;
        if (focused) {
            com_ptr<ID2D1SolidColorBrush> fill, border;
            m_ctx->CreateSolidColorBrush(C(0.45f, 0.33f, 0.08f, 0.80f), fill.put());
            m_ctx->CreateSolidColorBrush(kGoldLight, border.put());
            auto rect = D2D1::RoundedRect(
                D2D1::RectF(panX + X(18), rowY, panX + panW - X(18), rowY + rowH - Y(8)), 8, 8);
            m_ctx->FillRoundedRectangle(rect, fill.get());
            m_ctx->DrawRoundedRectangle(rect, border.get(), 1.6f);
        }
        Text(o.label, panX + X(44), rowY + Y(6), X(520), Y(38), F(29),
             focused ? kGoldLight : kText, focused);
        Text(o.desc, panX + X(44), rowY + Y(44), X(560), Y(30), F(20), kMuted);

        const float ctlX = panX + panW - X(430), ctlW = X(386);
        const double v = Get(o.key, o.def);
        if (o.kind == Option::Kind::Choice) {
            Panel(ctlX, rowY + Y(14), ctlW, Y(50), 0.55f);
            Text(L"‹", ctlX + X(6), rowY + Y(14), X(36), Y(50), F(32), kGoldLight, true, true);
            Text(o.choices[static_cast<size_t>(std::clamp(v, 0.0,
                     static_cast<double>(o.choices.size()) - 1))],
                 ctlX + X(42), rowY + Y(14), ctlW - X(84), Y(50), F(27),
                 kGoldLight, true, true);
            Text(L"›", ctlX + ctlW - X(42), rowY + Y(14), X(36), Y(50), F(32),
                 kGoldLight, true, true);
        } else if (o.kind == Option::Kind::Slider) {
            const float trackY = rowY + Y(40);
            com_ptr<ID2D1SolidColorBrush> track, fillB, knob;
            m_ctx->CreateSolidColorBrush(C(0.35f, 0.35f, 0.35f, 0.9f), track.put());
            m_ctx->CreateSolidColorBrush(kGold, fillB.put());
            m_ctx->CreateSolidColorBrush(kGoldLight, knob.put());
            const float t = static_cast<float>((v - o.minValue) / (o.maxValue - o.minValue));
            m_ctx->DrawLine({ ctlX, trackY }, { ctlX + ctlW - X(90), trackY }, track.get(), 4.0f);
            m_ctx->DrawLine({ ctlX, trackY }, { ctlX + (ctlW - X(90)) * t, trackY }, fillB.get(), 4.0f);
            m_ctx->FillEllipse(D2D1::Ellipse({ ctlX + (ctlW - X(90)) * t, trackY }, F(11), F(11)), knob.get());
            wchar_t buf[32];
            std::swprintf(buf, 32, L"%d%s", static_cast<int>(std::lround(v)), o.suffix.c_str());
            Text(buf, ctlX + ctlW - X(84), rowY + Y(14), X(84), Y(50), F(28), kText, true, true);
        } else if (o.kind == Option::Kind::Toggle) {
            const bool on = v > 0.5;
            com_ptr<ID2D1SolidColorBrush> pill, knob;
            m_ctx->CreateSolidColorBrush(on ? kGreen : C(0.30f, 0.30f, 0.30f), pill.put());
            m_ctx->CreateSolidColorBrush(C(1, 1, 1), knob.put());
            const float pillX = ctlX + ctlW - X(240), pillY = rowY + Y(18);
            m_ctx->FillRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(pillX, pillY, pillX + X(84), pillY + Y(42)), 21, 21),
                pill.get());
            m_ctx->FillEllipse(D2D1::Ellipse(
                { pillX + (on ? X(62) : X(22)), pillY + Y(21) }, F(16), F(16)), knob.get());
            Text(on ? L"Ativado" : L"Desativado", pillX + X(98), rowY + Y(14),
                 X(150), Y(50), F(26), on ? kGreen : kMuted, true);
        } else {
            Text(L"›", ctlX + ctlW - X(52), rowY + Y(14), X(36), Y(50), F(34),
                 kGoldLight, true, true);
        }
        rowY += rowH;
    }

    // rodapé: dicas de controle
    const float footY = height - Y(64);
    auto hint = [&](float x, const wchar_t* btn, D2D1_COLOR_F btnColor,
                    const wchar_t* label) {
        com_ptr<ID2D1SolidColorBrush> circle;
        m_ctx->CreateSolidColorBrush(btnColor, circle.put());
        m_ctx->FillEllipse(D2D1::Ellipse({ X(x) + F(17), footY + Y(22) }, F(17), F(17)), circle.get());
        Text(btn, X(x), footY, X(34), Y(44), F(24), C(0.05f, 0.05f, 0.05f), true, true);
        Text(label, X(x + 44), footY, X(280), Y(44), F(26), kText);
    };
    hint(70, L"A", kGreen, L"Selecionar");
    hint(330, L"B", C(0.85f, 0.25f, 0.20f), L"Voltar");
    hint(560, L"X", C(0.25f, 0.55f, 0.95f), L"Restaurar Padrões");
    hint(920, L"Y", C(0.95f, 0.80f, 0.20f), L"Ajuda");
    {
        com_ptr<ID2D1SolidColorBrush> pill;
        m_ctx->CreateSolidColorBrush(C(0.55f, 0.55f, 0.55f), pill.put());
        m_ctx->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(X(1150), footY + Y(6), X(1234), footY + Y(40)), 17, 17),
            pill.get());
        Text(L"View", X(1150), footY, X(84), Y(44), F(22),
             C(0.05f, 0.05f, 0.05f), true, true);
        Text(L"Ocultar Menu", X(1246), footY, X(240), Y(44), F(26), kText);
    }
    if (!m_status.empty())
        Text(m_status, X(1150), footY - Y(48), X(420), Y(44), F(24), kGoldLight);
    Text(L"EUROPEAN ASSAULT 1943  ★", width - X(430), footY, X(380), Y(44),
         F(22), kMuted, false, true);

    if (!m_msgLines.empty()) {
        // Painel de log legivel na TV (reclamacao do Cleilton na
        // 0.2.16.0: linhas grandes cortadas a direita e embaixo).
        // Quebra cada linha em trechos que cabem, fonte menor,
        // painel quase tela cheia e rolagem no D-pad cima/baixo.
        const float pw = X(1560), px = (width - pw) / 2;
        const float ph = Y(940), py = (height - ph) / 2;
        const float lh = Y(30);
        const size_t kWrap = 76;  // foto 0.2.24.0: 92 cortava a direita na TV
        std::vector<std::wstring> wrapped;
        for (const auto& line : m_msgLines) {
            if (line.size() <= kWrap) { wrapped.push_back(line); continue; }
            size_t pos = 0;
            while (pos < line.size()) {
                size_t take = std::min(kWrap, line.size() - pos);
                if (pos + take < line.size()) {
                    const size_t sp = line.rfind(L' ', pos + take);
                    if (sp != std::wstring::npos && sp > pos + kWrap / 2)
                        take = sp - pos;
                }
                wrapped.push_back((pos ? L"    " : L"") +
                                  line.substr(pos, take));
                pos += take;
                while (pos < line.size() && line[pos] == L' ') pos++;
            }
        }
        // Linhas fixas (falha) sempre visiveis abaixo do titulo; a
        // rolagem vale so para o restante do log.
        std::vector<std::wstring> pinnedWrapped;
        for (const auto& line : m_msgPinned) {
            size_t pos = 0;
            if (line.empty()) { pinnedWrapped.push_back(line); continue; }
            while (pos < line.size()) {
                size_t take = std::min(kWrap, line.size() - pos);
                if (pos + take < line.size()) {
                    const size_t sp = line.rfind(L' ', pos + take);
                    if (sp != std::wstring::npos && sp > pos + kWrap / 2)
                        take = sp - pos;
                }
                pinnedWrapped.push_back((pos ? L"    " : L"") +
                                        line.substr(pos, take));
                pos += take;
                while (pos < line.size() && line[pos] == L' ') pos++;
            }
        }
        const float pinnedH = lh * static_cast<float>(pinnedWrapped.size());
        const int visible = static_cast<int>((ph - Y(170) - pinnedH) / lh);
        const int maxScroll = std::max(
            0, static_cast<int>(wrapped.size()) - visible);
        m_msgScroll = std::clamp(m_msgScroll, 0, maxScroll);
        Panel(px, py, pw, ph, 0.96f);
        Text(L"★ " + m_msgTitle, px + X(40), py + Y(16), pw - X(80),
             Y(50), F(34), kGoldLight, true);
        float ly = py + Y(78);
        for (const auto& pl : pinnedWrapped) {
            Text(pl, px + X(40), ly, pw - X(80), lh, F(21), kGoldLight);
            ly += lh;
        }
        for (int i = m_msgScroll;
             i < static_cast<int>(wrapped.size()) &&
             i < m_msgScroll + visible; ++i) {
            Text(wrapped[i], px + X(40), ly, pw - X(80), lh, F(21),
                 kText);
            ly += lh;
        }
        Text(maxScroll > 0
                 ? L"↑↓ Rolar   A / B — Fechar"
                 : L"A / B — Fechar",
             px + X(40), py + ph - Y(50), pw - X(80), Y(38), F(22),
             kMuted);
    }

    m_ctx->PopLayer();
    m_ctx->EndDraw();
}

void Menu::ShowMessage(const std::wstring& title,
                       const std::vector<std::wstring>& lines,
                       const std::vector<std::wstring>& pinned) {
    m_hidden = false;
    m_msgTitle = title;
    m_msgLines = lines;
    m_msgPinned = pinned;
    m_msgScroll = 0;
}

} // namespace ea1943

void ea1943::Menu::DrawGameFrame(const uint32_t* pixels, uint32_t w, uint32_t h,
                         float width, float height) {
    if (!m_ctx || !pixels || !w || !h) return;
    m_ctx->BeginDraw();
    m_ctx->Clear(D2D1::ColorF(D2D1::ColorF::Black));
    winrt::com_ptr<ID2D1Bitmap> bmp;
    D2D1_BITMAP_PROPERTIES props{};
    props.pixelFormat = { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE };
    if (SUCCEEDED(m_ctx->CreateBitmap(D2D1::SizeU(w, h), pixels, w * 4, props, bmp.put()))) {
        const float scale = std::min(width / w, height / h);
        const float dw = w * scale, dh = h * scale;
        m_ctx->DrawBitmap(bmp.get(),
            D2D1::RectF((width - dw) / 2, (height - dh) / 2,
                        (width + dw) / 2, (height + dh) / 2),
            1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }
    m_ctx->EndDraw();
}
