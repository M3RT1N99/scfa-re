// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

#include "scfa/core/utils/SharedPtrUtils.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "scfa/core/containers/String.h"
#include "legacy/containers/Map.h"
#include "legacy/containers/String.h"
#include "legacy/containers/Vector.h"
#include "moho/audio/SofdecRuntime.h"

struct lua_State;
struct IDirectSoundBuffer;
struct _GUID;

namespace scfa::gal
{
  class DeviceContext;
} // namespace scfa::gal

namespace LuaPlus
{
  class LuaObject;
  class LuaState;
} // namespace LuaPlus

namespace moho
{
  class CHeightField;
  class CMovieManager;
  class CScrLuaInitForm;
  class CScrLuaInitFormSet;
  enum ESpecialFileType : std::int32_t;

  /**
   * FAForever launch-patch map-height lanes.
   *
   * `Sim::Create_exxt` derives both from the loaded heightmap's sample range
   * and publishes them for the range- and vision-ring renderers to consume;
   * it then calls `RangeRenderer::Init()` and `VisionRenderer::Init()`, which
   * read these globals when building their ring geometry.
   */
  extern float patch_maxMapHeight;
  extern float patch_minMapHeight;

  struct CfgAliasSet
  {
    const char* const* values = nullptr;
    std::size_t count = 0;
  };

  [[nodiscard]] const CfgAliasSet& CFG_GetOptionPrefixes();
  [[nodiscard]] const CfgAliasSet& CFG_GetAdapterOptionAliases();
  [[nodiscard]] const CfgAliasSet& CFG_GetMaximizeOptionAliases();
  [[nodiscard]] const CfgAliasSet& CFG_GetDualOptionAliases();
  [[nodiscard]] const CfgAliasSet& CFG_GetHeadOptionAliases();
  [[nodiscard]] const CfgAliasSet& CFG_GetFullscreenOptionAliases();
  [[nodiscard]] const CfgAliasSet& CFG_GetWindowedOptionAliases();

  /**
   * Tries prefixed command-line options formed as:
   * `prefix + leftAlias + rightAlias`.
   */
  class Sim;
  class LaunchInfoBase;

  /**
   * The launch-patch wrapper around `Sim::Create`: builds the simulation, then derives the map height lanes from the
   * loaded heightfield and primes the active viewport's range and vision renderers.
   */
  [[nodiscard]] Sim* Sim_Create_exxt(const std::shared_ptr<LaunchInfoBase>& launchInfo);

  /**
   * Added in our engine implementation (dedicated-server plan WPL.4): what
   * Sim_Create_exxt runs after building the simulation for the client's
   * renderers (the map height lanes and the range/vision renderer init). The
   * client sets it during static initialisation
   * (moho/app/StartupClientHelpers.cpp); a headless build leaves it null.
   */
  using SimCreatedRenderHook = void (*)(Sim& sim);
  extern SimCreatedRenderHook sSimCreatedRenderHook;
  /**
   * Added in our engine implementation, server mode: the same for a session with no sim of its own (a game on
   * our server), from the session's map heights. Without it the range rings and the vision circles kept heights
   * 0 and were drawn under the terrain. Set with `sSimCreatedRenderHook`; null in a headless build.
   */
  using MapHeightsRenderHook = void (*)(const CHeightField& heights);
  extern MapHeightsRenderHook sMapHeightsRenderHook;

  /**
   * Added in our engine implementation (dedicated-server plan WPL.4): whether
   * the client's movie manager (`sMovieManager`,
   * moho/app/StartupClientHelpers.cpp) exists, for MOV_GetDuration. Set by the
   * client during static initialisation; null in a headless build, where the
   * movie component never exists.
   */
  using MovieManagerPresentHook = bool (*)();
  extern MovieManagerPresentHook sMovieManagerPresent;

  bool CFG_GetArgOptionComposedAliases(
    const CfgAliasSet& leftAliases,
    const CfgAliasSet& rightAliases,
    std::uint32_t requiredArgCount,
    fa::vector<fa::string>* outArgs
  );

  /**
   * Tries prefixed command-line options formed as:
   * `prefix + alias`.
   */
  bool
  CFG_GetArgOptionAliases(const CfgAliasSet& aliases, std::uint32_t requiredArgCount, fa::vector<fa::string>* outArgs);

  /**
   * Returns true when any maximize alias is present.
   */
  [[nodiscard]] bool CFG_HasMaximizeOption();

  struct ResolutionTriple
  {
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::int32_t framesPerSecond = 0;
  };

  /**
   * Legacy startup adapter-mode entry with virtual ownership lane.
   */
  class Resolution
  {
  public:
    /**
     * Initializes one adapter-mode entry virtual ownership lane only.
     */
    Resolution();

    /**
     * Initializes one adapter-mode entry from explicit width/height/refresh
     * integer lanes.
     */
    Resolution(std::int32_t width, std::int32_t height, std::int32_t framesPerSecond);

    /**
     * Copy-constructs one adapter-mode entry from another `Resolution`.
     */
    Resolution(const Resolution& other);

    /**
     * The defaulted destructor body itself is trivial (all members are plain ints), just the conditional
     * `operator delete` -- the compiler folded the no-op destructor call away but still emitted the wrapper.
     */
    virtual ~Resolution() = default;

    std::int32_t width;
    std::int32_t height;
    std::int32_t framesPerSecond;
  };

  /**
   * Parses `width,height,fps` CSV text into three integer lanes.
   */
  bool CFG_ParseResolutionTriple(scfa::StrArg value, ResolutionTriple* outResolution);

  /**
   * - `USER_GetPreferences()` returns `IUserPrefs*` in startup/log-window paths.
   */
  class IUserPrefs
  {
  public:
    /**
     * Initializes one user-preferences base interface object.
     */
    IUserPrefs();

    /**
     * The body is the vptr restore `~CUserPrefs` ends with,.
     */
    virtual ~IUserPrefs() = 0;

    virtual fa::string* GetStr1() = 0;
    virtual fa::string* GetStr2() = 0;
    virtual bool GetBoolean(const fa::string& key, bool fallback) = 0;
    virtual std::int32_t GetInteger(const fa::string& key, std::int32_t fallback) = 0;
    virtual float GetNumber(const fa::string& key, float fallback) = 0;
    virtual std::uint32_t GetHex(const fa::string& key, std::uint32_t fallback) = 0;
    virtual fa::string GetString(const fa::string& key, const fa::string& fallback) = 0;
    virtual fa::list<fa::string> GetStringArr(const fa::string& key, const fa::list<fa::string>& fallback) = 0;
    virtual void SetBoolean(const fa::string& key, bool value) = 0;
    virtual void SetInteger(const fa::string& key, std::int32_t value) = 0;
    virtual void SetNumber(const fa::string& key, float value) = 0;
    virtual void SetHex(const fa::string& key, std::uint32_t value) = 0;
    virtual void SetString(const fa::string& key, const fa::string& value) = 0;
    virtual void SetStringArr(const fa::string& key, const fa::list<fa::string>& values) = 0;
    /**
     * Resolves `profile.profiles[profile.current].options[key]` and returns the value object bound to the preferences
     * state (nil when any link of that chain is missing).
     */
    virtual LuaPlus::LuaObject LookupCurrentOption(const fa::string& key) = 0;
    /**
     * Resolves one dotted key from the root preference table.
     */
    virtual LuaPlus::LuaObject LookupKey(const fa::string& key) = 0;
    /**
     * Returns a copy of the root preference table Lua object.
     */
    virtual LuaPlus::LuaObject GetPreferenceTable() = 0;
    virtual void SetObject(const fa::string& key, void* valueObject) = 0;
    virtual void* GetState() = 0;
  };

  inline IUserPrefs::~IUserPrefs() = default;

  [[nodiscard]] IUserPrefs* USER_GetPreferences();

  /**
   * Added in our engine implementation (#247): the lock around the user preferences. `CUserPrefs` keeps them in a Lua
   * state of its own.
   */
  [[nodiscard]] std::recursive_mutex& USER_PreferencesLock();

  /**
   * Lazily initializes and returns the process user Lua state, wiring the user
   * task stage, script-disk watcher task, and core/user init-form execution.
   */
  [[nodiscard]] LuaPlus::LuaState* USER_GetLuaState();

  /** What the front end's Lua gets from `GetFrontEndData(key)`, also when it starts again after a session. */
  void USER_SetFrontEndData(scfa::StrArg key, const char* value);

  [[nodiscard]] std::int32_t OPTIONS_GetInt(scfa::StrArg key);

  [[nodiscard]] fa::string OPTIONS_GetString(scfa::StrArg key);

  /**
   * Reads one options value from `/lua/user/prefs.lua:GetOption` and returns it
   * as a boolean lane.
   */
  [[nodiscard]] bool OPTIONS_GetBool(scfa::StrArg key);

  /**
   * Invokes `/lua/options/optionslogic.lua:Apply()` and keeps execution
   * alive on Lua bridge failures.
   */
  void OPTIONS_Apply();

  /**
   * Invokes `/lua/options/optionslogic.lua:SetCustomData` for one option key
   * using `(customData, defaultValue)` Lua object lanes.
   */
  void
  OPTIONS_SetCustomData(scfa::StrArg key, const LuaPlus::LuaObject& customData, const LuaPlus::LuaObject& defaultValue);

  /**
   * Invokes `/lua/user/prefs.lua:GetCurrentProfile()` and returns the
   * profile `Name` field.
   */
  [[nodiscard]] fa::string OPTIONS_GetCurrentProfileName();

  /**
   * Publishes primary-adapter option states for the startup options UI.
   */
  void SetupPrimaryAdapterSettings();
  /** Added in our engine implementation (issue #566): the Display and Graphics card options' states. */
  void SetupDisplayAndCardSettings();

  /**
   * Publishes secondary-adapter option states and honors command-line override
   * lanes used by startup device bootstrap.
   */
  void SetupSecondaryAdapterSettings(bool adapterNotCommandLineOverridden);

  /**
   * Publishes base fidelity option states (`Low/Medium[/High]`).
   */
  void SetupFidelitySettings();

  /**
   * Publishes shadow-quality option states.
   */
  void SetupShadowQualitySettings();

  /**
   * Publishes anti-aliasing option states from active head sample modes.
   */
  void SetupAntiAliasingSettings();

  /**
   * The movie subsystem's process-wide state: the DirectSound device the
   * Sofdec middleware plays movie audio through, and the movie volume.
   *
   * No vtable. Its one owner is a static `fa::auto_ptr` in StartupHelpers.cpp.
   */
  class CMovieManager
  {
  public:
    /**
     * Opens DirectSound, sets up the ADX middleware on it and initialises
     * Sofdec.
     */
    CMovieManager();

    /**
     * Shuts Sofdec and the ADX manager down and releases DirectSound.
     */
    ~CMovieManager();

    CMovieManager(const CMovieManager&) = delete;
    CMovieManager& operator=(const CMovieManager&) = delete;

    /**
     * Stores a linear volume as DirectSound attenuation.
     */
    void SetVolume(float volume);

    /** The stored volume, in DirectSound attenuation units. */
    [[nodiscard]] float GetVolume() const noexcept
    {
      return mVolume;
    }

  private:
    /**
     * Creates the DirectSound device and its buffer unless `/nosound` is given.
     */
    void CreateDirectSound();

    /**
     * Releases the sound buffer, then the DirectSound device, nulling each.
     */
    void ReleaseDirectSound();

    IDirectSound* mDirectSound;
    IDirectSoundBuffer* mPrimaryBuffer;
    float mVolume; // hundredths of a dB, DSBVOLUME_MIN..0
  };

  /**
   * Creates the movie manager, destroying any previous one.
   */
  void SetupBasicMovieManager();

  /**
   * Destroys the movie manager.
   */
  void DestroyMovieManagerSingleton();

  /**
   * Resolves one movie path through the mounted VFS, reads SFD header metadata,
   * and returns movie duration in seconds (`0.0f` on missing/invalid data).
   */
  [[nodiscard]] float MOV_GetDuration(scfa::StrArg sourcePath);

  /**
   * Clamps a script volume to [0, 2] and hands it to the movie manager.
   */
  void MOV_SetVolume(float volume);

  /**
   * Returns the movie manager's stored volume, or 1 without a manager.
   */
  [[nodiscard]] float MOV_GetVolume();

  // Address-backed startup window defaults from FA globals.
  extern std::int32_t wnd_MinCmdLineWidth;
  extern std::int32_t wnd_MinCmdLineHeight;
  extern std::int32_t wnd_MinDragWidth;
  extern std::int32_t wnd_MinDragHeight;
  extern std::int32_t wnd_DefaultCreateWidth;
  extern std::int32_t wnd_DefaultCreateHeight;

  // Address-backed startup flags from FA globals.
  extern std::int32_t graphics_Fidelity;
  extern std::int32_t graphics_FidelitySupported;
  extern std::int32_t shadow_Fidelity;
  extern std::int32_t shadow_FidelitySupported;
  extern bool d3d_UseRefRast;
  extern bool d3d_ForceSoftwareVP;
  extern bool d3d_NoPureDevice;
  extern bool d3d_ForceDirect3DDebugEnabled;
  extern bool d3d_WindowsCursor;
  extern std::uint32_t sAdapterNotCLOverridden;
  extern bool sDeviceLock;

  struct SAppIdentity
  {
    fa::string mCompanyName;
    fa::string mProductName;
    fa::string mPreferencePrefix;
    std::uint32_t mGameIdParts[4]{};
  };

  /**
   * Writes fixed app/company/pref strings and 4-word savegame id tuple.
   */
  void APP_InitializeIdentity();

  /**
   * Replaces the startup company-name lane.
   */
  void USER_SetCompanyName(scfa::StrArg companyName);

  /**
   * Replaces the startup app/product-name lane.
   */
  void USER_SetAppName(scfa::StrArg appName);

  /**
   * Replaces the startup app-extension/prefs-prefix lane.
   */
  void USER_SetAppExtensionPrefix(scfa::StrArg extensionPrefix);

  /**
   * Writes the fixed 4-word game-id tuple used by save/profile identity logic.
   */
  void USER_SetGameId();

  /**
   * Selects one profile by name in `profile.profiles`, updates that profile's `NetName`, and writes `profile.current`;
   * if missing, invokes `/lua/user/prefs.lua:CreateProfile(profileName)`.
   */
  void USER_SetCurrentProfile(const fa::string& profileName);

  [[nodiscard]] const fa::string& APP_GetCompanyName();
  [[nodiscard]] const fa::string& APP_GetProductName();
  [[nodiscard]] const fa::string& APP_GetPreferencePrefix();

  /**
   * Returns one dword from the fixed savegame id tuple:
   * index 0..3 => `game_id_1..4`.
   */
  [[nodiscard]] std::uint32_t APP_GetGameIdPart(std::size_t index);

  /**
   * Stores the AQtime instrumentation mode byte used by startup gates.
   */
  void APP_SetAqtimeInstrumentationMode(std::uint8_t mode);

  /**
   * Finds a command-line option case-insensitively and optionally copies
   * its following positional arguments.
   */
  bool CFG_GetArgOption(scfa::StrArg option, std::uint32_t requiredArgCount, fa::vector<fa::string>* outArgs);

  /**
   * Added in our engine implementation (issue #633): true when the process's command line (`__argv`) holds `option`,
   * compared without case.
   */
  [[nodiscard]] bool CFG_HasProcessArg(scfa::StrArg option);

  /**
   * Concatenates process command-line arguments (argv[1..]) with single-space
   * separators and trims the trailing separator.
   */
  fa::string CFG_GetArgs();

  /**
   * Added in our engine implementation (in-game launcher plan, WP4): the switches of one match the in-game launcher
   * starts, read as if they were on the command line.
   */
  void CFG_SetLaunchArgs(std::vector<std::string> args);
  void CFG_ClearLaunchArgs();
  [[nodiscard]] bool CFG_HasLaunchArgs();

  /**
   * Added in our engine implementation: whether this is a test build made for the multiplayer test rigs (CMake
   * SCFA_EXTERNAL_LAUNCH_LINK).
   */
  [[nodiscard]] bool CFG_AcceptsExternalLaunchLink();

  /**
   * Added in our engine implementation: whether CFG_GetArgOption answers `/scfahandoff` from the real command line.
   * Set once by the startup check of how the game was started (moho/app/OutsideLaunch.h); false until then.
   */
  void CFG_SetExternalLaunchLinkAllowed(bool allowed);

  /**
   * Added in our engine implementation: whether CFG_GetArgOption answers `/gpgnet` from the real command line, the
   * legacy launch through the FAF client's ICE adapter (docs/LEGACY_GPGNET.md). Set once by the startup check
   * (moho/app/OutsideLaunch.h); false until then.
   */
  void CFG_SetLegacyGpgNetAllowed(bool allowed);
  [[nodiscard]] bool CFG_LegacyGpgNetAllowed();

  /**
   * Lua C callback thunk that unwraps `lua_State*` to `LuaPlus::LuaState*` and
   * forwards to `cfunc_GetCommandLineArgL`.
   */
  int cfunc_GetCommandLineArg(lua_State* luaContext);

  /**
   * Resolves one command-line option with requested argument count; returns a
   * Lua array table on success or `false` when the option is missing.
   */
  int cfunc_GetCommandLineArgL(LuaPlus::LuaState* state);

  /**
   * Returns/creates the global Lua binder for `GetCommandLineArg`.
   */
  [[nodiscard]] CScrLuaInitForm* func_GetCommandLineArg_LuaFuncDef();

  /**
   * Lua C callback thunk that unwraps `lua_State*` to `LuaPlus::LuaState*` and
   * forwards to `cfunc_HasCommandLineArgL`.
   */
  int cfunc_HasCommandLineArg(lua_State* luaContext);

  /**
   * Returns Lua boolean indicating whether a command-line option is present.
   */
  int cfunc_HasCommandLineArgL(LuaPlus::LuaState* state);

  /**
   * Returns/creates the global Lua binder for `HasCommandLineArg`.
   */
  [[nodiscard]] CScrLuaInitForm* func_HasCommandLineArg_LuaFuncDef();

  /**
   * Startup thunk that forwards registration to
   * `func_GetCommandLineArg_LuaFuncDef`.
   */
  [[nodiscard]] CScrLuaInitForm* register_GetCommandLineArg_LuaFuncDef();

  /**
   * Startup thunk that forwards registration to
   * `func_HasCommandLineArg_LuaFuncDef`.
   */
  [[nodiscard]] CScrLuaInitForm* register_HasCommandLineArg_LuaFuncDef();

  /**
   * Lua C callback thunk that unwraps `lua_State*` and forwards to
   * `cfunc_SHGetFolderPathL`.
   */
  int cfunc_SHGetFolderPath(lua_State* luaContext);

  /**
   * Resolves one unsafe-path id string into a CSIDL value and pushes the
   * resolved folder path with trailing `\\`.
   */
  int cfunc_SHGetFolderPathL(LuaPlus::LuaState* state);

  /**
   * Returns/creates the global Lua binder definition for `SHGetFolderPath`
   * in the unsafe init set.
   */
  [[nodiscard]] CScrLuaInitForm* func_SHGetFolderPath_LuaFuncDef();

  /**
   * Startup thunk that forwards registration to
   * `func_SHGetFolderPath_LuaFuncDef`.
   */
  [[nodiscard]] CScrLuaInitForm* register_SHGetFolderPath_LuaFuncDef();

  /**
   * Lua C callback thunk that unwraps `lua_State*` and forwards to
   * `cfunc_GetTextureDimensionsL`.
   */
  int cfunc_GetTextureDimensions(lua_State* luaContext);

  /**
   * Loads one texture by filename and optional border and returns
   * `(width, height)` on success, otherwise `nil`.
   */
  int cfunc_GetTextureDimensionsL(LuaPlus::LuaState* state);

  /**
   * Returns/creates the global Lua binder definition for
   * `GetTextureDimensions` in the user init set.
   */
  [[nodiscard]] CScrLuaInitForm* func_GetTextureDimensions_LuaFuncDef();

  /**
   * Lua C callback thunk that unwraps `lua_State*` and forwards to
   * `cfunc_SetMovieVolumeL`.
   */
  int cfunc_SetMovieVolume(lua_State* luaContext);

  /**
   * Returns/creates the global Lua binder definition for `SetMovieVolume`.
   */
  [[nodiscard]] CScrLuaInitForm* func_SetMovieVolume_LuaFuncDef();

  /**
   * Reads one volume argument, validates numeric type, and applies movie-volume
   * transform through process-global movie manager lane when present.
   */
  int cfunc_SetMovieVolumeL(LuaPlus::LuaState* state);

  /**
   * Lua C callback thunk that unwraps `lua_State*` and forwards to
   * `cfunc_GetMovieVolumeL`.
   */
  int cfunc_GetMovieVolume(lua_State* luaContext);

  /**
   * Returns/creates the global Lua binder definition for `GetMovieVolume`.
   */
  [[nodiscard]] CScrLuaInitForm* func_GetMovieVolume_LuaFuncDef();

  /**
   * Validates zero-argument call shape and returns current movie-volume lane
   * (fallback `1.0` when no movie manager exists).
   */
  int cfunc_GetMovieVolumeL(LuaPlus::LuaState* state);

  /**
   * Lua C callback thunk that unwraps `lua_State*` and forwards to
   * `cfunc_GetMovieDurationL`.
   */
  int cfunc_GetMovieDuration(lua_State* luaContext);

  /**
   * Returns/creates the global Lua binder definition for `GetMovieDuration`
   * in the core init set.
   */
  [[nodiscard]] CScrLuaInitForm* func_GetMovieDuration_LuaFuncDef();

  /**
   * Reads one movie path argument, validates string type, and returns
   * duration in seconds through `MOV_GetDuration`.
   */
  int cfunc_GetMovieDurationL(LuaPlus::LuaState* state);

  /**
   * Lua C callback thunk that unwraps `lua_State*` and forwards to
   * `cfunc_GetOptionsL`.
   */
  int cfunc_GetOptions(lua_State* luaContext);

  /**
   * Lua C callback thunk that unwraps `lua_State*` and forwards to
   * `cfunc_GetAntiAliasingOptionsL`.
   */
  int cfunc_GetAntiAliasingOptions(lua_State* luaContext);

  /**
   * Returns/creates the global Lua binder definition for
   * `GetAntiAliasingOptions` in the user init set.
   */
  [[nodiscard]] CScrLuaInitForm* func_GetAntiAliasingOptions_LuaFuncDef();

  /**
   * Builds and returns a Lua table of supported anti-aliasing modes for the
   * primary render head.
   */
  int cfunc_GetAntiAliasingOptionsL(LuaPlus::LuaState* state);

  /**
   * Returns/creates the global Lua binder definition for `GetOptions` in the
   * user init set.
   */
  [[nodiscard]] CScrLuaInitForm* func_GetOptions_LuaFuncDef();

  /**
   * Reads one options key string and returns the current user preference value
   * as a Lua object.
   */
  int cfunc_GetOptionsL(LuaPlus::LuaState* state);

  /**
   * Lua C callback thunk that unwraps `lua_State*` and forwards to
   * `cfunc_GetPreferenceL`.
   */
  int cfunc_GetPreference(lua_State* luaContext);

  /**
   * Resolves one preference key and returns its Lua object value, with optional
   * default object fallback from arg #2.
   */
  int cfunc_GetPreferenceL(LuaPlus::LuaState* state);

  /**
   * Returns/creates the global Lua binder definition for `GetPreference`
   * in the user init set.
   */
  [[nodiscard]] CScrLuaInitForm* func_GetPreference_LuaFuncDef();

  /**
   * Lua C callback thunk that unwraps `lua_State*` and forwards to
   * `cfunc_SetPreferenceL`.
   */
  int cfunc_SetPreference(lua_State* luaContext);

  /**
   * Writes one user preference object lane from `(key, value)` Lua args.
   */
  int cfunc_SetPreferenceL(LuaPlus::LuaState* state);

  /**
   * Returns/creates the global Lua binder definition for `SetPreference`
   * in the user init set.
   */
  [[nodiscard]] CScrLuaInitForm* func_SetPreference_LuaFuncDef();

  /**
   * Validates zero-argument call shape and persists current user preferences.
   */
  int cfunc_SavePreferences(lua_State* luaContext);

  /**
   * Returns/creates the global Lua binder definition for `SavePreferences`
   * in the user init set.
   */
  [[nodiscard]] CScrLuaInitForm* func_SavePreferences_LuaFuncDef();

  /**
   * Lua C callback thunk that unwraps `lua_State*` and forwards to
   * `cfunc_DebugFacilitiesEnabledL`.
   */
  int cfunc_DebugFacilitiesEnabled(lua_State* luaContext);

  /**
   * Validates zero-argument call shape and returns whether debug facilities
   * are enabled.
   */
  int cfunc_DebugFacilitiesEnabledL(LuaPlus::LuaState* state);

  /**
   * Returns/creates the global Lua binder definition for
   * `DebugFacilitiesEnabled` in the user init set.
   */
  [[nodiscard]] CScrLuaInitForm* func_DebugFacilitiesEnabled_LuaFuncDef();

  /**
   * Returns `inputPath` unchanged when it already has an extension, otherwise
   * appends `suggestedExt` (with leading `.` normalization).
   */
  fa::string FILE_SuggestedExt(scfa::StrArg inputPath, scfa::StrArg suggestedExt);

  /**
   * Returns true when path starts with a single local-root slash (`/`) and is
   * not UNC-style.
   */
  [[nodiscard]] bool FILE_IsLocal(scfa::StrArg filename);

  /**
   * Returns true when `filename` starts with `<alpha>:` drive prefix.
   */
  [[nodiscard]] bool FILE_HasDrive(scfa::StrArg filename);

  /**
   * Returns true when `filename` starts with UNC prefix (`//` or `\\`).
   */
  [[nodiscard]] bool FILE_HasUNC(scfa::StrArg filename);

  /**
   * Returns true when `filename` is an absolute path.
   */
  [[nodiscard]] bool FILE_IsAbsolute(scfa::StrArg filename);

  /**
   * Combines one resource path (`dir`) with one base directory path (`filename`) while preserving drive/UNC semantics
   * and emitting the same validation failures as the original startup helper.
   */
  [[nodiscard]] fa::string FILE_MakeAbsolute(scfa::StrArg dir, scfa::StrArg filename);

  /**
   * Parses alphabetical drive prefix and returns 1..26 (`A/a` -> 1), throwing
   * `XFileError` on malformed input.
   */
  [[nodiscard]] int GetDrive(scfa::StrArg filename);

  /**
   * Returns pointer to extension text in the final path segment, or null when
   * no extension exists.
   */
  [[nodiscard]] const char* FILE_Ext(scfa::StrArg filename);

  /**
   * Forces a filename extension by removing existing extension and appending
   * `.` + `ext` when provided.
   */
  [[nodiscard]] fa::string FILE_ForcedExt(scfa::StrArg filename, scfa::StrArg ext);

  /**
   * Normalizes slashes and returns directory prefix text for `filename`.
   */
  [[nodiscard]] fa::string FILE_DirPrefix(scfa::StrArg filename, bool unusedFlag = false);

  /**
   * Builds a normalized system-directory path for `filename`.
   */
  [[nodiscard]] fa::string FILE_Dir(scfa::StrArg filename);

  /**
   * Returns final path segment text, optionally stripping extension.
   */
  [[nodiscard]] fa::string FILE_Base(scfa::StrArg filename, bool stripExtension);

  /**
   * Collapses `.`/`..` path segments and normalizes separators.
   */
  [[nodiscard]] fa::string FILE_CollapsePath(scfa::StrArg filename, bool* success);

  /**
   * Compares two canonical path strings by reverse component order (leaf
   * token first, then parent tokens toward root).
   */
  [[nodiscard]] bool PATH_ReverseComponentLess(const fa::string& lhs, const fa::string& rhs);

  /**
   * Maps CRT errno values used by FILE_* path helpers to user-facing text.
   */
  [[nodiscard]] fa::string FILE_GetErrorFromErrno(int err);

  [[nodiscard]] fa::string USER_GetAppLocalDataDir();

  /**
   * Returns `<USER_GetAppLocalDataDir()> + "\\cache"` and ensures the
   * cache directory exists.
   */
  [[nodiscard]] fa::string USER_GetAppCacheDir();

  /**
   * Deletes cache directory contents using silent shell delete flags.
   */
  void USER_PurgeAppCacheDir();

  /**
   * Returns user documents path suffix:
   * `<Documents>\\My Games\\<Company>\\<Product>\\`.
   */
  [[nodiscard]] fa::string USER_GetAppDocDir();

  /**
   * Ensures the user document tree exists by creating:
   * `<Documents>\\My Games\\<Company>\\<Product>`.
   */
  void USER_EnsureDocumentDirectories();

  /**
   * Returns `<USER_GetAppDocDir()> + "savegames\\"`.
   */
  [[nodiscard]] fa::string USER_GetSaveGameDir();

  /**
   * Returns `<APP preference prefix> + "SaveGame"`.
   */
  [[nodiscard]] fa::string USER_GetSaveGameExt();

  /**
   * Returns `<USER_GetAppDocDir()> + "replays\\"`.
   */
  [[nodiscard]] fa::string USER_GetReplayDir();

  /**
   * Returns `<APP preference prefix> + "Replay"`.
   */
  [[nodiscard]] fa::string USER_GetReplayExt();

  /**
   * Returns `<APP preference prefix> + "CampaignSave"`.
   */
  [[nodiscard]] fa::string USER_GetCampaignSaveExt();

  /**
   * Returns `<USER_GetAppDocDir()> + "screenshots\\"` and ensures the
   * screenshot directory exists.
   */
  [[nodiscard]] fa::string USER_GetScreenshotDir();

  /**
   * ESpecialFileType, std::string &, std::string &, std::map<std::string,std::vector<std::string>> & Resolves
   * special-file directory/extension lanes and groups matching profile-scoped filenames by profile name.
   */
  void USER_GetSpecialFiles(
    ESpecialFileType specialFileType,
    std::string& outDirectory,
    std::string& outExtension,
    fa::map<fa::string, fa::vector<fa::string>>& outFilesByProfile
  );

  /**
   * Returns startup preference toggle `debug.enable_debug_facilities`.
   */
  [[nodiscard]] bool USER_DebugFacilitiesEnabled();

  /**
   * Builds per-user preference-file paths, loads persisted Lua preferences (or fallback `Installed.Prefs` defaults),
   * and installs the process-global `IUserPrefs` singleton.
   */
  void USER_LoadPreferences(const fa::string& preferenceFileName);

  /**
   * Serializes current user preferences to disk and atomically replaces
   * the persisted prefs file with the newly written snapshot.
   */
  void USER_SavePreferences();

  /**
   * Returns `/maps/<map>/<map>_scenario.lua` for plain map tokens, or the
   * input unchanged when it is already a path-like scenario reference.
   */
  [[nodiscard]] fa::string FindMapScenario(scfa::StrArg mapName);

  /**
   * Imports `/lua/SinglePlayerLaunch.lua` and invokes
   * `StartCommandLineSession(mapName, isPerfTest)`.
   */
  [[nodiscard]] bool StartCommandLineSession(scfa::StrArg mapName, bool isPerfTest);

  /**
   * Resolves executable launch directory from `argv[0]`.
   */
  [[nodiscard]] std::filesystem::path DISK_GetLaunchDir();

  /**
   * Moves one file/folder path into shell recycle bin without UI prompts.
   */
  void DISK_Recycle(scfa::StrArg sourcePath);

  /**
   * Validates and records launch-directory/data-script bootstrap paths for
   * early startup services. `/init <file>` replaces the default script name.
   */
  bool DISK_SetupDataAndSearchPaths(fa::string dataPathScriptName, const std::filesystem::path& launchDir);

  /**
   * Added in our engine implementation (the map editor's downloads): mounts `directory` at `mountpoint`
   * (`/maps/<folder>`) while the game runs.
   */
  bool DISK_MountDirectoryNow(const std::filesystem::path& directory, const char* mountpoint);

  /** DISK_MountDirectoryNow for several folders (folder, mount point) with one rebuild of the file system. */
  bool DISK_MountDirectoriesNow(const std::vector<std::pair<std::filesystem::path, std::string>>& folders);

  /**
   * Added in our engine implementation (the launcher's game-file update without a restart): moves the FAF game files
   * the launcher staged into place while the game runs (GAMEFILES_ApplyStaged, one try).
   */
  [[nodiscard]] std::string DISK_RemountGameData();

  /**
   * Added in our engine implementation (in-game launcher plan, WP6, removing a mod): takes every folder mounted at
   * `mountpoint` (as DISK_MountDirectoryNow or the init file mounted it; case and a trailing '/' aside) out of the.
   */
  int DISK_UnmountNow(const char* mountpoint);

  /**
   * Returns a copy of startup-configured URL protocols allowed by the disk layer.
   */
  [[nodiscard]] std::vector<std::wstring> DISK_GetAllowedProtocols();

  [[nodiscard]] std::filesystem::path DISK_GetLaunchDirectory();
  [[nodiscard]] std::filesystem::path DISK_GetDataPathScriptFile();

  /**
   * Emits one executable build timestamp line to the in-game console.
   */
  void PrintExecutableTimestampToConsole();
} // namespace moho
