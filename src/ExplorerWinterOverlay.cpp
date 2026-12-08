#include "ExplorerWinterOverlay.h"
#include "Logger.h"
#include <dwmapi.h>
#include <shlwapi.h>
#include <cmath>
#include <cstdlib>
#include <cstring>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shlwapi.lib")

ExplorerWinterOverlay& ExplorerWinterOverlay::Instance() {
    static ExplorerWinterOverlay inst;
    return inst;
}

ExplorerWinterOverlay::ExplorerWinterOverlay() {
}

ExplorerWinterOverlay::~ExplorerWinterOverlay() {
    Shutdown();
}

std::wstring ExplorerWinterOverlay::ResolveAssetPath(const std::wstring& fileName) const {
    WCHAR exePath[MAX_PATH] = { 0 };
    GetModuleFileNameW(NULL, exePath, MAX_PATH);
    PathRemoveFileSpecW(exePath);

    std::wstring candidates[] = {
        std::wstring(exePath) + L"\\web\\assets\\winter\\" + fileName,
        std::wstring(exePath) + L"\\..\\web\\assets\\winter\\" + fileName,
        L"web\\assets\\winter\\" + fileName,
        L"F:\\shedness\\assets\\ui\\" + fileName
    };

    for (const auto& p : candidates) {
        if (PathFileExistsW(p.c_str())) {
            return p;
        }
    }
    return L"";
}

void ExplorerWinterOverlay::LoadAssets() {
    if (m_assetsLoaded) return;
    m_assetsLoaded = true;

    std::wstring hatPath = ResolveAssetPath(L"santa_hat.png");
    if (!hatPath.empty()) {
        auto bmp = std::unique_ptr<Gdiplus::Bitmap>(Gdiplus::Bitmap::FromFile(hatPath.c_str(), FALSE));
        if (bmp && bmp->GetLastStatus() == Gdiplus::Ok) {
            m_hatBmp = std::move(bmp);
            LOG_INFO(L"ExplorerWinterOverlay: загружена шапочка: " + hatPath);
        }
    }

    std::wstring flakePath = ResolveAssetPath(L"snowflake.png");
    if (!flakePath.empty()) {
        auto bmp = std::unique_ptr<Gdiplus::Bitmap>(Gdiplus::Bitmap::FromFile(flakePath.c_str(), FALSE));
        if (bmp && bmp->GetLastStatus() == Gdiplus::Ok) {
            m_flakeBmp = std::move(bmp);
            LOG_INFO(L"ExplorerWinterOverlay: загружена снежинка: " + flakePath);
        }
    }
}

bool ExplorerWinterOverlay::EnsureOverlayWindow() {
    if (m_hOverlayWnd && IsWindow(m_hOverlayWnd)) return true;

    HINSTANCE hInst = GetModuleHandleW(NULL);
    static bool s_registered = false;
    if (!s_registered) {
        WNDCLASSEXW wc = { sizeof(WNDCLASSEXW) };
        wc.lpfnWndProc = ExplorerWinterOverlay::WndProc;
        wc.hInstance = hInst;
        wc.lpszClassName = L"WDC_ExplorerWinterOverlay";
        RegisterClassExW(&wc);
        s_registered = true;
    }

    DWORD exStyle = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    m_hOverlayWnd = CreateWindowExW(
        exStyle,
        L"WDC_ExplorerWinterOverlay",
        L"WDC Winter Overlay",
        WS_POPUP,
        0, 0, 1, 1,
        NULL, NULL, hInst, this
    );

    return (m_hOverlayWnd != NULL);
}

void ExplorerWinterOverlay::SetEnabled(bool enabled) {
    if (m_enabled == enabled) return;
    m_enabled = enabled;

    if (m_enabled) {
        LoadAssets();
        if (EnsureOverlayWindow()) {
            m_lastTickMs = GetTickCount64();
            SetTimer(m_hOverlayWnd, TIMER_ID_WINTER, 16, NULL); // ~60 FPS для плавного снега
            if (!m_hLocHook) {
                m_hLocHook = SetWinEventHook(
                    EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE,
                    NULL, LocationWinEventProc, 0, 0, WINEVENT_OUTOFCONTEXT
                );
            }
            if (!m_hForeHook) {
                m_hForeHook = SetWinEventHook(
                    EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
                    NULL, LocationWinEventProc, 0, 0, WINEVENT_OUTOFCONTEXT
                );
            }
            OnTick();
        }
    } else {
        if (m_hLocHook) {
            UnhookWinEvent(m_hLocHook);
            m_hLocHook = NULL;
        }
        if (m_hForeHook) {
            UnhookWinEvent(m_hForeHook);
            m_hForeHook = NULL;
        }
        if (m_hOverlayWnd && IsWindow(m_hOverlayWnd)) {
            KillTimer(m_hOverlayWnd, TIMER_ID_WINTER);
        }
        HideOverlay();
        ReleaseBackBuffer();
        m_flakes.clear();
    }
}

void ExplorerWinterOverlay::Shutdown() {
    m_enabled = false;
    if (m_hLocHook) {
        UnhookWinEvent(m_hLocHook);
        m_hLocHook = NULL;
    }
    if (m_hForeHook) {
        UnhookWinEvent(m_hForeHook);
        m_hForeHook = NULL;
    }
    if (m_hOverlayWnd && IsWindow(m_hOverlayWnd)) {
        KillTimer(m_hOverlayWnd, TIMER_ID_WINTER);
        DestroyWindow(m_hOverlayWnd);
        m_hOverlayWnd = NULL;
    }
    m_overlayVisible = false;
    ReleaseBackBuffer();
    m_hatBmp.reset();
    m_flakeBmp.reset();
    m_assetsLoaded = false;
}

void ExplorerWinterOverlay::HideOverlay() {
    if (m_hOverlayWnd && m_overlayVisible) {
        ShowWindow(m_hOverlayWnd, SW_HIDE);
        m_overlayVisible = false;
    }
    m_lastTargetWnd = NULL;
}

HWND ExplorerWinterOverlay::FindTargetExplorerWindow() const {
    // 1. Сначала проверяем активное окно (если пользователь работает в Проводнике)
    HWND hFore = GetForegroundWindow();
    if (hFore && IsWindowVisible(hFore) && !IsIconic(hFore)) {
        wchar_t cls[64] = { 0 };
        if (GetClassNameW(hFore, cls, 64) > 0 && _wcsicmp(cls, L"CabinetWClass") == 0) {
            return hFore;
        }
    }

    // 2. Иначе ищем самое верхнее видимое не-свёрнутое окно Проводника в Z-порядке
    HWND hFound = NULL;
    EnumWindows([](HWND hWnd, LPARAM lp) -> BOOL {
        if (!IsWindowVisible(hWnd) || IsIconic(hWnd)) return TRUE;
        int cloaked = 0;
        if (SUCCEEDED(DwmGetWindowAttribute(hWnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0) {
            return TRUE;
        }
        wchar_t cls[64] = { 0 };
        if (GetClassNameW(hWnd, cls, 64) > 0 && _wcsicmp(cls, L"CabinetWClass") == 0) {
            *reinterpret_cast<HWND*>(lp) = hWnd;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&hFound));

    return hFound;
}

void ExplorerWinterOverlay::ResetSnowflakes(int width, int height) {
    m_snowAreaW = width;
    m_snowAreaH = height;
    int count = (std::max)(22, (std::min)(44, (width * height) / 22000));
    m_flakes.resize(static_cast<size_t>(count));

    auto randF = [](float lo, float hi) -> float {
        return lo + (static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX)) * (hi - lo);
    };

    for (auto& f : m_flakes) {
        f.x = randF(12.0f, static_cast<float>((std::max)(24, width - 12)));
        f.y = randF(0.0f, static_cast<float>((std::max)(24, height)));
        f.size = randF(10.0f, 20.0f);
        f.speedY = randF(28.0f, 68.0f);
        f.driftPhase = randF(0.0f, 6.28318f);
        f.driftAmp = randF(10.0f, 26.0f);
        f.driftFreq = randF(0.7f, 1.8f);
        f.rot = randF(0.0f, 360.0f);
        f.rotSpeed = randF(-45.0f, 45.0f);
        f.alpha = randF(0.38f, 0.82f);
    }
}

void ExplorerWinterOverlay::EnsureBackBuffer(int width, int height) {
    if (m_dibBmp && m_bufW == width && m_bufH == height) return;
    ReleaseBackBuffer();

    HDC screenDC = GetDC(NULL);
    m_memDC = CreateCompatibleDC(screenDC);

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height; // top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    m_dibBmp = CreateDIBSection(m_memDC, &bmi, DIB_RGB_COLORS, &m_dibBits, NULL, 0);
    if (m_dibBmp) {
        m_oldBmp = reinterpret_cast<HBITMAP>(SelectObject(m_memDC, m_dibBmp));
        m_bufW = width;
        m_bufH = height;
    }
    ReleaseDC(NULL, screenDC);
}

void ExplorerWinterOverlay::ReleaseBackBuffer() {
    if (m_memDC) {
        if (m_oldBmp) {
            SelectObject(m_memDC, m_oldBmp);
            m_oldBmp = NULL;
        }
        if (m_dibBmp) {
            DeleteObject(m_dibBmp);
            m_dibBmp = NULL;
        }
        DeleteDC(m_memDC);
        m_memDC = NULL;
    }
    m_dibBits = nullptr;
    m_bufW = 0;
    m_bufH = 0;
}

void ExplorerWinterOverlay::OnTick() {
    if (!m_enabled || !m_hOverlayWnd || !IsWindow(m_hOverlayWnd)) return;

    HWND hTarget = FindTargetExplorerWindow();
    if (!hTarget) {
        HideOverlay();
        return;
    }

    RECT rcTarget = {};
    if (FAILED(DwmGetWindowAttribute(hTarget, DWMWA_EXTENDED_FRAME_BOUNDS, &rcTarget, sizeof(rcTarget)))) {
        if (!GetWindowRect(hTarget, &rcTarget)) {
            HideOverlay();
            return;
        }
    }

    int targetW = rcTarget.right - rcTarget.left;
    int targetH = rcTarget.bottom - rcTarget.top;
    if (targetW < 120 || targetH < 120) {
        HideOverlay();
        return;
    }

    int ovX = rcTarget.left - PAD_LEFT;
    int ovY = rcTarget.top - PAD_TOP;
    int ovW = targetW + PAD_LEFT + PAD_RIGHT;
    int ovH = targetH + PAD_TOP + PAD_BOTTOM;
    m_lastOvX = ovX;
    m_lastOvY = ovY;
    m_lastTargetW = targetW;
    m_lastTargetH = targetH;

    if (m_flakes.empty() || std::abs(targetW - m_snowAreaW) > 60 || std::abs(targetH - m_snowAreaH) > 60 || m_lastTargetWnd != hTarget) {
        ResetSnowflakes(targetW, targetH);
        m_lastTargetWnd = hTarget;
    }

    // Шаг физики снежинок
    ULONGLONG now = GetTickCount64();
    float dt = (m_lastTickMs > 0) ? static_cast<float>(now - m_lastTickMs) / 1000.0f : 0.033f;
    if (dt < 0.005f) dt = 0.005f;
    if (dt > 0.08f) dt = 0.08f;
    m_lastTickMs = now;

    for (auto& f : m_flakes) {
        f.y += f.speedY * dt;
        f.driftPhase += f.driftFreq * dt;
        f.rot += f.rotSpeed * dt;
        if (f.y > static_cast<float>(targetH) + f.size) {
            f.y = -f.size;
            f.x = 12.0f + (static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX)) * static_cast<float>((std::max)(24, targetW - 24));
        }
    }

    // Отрисовка в 32-битный ARGB буфер
    EnsureBackBuffer(ovW, ovH);
    if (!m_memDC || !m_dibBits) return;
    std::memset(m_dibBits, 0, static_cast<size_t>(ovW) * static_cast<size_t>(ovH) * 4);

    {
        Gdiplus::Graphics g(m_memDC);
        g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

        // 1. Снежинки строго внутри видимой области окна Проводника
        g.SetClip(Gdiplus::Rect(PAD_LEFT, PAD_TOP, targetW, targetH));

        for (const auto& f : m_flakes) {
            float drawX = static_cast<float>(PAD_LEFT) + f.x + std::sin(f.driftPhase) * f.driftAmp;
            float drawY = static_cast<float>(PAD_TOP) + f.y;

            Gdiplus::GraphicsState st = g.Save();
            g.TranslateTransform(drawX, drawY);
            g.RotateTransform(f.rot);

            if (m_flakeBmp) {
                Gdiplus::ColorMatrix cm = {
                    1, 0, 0, 0, 0,
                    0, 1, 0, 0, 0,
                    0, 0, 1, 0, 0,
                    0, 0, 0, f.alpha, 0,
                    0, 0, 0, 0, 1
                };
                Gdiplus::ImageAttributes ia;
                ia.SetColorMatrix(&cm, Gdiplus::ColorMatrixFlagsDefault, Gdiplus::ColorAdjustTypeBitmap);
                Gdiplus::RectF dst(-f.size * 0.5f, -f.size * 0.5f, f.size, f.size);
                g.DrawImage(m_flakeBmp.get(), dst, 0.0f, 0.0f,
                    static_cast<Gdiplus::REAL>(m_flakeBmp->GetWidth()),
                    static_cast<Gdiplus::REAL>(m_flakeBmp->GetHeight()),
                    Gdiplus::UnitPixel, &ia);
            } else {
                BYTE a = static_cast<BYTE>(f.alpha * 255.0f);
                Gdiplus::SolidBrush br(Gdiplus::Color(a, 240, 248, 255));
                g.FillEllipse(&br, -f.size * 0.25f, -f.size * 0.25f, f.size * 0.5f, f.size * 0.5f);
            }
            g.Restore(st);
        }

        // 2. Новогодняя шапочка в левом верхнем углу окна Проводника (слегка выступает за угол)
        g.ResetClip();
        if (m_hatBmp && m_hatBmp->GetWidth() > 0 && m_hatBmp->GetHeight() > 0) {
            float hatW = 68.0f;
            float hatH = hatW * (static_cast<float>(m_hatBmp->GetHeight()) / static_cast<float>(m_hatBmp->GetWidth()));
            float hatX = static_cast<float>(PAD_LEFT) - 18.0f;
            float hatY = static_cast<float>(PAD_TOP) - 27.0f;
            g.DrawImage(m_hatBmp.get(), Gdiplus::RectF(hatX, hatY, hatW, hatH));
        }
    }

    // Обновляем попиксельно-прозрачное окно
    HDC screenDC = GetDC(NULL);
    POINT ptDst = { ovX, ovY };
    SIZE szDst = { ovW, ovH };
    POINT ptSrc = { 0, 0 };
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(m_hOverlayWnd, screenDC, &ptDst, &szDst, m_memDC, &ptSrc, 0, &bf, ULW_ALPHA);
    ReleaseDC(NULL, screenDC);

    // Ставим оверлей строго непосредственно НАД окном Проводника (чтобы чужие окна поверх Проводника перекрывали и снег)
    HWND hPrev = GetWindow(hTarget, GW_HWNDPREV);
    if (hPrev != m_hOverlayWnd) {
        HWND hInsertAfter = hPrev;
        if (!hInsertAfter || (GetWindowLongPtrW(hInsertAfter, GWL_EXSTYLE) & WS_EX_TOPMOST)) {
            hInsertAfter = HWND_TOP;
        }
        SetWindowPos(m_hOverlayWnd, hInsertAfter, ovX, ovY, ovW, ovH,
            SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
    } else if (!m_overlayVisible) {
        ShowWindow(m_hOverlayWnd, SW_SHOWNOACTIVATE);
    }
    m_overlayVisible = true;
}

void CALLBACK ExplorerWinterOverlay::LocationWinEventProc(HWINEVENTHOOK, DWORD event, HWND hWnd, LONG idObject, LONG idChild, DWORD, DWORD) {
    if (idObject != OBJID_WINDOW || idChild != INDEXID_CONTAINER || !hWnd) return;
    ExplorerWinterOverlay& inst = ExplorerWinterOverlay::Instance();
    if (!inst.m_enabled) return;

    if (event == EVENT_SYSTEM_FOREGROUND) {
        inst.OnTick();
        return;
    }

    if (event == EVENT_OBJECT_LOCATIONCHANGE && hWnd == inst.m_lastTargetWnd) {
        inst.OnTargetMoved(hWnd);
    }
}

void ExplorerWinterOverlay::OnTargetMoved(HWND hWnd) {
    if (!m_enabled || !m_hOverlayWnd || !m_overlayVisible || !hWnd || !IsWindow(hWnd)) return;
    if (IsIconic(hWnd) || !IsWindowVisible(hWnd)) {
        HideOverlay();
        return;
    }

    RECT rcTarget = {};
    if (FAILED(DwmGetWindowAttribute(hWnd, DWMWA_EXTENDED_FRAME_BOUNDS, &rcTarget, sizeof(rcTarget)))) {
        if (!GetWindowRect(hWnd, &rcTarget)) return;
    }

    int targetW = rcTarget.right - rcTarget.left;
    int targetH = rcTarget.bottom - rcTarget.top;
    int ovX = rcTarget.left - PAD_LEFT;
    int ovY = rcTarget.top - PAD_TOP;

    // Если окно просто перетаскивается (размер не менялся) — мгновенно сдвигаем оверлей без перерисовки (0 мс задержка!)
    if (targetW == m_lastTargetW && targetH == m_lastTargetH) {
        if (ovX != m_lastOvX || ovY != m_lastOvY) {
            m_lastOvX = ovX;
            m_lastOvY = ovY;
            SetWindowPos(m_hOverlayWnd, NULL, ovX, ovY, 0, 0,
                SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        }
    } else {
        // Если окно ресайзят — сразу перерисовываем буфер под новый размер
        OnTick();
    }
}

LRESULT CALLBACK ExplorerWinterOverlay::WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_TIMER && wParam == TIMER_ID_WINTER) {
        ExplorerWinterOverlay::Instance().OnTick();
        return 0;
    }
    if (msg == WM_NCHITTEST) {
        return HTTRANSPARENT;
    }
    if (msg == WM_MOUSEACTIVATE) {
        return MA_NOACTIVATE;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}
