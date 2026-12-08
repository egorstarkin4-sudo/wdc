#pragma once
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <vector>
#include <memory>
#include <string>

/**
 * @class ExplorerWinterOverlay
 * @brief Лёгкий нативный GDI+ click-through оверлей (WS_EX_LAYERED | WS_EX_TRANSPARENT)
 * для зимней темы Проводника Windows: падающие PNG-снежинки внутри окна Проводника
 * и новогодняя шапочка в левом верхнем углу. Не использует WebView2 (~1–2 МБ ОЗУ).
 */
class ExplorerWinterOverlay {
public:
    static ExplorerWinterOverlay& Instance();

    void SetEnabled(bool enabled);
    bool IsEnabled() const { return m_enabled; }
    void Shutdown();

private:
    ExplorerWinterOverlay();
    ~ExplorerWinterOverlay();

    struct Snowflake {
        float x = 0.0f;
        float y = 0.0f;
        float size = 14.0f;
        float speedY = 40.0f;
        float driftPhase = 0.0f;
        float driftAmp = 14.0f;
        float driftFreq = 1.2f;
        float rot = 0.0f;
        float rotSpeed = 30.0f;
        float alpha = 0.7f;
    };

    bool EnsureOverlayWindow();
    void LoadAssets();
    std::wstring ResolveAssetPath(const std::wstring& fileName) const;
    HWND FindTargetExplorerWindow() const;
    void ResetSnowflakes(int width, int height);
    void EnsureBackBuffer(int width, int height);
    void ReleaseBackBuffer();
    void OnTick();
    void OnTargetMoved(HWND hWnd);
    void HideOverlay();

    static LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static void CALLBACK LocationWinEventProc(HWINEVENTHOOK, DWORD event, HWND hWnd, LONG idObject, LONG idChild, DWORD, DWORD);

    bool m_enabled = false;
    HWND m_hOverlayWnd = NULL;
    HWND m_lastTargetWnd = NULL;
    bool m_overlayVisible = false;
    HWINEVENTHOOK m_hLocHook = NULL;
    HWINEVENTHOOK m_hForeHook = NULL;
    int m_lastOvX = 0;
    int m_lastOvY = 0;
    int m_lastTargetW = 0;
    int m_lastTargetH = 0;

    std::unique_ptr<Gdiplus::Bitmap> m_hatBmp;
    std::unique_ptr<Gdiplus::Bitmap> m_flakeBmp;
    bool m_assetsLoaded = false;

    // Кэшированный 32-битный ARGB DIB буфер для UpdateLayeredWindow
    HDC m_memDC = NULL;
    HBITMAP m_dibBmp = NULL;
    HBITMAP m_oldBmp = NULL;
    void* m_dibBits = nullptr;
    int m_bufW = 0;
    int m_bufH = 0;

    std::vector<Snowflake> m_flakes;
    int m_snowAreaW = 0;
    int m_snowAreaH = 0;
    ULONGLONG m_lastTickMs = 0;

    static constexpr int PAD_LEFT = 24;
    static constexpr int PAD_TOP = 34;
    static constexpr int PAD_RIGHT = 6;
    static constexpr int PAD_BOTTOM = 6;
    static constexpr UINT_PTR TIMER_ID_WINTER = 4101;
};
