#pragma once

#include "AudioEngine.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <ole2.h>

#include <string>
#include <utility>
#include <vector>

namespace Gdiplus
{
class Graphics;
class GraphicsPath;
} // namespace Gdiplus

class MainWindow
{
public:
    explicit MainWindow (HINSTANCE hInstance);
    ~MainWindow();

    MainWindow (const MainWindow&) = delete;
    MainWindow& operator= (const MainWindow&) = delete;

    bool create (int nCmdShow);
    HWND hwnd() const noexcept { return hwnd_; }

    void loadFile (const std::wstring& filePath);

private:
    class DropTarget;

    enum class ButtonId
    {
        None,
        Open,
        PlayPause,
        Stop,
        Loop
    };

    enum class DragTarget
    {
        None,
        SeekBar,
        VolumeSlider,
        Waveform
    };

    struct RectF
    {
        float x = 0.0f;
        float y = 0.0f;
        float w = 0.0f;
        float h = 0.0f;

        bool contains (float px, float py) const noexcept
        {
            return px >= x && px <= (x + w) && py >= y && py <= (y + h);
        }
    };

    static LRESULT CALLBACK windowProc (HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage (UINT msg, WPARAM wParam, LPARAM lParam);

    // Input handlers
    LRESULT handleKeyDown (WPARAM wParam);
    void handleMouseMove (float mx, float my);
    void handleMouseDown (float mx, float my);
    void handleMouseUp (float mx, float my);

    // Layout & rendering
    void updateLayout();
    void rebuildWaveformCache();
    void paint (HDC hdc);
    void drawControlsRow (Gdiplus::Graphics& g) const;
    void drawSeekRow (Gdiplus::Graphics& g) const;
    void drawWaveformPanel (Gdiplus::Graphics& g, Gdiplus::GraphicsPath& outPanelPath) const;
    void drawDropOverlay (Gdiplus::Graphics& g, const Gdiplus::GraphicsPath& panelPath) const;

    // Actions
    void onOpenClicked();
    void onPlayPauseClicked();
    void onStopClicked();
    void onLoopClicked();

    void seekToX (float x, const RectF& bar);
    void setVolumeFromX (float x);
    void updateWindowTitle (const std::wstring& fileName);
    ButtonId hitTestButton (float mx, float my) const noexcept;

    // Drag & Drop callbacks invoked by DropTarget
    bool acceptsDropData (IDataObject* dataObj) const;
    void onDragEnter (bool interested);
    void onDragLeave();
    void onDropFiles (const std::vector<std::wstring>& paths);

    static std::wstring formatTime (double seconds);
    static std::vector<std::wstring> extractDropPaths (IDataObject* dataObj);

    HINSTANCE hInstance_ = nullptr;
    HWND hwnd_ = nullptr;
    AudioEngine engine_;
    DropTarget* dropTarget_ = nullptr;

    // Layout rects (client pixels)
    RectF openBtnRect_ {};
    RectF playBtnRect_ {};
    RectF stopBtnRect_ {};
    RectF loopBtnRect_ {};
    RectF volumeLabelRect_ {};
    RectF volumeBarRect_ {};
    RectF volumeTextRect_ {};
    RectF seekBarRect_ {};
    RectF timeLabelRect_ {};
    RectF waveformRect_ {};

    // Interactive state
    ButtonId hoveredBtn_ = ButtonId::None;
    ButtonId pressedBtn_ = ButtonId::None;
    DragTarget activeDrag_ = DragTarget::None;
    bool isDragOver_ = false;
    std::wstring lastMediaFolder_;
    std::wstring currentFileName_;

    // Cached waveform peaks matched to waveformRect_.w
    std::vector<std::pair<float, float>> waveformPeaks_;
    int cachedWaveformWidth_ = 0;
};
