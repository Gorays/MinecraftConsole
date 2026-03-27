#pragma once
/*
 * account manager ui
 * two views: account list and device code flow
 * no swf, pure native overlay
 */

#include "UIScene.h"
#include "NativeUIRenderer.h"
#include "../../../newauth/include/newauthManager.h"
#include <atomic>
#include <vector>
#include <string>
#include <unordered_map>

// control ids for the focus list
// file scope so the static render helpers can use them
namespace MSAuthUI
{
    enum EControls {
        eBtn_Back           = 0,
        eBtn_AddAccount     = 1,
        eBtn_AddOffline     = 2,
        eBtn_OfflineConfirm = 3,
        eBtn_ConfirmYes     = 4,
        eBtn_ConfirmNo      = 5,
        eBtn_OfflineTextBox = 6,
        eBtn_AddElyby       = 7,
        eBtn_ElybyUsername  = 8,
        eBtn_ElybyPassword  = 9,
        eBtn_ElybySignIn    = 10,
        eBtn_ElybyCancel    = 11,
        eBtn_Elyby2FACode   = 12,
        eBtn_Elyby2FASubmit = 13,
        eBtn_Elyby2FACancel = 14,
        eBtn_RemoveBase     = 50,   // 50 + idx = remove btn
        eAccountBase        = 100,  // 100 + idx = account row
        eLink_URL           = 200,
    };
}

class UIScene_MSAuth : public UIScene
{
private:
    // what were looking at
    enum EView { eView_AccountList, eView_DeviceCode, eView_OfflineInput, eView_ElybyInput, eView_Elyby2FA };
    EView m_view = eView_AccountList;

    // shared flags that survive scene destruction (async callback safety)
    struct AuthFlags {
        std::atomic<bool> done   { false };
        std::atomic<bool> success{ false };
        std::atomic<bool> need2FA{ false };
    };
    std::shared_ptr<AuthFlags> m_authFlags = std::make_shared<AuthFlags>();

    int              m_closeCountdown = 0;
    int              m_spinnerTick    = 0;
    ULONGLONG        m_lastAnimTime   = 0;  // throttle animations to 30 FPS
    NativeUI::NineSlice m_panel;
    NativeUI::NineSlice m_recessPanel;
    bool             m_panelLoaded = false;
    NativeUI::FocusList m_focus;
    std::string      m_cachedUri;

    // accounts snapshot, refreshed every tick
    std::vector<newauthManager::JavaAccountInfo> m_accounts;
    int              m_activeIdx = -1;

    // scroll pos for the list
    int              m_scrollOffset = 0;

    void StartAddAccount();
    void SwitchToAccountList();
    void SwitchToDeviceCode();
    void SwitchToOfflineInput();
    void SwitchToElybyInput();
    void SwitchToElyby2FA();
    void ConfirmOfflineAccount();
    void SubmitElybyLogin();
    void SubmitElyby2FA();

    // offline name entry
    std::string  m_offlineUsername;
    int          m_offlineCursorBlink = 0;
    bool         m_textInputActive = false;  // typing mode on/off

    // ely.by creds
    std::string  m_elybyUsername;
    std::string  m_elybyPassword;
    std::string  m_elyby2FACode;
    // (2fa flag in m_authFlags->need2FA cuz async)
    int          m_elybyActiveField = 0;  // 0=user, 1=pass, 2=2fa

    // which splitscreen slot this is for (0 = main, 1-3 = controllers)
    int          m_targetSlot = 0;

    // eat input for a few ticks when opening so we dont accidentally
    // process the button press that opened this damn scene
    int          m_inputGuardTicks = 6;

    // remove confirm dialog (-1 = hidden, >= 0 = which account to nuke)
    int          m_pendingRemoveIdx = -1;
    std::string  m_pendingRemoveUuid;  // saved uuid in case the index changes under us

public:
    // shared buffer for virtual keyboard (public because the static
    // callback func needs it, prevents use-after-free if scene dies
    // while keyboard is up on another ui group)
    struct PendingKeyboardResult {
        std::string       value;
        std::atomic<bool> ready{false};
        std::atomic<bool> valid{true};
    };

    // skin cache entry (public for static render helpers)
    struct SkinEntry {
        std::atomic<int> textureId{-2};  // -2=nope, -1=loading/failed, -3=file ready, >=0=loaded
        std::string      filePath;
    };

private:
    std::shared_ptr<PendingKeyboardResult> m_pendingKBResult;

    // skin texture cache keyed by uuid
    std::unordered_map<std::string, std::shared_ptr<SkinEntry>> m_skinCache;
    void EnsureSkinLoaded(const std::string& uuid);

public:
    UIScene_MSAuth(int iPad, void* initData, UILayer* parentLayer);
    ~UIScene_MSAuth();

    virtual EUIScene getSceneType() override { return eUIScene_MSAuth; }
    virtual wstring getMoviePath() override { return L""; }
    virtual bool hidesLowerScenes() override { return true; }
    virtual bool blocksInput() override { return true; }
    virtual bool hasFocus(int iPad) override { return bHasFocus; }
    virtual bool needsReloaded() override { return false; }

    virtual void updateTooltips() override;
    virtual void tick()          override;
    virtual void render(S32 width, S32 height,
                        C4JRender::eViewportType viewport) override;

    virtual void handleInput(int iPad, int key, bool repeat,
                             bool pressed, bool released,
                             bool& handled) override;

    virtual void handlePress(F64 controlId, F64 childId) override;

#ifdef _WINDOWS64
    virtual bool handleMouseClick(F32 x, F32 y) override;
#endif
};
