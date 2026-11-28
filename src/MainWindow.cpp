#include "MainWindow.h"
#include "AudioDecoder.h"
#include "../res/resource.h"

#include <commdlg.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <shlobj.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace
{
constexpr wchar_t kWindowClassName[] = L"AudioPlayerAppMainWindow";
constexpr wchar_t kAppTitle[] = L"Audio Player";
constexpr UINT_PTR kUiTimerId = 1;
constexpr int kInitialWidth = 760;
constexpr int kInitialHeight = 390;

namespace Theme
{
inline Gdiplus::Color background()      { return { 255, 0x18, 0x18, 0x20 }; }
inline Gdiplus::Color panelBg()         { return { 255, 0x22, 0x22, 0x2c }; }
inline Gdiplus::Color panelBorder()     { return { 255, 0x32, 0x32, 0x3e }; }
inline Gdiplus::Color buttonDefault()   { return { 255, 0x32, 0x34, 0x40 }; }
inline Gdiplus::Color buttonLoopOff()   { return { 255, 0x3a, 0x3a, 0x44 }; }
inline Gdiplus::Color buttonLoopOn()    { return { 255, 0x2e, 0x7d, 0x32 }; }
inline Gdiplus::Color buttonDisabled()  { return { 255, 0x26, 0x26, 0x30 }; }
inline Gdiplus::Color accent()          { return { 255, 0x00, 0xb4, 0xd8 }; }
inline Gdiplus::Color accentBright()    { return { 255, 0x00, 0xf0, 0xff }; }
inline Gdiplus::Color playedOverlay()   { return { 0x22, 0x00, 0xb4, 0xd8 }; }
inline Gdiplus::Color dropOverlayBg()   { return { 0xee, 0x16, 0x1b, 0x22 }; }
inline Gdiplus::Color dropAccent()      { return { 255, 0x00, 0xe5, 0xff }; }
inline Gdiplus::Color textPrimary()     { return { 255, 0xf0, 0xf0, 0xf5 }; }
inline Gdiplus::Color textSecondary()   { return { 255, 0xd0, 0xd0, 0xd8 }; }
inline Gdiplus::Color textMuted()       { return { 255, 0x90, 0x90, 0x9e }; }
inline Gdiplus::Color textDisabled()    { return { 255, 0x70, 0x70, 0x80 }; }
inline Gdiplus::Color textTime()        { return { 255, 0x00, 0xff, 0xff }; }
} // namespace Theme

std::wstring getDefaultMusicFolder()
{
    PWSTR path = nullptr;
    std::wstring result;
    if (SUCCEEDED (SHGetKnownFolderPath (FOLDERID_Music, 0, nullptr, &path)) && path != nullptr)
    {
        result = path;
        CoTaskMemFree (path);
    }
    return result;
}

std::wstring getParentDirectory (const std::wstring& path)
{
    const size_t pos = path.find_last_of (L"\\/");
    return (pos == std::wstring::npos) ? std::wstring {} : path.substr (0, pos);
}

std::wstring getFileNameOnly (const std::wstring& path)
{
    const size_t pos = path.find_last_of (L"\\/");
    return (pos == std::wstring::npos) ? path : path.substr (pos + 1);
}

void addRoundedRectPath (Gdiplus::GraphicsPath& path, const Gdiplus::RectF& r, float radius)
{
    const float d = std::min ({ radius * 2.0f, r.Width, r.Height });
    if (d <= 0.0f)
    {
        path.AddRectangle (r);
        return;
    }
    path.AddArc (r.X, r.Y, d, d, 180.0f, 90.0f);
    path.AddArc (r.X + r.Width - d, r.Y, d, d, 270.0f, 90.0f);
    path.AddArc (r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.0f, 90.0f);
    path.AddArc (r.X, r.Y + r.Height - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

Gdiplus::Color adjustBrightness (Gdiplus::Color c, int delta)
{
    auto clampByte = [] (int v) -> BYTE { return static_cast<BYTE> (std::clamp (v, 0, 255)); };
    return Gdiplus::Color (c.GetA(), clampByte (c.GetR() + delta), clampByte (c.GetG() + delta), clampByte (c.GetB() + delta));
}

void drawSlider (Gdiplus::Graphics& g, float x, float y, float w, float h, float ratio, bool enabled)
{
    const float cy = y + h * 0.5f;
    constexpr float kTrackH = 5.0f;
    constexpr float kPadX = 7.0f;
    const float trackW = std::max (10.0f, w - 2.0f * kPadX);
    const float tx = x + kPadX;
    const float clamped = std::clamp (ratio, 0.0f, 1.0f);

    Gdiplus::GraphicsPath bgPath;
    addRoundedRectPath (bgPath, Gdiplus::RectF (tx, cy - kTrackH * 0.5f, trackW, kTrackH), 2.5f);
    Gdiplus::SolidBrush trackBg (Gdiplus::Color (255, 0x30, 0x30, 0x3c));
    g.FillPath (&trackBg, &bgPath);

    const float fillW = trackW * clamped;
    if (fillW > 1.0f)
    {
        Gdiplus::GraphicsPath fillPath;
        addRoundedRectPath (fillPath, Gdiplus::RectF (tx, cy - kTrackH * 0.5f, fillW, kTrackH), 2.5f);
        Gdiplus::SolidBrush fillBrush (enabled ? Theme::accent() : Gdiplus::Color (255, 0x48, 0x48, 0x56));
        g.FillPath (&fillBrush, &fillPath);
    }

    const float thumbX = tx + fillW;
    constexpr float kThumbR = 6.5f;
    Gdiplus::SolidBrush thumbBrush (enabled ? Theme::accentBright() : Gdiplus::Color (255, 0x60, 0x60, 0x6e));
    g.FillEllipse (&thumbBrush, thumbX - kThumbR, cy - kThumbR, kThumbR * 2.0f, kThumbR * 2.0f);
}
} // namespace

class MainWindow::DropTarget final : public IDropTarget
{
public:
    explicit DropTarget (MainWindow* owner) : owner_ (owner) {}

    ULONG STDMETHODCALLTYPE AddRef() override { return ++refCount_; }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG count = --refCount_;
        if (count == 0)
            delete this;
        return count;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface (REFIID riid, void** ppvObject) override
    {
        if (ppvObject == nullptr)
            return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IDropTarget)
        {
            *ppvObject = static_cast<IDropTarget*> (this);
            AddRef();
            return S_OK;
        }
        *ppvObject = nullptr;
        return E_NOINTERFACE;
    }

    HRESULT STDMETHODCALLTYPE DragEnter (IDataObject* pDataObj, DWORD, POINTL, DWORD* pdwEffect) override
    {
        interested_ = (owner_ != nullptr) && owner_->acceptsDropData (pDataObj);
        if (owner_ != nullptr)
            owner_->onDragEnter (interested_);
        if (pdwEffect != nullptr)
            *pdwEffect = interested_ ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DragOver (DWORD, POINTL, DWORD* pdwEffect) override
    {
        if (pdwEffect != nullptr)
            *pdwEffect = interested_ ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DragLeave() override
    {
        interested_ = false;
        if (owner_ != nullptr)
            owner_->onDragLeave();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Drop (IDataObject* pDataObj, DWORD, POINTL, DWORD* pdwEffect) override
    {
        const bool wasInterested = interested_;
        interested_ = false;
        if (owner_ != nullptr)
        {
            owner_->onDragLeave();
            if (wasInterested)
                owner_->onDropFiles (MainWindow::extractDropPaths (pDataObj));
        }
        if (pdwEffect != nullptr)
            *pdwEffect = wasInterested ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }

private:
    MainWindow* owner_ = nullptr;
    ULONG refCount_ = 1;
    bool interested_ = false;
};

MainWindow::MainWindow (HINSTANCE hInstance)
    : hInstance_ (hInstance)
{
    lastMediaFolder_ = getDefaultMusicFolder();
}

MainWindow::~MainWindow()
{
    engine_.shutdown();
    if (hwnd_ != nullptr && dropTarget_ != nullptr)
    {
        RevokeDragDrop (hwnd_);
        dropTarget_->Release();
        dropTarget_ = nullptr;
    }
}

bool MainWindow::create (int nCmdShow)
{
    HICON hIconBig = static_cast<HICON> (LoadImageW (hInstance_, MAKEINTRESOURCEW (IDI_APP_ICON), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR));
    HICON hIconSmall = static_cast<HICON> (LoadImageW (hInstance_, MAKEINTRESOURCEW (IDI_APP_ICON), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));

    WNDCLASSEXW wc {};
    wc.cbSize = sizeof (WNDCLASSEXW);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &MainWindow::windowProc;
    wc.hInstance = hInstance_;
    wc.hCursor = LoadCursorW (nullptr, reinterpret_cast<LPCWSTR> (IDC_ARROW));
    wc.hIcon = hIconBig;
    wc.hIconSm = hIconSmall;
    wc.lpszClassName = kWindowClassName;

    if (! RegisterClassExW (&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;

    RECT wr { 0, 0, kInitialWidth, kInitialHeight };
    const DWORD style = WS_OVERLAPPEDWINDOW;
    AdjustWindowRectEx (&wr, style, FALSE, 0);

    const int winW = wr.right - wr.left;
    const int winH = wr.bottom - wr.top;
    const int posX = std::max (0, (GetSystemMetrics (SM_CXSCREEN) - winW) / 2);
    const int posY = std::max (0, (GetSystemMetrics (SM_CYSCREEN) - winH) / 2);

    hwnd_ = CreateWindowExW (
        0, kWindowClassName, kAppTitle, style,
        posX, posY, winW, winH,
        nullptr, nullptr, hInstance_, this);

    if (hwnd_ == nullptr)
        return false;

    engine_.setNotifyWindow (hwnd_);

    dropTarget_ = new DropTarget (this);
    RegisterDragDrop (hwnd_, dropTarget_);

    SetTimer (hwnd_, kUiTimerId, 33, nullptr); // ~30 FPS UI refresh
    ShowWindow (hwnd_, nCmdShow);
    UpdateWindow (hwnd_);
    SetFocus (hwnd_);
    return true;
}

LRESULT CALLBACK MainWindow::windowProc (HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    MainWindow* self = nullptr;
    if (msg == WM_NCCREATE)
    {
        auto* cs = reinterpret_cast<CREATESTRUCTW*> (lParam);
        self = static_cast<MainWindow*> (cs->lpCreateParams);
        SetWindowLongPtrW (hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR> (self));
        if (self != nullptr)
            self->hwnd_ = hwnd;
    }
    else
    {
        self = reinterpret_cast<MainWindow*> (GetWindowLongPtrW (hwnd, GWLP_USERDATA));
    }

    if (self != nullptr)
        return self->handleMessage (msg, wParam, lParam);

    return DefWindowProcW (hwnd, msg, wParam, lParam);
}

LRESULT MainWindow::handleMessage (UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_GETMINMAXINFO:
    {
        auto* mmi = reinterpret_cast<MINMAXINFO*> (lParam);
        mmi->ptMinTrackSize.x = 640;
        mmi->ptMinTrackSize.y = 300;
        return 0;
    }
    case WM_SIZE:
        updateLayout();
        rebuildWaveformCache();
        InvalidateRect (hwnd_, nullptr, FALSE);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
    {
        PAINTSTRUCT ps {};
        HDC hdc = BeginPaint (hwnd_, &ps);
        paint (hdc);
        EndPaint (hwnd_, &ps);
        return 0;
    }
    case WM_TIMER:
        if (wParam == kUiTimerId)
            InvalidateRect (hwnd_, nullptr, FALSE);
        return 0;
    case WM_APP_PLAYBACK_FINISHED:
        engine_.stop();
        InvalidateRect (hwnd_, nullptr, FALSE);
        return 0;
    case WM_KEYDOWN:
        return handleKeyDown (wParam);
    case WM_MOUSEWHEEL:
        if (const int delta = GET_WHEEL_DELTA_WPARAM (wParam); delta != 0)
        {
            engine_.setVolume (engine_.getVolume() + (delta > 0 ? 0.05f : -0.05f));
            InvalidateRect (hwnd_, nullptr, FALSE);
        }
        return 0;
    case WM_MOUSEMOVE:
        handleMouseMove (static_cast<float> (GET_X_LPARAM (lParam)), static_cast<float> (GET_Y_LPARAM (lParam)));
        return 0;
    case WM_MOUSELEAVE:
        if (hoveredBtn_ != ButtonId::None)
        {
            hoveredBtn_ = ButtonId::None;
            InvalidateRect (hwnd_, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONDOWN:
        handleMouseDown (static_cast<float> (GET_X_LPARAM (lParam)), static_cast<float> (GET_Y_LPARAM (lParam)));
        return 0;
    case WM_LBUTTONUP:
        handleMouseUp (static_cast<float> (GET_X_LPARAM (lParam)), static_cast<float> (GET_Y_LPARAM (lParam)));
        return 0;
    case WM_DESTROY:
        KillTimer (hwnd_, kUiTimerId);
        engine_.shutdown();
        if (dropTarget_ != nullptr)
        {
            RevokeDragDrop (hwnd_);
            dropTarget_->Release();
            dropTarget_ = nullptr;
        }
        PostQuitMessage (0);
        return 0;
    }

    return DefWindowProcW (hwnd_, msg, wParam, lParam);
}

LRESULT MainWindow::handleKeyDown (WPARAM wParam)
{
    if (wParam == VK_SPACE)
    {
        onPlayPauseClicked();
        return 0;
    }
    if (wParam == 'O')
    {
        onOpenClicked();
        return 0;
    }
    if (wParam == 'L')
    {
        onLoopClicked();
        return 0;
    }
    return DefWindowProcW (hwnd_, WM_KEYDOWN, wParam, 0);
}

MainWindow::ButtonId MainWindow::hitTestButton (float mx, float my) const noexcept
{
    if (openBtnRect_.contains (mx, my))
        return ButtonId::Open;
    if (playBtnRect_.contains (mx, my) && engine_.hasAudio())
        return ButtonId::PlayPause;
    if (stopBtnRect_.contains (mx, my) && engine_.hasAudio())
        return ButtonId::Stop;
    if (loopBtnRect_.contains (mx, my))
        return ButtonId::Loop;
    return ButtonId::None;
}

void MainWindow::handleMouseMove (float mx, float my)
{
    if (activeDrag_ == DragTarget::SeekBar)
    {
        seekToX (mx, seekBarRect_);
        return;
    }
    if (activeDrag_ == DragTarget::Waveform)
    {
        seekToX (mx, waveformRect_);
        return;
    }
    if (activeDrag_ == DragTarget::VolumeSlider)
    {
        setVolumeFromX (mx);
        return;
    }

    const ButtonId newHover = hitTestButton (mx, my);
    if (newHover != hoveredBtn_)
    {
        hoveredBtn_ = newHover;
        InvalidateRect (hwnd_, nullptr, FALSE);
    }

    TRACKMOUSEEVENT tme { sizeof (TRACKMOUSEEVENT), TME_LEAVE, hwnd_, 0 };
    TrackMouseEvent (&tme);
}

void MainWindow::handleMouseDown (float mx, float my)
{
    SetFocus (hwnd_);

    if (const ButtonId btn = hitTestButton (mx, my); btn != ButtonId::None)
    {
        pressedBtn_ = btn;
        SetCapture (hwnd_);
        InvalidateRect (hwnd_, nullptr, FALSE);
        return;
    }

    if (seekBarRect_.contains (mx, my) && engine_.hasAudio())
    {
        activeDrag_ = DragTarget::SeekBar;
        SetCapture (hwnd_);
        seekToX (mx, seekBarRect_);
    }
    else if (volumeBarRect_.contains (mx, my))
    {
        activeDrag_ = DragTarget::VolumeSlider;
        SetCapture (hwnd_);
        setVolumeFromX (mx);
    }
    else if (mx >= waveformRect_.x && mx <= (waveformRect_.x + waveformRect_.w)
             && my >= (waveformRect_.y - 5.0f) && my <= (waveformRect_.y + waveformRect_.h + 5.0f)
             && engine_.hasAudio())
    {
        activeDrag_ = DragTarget::Waveform;
        SetCapture (hwnd_);
        seekToX (mx, waveformRect_);
    }
}

void MainWindow::handleMouseUp (float mx, float my)
{
    if (activeDrag_ != DragTarget::None)
    {
        activeDrag_ = DragTarget::None;
        ReleaseCapture();
        InvalidateRect (hwnd_, nullptr, FALSE);
        return;
    }

    if (pressedBtn_ == ButtonId::None)
        return;

    const ButtonId released = pressedBtn_;
    pressedBtn_ = ButtonId::None;
    ReleaseCapture();

    if (hitTestButton (mx, my) == released)
    {
        switch (released)
        {
        case ButtonId::Open:      onOpenClicked(); break;
        case ButtonId::PlayPause: onPlayPauseClicked(); break;
        case ButtonId::Stop:      onStopClicked(); break;
        case ButtonId::Loop:      onLoopClicked(); break;
        case ButtonId::None:      break;
        }
    }

    InvalidateRect (hwnd_, nullptr, FALSE);
}

void MainWindow::updateLayout()
{
    RECT rc {};
    GetClientRect (hwnd_, &rc);
    const float width = static_cast<float> (rc.right - rc.left);
    const float height = static_cast<float> (rc.bottom - rc.top);

    constexpr float kPad = 20.0f;
    constexpr float kRowH = 36.0f;
    float x = kPad;
    float y = kPad;

    openBtnRect_ = { x, y, 110.0f, kRowH };
    x += 120.0f;

    playBtnRect_ = { x, y, 85.0f, kRowH };
    x += 93.0f;

    stopBtnRect_ = { x, y, 85.0f, kRowH };
    x += 93.0f;

    loopBtnRect_ = { x, y, 100.0f, kRowH };
    x += 120.0f;

    volumeLabelRect_ = { x, y, 60.0f, kRowH };
    x += 60.0f;

    const float rightLimit = std::max (x + 80.0f, width - kPad);
    const float volTotalW = std::min (220.0f, rightLimit - x);
    constexpr float kVolTextW = 55.0f;
    volumeBarRect_ = { x, y, std::max (40.0f, volTotalW - kVolTextW - 6.0f), kRowH };
    volumeTextRect_ = { volumeBarRect_.x + volumeBarRect_.w + 6.0f, y + 6.0f, kVolTextW, 24.0f };

    y += kRowH + 14.0f;

    constexpr float kSeekH = 26.0f;
    constexpr float kTimeW = 110.0f;
    const float contentW = std::max (100.0f, width - 2.0f * kPad);
    timeLabelRect_ = { kPad + contentW - kTimeW, y, kTimeW, kSeekH };
    seekBarRect_ = { kPad, y, std::max (60.0f, contentW - kTimeW - 10.0f), kSeekH };

    y += kSeekH + 12.0f;
    waveformRect_ = { kPad, y, contentW, std::max (60.0f, height - kPad - y) };
}

void MainWindow::rebuildWaveformCache()
{
    const int targetW = std::max (1, static_cast<int> (waveformRect_.w) - 8);
    if (! engine_.hasAudio())
    {
        waveformPeaks_.clear();
        cachedWaveformWidth_ = 0;
        return;
    }

    if (targetW != cachedWaveformWidth_ || waveformPeaks_.empty())
    {
        waveformPeaks_ = engine_.getAudioData().buildWaveformPeaks (targetW);
        cachedWaveformWidth_ = targetW;
    }
}

void MainWindow::drawControlsRow (Gdiplus::Graphics& g) const
{
    Gdiplus::FontFamily fontFamily (L"Segoe UI");
    Gdiplus::Font btnFont (&fontFamily, 13.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font infoFont (&fontFamily, 14.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

    Gdiplus::StringFormat centerFmt;
    centerFmt.SetAlignment (Gdiplus::StringAlignmentCenter);
    centerFmt.SetLineAlignment (Gdiplus::StringAlignmentCenter);

    Gdiplus::StringFormat leftFmt;
    leftFmt.SetAlignment (Gdiplus::StringAlignmentNear);
    leftFmt.SetLineAlignment (Gdiplus::StringAlignmentCenter);

    auto drawButton = [&] (const RectF& rect, const wchar_t* text, ButtonId id, bool enabled, Gdiplus::Color baseCol) {
        Gdiplus::Color bg = enabled ? baseCol : Theme::buttonDisabled();
        if (enabled && pressedBtn_ == id)
            bg = adjustBrightness (baseCol, -18);
        else if (enabled && hoveredBtn_ == id)
            bg = adjustBrightness (baseCol, 18);

        Gdiplus::GraphicsPath path;
        const Gdiplus::RectF r (rect.x, rect.y, rect.w, rect.h);
        addRoundedRectPath (path, r, 5.0f);

        Gdiplus::SolidBrush fillBrush (bg);
        g.FillPath (&fillBrush, &path);

        Gdiplus::Pen borderPen (enabled ? Gdiplus::Color (255, 0x4a, 0x4a, 0x58) : Gdiplus::Color (255, 0x30, 0x30, 0x3c), 1.0f);
        g.DrawPath (&borderPen, &path);

        Gdiplus::SolidBrush textBrush (enabled ? Theme::textPrimary() : Theme::textDisabled());
        g.DrawString (text, -1, &btnFont, r, &centerFmt, &textBrush);
    };

    const bool hasAudio = engine_.hasAudio();
    const bool isPlaying = (engine_.getState() == AudioEngine::TransportState::Playing);
    const bool isLooping = engine_.isLooping();

    drawButton (openBtnRect_, L"Open File...", ButtonId::Open, true, Theme::buttonDefault());
    drawButton (playBtnRect_, isPlaying ? L"Pause" : L"Play", ButtonId::PlayPause, hasAudio, Theme::buttonDefault());
    drawButton (stopBtnRect_, L"Stop", ButtonId::Stop, hasAudio, Theme::buttonDefault());
    drawButton (loopBtnRect_, isLooping ? L"Loop: ON" : L"Loop: OFF", ButtonId::Loop, true,
                isLooping ? Theme::buttonLoopOn() : Theme::buttonLoopOff());

    Gdiplus::SolidBrush lightGreyBrush (Theme::textSecondary());
    g.DrawString (L"Volume:", -1, &infoFont,
                  Gdiplus::RectF (volumeLabelRect_.x, volumeLabelRect_.y, volumeLabelRect_.w, volumeLabelRect_.h),
                  &leftFmt, &lightGreyBrush);

    const float vol = engine_.getVolume();
    drawSlider (g, volumeBarRect_.x, volumeBarRect_.y, volumeBarRect_.w, volumeBarRect_.h, vol, true);

    Gdiplus::GraphicsPath boxPath;
    const Gdiplus::RectF vt (volumeTextRect_.x, volumeTextRect_.y, volumeTextRect_.w, volumeTextRect_.h);
    addRoundedRectPath (boxPath, vt, 4.0f);
    Gdiplus::SolidBrush boxBg (Theme::panelBg());
    Gdiplus::Pen boxBorder (Gdiplus::Color (255, 0x3a, 0x3a, 0x48), 1.0f);
    g.FillPath (&boxBg, &boxPath);
    g.DrawPath (&boxBorder, &boxPath);

    wchar_t volBuf[32] {};
    std::swprintf (volBuf, 32, L"%d %%", static_cast<int> (std::lround (vol * 100.0f)));
    g.DrawString (volBuf, -1, &btnFont, vt, &centerFmt, &lightGreyBrush);
}

void MainWindow::drawSeekRow (Gdiplus::Graphics& g) const
{
    const bool hasAudio = engine_.hasAudio();
    const double duration = engine_.getDurationSeconds();
    const double position = engine_.getPositionSeconds();
    const float progress = (hasAudio && duration > 0.0) ? static_cast<float> (std::clamp (position / duration, 0.0, 1.0)) : 0.0f;

    drawSlider (g, seekBarRect_.x, seekBarRect_.y, seekBarRect_.w, seekBarRect_.h, progress, hasAudio);

    Gdiplus::FontFamily fontFamily (L"Segoe UI");
    Gdiplus::Font infoFont (&fontFamily, 14.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::StringFormat centerFmt;
    centerFmt.SetAlignment (Gdiplus::StringAlignmentCenter);
    centerFmt.SetLineAlignment (Gdiplus::StringAlignmentCenter);

    const std::wstring timeStr = formatTime (position) + L" / " + formatTime (duration);
    Gdiplus::SolidBrush cyanBrush (Theme::textTime());
    g.DrawString (timeStr.c_str(), -1, &infoFont,
                  Gdiplus::RectF (timeLabelRect_.x, timeLabelRect_.y, timeLabelRect_.w, timeLabelRect_.h),
                  &centerFmt, &cyanBrush);
}

void MainWindow::drawWaveformPanel (Gdiplus::Graphics& g, Gdiplus::GraphicsPath& outPanelPath) const
{
    const Gdiplus::RectF wfRect (waveformRect_.x, waveformRect_.y, waveformRect_.w, waveformRect_.h);
    addRoundedRectPath (outPanelPath, wfRect, 6.0f);

    Gdiplus::SolidBrush wfBg (Theme::panelBg());
    Gdiplus::Pen wfBorder (Theme::panelBorder(), 1.0f);
    g.FillPath (&wfBg, &outPanelPath);
    g.DrawPath (&wfBorder, &outPanelPath);

    if (! engine_.hasAudio() || waveformPeaks_.empty())
    {
        Gdiplus::FontFamily fontFamily (L"Segoe UI");
        Gdiplus::Font infoFont (&fontFamily, 14.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::StringFormat centerFmt;
        centerFmt.SetAlignment (Gdiplus::StringAlignmentCenter);
        centerFmt.SetLineAlignment (Gdiplus::StringAlignmentCenter);

        Gdiplus::SolidBrush greyBrush (Theme::textMuted());
        g.DrawString (L"No Audio File Loaded (Drag & Drop file here, press 'O', or click Open)", -1,
                      &infoFont, wfRect, &centerFmt, &greyBrush);
        return;
    }

    const float innerX = waveformRect_.x + 4.0f;
    const float innerY = waveformRect_.y + 4.0f;
    const float innerW = std::max (1.0f, waveformRect_.w - 8.0f);
    const float innerH = std::max (1.0f, waveformRect_.h - 8.0f);
    const float midY = innerY + innerH * 0.5f;
    const float halfH = innerH * 0.46f;

    Gdiplus::Pen wavePen (Theme::accent(), 1.0f);
    const int count = static_cast<int> (waveformPeaks_.size());
    for (int i = 0; i < count; ++i)
    {
        const float px = innerX + (static_cast<float> (i) / static_cast<float> (count)) * innerW;
        const float yTop = midY - waveformPeaks_[static_cast<size_t> (i)].second * halfH;
        const float yBot = midY - waveformPeaks_[static_cast<size_t> (i)].first * halfH;
        g.DrawLine (&wavePen, px, yTop, px, std::max (yTop + 1.0f, yBot));
    }

    const double duration = engine_.getDurationSeconds();
    if (duration > 0.0)
    {
        const float progress = static_cast<float> (std::clamp (engine_.getPositionSeconds() / duration, 0.0, 1.0));
        const float playedW = progress * waveformRect_.w;

        Gdiplus::SolidBrush playedTint (Theme::playedOverlay());
        g.FillRectangle (&playedTint, waveformRect_.x, waveformRect_.y, playedW, waveformRect_.h);

        const float curX = waveformRect_.x + playedW;
        Gdiplus::Pen playheadPen (Gdiplus::Color (255, 0xff, 0xff, 0xff), 2.0f);
        g.DrawLine (&playheadPen, curX, waveformRect_.y, curX, waveformRect_.y + waveformRect_.h);

        Gdiplus::SolidBrush handleBrush (Theme::accentBright());
        g.FillEllipse (&handleBrush, curX - 4.0f, waveformRect_.y + 2.0f, 8.0f, 8.0f);
    }
}

void MainWindow::drawDropOverlay (Gdiplus::Graphics& g, const Gdiplus::GraphicsPath& panelPath) const
{
    Gdiplus::SolidBrush overlayBrush (Theme::dropOverlayBg());
    g.FillPath (&overlayBrush, &panelPath);

    const Gdiplus::RectF wfRect (waveformRect_.x, waveformRect_.y, waveformRect_.w, waveformRect_.h);
    Gdiplus::GraphicsPath dashedPath;
    addRoundedRectPath (dashedPath, Gdiplus::RectF (wfRect.X + 3.0f, wfRect.Y + 3.0f, wfRect.Width - 6.0f, wfRect.Height - 6.0f), 6.0f);

    Gdiplus::Pen dashedPen (Theme::dropAccent(), 2.0f);
    constexpr Gdiplus::REAL kDashes[] = { 8.0f, 4.0f };
    dashedPen.SetDashPattern (kDashes, 2);
    g.DrawPath (&dashedPen, &dashedPath);

    Gdiplus::FontFamily fontFamily (L"Segoe UI");
    Gdiplus::Font boldFont (&fontFamily, 16.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::StringFormat centerFmt;
    centerFmt.SetAlignment (Gdiplus::StringAlignmentCenter);
    centerFmt.SetLineAlignment (Gdiplus::StringAlignmentCenter);

    Gdiplus::SolidBrush dropTextBrush (Theme::dropAccent());
    g.DrawString (L"Drop audio file here to start playing", -1, &boldFont, wfRect, &centerFmt, &dropTextBrush);
}

void MainWindow::paint (HDC hdc)
{
    RECT rc {};
    GetClientRect (hwnd_, &rc);
    const int w = std::max (1, static_cast<int> (rc.right - rc.left));
    const int h = std::max (1, static_cast<int> (rc.bottom - rc.top));

    HDC memDC = CreateCompatibleDC (hdc);
    HBITMAP memBmp = CreateCompatibleBitmap (hdc, w, h);
    HGDIOBJ oldBmp = SelectObject (memDC, memBmp);

    {
        Gdiplus::Graphics g (memDC);
        g.SetSmoothingMode (Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint (Gdiplus::TextRenderingHintClearTypeGridFit);
        g.Clear (Theme::background());

        drawControlsRow (g);
        drawSeekRow (g);

        Gdiplus::GraphicsPath panelPath;
        drawWaveformPanel (g, panelPath);
        if (isDragOver_)
            drawDropOverlay (g, panelPath);
    }

    BitBlt (hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
    SelectObject (memDC, oldBmp);
    DeleteObject (memBmp);
    DeleteDC (memDC);
}

void MainWindow::onOpenClicked()
{
    wchar_t fileBuf[4096] {};
    OPENFILENAMEW ofn {};
    ofn.lStructSize = sizeof (ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"Audio Files (*.wav;*.mp3;*.flac;*.aac;*.m4a;*.ogg;*.aif;*.aiff;*.wma)\0"
                      L"*.wav;*.mp3;*.flac;*.aac;*.m4a;*.ogg;*.aif;*.aiff;*.wma\0"
                      L"All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = static_cast<DWORD> (sizeof (fileBuf) / sizeof (wchar_t));
    ofn.lpstrInitialDir = lastMediaFolder_.empty() ? nullptr : lastMediaFolder_.c_str();
    ofn.lpstrTitle = L"Select Audio File...";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER;

    if (GetOpenFileNameW (&ofn))
    {
        const std::wstring selected (fileBuf);
        lastMediaFolder_ = getParentDirectory (selected);
        loadFile (selected);
    }
    SetFocus (hwnd_);
}

void MainWindow::onPlayPauseClicked()
{
    if (! engine_.hasAudio())
        return;

    if (engine_.getState() == AudioEngine::TransportState::Playing)
        engine_.pause();
    else
        engine_.play();

    InvalidateRect (hwnd_, nullptr, FALSE);
}

void MainWindow::onStopClicked()
{
    if (! engine_.hasAudio())
        return;

    engine_.stop();
    InvalidateRect (hwnd_, nullptr, FALSE);
}

void MainWindow::onLoopClicked()
{
    engine_.setLooping (! engine_.isLooping());
    InvalidateRect (hwnd_, nullptr, FALSE);
}

void MainWindow::seekToX (float x, const RectF& bar)
{
    const double duration = engine_.getDurationSeconds();
    if (duration <= 0.0 || bar.w <= 0.0f)
        return;

    const double ratio = std::clamp (static_cast<double> (x - bar.x) / static_cast<double> (bar.w), 0.0, 1.0);
    engine_.setPositionSeconds (ratio * duration);
    InvalidateRect (hwnd_, nullptr, FALSE);
}

void MainWindow::setVolumeFromX (float x)
{
    constexpr float kPadX = 7.0f;
    const float trackW = std::max (1.0f, volumeBarRect_.w - 2.0f * kPadX);
    const float ratio = std::clamp ((x - (volumeBarRect_.x + kPadX)) / trackW, 0.0f, 1.0f);
    engine_.setVolume (ratio);
    InvalidateRect (hwnd_, nullptr, FALSE);
}

void MainWindow::updateWindowTitle (const std::wstring& fileName)
{
    currentFileName_ = fileName;
    const std::wstring title = fileName.empty() ? kAppTitle : (std::wstring (kAppTitle) + L" - " + fileName);
    SetWindowTextW (hwnd_, title.c_str());
}

void MainWindow::loadFile (const std::wstring& filePath)
{
    AudioBufferData decoded;
    std::string err;
    if (! decodeAudioFile (filePath, decoded, &err))
    {
        const std::wstring msg = L"Unable to decode audio file:\n" + filePath;
        MessageBoxW (hwnd_, msg.c_str(), L"Audio Load Error", MB_OK | MB_ICONWARNING);
        return;
    }

    if (const std::wstring parent = getParentDirectory (filePath); ! parent.empty())
        lastMediaFolder_ = parent;

    if (! engine_.loadAudio (std::move (decoded)))
        return;

    cachedWaveformWidth_ = 0;
    rebuildWaveformCache();

    engine_.play();
    updateWindowTitle (getFileNameOnly (filePath));
    InvalidateRect (hwnd_, nullptr, FALSE);
}

std::vector<std::wstring> MainWindow::extractDropPaths (IDataObject* dataObj)
{
    std::vector<std::wstring> paths;
    if (dataObj == nullptr)
        return paths;

    FORMATETC fmt { CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    STGMEDIUM stg {};
    if (FAILED (dataObj->GetData (&fmt, &stg)))
        return paths;

    if (HDROP hDrop = static_cast<HDROP> (GlobalLock (stg.hGlobal)); hDrop != nullptr)
    {
        const UINT count = DragQueryFileW (hDrop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < count; ++i)
        {
            const UINT len = DragQueryFileW (hDrop, i, nullptr, 0);
            if (len > 0)
            {
                std::wstring path (len, L'\0');
                DragQueryFileW (hDrop, i, path.data(), len + 1);
                paths.push_back (std::move (path));
            }
        }
        GlobalUnlock (stg.hGlobal);
    }
    ReleaseStgMedium (&stg);
    return paths;
}

bool MainWindow::acceptsDropData (IDataObject* dataObj) const
{
    for (const auto& path : extractDropPaths (dataObj))
    {
        const DWORD attrs = GetFileAttributesW (path.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES)
            continue;
        if ((attrs & FILE_ATTRIBUTE_DIRECTORY) || isSupportedAudioExtension (getLowerExtension (path)))
            return true;
    }
    return false;
}

void MainWindow::onDragEnter (bool interested)
{
    isDragOver_ = interested;
    InvalidateRect (hwnd_, nullptr, FALSE);
}

void MainWindow::onDragLeave()
{
    if (isDragOver_)
    {
        isDragOver_ = false;
        InvalidateRect (hwnd_, nullptr, FALSE);
    }
}

void MainWindow::onDropFiles (const std::vector<std::wstring>& paths)
{
    isDragOver_ = false;
    InvalidateRect (hwnd_, nullptr, FALSE);
    SetFocus (hwnd_);

    for (const auto& path : paths)
    {
        const DWORD attrs = GetFileAttributesW (path.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES)
            continue;

        if (attrs & FILE_ATTRIBUTE_DIRECTORY)
        {
            if (const std::wstring firstAudio = findFirstAudioFileInDirectory (path); ! firstAudio.empty())
            {
                loadFile (firstAudio);
                return;
            }
        }
        else if (isSupportedAudioExtension (getLowerExtension (path)))
        {
            loadFile (path);
            return;
        }
    }

    // Fallback: try the first existing file even if its extension is unrecognized
    for (const auto& path : paths)
    {
        const DWORD attrs = GetFileAttributesW (path.c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0)
        {
            loadFile (path);
            return;
        }
    }
}

std::wstring MainWindow::formatTime (double seconds)
{
    if (seconds < 0.0)
        seconds = 0.0;
    const int totalSec = static_cast<int> (std::floor (seconds));
    wchar_t buf[32] {};
    std::swprintf (buf, 32, L"%02d:%02d", totalSec / 60, totalSec % 60);
    return buf;
}
