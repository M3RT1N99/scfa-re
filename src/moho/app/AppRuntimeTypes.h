// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <cstdarg>
#include <array>
#include <functional>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "legacy/thread/Mutex.h"
#include <memory>
#include <mutex>
#include "scfa/core/utils/Logging.h"
#include <optional>
#include "legacy/containers/String.h"
#include "legacy/containers/Vector.h"
#include "moho/app/LogViewModel.h"
#include "moho/effects/rendering/SEfxCurve.h"
#include "moho/math/Vector3f.h"
#include "moho/misc/WeakObject.h"
#include "moho/misc/WeakPtr.h"

#include "platform/shell/Shell.h"
#include "platform/sdl/ToolWindow.h"
#include "platform/shell/Shell.h"

/**
 * The game's main frame (WSupComFrame > wxFrame; it adds no virtuals of its
 * own). Three flag bytes follow the wxFrame.
 *
 * The deleting destructor is the compiler's.
 */
class WSupComFrame : public ShellFrame
{
public:
  /**
   * Creates the native frame (`wxFrame(nullptr, -1, title, pos, size, style, wxFrameNameStr)`), clears the three flag
   * bytes, applies the wnd_MinDrag* size hints and puts the IDI_WIN_FAICON icon on it.
   */
  WSupComFrame(const char* title, const ShellPoint& position, const ShellSize& size, long style);

  /**
   * Returns the WM_ACTIVATEAPP-derived active flag MSWWindowProc records.
   */
  [[nodiscard]] bool IsApplicationActive() const
  {
    return mIsApplicationActive != 0;
  }

  /**
   * If the frame is iconized, exits the wx main loop; otherwise requests the
   * Moho escape dialog.
   */
  void OnCloseWindow(ShellCloseEvent& event);

  /**
   * Persists current top-level frame position lanes into user preferences
   * while the main frame is windowed and not device-locked.
   */
  void OnMove(ShellMoveEvent& event);

  void OnSize(ShellSizeEvent& event);

#if SCFA_PLATFORM_POSIX
  /**
   * Added in our engine implementation: OnSize on POSIX only marks the size as pending; the main loop calls this
   * between frames, and the device follows once the size has stopped changing for 150 ms.
   */
  static void ApplyPendingResize();
#endif

  /**
   * Added in our engine implementation (issue #879): full screen follows a display that changed (another mode, a
   * display that went or came) and a frame that has another place on it: the main loop calls this between frames, and
   * once the changes stopped for 300 ms the frame covers its display again, and the device and the viewport fit it.
   * Nothing in a window, nor where the game has the display in a mode of its own.
   */
  static void FollowDisplay();

  /**
   * OnSize's work: follows the client size with the viewport and the device when it differs from the device's head, and
   * saves the size and maximized state. False when the device didn't take the size (only POSIX acts on it).
   */
  bool FollowClientSize();

  /**
   * WM_ACTIVATEAPP in WSupComFrame::MSWWindowProc: records the active flag and
   * clips the cursor to the window (lock_fullscreen_cursor_to_window) or frees it.
   */
  void OnActivate(ShellActivateEvent& event);

  /**
   * WM_SYSCOMMAND in WSupComFrame::MSWWindowProc: the system-menu items CScApp's AppendLuaDebuggerSystemMenu adds, 1
   * the log window and 2 the Lua debugger.
   */
  void OnSystemCommand(int command) override;

  std::uint8_t mPendingMaximizeSync;
  std::uint8_t mPersistedMaximizeSync;
  std::uint8_t mIsApplicationActive;

  DECLARE_EVENT_TABLE()
};

namespace moho
{
  class CWinLogTarget;
  class WWinLogWindow;
  class WWinLogTextBuilder;
  struct CWinLogLine;

  /**
   * Wide text-builder helper used by `WWinLogWindow` replay/message formatting.
   */
  class WWinLogTextBuilder
  {
  public:
    /**
     * Constructs one wide stream/buffer builder used by log-window formatting.
     */
    WWinLogTextBuilder();

    /**
     * Finalizes current stream state and returns the accumulated wide text.
     */
    [[nodiscard]] const std::wstring& Finalize() const noexcept;

    /**
     * Emits one wide code-point and clears transient field width.
     */
    void WriteCodePoint(wchar_t codePoint);

    /**
     * Emits one wide string and clears transient field width.
     */
    void WriteWideText(const std::wstring& text);

    /**
     * Emits one UTF-8/narrow text fragment as widened output.
     */
    void WriteUtf8Text(const fa::string& text);

    /**
     * Emits one decoded wide code-point and clears transient field width.
     */
    void WriteDecodedCodePoint(wchar_t codePoint);

    /**
     * Emits `count` space code-points.
     */
    void WriteSpaces(std::size_t count);

    void Clear() noexcept;

  private:
    std::wstring mText{};
    std::size_t mFieldWidth = 0;
    wchar_t mFillCodePoint = L' ';
    bool mLeftAlign = false;
  };

  /**
   * Local wall-clock timestamp captured when a log message arrives.
   */
  struct LogTimestamp
  {
    std::uint8_t hour = 0;
    std::uint8_t minute = 0;
    std::uint8_t second = 0;
    bool valid = false;
  };

  /**
   * Runtime line-entry record used by `CWinLogTarget` vectors.
   */
  struct CWinLogLine
  {
    std::uint32_t isReplayEntry = 0;
    std::uint32_t sequenceIndex = 0;
    std::uint32_t categoryMask = 0;
    LogTimestamp timestamp{};
    fa::string text;

    [[nodiscard]] bool IsReplayEntry() const noexcept;
    [[nodiscard]] const wchar_t* SeverityPrefix() const noexcept;
  };

  /**
   * Runtime owner for the global log-window target (`sLogWindowTarget`).
   */
  class CWinLogTarget : public scfa::LogTarget
  {
  public:
    /**
     * Initializes the global log-target owner and auto-registers it with scfa logging.
     */
    CWinLogTarget();

    /**
     * Releases pending/committed vectors and tears down base log-target registration.
     */
    ~CWinLogTarget() override;

    /**
     * scfa::LogSeverity level, fa::string const &, fa::vector<fa::string> const &, int
     *
     * Queues replay/context lines plus the current line into the pending log queue.
     */
    void OnMessage(
      scfa::LogSeverity level,
      const fa::string& message,
      const fa::vector<fa::string>& context,
      int previousDepth
    ) override;

    /**
     * Merges pending lines into committed history and enforces the 10,000 line cap. Returns how many lines it added,
     * the last ones of the history: at the cap the count of lines stays the same.
     */
    std::size_t MergePendingLines();

    /**
     * Returns committed line count.
     */
    [[nodiscard]] std::size_t CommittedLineCount() const;
    [[nodiscard]] const fa::vector<CWinLogLine>& CommittedLines() const;
    void ResetCommittedLinesFromReplayBuffer(const fa::vector<fa::string>& replayLines);

    WWinLogWindow* dialog = nullptr;
    fa::vector<CWinLogLine> mCommittedLines;
    fa::mutex lock{};
    fa::vector<CWinLogLine> mPendingLines;

  private:
    /**
     * Replaces committed-line storage with a copy of `nextCommittedLines`.
     */
    void ReplaceCommittedLines(const fa::vector<CWinLogLine>& nextCommittedLines);

    /**
     * Appends one line record into the pending queue.
     */
    void AppendPendingLine(const CWinLogLine& line);
  };

  /**
   * The log window, Info, Warn, Error and Custom check boxes and the custom filter, a Clear
   * button and the output, coloured by category. Dear ImGui in a window of its own since issue
   * #412 (platform/sdl/ToolWindow.h); its options (`Options.Log.*`) and geometry
   * (`Windows.Log.*`) are the same preferences, its history the target's 10,000 lines.
   */
  class WWinLogWindow final : public platform::tools::ToolWindow
  {
  public:
    /**
     * Creates the "Moho Log" window, reads the check boxes, the filter and the geometry from
     * the preferences and fills the output from the target's committed lines.
     */
    WWinLogWindow();

    /**
     * Detaches from the log target.
     */
    ~WWinLogWindow() override;

    /**
     * Clears `mOwnerTarget->dialog` under the target lock.
     */
    void DetachFromTarget();

    /**
     * Reads the category mask and the lower-cased filter, then refills the output from every
     * committed line and scrolls to the end (or restores the preserved scroll anchor).
     */
    void RebuildVisibleLinesFromControls(bool preserveScrollAnchor = false);

    /**
     * Applies one committed line against the category and filter and appends it, after the
     * context lines it follows, to the output.
     */
    void AppendCommittedLine(const CWinLogLine& line);

    [[nodiscard]] bool ShouldDisplayCommittedLine(const CWinLogLine& line) const;
    [[nodiscard]] std::wstring BuildReplayFlushText(std::size_t startIndex) const;
    [[nodiscard]] std::wstring BuildFormattedCommittedLineText(const CWinLogLine& line) const;

    /**
     * Merges the target's pending lines and appends the ones not shown yet; while paused only merges them.
     */
    void OnTargetPendingLinesChanged();

    // CWinLogTarget::OnMessage, under the target's lock: lines are waiting.
    void NotePendingLines() noexcept
    {
      mLinesPending = true;
    }

    /**
     * Clears the output and resets the target's committed lines to the buffered context.
     */
    void Clear();

  protected:
    void Tick() override;
    void Draw() override;

  private:
    struct OutputLine
    {
      std::uint32_t styleCategory;
      bool isContinuation = false;
      std::string utf8;
    };

    struct WrapCache
    {
      std::vector<WrappedLogRow> rows;
      std::size_t wrappedLineCount = 0;
      float lastWrapWidth = 0.0f;
      float lastFontSize = 0.0f;
      bool dirty = true;
    };

    struct ScrollAnchor
    {
      LogTextPos pos{};
      float subRowOffset = 0.0f;
    };

    struct ScrollState
    {
      bool atBottom = true;
      bool followEnd = true;
      bool forceEnd = false;
      bool jumpToCaret = false;
      ScrollAnchor lastTop{};
      std::optional<ScrollAnchor> pendingAnchor;
    };

    struct SelectionStatsCache
    {
      LogSelectionStats stats{};
      LogTextPos anchor{};
      LogTextPos cursor{};
      bool hasCaret = false;
      std::uint64_t generation = ~std::uint64_t{0};
    };

    void AppendOutput(std::uint32_t styleCategory, const std::wstring& text);
    void ResetViewState(bool preserveScrollAnchor);
    void CopySelectionToClipboard() const;
    void CopyAllToClipboard() const;
    void CopyLineToClipboard(std::size_t lineIndex) const;
    void CopyLogBlockToClipboard(std::size_t lineIndex) const;
    void SelectAllOutput();
    void JumpToSeverityBlock(std::uint32_t targetCategory, bool forward);
    void RefreshSeverityCounts();
    void PreserveScrollAnchorBeforeRebuild();
    void SetFontSize(int nextSize);
    void ApplyTheme();
    void DrawFilterBar();
    void DrawMenuBar();
    void HandleWindowShortcuts();
    void DrawOutputPane(float statusBarHeight);
    void DrawOutputContextMenu();
    void DrawStatusBar();
    void ShowSaveLogDialog();
    void WriteOutputToFile(const std::string& utf8Path, int selectedFilter);
    void SaveControls();
    void SaveGeometry();

    struct PendingSave
    {
      std::mutex lock;
      bool answered = false;
      std::string path;
      int filterIndex = -1;
    };

    CWinLogTarget* mOwnerTarget = nullptr;
    std::uint32_t mEnabledCategoriesMask = 0;
    fa::string mFilterText;
    std::string mFilterNormalized;
    std::array<bool, 5> mCategoryChecks{};
    std::string mFilterEdit;
    fa::vector<fa::string> mBufferedLines;
    std::uint32_t mFirstVisibleLine = 0;
    std::vector<OutputLine> mOutput;
    LogTextSelection mSelection;
    LogTextPos mDragOriginStart{};
    LogTextPos mDragOriginEnd{};
    LogSelectionDragMode mDragMode = LogSelectionDragMode::Character;
    bool mSelecting = false;
    bool mCaretWrapEndAffinity = false;
    std::optional<float> mPreferredCaretX;
    std::optional<std::size_t> mContextMenuLine;
    bool mWordWrap = true;
    bool mShowTimestamps = false;
    bool mPaused = false;
    // Lines merged into the target's history that the output doesn't have yet (merged while paused).
    std::size_t mUnshownLines = 0;
    bool mLightTheme = false;
    std::optional<bool> mAppliedLightTheme;
    int mFontSize = 15;
    WrapCache mWrap{};
    ScrollState mScroll{};
    std::size_t mWarnBlockCount = 0;
    std::size_t mErrorBlockCount = 0;
    bool mSeverityCountsDirty = true;
    std::uint64_t mOutputGeneration = 0;
    SelectionStatsCache mSelStatsCache{};
    bool mLinesPending = false;
    std::shared_ptr<PendingSave> mPendingSave;
    bool mSaveInFlight = false;
    std::string mLastSaveDir;
    int mSavedX = -1;
    int mSavedY = -1;
    int mSavedWidth = -1;
    int mSavedHeight = -1;
  };

  /**
   * The input box (a wx dialog): a label, an edit box and OK / Cancel. Dear
   * ImGui since issue #412.
   */
  class WInputBox final : public platform::tools::ToolWindow
  {
  public:
    WInputBox(const char* dialogTitle, const char* defaultValue, const char* labelText);

    // Dialog::ShowModal: true for OK, with the text in `result`.
    [[nodiscard]] bool RunModal(fa::string* result);

  protected:
    void Draw() override;
    void OnCloseRequested() override;

  private:
    std::string mLabel;
    std::array<char, 1024> mText{};
    bool mDone = false;
    bool mAccepted = false;
    bool mFocusText = true;
  };

  /**
   * Runs one modal input box; true when the user pressed OK.
   */
  [[nodiscard]] bool
  InputBox(const char* dialogTitle, const char* defaultValue, const char* labelText, fa::string* resultString);

  /**
   * The `InputBox` console command: asks "What?" with the default "default" and
   * prints the answer or "Canceled".
   */
  void CON_InputBox(const fa::vector<fa::string>& args);

  // Added in our engine implementation (issue #412): runs the window system and the developer
  // windows until `done`.
  void WINX_RunModal(const std::function<bool()>& done);

  // The one log target: WWinLogWindow's constructor binds to it, and
  // WINX_PrecreateLogWindow publishes the window through its `dialog`.
  extern CWinLogTarget sLogWindowTarget;

  /**
   * The engine's application object. RTTI: MohoApp > wxApp > wxAppBase >
   * wxEvtHandler > wxObject.
   *
   * wx creates it: IMPLEMENT_APP_NO_MAIN(MohoApp) registers `wxCreateApp`
   * (checks wxBuildOptions, then `new MohoApp`) as the app initializer from a
   * static constructor, and `wxEntry` - which `WIN_AppExecute` calls with
   * enterLoop = false - runs it after `wxApp::Initialize`. MohoApp's
   * constructor and destructor are the compiler's; the argv release is
   * wxApp::~wxApp.
   *
   * WIN_AppExecute then pumps the loop itself, so the keep-going flag that
   * wxApp::MainLoop would own is driven through the two members below.
   */
  class MohoApp : public ShellApp
  {
  public:
    /**
     * Returns startup success for the app bootstrap lane.
     */
    bool OnInit() override;

    /**
     * Clears the loop-keepalive flag so wx main-loop pumping exits.
     */
    void ExitMainLoop() override;

    /**
     * Returns wxApp::m_keepGoing, the flag ExitMainLoop clears.
     */
    [[nodiscard]] bool KeepGoing() const
    {
      return m_keepGoing != 0;
    }

    /**
     * Sets wxApp::m_keepGoing, the flag KeepGoing reads.
     */
    void SetKeepGoing()
    {
      m_keepGoing = TRUE;
    }
  };

  // The main frame: WIN_OkBox parents its message box on it, and
  // CScApp::CreateAppFrame sets it to the WSupComFrame.
  extern ShellWindow* sMainWindow;
} // namespace moho

// GetApp(), from the IMPLEMENT_APP_NO_MAIN(moho::MohoApp) in WinApp.cpp.
DECLARE_APP(
  moho::MohoApp
)
