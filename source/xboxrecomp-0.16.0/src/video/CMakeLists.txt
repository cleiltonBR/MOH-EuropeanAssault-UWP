# Shared FMV player: Media Foundation decode onto a D3D8 texture.
if(XBOXRECOMP_UWP)
    # Sem janela GDI/desktop no app container: o host UWP e dono da
    # CoreWindow/swap chain; fb_present_uwp.c guarda o estado e converte
    # o frame para o host fazer scanout (docs/UWP_RUNTIME.md).
    add_library(xbox_video STATIC
        video_player.c
        video_pump.c
        fb_present_uwp.c
        screen_fx_uwp.c
    )
else()
    add_library(xbox_video STATIC
        video_player.c
        video_pump.c
        fb_present.c
        war_cursor.c
    )
endif()
target_include_directories(xbox_video PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)
# xbox_input: the windows record keys in its key table (keyboard.c).
# xbox_nv2a: the window scans out the PVIDEO overlay (nv2a_mmio_hook.c).
target_link_libraries(xbox_video PUBLIC xbox_d3d8 xbox_input xbox_nv2a)
if(WIN32)
    if(XBOXRECOMP_UWP)
        # gpu_present/screen_fx sao o apresentador da janela desktop.
        target_link_libraries(xbox_video PUBLIC mfplat mfreadwrite mfuuid mf
                              d3d11 dxgi dxguid windowsapp)
    else()
        # gpu_present.c: the framebuffer window's D3D11 presenter.
        target_sources(xbox_video PRIVATE gpu_present.c screen_fx.c)
        target_link_libraries(xbox_video PUBLIC mfplat mfreadwrite mfuuid mf ole32
                              d3d11 dxgi dxguid d3dcompiler)
    endif()
else()
    # The framebuffer window on POSIX hosts: SDL2, on the process main thread
    # (fb_present_sdl.c), which then also pumps the events the game
    # controllers are read from.
    find_package(SDL2 REQUIRED)
    target_sources(xbox_video PRIVATE fb_present_sdl.c)
    target_link_libraries(xbox_video PUBLIC SDL2::SDL2)
endif()
